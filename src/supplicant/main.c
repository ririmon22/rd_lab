/**
 * @file    main.c
 * @brief   rd-supplicant: rd_lab の端末 A/B（IEEE 802.1X サプリカントと MKA の KaY）。
 * @details wpa_supplicant 2.12 をこのプロセスに組み込む（main.o を除いたオブジェクトを
 *          リンクする。src/supplicant/Makefile を参照）。2 つの wpa_supplicant
 *          インターフェースが 1 つの wpa_global と 1 つの eloop を共有する。
 *          - "auth": wired ドライバ。アクセスポート上の IEEE 802.1X EAP-TEAP（TLS 1.2）。
 *          - "kay":  macsec_linux ドライバ。標準 MKA。対向はアクセスポートの Switch
 *                    （もう一方の端末ではない）。自端末の最終 EAP 成功後にだけ追加する。
 *
 *          CAK/CKN は、"auth" の EAP セッションの MSK と EAP Session-Id から wpa_supplicant が
 *          導出する（ieee802_1x_notify_create_actor）。本ファイルは鍵の値を読まない。EAP
 *          セッションが変われば KaY を作り直し、MKA が失効したら認証からやり直す。
 *
 *          EAP-TEAP、MKA と暗号処理はすべて wpa_supplicant/OpenSSL が行い、MACsec の
 *          データ保護は Linux カーネルが行う。本ファイルの責務は、手順の制御（接続、
 *          KaY の起動、切断）、状態の判定と表示、試験判定用の事象ログに限る。
 *          wpa_ctrl も外部コマンドも使わない。
 *
 *          操作者向けのインターフェースは対話メニュー（標準入力）だけ:
 *            1 接続、2 状態、3 切断（EAPOL-Logoff）、4 再接続、0 終了
 *
 *          端末 A と B は同じ実行ファイルで、機体ごとの設定（identity、access_if、
 *          macsec_addr、bundle）と証明書・秘密鍵で役割が決まる。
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
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>

#include "common.h"
#include "common/version.h"
#include "eloop.h"
#include "wpa_supplicant_i.h"
#include "eapol_supp/eapol_supp_sm.h"
#include "pae/ieee802_1x_kay.h"

#include "attest_peer.h"
#include "rd_common.h"
#include "rd_eap_session.h"
#include "rd_macsec_cipher.h"
#include "rd_mka_status.h"
#include "wpas_kay.h"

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

/**
 * MKA の送受信 SA が成立しないときに、認証からやり直すまでの秒数。EAP 由来の CAK では、
 * wpa_supplicant の KaY は対向がいないと約 6 秒で参加者を消し、応答がないと 5 回（約 10 秒）で
 * MKPDU の送信をやめる。それより長く待っても成立しない。
 */
#define MKA_SESSION_TIMEOUT_S 12

/** macsec_addr にプレフィックス長がないときに使う値。 */
#define DEFAULT_IPV4_PREFIX_LENGTH 24

/** TPM の永続ハンドルの既定値（scripts/attest-enroll.sh の既定と同じ）。 */
#define DEFAULT_TPM_EK_HANDLE_TEXT "0x81010001"
#define DEFAULT_TPM_AK_HANDLE_TEXT "0x81010002"

/** TPM の永続ハンドルの範囲（TPM 2.0 Library Part 2 の TPM_HC の PERSISTENT）。 */
#define TPM_PERSISTENT_HANDLE_FIRST 0x81000000UL
#define TPM_PERSISTENT_HANDLE_LAST 0x81ffffffUL

/** wpa_supplicant が wpa_msg で通知する EAP の事象（ctrl_iface の事象と同じ文字列）。 */
#define EVENT_EAP_STARTED "CTRL-EVENT-EAP-STARTED"
#define EVENT_EAP_SUCCESS "CTRL-EVENT-EAP-SUCCESS"
#define EVENT_EAP_FAILURE "CTRL-EVENT-EAP-FAILURE"
#define EVENT_EAP_TLS_CERT_ERROR "CTRL-EVENT-EAP-TLS-CERT-ERROR "
#define EVENT_EAP_STATUS "CTRL-EVENT-EAP-STATUS "

/** OSS ログで受信 MKPDU の ICV 検証失敗を示す行（EAP 由来の鍵の不一致の手がかり）。 */
#define OSS_LOG_ICV_MISMATCH "Computed ICV is not equal to Received ICV"

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** EAP-TEAP で端末がサーバー証明書を検証した結果（この接続の中で最後のもの）。 */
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
    const char *bundle;      /**< 証明書・秘密鍵のディレクトリ */
    const char *template_dir;
    const char *server_name; /**< 期待する RADIUS サーバー名 */
    int auth_timeout_s;
    int eapol_start_period_s;
    struct rd_tpm_settings tpm; /**< アテステーションに使う TPM と鍵 */

    /* 接続の進行 */
    bool eap_success_seen;          /**< 現在の EAP 交換で EAP-Success を受けた */
    struct os_reltime connect_time; /**< 接続を始めた時刻（auth_timeout の起点） */
    bool is_automatic_retry; /**< MKA の失効による自動の再認証中（期限で止めない） */
    char state[40];          /**< 最後に記録した接続状態 */

    /* EAP セッションと、それから鍵を導出した MKA */
    bool has_new_eap_session; /**< 成功した EAP セッションで KaY を未起動 */
    bool has_reauth_failed;   /**< KaY の動作中に、再認証が失敗した */
    struct rd_eap_session_id session_id; /**< KaY を起動した EAP セッション */
    bool is_mka_actor_requested;         /**< この KaY で、参加者の作成を試みた */
    struct os_reltime mka_ready_time; /**< SA を最後に確認した（なければ KaY を起動した）時刻 */
    bool has_established_mka;              /**< この KaY で送受信 SA が成立した */
    struct rd_mka_status last_reported_sa; /**< 最後に事象ログへ出した MKA・SA */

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
 * @brief この端末の KaY の MKA・SA の状態を集める。
 * @return 要約。KaY が動いていなければすべて 0。
 */
static struct rd_mka_status collect_mka_status(void)
{
    return rd_mka_status_collect(supplicant.kay != NULL ? supplicant.kay->kay : NULL);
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
static bool mka_sa_summary_changed(const struct rd_mka_status *current,
                                   const struct rd_mka_status *last)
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
static const char *classify_mka_sa_change(const struct rd_mka_status *current,
                                          const struct rd_mka_status *last)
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
 * @brief MKA・SA を観測し、変化を事象ログに出す（フレームごとには出さない）。
 */
static void observe_mka_progress(void)
{
    struct rd_mka_status current = collect_mka_status();
    const struct rd_mka_status *last = &supplicant.last_reported_sa;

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
}

/**
 * @brief 送受信 SA があり、暗号スイートが GCM-AES-256 かを判定する。
 * @details 暗号スイートは、KaY の状態と、カーネルの MACsec インターフェースの両方で確かめる。
 * @param[in] sa MKA・SA の要約。
 * @retval true MACsec で通信できる。
 */
static bool is_macsec_ready(const struct rd_mka_status *sa)
{
    char macsec_ifname[IFNAMSIZ];

    return sa->tx_sa_enabled > 0 && sa->rx_sa_enabled > 0 && sa->has_required_cipher &&
           find_kay_macsec_interface(macsec_ifname, sizeof(macsec_ifname)) &&
           rd_macsec_uses_required_cipher(macsec_ifname);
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

    struct rd_mka_status sa = collect_mka_status();

    if (supplicant.kay != NULL && is_macsec_ready(&sa))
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
 * @details 設定は秘密の置き場所を含むので、memfd に置いてパスで渡し、ディスクには書かない。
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

    int config_fd =
        rd_render_template_memfd(template_path, vars, var_count, config_path, sizeof(config_path));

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
 * @details この接続の記録（EAP の回数、証明書検証の結果、失敗理由）を初期化してから
 *          auth インターフェースを追加する。既に接続中なら何もしない。
 */
static void connect_access_port(void)
{
    char ca_cert_path[300];
    char client_cert_path[300];
    char private_key_path[300];
    const struct rd_template_var vars[] = {
        {"IDENTITY", supplicant.identity},
        {"CA_CERT", ca_cert_path},
        {"CLIENT_CERT", client_cert_path},
        {"PRIVATE_KEY", private_key_path},
        {"RADIUS_SERVER_NAME", supplicant.server_name},
    };

    if (supplicant.auth != NULL)
    {
        rd_log(supplicant.tag, "connect: already started (state %s)", supplicant.state);
        return;
    }
    os_snprintf(ca_cert_path, sizeof(ca_cert_path), "%s/ca.pem", supplicant.bundle);
    os_snprintf(client_cert_path, sizeof(client_cert_path), "%s/client.pem", supplicant.bundle);
    os_snprintf(private_key_path, sizeof(private_key_path), "%s/client.key", supplicant.bundle);
    bring_interface_up(supplicant.ifname);
    supplicant.eap_success_seen = false;
    supplicant.has_new_eap_session = false;
    supplicant.has_reauth_failed = false;
    os_get_reltime(&supplicant.connect_time);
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
    rd_log(supplicant.tag, "connect: EAP-TEAP on %s as %s (server name %s)", supplicant.ifname,
           supplicant.identity, supplicant.server_name);
    rd_event(supplicant.tag, "接続", supplicant.event_target, "開始",
             "EAP-TEAP を開始（Identity=%s、期待するサーバー名=%s、期限 %d 秒）",
             supplicant.identity, supplicant.server_name, supplicant.auth_timeout_s);
    update_connection_state();
}

/**
 * @brief KaY（MKA）のインターフェースを追加する。
 * @details 参加者は、wpa_supplicant がインターフェースを使える状態にした後の周期処理で作る
 *          （create_mka_actor）。wpa_supplicant はその準備のときに KaY を作り直すため、
 *          先に作ると参加者が消える。
 * @pre supplicant.kay == NULL、かつ自端末の最終 EAP 成功を確認済み。
 */
static void start_kay(void)
{
    supplicant.has_new_eap_session = false;
    supplicant.is_mka_actor_requested = false;
    supplicant.has_established_mka = false;
    os_get_reltime(&supplicant.mka_ready_time);
    os_memset(&supplicant.last_reported_sa, 0, sizeof(supplicant.last_reported_sa));
    supplicant.kay = add_wpa_interface("macsec_linux", "kay.conf", NULL, 0);
    if (supplicant.kay == NULL)
    {
        rd_log(supplicant.tag, "KaY failed to start");
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始失敗",
                 "KaY インターフェースを起動できない（OSS ログを参照）");
    }
}

/**
 * @brief 自端末の EAP セッションから CAK/CKN を導出し、KaY の参加者を作る。
 * @details 鍵の取り出し、IEEE 802.1X の鍵導出、参加者の作成は wpa_supplicant の
 *          ieee802_1x_notify_create_actor が行う。この関数は 1 つのインターフェースから
 *          EAPOL（MSK）と KaY の両方を読むので、呼び出しの間だけ "auth" に KaY を貸す。
 *          KaY の操作は、KaY が覚えている "kay" のドライバに対して行われる。
 * @pre supplicant.auth と supplicant.kay があり、参加者を作っていない。
 * @note 失敗しても事前共有鍵などへ切り替えない。MKA_SESSION_TIMEOUT_S の後に再認証する。
 */
static void create_mka_actor(void)
{
    char label[RD_EAP_SESSION_LABEL_SIZE];
    size_t id_length = 0;
    const u8 *id;
    const void *actor = NULL;

    if (supplicant.kay->kay == NULL || supplicant.auth->eapol == NULL)
    {
        return;
    }
    supplicant.is_mka_actor_requested = true;
    id = eapol_sm_get_session_id(supplicant.auth->eapol, &id_length);
    if (rd_eap_session_id_set(&supplicant.session_id, id, id_length))
    {
        supplicant.auth->kay = supplicant.kay->kay;
        actor = ieee802_1x_notify_create_actor(supplicant.auth, supplicant.auth->last_eapol_src);
        supplicant.auth->kay = NULL;
    }
    if (actor == NULL)
    {
        rd_log(supplicant.tag, "KaY not started: no usable EAP keying material");
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始失敗",
                 "EAP セッションから CAK/CKN を導出できない（値は出力しない）");
        return;
    }
    rd_eap_session_label(&supplicant.session_id, label, sizeof(label));
    rd_log(supplicant.tag, "KaY started (standard MKA, CAK/CKN from EAP session %s)", label);
    rd_event(supplicant.tag, "MKA", supplicant.event_target, "開始",
             "自端末の最終 EAP 成功の後に、EAP セッション %s の MSK から CAK/CKN を導出", label);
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
 * @brief KaY を止める。
 * @details wpa_supplicant が CAK・ICK・KEK・SAK を消去し、SA と MACsec インターフェースを
 *          撤去する。
 */
static void stop_kay(void)
{
    char macsec_ifname[IFNAMSIZ];

    if (supplicant.kay == NULL)
    {
        return;
    }
    remove_wpa_interface(&supplicant.kay);
    supplicant.session_id.length = 0;
    os_memset(&supplicant.last_reported_sa, 0, sizeof(supplicant.last_reported_sa));
    rd_log(supplicant.tag, "KaY stopped; macsec interface %s",
           find_kay_macsec_interface(macsec_ifname, sizeof(macsec_ifname)) ? "still present"
                                                                           : "removed");
}

/**
 * @brief 認証と KaY を止める（メニュー 3・4・0、認証タイムアウト、MKA の失効、シグナル）。
 * @details DISCONNECT_LOGOFF なら先に EAPOL-Logoff を送る。EAP セッションの鍵素材は、
 *          インターフェースの削除のときに wpa_supplicant が消去する。
 * @param[in] mode   切断の方法。
 * @param[in] reason 事象ログに出す切断の理由。
 */
static void disconnect_access_port(enum disconnect_mode mode, const char *reason)
{
    const bool send_logoff = mode == DISCONNECT_LOGOFF;
    const struct rd_mka_status sa = collect_mka_status();

    supplicant.is_automatic_retry = false;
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
    stop_kay();
    remove_wpa_interface(&supplicant.auth);
    rd_log(supplicant.tag, "%s complete; authentication stopped",
           send_logoff ? "disconnect" : "stop");
    rd_event(supplicant.tag, "切断", supplicant.event_target,
             send_logoff ? "EAPOL-Logoff送信" : "停止",
             "%s。直前の状態=%s、tx_sa=%u rx_sa=%u。KaY と MACsec IF を撤去", reason,
             supplicant.state, sa.tx_sa_enabled, sa.rx_sa_enabled);
    update_connection_state();
}

/**
 * @brief 今の接続を捨て、自動で認証からやり直す（EAPOL-Logoff は送らない）。
 * @details 利用者が切断するまで続けるので、Switch や RADIUS の停止が長引いても、戻れば復帰
 *          する。
 * @param[in] reason 事象ログに出す理由。
 */
static void restart_authentication(const char *reason)
{
    rd_log(supplicant.tag, "re-authenticating: %s", reason);
    disconnect_access_port(DISCONNECT_STOP, reason);
    connect_access_port();
    supplicant.is_automatic_retry = true;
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
    const struct rd_mka_status sa = collect_mka_status();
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
        printf("  kay policy: cipher=%s protect=%s encrypt=%s validate=%s replay=%s window=%u\n",
               is_macsec_ready(&sa) ? "GCM-AES-256" : "not-ready",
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
                     "CA への連鎖・有効期限・サーバー名（%s）を確認", supplicant.server_name);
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
 *          サーバー証明書の検証に成功した後の失敗は RADIUS の拒否とみなす。
 */
static void handle_eap_failure(void)
{
    supplicant.eap_success_seen = false;
    supplicant.has_new_eap_session = false;
    supplicant.has_reauth_failed = supplicant.kay != NULL;
    supplicant.eap_failures++;
    rd_log(supplicant.tag, "EAP failure event");
    if (supplicant.eap_failure_reason[0] == '\0' && supplicant.server_cert == SERVER_CERT_VERIFIED)
    {
        os_strlcpy(supplicant.eap_failure_reason,
                   "TLS 交換の後に EAP-Failure を受信（RADIUS が拒否。理由は端末では取得できない）",
                   sizeof(supplicant.eap_failure_reason));
    }
    if (supplicant.eap_failure_reason[0] != '\0')
    {
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "失敗",
                 "%s。サーバー証明書の検証=%s（RADIUS 側の理由は decisions.log）",
                 supplicant.eap_failure_reason, server_cert_label(supplicant.server_cert));
    }
    else
    {
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "失敗",
                 "EAP-Failure を受信。サーバー証明書の検証に至らず、TLS アラートもない");
    }
}

/**
 * @brief アテステーションの応答を返した（返せなかった）ことを記録する。
 * @param[in] failure    NULL なら返した。それ以外は、返せなかった理由。
 * @param[in] elapsed_ms TPM の処理にかかった時間（ミリ秒）。
 */
static void on_attestation_evidence(const char *failure, double elapsed_ms)
{
    if (failure != NULL)
    {
        os_snprintf(supplicant.eap_failure_reason, sizeof(supplicant.eap_failure_reason),
                    "アテステーションの証拠を作れない: %s", failure);
        rd_event(supplicant.tag, "アテステーション", supplicant.event_target, "失敗", "%s",
                 failure);
        return;
    }
    rd_event(supplicant.tag, "アテステーション", supplicant.event_target, "応答",
             "TPM の Quote を送信（TPM の処理 %.1f ミリ秒）。判定は RADIUS が行う", elapsed_ms);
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
    if (starts_with(text, EVENT_EAP_STARTED))
    {
        supplicant.eap_success_seen = false; /* 新しい EAP 交換の開始 */
        supplicant.eap_starts++;
        rd_event(supplicant.tag, "EAP", supplicant.event_target, "開始",
                 "Authenticator から EAP 要求を受信（この接続で %u 回目）", supplicant.eap_starts);
    }
    else if (starts_with(text, EVENT_EAP_SUCCESS))
    {
        supplicant.eap_success_seen = true;
        supplicant.has_new_eap_session = true;
        rd_log(supplicant.tag, "EAP success event");
        /* この時点では「未到達」と「失敗」を区別せず「未確認」とする。 */
        rd_event(supplicant.tag, "EAP-TEAP", supplicant.event_target, "成功",
                 "EAP-Success を受信（サーバー証明書の検証=%s）",
                 supplicant.server_cert == SERVER_CERT_VERIFIED ? "成功" : "未確認");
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
 * @details MKA の失効による自動の再認証なら、止めずにもう一度始める。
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
             "%d 秒以内に成功せず、MKA は開始しない。観測: EAP 開始 %u 回、EAP-Failure %u 回、"
             "サーバー証明書の検証=%s、wpa_state=%s、最後の理由=%s",
             supplicant.auth_timeout_s, supplicant.eap_starts, supplicant.eap_failures,
             server_cert_label(supplicant.server_cert),
             wpa_supplicant_state_txt(supplicant.auth->wpa_state), last_reason);
    if (supplicant.is_automatic_retry)
    {
        restart_authentication("自動の再認証のタイムアウト");
        return;
    }
    disconnect_access_port(DISCONNECT_STOP, "認証タイムアウト");
}

/**
 * @brief 認証の進行を確かめる。最終 EAP 成功なら KaY を起動し、期限切れなら止める。
 * @details KaY の動作中に再認証が成功したときも、古い KaY を鍵ごと捨てて新しいセッションで
 *          起動する。再認証の途中は、結果が出るまで古い KaY を使い続ける。
 * @pre supplicant.auth != NULL。
 */
static void check_authentication_progress(void)
{
    if (supplicant.has_new_eap_session && is_port_authorized())
    {
        /* 自端末の最終 EAP 成功: MKA を開始する。 */
        rd_log(supplicant.tag,
               "final EAP success confirmed (EAP-Success, COMPLETED); starting KaY");
        rd_event(supplicant.tag, "ポート認可（端末側）", supplicant.event_target, "Authorized",
                 "EAP-Success と EAPOL 状態機械の COMPLETED を確認");
        stop_kay();
        start_kay();
        return;
    }
    if (supplicant.kay != NULL || is_port_authorized())
    {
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
 * @brief 最終 EAP 成功を受けて MKA を始めた後かを判定する。
 * @retval true KaY が動いている、または起動に失敗したまま認可されている。
 */
static bool is_mka_session_open(void)
{
    return supplicant.kay != NULL || (is_port_authorized() && !supplicant.has_new_eap_session);
}

/**
 * @brief MKA の参加者を作り、失効した、または成立しないセッションを終える。
 * @details EAP 由来の CAK では、対向を失った KaY は同じ鍵のまま復帰しない（Key Server の
 *          hostapd も同じ）。古い鍵を使い続けず、認証からやり直す。
 */
static void check_mka_session(void)
{
    const struct rd_mka_status sa = collect_mka_status();
    struct os_reltime now;

    if (supplicant.has_reauth_failed)
    {
        restart_authentication("再認証の失敗");
        return;
    }
    if (supplicant.kay != NULL && !supplicant.is_mka_actor_requested)
    {
        create_mka_actor();
    }
    if (supplicant.kay != NULL && supplicant.kay->kay != NULL && !sa.has_required_cipher)
    {
        /*
         * 設定の誤りか、Key Server の指定に KaY が従った。弱い暗号では通信しない。設定の誤りは
         * 対向を待たずに調べる。SAK を受け取ると KaY の値が Key Server の指定に変わり、
         * MACsec インターフェースだけが設定の暗号スイートのまま残るため。
         */
        rd_log(supplicant.tag, "MKA cipher suite is not GCM-AES-256; disconnecting");
        disconnect_access_port(DISCONNECT_STOP, "暗号スイートが GCM-AES-256 でない");
        return;
    }
    os_get_reltime(&now);
    if (is_macsec_ready(&sa))
    {
        supplicant.has_established_mka = true;
        supplicant.is_automatic_retry = false;
        supplicant.mka_ready_time = now;
        return;
    }
    if (supplicant.has_established_mka && sa.live_peers == 0)
    {
        restart_authentication("MKA の失効");
    }
    else if (os_reltime_expired(&now, &supplicant.mka_ready_time, MKA_SESSION_TIMEOUT_S))
    {
        rd_event(supplicant.tag, "MKA", supplicant.event_target, "タイムアウト",
                 "%d 秒、送受信 SA が成立しない。観測: live=%u potential=%u tx_sa=%u rx_sa=%u、"
                 "OSS ログ（このプロセス全体）の ICV 不一致 %d 件。認証からやり直す",
                 MKA_SESSION_TIMEOUT_S, sa.live_peers, sa.potential_peers, sa.tx_sa_enabled,
                 sa.rx_sa_enabled,
                 count_lines_containing(supplicant.oss_log_path, OSS_LOG_ICV_MISMATCH));
        restart_authentication("MKA が成立しない");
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
    if (supplicant.auth != NULL)
    {
        check_authentication_progress();
    }
    if (supplicant.auth != NULL && is_mka_session_open())
    {
        check_mka_session();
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
 * @brief TPM の永続ハンドルの設定を読む。
 * @param[in]  key          項目名。
 * @param[in]  default_text 既定値（16 進の文字列）。
 * @param[out] handle       ハンドル。
 * @retval true  成功。
 * @retval false 永続ハンドルでない（標準エラーに出す）。
 */
static bool read_tpm_handle(const char *key, const char *default_text, uint32_t *handle)
{
    const char *text = rd_config_get(key, default_text);
    char *end = NULL;
    const unsigned long value = strtoul(text, &end, 16);

    if (end == text || *end != '\0' || value < TPM_PERSISTENT_HANDLE_FIRST ||
        value > TPM_PERSISTENT_HANDLE_LAST)
    {
        fprintf(stderr, "%s: not a persistent TPM handle: %s\n", key, text);
        return false;
    }
    *handle = (uint32_t)value;
    return true;
}

/**
 * @brief 設定ファイルと起動引数から端末の設定を読む。
 * @details 必須項目がなければ rd_common がプロセスを終了する（終了コード 2）。
 * @param[in]  argc     main の argc（2 以上）。
 * @param[in]  argv     main の argv。
 * @param[out] log_dir  ログのディレクトリ。
 * @retval 0  成功。
 * @retval -1 設定ファイルを読めない、または形式の誤り。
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
    *log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    supplicant.tpm.tcti = rd_config_get_required("tpm_tcti");
    return read_tpm_handle("tpm_ek_handle", DEFAULT_TPM_EK_HANDLE_TEXT, &supplicant.tpm.ek_handle) &&
                   read_tpm_handle("tpm_ak_handle", DEFAULT_TPM_AK_HANDLE_TEXT,
                                   &supplicant.tpm.ak_handle)
               ? 0
               : -1;
}

/**
 * @brief 組み込みの wpa_supplicant を初期化し、事象のコールバックを登録する。
 * @param[in] log_dir OSS ログを置くディレクトリ。
 * @retval 0  成功。
 * @retval -1 ログファイルを作れない、または wpa_supplicant_init の失敗。
 */
static int start_wpa_supplicant(const char *log_dir)
{
    struct wpa_params params;
    char log_name[64];

    /*
     * wpa_supplicant は既存のファイルには追記する。なければ 0640 で作るので、rd_common の
     * 権限と所有者で先に作っておく。
     */
    os_snprintf(log_name, sizeof(log_name), "supplicant-%s-wpa", supplicant.identity);

    int log_fd = rd_open_log_file(log_dir, log_name, supplicant.oss_log_path,
                                  sizeof(supplicant.oss_log_path));

    if (log_fd < 0)
    {
        return -1;
    }
    close(log_fd);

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
    /* 方式の一覧は wpa_supplicant_init が作るので、その後に足す。 */
    if (rd_attest_peer_register(&supplicant.tpm, on_attestation_evidence) < 0)
    {
        rd_log(supplicant.tag, "cannot register the attestation method");
        return -1;
    }
    wpa_msg_register_cb(on_wpa_message);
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
