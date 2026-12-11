/*
 * rd-supplicant: terminal A/B of rd_lab.
 *
 * Embeds wpa_supplicant 2.12 in this process (its objects are linked
 * without its main.o; see supplicant/build.mk). Two wpa_supplicant
 * interfaces share one wpa_global and one eloop:
 *   - "auth": driver wired, IEEE 802.1X EAP-TLS (TLS 1.3) on the access port
 *   - "kay":  driver macsec_linux, standard MKA with the pre-shared CAK/CKN,
 *             added only after this terminal's own final EAP success.
 * EAP-TLS, MKA and all cryptography are wpa_supplicant/OpenSSL; MACsec data
 * protection is the Linux kernel. No wpa_ctrl, no external commands.
 *
 * The interactive menu (stdin) is the only operator interface:
 *   1 connect, 2 status, 3 disconnect (EAPOL-Logoff), 4 reconnect, 0 quit
 *
 * usage: rd-supplicant CONFIG [KEY=VALUE...]
 */

#include "includes.h"

#include <dirent.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/ioctl.h>

#include "common.h"
#include "common/version.h"
#include "eloop.h"
#include "list.h"
#include "wpa_supplicant_i.h"
#include "eapol_supp/eapol_supp_sm.h"
#include "pae/ieee802_1x_kay.h"
#include "pae/ieee802_1x_kay_i.h"

#include "rd_common.h"

static struct {
	struct wpa_global *global;
	struct wpa_supplicant *auth; /* wired EAP-TLS interface */
	struct wpa_supplicant *kay;  /* macsec_linux KaY interface */
	const char *identity;
	const char *ifname;
	const char *macsec_addr;     /* a.b.c.d/len */
	const char *bundle;
	const char *template_dir;
	const char *server_name;
	int auth_timeout;
	int start_period;
	bool eap_success_seen;
	struct os_reltime connect_time;
	char state[40];
	char tag[32];
	bool menu;
} st;

struct sa_view {
	bool principal;
	unsigned int live_peers;
	unsigned int tx_on;
	unsigned int rx_on;
	bool key_server;
};

/* ------------------------------------------------------------ helpers */

static int if_up(const char *ifname)
{
	struct ifreq ifr;
	int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), ret = -1;

	if (s < 0)
		return -1;
	os_memset(&ifr, 0, sizeof(ifr));
	os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
	if (ioctl(s, SIOCGIFFLAGS, &ifr) == 0) {
		ifr.ifr_flags |= IFF_UP;
		ret = ioctl(s, SIOCSIFFLAGS, &ifr);
	}
	close(s);
	return ret;
}

/* Name of the MACsec interface the KaY created on top of the access port. */
static bool find_macsec_if(char *name, size_t len)
{
	DIR *d = opendir("/sys/class/net");
	struct dirent *e;
	char path[300], line[128];
	bool found = false;

	if (!d)
		return false;
	while (!found && (e = readdir(d))) {
		FILE *f;

		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), "/sys/class/net/%s/lower_%s",
			 e->d_name, st.ifname);
		if (access(path, F_OK) != 0)
			continue;
		snprintf(path, sizeof(path), "/sys/class/net/%s/uevent",
			 e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		while (fgets(line, sizeof(line), f)) {
			if (os_strcmp(line, "DEVTYPE=macsec\n") == 0) {
				os_strlcpy(name, e->d_name, len);
				found = true;
			}
		}
		fclose(f);
	}
	closedir(d);
	return found;
}

/* Keep the configured IPv4 test address on the MACsec interface. */
static void ensure_macsec_addr(void)
{
	char dev[IFNAMSIZ], addr[64], *slash;
	struct ifreq ifr;
	struct sockaddr_in *sin = (struct sockaddr_in *) &ifr.ifr_addr;
	struct in_addr want;
	int s, plen;

	if (!find_macsec_if(dev, sizeof(dev)))
		return;
	os_strlcpy(addr, st.macsec_addr, sizeof(addr));
	slash = os_strchr(addr, '/');
	plen = slash ? atoi(slash + 1) : 24;
	if (slash)
		*slash = '\0';
	if (inet_pton(AF_INET, addr, &want) != 1 || plen < 1 || plen > 32)
		return;
	s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (s < 0)
		return;
	os_memset(&ifr, 0, sizeof(ifr));
	os_strlcpy(ifr.ifr_name, dev, IFNAMSIZ);
	if (ioctl(s, SIOCGIFADDR, &ifr) == 0 &&
	    sin->sin_addr.s_addr == want.s_addr) {
		close(s);
		return;
	}
	os_memset(&ifr, 0, sizeof(ifr));
	os_strlcpy(ifr.ifr_name, dev, IFNAMSIZ);
	sin->sin_family = AF_INET;
	sin->sin_addr = want;
	if (ioctl(s, SIOCSIFADDR, &ifr) == 0) {
		sin->sin_addr.s_addr = htonl(plen == 32 ? 0xffffffffU :
					     ~((1U << (32 - plen)) - 1));
		ioctl(s, SIOCSIFNETMASK, &ifr);
		close(s);
		if_up(dev);
		rd_log(st.tag, "%s created by KaY; address %s set", dev,
		       st.macsec_addr);
		return;
	}
	close(s);
}

/*
 * Final EAP success of the current session: the EAP-Success event was seen,
 * the EAPOL state machine has not failed and wpa_supplicant reached
 * COMPLETED, which for wired 802.1X with eapol_flags=0 is entered together
 * with the Authorized supplicant port (SUPP_PAE AUTHENTICATED).
 */
static bool auth_authorized(void)
{
	if (!st.auth || !st.auth->eapol)
		return false;
	return st.eap_success_seen && st.auth->wpa_state == WPA_COMPLETED &&
		!eapol_sm_failed(st.auth->eapol);
}

static void auth_summary(char *out, size_t len)
{
	const char *method;

	out[0] = '\0';
	if (!st.auth || !st.auth->eapol)
		return;
	method = eapol_sm_get_method_name(st.auth->eapol);
	os_snprintf(out, len,
		    "wpa_state=%s eap_success_event=%s eapol_failed=%s method=%s port=%s",
		    wpa_supplicant_state_txt(st.auth->wpa_state),
		    st.eap_success_seen ? "yes" : "no",
		    eapol_sm_failed(st.auth->eapol) ? "yes" : "no",
		    method ? method : "-",
		    auth_authorized() ? "Authorized" : "Unauthorized");
}

static struct sa_view sa_view(void)
{
	struct sa_view v = { 0 };
	struct ieee802_1x_kay *kay = st.kay ? st.kay->kay : NULL;
	struct ieee802_1x_mka_participant *p;

	if (!kay)
		return v;
	dl_list_for_each(p, &kay->participant_list,
			 struct ieee802_1x_mka_participant, list) {
		struct receive_sc *rxsc;
		struct receive_sa *rsa;
		struct transmit_sa *tsa;

		if (!p->principal)
			continue;
		v.principal = true;
		v.key_server = p->is_key_server;
		v.live_peers = dl_list_len(&p->live_peers);
		if (p->txsc) {
			dl_list_for_each(tsa, &p->txsc->sa_list,
					 struct transmit_sa, list)
				if (tsa->in_use && tsa->enable_transmit)
					v.tx_on++;
		}
		dl_list_for_each(rxsc, &p->rxsc_list, struct receive_sc, list)
			dl_list_for_each(rsa, &rxsc->sa_list,
					 struct receive_sa, list)
				if (rsa->in_use && rsa->enable_receive)
					v.rx_on++;
	}
	return v;
}

static const char * current_state(void)
{
	struct sa_view v;

	if (!st.auth)
		return "disconnected";
	if (!st.eap_success_seen || !auth_authorized())
		return "authenticating";
	v = sa_view();
	if (st.kay && v.tx_on > 0 && v.rx_on > 0)
		return "sa-ready";
	return "authenticated-waiting-mka";
}

static void update_state(void)
{
	const char *s = current_state();

	if (os_strcmp(s, st.state) != 0) {
		rd_log(st.tag, "state: %s -> %s", st.state, s);
		os_strlcpy(st.state, s, sizeof(st.state));
	}
}

/* ------------------------------------------------------------ interfaces */

static struct wpa_supplicant * add_iface(const char *driver,
					 const char *template,
					 const struct rd_var *vars,
					 size_t nvars)
{
	struct wpa_interface iface;
	struct wpa_supplicant *wpa_s;
	char tpath[512], cpath[64], *text;
	int fd;

	os_snprintf(tpath, sizeof(tpath), "%s/%s", st.template_dir, template);
	text = rd_render_file(tpath, vars, nvars);
	if (!text)
		return NULL;
	fd = rd_memfd(template, text, cpath, sizeof(cpath));
	rd_wipe(text, os_strlen(text));
	free(text);
	if (fd < 0)
		return NULL;
	os_memset(&iface, 0, sizeof(iface));
	iface.driver = driver;
	iface.ifname = st.ifname;
	iface.confname = cpath;
	wpa_s = wpa_supplicant_add_iface(st.global, &iface, NULL);
	close(fd); /* parsed; the configuration never existed on disk */
	return wpa_s;
}

static void do_connect(void)
{
	char ca[300], cert[300], key[300];
	struct rd_var vars[] = {
		{ "IDENTITY", st.identity },
		{ "CA_CERT", ca },
		{ "CLIENT_CERT", cert },
		{ "PRIVATE_KEY", key },
		{ "RADIUS_SERVER_NAME", st.server_name },
	};

	if (st.auth) {
		rd_log(st.tag, "connect: already started (state %s)", st.state);
		return;
	}
	os_snprintf(ca, sizeof(ca), "%s/ca.pem", st.bundle);
	os_snprintf(cert, sizeof(cert), "%s/client.pem", st.bundle);
	os_snprintf(key, sizeof(key), "%s/client.key", st.bundle);
	if_up(st.ifname);
	st.eap_success_seen = false;
	os_get_reltime(&st.connect_time);
	st.auth = add_iface("wired", "auth.conf", vars, ARRAY_SIZE(vars));
	if (!st.auth) {
		rd_log(st.tag, "connect: failed to start EAP-TLS interface");
		return;
	}
	/*
	 * EAPOL-Start retransmission (IEEE 802.1X startPeriod/maxStart, via
	 * the EAPOL state machine API). An authenticator may still be tearing
	 * down the previous session after our Logoff (hostapd removes the
	 * station some seconds later) and drop the first Start; retrying it
	 * within auth_timeout instead of the default 30 s lets reconnect work.
	 */
	eapol_sm_configure(st.auth->eapol, -1, -1, st.start_period,
			   st.auth_timeout / st.start_period + 1);
	rd_log(st.tag, "connect: EAP-TLS on %s as %s (server name %s)",
	       st.ifname, st.identity, st.server_name);
	update_state();
}

static void start_kay(void)
{
	char path[300], cak[128], ckn[128];
	struct rd_var vars[] = {
		{ "MKA_CAK", cak },
		{ "MKA_CKN", ckn },
	};

	os_snprintf(path, sizeof(path), "%s/mka.cak", st.bundle);
	if (rd_read_secret(path, cak, sizeof(cak)) < 0 ||
	    !rd_is_hex(cak, 32, 64)) {
		rd_log(st.tag, "KaY not started: invalid CAK file");
		rd_wipe(cak, sizeof(cak));
		return;
	}
	os_snprintf(path, sizeof(path), "%s/mka.ckn", st.bundle);
	if (rd_read_secret(path, ckn, sizeof(ckn)) < 0 ||
	    !rd_is_hex(ckn, 2, 64)) {
		rd_log(st.tag, "KaY not started: invalid CKN file");
		rd_wipe(cak, sizeof(cak));
		return;
	}
	st.kay = add_iface("macsec_linux", "kay.conf", vars, ARRAY_SIZE(vars));
	rd_wipe(cak, sizeof(cak));
	if (!st.kay) {
		rd_log(st.tag, "KaY failed to start");
		return;
	}
	rd_log(st.tag, "KaY started (standard MKA, pre-shared CKN); peer wait is left to MKA");
}

static void remove_iface(struct wpa_supplicant **wpa_s)
{
	if (*wpa_s) {
		wpa_supplicant_remove_iface(st.global, *wpa_s, 0);
		*wpa_s = NULL;
	}
}

static void do_disconnect(bool logoff)
{
	char dev[IFNAMSIZ];

	if (!st.auth && !st.kay) {
		rd_log(st.tag, "disconnect: not connected");
		return;
	}
	if (logoff && st.auth && st.auth->eapol) {
		/* Same call as the LOGOFF control command; sent synchronously. */
		eapol_sm_notify_logoff(st.auth->eapol, true);
		rd_log(st.tag, "disconnect: EAPOL-Logoff sent");
	}
	if (st.kay) {
		remove_iface(&st.kay);
		rd_log(st.tag, "KaY stopped; macsec interface %s",
		       find_macsec_if(dev, sizeof(dev)) ? "still present" :
		       "removed");
	}
	remove_iface(&st.auth);
	rd_log(st.tag, "%s complete; authentication stopped",
	       logoff ? "disconnect" : "stop");
	update_state();
}

static void do_status(void)
{
	char auth[600], dev[IFNAMSIZ];
	struct sa_view v = sa_view();
	struct ieee802_1x_kay *kay = st.kay ? st.kay->kay : NULL;
	static const char *validate[] = { "disabled", "checked", "strict" };

	update_state();
	auth_summary(auth, sizeof(auth));
	printf("status: state=%s\n", st.state);
	printf("  auth: %s\n", st.auth ? auth : "stopped");
	if (st.kay)
		printf("  kay: running principal=%s live_peers=%u key_server=%s tx_sa_on=%u rx_sa_on=%u\n",
		       v.principal ? "yes" : "no", v.live_peers,
		       v.key_server ? "yes" : "no", v.tx_on, v.rx_on);
	else
		printf("  kay: stopped\n");
	if (kay)
		printf("  kay policy: protect=%s encrypt=%s validate=%s replay=%s window=%u\n",
		       kay->macsec_protect ? "on" : "off",
		       kay->macsec_encrypt ? "on" : "off",
		       (unsigned) kay->macsec_validate < 3 ?
		       validate[kay->macsec_validate] : "?",
		       kay->macsec_replay_protect ? "on" : "off",
		       kay->macsec_replay_window);
	printf("  macsec_if=%s\n",
	       find_macsec_if(dev, sizeof(dev)) ? dev : "none");
	fflush(stdout);
}

/* ------------------------------------------------------------ events */

static void on_msg(void *ctx, int level, enum wpa_msg_type type,
		   const char *txt, size_t len)
{
	(void) level;
	(void) type;
	(void) len;
	if (!st.auth || ctx != st.auth)
		return;
	if (os_strncmp(txt, "CTRL-EVENT-EAP-STARTED", 22) == 0) {
		st.eap_success_seen = false; /* a new EAP exchange */
	} else if (os_strncmp(txt, "CTRL-EVENT-EAP-SUCCESS", 22) == 0) {
		st.eap_success_seen = true;
		rd_log(st.tag, "EAP success event");
	} else if (os_strncmp(txt, "CTRL-EVENT-EAP-FAILURE", 22) == 0) {
		st.eap_success_seen = false;
		rd_log(st.tag, "EAP failure event");
	}
}

static void tick(void *eloop_ctx, void *user_ctx)
{
	struct os_reltime now;

	(void) eloop_ctx;
	(void) user_ctx;
	if (st.auth && !st.kay) {
		if (st.eap_success_seen && auth_authorized()) {
			/* This terminal's own final EAP success: start MKA. */
			rd_log(st.tag, "final EAP success confirmed (EAP-Success, COMPLETED); starting KaY");
			start_kay();
		} else {
			os_get_reltime(&now);
			if (os_reltime_expired(&now, &st.connect_time,
					       st.auth_timeout)) {
				rd_log(st.tag, "EAP did not succeed within %d s; KaY not started",
				       st.auth_timeout);
				do_disconnect(false);
			}
		}
	}
	if (st.kay)
		ensure_macsec_addr();
	update_state();
	eloop_register_timeout(0, 200000, tick, NULL, NULL);
}

static void show_menu(void)
{
	printf("\n=== rd-supplicant %s (%s) state=%s ===\n"
	       " 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了\n> ",
	       st.identity, st.ifname, st.state);
	fflush(stdout);
}

static void on_stdin(int sock, void *eloop_ctx, void *sock_ctx)
{
	static char buf[256];
	static size_t used;
	ssize_t n;
	char *nl;

	(void) eloop_ctx;
	(void) sock_ctx;
	n = read(sock, buf + used, sizeof(buf) - 1 - used);
	if (n <= 0) {
		eloop_unregister_read_sock(sock);
		st.menu = false;
		rd_log(st.tag, "stdin closed; menu disabled (stop with SIGTERM)");
		return;
	}
	used += (size_t) n;
	buf[used] = '\0';
	while ((nl = os_strchr(buf, '\n'))) {
		size_t line_len = (size_t) (nl - buf);
		char cmd[16];

		*nl = '\0';
		os_strlcpy(cmd, buf, sizeof(cmd));
		cmd[strcspn(cmd, "\r \t")] = '\0';
		os_memmove(buf, nl + 1, used - line_len); /* includes NUL */
		used -= line_len + 1;
		if (os_strcmp(cmd, "1") == 0) {
			do_connect();
		} else if (os_strcmp(cmd, "2") == 0) {
			do_status();
		} else if (os_strcmp(cmd, "3") == 0) {
			do_disconnect(true);
		} else if (os_strcmp(cmd, "4") == 0) {
			rd_log(st.tag, "reconnect");
			do_disconnect(true);
			do_connect();
		} else if (os_strcmp(cmd, "0") == 0) {
			do_disconnect(false);
			rd_log(st.tag, "quit");
			eloop_terminate();
			return;
		} else if (cmd[0]) {
			printf("unknown choice: %s\n", cmd);
		}
		show_menu();
	}
	if (used == sizeof(buf) - 1)
		used = 0; /* overlong line: discard */
}

int main(int argc, char *argv[])
{
	struct wpa_params params;
	char oss_log[600], name[64], stamp[32];
	const char *log_dir;
	int ret;

	if (argc < 2) {
		fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
		return 2;
	}
	if (rd_conf_load(argv[1], argc - 2, argv + 2) < 0)
		return 2;
	st.identity = rd_conf_req("identity");
	st.ifname = rd_conf_req("access_if");
	st.macsec_addr = rd_conf_req("macsec_addr");
	st.server_name = rd_conf_req("radius_server_name");
	st.bundle = rd_conf_path("bundle", NULL);
	st.template_dir = rd_conf_path("template_dir", "config/supplicant");
	st.auth_timeout = rd_conf_int("auth_timeout", 30);
	st.start_period = rd_conf_int("eapol_start_period", 5);
	if (st.start_period < 1)
		st.start_period = 1;
	log_dir = rd_conf_path("log_dir", "logs");
	os_strlcpy(st.state, "disconnected", sizeof(st.state));
	os_snprintf(st.tag, sizeof(st.tag), "supplicant %s", st.identity);

	os_snprintf(name, sizeof(name), "supplicant-%s", st.identity);
	if (rd_log_dual(log_dir, name) < 0)
		return 1;
	rd_stamp(stamp, sizeof(stamp));
	os_snprintf(oss_log, sizeof(oss_log), "%s/supplicant-%s-wpa-%s.log",
		    log_dir, st.identity, stamp);

	os_memset(&params, 0, sizeof(params));
	params.wpa_debug_level = MSG_INFO; /* never MSG_DEBUG/-K: no key dumps */
	params.wpa_debug_timestamp = 1;
	params.wpa_debug_file_path = oss_log;
	st.global = wpa_supplicant_init(&params);
	if (!st.global) {
		rd_log(st.tag, "wpa_supplicant_init failed");
		return 1;
	}
	wpa_msg_register_cb(on_msg);
	rd_log(st.tag, "embedded wpa_supplicant %s ready; log %s, OSS log %s",
	       VERSION_STR, rd_log_path(), oss_log);
	st.menu = eloop_register_read_sock(STDIN_FILENO, on_stdin, NULL,
					   NULL) == 0;
	eloop_register_timeout(0, 200000, tick, NULL, NULL);
	show_menu();

	ret = wpa_supplicant_run(st.global); /* SIGINT/SIGTERM end the loop */
	eloop_cancel_timeout(tick, NULL, NULL);
	if (st.kay || st.auth)
		do_disconnect(false);
	wpa_supplicant_deinit(st.global);
	rd_log(st.tag, "exit");
	rd_log_close();
	return ret ? 1 : 0;
}
