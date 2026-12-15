/**
 * @file    rd_common.h
 * @brief   rd-supplicant、rd-switch、rd-radius が共有する共通処理の公開 API。
 * @details 設定ファイルの読み込み、配備先ディレクトリの解決、IPv4 の経路と
 *          アドレスの確認、ログと試験判定用の事象ログ、秘密ファイルの読み込み
 *          と消去、設定テンプレートの展開、メモリ上の設定ファイルを提供する。
 *          OSS のヘッダには依存しない。各役割の実行ファイルに、その役割の OSS
 *          と同じコンパイルフラグで組み込む。
 *
 *          本モジュールの状態（設定表、ログの出力先）はプロセスに 1 つだけで、
 *          メインスレッドから初期化する前提とする。ログの書き込み（rd_log、
 *          rd_event）だけは、ログ用の tee スレッドと並行して呼んでよい。
 *
 *          秘密の値（秘密鍵、CAK、CKN、RADIUS 共有秘密）をログへ出すことは
 *          本モジュールの責務外であり、呼び出し側が渡さないこととする。
 */
#ifndef RD_COMMON_H
#define RD_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*============================================================================
 * 設定（KEY=VALUE 形式）
 *===========================================================================*/

/**
 * @brief 設定ファイルを読み、起動引数の KEY=VALUE で上書きした設定表を作る。
 * @details 設定ファイルの各行は `key=value`。先頭が `#` の行と空行は無視し、
 *          行の前後の空白は取り除く。値の中の空白はそのまま残す。
 *          各項目には相対パスの基準ディレクトリを記録する（設定ファイルの
 *          行ならそのファイルのディレクトリ、起動引数なら作業ディレクトリ）。
 *          記録できる項目は最大 64。
 * @param[in] config_path    設定ファイルのパス。NULL 不可。
 * @param[in] override_count overrides の要素数。0 以上。
 * @param[in] overrides      `KEY=VALUE` 形式の文字列の配列。override_count が
 *                           0 なら NULL でもよい。
 * @retval 0  成功。
 * @retval -1 ファイルを開けない、形式の誤り、項目数の上限を超えた。
 *            原因は標準エラーに出す。
 * @note 1 プロセスで 1 回だけ呼ぶ。
 */
int rd_config_load(const char *config_path, int override_count, char **overrides);

/**
 * @brief 設定値を返す。
 * @param[in] key           項目名。NULL 不可。
 * @param[in] default_value 未設定のときに返す値。NULL でもよい。
 * @return 設定値（空文字列もありうる）。未設定なら default_value。
 * @note 返すポインタは、同じ項目に rd_config_get_path を呼ぶまで有効。
 */
const char *rd_config_get(const char *key, const char *default_value);

/**
 * @brief 必須の設定値を返す。
 * @param[in] key 項目名。NULL 不可。
 * @return 空でない設定値。
 * @warning 未設定または空なら、標準エラーに出してプロセスを終了する（終了コード 2）。
 */
const char *rd_config_get_required(const char *key);

/**
 * @brief 0 以上の整数の設定値を返す。
 * @param[in] key           項目名。NULL 不可。
 * @param[in] default_value 未設定のときに返す値。
 * @return 設定値（0〜INT_MAX）。未設定なら default_value。
 * @warning 10 進の整数でない、負、INT_MAX を超える場合は、標準エラーに出して
 *          プロセスを終了する（終了コード 2）。
 */
int rd_config_get_int(const char *key, int default_value);

/**
 * @brief パスの設定値を絶対パスで返す。
 * @details 相対パスは、その項目の基準ディレクトリ（rd_config_load を参照）
 *          を前に付けて絶対パスにし、設定表の値を置き換える。
 * @param[in] key                   項目名。NULL 不可。
 * @param[in] default_absolute_path 未設定のときに返す絶対パス（通常は
 *                                  rd_install_path の戻り値）。NULL なら必須項目。
 * @return 絶対パス。
 * @warning 必須項目が未設定、または既定値が相対パスなら、標準エラーに出して
 *          プロセスを終了する（終了コード 2）。
 * @note 同じ項目について以前に rd_config_get で得たポインタは無効になる。
 */
const char *rd_config_get_path(const char *key, const char *default_absolute_path);

/*============================================================================
 * 配備先ディレクトリ
 *===========================================================================*/

/**
 * @brief 配備先の基準ディレクトリ <prefix> を返す。
 * @details 実行ファイルが <prefix>/bin/ にある前提で、/proc/self/exe から求める。
 *          ビルド機のパスやソースツリーには依存しない。
 * @return <prefix> の絶対パス（プロセス終了まで有効）。
 * @warning 実行ファイルのパスを解決できなければプロセスを終了する（終了コード 2）。
 */
const char *rd_install_prefix(void);

/**
 * @brief <prefix> の下のパスを返す。
 * @param[in] relative_path <prefix> からの相対パス。NULL 不可。
 * @return `<prefix>/<relative_path>` の絶対パス（プロセス終了まで有効）。
 * @warning メモリを確保できなければプロセスを終了する（終了コード 2）。
 */
const char *rd_install_path(const char *relative_path);

/*============================================================================
 * ネットワーク（IPv4）
 *===========================================================================*/

/**
 * @brief 宛先へ送るときにカーネルが選ぶ送信元 IPv4 アドレスを求める。
 * @details UDP ソケットを connect して経路を選ばせるだけで、パケットは送らない。
 * @param[in]  destination_ip   宛先の IPv4 アドレス（ドット区切り）。NULL 不可。
 * @param[in]  destination_port 宛先の UDP ポート番号（0〜65535）。
 * @param[out] source_ip        送信元アドレスの書き込み先。失敗時の内容は不定。
 * @param[in]  source_ip_size   source_ip の容量（バイト）。INET_ADDRSTRLEN 以上。
 * @retval 0  成功。
 * @retval -1 アドレスの形式誤り、経路なし、ソケットの失敗。
 */
int rd_route_source_address(const char *destination_ip, int destination_port, char *source_ip,
                            size_t source_ip_size);

/**
 * @brief ネットワークインターフェースに IPv4 アドレスが設定されているかを調べる。
 * @param[in] ifname       インターフェース名。NULL なら全インターフェースを対象にする。
 * @param[in] ipv4_address IPv4 アドレス（ドット区切り）。NULL 不可。
 * @retval 1  設定されている。
 * @retval 0  設定されていない。
 * @retval -1 アドレスの形式誤り、またはインターフェース一覧を取得できない。
 */
int rd_interface_has_ipv4(const char *ifname, const char *ipv4_address);

/*============================================================================
 * ログ
 *===========================================================================*/

/**
 * @brief プロセス全体の標準出力と標準エラーを、端末とログファイルの両方へ送る。
 * @details 標準出力・標準エラーをパイプに付け替え、プロセス内の tee スレッドが
 *          端末と `<log_dir>/<log_name>-<時刻>.log`（モード 0600）へ写す。
 *          組み込んだ OSS の出力も含む。rd-switch と rd-radius が使う。
 *          終了時の後始末（rd_log_close）を atexit に登録する。
 * @param[in] log_dir  ログのディレクトリ。なければモード 0700 で作る。NULL 不可。
 * @param[in] log_name ログファイル名の接頭辞。NULL 不可。
 * @retval 0  成功。
 * @retval -1 ディレクトリ・ファイル・パイプ・スレッドを用意できない。
 * @note rd_log_start_dual とは排他。1 プロセスで 1 回だけ呼ぶ。
 */
int rd_log_start_tee(const char *log_dir, const char *log_name);

/**
 * @brief rd_log の行だけを、端末とログファイルの両方へ出す。
 * @details 対話型の rd-supplicant が使う。OSS のログは OSS 側で別ファイルに出す。
 * @param[in] log_dir  ログのディレクトリ。なければモード 0700 で作る。NULL 不可。
 * @param[in] log_name ログファイル名の接頭辞。NULL 不可。
 * @retval 0  成功。
 * @retval -1 ディレクトリまたはファイルを用意できない。
 * @note rd_log_start_tee とは排他。1 プロセスで 1 回だけ呼ぶ。
 */
int rd_log_start_dual(const char *log_dir, const char *log_name);

/**
 * @brief ログを閉じる。tee 動作中なら出力を端末へ戻し、tee スレッドを止める。
 * @details fork した子プロセスから呼ばれた場合は何もしない（tee は親のもの）。
 *          何度呼んでもよい。
 */
void rd_log_close(void);

/**
 * @brief 現在のログファイルのパスを返す。
 * @return パス。ログを開いていなければ空文字列。
 */
const char *rd_log_file_path(void);

/**
 * @brief `YYYY-mm-ddTHH:MM:SS.uuuuuu [TAG] 本文` の 1 行を出力する。
 * @param[in] tag    出力元を示す短い名前。NULL 不可。
 * @param[in] format printf 形式の書式。NULL 不可。
 * @note 1 行は最大 2047 バイトで、超えた分は切り捨てる。秘密の値を渡さない。
 */
void rd_log(const char *tag, const char *format, ...) __attribute__((format(printf, 2, 3)));

/**
 * @brief 試験判定用の事象ログ（日本語）を 1 行出力する。
 * @details 次の形式で rd_log に渡す。端末・RADIUS・Switch のログを時刻と対象
 *          （端末名・ポート・端末 MAC）で突き合わせられるようにするため。
 *          `<時刻> [TAG] 事象 段階=STAGE 対象=TARGET 結果=RESULT 理由=<書式の展開>`
 * @param[in] tag           出力元を示す短い名前。NULL 不可。
 * @param[in] stage         処理段階。NULL 不可。
 * @param[in] target        対象（例 `A/52:54:00:a0:00:01`）。NULL 不可。
 * @param[in] result        結果。NULL 不可。
 * @param[in] reason_format 理由の printf 形式の書式。展開結果が空なら `-` を出す。
 *                          理由を取得できない場合は観測できた事実を書く。
 * @note 理由は最大 1023 バイトで、超えた分は切り捨てる。秘密の値を渡さない。
 */
void rd_event(const char *tag, const char *stage, const char *target, const char *result,
              const char *reason_format, ...) __attribute__((format(printf, 5, 6)));

/**
 * @brief 現在の実時刻を `YYYY-mm-ddTHH:MM:SS.uuuuuu`（ローカル時刻）で書く。
 * @param[out] buffer      書き込み先。NULL 不可。
 * @param[in]  buffer_size buffer の容量（バイト）。27 以上で切り詰めなし。
 */
void rd_format_wall_time(char *buffer, size_t buffer_size);

/**
 * @brief ファイル名に使う現在時刻を `YYYYmmddTHHMMSS`（ローカル時刻）で書く。
 * @param[out] buffer      書き込み先。NULL 不可。
 * @param[in]  buffer_size buffer の容量（バイト）。16 以上。
 */
void rd_format_file_timestamp(char *buffer, size_t buffer_size);

/**
 * @brief 単調時計（CLOCK_MONOTONIC）の現在値をマイクロ秒で返す。
 * @details 同じ機体の中の経過時間の計測にだけ使う（壁時計の調整の影響を受けない）。
 *          機体をまたぐ対応付けは、事象ログの壁時計の時刻と試行 ID で行う。
 * @return 単調時計の値（マイクロ秒、正）。時計を読めなかった場合は 0
 *         （呼び出し側では 0 を「未計測」として扱う）。
 * @note 計測専用で、動作の判定には使わない。
 */
int64_t rd_monotonic_time_us(void);

/*============================================================================
 * 秘密
 *===========================================================================*/

/**
 * @brief 秘密ファイルを読み、末尾の改行を除いた内容を返す。
 * @details ファイルが group / other から読み書き実行できる場合は読まずに拒否する
 *          （秘密が他の利用者に漏れる設定を運用に使わせないため）。
 * @param[in]  path        秘密ファイルのパス。NULL 不可。
 * @param[out] buffer      内容の書き込み先（NUL 終端）。失敗時の内容は不定。
 *                         使い終わったら rd_secure_wipe で消去すること。
 * @param[in]  buffer_size buffer の容量（バイト）。2 以上。
 *                         超える部分は読まない。
 * @retval 0  成功（空でない内容）。
 * @retval -1 開けない、権限が広すぎる、空。原因は標準エラーに出す（値は出さない）。
 */
int rd_read_secret_file(const char *path, char *buffer, size_t buffer_size);

/**
 * @brief メモリを 0 で消去する。コンパイラの最適化で省かれない方法を使う。
 * @param[out] memory      消去する領域。length が 0 なら NULL でもよい。
 * @param[in]  length      消去するバイト数。
 */
void rd_secure_wipe(void *memory, size_t length);

/**
 * @brief 偶数長の 16 進文字列かを判定する。
 * @param[in] text       判定する文字列。NULL 不可。
 * @param[in] min_length 許す最小の文字数。
 * @param[in] max_length 許す最大の文字数。
 * @retval true  長さが範囲内かつ偶数で、すべて 16 進数字。
 * @retval false それ以外。
 */
bool rd_is_hex_string(const char *text, size_t min_length, size_t max_length);

/*============================================================================
 * テンプレートとメモリ上のファイル
 *===========================================================================*/

/** テンプレートの置換変数。`@name@` を value に置き換える。 */
struct rd_template_var
{
    const char *name;  /**< 変数名（英大文字・数字・`_`）。NULL 不可。 */
    const char *value; /**< 置き換える文字列。NULL 不可。 */
};

/**
 * @brief テンプレートファイルの `@NAME@` を置換した文字列を作る。
 * @details NAME は英大文字・数字・`_` の 1 文字以上。この形でない `@` はそのまま
 *          出力する。vars にない NAME はエラーとする（設定の書き漏らしを起動時に
 *          検出するため）。
 * @param[in] template_path テンプレートのパス。NULL 不可。
 * @param[in] vars          置換変数の配列。var_count が 0 なら NULL でもよい。
 * @param[in] var_count     vars の要素数。
 * @return 展開した文字列（呼び出し側が free する。秘密を含みうるので、解放前に
 *         rd_secure_wipe で消去すること）。失敗時は NULL で、途中結果は消去済み。
 */
char *rd_render_template_file(const char *template_path, const struct rd_template_var *vars,
                              size_t var_count);

/**
 * @brief 内容をメモリ上のファイル（memfd）に書き、パスで開ける形にする。
 * @details パスで設定を受け取る OSS のパーサへ、秘密を含みうる設定をディスクに
 *          書かずに渡すため。fd は close-on-exec。
 * @param[in]  name           memfd の名前（デバッグ用）。NULL 不可。
 * @param[in]  content        書き込む内容（NUL 終端）。NULL 不可。
 * @param[out] proc_path      `/proc/self/fd/N` の書き込み先。NULL 不可。
 * @param[in]  proc_path_size proc_path の容量（バイト）。
 * @return memfd のファイル記述子（呼び出し側が close する）。失敗時は -1。
 */
int rd_create_memfd_file(const char *name, const char *content, char *proc_path,
                         size_t proc_path_size);

/**
 * @brief ディレクトリを途中の階層も含めて作る（`mkdir -p` 相当）。
 * @details 新しく作るディレクトリのモードはすべて 0700。既存のディレクトリの
 *          モードは変えない。
 * @param[in] path 作るディレクトリのパス。NULL 不可。
 * @retval 0  成功（既に存在する場合を含む）。
 * @retval -1 パスが長すぎる、または作成に失敗した（errno を保持）。
 */
int rd_make_private_directories(const char *path);

#endif /* RD_COMMON_H */
