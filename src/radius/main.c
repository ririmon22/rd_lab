/**
 * @file    main.c
 * @brief   rd-radius: rd_lab の RADIUS 役割。非対話で動き、状態はログに出す。
 * @details FreeRADIUS 3.2.11 のサーバーをこのプロセスに組み込む。上流の radiusd
 *          ターゲットのオブジェクトから radiusd.o を除いたものをこのファイルとリンク
 *          し、libfreeradius-{server,radius,eap} と rlm_* モジュール（dlopen）は同じ
 *          FreeRADIUS ビルドのものを使う（src/radius/Makefile を参照）。配布物では、
 *          実行ファイルが <prefix>/bin に、ライブラリとモジュールが <prefix>/lib に、
 *          辞書が <prefix>/share/freeradius にあり、既定値は <prefix> から求める。
 *
 *          この main は、radiusd を "-f -l stdout -n radiusd -d RADDB" で起動したとき
 *          の固定の起動手順を行う: tls_global_init、main_config_init、radius_event_init、
 *          modules_init、radius_event_start の後、SIGTERM/SIGINT まで
 *          radius_event_process を回す。EAP-TEAP（外側 TLS の証明書認証）、RADIUS、
 *          暗号処理は FreeRADIUS/OpenSSL が行う。
 *
 *          Verifier（verifier.c、ダミーアテステーション）もこのプロセスに組み込む。
 *          FreeRADIUS のモジュール rlm_rd_attest（lib/ から dlopen）が、TEAP の内側の
 *          仮想サーバーと外側の post-auth から、同じ要求の処理の中で Verifier を呼ぶ。
 *
 *          秘密とサイト固有の値は、ここで設定する $ENV{RD_...} としてだけ静的な raddb
 *          （配布物の raddb/）へ渡す。共有秘密は設定の解析が終わりしだい環境変数から
 *          消す。
 *
 *          使い方: rd-radius CONFIG [KEY=VALUE...]
 *
 * @note    ログと事象ログの文言は試験スクリプトが照合するため、変更しないこと。
 */
/* FreeRADIUS のソースと同じく、ファイルの識別子をインクルードより前に置く。 */
RCSID("rd_lab rd-radius")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>
#include <freeradius-devel/state.h>
#include <freeradius-devel/rad_assert.h>

#include <signal.h>
#include <sys/stat.h>

#include "rd_common.h"
#include "verifier.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** RADIUS の UDP ポート番号の既定値（RFC 2865 の認証ポート）。 */
#define DEFAULT_RADIUS_PORT_TEXT "1812"

/** radius_event_process が SIGHUP を受けたときに返す値（再読み込みの要求）。 */
#define EVENT_PROCESS_HUP 0x80

/** 事象ログ・通常ログのタグ。 */
#define LOG_TAG "radius"

/*============================================================================
 * Public state required by the FreeRADIUS server objects
 *===========================================================================*/

/* サーバーのオブジェクトが radiusd の main ファイルに期待するグローバル変数。 */
char const *radacct_dir = NULL;
char const *radlog_dir = NULL;
bool log_stripped_names;
char const *radiusd_version =
    "FreeRADIUS Version " RADIUSD_VERSION_STRING " (embedded in rd_lab rd-radius)";

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** rd-radius の設定（起動時に決まり、以後変わらない）。パスはすべて絶対パス。 */
struct radius_settings
{
    char const *raddb;   /**< 静的な raddb のディレクトリ */
    char const *run_dir; /**< decisions.log などを置く実行時ディレクトリ */
    char const *log_dir;
    char const *bundle; /**< サーバー証明書・秘密鍵・共有秘密のディレクトリ */
    char const *libdir;      /**< rlm_* モジュールのディレクトリ */
    char const *dictdir;     /**< RADIUS 辞書のディレクトリ */
    char const *listen_addr; /**< 待ち受ける IPv4 アドレス */
    char const *listen_if; /**< listen_addr を持つべき NIC（未設定なら確認しない） */
};

/** サーバーのプロセス ID。fork した子がシグナルを受けたときの判定に使う。 */
static pid_t radius_pid;

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief SIGTERM/SIGINT のハンドラ。サーバーに終了を通知する。
 * @details fork した子プロセスでは、通知せずにそのまま終了する。
 * @param[in] signal_number シグナル番号。
 */
static void on_fatal_signal(int signal_number)
{
    if (getpid() != radius_pid)
    {
        _exit(signal_number);
    }
    radius_signal_self(RADIUS_SIGNAL_SELF_TERM);
}

/**
 * @brief 環境変数を設定する。失敗したらプロセスを終了する。
 * @param[in] name  変数名。
 * @param[in] value 値。
 * @warning 失敗時は標準エラーに出して終了する（終了コード EXIT_FAILURE）。値は出さない。
 */
static void set_env_or_exit(char const *name, char const *value)
{
    if (setenv(name, value, 1) < 0)
    {
        fprintf(stderr, "setenv %s failed\n", name);
        exit(EXIT_FAILURE);
    }
}

/**
 * @brief 設定ファイルと起動引数から rd-radius の設定を読む。
 * @details 必須項目がなければ rd_common がプロセスを終了する（終了コード 2）。
 *          待受の確認は、ログを開いた後に check_listen_address で行う。
 * @param[in]  argc     main の argc（2 以上）。
 * @param[in]  argv     main の argv。
 * @param[out] settings 設定。
 * @retval 0  成功。
 * @retval -1 設定ファイルを読めない、または形式の誤り。
 */
static int load_settings(int argc, char *argv[], struct radius_settings *settings)
{
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return -1;
    }
    settings->raddb = rd_config_get_path("raddb", rd_install_path("raddb"));
    settings->run_dir = rd_config_get_path("run_dir", rd_install_path("var/run"));
    settings->log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    settings->bundle = rd_config_get_path("bundle", NULL);
    settings->libdir = rd_config_get_path("libdir", rd_install_path("lib"));
    settings->dictdir = rd_config_get_path("dictdir", rd_install_path("share/freeradius"));
    return 0;
}

/**
 * @brief 待受アドレスを確かめ、起動時の構成をログに出す。
 * @param[in,out] settings 設定。listen_addr と listen_if を設定する。
 * @retval 0  問題なし。
 * @retval -1 listen_addr が listen_if に付いていない（ログに出す）。
 */
static int check_listen_address(struct radius_settings *settings)
{
    settings->listen_addr = rd_config_get_required("listen_addr");
    settings->listen_if = rd_config_get("listen_if", NULL);
    if (settings->listen_if != NULL && *settings->listen_if != '\0' &&
        rd_interface_has_ipv4(settings->listen_if, settings->listen_addr) != 1)
    {
        rd_log(LOG_TAG, "listen_addr %s is not assigned to listen_if %s", settings->listen_addr,
               settings->listen_if);
        return -1;
    }
    rd_log(LOG_TAG, "listen %s%s%s; NAS %s; libdir %s; dictdir %s; raddb %s", settings->listen_addr,
           settings->listen_if != NULL ? " on " : "",
           settings->listen_if != NULL ? settings->listen_if : "",
           rd_config_get_required("nas_addr"), settings->libdir, settings->dictdir,
           settings->raddb);
    return 0;
}

/**
 * @brief 静的な raddb が $ENV{...} で参照するサイト固有値と共有秘密を環境変数に置く。
 * @details 共有秘密のバッファは環境変数に写した後に消去する。環境変数の
 *          RD_RADIUS_SECRET は、設定の解析が終わったら start_radius_server が消す。
 * @param[in] settings 設定。
 * @retval 0  成功。
 * @retval -1 共有秘密を読めない。
 */
static int export_site_environment(const struct radius_settings *settings)
{
    char path[PATH_MAX];
    char secret[256];

    snprintf(path, sizeof(path), "%s/radius.secret", settings->bundle);
    if (rd_read_secret_file(path, secret, sizeof(secret)) < 0)
    {
        return -1;
    }
    set_env_or_exit("RD_RADDB", settings->raddb);
    set_env_or_exit("RD_RUN_DIR", settings->run_dir);
    set_env_or_exit("RD_RADIUS_BUNDLE", settings->bundle);
    set_env_or_exit("RD_RADIUS_LIBDIR", settings->libdir);
    set_env_or_exit("RD_RADIUS_LISTEN_ADDR", settings->listen_addr);
    set_env_or_exit("RD_RADIUS_PORT", rd_config_get("port", DEFAULT_RADIUS_PORT_TEXT));
    set_env_or_exit("RD_NAS_ADDR", rd_config_get_required("nas_addr"));
    set_env_or_exit("RD_RADIUS_SECRET", secret);
    rd_secure_wipe(secret, sizeof(secret));
    return 0;
}

/**
 * @brief radiusd -f -l stdout -n radiusd -d RADDB と同等の初期化を行い、待受を始める。
 * @details 手順と順序は上流 radiusd の main に合わせる。共有秘密の環境変数は、
 *          設定の解析（main_config_init）の成否にかかわらず直後に消す。
 * @param[in]  autofree talloc の親コンテキスト。
 * @param[in]  settings 設定。
 * @param[out] state    FreeRADIUS の状態表（終了時に fr_state_delete で解放する）。
 * @retval 0  成功（イベントループを回せる）。
 * @retval -1 失敗（FreeRADIUS がログに出す）。
 */
static int start_radius_server(TALLOC_CTX *autofree, const struct radius_settings *settings,
                               fr_state_t **state)
{
    bool spawn_flag = true;

    rad_debug_lvl = 0;
    set_radius_dir(autofree, settings->raddb);
    memset(&main_config, 0, sizeof(main_config));
    main_config.myip.af = AF_UNSPEC;
    main_config.name = "radiusd";
    main_config.daemonize = false;
    main_config.dictionary_dir = talloc_typed_strdup(autofree, settings->dictdir);
    fr_log_fp = stdout; /* stdout はプロセス内の tee: 端末とファイルへ出る */
    default_log.dst = L_DST_STDOUT;
    default_log.fd = STDOUT_FILENO;

    if (fr_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0)
    {
        fr_perror("rd-radius");
        return -1;
    }
    if (rad_check_lib_magic(RADIUSD_MAGIC_NUMBER) < 0)
    {
        return -1;
    }
#ifdef HAVE_OPENSSL_CRYPTO_H
    if (ssl_check_consistency() < 0)
    {
        return -1;
    }
#endif
    talloc_disable_null_tracking();
    fr_store_debug_state();
#ifdef HAVE_OPENSSL_CRYPTO_H
    if (tls_global_init(spawn_flag, false) < 0)
    {
        return -1;
    }
#endif
    INFO("rd-radius: %s, raddb %s, log %s", radiusd_version, settings->raddb, rd_log_file_path());
    if (main_config_init() < 0)
    {
        unsetenv("RD_RADIUS_SECRET");
        return -1;
    }
    /* クライアント定義に取り込み済み。環境変数にはもう不要。 */
    unsetenv("RD_RADIUS_SECRET");
#if defined(HAVE_OPENSSL_CRYPTO_H) && defined(ENABLE_OPENSSL_VERSION_CHECK)
    if (tls_global_version_check(main_config.allow_vulnerable_openssl) < 0)
    {
        return -1;
    }
#endif
    fr_talloc_fault_setup();

    radius_pid = getpid();
    if (!radius_event_init(autofree))
    {
        return -1;
    }
    if (modules_init(main_config.config) < 0)
    {
        return -1;
    }
    if (radlog_init(&default_log, false) < 0)
    {
        ERROR("%s", fr_strerror());
        return -1;
    }
    event_loop_started = true;
    radius_event_start(main_config.config, spawn_flag);
    signal(SIGPIPE, SIG_IGN);
    if (fr_set_signal(SIGTERM, on_fatal_signal) < 0 || fr_set_signal(SIGINT, on_fatal_signal) < 0)
    {
        ERROR("%s", fr_strerror());
        return -1;
    }
    signal(SIGHUP, SIG_IGN); /* 再読み込みはしない: 設定変更は再起動で行う */
#ifdef WITH_STATS
    radius_stats_init(0);
#endif
    fr_strerror();
    *state = fr_state_init(NULL);
    return 0;
}

/**
 * @brief SIGTERM/SIGINT までイベントループを回す。
 * @return プロセスの終了コード（EXIT_SUCCESS または内部エラーで EXIT_FAILURE）。
 */
static int run_event_loop(void)
{
    int status;

    while ((status = radius_event_process()) == EVENT_PROCESS_HUP)
    {
        /* HUP は無視する。再読み込みするものはない。 */
    }
    if (status < 0)
    {
        ERROR("Exiting due to internal error: %s", fr_strerror());
        return EXIT_FAILURE;
    }
    INFO("Exiting normally");
    return EXIT_SUCCESS;
}

/**
 * @brief Verifier の監視スレッドを止め、サーバーの資源を上流 radiusd の終了手順と同じ順で
 *        解放する。
 * @param[in] autofree talloc の親コンテキスト。
 * @param[in] state    FreeRADIUS の状態表。
 */
static void shutdown_radius_server(TALLOC_CTX *autofree, fr_state_t *state)
{
    signal(SIGTERM, SIG_IGN);
    rd_verifier_stop();
    radius_event_free();
    modules_free();
    xlat_free();
    fr_state_delete(state);
    main_config_free();
#ifdef HAVE_OPENSSL_CRYPTO_H
    tls_global_cleanup();
#endif
    talloc_free(autofree);
}

/*============================================================================
 * Public functions
 *===========================================================================*/

/**
 * @brief rd-radius のエントリポイント。
 * @param[in] argc 引数の数。
 * @param[in] argv `CONFIG [KEY=VALUE...]`。
 * @retval 0 正常終了。
 * @retval 1 起動の失敗、または内部エラーによる終了（EXIT_FAILURE）。
 * @retval 2 使い方・設定の誤り。
 */
int main(int argc, char *argv[])
{
    struct radius_settings settings;
    fr_state_t *state;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (load_settings(argc, argv, &settings) < 0)
    {
        return 2;
    }
    if (rd_make_private_directories(settings.run_dir) < 0)
    {
        fprintf(stderr, "cannot create %s\n", settings.run_dir);
        return 1;
    }
    if (rd_log_start_tee(settings.log_dir, LOG_TAG) < 0)
    {
        return 1;
    }

    /*
     * rlm_* は配布物の libdir からだけ読む。FreeRADIUS は FR_LIBRARY_PATH を
     * libdir より優先するので、外から渡された値は消しておく。
     */
    unsetenv("FR_LIBRARY_PATH");
    if (check_listen_address(&settings) < 0)
    {
        return 1;
    }
    if (export_site_environment(&settings) < 0)
    {
        return 1;
    }
    /* Verifier（ダミーアテステーション）: 期待値の登録と証拠の期限。 */
    if (rd_verifier_start(
            rd_config_get_path("attest_registry", rd_install_path("etc/attest-registry.conf")),
            settings.run_dir,
            rd_config_get_int("attest_timeout", RD_VERIFIER_DEFAULT_TIMEOUT_S)) < 0)
    {
        rd_log(LOG_TAG, "verifier: cannot start (attest_registry)");
        return 1;
    }

    TALLOC_CTX *autofree = talloc_init("main");

    if (start_radius_server(autofree, &settings, &state) < 0)
    {
        return EXIT_FAILURE;
    }
    rd_event(LOG_TAG, "RADIUS 稼働", settings.listen_addr, "待受開始",
             "判定は %s/decisions.log に 1 行ずつ残す", settings.run_dir);

    int exit_code = run_event_loop();

    shutdown_radius_server(autofree, state);
    rd_log(LOG_TAG, "stopped (status %d)", exit_code);
    rd_event(LOG_TAG, "RADIUS 稼働", settings.listen_addr, "停止",
             "終了コード %d。停止中の新規認証は Switch の再送と端末のタイムアウトで記録される",
             exit_code);
    rd_log_close();
    return exit_code;
}
