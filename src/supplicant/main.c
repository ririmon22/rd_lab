/**
 * @file    main.c
 * @brief   rd-supplicant: rd_lab の端末 A/B（IEEE 802.1X サプリカントと MKA の KaY）。
 * @details wpa_supplicant 2.12 をこのプロセスに組み込む（main.o を除いたオブジェクトを
 *          リンクする。src/supplicant/Makefile を参照）。2 つの wpa_supplicant
 *          インターフェースが 1 つの wpa_global と 1 つの eloop を共有する。
 *          - "auth": wired ドライバ。アクセスポート上の IEEE 802.1X EAP-TEAP（RFC 7170）。
 *                    同じ外側 EAP セッションの中で、TLS トンネルの確立と証明書認証
 *                    （クライアント証明書、TLS 1.2）→ トンネル内の内側 EAP 方式
 *                    RDATTEST（attest_peer.c。ダミーアテステーション）→ 最終の EAP
 *                    判定、の順に進む。
 *          - "kay":  macsec_linux ドライバ。事前共有 CAK/CKN による標準 MKA。
 *                    自端末の最終 EAP 成功後にだけ追加する。
 *
 *          TEAP、MKA と暗号処理はすべて wpa_supplicant/OpenSSL が行い、MACsec の
 *          データ保護は Linux カーネルが行う。rd_lab が足すのは内側方式 RDATTEST と
 *          ダミーの証拠生成処理（evidence_dummy.c）だけ。本ファイルの責務は、手順の
 *          制御（接続、KaY の起動、切断）、状態の判定と表示、試験判定用の事象ログと
 *          接続時間の計測（単調時計）に限る。wpa_ctrl も外部コマンドも使わない。
 *
 *          操作者向けのインターフェースは対話メニュー（標準入力）だけ:
 *            1 接続、2 状態、3 切断（EAPOL-Logoff）、4 再接続、0 終了
 *
 *          端末 A と B は同じ実行ファイルで、機体ごとの設定（identity、access_if、
 *          macsec_addr、bundle）と証明書・秘密鍵・CAK/CKN で役割が決まる。
 *
 *          使い方: rd-supplicant CONFIG [KEY=VALUE...]
 *
 * @note    すべての処理は wpa_supplicant の eloop（単一スレッド）から呼ばれる。
 *          ログと事象ログの文言は試験スクリプトが照合するため、変更しないこと。
 */

/* wpa_supplicant のソースは includes.h を最初に読む前提で書かれている。 */
#include "includes.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <inttypes.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>

#include "common.h"
#include "common/version.h"
#include "eloop.h"
#include "list.h"
#include "wpa_supplicant_i.h"
#include "eapol_supp/eapol_supp_sm.h"
#include "pae/ieee802_1x_kay.h"
#include "pae/ieee802_1x_kay_i.h"

#include "attest_peer.h"
#include "rd_attest_proto.h"
#include "rd_common.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** 周期処理（認証の進行確認、MKA の観測、状態の更新）の間隔（マイクロ秒）。 */
#define TICK_INTERVAL_US 200000

/** auth_timeout の既定値（秒）。EAP がこの時間内に成功しなければ認証を止める。 */
#define DEFAULT_AUTH_TIMEOUT_S 30

/** eapol_start_period の既定値と最小値（秒）。EAPOL-Start の再送間隔。 */
#define DEFAULT_EAPOL_START_PERIOD_S 5
#define MIN_EAPOL_START_PERIOD_S 1

/** MKA の対向待ちを「タイムアウト」として記録するまでの秒数（記録だけで、動作は変えない）。 */
#define MKA_REPORT_AFTER_S 60

/** macsec_addr にプレフィックス長がないときに使う値。 */
#define DEFAULT_IPV4_PREFIX_LENGTH 24

/** CAK・CKN の 16 進文字数の範囲（CAK は 128 ビットまたは 256 ビット）。 */
#define CAK_HEX_MIN_LENGTH 32
#define CAK_HEX_MAX_LENGTH 64
#define CKN_HEX_MIN_LENGTH 2
#define CKN_HEX_MAX_LENGTH 64

/** wpa_supplicant が wpa_msg で通知する EAP の事象（ctrl_iface の事象と同じ文字列）。 */
#define EVENT_EAP_METHOD "CTRL-EVENT-EAP-METHOD "
#define EVENT_EAP_STARTED "CTRL-EVENT-EAP-STARTED"
#define EVENT_EAP_SUCCESS "CTRL-EVENT-EAP-SUCCESS"
#define EVENT_EAP_FAILURE "CTRL-EVENT-EAP-FAILURE"
#define EVENT_EAP_TLS_CERT_ERROR "CTRL-EVENT-EAP-TLS-CERT-ERROR "
#define EVENT_EAP_STATUS "CTRL-EVENT-EAP-STATUS "

/** OSS ログで受信 MKPDU の ICV 検証失敗を示す行（CAK の不一致の手がかり）。 */
#define OSS_LOG_ICV_MISMATCH "Computed ICV is not equal to Received ICV"

/** CTRL-EVENT-EAP-METHOD の本文で TEAP の選択を示す文字列。 */
#define EAP_METHOD_TEAP_MARK "(TEAP)"

/** 事象ログに出す nonce の先頭のバイト数（秘密ではないが、全体は出さない）。 */
#define NONCE_HINT_BYTES 8

/** 起動ごとの試行 ID の識別子（16 進 6 桁）の範囲。 */
#define BOOT_TAG_MASK 0xffffff

/** 事象ログの段階名（ダミーアテステーション）。 */
#define STAGE_ATTESTATION "アテステーション（ダミー）"

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** EAP-TEAP の外側 TLS で端末がサーバー証明書を検証した結果（この接続の中で最後のもの）。 */
enum server_cert_result
{
    SERVER_CERT_NOT_REACHED, /**< 検証まで進んでいない */
    SERVER_CERT_FAILED,      /**< 検証に失敗した */
    SERVER_CERT_VERIFIED     /**< 検証に成功した */
};

/** 切断の方法。 */
enum disconnect_mode
{
    DISCONNECT_STOP,  /**< EAPOL-Logoff を送らずに止める（終了・タイムアウト） */
    DISCONNECT_LOGOFF /**< EAPOL-Logoff を送ってから止める（メニュー 3・4） */
};

/** KaY の主参加者（principal participant）の MKA・SA の要約。 */
struct mka_sa_summary
{
    bool principal;               /**< 主参加者がいる */
    unsigned int live_peers;      /**< Live Peer の数 */
    unsigned int potential_peers; /**< Potential Peer の数 */
    unsigned int tx_sa_enabled;   /**< 使用中で送信が有効な送信 SA の数 */
    unsigned int rx_sa_enabled;   /**< 使用中で受信が有効な受信 SA の数 */
    bool key_server;              /**< 自身が Key Server */
};

/**
 * @brief 1 回の接続の時間計測。
 * @details 値は単調時計 rd_monotonic_time_us() のマイクロ秒で、0 は未記録。同じ機体の中の
 *          差だけを使う（機体をまたぐ対応付けは試行 ID と事象ログの実時刻で行う）。
 */
struct connection_timing
{
    int64_t connect_us;  /**< 接続操作（メニュー 1） */
    int64_t method_us;   /**< TEAP の選択（CTRL-EVENT-EAP-METHOD） */
    int64_t nonce_us;    /**< トンネル内で nonce を受信 */
    int64_t evidence_us; /**< 証拠を送信（送らなかった場合は 0） */
    int64_t generation_us; /**< ダミー証拠の生成時間（区間の長さ。時刻ではない） */
    int64_t result_us; /**< 最終 EAP 結果（EAP-Success / EAP-Failure） */
    int64_t kay_us;    /**< KaY の起動 */
    int64_t sa_us;     /**< 送受信 SA の成立 */
    bool logged;       /**< この接続の計測行を出力済み */
};

/** 端末プロセスの状態。所有者は本ファイルだけで、eloop のスレッドからだけ触る。 */
struct supplicant_state
{
    struct wpa_global *global;
    struct wpa_supplicant *auth; /**< 有線 EAP-TEAP 用インターフェース（未接続なら NULL） */
    struct wpa_supplicant *kay; /**< macsec_linux の KaY 用インターフェース（未起動なら NULL） */

    /* 設定（起動時に決まり、以後変わらない） */
    const char *identity;
    const char *ifname;      /**< アクセスポートの NIC */
    const char *macsec_addr; /**< a.b.c.d/プレフィックス長 */
    const char *bundle;      /**< 証明書・秘密鍵・CAK/CKN のディレクトリ */
    const char *template_dir;
    const char *server_name; /**< 期待する RADIUS サーバー名 */
    int auth_timeout_s;
    int eapol_start_period_s;

    /* 接続の進行 */
    bool eap_success_seen;            /**< 現在の EAP 交換で EAP-Success を受けた */
    struct os_reltime connect_time;   /**< 接続を始めた時刻（auth_timeout の起点） */
    struct os_reltime kay_start_time; /**< KaY を起動した時刻（MKA の記録の起点） */
    bool mka_timeout_logged;          /**< MKA のタイムアウトを記録済み */
    char state[40];                   /**< 最後に記録した接続状態 */
    struct mka_sa_summary last_reported_sa; /**< 最後に事象ログへ出した MKA・SA */

    /* 表示・記録 */
    char tag[32]; /**< rd_log のタグ */
    bool menu_enabled;
    /* 事象ログ（rd_event）用。秘密の値は持たない。 */
    char event_target[64];     /**< <identity>/<アクセス NIC の MAC> */
    unsigned int eap_starts;   /**< この接続で EAP を始めた回数 */
    unsigned int eap_failures; /**< この接続で EAP-Failure を受けた回数 */
    char oss_log_path[600];    /**< OSS（wpa_supplicant）のログファイル */
    enum server_cert_result server_cert;
    char eap_failure_reason[400]; /**< 最後に取得できた EAP-TEAP の失敗理由 */

    /* アテステーション（ダミー）と時間計測 */
    struct rd_attest_peer_ops attest;               /**< 内側方式の設定と通知先 */
    uint8_t measurement[RD_ATTEST_MEASUREMENT_LEN]; /**< 試験用の計測値（秘密ではない） */
    char trial_id[RD_ATTEST_TRIAL_MAX]; /**< <identity>-<起動ごとの 6 桁>-<回数> */
    char boot_tag[8];                   /**< 起動ごとの識別子（16 進 6 桁） */
    unsigned int trial_count;           /**< この起動での接続操作の回数 */
    char nonce_hint[20]; /**< nonce の先頭 NONCE_HINT_BYTES バイト（16 進。秘密ではない） */
    struct l2_packet_data *muted_l2; /**< no_response の故障注入で外した L2 送信 */
    struct connection_timing timing;
};

static struct supplicant_state supplicant;

/*============================================================================
 * Private functions: ネットワークインターフェース
 *===========================================================================*/

/**
 * @brief 事象ログの対象 `<identity>/<アクセス NIC の MAC>` を作る。
 * @details MAC を取得できない場合は `<identity>/<NIC 名>` にする。
 * @post supplicant.event_target を設定する。
 */
static void build_event_target(void)
{
    struct ifreq ifr;
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, supplicant.ifname, IFNAMSIZ);
    if (sock >= 0 && ioctl(sock, SIOCGIFHWADDR, &ifr) == 0)
    {
        const unsigned char *mac = (const unsigned char *)ifr.ifr_hwaddr.sa_data;

        os_snprintf(supplicant.event_target, sizeof(supplicant.event_target),
                    "%s/%02x:%02x:%02x:%02x:%02x:%02x", supplicant.identity, mac[0], mac[1], mac[2],
                    mac[3], mac[4], mac[5]);
    }
    else
    {
        os_snprintf(supplicant.event_target, sizeof(supplicant.event_target), "%s/%s",
                    supplicant.identity, supplicant.ifname);
    }
    if (sock >= 0)
    {
        close(sock);
    }
}

/**
 * @brief ネットワークインターフェースを up にする。
 * @param[in] ifname インターフェース名。
 * @retval 0  成功。
 * @retval -1 失敗。
 */
static int bring_interface_up(const char *ifname)
{
    struct ifreq ifr;
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    int result = -1;

    if (sock < 0)
    {
        return -1;
    }
    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
    if (ioctl(sock, SIOCGIFFLAGS, &ifr) == 0)
    {
        ifr.ifr_flags |= IFF_UP;
        result = ioctl(sock, SIOCSIFFLAGS, &ifr);
    }
    close(sock);
    return result;
}

/**
 * @brief KaY がアクセスポート上に作った MACsec インターフェースを探す。
 * @details /sys/class/net で、下位がアクセスポートで DEVTYPE=macsec のものを探す。
 * @param[out] name      見つかったインターフェース名。見つからなければ変更しない。
 * @param[in]  name_size name の容量（バイト）。
 * @retval true  見つかった。
 * @retval false 見つからない。
 */
static bool find_kay_macsec_interface(char *name, size_t name_size)
{
    DIR *net_dir = opendir("/sys/class/net");
    const struct dirent *entry;
    char path[300];
    char line[128];
    bool found = false;

    if (net_dir == NULL)
    {
        return false;
    }
    while (!found && (entry = readdir(net_dir)) != NULL)
    {
        if (entry->d_name[0] == '.')
        {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/net/%s/lower_%s", entry->d_name,
                 supplicant.ifname);
        if (access(path, F_OK) != 0)
        {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/net/%s/uevent", entry->d_name);

        FILE *uevent = fopen(path, "r");

        if (uevent == NULL)
        {
            continue;
        }
        while (fgets(line, sizeof(line), uevent) != NULL)
        {
            if (os_strcmp(line, "DEVTYPE=macsec\n") == 0)
            {
                os_strlcpy(name, entry->d_name, name_size);
                found = true;
            }
        }
        fclose(uevent);
    }
    closedir(net_dir);
    return found;
}

/**
 * @brief `a.b.c.d/プレフィックス長` を IPv4 アドレスとプレフィックス長に分ける。
 * @param[in]  text          macsec_addr の値。
 * @param[out] address       IPv4 アドレス。
 * @param[out] prefix_length プレフィックス長。`/` がなければ DEFAULT_IPV4_PREFIX_LENGTH。
 * @retval true  アドレスが正しく、プレフィックス長が 1〜32。
 * @retval false それ以外。
 * @note プレフィックス長は atoi で読む（数字の後ろの文字は無視される）。既存の挙動を保つ。
 */
static bool parse_ipv4_with_prefix(const char *text, struct in_addr *address, int *prefix_length)
{
    char address_text[64];

    os_strlcpy(address_text, text, sizeof(address_text));

    char *slash = os_strchr(address_text, '/');

    *prefix_length = slash != NULL ? atoi(slash + 1) : DEFAULT_IPV4_PREFIX_LENGTH;
    if (slash != NULL)
    {
        *slash = '\0';
    }
    return inet_pton(AF_INET, address_text, address) == 1 && *prefix_length >= 1 &&
           *prefix_length <= 32;
}

/**
 * @brief プレフィックス長（1〜32）をネットマスク（ネットワークバイト順）にする。
 * @param[in] prefix_length プレフィックス長。1〜32。
 * @return ネットマスク。
 */
static uint32_t prefix_length_to_netmask(int prefix_length)
{
    /* 32 ビットのシフトは未定義動作なので、/32 は別に扱う。 */
    if (prefix_length == 32)
    {
        return htonl(0xffffffffU);
    }
    return htonl(~((1U << (32 - prefix_length)) - 1));
}

/**
 * @brief 設定された IPv4 試験用アドレスを MACsec インターフェースに付与し続ける。
 * @details KaY は SA ができるたびに MACsec インターフェースを作り直しうるため、周期処理
 *          から呼び、アドレスがなければ付け直す。付けたときだけログを出す。
 *          MACsec インターフェースがない、設定のアドレスが不正なら何もしない。
 */
static void ensure_macsec_interface_address(void)
{
    char macsec_ifname[IFNAMSIZ];
    struct in_addr wanted;
    int prefix_length;

    if (!find_kay_macsec_interface(macsec_ifname, sizeof(macsec_ifname)))
    {
        return;
    }
    if (!parse_ipv4_with_prefix(supplicant.macsec_addr, &wanted, &prefix_length))
    {
        return;
    }

    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (sock < 0)
    {
        return;
    }

    struct ifreq ifr;
    struct sockaddr_in *ifr_address = (struct sockaddr_in *)&ifr.ifr_addr;

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, macsec_ifname, IFNAMSIZ);
    if (ioctl(sock, SIOCGIFADDR, &ifr) == 0 && ifr_address->sin_addr.s_addr == wanted.s_addr)
    {
        close(sock);
        return;
    }

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, macsec_ifname, IFNAMSIZ);
    ifr_address->sin_family = AF_INET;
    ifr_address->sin_addr = wanted;
    if (ioctl(sock, SIOCSIFADDR, &ifr) != 0)
    {
        close(sock);
        return;
    }
    ifr_address->sin_addr.s_addr = prefix_length_to_netmask(prefix_length);
    ioctl(sock, SIOCSIFNETMASK, &ifr);
    close(sock);
    bring_interface_up(macsec_ifname);
    rd_log(supplicant.tag, "%s created by KaY; address %s set", macsec_ifname,
           supplicant.macsec_addr);
}

/*============================================================================
 * Private functions: アテステーション（ダミー）と時間計測
 *===========================================================================*/

/**
 * @brief 2 つの単調時計の値の差をミリ秒で返す。
 * @retval -1.0 どちらかが未記録（0）。
 */
static double elapsed_ms(int64_t from_us, int64_t to_us)
{
    return (from_us != 0 && to_us != 0) ? (double)(to_us - from_us) / 1000.0 : -1.0;
}

/**
 * @brief 接続 1 回分の時間計測を 1 行の事象ログにまとめる（同じ機体の単調時計の差）。
 * @details 接続ごとに 1 回だけ出す。接続操作をしていなければ何もしない。
 * @param[in] outcome 事象ログの結果欄（接続完了、失敗の種類）。
 */
static void log_connection_timing(const char *outcome)
{
    const struct connection_timing *timing = &supplicant.timing;

    if (timing->logged || timing->connect_us == 0)
    {
        return;
    }
    supplicant.timing.logged = true;
    rd_event(
        supplicant.tag, "計測", supplicant.event_target, outcome,
        "試行=%s 単調時計 ms: 接続操作→TEAP選択=%.1f TEAP選択→nonce受信=%.1f"
        "（証明書認証とトンネル内 Identity の往復を含む） ダミー証拠生成=%.3f "
        "nonce受信→証拠送信=%.3f 証拠送信→最終EAP結果=%.1f 最終EAP成功→KaY起動=%.1f "
        "KaY起動→SA成立=%.1f 接続操作→SA成立=%.1f mono_us: connect=%" PRId64 " method=%" PRId64
        " nonce=%" PRId64 " evidence=%" PRId64 " result=%" PRId64 " kay=%" PRId64 " sa=%" PRId64,
        supplicant.trial_id, elapsed_ms(timing->connect_us, timing->method_us),
        elapsed_ms(timing->method_us, timing->nonce_us), (double)timing->generation_us / 1000.0,
        elapsed_ms(timing->nonce_us, timing->evidence_us),
        elapsed_ms(timing->evidence_us, timing->result_us),
        elapsed_ms(timing->result_us, timing->kay_us), elapsed_ms(timing->kay_us, timing->sa_us),
        elapsed_ms(timing->connect_us, timing->sa_us), timing->connect_us, timing->method_us,
        timing->nonce_us, timing->evidence_us, timing->result_us, timing->kay_us, timing->sa_us);
}

/**
 * @brief 新しい接続操作の試行 ID を作り、時間計測を初期化する。
 * @post supplicant.trial_id と supplicant.timing を設定する。
 */
static void start_connection_trial(void)
{
    supplicant.trial_count++;
    os_snprintf(supplicant.trial_id, sizeof(supplicant.trial_id), "%s-%s-%u", supplicant.identity,
                supplicant.boot_tag, supplicant.trial_count);
    os_memset(&supplicant.timing, 0, sizeof(supplicant.timing));
    supplicant.timing.connect_us = rd_monotonic_time_us();
    supplicant.nonce_hint[0] = '\0';
}

/**
 * @brief 内側方式の問い合わせ: 現在の試行 ID（証拠の TRIAL に入れる）。
 */
static const char *current_trial_id(void)
{
    return supplicant.trial_id;
}

/**
 * @brief 内側方式の通知: トンネル内で CHALLENGE（nonce）を受信した。
 */
static void on_attest_challenge(const uint8_t *nonce, size_t nonce_len, const uint8_t *session_id,
                                int64_t received_us)
{
    (void)session_id;
    supplicant.timing.nonce_us = received_us;
    for (size_t i = 0; i < nonce_len && i < NONCE_HINT_BYTES; i++)
    {
        os_snprintf(supplicant.nonce_hint + 2 * i, 3, "%02x", nonce[i]);
    }
    rd_event(supplicant.tag, STAGE_ATTESTATION, supplicant.event_target, "nonce受信",
             "試行=%s nonce=%s…（%zu バイト）。TLS トンネルと証明書認証の後、トンネル内で受信。"
             "TEAP 選択からの経過 %.1f ms（単調時計）",
             supplicant.trial_id, supplicant.nonce_hint, nonce_len,
             elapsed_ms(supplicant.timing.method_us, received_us));
}

/**
 * @brief 内側方式の通知: 証拠を送った、または送らなかった。
 * @details 送らなかった場合は送信時刻を残さない（計測の区間を -1 にする）。
 */
static void on_attest_evidence(bool sent, int64_t generation_us, int64_t sent_us,
                               const char *reason)
{
    supplicant.timing.evidence_us = sent ? sent_us : 0;
    supplicant.timing.generation_us = sent ? generation_us : 0;
    if (sent)
    {
        rd_event(supplicant.tag, STAGE_ATTESTATION, supplicant.event_target, "証拠送信",
                 "試行=%s 生成処理=%s 形式=ダミー 生成時間=%" PRId64
                 " µs（ダミーの処理時間で、TPM の時間ではない） nonce=%s… 故障注入=%s",
                 supplicant.trial_id, supplicant.attest.producer->name, generation_us,
                 supplicant.nonce_hint, rd_attest_fault_name(supplicant.attest.fault));
    }
    else
    {
        rd_event(supplicant.tag, STAGE_ATTESTATION, supplicant.event_target, "証拠なし",
                 "試行=%s %s", supplicant.trial_id, reason ? reason : "-");
    }
}

/**
 * @brief 試験用（no_response）: 自端末の EAPOL 送信を止める。切断時に戻す。
 * @details auth インターフェースの L2 送信を一時的に外す（解放はしない）。
 */
static void mute_eapol_transmit(void)
{
    if (supplicant.auth != NULL && supplicant.auth->l2 != NULL && supplicant.muted_l2 == NULL)
    {
        supplicant.muted_l2 = supplicant.auth->l2;
        supplicant.auth->l2 = NULL;
        rd_log(supplicant.tag, "test fault no_response: EAPOL transmission muted until disconnect");
    }
}

/**
 * @brief mute_eapol_transmit で外した L2 送信を戻す（インターフェースの削除の前に呼ぶ）。
 */
static void unmute_eapol_transmit(void)
{
    if (supplicant.auth != NULL && supplicant.muted_l2 != NULL)
    {
        supplicant.auth->l2 = supplicant.muted_l2;
        supplicant.muted_l2 = NULL;
    }
}

/*============================================================================
 * Private functions: 状態の判定
 *===========================================================================*/

/**
 * @brief サーバー証明書の検証結果を事象ログ用の語で返す。
 * @param[in] result 検証結果。
 * @return 「成功」「失敗」「未到達」のいずれか。
 */
static const char *server_cert_label(enum server_cert_result result)
{
    switch (result)
    {
    case SERVER_CERT_VERIFIED:
        return "成功";
    case SERVER_CERT_FAILED:
        return "失敗";
    case SERVER_CERT_NOT_REACHED:
    default:
        return "未到達";
    }
}

/**
 * @brief 現在のセッションの最終 EAP 成功（ポートの Authorized）を判定する。
 * @details EAP-Success イベントを受け、EAPOL 状態機械が失敗しておらず、
 *          wpa_supplicant が COMPLETED に達していること。eapol_flags=0 の有線
 *          802.1X では、COMPLETED にはサプリカントポートの Authorized
 *          （SUPP_PAE AUTHENTICATED）と同時に入る。
 * @retval true  Authorized。
 * @retval false 未接続、または未成功。
 */
static bool is_port_authorized(void)
{
    if (supplicant.auth == NULL || supplicant.auth->eapol == NULL)
    {
        return false;
    }
    return supplicant.eap_success_seen && supplicant.auth->wpa_state == WPA_COMPLETED &&
           !eapol_sm_failed(supplicant.auth->eapol);
}

/**
 * @brief 認証の状態を 1 行に要約する（状態表示用）。
 * @param[out] summary      要約の書き込み先。未接続なら空文字列。
 * @param[in]  summary_size summary の容量（バイト）。
 */
static void format_auth_summary(char *summary, size_t summary_size)
{
    summary[0] = '\0';
    if (supplicant.auth == NULL || supplicant.auth->eapol == NULL)
    {
        return;
    }

    const char *method = eapol_sm_get_method_name(supplicant.auth->eapol);

    os_snprintf(summary, summary_size,
                "wpa_state=%s eap_success_event=%s eapol_failed=%s method=%s port=%s",
                wpa_supplicant_state_txt(supplicant.auth->wpa_state),
                supplicant.eap_success_seen ? "yes" : "no",
                eapol_sm_failed(supplicant.auth->eapol) ? "yes" : "no",
                method != NULL ? method : "-",
                is_port_authorized() ? "Authorized" : "Unauthorized");
}

/**
 * @brief KaY の主参加者の MKA・SA の状態を集める。
 * @details KaY の内部構造（ieee802_1x_kay_i.h）を読むだけで、変更しない。
 *          使用中かつ有効な SA だけを数える。
 * @return 要約。KaY が動いていなければすべて 0。
 */
static struct mka_sa_summary collect_mka_sa_summary(void)
{
    struct mka_sa_summary summary = {0};
    struct ieee802_1x_kay *kay = supplicant.kay != NULL ? supplicant.kay->kay : NULL;
    struct ieee802_1x_mka_participant *participant;

    if (kay == NULL)
    {
        return summary;
    }
    dl_list_for_each(participant, &kay->participant_list, struct ieee802_1x_mka_participant, list)
    {
        struct transmit_sa *tx_sa;
        struct receive_sc *rx_sc;
        struct receive_sa *rx_sa;

        if (!participant->principal)
        {
            continue;
        }
        summary.principal = true;
        summary.key_server = participant->is_key_server;
        summary.live_peers = dl_list_len(&participant->live_peers);
        summary.potential_peers = dl_list_len(&participant->potential_peers);
        if (participant->txsc != NULL)
        {
            dl_list_for_each(tx_sa, &participant->txsc->sa_list, struct transmit_sa, list)
            {
                if (tx_sa->in_use && tx_sa->enable_transmit)
                {
                    summary.tx_sa_enabled++;
                }
            }
        }
        dl_list_for_each(rx_sc, &participant->rxsc_list, struct receive_sc, list)
        {
            dl_list_for_each(rx_sa, &rx_sc->sa_list, struct receive_sa, list)
            {
                if (rx_sa->in_use && rx_sa->enable_receive)
                {
                    summary.rx_sa_enabled++;
                }
            }
        }
    }
    return summary;
}

/**
 * @brief ファイルのうち needle を含む行の数を数える。
 * @param[in] path   ファイルのパス。
 * @param[in] needle 探す文字列。
 * @return 行数。ファイルを読めなければ -1。
 */
static int count_lines_containing(const char *path, const char *needle)
{
    char line[1024];
    int count = 0;
    FILE *file = fopen(path, "r");

    if (file == NULL)
    {
        return -1;
    }
    while (fgets(line, sizeof(line), file) != NULL)
    {
        if (os_strstr(line, needle) != NULL)
        {
            count++;
        }
    }
    fclose(file);
    return count;
}

/**
 * @brief MKA・SA の要約が前回の記録から変わったかを判定する。
 * @param[in] current 今回の要約。
 * @param[in] last    前回記録した要約。
 * @retval true 事象ログに出す項目（principal 以外）のいずれかが変わった。
 */
static bool mka_sa_summary_changed(const struct mka_sa_summary *current,
                                   const struct mka_sa_summary *last)
{
    return current->live_peers != last->live_peers ||
           current->potential_peers != last->potential_peers ||
           current->key_server != last->key_server ||
           current->tx_sa_enabled != last->tx_sa_enabled ||
           current->rx_sa_enabled != last->rx_sa_enabled;
}

/**
 * @brief MKA・SA の変化を事象ログの「結果」の語に分類する。
 * @param[in] current 今回の要約。
 * @param[in] last    前回記録した要約。
 * @return 結果の語。
 */
static const char *classify_mka_sa_change(const struct mka_sa_summary *current,
                                          const struct mka_sa_summary *last)
{
    if (current->tx_sa_enabled > 0 && current->rx_sa_enabled > 0)
    {
        return "送受信SA有効";
    }
    if (current->live_peers > 0)
    {
        return "対向確認済み・SA待ち";
    }
    if (last->tx_sa_enabled > 0 || last->rx_sa_enabled > 0 || last->live_peers > 0)
    {
        return "対向喪失";
    }
    return "対向未確認";
}

/**
 * @brief MKA・SA を観測し、変化と対向待ちのタイムアウトを事象ログに出す。
 * @details フレームごとではなく、状態が変わったときだけ出す。KaY の起動から
 *          MKA_REPORT_AFTER_S 秒たっても送受信 SA がなければ 1 回だけタイムアウトを
 *          記録する。記録だけで、MKA の動作（対向待ち）は変えない。
 */
static void observe_mka_progress(void)
{
    struct mka_sa_summary current = collect_mka_sa_summary();
    const struct mka_sa_summary *last = &supplicant.last_reported_sa;

    if (supplicant.kay == NULL)
    {
        return;
    }
    if (mka_sa_summary_changed(&current, last))
    {
        rd_event(supplicant.tag, "MKA/SA", supplicant.event_target,
                 classify_mka_sa_change(&current, last),
                 "live=%u potential=%u key_server=%s tx_sa=%u rx_sa=%u"
                 "（前: live=%u tx_sa=%u rx_sa=%u）",
                 current.live_peers, current.potential_peers, current.key_server ? "yes" : "no",
                 current.tx_sa_enabled, current.rx_sa_enabled, last->live_peers,
                 last->tx_sa_enabled, last->rx_sa_enabled);
        supplicant.last_reported_sa = current;
    }
    if (current.tx_sa_enabled > 0 && current.rx_sa_enabled > 0)
    {
        if (supplicant.timing.sa_us == 0)
        {
            supplicant.timing.sa_us = rd_monotonic_time_us();
            log_connection_timing("接続完了（SA成立）");
        }
        supplicant.mka_timeout_logged = false;
        return;
    }

    struct os_reltime now;

    os_get_reltime(&now);
    if (supplicant.mka_timeout_logged ||
        !os_reltime_expired(&now, &supplicant.kay_start_time, MKA_REPORT_AFTER_S))
    {
        return;
    }
    supplicant.mka_timeout_logged = true;
    rd_event(supplicant.tag, "MKA", supplicant.event_target, "タイムアウト",
             "KaY 起動から %d 秒、送受信 SA 未成立（動作は続ける）。"
             "観測: live=%u potential=%u key_server=%s tx_sa=%u rx_sa=%u、"
             "OSS ログ（このプロセス全体）の ICV 不一致（受信 MKPDU の ICV 検証失敗）%d 件。"
             "ICV 不一致は CAK の不一致を示す。0 件で対向がいなければ、"
             "CKN の不一致か対向の MKPDU 未着（OSS ログには出ない）",
             MKA_REPORT_AFTER_S, current.live_peers, current.potential_peers,
             current.key_server ? "yes" : "no", current.tx_sa_enabled, current.rx_sa_enabled,
             count_lines_containing(supplicant.oss_log_path, OSS_LOG_ICV_MISMATCH));
}

/**
 * @brief 現在の接続状態を判定する。
 * @return "disconnected"、"authenticating"、"authenticated-waiting-mka"、"sa-ready"
 *         のいずれか（試験と状態表示で使う語）。
 */
static const char *derive_connection_state(void)
{
    if (supplicant.auth == NULL)
    {
        return "disconnected";
    }
    if (!is_port_authorized())
    {
        return "authenticating";
    }

    struct mka_sa_summary sa = collect_mka_sa_summary();

    if (supplicant.kay != NULL && sa.tx_sa_enabled > 0 && sa.rx_sa_enabled > 0)
    {
        return "sa-ready";
    }
    return "authenticated-waiting-mka";
}

/**
 * @brief 接続状態を判定し直し、変わっていれば記録する。
 * @post supplicant.state を更新する。
 */
static void update_connection_state(void)
{
    const char *state = derive_connection_state();

    if (os_strcmp(state, supplicant.state) != 0)
    {
        rd_log(supplicant.tag, "state: %s -> %s", supplicant.state, state);
        os_strlcpy(supplicant.state, state, sizeof(supplicant.state));
    }
}

/*============================================================================
 * Private functions: 接続・KaY・切断
 *===========================================================================*/

/**
 * @brief テンプレートから設定を作り、wpa_supplicant のインターフェースを追加する。
 * @details 設定は秘密を含みうるので、memfd に置いてパスで渡し、ディスクには書かない。
 *          展開した文字列は渡した後に消去する。
 * @param[in] driver        wpa_supplicant のドライバ名。
 * @param[in] template_name テンプレートのファイル名（template_dir の下）。
 * @param[in] vars          置換変数。
 * @param[in] var_count     vars の要素数。
 * @return 追加したインターフェース。失敗時は NULL。
 */
static struct wpa_supplicant *add_wpa_interface(const char *driver, const char *template_name,
                                                const struct rd_template_var *vars,
                                                size_t var_count)
{
    char template_path[512];
    char config_path[64];

    os_snprintf(template_path, sizeof(template_path), "%s/%s", supplicant.template_dir,
                template_name);

    char *config_text = rd_render_template_file(template_path, vars, var_count);

    if (config_text == NULL)
    {
        return NULL;
    }

    int config_fd =
        rd_create_memfd_file(template_name, config_text, config_path, sizeof(config_path));

    rd_secure_wipe(config_text, os_strlen(config_text));
    free(config_text);
    if (config_fd < 0)
    {
        return NULL;
    }

    struct wpa_interface iface;

    os_memset(&iface, 0, sizeof(iface));
    iface.driver = driver;
    iface.ifname = supplicant.ifname;
    iface.confname = config_path;

    struct wpa_supplicant *wpa_s = wpa_supplicant_add_iface(supplicant.global, &iface, NULL);

    close(config_fd); /* 解析済み。設定はディスクに一度も書かれない */
    return wpa_s;
}

/**
 * @brief アクセスポートで EAP-TEAP を始める（メニュー 1）。
 * @details 試行 ID と時間計測、この接続の記録（EAP の回数、証明書検証の結果、失敗理由）を
 *          初期化してから auth インターフェースを追加する。既に接続中なら何もしない。
 *          設定 teap_compat（空または freeradius）をテンプレートに渡す。
 */
static void connect_access_port(void)
{
    char ca_cert_path[300];
    char client_cert_path[300];
    char private_key_path[300];
    char teap_compat_option[64];
    const struct rd_template_var vars[] = {
        {"IDENTITY", supplicant.identity},
        {"CA_CERT", ca_cert_path},
        {"CLIENT_CERT", client_cert_path},
        {"PRIVATE_KEY", private_key_path},
        {"RADIUS_SERVER_NAME", supplicant.server_name},
        {"TEAP_COMPAT", teap_compat_option},
    };
    const char *teap_compat = rd_config_get("teap_compat", "");

    if (supplicant.auth != NULL)
    {
        rd_log(supplicant.tag, "connect: already started (state %s)", supplicant.state);
        return;
    }
    os_snprintf(ca_cert_path, sizeof(ca_cert_path), "%s/ca.pem", supplicant.bundle);
    os_snprintf(client_cert_path, sizeof(client_cert_path), "%s/client.pem", supplicant.bundle);
    os_snprintf(private_key_path, sizeof(private_key_path), "%s/client.key", supplicant.bundle);
    if (teap_compat[0] != '\0' && os_strcmp(teap_compat, "freeradius") != 0)
    {
        rd_log(supplicant.tag, "connect: teap_compat must be empty or freeradius");
        return;
    }
    os_snprintf(teap_compat_option, sizeof(teap_compat_option), "%s%s",
                teap_compat[0] != '\0' ? " teap_compat=" : "", teap_compat);
    bring_interface_up(supplicant.ifname);
    supplicant.eap_success_seen = false;
    os_get_reltime(&supplicant.connect_time);
    start_connection_trial();
    supplicant.eap_starts = 0;
    supplicant.eap_failures = 0;
    supplicant.server_cert = SERVER_CERT_NOT_REACHED;
    supplicant.eap_failure_reason[0] = '\0';
    supplicant.auth = add_wpa_interface("wired", "auth.conf", vars, ARRAY_SIZE(vars));
    if (supplicant.auth == NULL)
    {
        rd_log(supplicant.tag, "connect: failed to start EAP-TEAP interface");
        rd_event(supplicant.tag, "接続", supplicant.event_target, "失敗",
                 "EAP-TEAP インターフェースを起動できない（OSS ログを参照）");
        return;
    }
    /*
     * EAPOL-Start の再送（IEEE 802.1X の startPeriod/maxStart を EAPOL 状態
     * 機械の API で設定する）。Logoff の直後は Authenticator が前のセッション
     * を片付けている途中で（hostapd は数秒後に端末の情報を消す）、最初の Start
     * を捨てることがある。既定の 30 秒ではなく auth_timeout 内に再送すること
     * で再接続が成立する。
     */
    eapol_sm_configure(supplicant.auth->eapol, -1, -1, supplicant.eapol_start_period_s,
                       supplicant.auth_timeout_s / supplicant.eapol_start_period_s + 1);
    rd_log(supplicant.tag,
           "connect: EAP-TEAP (inner %s, dummy attestation) on %s as %s (server name %s) trial %s",
           RD_ATTEST_METHOD_NAME, supplicant.ifname, supplicant.identity, supplicant.server_name,
           supplicant.trial_id);
    rd_event(supplicant.tag, "接続", supplicant.event_target, "開始",
             "試行=%s EAP-TEAP を開始（証明書認証の後、トンネル内でダミーアテステーション。"
             "Identity=%s、期待するサーバー名=%s、期限 %d 秒、故障注入=%s） mono_us=%" PRId64,
             supplicant.trial_id, supplicant.identity, supplicant.server_name,
             supplicant.auth_timeout_s, rd_attest_fault_name(supplicant.attest.fault),
             supplicant.timing.connect_us);
    update_connection_state();
}

/**
 * @brief 事前共有の CAK/CKN で KaY（MKA）を起動する。
 * @details 自端末の最終 EAP 成功を確認した後にだけ呼ぶ。CAK/CKN の値はログに出さない。
 * @pre supplicant.kay == NULL。
 * @note CKN のバッファは消去していない（既存の挙動。docs/refactoring-report.md を参照）。
 */
static void start_kay(void)
{
    char path[300];
    char cak[128];
    char ckn[128];
    const struct rd_template_var vars[] = {
        {"MKA_CAK", cak},
        {"MKA_CKN", ckn},
    };

    os_snprintf(path, sizeof(path), "%s/mka.cak", supplicant.bundle);
    if (rd_read_secret_file(path, cak, sizeof(cak)) < 0 ||
        !rd_is_hex_string(cak, CAK_HEX_MIN_LENGTH, CAK_HEX_MAX_LENGTH))
    {
        rd_log(supplicant.tag, "KaY not started: invalid CAK file");
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始失敗",
                 "CAK ファイルを読めない、または形式が不正（値は出力しない）");
        rd_secure_wipe(cak, sizeof(cak));
        return;
    }
    os_snprintf(path, sizeof(path), "%s/mka.ckn", supplicant.bundle);
    if (rd_read_secret_file(path, ckn, sizeof(ckn)) < 0 ||
        !rd_is_hex_string(ckn, CKN_HEX_MIN_LENGTH, CKN_HEX_MAX_LENGTH))
    {
        rd_log(supplicant.tag, "KaY not started: invalid CKN file");
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始失敗",
                 "CKN ファイルを読めない、または形式が不正（値は出力しない）");
        rd_secure_wipe(cak, sizeof(cak));
        return;
    }
    supplicant.kay = add_wpa_interface("macsec_linux", "kay.conf", vars, ARRAY_SIZE(vars));
    rd_secure_wipe(cak, sizeof(cak));
    if (supplicant.kay == NULL)
    {
        rd_log(supplicant.tag, "KaY failed to start");
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始失敗",
                 "KaY インターフェースを起動できない（OSS ログを参照）");
        return;
    }
    rd_log(supplicant.tag, "KaY started (standard MKA, pre-shared CKN); peer wait is left to MKA");
    os_get_reltime(&supplicant.kay_start_time);
    supplicant.timing.kay_us = rd_monotonic_time_us();
    supplicant.mka_timeout_logged = false;
    os_memset(&supplicant.last_reported_sa, 0, sizeof(supplicant.last_reported_sa));
    rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始",
             "自端末の最終 EAP 成功の後に KaY を起動（事前共有 CAK/CKN。値は出力しない）");
}

/**
 * @brief wpa_supplicant のインターフェースを削除する。
 * @param[in,out] wpa_s 削除するインターフェースへのポインタ。削除後は NULL にする。
 *                      既に NULL なら何もしない。
 */
static void remove_wpa_interface(struct wpa_supplicant **wpa_s)
{
    if (*wpa_s != NULL)
    {
        wpa_supplicant_remove_iface(supplicant.global, *wpa_s, 0);
        *wpa_s = NULL;
    }
}

/**
 * @brief 認証と KaY を止める（メニュー 3・4・0、認証タイムアウト、シグナル）。
 * @details DISCONNECT_LOGOFF なら先に EAPOL-Logoff を送る（no_response の故障注入で
 *          EAPOL 送信を止めている間は送られない）。止めていた L2 送信は auth
 *          インターフェースの削除の前に戻す。KaY を止めると wpa_supplicant が MACsec
 *          インターフェースを撤去する。
 * @param[in] mode   切断の方法。
 * @param[in] reason 事象ログに出す切断の理由。
 */
static void disconnect_access_port(enum disconnect_mode mode, const char *reason)
{
    const bool send_logoff = mode == DISCONNECT_LOGOFF;
    const struct mka_sa_summary sa = collect_mka_sa_summary();
    char macsec_ifname[IFNAMSIZ];

    if (supplicant.auth == NULL && supplicant.kay == NULL)
    {
        rd_log(supplicant.tag, "disconnect: not connected");
        return;
    }
    if (send_logoff && supplicant.auth != NULL && supplicant.auth->eapol != NULL)
    {
        /* 制御コマンド LOGOFF と同じ呼び出し。同期的に送信される。 */
        eapol_sm_notify_logoff(supplicant.auth->eapol, true);
        rd_log(supplicant.tag, "disconnect: EAPOL-Logoff sent");
    }
    unmute_eapol_transmit();
    if (supplicant.kay != NULL)
    {
        remove_wpa_interface(&supplicant.kay);
        rd_log(supplicant.tag, "KaY stopped; macsec interface %s",
               find_kay_macsec_interface(macsec_ifname, sizeof(macsec_ifname)) ? "still present"
                                                                               : "removed");
    }
    remove_wpa_interface(&supplicant.auth);
    rd_log(supplicant.tag, "%s complete; authentication stopped",
           send_logoff ? "disconnect" : "stop");
    rd_event(supplicant.tag, "切断", supplicant.event_target,
             send_logoff ? "EAPOL-Logoff送信" : "停止",
             "%s。直前の状態=%s、tx_sa=%u rx_sa=%u。KaY と MACsec IF を撤去", reason,
             supplicant.state, sa.tx_sa_enabled, sa.rx_sa_enabled);
    os_memset(&supplicant.last_reported_sa, 0, sizeof(supplicant.last_reported_sa));
    update_connection_state();
}

/**
 * @brief 状態を標準出力に表示する（メニュー 2）。
 * @details 試験スクリプトが `status: state=` と `  macsec_if=` の行を読む。
 */
static void print_status(void)
{
    static const char *const validate_frames_names[] = {"disabled", "checked", "strict"};
    char auth_summary[600];
    char macsec_ifname[IFNAMSIZ];
    const struct mka_sa_summary sa = collect_mka_sa_summary();
    const struct ieee802_1x_kay *kay = supplicant.kay != NULL ? supplicant.kay->kay : NULL;

    update_connection_state();
    format_auth_summary(auth_summary, sizeof(auth_summary));
    printf("status: state=%s\n", supplicant.state);
    printf("  auth: %s\n", supplicant.auth != NULL ? auth_summary : "stopped");
    if (supplicant.kay != NULL)
    {
        printf("  kay: running principal=%s live_peers=%u key_server=%s tx_sa_on=%u "
               "rx_sa_on=%u\n",
               sa.principal ? "yes" : "no", sa.live_peers, sa.key_server ? "yes" : "no",
               sa.tx_sa_enabled, sa.rx_sa_enabled);
    }
    else
    {
        printf("  kay: stopped\n");
    }
    if (kay != NULL)
    {
        printf("  kay policy: protect=%s encrypt=%s validate=%s replay=%s window=%u\n",
               kay->macsec_protect ? "on" : "off", kay->macsec_encrypt ? "on" : "off",
               (unsigned)kay->macsec_validate < ARRAY_SIZE(validate_frames_names)
                   ? validate_frames_names[kay->macsec_validate]
                   : "?",
               kay->macsec_replay_protect ? "on" : "off", kay->macsec_replay_window);
    }
    printf("  macsec_if=%s\n", find_kay_macsec_interface(macsec_ifname, sizeof(macsec_ifname))
                                   ? macsec_ifname
                                   : "none");
    fflush(stdout);
}

/*============================================================================
 * Private functions: wpa_supplicant の事象
 *===========================================================================*/

/**
 * @brief text が prefix で始まるかを判定する。
 * @param[in] text   判定する文字列。
 * @param[in] prefix 接頭辞。
 * @retval true 始まる。
 */
static bool starts_with(const char *text, const char *prefix)
{
    return os_strncmp(text, prefix, os_strlen(prefix)) == 0;
}

/**
 * @brief [from, to) を destination に写す（容量を超える分は切り詰める）。
 * @param[out] destination      書き込み先（NUL 終端）。
 * @param[in]  destination_size destination の容量（バイト）。1 以上。
 * @param[in]  from             写す範囲の先頭。
 * @param[in]  to               写す範囲の終端（含まない）。from 以上。
 */
static void copy_substring(char *destination, size_t destination_size, const char *from,
                           const char *to)
{
    size_t length = (size_t)(to - from);

    if (length >= destination_size)
    {
        length = destination_size - 1;
    }
    os_memcpy(destination, from, length);
    destination[length] = '\0';
}

/**
 * @brief `status='S' parameter='P'` から S と P を取り出す。
 * @param[in]  text           事象の本文。
 * @param[out] status         S（見つからなければ空文字列）。
 * @param[in]  status_size    status の容量（バイト）。
 * @param[out] parameter      P（見つからなければ空文字列）。P は最後の `'` までとする。
 * @param[in]  parameter_size parameter の容量（バイト）。
 */
static void parse_eap_status(const char *text, char *status, size_t status_size, char *parameter,
                             size_t parameter_size)
{
    static const char status_key[] = "status='";
    static const char parameter_key[] = "parameter='";
    const char *value_start;
    const char *value_end;

    status[0] = '\0';
    parameter[0] = '\0';
    value_start = os_strstr(text, status_key);
    if (value_start != NULL)
    {
        value_start += sizeof(status_key) - 1;
        value_end = os_strchr(value_start, '\'');
        if (value_end != NULL)
        {
            copy_substring(status, status_size, value_start, value_end);
        }
    }
    value_start = os_strstr(text, parameter_key);
    if (value_start != NULL)
    {
        value_start += sizeof(parameter_key) - 1;
        value_end = os_strrchr(value_start, '\'');
        if (value_end != NULL)
        {
            copy_substring(parameter, parameter_size, value_start, value_end);
        }
    }
}

/**
 * @brief CTRL-EVENT-EAP-STATUS を処理する（証明書検証の結果と TLS アラート）。
 * @param[in] text 事象の本文（接頭辞の後ろ）。
 */
static void handle_eap_status(const char *text)
{
    char status[64];
    char parameter[256];

    parse_eap_status(text, status, sizeof(status), parameter, sizeof(parameter));
    if (os_strcmp(status, "remote certificate verification") == 0)
    {
        if (os_strcmp(parameter, "success") == 0)
        {
            supplicant.server_cert = SERVER_CERT_VERIFIED;
            rd_event(supplicant.tag, "EAP-TEAP サーバー証明書検証", supplicant.event_target, "成功",
                     "試行=%s CA への連鎖・有効期限・サーバー名（%s）を確認", supplicant.trial_id,
                     supplicant.server_name);
        }
        else
        {
            supplicant.server_cert = SERVER_CERT_FAILED; /* 詳細は TLS-CERT-ERROR で記録済み */
        }
    }
    else if (os_strcmp(status, "local TLS alert") == 0)
    {
        if (supplicant.eap_failure_reason[0] == '\0')
        {
            os_snprintf(supplicant.eap_failure_reason, sizeof(supplicant.eap_failure_reason),
                        "端末が TLS アラートを送信: %s", parameter);
        }
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "TLSアラート送信", "%s",
                 parameter);
    }
    else if (os_strcmp(status, "remote TLS alert") == 0)
    {
        os_snprintf(supplicant.eap_failure_reason, sizeof(supplicant.eap_failure_reason),
                    "RADIUS から TLS アラートを受信: %s（サーバー証明書の検証=%s）", parameter,
                    server_cert_label(supplicant.server_cert));
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "TLSアラート受信", "%s",
                 parameter);
    }
}

/**
 * @brief CTRL-EVENT-EAP-FAILURE を処理する。
 * @details 端末で分かった失敗理由（証明書の拒否、TLS アラート）があれば事象ログに出す。
 *          サーバー証明書の検証に成功した後の失敗は RADIUS の拒否とみなし、証拠の送信の
 *          後なら Verifier・RADIUS の拒否とみなす。この接続の計測行もここで出す。
 */
static void handle_eap_failure(void)
{
    supplicant.eap_success_seen = false;
    supplicant.eap_failures++;
    if (supplicant.timing.result_us == 0)
    {
        supplicant.timing.result_us = rd_monotonic_time_us();
    }
    rd_log(supplicant.tag, "EAP failure event");
    if (supplicant.eap_failure_reason[0] == '\0' && supplicant.server_cert == SERVER_CERT_VERIFIED)
    {
        os_strlcpy(supplicant.eap_failure_reason,
                   supplicant.timing.evidence_us != 0
                       ? "ダミー証拠の送信の後に EAP-Failure を受信"
                         "（Verifier・RADIUS が拒否。理由は decisions.log）"
                       : "TLS 交換の後に EAP-Failure を受信"
                         "（RADIUS が拒否。理由は端末では取得できない）",
                   sizeof(supplicant.eap_failure_reason));
    }
    if (supplicant.eap_failure_reason[0] != '\0')
    {
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "失敗",
                 "試行=%s %s。サーバー証明書の検証=%s、nonce 受信=%s（RADIUS 側の理由は "
                 "decisions.log）",
                 supplicant.trial_id, supplicant.eap_failure_reason,
                 server_cert_label(supplicant.server_cert),
                 supplicant.timing.nonce_us != 0 ? "あり" : "なし");
    }
    else
    {
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "失敗",
                 "試行=%s EAP-Failure を受信。サーバー証明書の検証に至らず、TLS アラートもない",
                 supplicant.trial_id);
    }
    log_connection_timing("失敗（EAP-Failure）");
}

/**
 * @brief CTRL-EVENT-EAP-METHOD を処理する。最初の TEAP の選択の時刻を記録する。
 * @param[in] text 事象の本文（接頭辞を含む）。
 */
static void handle_eap_method(const char *text)
{
    if (os_strstr(text, EAP_METHOD_TEAP_MARK) == NULL || supplicant.timing.method_us != 0)
    {
        return;
    }
    supplicant.timing.method_us = rd_monotonic_time_us();
    rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "方式選択",
             "試行=%s TEAP を選択（ここから TLS トンネルと証明書認証） mono_us=%" PRId64,
             supplicant.trial_id, supplicant.timing.method_us);
}

/**
 * @brief wpa_supplicant の wpa_msg のコールバック。auth インターフェースの EAP 事象を処理する。
 * @param[in] ctx    事象を出した wpa_supplicant インターフェース。
 * @param[in] level  ログレベル（使わない）。
 * @param[in] type   事象の種類（使わない）。
 * @param[in] text   事象の本文。
 * @param[in] length text の長さ（使わない。text は NUL 終端）。
 */
static void on_wpa_message(void *ctx, int level, enum wpa_msg_type type, const char *text,
                           size_t length)
{
    (void)level;
    (void)type;
    (void)length;
    if (supplicant.auth == NULL || ctx != supplicant.auth)
    {
        return;
    }
    if (starts_with(text, EVENT_EAP_METHOD))
    {
        handle_eap_method(text);
    }
    else if (starts_with(text, EVENT_EAP_STARTED))
    {
        supplicant.eap_success_seen = false; /* 新しい EAP 交換の開始 */
        supplicant.eap_starts++;
        rd_event(supplicant.tag, "EAP", supplicant.event_target, "開始",
                 "Authenticator から EAP 要求を受信（この接続で %u 回目）", supplicant.eap_starts);
    }
    else if (starts_with(text, EVENT_EAP_SUCCESS))
    {
        supplicant.eap_success_seen = true;
        supplicant.timing.result_us = rd_monotonic_time_us();
        rd_log(supplicant.tag, "EAP success event");
        /* この時点では「未到達」と「失敗」を区別せず「未確認」とする。 */
        rd_event(
            supplicant.tag, "EAP-TEAP", supplicant.event_target, "成功",
            "試行=%s EAP-Success を受信（サーバー証明書の検証=%s、ダミーアテステーション=%s）。"
            "証拠送信から %.1f ms（単調時計）",
            supplicant.trial_id, supplicant.server_cert == SERVER_CERT_VERIFIED ? "成功" : "未確認",
            supplicant.timing.evidence_us != 0 ? "証拠送信済み・Verifier が受理" : "証拠未送信",
            elapsed_ms(supplicant.timing.evidence_us, supplicant.timing.result_us));
    }
    else if (starts_with(text, EVENT_EAP_FAILURE))
    {
        handle_eap_failure();
    }
    else if (starts_with(text, EVENT_EAP_TLS_CERT_ERROR))
    {
        /* reason=… depth=… subject='…' err='…'（証明書の公開情報だけ） */
        const char *detail = text + os_strlen(EVENT_EAP_TLS_CERT_ERROR);

        os_snprintf(supplicant.eap_failure_reason, sizeof(supplicant.eap_failure_reason),
                    "端末がサーバー証明書を拒否: %s", detail);
        rd_event(supplicant.tag, "EAP-TEAP サーバー証明書検証", supplicant.event_target, "失敗",
                 "%s", detail);
    }
    else if (starts_with(text, EVENT_EAP_STATUS))
    {
        handle_eap_status(text + os_strlen(EVENT_EAP_STATUS));
    }
}

/*============================================================================
 * Private functions: 周期処理とメニュー
 *===========================================================================*/

/**
 * @brief auth_timeout 内に EAP が成功しなかったことを記録し、認証を止める。
 */
static void stop_on_auth_timeout(void)
{
    const char *last_reason;

    if (supplicant.eap_failure_reason[0] != '\0')
    {
        last_reason = supplicant.eap_failure_reason;
    }
    else if (supplicant.eap_starts > 0)
    {
        last_reason = "EAP 要求の後、成功・失敗の応答なし";
    }
    else
    {
        last_reason = "Authenticator から EAP 要求なし";
    }
    rd_log(supplicant.tag, "EAP did not succeed within %d s; KaY not started",
           supplicant.auth_timeout_s);
    rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "タイムアウト",
             "試行=%s %d 秒以内に成功せず、MKA は開始しない。観測: EAP 開始 %u 回、"
             "EAP-Failure %u 回、サーバー証明書の検証=%s、nonce 受信=%s、証拠送信=%s、"
             "wpa_state=%s、最後の理由=%s",
             supplicant.trial_id, supplicant.auth_timeout_s, supplicant.eap_starts,
             supplicant.eap_failures, server_cert_label(supplicant.server_cert),
             supplicant.timing.nonce_us != 0 ? "あり" : "なし",
             supplicant.timing.evidence_us != 0 ? "あり" : "なし",
             wpa_supplicant_state_txt(supplicant.auth->wpa_state), last_reason);
    log_connection_timing("失敗（タイムアウト）");
    disconnect_access_port(DISCONNECT_STOP, "認証タイムアウト");
}

/**
 * @brief 認証中の進行を確かめる。最終 EAP 成功なら KaY を起動し、期限切れなら止める。
 * @pre supplicant.auth != NULL かつ supplicant.kay == NULL。
 */
static void check_authentication_progress(void)
{
    if (is_port_authorized())
    {
        /* 自端末の最終 EAP 成功: MKA を開始する。 */
        rd_log(supplicant.tag,
               "final EAP success confirmed (EAP-Success, COMPLETED); starting KaY");
        rd_event(supplicant.tag, "ポート認可（端末側）", supplicant.event_target, "Authorized",
                 "EAP-Success と EAPOL 状態機械の COMPLETED を確認");
        start_kay();
        return;
    }

    struct os_reltime now;

    os_get_reltime(&now);
    if (os_reltime_expired(&now, &supplicant.connect_time, supplicant.auth_timeout_s))
    {
        stop_on_auth_timeout();
    }
}

/**
 * @brief 周期処理（TICK_INTERVAL_US ごと）。eloop のタイムアウトとして自身を再登録する。
 * @param[in] eloop_ctx 使わない。
 * @param[in] user_ctx  使わない。
 */
static void on_periodic_tick(void *eloop_ctx, void *user_ctx)
{
    (void)eloop_ctx;
    (void)user_ctx;
    if (supplicant.auth != NULL && supplicant.kay == NULL)
    {
        check_authentication_progress();
    }
    if (supplicant.kay != NULL)
    {
        ensure_macsec_interface_address();
        observe_mka_progress();
    }
    update_connection_state();
    eloop_register_timeout(0, TICK_INTERVAL_US, on_periodic_tick, NULL, NULL);
}

/**
 * @brief 対話メニューを表示する。
 */
static void print_menu(void)
{
    printf("\n=== rd-supplicant %s (%s) state=%s ===\n"
           " 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了\n> ",
           supplicant.identity, supplicant.ifname, supplicant.state);
    fflush(stdout);
}

/**
 * @brief メニューの選択を 1 つ実行する。
 * @param[in] choice 入力行の最初の語（空文字列なら何もしない）。
 * @retval true  続ける（メニューを再表示する）。
 * @retval false 終了を選んだ（eloop の終了を要求済み）。
 */
static bool run_menu_choice(const char *choice)
{
    if (os_strcmp(choice, "1") == 0)
    {
        connect_access_port();
    }
    else if (os_strcmp(choice, "2") == 0)
    {
        print_status();
    }
    else if (os_strcmp(choice, "3") == 0)
    {
        disconnect_access_port(DISCONNECT_LOGOFF, "メニュー 3（切断）");
    }
    else if (os_strcmp(choice, "4") == 0)
    {
        rd_log(supplicant.tag, "reconnect");
        disconnect_access_port(DISCONNECT_LOGOFF, "メニュー 4（再接続）");
        connect_access_port();
    }
    else if (os_strcmp(choice, "0") == 0)
    {
        disconnect_access_port(DISCONNECT_STOP, "メニュー 0（終了）");
        rd_log(supplicant.tag, "quit");
        eloop_terminate();
        return false;
    }
    else if (choice[0] != '\0')
    {
        printf("unknown choice: %s\n", choice);
    }
    return true;
}

/**
 * @brief 標準入力を読み、行ごとにメニューの選択を実行する（eloop の読み取りコールバック）。
 * @details 行の区切りを待つため、読んだ内容を static のバッファに溜める。
 *          255 バイトを超える行は捨てる。EOF では読み取りをやめる（SIGTERM で終了する）。
 * @param[in] sock      標準入力のファイル記述子。
 * @param[in] eloop_ctx 使わない。
 * @param[in] sock_ctx  使わない。
 */
static void on_stdin_readable(int sock, void *eloop_ctx, void *sock_ctx)
{
    static char input[256];
    static size_t input_length;
    char *newline;

    (void)eloop_ctx;
    (void)sock_ctx;

    ssize_t read_length = read(sock, input + input_length, sizeof(input) - 1 - input_length);

    if (read_length <= 0)
    {
        eloop_unregister_read_sock(sock);
        supplicant.menu_enabled = false;
        rd_log(supplicant.tag, "stdin closed; menu disabled (stop with SIGTERM)");
        return;
    }
    input_length += (size_t)read_length;
    input[input_length] = '\0';
    while ((newline = os_strchr(input, '\n')) != NULL)
    {
        size_t line_length = (size_t)(newline - input);
        char choice[16];

        *newline = '\0';
        os_strlcpy(choice, input, sizeof(choice));
        choice[strcspn(choice, "\r \t")] = '\0';
        os_memmove(input, newline + 1,
                   input_length - line_length); /* 終端の NUL も含めて移動する */
        input_length -= line_length + 1;
        if (!run_menu_choice(choice))
        {
            return;
        }
        print_menu();
    }
    if (input_length == sizeof(input) - 1)
    {
        input_length = 0; /* 長すぎる行は破棄する */
    }
}

/*============================================================================
 * Private functions: 起動と終了
 *===========================================================================*/

/**
 * @brief アテステーション（ダミー）の設定を読み、内側方式の設定と通知先を準備する。
 * @details attestation= は証拠生成処理の名前（今回は dummy だけ）。attest_measurement は
 *          試験用の計測値（16 進 64 桁、秘密ではない）。attest_fault は試験用の故障注入
 *          （none / bad_nonce / no_response）。誤りは標準エラーに出す。
 * @retval 0  成功。
 * @retval -1 設定の誤り。
 */
static int load_attestation_settings(void)
{
    if (os_strcmp(rd_config_get("attestation", "dummy"), "dummy") != 0)
    {
        fprintf(stderr, "attestation=%s is not supported (only dummy)\n",
                rd_config_get("attestation", ""));
        return -1;
    }

    const char *measurement_hex = rd_config_get_required("attest_measurement");
    if (os_strlen(measurement_hex) != 2 * sizeof(supplicant.measurement) ||
        hexstr2bin(measurement_hex, supplicant.measurement, sizeof(supplicant.measurement)) < 0)
    {
        fprintf(stderr, "attest_measurement must be %d hex digits\n",
                2 * RD_ATTEST_MEASUREMENT_LEN);
        return -1;
    }
    if (!rd_attest_fault_parse(rd_config_get("attest_fault", "none"), &supplicant.attest.fault))
    {
        fprintf(stderr, "attest_fault must be none, bad_nonce or no_response\n");
        return -1;
    }
    supplicant.attest.producer = rd_evidence_dummy_producer(supplicant.measurement);
    supplicant.attest.current_trial_id = current_trial_id;
    supplicant.attest.on_challenge = on_attest_challenge;
    supplicant.attest.on_evidence = on_attest_evidence;
    supplicant.attest.mute_eapol_transmit = mute_eapol_transmit;
    /* 起動ごとの識別子。試行 ID を起動をまたいで一意にするためで、秘密ではない。 */
    os_snprintf(
        supplicant.boot_tag, sizeof(supplicant.boot_tag), "%06x",
        (unsigned int)((rd_monotonic_time_us() ^ ((int64_t)getpid() << 8)) & BOOT_TAG_MASK));
    return 0;
}

/**
 * @brief 設定ファイルと起動引数から端末の設定を読む。
 * @details 必須項目がなければ rd_common がプロセスを終了する（終了コード 2）。
 * @param[in]  argc     main の argc（2 以上）。
 * @param[in]  argv     main の argv。
 * @param[out] log_dir  ログのディレクトリ。
 * @retval 0  成功。
 * @retval -1 設定ファイルを読めない、形式の誤り、またはアテステーションの設定の誤り。
 */
static int load_settings(int argc, char *argv[], const char **log_dir)
{
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return -1;
    }
    supplicant.identity = rd_config_get_required("identity");
    supplicant.ifname = rd_config_get_required("access_if");
    supplicant.macsec_addr = rd_config_get_required("macsec_addr");
    supplicant.server_name = rd_config_get_required("radius_server_name");
    supplicant.bundle = rd_config_get_path("bundle", NULL);
    supplicant.template_dir = rd_config_get_path("template_dir", rd_install_path("templates"));
    supplicant.auth_timeout_s = rd_config_get_int("auth_timeout", DEFAULT_AUTH_TIMEOUT_S);
    supplicant.eapol_start_period_s =
        rd_config_get_int("eapol_start_period", DEFAULT_EAPOL_START_PERIOD_S);
    if (supplicant.eapol_start_period_s < MIN_EAPOL_START_PERIOD_S)
    {
        supplicant.eapol_start_period_s = MIN_EAPOL_START_PERIOD_S;
    }
    if (load_attestation_settings() < 0)
    {
        return -1;
    }
    *log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    return 0;
}

/**
 * @brief 組み込みの wpa_supplicant を初期化し、事象のコールバックと内側方式 RDATTEST を
 *        登録する。
 * @param[in] log_dir OSS ログを置くディレクトリ。
 * @retval 0  成功。
 * @retval -1 wpa_supplicant_init または内側方式の登録の失敗。
 */
static int start_wpa_supplicant(const char *log_dir)
{
    struct wpa_params params;
    char stamp[32];

    rd_format_file_timestamp(stamp, sizeof(stamp));
    os_snprintf(supplicant.oss_log_path, sizeof(supplicant.oss_log_path),
                "%s/supplicant-%s-wpa-%s.log", log_dir, supplicant.identity, stamp);

    os_memset(&params, 0, sizeof(params));
    params.wpa_debug_level = MSG_INFO; /* MSG_DEBUG や -K 相当は使わない: 鍵を出力しない */
    params.wpa_debug_timestamp = 1;
    params.wpa_debug_file_path = supplicant.oss_log_path;
    supplicant.global = wpa_supplicant_init(&params);
    if (supplicant.global == NULL)
    {
        rd_log(supplicant.tag, "wpa_supplicant_init failed");
        return -1;
    }
    wpa_msg_register_cb(on_wpa_message);
    if (rd_attest_peer_register(&supplicant.attest) < 0)
    {
        rd_log(supplicant.tag, "cannot register inner EAP method %s", RD_ATTEST_METHOD_NAME);
        return -1;
    }
    rd_log(supplicant.tag,
           "inner EAP method %s (type %d, experimental) registered; evidence producer %s "
           "(DUMMY: no TPM, no quote), test fault %s",
           RD_ATTEST_METHOD_NAME, RD_ATTEST_EAP_TYPE, supplicant.attest.producer->name,
           rd_attest_fault_name(supplicant.attest.fault));
    rd_log(supplicant.tag, "embedded wpa_supplicant %s ready; log %s, OSS log %s", VERSION_STR,
           rd_log_file_path(), supplicant.oss_log_path);
    return 0;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

/**
 * @brief rd-supplicant のエントリポイント。
 * @param[in] argc 引数の数。
 * @param[in] argv `CONFIG [KEY=VALUE...]`。
 * @retval 0 正常終了。
 * @retval 1 起動の失敗、または wpa_supplicant の異常終了。
 * @retval 2 使い方・設定の誤り。
 */
int main(int argc, char *argv[])
{
    char log_name[64];
    const char *log_dir;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (load_settings(argc, argv, &log_dir) < 0)
    {
        return 2;
    }
    os_strlcpy(supplicant.state, "disconnected", sizeof(supplicant.state));
    os_snprintf(supplicant.tag, sizeof(supplicant.tag), "supplicant %s", supplicant.identity);

    os_snprintf(log_name, sizeof(log_name), "supplicant-%s", supplicant.identity);
    if (rd_log_start_dual(log_dir, log_name) < 0)
    {
        return 1;
    }
    /* 物理 NIC の名前の誤りを、接続操作の前に知らせる。 */
    if (if_nametoindex(supplicant.ifname) == 0)
    {
        rd_log(supplicant.tag, "access_if %s not found", supplicant.ifname);
        rd_log_close();
        return 1;
    }
    build_event_target();
    if (start_wpa_supplicant(log_dir) < 0)
    {
        return 1;
    }
    supplicant.menu_enabled =
        eloop_register_read_sock(STDIN_FILENO, on_stdin_readable, NULL, NULL) == 0;
    eloop_register_timeout(0, TICK_INTERVAL_US, on_periodic_tick, NULL, NULL);
    print_menu();

    int run_result = wpa_supplicant_run(supplicant.global); /* SIGINT/SIGTERM でループを抜ける */

    eloop_cancel_timeout(on_periodic_tick, NULL, NULL);
    if (supplicant.kay != NULL || supplicant.auth != NULL)
    {
        disconnect_access_port(DISCONNECT_STOP, "シグナルによる終了");
    }
    wpa_supplicant_deinit(supplicant.global);
    rd_log(supplicant.tag, "exit");
    rd_log_close();
    return run_result != 0 ? 1 : 0;
}
