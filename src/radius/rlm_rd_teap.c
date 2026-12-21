/**
 * @file    rlm_rd_teap.c
 * @brief   FreeRADIUS のモジュール rd_teap: TEAP の接続に rd_lab の処理をつなぐ。
 * @details rd-radius の lib/ から dlopen される。TEAP、TLS、鍵導出、Crypto-Binding は
 *          FreeRADIUS が行う。本モジュールは次だけを行う。
 *            authorize    （外側）確立済みのトンネルの値を読み、要求に付ける
 *            authenticate （内側）アテステーションの EAP 方式 RDATTEST。CHALLENGE を送り、
 *                         EVIDENCE の判定（attest_verifier.c）を TEAP に返す
 *            post-auth    （外側）最終判定。TEAP が受理しても、アテステーションに合格した
 *                         端末の名前が利用者名と一致しなければ、拒否に変える。受理なら、
 *                         EAP Session-Id を EAP-Key-Name として入れる
 *
 * @warning 内側の応答の EAP-MSK と EAP-EMSK は秘密。FreeRADIUS のデバッグ出力は属性の値を
 *          表示するので、rd-radius はデバッグ出力を有効にしない。
 */
/* FreeRADIUS のソースと同じく、ファイルの識別子をインクルードより前に置く。 */
RCSID("rd_lab rlm_rd_teap")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>

#include "eap.h"

#include "attest_registry.h"
#include "attest_verifier.h"
#include "rd_common.h"
#include "teap_tunnel.h"

/*============================================================================
 * Constants and private types
 *===========================================================================*/

/** 事象ログのタグと段階。 */
#define LOG_TAG "radius"
#define LOG_STAGE "アテステーション"

/** 事象ログの対象（<利用者名>/<端末の MAC>）の最大長。 */
#define TARGET_SIZE 128

/** Microsoft のベンダー属性 MS-MPPE-Send-Key と MS-MPPE-Recv-Key（RFC 2548）。 */
#define MS_MPPE_SEND_KEY 16
#define MS_MPPE_RECV_KEY 17

/** モジュールのインスタンス。起動時に決まり、以後変わらない。 */
typedef struct
{
    char const *registry_path; /**< アテステーションの登録ファイル */
    uint32_t timeout_s;        /**< CHALLENGE を送ってから EVIDENCE を受け付ける時間（秒） */
    struct rd_attest_registry registry;
} rlm_rd_teap_t;

static CONF_PARSER const module_config[] = {
    {"registry", FR_CONF_OFFSET(PW_TYPE_STRING | PW_TYPE_REQUIRED, rlm_rd_teap_t, registry_path),
     NULL},
    {"timeout", FR_CONF_OFFSET(PW_TYPE_INTEGER, rlm_rd_teap_t, timeout_s), "10"},
    CONF_PARSER_TERMINATOR};

/** request_data_add の unique_ptr に使う、このモジュールに固有のアドレス。 */
static char const request_data_owner;

/** 要求に付けるトンネルの値の識別子（request_data_add の unique_int）。 */
#define REQUEST_DATA_TUNNEL 1

/*============================================================================
 * Private functions: 共通
 *===========================================================================*/

/** @brief 単調時計の現在時刻（ミリ秒）。 */
static int64_t get_monotonic_ms(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/** @brief 応答の EAP-Message を置き換える。 */
static void set_reply_eap_message(REQUEST *request, uint8_t const *eap, size_t length)
{
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MESSAGE, 0, TAG_ANY);

    VALUE_PAIR *vp = pair_make_reply("EAP-Message", NULL, T_OP_SET);

    if (vp)
    {
        fr_pair_value_memcpy(vp, eap, length);
    }
}

/** @brief 応答の EAP-Message を、ヘッダだけの EAP-Success か EAP-Failure にする。 */
static void set_reply_eap_result(REQUEST *request, uint8_t code, uint8_t id)
{
    uint8_t const packet[EAP_HEADER_LEN] = {code, id, 0, EAP_HEADER_LEN};

    set_reply_eap_message(request, packet, sizeof(packet));
}

/*============================================================================
 * Private functions: 外側（トンネルの値と最終判定）
 *===========================================================================*/

/**
 * @brief 受理を拒否に変える。
 * @details EAP-Success を EAP-Failure に置き換え、鍵の属性を応答から消す。
 */
static rlm_rcode_t refuse_access_accept(REQUEST *request, char const *reason)
{
    eap_packet_raw_t const *eap = eap_vp2packet(request, request->packet->vps);

    RERROR("rd_teap: Access-Accept refused: %s", reason);
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_SEND_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_RECV_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MSK, 0, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_EMSK, 0, TAG_ANY);
    set_reply_eap_result(request, PW_EAP_FAILURE, eap ? eap->id : 0);
    return RLM_MODULE_REJECT;
}

/** @brief 確立済みのトンネルの値を、要求に付ける（確立前の要求では何もしない）。 */
static rlm_rcode_t CC_HINT(nonnull) mod_authorize(UNUSED void *instance, REQUEST *request)
{
    struct rd_teap_tunnel *tunnel = talloc(request, struct rd_teap_tunnel);

    if (!tunnel || !rd_teap_tunnel_find(request, tunnel) ||
        request_data_add(request, (void *)(uintptr_t)&request_data_owner, REQUEST_DATA_TUNNEL,
                         tunnel, true) < 0)
    {
        talloc_free(tunnel);
    }
    return RLM_MODULE_NOOP;
}

/**
 * @brief 最終判定を行い、受理なら Access-Accept に EAP-Key-Name を入れる。
 * @details 証明書の検証、Crypto-Binding と TEAP の最終結果は、TEAP が受理する前に確かめて
 *          いる。ここでは、内側の仮想サーバーの設定に頼らずに、アテステーションの合格を
 *          確かめる。
 */
static rlm_rcode_t CC_HINT(nonnull) mod_post_auth(UNUSED void *instance, REQUEST *request)
{
    if (request->reply->code != PW_CODE_ACCESS_ACCEPT)
    {
        return RLM_MODULE_NOOP;
    }
    struct rd_teap_tunnel const *tunnel = request_data_reference(
        request, (void *)(uintptr_t)&request_data_owner, REQUEST_DATA_TUNNEL);

    if (!tunnel)
    {
        return refuse_access_accept(request, "no TEAP tunnel (TLS 1.2 with EMS, not resumed)");
    }
    if (tunnel->attested_name[0] == '\0')
    {
        return refuse_access_accept(request, "attestation has not passed");
    }
    VALUE_PAIR const *user = fr_pair_find_by_num(request->packet->vps, PW_USER_NAME, 0, TAG_ANY);

    if (!user || strcmp(user->vp_strvalue, tunnel->attested_name) != 0)
    {
        return refuse_access_accept(request, "User-Name is not the attested terminal");
    }
    /* Switch が要求したときだけ返す（RFC 7268 2.2）。 */
    if (fr_pair_find_by_num(request->packet->vps, PW_EAP_KEY_NAME, 0, TAG_ANY))
    {
        VALUE_PAIR *vp = pair_make_reply("EAP-Key-Name", NULL, T_OP_SET);

        if (!vp)
        {
            return refuse_access_accept(request, "cannot add EAP-Key-Name");
        }
        fr_pair_value_memcpy(vp, tunnel->session_id, sizeof(tunnel->session_id));
    }
    return RLM_MODULE_UPDATED;
}

/*============================================================================
 * Private functions: 内側（アテステーション）
 *===========================================================================*/

/** @brief 事象ログの対象 `<利用者名>/<端末の MAC>` を作る。 */
static void format_target(REQUEST *request, char target[TARGET_SIZE])
{
    VALUE_PAIR const *user = fr_pair_find_by_num(request->packet->vps, PW_USER_NAME, 0, TAG_ANY);
    VALUE_PAIR const *mac =
        fr_pair_find_by_num(request->parent->packet->vps, PW_CALLING_STATION_ID, 0, TAG_ANY);

    snprintf(target, TARGET_SIZE, "%s/%s", user ? user->vp_strvalue : "-",
             mac ? mac->vp_strvalue : "-");
}

/** @brief 不合格を記録し、内側の認証を拒否で終える。 */
static rlm_rcode_t reject_attestation(REQUEST *request, uint8_t eap_id, char const *reason)
{
    char target[TARGET_SIZE];

    format_target(request, target);
    rd_event(LOG_TAG, LOG_STAGE, target, "失敗", "%s", reason);
    REDEBUG("アテステーション失敗: %s", reason); /* decisions.log の理由になる */
    set_reply_eap_result(request, PW_EAP_FAILURE, eap_id);
    request->reply->code = PW_CODE_ACCESS_REJECT;
    return RLM_MODULE_REJECT;
}

/** @brief 端末の EAP-Response/Identity を受けて、CHALLENGE を送る。 */
static rlm_rcode_t send_challenge(rlm_rd_teap_t const *inst, REQUEST *request,
                                  struct rd_teap_tunnel const *tunnel, uint8_t eap_id)
{
    VALUE_PAIR const *name =
        fr_pair_find_by_num(request->parent->packet->vps, PW_TLS_CLIENT_CERT_COMMON_NAME, 0, TAG_ANY);
    struct rd_attest_message challenge;
    char target[TARGET_SIZE];
    char const *failure =
        rd_attest_create_challenge(tunnel->attestation, &inst->registry,
                                   name ? name->vp_strvalue : "", tunnel->certificate_sha256,
                                   get_monotonic_ms() + (int64_t)inst->timeout_s * 1000, &challenge);

    if (failure)
    {
        return reject_attestation(request, eap_id, failure);
    }
    uint8_t packet[EAP_HEADER_LEN + 1 + RD_ATTEST_MESSAGE_MAX];
    size_t const length = EAP_HEADER_LEN + 1 + challenge.length;

    packet[0] = PW_EAP_REQUEST;
    packet[1] = (uint8_t)(eap_id + 1);
    packet[2] = (uint8_t)(length >> 8);
    packet[3] = (uint8_t)(length & 0xff);
    packet[EAP_HEADER_LEN] = RD_ATTEST_EAP_TYPE;
    memcpy(packet + EAP_HEADER_LEN + 1, challenge.data, challenge.length);
    set_reply_eap_message(request, packet, length);
    request->reply->code = PW_CODE_ACCESS_CHALLENGE;
    format_target(request, target);
    rd_event(LOG_TAG, LOG_STAGE, target, "開始", "CHALLENGE を送信（PCR %zu 個、期限 %u 秒）",
             tunnel->attestation->terminal->pcr_count, inst->timeout_s);
    return RLM_MODULE_HANDLED;
}

/** @brief 内側の応答に、TEAP に渡す鍵を足す。 */
static bool add_inner_key(REQUEST *request, char const *attribute, uint8_t const *key)
{
    VALUE_PAIR *vp = pair_make_reply(attribute, NULL, T_OP_SET);

    if (vp)
    {
        fr_pair_value_memcpy(vp, key, RD_ATTEST_EAP_KEY_LENGTH);
    }
    return vp != NULL;
}

/** @brief EVIDENCE を判定し、合格なら内側方式の鍵を TEAP に渡す。 */
static rlm_rcode_t check_evidence(REQUEST *request, struct rd_teap_tunnel const *tunnel,
                                  uint8_t eap_id, uint8_t const *data, size_t length)
{
    struct rd_attest_keys keys;
    char target[TARGET_SIZE];
    char const *failure = rd_attest_verify_evidence(tunnel->attestation, tunnel->binding, data,
                                                    length, get_monotonic_ms(), &keys);

    if (failure)
    {
        return reject_attestation(request, eap_id, failure);
    }
    bool const has_added_keys = add_inner_key(request, "EAP-MSK", keys.msk) &&
                                add_inner_key(request, "EAP-EMSK", keys.emsk);

    rd_secure_wipe(&keys, sizeof(keys));
    if (!has_added_keys)
    {
        return reject_attestation(request, eap_id, "内側方式の鍵を TEAP に渡せない");
    }
    format_target(request, target);
    rd_event(LOG_TAG, LOG_STAGE, target, "成功",
             "Quote の署名、nonce とトンネル、PCR の値が、登録した端末 %s のものと一致",
             tunnel->attestation->terminal->name);
    /* TEAP は内側の成功を受けて、Crypto-Binding と Result の確認に進む。 */
    set_reply_eap_result(request, PW_EAP_SUCCESS, eap_id);
    request->reply->code = PW_CODE_ACCESS_ACCEPT;
    return RLM_MODULE_OK;
}

/** @brief 内側の EAP 応答を種別で分ける。 */
static rlm_rcode_t CC_HINT(nonnull) mod_authenticate(void *instance, REQUEST *request)
{
    if (!request->parent)
    {
        REDEBUG("RDATTEST は TEAP のトンネルの中だけで使える");
        return RLM_MODULE_REJECT;
    }
    struct rd_teap_tunnel const *tunnel = request_data_reference(
        request->parent, (void *)(uintptr_t)&request_data_owner, REQUEST_DATA_TUNNEL);
    /* 長さの欄と実際の長さの検査は、FreeRADIUS の eap_vp2packet が行う。 */
    eap_packet_raw_t const *eap = eap_vp2packet(request, request->packet->vps);

    if (!eap || eap->code != PW_EAP_RESPONSE)
    {
        return reject_attestation(request, eap ? eap->id : 0, "内側の EAP 応答の形式が不正");
    }
    if (!tunnel)
    {
        return reject_attestation(request, eap->id,
                                  "TEAP のトンネルが条件（TLS 1.2、EMS、再開なし）を満たさない");
    }
    size_t const length = ((size_t)eap->length[0] << 8 | eap->length[1]) - EAP_HEADER_LEN - 1;

    switch (eap->data[0])
    {
    case PW_EAP_IDENTITY:
        return send_challenge(instance, request, tunnel, eap->id);

    case RD_ATTEST_EAP_TYPE:
        return check_evidence(request, tunnel, eap->id, eap->data + 1, length);

    default:
        return reject_attestation(request, eap->id, "端末が RDATTEST に応じない");
    }
}

/*============================================================================
 * Private functions: 起動と終了
 *===========================================================================*/

/** @brief 登録ファイルを読む。誤りがあれば、FreeRADIUS が起動を止める。 */
static int mod_instantiate(CONF_SECTION *conf, void *instance)
{
    rlm_rd_teap_t *inst = instance;
    char error[512];

    if (rd_attest_registry_load(inst->registry_path, &inst->registry, error, sizeof(error)) < 0)
    {
        cf_log_err_cs(conf, "attestation registry: %s", error);
        return -1;
    }
    if (inst->timeout_s == 0 || !rd_teap_tunnel_init())
    {
        cf_log_err_cs(conf, "timeout must be 1 or more, or OpenSSL failure");
        return -1;
    }
    rd_event(LOG_TAG, LOG_STAGE, "登録", "読み込み", "%zu 台（%s）、期限 %u 秒",
             inst->registry.count, inst->registry_path, inst->timeout_s);
    return 0;
}

/** @brief 登録を解放する。 */
static int mod_detach(void *instance)
{
    rlm_rd_teap_t *inst = instance;

    rd_attest_registry_free(&inst->registry);
    return 0;
}

/*============================================================================
 * Module definition
 *===========================================================================*/

extern module_t rlm_rd_teap;
module_t rlm_rd_teap = {
    .magic = RLM_MODULE_INIT,
    .name = "rd_teap",
    .type = RLM_TYPE_THREAD_SAFE,
    .inst_size = sizeof(rlm_rd_teap_t),
    .config = module_config,
    .instantiate = mod_instantiate,
    .detach = mod_detach,
    .methods =
        {
            [MOD_AUTHENTICATE] = mod_authenticate,
            [MOD_AUTHORIZE] = mod_authorize,
            [MOD_POST_AUTH] = mod_post_auth,
        },
};
