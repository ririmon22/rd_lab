/**
 * @file    rlm_rd_teap.c
 * @brief   FreeRADIUS のモジュール rd_teap: TEAP の接続に rd_lab の処理をつなぐ。
 * @details rd-radius の lib/ から dlopen される。TEAP、TLS、鍵導出、Crypto-Binding は
 *          FreeRADIUS が行う。本モジュールは次だけを行う。
 *            authorize  確立済みのトンネルから EAP Session-Id を読み、要求に付ける
 *            post-auth  Access-Accept に、その Session-Id を EAP-Key-Name として入れる。
 *                       読めていなければ、受理を拒否に変える
 */
/* FreeRADIUS のソースと同じく、ファイルの識別子をインクルードより前に置く。 */
RCSID("rd_lab rlm_rd_teap")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>

#include "teap_tunnel.h"

/*============================================================================
 * Constants and private types
 *===========================================================================*/

/** EAP のヘッダ長（符号、識別子、長さ 2）。 */
#define EAP_HEADER_LENGTH 4

/** EAP のヘッダの中の識別子の位置。 */
#define EAP_ID_OFFSET 1

/** EAP の符号 Failure（RFC 3748 4.2）。 */
#define EAP_CODE_FAILURE 4

/** Microsoft のベンダー属性 MS-MPPE-Send-Key と MS-MPPE-Recv-Key（RFC 2548）。 */
#define MS_MPPE_SEND_KEY 16
#define MS_MPPE_RECV_KEY 17

/** モジュールのインスタンス。設定項目はない。 */
typedef struct
{
    int unused;
} rlm_rd_teap_t;

/** request_data_add の unique_ptr に使う、このモジュールに固有のアドレス。 */
static char const request_data_owner;

/** 要求に付けるトンネルの値の識別子（request_data_add の unique_int）。 */
#define REQUEST_DATA_TUNNEL 1

/*============================================================================
 * Private functions
 *===========================================================================*/

/**
 * @brief 受理を拒否に変える。
 * @details EAP-Success を EAP-Failure に置き換え、鍵の属性を応答から消す。
 */
static rlm_rcode_t refuse_access_accept(REQUEST *request, char const *reason)
{
    uint8_t failure[EAP_HEADER_LENGTH] = {EAP_CODE_FAILURE, 0, 0, EAP_HEADER_LENGTH};
    VALUE_PAIR *vp = fr_pair_find_by_num(request->packet->vps, PW_EAP_MESSAGE, 0, TAG_ANY);

    RERROR("rd_teap: Access-Accept refused: %s", reason);
    if (vp && vp->vp_length > EAP_ID_OFFSET)
    {
        failure[EAP_ID_OFFSET] = vp->vp_octets[EAP_ID_OFFSET];
    }
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_SEND_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, MS_MPPE_RECV_KEY, VENDORPEC_MICROSOFT, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MSK, 0, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_EMSK, 0, TAG_ANY);
    fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
    vp = pair_make_reply("EAP-Message", NULL, T_OP_SET);
    if (vp)
    {
        fr_pair_value_memcpy(vp, failure, sizeof(failure));
    }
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

/** @brief Access-Accept に EAP-Key-Name を入れる。 */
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
 * Module definition
 *===========================================================================*/

extern module_t rlm_rd_teap;
module_t rlm_rd_teap = {
    .magic = RLM_MODULE_INIT,
    .name = "rd_teap",
    .type = RLM_TYPE_THREAD_SAFE,
    .inst_size = sizeof(rlm_rd_teap_t),
    .methods =
        {
            [MOD_AUTHORIZE] = mod_authorize,
            [MOD_POST_AUTH] = mod_post_auth,
        },
};
