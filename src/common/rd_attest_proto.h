/**
 * @file    rd_attest_proto.h
 * @brief   rd_lab のダミーアテステーションの内側 EAP 方式（RDATTEST）の形式。
 * @details 端末（rd-supplicant の EAP peer 方式）と Verifier（rd-radius）が共有する。
 *
 *          TEAP（RFC 7170）のトンネル内の EAP-Payload TLV で運ぶ内側 EAP 方式で、
 *          EAP 種別は RFC 3748 の Experimental（255）を使う。標準 EAP-TLS の交換には
 *          何も足さず、TEAP の外にも別の経路を作らない。
 *
 *          EAP の Type-Data（種別 255 の後ろ）:
 *            "RDAT"（4 バイト） | 版（1 バイト、1） | 操作（1 バイト） | TLV ...
 *            TLV: 種類（1 バイト） | 長さ（2 バイト、ビッグエンディアン） | 値
 *          操作:
 *            CHALLENGE（Verifier → 端末）: NONCE、SESSION
 *            EVIDENCE （端末 → Verifier）: SESSION、FORMAT、PRODUCER、TRIAL、
 *                      形式ごとの TLV、GEN_US
 *          形式:
 *            DUMMY（1）: NONCE（受け取った nonce の写し）、MEASUREMENT（試験用の計測値
 *                        32 バイト）。署名も TPM も使わない「ダミー」で、証拠としての
 *                        強さはない。
 *            TPM2_QUOTE（2）: 予約（swtpm / TPM の Quote に差し替えるときに使う。
 *                        QUOTE_ATTEST、QUOTE_SIG、PCR_SELECT を想定。今回は未実装）。
 *          鍵・秘密の値は含めない（nonce と計測値は秘密ではない）。
 *          TLV の符号化と探索は rd_attest_tlv.h。
 */
#ifndef RD_ATTEST_PROTO_H
#define RD_ATTEST_PROTO_H

/** EAP 種別。RFC 3748 の Experimental。 */
#define RD_ATTEST_EAP_TYPE 255

/** 内側方式の名前（wpa_supplicant の phase2 "auth=RDATTEST"）。 */
#define RD_ATTEST_METHOD_NAME "RDATTEST"

/** Type-Data の先頭の識別子。 */
#define RD_ATTEST_MAGIC "RDAT"

/** RD_ATTEST_MAGIC の長さ（終端を含まない）。 */
#define RD_ATTEST_MAGIC_LEN 4

/** 形式の版。 */
#define RD_ATTEST_VERSION 1

/** Type-Data の中の版の位置。 */
#define RD_ATTEST_VERSION_OFFSET 4

/** Type-Data の中の操作の位置。 */
#define RD_ATTEST_OP_OFFSET 5

/** Type-Data のヘッダ長（magic 4 + 版 1 + 操作 1）。この後ろが TLV の列。 */
#define RD_ATTEST_HDR_LEN 6

/** TLV のヘッダ長（種類 1 + 長さ 2）。 */
#define RD_ATTEST_TLV_HEADER_LEN 3

/** TLV の値の最大長（長さの欄が 16 ビット）。 */
#define RD_ATTEST_TLV_VALUE_MAX 0xffff

/** 操作。 */
enum rd_attest_op
{
    RD_ATTEST_OP_CHALLENGE = 1,
    RD_ATTEST_OP_EVIDENCE = 2,
};

/** TLV の種類。 */
enum rd_attest_tlv
{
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

/** 証拠の形式。 */
enum rd_attest_format
{
    RD_ATTEST_FMT_DUMMY = 1,
    RD_ATTEST_FMT_TPM2_QUOTE = 2, /**< 予約 */
};

/** nonce の長さ（バイト）。 */
#define RD_ATTEST_NONCE_LEN 32

/** session（Verifier が発行する識別子）の長さ（バイト）。 */
#define RD_ATTEST_SESSION_LEN 8

/** 試験用の計測値の長さ（バイト）。 */
#define RD_ATTEST_MEASUREMENT_LEN 32

/** 試行 ID の最大長（終端を含まない）。 */
#define RD_ATTEST_TRIAL_MAX 48

/** GEN_US（端末が申告する証拠生成時間、マイクロ秒、32 ビット BE）の長さ。 */
#define RD_ATTEST_GEN_US_LEN 4

#endif /* RD_ATTEST_PROTO_H */
