/**
 * @file    attest_evidence.h
 * @brief   端末の証拠生成処理（Evidence producer）の差し替え口。
 * @details 内側 EAP 方式（attest_peer.c）は、Verifier から受け取った nonce を渡して証拠の
 *          TLV を作らせるだけで、形式の中身は知らない。今回は「ダミー」の生成処理
 *          （evidence_dummy.c）だけを持つ。swtpm や TPM の Quote に差し替えるときは、
 *          同じ形の生成処理（format = RD_ATTEST_FMT_TPM2_QUOTE）を足し、設定
 *          attestation= で選ぶ。OSS のヘッダに依存しない C。
 */
#ifndef ATTEST_EVIDENCE_H
#define ATTEST_EVIDENCE_H

#include <stddef.h>
#include <stdint.h>

#include "rd_attest_tlv.h"

/** 証拠生成の入力。 */
struct rd_evidence_request
{
    const char *identity; /**< 端末名（証明書の CN と同じ）。ダミーでは使わず NULL */
    const uint8_t *nonce; /**< 証拠に入れる nonce */
    size_t nonce_len;     /**< nonce の長さ（バイト） */
};

/** 証拠生成処理。 */
struct rd_evidence_producer
{
    const char *name; /**< 設定 attestation= の値。例 "dummy" */
    int format;       /**< enum rd_attest_format の値 */
    /**
     * 形式ごとの TLV を out に追記する。
     * @retval 0 成功。@retval -1 失敗（out の内容は不定）。
     */
    int (*generate)(const struct rd_evidence_request *request, struct rd_attest_tlv_buffer *out);
};

/**
 * @brief ダミーの生成処理を返す。
 * @details 試験用の計測値を内部に写し、生成時には nonce の写しと計測値を返す。
 *          TPM も署名も使わない。
 * @param[in] measurement 試験用の計測値（RD_ATTEST_MEASUREMENT_LEN バイト）。NULL 不可。
 *                        呼び出し後に解放してよい。
 * @return 生成処理（静的な領域。解放しない）。
 * @note 計測値はプロセスで 1 つだけ持つ。2 回呼ぶと後の値で上書きする。
 */
const struct rd_evidence_producer *rd_evidence_dummy_producer(const uint8_t *measurement);

#endif /* ATTEST_EVIDENCE_H */
