/*
 * rd-radius: RADIUS role of rd_lab. Non-interactive; state goes to the log.
 *
 * Embeds the FreeRADIUS 3.2.11 server in this process: the objects of the
 * upstream radiusd target except radiusd.o are linked with this file, and
 * libfreeradius-{server,radius,eap} plus the rlm_* modules (dlopen) come from
 * the same FreeRADIUS build (see radius/build.mk). This main performs the
 * fixed start-up radiusd would do for "-f -l stdout -n radiusd -d RADDB":
 * tls_global_init, main_config_init, radius_event_init, modules_init,
 * radius_event_start, then radius_event_process until SIGTERM/SIGINT.
 * EAP-TLS, RADIUS and cryptography are FreeRADIUS/OpenSSL.
 *
 * Secrets and site parameters reach the static raddb (config/radius) only as
 * $ENV{RD_...} values set here; the shared secret is removed from the
 * environment as soon as the configuration has been parsed.
 *
 * usage: rd-radius CONFIG [KEY=VALUE...]
 */
RCSID("rd_lab rd-radius")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>
#include <freeradius-devel/state.h>
#include <freeradius-devel/rad_assert.h>

#include <sys/stat.h>
#include <signal.h>

#include "rd_common.h"

/* Globals that the server objects expect from the radiusd main file. */
char const *radacct_dir = NULL;
char const *radlog_dir = NULL;
bool log_stripped_names;
char const *radiusd_version = "FreeRADIUS Version " RADIUSD_VERSION_STRING
	" (embedded in rd_lab rd-radius)";

static pid_t radius_pid;

static void sig_fatal(int sig)
{
	if (getpid() != radius_pid)
		_exit(sig);
	radius_signal_self(RADIUS_SIGNAL_SELF_TERM);
}

static void set_env(char const *name, char const *value)
{
	if (setenv(name, value, 1) < 0) {
		fprintf(stderr, "setenv %s failed\n", name);
		exit(EXIT_FAILURE);
	}
}

int main(int argc, char *argv[])
{
	TALLOC_CTX *autofree;
	fr_state_t *state;
	char secret[256];
	char const *raddb, *run_dir, *log_dir, *bundle;
	int status, rcode = EXIT_SUCCESS;
	bool spawn_flag = true;

	if (argc < 2) {
		fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
		return 2;
	}
	if (rd_conf_load(argv[1], argc - 2, argv + 2) < 0)
		return 2;
	raddb = rd_conf_path("raddb", "config/radius");
	run_dir = rd_conf_path("run_dir", "run/radius");
	log_dir = rd_conf_path("log_dir", "logs");
	bundle = rd_conf_path("bundle", "secrets/radius");
	if (rd_mkdir_private(run_dir) < 0) {
		fprintf(stderr, "cannot create %s\n", run_dir);
		return 1;
	}
	if (rd_log_tee(log_dir, "radius") < 0)
		return 1;

	/* Site parameters for the static raddb ($ENV{...}). */
	{
		char path[PATH_MAX];

		snprintf(path, sizeof(path), "%s/radius.secret", bundle);
		if (rd_read_secret(path, secret, sizeof(secret)) < 0)
			return 1;
	}
	set_env("RD_RADDB", raddb);
	set_env("RD_RUN_DIR", run_dir);
	set_env("RD_RADIUS_BUNDLE", bundle);
	set_env("RD_RADIUS_LIBDIR", rd_conf_path("libdir", NULL));
	set_env("RD_RADIUS_LISTEN_ADDR", rd_conf_req("listen_addr"));
	set_env("RD_RADIUS_PORT", rd_conf("port", "1812"));
	set_env("RD_NAS_ADDR", rd_conf_req("nas_addr"));
	set_env("RD_RADIUS_SECRET", secret);
	rd_wipe(secret, sizeof(secret));

	/* Equivalent of: radiusd -f -l stdout -n radiusd -d RADDB */
	autofree = talloc_init("main");
	rad_debug_lvl = 0;
	set_radius_dir(autofree, raddb);
	memset(&main_config, 0, sizeof(main_config));
	main_config.myip.af = AF_UNSPEC;
	main_config.name = "radiusd";
	main_config.daemonize = false;
	main_config.dictionary_dir = talloc_typed_strdup(autofree,
		rd_conf_path("dictdir", NULL));
	fr_log_fp = stdout; /* stdout is the in-process tee: terminal + file */
	default_log.dst = L_DST_STDOUT;
	default_log.fd = STDOUT_FILENO;

	if (fr_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0) {
		fr_perror("rd-radius");
		return EXIT_FAILURE;
	}
	if (rad_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0)
		return EXIT_FAILURE;
#ifdef HAVE_OPENSSL_CRYPTO_H
	if (ssl_check_consistency() < 0)
		return EXIT_FAILURE;
#endif
	talloc_disable_null_tracking();
	fr_store_debug_state();
#ifdef HAVE_OPENSSL_CRYPTO_H
	if (tls_global_init(spawn_flag, false) < 0)
		return EXIT_FAILURE;
#endif
	INFO("rd-radius: %s, raddb %s, log %s", radiusd_version, raddb,
	     rd_log_path());
	if (main_config_init() < 0) {
		unsetenv("RD_RADIUS_SECRET");
		return EXIT_FAILURE;
	}
	/* Parsed into the client definition; not needed in the environment. */
	unsetenv("RD_RADIUS_SECRET");
#if defined(HAVE_OPENSSL_CRYPTO_H) && defined(ENABLE_OPENSSL_VERSION_CHECK)
	if (tls_global_version_check(main_config.allow_vulnerable_openssl) < 0)
		return EXIT_FAILURE;
#endif
	fr_talloc_fault_setup();

	radius_pid = getpid();
	if (!radius_event_init(autofree))
		return EXIT_FAILURE;
	if (modules_init(main_config.config) < 0)
		return EXIT_FAILURE;
	if (radlog_init(&default_log, false) < 0) {
		ERROR("%s", fr_strerror());
		return EXIT_FAILURE;
	}
	event_loop_started = true;
	radius_event_start(main_config.config, spawn_flag);
	signal(SIGPIPE, SIG_IGN);
	if (fr_set_signal(SIGTERM, sig_fatal) < 0 ||
	    fr_set_signal(SIGINT, sig_fatal) < 0) {
		ERROR("%s", fr_strerror());
		return EXIT_FAILURE;
	}
	signal(SIGHUP, SIG_IGN); /* no reload: restart to change configuration */
#ifdef WITH_STATS
	radius_stats_init(0);
#endif
	fr_strerror();
	state = fr_state_init(NULL);

	while ((status = radius_event_process()) == 0x80) {
		/* HUP is ignored; nothing to reload. */
	}
	if (status < 0) {
		ERROR("Exiting due to internal error: %s", fr_strerror());
		rcode = EXIT_FAILURE;
	} else {
		INFO("Exiting normally");
	}
	signal(SIGTERM, SIG_IGN);
	radius_event_free();
	modules_free();
	xlat_free();
	fr_state_delete(state);
	main_config_free();
#ifdef HAVE_OPENSSL_CRYPTO_H
	tls_global_cleanup();
#endif
	talloc_free(autofree);
	rd_log("radius", "stopped (status %d)", rcode);
	rd_log_close();
	return rcode;
}
