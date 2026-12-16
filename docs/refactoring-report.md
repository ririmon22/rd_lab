# リファクタリング報告（AI_CODING_GUIDELINES.md の適用）

- 対象: main ブランチの自作 C ソース（`src/common/rd_common.{h,c}`、`src/supplicant/main.c`、`src/switch/main.c`、`src/radius/main.c`）
- 変更前: `eca1141`（baseline-v0.2.3）。変更後: `fbacc7a`（コードの最終。本報告はその次のコミット）
- 実施日: 2026-12-13
- 目的: 機能・仕様・セキュリティ特性・通信動作を変えずに、可読性・保守性・変更容易性・テスト容易性を上げる。
- 対象外: 組み込む OSS（wpa_supplicant 2.12、hostapd 2.12.1、FreeRADIUS 3.2.11。リポジトリには含まない）、`feature/tpm-attestation` ブランチ（この報告の 1〜11 章の時点では変更も取り込みもしていない。後で取り込んだ。12 章）、シェル・Python の試験スクリプトと Makefile（理由は 6 章）。

## 1. 変更前の問題点

| 区分 | 問題 | 該当する規則 |
| --- | --- | --- |
| 書式 | Linux カーネル形式（タブ、K&R の波括弧）。1 文の if/for に波括弧がない（clang-tidy で 137 件）。 | FMT-01、FMT-03 |
| 文書化 | ファイル先頭は自由形式のコメントで、関数の Doxygen コメントがない。公開 API の契約（NULL 可否、所有権、失敗時の扱い、プロセスを終了する場合）がヘッダに書かれていない。 | 6.2、6.3、4 章 |
| 命名 | 省略した名前や意味の広い名前: `rd_conf`、`rd_conf_req`、`rd_prefix_path`、`rd_if_has_addr`、`rd_memfd`、`rd_wipe`、`st`、`sw`、`struct port` の `open`・`rad_sent`、`sa_view`、`tick`、`on_msg`、`do_status`、`classify`、`tg`、`s`、`p`、`v` など。 | FMT-04、FMT-05 |
| 抽象度 | `main` が設定・初期化・イベントループ・後始末をすべて持つ（rd-switch 128 行、rd-radius 156 行）。`on_msg` が 5 種類の事象を 1 つの if 連鎖で処理する。`tick` が KaY 起動判定とタイムアウトの記録を入れ子で持つ。 | DES-02、FMT-07 |
| 誤用耐性 | `do_disconnect(bool logoff, …)`、`port_open(p, bool refresh)` のように真偽値で動作を切り替える。サーバー証明書の検証結果を `-1/0/1` の int で持ち、同じ三項演算子を 4 か所で繰り返す。 | 4 章（enum の使用） |
| 定数 | 説明のない値: `22`、`30`、`40` など文字列長の比較、`200000`、`60`、`32`／`64`（CAK の長さ）、`"8"`（group_fwd_mask）、`0x80`（HUP）、`1812`。 | FMT-06 |
| 不要なコード | rd-switch の `build_ruleset` に、使っていない `lease[16]` と `snprintf`。 | — |
| 試験 | 自作コードの単体試験がない（結合試験は netns と QEMU 4 台）。 | TST-01、TST-02 |
| 静的解析 | clang-tidy 150 件（波括弧 137、if 条件中の代入 4、多段ポインタの暗黙変換 6、strcat 1、dead store 1、atoi 1）、cppcheck 3 件（const にできるポインタ）。gcc の追加警告（`-Wextra -Wshadow -Wconversion` など）は 0 件。 | 9 章 |

## 2. 変更内容

レビューしやすいように、次の単位でコミットした。

| コミット | 内容 | 動作への影響の確認 |
| --- | --- | --- |
| `f68b730` | `AI_CODING_GUIDELINES.md`、`CLAUDE.md`、`.clang-format`（規約 9 章の案そのまま）を追加 | — |
| `bba203a` | 5 ファイルを clang-format（`InsertBraces` 付き）で整形するだけ。識別子・コメント・処理は変えない | 6 つの自作オブジェクトを元のコンパイル行で作り直し、`objdump -dr`（命令と再配置）が `eca1141` と一致 |
| `9b208a2` | rd_common の公開名の変更、ヘッダへの契約の記載、内部の整理。3 つの `main.c` は呼び出し名の置き換えだけ。単体試験 `tests/unit/` の追加 | 3 つの `main.o` の `.text` と文字列が一致。rd_common は単体試験 82 項目を新旧両方で実行 |
| `9525787` | rd-supplicant の構造・命名・コメント | 文字列リテラルの集合が一致。netns・QEMU の試験 |
| `218964b` | rd-switch の構造・命名・コメント | 同上（未使用バッファの `"%d"` を除く） |
| `ebfa977` | rd-radius の構造・命名・コメント | 同上（デバッグ用の `__FILE__:__LINE__` を除く） |
| `0e0dd33` | 詳細設計書（`docs/detailed-design.md`）の関数名・構造体名を新しい名前に合わせる | — |
| `fbacc7a` | `rd_secure_wipe` で長さ 0 のときは何もしない（ヘッダの契約「長さ 0 なら NULL 可」を、旧実装と同じく満たすため。`explicit_bzero` は NULL を許さない）。単体試験に 1 項目追加 | 単体試験 83 項目を新旧両方で実行 |
| 本報告 | `docs/refactoring-report.md` | — |

各ファイルの構成は 6.1 の順（ファイルヘッダ → インクルード → Constants → Private types and state → Private functions → Public functions）にそろえ、区切りコメントを入れた。

行数（コメントを含む）: rd_common.h 83→297、rd_common.c 654→958、supplicant 808→1422、switch 697→1208、radius 216→399。増えた分の大半は Doxygen コメントと、1 行 100 桁・1 文ごとの波括弧による。

## 3. 主な名前の変更

### 3.1 rd_common の公開 API

| 変更前 | 変更後 | 理由 |
| --- | --- | --- |
| `rd_conf_load` | `rd_config_load` | 省略をやめる |
| `rd_conf` | `rd_config_get` | 「取得」であることを示す |
| `rd_conf_req` | `rd_config_get_required` | 必須であることを示す（未設定ならプロセスを終了する） |
| `rd_conf_int` | `rd_config_get_int` | 同上 |
| `rd_conf_path` | `rd_config_get_path` | 同上 |
| `rd_prefix` | `rd_install_prefix` | 何の prefix かを示す |
| `rd_prefix_path` | `rd_install_path` | 同上 |
| `rd_route_source` | `rd_route_source_address` | 戻すものがアドレスであることを示す |
| `rd_if_has_addr` | `rd_interface_has_ipv4` | IPv4 だけを扱うことを示す |
| `rd_log_tee`、`rd_log_dual` | `rd_log_start_tee`、`rd_log_start_dual` | 開始の操作であることを示す |
| `rd_log_path` | `rd_log_file_path` | 何のパスかを示す |
| `rd_now`、`rd_stamp` | `rd_format_wall_time`、`rd_format_file_timestamp` | 書式化であることと用途を示す（実時刻であることも） |
| `rd_read_secret` | `rd_read_secret_file` | ファイルから読むことを示す |
| `rd_wipe` | `rd_secure_wipe` | 最適化で省かれない消去であることを示す |
| `rd_is_hex` | `rd_is_hex_string` | 対象を示す |
| `struct rd_var` | `struct rd_template_var` | 用途を示す |
| `rd_render_file` | `rd_render_template_file` | 同上 |
| `rd_memfd` | `rd_create_memfd_file` | 作成の操作であることを示す |
| `rd_mkdir_private` | `rd_make_private_directories` | 途中の階層も作ることを示す |

引数名も意味の分かる名前にした（例: `def` → `default_value`、`argc/argv` → `override_count/overrides`、`buf/len` → `buffer/buffer_size`、`dst_ip/port/src/len` → `destination_ip/destination_port/source_ip/source_ip_size`、`p` → `memory`）。

rd_common の内部: `conf[]`/`conf_n`/`conf_set`/`conf_line` → `config_entries`/`config_entry_count`/`config_set_entry`/`config_parse_line`（`config_find_entry` を追加）、`open_log` → `open_log_file`、`write_all` → `write_fully`、`tee_main` → `tee_thread_main`（1 回分の転送を `tee_forward_chunk` に分離）、`tee_pipe`/`tee_stop`/`tee_pid`/`term_fd` → `tee_data_pipe`/`tee_stop_pipe`/`tee_owner_pid`/`terminal_fd`、テンプレートの 1 行の展開を `render_template_line`・`find_template_var` に分離。

### 3.2 rd-supplicant（`src/supplicant/main.c`）

| 変更前 | 変更後 |
| --- | --- |
| `static struct {…} st` | `struct supplicant_state supplicant` |
| `st.target`、`st.oss_log`、`st.eap_reason`、`st.kay_time`、`st.menu`、`st.auth_timeout`、`st.start_period` | `event_target`、`oss_log_path`、`eap_failure_reason`、`kay_start_time`、`menu_enabled`、`auth_timeout_s`、`eapol_start_period_s` |
| `st.server_cert`（int: -1/0/1） | `enum server_cert_result`（`SERVER_CERT_NOT_REACHED`/`FAILED`/`VERIFIED`）と `server_cert_label()` |
| `mka_last`（ファイル static） | `supplicant.last_reported_sa` |
| `struct sa_view`（`tx_on`、`rx_on`）、`sa_view()` | `struct mka_sa_summary`（`tx_sa_enabled`、`rx_sa_enabled`）、`collect_mka_sa_summary()` |
| `if_mac_target` | `build_event_target` |
| `if_up` | `bring_interface_up` |
| `find_macsec_if` | `find_kay_macsec_interface` |
| `ensure_macsec_addr` | `ensure_macsec_interface_address`（`parse_ipv4_with_prefix`、`prefix_length_to_netmask` を分離） |
| `auth_authorized`、`auth_summary` | `is_port_authorized`、`format_auth_summary` |
| `count_in_file` | `count_lines_containing` |
| `mka_observe` | `observe_mka_progress`（`mka_sa_summary_changed`、`classify_mka_sa_change` を分離） |
| `current_state`、`update_state` | `derive_connection_state`、`update_connection_state` |
| `add_iface`、`remove_iface` | `add_wpa_interface`、`remove_wpa_interface` |
| `do_connect` | `connect_access_port` |
| `do_disconnect(bool logoff, why)` | `disconnect_access_port(enum disconnect_mode mode, reason)`（`DISCONNECT_LOGOFF`/`DISCONNECT_STOP`） |
| `do_status` | `print_status` |
| `copy_field`、`eap_status` | `copy_substring`、`parse_eap_status` + `handle_eap_status` |
| `on_msg` | `on_wpa_message`（`handle_eap_failure` を分離。接頭辞は `EVENT_EAP_*` 定数と `starts_with`） |
| `tick` | `on_periodic_tick`（`check_authentication_progress`、`stop_on_auth_timeout` を分離） |
| `show_menu`、`on_stdin` | `print_menu`、`on_stdin_readable`（`run_menu_choice` を分離） |
| `main` の前半 | `load_settings`、`start_wpa_supplicant` |
| `MKA_REPORT_AFTER`、`200000`、`30`、`5`、`24`、`32/64`、`2/64` | `MKA_REPORT_AFTER_S`、`TICK_INTERVAL_US`、`DEFAULT_AUTH_TIMEOUT_S`、`DEFAULT_EAPOL_START_PERIOD_S`、`DEFAULT_IPV4_PREFIX_LENGTH`、`CAK_HEX_MIN/MAX_LENGTH`、`CKN_HEX_MIN/MAX_LENGTH` |

### 3.3 rd-switch（`src/switch/main.c`）

| 変更前 | 変更後 |
| --- | --- |
| `static struct {…} sw`、`NPORTS` | `struct switch_state lab_switch`、`PORT_COUNT` |
| `sw.lease`、`sw.drv_priv`、`sw.drv_count` | `lease_s`、`driver_global_privs`、`driver_count` |
| `struct port`（`name`、`authorized`、`open`、`trigger`、`sta`、`rad_sent`、`rad_recv`、`rad_resent`） | `struct access_port`（`ifname`、`authorized_stations`、`is_open`、`close_trigger`、`station_mac`、`radius_requests_sent`、`radius_responses_received`、`radius_retransmissions`） |
| `strlcat_rd` | `append_string` |
| `nft_run` | `run_nft_command` |
| `port_open(p, bool refresh)` | `open_port_with_lease(port)`、`refresh_port_lease(port)` |
| `port_close` | `close_port` |
| `build_ruleset` の `cls[]`・`match[]` と 3 重ループ | `traffic_classes[]`（`struct traffic_class`）と `append_traffic_counters` |
| `write_file`、`ifflags_up` | `write_text_file`、`set_interface_up`（`disable_ipv6` を分離） |
| `port_target` | `format_port_target` |
| `on_sta_authorized` | `on_station_authorized` |
| `lease_refresh` | `on_lease_refresh`（間隔は `lease_refresh_interval_s`） |
| `port_of` | `find_port_by_hapd` |
| `classify`、`on_logger` | `record_radius_log`、`record_8021x_log`、`on_hostapd_log`（文言は `HAPD_*` 定数） |
| `driver_init` | `init_wired_driver` |
| `port_iface` | `create_port_interface` |
| `check_topology` | `check_network_topology` |
| `handle_term` | `on_terminate_signal` |
| `main` | `load_settings`、`load_packet_filter`、`init_hostapd_library`、`create_port_interfaces`、`start_port_interfaces`、`shutdown_switch` と、それらを順に呼ぶ `main` |

### 3.4 rd-radius（`src/radius/main.c`）

| 変更前 | 変更後 |
| --- | --- |
| `main` のローカル変数（`raddb`、`run_dir`、…、`listen_if`） | `struct radius_settings` |
| `sig_fatal`、`set_env` | `on_fatal_signal`、`set_env_or_exit` |
| `main` | `load_settings`、`check_listen_address`、`export_site_environment`、`start_radius_server`、`run_event_loop`、`shutdown_radius_server` と、それらを順に呼ぶ `main` |
| `0x80` | `EVENT_PROCESS_HUP` |

## 4. 設計上の改善とその理由

1. **公開 API の契約をヘッダに集める**（6.3、4 章）: rd_common.h に、各関数の引数の意味・単位・NULL 可否、所有権（`free` と消去の責任）、戻り値、プロセスを終了する場合を書いた。`rd_config_get_path` が以前のポインタを無効にすることなど、呼び出し側が知らないと誤用する点を明記した。.c には実装上の理由だけを書き、契約を重複させない。
2. **状態の所有者と名前**（DES-03）: 各プロセスの状態は 1 つの構造体に集め、所有者（そのファイル）、使うスレッド（eloop だけ）をコメントに書いた。グローバルのままにした理由は 6 章。
3. **真偽値引数・int の状態を enum に**（4 章）: `disconnect_access_port(DISCONNECT_LOGOFF, …)` は呼び出し側で意味が読める。サーバー証明書の結果は enum とラベル関数 1 つにし、4 か所の同じ三項演算子をなくした（EAP-Success の事象だけは元の「成功／未確認」の語を保つため、別に書いた）。`port_open(p, refresh)` は、命令の内容が違うので 2 つの関数にした。
4. **関数を 1 つの仕事に**（DES-02）: 事象ハンドラ（EAP の各事象、RADIUS と 802.1X のログ）、周期処理（KaY の起動判定とタイムアウトの記録）、`main` の段階（設定、初期化、待受、後始末）を分けた。分けた関数は、詳細設計書の手順（4.2、5.2、6.x）の段階と 1 対 1 に対応する名前にした。1 行のラッパーは作っていない（`starts_with` と `server_cert_label` は、それぞれ 5 か所・4 か所の同じ式を置き換えるもの）。
5. **定数に名前を付ける**（FMT-06）: 事象の接頭辞は文字列定数にし、`strlen` で比べる（`strncmp(txt, "...", 22)` の数え間違いを防ぐ）。nftables の set 名は 1 つの定数から命令を組み立てる。
6. **表駆動の ruleset 生成**: 4 種類の通信の EtherType 条件を `traffic_classes[]` に置き、条件の意味（EAPOL の Packet Type 5 が MKA）をコメントにした。生成するルールの文字列と順序は変えていない。
7. **単体試験の追加**（TST-01、TST-02）: rd_common の観測可能な契約を 82 項目で確かめる。プロセスを終了する API は fork した子で終了コードを確かめる。`LEGACY_NAMES=1` で旧 rd_common にも同じ試験を当て、新旧が同じ結果になることを示す。
8. **`rd_secure_wipe` を `explicit_bzero` に**（SEC-06）: 規約の「最適化で除去されない対象環境の API」に合わせた。結果（0 で埋める）は同じ。

## 5. 適用したコーディング規約

- FMT-01〜10: Allman、4 スペース、タブなし、1 行 100 桁以内（全角は 2 桁として確認）、1 文の本体にも波括弧、snake_case、UPPER_SNAKE_CASE の定数、名前付き定数、static の内部関数、使う場所の近くでの変数宣言。整形は `.clang-format` で機械的に再現できる（clang-format 18.1.3 で差分 0）。
- 6.1〜6.4: ファイル構成とセクションの区切り、Doxygen のファイルヘッダ（`@file`、`@brief`、`@details`）、全関数の Doxygen（`@brief`、`@param[in/out]`、`@retval`/`@return`、必要に応じて `@pre`、`@post`、`@note`、`@warning`）。コメントは日本語、識別子は英語。
- DES-01〜08、4 章、ERR-01〜06（エラーの伝え方と後始末は変えず、契約として記載）、SEC-06、TST-01〜08、9 章（ビルド、追加警告、cppcheck、clang-tidy、ASan/UBSan）。
- 規格番号: 確認できたものだけを書いた（RFC 2865 の認証ポート 1812、IEEE 802.1X の startPeriod/maxStart、PAE グループアドレス、IEEE 802.1AE の EtherType）。条項番号は、原文で確認していないため書いていない。

## 6. 規約の例外とその理由

| 例外 | 理由 |
| --- | --- |
| ログ・事象ログ・状態表示・メニューの文言を一切変えない（英語と日本語が混在するものも含む） | 試験スクリプトと試験仕様の期待結果が照合する観測可能な動作のため。`.rodata` の文字列の集合で一致を確かめた |
| 自ファイルのヘッダより先に `includes.h`（wpa_supplicant）、`utils/includes.h`（hostapd）を読む。rd-radius は `RCSID` をインクルードより前に置く | 組み込む OSS のソースがその順を前提にしているため（6.1 は「既存の自然な読み順を優先」を認める） |
| プロセスの状態をファイル static のグローバル構造体に置く（DES-08） | `wpa_msg_register_cb`、`hostapd_logger_register_cb`、eloop のシグナル処理などのコールバックが、こちらの文脈を渡せない（または OSS の文脈を渡す）ため。名前・所有者・使うスレッドを明記した |
| `radacct_dir`、`radlog_dir`、`log_stripped_names`、`radiusd_version` を非 static で公開 | FreeRADIUS のサーバーオブジェクトが radiusd の main ファイルに要求するため |
| `atoi` を残す（macsec_addr のプレフィックス長） | `strtol` にすると "24x" のような値の扱いが変わり、仕様変更になるため。既存の問題として 9 章に記載 |
| clang-tidy の「多段ポインタの暗黙変換」6 件を残す | `os_calloc` の `void *` を `void **` などに代入する、C では正しい書き方。キャストを足すと FMT-10（不要なキャストを避ける）に反する |
| `rd_log` の `strcat` を残す | 直前の `vsnprintf` で改行 1 文字分の余地を必ず残しており、あふれない。コメントで理由を記載 |
| 60 行を超える関数: rd-radius の `start_radius_server`（82 行）、rd-switch の `main`（69 行） | 前者は上流 radiusd の起動手順をそのまま順に並べたもので、分けると上流との対応が追えなくなる。後者は段階ごとの関数を順に呼び、失敗時の後始末を書く部分 |
| シェル・Python の試験スクリプト、Makefile、`mkdist.sh`、`pki.sh` は変更しない | 規約の書式・Doxygen の規則は C が対象。また、試験スクリプトは変更前後の比較に使う測定器であり、同時に変えると比較の根拠がなくなるため |
| clang-format の出力をそのまま採用（`{0}` のような波括弧の詰め方を含む） | 規約 9 章の `.clang-format` の結果を、人の好みで手直ししないため |

## 7. ビルドと静的解析

環境: ビルド用 VM（Ubuntu 24.04、gcc 13.3.0、clang-tidy/clang-format 18.1.3、cppcheck 2.13.0）。OSS は `~/oss-src` の固定版 tar（`src/common/oss.mk` の SHA-256 で照合）。各役割を空のビルドディレクトリから `make -C src/<役割>` で作った。

| 項目 | 変更前（eca1141） | 変更後（fbacc7a） |
| --- | --- | --- |
| rd-supplicant のビルド | 成功、警告 0 | 成功、警告 0 |
| rd-switch のビルド | 成功、警告 0 | 成功、警告 0 |
| rd-radius のビルド | 成功、警告 0 | 成功、警告 0 |
| gcc 追加警告（`-Wall -Wextra -Wshadow -Wformat=2 -Wcast-qual -Wstrict-prototypes -Wmissing-prototypes -Wconversion -Wno-sign-conversion`、OSS と同じフラグで `-fsyntax-only`） | 0 件 | 0 件 |
| clang-tidy（bugprone、cert、clang-analyzer、misc、波括弧。C11 Annex K の `*_s` を求める検査は glibc にないため除外） | 150 件 | 8 件（多段ポインタ変換 6、strcat 1、atoi 1。6 章） |
| cppcheck（warning、style、performance、portability。rd_common.c） | 3 件 | 0 件 |
| 単体試験のビルド（`-Wall -Wextra -Wpedantic`） | — | 警告 0 |

追加の同一性確認（ビルド VM）:

- 整形だけのコミット（`bba203a`）: 6 つの自作オブジェクトの `objdump -dr` が `eca1141` と一致。
- 名前変更のコミット（`9b208a2`）: 3 つの `main.o` の `.text` と `.rodata` の文字列が一致（rd-radius はデバッグ用の `__FILE__:__LINE__` だけが異なる）。
- 最終（`fbacc7a`）: 自作オブジェクトの `.rodata` の文字列（NUL 区切り）の集合を比べ、rd_common.o 3 つは一致。supplicant の main.o は一致。switch の main.o は、未使用バッファの書式 `"%d"` がなくなり、`"1"` が `fputs` から `fputc` への最適化で文字列でなくなった（`disable_ipv6` の関数化でインライン展開されたため。書き込む内容は同じ）。radius の main.o はデバッグ用の `__FILE__:__LINE__` だけが異なる。

## 8. 試験の結果

変更前・変更後とも、同じ手順（同じ試験スクリプト、同じ秘密、同じ QEMU 4 台）で実行した。変更前は `eca1141` から、変更後は `fbacc7a` から、ビルド VM で空の状態から作った配布物を使った（`deploy.sh` の manifest 照合は 4 台とも OK）。

| 試験 | 環境 | 変更前 | 変更後 | 比較 |
| --- | --- | --- | --- | --- |
| 単体試験 `tests/unit`（rd_common、83 項目、ASan・UBSan 有効） | ホスト（gcc）とビルド VM（Ubuntu 24.04、gcc 13.3.0） | 83 項目すべて成功（`LEGACY_NAMES=1` で旧 rd_common に適用） | 83 項目すべて成功 | 一致 |
| netns による T01〜T03（`tests/netns-lab.sh`、構成 B-L） | ビルド VM | fail=0 insufficient=0。合格 52 | fail=0 insufficient=0。合格 52 | 59 行すべてで試験 ID・観点・判定が一致 |
| QEMU 4 台 T01〜T03（`t0103.sh`） | ホストの QEMU 4 台 | 不合格・観測不足なし | 不合格・観測不足なし | 判定が一致 |
| T04（`t04.sh`） | 同上 | 同上 | 同上 | 同上 |
| T05（`t05.sh`） | 同上 | 同上 | 同上 | 同上 |
| T06（`t06.sh`） | 同上 | 同上 | 同上 | 同上 |
| T07（`t07.sh`、`t07-st05.sh`） | 同上 | 同上 | 同上 | 同上 |
| T08〜T10（`t08-10.sh`。T02 の再利用分は同じ証跡ディレクトリの結果） | 同上 | 同上 | 同上 | 同上 |
| T09（Switch 中継点での改変、`t09s.sh`） | 同上 | 同上 | 同上 | 同上 |
| T11（SAK の世代交代、`t11.sh`） | 同上 | 同上 | 同上 | 同上 |
| 合計（QEMU） | — | 合格 103、不合格 0、観測不足 0（ほかに 確認済み 9、記録 41、観測 6） | 合格 103、不合格 0、観測不足 0（確認済み 9、記録 41、観測 6） | `results.md` の 160 行すべてで試験 ID・観点・判定が一致 |
| 秘密の混入確認（`secret-scan.sh`） | 証跡ディレクトリ全体 | パターン 12 件、一致 0 件 | パターン 12 件、一致 0 件 | 一致 |

「記録」「観測」の行は判定ではなく観測した事実（時間、件数など）であり、実行ごとに値が揺れる。判定の列だけを比べた。証跡は `logs/refactor-pre-20261213/`、`logs/refactor-post-20261213/`（`.gitignore` の対象でコミットしない。生キャプチャと秘密を含みうるため）と、ビルド VM の `~/netns-pre/`、`~/netns-head/`。

## 9. 未検証事項

- 物理 NIC・ケーブルによる実機試験（構成 A、商用 Switch、B-L の物理配線）は行っていない。QEMU と netns の結果は実機の代わりにならない。
- 変更前後の時間の比較（認証やポート開放までの時間）はしていない。処理の順序と呼び出す OSS の関数は同じで、追加したのは関数呼び出しの分割だけである。
- 既存試験が通らない異常経路（メモリ不足、ioctl・nftables・memfd の失敗、FreeRADIUS の内部エラー、メニューの 255 バイトを超える行）は、試験していない。コードの読み比べで変更前と同じ処理であることを確かめた。
- MISRA C、CERT C への適合性は評価していない（clang-tidy の cert 検査の一部を参考に使っただけ）。

## 10. 発見した既存の問題点（未修正。仕様変更になるため報告のみ）

いずれも変更前（`eca1141`）からあり、今回は挙動を変えていない。行番号は変更後のもの。該当箇所には、必要に応じて既存の挙動である旨のコメントを付けた。

| 重大度 | 場所 | 問題 | 影響 | 修正案 |
| --- | --- | --- | --- | --- |
| Low | `src/common/rd_common.c:153`（`config_set_entry`） | 新しい項目を追加するとき、`strndup`/`strdup` の結果を検査しない | メモリ不足時に key が NULL になり、後の `strcmp` で異常終了する。起動時だけで、終了は fail-closed 側 | 失敗したら確保済みを解放して `-1` を返す |
| Low | `src/common/rd_common.c:923`（`rd_render_template_file`） | `open_memstream` の結果を検査しない | メモリ不足時に NULL への書き込みで異常終了する | NULL なら `NULL` を返す |
| Low | `src/common/rd_common.c:955`（`rd_create_memfd_file`） | memfd への書き込みの失敗を無視する | 書き込みが途中で失敗すると、途中までの設定を OSS が読む。OSS の解析エラーか、不完全な設定での起動になりうる（memfd への書き込みが失敗することは通常ない） | `write_fully` の結果を返し、失敗なら `-1` |
| Low | `src/common/rd_common.c:871`（`rd_read_secret_file`） | `buffer_size` が 0 だと `buffer_size - 1` が桁あふれする | 現在の呼び出し（128、256 バイト）では起きない | 2 未満を拒否する（ヘッダの契約は「2 以上」と明記した） |
| Low | `rd_config_get_path` | 相対パスを解決すると設定表の値を置き換えるので、同じ項目について以前に `rd_config_get` で得たポインタが無効になる | 現在の呼び出しでは、同じ項目に両方を使う箇所はない | 解決済みの値を別に持つ（ヘッダに注意を明記した） |
| Low | `src/common/rd_common.c:634`（`rd_route_source_address`） | ポート番号の範囲（0〜65535）を検査せず、`unsigned short` に切り詰める | 設定の `radius_port` が 65535 を超えると、別のポートで経路を確かめる。経路の選択はポートに依らないので判定結果は変わらない | 範囲外を拒否する |
| Low | `src/common/rd_common.c:815`（`rd_log`） | 1 行 2047 バイトを超える本文は黙って切り詰める | 長い OSS の文言を含む事象ログの末尾が欠ける可能性 | 切り詰めたことを示す印を付ける |
| Low | `src/common/rd_common.c:769-770`（`rd_log_close`） | `dup2` の失敗を無視する | 終了時に端末へ戻せなくても、ログには影響しない | 失敗を標準エラー以外へ記録する（実用上の影響は小さい） |
| Low | `src/supplicant/main.c:794` ほか（`start_kay`） | CAK のバッファは消去するが、CKN のバッファは消去しない | CKN は MKPDU で平文で送られる識別子であり、秘密ではない。ただし規約 SEC-06 の観点では、鍵素材に準じて消去するほうが一貫する | 失敗経路と成功経路で `ckn` も消去する |
| Low | `src/supplicant/main.c:286`（`parse_ipv4_with_prefix`） | プレフィックス長を `atoi` で読む。`/24x` は 24 として受け付ける | 設定の誤記を検出しない | `strtol` で全体が数字であることを確かめる（設定の受け付け範囲が変わるので仕様の判断が要る） |
| Low | `src/supplicant/main.c:359`（`ensure_macsec_interface_address`） | `SIOCSIFNETMASK` の失敗を無視する | ネットマスクが付かない場合、試験用の IPv4 通信ができないが、ログには「address set」と出る | 失敗をログに出す |
| Low | `src/switch/main.c:1020`、`:1032`（`init_hostapd_library`） | `os_calloc` の結果を検査しない | メモリ不足時に NULL への書き込みで異常終了する。起動時でポートは閉じたまま（nftables は drop） | NULL なら全ポートを閉じて終了する |
| Info | `src/switch/main.c:987`（`load_packet_filter`） | ruleset の読み込みに失敗したとき、ruleset を解放しない | 直後にプロセスが終わるので実害はない | 解放する |
| Low | rd-switch の RADIUS 要求の集計（既知。詳細設計 3.3） | 認証が成功・失敗の事象を出さずに終わると、要求・応答・再送の件数が次の認証の行に足される | 事象ログの件数だけ。判定には使っていない | 端末の削除などの契機でも 0 に戻す |
| Low | `src/radius/main.c:190`（`export_site_environment`） | RADIUS 共有秘密は `unsetenv` で環境から消すが、glibc の `setenv` が確保した `RD_RADIUS_SECRET=…` の領域は解放も消去もされない | 共有秘密がプロセスのヒープに残る（`/proc/<pid>/environ` には出ない）。FreeRADIUS もクライアント定義として秘密を保持するので、追加の露出は小さい | raddb への受け渡し方法を、消去できる経路（memfd など）に変える |
| Low | `rd_render_template_file` | `open_memstream` のバッファが伸びるときの `realloc` で、展開途中の内容（秘密を含みうる）の写しが解放済みのヒープに残りうる | プロセスのメモリ内だけ | 必要な長さを先に計算して 1 回で確保する |
| Info | `src/radius/main.c:158`（`check_listen_address`） | `listen_if=`（空）のとき、ログが `listen 198.18.… on ; NAS …` になる | 表示だけ | 空文字列も「未設定」として扱う |
| Info | `tests/qemu4/t04.sh`（main） | T03 の直後に続けて実行すると、端末 A の rd-supplicant を止めずに捕捉を始めるため、C1 の MKA が 1 件と数えられることがある（feature ブランチ側では修正済みで、main には取り込んでいない） | 試験の判定の揺れ | `cap_start` の前に `sup_stop a` を入れる |

## 11. 残存するリスク

- **観測できない差**: 変更後の動作の同一性は、(1) 整形と名前変更のコミットでの機械語の一致、(2) 文字列リテラルの集合の一致、(3) 単体試験（新旧で同じ結果）、(4) netns と QEMU 4 台の既存試験の判定の一致で確かめた。構造を変えたコミット（`9525787`、`218964b`、`ebfa977`）の機械語は当然異なり、既存試験が通らない経路（メモリ不足、OSS の内部エラー、ioctl の失敗など）は、コードの読み比べだけで確かめている。
- **試験の網羅性**: 既存試験は端末・Switch・RADIUS の主要な経路を通るが、`rd-supplicant` のメニューの不正入力・長すぎる行、`rd-switch` のリース更新の失敗、`rd-radius` の内部エラーによる終了などは、既存試験に含まれない。
- **OSS の内部構造への依存**: `collect_mka_sa_summary` と `print_status` は `ieee802_1x_kay_i.h` の内部構造体を読み、`init_wired_driver` は hostapd の static 関数を再現している（変更前と同じ）。OSS の版を上げるときに確認が必要。
- **実機**: QEMU と netns の結果であり、物理 NIC・ケーブル・商用 Switch では確かめていない（9 章）。

## 12. `feature/tpm-attestation` への取り込みとアテステーションのコードの整理

- 対象: `feature/tpm-attestation` ブランチ。取り込み前の製品コードは `31873b8`（ブランチの先頭は `153098a` で、その後のコミットは文書だけ）。
- 実施日: 2026-12-15
- 目的: (1) main のリファクタリング（1〜11 章、`eca1141..a38997b`）をこのブランチに取り込み、main との差分がアテステーションの変更だけになるようにする。(2) ブランチだけにあるアテステーションのコードを [AI_CODING_GUIDELINES.md](../AI_CODING_GUIDELINES.md) に沿って整理する。どちらも外から見える動作（プロトコル、判定、ログ・事象ログの文言）は変えない。
- 方法: `git merge main`（リベースは強制プッシュが要るので使わない）。衝突した 5 つの C ファイルは main の版を土台にして、ブランチの変更（アテステーション、計測）を新しい名前・書式で入れ直した。`docs/testing/` はこのブランチの版を残し、取り込みで事実と合わなくなった記述（評価対象、単体試験）を直した。

### 12.1 取り込み（衝突の解消）

| ファイル | ブランチの変更 | 取り込み後 |
| --- | --- | --- |
| `src/common/rd_common.{h,c}` | `long long rd_mono_us(void)` を追加 | `int64_t rd_monotonic_time_us(void)`（EMB-01。`clock_gettime` の失敗は 0 =「未計測」を返す。ERR-03）。単体試験を 3 項目追加 |
| `src/supplicant/main.c` | 内側方式の登録、設定、試行 ID、計測、`no_response` の送信停止、段階名 `EAP-TEAP` | main の構造に合わせて分けた: `load_attestation_settings`、`start_connection_trial`、`log_connection_timing`、`handle_eap_method`、通知先 4 つ（`on_attest_challenge` など）、`mute_eapol_transmit`／`unmute_eapol_transmit`。計測の時刻は `struct connection_timing` にまとめた |
| `src/switch/main.c` | EAPOL-Start 受信の単調時刻と、認可・認証成功の事象への経過時間 | `access_port.eapol_start_us`、`elapsed_since_eapol_start_ms`、定数 `HAPD_EAPOL_START` |
| `src/radius/main.c` | Verifier の起動と停止 | `main` で `rd_verifier_start`、`shutdown_radius_server` で `rd_verifier_stop` |
| `README.md`、`docs/basic-design.md` | 文書の対応表の行 | ブランチの行（T01〜T13、`docs/testing` のブランチ版） |
| `docs/testing/*` | ブランチ版の試験設計 | ブランチ版を残した |

### 12.2 アテステーションのコードの整理

| 区分 | 変更前（`31873b8`） | 変更後 | 規則 |
| --- | --- | --- | --- |
| 書式・ヘッダ | Linux カーネル形式（タブ）。ファイル・関数のコメントは一部だけ | Allman・4 スペース（`.clang-format`）。全ファイルに Doxygen のファイルヘッダ、公開 API の契約はヘッダ、内部関数は `.c` に。区切りの順（定数→型・状態→内部関数→公開関数） | FMT-01、6.1〜6.3 |
| 重複の除去 | TLV の探索が 2 か所（`verifier.c: tlv`、`attest_peer.c: tlv_find`）、符号化が 2 か所（`evidence_dummy.c: attest_tlv_put`、`rlm_rd_attest.c: put_tlv`。後者は容量を確かめない） | `src/common/rd_attest_tlv.{h,c}`（`rd_attest_tlv_put`、`rd_attest_tlv_find`）に一本化。単体試験 `tests/unit/test_rd_attest_tlv.c`（37 項目） | DES-06、SEC-01、TST-02 |
| 名前 | `V`、`struct vsess`、`enum vstate`（`V_NONCE` など）、`by_calling(calling, bool create)`、`reset`、`set_ng`、`hex`、`ms`、`same`、`rd_cert_info`（`cn`）、`ops`、`fail`、`rdattest_*` | `verifier`、`struct attest_session`、`enum attest_state`（`ATTEST_NONCE_ISSUED` など）、`find_session`／`find_or_create_session`（真偽値の引数をやめた）、`start_eap_session`、`mark_failed`、`format_hex`、`elapsed_ms`、`bytes_equal_constant_time`、`rd_verifier_cert_info`（`common_name`）、`peer_ops`、`finish_without_evidence`、`attest_method_*` | FMT-04、FMT-05、4 章 |
| 公開 API | `rd_verifier_init`、`_outer_request`、`_outer_challenge`、`_outer_final`、`_begin`、`_evidence`（int 1/0）、`_fail`。`rd_attest_fault_parse` は未知の値で `(enum) -1` を返す。`rd_evidence_dummy`。通知先 `trial`、`mute`、時刻は `long long` | `rd_verifier_start`、`_on_outer_eap_response`、`_on_outer_challenge`、`_check_final_decision`、`_issue_challenge`、`_verify_evidence`（bool）、`_record_failure`。`bool rd_attest_fault_parse(name, &fault)`。`rd_evidence_dummy_producer`。通知先 `current_trial_id`、`mute_eapol_transmit`、時刻は `int64_t`。すべての公開 API に引数・NULL 可否・戻り値・副作用の契約を書いた | 4 章、EMB-01 |
| 関数の分割 | `rd_verifier_evidence`（約 80 行）、`rd_verifier_begin`、`mod_authenticate`（約 100 行）、`rdattest_process`（約 90 行） | `parse_evidence`・`record_evidence_metadata`・`judge_evidence`・`record_evidence_verdict`、`authorize_certificate`、`describe_final_state`、`handle_inner_identity`・`handle_inner_evidence`・`build_challenge`・`refuse_access_accept`、`build_evidence_tlvs`。すべて 60 行以下 | DES-02、FMT-07 |
| 名前付き定数 | `0xffffffffLL`、`0x01`、`200000`、`8`、`4`、EAP の符号・種別の数値（`2`、`1`、`55`）、ベンダー属性 `16`・`17`、ヘッダ内の位置 `4`・`5`・`1`・`2` | `UINT32_MAX`、`BAD_NONCE_FLIP_MASK`、`SWEEP_INTERVAL_US`、`NONCE_HINT_BYTES`、`MEASUREMENT_HINT_BYTES`、`EAP_CODE_RESPONSE`・`EAP_TYPE_IDENTITY`・`EAP_TYPE_TEAP`、`MS_MPPE_SEND_KEY`・`MS_MPPE_RECV_KEY`、`RD_ATTEST_VERSION_OFFSET`・`RD_ATTEST_OP_OFFSET`・`EAP_ID_OFFSET`・`EAP_LENGTH_OFFSET` など | FMT-06 |
| 並行性 | 監視スレッドを止める旗 `V.running` を、ロックなしの `bool` で読み書きする（データ競合） | `atomic_bool`（`atomic_exchange` で停止を 1 回に） | EMB-03 |
| 書式の検査 | `decision()` の書式は検査されない | `append_decision` に `__attribute__((format(printf, 3, 4)))` | 9 章 |
| 再利用 | 端末の 16 進の解析を自作（`hex_to_bytes`） | wpa_supplicant の `hexstr2bin`（長さの検査は残す） | DES-06 |

### 12.3 挙動に関わる変更（不正な入力だけ。正しい入力では同じ）

整理の途中で見つけた、信頼しない入力の扱いの穴を直した。正しい形式の入力では、判定・ログは変わらない。

| 場所 | 変更前 | 変更後 | 理由 |
| --- | --- | --- | --- |
| `rlm_rd_attest.c: mod_authenticate` | 内側の EAP ヘッダの長さ欄が 5 未満（種別を含まない）でも受け付ける。このとき `len - 5` が桁あふれし、Identity の写しは受信バッファの古い内容を 63 バイト読み、EVIDENCE の検査は桁あふれした長さで進む | 長さ欄が 5 未満なら形式不正（「内側の EAP 応答の形式が不正」）として拒否する | SEC-01、SEC-02。TEAP のトンネル内の入力（外側 TLS の後）なので、到達には正当な証明書が要る |
| `verifier.c: record_evidence_metadata` | GEN_US の解析で `uint8_t` を `int` に昇格してから 24 ビット左シフトする（先頭バイトが 0x80 以上で未定義動作） | `uint32_t` に変換してからシフトする | SEC-02。値は記録だけで判定には使わない |
| `verifier.c: parse_hex_bytes` | 登録ファイルの期待値を `sscanf("%2x")` で読むので、`+f` や ` f` のような 16 進でない 2 文字も受け付けうる | `rd_is_hex_string` で 64 桁の 16 進であることを先に確かめる | SEC-01。登録ファイルは管理者が書くもので、配布物の例は正しい形式 |
| `verifier.c: append_decision` | 行頭が 2048 バイトを超えると残りの長さの計算が桁あふれする（現在の入力の長さでは起きない） | 本文と行を別のバッファで組み立て、切り詰めても改行を付ける | SEC-02 |
| `rlm_rd_attest.c: build_challenge` | 容量を確かめずに TLV を書く（現在の固定長では足りている） | `rd_attest_tlv_put` で容量を確かめ、足りなければ拒否する（到達しない経路で、文言「CHALLENGE を組み立てられない」を足した） | SEC-02 |

### 12.4 規約の例外とその理由

- ログ・事象ログ・`decisions.log` の文言は変えていない（試験スクリプトが照合する）。文字列リテラルの集合を変更前後のオブジェクトで比べ、違いは次だけであることを確かめた: 時刻の書式 `%lld` → `%" PRId64 "`（x86_64 では `%ld`。出力は同じ）、`append_decision` の書式の組み立て（出力される行は同じ）、到達しない経路の文言 1 つ（12.3）。
- `attest_peer.c` のインクルードの順（`includes.h` が最初）は wpa_supplicant の前提に従う。`rlm_rd_attest.c` は FreeRADIUS の慣習どおり `RCSID` をインクルードの前に置き、モジュールの型 `rlm_rd_attest_t` と記号 `rlm_rd_attest` の名前は FreeRADIUS が決める。
- Verifier と端末の状態は、main と同じくモジュール内の静的な構造体 1 つ（`verifier`、`supplicant`）に置く。
- `rlm_rd_attest.so` は実行ファイル `rd-radius` の公開記号（`rd_verifier_*`、`rd_attest_tlv_put`）を使う（変更前と同じ方式。`nm -D` で確かめた）。

### 12.5 ビルド・静的解析・単体試験

環境は 7 章と同じビルド用 VM（Ubuntu 24.04、gcc 13.3.0、clang-tidy/clang-format 18.1.3、cppcheck 2.13.0）。

| 項目 | 変更前（`31873b8`） | 変更後 |
| --- | --- | --- |
| 3 役割のビルド（空のビルドディレクトリから） | 成功、警告 0 | 成功、警告 0 |
| clang-format（自作の C ファイル） | 対象外（カーネル形式） | 差分 0 |
| gcc 追加警告（7 章と同じフラグ、アテステーションのファイルを足した） | 4 件（`long long` → `double` の変換） | 0 件 |
| clang-tidy（7 章と同じ検査）: アテステーションの 4 ファイル | 75 件（verifier 36、rlm 16、peer 20、dummy 3） | 5 件（下記） |
| clang-tidy: main の 3 ファイルと rd_common | 161 件（ブランチの書式のため） | 8 件（7 章と同じ例外） |
| cppcheck（rd_common、verifier、evidence_dummy、rd_attest_tlv） | 4 件（未使用の構造体メンバ `timeout_logged` など） | 0 件 |
| 単体試験 `tests/unit`（ASan・UBSan、ホストとビルド VM） | rd_common 86 項目すべて成功（`LEGACY_NAMES=1`、`run-common`） | rd_common 86 項目、rd_attest_tlv 37 項目すべて成功 |

clang-tidy の残り 5 件: `rlm_rd_attest.c` の `memcpy` の後に NUL を書いているのに未終端と判定（誤検出）、`verifier.c` の `sscanf("%2x")`（直前に 16 進であることを確かめ済み）、`attest_peer.c` の `(enum eap_type) 255` 3 か所（wpa_supplicant の API が実験用の種別を `enum eap_type` で受け取るため。変更前にもある）。

### 12.6 QEMU 4 台の既存試験の比較

7 章と同じ QEMU 4 台（Linux Switch、構成 B）で、同じ試験スクリプト（`239ef5b` の `tests/`）を変更前と変更後の配布物に対して順に実行した。T01〜T11 は `EAPM=EAP-TEAP`、T12 は 4 ケースすべて、T13 は `LABEL=att`・10 試行。

| 項目 | 変更前（`31873b8` の配布物、2026-12-15） | 変更後（`239ef5b` の配布物、2026-12-17） |
| --- | --- | --- |
| 判定（`results.md` の判定の列） | 合格 118、不合格 0、観測不足 0 | 合格 118、不合格 0、観測不足 0 |
| 判定の行ごとの比較（ケース・項目・判定） | — | 違いなし（`diff` で一致） |
| T12（ダミーアテステーション、19 行） | すべて合格（「端末の記録」は参考） | 同じ |
| T13 の試行 ID の対応（端末と RADIUS） | 10/10 | 10/10 |
| 秘密値の照合（12 パターン） | 一致 0 件、PEM 秘密鍵の見出し 0 件 | 同じ |

変更後の実行は 1 回目（2026-12-15）が T06 の途中で作業の中断により止まった（T01〜T05 は終了コード 0）。判定には使わず、全体をやり直した 2 回目（2026-12-17）を使った。1 回目の途中までの記録は `logs/attrefactor-post-20261215/` に残した。

T13 の時間（参考。判定ではない。中央値 ms、括弧内は最小〜最大、各 10 試行）:

| 区間 | 変更前 | 変更後 |
| --- | --- | --- |
| EAPOL-Start 送信 → EAP-Success 受信（端末 A probe） | 27.7（15.1〜71.5） | 40.8（19.4〜56.5） |
| EAP 開始 → 最終結果（RADIUS） | 24.1（13.1〜64.6） | 35.6（17.4〜50.8） |
| Verifier の検証時間（ダミー） | 0.004（0.002〜0.017） | 0.003（0.002〜0.006） |
| EAPOL-Start 送信 → 最初の双方向通信（端末 A probe） | 4948.2（3350.9〜6436.5） | 4941.9（3376.1〜6355.3） |

EAP 全体の中央値は変更後が約 13 ms 大きいが、範囲は重なっており、10 試行ずつを別の日に順に実行しただけ（交互実施ではない）なので、整理による差とは判断しない。最初の双方向通信までの時間（MKA が大半を占める）は差がない。整理で変えた処理は TLV の符号化・探索の共通化と関数の分割で、ダミー証拠の生成・検証の時間（マイクロ秒単位）にも差は見えない。

証跡は `logs/attrefactor-pre-20261215/`、`logs/attrefactor-post-20261217/`（`.gitignore` の対象でコミットしない）。

### 12.7 残存するリスク

- T13 の時間の比較は 10 試行ずつで、交互実施していない（12.6）。整理による性能の差を調べるなら、変更前後を交互に、試行数を増やして測る。
- 12.6 の試験は QEMU 4 台の既存試験（T01〜T13）による比較で、実機・商用 Switch では確かめていない（9 章と同じ）。
- Verifier の判定規則の単体試験はまだない（試験設計の W-18）。判定は T12・既存の T01〜T04 と、変更前後の文字列・コードの読み比べで確かめた。
- 12.3 の不正な入力の扱いは、システム試験では入力を作れない（TEAP のトンネル内）ので、コードの読み比べと単体試験（TLV の部分）だけで確かめた。
