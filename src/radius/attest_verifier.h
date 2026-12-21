/**
 * @file    attest_verifier.h
 * @brief   Verifier: CHALLENGE を作り、EVIDENCE を判定する。
 * @details 状態は 1 つの TEAP のトンネルに 1 つ（struct rd_attest_session）で、所有者は
 *          teap_tunnel.c。FreeRADIUS には依存しない。RADIUS の応答とログは rlm_rd_teap.c、
 *          TPM の暗号は tpm_crypto.c が担当する。
 */
#ifndef ATTEST_VERIFIER_H
#define ATTEST_VERIFIER_H

#include <stddef.h>
#include <stdint.h>

#include "attest_registry.h"
#include "rd_attest_keys.h"
#include "rd_attest_message.h"

/** アテステーションの進み具合。FAILED と PASSED からは、ほかの状態に移らない。 */
enum rd_attest_state
{
    RD_ATTEST_NOT_STARTED = 0,
    RD_ATTEST_WAITING, /**< CHALLENGE を送り、EVIDENCE を待っている */
    RD_ATTEST_PASSED,
    RD_ATTEST_FAILED
};

/** 1 つのトンネルのアテステーション。0 で初期化する。 */
struct rd_attest_session
{
    enum rd_attest_state state;
    const struct rd_attest_terminal *terminal; /**< 登録の中を指す。開始前は NULL */
    uint8_t nonce[RD_ATTEST_NONCE_LENGTH];
    uint8_t secret[RD_ATTEST_SECRET_LENGTH]; /**< 秘密。判定が終わったら消す */
    int64_t deadline_ms;                     /**< EVIDENCE の期限（単調時計） */
};

/**
 * @brief 端末の証明書を登録と照合し、CHALLENGE を作る。
 * @param[in,out] session            状態。成功すると WAITING、失敗すると FAILED になる。
 * @param[in]     registry           登録。session より長く有効であること。
 * @param[in]     terminal_name      認証済みの証明書の CN。
 * @param[in]     certificate_sha256 認証済みの証明書のハッシュ（RD_SHA256_LENGTH バイト）。
 * @param[in]     deadline_ms        EVIDENCE の期限（単調時計、ミリ秒）。
 * @param[out]    challenge          CHALLENGE。失敗時は使わない。
 * @return NULL なら成功。失敗なら理由（静的な文字列）。
 */
const char *rd_attest_create_challenge(struct rd_attest_session *session,
                                       const struct rd_attest_registry *registry,
                                       const char *terminal_name, const uint8_t *certificate_sha256,
                                       int64_t deadline_ms, struct rd_attest_message *challenge);

/**
 * @brief EVIDENCE を判定する。
 * @details 次を順に確かめ、最初の不成立を理由にする。
 *            1. CHALLENGE を送った後の、最初の EVIDENCE である
 *            2. 期限の前に届いた
 *            3. メッセージと TPMS_ATTEST の形式が正しい（TPM が作った Quote である）
 *            4. 登録した AK の署名である
 *            5. qualifyingData が、nonce とこのトンネルから計算した値と一致する
 *            6. PCR の選択が、求めたものと一致する
 *            7. PCR の値のハッシュが、Quote の pcrDigest と一致する
 *            8. PCR の値が、登録した期待値と一致する
 * @param[in,out] session PASSED か FAILED になる。秘密は消す。
 * @param[in]     binding 検証に使うトンネル固有の値（RD_ATTEST_BINDING_LENGTH バイト）。
 * @param[in]     data    EVIDENCE（EAP Type の後ろ。信頼しない入力）。
 * @param[in]     length  data の長さ（バイト）。
 * @param[in]     now_ms  現在時刻（単調時計、ミリ秒）。
 * @param[out]    keys    内側方式の鍵。成功したときだけ有効。呼び出し側が消す。
 * @return NULL なら合格。不合格なら理由（静的な文字列）。
 */
const char *rd_attest_verify_evidence(struct rd_attest_session *session, const uint8_t *binding,
                                      const uint8_t *data, size_t length, int64_t now_ms,
                                      struct rd_attest_keys *keys);

#endif /* ATTEST_VERIFIER_H */
