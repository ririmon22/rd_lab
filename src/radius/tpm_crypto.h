/**
 * @file    tpm_crypto.h
 * @brief   Verifier の TPM 2.0 の暗号処理: 公開鍵の読み込み、署名の検証、MakeCredential。
 * @details サーバーに TPM は要らない。暗号は OpenSSL、TPM の構造の変換は tpm2-tss の libtss2-mu が
 *          行う。AK と EK は ECC P-256、ハッシュは SHA-256 だけに対応する。
 */
#ifndef TPM_CRYPTO_H
#define TPM_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <openssl/evp.h>
#include <tss2/tss2_tpm2_types.h>

/** 登録された TPM の公開鍵。 */
struct rd_tpm_key
{
    EVP_PKEY *public_key;
    uint8_t name[2 + TPM2_SHA256_DIGEST_SIZE]; /**< TPM の Name（nameAlg と公開領域のハッシュ） */
};

/** 鍵の用途。読み込むときに、公開領域の属性を用途に合わせて検査する。 */
enum rd_tpm_key_role
{
    RD_TPM_ATTESTATION_KEY, /**< AK: TPM の中で作られ、外に出せない、制限付きの署名鍵 */
    RD_TPM_ENDORSEMENT_KEY  /**< EK: TPM の中で作られ、外に出せない、制限付きの復号鍵 */
};

/**
 * @brief TPM2B_PUBLIC のファイル（tpm2-tools の `-f tss`）から公開鍵を読む。
 * @details AK が制限付きでなければ、TPM の外で作った偽の Quote に署名できてしまうので、
 *          属性が足りない鍵は拒否する。
 * @param[in]  path ファイル。
 * @param[in]  role 用途。
 * @param[out] key  鍵。成功したら rd_tpm_key_free で解放する。
 * @return NULL なら成功。失敗なら理由（静的な文字列）。
 */
const char *rd_tpm_key_load(const char *path, enum rd_tpm_key_role role, struct rd_tpm_key *key);

/** @brief 公開鍵を解放する。 */
void rd_tpm_key_free(struct rd_tpm_key *key);

/**
 * @brief TPMT_SIGNATURE（ECDSA、SHA-256）を検証する。
 * @param[in] ak               登録した AK。
 * @param[in] message          署名の対象。
 * @param[in] message_length   対象の長さ（バイト）。
 * @param[in] signature        TPMT_SIGNATURE（信頼しない入力）。
 * @param[in] signature_length 署名の長さ（バイト）。
 * @retval true 署名が正しい。
 */
bool rd_tpm_verify_signature(const struct rd_tpm_key *ak, const uint8_t *message,
                             size_t message_length, const uint8_t *signature,
                             size_t signature_length);

/**
 * @brief TPM2_MakeCredential（TPM 2.0 Library Part 1 の Credential Protection）をソフトウェアで行う。
 * @details 秘密は、EK と、Name が ak->name の鍵の両方を持つ TPM だけが、
 *          TPM2_ActivateCredential で取り出せる。
 * @param[in]  ek               端末の EK。
 * @param[in]  ak               端末の AK。
 * @param[in]  secret           渡す秘密。
 * @param[in]  secret_length    秘密の長さ（TPM2_SHA256_DIGEST_SIZE 以下）。
 * @param[out] credential       暗号化した秘密。
 * @param[out] encrypted_secret 一時鍵の公開点。
 * @retval true  成功。
 * @retval false OpenSSL などの失敗（出力は不定）。
 */
bool rd_tpm_make_credential(const struct rd_tpm_key *ek, const struct rd_tpm_key *ak,
                            const uint8_t *secret, size_t secret_length,
                            TPM2B_ID_OBJECT *credential, TPM2B_ENCRYPTED_SECRET *encrypted_secret);

#endif /* TPM_CRYPTO_H */
