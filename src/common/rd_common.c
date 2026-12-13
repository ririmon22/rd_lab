/* rd_lab の共通関数。rd_common.h を参照。 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "rd_common.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <libgen.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ifaddrs.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define RD_CONF_MAX 64

/*
 * 設定項目。base は相対パスの基準ディレクトリ: 設定ファイルの行ならその
 * ファイルのディレクトリ、起動引数の KEY=VALUE なら作業ディレクトリ。
 */
static struct
{
    char *key;
    char *value;
    char *base;
} conf[RD_CONF_MAX];
static size_t conf_n;

static int conf_set(const char *key, size_t klen, const char *value, const char *base)
{
    size_t i;

    for (i = 0; i < conf_n; i++)
    {
        if (strlen(conf[i].key) == klen && strncmp(conf[i].key, key, klen) == 0)
        {
            /* value や base が既存の値を指すことがあるので、先に複製する。 */
            char *nv = strdup(value), *nb = strdup(base);

            if (!nv || !nb)
            {
                free(nv);
                free(nb);
                return -1;
            }
            free(conf[i].value);
            free(conf[i].base);
            conf[i].value = nv;
            conf[i].base = nb;
            return 0;
        }
    }
    if (conf_n == RD_CONF_MAX)
    {
        return -1;
    }
    conf[conf_n].key = strndup(key, klen);
    conf[conf_n].value = strdup(value);
    conf[conf_n].base = strdup(base);
    conf_n++;
    return 0;
}

static int conf_line(char *line, const char *where, const char *base)
{
    char *eq, *end, *k = line;

    while (isspace((unsigned char)*k))
    {
        k++;
    }
    if (*k == '\0' || *k == '#')
    {
        return 0;
    }
    end = k + strlen(k);
    while (end > k && isspace((unsigned char)end[-1]))
    {
        *--end = '\0';
    }
    eq = strchr(k, '=');
    if (!eq || eq == k)
    {
        fprintf(stderr, "%s: expected KEY=VALUE\n", where);
        return -1;
    }
    return conf_set(k, (size_t)(eq - k), eq + 1, base);
}

int rd_conf_load(const char *path, int argc, char **argv)
{
    FILE *f;
    char line[1024], where[PATH_MAX + 32], real[PATH_MAX], cwd[PATH_MAX];
    char *file_dir;
    int i, n = 0;

    if (!realpath(path, real) || !getcwd(cwd, sizeof(cwd)))
    {
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }
    f = fopen(real, "r");
    if (!f)
    {
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }
    file_dir = dirname(real); /* real を書き換える。以後 real は使わない */
    while (fgets(line, sizeof(line), f))
    {
        n++;
        snprintf(where, sizeof(where), "%s:%d", path, n);
        if (conf_line(line, where, file_dir) < 0)
        {
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    for (i = 0; i < argc; i++)
    {
        snprintf(where, sizeof(where), "argument '%s'", argv[i]);
        if (conf_line(argv[i], where, cwd) < 0)
        {
            return -1;
        }
    }
    return 0;
}

const char *rd_conf(const char *key, const char *def)
{
    size_t i;

    for (i = 0; i < conf_n; i++)
    {
        if (strcmp(conf[i].key, key) == 0)
        {
            return conf[i].value;
        }
    }
    return def;
}

const char *rd_conf_req(const char *key)
{
    const char *v = rd_conf(key, NULL);

    if (!v || !*v)
    {
        fprintf(stderr, "missing configuration key: %s\n", key);
        exit(2);
    }
    return v;
}

int rd_conf_int(const char *key, int def)
{
    const char *v = rd_conf(key, NULL);
    char *end;
    long n;

    if (!v)
    {
        return def;
    }
    n = strtol(v, &end, 10);
    if (*v == '\0' || *end || n < 0 || n > INT_MAX)
    {
        fprintf(stderr, "invalid number for %s\n", key);
        exit(2);
    }
    return (int)n;
}

const char *rd_conf_path(const char *key, const char *def)
{
    const char *v = NULL, *base = NULL;
    char buf[PATH_MAX * 2];
    size_t i;

    for (i = 0; i < conf_n; i++)
    {
        if (strcmp(conf[i].key, key) == 0)
        {
            v = conf[i].value;
            base = conf[i].base;
            break;
        }
    }
    if (!v || !*v)
    {
        /* 既定値は呼び出し側が絶対パス（rd_prefix_path）で渡す。 */
        if (!def || !*def)
        {
            fprintf(stderr, "missing configuration key: %s\n", key);
            exit(2);
        }
        if (def[0] != '/')
        {
            fprintf(stderr, "internal: relative default for %s\n", key);
            exit(2);
        }
        return def;
    }
    if (v[0] == '/')
    {
        return v;
    }
    snprintf(buf, sizeof(buf), "%s/%s", base, v);
    if (conf_set(key, strlen(key), buf, base) < 0)
    {
        perror("conf_set");
        exit(2);
    }
    return rd_conf(key, NULL);
}

/* ------------------------------------------------------------ 配備先の基準 */

const char *rd_prefix(void)
{
    static char prefix[PATH_MAX];
    char exe[PATH_MAX], *d;

    if (prefix[0])
    {
        return prefix;
    }
    if (!realpath("/proc/self/exe", exe))
    {
        perror("realpath /proc/self/exe");
        exit(2);
    }
    /* <prefix>/bin/<実行ファイル> の <prefix> */
    d = dirname(exe);
    d = dirname(d);
    snprintf(prefix, sizeof(prefix), "%s", d);
    return prefix;
}

const char *rd_prefix_path(const char *rel)
{
    char buf[PATH_MAX * 2];
    char *p;

    snprintf(buf, sizeof(buf), "%s/%s", rd_prefix(), rel);
    p = strdup(buf);
    if (!p)
    {
        perror("strdup");
        exit(2);
    }
    return p; /* プロセス終了まで保持する */
}

/* ------------------------------------------------------------ ログ */

static FILE *log_file;
static char log_path[PATH_MAX];
static int tee_pipe[2] = {-1, -1};
static int tee_stop[2] = {-1, -1}; /* rd_log_close が一度だけ書き込む */
static pid_t tee_pid; /* fork した子（組み込み OSS）に tee を止めさせない */
static int term_fd = -1;
static pthread_t tee_thread;
static bool tee_running;
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

void rd_now(char *buf, size_t len)
{
    struct timeval tv;
    struct tm tm;
    char t[32];

    gettimeofday(&tv, NULL);
    localtime_r(&tv.tv_sec, &tm);
    strftime(t, sizeof(t), "%Y-%m-%dT%H:%M:%S", &tm);
    snprintf(buf, len, "%s.%06ld", t, (long)tv.tv_usec);
}

void rd_stamp(char *buf, size_t len)
{
    time_t now = time(NULL);
    struct tm tm;

    localtime_r(&now, &tm);
    strftime(buf, len, "%Y%m%dT%H%M%S", &tm);
}

/* mkdir -p 相当。作成するディレクトリはすべてモード 0700。 */
int rd_mkdir_private(const char *path)
{
    char buf[PATH_MAX], *p;

    if (snprintf(buf, sizeof(buf), "%s", path) >= (int)sizeof(buf))
    {
        return -1;
    }
    for (p = buf + 1; *p; p++)
    {
        if (*p != '/')
        {
            continue;
        }
        *p = '\0';
        if (mkdir(buf, 0700) < 0 && errno != EEXIST)
        {
            return -1;
        }
        *p = '/';
    }
    if (mkdir(buf, 0700) < 0 && errno != EEXIST)
    {
        return -1;
    }
    return 0;
}

static int open_log(const char *dir, const char *name)
{
    char stamp[32];
    int fd;

    if (rd_mkdir_private(dir) < 0)
    {
        fprintf(stderr, "cannot create %s: %s\n", dir, strerror(errno));
        return -1;
    }
    rd_stamp(stamp, sizeof(stamp));
    snprintf(log_path, sizeof(log_path), "%s/%s-%s.log", dir, name, stamp);
    fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0)
    {
        fprintf(stderr, "cannot open %s: %s\n", log_path, strerror(errno));
        return -1;
    }
    log_file = fdopen(fd, "a");
    if (!log_file)
    {
        return -1;
    }
    setvbuf(log_file, NULL, _IOLBF, 0);
    return 0;
}

static void write_all(int fd, const char *p, size_t n)
{
    while (n > 0)
    {
        ssize_t w = write(fd, p, n);

        if (w < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return;
        }
        p += w;
        n -= (size_t)w;
    }
}

static bool tee_copy(void)
{
    char buf[4096];
    ssize_t n;

    do
    {
        n = read(tee_pipe[0], buf, sizeof(buf));
    } while (n < 0 && errno == EINTR);
    if (n <= 0)
    {
        return false;
    }
    write_all(term_fd, buf, (size_t)n);
    pthread_mutex_lock(&log_lock);
    if (log_file)
    {
        fwrite(buf, 1, (size_t)n, log_file);
        fflush(log_file);
    }
    pthread_mutex_unlock(&log_lock);
    return true;
}

/*
 * パイプの内容を端末とログファイルへ写す。EOF か rd_log_close の要求で終わる。
 * 組み込みライブラリが書き込み側の複製を持ち続けることがあるため、終了時は
 * 待たずにバッファ済みの分だけを吐き出す。
 */
static void *tee_main(void *arg)
{
    struct pollfd pfd[2];

    (void)arg;
    pfd[0].fd = tee_pipe[0];
    pfd[0].events = POLLIN;
    pfd[1].fd = tee_stop[0];
    pfd[1].events = POLLIN;
    for (;;)
    {
        if (poll(pfd, 2, -1) < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }
        if (pfd[1].revents)
        {
            break;
        }
        if (pfd[0].revents && !tee_copy())
        {
            return NULL; /* EOF */
        }
    }
    fcntl(tee_pipe[0], F_SETFL, O_NONBLOCK);
    while (tee_copy())
        ;
    return NULL;
}

int rd_log_tee(const char *dir, const char *name)
{
    if (open_log(dir, name) < 0)
    {
        return -1;
    }
    fflush(stdout);
    fflush(stderr);
    term_fd = dup(STDOUT_FILENO);
    if (term_fd < 0 || pipe2(tee_pipe, O_CLOEXEC) < 0 || pipe2(tee_stop, O_CLOEXEC) < 0)
    {
        return -1;
    }
    if (dup2(tee_pipe[1], STDOUT_FILENO) < 0 || dup2(tee_pipe[1], STDERR_FILENO) < 0)
    {
        return -1;
    }
    close(tee_pipe[1]);
    tee_pipe[1] = -1;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (pthread_create(&tee_thread, NULL, tee_main, NULL) != 0)
    {
        return -1;
    }
    tee_running = true;
    tee_pid = getpid();
    atexit(rd_log_close);
    return 0;
}

int rd_log_dual(const char *dir, const char *name)
{
    if (open_log(dir, name) < 0)
    {
        return -1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    return 0;
}

void rd_log_close(void)
{
    if (tee_running && getpid() != tee_pid)
    {
        return; /* fork した子の exit(): tee は親プロセスのもの */
    }
    if (tee_running)
    {
        fflush(stdout);
        fflush(stderr);
        /* 出力を端末に戻す。スレッドはパイプを吐き出して終わる。 */
        dup2(term_fd, STDOUT_FILENO);
        dup2(term_fd, STDERR_FILENO);
        write_all(tee_stop[1], "x", 1);
        pthread_join(tee_thread, NULL);
        tee_running = false;
        close(tee_pipe[0]);
    }
    pthread_mutex_lock(&log_lock);
    if (log_file)
    {
        fclose(log_file);
        log_file = NULL;
    }
    pthread_mutex_unlock(&log_lock);
}

const char *rd_log_path(void)
{
    return log_path;
}

void rd_event(const char *tag, const char *stage, const char *target, const char *result,
              const char *fmt, ...)
{
    char why[1024];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(why, sizeof(why), fmt, ap);
    va_end(ap);
    rd_log(tag, "事象 段階=%s 対象=%s 結果=%s 理由=%s", stage, target, result, why[0] ? why : "-");
}

void rd_log(const char *tag, const char *fmt, ...)
{
    char line[2048], now[40];
    va_list ap;
    int n;

    rd_now(now, sizeof(now));
    n = snprintf(line, sizeof(line), "%s [%s] ", now, tag);
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof(line) - (size_t)n - 1, fmt, ap);
    va_end(ap);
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
    if (log_file)
    {
        fputs(line, log_file);
    }
    pthread_mutex_unlock(&log_lock);
}

/* ------------------------------------------------------------ ネットワーク */

int rd_if_has_addr(const char *ifname, const char *ip)
{
    struct ifaddrs *list, *a;
    struct in_addr want;
    int found = 0;

    if (inet_pton(AF_INET, ip, &want) != 1 || getifaddrs(&list) < 0)
    {
        return -1;
    }
    for (a = list; a; a = a->ifa_next)
    {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET)
        {
            continue;
        }
        if (ifname && strcmp(a->ifa_name, ifname) != 0)
        {
            continue;
        }
        if (((struct sockaddr_in *)a->ifa_addr)->sin_addr.s_addr == want.s_addr)
        {
            found = 1;
            break;
        }
    }
    freeifaddrs(list);
    return found;
}

int rd_route_source(const char *dst_ip, int port, char *src, size_t len)
{
    struct sockaddr_in d, l;
    socklen_t sl = sizeof(l);
    int s, ret = -1;

    memset(&d, 0, sizeof(d));
    d.sin_family = AF_INET;
    d.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, dst_ip, &d.sin_addr) != 1)
    {
        return -1;
    }
    s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0)
    {
        return -1;
    }
    /* UDP の connect は経路を選ぶだけで、パケットは送らない。 */
    if (connect(s, (struct sockaddr *)&d, sizeof(d)) == 0 &&
        getsockname(s, (struct sockaddr *)&l, &sl) == 0 &&
        inet_ntop(AF_INET, &l.sin_addr, src, (socklen_t)len))
    {
        ret = 0;
    }
    close(s);
    return ret;
}

/* ------------------------------------------------------------ 秘密 */

void rd_wipe(void *p, size_t len)
{
    volatile unsigned char *v = p;

    while (len--)
    {
        *v++ = 0;
    }
}

int rd_read_secret(const char *path, char *buf, size_t len)
{
    struct stat st;
    int fd;
    ssize_t n;

    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &st) < 0)
    {
        fprintf(stderr, "cannot read secret file %s\n", path);
        if (fd >= 0)
        {
            close(fd);
        }
        return -1;
    }
    if (st.st_mode & (S_IRWXG | S_IRWXO))
    {
        fprintf(stderr, "secret file must not be group/world accessible: %s\n", path);
        close(fd);
        return -1;
    }
    n = read(fd, buf, len - 1);
    close(fd);
    if (n <= 0)
    {
        fprintf(stderr, "empty secret file %s\n", path);
        return -1;
    }
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
    {
        buf[--n] = '\0';
    }
    return n > 0 ? 0 : -1;
}

bool rd_is_hex(const char *s, size_t min_len, size_t max_len)
{
    size_t n = strlen(s), i;

    if (n < min_len || n > max_len || n % 2)
    {
        return false;
    }
    for (i = 0; i < n; i++)
    {
        if (!isxdigit((unsigned char)s[i]))
        {
            return false;
        }
    }
    return true;
}

/* ------------------------------------------------------------ テンプレート */

char *rd_render_file(const char *template_path, const struct rd_var *vars, size_t nvars)
{
    FILE *f, *out;
    char *result = NULL, *line = NULL;
    size_t result_len = 0, cap = 0;
    ssize_t n;
    bool ok = true;

    f = fopen(template_path, "r");
    if (!f)
    {
        fprintf(stderr, "cannot open template %s\n", template_path);
        return NULL;
    }
    out = open_memstream(&result, &result_len);
    while (ok && (n = getline(&line, &cap, f)) >= 0)
    {
        char *p = line;

        while (*p)
        {
            char *at = strchr(p, '@'), *end;
            size_t i;

            if (!at)
            {
                fputs(p, out);
                break;
            }
            fwrite(p, 1, (size_t)(at - p), out);
            end = strchr(at + 1, '@');
            if (!end || end == at + 1 ||
                strspn(at + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != (size_t)(end - at - 1))
            {
                fputc('@', out);
                p = at + 1;
                continue;
            }
            for (i = 0; i < nvars; i++)
            {
                if (strlen(vars[i].name) == (size_t)(end - at - 1) &&
                    strncmp(vars[i].name, at + 1, (size_t)(end - at - 1)) == 0)
                {
                    break;
                }
            }
            if (i == nvars)
            {
                fprintf(stderr, "%s: unset placeholder %.*s\n", template_path, (int)(end - at - 1),
                        at + 1);
                ok = false;
                break;
            }
            fputs(vars[i].value, out);
            p = end + 1;
        }
    }
    free(line);
    fclose(f);
    fclose(out);
    if (!ok)
    {
        rd_wipe(result, result_len);
        free(result);
        return NULL;
    }
    return result;
}

int rd_memfd(const char *name, const char *content, char *path, size_t len)
{
    int fd = memfd_create(name, MFD_CLOEXEC);
    size_t n = strlen(content);

    if (fd < 0)
    {
        return -1;
    }
    write_all(fd, content, n);
    if (lseek(fd, 0, SEEK_SET) < 0)
    {
        close(fd);
        return -1;
    }
    snprintf(path, len, "/proc/self/fd/%d", fd);
    return fd;
}
