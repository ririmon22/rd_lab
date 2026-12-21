/**
 * @file    rd_macsec_cipher.c
 * @brief   MACsec の暗号スイートをカーネルから読んで確かめる。契約は rd_macsec_cipher.h。
 */
#include "rd_macsec_cipher.h"

#include <stddef.h>
#include <string.h>

#include <linux/if_macsec.h>
#include <netlink/netlink.h>
#include <netlink/route/link.h>
#include <netlink/route/link/macsec.h>

const uint64_t RD_MACSEC_CIPHER_SUITE = MACSEC_CIPHER_ID_GCM_AES_256;

/** @brief カーネルの暗号スイートが GCM-AES-256 かを判定する。 */
bool rd_macsec_uses_required_cipher(const char *ifname)
{
    struct nl_sock *sock = nl_socket_alloc();
    struct rtnl_link *link = NULL;
    uint64_t cipher_suite = 0;
    bool is_required = false;

    if (sock == NULL)
    {
        return false;
    }
    if (nl_connect(sock, NETLINK_ROUTE) == 0 && rtnl_link_get_kernel(sock, 0, ifname, &link) == 0)
    {
        const char *type = rtnl_link_get_type(link);

        is_required = type != NULL && strcmp(type, "macsec") == 0 &&
                      rtnl_link_macsec_get_cipher_suite(link, &cipher_suite) == 0 &&
                      cipher_suite == RD_MACSEC_CIPHER_SUITE;
        rtnl_link_put(link);
    }
    nl_socket_free(sock);
    return is_required;
}
