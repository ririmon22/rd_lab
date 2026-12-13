/*
 * rd-switch: 予備確認用の Linux Switch（プロファイル B-L）。評価対象の商用
 * Switch は機器の標準機能を使う。このプログラムは商用 Switch の代わりには
 * ならない。
 *
 * hostapd 2.12.1 を組み込む（hostapd/main.o を除いたオブジェクトをリンクする。
 * src/switch/Makefile を参照）。アクセスポートごとに有線 802.1X Authenticator /
 * RADIUS NAS を1つ置き、このプロセスの eloop で動かす。ポートの認可は hostapd
 * の sta_authorized_cb から受け、転送ポリシーが drop のブリッジへ libnftables
 * で反映する。メニュー、標準入力、外部コマンドは使わない。
 *
 * fail-closed: ポートは閉じた状態で始まる。開いたポートはリース付きの set
 * 要素で、このプロセスが更新し続ける。プロセスが異常終了・停止するとリース
 * 切れでポートが閉じる。終了時は全ポートを閉じる。
 *
 * NIC の役割は設定で明示する: A/B 側のアクセス NIC（port_a、port_b）はブリッジ
 * に入れ、RADIUS への NIC（radius_if）はブリッジに入れない。RADIUS 宛ての送信
 * 元は nas_addr とし、起動時にその経路をカーネルの経路表で確認する。
 *
 * 使い方: rd-switch CONFIG [KEY=VALUE...]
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

struct port
{
    const char *name;
    const char *label; /* a / b。カウンタ名に使う */
    struct hostapd_iface *iface;
    unsigned int authorized; /* このポートで認可済みの端末数 */
    bool open;
    /* 事象ログ（rd_event）用: 直近の契機と、今回の認証での RADIUS 要求の集計。 */
    char trigger[160];
    char sta[18];
    unsigned int rad_sent, rad_recv, rad_resent;
};

static struct
{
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
    {
        os_strlcpy(dst + len, src, size - len);
    }
}

static int nft_run(const char *cmd)
{
    int ret = nft_run_cmd_from_buffer(sw.nft, cmd);
    const char *err = nft_ctx_get_error_buffer(sw.nft);

    if (ret != 0)
    {
        rd_log("switch", "nft error: %s", err && *err ? err : "(none)");
    }
    return ret;
}

static void close_all_ports(void)
{
    int i;

    nft_run("flush set bridge rd_lab auth_ports");
    for (i = 0; i < NPORTS; i++)
    {
        sw.port[i].open = false;
    }
}

static int port_open(struct port *p, bool refresh)
{
    char cmd[256];

    /* 1回のバッチで delete+add し、リースを不可分に更新する。 */
    if (refresh)
    {
        os_snprintf(cmd, sizeof(cmd),
                    "delete element bridge rd_lab auth_ports { \"%s\" }\n"
                    "add element bridge rd_lab auth_ports { \"%s\" timeout %ds }\n",
                    p->name, p->name, sw.lease);
    }
    else
    {
        os_snprintf(cmd, sizeof(cmd),
                    "add element bridge rd_lab auth_ports { \"%s\" timeout %ds }\n", p->name,
                    sw.lease);
    }
    return nft_run(cmd);
}

static void port_close(struct port *p)
{
    char cmd[128];

    os_snprintf(cmd, sizeof(cmd), "delete element bridge rd_lab auth_ports { \"%s\" }\n", p->name);
    if (nft_run(cmd) != 0)
    {
        /* このポートを閉じられなかった: 全ポートを閉じる。 */
        close_all_ports();
        rd_log("switch", "close of %s failed: all ports closed", p->name);
    }
    p->open = false;
}

static char *build_ruleset(const char *template_path)
{
    char counters[2048] = "", obs_in[4096] = "", obs_out[4096] = "";
    char lease[16];
    static const char *cls[] = {"eapol", "mka", "macsec", "plain"};
    static const char *match[] = {"0x888e @ll,120,8 != 5", "0x888e @ll,120,8 5", "0x88e5",
                                  "!= { 0x888e, 0x88e5 }"};
    int d, i, c;

    for (d = 0; d < 2; d++)
    {
        for (i = 0; i < NPORTS; i++)
        {
            for (c = 0; c < 4; c++)
            {
                char name[32], line[512];

                os_snprintf(name, sizeof(name), "%s_%s_%s", d ? "out" : "in", sw.port[i].label,
                            cls[c]);
                os_snprintf(line, sizeof(line), "    counter %s { }\n", name);
                strlcat_rd(counters, line, sizeof(counters));
                if (d == 0)
                {
                    os_snprintf(line, sizeof(line),
                                "        iifname \"%s\" ether type %s counter name \"%s\"\n",
                                sw.port[i].name, match[c], name);
                }
                else
                {
                    /* アクセスポートから転送されたフレームだけを数える。 */
                    os_snprintf(line, sizeof(line),
                                "        iifname { \"%s\", \"%s\" } oifname \"%s\" ether type %s "
                                "counter name \"%s\"\n",
                                sw.port[0].name, sw.port[1].name, sw.port[i].name, match[c], name);
                }
                strlcat_rd(d ? obs_out : obs_in, line, d ? sizeof(obs_out) : sizeof(obs_in));
            }
        }
    }
    os_snprintf(lease, sizeof(lease), "%d", sw.lease);
    {
        struct rd_template_var vars[] = {
            {"PORT_A", sw.port[0].name}, {"PORT_B", sw.port[1].name}, {"COUNTERS", counters},
            {"OBS_IN", obs_in},          {"OBS_OUT", obs_out},
        };
        return rd_render_template_file(template_path, vars, ARRAY_SIZE(vars));
    }
}

/* ------------------------------------------------------------ ブリッジ */

static int write_file(const char *path, const char *value)
{
    FILE *f = fopen(path, "w");
    int ret;

    if (!f)
    {
        return -1;
    }
    ret = fputs(value, f) < 0 ? -1 : 0;
    if (fclose(f) != 0)
    {
        ret = -1;
    }
    return ret;
}

static int ifflags_up(int s, const char *ifname)
{
    struct ifreq ifr;

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
    if (ioctl(s, SIOCGIFFLAGS, &ifr) < 0)
    {
        return -1;
    }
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
    {
        return -1;
    }
    if (if_nametoindex(sw.bridge) == 0 && ioctl(s, SIOCBRADDBR, sw.bridge) < 0)
    {
        rd_log("switch", "cannot create bridge %s: %s", sw.bridge, strerror(errno));
        close(s);
        return -1;
    }
    /* MKA が通れるよう PAE グループアドレスを転送対象にする。可否は nft が決める。 */
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/group_fwd_mask", sw.bridge);
    if (write_file(path, "8") < 0)
    {
        rd_log("switch", "warning: cannot set group_fwd_mask");
    }
    os_snprintf(path, sizeof(path), "/sys/class/net/%s/bridge/stp_state", sw.bridge);
    write_file(path, "0");
    /* Switch 自身はアクセス側へ何も送らない。 */
    os_snprintf(path, sizeof(path), "/proc/sys/net/ipv6/conf/%s/disable_ipv6", sw.bridge);
    write_file(path, "1");
    ifflags_up(s, sw.bridge);
    for (i = 0; i < NPORTS; i++)
    {
        idx = (int)if_nametoindex(sw.port[i].name);
        if (idx == 0)
        {
            rd_log("switch", "no interface %s", sw.port[i].name);
            close(s);
            return -1;
        }
        os_snprintf(path, sizeof(path), "/proc/sys/net/ipv6/conf/%s/disable_ipv6", sw.port[i].name);
        write_file(path, "1");
        os_memset(&ifr, 0, sizeof(ifr));
        os_strlcpy(ifr.ifr_name, sw.bridge, IFNAMSIZ);
        ifr.ifr_ifindex = idx;
        if (ioctl(s, SIOCBRADDIF, &ifr) < 0 && errno != EBUSY)
        {
            rd_log("switch", "cannot add %s to %s: %s", sw.port[i].name, sw.bridge,
                   strerror(errno));
            close(s);
            return -1;
        }
        ifflags_up(s, sw.port[i].name);
    }
    close(s);
    return 0;
}

/* ------------------------------------------------------------ hostapd */

/* 事象ログの対象 "<ポート>/<端末 MAC>"。 */
static const char *port_target(struct port *p, char *buf, size_t len)
{
    os_snprintf(buf, len, "%s/%s", p->name, p->sta[0] ? p->sta : "-");
    return buf;
}

static void on_sta_authorized(void *ctx, const u8 *addr, int authorized, const u8 *p2p_dev_addr,
                              const u8 *ip)
{
    struct port *p = ctx;
    char tg[64];

    (void)p2p_dev_addr;
    (void)ip;
    if (authorized)
    {
        p->authorized++;
        if (!p->open && port_open(p, false) == 0)
        {
            p->open = true;
            rd_log("switch", "port %s authorized (station " MACSTR ") -> open, lease %ds", p->name,
                   MAC2STR(addr), sw.lease);
            os_snprintf(p->sta, sizeof(p->sta), MACSTR, MAC2STR(addr));
            /* 認可の通知は 802.1X の認証成功（Access-Accept）でだけ来る。 */
            rd_event("switch", "ポート認可", port_target(p, tg, sizeof(tg)), "認可（開）",
                     "契機=802.1X 認証成功（RADIUS Access-Accept）");
            p->trigger[0] = '\0';
        }
        else if (!p->open)
        {
            rd_log("switch", "port %s authorized but could not be opened", p->name);
            rd_event("switch", "ポート認可", port_target(p, tg, sizeof(tg)), "開けない",
                     "nftables の更新に失敗（閉じたまま）");
        }
    }
    else
    {
        if (p->authorized > 0)
        {
            p->authorized--;
        }
        if (p->authorized == 0 && p->open)
        {
            port_close(p);
            rd_log("switch", "port %s unauthorized (station " MACSTR ") -> closed", p->name,
                   MAC2STR(addr));
            os_snprintf(p->sta, sizeof(p->sta), MACSTR, MAC2STR(addr));
            rd_event("switch", "ポート認可", port_target(p, tg, sizeof(tg)), "解除（閉）",
                     "契機=%s", p->trigger[0] ? p->trigger : "不明（直前に hostapd の事象なし）");
        }
    }
}

static void lease_refresh(void *eloop_ctx, void *user_ctx)
{
    int i;

    (void)eloop_ctx;
    (void)user_ctx;
    for (i = 0; i < NPORTS; i++)
    {
        if (sw.port[i].open && port_open(&sw.port[i], true) != 0)
        {
            port_close(&sw.port[i]);
            rd_log("switch", "lease refresh failed: %s closed", sw.port[i].name);
            rd_event("switch", "ポート認可", sw.port[i].name, "解除（閉）",
                     "契機=リースの更新に失敗");
        }
    }
    eloop_register_timeout(sw.lease / 3 > 0 ? sw.lease / 3 : 1, 0, lease_refresh, NULL, NULL);
}

static struct port *port_of(struct hostapd_data *hapd)
{
    int i;

    if (!hapd || !hapd->conf)
    {
        return NULL;
    }
    for (i = 0; i < NPORTS; i++)
    {
        if (os_strcmp(sw.port[i].name, hapd->conf->iface) == 0)
        {
            return &sw.port[i];
        }
    }
    return NULL;
}

/*
 * hostapd のログから、ポートの状態変化の契機と RADIUS の応答待ちだけを
 * 事象ログにする。EAP の往復ごとの記録は出さず、認証の終わりに集計を出す。
 */
static void classify(struct port *p, const u8 *addr, unsigned int module, const char *txt)
{
    char tg[64];

    if (addr)
    {
        os_snprintf(p->sta, sizeof(p->sta), MACSTR, MAC2STR(addr));
    }
    if (module == HOSTAPD_MODULE_RADIUS)
    {
        if (os_strncmp(txt, "Sending RADIUS message to authentication", 40) == 0)
        {
            p->rad_sent++;
        }
        else if (os_strncmp(txt, "Received RADIUS packet matched", 30) == 0)
        {
            p->rad_recv++;
        }
        else if (os_strncmp(txt, "Resending RADIUS message", 24) == 0)
        {
            p->rad_resent++;
            rd_event("switch", "RADIUS 要求", port_target(p, tg, sizeof(tg)), "再送（応答待ち）",
                     "今回の認証で 要求 %u 件、応答 %u 件、再送 %u 件", p->rad_sent, p->rad_recv,
                     p->rad_resent);
        }
        else if (os_strncmp(txt, "No response from Authentication server", 38) == 0)
        {
            rd_event("switch", "RADIUS 要求", port_target(p, tg, sizeof(tg)), "応答なし",
                     "%s。今回の認証で 要求 %u 件、応答 %u 件、再送 %u 件", txt, p->rad_sent,
                     p->rad_recv, p->rad_resent);
        }
        return;
    }
    if (os_strcmp(txt, "received EAPOL-Logoff from STA") == 0)
    {
        os_strlcpy(p->trigger, "端末からの EAPOL-Logoff", sizeof(p->trigger));
        rd_event("switch", "802.1X", port_target(p, tg, sizeof(tg)), "EAPOL-Logoff受信",
                 "端末が切断を通知");
    }
    else if (os_strncmp(txt, "authenticated - EAP type", 24) == 0)
    {
        rd_event("switch", "802.1X 認証", port_target(p, tg, sizeof(tg)), "成功",
                 "RADIUS Access-Accept。要求 %u 件、応答 %u 件、再送 %u 件", p->rad_sent,
                 p->rad_recv, p->rad_resent);
        p->rad_sent = p->rad_recv = p->rad_resent = 0;
    }
    else if (os_strncmp(txt, "authentication failed - EAP type", 32) == 0)
    {
        os_strlcpy(p->trigger, "認証の失敗", sizeof(p->trigger));
        rd_event("switch", "802.1X 認証", port_target(p, tg, sizeof(tg)), "失敗",
                 "%s。要求 %u 件、応答 %u 件、再送 %u 件（拒否の理由は RADIUS の decisions.log）",
                 p->rad_recv ? "RADIUS が拒否（Access-Reject）" : "RADIUS の応答なし", p->rad_sent,
                 p->rad_recv, p->rad_resent);
        p->rad_sent = p->rad_recv = p->rad_resent = 0;
    }
    else if (os_strncmp(txt, "deauthenticated due to ", 23) == 0)
    {
        /* Logoff による削除なら、Logoff を契機として残す。 */
        if (os_strstr(p->trigger, "EAPOL-Logoff") && !os_strstr(p->trigger, "hostapd:"))
        {
            os_snprintf(p->trigger + os_strlen(p->trigger),
                        sizeof(p->trigger) - os_strlen(p->trigger), "（hostapd: %s）", txt);
        }
        else
        {
            os_snprintf(p->trigger, sizeof(p->trigger), "hostapd: %s", txt);
        }
    }
}

static void on_logger(void *ctx, const u8 *addr, unsigned int module, int level, const char *txt,
                      size_t len)
{
    struct hostapd_data *hapd = ctx;
    struct port *p = port_of(hapd);

    (void)len;
    if (p)
    {
        classify(p, addr, module, txt);
    }
    if (level < HOSTAPD_LEVEL_INFO)
    {
        return;
    }
    if (addr)
    {
        rd_log("hostapd", "%s: STA " MACSTR ": %s", hapd && hapd->conf ? hapd->conf->iface : "-",
               MAC2STR(addr), txt);
    }
    else
    {
        rd_log("hostapd", "%s: %s", hapd && hapd->conf ? hapd->conf->iface : "-", txt);
    }
}

/*
 * wired ドライバの初期化。hostapd main.c の（static な）hostapd_driver_init
 * のうち、MLD を使わない有線ポートに当てはまる部分。
 */
static int driver_init(struct hostapd_iface *iface)
{
    struct hostapd_data *hapd = iface->bss[0];
    struct wpa_init_params params;
    struct wpa_driver_capa capa;
    size_t i;

    if (!hapd->driver || !hapd->driver->hapd_init)
    {
        wpa_printf(MSG_ERROR, "No hostapd driver wrapper available");
        return -1;
    }
    os_memset(&params, 0, sizeof(params));
    for (i = 0; wpa_drivers[i]; i++)
    {
        if (wpa_drivers[i] != hapd->driver)
        {
            continue;
        }
        if (!sw.drv_priv[i] && wpa_drivers[i]->global_init)
        {
            sw.drv_priv[i] = wpa_drivers[i]->global_init(iface->interfaces);
            if (!sw.drv_priv[i])
            {
                return -1;
            }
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
    {
        return -1;
    }
    params.own_addr = hapd->own_addr;
    hapd->drv_priv = hapd->driver->hapd_init(hapd, &params);
    os_free(params.bridge);
    if (!hapd->drv_priv)
    {
        wpa_printf(MSG_ERROR, "%s driver initialization failed", hapd->driver->name);
        hapd->driver = NULL;
        return -1;
    }
    if (hapd->driver->get_capa && hapd->driver->get_capa(hapd->drv_priv, &capa) == 0)
    {
        iface->drv_flags = capa.flags;
        iface->drv_flags2 = capa.flags2;
    }
    return 0;
}

static struct hostapd_iface *port_iface(struct port *p, const char *tdir, const char *secret)
{
    struct rd_template_var vars[] = {
        {"PORT", p->name},
        {"NAS_ADDR", rd_config_get_required("nas_addr")},
        {"RADIUS_ADDR", rd_config_get_required("radius_addr")},
        {"RADIUS_PORT", rd_config_get("radius_port", "1812")},
        {"RADIUS_SECRET", secret},
        {"RADIUS_IF", rd_config_get_required("radius_if")},
    };
    char tpath[512], cpath[64], *text;
    struct hostapd_iface *iface;
    int fd;

    os_snprintf(tpath, sizeof(tpath), "%s/hostapd.conf", tdir);
    text = rd_render_template_file(tpath, vars, ARRAY_SIZE(vars));
    if (!text)
    {
        return NULL;
    }
    fd = rd_create_memfd_file("hostapd.conf", text, cpath, sizeof(cpath));
    rd_secure_wipe(text, os_strlen(text));
    free(text);
    if (fd < 0)
    {
        return NULL;
    }
    iface = hostapd_init(&sw.interfaces, cpath); /* 内部で config_read_cb を呼ぶ */
    close(fd);
    if (!iface)
    {
        return NULL;
    }
    iface->interfaces = &sw.interfaces;
    iface->bss[0]->sta_authorized_cb = on_sta_authorized;
    iface->bss[0]->sta_authorized_cb_ctx = p;
    return iface;
}

/*
 * NIC と RADIUS への経路を起動前に確かめる。アクセス NIC と RADIUS 側 NIC の
 * 取り違えや、別の NIC から RADIUS へ出る経路を、ポートを開く前に検出する。
 */
static int check_topology(void)
{
    const char *radius_if = rd_config_get_required("radius_if");
    const char *nas = rd_config_get_required("nas_addr");
    const char *radius = rd_config_get_required("radius_addr");
    char src[INET_ADDRSTRLEN];
    int i, r;

    if (strcmp(sw.port[0].name, sw.port[1].name) == 0)
    {
        rd_log("switch", "port_a and port_b must differ (%s)", sw.port[0].name);
        return -1;
    }
    for (i = 0; i < NPORTS; i++)
    {
        if (!if_nametoindex(sw.port[i].name))
        {
            rd_log("switch", "access NIC %s not found", sw.port[i].name);
            return -1;
        }
        if (strcmp(sw.port[i].name, radius_if) == 0 || strcmp(sw.port[i].name, sw.bridge) == 0)
        {
            rd_log("switch", "access NIC %s must not be radius_if or the bridge", sw.port[i].name);
            return -1;
        }
    }
    if (strcmp(radius_if, sw.bridge) == 0 || !if_nametoindex(radius_if))
    {
        rd_log("switch", "radius_if %s not found or is the bridge", radius_if);
        return -1;
    }
    r = rd_interface_has_ipv4(radius_if, nas);
    if (r != 1)
    {
        rd_log("switch", "nas_addr %s is not assigned to radius_if %s", nas, radius_if);
        return -1;
    }
    if (rd_route_source_address(radius, rd_config_get_int("radius_port", 1812), src, sizeof(src)) <
        0)
    {
        rd_log("switch", "no route to RADIUS %s", radius);
        return -1;
    }
    if (strcmp(src, nas) != 0)
    {
        rd_log("switch", "route to RADIUS %s uses source %s, not nas_addr %s", radius, src, nas);
        return -1;
    }
    rd_log("switch", "access NICs A=%s B=%s; RADIUS %s via %s from %s", sw.port[0].name,
           sw.port[1].name, radius, radius_if, nas);
    return 0;
}

static void handle_term(int sig, void *signal_ctx)
{
    (void)signal_ctx;
    rd_log("switch", "signal %d: stopping", sig);
    eloop_terminate();
}

int main(int argc, char *argv[])
{
    const char *tdir, *log_dir;
    char secret[256], *ruleset;
    size_t i;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return 2;
    }
    sw.port[0].name = rd_config_get_required("port_a");
    sw.port[0].label = "a";
    sw.port[1].name = rd_config_get_required("port_b");
    sw.port[1].label = "b";
    sw.bridge = rd_config_get("bridge", "br0");
    sw.lease = rd_config_get_int("lease", 10);
    if (sw.lease < 3)
    {
        sw.lease = 3;
    }
    tdir = rd_config_get_path("template_dir", rd_install_path("templates"));
    log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    if (rd_log_start_tee(log_dir, "switch") < 0)
    {
        return 1;
    }
    if (check_topology() < 0)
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
    sw.nft = nft_ctx_new(NFT_CTX_DEFAULT);
    if (!sw.nft)
    {
        return 1;
    }
    nft_ctx_buffer_output(sw.nft);
    nft_ctx_buffer_error(sw.nft);
    {
        char tpath[512];

        os_snprintf(tpath, sizeof(tpath), "%s/port.nft", tdir);
        ruleset = build_ruleset(tpath);
    }
    if (!ruleset || nft_run(ruleset) != 0)
    {
        rd_log("switch", "cannot load nft ruleset");
        return 1;
    }
    free(ruleset);
    if (setup_bridge() < 0)
    {
        close_all_ports();
        return 1;
    }
    rd_log("switch", "bridge %s ports %s %s up; all ports unauthorized; log %s", sw.bridge,
           sw.port[0].name, sw.port[1].name, rd_log_file_path());

    /* 2. hostapd ライブラリ: イベントループ、ドライバ、ポートごとに1つの NAS。 */
    hostapd_logger_register_cb(on_logger);
    if (eap_server_register_methods() || eloop_init())
    {
        rd_log("switch", "hostapd global init failed");
        close_all_ports();
        return 1;
    }
    random_init(NULL);
    eloop_register_signal_terminate(handle_term, NULL);
    for (i = 0; wpa_drivers[i]; i++)
    {
        sw.drv_count++;
    }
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

    if (rd_read_secret_file(rd_config_get_path("secret_file", NULL), secret, sizeof(secret)) < 0)
    {
        close_all_ports();
        return 1;
    }
    for (i = 0; i < NPORTS; i++)
    {
        sw.port[i].iface = port_iface(&sw.port[i], tdir, secret);
        if (!sw.port[i].iface)
        {
            break;
        }
        sw.interfaces.iface[sw.interfaces.count++] = sw.port[i].iface;
    }
    rd_secure_wipe(secret, sizeof(secret));
    sw.interfaces.terminate_on_error = sw.interfaces.count;
    sw.exit_code = sw.interfaces.count == NPORTS ? 0 : 1;
    for (i = 0; sw.exit_code == 0 && i < sw.interfaces.count; i++)
    {
        if (driver_init(sw.interfaces.iface[i]) || hostapd_setup_interface(sw.interfaces.iface[i]))
        {
            sw.exit_code = 1;
        }
    }
    if (sw.exit_code == 0)
    {
        eloop_register_timeout(sw.lease / 3 > 0 ? sw.lease / 3 : 1, 0, lease_refresh, NULL, NULL);
        rd_log("switch", "ready: embedded hostapd %s NAS on %s %s (RADIUS %s:%s)", VERSION_STR,
               sw.port[0].name, sw.port[1].name, rd_config_get_required("radius_addr"),
               rd_config_get("radius_port", "1812"));
        eloop_run();
    }
    else
    {
        rd_log("switch", "hostapd interface setup failed");
    }

    /* 3. 全ポートを閉じてから hostapd を解放する。 */
    close_all_ports();
    rd_log("switch", "ports closed (forward policy drop remains)");
    eloop_cancel_timeout(lease_refresh, NULL, NULL);
    for (i = 0; i < sw.interfaces.count; i++)
    {
        sw.interfaces.iface[i]->driver_ap_teardown = 0;
        hostapd_interface_deinit_free(sw.interfaces.iface[i]);
    }
    os_free(sw.interfaces.iface);
    for (i = 0; wpa_drivers[i] && sw.drv_priv; i++)
    {
        if (sw.drv_priv[i])
        {
            wpa_drivers[i]->global_deinit(sw.drv_priv[i]);
        }
    }
    os_free(sw.drv_priv);
    random_deinit();
    eloop_destroy();
    eap_server_unregister_methods();
    nft_ctx_free(sw.nft);
    rd_log("switch", "stopped");
    os_program_deinit();
    return sw.exit_code;
}
