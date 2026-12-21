/**
 * @file    teap_tunnel.h
 * @brief   FreeRADIUS が持つ TEAP の TLS トンネルから、接続ごとに固有の値を読む。
 */
#ifndef TEAP_TUNNEL_H
#define TEAP_TUNNEL_H

#include <stdbool.h>
#include <stdint.h>

#include <freeradius-devel/radiusd.h>

#include "rd_eap_session.h"

/** ハンドシェイクが終わったトンネル。 */
struct rd_teap_tunnel
{
    /** TEAP の EAP Session-Id（Type 0x37 と tls-unique。RFC 9930 3.8）。 */
    uint8_t session_id[RD_EAP_SESSION_ID_LENGTH];
};

/**
 * @brief 外側の要求の State が指す TEAP のトンネルを探し、値を読む。
 * @details rlm_eap が要求の処理を始める前（authorize の先頭）に呼ぶ。TLS 1.2 で、Extended
 *          Master Secret（RFC 7627）を使い、再開ではないハンドシェイクだけを受け付ける。
 * @param[in]  request 外側の要求。
 * @param[out] tunnel  読んだ値。失敗時は不定。
 * @retval true  読めた。
 * @retval false TEAP のトンネルがまだない、または上の条件を満たさない。
 */
bool rd_teap_tunnel_find(REQUEST *request, struct rd_teap_tunnel *tunnel);

#endif /* TEAP_TUNNEL_H */
