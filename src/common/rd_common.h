/*
 * rd-supplicant、rd-switch、rd-radius が共有する rd_lab の共通関数。
 * OSS のヘッダに依存しない C。各役割の OSS ビルドフラグでコンパイルする。
 */
#ifndef RD_COMMON_H
#define RD_COMMON_H

#include <stddef.h>
#include <stdbool.h>

/* key=value 形式の設定: FILE を読み、argv の KEY=VALUE で上書きする。 */
int rd_conf_load(const char *path, int argc, char **argv);
const char *rd_conf(const char *key, const char *def);
const char *rd_conf_req(const char *key);
int rd_conf_int(const char *key, int def);
/*
 * 設定されたパスの絶対パス。相対パスの基準は、設定ファイルの行ならその
 * ファイルのディレクトリ、起動引数なら作業ディレクトリ。未設定なら DEF
 * （絶対パス。NULL なら必須項目として終了する）。
 */
const char *rd_conf_path(const char *key, const char *def);

/*
 * 配備先の基準ディレクトリ <prefix>（実行ファイルが <prefix>/bin/ にある前提）
 * と、その下のパス。ビルド機のパスやソースツリーには依存しない。
 */
const char *rd_prefix(void);
const char *rd_prefix_path(const char *rel);

/*
 * ネットワーク（IPv4）。rd_route_source: 宛先 DST_IP:PORT へ送るときの送信元
 * アドレスを、カーネルの経路表から得る（パケットは送らない）。
 */
int rd_route_source(const char *dst_ip, int port, char *src, size_t len);
/* IFNAME（NULL なら任意の IF）に IPv4 アドレス IP があれば 1、なければ 0。 */
int rd_if_has_addr(const char *ifname, const char *ip);

/*
 * ログ。rd_log_tee(): プロセス全体の標準出力と標準エラー（OSS の出力を含む）
 * を、プロセス内のスレッドで端末と DIR/NAME-<時刻>.log の両方へ送る。
 * rd_log_dual(): rd_log() の行だけを端末とファイルへ出す（対話型の
 * サプリカントで使う。OSS のログは別ファイルに出る）。
 */
int rd_log_tee(const char *dir, const char *name);
int rd_log_dual(const char *dir, const char *name);
void rd_log_close(void);
const char *rd_log_path(void);
void rd_log(const char *tag, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));
/*
 * 試験判定用の事象ログ（日本語）。1 行で、端末・RADIUS・Switch のログを
 * 時刻と対象（端末名・ポート・端末 MAC）で突き合わせられる形にする:
 *   <時刻> [TAG] 事象 段階=STAGE 対象=TARGET 結果=RESULT 理由=<FMT の展開>
 * 理由を取得できない場合は、観測できた事実を FMT に書く。秘密の値は渡さない。
 */
void rd_event(const char *tag, const char *stage, const char *target,
	      const char *result, const char *fmt, ...)
	__attribute__((format(printf, 5, 6)));
void rd_now(char *buf, size_t len);
/*
 * 単調時計（CLOCK_MONOTONIC）のマイクロ秒。同じ機体の中の経過時間の計測に
 * だけ使う（壁時計の調整の影響を受けない）。機体をまたぐ対応づけは、事象
 * ログの壁時計の時刻と試行 ID で行う。
 */
long long rd_mono_us(void);
void rd_stamp(char *buf, size_t len); /* 形式 YYYYmmddTHHMMSS */

/* 秘密ファイル: 存在し、空でなく、group/world から読めないこと。 */
int rd_read_secret(const char *path, char *buf, size_t len);
void rd_wipe(void *p, size_t len);
bool rd_is_hex(const char *s, size_t min_len, size_t max_len);

/* テンプレート展開: @NAME@ を vars[i].value で置換する。未知の名前はエラー。 */
struct rd_var {
	const char *name;
	const char *value;
};
char *rd_render_file(const char *template_path, const struct rd_var *vars,
		     size_t nvars);

/*
 * パスを要求する OSS パーサへ、秘密を含みうる設定を渡すためのメモリ上の
 * ファイル。fd を返し、PATH には /proc/self/fd/N が入る。
 */
int rd_memfd(const char *name, const char *content, char *path, size_t len);

int rd_mkdir_private(const char *path);

#endif /* RD_COMMON_H */
