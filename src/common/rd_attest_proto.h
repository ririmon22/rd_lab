/*
 * rd_lab ダミーアテステーションの内側 EAP 方式（RDATTEST）の形式。
 * 端末（rd-supplicant の EAP peer 方式）と Verifier（rd-radius）が共有する。
 *
 * TEAP（RFC 7170）のトンネル内の EAP-Payload TLV で運ぶ内側 EAP 方式で、
 * EAP 種別は RFC 3748 の Experimental（255）を使う。標準 EAP-TLS の交換には
 * 何も足さず、TEAP の外にも別の経路を作らない。
 *
 * EAP の Type-Data（種別 255 の後ろ）:
 *   "RDAT"（4 バイト） | 版（1 バイト、1） | 操作（1 バイト） | TLV ...
 *   TLV: 種類（1 バイト） | 長さ（2 バイト、ビッグエンディアン） | 値
 * 操作:
 *   CHALLENGE（Verifier → 端末）: NONCE、SESSION
 *   EVIDENCE （端末 → Verifier）: SESSION、FORMAT、PRODUCER、TRIAL、
 *             形式ごとの TLV、GEN_US
 * 形式:
 *   DUMMY（1）: NONCE（受け取った nonce の写し）、MEASUREMENT（試験用の計測値
 *               32 バイト）。署名も TPM も使わない「ダミー」で、証拠としての
 *               強さはない。
 *   TPM2_QUOTE（2）: 予約（swtpm / TPM の Quote に差し替えるときに使う。
 *               QUOTE_ATTEST、QUOTE_SIG、PCR_SELECT を想定。今回は未実装）。
 * 鍵・秘密の値は含めない（nonce と計測値は秘密ではない）。
 */
#ifndef RD_ATTEST_PROTO_H
#define RD_ATTEST_PROTO_H

#define RD_ATTEST_EAP_TYPE 255          /* RFC 3748: Experimental */
#define RD_ATTEST_METHOD_NAME "RDATTEST"
#define RD_ATTEST_MAGIC "RDAT"
#define RD_ATTEST_VERSION 1
#define RD_ATTEST_HDR_LEN 6             /* magic 4 + 版 1 + 操作 1 */

enum rd_attest_op {
	RD_ATTEST_OP_CHALLENGE = 1,
	RD_ATTEST_OP_EVIDENCE = 2,
};

enum rd_attest_tlv {
	RD_ATTEST_TLV_NONCE = 1,
	RD_ATTEST_TLV_SESSION = 2,
	RD_ATTEST_TLV_FORMAT = 3,
	RD_ATTEST_TLV_PRODUCER = 4,
	RD_ATTEST_TLV_TRIAL = 5,
	RD_ATTEST_TLV_MEASUREMENT = 6,
	RD_ATTEST_TLV_GEN_US = 7,
	/* TPM2_QUOTE 用の予約 */
	RD_ATTEST_TLV_QUOTE_ATTEST = 16,
	RD_ATTEST_TLV_QUOTE_SIG = 17,
	RD_ATTEST_TLV_PCR_SELECT = 18,
};

enum rd_attest_format {
	RD_ATTEST_FMT_DUMMY = 1,
	RD_ATTEST_FMT_TPM2_QUOTE = 2,  /* 予約 */
};

#define RD_ATTEST_NONCE_LEN 32
#define RD_ATTEST_SESSION_LEN 8
#define RD_ATTEST_MEASUREMENT_LEN 32
#define RD_ATTEST_TRIAL_MAX 48

#endif /* RD_ATTEST_PROTO_H */
