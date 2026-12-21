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

/** アテステーションの状態を SSL に付けるときの番号。rd_teap_tunnel_init が決める。 */
static int attestation_index = -1;

/** @brief SSL を解放するときに OpenSSL が呼ぶ。状態（秘密を含む）を消す。 */
static void free_attestation(UNUSED void *parent, void *attestation, UNUSED CRYPTO_EX_DATA *data,
                             UNUSED int index, UNUSED long argl, UNUSED void *argp)
{
    OPENSSL_clear_free(attestation, sizeof(struct rd_attest_session));
}

/** @brief トンネルのアテステーションの状態を返す。なければ作る。失敗なら NULL。 */
static struct rd_attest_session *get_attestation(SSL *ssl)
{
    struct rd_attest_session *attestation = SSL_get_ex_data(ssl, attestation_index);

    if (!attestation)
    {
        attestation = OPENSSL_zalloc(sizeof(*attestation));
        if (attestation && SSL_set_ex_data(ssl, attestation_index, attestation) != 1)
        {
            OPENSSL_free(attestation);
            attestation = NULL;
        }
    }
    return attestation;
}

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
    X509 const *certificate = SSL_get0_peer_certificate(ssl);

    if (!certificate || !SSL_is_init_finished(ssl) || SSL_version(ssl) != TLS1_2_VERSION ||
        SSL_session_reused(ssl) || SSL_get_extms_support(ssl) != 1)
    {
        return false;
    }
    tunnel->session_id[0] = RD_EAP_TYPE_TEAP;
    tunnel->attestation = get_attestation(ssl);
    tunnel->attested_name[0] = '\0';
    if (tunnel->attestation && tunnel->attestation->state == RD_ATTEST_PASSED)
    {
        strlcpy(tunnel->attested_name, tunnel->attestation->terminal->name,
                sizeof(tunnel->attested_name));
    }
    return tunnel->attestation &&
           SSL_get_peer_finished(ssl, tunnel->session_id + 1, sizeof(tunnel->session_id) - 1) ==
               sizeof(tunnel->session_id) - 1 &&
           SSL_export_keying_material(ssl, tunnel->binding, sizeof(tunnel->binding),
                                      RD_ATTEST_EXPORTER_LABEL, strlen(RD_ATTEST_EXPORTER_LABEL),
                                      NULL, 0, 0) == 1 &&
           X509_digest(certificate, EVP_sha256(), tunnel->certificate_sha256, NULL) == 1;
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

bool rd_teap_tunnel_init(void)
{
    int reserved;

    /*
     * FreeRADIUS は、OpenSSL から割り当てを受けずに SSL の番号を使う（tls-h の
     * FR_TLS_EX_INDEX_* の 10〜18 と、SSL_SESSION 用に取った fr_tls_ex_index_certs）。
     * それより後ろの番号になるまで空けて、重ならないようにする。
     */
    do
    {
        reserved = SSL_get_ex_new_index(0, NULL, NULL, NULL, NULL);
    } while (reserved >= 0 && (reserved < FR_TLS_EX_INDEX_HOME || reserved < fr_tls_ex_index_certs));
    attestation_index =
        reserved < 0 ? -1 : SSL_get_ex_new_index(0, NULL, NULL, NULL, free_attestation);
    return attestation_index >= 0;
}
