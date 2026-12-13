/*
 * rd-supplicant: rd_lab の端末 A/B。
 *
 * wpa_supplicant 2.12 をこのプロセスに組み込む（main.o を除いたオブジェクト
 * をリンクする。src/supplicant/Makefile を参照）。2つの wpa_supplicant
 * インターフェースが1つの wpa_global と1つの eloop を共有する:
 *   - "auth": wired ドライバ。アクセスポート上の IEEE 802.1X EAP-TLS（TLS 1.3）
 *   - "kay":  macsec_linux ドライバ。事前共有 CAK/CKN による標準 MKA。
 *             自端末の最終 EAP 成功後にだけ追加する。
 * EAP-TLS、MKA と暗号処理はすべて wpa_supplicant/OpenSSL が行い、MACsec の
 * データ保護は Linux カーネルが行う。wpa_ctrl も外部コマンドも使わない。
 *
 * 操作者向けのインターフェースは対話メニュー（標準入力）だけ:
 *   1 接続、2 状態、3 切断（EAPOL-Logoff）、4 再接続、0 終了
 *
 * 端末 A と B は同じ実行ファイルで、機体ごとの設定（identity、access_if、
 * macsec_addr、bundle）と証明書・秘密鍵・CAK/CKN で役割が決まる。
 *
 * 使い方: rd-supplicant CONFIG [KEY=VALUE...]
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

static struct
{
    struct wpa_global *global;
    struct wpa_supplicant *auth; /* 有線 EAP-TLS 用インターフェース */
    struct wpa_supplicant *kay;  /* macsec_linux の KaY 用インターフェース */
    const char *identity;
    const char *ifname;
    const char *macsec_addr; /* a.b.c.d/プレフィックス長 */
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
    /* 事象ログ（rd_event）用。秘密の値は持たない。 */
    char target[64];           /* <identity>/<アクセス NIC の MAC> */
    unsigned int eap_starts;   /* この接続で EAP を始めた回数 */
    unsigned int eap_failures; /* この接続で EAP-Failure を受けた回数 */
    char oss_log[600];         /* OSS（wpa_supplicant）のログファイル */
    int server_cert;      /* サーバー証明書の検証: -1 未到達、0 失敗、1 成功 */
    char eap_reason[400]; /* 最後に取得できた EAP-TLS の失敗理由 */
    struct os_reltime kay_time;
    bool mka_timeout_logged;
} st;

/* MKA の対向待ちを「タイムアウト」として記録するまでの秒数（記録だけで、動作は変えない）。 */
#define MKA_REPORT_AFTER 60

struct sa_view
{
    bool principal;
    unsigned int live_peers;
    unsigned int potential_peers;
    unsigned int tx_on;
    unsigned int rx_on;
    bool key_server;
};

/* ------------------------------------------------------------ 補助関数 */

/* 事象ログの対象 "<identity>/<アクセス NIC の MAC>" を作る。 */
static void if_mac_target(void)
{
    struct ifreq ifr;
    const unsigned char *m;
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, st.ifname, IFNAMSIZ);
    if (fd >= 0 && ioctl(fd, SIOCGIFHWADDR, &ifr) == 0)
    {
        m = (const unsigned char *)ifr.ifr_hwaddr.sa_data;
        os_snprintf(st.target, sizeof(st.target), "%s/%02x:%02x:%02x:%02x:%02x:%02x", st.identity,
                    m[0], m[1], m[2], m[3], m[4], m[5]);
    }
    else
    {
        os_snprintf(st.target, sizeof(st.target), "%s/%s", st.identity, st.ifname);
    }
    if (fd >= 0)
    {
        close(fd);
    }
}

static int if_up(const char *ifname)
{
    struct ifreq ifr;
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), ret = -1;

    if (s < 0)
    {
        return -1;
    }
    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, ifname, IFNAMSIZ);
    if (ioctl(s, SIOCGIFFLAGS, &ifr) == 0)
    {
        ifr.ifr_flags |= IFF_UP;
        ret = ioctl(s, SIOCSIFFLAGS, &ifr);
    }
    close(s);
    return ret;
}

/* KaY がアクセスポート上に作成した MACsec インターフェースの名前を返す。 */
static bool find_macsec_if(char *name, size_t len)
{
    DIR *d = opendir("/sys/class/net");
    struct dirent *e;
    char path[300], line[128];
    bool found = false;

    if (!d)
    {
        return false;
    }
    while (!found && (e = readdir(d)))
    {
        FILE *f;

        if (e->d_name[0] == '.')
        {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/net/%s/lower_%s", e->d_name, st.ifname);
        if (access(path, F_OK) != 0)
        {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/net/%s/uevent", e->d_name);
        f = fopen(path, "r");
        if (!f)
        {
            continue;
        }
        while (fgets(line, sizeof(line), f))
        {
            if (os_strcmp(line, "DEVTYPE=macsec\n") == 0)
            {
                os_strlcpy(name, e->d_name, len);
                found = true;
            }
        }
        fclose(f);
    }
    closedir(d);
    return found;
}

/* 設定された IPv4 試験用アドレスを MACsec インターフェースに付与し続ける。 */
static void ensure_macsec_addr(void)
{
    char dev[IFNAMSIZ], addr[64], *slash;
    struct ifreq ifr;
    struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_addr;
    struct in_addr want;
    int s, plen;

    if (!find_macsec_if(dev, sizeof(dev)))
    {
        return;
    }
    os_strlcpy(addr, st.macsec_addr, sizeof(addr));
    slash = os_strchr(addr, '/');
    plen = slash ? atoi(slash + 1) : 24;
    if (slash)
    {
        *slash = '\0';
    }
    if (inet_pton(AF_INET, addr, &want) != 1 || plen < 1 || plen > 32)
    {
        return;
    }
    s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0)
    {
        return;
    }
    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, dev, IFNAMSIZ);
    if (ioctl(s, SIOCGIFADDR, &ifr) == 0 && sin->sin_addr.s_addr == want.s_addr)
    {
        close(s);
        return;
    }
    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, dev, IFNAMSIZ);
    sin->sin_family = AF_INET;
    sin->sin_addr = want;
    if (ioctl(s, SIOCSIFADDR, &ifr) == 0)
    {
        sin->sin_addr.s_addr = htonl(plen == 32 ? 0xffffffffU : ~((1U << (32 - plen)) - 1));
        ioctl(s, SIOCSIFNETMASK, &ifr);
        close(s);
        if_up(dev);
        rd_log(st.tag, "%s created by KaY; address %s set", dev, st.macsec_addr);
        return;
    }
    close(s);
}

/*
 * 現在のセッションの最終 EAP 成功を判定する: EAP-Success イベントを受け、
 * EAPOL 状態機械が失敗しておらず、wpa_supplicant が COMPLETED に達している
 * こと。eapol_flags=0 の有線 802.1X では、COMPLETED にはサプリカントポートの
 * Authorized（SUPP_PAE AUTHENTICATED）と同時に入る。
 */
static bool auth_authorized(void)
{
    if (!st.auth || !st.auth->eapol)
    {
        return false;
    }
    return st.eap_success_seen && st.auth->wpa_state == WPA_COMPLETED &&
           !eapol_sm_failed(st.auth->eapol);
}

static void auth_summary(char *out, size_t len)
{
    const char *method;

    out[0] = '\0';
    if (!st.auth || !st.auth->eapol)
    {
        return;
    }
    method = eapol_sm_get_method_name(st.auth->eapol);
    os_snprintf(out, len, "wpa_state=%s eap_success_event=%s eapol_failed=%s method=%s port=%s",
                wpa_supplicant_state_txt(st.auth->wpa_state), st.eap_success_seen ? "yes" : "no",
                eapol_sm_failed(st.auth->eapol) ? "yes" : "no", method ? method : "-",
                auth_authorized() ? "Authorized" : "Unauthorized");
}

static struct sa_view sa_view(void)
{
    struct sa_view v = {0};
    struct ieee802_1x_kay *kay = st.kay ? st.kay->kay : NULL;
    struct ieee802_1x_mka_participant *p;

    if (!kay)
    {
        return v;
    }
    dl_list_for_each(p, &kay->participant_list, struct ieee802_1x_mka_participant, list)
    {
        struct receive_sc *rxsc;
        struct receive_sa *rsa;
        struct transmit_sa *tsa;

        if (!p->principal)
        {
            continue;
        }
        v.principal = true;
        v.key_server = p->is_key_server;
        v.live_peers = dl_list_len(&p->live_peers);
        v.potential_peers = dl_list_len(&p->potential_peers);
        if (p->txsc)
        {
            dl_list_for_each(tsa, &p->txsc->sa_list, struct transmit_sa,
                             list) if (tsa->in_use && tsa->enable_transmit) v.tx_on++;
        }
        dl_list_for_each(rxsc, &p->rxsc_list, struct receive_sc, list)
            dl_list_for_each(rsa, &rxsc->sa_list, struct receive_sa,
                             list) if (rsa->in_use && rsa->enable_receive) v.rx_on++;
    }
    return v;
}

/* FILE のうち NEEDLE を含む行の数（読めなければ -1）。 */
static int count_in_file(const char *file, const char *needle)
{
    char line[1024];
    int n = 0;
    FILE *f = fopen(file, "r");

    if (!f)
    {
        return -1;
    }
    while (fgets(line, sizeof(line), f))
    {
        if (os_strstr(line, needle))
        {
            n++;
        }
    }
    fclose(f);
    return n;
}

/* MKA・SA の状態が変わったときだけ事象ログを出す（フレームごとには出さない）。 */
static struct sa_view mka_last;

static void mka_observe(void)
{
    struct sa_view v = sa_view();
    struct os_reltime now;
    const char *res;

    if (!st.kay)
    {
        return;
    }
    if (v.live_peers != mka_last.live_peers || v.potential_peers != mka_last.potential_peers ||
        v.key_server != mka_last.key_server || v.tx_on != mka_last.tx_on ||
        v.rx_on != mka_last.rx_on)
    {
        if (v.tx_on > 0 && v.rx_on > 0)
        {
            res = "送受信SA有効";
        }
        else if (v.live_peers > 0)
        {
            res = "対向確認済み・SA待ち";
        }
        else if (mka_last.tx_on > 0 || mka_last.rx_on > 0 || mka_last.live_peers > 0)
        {
            res = "対向喪失";
        }
        else
        {
            res = "対向未確認";
        }
        rd_event(
            st.tag, "MKA/SA", st.target, res,
            "live=%u potential=%u key_server=%s tx_sa=%u rx_sa=%u（前: live=%u tx_sa=%u rx_sa=%u）",
            v.live_peers, v.potential_peers, v.key_server ? "yes" : "no", v.tx_on, v.rx_on,
            mka_last.live_peers, mka_last.tx_on, mka_last.rx_on);
        mka_last = v;
    }
    if (v.tx_on > 0 && v.rx_on > 0)
    {
        st.mka_timeout_logged = false;
        return;
    }
    os_get_reltime(&now);
    if (!st.mka_timeout_logged && os_reltime_expired(&now, &st.kay_time, MKA_REPORT_AFTER))
    {
        st.mka_timeout_logged = true;
        rd_event(st.tag, "MKA", st.target, "タイムアウト",
                 "KaY 起動から %d 秒、送受信 SA 未成立（動作は続ける）。観測: live=%u potential=%u "
                 "key_server=%s tx_sa=%u rx_sa=%u、"
                 "OSS ログ（このプロセス全体）の ICV 不一致（受信 MKPDU の ICV 検証失敗）%d "
                 "件。ICV 不一致は CAK の不一致を示す。0 件で対向がいなければ、CKN "
                 "の不一致か対向の MKPDU 未着（OSS ログには出ない）",
                 MKA_REPORT_AFTER, v.live_peers, v.potential_peers, v.key_server ? "yes" : "no",
                 v.tx_on, v.rx_on,
                 count_in_file(st.oss_log, "Computed ICV is not equal to Received ICV"));
    }
}

static const char *current_state(void)
{
    struct sa_view v;

    if (!st.auth)
    {
        return "disconnected";
    }
    if (!st.eap_success_seen || !auth_authorized())
    {
        return "authenticating";
    }
    v = sa_view();
    if (st.kay && v.tx_on > 0 && v.rx_on > 0)
    {
        return "sa-ready";
    }
    return "authenticated-waiting-mka";
}

static void update_state(void)
{
    const char *s = current_state();

    if (os_strcmp(s, st.state) != 0)
    {
        rd_log(st.tag, "state: %s -> %s", st.state, s);
        os_strlcpy(st.state, s, sizeof(st.state));
    }
}

/* ------------------------------------------------------------ インターフェース */

static struct wpa_supplicant *add_iface(const char *driver, const char *template,
                                        const struct rd_template_var *vars, size_t nvars)
{
    struct wpa_interface iface;
    struct wpa_supplicant *wpa_s;
    char tpath[512], cpath[64], *text;
    int fd;

    os_snprintf(tpath, sizeof(tpath), "%s/%s", st.template_dir, template);
    text = rd_render_template_file(tpath, vars, nvars);
    if (!text)
    {
        return NULL;
    }
    fd = rd_create_memfd_file(template, text, cpath, sizeof(cpath));
    rd_secure_wipe(text, os_strlen(text));
    free(text);
    if (fd < 0)
    {
        return NULL;
    }
    os_memset(&iface, 0, sizeof(iface));
    iface.driver = driver;
    iface.ifname = st.ifname;
    iface.confname = cpath;
    wpa_s = wpa_supplicant_add_iface(st.global, &iface, NULL);
    close(fd); /* 解析済み。設定はディスクに一度も書かれない */
    return wpa_s;
}

static void do_connect(void)
{
    char ca[300], cert[300], key[300];
    struct rd_template_var vars[] = {
        {"IDENTITY", st.identity},
        {"CA_CERT", ca},
        {"CLIENT_CERT", cert},
        {"PRIVATE_KEY", key},
        {"RADIUS_SERVER_NAME", st.server_name},
    };

    if (st.auth)
    {
        rd_log(st.tag, "connect: already started (state %s)", st.state);
        return;
    }
    os_snprintf(ca, sizeof(ca), "%s/ca.pem", st.bundle);
    os_snprintf(cert, sizeof(cert), "%s/client.pem", st.bundle);
    os_snprintf(key, sizeof(key), "%s/client.key", st.bundle);
    if_up(st.ifname);
    st.eap_success_seen = false;
    os_get_reltime(&st.connect_time);
    st.eap_starts = 0;
    st.eap_failures = 0;
    st.server_cert = -1;
    st.eap_reason[0] = '\0';
    st.auth = add_iface("wired", "auth.conf", vars, ARRAY_SIZE(vars));
    if (!st.auth)
    {
        rd_log(st.tag, "connect: failed to start EAP-TLS interface");
        rd_event(st.tag, "接続", st.target, "失敗",
                 "EAP-TLS インターフェースを起動できない（OSS ログを参照）");
        return;
    }
    /*
     * EAPOL-Start の再送（IEEE 802.1X の startPeriod/maxStart を EAPOL 状態
     * 機械の API で設定する）。Logoff の直後は Authenticator が前のセッション
     * を片付けている途中で（hostapd は数秒後に端末の情報を消す）、最初の Start
     * を捨てることがある。既定の 30 秒ではなく auth_timeout 内に再送すること
     * で再接続が成立する。
     */
    eapol_sm_configure(st.auth->eapol, -1, -1, st.start_period,
                       st.auth_timeout / st.start_period + 1);
    rd_log(st.tag, "connect: EAP-TLS on %s as %s (server name %s)", st.ifname, st.identity,
           st.server_name);
    rd_event(st.tag, "接続", st.target, "開始",
             "EAP-TLS を開始（Identity=%s、期待するサーバー名=%s、期限 %d 秒）", st.identity,
             st.server_name, st.auth_timeout);
    update_state();
}

static void start_kay(void)
{
    char path[300], cak[128], ckn[128];
    struct rd_template_var vars[] = {
        {"MKA_CAK", cak},
        {"MKA_CKN", ckn},
    };

    os_snprintf(path, sizeof(path), "%s/mka.cak", st.bundle);
    if (rd_read_secret_file(path, cak, sizeof(cak)) < 0 || !rd_is_hex_string(cak, 32, 64))
    {
        rd_log(st.tag, "KaY not started: invalid CAK file");
        rd_event(st.tag, "MKA", st.target, "開始失敗",
                 "CAK ファイルを読めない、または形式が不正（値は出力しない）");
        rd_secure_wipe(cak, sizeof(cak));
        return;
    }
    os_snprintf(path, sizeof(path), "%s/mka.ckn", st.bundle);
    if (rd_read_secret_file(path, ckn, sizeof(ckn)) < 0 || !rd_is_hex_string(ckn, 2, 64))
    {
        rd_log(st.tag, "KaY not started: invalid CKN file");
        rd_event(st.tag, "MKA", st.target, "開始失敗",
                 "CKN ファイルを読めない、または形式が不正（値は出力しない）");
        rd_secure_wipe(cak, sizeof(cak));
        return;
    }
    st.kay = add_iface("macsec_linux", "kay.conf", vars, ARRAY_SIZE(vars));
    rd_secure_wipe(cak, sizeof(cak));
    if (!st.kay)
    {
        rd_log(st.tag, "KaY failed to start");
        rd_event(st.tag, "MKA", st.target, "開始失敗",
                 "KaY インターフェースを起動できない（OSS ログを参照）");
        return;
    }
    rd_log(st.tag, "KaY started (standard MKA, pre-shared CKN); peer wait is left to MKA");
    os_get_reltime(&st.kay_time);
    st.mka_timeout_logged = false;
    os_memset(&mka_last, 0, sizeof(mka_last));
    rd_event(st.tag, "MKA", st.target, "開始",
             "自端末の最終 EAP 成功の後に KaY を起動（事前共有 CAK/CKN。値は出力しない）");
}

static void remove_iface(struct wpa_supplicant **wpa_s)
{
    if (*wpa_s)
    {
        wpa_supplicant_remove_iface(st.global, *wpa_s, 0);
        *wpa_s = NULL;
    }
}

static void do_disconnect(bool logoff, const char *why)
{
    char dev[IFNAMSIZ];
    struct sa_view v = sa_view();

    if (!st.auth && !st.kay)
    {
        rd_log(st.tag, "disconnect: not connected");
        return;
    }
    if (logoff && st.auth && st.auth->eapol)
    {
        /* 制御コマンド LOGOFF と同じ呼び出し。同期的に送信される。 */
        eapol_sm_notify_logoff(st.auth->eapol, true);
        rd_log(st.tag, "disconnect: EAPOL-Logoff sent");
    }
    if (st.kay)
    {
        remove_iface(&st.kay);
        rd_log(st.tag, "KaY stopped; macsec interface %s",
               find_macsec_if(dev, sizeof(dev)) ? "still present" : "removed");
    }
    remove_iface(&st.auth);
    rd_log(st.tag, "%s complete; authentication stopped", logoff ? "disconnect" : "stop");
    rd_event(st.tag, "切断", st.target, logoff ? "EAPOL-Logoff送信" : "停止",
             "%s。直前の状態=%s、tx_sa=%u rx_sa=%u。KaY と MACsec IF を撤去", why, st.state,
             v.tx_on, v.rx_on);
    os_memset(&mka_last, 0, sizeof(mka_last));
    update_state();
}

static void do_status(void)
{
    char auth[600], dev[IFNAMSIZ];
    struct sa_view v = sa_view();
    struct ieee802_1x_kay *kay = st.kay ? st.kay->kay : NULL;
    static const char *validate[] = {"disabled", "checked", "strict"};

    update_state();
    auth_summary(auth, sizeof(auth));
    printf("status: state=%s\n", st.state);
    printf("  auth: %s\n", st.auth ? auth : "stopped");
    if (st.kay)
    {
        printf("  kay: running principal=%s live_peers=%u key_server=%s tx_sa_on=%u rx_sa_on=%u\n",
               v.principal ? "yes" : "no", v.live_peers, v.key_server ? "yes" : "no", v.tx_on,
               v.rx_on);
    }
    else
    {
        printf("  kay: stopped\n");
    }
    if (kay)
    {
        printf("  kay policy: protect=%s encrypt=%s validate=%s replay=%s window=%u\n",
               kay->macsec_protect ? "on" : "off", kay->macsec_encrypt ? "on" : "off",
               (unsigned)kay->macsec_validate < 3 ? validate[kay->macsec_validate] : "?",
               kay->macsec_replay_protect ? "on" : "off", kay->macsec_replay_window);
    }
    printf("  macsec_if=%s\n", find_macsec_if(dev, sizeof(dev)) ? dev : "none");
    fflush(stdout);
}

/* ------------------------------------------------------------ イベント */

/* [from, to) を dst に写す（切り詰めあり）。 */
static void copy_field(char *dst, size_t len, const char *from, const char *to)
{
    size_t n = (size_t)(to - from);

    if (n >= len)
    {
        n = len - 1;
    }
    os_memcpy(dst, from, n);
    dst[n] = '\0';
}

/* "status='S' parameter='P'" から S と P を取り出す。 */
static void eap_status(const char *txt)
{
    char status[64] = "", param[256] = "";
    const char *a, *b;

    if ((a = os_strstr(txt, "status='")) && (b = os_strchr(a + 8, '\'')))
    {
        copy_field(status, sizeof(status), a + 8, b);
    }
    if ((a = os_strstr(txt, "parameter='")) && (b = os_strrchr(a + 11, '\'')))
    {
        copy_field(param, sizeof(param), a + 11, b);
    }
    if (os_strcmp(status, "remote certificate verification") == 0)
    {
        if (os_strcmp(param, "success") == 0)
        {
            st.server_cert = 1;
            rd_event(st.tag, "EAP-TLS サーバー証明書検証", st.target, "成功",
                     "CA への連鎖・有効期限・サーバー名（%s）を確認", st.server_name);
        }
        else
        {
            st.server_cert = 0; /* 詳細は TLS-CERT-ERROR で記録済み */
        }
    }
    else if (os_strcmp(status, "local TLS alert") == 0)
    {
        if (!st.eap_reason[0])
        {
            os_snprintf(st.eap_reason, sizeof(st.eap_reason), "端末が TLS アラートを送信: %s",
                        param);
        }
        rd_event(st.tag, "EAP-TLS", st.target, "TLSアラート送信", "%s", param);
    }
    else if (os_strcmp(status, "remote TLS alert") == 0)
    {
        os_snprintf(st.eap_reason, sizeof(st.eap_reason),
                    "RADIUS から TLS アラートを受信: %s（サーバー証明書の検証=%s）", param,
                    st.server_cert == 1   ? "成功"
                    : st.server_cert == 0 ? "失敗"
                                          : "未到達");
        rd_event(st.tag, "EAP-TLS", st.target, "TLSアラート受信", "%s", param);
    }
}

static void on_msg(void *ctx, int level, enum wpa_msg_type type, const char *txt, size_t len)
{
    (void)level;
    (void)type;
    (void)len;
    if (!st.auth || ctx != st.auth)
    {
        return;
    }
    if (os_strncmp(txt, "CTRL-EVENT-EAP-STARTED", 22) == 0)
    {
        st.eap_success_seen = false; /* 新しい EAP 交換の開始 */
        st.eap_starts++;
        rd_event(st.tag, "EAP", st.target, "開始",
                 "Authenticator から EAP 要求を受信（この接続で %u 回目）", st.eap_starts);
    }
    else if (os_strncmp(txt, "CTRL-EVENT-EAP-SUCCESS", 22) == 0)
    {
        st.eap_success_seen = true;
        rd_log(st.tag, "EAP success event");
        rd_event(st.tag, "EAP-TLS", st.target, "成功",
                 "EAP-Success を受信（サーバー証明書の検証=%s）",
                 st.server_cert == 1 ? "成功" : "未確認");
    }
    else if (os_strncmp(txt, "CTRL-EVENT-EAP-FAILURE", 22) == 0)
    {
        st.eap_success_seen = false;
        st.eap_failures++;
        rd_log(st.tag, "EAP failure event");
        if (!st.eap_reason[0] && st.server_cert == 1)
        {
            os_strlcpy(
                st.eap_reason,
                "TLS 交換の後に EAP-Failure を受信（RADIUS が拒否。理由は端末では取得できない）",
                sizeof(st.eap_reason));
        }
        if (st.eap_reason[0])
        {
            rd_event(st.tag, "EAP-TLS", st.target, "失敗",
                     "%s。サーバー証明書の検証=%s（RADIUS 側の理由は decisions.log）",
                     st.eap_reason,
                     st.server_cert == 1   ? "成功"
                     : st.server_cert == 0 ? "失敗"
                                           : "未到達");
        }
        else
        {
            rd_event(st.tag, "EAP-TLS", st.target, "失敗",
                     "EAP-Failure を受信。サーバー証明書の検証に至らず、TLS アラートもない");
        }
    }
    else if (os_strncmp(txt, "CTRL-EVENT-EAP-TLS-CERT-ERROR ", 30) == 0)
    {
        /* reason=… depth=… subject='…' err='…'（証明書の公開情報だけ） */
        os_snprintf(st.eap_reason, sizeof(st.eap_reason), "端末がサーバー証明書を拒否: %s",
                    txt + 30);
        rd_event(st.tag, "EAP-TLS サーバー証明書検証", st.target, "失敗", "%s", txt + 30);
    }
    else if (os_strncmp(txt, "CTRL-EVENT-EAP-STATUS ", 22) == 0)
    {
        eap_status(txt + 22);
    }
}

static void tick(void *eloop_ctx, void *user_ctx)
{
    struct os_reltime now;

    (void)eloop_ctx;
    (void)user_ctx;
    if (st.auth && !st.kay)
    {
        if (st.eap_success_seen && auth_authorized())
        {
            /* 自端末の最終 EAP 成功: MKA を開始する。 */
            rd_log(st.tag, "final EAP success confirmed (EAP-Success, COMPLETED); starting KaY");
            rd_event(st.tag, "ポート認可（端末側）", st.target, "Authorized",
                     "EAP-Success と EAPOL 状態機械の COMPLETED を確認");
            start_kay();
        }
        else
        {
            os_get_reltime(&now);
            if (os_reltime_expired(&now, &st.connect_time, st.auth_timeout))
            {
                rd_log(st.tag, "EAP did not succeed within %d s; KaY not started", st.auth_timeout);
                rd_event(st.tag, "EAP-TLS", st.target, "タイムアウト",
                         "%d 秒以内に成功せず、MKA は開始しない。観測: EAP 開始 %u 回、EAP-Failure "
                         "%u 回、サーバー証明書の検証=%s、wpa_state=%s、最後の理由=%s",
                         st.auth_timeout, st.eap_starts, st.eap_failures,
                         st.server_cert == 1   ? "成功"
                         : st.server_cert == 0 ? "失敗"
                                               : "未到達",
                         wpa_supplicant_state_txt(st.auth->wpa_state),
                         st.eap_reason[0] ? st.eap_reason
                         : st.eap_starts  ? "EAP 要求の後、成功・失敗の応答なし"
                                          : "Authenticator から EAP 要求なし");
                do_disconnect(false, "認証タイムアウト");
            }
        }
    }
    if (st.kay)
    {
        ensure_macsec_addr();
        mka_observe();
    }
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

    (void)eloop_ctx;
    (void)sock_ctx;
    n = read(sock, buf + used, sizeof(buf) - 1 - used);
    if (n <= 0)
    {
        eloop_unregister_read_sock(sock);
        st.menu = false;
        rd_log(st.tag, "stdin closed; menu disabled (stop with SIGTERM)");
        return;
    }
    used += (size_t)n;
    buf[used] = '\0';
    while ((nl = os_strchr(buf, '\n')))
    {
        size_t line_len = (size_t)(nl - buf);
        char cmd[16];

        *nl = '\0';
        os_strlcpy(cmd, buf, sizeof(cmd));
        cmd[strcspn(cmd, "\r \t")] = '\0';
        os_memmove(buf, nl + 1, used - line_len); /* 終端の NUL も含めて移動する */
        used -= line_len + 1;
        if (os_strcmp(cmd, "1") == 0)
        {
            do_connect();
        }
        else if (os_strcmp(cmd, "2") == 0)
        {
            do_status();
        }
        else if (os_strcmp(cmd, "3") == 0)
        {
            do_disconnect(true, "メニュー 3（切断）");
        }
        else if (os_strcmp(cmd, "4") == 0)
        {
            rd_log(st.tag, "reconnect");
            do_disconnect(true, "メニュー 4（再接続）");
            do_connect();
        }
        else if (os_strcmp(cmd, "0") == 0)
        {
            do_disconnect(false, "メニュー 0（終了）");
            rd_log(st.tag, "quit");
            eloop_terminate();
            return;
        }
        else if (cmd[0])
        {
            printf("unknown choice: %s\n", cmd);
        }
        show_menu();
    }
    if (used == sizeof(buf) - 1)
    {
        used = 0; /* 長すぎる行は破棄する */
    }
}

int main(int argc, char *argv[])
{
    struct wpa_params params;
    char name[64], stamp[32];
    const char *log_dir;
    int ret;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s CONFIG [KEY=VALUE...]\n", argv[0]);
        return 2;
    }
    if (rd_config_load(argv[1], argc - 2, argv + 2) < 0)
    {
        return 2;
    }
    st.identity = rd_config_get_required("identity");
    st.ifname = rd_config_get_required("access_if");
    st.macsec_addr = rd_config_get_required("macsec_addr");
    st.server_name = rd_config_get_required("radius_server_name");
    st.bundle = rd_config_get_path("bundle", NULL);
    st.template_dir = rd_config_get_path("template_dir", rd_install_path("templates"));
    st.auth_timeout = rd_config_get_int("auth_timeout", 30);
    st.start_period = rd_config_get_int("eapol_start_period", 5);
    if (st.start_period < 1)
    {
        st.start_period = 1;
    }
    log_dir = rd_config_get_path("log_dir", rd_install_path("var/log"));
    os_strlcpy(st.state, "disconnected", sizeof(st.state));
    os_snprintf(st.tag, sizeof(st.tag), "supplicant %s", st.identity);

    os_snprintf(name, sizeof(name), "supplicant-%s", st.identity);
    if (rd_log_start_dual(log_dir, name) < 0)
    {
        return 1;
    }
    /* 物理 NIC の名前の誤りを、接続操作の前に知らせる。 */
    if (!if_nametoindex(st.ifname))
    {
        rd_log(st.tag, "access_if %s not found", st.ifname);
        rd_log_close();
        return 1;
    }
    if_mac_target();
    rd_format_file_timestamp(stamp, sizeof(stamp));
    os_snprintf(st.oss_log, sizeof(st.oss_log), "%s/supplicant-%s-wpa-%s.log", log_dir, st.identity,
                stamp);

    os_memset(&params, 0, sizeof(params));
    params.wpa_debug_level = MSG_INFO; /* MSG_DEBUG や -K 相当は使わない: 鍵を出力しない */
    params.wpa_debug_timestamp = 1;
    params.wpa_debug_file_path = st.oss_log;
    st.global = wpa_supplicant_init(&params);
    if (!st.global)
    {
        rd_log(st.tag, "wpa_supplicant_init failed");
        return 1;
    }
    wpa_msg_register_cb(on_msg);
    rd_log(st.tag, "embedded wpa_supplicant %s ready; log %s, OSS log %s", VERSION_STR,
           rd_log_file_path(), st.oss_log);
    st.menu = eloop_register_read_sock(STDIN_FILENO, on_stdin, NULL, NULL) == 0;
    eloop_register_timeout(0, 200000, tick, NULL, NULL);
    show_menu();

    ret = wpa_supplicant_run(st.global); /* SIGINT/SIGTERM でループを抜ける */
    eloop_cancel_timeout(tick, NULL, NULL);
    if (st.kay || st.auth)
    {
        do_disconnect(false, "シグナルによる終了");
    }
    wpa_supplicant_deinit(st.global);
    rd_log(st.tag, "exit");
    rd_log_close();
    return ret ? 1 : 0;
}
