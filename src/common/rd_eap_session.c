/**
 * @file    rd_eap_session.c
 * @brief   EAP セッションを EAP Session-Id で見分ける。契約は rd_eap_session.h。
 */
#include "rd_eap_session.h"

#include <stdio.h>
#include <string.h>

/** EAP-TLS の EAP Type（RFC 9190 2.3 の Type）。 */
#define EAP_TLS_TYPE 0x0d

/** @brief Session-Id の形式を確かめて写す。 */
bool rd_eap_session_id_set(struct rd_eap_session_id *session_id, const uint8_t *id,
                           size_t id_length)
{
    session_id->length = 0;
    if (id == NULL || id_length != RD_EAP_TLS_SESSION_ID_LENGTH || id[0] != EAP_TLS_TYPE)
    {
        return false;
    }
    memcpy(session_id->value, id, id_length);
    session_id->length = id_length;
    return true;
}

/** @brief 記録した Session-Id が id と同じかを判定する。 */
bool rd_eap_session_id_equals(const struct rd_eap_session_id *session_id, const uint8_t *id,
                              size_t id_length)
{
    return id != NULL && session_id->length != 0 && session_id->length == id_length &&
           memcmp(session_id->value, id, id_length) == 0;
}

/** @brief ログで照合するための短い表示を作る。 */
void rd_eap_session_label(const struct rd_eap_session_id *session_id, char *label,
                          size_t label_size)
{
    if (session_id->length == 0)
    {
        snprintf(label, label_size, "-");
        return;
    }
    snprintf(label, label_size, "%02x%02x%02x%02x", session_id->value[1], session_id->value[2],
             session_id->value[3], session_id->value[4]);
}
