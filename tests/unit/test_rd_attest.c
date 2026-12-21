/**
 * @file    test_rd_attest.c
 * @brief   アテステーションの単体試験: メッセージ形式、鍵の計算、登録、Verifier の判定。
 * @details TPM の代わりに OpenSSL の鍵で TPMS_ATTEST に署名し、判定の条件を 1 つずつ崩す。
 *          実際の TPM（swtpm）、TEAP との結合は tests/netns-lab.sh の TA で確かめる。鍵の計算の
 *          期待値は、Python の hashlib と hmac による別の実装で求めた。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <tss2/tss2_mu.h>

#include "attest_registry.h"
#include "attest_verifier.h"
#include "rd_attest_keys.h"
#include "rd_attest_message.h"

static int checks_run;
static int checks_failed;

/** 条件を確かめ、不成立なら行番号と式を出す。 */
#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run++;                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed++;                                                                       \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                         \
        }                                                                                          \
    } while (0)

/** 判定の理由が、期待した語を含むことを確かめる。 */
#define CHECK_REASON(reason, word)                                                                 \
    do                                                                                             \
    {                                                                                              \
        const char *actual = (reason);                                                             \
        checks_run++;                                                                              \
        if (actual == NULL || strstr(actual, (word)) == NULL)                                      \
        {                                                                                          \
            checks_failed++;                                                                       \
            printf("%s:%d: expected reason with \"%s\", got \"%s\"\n", __FILE__, __LINE__, (word), \
                   actual != NULL ? actual : "(accepted)");                                        \
        }                                                                                          \
    } while (0)

#define PCR_COUNT 2
#define DEADLINE_MS 1000

static const uint8_t certificate[RD_SHA256_LENGTH] = {0xc1};
static const uint8_t tunnel_binding[RD_ATTEST_BINDING_LENGTH] = {0xb1};

/*============================================================================
 * メッセージと鍵の計算
 *===========================================================================*/

/** @brief 形式の検査: 途中で切れた列、重複、別の操作・版を拒否する。 */
static void test_message(void)
{
    struct rd_attest_message message;
    struct rd_attest_value value;
    uint8_t large[RD_ATTEST_MESSAGE_MAX] = {0};

    rd_attest_message_begin(&message, RD_ATTEST_EVIDENCE);
    CHECK(rd_attest_message_check(message.data, message.length, RD_ATTEST_EVIDENCE));
    CHECK(rd_attest_message_add(&message, RD_ATTEST_TLV_QUOTE, "quote", 5));
    CHECK(rd_attest_message_add(&message, RD_ATTEST_TLV_SIGNATURE, "sig", 3));
    CHECK(rd_attest_message_check(message.data, message.length, RD_ATTEST_EVIDENCE));
    CHECK(rd_attest_message_get(message.data, message.length, RD_ATTEST_TLV_SIGNATURE, &value) &&
          value.length == 3 && memcmp(value.data, "sig", 3) == 0);
    CHECK(!rd_attest_message_get(message.data, message.length, RD_ATTEST_TLV_NONCE, &value));
    CHECK(!rd_attest_message_check(message.data, message.length, RD_ATTEST_CHALLENGE));
    for (size_t length = 0; length < message.length; length++)
    {
        /* TLV の境目（ヘッダの後、QUOTE の後）で切れた列は、形式としては正しい。 */
        const bool is_boundary = length == RD_ATTEST_HEADER_LENGTH ||
                                 length == RD_ATTEST_HEADER_LENGTH + 3 + 5;
        /* 範囲外の読み出しを ASan が見つけられるように、ちょうどの大きさに写す。 */
        uint8_t *exact = malloc(length > 0 ? length : 1);

        memcpy(exact, message.data, length);
        CHECK(rd_attest_message_check(exact, length, RD_ATTEST_EVIDENCE) == is_boundary);
        free(exact);
    }
    message.data[4]++; /* 版 */
    CHECK(!rd_attest_message_check(message.data, message.length, RD_ATTEST_EVIDENCE));
    message.data[4]--;

    const size_t length = message.length;

    CHECK(!rd_attest_message_add(&message, RD_ATTEST_TLV_PCR_VALUES, large, sizeof(large)));
    CHECK(message.length == length);
    CHECK(rd_attest_message_add(&message, RD_ATTEST_TLV_QUOTE, "again", 5));
    CHECK(!rd_attest_message_check(message.data, message.length, RD_ATTEST_EVIDENCE));
}

/** @brief 鍵の計算が、別の実装の値と一致する。 */
static void test_keys(void)
{
    uint8_t nonce[RD_ATTEST_NONCE_LENGTH];
    uint8_t binding[RD_ATTEST_BINDING_LENGTH];
    uint8_t secret[RD_ATTEST_SECRET_LENGTH];
    uint8_t qualifying_data[RD_SHA256_LENGTH];
    struct rd_attest_keys keys;
    static const uint8_t expected_qualifying[8] = {0xa4, 0x4b, 0x5d, 0x4b, 0x57, 0x37, 0xcc, 0x51};
    static const uint8_t expected_msk[8] = {0x8e, 0x6a, 0xfd, 0x2f, 0x2e, 0x2f, 0x4b, 0x05};
    static const uint8_t expected_emsk_end[8] = {0x18, 0xb6, 0xfb, 0x2c, 0x95, 0x19, 0x0a, 0x7a};

    memset(nonce, 1, sizeof(nonce));
    memset(binding, 2, sizeof(binding));
    memset(secret, 3, sizeof(secret));
    CHECK(rd_attest_qualifying_data(nonce, binding, qualifying_data));
    CHECK(memcmp(qualifying_data, expected_qualifying, 8) == 0);
    CHECK(rd_attest_derive_keys(secret, qualifying_data, &keys));
    CHECK(memcmp(keys.msk, expected_msk, 8) == 0);
    CHECK(memcmp(keys.emsk + RD_ATTEST_EAP_KEY_LENGTH - 8, expected_emsk_end, 8) == 0);
}

/*============================================================================
 * 試験用の TPM の鍵と登録
 *===========================================================================*/

/** @brief OpenSSL の P-256 の鍵を、TPM の公開領域としてファイルに書く。 */
static void write_public(const char *path, EVP_PKEY *key, TPMA_OBJECT attributes, bool is_ek)
{
    TPM2B_PUBLIC public = {0};
    TPMT_PUBLIC *area = &public.publicArea;
    uint8_t point[65];
    uint8_t bytes[sizeof(TPM2B_PUBLIC)];
    size_t length = 0;
    FILE *file = fopen(path, "wb");

    EVP_PKEY_get_octet_string_param(key, "pub", point, sizeof(point), &length);
    area->type = TPM2_ALG_ECC;
    area->nameAlg = TPM2_ALG_SHA256;
    area->objectAttributes = attributes;
    area->parameters.eccDetail.symmetric.algorithm = is_ek ? TPM2_ALG_AES : TPM2_ALG_NULL;
    area->parameters.eccDetail.symmetric.keyBits.aes = 128;
    area->parameters.eccDetail.symmetric.mode.aes = TPM2_ALG_CFB;
    area->parameters.eccDetail.scheme.scheme = is_ek ? TPM2_ALG_NULL : TPM2_ALG_ECDSA;
    area->parameters.eccDetail.scheme.details.ecdsa.hashAlg = TPM2_ALG_SHA256;
    area->parameters.eccDetail.curveID = TPM2_ECC_NIST_P256;
    area->parameters.eccDetail.kdf.scheme = TPM2_ALG_NULL;
    area->unique.ecc.x.size = area->unique.ecc.y.size = 32;
    memcpy(area->unique.ecc.x.buffer, point + 1, 32);
    memcpy(area->unique.ecc.y.buffer, point + 33, 32);
    length = 0;
    CHECK(Tss2_MU_TPM2B_PUBLIC_Marshal(&public, bytes, sizeof(bytes), &length) == TSS2_RC_SUCCESS);
    CHECK(file != NULL && fwrite(bytes, 1, length, file) == length);
    fclose(file);
}

#define KEY_ATTRIBUTES                                                                             \
    (TPMA_OBJECT_FIXEDTPM | TPMA_OBJECT_FIXEDPARENT | TPMA_OBJECT_SENSITIVEDATAORIGIN |            \
     TPMA_OBJECT_RESTRICTED)
#define AK_ATTRIBUTES (KEY_ATTRIBUTES | TPMA_OBJECT_USERWITHAUTH | TPMA_OBJECT_SIGN_ENCRYPT)
#define EK_ATTRIBUTES (KEY_ATTRIBUTES | TPMA_OBJECT_ADMINWITHPOLICY | TPMA_OBJECT_DECRYPT)

/** @brief 登録ファイルを書いて読む。@return rd_attest_registry_load の戻り値。 */
static int load_text(const char *text, struct rd_attest_registry *registry, char *error)
{
    FILE *file = fopen("registry.conf", "w");

    fputs(text, file);
    fclose(file);
    return rd_attest_registry_load("registry.conf", registry, error, 256);
}

/** 端末 A の行を作る。証明書は test の certificate、PCR 0 は 11…、PCR 7 は 22…。 */
static char *format_line(char *line, size_t size, const char *name, const char *ak,
                         const char *pcrs)
{
    char hex[2 * RD_SHA256_LENGTH + 1];

    for (size_t i = 0; i < RD_SHA256_LENGTH; i++)
    {
        snprintf(hex + 2 * i, 3, "%02x", certificate[i]);
    }
    snprintf(line, size, "%s %s %s ek.pub %s\n", name, hex, ak, pcrs);
    return line;
}

#define PCR_11 "1111111111111111111111111111111111111111111111111111111111111111"
#define PCR_22 "2222222222222222222222222222222222222222222222222222222222222222"
#define GOOD_PCRS "0=" PCR_11 ",7=" PCR_22

/** @brief 登録の誤りを、起動時に見つける。 */
static void test_registry(EVP_PKEY *ak, EVP_PKEY *ek)
{
    struct rd_attest_registry registry;
    char error[256];
    char line[1024];
    char two_lines[2048];
    static const char *const bad_pcrs[] = {"7=" PCR_22 ",0=" PCR_11, "0=" PCR_11 ",0=" PCR_11,
                                           "24=" PCR_11, "0=1111", "0", "=" PCR_11, "x=" PCR_11};
    /* 1 つでも欠けると、TPM の外で作った値に署名できるか、秘密鍵を外に出せる。 */
    static const TPMA_OBJECT required[] = {
        TPMA_OBJECT_FIXEDTPM, TPMA_OBJECT_FIXEDPARENT, TPMA_OBJECT_SENSITIVEDATAORIGIN,
        TPMA_OBJECT_RESTRICTED, TPMA_OBJECT_SIGN_ENCRYPT};

    CHECK(load_text("# comment\n\n", &registry, error) < 0);
    CHECK(rd_attest_registry_load("missing.conf", &registry, error, sizeof(error)) < 0);
    CHECK(load_text("A onlyname\n", &registry, error) < 0);
    rd_attest_registry_free(&registry);
    for (size_t i = 0; i < sizeof(bad_pcrs) / sizeof(bad_pcrs[0]); i++)
    {
        CHECK(load_text(format_line(line, sizeof(line), "A", "ak.pub", bad_pcrs[i]), &registry,
                        error) < 0);
        rd_attest_registry_free(&registry);
    }
    /* 名前の重複と、別の端末との AK の共有 */
    format_line(line, sizeof(line), "A", "ak.pub", GOOD_PCRS);
    snprintf(two_lines, sizeof(two_lines), "%s%s", line, line);
    CHECK(load_text(two_lines, &registry, error) < 0);
    rd_attest_registry_free(&registry);
    snprintf(two_lines, sizeof(two_lines), "%sB%s", line, line + 1);
    CHECK(load_text(two_lines, &registry, error) < 0);
    CHECK(strstr(error, "同じ AK") != NULL);
    rd_attest_registry_free(&registry);
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); i++)
    {
        write_public("weak.pub", ak, AK_ATTRIBUTES & ~required[i], false);
        CHECK(load_text(format_line(line, sizeof(line), "A", "weak.pub", GOOD_PCRS), &registry,
                        error) < 0);
        rd_attest_registry_free(&registry);
    }
    /* EK を AK として登録する誤り */
    write_public("weak.pub", ek, EK_ATTRIBUTES, true);
    CHECK(load_text(format_line(line, sizeof(line), "A", "weak.pub", GOOD_PCRS), &registry, error) <
          0);
    rd_attest_registry_free(&registry);
}

/*============================================================================
 * Verifier の判定
 *===========================================================================*/

/** 1 回の試験で、どの条件を崩すか。 */
struct evidence_options
{
    const EVP_PKEY *signer;     /**< 署名鍵 */
    const uint8_t *nonce;       /**< NULL なら今回の nonce */
    const uint8_t *binding;     /**< NULL なら今回のトンネル */
    uint32_t magic;             /**< 0 なら TPM2_GENERATED_VALUE */
    uint8_t pcr_bitmap;         /**< 0 なら PCR 0 と 7 */
    uint8_t first_pcr_quoted;   /**< 署名する PCR 0 の値。0 なら 0x11 */
    uint8_t first_pcr_reported; /**< 申告する PCR 0 の値。0 なら 0x11 */
    enum rd_attest_tlv omitted; /**< 入れない TLV。0 ならすべて入れる */
};

/** @brief PCR の値の列（PCR 0 と 7）を作る。 */
static void fill_pcrs(uint8_t first, uint8_t values[PCR_COUNT * RD_SHA256_LENGTH])
{
    memset(values, first != 0 ? first : 0x11, RD_SHA256_LENGTH);
    memset(values + RD_SHA256_LENGTH, 0x22, RD_SHA256_LENGTH);
}

/** @brief ECDSA の署名を TPMT_SIGNATURE にする。@return 長さ。 */
static size_t sign(const EVP_PKEY *signer, const uint8_t *data, size_t length, uint8_t *out,
                   size_t out_size)
{
    uint8_t der[128];
    const uint8_t *der_end = der;
    size_t der_length = sizeof(der);
    size_t offset = 0;
    TPMT_SIGNATURE signature = {.sigAlg = TPM2_ALG_ECDSA};
    TPMS_SIGNATURE_ECC *ecdsa = &signature.signature.ecdsa;
    EVP_MD_CTX *context = EVP_MD_CTX_new();

    EVP_DigestSignInit(context, NULL, EVP_sha256(), NULL, (EVP_PKEY *)(uintptr_t)signer);
    EVP_DigestSign(context, der, &der_length, data, length);
    EVP_MD_CTX_free(context);

    ECDSA_SIG *pair = d2i_ECDSA_SIG(NULL, &der_end, (long)der_length);

    ecdsa->hash = TPM2_ALG_SHA256;
    ecdsa->signatureR.size = ecdsa->signatureS.size = 32;
    BN_bn2binpad(ECDSA_SIG_get0_r(pair), ecdsa->signatureR.buffer, 32);
    BN_bn2binpad(ECDSA_SIG_get0_s(pair), ecdsa->signatureS.buffer, 32);
    ECDSA_SIG_free(pair);
    CHECK(Tss2_MU_TPMT_SIGNATURE_Marshal(&signature, out, out_size, &offset) == TSS2_RC_SUCCESS);
    return offset;
}

/** @brief EVIDENCE を作る。 */
static void create_evidence(const struct rd_attest_session *session,
                            const struct evidence_options *options,
                            struct rd_attest_message *evidence)
{
    TPMS_ATTEST attest = {.magic = options->magic != 0 ? options->magic : TPM2_GENERATED_VALUE,
                          .type = TPM2_ST_ATTEST_QUOTE,
                          .extraData.size = RD_SHA256_LENGTH};
    TPMS_QUOTE_INFO *quote = &attest.attested.quote;
    uint8_t values[PCR_COUNT * RD_SHA256_LENGTH];
    uint8_t quote_bytes[512];
    uint8_t signature[256];
    size_t quote_length = 0;

    rd_attest_qualifying_data(options->nonce != NULL ? options->nonce : session->nonce,
                              options->binding != NULL ? options->binding : tunnel_binding,
                              attest.extraData.buffer);
    quote->pcrSelect.count = 1;
    quote->pcrSelect.pcrSelections[0].hash = TPM2_ALG_SHA256;
    quote->pcrSelect.pcrSelections[0].sizeofSelect = 3;
    quote->pcrSelect.pcrSelections[0].pcrSelect[0] =
        options->pcr_bitmap != 0 ? options->pcr_bitmap : 0x81;
    fill_pcrs(options->first_pcr_quoted, values);
    quote->pcrDigest.size = RD_SHA256_LENGTH;
    EVP_Digest(values, sizeof(values), quote->pcrDigest.buffer, NULL, EVP_sha256(), NULL);
    CHECK(Tss2_MU_TPMS_ATTEST_Marshal(&attest, quote_bytes, sizeof(quote_bytes), &quote_length) ==
          TSS2_RC_SUCCESS);

    const size_t signature_length =
        sign(options->signer, quote_bytes, quote_length, signature, sizeof(signature));

    fill_pcrs(options->first_pcr_reported, values);
    rd_attest_message_begin(evidence, RD_ATTEST_EVIDENCE);
    if (options->omitted != RD_ATTEST_TLV_QUOTE)
    {
        rd_attest_message_add(evidence, RD_ATTEST_TLV_QUOTE, quote_bytes, quote_length);
    }
    if (options->omitted != RD_ATTEST_TLV_SIGNATURE)
    {
        rd_attest_message_add(evidence, RD_ATTEST_TLV_SIGNATURE, signature, signature_length);
    }
    if (options->omitted != RD_ATTEST_TLV_PCR_VALUES)
    {
        rd_attest_message_add(evidence, RD_ATTEST_TLV_PCR_VALUES, values, sizeof(values));
    }
}

/** @brief 新しいセッションで CHALLENGE を作り、条件を変えた EVIDENCE を判定する。 */
static const char *judge(const struct rd_attest_registry *registry,
                         const struct evidence_options *options, int64_t now_ms)
{
    struct rd_attest_session session = {0};
    struct rd_attest_message challenge;
    struct rd_attest_message evidence;
    struct rd_attest_keys keys;
    static const uint8_t zero[RD_ATTEST_SECRET_LENGTH];

    CHECK(rd_attest_create_challenge(&session, registry, "A", certificate, DEADLINE_MS,
                                     &challenge) == NULL);
    CHECK(session.state == RD_ATTEST_WAITING);
    create_evidence(&session, options, &evidence);

    const char *failure = rd_attest_verify_evidence(&session, tunnel_binding, evidence.data,
                                                    evidence.length, now_ms, &keys);

    CHECK(session.state == (failure == NULL ? RD_ATTEST_PASSED : RD_ATTEST_FAILED));
    CHECK(memcmp(session.secret, zero, sizeof(zero)) == 0);
    /* 同じ EVIDENCE をもう一度出しても、合格にならない */
    CHECK(rd_attest_verify_evidence(&session, tunnel_binding, evidence.data, evidence.length,
                                    now_ms, &keys) != NULL);
    CHECK(session.state == RD_ATTEST_FAILED);
    return failure;
}

/** @brief 判定の条件を 1 つずつ崩す。 */
static void test_verifier(const EVP_PKEY *ak, const EVP_PKEY *other_key)
{
    static const uint8_t other[32] = {0xee};
    struct rd_attest_registry registry;
    struct rd_attest_session session = {0};
    struct rd_attest_message challenge;
    struct rd_attest_keys keys;
    char error[256] = "";
    char line[1024];

    CHECK(load_text(format_line(line, sizeof(line), "A", "ak.pub", GOOD_PCRS), &registry, error) ==
          0);
    if (registry.count != 1)
    {
        printf("registry: %s\n", error);
        return;
    }
    CHECK(judge(&registry, &(struct evidence_options){.signer = ak}, DEADLINE_MS) == NULL);
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = ak}, DEADLINE_MS + 1),
                 "期限");
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = other_key}, 0), "署名");
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = ak, .nonce = other}, 0),
                 "nonce");
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = ak, .binding = other}, 0),
                 "トンネル");
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = ak, .magic = 1}, 0),
                 "TPMS_ATTEST");
    CHECK_REASON(judge(&registry, &(struct evidence_options){.signer = ak, .pcr_bitmap = 0x01}, 0),
                 "選択");
    CHECK_REASON(judge(&registry,
                       &(struct evidence_options){.signer = ak, .first_pcr_quoted = 0x33}, 0),
                 "pcrDigest");
    CHECK_REASON(judge(&registry,
                       &(struct evidence_options){
                           .signer = ak, .first_pcr_quoted = 0x33, .first_pcr_reported = 0x33},
                       0),
                 "期待値");
    for (int omitted = RD_ATTEST_TLV_QUOTE; omitted <= RD_ATTEST_TLV_PCR_VALUES; omitted++)
    {
        CHECK_REASON(judge(&registry,
                           &(struct evidence_options){.signer = ak,
                                                      .omitted = (enum rd_attest_tlv)omitted},
                           0),
                     "必要な項目がない");
    }

    /* CHALLENGE の前の EVIDENCE、登録外の端末、別の証明書、同じトンネルでのやり直し */
    CHECK_REASON(rd_attest_verify_evidence(&session, tunnel_binding, certificate, 1, 0, &keys),
                 "CHALLENGE を送っていない");
    session = (struct rd_attest_session){0};
    CHECK_REASON(rd_attest_create_challenge(&session, &registry, "B", certificate, 0, &challenge),
                 "登録されていない");
    CHECK(session.state == RD_ATTEST_FAILED);
    session = (struct rd_attest_session){0};
    CHECK_REASON(rd_attest_create_challenge(&session, &registry, "A", other, 0, &challenge),
                 "証明書");
    CHECK_REASON(rd_attest_create_challenge(&session, &registry, "A", certificate, 0, &challenge),
                 "やり直そう");
    rd_attest_registry_free(&registry);
}

int main(void)
{
    char directory[] = "/tmp/test_rd_attest.XXXXXX";
    static const char *const files[] = {"ak.pub", "ek.pub", "weak.pub", "registry.conf"};
    EVP_PKEY *ak = EVP_EC_gen("P-256");
    EVP_PKEY *ek = EVP_EC_gen("P-256");

    if (mkdtemp(directory) == NULL || chdir(directory) != 0)
    {
        perror(directory);
        return 1;
    }
    write_public("ak.pub", ak, AK_ATTRIBUTES, false);
    write_public("ek.pub", ek, EK_ATTRIBUTES, true);
    test_message();
    test_keys();
    test_registry(ak, ek);
    test_verifier(ak, ek);
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++)
    {
        unlink(files[i]);
    }
    rmdir(directory);
    EVP_PKEY_free(ak);
    EVP_PKEY_free(ek);
    printf("rd_attest unit test: %d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
