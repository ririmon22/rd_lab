/**
 * @file    attest_peer.c
 * @brief   TEAP の内側 EAP 方式 RDATTEST（端末側）。契約は attest_peer.h。
 * @details TEAP のトンネルの中で CHALLENGE を受け、TPM（tpm_device.c）で Quote を作って
 *          EVIDENCE を返す。判定は Verifier が行い、結果は TEAP の Result TLV と
 *          EAP-Success / EAP-Failure で届く。内側方式の鍵は、TEAP が Crypto-Binding に使う。
 */

/* wpa_supplicant のソースは includes.h を最初に読む前提で書かれている。 */
#include "includes.h"

#include "common.h"
#include "crypto/tls.h"
#include "eap_peer/eap_i.h"
#include "eap_peer/eap_methods.h"
#include "eap_peer/eap_tls_common.h"

#include "attest_peer.h"
#include "rd_common.h"

/** 登録時に渡された設定と通知先。 */
static const struct rd_tpm_settings *settings;
static rd_attest_peer_callback notify_evidence;

/** 方式の状態（EAP セッションごと）。秘密を含み、deinit で消す。 */
struct attest_state
{
    bool has_keys;
    struct rd_attest_keys keys;
};

/*============================================================================
 * Private functions: 方式の状態と鍵
 *===========================================================================*/

/** @brief 方式の状態を作る。 */
static void *attest_init(struct eap_sm *sm)
{
    (void)sm;
    return os_zalloc(sizeof(struct attest_state));
}

/** @brief 方式の状態を消して解放する。 */
static void attest_deinit(struct eap_sm *sm, void *priv)
{
    (void)sm;
    bin_clear_free(priv, sizeof(struct attest_state));
}

/** @brief 鍵を導出済みか。 */
static bool attest_is_key_available(struct eap_sm *sm, void *priv)
{
    (void)sm;
    return ((const struct attest_state *)priv)->has_keys;
}

/** @brief 鍵の写しを返す（TEAP が消して解放する）。 */
static u8 *copy_key(const struct attest_state *state, const uint8_t *key, size_t *length)
{
    *length = RD_ATTEST_EAP_KEY_LENGTH;
    return state->has_keys ? os_memdup(key, RD_ATTEST_EAP_KEY_LENGTH) : NULL;
}

/** @brief MSK の写しを返す。 */
static u8 *attest_get_msk(struct eap_sm *sm, void *priv, size_t *length)
{
    const struct attest_state *state = priv;

    (void)sm;
    return copy_key(state, state->keys.msk, length);
}

/** @brief EMSK の写しを返す。 */
static u8 *attest_get_emsk(struct eap_sm *sm, void *priv, size_t *length)
{
    const struct attest_state *state = priv;

    (void)sm;
    return copy_key(state, state->keys.emsk, length);
}

/*============================================================================
 * Private functions: CHALLENGE と EVIDENCE
 *===========================================================================*/

/**
 * @brief 外側の TEAP のトンネルに固有の値（TLS exporter）を取り出す。
 * @details 内側方式の API はトンネルを渡さないので、外側の方式の状態から読む。状態の先頭が
 *          struct eap_ssl_data であることは、teap_layout_check.c がビルド時に確かめる。
 */
static bool export_binding(const struct eap_sm *sm, uint8_t binding[RD_ATTEST_BINDING_LENGTH])
{
    if (sm->m == NULL || sm->m->vendor != EAP_VENDOR_IETF || sm->m->method != EAP_TYPE_TEAP ||
        sm->eap_method_priv == NULL)
    {
        return false;
    }
    const struct eap_ssl_data *tunnel = sm->eap_method_priv;

    return tls_connection_export_key(tunnel->ssl_ctx, tunnel->conn, RD_ATTEST_EXPORTER_LABEL, NULL,
                                     0, binding, RD_ATTEST_BINDING_LENGTH) == 0;
}

/**
 * @brief CHALLENGE を検査し、EVIDENCE と内側方式の鍵を作る。
 * @param[in]  data     CHALLENGE（信頼しない入力）。
 * @param[in]  length   長さ（バイト）。
 * @param[out] evidence EVIDENCE。
 * @param[out] keys     内側方式の鍵。成功したときだけ有効。
 * @return NULL なら成功。失敗なら理由。
 */
static const char *create_evidence(const struct eap_sm *sm, const u8 *data, size_t length,
                                   struct rd_attest_message *evidence, struct rd_attest_keys *keys)
{
    struct rd_tpm_request request;
    struct rd_attest_value nonce;
    uint8_t binding[RD_ATTEST_BINDING_LENGTH];
    uint8_t secret[RD_ATTEST_SECRET_LENGTH];

    if (!rd_attest_message_check(data, length, RD_ATTEST_CHALLENGE) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_NONCE, &nonce) ||
        nonce.length != RD_ATTEST_NONCE_LENGTH ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_PCR_SELECT, &request.pcr_selection) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_CREDENTIAL, &request.credential) ||
        !rd_attest_message_get(data, length, RD_ATTEST_TLV_CREDENTIAL_SECRET,
                               &request.credential_secret))
    {
        return "CHALLENGE の形式が不正、または必要な項目がない";
    }
    if (!export_binding(sm, binding) ||
        !rd_attest_qualifying_data(nonce.data, binding, request.qualifying_data))
    {
        return "トンネル固有の値を取り出せない";
    }
    rd_attest_message_begin(evidence, RD_ATTEST_EVIDENCE);

    const char *failure = rd_tpm_attest(settings, &request, evidence, secret);

    if (failure == NULL && !rd_attest_derive_keys(secret, request.qualifying_data, keys))
    {
        failure = "内側方式の鍵を導出できない";
    }
    rd_secure_wipe(secret, sizeof(secret));
    return failure;
}

/**
 * @brief 内側の EAP-Request（CHALLENGE）を処理し、EVIDENCE を返す。
 * @details EVIDENCE を作れなければ応答せずに失敗とする。TEAP は RADIUS に失敗を返し、認証は
 *          成立しない。
 */
static struct wpabuf *attest_process(struct eap_sm *sm, void *priv, struct eap_method_ret *ret,
                                     const struct wpabuf *request)
{
    struct attest_state *state = priv;
    struct rd_attest_message evidence;
    struct os_reltime started;
    struct os_reltime elapsed;
    struct wpabuf *response = NULL;
    size_t length;
    const u8 *data =
        eap_hdr_validate(EAP_VENDOR_IETF, (enum eap_type)RD_ATTEST_EAP_TYPE, request, &length);

    if (data == NULL)
    {
        ret->ignore = true;
        return NULL;
    }
    ret->ignore = false;
    ret->allowNotifications = true;
    ret->methodState = METHOD_DONE;
    ret->decision = DECISION_FAIL;
    os_get_reltime(&started);

    const char *failure = create_evidence(sm, data, length, &evidence, &state->keys);

    os_reltime_age(&started, &elapsed);
    state->has_keys = failure == NULL;
    if (failure == NULL)
    {
        response = eap_msg_alloc(EAP_VENDOR_IETF, (enum eap_type)RD_ATTEST_EAP_TYPE,
                                 evidence.length, EAP_CODE_RESPONSE, eap_get_id(request));
        failure = response == NULL ? "メモリ不足" : NULL;
    }
    if (response != NULL)
    {
        wpabuf_put_data(response, evidence.data, evidence.length);
        ret->decision = DECISION_COND_SUCC; /* 判定は TEAP の Result TLV で届く */
    }
    notify_evidence(failure, (double)elapsed.sec * 1000.0 + (double)elapsed.usec / 1000.0);
    return response;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

int rd_attest_peer_register(const struct rd_tpm_settings *tpm_settings,
                            rd_attest_peer_callback on_evidence)
{
    struct eap_method *method =
        eap_peer_method_alloc(EAP_PEER_METHOD_INTERFACE_VERSION, EAP_VENDOR_IETF,
                              (enum eap_type)RD_ATTEST_EAP_TYPE, RD_ATTEST_METHOD_NAME);

    if (method == NULL)
    {
        return -1;
    }
    settings = tpm_settings;
    notify_evidence = on_evidence;
    method->init = attest_init;
    method->deinit = attest_deinit;
    method->process = attest_process;
    method->isKeyAvailable = attest_is_key_available;
    method->getKey = attest_get_msk;
    method->get_emsk = attest_get_emsk;
    return eap_peer_method_register(method);
}
