/**
 * @file    teap_tunnel.c
 * @brief   TEAP の TLS トンネルの読み取り。契約は teap_tunnel.h。
 * @details FreeRADIUS 3.2.11 には、別のモジュールから EAP セッションの TLS に触れる公開 API が
 *          ない。上流のヘッダの型を使い、次の要求を待つ EAP セッションの一覧をたどる。一覧に
 *          ある間はどのスレッドも処理していないので、session_mutex を持っていれば安全に読める。
 *          上流の版を上げるときは、rlm_eap.h の rlm_eap_t と mem.c の eaplist_add・eaplist_find
 *          を確かめ直すこと。
 */
/* FreeRADIUS のソースと同じく、ファイルの識別子をインクルードより前に置く。 */
RCSID("rd_lab teap_tunnel")

#include "teap_tunnel.h"

#include <freeradius-devel/modpriv.h>
#include <freeradius-devel/modules.h>

#include "rlm_eap.h"

/** raddb の mods-enabled/eap のインスタンス名。 */
#define EAP_INSTANCE_NAME "eap"

/**
 * @brief 1 つの EAP セッションのトンネルから値を読む。
 * @details tls-unique は、最初の Finished（再開しないハンドシェイクではクライアントのもの）で
 *          ある（RFC 5929 3.1）。wpa_supplicant 2.12 の eap_teap_session_id と同じ値になる。
 *          FreeRADIUS の eaptls_gen_eap_key は、TLS 1.2 の TEAP でも client_random と
 *          server_random をつないだ値を作り、TEAP の Session-Id と違うので使わない。
 * @pre session_mutex を持っている。
 */
static bool read_tunnel(eap_handler_t const *handler, struct rd_teap_tunnel *tunnel)
{
    tls_session_t const *session = handler->opaque;

    if (handler->type != PW_EAP_TEAP || !handler->tls || !session || !session->ssl)
    {
        return false;
    }
    SSL *ssl = session->ssl;

    if (!SSL_is_init_finished(ssl) || SSL_version(ssl) != TLS1_2_VERSION ||
        SSL_session_reused(ssl) || SSL_get_extms_support(ssl) != 1)
    {
        return false;
    }
    tunnel->session_id[0] = RD_EAP_TYPE_TEAP;
    return SSL_get_peer_finished(ssl, tunnel->session_id + 1, sizeof(tunnel->session_id) - 1) ==
           sizeof(tunnel->session_id) - 1;
}

/** @brief 要求の State と一致する EAP セッションを探して読む。 */
bool rd_teap_tunnel_find(REQUEST *request, struct rd_teap_tunnel *tunnel)
{
    VALUE_PAIR *state = fr_pair_find_by_num(request->packet->vps, PW_STATE, 0, TAG_ANY);
    CONF_SECTION *modules = cf_section_find("modules");
    bool found = false;

    if (!state || state->vp_length != EAP_STATE_LEN || !modules)
    {
        return false;
    }
    module_instance_t *instance = module_find(modules, EAP_INSTANCE_NAME);

    if (!instance || !instance->insthandle)
    {
        return false;
    }
    rlm_eap_t *eap = instance->insthandle;

    pthread_mutex_lock(&eap->session_mutex);
    for (eap_handler_t const *handler = eap->session_head; handler; handler = handler->next)
    {
        if (memcmp(handler->state, state->vp_octets, EAP_STATE_LEN) == 0)
        {
            found = read_tunnel(handler, tunnel);
            break;
        }
    }
    pthread_mutex_unlock(&eap->session_mutex);
    return found;
}
