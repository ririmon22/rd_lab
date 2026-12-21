/**
 * @file    tpm_device.c
 * @brief   tpm2-tss（ESYS）による TPM 2.0 の操作。契約は tpm_device.h。
 * @details TPM への接続は 1 回のアテステーションごとに開いて閉じる。
 */
#include "tpm_device.h"

#include <string.h>

#include <tss2/tss2_esys.h>
#include <tss2/tss2_mu.h>
#include <tss2/tss2_tctildr.h>

#include "rd_common.h"

/** @brief PCR の選択に含まれる PCR の数を数える。 */
static size_t count_pcrs(const TPML_PCR_SELECTION *selection)
{
    size_t count = 0;

    for (UINT32 bank = 0; bank < selection->count; bank++)
    {
        for (size_t i = 0; i < selection->pcrSelections[bank].sizeofSelect; i++)
        {
            count += (size_t)__builtin_popcount(selection->pcrSelections[bank].pcrSelect[i]);
        }
    }
    return count;
}

/** @brief TPM2_Quote と TPM2_PCR_Read を行い、EVIDENCE に足す。 */
static const char *quote(ESYS_CONTEXT *tpm, ESYS_TR ak, const struct rd_tpm_request *request,
                         struct rd_attest_message *evidence)
{
    TPML_PCR_SELECTION selection;
    TPM2B_DATA qualifying_data = {.size = RD_SHA256_LENGTH};
    const TPMT_SIG_SCHEME scheme = {.scheme = TPM2_ALG_NULL}; /* AK に決められた方式を使う */
    TPM2B_ATTEST *attest = NULL;
    TPMT_SIGNATURE *signature = NULL;
    TPML_DIGEST *values = NULL;
    uint8_t signature_bytes[sizeof(TPMT_SIGNATURE)];
    uint8_t pcr_bytes[RD_ATTEST_PCR_MAX * RD_SHA256_LENGTH];
    size_t offset = 0;
    size_t signature_length = 0;
    size_t pcr_length = 0;
    const char *failure = NULL;

    memcpy(qualifying_data.buffer, request->qualifying_data, RD_SHA256_LENGTH);
    if (Tss2_MU_TPML_PCR_SELECTION_Unmarshal(request->pcr_selection.data,
                                             request->pcr_selection.length, &offset, &selection) !=
            TSS2_RC_SUCCESS ||
        offset != request->pcr_selection.length || count_pcrs(&selection) == 0 ||
        count_pcrs(&selection) > RD_ATTEST_PCR_MAX)
    {
        return "CHALLENGE の PCR の選択が不正";
    }
    if (Esys_Quote(tpm, ak, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, &qualifying_data, &scheme,
                   &selection, &attest, &signature) != TSS2_RC_SUCCESS)
    {
        return "TPM2_Quote が失敗";
    }
    if (Esys_PCR_Read(tpm, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, &selection, NULL, NULL,
                      &values) != TSS2_RC_SUCCESS ||
        values->count != count_pcrs(&selection))
    {
        failure = "TPM2_PCR_Read が失敗、または選んだ PCR のバンクがない";
    }
    for (UINT32 i = 0; failure == NULL && i < values->count; i++)
    {
        if (values->digests[i].size != RD_SHA256_LENGTH)
        {
            failure = "PCR の値が SHA-256 の長さでない";
            break;
        }
        memcpy(pcr_bytes + pcr_length, values->digests[i].buffer, RD_SHA256_LENGTH);
        pcr_length += RD_SHA256_LENGTH;
    }
    if (failure == NULL &&
        (Tss2_MU_TPMT_SIGNATURE_Marshal(signature, signature_bytes, sizeof(signature_bytes),
                                        &signature_length) != TSS2_RC_SUCCESS ||
         !rd_attest_message_add(evidence, RD_ATTEST_TLV_QUOTE, attest->attestationData,
                                attest->size) ||
         !rd_attest_message_add(evidence, RD_ATTEST_TLV_SIGNATURE, signature_bytes,
                                signature_length) ||
         !rd_attest_message_add(evidence, RD_ATTEST_TLV_PCR_VALUES, pcr_bytes, pcr_length)))
    {
        failure = "EVIDENCE を組み立てられない";
    }
    Esys_Free(attest);
    Esys_Free(signature);
    Esys_Free(values);
    return failure;
}

/**
 * @brief EK を使うための policy session を開く。
 * @details 標準の EK は、PolicySecret(TPM_RH_ENDORSEMENT) を満たしたときだけ使える（TCG EK
 *          Credential Profile）。
 * @param[out] session 開いた session。失敗しても、ESYS_TR_NONE でなければ解放する。
 */
static bool open_ek_session(ESYS_CONTEXT *tpm, ESYS_TR *session)
{
    const TPMT_SYM_DEF symmetric = {.algorithm = TPM2_ALG_NULL};

    return Esys_StartAuthSession(tpm, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE,
                                 ESYS_TR_NONE, NULL, TPM2_SE_POLICY, &symmetric, TPM2_ALG_SHA256,
                                 session) == TSS2_RC_SUCCESS &&
           Esys_PolicySecret(tpm, ESYS_TR_RH_ENDORSEMENT, *session, ESYS_TR_PASSWORD, ESYS_TR_NONE,
                             ESYS_TR_NONE, NULL, NULL, NULL, 0, NULL, NULL) == TSS2_RC_SUCCESS;
}

/** @brief TPM2_ActivateCredential で秘密を取り出す。 */
static const char *activate_credential(ESYS_CONTEXT *tpm, ESYS_TR ak, ESYS_TR ek,
                                       const struct rd_tpm_request *request, uint8_t *secret)
{
    TPM2B_ID_OBJECT credential = {0};
    TPM2B_ENCRYPTED_SECRET encrypted_secret = {0};
    TPM2B_DIGEST *recovered = NULL;
    ESYS_TR session = ESYS_TR_NONE;
    size_t credential_offset = 0;
    size_t secret_offset = 0;
    const char *failure = NULL;

    if (Tss2_MU_TPM2B_ID_OBJECT_Unmarshal(request->credential.data, request->credential.length,
                                          &credential_offset, &credential) != TSS2_RC_SUCCESS ||
        credential_offset != request->credential.length ||
        Tss2_MU_TPM2B_ENCRYPTED_SECRET_Unmarshal(
            request->credential_secret.data, request->credential_secret.length, &secret_offset,
            &encrypted_secret) != TSS2_RC_SUCCESS ||
        secret_offset != request->credential_secret.length)
    {
        return "CHALLENGE の資格情報の形式が不正";
    }
    if (!open_ek_session(tpm, &session))
    {
        failure = "EK の policy session を開けない";
    }
    else if (Esys_ActivateCredential(tpm, ak, ek, ESYS_TR_PASSWORD, session, ESYS_TR_NONE,
                                     &credential, &encrypted_secret, &recovered) != TSS2_RC_SUCCESS)
    {
        failure = "TPM2_ActivateCredential が失敗（この TPM の EK・AK 向けの資格情報でない）";
    }
    else if (recovered->size != RD_ATTEST_SECRET_LENGTH)
    {
        failure = "資格情報の秘密の長さが不正";
    }
    else
    {
        memcpy(secret, recovered->buffer, RD_ATTEST_SECRET_LENGTH);
    }
    if (recovered != NULL)
    {
        rd_secure_wipe(recovered, sizeof(*recovered));
        Esys_Free(recovered);
    }
    if (session != ESYS_TR_NONE)
    {
        Esys_FlushContext(tpm, session);
    }
    return failure;
}

const char *rd_tpm_attest(const struct rd_tpm_settings *settings,
                          const struct rd_tpm_request *request, struct rd_attest_message *evidence,
                          uint8_t *secret)
{
    TSS2_TCTI_CONTEXT *tcti = NULL;
    ESYS_CONTEXT *tpm = NULL;
    ESYS_TR ak = ESYS_TR_NONE;
    ESYS_TR ek = ESYS_TR_NONE;
    const char *failure = NULL;

    if (Tss2_TctiLdr_Initialize(settings->tcti, &tcti) != TSS2_RC_SUCCESS ||
        Esys_Initialize(&tpm, tcti, NULL) != TSS2_RC_SUCCESS)
    {
        failure = "TPM に接続できない（設定 tpm_tcti を確認）";
    }
    else if (Esys_TR_FromTPMPublic(tpm, settings->ak_handle, ESYS_TR_NONE, ESYS_TR_NONE,
                                   ESYS_TR_NONE, &ak) != TSS2_RC_SUCCESS ||
             Esys_TR_FromTPMPublic(tpm, settings->ek_handle, ESYS_TR_NONE, ESYS_TR_NONE,
                                   ESYS_TR_NONE, &ek) != TSS2_RC_SUCCESS)
    {
        failure = "TPM に AK か EK がない（scripts/attest-enroll.sh で作る）";
    }
    else
    {
        failure = quote(tpm, ak, request, evidence);
        if (failure == NULL)
        {
            failure = activate_credential(tpm, ak, ek, request, secret);
        }
    }
    Esys_Finalize(&tpm);
    Tss2_TctiLdr_Finalize(&tcti);
    return failure;
}
