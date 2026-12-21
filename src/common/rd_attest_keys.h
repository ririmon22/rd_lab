/**
 * @file    rd_attest_keys.h
 * @brief   Quote の TEAP トンネルへの結び付けと、内側方式の鍵（端末と Verifier で共通）。
 * @details 内側方式の鍵は TEAP の Crypto-Binding の入力になる。TEAP の MSK と、そこからの
 *          CAK/CKN の導出は OSS が行い、本ファイルは関わらない。計算には OpenSSL の
 *          SHA-256 と HKDF（RFC 5869）を使う。
 */
#ifndef RD_ATTEST_KEYS_H
#define RD_ATTEST_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#include "rd_attest_message.h"

/**
 * TLS exporter（RFC 5705）のラベル。TEAP のラベルとは別にする。コンテキストは渡さない（空の
 * コンテキストとも違う）。
 */
#define RD_ATTEST_EXPORTER_LABEL "EXPERIMENTAL rd_lab RDATTEST tunnel binding"

/** トンネル固有の値（exporter の出力）の長さ（バイト）。 */
#define RD_ATTEST_BINDING_LENGTH 32

/** Verifier が資格情報で端末の TPM に渡す秘密の長さ（バイト）。 */
#define RD_ATTEST_SECRET_LENGTH 32

/** 内側方式の MSK と EMSK の長さ（バイト。RFC 3748 7.10 の下限）。 */
#define RD_ATTEST_EAP_KEY_LENGTH 64

/** 内側方式が TEAP に渡す鍵。秘密。使い終わったら rd_secure_wipe で消す。 */
struct rd_attest_keys
{
    uint8_t msk[RD_ATTEST_EAP_KEY_LENGTH];
    uint8_t emsk[RD_ATTEST_EAP_KEY_LENGTH];
};

/**
 * @brief TPM2_Quote に渡す qualifyingData を計算する。
 * @details SHA-256（用途の文字列 ‖ 0 ‖ nonce ‖ トンネル固有の値）。
 * @param[in]  nonce           RD_ATTEST_NONCE_LENGTH バイト。
 * @param[in]  binding         RD_ATTEST_BINDING_LENGTH バイト。
 * @param[out] qualifying_data RD_SHA256_LENGTH バイト。失敗時は不定。
 * @retval true  成功。
 * @retval false OpenSSL の失敗。
 */
bool rd_attest_qualifying_data(const uint8_t *nonce, const uint8_t *binding,
                               uint8_t *qualifying_data);

/**
 * @brief 秘密から内側方式の MSK と EMSK を導出する。
 * @details HKDF-SHA256（salt = qualifyingData、入力 = 秘密）。
 * @param[in]  secret          RD_ATTEST_SECRET_LENGTH バイト。
 * @param[in]  qualifying_data RD_SHA256_LENGTH バイト。
 * @param[out] keys            鍵。失敗時は 0 にする。
 * @retval true  成功。
 * @retval false OpenSSL の失敗。
 */
bool rd_attest_derive_keys(const uint8_t *secret, const uint8_t *qualifying_data,
                           struct rd_attest_keys *keys);

#endif /* RD_ATTEST_KEYS_H */
