/**
 * @file    verifier.c
 * @brief   rd-radius の Verifier（ダミーアテステーション）。契約は verifier.h。
 * @details 判定の規則（ダミー形式）。上から順に確かめ、最初に満たさないものを理由にする:
 *            1. 証拠の session が、この端末に発行した session と一致する
 *            2. 証拠が期限（attest_timeout 秒）内に届いた（期限切れは監視スレッドが NG にする）
 *            3. 形式が DUMMY
 *            4. nonce の写しが発行した nonce と一致する
 *            5. 計測値が、登録ファイルのこの端末（証明書の CN）の期待値と一致する
 *          すべて満たせば OK。ダミーなので、証拠の署名・TPM・PCR・IMA ログは検証しない。
 *
 *          セッションの表は固定長（SESSION_TABLE_SIZE）で、空きがなければ最も古い
 *          EAP セッションを上書きする。状態はすべて verifier.lock で守る。
 *
 * @note    decisions.log と事象ログの文言は試験スクリプトが照合するため、変更しないこと。
 */
#include "verifier.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#include "rd_attest_proto.h"
#include "rd_attest_tlv.h"
#include "rd_common.h"

/*============================================================================
 * Constants
 *===========================================================================*/

/** 期待値の登録に書ける端末の最大数。 */
#define REGISTRY_MAX_TERMINALS 16

/** 同時に保持する EAP セッション（端末）の最大数。 */
#define SESSION_TABLE_SIZE 64

/** 期限の監視スレッドが表を見る間隔（マイクロ秒）。 */
#define SWEEP_INTERVAL_US 200000

/** 1 秒のマイクロ秒数。 */
#define MICROSECONDS_PER_SECOND INT64_C(1000000)

/** ログに出す nonce の先頭のバイト数（秘密ではないが、全体は出さない）。 */
#define NONCE_HINT_BYTES 8

/** ログに出す計測値・期待値の先頭のバイト数。 */
#define MEASUREMENT_HINT_BYTES 4

/** decisions.log の 1 行の最大長（改行と終端を含む）。 */
#define DECISION_LINE_MAX 2048

/** RFC 3748 の EAP の符号 Response。 */
#define EAP_CODE_RESPONSE 2

/** RFC 3748 の EAP 種別 Identity。 */
#define EAP_TYPE_IDENTITY 1

/** EAP 種別 TEAP（RFC 7170）。 */
#define EAP_TYPE_TEAP 55

/** 事象ログ・通常ログのタグ。 */
#define LOG_TAG "verifier"

/** 事象ログの段階名。 */
#define STAGE_ATTESTATION "アテステーション（ダミー）"

/*============================================================================
 * Private types and state
 *===========================================================================*/

/** 端末ごとのアテステーションの状態。 */
enum attest_state
{
    ATTEST_IDLE = 0,     /**< 未実施（nonce を発行していない） */
    ATTEST_NONCE_ISSUED, /**< nonce を発行し、証拠を待っている */
    ATTEST_PASSED,       /**< 証拠が OK */
    ATTEST_FAILED,       /**< NG（理由は reason） */
};

/**
 * @brief 端末（Calling-Station-Id）ごとの EAP セッション。
 * @details 時刻はすべて単調時計 rd_monotonic_time_us() の値（マイクロ秒、0 は未記録）。
 */
struct attest_session
{
    bool used;
    char calling[40];
    char user_name[64];
    char identity[64];
    char trial[RD_ATTEST_TRIAL_MAX + 1];
    uint8_t session_id[RD_ATTEST_SESSION_LEN];
    uint8_t nonce[RD_ATTEST_NONCE_LEN];
    enum attest_state state;
    bool cert_ok;
    char reason[300];
    char nonce_hint[20];
    int64_t eap_start_us;       /**< 外側の EAP-Response/Identity */
    int64_t teap_start_us;      /**< 最初の外側 EAP-Response/TEAP（ClientHello） */
    int64_t cert_checked_us;    /**< 証明書の認可の判定 */
    int64_t nonce_issued_us;    /**< nonce の発行（期限の起点） */
    int64_t nonce_sent_us;      /**< nonce を載せた Access-Challenge の送信直前 */
    int64_t evidence_rx_us;     /**< 証拠の受信 */
    int64_t verify_start_us;    /**< 照合の開始 */
    int64_t verdict_us;         /**< OK / NG の判定 */
    int64_t final_us;           /**< 外側の最終判定 */
    int64_t peer_generation_us; /**< 端末が申告したダミー証拠の生成時間 */
    bool finalized; /**< 外側の最終判定を記録済み（REJECT 節の重複を避ける） */
};

/** EVIDENCE の TLV 列から取り出した値（ポインタは入力の列の中を指す。なければ NULL）。 */
struct evidence_fields
{
    const uint8_t *session_id;
    size_t session_id_len;
    const uint8_t *format;
    size_t format_len;
    const uint8_t *nonce;
    size_t nonce_len;
    const uint8_t *measurement;
    size_t measurement_len;
    const uint8_t *trial;
    size_t trial_len;
    const uint8_t *generation_us;
    size_t generation_us_len;
};

/** 期待値の登録の 1 件。 */
struct registered_terminal
{
    char name[64];
    uint8_t expected[RD_ATTEST_MEASUREMENT_LEN];
};

/** Verifier の状態（このモジュールだけが持つ）。 */
struct verifier_state
{
    pthread_mutex_t lock;
    struct registered_terminal registry[REGISTRY_MAX_TERMINALS];
    int registry_count;
    char decisions_path[600];
    int timeout_s;
    struct attest_session sessions[SESSION_TABLE_SIZE];
    pthread_t sweeper;
    atomic_bool running; /**< 監視スレッドを続けるか（ロックの外で読む） */
};

static struct verifier_state verifier = {.lock = PTHREAD_MUTEX_INITIALIZER};

/*============================================================================
 * Private functions: 記録
 *===========================================================================*/

/**
 * @brief バイト列の先頭 byte_count バイトを 16 進で書く（ログ用）。
 * @param[out] out      書き込み先。容量が足りない分は書かない。
 * @param[in]  out_size out の容量（バイト）。1 以上。
 * @param[in]  bytes    バイト列。byte_count バイト以上。
 * @param[in]  byte_count 書くバイト数。
 */
static void format_hex(char *out, size_t out_size, const uint8_t *bytes, size_t byte_count)
{
    out[0] = '\0';
    for (size_t i = 0; i < byte_count && 2 * i + 2 < out_size; i++)
    {
        snprintf(out + 2 * i, 3, "%02x", bytes[i]);
    }
}

/**
 * @brief 2 つの単調時計の値の差をミリ秒で返す。
 * @retval -1.0 どちらかが未記録（0）。
 */
static double elapsed_ms(int64_t from_us, int64_t to_us)
{
    return (from_us != 0 && to_us != 0) ? (double)(to_us - from_us) / 1000.0 : -1.0;
}

/**
 * @brief decisions.log に 1 行足す（FreeRADIUS の linelog と同じ行頭の形）。
 * @details 行が DECISION_LINE_MAX を超える場合は切り詰め、改行は必ず付ける。
 *          書き込みの失敗は rd_log に残し、呼び出し側には返さない（判定は変えない）。
 * @param[in] kind    行の種類（authz、attest、attest-timing）。
 * @param[in] session 対象のセッション。
 * @param[in] format  本文の書式。
 */
static void append_decision(const char *kind, const struct attest_session *session,
                            const char *format, ...) __attribute__((format(printf, 3, 4)));

static void append_decision(const char *kind, const struct attest_session *session,
                            const char *format, ...)
{
    char body[DECISION_LINE_MAX];
    char line[DECISION_LINE_MAX];
    char when[32];
    char wall_time[40];
    time_t now = time(NULL);
    struct tm local;
    va_list args;

    localtime_r(&now, &local);
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &local);
    rd_format_wall_time(wall_time, sizeof(wall_time));
    va_start(args, format);
    vsnprintf(body, sizeof(body), format, args);
    va_end(args);
    int written = snprintf(line, sizeof(line), "%s %s user=%s calling=%s 時刻=%s %s\n", when, kind,
                           session->identity[0] ? session->identity : session->user_name,
                           session->calling, wall_time, body);
    if (written < 0)
    {
        return;
    }
    if ((size_t)written >= sizeof(line))
    {
        line[sizeof(line) - 2] = '\n';
    }

    int fd = open(verifier.decisions_path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0)
    {
        return;
    }
    if (write(fd, line, strlen(line)) < 0)
    {
        rd_log(LOG_TAG, "decisions.log write failed: %s", strerror(errno));
    }
    close(fd);
}

/**
 * @brief 事象ログの対象（`<端末名>/<Calling-Station-Id>`）を書く。
 * @return buffer。
 */
static const char *format_event_target(const struct attest_session *session, char *buffer,
                                       size_t buffer_size)
{
    const char *name = session->identity[0]    ? session->identity
                       : session->user_name[0] ? session->user_name
                                               : "-";

    snprintf(buffer, buffer_size, "%s/%s", name, session->calling);
    return buffer;
}

/*============================================================================
 * Private functions: 期待値の登録
 *===========================================================================*/

/**
 * @brief 16 進文字列をちょうど byte_count バイトに変換する。
 * @retval 0  成功。
 * @retval -1 長さが 2 * byte_count でない、または 16 進でない文字がある。
 */
static int parse_hex_bytes(const char *text, uint8_t *out, size_t byte_count)
{
    if (!rd_is_hex_string(text, 2 * byte_count, 2 * byte_count))
    {
        return -1;
    }
    for (size_t i = 0; i < byte_count; i++)
    {
        unsigned int value;

        if (sscanf(text + 2 * i, "%2x", &value) != 1)
        {
            return -1;
        }
        out[i] = (uint8_t)value;
    }
    return 0;
}

/**
 * @brief 期待値の登録ファイルを読む。`#` で始まる行と空白だけの行は飛ばす。
 * @retval 0  1 件以上読めた。
 * @retval -1 読めない、形式不正、件数超過、または 0 件（rd_log に記録）。
 */
static int load_registry(const char *path)
{
    char line[512];
    int line_number = 0;
    FILE *file = fopen(path, "r");

    if (file == NULL)
    {
        rd_log(LOG_TAG, "cannot read attest_registry %s: %s", path, strerror(errno));
        return -1;
    }
    verifier.registry_count = 0;
    while (fgets(line, sizeof(line), file) != NULL)
    {
        char name[64];
        char value[128];

        line_number++;
        if (line[0] == '#' || strspn(line, " \t\r\n") == strlen(line))
        {
            continue;
        }
        struct registered_terminal *entry = &verifier.registry[verifier.registry_count];
        if (verifier.registry_count >= REGISTRY_MAX_TERMINALS ||
            sscanf(line, "%63s %127s", name, value) != 2 ||
            parse_hex_bytes(value, entry->expected, sizeof(entry->expected)) < 0)
        {
            rd_log(LOG_TAG, "%s:%d: expected '<name> <64 hex>'", path, line_number);
            fclose(file);
            return -1;
        }
        snprintf(entry->name, sizeof(entry->name), "%s", name);
        verifier.registry_count++;
    }
    fclose(file);
    return verifier.registry_count > 0 ? 0 : -1;
}

/**
 * @brief 端末名に登録された期待値を返す。
 * @return 期待値（RD_ATTEST_MEASUREMENT_LEN バイト）。未登録なら NULL。
 */
static const uint8_t *find_expected_measurement(const char *name)
{
    for (int i = 0; i < verifier.registry_count; i++)
    {
        if (strcmp(verifier.registry[i].name, name) == 0)
        {
            return verifier.registry[i].expected;
        }
    }
    return NULL;
}

/*============================================================================
 * Private functions: セッション（呼び出し側が verifier.lock を持つ）
 *===========================================================================*/

/**
 * @brief Calling-Station-Id のセッションを探す。
 * @return セッション。なければ NULL。
 */
static struct attest_session *find_session(const char *calling)
{
    for (int i = 0; i < SESSION_TABLE_SIZE; i++)
    {
        struct attest_session *session = &verifier.sessions[i];

        if (session->used && strcmp(session->calling, calling) == 0)
        {
            return session;
        }
    }
    return NULL;
}

/**
 * @brief Calling-Station-Id のセッションを探し、なければ作る。
 * @details 空きがなければ、EAP の開始が最も古いセッションを空にして使う。
 * @return セッション（NULL にはならない）。
 */
static struct attest_session *find_or_create_session(const char *calling)
{
    struct attest_session *existing = find_session(calling);
    if (existing != NULL)
    {
        return existing;
    }

    struct attest_session *slot = NULL;
    struct attest_session *oldest = NULL;
    for (int i = 0; i < SESSION_TABLE_SIZE; i++)
    {
        struct attest_session *session = &verifier.sessions[i];

        if (!session->used && slot == NULL)
        {
            slot = session;
        }
        if (session->used && (oldest == NULL || session->eap_start_us < oldest->eap_start_us))
        {
            oldest = session;
        }
    }
    if (slot == NULL)
    {
        slot = oldest;
    }
    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    snprintf(slot->calling, sizeof(slot->calling), "%s", calling);
    return slot;
}

/**
 * @brief 新しい EAP セッション（外側の EAP-Response/Identity）で計測と状態を初期化する。
 * @param[in,out] session   対象。Calling-Station-Id だけを残す。
 * @param[in]     user_name 外側の User-Name。NULL 可。
 */
static void start_eap_session(struct attest_session *session, const char *user_name)
{
    char calling[sizeof(session->calling)];

    memcpy(calling, session->calling, sizeof(calling));
    memset(session, 0, sizeof(*session));
    session->used = true;
    memcpy(session->calling, calling, sizeof(calling));
    snprintf(session->user_name, sizeof(session->user_name), "%s", user_name ? user_name : "");
    session->eap_start_us = rd_monotonic_time_us();
}

/**
 * @brief セッションを NG にして、decisions.log と事象ログに記録する。
 */
static void mark_failed(struct attest_session *session, const char *reason)
{
    char target[120];

    session->state = ATTEST_FAILED;
    session->verdict_us = rd_monotonic_time_us();
    snprintf(session->reason, sizeof(session->reason), "%s", reason);
    append_decision(
        "attest", session, "事象 段階=アテステーション（ダミー） 結果=NG 理由=%s 試行=%s nonce=%s…",
        reason, session->trial[0] ? session->trial : "未受信（端末の記録とは nonce で対応付け）",
        session->nonce_hint[0] ? session->nonce_hint : "-");
    rd_event(LOG_TAG, STAGE_ATTESTATION, format_event_target(session, target, sizeof(target)), "NG",
             "%s 試行=%s", reason, session->trial[0] ? session->trial : "-");
}

/**
 * @brief 期限の監視スレッド。nonce の発行から期限を過ぎても証拠が届かない端末を NG
 *        （応答なし）にする。
 */
static void *sweep_expired_challenges(void *unused)
{
    (void)unused;
    while (atomic_load(&verifier.running))
    {
        int64_t now_us = rd_monotonic_time_us();
        int64_t timeout_us = (int64_t)verifier.timeout_s * MICROSECONDS_PER_SECOND;

        pthread_mutex_lock(&verifier.lock);
        for (int i = 0; i < SESSION_TABLE_SIZE; i++)
        {
            struct attest_session *session = &verifier.sessions[i];
            char reason[200];

            if (!session->used || session->state != ATTEST_NONCE_ISSUED ||
                now_us - session->nonce_issued_us < timeout_us)
            {
                continue;
            }
            snprintf(reason, sizeof(reason), "応答なし: nonce 送信から %d 秒以内に証拠が届かない",
                     verifier.timeout_s);
            mark_failed(session, reason);
        }
        pthread_mutex_unlock(&verifier.lock);
        usleep(SWEEP_INTERVAL_US);
    }
    return NULL;
}

/*============================================================================
 * Private functions: 証明書の認可と証拠の照合
 *===========================================================================*/

/**
 * @brief 証明書の認可を判定する（baseline の check-eap-tls と同じ規則）。
 * @details CN があり、トンネル内の Identity・外側の User-Name と一致し、登録済みの端末で
 *          あれば許可。
 * @return 理由（静的な文字列）。*allowed に結果を書く。
 */
static const char *authorize_certificate(const struct rd_verifier_cert_info *cert,
                                         const char *identity, const char *outer_user_name,
                                         bool *allowed)
{
    const char *cn = cert->common_name;

    *allowed = cn && cn[0] && identity && outer_user_name && strcmp(cn, identity) == 0 &&
               strcmp(cn, outer_user_name) == 0 && find_expected_measurement(cn) != NULL;
    if (*allowed)
    {
        return "CN が登録済みの端末で、トンネル内の Identity・外側の User-Name と一致";
    }
    if (!cn || !cn[0])
    {
        return "証明書に CN がない";
    }
    if (find_expected_measurement(cn) == NULL)
    {
        return "CN が登録外の端末";
    }
    return "CN と Identity（トンネル内・外側）が不一致";
}

/**
 * @brief 秘密ではないが、比較は長さ一定の時間で行う。
 * @retval true 一致。
 */
static bool bytes_equal_constant_time(const uint8_t *left, const uint8_t *right, size_t length)
{
    uint8_t difference = 0;

    for (size_t i = 0; i < length; i++)
    {
        difference |= left[i] ^ right[i];
    }
    return difference == 0;
}

/**
 * @brief EVIDENCE の TLV 列から各値を探す。
 */
static void parse_evidence(const uint8_t *tlvs, size_t tlvs_len, struct evidence_fields *fields)
{
    memset(fields, 0, sizeof(*fields));
    fields->session_id =
        rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_SESSION, &fields->session_id_len);
    fields->format = rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_FORMAT, &fields->format_len);
    fields->nonce = rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_NONCE, &fields->nonce_len);
    fields->measurement =
        rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_MEASUREMENT, &fields->measurement_len);
    fields->trial = rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_TRIAL, &fields->trial_len);
    fields->generation_us =
        rd_attest_tlv_find(tlvs, tlvs_len, RD_ATTEST_TLV_GEN_US, &fields->generation_us_len);
}

/**
 * @brief 証拠に付いた試行 ID と端末申告の生成時間を、記録用にセッションへ写す。
 * @details 試行 ID は RD_ATTEST_TRIAL_MAX バイト以下のときだけ写す（判定には使わない）。
 */
static void record_evidence_metadata(struct attest_session *session,
                                     const struct evidence_fields *fields)
{
    if (fields->trial && fields->trial_len < sizeof(session->trial))
    {
        memcpy(session->trial, fields->trial, fields->trial_len);
        session->trial[fields->trial_len] = '\0';
    }
    if (fields->generation_us && fields->generation_us_len == RD_ATTEST_GEN_US_LEN)
    {
        const uint8_t *value = fields->generation_us;

        session->peer_generation_us =
            (int64_t)(((uint32_t)value[0] << 24) | ((uint32_t)value[1] << 16) |
                      ((uint32_t)value[2] << 8) | (uint32_t)value[3]);
    }
}

/**
 * @brief 判定の規則を上から順に確かめる。
 * @param[out] reason 判定の理由。
 * @retval true すべて一致。
 */
static bool judge_evidence(const struct attest_session *session,
                           const struct evidence_fields *fields, const uint8_t *expected,
                           char *reason, size_t reason_size)
{
    if (session->state == ATTEST_FAILED)
    {
        snprintf(reason, reason_size, "%s（その後に届いた証拠は使わない）", session->reason);
    }
    else if (session->state != ATTEST_NONCE_ISSUED)
    {
        snprintf(reason, reason_size, "nonce を発行していない状態で証拠が届いた");
    }
    else if (!fields->session_id || fields->session_id_len != RD_ATTEST_SESSION_LEN ||
             !bytes_equal_constant_time(fields->session_id, session->session_id,
                                        RD_ATTEST_SESSION_LEN))
    {
        snprintf(reason, reason_size, "session が発行したものと不一致");
    }
    else if (!fields->format || fields->format_len != 1 || fields->format[0] != RD_ATTEST_FMT_DUMMY)
    {
        snprintf(reason, reason_size, "証拠の形式が未対応（ダミー形式だけ受け付ける）");
    }
    else if (!fields->nonce || fields->nonce_len != RD_ATTEST_NONCE_LEN ||
             !bytes_equal_constant_time(fields->nonce, session->nonce, RD_ATTEST_NONCE_LEN))
    {
        snprintf(reason, reason_size, "nonce 不一致（発行した nonce と証拠の nonce が違う）");
    }
    else if (!fields->measurement || fields->measurement_len != RD_ATTEST_MEASUREMENT_LEN ||
             !expected)
    {
        snprintf(reason, reason_size, "計測値がない、または期待値が未登録");
    }
    else if (!bytes_equal_constant_time(fields->measurement, expected, RD_ATTEST_MEASUREMENT_LEN))
    {
        snprintf(reason, reason_size, "期待値不一致（計測値が登録済みの期待値と違う）");
    }
    else
    {
        snprintf(reason, reason_size, "nonce 一致、計測値が登録済みの期待値と一致");
        return true;
    }
    return false;
}

/**
 * @brief 照合の結果をセッションに反映し、decisions.log と事象ログに記録する。
 */
static void record_evidence_verdict(struct attest_session *session,
                                    const struct evidence_fields *fields, const uint8_t *expected,
                                    bool passed, const char *reason)
{
    static const uint8_t zero_hint[MEASUREMENT_HINT_BYTES];
    char measurement_hex[80];
    char expected_hex[80];
    char target[120];

    format_hex(measurement_hex, sizeof(measurement_hex),
               (fields->measurement && fields->measurement_len >= MEASUREMENT_HINT_BYTES)
                   ? fields->measurement
                   : zero_hint,
               MEASUREMENT_HINT_BYTES);
    format_hex(expected_hex, sizeof(expected_hex), expected ? expected : zero_hint,
               MEASUREMENT_HINT_BYTES);
    if (passed)
    {
        session->state = ATTEST_PASSED;
        session->verdict_us = rd_monotonic_time_us();
        append_decision("attest", session,
                        "事象 段階=アテステーション（ダミー） 結果=OK 理由=%s 試行=%s nonce=%s… "
                        "計測値=%s… 期待値=%s… 検証=%.3f ms nonce送信→証拠受信=%.1f ms",
                        reason, session->trial, session->nonce_hint, measurement_hex, expected_hex,
                        elapsed_ms(session->verify_start_us, session->verdict_us),
                        elapsed_ms(session->nonce_sent_us, session->evidence_rx_us));
        rd_event(LOG_TAG, STAGE_ATTESTATION, format_event_target(session, target, sizeof(target)),
                 "OK", "%s 試行=%s", reason, session->trial);
    }
    else if (session->state != ATTEST_FAILED)
    {
        char detailed[300];

        snprintf(detailed, sizeof(detailed), "%s（計測値=%s… 期待値=%s…）", reason, measurement_hex,
                 expected_hex);
        mark_failed(session, detailed);
    }
    else
    {
        append_decision("attest", session,
                        "事象 段階=アテステーション（ダミー） 結果=NG 理由=%s 試行=%s", reason,
                        session->trial);
    }
}

/**
 * @brief 外側の最終判定の理由を書く。
 * @retval true 証明書認証とアテステーションの両方が OK。
 */
static bool describe_final_state(const struct attest_session *session, char *reason,
                                 size_t reason_size)
{
    bool passed = session->cert_ok && session->state == ATTEST_PASSED;

    if (passed)
    {
        snprintf(reason, reason_size, "証明書認証 OK、ダミーアテステーション OK");
        return true;
    }
    const char *attest_label = session->state == ATTEST_PASSED         ? "OK"
                               : session->state == ATTEST_FAILED       ? "NG"
                               : session->state == ATTEST_NONCE_ISSUED ? "証拠待ち"
                                                                       : "未実施";
    snprintf(reason, reason_size, "証明書認証=%s、ダミーアテステーション=%s%s%s",
             session->cert_ok ? "OK" : "未完了または NG", attest_label,
             session->reason[0] ? "（" : "", session->reason[0] ? session->reason : "");
    if (session->reason[0])
    {
        strncat(reason, "）", reason_size - strlen(reason) - 1);
    }
    return false;
}

/*============================================================================
 * Public functions
 *===========================================================================*/

int rd_verifier_start(const char *registry_path, const char *run_dir, int timeout_s)
{
    snprintf(verifier.decisions_path, sizeof(verifier.decisions_path), "%s/decisions.log", run_dir);
    verifier.timeout_s = timeout_s > 0 ? timeout_s : RD_VERIFIER_DEFAULT_TIMEOUT_S;
    if (load_registry(registry_path) < 0)
    {
        return -1;
    }
    for (int i = 0; i < verifier.registry_count; i++)
    {
        char hint[80];

        format_hex(hint, sizeof(hint), verifier.registry[i].expected, MEASUREMENT_HINT_BYTES);
        rd_log(LOG_TAG, "registered terminal %s expected measurement %s… (DUMMY attestation)",
               verifier.registry[i].name, hint);
    }
    atomic_store(&verifier.running, true);
    if (pthread_create(&verifier.sweeper, NULL, sweep_expired_challenges, NULL) != 0)
    {
        atomic_store(&verifier.running, false);
        return -1;
    }
    rd_event(LOG_TAG, "Verifier 稼働", registry_path, "開始",
             "ダミーアテステーション（TPM・Quote・PCR・IMA は検証しない）。登録端末 %d、証拠の期限 "
             "%d 秒。判定は decisions.log の attest 行",
             verifier.registry_count, verifier.timeout_s);
    return 0;
}

void rd_verifier_stop(void)
{
    if (atomic_exchange(&verifier.running, false))
    {
        pthread_join(verifier.sweeper, NULL);
    }
}

void rd_verifier_on_outer_eap_response(const char *calling, const char *user_name, int eap_code,
                                       int eap_type)
{
    if (calling == NULL || eap_code != EAP_CODE_RESPONSE)
    {
        return;
    }
    pthread_mutex_lock(&verifier.lock);
    if (eap_type == EAP_TYPE_IDENTITY)
    {
        start_eap_session(find_or_create_session(calling), user_name);
    }
    else if (eap_type == EAP_TYPE_TEAP)
    {
        struct attest_session *session = find_or_create_session(calling);

        if (session->eap_start_us == 0)
        {
            start_eap_session(session, user_name);
        }
        if (session->teap_start_us == 0)
        {
            session->teap_start_us = rd_monotonic_time_us();
        }
    }
    pthread_mutex_unlock(&verifier.lock);
}

void rd_verifier_on_outer_challenge(const char *calling)
{
    if (calling == NULL)
    {
        return;
    }
    pthread_mutex_lock(&verifier.lock);
    struct attest_session *session = find_session(calling);
    if (session && session->state == ATTEST_NONCE_ISSUED && session->nonce_sent_us == 0)
    {
        session->nonce_sent_us = rd_monotonic_time_us();
    }
    pthread_mutex_unlock(&verifier.lock);
}

bool rd_verifier_check_final_decision(const char *calling, const char *user_name, bool accept,
                                      char *reason, size_t reason_size)
{
    char target[120];

    pthread_mutex_lock(&verifier.lock);
    struct attest_session *session = calling ? find_session(calling) : NULL;
    if (session == NULL)
    {
        snprintf(reason, reason_size,
                 "この端末の Verifier のセッションがない（アテステーション未実施）");
        pthread_mutex_unlock(&verifier.lock);
        return !accept;
    }
    if (session->finalized && !accept)
    {
        /* 受理を拒否に変えた直後の Post-Auth-Type REJECT。記録済み。 */
        pthread_mutex_unlock(&verifier.lock);
        return true;
    }
    if (!session->user_name[0] && user_name)
    {
        snprintf(session->user_name, sizeof(session->user_name), "%s", user_name);
    }
    bool passed = describe_final_state(session, reason, reason_size);
    session->final_us = rd_monotonic_time_us();
    append_decision(
        "attest-timing", session,
        "事象 段階=計測（RADIUS、単調時計） 結果=%s 理由=試行=%s ms: EAP開始→TEAP開始=%.1f "
        "証明書認証（TEAP開始→内側Identityと認可）=%.1f 認可→nonce送信=%.3f "
        "nonce送信→証拠受信=%.1f 検証=%.3f 判定→最終結果=%.1f EAP開始→最終結果=%.1f "
        "端末申告のダミー証拠生成=%.3f",
        accept ? (passed ? "受理" : "受理を拒否に変更") : "拒否",
        session->trial[0] ? session->trial : "-",
        elapsed_ms(session->eap_start_us, session->teap_start_us),
        elapsed_ms(session->teap_start_us, session->cert_checked_us),
        elapsed_ms(session->cert_checked_us, session->nonce_sent_us),
        elapsed_ms(session->nonce_sent_us, session->evidence_rx_us),
        elapsed_ms(session->verify_start_us, session->verdict_us),
        elapsed_ms(session->verdict_us, session->final_us),
        elapsed_ms(session->eap_start_us, session->final_us),
        (double)session->peer_generation_us / 1000.0);
    rd_event(LOG_TAG, "最終判定の確認", format_event_target(session, target, sizeof(target)),
             accept ? (passed ? "受理" : "拒否に変更") : "拒否", "%s 試行=%s", reason,
             session->trial[0] ? session->trial : "-");
    /* 次の EAP セッションに持ち越さない。 */
    session->finalized = true;
    session->state = ATTEST_IDLE;
    session->cert_ok = false;
    pthread_mutex_unlock(&verifier.lock);
    return !accept || passed;
}

int rd_verifier_issue_challenge(const char *calling, const char *outer_user_name,
                                const char *identity, const struct rd_verifier_cert_info *cert,
                                uint8_t *nonce, size_t nonce_len, uint8_t *session_id, char *reason,
                                size_t reason_size)
{
    char target[120];
    bool allowed;

    if (nonce_len != RD_ATTEST_NONCE_LEN)
    {
        return -1;
    }
    pthread_mutex_lock(&verifier.lock);
    struct attest_session *session = find_or_create_session(calling ? calling : "-");
    if (session->eap_start_us == 0)
    {
        start_eap_session(session, outer_user_name);
    }
    snprintf(session->identity, sizeof(session->identity), "%s", identity ? identity : "");
    const char *authz_reason = authorize_certificate(cert, identity, outer_user_name, &allowed);
    append_decision("authz", session,
                    "事象 段階=認可（証明書の CN、TEAP の外側 TLS） 結果=%s 理由=%s 証明書CN=%s "
                    "発行者=%s 有効期限=%s シリアル=%s 内側Identity=%s 外側User-Name=%s",
                    allowed ? "許可" : "拒否", authz_reason,
                    cert->common_name ? cert->common_name : "", cert->issuer ? cert->issuer : "",
                    cert->expiration ? cert->expiration : "", cert->serial ? cert->serial : "",
                    identity ? identity : "", outer_user_name ? outer_user_name : "");
    session->cert_checked_us = rd_monotonic_time_us();
    if (!allowed)
    {
        session->cert_ok = false;
        snprintf(reason, reason_size, "%s", authz_reason);
        mark_failed(session, "証明書の認可が NG のため、アテステーションを行わない");
        pthread_mutex_unlock(&verifier.lock);
        return -1;
    }
    session->cert_ok = true;
    if (getrandom(session->nonce, sizeof(session->nonce), 0) != (ssize_t)sizeof(session->nonce) ||
        getrandom(session->session_id, sizeof(session->session_id), 0) !=
            (ssize_t)sizeof(session->session_id))
    {
        snprintf(reason, reason_size, "nonce を作れない");
        mark_failed(session, reason);
        pthread_mutex_unlock(&verifier.lock);
        return -1;
    }
    memcpy(nonce, session->nonce, nonce_len);
    memcpy(session_id, session->session_id, sizeof(session->session_id));
    format_hex(session->nonce_hint, sizeof(session->nonce_hint), session->nonce, NONCE_HINT_BYTES);
    session->state = ATTEST_NONCE_ISSUED;
    session->nonce_issued_us = rd_monotonic_time_us();
    rd_event(LOG_TAG, STAGE_ATTESTATION, format_event_target(session, target, sizeof(target)),
             "nonce発行",
             "証明書の認可 OK の後、トンネル内で nonce=%s…（%d バイト）を送る。期限 %d 秒",
             session->nonce_hint, RD_ATTEST_NONCE_LEN, verifier.timeout_s);
    pthread_mutex_unlock(&verifier.lock);
    return 0;
}

bool rd_verifier_verify_evidence(const char *calling, const uint8_t *tlvs, size_t tlvs_len,
                                 char *reason, size_t reason_size)
{
    int64_t received_us = rd_monotonic_time_us();
    struct evidence_fields fields;

    pthread_mutex_lock(&verifier.lock);
    struct attest_session *session = calling ? find_session(calling) : NULL;
    if (session == NULL)
    {
        snprintf(reason, reason_size, "この端末に nonce を発行していない");
        pthread_mutex_unlock(&verifier.lock);
        return false;
    }
    session->evidence_rx_us = received_us;
    session->verify_start_us = rd_monotonic_time_us();
    parse_evidence(tlvs, tlvs_len, &fields);
    record_evidence_metadata(session, &fields);
    const uint8_t *expected = find_expected_measurement(session->identity);
    bool passed = judge_evidence(session, &fields, expected, reason, reason_size);
    record_evidence_verdict(session, &fields, expected, passed, reason);
    pthread_mutex_unlock(&verifier.lock);
    return passed;
}

void rd_verifier_record_failure(const char *calling, const char *reason)
{
    pthread_mutex_lock(&verifier.lock);
    struct attest_session *session = calling ? find_session(calling) : NULL;
    if (session && session->state != ATTEST_FAILED)
    {
        mark_failed(session, reason);
    }
    pthread_mutex_unlock(&verifier.lock);
}
