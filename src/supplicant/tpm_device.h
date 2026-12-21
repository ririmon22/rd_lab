/**
 * @file    tpm_device.h
 * @brief   端末の TPM 2.0 の操作: Quote、PCR の読み出し、ActivateCredential。
 * @details tpm2-tss の ESYS を使う。swtpm と物理 TPM の違いは接続先（TCTI）の設定だけで、
 *          処理は同じ。AK と EK は、TPM の永続領域に作っておく（scripts/attest-enroll.sh）。
 */
#ifndef TPM_DEVICE_H
#define TPM_DEVICE_H

#include <stddef.h>
#include <stdint.h>

#include "rd_attest_keys.h"
#include "rd_attest_message.h"

/** TPM の接続先と鍵。起動時に決まり、以後変わらない。 */
struct rd_tpm_settings
{
    const char *tcti;   /**< TCTI の指定。例 "device:/dev/tpmrm0"、"swtpm:path=/run/tpm.sock" */
    uint32_t ak_handle; /**< AK の永続ハンドル */
    uint32_t ek_handle; /**< EK の永続ハンドル */
};

/** TPM に渡す入力。TPM の構造はワイヤ形式。 */
struct rd_tpm_request
{
    uint8_t qualifying_data[RD_SHA256_LENGTH];
    struct rd_attest_value pcr_selection;     /**< TPML_PCR_SELECTION */
    struct rd_attest_value credential;        /**< TPM2B_ID_OBJECT */
    struct rd_attest_value credential_secret; /**< TPM2B_ENCRYPTED_SECRET */
};

/**
 * @brief Quote を作り、資格情報から秘密を取り出す。
 * @param[in]     settings 接続先と鍵。
 * @param[in]     request  入力。
 * @param[in,out] evidence 組み立て中の EVIDENCE。QUOTE、SIGNATURE、PCR_VALUES を足す。
 * @param[out]    secret   RD_ATTEST_SECRET_LENGTH バイト。呼び出し側が消す。失敗時は使わない。
 * @return NULL なら成功。失敗なら理由（静的な文字列）。
 * @warning TPM の応答を待つ間、呼び出したスレッドは止まる。
 */
const char *rd_tpm_attest(const struct rd_tpm_settings *settings,
                          const struct rd_tpm_request *request, struct rd_attest_message *evidence,
                          uint8_t *secret);

#endif /* TPM_DEVICE_H */
