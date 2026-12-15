/**
 * @file    attest_peer.c
 * @brief   TEAP の内側 EAP 方式 RDATTEST（端末側、EAP 種別 255 = RFC 3748 Experimental）。
 * @details TEAP のトンネルの中で Verifier（rd-radius）から CHALLENGE（nonce）を受け、証拠
 *          生成処理（attest_evidence.h。今回はダミー）で証拠を作り、EVIDENCE を返す。判定は
 *          Verifier が行い、結果は TEAP の Intermediate-Result / Result TLV と最終の
 *          EAP-Success / EAP-Failure で端末に届く。この方式は鍵を導出しない（TEAP の IMSK
 *          は 0 になる）。契約は attest_peer.h。
 *
 *          wpa_supplicant と同じ CFLAGS でコンパイルし、そのヘッダの順序（includes.h が
 *          最初）に従う。
 */
#include "includes.h"

#include "common.h"
#include "eap_peer/eap_i.h"
#include "eap_peer/eap_methods.h"

#include "attest_peer.h"
#include "rd_attest_proto.h"
#include "rd_attest_tlv.h"
#include "rd_common.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** 受け付ける nonce の最大長（バイト）。 */
#define CHALLENGE_NONCE_MAX 64

/** EVIDENCE の TLV 列の容量（バイト）。 */
#define EVIDENCE_TLV_CAPACITY 512

/** 故障注入 bad_nonce で nonce の先頭バイトに XOR する値。 */
#define BAD_NONCE_FLIP_MASK 0x01

/*============================================================================
 * Private state
 *===========================================================================*/

/** rd_attest_peer_register で渡された設定と通知先（main.c が所有）。 */
static const struct rd_attest_peer_ops *peer_ops;

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief 方式の状態を作る。この方式は 1 往復で状態を持たないが、NULL は初期化失敗を
 *        意味するため 1 バイトを確保する。
 */
static void *attest_method_init(struct eap_sm *sm)
{
    (void)sm;
    return os_zalloc(1);
}

/** @brief attest_method_init で確保した領域を解放する。 */
static void attest_method_deinit(struct eap_sm *sm, void *priv)
{
    (void)sm;
    os_free(priv);
}

/**
 * @brief 証拠を返さずに方式を終える（判定は失敗）。理由を main.c に通知する。
 * @return 常に NULL（応答なし）。
 */
static struct wpabuf *finish_without_evidence(struct eap_method_ret *ret, const char *reason)
{
    ret->methodState = METHOD_DONE;
    ret->decision = DECISION_FAIL;
    if (peer_ops && peer_ops->on_evidence)
    {
        peer_ops->on_evidence(false, 0, rd_monotonic_time_us(), reason);
    }
    return NULL;
}

/**
 * @brief EVIDENCE の TLV 列（SESSION、FORMAT、PRODUCER、TRIAL、形式ごとの TLV、GEN_US）を
 *        組み立てる。
 * @param[in]  nonce          証拠に入れる nonce（故障注入済み）。
 * @param[in]  session_id     CHALLENGE の session（RD_ATTEST_SESSION_LEN バイト）。
 * @param[out] tlvs           出力先。
 * @param[out] generation_us  生成処理の時間（マイクロ秒）。
 * @return NULL なら成功。失敗なら理由。
 */
static const char *build_evidence_tlvs(const uint8_t *nonce, size_t nonce_len,
                                       const uint8_t *session_id, struct rd_attest_tlv_buffer *tlvs,
                                       int64_t *generation_us)
{
    const struct rd_evidence_producer *producer = peer_ops->producer;
    const char *trial = peer_ops->current_trial_id ? peer_ops->current_trial_id() : "";
    struct rd_evidence_request request = {.identity = NULL, .nonce = nonce, .nonce_len = nonce_len};
    uint8_t format = (uint8_t)producer->format;
    uint8_t generation_be[RD_ATTEST_GEN_US_LEN];

    if (rd_attest_tlv_put(tlvs, RD_ATTEST_TLV_SESSION, session_id, RD_ATTEST_SESSION_LEN) < 0 ||
        rd_attest_tlv_put(tlvs, RD_ATTEST_TLV_FORMAT, &format, sizeof(format)) < 0 ||
        rd_attest_tlv_put(tlvs, RD_ATTEST_TLV_PRODUCER, producer->name, os_strlen(producer->name)) <
            0 ||
        rd_attest_tlv_put(tlvs, RD_ATTEST_TLV_TRIAL, trial, os_strlen(trial)) < 0)
    {
        return "証拠の組み立てに失敗";
    }
    int64_t started_us = rd_monotonic_time_us();
    if (producer->generate(&request, tlvs) < 0)
    {
        return "証拠生成処理が失敗";
    }
    *generation_us = rd_monotonic_time_us() - started_us;
    /* GEN_US は 32 ビット。超える値は最大値に丸める（記録用で判定には使わない）。 */
    WPA_PUT_BE32(generation_be,
                 *generation_us > (int64_t)UINT32_MAX ? UINT32_MAX : (u32)*generation_us);
    if (rd_attest_tlv_put(tlvs, RD_ATTEST_TLV_GEN_US, generation_be, sizeof(generation_be)) < 0)
    {
        return "証拠の組み立てに失敗";
    }
    return NULL;
}

/**
 * @brief EAP-Request/RDATTEST（CHALLENGE）を処理し、EVIDENCE の応答を返す。
 * @details 判定は Verifier が行う。証拠を返したときは「条件付き成功」で TEAP の Result を待つ。
 */
static struct wpabuf *attest_method_process(struct eap_sm *sm, void *priv,
                                            struct eap_method_ret *ret,
                                            const struct wpabuf *request_data)
{
    uint8_t nonce_copy[CHALLENGE_NONCE_MAX];
    uint8_t tlv_storage[EVIDENCE_TLV_CAPACITY];
    struct rd_attest_tlv_buffer tlvs = {tlv_storage, sizeof(tlv_storage), 0};
    size_t type_data_len;
    size_t nonce_len;
    size_t session_len;
    int64_t generation_us = 0;

    (void)sm;
    (void)priv;
    const u8 *type_data = eap_hdr_validate(EAP_VENDOR_IETF, (enum eap_type)RD_ATTEST_EAP_TYPE,
                                           request_data, &type_data_len);
    if (type_data == NULL)
    {
        ret->ignore = true;
        return NULL;
    }
    int64_t received_us = rd_monotonic_time_us();
    ret->ignore = false;
    ret->allowNotifications = true;
    if (type_data_len < RD_ATTEST_HDR_LEN ||
        os_memcmp(type_data, RD_ATTEST_MAGIC, RD_ATTEST_MAGIC_LEN) != 0 ||
        type_data[RD_ATTEST_VERSION_OFFSET] != RD_ATTEST_VERSION ||
        type_data[RD_ATTEST_OP_OFFSET] != RD_ATTEST_OP_CHALLENGE)
    {
        return finish_without_evidence(ret, "CHALLENGE の形式が不正");
    }
    const u8 *tlv_list = type_data + RD_ATTEST_HDR_LEN;
    size_t tlv_list_len = type_data_len - RD_ATTEST_HDR_LEN;
    const u8 *nonce = rd_attest_tlv_find(tlv_list, tlv_list_len, RD_ATTEST_TLV_NONCE, &nonce_len);
    const u8 *session_id =
        rd_attest_tlv_find(tlv_list, tlv_list_len, RD_ATTEST_TLV_SESSION, &session_len);
    if (!nonce || nonce_len == 0 || nonce_len > sizeof(nonce_copy) || !session_id ||
        session_len != RD_ATTEST_SESSION_LEN)
    {
        return finish_without_evidence(ret, "CHALLENGE に nonce または session がない");
    }
    if (peer_ops->on_challenge)
    {
        peer_ops->on_challenge(nonce, nonce_len, session_id, received_us);
    }

    if (peer_ops->fault == RD_ATTEST_FAULT_NO_RESPONSE)
    {
        /* 試験用: 証拠を返さず、以後このセッションの EAPOL を送らない。 */
        if (peer_ops->mute_eapol_transmit)
        {
            peer_ops->mute_eapol_transmit();
        }
        return finish_without_evidence(ret, "試験用の故障注入 no_response: 証拠を返さない");
    }
    os_memcpy(nonce_copy, nonce, nonce_len);
    if (peer_ops->fault == RD_ATTEST_FAULT_BAD_NONCE)
    {
        /* 試験用: 受け取ったものと違う nonce で証拠を作る */
        nonce_copy[0] ^= BAD_NONCE_FLIP_MASK;
    }
    const char *failure =
        build_evidence_tlvs(nonce_copy, nonce_len, session_id, &tlvs, &generation_us);
    if (failure)
    {
        return finish_without_evidence(ret, failure);
    }

    struct wpabuf *response =
        eap_msg_alloc(EAP_VENDOR_IETF, (enum eap_type)RD_ATTEST_EAP_TYPE,
                      RD_ATTEST_HDR_LEN + tlvs.used, EAP_CODE_RESPONSE, eap_get_id(request_data));
    if (response == NULL)
    {
        return finish_without_evidence(ret, "メモリ不足");
    }
    wpabuf_put_data(response, RD_ATTEST_MAGIC, RD_ATTEST_MAGIC_LEN);
    wpabuf_put_u8(response, RD_ATTEST_VERSION);
    wpabuf_put_u8(response, RD_ATTEST_OP_EVIDENCE);
    wpabuf_put_data(response, tlvs.data, tlvs.used);

    ret->methodState = METHOD_DONE;
    ret->decision = DECISION_COND_SUCC;
    if (peer_ops->on_evidence)
    {
        peer_ops->on_evidence(true, generation_us, rd_monotonic_time_us(), NULL);
    }
    return response;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

bool rd_attest_fault_parse(const char *name, enum rd_attest_fault *fault)
{
    if (name == NULL || name[0] == '\0' || os_strcmp(name, "none") == 0)
    {
        *fault = RD_ATTEST_FAULT_NONE;
    }
    else if (os_strcmp(name, "bad_nonce") == 0)
    {
        *fault = RD_ATTEST_FAULT_BAD_NONCE;
    }
    else if (os_strcmp(name, "no_response") == 0)
    {
        *fault = RD_ATTEST_FAULT_NO_RESPONSE;
    }
    else
    {
        return false;
    }
    return true;
}

const char *rd_attest_fault_name(enum rd_attest_fault fault)
{
    switch (fault)
    {
    case RD_ATTEST_FAULT_BAD_NONCE:
        return "bad_nonce";
    case RD_ATTEST_FAULT_NO_RESPONSE:
        return "no_response";
    case RD_ATTEST_FAULT_NONE:
    default:
        return "none";
    }
}

int rd_attest_peer_register(const struct rd_attest_peer_ops *ops)
{
    peer_ops = ops;
    struct eap_method *method =
        eap_peer_method_alloc(EAP_PEER_METHOD_INTERFACE_VERSION, EAP_VENDOR_IETF,
                              (enum eap_type)RD_ATTEST_EAP_TYPE, RD_ATTEST_METHOD_NAME);
    if (method == NULL)
    {
        return -1;
    }
    method->init = attest_method_init;
    method->deinit = attest_method_deinit;
    method->process = attest_method_process;
    return eap_peer_method_register(method);
}
