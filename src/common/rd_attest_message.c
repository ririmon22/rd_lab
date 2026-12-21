/**
 * @file    rd_attest_message.c
 * @brief   RDATTEST のメッセージの組み立てと検査。契約は rd_attest_message.h。
 */
#include "rd_attest_message.h"

#include <string.h>

/** メッセージの識別子（NUL は含めない）。 */
#define MAGIC "RDAT"
#define MAGIC_LENGTH 4

/** ヘッダの中の版と操作の位置。 */
#define VERSION_OFFSET 4
#define OPERATION_OFFSET 5

/** TLV のヘッダ長（種類 1 + 長さ 2）。 */
#define TLV_HEADER_LENGTH 3

/** @brief TLV の長さの欄を読む。 */
static size_t tlv_length(const uint8_t *tlv)
{
    return ((size_t)tlv[1] << 8) | tlv[2];
}

/** @brief ヘッダを書く。 */
void rd_attest_message_begin(struct rd_attest_message *message, enum rd_attest_operation operation)
{
    memcpy(message->data, MAGIC, MAGIC_LENGTH);
    message->data[VERSION_OFFSET] = RD_ATTEST_VERSION;
    message->data[OPERATION_OFFSET] = (uint8_t)operation;
    message->length = RD_ATTEST_HEADER_LENGTH;
}

/** @brief TLV を末尾に足す。 */
bool rd_attest_message_add(struct rd_attest_message *message, enum rd_attest_tlv type,
                           const void *value, size_t length)
{
    const size_t available = sizeof(message->data) - message->length;

    if (available < TLV_HEADER_LENGTH || length > available - TLV_HEADER_LENGTH)
    {
        return false;
    }
    uint8_t *tlv = message->data + message->length;

    tlv[0] = (uint8_t)type;
    tlv[1] = (uint8_t)(length >> 8);
    tlv[2] = (uint8_t)(length & 0xff);
    memcpy(tlv + TLV_HEADER_LENGTH, value, length);
    message->length += TLV_HEADER_LENGTH + length;
    return true;
}

/** @brief ヘッダと TLV の列を検査する。 */
bool rd_attest_message_check(const uint8_t *data, size_t length, enum rd_attest_operation operation)
{
    bool seen[UINT8_MAX + 1] = {false};

    if (length < RD_ATTEST_HEADER_LENGTH || length > RD_ATTEST_MESSAGE_MAX ||
        memcmp(data, MAGIC, MAGIC_LENGTH) != 0 || data[VERSION_OFFSET] != RD_ATTEST_VERSION ||
        data[OPERATION_OFFSET] != operation)
    {
        return false;
    }
    size_t position = RD_ATTEST_HEADER_LENGTH;

    while (position < length)
    {
        const uint8_t *tlv = data + position;

        if (length - position < TLV_HEADER_LENGTH ||
            tlv_length(tlv) > length - position - TLV_HEADER_LENGTH || seen[tlv[0]])
        {
            return false;
        }
        seen[tlv[0]] = true;
        position += TLV_HEADER_LENGTH + tlv_length(tlv);
    }
    return true;
}

/** @brief 種類の一致する TLV を探す。 */
bool rd_attest_message_get(const uint8_t *data, size_t length, enum rd_attest_tlv type,
                           struct rd_attest_value *value)
{
    size_t position = RD_ATTEST_HEADER_LENGTH;

    while (position < length)
    {
        const uint8_t *tlv = data + position;

        if (tlv[0] == type)
        {
            value->data = tlv + TLV_HEADER_LENGTH;
            value->length = tlv_length(tlv);
            return value->length > 0;
        }
        position += TLV_HEADER_LENGTH + tlv_length(tlv);
    }
    return false;
}
