/*
 * ダミーの証拠生成処理（形式 RD_ATTEST_FMT_DUMMY）。
 *
 * Verifier の nonce をそのまま写し、設定された試験用の計測値（32 バイト）を
 * 添える。端末の実際の状態は測らず、TPM・Quote・署名・PCR・IMA ログは使わ
 * ない。ここで測る生成時間はこの処理の時間で、TPM の処理時間ではない。
 */
#include <string.h>

#include "rd_attest_proto.h"
#include "attest_evidence.h"

static uint8_t dummy_measurement[RD_ATTEST_MEASUREMENT_LEN];

int attest_tlv_put(struct rd_evidence_buf *b, uint8_t type, const void *val,
		   size_t len)
{
	if (len > 0xffff || b->used + 3 + len > b->cap)
		return -1;
	b->data[b->used++] = type;
	b->data[b->used++] = (uint8_t) (len >> 8);
	b->data[b->used++] = (uint8_t) len;
	if (len)
		memcpy(b->data + b->used, val, len);
	b->used += len;
	return 0;
}

static int dummy_generate(const struct rd_evidence_req *req,
			  struct rd_evidence_buf *out)
{
	if (attest_tlv_put(out, RD_ATTEST_TLV_NONCE, req->nonce,
			   req->nonce_len) < 0 ||
	    attest_tlv_put(out, RD_ATTEST_TLV_MEASUREMENT, dummy_measurement,
			   sizeof(dummy_measurement)) < 0)
		return -1;
	return 0;
}

static const struct rd_evidence_producer dummy = {
	.name = "dummy",
	.format = RD_ATTEST_FMT_DUMMY,
	.generate = dummy_generate,
};

const struct rd_evidence_producer *rd_evidence_dummy(const uint8_t *measurement)
{
	memcpy(dummy_measurement, measurement, sizeof(dummy_measurement));
	return &dummy;
}
