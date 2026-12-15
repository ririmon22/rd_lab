/**
 * @file    rd_attest_tlv.c
 * @brief   RDATTEST の TLV の符号化と探索（契約は rd_attest_tlv.h）。
 * @details 以前は Verifier、rlm_rd_attest、端末の内側方式と証拠生成処理がそれぞれ
 *          同じ処理を持っていたものを 1 か所にまとめた。
 */
#include "rd_attest_tlv.h"

#include <string.h>

#include "rd_attest_proto.h"

/*============================================================================
 * Public functions
 *===========================================================================*/

int rd_attest_tlv_put(struct rd_attest_tlv_buffer *buffer, uint8_t type, const void *value,
                      size_t value_len)
{
    if (value_len > RD_ATTEST_TLV_VALUE_MAX || buffer->used > buffer->capacity ||
        RD_ATTEST_TLV_HEADER_LEN + value_len > buffer->capacity - buffer->used)
    {
        return -1;
    }
    uint8_t *out = buffer->data + buffer->used;

    out[0] = type;
    out[1] = (uint8_t)(value_len >> 8);
    out[2] = (uint8_t)(value_len & 0xff);
    if (value_len > 0)
    {
        memcpy(out + RD_ATTEST_TLV_HEADER_LEN, value, value_len);
    }
    buffer->used += RD_ATTEST_TLV_HEADER_LEN + value_len;
    return 0;
}

const uint8_t *rd_attest_tlv_find(const uint8_t *tlvs, size_t tlvs_len, uint8_t type,
                                  size_t *value_len)
{
    const uint8_t *cursor = tlvs;
    size_t remaining = tlvs_len;

    while (remaining >= RD_ATTEST_TLV_HEADER_LEN)
    {
        size_t length = ((size_t)cursor[1] << 8) | cursor[2];

        if (length > remaining - RD_ATTEST_TLV_HEADER_LEN)
        {
            return NULL;
        }
        if (cursor[0] == type)
        {
            *value_len = length;
            return cursor + RD_ATTEST_TLV_HEADER_LEN;
        }
        cursor += RD_ATTEST_TLV_HEADER_LEN + length;
        remaining -= RD_ATTEST_TLV_HEADER_LEN + length;
    }
    return NULL;
}
