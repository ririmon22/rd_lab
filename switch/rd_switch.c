/*
 * rd-switch: Linux Switch for PRELIMINARY checks (profile B-L). The
 * commercial Switch under evaluation uses its own standard functions; this
 * program never stands in for it.
 *
 * Embeds hostapd 2.12.1 (its objects are linked without hostapd/main.o; see
 * switch/build.mk): one wired 802.1X authenticator / RADIUS NAS per access
 * port, driven by this process's eloop. Port authorization comes from
 * hostapd's sta_authorized_cb and is applied with libnftables to a bridge
 * whose forwarding policy is drop. No menu, no stdin, no external commands.
 *
 * Fail-closed: ports start closed; an open port is a set element with a
 * lease that this process keeps refreshing, so a crashed or hung switch
 * process closes the port when the lease runs out. On exit all ports close.
 *
 * usage: rd-switch CONFIG [KEY=VALUE...]
 */

#include "utils/includes.h"

#include <net/if.h>
#include <linux/sockios.h>
#include <sys/ioctl.h>
#include <nftables/libnftables.h>

#include "utils/common.h"
#include "utils/eloop.h"
#include "crypto/random.h"
#include "common/version.h"
#include "drivers/driver.h"
#include "ap/hostapd.h"
#include "ap/ap_config.h"
#include "config_file.h"
#include "eap_register.h"
#include "eap_server/eap_methods.h"

#include "rd_common.h"

#define NPORTS 2

struct port {
	const char *name;
	const char *label;        /* a / b, for counter names */
	struct hostapd_iface *iface;
	unsigned int authorized;  /* authorized stations on this port */
	bool open;
};

static struct {
	struct port port[NPORTS];
	const char *bridge;
	struct nft_ctx *nft;
	int lease;
	struct hapd_interfaces interfaces;
	void **drv_priv;
	size_t drv_count;
	int exit_code;
} sw;

/* ------------------------------------------------------------ nftables */

static void strlcat_rd(char *dst, const char *src, size_t size)
{
	size_t len = os_strlen(dst);

	if (len < size)
		os_strlcpy(dst + len, src, size - len);
}

static int nft_run(const char *cmd)
{
	int ret = nft_run_cmd_from_buffer(sw.nft, cmd);
	const char *err = nft_ctx_get_error_buffer(sw.nft);

	if (ret != 0)
		rd_log("switch", "nft error: %s", err && *err ? err : "(none)");
	return ret;
}

static void close_all_ports(void)
{
	int i;

	nft_run("flush set bridge rd_lab auth_ports");
	for (i = 0; i < NPORTS; i++)
		sw.port[i].open = false;
}

static int port_open(struct port *p, bool refresh)
{
	char cmd[256];

	/* One batch: delete+add renews the lease atomically. */
	if (refresh)
		os_snprintf(cmd, sizeof(cmd),
			    "delete element bridge rd_lab auth_ports { \"%s\" }\n"
			    "add element bridge rd_lab auth_ports { \"%s\" timeout %ds }\n",
			    p->name, p->name, sw.lease);
	else
		os_snprintf(cmd, sizeof(cmd),
			    "add element bridge rd_lab auth_ports { \"%s\" timeout %ds }\n",
			    p->name, sw.lease);
	return nft_run(cmd);
}

static void port_close(struct port *p)
{
	char cmd[128];

	os_snprintf(cmd, sizeof(cmd),
		    "delete element bridge rd_lab auth_ports { \"%s\" }\n",
		    p->name);
	if (nft_run(cmd) != 0) {
		/* Could not close this one: close every port. */
		close_all_ports();
		rd_log("switch", "close of %s failed: all ports closed", p->name);
	}
	p->open = false;
}

static char * build_ruleset(const char *template_path)
{
	char counters[2048] = "", obs_in[4096] = "", obs_out[4096] = "";
	char lease[16];
	static const char *cls[] = { "eapol", "mka", "macsec", "plain" };
	static const char *match[] = {
		"0x888e @ll,120,8 != 5", "0x888e @ll,120,8 5", "0x88e5",
		"!= { 0x888e, 0x88e5 }"
	};
	int d, i, c;

	for (d = 0; d < 2; d++) {
		for (i = 0; i < NPORTS; i++) {
			for (c = 0; c < 4; c++) {
				char name[32], line[512];

				os_snprintf(name, sizeof(name), "%s_%s_%s",
					    d ? "out" : "in", sw.port[i].label,
					    cls[c]);
				os_snprintf(line, sizeof(line),
					    "    counter %s { }\n", name);
				strlcat_rd(counters, line, sizeof(counters));
				if (d == 0)
					os_snprintf(line, sizeof(line),
						    "        iifname \"%s\" ether type %s counter name \"%s\"\n",
						    sw.port[i].name, match[c], name);
				else
					/* Only frames bridged from an access port. */
					os_snprintf(line, sizeof(line),
						    "        iifname { \"%s\", \"%s\" } oifname \"%s\" ether type %s counter name \"%s\"\n",
						    sw.port[0].name, sw.port[1].name,
						    sw.port[i].name, match[c], name);
				strlcat_rd(d ? obs_out : obs_in, line,
					   d ? sizeof(obs_out) : sizeof(obs_in));
			}
		}
	}
	os_snprintf(lease, sizeof(lease), "%d", sw.lease);
	{
		struct rd_var vars[] = {
			{ "PORT_A", sw.port[0].name },
			{ "PORT_B", sw.port[1].name },
			{ "COUNTERS", counters },
			{ "OBS_IN", obs_in },
			{ "OBS_OUT", obs_out },
		};
		return rd_render_file(template_path, vars, ARRAY_SIZE(vars));
	}
}

/* ------------------------------------------------------------ bridge */

static int write_file(const char *path, const char *value)
{
	FILE *f = fopen(path, "w");
	int ret;

	if (!f)
		return -1;
	ret = fputs(value, f) < 0 ? -1 : 0;
	if (fclose(f) != 0)
		ret = -1;
	return ret;
}

static int ifflags_up(int s, const char *ifname)
{
	struct ifreq ifr;

	os_memset(&ifr, 0, sizeof(ifr));
	os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
	if (ioctl(s, SIOCGIFFLAGS, &ifr) < 0)
		return -1;
	ifr.ifr_flags |= IFF_UP;
	return ioctl(s, SIOCSIFFLAGS, &ifr);
}

static int setup_bridge(void)
{
	char path[256];
	int s, i, idx;
	struct ifreq ifr;

	s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (s < 0)
		return -1;
	if (if_nametoindex(sw.bridge) == 0 &&
	    ioctl(s, SIOCBRADDBR, sw.bridge) < 0) {
		rd_log("switch", "cannot create bridge %s: %s", sw.bridge,
		       strerror(errno));
		close(s);
		return -1;
	}
	/* Forward the PAE group address so MKA can cross; nft decides. */
	os_snprintf(path, sizeof(path),
		    "/sys/class/net/%s/bridge/group_fwd_mask", sw.bridge);
	if (write_file(path, "8") < 0)
		rd_log("switch", "warning: cannot set group_fwd_mask");
	os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/stp_state",
		    sw.bridge);
	write_file(path, "0");
	/* The switch itself sends nothing on the access segment. */
	os_snprintf(path, sizeof(path),
		    "/proc/sys/net/ipv6/conf/%s/disable_ipv6", sw.bridge);
	write_file(path, "1");
	ifflags_up(s, sw.bridge);
	for (i = 0; i < NPORTS; i++) {
		idx = (int) if_nametoindex(sw.port[i].name);
		if (idx == 0) {
			rd_log("switch", "no interface %s", sw.port[i].name);
			close(s);
			return -1;
		}
		os_snprintf(path, sizeof(path),
			    "/proc/sys/net/ipv6/conf/%s/disable_ipv6",
			    sw.port[i].name);
		write_file(path, "1");
		os_memset(&ifr, 0, sizeof(ifr));
		os_strlcpy(ifr.ifr_name, sw.bridge, IFNAMSIZ);
		ifr.ifr_ifindex = idx;
		if (ioctl(s, SIOCBRADDIF, &ifr) < 0 && errno != EBUSY) {
			rd_log("switch", "cannot add %s to %s: %s",
			       sw.port[i].name, sw.bridge, strerror(errno));
			close(s);
			return -1;
		}
		ifflags_up(s, sw.port[i].name);
	}
	close(s);
	return 0;
}

/* ------------------------------------------------------------ hostapd */

static void on_sta_authorized(void *ctx, const u8 *addr, int authorized,
			      const u8 *p2p_dev_addr, const u8 *ip)
{
	struct port *p = ctx;

	(void) p2p_dev_addr;
	(void) ip;
	if (authorized) {
		p->authorized++;
		if (!p->open && port_open(p, false) == 0) {
			p->open = true;
			rd_log("switch", "port %s authorized (station " MACSTR
			       ") -> open, lease %ds", p->name, MAC2STR(addr),
			       sw.lease);
		} else if (!p->open) {
			rd_log("switch", "port %s authorized but could not be opened",
			       p->name);
		}
	} else {
		if (p->authorized > 0)
			p->authorized--;
		if (p->authorized == 0 && p->open) {
			port_close(p);
			rd_log("switch", "port %s unauthorized (station " MACSTR
			       ") -> closed", p->name, MAC2STR(addr));
		}
	}
}

static void lease_refresh(void *eloop_ctx, void *user_ctx)
{
	int i;

	(void) eloop_ctx;
	(void) user_ctx;
	for (i = 0; i < NPORTS; i++) {
		if (sw.port[i].open && port_open(&sw.port[i], true) != 0) {
			port_close(&sw.port[i]);
			rd_log("switch", "lease refresh failed: %s closed",
			       sw.port[i].name);
		}
	}
	eloop_register_timeout(sw.lease / 3 > 0 ? sw.lease / 3 : 1, 0,
			       lease_refresh, NULL, NULL);
}

static void on_logger(void *ctx, const u8 *addr, unsigned int module,
		      int level, const char *txt, size_t len)
{
	struct hostapd_data *hapd = ctx;

	(void) module;
	(void) len;
	if (level < HOSTAPD_LEVEL_INFO)
		return;
	if (addr)
		rd_log("hostapd", "%s: STA " MACSTR ": %s",
		       hapd && hapd->conf ? hapd->conf->iface : "-",
		       MAC2STR(addr), txt);
	else
		rd_log("hostapd", "%s: %s",
		       hapd && hapd->conf ? hapd->conf->iface : "-", txt);
}

/*
 * Driver initialization for the wired driver: the part of hostapd main.c's
 * (static) hostapd_driver_init that applies to a wired port without MLD.
 */
static int driver_init(struct hostapd_iface *iface)
{
	struct hostapd_data *hapd = iface->bss[0];
	struct wpa_init_params params;
	struct wpa_driver_capa capa;
	size_t i;

	if (!hapd->driver || !hapd->driver->hapd_init) {
		wpa_printf(MSG_ERROR, "No hostapd driver wrapper available");
		return -1;
	}
	os_memset(&params, 0, sizeof(params));
	for (i = 0; wpa_drivers[i]; i++) {
		if (wpa_drivers[i] != hapd->driver)
			continue;
		if (!sw.drv_priv[i] && wpa_drivers[i]->global_init) {
			sw.drv_priv[i] =
				wpa_drivers[i]->global_init(iface->interfaces);
			if (!sw.drv_priv[i])
				return -1;
		}
		params.global_priv = sw.drv_priv[i];
		break;
	}
	params.ifname = hapd->conf->iface;
	params.driver_params = hapd->iconf->driver_params;
	params.use_pae_group_addr = hapd->conf->use_pae_group_addr;
	params.num_bridge = hapd->iface->num_bss;
	params.bridge = os_calloc(hapd->iface->num_bss, sizeof(char *));
	if (!params.bridge)
		return -1;
	params.own_addr = hapd->own_addr;
	hapd->drv_priv = hapd->driver->hapd_init(hapd, &params);
	os_free(params.bridge);
	if (!hapd->drv_priv) {
		wpa_printf(MSG_ERROR, "%s driver initialization failed",
			   hapd->driver->name);
		hapd->driver = NULL;
		return -1;
	}
	if (hapd->driver->get_capa &&
	    hapd->driver->get_capa(hapd->drv_priv, &capa) == 0) {
		iface->drv_flags = capa.flags;
		iface->drv_flags2 = capa.flags2;
	}
	return 0;
}

static struct hostapd_iface * port_iface(struct port *p, const char *tdir,
					 const char *secret)
{
	struct rd_var vars[] = {
		{ "PORT", p->name },
		{ "NAS_ADDR", rd_conf_req("nas_addr") },
		{ "RADIUS_ADDR", rd_conf_req("radius_addr") },
		{ "RADIUS_PORT", rd_conf("radius_port", "1812") },
		{ "RADIUS_SECRET", secret },
	};
	char tpath[512], cpath[64], *text;
	struct hostapd_iface *iface;
	int fd;

	os_snprintf(tpath, sizeof(tpath), "%s/hostapd.conf", tdir);
	text = rd_render_file(tpath, vars, ARRAY_SIZE(vars));
	if (!text)
		return NULL;
	fd = rd_memfd("hostapd.conf", text, cpath, sizeof(cpath));
	rd_wipe(text, os_strlen(text));
	free(text);
	if (fd < 0)
		return NULL;
	iface = hostapd_init(&sw.interfaces, cpath); /* config_read_cb */
	close(fd);
	if (!iface)
		return NULL;
	iface->interfaces = &sw.interfaces;
	iface->bss[0]->sta_authorized_cb = on_sta_authorized;
	iface->bss[0]->sta_authorized_cb_ctx = p;
	return iface;
}

static void handle_term(int sig, void *signal_ctx)
{
	(void) signal_ctx;
	rd_log("switch", "signal %d: stopping", sig);
	eloop_terminate();
}

int main(int argc, char *argv[])
{
	const char *tdir, *log_dir;
	char secret[256], *ruleset;
	size_t i;

	if (argc < 2) {
		fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
		return 2;
	}
	if (rd_conf_load(argv[1], argc - 2, argv + 2) < 0)
		return 2;
	sw.port[0].name = rd_conf_req("port_a");
	sw.port[0].label = "a";
	sw.port[1].name = rd_conf_req("port_b");
	sw.port[1].label = "b";
	sw.bridge = rd_conf("bridge", "br0");
	sw.lease = rd_conf_int("lease", 10);
	if (sw.lease < 3)
		sw.lease = 3;
	tdir = rd_conf_path("template_dir", "config/switch-linux");
	log_dir = rd_conf_path("log_dir", "logs");
	if (rd_log_tee(log_dir, "switch") < 0)
		return 1;
	if (os_program_init())
		return 1;
	wpa_debug_timestamp = 1;
	wpa_debug_level = MSG_INFO; /* never key dumps */

	/* 1. Closed before any port is bridged. */
	sw.nft = nft_ctx_new(NFT_CTX_DEFAULT);
	if (!sw.nft)
		return 1;
	nft_ctx_buffer_output(sw.nft);
	nft_ctx_buffer_error(sw.nft);
	{
		char tpath[512];

		os_snprintf(tpath, sizeof(tpath), "%s/port.nft", tdir);
		ruleset = build_ruleset(tpath);
	}
	if (!ruleset || nft_run(ruleset) != 0) {
		rd_log("switch", "cannot load nft ruleset");
		return 1;
	}
	free(ruleset);
	if (setup_bridge() < 0) {
		close_all_ports();
		return 1;
	}
	rd_log("switch", "bridge %s ports %s %s up; all ports unauthorized; log %s",
	       sw.bridge, sw.port[0].name, sw.port[1].name, rd_log_path());

	/* 2. hostapd library: event loop, drivers, one NAS per port. */
	hostapd_logger_register_cb(on_logger);
	if (eap_server_register_methods() || eloop_init()) {
		rd_log("switch", "hostapd global init failed");
		close_all_ports();
		return 1;
	}
	random_init(NULL);
	eloop_register_signal_terminate(handle_term, NULL);
	for (i = 0; wpa_drivers[i]; i++)
		sw.drv_count++;
	sw.drv_priv = os_calloc(sw.drv_count, sizeof(void *));
	os_memset(&sw.interfaces, 0, sizeof(sw.interfaces));
	sw.interfaces.reload_config = hostapd_reload_config;
	sw.interfaces.config_read_cb = hostapd_config_read;
	sw.interfaces.for_each_interface = hostapd_for_each_interface;
	sw.interfaces.driver_init = driver_init;
	sw.interfaces.global_ctrl_sock = -1;
	sw.interfaces.eloop_initialized = 1;
	dl_list_init(&sw.interfaces.global_ctrl_dst);
#ifdef CONFIG_ETH_P_OUI
	dl_list_init(&sw.interfaces.eth_p_oui);
#endif
	sw.interfaces.iface = os_calloc(NPORTS, sizeof(struct hostapd_iface *));

	if (rd_read_secret(rd_conf_path("secret_file", NULL), secret,
			   sizeof(secret)) < 0) {
		close_all_ports();
		return 1;
	}
	for (i = 0; i < NPORTS; i++) {
		sw.port[i].iface = port_iface(&sw.port[i], tdir, secret);
		if (!sw.port[i].iface)
			break;
		sw.interfaces.iface[sw.interfaces.count++] = sw.port[i].iface;
	}
	rd_wipe(secret, sizeof(secret));
	sw.interfaces.terminate_on_error = sw.interfaces.count;
	sw.exit_code = sw.interfaces.count == NPORTS ? 0 : 1;
	for (i = 0; sw.exit_code == 0 && i < sw.interfaces.count; i++) {
		if (driver_init(sw.interfaces.iface[i]) ||
		    hostapd_setup_interface(sw.interfaces.iface[i]))
			sw.exit_code = 1;
	}
	if (sw.exit_code == 0) {
		eloop_register_timeout(sw.lease / 3 > 0 ? sw.lease / 3 : 1, 0,
				       lease_refresh, NULL, NULL);
		rd_log("switch", "ready: embedded hostapd %s NAS on %s %s (RADIUS %s:%s)",
		       VERSION_STR, sw.port[0].name, sw.port[1].name,
		       rd_conf_req("radius_addr"), rd_conf("radius_port", "1812"));
		eloop_run();
	} else {
		rd_log("switch", "hostapd interface setup failed");
	}

	/* 3. Close every port, then tear hostapd down. */
	close_all_ports();
	rd_log("switch", "ports closed (forward policy drop remains)");
	eloop_cancel_timeout(lease_refresh, NULL, NULL);
	for (i = 0; i < sw.interfaces.count; i++) {
		sw.interfaces.iface[i]->driver_ap_teardown = 0;
		hostapd_interface_deinit_free(sw.interfaces.iface[i]);
	}
	os_free(sw.interfaces.iface);
	for (i = 0; wpa_drivers[i] && sw.drv_priv; i++)
		if (sw.drv_priv[i])
			wpa_drivers[i]->global_deinit(sw.drv_priv[i]);
	os_free(sw.drv_priv);
	random_deinit();
	eloop_destroy();
	eap_server_unregister_methods();
	nft_ctx_free(sw.nft);
	rd_log("switch", "stopped");
	os_program_deinit();
	return sw.exit_code;
}
