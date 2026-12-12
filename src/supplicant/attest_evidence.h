/*
 * 端末の証拠生成処理（Evidence producer）の差し替え口。
 *
 * 内側 EAP 方式（attest_peer.c）は、Verifier から受け取った nonce を渡して
 * 証拠の TLV を作らせるだけで、形式の中身は知らない。今回は「ダミー」の生成
 * 処理（evidence_dummy.c）だけを持つ。swtpm や TPM の Quote に差し替えるとき
 * は、同じ形の生成処理（format = RD_ATTEST_FMT_TPM2_QUOTE）を足し、設定
 * attestation= で選ぶ。OSS のヘッダに依存しない C。
 */
#ifndef ATTEST_EVIDENCE_H
#define ATTEST_EVIDENCE_H

#include <stddef.h>
#include <stdint.h>

struct rd_evidence_req {
	const char *identity;       /* 端末名（証明書の CN と同じ） */
	const uint8_t *nonce;       /* Verifier が発行した nonce */
	size_t nonce_len;
};

/* 生成した TLV を詰める出力（attest_tlv_put で追記する）。 */
struct rd_evidence_buf {
	uint8_t *data;
	size_t cap;
	size_t used;
};

struct rd_evidence_producer {
	const char *name;           /* 設定 attestation= の値。例 "dummy" */
	int format;                 /* RD_ATTEST_FMT_* */
	/* 形式ごとの TLV を OUT に追記する。0 成功、-1 失敗。 */
	int (*generate)(const struct rd_evidence_req *req,
			struct rd_evidence_buf *out);
};

/* TLV（種類 1 バイト、長さ 2 バイト BE、値）を追記する。0 成功、-1 容量不足。 */
int attest_tlv_put(struct rd_evidence_buf *b, uint8_t type, const void *val,
		   size_t len);

/*
 * ダミーの生成処理。試験用の計測値（32 バイト）を設定し、nonce の写しと
 * 計測値を返す。TPM も署名も使わない。
 */
const struct rd_evidence_producer *rd_evidence_dummy(const uint8_t *measurement);

#endif /* ATTEST_EVIDENCE_H */
