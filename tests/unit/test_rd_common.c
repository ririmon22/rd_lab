/**
 * @file    test_rd_common.c
 * @brief   src/common/rd_common.c の単体試験（ホスト上で実行する）。
 * @details OSS に依存しない共通処理について、公開 API の観測可能な契約（戻り値、
 *          出力、ファイルの状態、終了コード）を確かめる。プロセスを終了させる
 *          API は fork した子プロセスで呼んで終了コードを確かめる。
 *          root 権限やネットワーク機器は使わない（ループバックだけを使う）。
 *
 *          使い方: make -C tests/unit [COMMON=<rd_common.c のあるディレクトリ>]
 *          失敗した確認は、条件・期待値・実測値を標準エラーに出す。
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "rd_common.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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

/** 文字列の一致を確かめ、不一致なら期待値と実測値を出す（NULL は "(null)"）。 */
#define CHECK_STR(expected, actual)                                                                \
    do                                                                                             \
    {                                                                                              \
        const char *expected_text = (expected);                                                    \
        const char *actual_text = (actual);                                                        \
        checks_run++;                                                                              \
        if (expected_text == NULL || actual_text == NULL ||                                        \
            strcmp(expected_text, actual_text) != 0)                                               \
        {                                                                                          \
            checks_failed++;                                                                       \
            fprintf(stderr, "FAIL %s:%d: %s: expected \"%s\", actual \"%s\"\n", __FILE__,          \
                    __LINE__, #actual, expected_text ? expected_text : "(null)",                   \
                    actual_text ? actual_text : "(null)");                                         \
        }                                                                                          \
    } while (0)

/** 各試験が使う一時ディレクトリ（mkdtemp の短いパス。PATH_MAX より十分小さくし、
 *  これを基にしたパスが切り詰められないようにする）。 */
static char work_dir[64];

/**
 * @brief work_dir の下にファイルを作る。
 * @param[in] name    ファイル名。
 * @param[in] content 内容。
 * @param[in] mode    ファイルのモード。
 * @param[out] path   作ったファイルのパス（PATH_MAX バイト）。
 */
static void write_test_file(const char *name, const char *content, mode_t mode, char *path)
{
    snprintf(path, PATH_MAX, "%s/%s", work_dir, name);

    FILE *file = fopen(path, "w");

    if (file == NULL)
    {
        perror(path);
        exit(1);
    }
    fputs(content, file);
    fclose(file);
    chmod(path, mode);
}

/**
 * @brief 子プロセスで action を実行し、その終了コードを返す。
 * @param[in] action 子プロセスで呼ぶ関数（プロセスを終了させる API を呼ぶ）。
 * @return 子の終了コード。異常終了なら -1。
 */
static int exit_code_of(void (*action)(void))
{
    fflush(NULL);

    pid_t child = fork();

    if (child == 0)
    {
        /* 子の標準エラーは試験の出力に混ぜない。 */
        int null_fd = open("/dev/null", O_WRONLY);

        dup2(null_fd, STDERR_FILENO);
        action();
        _exit(0);
    }

    int status = 0;

    waitpid(child, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/*============================================================================
 * 設定
 *===========================================================================*/

static void get_required_missing(void)
{
    rd_config_get_required("no_such_key");
}

static void get_required_empty(void)
{
    rd_config_get_required("empty");
}

static void get_int_negative(void)
{
    rd_config_get_int("negative", 0);
}

static void get_int_text(void)
{
    rd_config_get_int("not_number", 0);
}

static void get_path_missing(void)
{
    rd_config_get_path("no_such_key", NULL);
}

static void get_path_relative_default(void)
{
    rd_config_get_path("no_such_key", "relative/default");
}

/**
 * @brief 設定ファイルの解釈、起動引数での上書き、型ごとの取得、異常時の終了を確かめる。
 * @note 設定表はプロセスに 1 つなので、設定の試験はこの関数 1 回だけにまとめる。
 */
static void test_config(void)
{
    char config_path[PATH_MAX];
    char working_dir[PATH_MAX];
    char expected[PATH_MAX * 2];

    write_test_file("test.conf",
                    "# comment\n"
                    "\n"
                    "   name = spaced value  \n"
                    "number=42\n"
                    "negative=-1\n"
                    "not_number=12x\n"
                    "empty=\n"
                    "relative_path=sub/file\n"
                    "absolute_path=/etc/hosts\n"
                    "overridden=from_file\n",
                    0600, config_path);

    char override_value[] = "overridden=from_argument";
    char override_path[] = "argument_path=arg/dir";
    char *overrides[] = {override_value, override_path};

    CHECK_INT(0, rd_config_load(config_path, 2, overrides));

    /* キーの前後の空白は除くが、'=' の直後の空白は値の一部として残る。 */
    CHECK_STR(" spaced value", rd_config_get("name ", NULL));
    CHECK(rd_config_get("name", NULL) == NULL);
    CHECK_STR("fallback", rd_config_get("no_such_key", "fallback"));
    CHECK_STR("from_argument", rd_config_get("overridden", NULL));
    CHECK_STR("", rd_config_get("empty", "unused"));
    CHECK_STR("42", rd_config_get_required("number"));

    CHECK_INT(42, rd_config_get_int("number", 7));
    CHECK_INT(7, rd_config_get_int("no_such_key", 7));

    /* 相対パス: ファイルの行はファイルのディレクトリ、起動引数は作業ディレクトリが基準。 */
    snprintf(expected, sizeof(expected), "%s/sub/file", work_dir);
    CHECK_STR(expected, rd_config_get_path("relative_path", NULL));
    CHECK_STR(expected, rd_config_get("relative_path", NULL));
    CHECK(getcwd(working_dir, sizeof(working_dir)) != NULL);
    snprintf(expected, sizeof(expected), "%s/arg/dir", working_dir);
    CHECK_STR(expected, rd_config_get_path("argument_path", NULL));
    CHECK_STR("/etc/hosts", rd_config_get_path("absolute_path", NULL));
    CHECK_STR("/default/path", rd_config_get_path("empty", "/default/path"));
    CHECK_STR("/default/path", rd_config_get_path("no_such_key", "/default/path"));

    /* 異常時はメッセージを出してプロセスを終了する（終了コード 2）。 */
    CHECK_INT(2, exit_code_of(get_required_missing));
    CHECK_INT(2, exit_code_of(get_required_empty));
    CHECK_INT(2, exit_code_of(get_int_negative));
    CHECK_INT(2, exit_code_of(get_int_text));
    CHECK_INT(2, exit_code_of(get_path_missing));
    CHECK_INT(2, exit_code_of(get_path_relative_default));
}

static void load_without_equals(void)
{
    char path[PATH_MAX];

    write_test_file("bad1.conf", "no equals sign\n", 0600, path);
    _exit(rd_config_load(path, 0, NULL) == -1 ? 10 : 11);
}

static void load_empty_key(void)
{
    char path[PATH_MAX];

    write_test_file("bad2.conf", "=value\n", 0600, path);
    _exit(rd_config_load(path, 0, NULL) == -1 ? 10 : 11);
}

static void load_bad_override(void)
{
    char path[PATH_MAX];
    char bad_override[] = "no_equals";
    char *overrides[] = {bad_override};

    write_test_file("ok.conf", "key=value\n", 0600, path);
    _exit(rd_config_load(path, 1, overrides) == -1 ? 10 : 11);
}

static void load_missing_file(void)
{
    _exit(rd_config_load("/nonexistent/rd_lab.conf", 0, NULL) == -1 ? 10 : 11);
}

static void load_too_many_keys(void)
{
    char path[PATH_MAX];
    char content[4096] = "";

    for (int i = 0; i < 65; i++)
    {
        char line[32];

        snprintf(line, sizeof(line), "key%d=v\n", i);
        strcat(content, line);
    }
    write_test_file("many.conf", content, 0600, path);
    _exit(rd_config_load(path, 0, NULL) == -1 ? 10 : 11);
}

/**
 * @brief 形式誤りの設定を拒否することを確かめる（設定表を汚さないよう子プロセスで行う）。
 */
static void test_config_rejects_malformed(void)
{
    CHECK_INT(10, exit_code_of(load_without_equals));
    CHECK_INT(10, exit_code_of(load_empty_key));
    CHECK_INT(10, exit_code_of(load_bad_override));
    CHECK_INT(10, exit_code_of(load_missing_file));
    CHECK_INT(10, exit_code_of(load_too_many_keys));
}

/*============================================================================
 * 秘密
 *===========================================================================*/

/**
 * @brief 秘密ファイルの権限検査、空ファイルの拒否、末尾改行の除去を確かめる。
 */
static void test_read_secret_file(void)
{
    char path[PATH_MAX];
    char buffer[64];

    write_test_file("secret_ok", "abcd\r\n\n", 0600, path);
    CHECK_INT(0, rd_read_secret_file(path, buffer, sizeof(buffer)));
    CHECK_STR("abcd", buffer);

    write_test_file("secret_group", "abcd\n", 0640, path);
    CHECK_INT(-1, rd_read_secret_file(path, buffer, sizeof(buffer)));

    write_test_file("secret_other", "abcd\n", 0604, path);
    CHECK_INT(-1, rd_read_secret_file(path, buffer, sizeof(buffer)));

    write_test_file("secret_empty", "", 0600, path);
    CHECK_INT(-1, rd_read_secret_file(path, buffer, sizeof(buffer)));

    write_test_file("secret_newline", "\n", 0600, path);
    CHECK_INT(-1, rd_read_secret_file(path, buffer, sizeof(buffer)));

    CHECK_INT(-1, rd_read_secret_file("/nonexistent/secret", buffer, sizeof(buffer)));

    /* 容量を超える部分は読まない（容量 - 1 バイトまで）。 */
    char small[4];

    write_test_file("secret_long", "123456\n", 0600, path);
    CHECK_INT(0, rd_read_secret_file(path, small, sizeof(small)));
    CHECK_STR("123", small);
}

/**
 * @brief 消去後に領域がすべて 0 になることを確かめる。
 */
static void test_secure_wipe(void)
{
    unsigned char memory[16];
    int nonzero = 0;

    memset(memory, 0xA5, sizeof(memory));
    rd_secure_wipe(memory, sizeof(memory));
    for (size_t i = 0; i < sizeof(memory); i++)
    {
        nonzero += memory[i] != 0;
    }
    CHECK_INT(0, nonzero);

    /* 長さ 0 なら NULL でもよい（何もしない）。 */
    rd_secure_wipe(NULL, 0);
    memset(memory, 0xA5, sizeof(memory));
    rd_secure_wipe(memory, 0);
    CHECK_INT(0xA5, memory[0]);
}

/**
 * @brief 16 進文字列の判定（長さの範囲、偶数長、文字種）を確かめる。
 */
static void test_is_hex_string(void)
{
    CHECK(rd_is_hex_string("00ff", 2, 64));
    CHECK(rd_is_hex_string("ABcd", 4, 4));
    CHECK(!rd_is_hex_string("abc", 2, 64));   /* 奇数長 */
    CHECK(!rd_is_hex_string("ab", 4, 64));    /* 短すぎる */
    CHECK(!rd_is_hex_string("abcdef", 2, 4)); /* 長すぎる */
    CHECK(!rd_is_hex_string("zz", 2, 64));    /* 16 進でない */
    CHECK(!rd_is_hex_string("", 2, 64));
    CHECK(rd_is_hex_string("", 0, 64));
}

/*============================================================================
 * テンプレートとメモリ上のファイル
 *===========================================================================*/

/**
 * @brief `@NAME@` の置換、変数名の形でない `@` の扱い、未定義の変数の拒否を確かめる。
 */
static void test_render_template_file(void)
{
    char path[PATH_MAX];
    const struct rd_template_var vars[] = {
        {"PORT", "ens4"},
        {"SECRET_1", "s3cret"},
    };

    write_test_file("template_ok",
                    "port=@PORT@ secret=@SECRET_1@\n"
                    "mail=user@example.com @lower@ @@ end@\n"
                    "no newline at end @PORT@",
                    0600, path);

    char *rendered = rd_render_template_file(path, vars, 2);

    CHECK_STR("port=ens4 secret=s3cret\n"
              "mail=user@example.com @lower@ @@ end@\n"
              "no newline at end ens4",
              rendered);
    free(rendered);

    write_test_file("template_unset", "a=@PORT@\nb=@UNKNOWN@\n", 0600, path);
    CHECK(rd_render_template_file(path, vars, 2) == NULL);

    CHECK(rd_render_template_file("/nonexistent/template", vars, 2) == NULL);
}

/**
 * @brief memfd に書いた内容を /proc/self/fd/N のパスで読めることを確かめる。
 */
static void test_create_memfd_file(void)
{
    char proc_path[64];
    char content[64] = "";
    int fd = rd_create_memfd_file("test", "key=value\n", proc_path, sizeof(proc_path));

    CHECK(fd >= 0);

    char expected_path[64];

    snprintf(expected_path, sizeof(expected_path), "/proc/self/fd/%d", fd);
    CHECK_STR(expected_path, proc_path);

    FILE *file = fopen(proc_path, "r");

    CHECK(file != NULL);
    if (file != NULL)
    {
        CHECK(fgets(content, sizeof(content), file) != NULL);
        fclose(file);
    }
    CHECK_STR("key=value\n", content);
    CHECK_INT(FD_CLOEXEC, fcntl(fd, F_GETFD) & FD_CLOEXEC);
    close(fd);
}

/**
 * @brief 途中の階層を含めて 0700 で作ること、既存でも成功することを確かめる。
 */
static void test_make_private_directories(void)
{
    char path[PATH_MAX];
    struct stat status;
    mode_t old_mask = umask(022);

    snprintf(path, sizeof(path), "%s/d1/d2/d3", work_dir);
    CHECK_INT(0, rd_make_private_directories(path));
    CHECK_INT(0, stat(path, &status));
    CHECK_INT(0700, status.st_mode & 0777);
    snprintf(path, sizeof(path), "%s/d1", work_dir);
    CHECK_INT(0, stat(path, &status));
    CHECK_INT(0700, status.st_mode & 0777);
    CHECK_INT(0, rd_make_private_directories(path));

    char too_long[PATH_MAX + 16];

    memset(too_long, 'x', sizeof(too_long) - 1);
    too_long[0] = '/';
    too_long[sizeof(too_long) - 1] = '\0';
    CHECK_INT(-1, rd_make_private_directories(too_long));
    umask(old_mask);
}

/*============================================================================
 * ネットワーク
 *===========================================================================*/

/**
 * @brief ループバックで、経路の送信元とアドレスの有無の判定を確かめる。
 */
static void test_network(void)
{
    char source[64];

    CHECK_INT(0, rd_route_source_address("127.0.0.1", 1812, source, sizeof(source)));
    CHECK_STR("127.0.0.1", source);
    CHECK_INT(-1, rd_route_source_address("not-an-ip", 1812, source, sizeof(source)));

    CHECK_INT(1, rd_interface_has_ipv4("lo", "127.0.0.1"));
    CHECK_INT(1, rd_interface_has_ipv4(NULL, "127.0.0.1"));
    CHECK_INT(0, rd_interface_has_ipv4("lo", "192.0.2.254"));
    CHECK_INT(0, rd_interface_has_ipv4("no-such-if", "127.0.0.1"));
    CHECK_INT(-1, rd_interface_has_ipv4("lo", "999.1.1.1"));
}

/*============================================================================
 * ログ
 *===========================================================================*/

/**
 * @brief rd_monotonic_time_us: 正の値を返し、減らない。10 ms 眠ると 10 ms 以上進む。
 */
static void test_monotonic_time(void)
{
    int64_t first_us = rd_monotonic_time_us();
    int64_t second_us = rd_monotonic_time_us();

    CHECK(first_us > 0);
    CHECK(second_us >= first_us);

    struct timespec pause = {0, 10 * 1000 * 1000};

    nanosleep(&pause, NULL);
    CHECK(rd_monotonic_time_us() - second_us >= 10000);
}

/**
 * @brief 時刻の書式と、rd_log・rd_event の行の形を確かめる。
 * @details 標準出力を一時ファイルに付け替えて、出力された行を読み直す。
 */
static void test_log_format(void)
{
    char wall_time[40];
    char stamp[32];

    rd_format_wall_time(wall_time, sizeof(wall_time));
    CHECK_INT(26, strlen(wall_time));
    CHECK(wall_time[10] == 'T' && wall_time[19] == '.');
    rd_format_file_timestamp(stamp, sizeof(stamp));
    CHECK_INT(15, strlen(stamp));
    CHECK(stamp[8] == 'T');

    char log_dir[PATH_MAX];

    snprintf(log_dir, sizeof(log_dir), "%s/logs", work_dir);
    CHECK_INT(0, rd_log_start_dual(log_dir, "unit"));
    CHECK(strncmp(rd_log_file_path(), log_dir, strlen(log_dir)) == 0);

    rd_log("tag", "value=%d", 5);
    rd_event("tag", "段階", "対象", "結果", "%s", "");
    rd_log_close();

    FILE *file = fopen(rd_log_file_path(), "r");
    char line[256] = "";

    CHECK(file != NULL);
    if (file == NULL)
    {
        return;
    }
    CHECK(fgets(line, sizeof(line), file) != NULL);
    CHECK_STR(" [tag] value=5\n", line + 26);
    CHECK(fgets(line, sizeof(line), file) != NULL);
    CHECK_STR(" [tag] 事象 段階=段階 対象=対象 結果=結果 理由=-\n", line + 26);
    fclose(file);

    struct stat status;

    CHECK_INT(0, stat(rd_log_file_path(), &status));
    CHECK_INT(0600, status.st_mode & 0777);
}

/*============================================================================
 * main
 *===========================================================================*/

int main(void)
{
    snprintf(work_dir, sizeof(work_dir), "/tmp/rd_common_test.XXXXXX");
    if (mkdtemp(work_dir) == NULL)
    {
        perror("mkdtemp");
        return 1;
    }

    test_config();
    test_config_rejects_malformed();
    test_read_secret_file();
    test_secure_wipe();
    test_is_hex_string();
    test_render_template_file();
    test_create_memfd_file();
    test_make_private_directories();
    test_network();
    test_monotonic_time();
    test_log_format();

    char command[PATH_MAX + 16];

    snprintf(command, sizeof(command), "rm -rf %s", work_dir);
    if (system(command) != 0)
    {
        fprintf(stderr, "warning: cannot remove %s\n", work_dir);
    }

    printf("rd_common unit test: %d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
