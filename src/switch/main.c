/**
 * @file    main.c
 * @brief   rd-switch: 予備確認用の Linux Switch（プロファイル B-L）。
 * @details 評価対象の商用 Switch は機器の標準機能を使う。このプログラムは商用 Switch の
 *          代わりにはならない。
 *
 *          hostapd 2.12.1 を組み込む（hostapd/main.o を除いたオブジェクトをリンクする。
 *          src/switch/Makefile を参照）。アクセスポートごとに有線 802.1X Authenticator /
 *          RADIUS NAS を 1 つ置き、このプロセスの eloop で動かす。ポートの認可は hostapd
 *          の sta_authorized_cb から受け、転送ポリシーが drop のブリッジへ libnftables
 *          で反映する。メニュー、標準入力、外部コマンドは使わない。
 *
 *          fail-closed: ポートは閉じた状態で始まる。開いたポートはリース付きの set
 *          要素で、このプロセスが更新し続ける。プロセスが異常終了・停止するとリース
 *          切れでポートが閉じる。終了時は全ポートを閉じる。
 *
 *          時間計測: EAPOL-Start の受信から認証成功・ポート認可（開）までの経過時間を、
 *          このプロセスの単調時計で測り、事象ログに出す（計測だけで動作は変えない）。
 *
 *          NIC の役割は設定で明示する: A/B 側のアクセス NIC（port_a、port_b）はブリッジ
 *          に入れ、RADIUS への NIC（radius_if）はブリッジに入れない。RADIUS 宛ての送信
 *          元は nas_addr とし、起動時にその経路をカーネルの経路表で確認する。
 *
 *          使い方: rd-switch CONFIG [KEY=VALUE...]
 *
 * @note    すべての処理は hostapd の eloop（単一スレッド）から呼ばれる。
 *          ログと事象ログの文言は試験スクリプトが照合するため、変更しないこと。
 */

/* hostapd のソースは utils/includes.h を最初に読む前提で書かれている。 */
#include "utils/includes.h"

#include <linux/sockios.h>
#include <net/if.h>
#include <nftables/libnftables.h>
#include <sys/ioctl.h>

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

/*============================================================================
 * Constants
 *===========================================================================*/

/** アクセスポートの数（端末 A 用と端末 B 用）。 */
#define PORT_COUNT 2

/** リース（開いたポートの set 要素の timeout）の既定値と最小値（秒）。 */
#define DEFAULT_LEASE_S 10
#define MIN_LEASE_S 3

/** RADIUS の UDP ポート番号の既定値（RFC 2865 の認証ポート）。 */
#define DEFAULT_RADIUS_PORT 1812
#define DEFAULT_RADIUS_PORT_TEXT "1812"

/** 認可済みのアクセスポート名を入れる nftables の set（templates/port.nft で定義）。 */
#define NFT_AUTH_PORTS_SET "bridge rd_lab auth_ports"

/** ブリッジの group_fwd_mask の値。ビット 3 は PAE グループアドレス 01:80:C2:00:00:03。 */
#define BRIDGE_GROUP_FWD_MASK_PAE "8"

/** 事象ログ・通常ログのタグ。 */
#define LOG_TAG "switch"

/** hostapd のログ（HOSTAPD_MODULE_RADIUS）のうち、RADIUS 要求の集計に使う文言。 */
#define HAPD_RADIUS_SENT "Sending RADIUS message to authentication"
#define HAPD_RADIUS_RECEIVED "Received RADIUS packet matched"
#define HAPD_RADIUS_RESENT "Resending RADIUS message"
#define HAPD_RADIUS_NO_RESPONSE "No response from Authentication server"

/** hostapd のログ（IEEE 802.1X）のうち、ポートの状態変化の契機に使う文言。 */
#define HAPD_EAPOL_START "received EAPOL-Start from STA"
#define HAPD_EAPOL_LOGOFF "received EAPOL-Logoff from STA"
#define HAPD_AUTH_SUCCESS "authenticated - EAP type"
#define HAPD_AUTH_FAILURE "authentication failed - EAP type"
#define HAPD_DEAUTHENTICATED "deauthenticated due to "

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** アクセスポート 1 つの状態。 */
struct access_port
{
    const char *ifname;               /**< アクセス NIC の名前 */
    const char *label;                /**< a / b。nftables のカウンタ名に使う */
    struct hostapd_iface *iface;      /**< このポートの hostapd インターフェース */
    unsigned int authorized_stations; /**< このポートで認可済みの端末数 */
    bool is_open; /**< nftables の set に入っている（転送を許可している） */

    /* 事象ログ（rd_event）用: 直近の契機と、今回の認証での RADIUS 要求の集計。 */
    char close_trigger[160]; /**< 次にポートを閉じたときに記録する契機 */
    char station_mac[18];    /**< 直近の端末 MAC（xx:xx:xx:xx:xx:xx） */
    unsigned int radius_requests_sent;
    unsigned int radius_responses_received;
    unsigned int radius_retransmissions;

    /** 時間計測: 直近の EAPOL-Start 受信（単調時計 rd_monotonic_time_us()、0 なら未受信）。 */
    int64_t eapol_start_us;
};

/** Switch プロセスの状態。所有者は本ファイルだけで、eloop のスレッドからだけ触る。 */
struct switch_state
{
    struct access_port ports[PORT_COUNT];
    const char *bridge;
    struct nft_ctx *nft;
    int lease_s;
    struct hapd_interfaces interfaces;
    void **driver_global_privs; /**< wpa_drivers[] ごとの global_init の結果 */
    size_t driver_count;
    int exit_code;
};

/** 転送の観測用カウンタで区別するフレームの種類。 */
struct traffic_class
{
    const char *name;        /**< カウンタ名の末尾 */
    const char *ether_match; /**< nftables の `ether type` に続く条件 */
};

/*
 * EAPOL の Packet Type（オフセット 15 バイト = 120 ビット）が 5 のものが
 * EAPOL-MKA（IEEE 802.1X）。MACsec は EtherType 0x88E5（IEEE 802.1AE）。
 */
static const struct traffic_class traffic_classes[] = {
    {"eapol", "0x888e @ll,120,8 != 5"},
    {"mka", "0x888e @ll,120,8 5"},
    {"macsec", "0x88e5"},
    {"plain", "!= { 0x888e, 0x88e5 }"},
};

static struct switch_state lab_switch;

/*============================================================================
 * Private functions: nftables
 *===========================================================================*/

/**
 * @brief destination の末尾に source を追加する（容量を超える分は切り詰める）。
 * @param[in,out] destination      NUL 終端の文字列。
 * @param[in]     source           追加する文字列。
 * @param[in]     destination_size destination の容量（バイト）。
 */
static void append_string(char *destination, const char *source, size_t destination_size)
{
    size_t length = os_strlen(destination);

    if (length < destination_size)
    {
        os_strlcpy(destination + length, source, destination_size - length);
    }
}

/**
 * @brief nftables のコマンドを実行する。失敗したらエラーをログに出す。
 * @param[in] command nft のコマンド（複数行で 1 回のバッチ）。
 * @retval 0   成功。
 * @retval 0 以外 失敗。
 */
static int run_nft_command(const char *command)
{
    int result = nft_run_cmd_from_buffer(lab_switch.nft, command);
    const char *error = nft_ctx_get_error_buffer(lab_switch.nft);

    if (result != 0)
    {
        rd_log(LOG_TAG, "nft error: %s", error != NULL && *error != '\0' ? error : "(none)");
    }
    return result;
}

/**
 * @brief すべてのポートを閉じる（set を空にする）。
 */
static void close_all_ports(void)
{
    run_nft_command("flush set " NFT_AUTH_PORTS_SET);
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        lab_switch.ports[i].is_open = false;
    }
}

/**
 * @brief ポートをリース付きで開く（set に要素を追加する）。
 * @param[in] port 開くポート。
 * @retval 0      成功。
 * @retval 0 以外 nftables の失敗。
 */
static int open_port_with_lease(const struct access_port *port)
{
    char command[256];

    os_snprintf(command, sizeof(command),
                "add element " NFT_AUTH_PORTS_SET " { \"%s\" timeout %ds }\n", port->ifname,
                lab_switch.lease_s);
    return run_nft_command(command);
}

/**
 * @brief 開いているポートのリースを更新する。
 * @details 1 回のバッチで delete と add を行い、リースを不可分に更新する。
 * @param[in] port 更新するポート。
 * @retval 0      成功。
 * @retval 0 以外 nftables の失敗。
 */
static int refresh_port_lease(const struct access_port *port)
{
    char command[256];

    os_snprintf(command, sizeof(command),
                "delete element " NFT_AUTH_PORTS_SET " { \"%s\" }\n"
                "add element " NFT_AUTH_PORTS_SET " { \"%s\" timeout %ds }\n",
                port->ifname, port->ifname, lab_switch.lease_s);
    return run_nft_command(command);
}

/**
 * @brief ポートを閉じる。閉じられなければ全ポートを閉じる（fail-closed）。
 * @param[in,out] port 閉じるポート。
 */
static void close_port(struct access_port *port)
{
    char command[128];

    os_snprintf(command, sizeof(command), "delete element " NFT_AUTH_PORTS_SET " { \"%s\" }\n",
                port->ifname);
    if (run_nft_command(command) != 0)
    {
        /* このポートを閉じられなかった: 全ポートを閉じる。 */
        close_all_ports();
        rd_log(LOG_TAG, "close of %s failed: all ports closed", port->ifname);
    }
    port->is_open = false;
}

/**
 * @brief リースの更新間隔（秒）。リースの 1/3（最小 1 秒）。
 * @return 更新間隔。
 */
static int lease_refresh_interval_s(void)
{
    return lab_switch.lease_s / 3 > 0 ? lab_switch.lease_s / 3 : 1;
}

/**
 * @brief 転送の観測用カウンタの宣言と規則を、方向とポートの組ごとに追加する。
 * @details 受信（in）は「アクセスポートから入ったフレーム」、送信（out）は
 *          「アクセスポートから転送されてポートへ出たフレーム」だけを数える。
 * @param[in]     outbound      true なら送信（out）方向、false なら受信（in）方向。
 * @param[in]     port          対象のポート。
 * @param[in,out] counters      カウンタの宣言の追加先。
 * @param[in]     counters_size counters の容量（バイト）。
 * @param[in,out] rules         規則の追加先。
 * @param[in]     rules_size    rules の容量（バイト）。
 */
static void append_traffic_counters(bool outbound, const struct access_port *port, char *counters,
                                    size_t counters_size, char *rules, size_t rules_size)
{
    for (size_t i = 0; i < ARRAY_SIZE(traffic_classes); i++)
    {
        char counter_name[32];
        char line[512];

        os_snprintf(counter_name, sizeof(counter_name), "%s_%s_%s", outbound ? "out" : "in",
                    port->label, traffic_classes[i].name);
        os_snprintf(line, sizeof(line), "    counter %s { }\n", counter_name);
        append_string(counters, line, counters_size);
        if (outbound)
        {
            /* アクセスポートから転送されたフレームだけを数える。 */
            os_snprintf(line, sizeof(line),
                        "        iifname { \"%s\", \"%s\" } oifname \"%s\" ether type %s "
                        "counter name \"%s\"\n",
                        lab_switch.ports[0].ifname, lab_switch.ports[1].ifname, port->ifname,
                        traffic_classes[i].ether_match, counter_name);
        }
        else
        {
            os_snprintf(line, sizeof(line),
                        "        iifname \"%s\" ether type %s counter name \"%s\"\n", port->ifname,
                        traffic_classes[i].ether_match, counter_name);
        }
        append_string(rules, line, rules_size);
    }
}

/**
 * @brief テンプレート（port.nft）から nftables のルールセットを作る。
 * @param[in] template_path テンプレートのパス。
 * @return ルールセットの文字列（呼び出し側が free する）。失敗時は NULL。
 */
static char *build_ruleset(const char *template_path)
{
    char counters[2048] = "";
    char inbound_rules[4096] = "";
    char outbound_rules[4096] = "";

    /* 宣言の順序（in の全ポート → out の全ポート）は既存のルールセットと同じにする。 */
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        append_traffic_counters(false, &lab_switch.ports[i], counters, sizeof(counters),
                                inbound_rules, sizeof(inbound_rules));
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        append_traffic_counters(true, &lab_switch.ports[i], counters, sizeof(counters),
                                outbound_rules, sizeof(outbound_rules));
    }

    const struct rd_template_var vars[] = {
        {"PORT_A", lab_switch.ports[0].ifname},
        {"PORT_B", lab_switch.ports[1].ifname},
        {"COUNTERS", counters},
        {"OBS_IN", inbound_rules},
        {"OBS_OUT", outbound_rules},
    };

    return rd_render_template_file(template_path, vars, ARRAY_SIZE(vars));
}

/*============================================================================
 * Private functions: ブリッジ
 *===========================================================================*/

/**
 * @brief ファイル（sysfs・procfs）に文字列を書く。
 * @param[in] path  ファイルのパス。
 * @param[in] value 書く文字列。
 * @retval 0  成功。
 * @retval -1 開けない、または書けない。
 */
static int write_text_file(const char *path, const char *value)
{
    FILE *file = fopen(path, "w");

    if (file == NULL)
    {
        return -1;
    }

    int result = fputs(value, file) < 0 ? -1 : 0;

    if (fclose(file) != 0)
    {
        result = -1;
    }
    return result;
}

/**
 * @brief ネットワークインターフェースを up にする。
 * @param[in] sock   ioctl 用のソケット。
 * @param[in] ifname インターフェース名。
 * @retval 0  成功。
 * @retval -1 失敗。
 */
static int set_interface_up(int sock, const char *ifname)
{
    struct ifreq ifr;

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
    if (ioctl(sock, SIOCGIFFLAGS, &ifr) < 0)
    {
        return -1;
    }
    ifr.ifr_flags |= IFF_UP;
    return ioctl(sock, SIOCSIFFLAGS, &ifr);
}

/**
 * @brief IPv6 を無効にする（Switch 自身はアクセス側へ何も送らない）。
 * @param[in] ifname インターフェース名。
 * @note 書けなくても続ける（既存の挙動）。
 */
static void disable_ipv6(const char *ifname)
{
    char path[256];

    os_snprintf(path, sizeof(path), "/proc/sys/net/ipv6/conf/%s/disable_ipv6", ifname);
    write_text_file(path, "1");
}

/**
 * @brief ブリッジを用意し、アクセスポートを入れる。
 * @details ブリッジがなければ作る。PAE グループアドレスの転送を許し（可否は nftables
 *          が決める）、STP と IPv6 を止める。
 * @pre nftables のルールセットを読み込み済み（ポートは閉じている）。
 * @retval 0  成功。
 * @retval -1 ブリッジを作れない、アクセス NIC がない、ブリッジに入れられない。
 */
static int setup_bridge(void)
{
    char path[256];
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (sock < 0)
    {
        return -1;
    }
    if (if_nametoindex(lab_switch.bridge) == 0 && ioctl(sock, SIOCBRADDBR, lab_switch.bridge) < 0)
    {
        rd_log(LOG_TAG, "cannot create bridge %s: %s", lab_switch.bridge, strerror(errno));
        close(sock);
        return -1;
    }
    /* MKA が通れるよう PAE グループアドレスを転送対象にする。可否は nft が決める。 */
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/group_fwd_mask", lab_switch.bridge);
    if (write_text_file(path, BRIDGE_GROUP_FWD_MASK_PAE) < 0)
    {
        rd_log(LOG_TAG, "warning: cannot set group_fwd_mask");
    }
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/stp_state", lab_switch.bridge);
    write_text_file(path, "0");
    disable_ipv6(lab_switch.bridge);
    set_interface_up(sock, lab_switch.bridge);
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        const char *port_ifname = lab_switch.ports[i].ifname;
        int ifindex = (int)if_nametoindex(port_ifname);

        if (ifindex == 0)
        {
            rd_log(LOG_TAG, "no interface %s", port_ifname);
            close(sock);
            return -1;
        }
        disable_ipv6(port_ifname);

        struct ifreq ifr;

        os_memset(&ifr, 0, sizeof(ifr));
        os_strlcpy(ifr.ifr_name, lab_switch.bridge, IFNAMSIZ);
        ifr.ifr_ifindex = ifindex;
        if (ioctl(sock, SIOCBRADDIF, &ifr) < 0 && errno != EBUSY)
        {
            rd_log(LOG_TAG, "cannot add %s to %s: %s", port_ifname, lab_switch.bridge,
                   strerror(errno));
            close(sock);
            return -1;
        }
        set_interface_up(sock, port_ifname);
    }
    close(sock);
    return 0;
}

/*============================================================================
 * Private functions: hostapd の事象
 *===========================================================================*/

/**
 * @brief 事象ログの対象 `<ポート>/<端末 MAC>` を作る。
 * @param[in]  port        ポート。
 * @param[out] buffer      書き込み先。
 * @param[in]  buffer_size buffer の容量（バイト）。
 * @return buffer。
 */
static const char *format_port_target(const struct access_port *port, char *buffer,
                                      size_t buffer_size)
{
    os_snprintf(buffer, buffer_size, "%s/%s", port->ifname,
                port->station_mac[0] != '\0' ? port->station_mac : "-");
    return buffer;
}

/**
 * @brief 直近の EAPOL-Start 受信からの経過時間（ミリ秒、単調時計）を返す。
 * @retval -1.0 Start を見ていない。
 */
static double elapsed_since_eapol_start_ms(const struct access_port *port)
{
    if (port->eapol_start_us == 0)
    {
        return -1.0;
    }
    return (double)(rd_monotonic_time_us() - port->eapol_start_us) / 1000.0;
}

/**
 * @brief 端末の認可・認可解除を受けてポートを開閉する（hostapd の sta_authorized_cb）。
 * @details ポートは、認可済みの端末が 1 台以上なら開き、0 台になったら閉じる。
 * @param[in] ctx          対象のポート（struct access_port）。
 * @param[in] addr         端末の MAC アドレス。
 * @param[in] authorized   0 以外なら認可、0 なら認可解除。
 * @param[in] p2p_dev_addr 使わない。
 * @param[in] ip           使わない。
 */
static void on_station_authorized(void *ctx, const u8 *addr, int authorized, const u8 *p2p_dev_addr,
                                  const u8 *ip)
{
    struct access_port *port = ctx;
    char target[64];

    (void)p2p_dev_addr;
    (void)ip;
    if (!authorized)
    {
        if (port->authorized_stations > 0)
        {
            port->authorized_stations--;
        }
        if (port->authorized_stations == 0 && port->is_open)
        {
            close_port(port);
            port->eapol_start_us = 0;
            rd_log(LOG_TAG, "port %s unauthorized (station " MACSTR ") -> closed", port->ifname,
                   MAC2STR(addr));
            os_snprintf(port->station_mac, sizeof(port->station_mac), MACSTR, MAC2STR(addr));
            rd_event(LOG_TAG, "ポート認可", format_port_target(port, target, sizeof(target)),
                     "解除（閉）", "契機=%s",
                     port->close_trigger[0] != '\0' ? port->close_trigger
                                                    : "不明（直前に hostapd の事象なし）");
        }
        return;
    }

    port->authorized_stations++;
    if (port->is_open)
    {
        return;
    }
    if (open_port_with_lease(port) == 0)
    {
        port->is_open = true;
        rd_log(LOG_TAG, "port %s authorized (station " MACSTR ") -> open, lease %ds", port->ifname,
               MAC2STR(addr), lab_switch.lease_s);
        os_snprintf(port->station_mac, sizeof(port->station_mac), MACSTR, MAC2STR(addr));
        /* 認可の通知は 802.1X の認証成功（Access-Accept）でだけ来る。 */
        rd_event(LOG_TAG, "ポート認可", format_port_target(port, target, sizeof(target)),
                 "認可（開）",
                 "契機=802.1X 認証成功（RADIUS Access-Accept）。EAPOL-Start 受信から %.1f ms"
                 "（単調時計。-1 は Start を見ていない）",
                 elapsed_since_eapol_start_ms(port));
        port->close_trigger[0] = '\0';
    }
    else
    {
        rd_log(LOG_TAG, "port %s authorized but could not be opened", port->ifname);
        rd_event(LOG_TAG, "ポート認可", format_port_target(port, target, sizeof(target)),
                 "開けない", "nftables の更新に失敗（閉じたまま）");
    }
}

/**
 * @brief 開いているポートのリースを更新する（eloop のタイムアウトとして周期実行する）。
 * @details 更新に失敗したポートは閉じる（fail-closed）。
 * @param[in] eloop_ctx 使わない。
 * @param[in] user_ctx  使わない。
 */
static void on_lease_refresh(void *eloop_ctx, void *user_ctx)
{
    (void)eloop_ctx;
    (void)user_ctx;
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        struct access_port *port = &lab_switch.ports[i];

        if (port->is_open && refresh_port_lease(port) != 0)
        {
            close_port(port);
            rd_log(LOG_TAG, "lease refresh failed: %s closed", port->ifname);
            rd_event(LOG_TAG, "ポート認可", port->ifname, "解除（閉）", "契機=リースの更新に失敗");
        }
    }
    eloop_register_timeout(lease_refresh_interval_s(), 0, on_lease_refresh, NULL, NULL);
}

/**
 * @brief hostapd の BSS に対応するアクセスポートを探す。
 * @param[in] hapd hostapd の BSS（NULL 可）。
 * @return ポート。見つからなければ NULL。
 */
static struct access_port *find_port_by_hapd(const struct hostapd_data *hapd)
{
    if (hapd == NULL || hapd->conf == NULL)
    {
        return NULL;
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        if (os_strcmp(lab_switch.ports[i].ifname, hapd->conf->iface) == 0)
        {
            return &lab_switch.ports[i];
        }
    }
    return NULL;
}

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
 * @brief 今回の認証の RADIUS 要求の集計を 0 に戻す。
 * @param[in,out] port ポート。
 */
static void reset_radius_counts(struct access_port *port)
{
    port->radius_requests_sent = 0;
    port->radius_responses_received = 0;
    port->radius_retransmissions = 0;
}

/**
 * @brief hostapd の RADIUS モジュールのログから、要求・応答・再送を数える。
 * @details 再送と応答なしだけを事象ログに出す（要求ごとには出さない）。
 * @param[in,out] port ポート。
 * @param[in]     text hostapd のログの本文。
 */
static void record_radius_log(struct access_port *port, const char *text)
{
    char target[64];

    if (starts_with(text, HAPD_RADIUS_SENT))
    {
        port->radius_requests_sent++;
    }
    else if (starts_with(text, HAPD_RADIUS_RECEIVED))
    {
        port->radius_responses_received++;
    }
    else if (starts_with(text, HAPD_RADIUS_RESENT))
    {
        port->radius_retransmissions++;
        rd_event(LOG_TAG, "RADIUS 要求", format_port_target(port, target, sizeof(target)),
                 "再送（応答待ち）", "今回の認証で 要求 %u 件、応答 %u 件、再送 %u 件",
                 port->radius_requests_sent, port->radius_responses_received,
                 port->radius_retransmissions);
    }
    else if (starts_with(text, HAPD_RADIUS_NO_RESPONSE))
    {
        rd_event(LOG_TAG, "RADIUS 要求", format_port_target(port, target, sizeof(target)),
                 "応答なし", "%s。今回の認証で 要求 %u 件、応答 %u 件、再送 %u 件", text,
                 port->radius_requests_sent, port->radius_responses_received,
                 port->radius_retransmissions);
    }
}

/**
 * @brief hostapd の IEEE 802.1X のログから、認証の結果とポートを閉じる契機を記録する。
 * @details 認証の終わりに RADIUS 要求の集計を出して 0 に戻す。契機は、次にポートを
 *          閉じたときの事象ログ（on_station_authorized）で使う。ポートが閉じている間の
 *          最初の EAPOL-Start の受信時刻を、認証成功・ポート認可までの経過時間の起点にする
 *          （認証の終わりとポートを閉じたときに 0 に戻す）。
 * @param[in,out] port ポート。
 * @param[in]     text hostapd のログの本文。
 */
static void record_8021x_log(struct access_port *port, const char *text)
{
    char target[64];

    if (os_strcmp(text, HAPD_EAPOL_START) == 0)
    {
        /* DEBUG 水準の記録。ポートが閉じている間の最初の Start だけを起点にする。 */
        if (!port->is_open && port->eapol_start_us == 0)
        {
            port->eapol_start_us = rd_monotonic_time_us();
        }
    }
    else if (os_strcmp(text, HAPD_EAPOL_LOGOFF) == 0)
    {
        os_strlcpy(port->close_trigger, "端末からの EAPOL-Logoff", sizeof(port->close_trigger));
        rd_event(LOG_TAG, "802.1X", format_port_target(port, target, sizeof(target)),
                 "EAPOL-Logoff受信", "端末が切断を通知");
    }
    else if (starts_with(text, HAPD_AUTH_SUCCESS))
    {
        rd_event(LOG_TAG, "802.1X 認証", format_port_target(port, target, sizeof(target)), "成功",
                 "RADIUS Access-Accept。要求 %u 件、応答 %u 件、再送 %u 件。EAPOL-Start 受信から "
                 "%.1f ms（単調時計）",
                 port->radius_requests_sent, port->radius_responses_received,
                 port->radius_retransmissions, elapsed_since_eapol_start_ms(port));
        port->eapol_start_us = 0;
        reset_radius_counts(port);
    }
    else if (starts_with(text, HAPD_AUTH_FAILURE))
    {
        os_strlcpy(port->close_trigger, "認証の失敗", sizeof(port->close_trigger));
        rd_event(LOG_TAG, "802.1X 認証", format_port_target(port, target, sizeof(target)), "失敗",
                 "%s。要求 %u 件、応答 %u 件、再送 %u 件（拒否の理由は RADIUS の decisions.log）",
                 port->radius_responses_received > 0 ? "RADIUS が拒否（Access-Reject）"
                                                     : "RADIUS の応答なし",
                 port->radius_requests_sent, port->radius_responses_received,
                 port->radius_retransmissions);
        reset_radius_counts(port);
        port->eapol_start_us = 0;
    }
    else if (starts_with(text, HAPD_DEAUTHENTICATED))
    {
        size_t trigger_length = os_strlen(port->close_trigger);

        /* Logoff による削除なら、Logoff を契機として残す。 */
        if (os_strstr(port->close_trigger, "EAPOL-Logoff") != NULL &&
            os_strstr(port->close_trigger, "hostapd:") == NULL)
        {
            os_snprintf(port->close_trigger + trigger_length,
                        sizeof(port->close_trigger) - trigger_length, "（hostapd: %s）", text);
        }
        else
        {
            os_snprintf(port->close_trigger, sizeof(port->close_trigger), "hostapd: %s", text);
        }
    }
}

/**
 * @brief hostapd のログのコールバック。事象ログの記録と、INFO 以上のログの出力を行う。
 * @details ポートの状態変化の契機と RADIUS の応答待ちだけを事象ログにする。EAP の
 *          往復ごとの記録は出さず、認証の終わりに集計を出す。
 * @param[in] ctx    hostapd の BSS（struct hostapd_data。NULL 可）。
 * @param[in] addr   端末の MAC アドレス（NULL 可）。
 * @param[in] module hostapd のモジュール（HOSTAPD_MODULE_*）。
 * @param[in] level  ログレベル（HOSTAPD_LEVEL_*）。
 * @param[in] text   ログの本文。
 * @param[in] length text の長さ（使わない。text は NUL 終端）。
 */
static void on_hostapd_log(void *ctx, const u8 *addr, unsigned int module, int level,
                           const char *text, size_t length)
{
    const struct hostapd_data *hapd = ctx;
    struct access_port *port = find_port_by_hapd(hapd);
    const char *ifname = hapd != NULL && hapd->conf != NULL ? hapd->conf->iface : "-";

    (void)length;
    if (port != NULL)
    {
        if (addr != NULL)
        {
            os_snprintf(port->station_mac, sizeof(port->station_mac), MACSTR, MAC2STR(addr));
        }
        if (module == HOSTAPD_MODULE_RADIUS)
        {
            record_radius_log(port, text);
        }
        else
        {
            record_8021x_log(port, text);
        }
    }
    if (level < HOSTAPD_LEVEL_INFO)
    {
        return;
    }
    if (addr != NULL)
    {
        rd_log("hostapd", "%s: STA " MACSTR ": %s", ifname, MAC2STR(addr), text);
    }
    else
    {
        rd_log("hostapd", "%s: %s", ifname, text);
    }
}

/*============================================================================
 * Private functions: hostapd の初期化
 *===========================================================================*/

/**
 * @brief wired ドライバを初期化する（hapd_interfaces の driver_init）。
 * @details hostapd main.c の（static な）hostapd_driver_init のうち、MLD を使わない
 *          有線ポートに当てはまる部分。
 * @param[in,out] iface 初期化する hostapd インターフェース。
 * @retval 0  成功。
 * @retval -1 失敗。
 */
static int init_wired_driver(struct hostapd_iface *iface)
{
    struct hostapd_data *hapd = iface->bss[0];
    struct wpa_init_params params;
    struct wpa_driver_capa capa;

    if (hapd->driver == NULL || hapd->driver->hapd_init == NULL)
    {
        wpa_printf(MSG_ERROR, "No hostapd driver wrapper available");
        return -1;
    }
    os_memset(&params, 0, sizeof(params));
    for (size_t i = 0; wpa_drivers[i] != NULL; i++)
    {
        if (wpa_drivers[i] != hapd->driver)
        {
            continue;
        }
        if (lab_switch.driver_global_privs[i] == NULL && wpa_drivers[i]->global_init != NULL)
        {
            lab_switch.driver_global_privs[i] = wpa_drivers[i]->global_init(iface->interfaces);
            if (lab_switch.driver_global_privs[i] == NULL)
            {
                return -1;
            }
        }
        params.global_priv = lab_switch.driver_global_privs[i];
        break;
    }
    params.ifname = hapd->conf->iface;
    params.driver_params = hapd->iconf->driver_params;
    params.use_pae_group_addr = hapd->conf->use_pae_group_addr;
    params.num_bridge = hapd->iface->num_bss;
    params.bridge = os_calloc(hapd->iface->num_bss, sizeof(char *));
    if (params.bridge == NULL)
    {
        return -1;
    }
    params.own_addr = hapd->own_addr;
    hapd->drv_priv = hapd->driver->hapd_init(hapd, &params);
    os_free(params.bridge);
    if (hapd->drv_priv == NULL)
    {
        wpa_printf(MSG_ERROR, "%s driver initialization failed", hapd->driver->name);
        hapd->driver = NULL;
        return -1;
    }
    if (hapd->driver->get_capa != NULL && hapd->driver->get_capa(hapd->drv_priv, &capa) == 0)
    {
        iface->drv_flags = capa.flags;
        iface->drv_flags2 = capa.flags2;
    }
    return 0;
}

/**
 * @brief テンプレートから hostapd の設定を作り、ポートの hostapd インターフェースを作る。
 * @details 設定は RADIUS 共有秘密を含むので、memfd に置いてパスで渡し、ディスクには
 *          書かない。展開した文字列は渡した後に消去する。
 * @param[in] port          対象のポート。
 * @param[in] template_dir  テンプレートのディレクトリ。
 * @param[in] radius_secret RADIUS 共有秘密。
 * @return 作ったインターフェース。失敗時は NULL。
 */
static struct hostapd_iface *
create_port_interface(struct access_port *port, const char *template_dir, const char *radius_secret)
{
    const struct rd_template_var vars[] = {
        {"PORT", port->ifname},
        {"NAS_ADDR", rd_config_get_required("nas_addr")},
        {"RADIUS_ADDR", rd_config_get_required("radius_addr")},
        {"RADIUS_PORT", rd_config_get("radius_port", DEFAULT_RADIUS_PORT_TEXT)},
        {"RADIUS_SECRET", radius_secret},
        {"RADIUS_IF", rd_config_get_required("radius_if")},
    };
    char template_path[512];
    char config_path[64];

    os_snprintf(template_path, sizeof(template_path), "%s/hostapd.conf", template_dir);

    char *config_text = rd_render_template_file(template_path, vars, ARRAY_SIZE(vars));

    if (config_text == NULL)
    {
        return NULL;
    }

    int config_fd =
        rd_create_memfd_file("hostapd.conf", config_text, config_path, sizeof(config_path));

    rd_secure_wipe(config_text, os_strlen(config_text));
    free(config_text);
    if (config_fd < 0)
    {
        return NULL;
    }

    /* 内部で config_read_cb を呼ぶ */
    struct hostapd_iface *iface = hostapd_init(&lab_switch.interfaces, config_path);

    close(config_fd);
    if (iface == NULL)
    {
        return NULL;
    }
    iface->interfaces = &lab_switch.interfaces;
    iface->bss[0]->sta_authorized_cb = on_station_authorized;
    iface->bss[0]->sta_authorized_cb_ctx = port;
    return iface;
}

/**
 * @brief NIC と RADIUS への経路を起動前に確かめる。
 * @details アクセス NIC と RADIUS 側 NIC の取り違えや、別の NIC から RADIUS へ出る経路を、
 *          ポートを開く前に検出する。
 * @retval 0  問題なし。
 * @retval -1 問題あり（理由をログに出す）。
 */
static int check_network_topology(void)
{
    const char *radius_if = rd_config_get_required("radius_if");
    const char *nas_addr = rd_config_get_required("nas_addr");
    const char *radius_addr = rd_config_get_required("radius_addr");
    char route_source[INET_ADDRSTRLEN];

    if (strcmp(lab_switch.ports[0].ifname, lab_switch.ports[1].ifname) == 0)
    {
        rd_log(LOG_TAG, "port_a and port_b must differ (%s)", lab_switch.ports[0].ifname);
        return -1;
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        const char *port_ifname = lab_switch.ports[i].ifname;

        if (if_nametoindex(port_ifname) == 0)
        {
            rd_log(LOG_TAG, "access NIC %s not found", port_ifname);
            return -1;
        }
        if (strcmp(port_ifname, radius_if) == 0 || strcmp(port_ifname, lab_switch.bridge) == 0)
        {
            rd_log(LOG_TAG, "access NIC %s must not be radius_if or the bridge", port_ifname);
            return -1;
        }
    }
    if (strcmp(radius_if, lab_switch.bridge) == 0 || if_nametoindex(radius_if) == 0)
    {
        rd_log(LOG_TAG, "radius_if %s not found or is the bridge", radius_if);
        return -1;
    }
    if (rd_interface_has_ipv4(radius_if, nas_addr) != 1)
    {
        rd_log(LOG_TAG, "nas_addr %s is not assigned to radius_if %s", nas_addr, radius_if);
        return -1;
    }
    if (rd_route_source_address(radius_addr, rd_config_get_int("radius_port", DEFAULT_RADIUS_PORT),
                                route_source, sizeof(route_source)) < 0)
    {
        rd_log(LOG_TAG, "no route to RADIUS %s", radius_addr);
        return -1;
    }
    if (strcmp(route_source, nas_addr) != 0)
    {
        rd_log(LOG_TAG, "route to RADIUS %s uses source %s, not nas_addr %s", radius_addr,
               route_source, nas_addr);
        return -1;
    }
    rd_log(LOG_TAG, "access NICs A=%s B=%s; RADIUS %s via %s from %s", lab_switch.ports[0].ifname,
           lab_switch.ports[1].ifname, radius_addr, radius_if, nas_addr);
    return 0;
}

/**
 * @brief SIGINT/SIGTERM で eloop を止める。
 * @param[in] signal_number シグナル番号。
 * @param[in] signal_ctx    使わない。
 */
static void on_terminate_signal(int signal_number, void *signal_ctx)
{
    (void)signal_ctx;
    rd_log(LOG_TAG, "signal %d: stopping", signal_number);
    eloop_terminate();
}

/*============================================================================
 * Private functions: 起動と終了の手順
 *===========================================================================*/

/**
 * @brief 設定ファイルと起動引数から Switch の設定を読む。
 * @details 必須項目がなければ rd_common がプロセスを終了する（終了コード 2）。
 * @param[in]  argc         main の argc（2 以上）。
 * @param[in]  argv         main の argv。
 * @param[out] template_dir テンプレートのディレクトリ。
 * @param[out] log_dir      ログのディレクトリ。
 * @retval 0  成功。
 * @retval -1 設定ファイルを読めない、または形式の誤り。
 */
static int load_settings(int argc, char *argv[], const char **template_dir, const char **log_dir)
{
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return -1;
    }
    lab_switch.ports[0].ifname = rd_config_get_required("port_a");
    lab_switch.ports[0].label = "a";
    lab_switch.ports[1].ifname = rd_config_get_required("port_b");
    lab_switch.ports[1].label = "b";
    lab_switch.bridge = rd_config_get("bridge", "br0");
    lab_switch.lease_s = rd_config_get_int("lease", DEFAULT_LEASE_S);
    if (lab_switch.lease_s < MIN_LEASE_S)
    {
        lab_switch.lease_s = MIN_LEASE_S;
    }
    *template_dir = rd_config_get_path("template_dir", rd_install_path("templates"));
    *log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    return 0;
}

/**
 * @brief nftables のルールセットを読み込む（全ポートが閉じた状態で始める）。
 * @param[in] template_dir テンプレートのディレクトリ。
 * @retval 0  成功。
 * @retval -1 nftables の初期化、ルールセットの生成または読み込みの失敗。
 */
static int load_packet_filter(const char *template_dir)
{
    char template_path[512];

    lab_switch.nft = nft_ctx_new(NFT_CTX_DEFAULT);
    if (lab_switch.nft == NULL)
    {
        return -1;
    }
    nft_ctx_buffer_output(lab_switch.nft);
    nft_ctx_buffer_error(lab_switch.nft);
    os_snprintf(template_path, sizeof(template_path), "%s/port.nft", template_dir);

    char *ruleset = build_ruleset(template_path);

    if (ruleset == NULL || run_nft_command(ruleset) != 0)
    {
        rd_log(LOG_TAG, "cannot load nft ruleset");
        return -1;
    }
    free(ruleset);
    return 0;
}

/**
 * @brief hostapd ライブラリの全体の初期化（ログ、EAP メソッド、eloop、乱数、シグナル、
 *        ドライバ表、hapd_interfaces）。
 * @retval 0  成功。
 * @retval -1 EAP メソッドの登録または eloop の初期化の失敗（ログに出す）。
 * @note driver_global_privs と interfaces.iface の確保失敗は検査していない（既存の挙動。
 *       docs/refactoring-report.md を参照）。
 */
static int init_hostapd_library(void)
{
    hostapd_logger_register_cb(on_hostapd_log);
    if (eap_server_register_methods() || eloop_init())
    {
        rd_log(LOG_TAG, "hostapd global init failed");
        return -1;
    }
    random_init(NULL);
    eloop_register_signal_terminate(on_terminate_signal, NULL);
    for (size_t i = 0; wpa_drivers[i] != NULL; i++)
    {
        lab_switch.driver_count++;
    }
    lab_switch.driver_global_privs = os_calloc(lab_switch.driver_count, sizeof(void *));
    os_memset(&lab_switch.interfaces, 0, sizeof(lab_switch.interfaces));
    lab_switch.interfaces.reload_config = hostapd_reload_config;
    lab_switch.interfaces.config_read_cb = hostapd_config_read;
    lab_switch.interfaces.for_each_interface = hostapd_for_each_interface;
    lab_switch.interfaces.driver_init = init_wired_driver;
    lab_switch.interfaces.global_ctrl_sock = -1;
    lab_switch.interfaces.eloop_initialized = 1;
    dl_list_init(&lab_switch.interfaces.global_ctrl_dst);
#ifdef CONFIG_ETH_P_OUI
    dl_list_init(&lab_switch.interfaces.eth_p_oui);
#endif
    lab_switch.interfaces.iface = os_calloc(PORT_COUNT, sizeof(struct hostapd_iface *));
    return 0;
}

/**
 * @brief RADIUS 共有秘密を読み、ポートごとの hostapd インターフェースを作る。
 * @details 途中で失敗したら、そこまでに作ったものだけを interfaces に残す。
 *          共有秘密は使い終わったら消去する。
 * @param[in] template_dir テンプレートのディレクトリ。
 * @retval 0  共有秘密を読めた（インターフェースの作成結果は interfaces.count で分かる）。
 * @retval -1 共有秘密を読めない。
 */
static int create_port_interfaces(const char *template_dir)
{
    char radius_secret[256];

    if (rd_read_secret_file(rd_config_get_path("secret_file", NULL), radius_secret,
                            sizeof(radius_secret)) < 0)
    {
        return -1;
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        lab_switch.ports[i].iface =
            create_port_interface(&lab_switch.ports[i], template_dir, radius_secret);
        if (lab_switch.ports[i].iface == NULL)
        {
            break;
        }
        lab_switch.interfaces.iface[lab_switch.interfaces.count++] = lab_switch.ports[i].iface;
    }
    rd_secure_wipe(radius_secret, sizeof(radius_secret));
    return 0;
}

/**
 * @brief 全ポートのドライバと hostapd インターフェースを起動する。
 * @retval 0 すべてのポートを起動できた。
 * @retval 1 作れなかったポートがある、または起動に失敗した（プロセスの終了コード）。
 */
static int start_port_interfaces(void)
{
    lab_switch.interfaces.terminate_on_error = lab_switch.interfaces.count;
    if (lab_switch.interfaces.count != PORT_COUNT)
    {
        return 1;
    }
    for (size_t i = 0; i < lab_switch.interfaces.count; i++)
    {
        if (init_wired_driver(lab_switch.interfaces.iface[i]) ||
            hostapd_setup_interface(lab_switch.interfaces.iface[i]))
        {
            return 1;
        }
    }
    return 0;
}

/**
 * @brief 全ポートを閉じてから hostapd を解放する。
 * @details 先にポートを閉じるのは、解放の途中で異常終了してもポートが開いたまま
 *          にならないようにするため（fail-closed）。
 */
static void shutdown_switch(void)
{
    close_all_ports();
    rd_log(LOG_TAG, "ports closed (forward policy drop remains)");
    eloop_cancel_timeout(on_lease_refresh, NULL, NULL);
    for (size_t i = 0; i < lab_switch.interfaces.count; i++)
    {
        lab_switch.interfaces.iface[i]->driver_ap_teardown = 0;
        hostapd_interface_deinit_free(lab_switch.interfaces.iface[i]);
    }
    os_free(lab_switch.interfaces.iface);
    for (size_t i = 0; wpa_drivers[i] != NULL && lab_switch.driver_global_privs != NULL; i++)
    {
        if (lab_switch.driver_global_privs[i] != NULL)
        {
            wpa_drivers[i]->global_deinit(lab_switch.driver_global_privs[i]);
        }
    }
    os_free(lab_switch.driver_global_privs);
    random_deinit();
    eloop_destroy();
    eap_server_unregister_methods();
    nft_ctx_free(lab_switch.nft);
    rd_log(LOG_TAG, "stopped");
    os_program_deinit();
}

/*============================================================================
 * Public functions
 *===========================================================================*/

/**
 * @brief rd-switch のエントリポイント。
 * @details 手順: 1. 全ポートを閉じた nftables を読み込み、ブリッジを用意する。
 *          2. ポートごとに hostapd の NAS を起動し、eloop を回す。
 *          3. 全ポートを閉じてから hostapd を解放する。
 * @param[in] argc 引数の数。
 * @param[in] argv `CONFIG [KEY=VALUE...]`。
 * @retval 0 正常終了。
 * @retval 1 起動の失敗。
 * @retval 2 使い方・設定の誤り。
 */
int main(int argc, char *argv[])
{
    const char *template_dir;
    const char *log_dir;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (load_settings(argc, argv, &template_dir, &log_dir) < 0)
    {
        return 2;
    }
    if (rd_log_start_tee(log_dir, "switch") < 0)
    {
        return 1;
    }
    if (check_network_topology() < 0)
    {
        return 1;
    }
    if (os_program_init())
    {
        return 1;
    }
    wpa_debug_timestamp = 1;
    wpa_debug_level = MSG_INFO; /* 鍵を出力しない */

    /* 1. どのポートもブリッジに入れる前に閉じておく。 */
    if (load_packet_filter(template_dir) < 0)
    {
        return 1;
    }
    if (setup_bridge() < 0)
    {
        close_all_ports();
        return 1;
    }
    rd_log(LOG_TAG, "bridge %s ports %s %s up; all ports unauthorized; log %s", lab_switch.bridge,
           lab_switch.ports[0].ifname, lab_switch.ports[1].ifname, rd_log_file_path());

    /* 2. hostapd ライブラリ: イベントループ、ドライバ、ポートごとに1つの NAS。 */
    if (init_hostapd_library() < 0)
    {
        close_all_ports();
        return 1;
    }
    if (create_port_interfaces(template_dir) < 0)
    {
        close_all_ports();
        return 1;
    }
    lab_switch.exit_code = start_port_interfaces();
    if (lab_switch.exit_code == 0)
    {
        eloop_register_timeout(lease_refresh_interval_s(), 0, on_lease_refresh, NULL, NULL);
        rd_log(LOG_TAG, "ready: embedded hostapd %s NAS on %s %s (RADIUS %s:%s)", VERSION_STR,
               lab_switch.ports[0].ifname, lab_switch.ports[1].ifname,
               rd_config_get_required("radius_addr"),
               rd_config_get("radius_port", DEFAULT_RADIUS_PORT_TEXT));
        eloop_run();
    }
    else
    {
        rd_log(LOG_TAG, "hostapd interface setup failed");
    }

    /* 3. 全ポートを閉じてから hostapd を解放する。 */
    shutdown_switch();
    return lab_switch.exit_code;
}
