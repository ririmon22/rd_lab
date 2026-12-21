/**
 * @file    rd_mka_status.c
 * @brief   hostap の KaY から MKA と SA の状態を読む。契約は rd_mka_status.h。
 */

/* hostap のソースは utils/includes.h を最初に読む前提で書かれている。 */
#include "utils/includes.h"

#include "utils/common.h"
#include "utils/list.h"
#include "pae/ieee802_1x_kay.h"
#include "pae/ieee802_1x_kay_i.h"

#include "rd_macsec_cipher.h"
#include "rd_mka_status.h"

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief 参加者 1 つの、使用中かつ有効な SA を数えて要約に足す。
 * @param[in]     participant MKA の参加者。
 * @param[in,out] status      要約。
 */
static void count_enabled_sas(const struct ieee802_1x_mka_participant *participant,
                              struct rd_mka_status *status)
{
    struct transmit_sa *tx_sa;
    struct receive_sc *rx_sc;
    struct receive_sa *rx_sa;

    if (participant->txsc != NULL)
    {
        dl_list_for_each(tx_sa, &participant->txsc->sa_list, struct transmit_sa, list)
        {
            if (tx_sa->in_use && tx_sa->enable_transmit)
            {
                status->tx_sa_enabled++;
            }
        }
    }
    dl_list_for_each(rx_sc, &participant->rxsc_list, struct receive_sc, list)
    {
        dl_list_for_each(rx_sa, &rx_sc->sa_list, struct receive_sa, list)
        {
            if (rx_sa->in_use && rx_sa->enable_receive)
            {
                status->rx_sa_enabled++;
            }
        }
    }
}

/*============================================================================
 * Public functions
 *===========================================================================*/

struct rd_mka_status rd_mka_status_collect(const struct ieee802_1x_kay *kay)
{
    struct rd_mka_status status = {0};
    struct ieee802_1x_mka_participant *participant;

    if (kay == NULL)
    {
        return status;
    }
    status.secured = kay->secured;
    status.has_required_cipher = kay->macsec_csindex == RD_MACSEC_KAY_CIPHER_INDEX;
    dl_list_for_each(participant, &kay->participant_list, struct ieee802_1x_mka_participant, list)
    {
        if (!participant->principal)
        {
            continue;
        }
        status.principal = true;
        status.key_server = participant->is_key_server;
        status.live_peers = dl_list_len(&participant->live_peers);
        status.potential_peers = dl_list_len(&participant->potential_peers);
        count_enabled_sas(participant, &status);
    }
    return status;
}
