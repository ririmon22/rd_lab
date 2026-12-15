/**
 * @file    test_rd_attest_tlv.c
 * @brief   src/common/rd_attest_tlv.c の単体試験（ホスト上で実行する）。
 * @details RDATTEST の TLV の符号化（rd_attest_tlv_put）と探索（rd_attest_tlv_find）に
 *          ついて、公開 API の契約（戻り値、出力の内容、失敗時に出力を変えないこと）を
 *          正常・境界・不正入力で確かめる。探索の入力はネットワークから来る信頼しない
 *          バイト列なので、長さの欄が残りを超える列や途中で切れた列を重点的に扱う。
 *
 *          使い方: make -C tests/unit
 *          失敗した確認は、条件・期待値・実測値を標準エラーに出す。
 */
#include "rd_attest_tlv.h"

#include <stdio.h>
#include <string.h>

#include "rd_attest_proto.h"

/*============================================================================
 * 試験の枠組み
 *===========================================================================*/

static int checks_run;
static int checks_failed;

/** 条件が偽なら、位置と条件を記録する。 */
#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run++;                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed++;                                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                   \
        }                                                                                          \
    } while (0)

/** 整数の一致を確かめ、不一致なら期待値と実測値を出す。 */
#define CHECK_INT(expected, actual)                                                                \
    do                                                                                             \
    {                                                                                              \
        long long expected_value = (long long)(expected);                                          \
        long long actual_value = (long long)(actual);                                              \
        checks_run++;                                                                              \
        if (expected_value != actual_value)                                                        \
        {                                                                                          \
            checks_failed++;                                                                       \
            fprintf(stderr, "FAIL %s:%d: %s: expected %lld, actual %lld\n", __FILE__, __LINE__,    \
                    #actual, expected_value, actual_value);                                        \
        }                                                                                          \
    } while (0)

/*============================================================================
 * 試験
 *===========================================================================*/

/**
 * @brief put: 種類・長さ（BE）・値の順に書き、used を進める。長さ 0 の値も書ける。
 */
static void test_put_encodes(void)
{
    uint8_t storage[16];
    struct rd_attest_tlv_buffer buffer = {storage, sizeof(storage), 0};
    const uint8_t value[] = {0xaa, 0xbb};

    memset(storage, 0xee, sizeof(storage));
    CHECK_INT(0, rd_attest_tlv_put(&buffer, RD_ATTEST_TLV_NONCE, value, sizeof(value)));
    CHECK_INT(5, buffer.used);
    const uint8_t expected[] = {RD_ATTEST_TLV_NONCE, 0x00, 0x02, 0xaa, 0xbb};
    CHECK(memcmp(storage, expected, sizeof(expected)) == 0);

    CHECK_INT(0, rd_attest_tlv_put(&buffer, RD_ATTEST_TLV_TRIAL, NULL, 0));
    CHECK_INT(8, buffer.used);
    CHECK(storage[5] == RD_ATTEST_TLV_TRIAL && storage[6] == 0 && storage[7] == 0);
    CHECK(storage[8] == 0xee); /* 書いた範囲の外は変えない */
}

/**
 * @brief put: ちょうど容量いっぱいは成功し、1 バイト超えると失敗して buffer を変えない。
 */
static void test_put_capacity_boundary(void)
{
    uint8_t storage[8];
    struct rd_attest_tlv_buffer buffer = {storage, sizeof(storage), 0};
    const uint8_t value[6] = {1, 2, 3, 4, 5, 6};

    memset(storage, 0, sizeof(storage));
    CHECK_INT(-1, rd_attest_tlv_put(&buffer, 1, value, 6)); /* 3 + 6 = 9 > 8 */
    CHECK_INT(0, buffer.used);
    CHECK(storage[0] == 0);
    CHECK_INT(0, rd_attest_tlv_put(&buffer, 1, value, 5)); /* 3 + 5 = 8 */
    CHECK_INT(8, buffer.used);
    CHECK_INT(-1, rd_attest_tlv_put(&buffer, 1, NULL, 0)); /* 残り 0 にヘッダは入らない */
    CHECK_INT(8, buffer.used);
}

/**
 * @brief put: 長さの欄（16 ビット）を超える値と、used > capacity の不正な状態は拒否する。
 */
static void test_put_rejects_invalid(void)
{
    static uint8_t storage[RD_ATTEST_TLV_VALUE_MAX + 16];
    static const uint8_t value[RD_ATTEST_TLV_VALUE_MAX + 1];
    struct rd_attest_tlv_buffer buffer = {storage, sizeof(storage), 0};

    CHECK_INT(-1, rd_attest_tlv_put(&buffer, 1, value, RD_ATTEST_TLV_VALUE_MAX + 1));
    CHECK_INT(0, buffer.used);
    CHECK_INT(0, rd_attest_tlv_put(&buffer, 1, value, RD_ATTEST_TLV_VALUE_MAX));
    CHECK(storage[1] == 0xff && storage[2] == 0xff);

    struct rd_attest_tlv_buffer broken = {storage, 4, 5};
    CHECK_INT(-1, rd_attest_tlv_put(&broken, 1, NULL, 0));
    CHECK_INT(5, broken.used);
}

/**
 * @brief find: put で作った列から、各種類の最初の値を見つける。ない種類は NULL。
 */
static void test_find_round_trip(void)
{
    uint8_t storage[64];
    struct rd_attest_tlv_buffer buffer = {storage, sizeof(storage), 0};
    const uint8_t session[RD_ATTEST_SESSION_LEN] = {1, 2, 3, 4, 5, 6, 7, 8};
    const uint8_t format = RD_ATTEST_FMT_DUMMY;
    const uint8_t second_format = RD_ATTEST_FMT_TPM2_QUOTE;
    size_t value_len = 999;

    CHECK_INT(0, rd_attest_tlv_put(&buffer, RD_ATTEST_TLV_SESSION, session, sizeof(session)));
    CHECK_INT(0, rd_attest_tlv_put(&buffer, RD_ATTEST_TLV_FORMAT, &format, 1));
    CHECK_INT(0, rd_attest_tlv_put(&buffer, RD_ATTEST_TLV_FORMAT, &second_format, 1));

    const uint8_t *found =
        rd_attest_tlv_find(storage, buffer.used, RD_ATTEST_TLV_SESSION, &value_len);
    CHECK(found == storage + 3);
    CHECK_INT(RD_ATTEST_SESSION_LEN, value_len);

    found = rd_attest_tlv_find(storage, buffer.used, RD_ATTEST_TLV_FORMAT, &value_len);
    CHECK(found != NULL && found[0] == RD_ATTEST_FMT_DUMMY); /* 最初のもの */
    CHECK_INT(1, value_len);

    value_len = 999;
    CHECK(rd_attest_tlv_find(storage, buffer.used, RD_ATTEST_TLV_NONCE, &value_len) == NULL);
    CHECK_INT(999, value_len); /* 見つからなければ変えない */
    CHECK(rd_attest_tlv_find(NULL, 0, RD_ATTEST_TLV_NONCE, &value_len) == NULL);
}

/**
 * @brief find: 不正な列（長さが残りを超える、ヘッダが途中で切れる）では、その先を読まない。
 */
static void test_find_rejects_malformed(void)
{
    size_t value_len = 0;

    /* 長さ 5 と書いてあるが値は 4 バイトしかない */
    const uint8_t overrun[] = {RD_ATTEST_TLV_NONCE, 0x00, 0x05, 1, 2, 3, 4};
    CHECK(rd_attest_tlv_find(overrun, sizeof(overrun), RD_ATTEST_TLV_NONCE, &value_len) == NULL);

    /* 最初の TLV が壊れていれば、後ろに目的の種類があっても探さない */
    const uint8_t broken_then_valid[] = {9, 0xff, 0xff, RD_ATTEST_TLV_FORMAT, 0x00, 0x01, 1};
    CHECK(rd_attest_tlv_find(broken_then_valid, sizeof(broken_then_valid), RD_ATTEST_TLV_FORMAT,
                             &value_len) == NULL);

    /* ヘッダが 3 バイトに満たない残り */
    const uint8_t short_tail[] = {RD_ATTEST_TLV_FORMAT, 0x00, 0x01, 1, RD_ATTEST_TLV_NONCE, 0x00};
    CHECK(rd_attest_tlv_find(short_tail, sizeof(short_tail), RD_ATTEST_TLV_NONCE, &value_len) ==
          NULL);
    CHECK(rd_attest_tlv_find(short_tail, sizeof(short_tail), RD_ATTEST_TLV_FORMAT, &value_len) ==
          short_tail + 3);

    /* 長さがちょうど残りと等しい値は有効（境界） */
    const uint8_t exact[] = {RD_ATTEST_TLV_TRIAL, 0x00, 0x02, 'a', 'b'};
    CHECK(rd_attest_tlv_find(exact, sizeof(exact), RD_ATTEST_TLV_TRIAL, &value_len) == exact + 3);
    CHECK_INT(2, value_len);
    /* 列の長さを 1 短く渡すと不正 */
    CHECK(rd_attest_tlv_find(exact, sizeof(exact) - 1, RD_ATTEST_TLV_TRIAL, &value_len) == NULL);
}

int main(void)
{
    test_put_encodes();
    test_put_capacity_boundary();
    test_put_rejects_invalid();
    test_find_round_trip();
    test_find_rejects_malformed();

    printf("rd_attest_tlv unit test: %d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
