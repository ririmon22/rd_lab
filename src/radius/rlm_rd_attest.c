/**
 * @file    rlm_rd_attest.c
 * @brief   rd-radius の Verifier（verifier.c）を FreeRADIUS の接続処理につなぐモジュール。
 * @details rd-radius の lib/ から dlopen され、Verifier と rd_attest_tlv の関数は実行ファイル
 *          が公開するシンボル（-export-dynamic）を使う。
 *
 *          mode = outer（rd_lab サーバー）:
 *            authorize   外側の EAP 応答の種類を見て計測を始める（EAP-Identity、TEAP 開始）
 *            post-auth   Access-Accept の直前に、証明書認証とアテステーションの両方が OK
 *                        かを Verifier に確かめる。NG なら拒否に変え、EAP-Message を
 *                        EAP-Failure に置き換え、鍵の属性（MS-MPPE、EAP-MSK/EMSK）を消す
 *                        （TEAP が内側の拒否で失敗させるので、通常は到達しない防護）。
 *                        Challenge・Reject では記録だけ。
 *          mode = inner（TEAP の内側の仮想サーバー）:
 *            authorize    Auth-Type を rd_attest にする
 *            authenticate 内側の EAP を処理する:
 *              EAP-Response/Identity → 証明書の認可、nonce の発行、EAP-Request（種別 255、
 *                                      CHALLENGE）を Access-Challenge で返す
 *              EAP-Response（種別 255、EVIDENCE）→ Verifier の照合。OK なら Access-Accept
 *                                      （EAP-MSK は 0: この方式は鍵を導出しない。TEAP の
 *                                      IMSK は 0 になる）、NG なら Access-Reject
 *              それ以外（Nak など）→ Access-Reject
 *
 * @note    ログの文言は試験スクリプトが照合するため、変更しないこと。
 */
/* FreeRADIUS のソースと同じく、ファイルの識別子をインクルードより前に置く。 */
RCSID("rd_lab rlm_rd_attest")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>

#include "rd_attest_proto.h"
#include "rd_attest_tlv.h"
#include "verifier.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** EAP のヘッダ長（符号、識別子、長さ 2）。この後ろが種別。 */
#define EAP_HEADER_LEN 4

/** EAP のヘッダの中の識別子の位置。 */
#define EAP_ID_OFFSET 1

/** EAP のヘッダの中の長さ（2 バイト BE）の位置。 */
#define EAP_LENGTH_OFFSET 2

/* RFC 3748 の符号と種別（rlm_eap の内部ヘッダには依存しない）。 */
#define EAP_CODE_REQUEST 1
#define EAP_CODE_RESPONSE 2
#define EAP_CODE_SUCCESS 3
#define EAP_CODE_FAILURE 4
#define EAP_TYPE_IDENTITY 1
#define EAP_TYPE_NAK 3

/** 連結した内側の EAP-Message の最大長。 */
#define INNER_EAP_MAX 1024

/** CHALLENGE の EAP-Request の最大長。 */
#define CHALLENGE_EAP_MAX 256

/** トンネル内の Identity の最大長（終端を含む）。 */
#define INNER_IDENTITY_MAX 64

/** 内側方式が返す EAP-MSK の長さ（すべて 0。この方式は鍵を導出しない）。 */
#define INNER_MSK_LEN 64

/** Microsoft のベンダー属性 MS-MPPE-Send-Key（RFC 2548）。 */
#define MS_MPPE_SEND_KEY 16

/** Microsoft のベンダー属性 MS-MPPE-Recv-Key（RFC 2548）。 */
#define MS_MPPE_RECV_KEY 17

/*============================================================================
 * Private types
 *===========================================================================*/

/** モジュールのインスタンス（設定 mode）。 */
typedef struct
{
    char const *mode;
    bool outer; /**< mode = outer なら true */
} rlm_rd_attest_t;

static const CONF_PARSER module_config[] = {
    {"mode", FR_CONF_OFFSET(PW_TYPE_STRING, rlm_rd_attest_t, mode), "inner"},
    CONF_PARSER_TERMINATOR};

/*============================================================================
 * Private functions: 設定
 *===========================================================================*/

/**
 * @brief 設定 mode を確かめる。
 * @retval 0  outer または inner。
 * @retval -1 それ以外（FreeRADIUS が起動を止める）。
 */
static int mod_instantiate(CONF_SECTION *conf, void *instance)
{
    rlm_rd_attest_t *inst = instance;

    if (strcmp(inst->mode, "outer") == 0)
    {
        inst->outer = true;
    }
    else if (strcmp(inst->mode, "inner") != 0)
    {
        cf_log_err_cs(conf, "mode must be outer or inner");
        return -1;
    }
    return 0;
}

/*============================================================================
 * Private functions: 属性と EAP-Message
 *===========================================================================*/

/**
 * @brief 属性の文字列値を返す。
 * @return 値（list の中を指す）。属性がなければ NULL。
 */
static char const *find_string_attribute(VALUE_PAIR *list, unsigned int attribute)
{
    VALUE_PAIR *vp = fr_pair_find_by_num(list, attribute, 0, TAG_ANY);

    return vp ? vp->vp_strvalue : NULL;
}

/**
 * @brief 要求の EAP-Message を連結する（RADIUS では 253 バイトごとに分かれる）。
 * @return 連結した長さ。容量を超える場合は 0。
 */
static size_t collect_eap_message(REQUEST *request, uint8_t *buffer, size_t buffer_size)
{
    vp_cursor_t cursor;
    size_t used = 0;

    for (VALUE_PAIR *vp = fr_cursor_init(&cursor, &request->packet->vps); vp;
         vp = fr_cursor_next_by_num(&cursor, PW_EAP_MESSAGE, 0, TAG_ANY))
    {
        if (vp->da->attr != PW_EAP_MESSAGE || vp->da->vendor != 0)
        {
            continue;
        }
        if (vp->vp_length > buffer_size - used)
        {
            return 0;
        }
        memcpy(buffer + used, vp->vp_octets, vp->vp_length);
        used += vp->vp_length;
    }
    return used;
}

/**
 * @brief 応答の EAP-Message を eap に置き換える。
 */
static void set_reply_eap_message(REQUEST *request, uint8_t const *eap, size_t eap_len)
{
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
    VALUE_PAIR *vp = pair_make_reply("EAP-Message", NULL, T_OP_SET);
    if (vp)
    {
        fr_pair_value_memcpy(vp, eap, eap_len);
    }
}

/**
 * @brief 応答の EAP-Message を EAP-Success / EAP-Failure（ヘッダだけ）に置き換える。
 */
static void set_reply_eap_result(REQUEST *request, uint8_t code, uint8_t id)
{
    uint8_t packet[EAP_HEADER_LEN] = {code, id, 0, EAP_HEADER_LEN};

    set_reply_eap_message(request, packet, sizeof(packet));
}

/**
 * @brief 外側の要求の Calling-Station-Id を返す（内側の要求なら親を見る）。
 * @return 値。なければ NULL。
 */
static char const *get_calling_station_id(REQUEST *request)
{
    REQUEST *outer = request->parent ? request->parent : request;

    return find_string_attribute(outer->packet->vps, PW_CALLING_STATION_ID);
}

/*============================================================================
 * Private functions: outer
 *===========================================================================*/

/**
 * @brief 受理の条件を満たさない Access-Accept を拒否に変える。
 * @details EAP-Success を残さず、鍵の属性を応答から消す。
 */
static rlm_rcode_t refuse_access_accept(REQUEST *request, char const *reason)
{
    uint8_t eap_id = 0;

    RERROR("rd_attest: Access-Accept refused: %s", reason);
    VALUE_PAIR *vp = fr_pair_find_by_num(request->packet->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
    if (vp && vp->vp_length >= EAP_HEADER_LEN)
    {
        eap_id = vp->vp_octets[EAP_ID_OFFSET];
    }
    set_reply_eap_result(request, EAP_CODE_FAILURE, eap_id);
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_SEND_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_RECV_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MSK, 0, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_EMSK, 0, TAG_ANY);
    /* 付けられなくても拒否は変わらないので、戻り値は使わない。 */
    (void)pair_make_reply("Reply-Message", "attestation or certificate check not completed",
                          T_OP_SET);
    return RLM_MODULE_REJECT;
}

/**
 * @brief authorize: inner では Auth-Type を設定し、outer では計測の区間を始める。
 */
static rlm_rcode_t CC_HINT(nonnull) mod_authorize(void *instance, REQUEST *request)
{
    rlm_rd_attest_t *inst = instance;

    if (!inst->outer)
    {
        VALUE_PAIR *auth_type = pair_make_config("Auth-Type", "rd_attest", T_OP_SET);
        return auth_type ? RLM_MODULE_UPDATED : RLM_MODULE_FAIL;
    }
    VALUE_PAIR *vp = fr_pair_find_by_num(request->packet->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
    if (!vp || vp->vp_length < EAP_HEADER_LEN + 1)
    {
        return RLM_MODULE_NOOP;
    }
    rd_verifier_on_outer_eap_response(
        get_calling_station_id(request),
        request->username ? request->username->vp_strvalue
                          : find_string_attribute(request->packet->vps, PW_USER_NAME),
        vp->vp_octets[0], vp->vp_octets[EAP_HEADER_LEN]);
    return RLM_MODULE_NOOP;
}

/**
 * @brief post-auth（outer）: 最終判定を Verifier に確かめ、必要なら拒否に変える。
 */
static rlm_rcode_t CC_HINT(nonnull) mod_post_auth(void *instance, REQUEST *request)
{
    rlm_rd_attest_t *inst = instance;
    char reason[512];

    if (!inst->outer)
    {
        return RLM_MODULE_NOOP;
    }
    if (request->reply->code == PW_CODE_ACCESS_CHALLENGE)
    {
        rd_verifier_on_outer_challenge(get_calling_station_id(request));
        return RLM_MODULE_NOOP;
    }
    bool accept = request->reply->code == PW_CODE_ACCESS_ACCEPT;
    if (rd_verifier_check_final_decision(get_calling_station_id(request),
                                         find_string_attribute(request->packet->vps, PW_USER_NAME),
                                         accept, reason, sizeof(reason)))
    {
        return RLM_MODULE_OK;
    }
    return refuse_access_accept(request, reason);
}

/*============================================================================
 * Private functions: inner
 *===========================================================================*/

/**
 * @brief 内側の要求を EAP-Failure と Access-Reject で終える。
 */
static rlm_rcode_t reject_inner_request(REQUEST *request, uint8_t eap_id, char const *reason)
{
    RERROR("rd_attest: %s", reason);
    set_reply_eap_result(request, EAP_CODE_FAILURE, eap_id);
    request->reply->code = PW_CODE_ACCESS_REJECT;
    return RLM_MODULE_REJECT;
}

/**
 * @brief CHALLENGE の EAP-Request（種別 255）を組み立てる。
 * @return EAP パケットの長さ。容量不足なら 0。
 */
static size_t build_challenge(uint8_t *packet, size_t packet_size, uint8_t eap_id,
                              uint8_t const *nonce, uint8_t const *session_id)
{
    size_t header_len = EAP_HEADER_LEN + 1 + RD_ATTEST_HDR_LEN;

    if (packet_size < header_len)
    {
        return 0;
    }
    uint8_t *type_data = packet + EAP_HEADER_LEN + 1;
    struct rd_attest_tlv_buffer tlvs = {packet + header_len, packet_size - header_len, 0};

    packet[0] = EAP_CODE_REQUEST;
    packet[EAP_ID_OFFSET] = eap_id;
    packet[EAP_HEADER_LEN] = RD_ATTEST_EAP_TYPE;
    memcpy(type_data, RD_ATTEST_MAGIC, RD_ATTEST_MAGIC_LEN);
    type_data[RD_ATTEST_VERSION_OFFSET] = RD_ATTEST_VERSION;
    type_data[RD_ATTEST_OP_OFFSET] = RD_ATTEST_OP_CHALLENGE;
    if (rd_attest_tlv_put(&tlvs, RD_ATTEST_TLV_NONCE, nonce, RD_ATTEST_NONCE_LEN) < 0 ||
        rd_attest_tlv_put(&tlvs, RD_ATTEST_TLV_SESSION, session_id, RD_ATTEST_SESSION_LEN) < 0)
    {
        return 0;
    }
    size_t packet_len = header_len + tlvs.used;
    packet[EAP_LENGTH_OFFSET] = (uint8_t)(packet_len >> 8);
    packet[EAP_LENGTH_OFFSET + 1] = (uint8_t)(packet_len & 0xff);
    return packet_len;
}

/**
 * @brief 内側の EAP-Response/Identity: 証明書の認可と nonce の発行、CHALLENGE の送信。
 * @param[in] eap     内側の EAP 応答（長さは確認済み）。
 * @param[in] eap_len eap の長さ（EAP_HEADER_LEN + 1 以上）。
 */
static rlm_rcode_t handle_inner_identity(REQUEST *request, uint8_t const *eap, size_t eap_len)
{
    REQUEST *outer = request->parent;
    uint8_t nonce[RD_ATTEST_NONCE_LEN];
    uint8_t session_id[RD_ATTEST_SESSION_LEN];
    uint8_t packet[CHALLENGE_EAP_MAX];
    char identity[INNER_IDENTITY_MAX];
    char reason[400];
    struct rd_verifier_cert_info cert = {
        .common_name = find_string_attribute(outer->packet->vps, PW_TLS_CLIENT_CERT_COMMON_NAME),
        .issuer = find_string_attribute(outer->packet->vps, PW_TLS_CLIENT_CERT_ISSUER),
        .expiration = find_string_attribute(outer->packet->vps, PW_TLS_CLIENT_CERT_EXPIRATION),
        .serial = find_string_attribute(outer->packet->vps, PW_TLS_CLIENT_CERT_SERIAL),
    };

    size_t identity_len = eap_len - EAP_HEADER_LEN - 1;
    if (identity_len >= sizeof(identity))
    {
        identity_len = sizeof(identity) - 1;
    }
    memcpy(identity, eap + EAP_HEADER_LEN + 1, identity_len);
    identity[identity_len] = '\0';
    if (rd_verifier_issue_challenge(get_calling_station_id(request),
                                    find_string_attribute(outer->packet->vps, PW_USER_NAME),
                                    identity, &cert, nonce, sizeof(nonce), session_id, reason,
                                    sizeof(reason)) < 0)
    {
        return reject_inner_request(request, eap[EAP_ID_OFFSET], reason);
    }
    size_t packet_len = build_challenge(packet, sizeof(packet), (uint8_t)(eap[EAP_ID_OFFSET] + 1),
                                        nonce, session_id);
    if (packet_len == 0)
    {
        rd_verifier_record_failure(get_calling_station_id(request), "CHALLENGE を組み立てられない");
        return reject_inner_request(request, eap[EAP_ID_OFFSET], "cannot build CHALLENGE");
    }
    set_reply_eap_message(request, packet, packet_len);
    request->reply->code = PW_CODE_ACCESS_CHALLENGE;
    RDEBUG2("rd_attest: sent CHALLENGE (dummy attestation nonce)");
    return RLM_MODULE_HANDLED;
}

/**
 * @brief 内側の EAP-Response（種別 255、EVIDENCE）: Verifier の照合。
 * @param[in] eap     内側の EAP 応答（長さは確認済み）。
 * @param[in] eap_len eap の長さ（EAP_HEADER_LEN + 1 以上）。
 */
static rlm_rcode_t handle_inner_evidence(REQUEST *request, uint8_t const *eap, size_t eap_len)
{
    char const *calling = get_calling_station_id(request);
    uint8_t const *type_data = eap + EAP_HEADER_LEN + 1;
    size_t type_data_len = eap_len - EAP_HEADER_LEN - 1;
    uint8_t msk[INNER_MSK_LEN];
    char reason[400];

    if (type_data_len < RD_ATTEST_HDR_LEN ||
        memcmp(type_data, RD_ATTEST_MAGIC, RD_ATTEST_MAGIC_LEN) != 0 ||
        type_data[RD_ATTEST_VERSION_OFFSET] != RD_ATTEST_VERSION ||
        type_data[RD_ATTEST_OP_OFFSET] != RD_ATTEST_OP_EVIDENCE)
    {
        rd_verifier_record_failure(calling, "EVIDENCE の形式が不正");
        return reject_inner_request(request, eap[EAP_ID_OFFSET], "malformed EVIDENCE");
    }
    if (!rd_verifier_verify_evidence(calling, type_data + RD_ATTEST_HDR_LEN,
                                     type_data_len - RD_ATTEST_HDR_LEN, reason, sizeof(reason)))
    {
        return reject_inner_request(request, eap[EAP_ID_OFFSET], reason);
    }
    /* OK: TEAP がこの往復を成功として Crypto-Binding と Result に進む。 */
    memset(msk, 0, sizeof(msk));
    VALUE_PAIR *vp = pair_make_reply("EAP-MSK", NULL, T_OP_SET);
    if (vp)
    {
        fr_pair_value_memcpy(vp, msk, sizeof(msk));
    }
    set_reply_eap_result(request, EAP_CODE_SUCCESS, eap[EAP_ID_OFFSET]);
    request->reply->code = PW_CODE_ACCESS_ACCEPT;
    return RLM_MODULE_OK;
}

/**
 * @brief authenticate（inner）: 内側の EAP 応答を検査し、種別ごとに処理する。
 */
static rlm_rcode_t CC_HINT(nonnull) mod_authenticate(void *instance, REQUEST *request)
{
    rlm_rd_attest_t *inst = instance;
    char const *calling = get_calling_station_id(request);
    uint8_t eap[INNER_EAP_MAX];

    if (inst->outer || !request->parent)
    {
        return RLM_MODULE_NOOP;
    }
    size_t received_len = collect_eap_message(request, eap, sizeof(eap));
    size_t declared_len = received_len >= EAP_HEADER_LEN
                              ? (((size_t)eap[EAP_LENGTH_OFFSET] << 8) | eap[EAP_LENGTH_OFFSET + 1])
                              : 0;
    if (received_len < EAP_HEADER_LEN + 1 || eap[0] != EAP_CODE_RESPONSE ||
        declared_len > received_len || declared_len < EAP_HEADER_LEN + 1)
    {
        rd_verifier_record_failure(calling, "内側の EAP 応答の形式が不正");
        return reject_inner_request(request, received_len > EAP_ID_OFFSET ? eap[EAP_ID_OFFSET] : 0,
                                    "malformed inner EAP response");
    }

    uint8_t type = eap[EAP_HEADER_LEN];
    if (type == EAP_TYPE_IDENTITY)
    {
        return handle_inner_identity(request, eap, declared_len);
    }
    if (type == RD_ATTEST_EAP_TYPE)
    {
        return handle_inner_evidence(request, eap, declared_len);
    }
    if (type == EAP_TYPE_NAK)
    {
        rd_verifier_record_failure(calling, "端末が内側方式 RDATTEST を拒否（Nak）");
    }
    else
    {
        rd_verifier_record_failure(calling, "内側方式が想定外の EAP 種別");
    }
    return reject_inner_request(request, eap[EAP_ID_OFFSET], "unexpected inner EAP type");
}

/*============================================================================
 * Public state（FreeRADIUS が dlsym で探すモジュールの定義）
 *===========================================================================*/

extern module_t rlm_rd_attest;
module_t rlm_rd_attest = {
    .magic = RLM_MODULE_INIT,
    .name = "rd_attest",
    .type = RLM_TYPE_THREAD_SAFE,
    .inst_size = sizeof(rlm_rd_attest_t),
    .config = module_config,
    .instantiate = mod_instantiate,
    .methods =
        {
            [MOD_AUTHENTICATE] = mod_authenticate,
            [MOD_AUTHORIZE] = mod_authorize,
            [MOD_POST_AUTH] = mod_post_auth,
        },
};
