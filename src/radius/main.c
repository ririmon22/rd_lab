/*
 * rd-radius: rd_lab の RADIUS 役割。非対話で動き、状態はログに出す。
 *
 * FreeRADIUS 3.2.11 のサーバーをこのプロセスに組み込む。上流の radiusd
 * ターゲットのオブジェクトから radiusd.o を除いたものをこのファイルとリンク
 * し、libfreeradius-{server,radius,eap} と rlm_* モジュール（dlopen）は同じ
 * FreeRADIUS ビルドのものを使う（src/radius/Makefile を参照）。配布物では、
 * 実行ファイルが <prefix>/bin に、ライブラリとモジュールが <prefix>/lib に、
 * 辞書が <prefix>/share/freeradius にあり、既定値は <prefix> から求める。この main は、
 * radiusd を "-f -l stdout -n radiusd -d RADDB" で起動したときの固定の起動
 * 手順を行う: tls_global_init、main_config_init、radius_event_init、
 * modules_init、radius_event_start の後、SIGTERM/SIGINT まで
 * radius_event_process を回す。EAP-TLS、RADIUS、暗号処理は
 * FreeRADIUS/OpenSSL が行う。
 *
 * 秘密とサイト固有の値は、ここで設定する $ENV{RD_...} としてだけ静的な raddb
 * （配布物の raddb/）へ渡す。共有秘密は設定の解析が終わりしだい環境変数から
 * 消す。
 *
 * 使い方: rd-radius CONFIG [KEY=VALUE...]
 */
RCSID("rd_lab rd-radius")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>
#include <freeradius-devel/state.h>
#include <freeradius-devel/rad_assert.h>

#include <sys/stat.h>
#include <signal.h>

#include "rd_common.h"

/* サーバーのオブジェクトが radiusd の main ファイルに期待するグローバル変数。 */
char const *radacct_dir = NULL;
char const *radlog_dir = NULL;
bool log_stripped_names;
char const *radiusd_version =
    "FreeRADIUS Version " RADIUSD_VERSION_STRING " (embedded in rd_lab rd-radius)";

static pid_t radius_pid;

static void sig_fatal(int sig)
{
    if (getpid() != radius_pid)
    {
        _exit(sig);
    }
    radius_signal_self(RADIUS_SIGNAL_SELF_TERM);
}

static void set_env(char const *name, char const *value)
{
    if (setenv(name, value, 1) < 0)
    {
        fprintf(stderr, "setenv %s failed\n", name);
        exit(EXIT_FAILURE);
    }
}

int main(int argc, char *argv[])
{
    TALLOC_CTX *autofree;
    fr_state_t *state;
    char secret[256];
    char const *raddb, *run_dir, *log_dir, *bundle, *libdir, *dictdir;
    char const *listen_addr, *listen_if;
    int status, rcode = EXIT_SUCCESS;
    bool spawn_flag = true;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return 2;
    }
    raddb = rd_config_get_path("raddb", rd_install_path("raddb"));
    run_dir = rd_config_get_path("run_dir", rd_install_path("var/run"));
    log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    bundle = rd_config_get_path("bundle", NULL);
    libdir = rd_config_get_path("libdir", rd_install_path("lib"));
    dictdir = rd_config_get_path("dictdir", rd_install_path("share/freeradius"));
    if (rd_make_private_directories(run_dir) < 0)
    {
        fprintf(stderr, "cannot create %s\n", run_dir);
        return 1;
    }
    if (rd_log_start_tee(log_dir, "radius") < 0)
    {
        return 1;
    }

    /*
     * rlm_* は配布物の libdir からだけ読む。FreeRADIUS は FR_LIBRARY_PATH を
     * libdir より優先するので、外から渡された値は消しておく。
     */
    unsetenv("FR_LIBRARY_PATH");
    listen_addr = rd_config_get_required("listen_addr");
    listen_if = rd_config_get("listen_if", NULL);
    if (listen_if && *listen_if && rd_interface_has_ipv4(listen_if, listen_addr) != 1)
    {
        rd_log("radius", "listen_addr %s is not assigned to listen_if %s", listen_addr, listen_if);
        return 1;
    }
    rd_log("radius", "listen %s%s%s; NAS %s; libdir %s; dictdir %s; raddb %s", listen_addr,
           listen_if ? " on " : "", listen_if ? listen_if : "", rd_config_get_required("nas_addr"),
           libdir, dictdir, raddb);

    /* 静的な raddb 用のサイト固有値（$ENV{...}）。 */
    {
        char path[PATH_MAX];

        snprintf(path, sizeof(path), "%s/radius.secret", bundle);
        if (rd_read_secret_file(path, secret, sizeof(secret)) < 0)
        {
            return 1;
        }
    }
    set_env("RD_RADDB", raddb);
    set_env("RD_RUN_DIR", run_dir);
    set_env("RD_RADIUS_BUNDLE", bundle);
    set_env("RD_RADIUS_LIBDIR", libdir);
    set_env("RD_RADIUS_LISTEN_ADDR", listen_addr);
    set_env("RD_RADIUS_PORT", rd_config_get("port", "1812"));
    set_env("RD_NAS_ADDR", rd_config_get_required("nas_addr"));
    set_env("RD_RADIUS_SECRET", secret);
    rd_secure_wipe(secret, sizeof(secret));

    /* radiusd -f -l stdout -n radiusd -d RADDB と同等の初期化 */
    autofree = talloc_init("main");
    rad_debug_lvl = 0;
    set_radius_dir(autofree, raddb);
    memset(&main_config, 0, sizeof(main_config));
    main_config.myip.af = AF_UNSPEC;
    main_config.name = "radiusd";
    main_config.daemonize = false;
    main_config.dictionary_dir = talloc_typed_strdup(autofree, dictdir);
    fr_log_fp = stdout; /* stdout はプロセス内の tee: 端末とファイルへ出る */
    default_log.dst = L_DST_STDOUT;
    default_log.fd = STDOUT_FILENO;

    if (fr_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0)
    {
        fr_perror("rd-radius");
        return EXIT_FAILURE;
    }
    if (rad_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0)
    {
        return EXIT_FAILURE;
    }
#ifdef HAVE_OPENSSL_CRYPTO_H
    if (ssl_check_consistency() < 0)
    {
        return EXIT_FAILURE;
    }
#endif
    talloc_disable_null_tracking();
    fr_store_debug_state();
#ifdef HAVE_OPENSSL_CRYPTO_H
    if (tls_global_init(spawn_flag, false) < 0)
    {
        return EXIT_FAILURE;
    }
#endif
    INFO("rd-radius: %s, raddb %s, log %s", radiusd_version, raddb, rd_log_file_path());
    if (main_config_init() < 0)
    {
        unsetenv("RD_RADIUS_SECRET");
        return EXIT_FAILURE;
    }
    /* クライアント定義に取り込み済み。環境変数にはもう不要。 */
    unsetenv("RD_RADIUS_SECRET");
#if defined(HAVE_OPENSSL_CRYPTO_H) && defined(ENABLE_OPENSSL_VERSION_CHECK)
    if (tls_global_version_check(main_config.allow_vulnerable_openssl) < 0)
    {
        return EXIT_FAILURE;
    }
#endif
    fr_talloc_fault_setup();

    radius_pid = getpid();
    if (!radius_event_init(autofree))
    {
        return EXIT_FAILURE;
    }
    if (modules_init(main_config.config) < 0)
    {
        return EXIT_FAILURE;
    }
    if (radlog_init(&default_log, false) < 0)
    {
        ERROR("%s", fr_strerror());
        return EXIT_FAILURE;
    }
    event_loop_started = true;
    radius_event_start(main_config.config, spawn_flag);
    signal(SIGPIPE, SIG_IGN);
    if (fr_set_signal(SIGTERM, sig_fatal) < 0 || fr_set_signal(SIGINT, sig_fatal) < 0)
    {
        ERROR("%s", fr_strerror());
        return EXIT_FAILURE;
    }
    signal(SIGHUP, SIG_IGN); /* 再読み込みはしない: 設定変更は再起動で行う */
#ifdef WITH_STATS
    radius_stats_init(0);
#endif
    fr_strerror();
    state = fr_state_init(NULL);
    rd_event("radius", "RADIUS 稼働", listen_addr, "待受開始",
             "判定は %s/decisions.log に 1 行ずつ残す", run_dir);

    while ((status = radius_event_process()) == 0x80)
    {
        /* HUP は無視する。再読み込みするものはない。 */
    }
    if (status < 0)
    {
        ERROR("Exiting due to internal error: %s", fr_strerror());
        rcode = EXIT_FAILURE;
    }
    else
    {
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
    rd_event("radius", "RADIUS 稼働", listen_addr, "停止",
             "終了コード %d。停止中の新規認証は Switch の再送と端末のタイムアウトで記録される",
             rcode);
    rd_log_close();
    return rcode;
}
