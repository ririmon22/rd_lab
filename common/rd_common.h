/*
 * rd_lab common helpers shared by rd-supplicant, rd-switch and rd-radius.
 * Plain C, no OSS headers: compiled with each role's OSS build flags.
 */
#ifndef RD_COMMON_H
#define RD_COMMON_H

#include <stddef.h>
#include <stdbool.h>

/* key=value configuration: FILE, then KEY=VALUE overrides from argv. */
int rd_conf_load(const char *path, int argc, char **argv);
const char *rd_conf(const char *key, const char *def);
const char *rd_conf_req(const char *key);
int rd_conf_int(const char *key, int def);
/* Absolute path of a configured path (relative to the working directory). */
const char *rd_conf_path(const char *key, const char *def);

/*
 * Logging. rd_log_tee(): stdout and stderr of the whole process (including
 * OSS output) go to the terminal and to DIR/NAME-<time>.log via an in-process
 * thread. rd_log_dual(): only rd_log() lines go to terminal and file (used by
 * the interactive supplicant, whose OSS log has its own file).
 */
int rd_log_tee(const char *dir, const char *name);
int rd_log_dual(const char *dir, const char *name);
void rd_log_close(void);
const char *rd_log_path(void);
void rd_log(const char *tag, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));
void rd_now(char *buf, size_t len);
void rd_stamp(char *buf, size_t len); /* YYYYmmddTHHMMSS */

/* Secret file: must exist, be non-empty and not group/world accessible. */
int rd_read_secret(const char *path, char *buf, size_t len);
void rd_wipe(void *p, size_t len);
bool rd_is_hex(const char *s, size_t min_len, size_t max_len);

/* Template rendering: @NAME@ replaced by vars[i].value; unknown = error. */
struct rd_var {
	const char *name;
	const char *value;
};
char *rd_render_file(const char *template_path, const struct rd_var *vars,
		     size_t nvars);

/*
 * In-memory file for handing a configuration (that may contain secrets) to
 * an OSS parser that wants a path. Returns fd; PATH receives /proc/self/fd/N.
 */
int rd_memfd(const char *name, const char *content, char *path, size_t len);

int rd_mkdir_private(const char *path);

#endif /* RD_COMMON_H */
