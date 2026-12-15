/**
 * @file    evidence_dummy.c
 * @brief   ダミーの証拠生成処理（形式 RD_ATTEST_FMT_DUMMY）。契約は attest_evidence.h。
 * @details Verifier の nonce をそのまま写し、設定された試験用の計測値（32 バイト）を添える。
 *          端末の実際の状態は測らず、TPM・Quote・署名・PCR・IMA ログは使わない。ここで
 *          測る生成時間はこの処理の時間で、TPM の処理時間ではない。
 */
#include "attest_evidence.h"

#include <string.h>

#include "rd_attest_proto.h"

/*============================================================================
 * Private state
 *===========================================================================*/

/** 試験用の計測値（rd_evidence_dummy_producer で設定する）。 */
static uint8_t dummy_measurement[RD_ATTEST_MEASUREMENT_LEN];

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief nonce の写しと試験用の計測値の TLV を追記する。
 * @retval 0 成功。@retval -1 容量不足。
 */
static int generate_dummy_evidence(const struct rd_evidence_request *request,
                                   struct rd_attest_tlv_buffer *out)
{
    if (rd_attest_tlv_put(out, RD_ATTEST_TLV_NONCE, request->nonce, request->nonce_len) < 0 ||
        rd_attest_tlv_put(out, RD_ATTEST_TLV_MEASUREMENT, dummy_measurement,
                          sizeof(dummy_measurement)) < 0)
    {
        return -1;
    }
    return 0;
}

static const struct rd_evidence_producer dummy_producer = {
    .name = "dummy",
    .format = RD_ATTEST_FMT_DUMMY,
    .generate = generate_dummy_evidence,
};

/*============================================================================
 * Public functions
 *===========================================================================*/

const struct rd_evidence_producer *rd_evidence_dummy_producer(const uint8_t *measurement)
{
    memcpy(dummy_measurement, measurement, sizeof(dummy_measurement));
    return &dummy_producer;
}
