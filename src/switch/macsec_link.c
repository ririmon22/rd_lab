/**
 * @file    macsec_link.c
 * @brief   アクセス NIC に対応する MACsec 仮想 NIC を作成・削除する。契約は macsec_link.h。
 */

/* hostapd のソースは utils/includes.h を最初に読む前提で書かれている。 */
#include "utils/includes.h"

#include <net/if.h>
#include <net/if_arp.h>
#include <sys/ioctl.h>

#include <linux/if_macsec.h>
#include <netlink/netlink.h>
#include <netlink/route/link.h>
#include <netlink/route/link/macsec.h>

#include "utils/common.h"
#include "pae/ieee802_1x_kay.h"

#include "macsec_link.h"
#include "rd_common.h"
#include "rd_macsec_cipher.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** ログのタグ。 */
#define LOG_TAG "macsec-link"

/** SCI のポート番号。hostapd の macsec_port の既定値（KaY が使う値）と同じにする。 */
#define SCI_PORT 1

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief NIC の MAC アドレスから SCI を作る。
 * @param[in]  parent_ifname 親の物理 NIC の名前。
 * @param[out] sci           SCI（カーネルに渡す形）。
 * @retval 0  成功。
 * @retval -1 MAC アドレスを読めない、または Ethernet でない。
 */
static int build_sci(const char *parent_ifname, uint64_t *sci)
{
    struct ieee802_1x_mka_sci identifier;
    struct ifreq ifr;
    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (sock < 0)
    {
        return -1;
    }
    os_memset(&ifr, 0, sizeof(ifr));
    os_strlcpy(ifr.ifr_name, parent_ifname, IFNAMSIZ);

    int result = ioctl(sock, SIOCGIFHWADDR, &ifr);

    close(sock);
    if (result < 0 || ifr.ifr_hwaddr.sa_family != ARPHRD_ETHER)
    {
        return -1;
    }
    os_memcpy(identifier.addr, ifr.ifr_hwaddr.sa_data, ETH_ALEN);
    identifier.port = host_to_be16(SCI_PORT);
    *sci = mka_sci_u64(&identifier);
    return 0;
}

/**
 * @brief 経路 netlink のソケットを開く。
 * @return ソケット（呼び出し側が nl_socket_free する）。失敗時は NULL。
 */
static struct nl_sock *open_route_socket(void)
{
    struct nl_sock *sock = nl_socket_alloc();

    if (sock != NULL && nl_connect(sock, NETLINK_ROUTE) < 0)
    {
        nl_socket_free(sock);
        sock = NULL;
    }
    if (sock == NULL)
    {
        rd_log(LOG_TAG, "cannot open route netlink socket");
    }
    return sock;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

int rd_macsec_link_create(const char *ifname, const char *parent_ifname)
{
    int parent_ifindex = (int)if_nametoindex(parent_ifname);
    uint64_t sci = 0;

    if (parent_ifindex == 0 || build_sci(parent_ifname, &sci) < 0)
    {
        rd_log(LOG_TAG, "cannot read the address of %s", parent_ifname);
        return -1;
    }

    struct nl_sock *sock = open_route_socket();
    struct rtnl_link *link = rtnl_link_macsec_alloc();
    int result = -1;

    if (sock != NULL && link != NULL)
    {
        rtnl_link_set_name(link, ifname);
        rtnl_link_set_link(link, parent_ifindex);
        rtnl_link_macsec_set_sci(link, sci);
        rtnl_link_macsec_set_cipher_suite(link, RD_MACSEC_CIPHER_SUITE);
        rtnl_link_macsec_set_encrypt(link, 1);
        rtnl_link_macsec_set_protect(link, 1);
        rtnl_link_macsec_set_validation_type(link, MACSEC_VALIDATE_STRICT);
        rtnl_link_macsec_set_replay_protect(link, 1);
        rtnl_link_macsec_set_window(link, 0);
        result = rtnl_link_add(sock, link, NLM_F_CREATE | NLM_F_EXCL);
        if (result < 0)
        {
            rd_log(LOG_TAG, "cannot create %s on %s: %s", ifname, parent_ifname,
                   nl_geterror(result));
        }
    }
    if (link != NULL)
    {
        rtnl_link_put(link);
    }
    if (sock != NULL)
    {
        nl_socket_free(sock);
    }
    return result < 0 ? -1 : 0;
}

int rd_macsec_link_delete(const char *ifname)
{
    if (if_nametoindex(ifname) == 0)
    {
        return 0;
    }

    struct nl_sock *sock = open_route_socket();
    struct rtnl_link *link = rtnl_link_alloc();
    int result = -1;

    if (sock != NULL && link != NULL)
    {
        rtnl_link_set_name(link, ifname);
        result = rtnl_link_delete(sock, link);
        if (result < 0)
        {
            rd_log(LOG_TAG, "cannot delete %s: %s", ifname, nl_geterror(result));
        }
    }
    if (link != NULL)
    {
        rtnl_link_put(link);
    }
    if (sock != NULL)
    {
        nl_socket_free(sock);
    }
    return result < 0 ? -1 : 0;
}
