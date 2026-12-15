/**
 * @file    rd_attest_tlv.h
 * @brief   RDATTEST の TLV（種類 1 バイト、長さ 2 バイト BE、値）の符号化と探索。
 * @details 端末（rd-supplicant の内側 EAP 方式と証拠生成処理）、Verifier（rd-radius）
 *          と FreeRADIUS のモジュール rlm_rd_attest が共有する。OSS のヘッダには依存
 *          しない。形式は rd_attest_proto.h を参照。
 *          入力のバッファは信頼しない前提で、長さを確かめてから読む。
 */
#ifndef RD_ATTEST_TLV_H
#define RD_ATTEST_TLV_H

#include <stddef.h>
#include <stdint.h>

/** TLV を追記する出力先。data の所有者は呼び出し側。 */
struct rd_attest_tlv_buffer
{
    uint8_t *data;   /**< 書き込み先。capacity バイト以上 */
    size_t capacity; /**< data の容量（バイト） */
    size_t used;     /**< 書き込み済みのバイト数（capacity 以下） */
};

/**
 * @brief TLV を 1 つ追記する。
 * @param[in,out] buffer      出力先。NULL 不可。used <= capacity であること。
 * @param[in]     type        TLV の種類（rd_attest_proto.h の RD_ATTEST_TLV_*）。
 * @param[in]     value       値。value_len が 0 なら NULL 可。
 * @param[in]     value_len   値の長さ（バイト）。RD_ATTEST_TLV_VALUE_MAX 以下。
 * @retval 0  成功。used が 3 + value_len 増える。
 * @retval -1 値が長すぎる、または容量不足。buffer は変えない。
 */
int rd_attest_tlv_put(struct rd_attest_tlv_buffer *buffer, uint8_t type, const void *value,
                      size_t value_len);

/**
 * @brief TLV の列から、最初に現れる type の値を探す。
 * @details 長さが残りを超える TLV に出会ったら、列の形式が不正として探索をやめる。
 * @param[in]  tlvs      TLV の列。tlvs_len が 0 なら NULL 可。
 * @param[in]  tlvs_len  列の長さ（バイト）。
 * @param[in]  type      探す種類。
 * @param[out] value_len 見つかった値の長さ。NULL 不可。見つからなければ変えない。
 * @return 値の先頭（tlvs の中を指す）。見つからない、または列が途中で壊れていれば NULL。
 */
const uint8_t *rd_attest_tlv_find(const uint8_t *tlvs, size_t tlvs_len, uint8_t type,
                                  size_t *value_len);

#endif /* RD_ATTEST_TLV_H */
