/**
 * @file    test_rd_eap_session.c
 * @brief   rd_eap_session（EAP Session-Id の検査・比較・表示）の単体試験。
 */
#include "rd_eap_session.h"

#include <stdio.h>
#include <string.h>

static int checks_run;
static int checks_failed;

/** 条件を確かめ、不成立なら行番号と式を出す。 */
#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run++;                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed++;                                                                       \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                         \
        }                                                                                          \
    } while (0)

/** @brief 形式の検査: 長さ 65 バイトで、先頭が EAP-TLS の Type のものだけを受け入れる。 */
static void test_set(const uint8_t *valid)
{
    struct rd_eap_session_id session_id = {.length = 1};
    uint8_t other_type[RD_EAP_TLS_SESSION_ID_LENGTH];

    CHECK(rd_eap_session_id_set(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH));
    CHECK(session_id.length == RD_EAP_TLS_SESSION_ID_LENGTH);
    CHECK(memcmp(session_id.value, valid, RD_EAP_TLS_SESSION_ID_LENGTH) == 0);

    /* 拒否したときは、前の値を残さない */
    CHECK(!rd_eap_session_id_set(&session_id, NULL, RD_EAP_TLS_SESSION_ID_LENGTH));
    CHECK(session_id.length == 0);
    CHECK(!rd_eap_session_id_set(&session_id, valid, 0));
    CHECK(!rd_eap_session_id_set(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH - 1));
    CHECK(!rd_eap_session_id_set(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH + 1));
    memcpy(other_type, valid, sizeof(other_type));
    other_type[0] = 0x19; /* PEAP */
    CHECK(!rd_eap_session_id_set(&session_id, other_type, sizeof(other_type)));
    CHECK(session_id.length == 0);
}

/** @brief 比較: 「なし」はどの Session-Id とも一致しない。 */
static void test_equals(const uint8_t *valid)
{
    struct rd_eap_session_id session_id;
    uint8_t other[RD_EAP_TLS_SESSION_ID_LENGTH];

    memcpy(other, valid, sizeof(other));
    other[RD_EAP_TLS_SESSION_ID_LENGTH - 1] ^= 1;
    rd_eap_session_id_set(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH);
    CHECK(rd_eap_session_id_equals(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH));
    CHECK(!rd_eap_session_id_equals(&session_id, other, RD_EAP_TLS_SESSION_ID_LENGTH));
    CHECK(!rd_eap_session_id_equals(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH - 1));
    CHECK(!rd_eap_session_id_equals(&session_id, NULL, RD_EAP_TLS_SESSION_ID_LENGTH));
    session_id.length = 0;
    CHECK(!rd_eap_session_id_equals(&session_id, valid, 0));
    CHECK(!rd_eap_session_id_equals(&session_id, NULL, 0));
}

/** @brief 表示: Type を除いた先頭 4 バイト。 */
static void test_label(const uint8_t *valid)
{
    struct rd_eap_session_id session_id;
    char label[RD_EAP_SESSION_LABEL_SIZE];

    rd_eap_session_id_set(&session_id, valid, RD_EAP_TLS_SESSION_ID_LENGTH);
    rd_eap_session_label(&session_id, label, sizeof(label));
    CHECK(strcmp(label, "01020304") == 0);
    session_id.length = 0;
    rd_eap_session_label(&session_id, label, sizeof(label));
    CHECK(strcmp(label, "-") == 0);
}

int main(void)
{
    uint8_t valid[RD_EAP_TLS_SESSION_ID_LENGTH + 1];

    for (size_t i = 0; i < sizeof(valid); i++)
    {
        valid[i] = (uint8_t)i;
    }
    valid[0] = 0x0d; /* EAP-TLS */
    test_set(valid);
    test_equals(valid);
    test_label(valid);
    printf("rd_eap_session unit test: %d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
