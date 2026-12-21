/**
 * @file    rd_attest_message.h
 * @brief   アテステーションの内側 EAP 方式 RDATTEST のメッセージ形式（端末と Verifier で共通）。
 * @details TEAP のトンネル内の EAP-Payload TLV で運ぶ。EAP Type は 255（RFC 3748 の
 *          Experimental）。Type の後ろは次の形で、長さはビッグエンディアン。
 *
 *            "RDAT"（4）| 版（1）| 操作（1）| TLV ...
 *            TLV: 種類（1）| 長さ（2）| 値
 *
 *          CHALLENGE（Verifier → 端末）: NONCE、PCR_SELECT、CREDENTIAL、CREDENTIAL_SECRET
 *          EVIDENCE （端末 → Verifier）: QUOTE、SIGNATURE、PCR_VALUES
 *
 *          TPM の構造は TPM 2.0 Library Part 2 のワイヤ形式のまま運ぶ（tpm2-tss の libtss2-mu で
 *          変換する）。秘密を平文で運ぶ項目はない。仕様は docs/attestation-spec.md。
 */
#ifndef RD_ATTEST_MESSAGE_H
#define RD_ATTEST_MESSAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** EAP Type（RFC 3748 の Experimental）。 */
#define RD_ATTEST_EAP_TYPE 255

/** 内側方式の名前（wpa_supplicant の phase2 の "auth=RDATTEST"）。 */
#define RD_ATTEST_METHOD_NAME "RDATTEST"

/** 形式の版。1 と 2 は過去の試作が使ったので使わない。 */
#define RD_ATTEST_VERSION 3

/** メッセージのヘッダ長（"RDAT" 4 + 版 1 + 操作 1）。 */
#define RD_ATTEST_HEADER_LENGTH 6

/** メッセージ（ヘッダと TLV の列）の最大長（バイト）。 */
#define RD_ATTEST_MESSAGE_MAX 1280

/** nonce の長さ（バイト）。 */
#define RD_ATTEST_NONCE_LENGTH 32

/** SHA-256 の長さ（バイト）。PCR の値 1 つの長さでもある。 */
#define RD_SHA256_LENGTH 32

/** 1 回の Quote で選べる PCR の数の上限。 */
#define RD_ATTEST_PCR_MAX 8

/** 操作。 */
enum rd_attest_operation
{
    RD_ATTEST_CHALLENGE = 1,
    RD_ATTEST_EVIDENCE = 2
};

/** TLV の種類。 */
enum rd_attest_tlv
{
    RD_ATTEST_TLV_NONCE = 1,             /**< 乱数 32 バイト */
    RD_ATTEST_TLV_PCR_SELECT = 2,        /**< TPML_PCR_SELECTION */
    RD_ATTEST_TLV_CREDENTIAL = 3,        /**< TPM2B_ID_OBJECT */
    RD_ATTEST_TLV_CREDENTIAL_SECRET = 4, /**< TPM2B_ENCRYPTED_SECRET */
    RD_ATTEST_TLV_QUOTE = 5,             /**< TPMS_ATTEST */
    RD_ATTEST_TLV_SIGNATURE = 6,         /**< TPMT_SIGNATURE */
    RD_ATTEST_TLV_PCR_VALUES = 7         /**< 選んだ PCR の値を番号順に連結 */
};

/** 組み立て中のメッセージ。 */
struct rd_attest_message
{
    uint8_t data[RD_ATTEST_MESSAGE_MAX];
    size_t length;
};

/** 受け取った TLV の値。受信バッファの中を指す。 */
struct rd_attest_value
{
    const uint8_t *data;
    size_t length;
};

/**
 * @brief ヘッダを書き、メッセージの組み立てを始める。
 * @param[out] message   メッセージ。
 * @param[in]  operation 操作。
 */
void rd_attest_message_begin(struct rd_attest_message *message, enum rd_attest_operation operation);

/**
 * @brief TLV を 1 つ足す。
 * @param[in,out] message メッセージ。
 * @param[in]     type    種類。
 * @param[in]     value   値。NULL 不可。
 * @param[in]     length  値の長さ（バイト）。
 * @retval true  足した。
 * @retval false RD_ATTEST_MESSAGE_MAX を超える（メッセージは変えない）。
 */
bool rd_attest_message_add(struct rd_attest_message *message, enum rd_attest_tlv type,
                           const void *value, size_t length);

/**
 * @brief 受け取ったメッセージの形式を最後まで検査する（信頼しない入力）。
 * @param[in] data      メッセージ（EAP Type の後ろ）。
 * @param[in] length    長さ（バイト）。
 * @param[in] operation 期待する操作。
 * @retval true  識別子・版・操作が正しく、TLV の列が末尾で過不足なく終わり、同じ種類の
 *               重複がない。
 * @retval false それ以外。
 */
bool rd_attest_message_check(const uint8_t *data, size_t length,
                             enum rd_attest_operation operation);

/**
 * @brief 検査済みのメッセージから TLV を探す。
 * @param[in]  data   rd_attest_message_check に通ったメッセージ。
 * @param[in]  length 長さ（バイト）。
 * @param[in]  type   種類。
 * @param[out] value  値。見つからなければ変えない。
 * @retval true  長さ 1 以上の値がある。
 * @retval false ない、または値が空。
 */
bool rd_attest_message_get(const uint8_t *data, size_t length, enum rd_attest_tlv type,
                           struct rd_attest_value *value);

#endif /* RD_ATTEST_MESSAGE_H */
