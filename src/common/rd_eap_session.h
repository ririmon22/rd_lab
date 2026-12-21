/**
 * @file    rd_eap_session.h
 * @brief   EAP セッションを EAP Session-Id で見分ける（rd-supplicant と rd-switch で共通）。
 * @details MKA の鍵がどの EAP セッションから導出されたかを追跡するために使う。Session-Id は
 *          鍵の名前（識別子）で、鍵ではない。MSK などの鍵の値は扱わない。
 *
 *          EAP Session-Id は、TLS の legacy_session_id、RADIUS の State、Acct-Session-Id の
 *          どれとも違う。TEAP（TLS 1.2）では Type（0x37）と tls-unique をつないだもの
 *          （RFC 9930 3.8）。tls-unique は最初の Finished の verify_data（12 バイト）。
 */
#ifndef RD_EAP_SESSION_H
#define RD_EAP_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** TEAP の EAP Type。 */
#define RD_EAP_TYPE_TEAP 0x37

/** TEAP（TLS 1.2）の EAP Session-Id の長さ（バイト）。Type 1 + tls-unique 12。 */
#define RD_EAP_SESSION_ID_LENGTH 13

/** TEAP の MSK の長さ（バイト）。RFC 9930 6.4。 */
#define RD_EAP_MSK_LENGTH 64

/** rd_eap_session_label の書き込み先に必要な大きさ（バイト。NUL を含む）。 */
#define RD_EAP_SESSION_LABEL_SIZE 9

/** EAP Session-Id。length が 0 なら「なし」。 */
struct rd_eap_session_id
{
    uint8_t value[RD_EAP_SESSION_ID_LENGTH];
    size_t length;
};

/**
 * @brief TEAP の Session-Id の形式を確かめて写す。
 * @param[out] session_id 写した先。形式が違えば「なし」にする。
 * @param[in]  id         Session-Id（NULL 可）。
 * @param[in]  id_length  id の長さ（バイト）。
 * @retval true  長さが 13 バイトで、先頭が TEAP の Type。
 * @retval false それ以外。
 */
bool rd_eap_session_id_set(struct rd_eap_session_id *session_id, const uint8_t *id,
                           size_t id_length);

/**
 * @brief 記録した Session-Id が id と同じかを判定する。
 * @param[in] session_id 記録した Session-Id。
 * @param[in] id         比べる Session-Id（NULL 可）。
 * @param[in] id_length  id の長さ（バイト）。
 * @retval true 両方があり、同じ。
 */
bool rd_eap_session_id_equals(const struct rd_eap_session_id *session_id, const uint8_t *id,
                              size_t id_length);

/**
 * @brief ログで照合するための短い表示（tls-unique の先頭 4 バイトの 16 進）を作る。
 * @param[in]  session_id Session-Id。
 * @param[out] label      書き込み先。Session-Id がなければ "-"。
 * @param[in]  label_size label の容量。RD_EAP_SESSION_LABEL_SIZE 以上。
 */
void rd_eap_session_label(const struct rd_eap_session_id *session_id, char *label,
                          size_t label_size);

#endif /* RD_EAP_SESSION_H */
