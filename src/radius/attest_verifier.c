/**
 * @file    attest_verifier.c
 * @brief   Verifier の CHALLENGE の作成と EVIDENCE の判定。契約は attest_verifier.h。
 */
#include "attest_verifier.h"

#include <string.h>

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <tss2/tss2_mu.h>

/** PCR の選択のビットマップの長さ（バイト）。PCR 0〜23。 */
#define PCR_BITMAP_LENGTH 3

/** @brief 登録した PCR を、SHA-256 バンクの TPML_PCR_SELECTION にする。 */
static void build_pcr_selection(uint32_t pcr_mask, TPML_PCR_SELECTION *selection)
{
    memset(selection, 0, sizeof(*selection));
    selection->count = 1;
    selection->pcrSelections[0].hash = TPM2_ALG_SHA256;
    selection->pcrSelections[0].sizeofSelect = PCR_BITMAP_LENGTH;
    for (size_t i = 0; i < PCR_BITMAP_LENGTH; i++)
    {
        selection->pcrSelections[0].pcrSelect[i] = (BYTE)(pcr_mask >> (8 * i));
    }
}

/** @brief 秘密を端末の TPM 向けに暗号化し、CHALLENGE を組み立てる。 */
static bool build_challenge(const struct rd_attest_session *session,
                            struct rd_attest_message *challenge)
{
    const struct rd_attest_terminal *terminal = session->terminal;
    TPML_PCR_SELECTION selection;
    TPM2B_ID_OBJECT credential;
    TPM2B_ENCRYPTED_SECRET encrypted_secret;
    uint8_t selection_bytes[sizeof(TPML_PCR_SELECTION)];
    uint8_t credential_bytes[sizeof(TPM2B_ID_OBJECT)];
    uint8_t secret_bytes[sizeof(TPM2B_ENCRYPTED_SECRET)];
    size_t selection_length = 0;
    size_t credential_length = 0;
    size_t secret_length = 0;

    build_pcr_selection(terminal->pcr_mask, &selection);
    rd_attest_message_begin(challenge, RD_ATTEST_CHALLENGE);
    return rd_tpm_make_credential(&terminal->ek, &terminal->ak, session->secret,
                                  sizeof(session->secret), &credential, &encrypted_secret) &&
           Tss2_MU_TPML_PCR_SELECTION_Marshal(&selection, selection_bytes, sizeof(selection_bytes),
                                              &selection_length) == TSS2_RC_SUCCESS &&
           Tss2_MU_TPM2B_ID_OBJECT_Marshal(&credential, credential_bytes, sizeof(credential_bytes),
                                           &credential_length) == TSS2_RC_SUCCESS &&
           Tss2_MU_TPM2B_ENCRYPTED_SECRET_Marshal(&encrypted_secret, secret_bytes,
                                                  sizeof(secret_bytes),
                                                  &secret_length) == TSS2_RC_SUCCESS &&
           rd_attest_message_add(challenge, RD_ATTEST_TLV_NONCE, session->nonce,
                                 sizeof(session->nonce)) &&
           rd_attest_message_add(challenge, RD_ATTEST_TLV_PCR_SELECT, selection_bytes,
                                 selection_length) &&
           rd_attest_message_add(challenge, RD_ATTEST_TLV_CREDENTIAL, credential_bytes,
                                 credential_length) &&
           rd_attest_message_add(challenge, RD_ATTEST_TLV_CREDENTIAL_SECRET, secret_bytes,
                                 secret_length);
}

/** @brief TPMS_ATTEST を解釈する。TPM が作った Quote で、余りがないことを確かめる。 */
static bool parse_quote(const struct rd_attest_value *quote, TPMS_ATTEST *attest)
{
    size_t offset = 0;

    memset(attest, 0, sizeof(*attest));
    return Tss2_MU_TPMS_ATTEST_Unmarshal(quote->data, quote->length, &offset, attest) ==
               TSS2_RC_SUCCESS &&
           offset == quote->length && attest->magic == TPM2_GENERATED_VALUE &&
           attest->type == TPM2_ST_ATTEST_QUOTE;
}

/** @brief Quote の PCR の選択が、求めたものと同じかを判定する。 */
static bool is_requested_selection(const TPML_PCR_SELECTION *actual, uint32_t pcr_mask)
{
    TPML_PCR_SELECTION expected;

    build_pcr_selection(pcr_mask, &expected);
    return actual->count == 1 && actual->pcrSelections[0].hash == expected.pcrSelections[0].hash &&
           actual->pcrSelections[0].sizeofSelect == PCR_BITMAP_LENGTH &&
           memcmp(actual->pcrSelections[0].pcrSelect, expected.pcrSelections[0].pcrSelect,
                  PCR_BITMAP_LENGTH) == 0;
}

/** @brief PCR の値が、Quote に署名された値で、登録した期待値と同じかを確かめる。 */
static const char *check_pcr_values(const struct rd_attest_terminal *terminal,
                                    const TPM2B_DIGEST *pcr_digest,
                                    const struct rd_attest_value *values)
{
    uint8_t digest[RD_SHA256_LENGTH];

    if (values->length != terminal->pcr_count * RD_SHA256_LENGTH ||
        EVP_Digest(values->data, values->length, digest, NULL, EVP_sha256(), NULL) != 1 ||
        pcr_digest->size != sizeof(digest) ||
        memcmp(pcr_digest->buffer, digest, sizeof(digest)) != 0)
    {
        return "PCR の値が Quote の pcrDigest と一致しない";
    }
    if (memcmp(values->data, terminal->pcr_values, values->length) != 0)
    {
        return "PCR の値が登録した期待値と一致しない";
    }
    return NULL;
}

/** @brief 判定の 3〜8。成功したら qualifying_data に、計算した値を返す。 */
static const char *check_evidence(const struct rd_attest_session *session, const uint8_t *binding,
                                  const uint8_t *data, size_t length, uint8_t *qualifying_data)
{
    const struct rd_attest_terminal *terminal = session->terminal;
    struct rd_attest_value quote;
    struct rd_attest_value signature;
    struct rd_attest_value pcr_values;
    TPMS_ATTEST attest;

    if (!rd_attest_message_check(data, length, RD_ATTEST_EVIDENCE) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_QUOTE, &quote) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_SIGNATURE, &signature) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_PCR_VALUES, &pcr_values))
    {
        return "EVIDENCE の形式が不正、または必要な項目がない";
    }
    if (!parse_quote(&quote, &attest))
    {
        return "Quote が TPM の作った TPMS_ATTEST の形式でない";
    }
    if (!rd_tpm_verify_signature(&terminal->ak, quote.data, quote.length, signature.data,
                                 signature.length))
    {
        return "Quote の署名が、この端末に登録した AK のものでない";
    }
    if (!rd_attest_qualifying_data(session->nonce, binding, qualifying_data))
    {
        return "qualifyingData を計算できない";
    }
    if (attest.extraData.size != RD_SHA256_LENGTH ||
        memcmp(attest.extraData.buffer, qualifying_data, RD_SHA256_LENGTH) != 0)
    {
        return "Quote が今回の nonce とトンネルのものでない";
    }
    if (!is_requested_selection(&attest.attested.quote.pcrSelect, terminal->pcr_mask))
    {
        return "Quote の PCR の選択が、求めたものと一致しない";
    }
    return check_pcr_values(terminal, &attest.attested.quote.pcrDigest, &pcr_values);
}

const char *rd_attest_create_challenge(struct rd_attest_session *session,
                                       const struct rd_attest_registry *registry,
                                       const char *terminal_name, const uint8_t *certificate_sha256,
                                       int64_t deadline_ms, struct rd_attest_message *challenge)
{
    if (session->state != RD_ATTEST_NOT_STARTED)
    {
        session->state = RD_ATTEST_FAILED;
        OPENSSL_cleanse(session->secret, sizeof(session->secret));
        return "同じトンネルでアテステーションをやり直そうとした";
    }
    session->state = RD_ATTEST_FAILED; /* 最後まで進んだときだけ WAITING にする */
    session->terminal = rd_attest_registry_find(registry, terminal_name);
    if (session->terminal == NULL)
    {
        return "端末の AK が登録されていない";
    }
    if (memcmp(session->terminal->certificate_sha256, certificate_sha256, RD_SHA256_LENGTH) != 0)
    {
        return "端末証明書が、AK と一緒に登録したものと違う";
    }
    if (RAND_bytes(session->nonce, sizeof(session->nonce)) != 1 ||
        RAND_priv_bytes(session->secret, sizeof(session->secret)) != 1 ||
        !build_challenge(session, challenge))
    {
        OPENSSL_cleanse(session->secret, sizeof(session->secret));
        return "CHALLENGE を作れない";
    }
    session->deadline_ms = deadline_ms;
    session->state = RD_ATTEST_WAITING;
    return NULL;
}

const char *rd_attest_verify_evidence(struct rd_attest_session *session, const uint8_t *binding,
                                      const uint8_t *data, size_t length, int64_t now_ms,
                                      struct rd_attest_keys *keys)
{
    uint8_t qualifying_data[RD_SHA256_LENGTH];
    const char *failure;

    if (session->state != RD_ATTEST_WAITING)
    {
        failure = "CHALLENGE を送っていない、または判定済み";
    }
    else if (now_ms > session->deadline_ms)
    {
        failure = "EVIDENCE が期限を過ぎて届いた";
    }
    else
    {
        failure = check_evidence(session, binding, data, length, qualifying_data);
        if (failure == NULL && !rd_attest_derive_keys(session->secret, qualifying_data, keys))
        {
            failure = "内側方式の鍵を導出できない";
        }
    }
    session->state = failure == NULL ? RD_ATTEST_PASSED : RD_ATTEST_FAILED;
    OPENSSL_cleanse(session->secret, sizeof(session->secret));
    return failure;
}
