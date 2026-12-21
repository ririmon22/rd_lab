/**
 * @file    tpm_crypto.c
 * @brief   Verifier の TPM 2.0 の暗号処理。契約は tpm_crypto.h。
 * @details 鍵の導出は TPM 2.0 Library Part 1 の KDFe（SP 800-56A の単一ステップ KDF）と KDFa
 *          （SP 800-108 のカウンターモード）で、OpenSSL 3 の SSKDF と KBKDF をそのまま使う。
 */
#include "tpm_crypto.h"

#include <stdio.h>
#include <string.h>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/hmac.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/rand.h>
#include <tss2/tss2_mu.h>

/*============================================================================
 * Constants
 *===========================================================================*/

/** P-256 の座標の長さ（バイト）。 */
#define COORDINATE_LENGTH 32

/** 非圧縮の点（0x04 ‖ x ‖ y）の長さ（バイト）。 */
#define POINT_LENGTH (1 + 2 * COORDINATE_LENGTH)

/** 資格情報を暗号化する AES-128 の鍵の長さ（バイト）。EK の対称鍵の指定と一致させる。 */
#define STORAGE_KEY_LENGTH 16

/** 用途ごとに必要な公開領域の属性。 */
#define COMMON_ATTRIBUTES                                                                          \
    (TPMA_OBJECT_FIXEDTPM | TPMA_OBJECT_FIXEDPARENT | TPMA_OBJECT_SENSITIVEDATAORIGIN |            \
     TPMA_OBJECT_RESTRICTED)

/*============================================================================
 * Private functions: 公開鍵
 *===========================================================================*/

/** @brief ファイルを読む。@return 読んだ長さ。読めない、または容量以上なら 0。 */
static size_t read_file(const char *path, uint8_t *buffer, size_t buffer_size)
{
    FILE *file = fopen(path, "rb");

    if (file == NULL)
    {
        return 0;
    }
    const size_t length = fread(buffer, 1, buffer_size, file);

    fclose(file);
    return length < buffer_size ? length : 0;
}

/** @brief 公開領域が、用途に合う種類と属性かを確かめる。 */
static bool is_acceptable(const TPMT_PUBLIC *area, enum rd_tpm_key_role role)
{
    const TPMA_OBJECT usage = area->objectAttributes & (TPMA_OBJECT_SIGN_ENCRYPT |
                                                        TPMA_OBJECT_DECRYPT);

    if (area->type != TPM2_ALG_ECC || area->nameAlg != TPM2_ALG_SHA256 ||
        area->parameters.eccDetail.curveID != TPM2_ECC_NIST_P256 ||
        area->unique.ecc.x.size > COORDINATE_LENGTH ||
        area->unique.ecc.y.size > COORDINATE_LENGTH ||
        (area->objectAttributes & COMMON_ATTRIBUTES) != COMMON_ATTRIBUTES)
    {
        return false;
    }
    if (role == RD_TPM_ATTESTATION_KEY)
    {
        return usage == TPMA_OBJECT_SIGN_ENCRYPT &&
               area->parameters.eccDetail.scheme.scheme == TPM2_ALG_ECDSA &&
               area->parameters.eccDetail.scheme.details.ecdsa.hashAlg == TPM2_ALG_SHA256;
    }
    return usage == TPMA_OBJECT_DECRYPT &&
           area->parameters.eccDetail.symmetric.algorithm == TPM2_ALG_AES &&
           area->parameters.eccDetail.symmetric.keyBits.aes == 8 * STORAGE_KEY_LENGTH &&
           area->parameters.eccDetail.symmetric.mode.aes == TPM2_ALG_CFB;
}

/** @brief 座標を、先頭を 0 で埋めて 32 バイトにする。 */
static void pad_coordinate(const TPM2B_ECC_PARAMETER *coordinate, uint8_t *out)
{
    memset(out, 0, COORDINATE_LENGTH);
    memcpy(out + COORDINATE_LENGTH - coordinate->size, coordinate->buffer, coordinate->size);
}

/** @brief P-256 の点から OpenSSL の公開鍵を作る。点が曲線の上にあることも確かめる。 */
static EVP_PKEY *create_public_key(const TPMS_ECC_POINT *point)
{
    uint8_t encoded[POINT_LENGTH] = {POINT_CONVERSION_UNCOMPRESSED};
    char group[] = SN_X9_62_prime256v1;
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, encoded, sizeof(encoded)),
        OSSL_PARAM_construct_end(),
    };
    EVP_PKEY_CTX *context = EVP_PKEY_CTX_new_from_name(NULL, "EC", NULL);
    EVP_PKEY *key = NULL;

    pad_coordinate(&point->x, encoded + 1);
    pad_coordinate(&point->y, encoded + 1 + COORDINATE_LENGTH);
    if (context == NULL || EVP_PKEY_fromdata_init(context) != 1 ||
        EVP_PKEY_fromdata(context, &key, EVP_PKEY_PUBLIC_KEY, params) != 1)
    {
        key = NULL;
    }
    EVP_PKEY_CTX_free(context);
    if (key != NULL)
    {
        context = EVP_PKEY_CTX_new_from_pkey(NULL, key, NULL);
        if (context == NULL || EVP_PKEY_public_check(context) != 1)
        {
            EVP_PKEY_free(key);
            key = NULL;
        }
        EVP_PKEY_CTX_free(context);
    }
    return key;
}

/*============================================================================
 * Private functions: MakeCredential
 *===========================================================================*/

/** @brief OpenSSL の KDF を名前で実行する。 */
static bool run_kdf(const char *name, const OSSL_PARAM *params, uint8_t *out, size_t out_length)
{
    EVP_KDF *kdf = EVP_KDF_fetch(NULL, name, NULL);
    EVP_KDF_CTX *context = kdf != NULL ? EVP_KDF_CTX_new(kdf) : NULL;
    const bool is_derived = context != NULL && EVP_KDF_derive(context, out, out_length, params) == 1;

    EVP_KDF_CTX_free(context);
    EVP_KDF_free(kdf);
    return is_derived;
}

/**
 * @brief KDFe: ECDH の共有値から seed を導出する。
 * @param[in]  shared 共有値の x 座標（COORDINATE_LENGTH バイト）。
 * @param[in]  parties 一時鍵の x 座標と EK の x 座標（続けて並べる）。
 * @param[out] seed   TPM2_SHA256_DIGEST_SIZE バイト。
 */
static bool derive_seed(uint8_t *shared, const uint8_t *parties, uint8_t *seed)
{
    static const char label[] = "IDENTITY"; /* 終端の 0 も入力に含める */
    uint8_t info[sizeof(label) + 2 * COORDINATE_LENGTH];
    char digest[] = "SHA256";
    const OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_KEY, shared, COORDINATE_LENGTH),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_INFO, info, sizeof(info)),
        OSSL_PARAM_construct_end(),
    };

    memcpy(info, label, sizeof(label));
    memcpy(info + sizeof(label), parties, 2 * COORDINATE_LENGTH);
    return run_kdf("SSKDF", params, seed, TPM2_SHA256_DIGEST_SIZE);
}

/** @brief KDFa: seed から用途別の鍵を導出する。context_data は NULL 可（長さ 0）。 */
static bool derive_from_seed(uint8_t *seed, const char *label, const uint8_t *context_data,
                             size_t context_length, uint8_t *out, size_t out_length)
{
    char digest[] = "SHA256";
    char mac[] = "HMAC";
    char mode[] = "COUNTER";
    OSSL_PARAM params[7];
    size_t count = 0;

    params[count++] = OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0);
    params[count++] = OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_MAC, mac, 0);
    params[count++] = OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_MODE, mode, 0);
    params[count++] =
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_KEY, seed, TPM2_SHA256_DIGEST_SIZE);
    /* KBKDF では salt が Label、info が Context（OpenSSL の EVP_KDF-KB の対応）。 */
    params[count++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT,
                                                        (void *)(uintptr_t)label, strlen(label));
    if (context_length > 0)
    {
        params[count++] = OSSL_PARAM_construct_octet_string(
            OSSL_KDF_PARAM_INFO, (void *)(uintptr_t)context_data, context_length);
    }
    params[count] = OSSL_PARAM_construct_end();
    return run_kdf("KBKDF", params, out, out_length);
}

/** @brief 公開鍵の x・y 座標を、非圧縮の点として取り出す。 */
static bool export_point(const EVP_PKEY *key, uint8_t point[POINT_LENGTH])
{
    size_t length = 0;

    return EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, point, POINT_LENGTH,
                                           &length) == 1 &&
           length == POINT_LENGTH && point[0] == POINT_CONVERSION_UNCOMPRESSED;
}

/** @brief 一時鍵の秘密と EK の公開鍵から、ECDH の共有値を計算する。 */
static bool compute_shared(EVP_PKEY *ephemeral, EVP_PKEY *ek, uint8_t shared[COORDINATE_LENGTH])
{
    size_t length = COORDINATE_LENGTH;
    EVP_PKEY_CTX *context = EVP_PKEY_CTX_new_from_pkey(NULL, ephemeral, NULL);
    const bool is_computed = context != NULL && EVP_PKEY_derive_init(context) == 1 &&
                             EVP_PKEY_derive_set_peer(context, ek) == 1 &&
                             EVP_PKEY_derive(context, shared, &length) == 1 &&
                             length == COORDINATE_LENGTH;

    EVP_PKEY_CTX_free(context);
    return is_computed;
}

/** @brief 一時鍵を作り、EK との共有値から seed を導出して、一時鍵の公開点を返す。 */
static bool create_seed(EVP_PKEY *ek, uint8_t *seed, TPM2B_ENCRYPTED_SECRET *encrypted_secret)
{
    EVP_PKEY *ephemeral = EVP_EC_gen("P-256");
    uint8_t ephemeral_point[POINT_LENGTH];
    uint8_t ek_point[POINT_LENGTH];
    uint8_t parties[2 * COORDINATE_LENGTH];
    uint8_t shared[COORDINATE_LENGTH];
    TPMS_ECC_POINT point = {.x.size = COORDINATE_LENGTH, .y.size = COORDINATE_LENGTH};
    size_t offset = 0;
    bool is_created = false;

    if (ephemeral != NULL && export_point(ephemeral, ephemeral_point) &&
        export_point(ek, ek_point) && compute_shared(ephemeral, ek, shared))
    {
        memcpy(parties, ephemeral_point + 1, COORDINATE_LENGTH);
        memcpy(parties + COORDINATE_LENGTH, ek_point + 1, COORDINATE_LENGTH);
        memcpy(point.x.buffer, ephemeral_point + 1, COORDINATE_LENGTH);
        memcpy(point.y.buffer, ephemeral_point + 1 + COORDINATE_LENGTH, COORDINATE_LENGTH);
        is_created = derive_seed(shared, parties, seed) &&
                     Tss2_MU_TPMS_ECC_POINT_Marshal(&point, encrypted_secret->secret,
                                                    sizeof(encrypted_secret->secret),
                                                    &offset) == TSS2_RC_SUCCESS;
        encrypted_secret->size = (UINT16)offset;
    }
    OPENSSL_cleanse(shared, sizeof(shared));
    EVP_PKEY_free(ephemeral);
    return is_created;
}

/** @brief AES-128-CFB（IV は 0）で暗号化する。 */
static bool encrypt_cfb(const uint8_t *key, const uint8_t *plain, int length, uint8_t *out)
{
    static const uint8_t zero_iv[16];
    EVP_CIPHER_CTX *context = EVP_CIPHER_CTX_new();
    int out_length = 0;
    const bool is_encrypted =
        context != NULL &&
        EVP_EncryptInit_ex(context, EVP_aes_128_cfb128(), NULL, key, zero_iv) == 1 &&
        EVP_EncryptUpdate(context, out, &out_length, plain, length) == 1 && out_length == length;

    EVP_CIPHER_CTX_free(context);
    return is_encrypted;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

const char *rd_tpm_key_load(const char *path, enum rd_tpm_key_role role, struct rd_tpm_key *key)
{
    uint8_t file[sizeof(TPM2B_PUBLIC) + 1];
    uint8_t area[sizeof(TPM2B_PUBLIC)];
    TPM2B_PUBLIC public = {0};
    size_t offset = 0;
    size_t area_length = 0;
    const size_t file_length = read_file(path, file, sizeof(file));

    memset(key, 0, sizeof(*key));
    if (file_length == 0)
    {
        return "公開鍵のファイルを読めない";
    }
    if (Tss2_MU_TPM2B_PUBLIC_Unmarshal(file, file_length, &offset, &public) != TSS2_RC_SUCCESS ||
        offset != file_length)
    {
        return "公開鍵のファイルが TPM2B_PUBLIC の形式でない";
    }
    if (!is_acceptable(&public.publicArea, role))
    {
        return role == RD_TPM_ATTESTATION_KEY
                   ? "AK の種類か属性が不正（TPM 内で作った制限付きの P-256 署名鍵が必要）"
                   : "EK の種類か属性が不正（TPM 内で作った制限付きの P-256 復号鍵が必要）";
    }
    key->name[0] = TPM2_ALG_SHA256 >> 8;
    key->name[1] = TPM2_ALG_SHA256 & 0xff;
    if (Tss2_MU_TPMT_PUBLIC_Marshal(&public.publicArea, area, sizeof(area), &area_length) !=
            TSS2_RC_SUCCESS ||
        EVP_Digest(area, area_length, key->name + 2, NULL, EVP_sha256(), NULL) != 1)
    {
        return "公開鍵の Name を計算できない";
    }
    key->public_key = create_public_key(&public.publicArea.unique.ecc);
    return key->public_key != NULL ? NULL : "公開鍵の点が P-256 の曲線の上にない";
}

void rd_tpm_key_free(struct rd_tpm_key *key)
{
    EVP_PKEY_free(key->public_key);
    key->public_key = NULL;
}

bool rd_tpm_verify_signature(const struct rd_tpm_key *ak, const uint8_t *message,
                             size_t message_length, const uint8_t *signature,
                             size_t signature_length)
{
    TPMT_SIGNATURE parsed = {0};
    size_t offset = 0;

    /* 署名方式は登録時に決めた 1 つだけを認め、端末の申告（sigAlg）に従って選ばない。 */
    if (Tss2_MU_TPMT_SIGNATURE_Unmarshal(signature, signature_length, &offset, &parsed) !=
            TSS2_RC_SUCCESS ||
        offset != signature_length || parsed.sigAlg != TPM2_ALG_ECDSA ||
        parsed.signature.ecdsa.hash != TPM2_ALG_SHA256)
    {
        return false;
    }
    const TPMS_SIGNATURE_ECC *ecdsa = &parsed.signature.ecdsa;
    ECDSA_SIG *pair = ECDSA_SIG_new();
    BIGNUM *r = BN_bin2bn(ecdsa->signatureR.buffer, ecdsa->signatureR.size, NULL);
    BIGNUM *s = BN_bin2bn(ecdsa->signatureS.buffer, ecdsa->signatureS.size, NULL);
    unsigned char *der = NULL;
    int der_length = 0;

    if (pair != NULL && r != NULL && s != NULL && ECDSA_SIG_set0(pair, r, s) == 1)
    {
        r = s = NULL; /* 所有権は pair に移った */
        der_length = i2d_ECDSA_SIG(pair, &der);
    }
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    const bool is_valid =
        der_length > 0 && context != NULL &&
        EVP_DigestVerifyInit(context, NULL, EVP_sha256(), NULL, ak->public_key) == 1 &&
        EVP_DigestVerify(context, der, (size_t)der_length, message, message_length) == 1;

    EVP_MD_CTX_free(context);
    OPENSSL_free(der);
    BN_free(r);
    BN_free(s);
    ECDSA_SIG_free(pair);
    return is_valid;
}

bool rd_tpm_make_credential(const struct rd_tpm_key *ek, const struct rd_tpm_key *ak,
                            const uint8_t *secret, size_t secret_length,
                            TPM2B_ID_OBJECT *credential, TPM2B_ENCRYPTED_SECRET *encrypted_secret)
{
    uint8_t seed[TPM2_SHA256_DIGEST_SIZE];
    uint8_t storage_key[STORAGE_KEY_LENGTH];
    uint8_t integrity_key[TPM2_SHA256_DIGEST_SIZE];
    uint8_t identity[2 + TPM2_SHA256_DIGEST_SIZE];
    uint8_t protected_data[sizeof(identity) + sizeof(ak->name)];
    const size_t identity_length = 2 + secret_length;
    uint8_t *integrity = credential->credential + 2;
    uint8_t *encrypted = integrity + TPM2_SHA256_DIGEST_SIZE;
    unsigned int hmac_length = 0;
    bool is_made = false;

    if (secret_length > TPM2_SHA256_DIGEST_SIZE)
    {
        return false;
    }
    /* 平文は TPM2B_DIGEST（長さ 2 バイト + 秘密）。 */
    identity[0] = 0;
    identity[1] = (uint8_t)secret_length;
    memcpy(identity + 2, secret, secret_length);
    if (create_seed(ek->public_key, seed, encrypted_secret) &&
        derive_from_seed(seed, "STORAGE", ak->name, sizeof(ak->name), storage_key,
                         sizeof(storage_key)) &&
        derive_from_seed(seed, "INTEGRITY", NULL, 0, integrity_key, sizeof(integrity_key)) &&
        encrypt_cfb(storage_key, identity, (int)identity_length, encrypted))
    {
        /* 検査値は、暗号文と AK の Name に付ける。 */
        memcpy(protected_data, encrypted, identity_length);
        memcpy(protected_data + identity_length, ak->name, sizeof(ak->name));
        is_made = HMAC(EVP_sha256(), integrity_key, sizeof(integrity_key), protected_data,
                       identity_length + sizeof(ak->name), integrity, &hmac_length) != NULL;
        credential->credential[0] = 0;
        credential->credential[1] = TPM2_SHA256_DIGEST_SIZE;
        credential->size = (UINT16)(2 + TPM2_SHA256_DIGEST_SIZE + identity_length);
    }
    OPENSSL_cleanse(identity, sizeof(identity));
    OPENSSL_cleanse(seed, sizeof(seed));
    OPENSSL_cleanse(storage_key, sizeof(storage_key));
    OPENSSL_cleanse(integrity_key, sizeof(integrity_key));
    return is_made;
}
