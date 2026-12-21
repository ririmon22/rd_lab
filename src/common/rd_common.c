/**
 * @file    rd_common.c
 * @brief   rd_lab の 3 役割が共有する共通処理の実装。
 * @details 公開 API の契約は rd_common.h に記載する。ここには実装上の理由だけを書く。
 *          内部状態（設定表、ログの出力先、tee スレッド）はプロセスに 1 つずつで、
 *          すべてこのファイルの static 変数が所有する。
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "rd_common.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <libgen.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/*============================================================================
 * Constants
 *===========================================================================*/

/** 設定表に記録できる項目の最大数。 */
#define CONFIG_MAX_ENTRIES 64

/** 設定ファイルの 1 行の最大長（終端を含む）。 */
#define CONFIG_LINE_MAX 1024

/** rd_log の 1 行の最大長（改行と終端を含む）。 */
#define LOG_LINE_MAX 2048

/** rd_event の理由の最大長（終端を含む）。 */
#define EVENT_REASON_MAX 1024

/** tee スレッドが 1 回に読み書きする量。 */
#define TEE_CHUNK_SIZE 4096

/** 秘密を含まない出力（ログ、実行時ディレクトリ）のモード。 */
#define OUTPUT_FILE_MODE 0644
#define OUTPUT_DIRECTORY_MODE 0755

/** テンプレートの変数名に使える文字。 */
#define TEMPLATE_NAME_CHARS "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"

/*============================================================================
 * Private types and state
 *===========================================================================*/

/**
 * 設定表の 1 項目。base_dir は相対パスの基準ディレクトリで、設定ファイルの行なら
 * そのファイルのディレクトリ、起動引数の KEY=VALUE なら作業ディレクトリ。
 */
struct config_entry
{
    char *key;
    char *value;
    char *base_dir;
};

static struct config_entry config_entries[CONFIG_MAX_ENTRIES];
static size_t config_entry_count;

/* ログの出力先。log_file は tee スレッドとメインスレッドが log_lock で排他して使う。 */
static FILE *log_file;
static char log_file_path[PATH_MAX];
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

/* tee 動作の状態（rd_log_start_tee で設定する）。 */
static int tee_data_pipe[2] = {-1, -1};
static int tee_stop_pipe[2] = {-1, -1}; /* rd_log_close が 1 回だけ書き込む */
static pid_t tee_owner_pid;  /* fork した子（組み込み OSS）に tee を止めさせない */
static int terminal_fd = -1; /* 付け替える前の標準出力（端末） */
static pthread_t tee_thread;
static bool tee_running;

/*============================================================================
 * Private functions: 設定
 *===========================================================================*/

/**
 * @brief key の項目を設定表から探す。
 * @param[in] key 項目名。
 * @return 項目。なければ NULL。
 */
static struct config_entry *config_find_entry(const char *key)
{
    for (size_t i = 0; i < config_entry_count; i++)
    {
        if (strcmp(config_entries[i].key, key) == 0)
        {
            return &config_entries[i];
        }
    }
    return NULL;
}

/**
 * @brief 設定表に項目を追加する。既にあれば値と基準ディレクトリを置き換える。
 * @param[in] key        項目名の先頭。NUL 終端でなくてよい。
 * @param[in] key_length key の長さ。
 * @param[in] value      値。既存の項目の値を指していてもよい。
 * @param[in] base_dir   相対パスの基準ディレクトリ。既存の項目の値を指していてもよい。
 * @retval 0  成功。
 * @retval -1 項目数の上限、または置き換え時のメモリ不足（既存の値は変えない）。
 * @note 新規追加時の strdup の失敗は検査していない（既存の挙動。
 *       docs/refactoring-report.md の既存の問題点を参照）。
 */
static int config_set_entry(const char *key, size_t key_length, const char *value,
                            const char *base_dir)
{
    for (size_t i = 0; i < config_entry_count; i++)
    {
        struct config_entry *entry = &config_entries[i];

        if (strlen(entry->key) != key_length || strncmp(entry->key, key, key_length) != 0)
        {
            continue;
        }

        /* value や base_dir が既存の値を指すことがあるので、解放の前に複製する。 */
        char *new_value = strdup(value);
        char *new_base_dir = strdup(base_dir);

        if (new_value == NULL || new_base_dir == NULL)
        {
            free(new_value);
            free(new_base_dir);
            return -1;
        }
        free(entry->value);
        free(entry->base_dir);
        entry->value = new_value;
        entry->base_dir = new_base_dir;
        return 0;
    }

    if (config_entry_count == CONFIG_MAX_ENTRIES)
    {
        return -1;
    }
    config_entries[config_entry_count].key = strndup(key, key_length);
    config_entries[config_entry_count].value = strdup(value);
    config_entries[config_entry_count].base_dir = strdup(base_dir);
    config_entry_count++;
    return 0;
}

/**
 * @brief 設定の 1 行（または起動引数 1 つ）を解釈して設定表へ入れる。
 * @param[in,out] line     解釈する文字列。末尾の空白を NUL で切り詰める。
 * @param[in]     location エラー表示用の位置（`<ファイル>:<行>` など）。
 * @param[in]     base_dir この行の相対パスの基準ディレクトリ。
 * @retval 0  成功、または空行・コメント行。
 * @retval -1 `KEY=VALUE` の形でない、または設定表に入れられない。
 */
static int config_parse_line(char *line, const char *location, const char *base_dir)
{
    char *key = line;

    while (isspace((unsigned char)*key))
    {
        key++;
    }
    if (*key == '\0' || *key == '#')
    {
        return 0;
    }

    char *end = key + strlen(key);

    while (end > key && isspace((unsigned char)end[-1]))
    {
        end--;
        *end = '\0';
    }

    const char *equals = strchr(key, '=');

    if (equals == NULL || equals == key)
    {
        fprintf(stderr, "%s: expected KEY=VALUE\n", location);
        return -1;
    }
    return config_set_entry(key, (size_t)(equals - key), equals + 1, base_dir);
}

/*============================================================================
 * Private functions: ログと出力ディレクトリ
 *===========================================================================*/

/**
 * @brief 現在の実時刻を `YYYY-mm-ddTHH:MM:SS.uuuuuu`（ローカル時刻）で書く。
 * @param[out] buffer      書き込み先。
 * @param[in]  buffer_size buffer の容量（バイト）。27 以上で切り詰めなし。
 */
static void format_wall_time(char *buffer, size_t buffer_size)
{
    struct timeval now;
    struct tm local;
    char seconds_part[32];

    gettimeofday(&now, NULL);
    localtime_r(&now.tv_sec, &local);
    strftime(seconds_part, sizeof(seconds_part), "%Y-%m-%dT%H:%M:%S", &local);
    snprintf(buffer, buffer_size, "%s.%06ld", seconds_part, (long)now.tv_usec);
}

/**
 * @brief 作ったファイル・ディレクトリを、実行元のユーザーが扱えるようにする。
 * @details モードは umask によらず mode にする。sudo での実行なら、sudo が設定する
 *          SUDO_UID と SUDO_GID を所有者にする。
 * @param[in] fd   対象のファイル記述子。
 * @param[in] mode 設定するモード。
 * @retval 0  成功。
 * @retval -1 モードまたは所有者を変えられない（errno を設定する）。
 */
static int set_output_access(int fd, mode_t mode)
{
    const char *sudo_uid = getenv("SUDO_UID");
    const char *sudo_gid = getenv("SUDO_GID");

    if (fchmod(fd, mode) < 0)
    {
        return -1;
    }
    if (geteuid() != 0 || sudo_uid == NULL || sudo_gid == NULL)
    {
        return 0;
    }
    return fchown(fd, (uid_t)strtoul(sudo_uid, NULL, 10), (gid_t)strtoul(sudo_gid, NULL, 10));
}

/**
 * @brief ディレクトリを 1 階層だけ作る。既にあれば何もしない。
 * @param[in] path 作るディレクトリのパス。
 * @retval 0  成功（既に存在する場合を含む）。
 * @retval -1 失敗（errno を設定する）。
 */
static int make_directory(const char *path)
{
    if (mkdir(path, OUTPUT_DIRECTORY_MODE) < 0)
    {
        return errno == EEXIST ? 0 : -1;
    }

    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

    if (fd < 0)
    {
        return -1;
    }

    int result = set_output_access(fd, OUTPUT_DIRECTORY_MODE);

    close(fd);
    return result;
}

/**
 * @brief ログファイルを開き、rd_log の出力先（log_file、log_file_path）にする。
 * @param[in] log_dir  ログのディレクトリ（なければ作る）。
 * @param[in] log_name ファイル名の接頭辞。
 * @retval 0  成功。
 * @retval -1 失敗。原因は標準エラーに出す。
 */
static int start_log_file(const char *log_dir, const char *log_name)
{
    int fd = rd_open_log_file(log_dir, log_name, log_file_path, sizeof(log_file_path));

    if (fd < 0)
    {
        return -1;
    }
    log_file = fdopen(fd, "a");
    if (log_file == NULL)
    {
        close(fd);
        return -1;
    }
    setvbuf(log_file, NULL, _IOLBF, 0);
    return 0;
}

/**
 * @brief data を fd へ全量書く。EINTR は再試行する。
 * @param[in] fd     書き込み先。
 * @param[in] data   書く内容。
 * @param[in] length 書くバイト数。
 * @note 書き込みエラーは無視して戻る（ログの出力先が失われても本来の処理を
 *       止めないため）。
 */
static void write_fully(int fd, const char *data, size_t length)
{
    while (length > 0)
    {
        ssize_t written = write(fd, data, length);

        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return;
        }
        data += written;
        length -= (size_t)written;
    }
}

/**
 * @brief tee のパイプから 1 回分を読み、端末とログファイルへ写す。
 * @retval true  1 バイト以上写した。
 * @retval false EOF、読めるデータがない（非ブロック時）、または読み取りエラー。
 */
static bool tee_forward_chunk(void)
{
    char chunk[TEE_CHUNK_SIZE];
    ssize_t length;

    do
    {
        length = read(tee_data_pipe[0], chunk, sizeof(chunk));
    } while (length < 0 && errno == EINTR);
    if (length <= 0)
    {
        return false;
    }

    write_fully(terminal_fd, chunk, (size_t)length);
    pthread_mutex_lock(&log_lock);
    if (log_file != NULL)
    {
        fwrite(chunk, 1, (size_t)length, log_file);
        fflush(log_file);
    }
    pthread_mutex_unlock(&log_lock);
    return true;
}

/**
 * @brief tee スレッドの本体。パイプの内容を端末とログファイルへ写し続ける。
 * @details EOF か rd_log_close の停止要求で終わる。組み込みライブラリが
 *          書き込み側の複製を持ち続けて EOF が来ないことがあるため、停止要求を
 *          受けたら待たずに、バッファ済みの分だけを吐き出して終わる。
 * @param[in] unused pthread の引数（使わない）。
 * @return 常に NULL。
 */
static void *tee_thread_main(void *unused)
{
    struct pollfd watched[2];

    (void)unused;
    watched[0].fd = tee_data_pipe[0];
    watched[0].events = POLLIN;
    watched[1].fd = tee_stop_pipe[0];
    watched[1].events = POLLIN;
    for (;;)
    {
        if (poll(watched, 2, -1) < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }
        if (watched[1].revents != 0)
        {
            break;
        }
        if (watched[0].revents != 0 && !tee_forward_chunk())
        {
            return NULL; /* EOF */
        }
    }

    fcntl(tee_data_pipe[0], F_SETFL, O_NONBLOCK);
    while (tee_forward_chunk())
    {
        /* 停止要求の時点でパイプにある分を吐き出す。 */
    }
    return NULL;
}

/*============================================================================
 * Private functions: テンプレート
 *===========================================================================*/

/**
 * @brief 名前が name_length 文字の置換変数を探す。
 * @param[in] vars        置換変数の配列。
 * @param[in] var_count   vars の要素数。
 * @param[in] name        変数名の先頭（NUL 終端でなくてよい）。
 * @param[in] name_length 変数名の長さ。
 * @return 見つかった変数。なければ NULL。
 */
static const struct rd_template_var *find_template_var(const struct rd_template_var *vars,
                                                       size_t var_count, const char *name,
                                                       size_t name_length)
{
    for (size_t i = 0; i < var_count; i++)
    {
        if (strlen(vars[i].name) == name_length && strncmp(vars[i].name, name, name_length) == 0)
        {
            return &vars[i];
        }
    }
    return NULL;
}

/**
 * @brief テンプレートの 1 行の `@NAME@` を置換して out へ書く。
 * @param[in] line          テンプレートの 1 行（NUL 終端）。
 * @param[in] template_path エラー表示用のテンプレートのパス。
 * @param[in] vars          置換変数の配列。
 * @param[in] var_count     vars の要素数。
 * @param[in] out           出力先。
 * @retval true  成功。
 * @retval false 未定義の変数名があった（標準エラーに出す）。
 */
static bool render_template_line(const char *line, const char *template_path,
                                 const struct rd_template_var *vars, size_t var_count, FILE *out)
{
    const char *cursor = line;

    while (*cursor != '\0')
    {
        const char *open_at = strchr(cursor, '@');

        if (open_at == NULL)
        {
            fputs(cursor, out);
            break;
        }
        fwrite(cursor, 1, (size_t)(open_at - cursor), out);

        const char *name = open_at + 1;
        const char *close_at = strchr(name, '@');
        size_t name_length = close_at != NULL ? (size_t)(close_at - name) : 0;

        /* 変数名の形でない `@` は、そのまま 1 文字出して続きを調べる。 */
        if (close_at == NULL || name_length == 0 ||
            strspn(name, TEMPLATE_NAME_CHARS) != name_length)
        {
            fputc('@', out);
            cursor = name;
            continue;
        }

        const struct rd_template_var *var = find_template_var(vars, var_count, name, name_length);

        if (var == NULL)
        {
            fprintf(stderr, "%s: unset placeholder %.*s\n", template_path, (int)name_length, name);
            return false;
        }
        fputs(var->value, out);
        cursor = close_at + 1;
    }
    return true;
}

/*============================================================================
 * Public functions: 設定
 *===========================================================================*/

int rd_config_load(const char *config_path, int override_count, char **overrides)
{
    char line[CONFIG_LINE_MAX];
    char location[PATH_MAX + 32];
    char real_path[PATH_MAX];
    char working_dir[PATH_MAX];

    if (realpath(config_path, real_path) == NULL ||
        getcwd(working_dir, sizeof(working_dir)) == NULL)
    {
        fprintf(stderr, "cannot open %s: %s\n", config_path, strerror(errno));
        return -1;
    }

    FILE *file = fopen(real_path, "r");

    if (file == NULL)
    {
        fprintf(stderr, "cannot open %s: %s\n", config_path, strerror(errno));
        return -1;
    }

    /* dirname は real_path を書き換える。以後 real_path は使わない。 */
    const char *file_dir = dirname(real_path);
    int line_number = 0;

    while (fgets(line, sizeof(line), file) != NULL)
    {
        line_number++;
        snprintf(location, sizeof(location), "%s:%d", config_path, line_number);
        if (config_parse_line(line, location, file_dir) < 0)
        {
            fclose(file);
            return -1;
        }
    }
    fclose(file);

    for (int i = 0; i < override_count; i++)
    {
        snprintf(location, sizeof(location), "argument '%s'", overrides[i]);
        if (config_parse_line(overrides[i], location, working_dir) < 0)
        {
            return -1;
        }
    }
    return 0;
}

const char *rd_config_get(const char *key, const char *default_value)
{
    const struct config_entry *entry = config_find_entry(key);

    return entry != NULL ? entry->value : default_value;
}

const char *rd_config_get_required(const char *key)
{
    const char *value = rd_config_get(key, NULL);

    if (value == NULL || *value == '\0')
    {
        fprintf(stderr, "missing configuration key: %s\n", key);
        exit(2);
    }
    return value;
}

int rd_config_get_int(const char *key, int default_value)
{
    const char *text = rd_config_get(key, NULL);

    if (text == NULL)
    {
        return default_value;
    }

    char *end;
    long number = strtol(text, &end, 10);

    if (*text == '\0' || *end != '\0' || number < 0 || number > INT_MAX)
    {
        fprintf(stderr, "invalid number for %s\n", key);
        exit(2);
    }
    return (int)number;
}

const char *rd_config_get_path(const char *key, const char *default_absolute_path)
{
    const struct config_entry *entry = config_find_entry(key);

    if (entry == NULL || entry->value[0] == '\0')
    {
        /* 既定値は呼び出し側が絶対パス（rd_install_path）で渡す。 */
        if (default_absolute_path == NULL || *default_absolute_path == '\0')
        {
            fprintf(stderr, "missing configuration key: %s\n", key);
            exit(2);
        }
        if (default_absolute_path[0] != '/')
        {
            fprintf(stderr, "internal: relative default for %s\n", key);
            exit(2);
        }
        return default_absolute_path;
    }
    if (entry->value[0] == '/')
    {
        return entry->value;
    }

    char absolute_path[PATH_MAX * 2];

    snprintf(absolute_path, sizeof(absolute_path), "%s/%s", entry->base_dir, entry->value);
    if (config_set_entry(key, strlen(key), absolute_path, entry->base_dir) < 0)
    {
        perror("conf_set");
        exit(2);
    }
    return rd_config_get(key, NULL);
}

/*============================================================================
 * Public functions: 配備先ディレクトリ
 *===========================================================================*/

const char *rd_install_path(const char *relative_path)
{
    char executable_path[PATH_MAX];

    if (realpath("/proc/self/exe", executable_path) == NULL)
    {
        perror("realpath /proc/self/exe");
        exit(2);
    }

    /* <prefix>/bin/<実行ファイル> から <prefix> を取り出す（dirname は引数を書き換える）。 */
    const char *prefix = dirname(dirname(executable_path));
    char *path = NULL;

    if (asprintf(&path, "%s/%s", prefix, relative_path) < 0)
    {
        perror("asprintf");
        exit(2);
    }
    return path; /* プロセス終了まで保持する */
}

/*============================================================================
 * Public functions: ネットワーク
 *===========================================================================*/

int rd_interface_has_ipv4(const char *ifname, const char *ipv4_address)
{
    struct in_addr wanted;
    struct ifaddrs *interfaces;

    if (inet_pton(AF_INET, ipv4_address, &wanted) != 1 || getifaddrs(&interfaces) < 0)
    {
        return -1;
    }

    int found = 0;

    for (const struct ifaddrs *entry = interfaces; entry != NULL; entry = entry->ifa_next)
    {
        if (entry->ifa_addr == NULL || entry->ifa_addr->sa_family != AF_INET)
        {
            continue;
        }
        if (ifname != NULL && strcmp(entry->ifa_name, ifname) != 0)
        {
            continue;
        }

        const struct sockaddr_in *address = (const struct sockaddr_in *)entry->ifa_addr;

        if (address->sin_addr.s_addr == wanted.s_addr)
        {
            found = 1;
            break;
        }
    }
    freeifaddrs(interfaces);
    return found;
}

int rd_route_source_address(const char *destination_ip, int destination_port, char *source_ip,
                            size_t source_ip_size)
{
    struct sockaddr_in destination;

    memset(&destination, 0, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = htons((unsigned short)destination_port);
    if (inet_pton(AF_INET, destination_ip, &destination.sin_addr) != 1)
    {
        return -1;
    }

    int sock = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (sock < 0)
    {
        return -1;
    }

    struct sockaddr_in local;
    socklen_t local_length = sizeof(local);
    int result = -1;

    /* UDP の connect は経路を選ぶだけで、パケットは送らない。 */
    if (connect(sock, (struct sockaddr *)&destination, sizeof(destination)) == 0 &&
        getsockname(sock, (struct sockaddr *)&local, &local_length) == 0 &&
        inet_ntop(AF_INET, &local.sin_addr, source_ip, (socklen_t)source_ip_size) != NULL)
    {
        result = 0;
    }
    close(sock);
    return result;
}

/*============================================================================
 * Public functions: ログと出力ディレクトリ
 *===========================================================================*/

int rd_make_directories(const char *path)
{
    char partial[PATH_MAX];

    if (snprintf(partial, sizeof(partial), "%s", path) >= (int)sizeof(partial))
    {
        errno = ENAMETOOLONG;
        return -1;
    }

    /* 先頭から '/' ごとに区切り、途中の階層を順に作る。 */
    for (char *slash = strchr(partial + 1, '/'); slash != NULL; slash = strchr(slash + 1, '/'))
    {
        *slash = '\0';
        if (make_directory(partial) < 0)
        {
            return -1;
        }
        *slash = '/';
    }
    return make_directory(partial);
}

int rd_open_log_file(const char *log_dir, const char *log_name, char *path, size_t path_size)
{
    time_t now = time(NULL);
    struct tm local;
    char stamp[32];

    if (rd_make_directories(log_dir) < 0)
    {
        fprintf(stderr, "cannot create %s: %s\n", log_dir, strerror(errno));
        return -1;
    }
    localtime_r(&now, &local);
    strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%S", &local);
    if (snprintf(path, path_size, "%s/%s-%s.log", log_dir, log_name, stamp) >= (int)path_size)
    {
        fprintf(stderr, "log file path is too long: %s\n", log_dir);
        return -1;
    }

    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, OUTPUT_FILE_MODE);

    if (fd < 0 || set_output_access(fd, OUTPUT_FILE_MODE) < 0)
    {
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
        if (fd >= 0)
        {
            close(fd);
        }
        return -1;
    }
    return fd;
}

int rd_log_start_tee(const char *log_dir, const char *log_name)
{
    if (start_log_file(log_dir, log_name) < 0)
    {
        return -1;
    }
    fflush(stdout);
    fflush(stderr);
    terminal_fd = dup(STDOUT_FILENO);
    if (terminal_fd < 0 || pipe2(tee_data_pipe, O_CLOEXEC) < 0 ||
        pipe2(tee_stop_pipe, O_CLOEXEC) < 0)
    {
        return -1;
    }
    if (dup2(tee_data_pipe[1], STDOUT_FILENO) < 0 || dup2(tee_data_pipe[1], STDERR_FILENO) < 0)
    {
        return -1;
    }
    close(tee_data_pipe[1]);
    tee_data_pipe[1] = -1;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (pthread_create(&tee_thread, NULL, tee_thread_main, NULL) != 0)
    {
        return -1;
    }
    tee_running = true;
    tee_owner_pid = getpid();
    atexit(rd_log_close);
    return 0;
}

int rd_log_start_dual(const char *log_dir, const char *log_name)
{
    if (start_log_file(log_dir, log_name) < 0)
    {
        return -1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    return 0;
}

void rd_log_close(void)
{
    if (tee_running && getpid() != tee_owner_pid)
    {
        return; /* fork した子の exit(): tee は親プロセスのもの */
    }
    if (tee_running)
    {
        fflush(stdout);
        fflush(stderr);
        /* 出力を端末に戻す。スレッドはパイプを吐き出して終わる。 */
        dup2(terminal_fd, STDOUT_FILENO);
        dup2(terminal_fd, STDERR_FILENO);
        write_fully(tee_stop_pipe[1], "x", 1);
        pthread_join(tee_thread, NULL);
        tee_running = false;
        close(tee_data_pipe[0]);
    }
    pthread_mutex_lock(&log_lock);
    if (log_file != NULL)
    {
        fclose(log_file);
        log_file = NULL;
    }
    pthread_mutex_unlock(&log_lock);
}

const char *rd_log_file_path(void)
{
    return log_file_path;
}

void rd_event(const char *tag, const char *stage, const char *target, const char *result,
              const char *reason_format, ...)
{
    char reason[EVENT_REASON_MAX];
    va_list args;

    va_start(args, reason_format);
    vsnprintf(reason, sizeof(reason), reason_format, args);
    va_end(args);
    rd_log(tag, "事象 段階=%s 対象=%s 結果=%s 理由=%s", stage, target, result,
           reason[0] != '\0' ? reason : "-");
}

void rd_log(const char *tag, const char *format, ...)
{
    char line[LOG_LINE_MAX];
    char now[40];
    va_list args;

    format_wall_time(now, sizeof(now));

    int prefix_length = snprintf(line, sizeof(line), "%s [%s] ", now, tag);

    /* 改行 1 文字の余地を残して本文を書く。 */
    va_start(args, format);
    vsnprintf(line + prefix_length, sizeof(line) - (size_t)prefix_length - 1, format, args);
    va_end(args);
    strcat(line, "\n");

    if (tee_running)
    {
        /* stdout は tee: 端末とファイルの両方へ出る。 */
        fputs(line, stdout);
        fflush(stdout);
        return;
    }
    fputs(line, stdout);
    fflush(stdout);
    pthread_mutex_lock(&log_lock);
    if (log_file != NULL)
    {
        fputs(line, log_file);
    }
    pthread_mutex_unlock(&log_lock);
}

/*============================================================================
 * Public functions: 秘密
 *===========================================================================*/

void rd_secure_wipe(void *memory, size_t length)
{
    /* explicit_bzero は memset と同じく NULL を許さないので、長さ 0 は何もしない。 */
    if (length == 0)
    {
        return;
    }
    explicit_bzero(memory, length);
}

int rd_read_secret_file(const char *path, char *buffer, size_t buffer_size)
{
    struct stat file_status;
    int fd = open(path, O_RDONLY | O_CLOEXEC);

    if (fd < 0 || fstat(fd, &file_status) < 0)
    {
        fprintf(stderr, "cannot read secret file %s\n", path);
        if (fd >= 0)
        {
            close(fd);
        }
        return -1;
    }
    if ((file_status.st_mode & (S_IRWXG | S_IRWXO)) != 0)
    {
        fprintf(stderr, "secret file must not be group/world accessible: %s\n", path);
        close(fd);
        return -1;
    }

    ssize_t length = read(fd, buffer, buffer_size - 1);

    close(fd);
    if (length <= 0)
    {
        fprintf(stderr, "empty secret file %s\n", path);
        return -1;
    }
    buffer[length] = '\0';
    while (length > 0 && (buffer[length - 1] == '\n' || buffer[length - 1] == '\r'))
    {
        length--;
        buffer[length] = '\0';
    }
    return length > 0 ? 0 : -1;
}

/*============================================================================
 * Public functions: テンプレート
 *===========================================================================*/

char *rd_render_template_file(const char *template_path, const struct rd_template_var *vars,
                              size_t var_count)
{
    FILE *template_file = fopen(template_path, "r");

    if (template_file == NULL)
    {
        fprintf(stderr, "cannot open template %s\n", template_path);
        return NULL;
    }

    char *rendered = NULL;
    size_t rendered_length = 0;
    FILE *out = open_memstream(&rendered, &rendered_length);
    char *line = NULL;
    size_t line_capacity = 0;
    bool ok = true;

    while (ok && getline(&line, &line_capacity, template_file) >= 0)
    {
        ok = render_template_line(line, template_path, vars, var_count, out);
    }
    free(line);
    fclose(template_file);
    fclose(out);

    if (!ok)
    {
        /* 途中まで展開した内容に秘密が含まれうるので、消去してから捨てる。 */
        rd_secure_wipe(rendered, rendered_length);
        free(rendered);
        return NULL;
    }
    return rendered;
}

int rd_render_template_memfd(const char *template_path, const struct rd_template_var *vars,
                             size_t var_count, char *proc_path, size_t proc_path_size)
{
    char *rendered = rd_render_template_file(template_path, vars, var_count);

    if (rendered == NULL)
    {
        return -1;
    }

    size_t length = strlen(rendered);
    int fd = memfd_create("rd-config", MFD_CLOEXEC);

    if (fd >= 0)
    {
        write_fully(fd, rendered, length);
    }
    rd_secure_wipe(rendered, length);
    free(rendered);
    if (fd < 0)
    {
        return -1;
    }
    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        close(fd);
        return -1;
    }
    snprintf(proc_path, proc_path_size, "/proc/self/fd/%d", fd);
    return fd;
}
