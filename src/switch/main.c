/**
 * @file    main.c
 * @brief   rd-switch: 予備確認用の Linux Switch（プロファイル B-L）。
 * @details 評価対象の商用 Switch は機器の標準機能を使う。このプログラムは商用 Switch の
 *          代わりにはならない。
 *
 *          hostapd 2.12 を組み込む（hostapd/main.o を除いたオブジェクトをリンクする。
 *          src/switch/Makefile を参照）。アクセスポートごとに hostapd のインターフェースを
 *          2 つ使い、このプロセスの eloop で動かす。
 *          - 認証用: wired ドライバ。802.1X Authenticator / RADIUS NAS。常に動く。
 *          - KaY 用: macsec_linux ドライバ。標準 MKA。端末を認可した後にだけ動かす。SAK の
 *                    生成・配布は hostapd、暗号化と復号はカーネル。
 *
 *          CAK/CKN は、端末の EAP-TLS セッションの MSK と EAP Session-Id から hostapd が
 *          導出する（ieee802_1x_notify_create_actor_hapd）。本ファイルは鍵の値を読まず、
 *          どのセッションから導出するかだけを決める。EAP セッションが変われば KaY を作り
 *          直し、MKA が失効したセッションの認可は取り消す（再認証が必要になる）。
 *
 *          MACsec はポートごとに Switch で終端する。ブリッジには MACsec 仮想 NIC
 *          （macsec-a、macsec-b）だけを入れ、物理 NIC は入れない。物理 NIC の入口では、
 *          EAPOL、MKA、MACsec 以外のフレームを nftables が捨てる。
 *
 *          転送は、認証・認可・MKA・送受信 SA・リンクの状態を別々に管理し、すべてが成立して
 *          いるポートにだけ許す（update_forwarding）。hostapd は MKA と SA の変化を通知
 *          しないので、MONITOR_INTERVAL_US ごとに読む。メニュー、標準入力、外部コマンドは
 *          使わない。
 *
 *          fail-closed: 転送は止めた状態で始まる。許可したポートはリース付きの set
 *          要素で、このプロセスが更新し続ける。プロセスが異常終了・停止するとリース
 *          切れで転送が止まる。終了時は全ポートの転送を止める。
 *
 *          NIC の役割は設定で明示する: A/B 側のアクセス NIC（port_a、port_b）と、RADIUS
 *          への NIC（radius_if）。RADIUS 宛ての送信元は nas_addr とし、起動時にその経路を
 *          カーネルの経路表で確認する。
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
#include "ap/ieee802_1x.h"
#include "ap/sta_info.h"
#include "ap/wpa_auth_kay.h"
#include "eapol_auth/eapol_auth_sm.h"
#include "eapol_auth/eapol_auth_sm_i.h"
#include "config_file.h"
#include "eap_register.h"
#include "eap_server/eap.h"
#include "eap_server/eap_methods.h"

#include "macsec_link.h"
#include "rd_common.h"
#include "rd_eap_session.h"
#include "rd_macsec_cipher.h"
#include "rd_mka_status.h"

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

/** 転送を許した MACsec 仮想 NIC を入れる nftables の set（templates/port.nft で定義）。 */
#define NFT_FORWARD_PORTS_SET "bridge rd_lab forward_ports"

/** ブリッジの group_fwd_mask の値。リンクローカルのグループ宛てフレームを転送しない。 */
#define BRIDGE_GROUP_FWD_MASK_NONE "0"

/** 認証・認可・MKA・SA・リンクの状態を読む間隔（マイクロ秒）。 */
#define MONITOR_INTERVAL_US 200000

/** MKA の Key Server の優先度の既定値と範囲。255 は「Key Server にならない」（端末の値）。 */
#define DEFAULT_MKA_PRIORITY 16
#define MAX_MKA_PRIORITY 254

/**
 * セッションの MKA が成立しない（一度も成立しない）ときに、セッションを終えるまでの秒数。
 * EAP 由来の CAK では、hostapd の KaY は対向がいないと約 6 秒で参加者を消し、応答がないと
 * 5 回（約 10 秒）で MKPDU の送信をやめる。それより長く待っても成立しない。
 */
#define MKA_SESSION_TIMEOUT_S 12

/** 事象ログ・通常ログのタグ。 */
#define LOG_TAG "switch"

/** hostapd のログ（HOSTAPD_MODULE_RADIUS）のうち、RADIUS 要求の集計に使う文言。 */
#define HAPD_RADIUS_SENT "Sending RADIUS message to authentication"
#define HAPD_RADIUS_RECEIVED "Received RADIUS packet matched"
#define HAPD_RADIUS_RESENT "Resending RADIUS message"
#define HAPD_RADIUS_NO_RESPONSE "No response from Authentication server"

/** hostapd のログ（IEEE 802.1X）のうち、ポートの状態変化の契機に使う文言。 */
#define HAPD_EAPOL_LOGOFF "received EAPOL-Logoff from STA"
#define HAPD_AUTH_SUCCESS "authenticated - EAP type"
#define HAPD_AUTH_FAILURE "authentication failed - EAP type"
#define HAPD_DEAUTHENTICATED "deauthenticated due to "

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** 転送を許す条件。すべて true のときだけ転送する。 */
struct forwarding_conditions
{
    bool eap_authenticated;  /**< 認可した端末の EAP 認証が成功している */
    bool station_authorized; /**< hostapd がポートを認可している */
    bool mka_established; /**< KaY が端末を Live Peer とし、MACsec の使用を決めている */
    bool sa_enabled;      /**< 使用中の送信 SA と受信 SA が両方ある */
    bool link_up;         /**< 物理 NIC のリンクがある */
    bool has_required_cipher; /**< KaY とカーネルの仮想 NIC の両方が GCM-AES-256 */
};

/** アクセスポート 1 つの状態。 */
struct access_port
{
    const char *ifname;                      /**< アクセス NIC（物理 NIC）の名前 */
    const char *macsec_ifname;               /**< 対応する MACsec 仮想 NIC の名前 */
    const char *label;                       /**< a / b。秘密のディレクトリ名に使う */
    struct hostapd_iface *auth_iface;        /**< 認証用の hostapd インターフェース */
    struct hostapd_iface *kay_iface;         /**< KaY 用。動いていなければ NULL */
    struct forwarding_conditions conditions; /**< 直近に読んだ、転送を許す条件 */
    bool is_forwarding; /**< nftables の set に入っている（転送を許可している） */
    bool kay_start_failed; /**< KaY の起動に失敗した。このセッションでは再試行しない */
    bool is_key_server;   /**< Switch がこのリンクの Key Server（記録用） */
    long carrier_changes; /**< 直近に読んだリンクの変化回数 */

    /* 認可した EAP セッション。MKA の CAK/CKN はこのセッションからだけ導出する。 */
    u8 station_addr[ETH_ALEN]; /**< 認可した端末の MAC。station_authorized のとき有効 */
    struct rd_eap_session_id session_id; /**< KaY を起動したセッションの EAP Session-Id */
    struct os_reltime session_start_time; /**< KaY を起動した（起動に失敗した）時刻 */
    bool has_established_mka; /**< このセッションで MKA と SA が成立した */
    bool has_unused_stations; /**< 認可した端末のほかに、使わない端末が認証を通っている */

    /* 事象ログ（rd_event）用: 直近の契機と、今回の認証での RADIUS 要求の集計。 */
    char close_trigger[160]; /**< 次に認可を解除したときに記録する契機 */
    char station_mac[18];    /**< 直近の端末 MAC（xx:xx:xx:xx:xx:xx） */
    unsigned int radius_requests_sent;
    unsigned int radius_responses_received;
    unsigned int radius_retransmissions;
};

/** Switch プロセスの状態。所有者は本ファイルだけで、eloop のスレッドからだけ触る。 */
struct switch_state
{
    struct access_port ports[PORT_COUNT];
    const char *bridge;
    const char *template_dir;
    int mka_priority; /**< MKA の Key Server の優先度 */
    struct nft_ctx *nft;
    int lease_s;
    struct hapd_interfaces interfaces;
    void **driver_global_privs; /**< wpa_drivers[] ごとの global_init の結果 */
    size_t driver_count;
    int exit_code;
};

static struct switch_state lab_switch;

static void on_monitor_ports(void *eloop_ctx, void *user_ctx);

/*============================================================================
 * Private functions: nftables
 *===========================================================================*/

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
 * @brief すべてのポートの転送を止める（set を空にする）。
 */
static void block_all_ports(void)
{
    run_nft_command("flush set " NFT_FORWARD_PORTS_SET);
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        lab_switch.ports[i].is_forwarding = false;
    }
}

/**
 * @brief ポートの転送をリース付きで許す（set に要素を追加する）。
 * @param[in] port 転送を許すポート。
 * @retval 0      成功。
 * @retval 0 以外 nftables の失敗。
 */
static int allow_forwarding_with_lease(const struct access_port *port)
{
    char command[256];

    os_snprintf(command, sizeof(command),
                "add element " NFT_FORWARD_PORTS_SET " { \"%s\" timeout %ds }\n",
                port->macsec_ifname, lab_switch.lease_s);
    return run_nft_command(command);
}

/**
 * @brief 転送を許しているポートのリースを更新する。
 * @details 1 回のバッチで delete と add を行い、リースを不可分に更新する。
 * @param[in] port 更新するポート。
 * @retval 0      成功。
 * @retval 0 以外 nftables の失敗。
 */
static int refresh_forwarding_lease(const struct access_port *port)
{
    char command[256];

    os_snprintf(command, sizeof(command),
                "delete element " NFT_FORWARD_PORTS_SET " { \"%s\" }\n"
                "add element " NFT_FORWARD_PORTS_SET " { \"%s\" timeout %ds }\n",
                port->macsec_ifname, port->macsec_ifname, lab_switch.lease_s);
    return run_nft_command(command);
}

/**
 * @brief ポートの転送を止める。止められなければ全ポートの転送を止める（fail-closed）。
 * @param[in,out] port 転送を止めるポート。
 */
static void block_forwarding(struct access_port *port)
{
    char command[128];

    os_snprintf(command, sizeof(command), "delete element " NFT_FORWARD_PORTS_SET " { \"%s\" }\n",
                port->macsec_ifname);
    if (run_nft_command(command) != 0)
    {
        /* このポートだけを止められなかった: 全ポートを止める。 */
        block_all_ports();
        rd_log(LOG_TAG, "cannot block %s: forwarding stopped on all ports", port->ifname);
    }
    port->is_forwarding = false;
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
 * @brief テンプレート（port.nft）から nftables のルールセットを作る。
 * @param[in] template_path テンプレートのパス。
 * @return ルールセットの文字列（呼び出し側が free する）。失敗時は NULL。
 */
static char *build_ruleset(const char *template_path)
{
    const struct rd_template_var vars[] = {
        {"PORT_A", lab_switch.ports[0].ifname},
        {"PORT_B", lab_switch.ports[1].ifname},
        {"MACSEC_A", lab_switch.ports[0].macsec_ifname},
        {"MACSEC_B", lab_switch.ports[1].macsec_ifname},
    };

    return rd_render_template_file(template_path, vars, ARRAY_SIZE(vars));
}

/*============================================================================
 * Private functions: MACsec 仮想 NIC とブリッジ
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
 * @brief ブリッジがなければ作り、端末間の中継だけをする設定にする。
 * @details リンクローカルのグループ宛てフレーム（EAPOL・MKA）の転送、STP、IPv6 を止める。
 * @param[in] sock ioctl 用のソケット。
 * @retval 0  成功。
 * @retval -1 ブリッジを作れない、または group_fwd_mask を設定できない。
 */
static int create_bridge(int sock)
{
    char path[256];

    if (if_nametoindex(lab_switch.bridge) == 0 && ioctl(sock, SIOCBRADDBR, lab_switch.bridge) < 0)
    {
        rd_log(LOG_TAG, "cannot create bridge %s: %s", lab_switch.bridge, strerror(errno));
        return -1;
    }
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/group_fwd_mask", lab_switch.bridge);
    if (write_text_file(path, BRIDGE_GROUP_FWD_MASK_NONE) < 0)
    {
        rd_log(LOG_TAG, "cannot set group_fwd_mask of %s", lab_switch.bridge);
        return -1;
    }
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/stp_state", lab_switch.bridge);
    write_text_file(path, "0");
    disable_ipv6(lab_switch.bridge);
    return set_interface_up(sock, lab_switch.bridge);
}

/**
 * @brief ブリッジのポートを追加または削除する。
 * @param[in] sock    ioctl 用のソケット。
 * @param[in] request SIOCBRADDIF または SIOCBRDELIF。
 * @param[in] ifname  対象のインターフェース名。
 * @retval 0  成功。
 * @retval -1 失敗（errno）。
 */
static int change_bridge_port(int sock, unsigned long request, const char *ifname)
{
    struct ifreq ifr;

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, lab_switch.bridge, IFNAMSIZ);
    ifr.ifr_ifindex = (int)if_nametoindex(ifname);
    return ioctl(sock, request, &ifr);
}

/**
 * @brief アクセスポートの MACsec 仮想 NIC を作り、ブリッジに入れる。
 * @details 物理 NIC がブリッジに入っていれば外す（端末間 MACsec の版が残したもの）。前回の
 *          異常終了で残った仮想 NIC は、古い SA ごと削除して作り直す。仮想 NIC を up に
 *          するのは、MKA が成立したときの hostapd のドライバ。
 * @param[in] sock ioctl 用のソケット。
 * @param[in] port 対象のポート。
 * @retval 0  成功。
 * @retval -1 失敗（理由をログに出す）。
 */
static int setup_access_port(int sock, const struct access_port *port)
{
    disable_ipv6(port->ifname);
    if (change_bridge_port(sock, SIOCBRDELIF, port->ifname) == 0)
    {
        rd_log(LOG_TAG, "removed access NIC %s from bridge %s", port->ifname, lab_switch.bridge);
    }
    if (rd_macsec_link_delete(port->macsec_ifname) < 0 ||
        rd_macsec_link_create(port->macsec_ifname, port->ifname) < 0)
    {
        return -1;
    }
    disable_ipv6(port->macsec_ifname);
    if (change_bridge_port(sock, SIOCBRADDIF, port->macsec_ifname) < 0)
    {
        rd_log(LOG_TAG, "cannot add %s to %s: %s", port->macsec_ifname, lab_switch.bridge,
               strerror(errno));
        return -1;
    }
    if (set_interface_up(sock, port->ifname) < 0)
    {
        rd_log(LOG_TAG, "cannot bring up %s: %s", port->ifname, strerror(errno));
        return -1;
    }
    return 0;
}

/**
 * @brief 全ポートの MACsec 仮想 NIC を削除する。
 */
static void delete_macsec_links(void)
{
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        rd_macsec_link_delete(lab_switch.ports[i].macsec_ifname);
    }
}

/**
 * @brief ブリッジと、全ポートの MACsec 仮想 NIC を用意する。
 * @pre nftables のルールセットを読み込み済み（転送は止まっている）。
 * @retval 0  成功。
 * @retval -1 失敗（作った仮想 NIC は削除する）。
 */
static int setup_bridge(void)
{
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (sock < 0)
    {
        return -1;
    }

    int result = create_bridge(sock);

    for (size_t i = 0; i < PORT_COUNT && result == 0; i++)
    {
        result = setup_access_port(sock, &lab_switch.ports[i]);
    }
    close(sock);
    if (result < 0)
    {
        delete_macsec_links();
    }
    return result;
}

/**
 * @brief NIC の sysfs の数値を読む。
 * @param[in]  ifname    インターフェース名。
 * @param[in]  attribute /sys/class/net/<ifname>/ の下のファイル名。
 * @param[out] value     読んだ値。失敗時は変えない。
 * @retval 0  成功。
 * @retval -1 読めない（NIC がない、または carrier のように down の間は読めない項目）。
 */
static int read_link_attribute(const char *ifname, const char *attribute, long *value)
{
    char path[256];
    long number;

    os_snprintf(path, sizeof(path), "/sys/class/net/%s/%s", ifname, attribute);

    FILE *file = fopen(path, "r");

    if (file == NULL)
    {
        return -1;
    }

    int matched = fscanf(file, "%ld", &number);

    fclose(file);
    if (matched != 1)
    {
        return -1;
    }
    *value = number;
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
 * @brief 転送を許す条件がすべて成立しているかを判定する。
 * @param[in] conditions 条件。
 * @retval true すべて成立している。
 */
static bool is_forwarding_permitted(const struct forwarding_conditions *conditions)
{
    return conditions->eap_authenticated && conditions->station_authorized &&
           conditions->mka_established && conditions->sa_enabled && conditions->link_up &&
           conditions->has_required_cipher;
}

/**
 * @brief 転送を許す条件をログ用の文字列にする。
 * @param[in]  conditions  条件。
 * @param[out] buffer      書き込み先。
 * @param[in]  buffer_size buffer の容量（バイト）。
 * @return buffer。
 */
static const char *format_conditions(const struct forwarding_conditions *conditions, char *buffer,
                                     size_t buffer_size)
{
    os_snprintf(buffer, buffer_size, "eap=%s authorized=%s mka=%s sa=%s link=%s aes256=%s",
                conditions->eap_authenticated ? "yes" : "no",
                conditions->station_authorized ? "yes" : "no",
                conditions->mka_established ? "yes" : "no", conditions->sa_enabled ? "yes" : "no",
                conditions->link_up ? "yes" : "no", conditions->has_required_cipher ? "yes" : "no");
    return buffer;
}

/**
 * @brief ポートの条件に合わせて、転送を許す、または止める。
 * @details 転送を許すのは本関数だけ。許す・止めるが変わったときだけ記録する。
 * @param[in,out] port ポート。
 */
static void update_forwarding(struct access_port *port)
{
    const bool permitted = is_forwarding_permitted(&port->conditions);
    char target[64];
    char conditions[96];

    if (permitted == port->is_forwarding)
    {
        return;
    }
    format_port_target(port, target, sizeof(target));
    format_conditions(&port->conditions, conditions, sizeof(conditions));
    if (!permitted)
    {
        block_forwarding(port);
        rd_log(LOG_TAG, "port %s forwarding blocked (%s)", port->ifname, conditions);
        rd_event(LOG_TAG, "データ転送", target, "遮断", "%s", conditions);
        return;
    }
    if (allow_forwarding_with_lease(port) != 0)
    {
        /* 閉じたまま。次の監視周期でもう一度試みる。 */
        rd_log(LOG_TAG, "port %s could not be opened for forwarding", port->ifname);
        rd_event(LOG_TAG, "データ転送", target, "許可できない",
                 "nftables の更新に失敗（遮断のまま）");
        return;
    }
    port->is_forwarding = true;
    rd_log(LOG_TAG, "port %s forwarding allowed via %s (%s), lease %ds", port->ifname,
           port->macsec_ifname, conditions, lab_switch.lease_s);
    rd_event(LOG_TAG, "データ転送", target, "許可", "%s", conditions);
}

/**
 * @brief 監視をすぐに 1 回行うように予約する。
 * @details hostapd のコールバックの中で hostapd のインターフェースを作成・削除しないため、
 *          KaY の起動と停止は eloop に戻ってから on_monitor_ports で行う。
 */
static void schedule_monitor_now(void)
{
    eloop_cancel_timeout(on_monitor_ports, NULL, NULL);
    eloop_register_timeout(0, 0, on_monitor_ports, NULL, NULL);
}

/**
 * @brief 認可した端末の、認証用インターフェースの情報を探す。
 * @param[in] port ポート。
 * @param[in] addr 端末の MAC アドレス。
 * @return 端末の情報。Authenticator PAE が AUTHENTICATED でなければ（再認証中を含む）NULL。
 */
static struct sta_info *find_authenticated_station(const struct access_port *port, const u8 *addr)
{
    struct sta_info *sta = ap_get_sta(port->auth_iface->bss[0], addr);

    if (sta == NULL || sta->eapol_sm == NULL ||
        sta->eapol_sm->auth_pae_state != AUTH_PAE_AUTHENTICATED)
    {
        return NULL;
    }
    return sta;
}

/**
 * @brief 認可した端末の認可が解除されたことを記録し、その場で転送を止める。
 * @details KaY の停止（鍵の消去）は、監視を予約して hostapd のコールバックの外で行う。
 * @param[in,out] port ポート。
 */
static void handle_authorization_removed(struct access_port *port)
{
    char target[64];

    port->conditions.station_authorized = false;
    port->conditions.eap_authenticated = false;
    update_forwarding(port);
    rd_log(LOG_TAG, "port %s unauthorized (station " MACSTR ")", port->ifname,
           MAC2STR(port->station_addr));
    os_snprintf(port->station_mac, sizeof(port->station_mac), MACSTR, MAC2STR(port->station_addr));
    rd_event(
        LOG_TAG, "ポート認可", format_port_target(port, target, sizeof(target)), "解除", "契機=%s",
        port->close_trigger[0] != '\0' ? port->close_trigger : "不明（直前に hostapd の事象なし）");
    schedule_monitor_now();
}

/**
 * @brief 端末の認可・認可解除を受ける（hostapd の sta_authorized_cb）。
 * @details ポートを使えるのは、先に認可された 1 台だけ。その端末の EAP セッションに MKA を
 *          結び付けるため、ほかの端末が認証を通っても認可を引き継がせない。認可だけでは
 *          転送を許さない（MKA と SA の成立を監視が確かめる）。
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
    const bool is_port_in_use = port->conditions.station_authorized;
    const bool is_port_station = os_memcmp(port->station_addr, addr, ETH_ALEN) == 0;
    char target[64];

    (void)p2p_dev_addr;
    (void)ip;
    if (!authorized)
    {
        if (is_port_in_use && is_port_station)
        {
            handle_authorization_removed(port);
        }
        return;
    }
    if (is_port_in_use)
    {
        if (!is_port_station)
        {
            port->has_unused_stations = true;
            rd_log(LOG_TAG, "port %s already in use: station " MACSTR " is not served",
                   port->ifname, MAC2STR(addr));
        }
        return;
    }

    os_memcpy(port->station_addr, addr, ETH_ALEN);
    port->conditions.station_authorized = true;
    rd_log(LOG_TAG, "port %s authorized (station " MACSTR ")", port->ifname, MAC2STR(addr));
    os_snprintf(port->station_mac, sizeof(port->station_mac), MACSTR, MAC2STR(addr));
    /* 認可の通知は 802.1X の認証成功（Access-Accept）でだけ来る。 */
    rd_event(LOG_TAG, "ポート認可", format_port_target(port, target, sizeof(target)), "認可",
             "契機=802.1X 認証成功（RADIUS Access-Accept）。転送は MKA と SA の成立まで遮断");
    port->close_trigger[0] = '\0';
    schedule_monitor_now();
}

/**
 * @brief 転送を許しているポートのリースを更新する（eloop のタイムアウトとして周期実行）。
 * @details 更新に失敗したポートは転送を止める（fail-closed）。条件が成立していれば、次の
 *          監視周期がもう一度許可を試みる。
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

        if (port->is_forwarding && refresh_forwarding_lease(port) != 0)
        {
            block_forwarding(port);
            rd_log(LOG_TAG, "lease refresh failed: %s blocked", port->ifname);
            rd_event(LOG_TAG, "データ転送", port->ifname, "遮断", "契機=リースの更新に失敗");
        }
    }
    eloop_register_timeout(lease_refresh_interval_s(), 0, on_lease_refresh, NULL, NULL);
}

/**
 * @brief hostapd の BSS に対応するアクセスポートを探す。
 * @param[in] hapd hostapd の BSS（NULL 可）。
 * @return ポート。KaY 用の BSS、または見つからなければ NULL。
 */
static struct access_port *find_port_by_hapd(const struct hostapd_data *hapd)
{
    if (hapd == NULL || hapd->conf == NULL)
    {
        return NULL;
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        if (hapd->conf->ieee802_1x && os_strcmp(lab_switch.ports[i].ifname, hapd->conf->iface) == 0)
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
 *          閉じたときの事象ログ（on_station_authorized）で使う。
 * @param[in,out] port ポート。
 * @param[in]     text hostapd のログの本文。
 */
static void record_8021x_log(struct access_port *port, const char *text)
{
    char target[64];

    if (os_strcmp(text, HAPD_EAPOL_LOGOFF) == 0)
    {
        os_strlcpy(port->close_trigger, "端末からの EAPOL-Logoff", sizeof(port->close_trigger));
        rd_event(LOG_TAG, "802.1X", format_port_target(port, target, sizeof(target)),
                 "EAPOL-Logoff受信", "端末が切断を通知");
    }
    else if (starts_with(text, HAPD_AUTH_SUCCESS))
    {
        rd_event(LOG_TAG, "802.1X 認証", format_port_target(port, target, sizeof(target)), "成功",
                 "RADIUS Access-Accept。要求 %u 件、応答 %u 件、再送 %u 件",
                 port->radius_requests_sent, port->radius_responses_received,
                 port->radius_retransmissions);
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
 * @brief hostapd のドライバを初期化する（hapd_interfaces の driver_init）。
 * @details hostapd main.c の（static な）hostapd_driver_init のうち、MLD を使わない
 *          有線ポートに当てはまる部分。
 * @param[in,out] iface 初期化する hostapd インターフェース。
 * @retval 0  成功。
 * @retval -1 失敗。
 */
static int init_interface_driver(struct hostapd_iface *iface)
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
 * @brief テンプレートから hostapd の設定を作り、hostapd のインターフェースを作る。
 * @details 設定は秘密（RADIUS 共有秘密）を含みうるので、memfd に置いてパスで渡し、
 *          ディスクには書かない。展開した文字列は渡した後に消去する。
 * @param[in] template_name テンプレートのファイル名（template_dir の下）。
 * @param[in] vars          置換変数。
 * @param[in] var_count     vars の要素数。
 * @return 作ったインターフェース。失敗時は NULL。
 */
static struct hostapd_iface *create_hostapd_interface(const char *template_name,
                                                      const struct rd_template_var *vars,
                                                      size_t var_count)
{
    char template_path[512];
    char config_path[64];

    os_snprintf(template_path, sizeof(template_path), "%s/%s", lab_switch.template_dir,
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

    /* 内部で config_read_cb を呼ぶ */
    struct hostapd_iface *iface = hostapd_init(&lab_switch.interfaces, config_path);

    close(config_fd);
    if (iface != NULL)
    {
        iface->interfaces = &lab_switch.interfaces;
    }
    return iface;
}

/**
 * @brief ポートの認証用の hostapd インターフェースを作る。
 * @param[in,out] port          対象のポート。
 * @param[in]     radius_secret RADIUS 共有秘密。
 * @return 作ったインターフェース。失敗時は NULL。
 */
static struct hostapd_iface *create_auth_interface(struct access_port *port,
                                                   const char *radius_secret)
{
    const struct rd_template_var vars[] = {
        {"PORT", port->ifname},
        {"NAS_ADDR", rd_config_get_required("nas_addr")},
        {"RADIUS_ADDR", rd_config_get_required("radius_addr")},
        {"RADIUS_PORT", rd_config_get("radius_port", DEFAULT_RADIUS_PORT_TEXT)},
        {"RADIUS_SECRET", radius_secret},
        {"RADIUS_IF", rd_config_get_required("radius_if")},
    };
    struct hostapd_iface *iface = create_hostapd_interface("hostapd.conf", vars, ARRAY_SIZE(vars));

    if (iface != NULL)
    {
        iface->bss[0]->sta_authorized_cb = on_station_authorized;
        iface->bss[0]->sta_authorized_cb_ctx = port;
    }
    return iface;
}

/*============================================================================
 * Private functions: KaY（MKA）の起動・停止とポートの監視
 *===========================================================================*/

/**
 * @brief KaY を止め、その hostapd インターフェースを解放する。
 * @details KaY が持つ CAK・ICK・KEK・SAK は hostapd が消去し、SA はドライバが
 *          削除する。MACsec 仮想 NIC は残る（rd-switch が作ったもの）。
 * @param[in,out] port 対象のポート。KaY が動いていなければ何もしない。
 */
static void stop_kay(struct access_port *port)
{
    if (port->kay_iface == NULL)
    {
        return;
    }
    port->kay_iface->driver_ap_teardown = 0;
    hostapd_interface_deinit_free(port->kay_iface);
    port->kay_iface = NULL;
    port->is_key_server = false;
    port->session_id.length = 0;
    rd_log(LOG_TAG, "port %s KaY stopped", port->ifname);
}

/**
 * @brief 認可した端末の EAP セッションから、RADIUS が配送した鍵素材の形式を確かめる。
 * @details RFC 7268 2.2 に従い、要求した EAP-Key-Name がない Access-Accept は拒否と同じに
 *          扱う。鍵の値は読まない（有無と長さだけを見る）。
 * @param[in]  sta        認証を通った端末。
 * @param[out] session_id EAP Session-Id。
 * @retval true  EAP-TLS の Session-Id と、64 バイトの MSK がある。
 * @retval false どちらかがない、または長さ・形式が違う。
 */
static bool read_session_keying(const struct sta_info *sta, struct rd_eap_session_id *session_id)
{
    size_t id_length = 0;
    const u8 *id = ieee802_1x_get_session_id(sta->eapol_sm, &id_length);
    const struct eap_eapol_interface *eap_if = sta->eapol_sm->eap_if;

    return rd_eap_session_id_set(session_id, id, id_length) && eap_if->eapKeyAvailable &&
           eap_if->eapKeyData != NULL && eap_if->eapKeyDataLen == RD_EAP_MSK_LENGTH;
}

/**
 * @brief 端末の EAP セッションから CAK/CKN を導出し、ポートの KaY（MKA）を起動する。
 * @details 鍵の取り出し、IEEE 802.1X の鍵導出、参加者の作成は hostapd の関数が行い、鍵の
 *          値は本ファイルに渡らない。認証用インターフェースでは KaY を持たないので、
 *          端末（sta）を KaY 用のインターフェースの KaY に結び付ける。
 * @param[in,out] port 対象のポート。
 * @param[in]     sta  認可した端末（認証用インターフェースのもの）。
 * @pre port->kay_iface == NULL。
 * @retval 0  成功。
 * @retval -1 失敗（KaY は動いていない）。
 */
static int start_kay(struct access_port *port, struct sta_info *sta)
{
    char priority[16];
    const struct rd_template_var vars[] = {
        {"PORT", port->ifname},
        {"MKA_PRIORITY", priority},
    };

    os_snprintf(priority, sizeof(priority), "%d", lab_switch.mka_priority);
    port->kay_iface = create_hostapd_interface("kay.conf", vars, ARRAY_SIZE(vars));
    if (port->kay_iface == NULL)
    {
        return -1;
    }

    struct hostapd_data *hapd = port->kay_iface->bss[0];

    if (init_interface_driver(port->kay_iface) != 0 ||
        hostapd_setup_interface(port->kay_iface) != 0 ||
        ieee802_1x_alloc_kay_sm_hapd(hapd, sta) != 0 ||
        ieee802_1x_notify_create_actor_hapd(hapd, sta) == NULL)
    {
        stop_kay(port);
        return -1;
    }
    return 0;
}

/**
 * @brief 認可した端末の現在の EAP セッションで、KaY を起動する。
 * @details 鍵素材が使えない、または KaY を起動できなければ、EAP の条件を不成立にして転送を
 *          止めたままにする（事前共有鍵などへの切り替えはしない）。
 * @param[in,out] port 対象のポート。KaY は止まっていること。
 * @param[in]     sta  認可した端末。
 */
static void start_session(struct access_port *port, struct sta_info *sta)
{
    struct rd_eap_session_id session_id;
    const bool has_keying = read_session_keying(sta, &session_id);
    char target[64];
    char label[RD_EAP_SESSION_LABEL_SIZE];

    os_get_reltime(&port->session_start_time);
    port->has_established_mka = false;
    port->conditions.eap_authenticated = false;
    port->kay_start_failed = !has_keying || start_kay(port, sta) < 0;
    format_port_target(port, target, sizeof(target));
    if (port->kay_start_failed)
    {
        rd_log(LOG_TAG, "port %s KaY not started (%s): forwarding stays blocked", port->ifname,
               has_keying ? "KaY setup failed" : "missing or invalid EAP keying attributes");
        rd_event(LOG_TAG, "MKA", target, "開始失敗", "%s。転送は遮断のまま",
                 has_keying
                     ? "KaY を起動できない（hostapd のログを確認）"
                     : "Access-Accept の EAP-Key-Name か MS-MPPE の鍵がない、または長さが不正");
        return;
    }
    port->session_id = session_id;
    port->conditions.eap_authenticated = true;
    rd_eap_session_label(&session_id, label, sizeof(label));
    rd_log(LOG_TAG, "port %s KaY started (CAK/CKN from EAP session %s, key server priority %d)",
           port->ifname, label, lab_switch.mka_priority);
    rd_event(LOG_TAG, "MKA", target, "開始", "EAP セッション %s の MSK から CAK/CKN を導出", label);
}

/**
 * @brief 物理 NIC のリンクを読む。前回から一度でも変化していれば「断があった」とする。
 * @details 監視周期より短い断も、カーネルの変化回数（carrier_changes）で検出する。
 * @param[in,out] port    対象のポート。
 * @param[out]    link_up 現在リンクがあるか。
 * @retval true 前回から断があった、または現在リンクがない。
 */
static bool detect_link_loss(struct access_port *port, bool *link_up)
{
    long carrier = 0;
    long carrier_changes = -1;

    *link_up = read_link_attribute(port->ifname, "carrier", &carrier) == 0 && carrier == 1;
    if (read_link_attribute(port->ifname, "carrier_changes", &carrier_changes) < 0)
    {
        *link_up = false;
    }

    const bool has_changed = carrier_changes != port->carrier_changes;

    port->carrier_changes = carrier_changes;
    return has_changed || !*link_up;
}

/**
 * @brief ポートの端末の認可を取り消す。再び通信するには再認証が必要になる。
 * @param[in,out] port    対象のポート。
 * @param[in]     trigger 契機（事象ログ用）。
 */
static void revoke_authorization(struct access_port *port, const char *trigger)
{
    os_strlcpy(port->close_trigger, trigger, sizeof(port->close_trigger));
    port->has_unused_stations = false;
    hostapd_free_stas(port->auth_iface->bss[0]);
}

/**
 * @brief 認可した端末の EAP セッションに KaY を合わせる。
 * @details 再認証が終わって EAP Session-Id が変わっていれば、古い KaY を鍵ごと捨てて新しい
 *          セッションで作り直す。再認証の途中は、結果が出るまで古い KaY を使い続ける。
 * @param[in,out] port 対象のポート。
 */
static void synchronize_kay_with_session(struct access_port *port)
{
    struct sta_info *sta = find_authenticated_station(port, port->station_addr);
    size_t id_length = 0;

    if (!port->conditions.station_authorized)
    {
        stop_kay(port);
        port->kay_start_failed = false;
        return;
    }
    if (sta == NULL)
    {
        return;
    }

    const u8 *id = ieee802_1x_get_session_id(sta->eapol_sm, &id_length);

    if (port->kay_iface != NULL && rd_eap_session_id_equals(&port->session_id, id, id_length))
    {
        return;
    }
    if (port->kay_iface == NULL && port->kay_start_failed)
    {
        return;
    }
    if (port->kay_iface != NULL)
    {
        rd_log(LOG_TAG, "port %s re-authenticated: replacing MKA keys", port->ifname);
        /* 古い鍵の SA を消す前に、転送を止める。 */
        port->conditions.eap_authenticated = false;
        update_forwarding(port);
        stop_kay(port);
    }
    start_session(port, sta);
}

/**
 * @brief MKA が失効した、または成立しないセッションを終える。
 * @details EAP 由来の CAK では、hostapd の KaY（Key Server）は対向を失うと同じ参加者のまま
 *          復帰しない。認可を取り消し、新しい EAP セッションで鍵を作り直させる。再認証が
 *          進んでいる間は、その結果を待つ。
 * @param[in,out] port 対象のポート。
 */
static void end_failed_session(struct access_port *port)
{
    const bool is_mka_ready = port->conditions.mka_established && port->conditions.sa_enabled &&
                              port->conditions.has_required_cipher;
    struct os_reltime now;

    if (!port->conditions.station_authorized ||
        find_authenticated_station(port, port->station_addr) == NULL)
    {
        return;
    }
    if (is_mka_ready)
    {
        port->has_established_mka = true;
        return;
    }
    os_get_reltime(&now);
    if ((port->has_established_mka && !port->conditions.mka_established) ||
        os_reltime_expired(&now, &port->session_start_time, MKA_SESSION_TIMEOUT_S))
    {
        rd_log(LOG_TAG, "port %s MKA session ended: revoking authorization", port->ifname);
        revoke_authorization(port, port->has_established_mka ? "MKA の失効" : "MKA が成立しない");
    }
}

/**
 * @brief KaY の MKA・SA の状態を条件に写し、変化を記録する。
 * @param[in,out] port 対象のポート。
 */
static void update_mka_conditions(struct access_port *port)
{
    const struct ieee802_1x_kay *kay =
        port->kay_iface != NULL ? port->kay_iface->bss[0]->kay : NULL;
    const struct rd_mka_status status = rd_mka_status_collect(kay);
    const bool mka_established = status.principal && status.secured && status.live_peers > 0;
    const bool sa_enabled = status.tx_sa_enabled > 0 && status.rx_sa_enabled > 0;
    /* 暗号スイートは、設定ではなくカーネルの仮想 NIC を読んで確かめる。 */
    const bool has_required_cipher =
        status.has_required_cipher && rd_macsec_uses_required_cipher(port->macsec_ifname);
    char target[64];

    if (mka_established == port->conditions.mka_established &&
        sa_enabled == port->conditions.sa_enabled &&
        has_required_cipher == port->conditions.has_required_cipher &&
        status.key_server == port->is_key_server)
    {
        return;
    }
    port->conditions.mka_established = mka_established;
    port->conditions.sa_enabled = sa_enabled;
    port->conditions.has_required_cipher = has_required_cipher;
    port->is_key_server = status.key_server;
    rd_log(LOG_TAG,
           "port %s MKA: established=%s live_peers=%u key_server=%s tx_sa=%u rx_sa=%u aes256=%s",
           port->ifname, mka_established ? "yes" : "no", status.live_peers,
           status.key_server ? "yes" : "no", status.tx_sa_enabled, status.rx_sa_enabled,
           has_required_cipher ? "yes" : "no");
    rd_event(LOG_TAG, "MKA/SA", format_port_target(port, target, sizeof(target)),
             mka_established && sa_enabled ? "送受信SA有効" : "未成立",
             "live=%u key_server=%s tx_sa=%u rx_sa=%u aes256=%s", status.live_peers,
             status.key_server ? "yes" : "no", status.tx_sa_enabled, status.rx_sa_enabled,
             has_required_cipher ? "yes" : "no");
}

/**
 * @brief ポート 1 つの状態を読み、KaY の起動・停止と転送の可否を決める。
 * @param[in,out] port 対象のポート。
 */
static void monitor_port(struct access_port *port)
{
    bool link_up;

    if (detect_link_loss(port, &link_up) && port->auth_iface->bss[0]->sta_list != NULL)
    {
        port->conditions.link_up = false;
        update_forwarding(port);
        rd_log(LOG_TAG, "port %s link lost: revoking authorization", port->ifname);
        revoke_authorization(port, "物理リンクの断");
    }
    port->conditions.link_up = link_up;

    if (!port->conditions.station_authorized && port->has_unused_stations)
    {
        /* 使っていた端末がいなくなった。残りの端末は、認証からやり直して初めて使える。 */
        revoke_authorization(port, "ポートの端末の交代");
    }
    synchronize_kay_with_session(port);
    update_mka_conditions(port);
    update_forwarding(port);
    end_failed_session(port);
}

/**
 * @brief 全ポートを監視する（eloop のタイムアウトとして周期実行する）。
 * @param[in] eloop_ctx 使わない。
 * @param[in] user_ctx  使わない。
 */
static void on_monitor_ports(void *eloop_ctx, void *user_ctx)
{
    (void)eloop_ctx;
    (void)user_ctx;
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        monitor_port(&lab_switch.ports[i]);
    }
    /* 監視の中で即時の監視が予約されていれば、周期の予約に置き換える。 */
    eloop_cancel_timeout(on_monitor_ports, NULL, NULL);
    eloop_register_timeout(0, MONITOR_INTERVAL_US, on_monitor_ports, NULL, NULL);
}

/*============================================================================
 * Private functions: 起動前の確認
 *===========================================================================*/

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
 * @param[in]  argc    main の argc（2 以上）。
 * @param[in]  argv    main の argv。
 * @param[out] log_dir ログのディレクトリ。
 * @retval 0  成功。
 * @retval -1 設定ファイルを読めない、形式の誤り、または範囲外の値。
 */
static int load_settings(int argc, char *argv[], const char **log_dir)
{
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return -1;
    }
    lab_switch.ports[0].ifname = rd_config_get_required("port_a");
    lab_switch.ports[0].label = "a";
    lab_switch.ports[0].macsec_ifname = "macsec-a";
    lab_switch.ports[1].ifname = rd_config_get_required("port_b");
    lab_switch.ports[1].label = "b";
    lab_switch.ports[1].macsec_ifname = "macsec-b";
    lab_switch.bridge = rd_config_get("bridge", "br0");
    lab_switch.lease_s = rd_config_get_int("lease", DEFAULT_LEASE_S);
    if (lab_switch.lease_s < MIN_LEASE_S)
    {
        lab_switch.lease_s = MIN_LEASE_S;
    }
    lab_switch.mka_priority = rd_config_get_int("mka_priority", DEFAULT_MKA_PRIORITY);
    if (lab_switch.mka_priority < 0 || lab_switch.mka_priority > MAX_MKA_PRIORITY)
    {
        fprintf(stderr, "mka_priority must be 0..%d\n", MAX_MKA_PRIORITY);
        return -1;
    }
    lab_switch.template_dir = rd_config_get_path("template_dir", rd_install_path("templates"));
    *log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    return 0;
}

/**
 * @brief nftables のルールセットを読み込む（全ポートの転送を止めた状態で始める）。
 * @retval 0  成功。
 * @retval -1 nftables の初期化、ルールセットの生成または読み込みの失敗。
 */
static int load_packet_filter(void)
{
    char template_path[512];

    lab_switch.nft = nft_ctx_new(NFT_CTX_DEFAULT);
    if (lab_switch.nft == NULL)
    {
        return -1;
    }
    nft_ctx_buffer_output(lab_switch.nft);
    nft_ctx_buffer_error(lab_switch.nft);
    os_snprintf(template_path, sizeof(template_path), "%s/port.nft", lab_switch.template_dir);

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
    lab_switch.interfaces.driver_init = init_interface_driver;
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
 * @brief RADIUS 共有秘密を読み、ポートごとの認証用の hostapd インターフェースを作る。
 * @details 途中で失敗したら、そこまでに作ったものだけを interfaces に残す。
 *          共有秘密は使い終わったら消去する。
 * @retval 0  共有秘密を読めた（インターフェースの作成結果は interfaces.count で分かる）。
 * @retval -1 共有秘密を読めない。
 */
static int create_auth_interfaces(void)
{
    char radius_secret[256];

    if (rd_read_secret_file(rd_config_get_path("secret_file", NULL), radius_secret,
                            sizeof(radius_secret)) < 0)
    {
        return -1;
    }
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        struct access_port *port = &lab_switch.ports[i];

        port->auth_iface = create_auth_interface(port, radius_secret);
        if (port->auth_iface == NULL)
        {
            break;
        }
        lab_switch.interfaces.iface[lab_switch.interfaces.count++] = port->auth_iface;
    }
    rd_secure_wipe(radius_secret, sizeof(radius_secret));
    return 0;
}

/**
 * @brief 全ポートの認証用の hostapd インターフェースを起動する。
 * @retval 0 すべてのポートを起動できた。
 * @retval 1 作れなかったポートがある、または起動に失敗した（プロセスの終了コード）。
 */
static int start_auth_interfaces(void)
{
    lab_switch.interfaces.terminate_on_error = lab_switch.interfaces.count;
    if (lab_switch.interfaces.count != PORT_COUNT)
    {
        return 1;
    }
    for (size_t i = 0; i < lab_switch.interfaces.count; i++)
    {
        if (init_interface_driver(lab_switch.interfaces.iface[i]) ||
            hostapd_setup_interface(lab_switch.interfaces.iface[i]))
        {
            return 1;
        }
    }
    return 0;
}

/**
 * @brief 全ポートの転送を止めてから hostapd を解放し、MACsec 仮想 NIC を削除する。
 * @details 先に転送を止めるのは、解放の途中で異常終了しても転送を許したままにしないため
 *          （fail-closed）。nftables のルールは残し、物理 NIC の平文を捨て続ける。
 */
static void shutdown_switch(void)
{
    block_all_ports();
    rd_log(LOG_TAG, "ports closed (forward policy drop remains)");
    eloop_cancel_timeout(on_lease_refresh, NULL, NULL);
    for (size_t i = 0; i < PORT_COUNT; i++)
    {
        stop_kay(&lab_switch.ports[i]);
    }
    for (size_t i = 0; i < lab_switch.interfaces.count; i++)
    {
        lab_switch.interfaces.iface[i]->driver_ap_teardown = 0;
        hostapd_interface_deinit_free(lab_switch.interfaces.iface[i]);
    }
    /* 端末の解放が監視を予約し直すので、解放の後に取り消す。 */
    eloop_cancel_timeout(on_monitor_ports, NULL, NULL);
    delete_macsec_links();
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
 * @details 手順: 1. 転送を止めた nftables を読み込み、MACsec 仮想 NIC とブリッジを用意する。
 *          2. ポートごとに hostapd の NAS を起動し、eloop を回す。KaY は認可の後に起動する。
 *          3. 全ポートの転送を止めてから hostapd を解放する。
 * @param[in] argc 引数の数。
 * @param[in] argv `CONFIG [KEY=VALUE...]`。
 * @retval 0 正常終了。
 * @retval 1 起動の失敗。
 * @retval 2 使い方・設定の誤り。
 */
int main(int argc, char *argv[])
{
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

    /* 1. MACsec 仮想 NIC をブリッジに入れる前に、転送を止めておく。 */
    if (load_packet_filter() < 0)
    {
        return 1;
    }
    if (setup_bridge() < 0)
    {
        block_all_ports();
        return 1;
    }
    rd_log(LOG_TAG, "bridge %s ports %s(%s) %s(%s); all ports blocked; log %s", lab_switch.bridge,
           lab_switch.ports[0].macsec_ifname, lab_switch.ports[0].ifname,
           lab_switch.ports[1].macsec_ifname, lab_switch.ports[1].ifname, rd_log_file_path());

    /* 2. hostapd ライブラリ: イベントループ、ドライバ、ポートごとに1つの NAS。 */
    if (init_hostapd_library() < 0 || create_auth_interfaces() < 0)
    {
        block_all_ports();
        delete_macsec_links();
        return 1;
    }
    lab_switch.exit_code = start_auth_interfaces();
    if (lab_switch.exit_code == 0)
    {
        eloop_register_timeout(lease_refresh_interval_s(), 0, on_lease_refresh, NULL, NULL);
        schedule_monitor_now();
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

    /* 3. 全ポートの転送を止めてから hostapd を解放する。 */
    shutdown_switch();
    return lab_switch.exit_code;
}
