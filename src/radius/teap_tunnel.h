/**
 * @file    teap_tunnel.h
 * @brief   FreeRADIUS が持つ TEAP の TLS トンネルから固有の値を読み、アテステーションの状態を
 *          トンネルに結び付ける。
 * @details 状態は TLS の接続（SSL）に付け、FreeRADIUS がセッションを捨てるときに一緒に消える。
 *          別のトンネルの状態を取り違えることはない。
 */
#ifndef TEAP_TUNNEL_H
#define TEAP_TUNNEL_H

#include <stdbool.h>
#include <stdint.h>

#include <freeradius-devel/radiusd.h>

#include "attest_verifier.h"
#include "rd_attest_keys.h"
#include "rd_eap_session.h"

/** ハンドシェイクが終わったトンネル。 */
struct rd_teap_tunnel
{
    /** TEAP の EAP Session-Id（Type 0x37 と tls-unique。RFC 9930 3.8）。 */
    uint8_t session_id[RD_EAP_SESSION_ID_LENGTH];
    uint8_t binding[RD_ATTEST_BINDING_LENGTH];     /**< TLS exporter による固有の値 */
    uint8_t certificate_sha256[RD_SHA256_LENGTH]; /**< 検証済みのクライアント証明書（DER） */
    /**
     * アテステーションの状態。この要求の内側の処理（authenticate）の間だけ使える。
     * post-auth では、rlm_eap がセッションを解放した後のことがあるので使わず、下の写しを使う。
     */
    struct rd_attest_session *attestation;
    /**
     * この要求の前までに合格した端末の登録名。合格していなければ空文字列。最終判定は、合格の
     * 次の要求（Crypto-Binding の確認）で行うので、この写しで足りる。
     */
    char attested_name[RD_ATTEST_TERMINAL_NAME_SIZE];
};

/**
 * @brief 外側の要求の State が指す TEAP のトンネルを探し、値を読む。
 * @details rlm_eap が要求の処理を始める前（authorize の先頭）に呼ぶ。TLS 1.2 で、Extended
 *          Master Secret（RFC 7627）を使い、再開ではないハンドシェイクだけを受け付ける。
 * @param[in]  request 外側の要求。
 * @param[out] tunnel  読んだ値。失敗時は不定。
 * @retval true  読めた。
 * @retval false TEAP のトンネルがまだない、クライアント証明書がない、または上の条件を
 *               満たさない。
 */
bool rd_teap_tunnel_find(REQUEST *request, struct rd_teap_tunnel *tunnel);

/**
 * @brief アテステーションの状態を TLS の接続に付ける準備をする。
 * @details モジュールの読み込み時に 1 回呼ぶ。
 * @retval true  成功。
 * @retval false OpenSSL の失敗。
 */
bool rd_teap_tunnel_init(void);

#endif /* TEAP_TUNNEL_H */
