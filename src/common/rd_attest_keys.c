/**
 * @file    rd_attest_keys.c
 * @brief   トンネルへの結び付けと内側方式の鍵の計算。契約は rd_attest_keys.h。
 */
#include "rd_attest_keys.h"

#include <string.h>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>

/** qualifyingData の用途の文字列（終端の 0 も入力に含める）。 */
static const char qualifying_label[] = "rd_lab RDATTEST v3 qualifying data";

/** HKDF の info（終端は含めない）。 */
static char key_label[] = "rd_lab RDATTEST v3 MSK EMSK";

/** @brief 固定長の項目を連結して SHA-256 を計算する。 */
bool rd_attest_qualifying_data(const uint8_t *nonce, const uint8_t *binding,
                               uint8_t *qualifying_data)
{
    uint8_t input[sizeof(qualifying_label) + RD_ATTEST_NONCE_LENGTH + RD_ATTEST_BINDING_LENGTH];

    memcpy(input, qualifying_label, sizeof(qualifying_label));
    memcpy(input + sizeof(qualifying_label), nonce, RD_ATTEST_NONCE_LENGTH);
    memcpy(input + sizeof(qualifying_label) + RD_ATTEST_NONCE_LENGTH, binding,
           RD_ATTEST_BINDING_LENGTH);
    return EVP_Digest(input, sizeof(input), qualifying_data, NULL, EVP_sha256(), NULL) == 1;
}

/** @brief HKDF で 128 バイトを作り、前半を MSK、後半を EMSK にする。 */
bool rd_attest_derive_keys(const uint8_t *secret, const uint8_t *qualifying_data,
                           struct rd_attest_keys *keys)
{
    uint8_t output[2 * RD_ATTEST_EAP_KEY_LENGTH];
    char digest[] = "SHA256";
    /* OSSL_PARAM は入力でも const でないポインタを取る。HKDF は書き換えない。 */
    const OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_KEY, (void *)(uintptr_t)secret,
                                          RD_ATTEST_SECRET_LENGTH),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, (void *)(uintptr_t)qualifying_data,
                                          RD_SHA256_LENGTH),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_INFO, key_label, sizeof(key_label) - 1),
        OSSL_PARAM_construct_end(),
    };
    EVP_KDF *kdf = EVP_KDF_fetch(NULL, "HKDF", NULL);
    EVP_KDF_CTX *context = kdf != NULL ? EVP_KDF_CTX_new(kdf) : NULL;
    const bool is_derived =
        context != NULL && EVP_KDF_derive(context, output, sizeof(output), params) == 1;

    if (is_derived)
    {
        memcpy(keys->msk, output, sizeof(keys->msk));
        memcpy(keys->emsk, output + sizeof(keys->msk), sizeof(keys->emsk));
    }
    else
    {
        OPENSSL_cleanse(keys, sizeof(*keys));
    }
    OPENSSL_cleanse(output, sizeof(output));
    EVP_KDF_CTX_free(context);
    EVP_KDF_free(kdf);
    return is_derived;
}
