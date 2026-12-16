# rd_lab 詳細設計書

| 項目 | 内容 |
| --- | --- |
| 版 | `feature/tpm-attestation`（`baseline-v0.2.3` から分岐。初回接続時のダミーアテステーションを足した。実装は [13 章](#13-ダミーアテステーションfeaturetpm-attestation)。1〜12 章は main のリファクタリング後（`a38997b`）の記述で、この版で変わる箇所は 13 章を優先する。main の取り込みは[リファクタリング報告書 12 章](refactoring-report.md#12-featuretpm-attestation-への取り込みとアテステーションのコードの整理)）。以前の版: `baseline-v0.2.3`（実装は `baseline-v0.2.1` と同じ。`baseline-v0.2.2` で MACsec の追加検査 T08〜T10 の観測方法を、`baseline-v0.2.3` で T09 の Switch の中継点での改変と T11 の SAK の世代交代の観測方法を足した。`baseline-v0.2.1` は `baseline-v0.2.0` に試験判定用の事象ログを足した版。認証・認可・鍵処理の方針は同じ） |
| 上位文書 | [基本設計書](basic-design.md)（外から見た振る舞い）、[テスト仕様書](test-spec.md)（T01〜T13 の判定基準）、[検査結果](test-results.md) |
| 対象 | `src/common/`、`src/supplicant/`、`src/switch/`、`src/radius/` の C ソース、Makefile、設定例・テンプレート・raddb、`src/common/mkdist.sh`、ルートの `Makefile`、`scripts/pki.sh`、`tests/` |

この文書は、基本設計の振る舞いを内部でどう実現するかを、現行コードを追える粒度で書く。対象はモジュール分割、主要関数、データ、処理の流れ、異常時の処理、資源と秘密の扱い、ビルド成果物と実機に配備したときのパス解決。処理の根拠には `ファイル: 関数名` の形でソースを示す。OSS の関数は、採用版のソースで確認した名前を書く。

## 1. モジュール構成

```mermaid
flowchart TB
    subgraph own["自作（C）"]
        C["src/common/rd_common.c<br/>設定・配備先・ログ・経路確認・秘密・テンプレート・memfd"]
        SU["src/supplicant/main.c<br/>main・メニュー・状態判定"]
        SW["src/switch/main.c<br/>main・NIC/経路確認・ブリッジ・nft・認可反映"]
        RA["src/radius/main.c<br/>main・起動手順・シグナル"]
    end
    subgraph oss["組み込む OSS（同じプロセス内）"]
        W["wpa_supplicant 2.12 のオブジェクト<br/>（main_none.o を除く）"]
        H["hostapd 2.12.1 のオブジェクト<br/>（hostapd/main.o を除く）"]
        F["FreeRADIUS 3.2.11 の radiusd オブジェクト<br/>（radiusd.o を除く）＋ libfreeradius-*<br/>＋ rlm_* モジュール（dlopen）"]
        N["libnftables"]
        O["OpenSSL / libnl / talloc"]
    end
    K["Linux カーネル<br/>MACsec・ブリッジ・nftables"]
    SU --> C
    SW --> C
    RA --> C
    SU --> W
    SW --> H
    SW --> N
    RA --> F
    W --> O
    H --> O
    F --> O
    W --> K
    SW --> K
    N --> K
```

| ディレクトリ | ファイル | 内容 |
| --- | --- | --- |
| 最上位 | `Makefile` | `make -C src/<役割>` を呼ぶだけ（`supplicant`、`switch`、`radius`、`all`、`clean`） |
| `src/common/` | `rd_common.h`、`rd_common.c` | 3 役割が共有する関数（OSS のヘッダに依存しない） |
| `src/common/` | `oss.mk`、`print.mk`、`mkdist.sh` | OSS の tar の照合・展開、上流 Makefile の変数の読み出し、配布物の検査と tar 化 |
| `src/supplicant/` | `main.c`、`Makefile`、`wpa_supplicant.config`、`templates/`（auth.conf、kay.conf）、`etc/terminal-{a,b}.conf.example`、`runtime.md` | 端末 A/B |
| `src/switch/` | `main.c`、`Makefile`、`hostapd.config`、`templates/`（hostapd.conf、port.nft）、`etc/switch.conf.example`、`runtime.md` | Linux Switch |
| `src/radius/` | `main.c`、`Makefile`、`fr-sources.mk`、`raddb/`、`etc/radius.conf.example`、`runtime.md` | RADIUS |
| `scripts/` | `pki.sh` | 証明書と秘密の発行（役割別バンドル） |
| `tests/` | `netns-lab.sh`、`send-frames.py`、`switch-observe.sh`、`check-secrets.sh`、`qemu4/` | netns 予備確認、試験フレーム注入、Linux Switch の観測、秘密混入検査、QEMU 4 台による T01〜T07 の予備確認。`send-frames.py` と `switch-observe.sh` は配布物の `tools/` にも入る |

各役割の実行ファイルは単一プロセス・単一スレッドのイベントループ（OSS の `eloop`）で動く。例外は `rd-switch` と `rd-radius` のログ用 tee スレッドと、FreeRADIUS が内部で使うスレッドプール。自作コードは外部コマンドを起動しない。OSS の制御インターフェース（wpa_ctrl、hostapd_cli）も使わない。

## 2. ビルドと組み込み方

### 2.1 共通（`Makefile`、`src/common/oss.mk`、`src/common/print.mk`）

- ビルドは役割ごとに `make -C src/<役割> OSS_SOURCES=<dir>` で行う。ルートの `Makefile` は、`BUILD`（既定 `<リポジトリ>/build`。絶対パスにする）と `OSS_SOURCES` を渡して、それを呼ぶだけ。
- `src/common/oss.mk`: 各役割の Makefile が include する。
  - `ROOT`（リポジトリ）、`BUILD`、`OSS`、`DIST`（`$(BUILD)/dist`）を決める。
  - `VERSION`（既定 `git describe --tags --always --dirty`）と `ARCH`（`dpkg --print-architecture`）を決める。
  - `$(OSS)/<名前>/.extracted` ルールで、tar の SHA-256 を照合してから `$(BUILD)/oss/` に展開する。

  | OSS | 採用版 | SHA-256 |
  | --- | --- | --- |
  | wpa_supplicant | 2.12 | `08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6` |
  | hostapd | 2.12.1 | `994bfae6b4277401eb34a605c8183505408ee85eda4d9648366a4300aa04931c` |
  | FreeRADIUS | 3.2.11 | `6cc6be535ca33ad13080b7d4114b75f810a946f11ae0788f54557a271066b114` |

- `src/common/print.mk`: 上流 Makefile に `-f` で追加し、`rd-print-<変数>` で上流が計算した `OBJS`、`CFLAGS`、`LIBS` などを表示する。結果は `build/obj/<役割>-vars.mk` に保存して `include` する。上流のファイルは変更せず、パッチも当てない。
- 自作のソースは、組み込む OSS と同じ `CFLAGS` でコンパイルする。そのため、参照する OSS の構造体のレイアウトはリンクするオブジェクトと一致する。

### 2.2 役割別

| 役割 | ビルド設定 | リンク方法 | 主な依存ライブラリ |
| --- | --- | --- | --- |
| `rd-supplicant` | `src/supplicant/wpa_supplicant.config`（wired、macsec_linux、MACsec、EAP-TLS、TLS 1.3、OpenSSL、libnl。制御インターフェースなし） | 上流の `CONFIG_MAIN=main_none` でオブジェクトを `build/obj/wpa` に作り、`main_none.o` を除いた `OBJS` を `main.o`、`rd_common.o` とリンクする（`src/supplicant/Makefile`） | libnl-3、libnl-genl-3、libnl-route-3、libssl、libcrypto |
| `rd-switch` | `src/switch/hostapd.config`（wired ドライバ、OpenSSL、`CONFIG_NO_CTRL_IFACE`、`CONFIG_NO_VLAN`） | 上流のオブジェクトを `build/obj/hostapd` に作り、`hostapd/main.o` を除いた `OBJS` を自作オブジェクトと libnftables にリンクする（`src/switch/Makefile`） | libcrypto、libnftables |
| `rd-radius` | `configure --prefix=build/freeradius --without-rlm_sql --without-pcre` の後に `make` と `make install` | `src/radius/fr-sources.mk` が上流の `src/main/radiusd.mk` の `SOURCES` から `radiusd.c` を除いて表示する。対応する `build/objs/src/main/*.o` を自作オブジェクトとリンクする。`-lfreeradius-server -lfreeradius-radius -lfreeradius-eap`、`-Wl,-export-dynamic`（dlopen する rlm_* のため）、`-Wl,-rpath,'$ORIGIN/../lib'` を付ける（`src/radius/Makefile`） | libfreeradius-*、libssl、libcrypto、libtalloc、libcrypt |

### 2.3 配布物と実機でのパス解決

各役割の `dist` ターゲット（既定のターゲット `all` が呼ぶ）は、`$(BUILD)/dist/<役割>/` に配布物の中身を置き、`src/common/mkdist.sh` で検査して tar にまとめる。

| 配布物 | 中身（`<prefix>` は展開先。例 `/opt/rd-radius`） |
| --- | --- |
| `rd-supplicant-<版>-<arch>.tar.gz` | `bin/rd-supplicant`、`templates/auth.conf`、`templates/kay.conf`、`etc/terminal-{a,b}.conf.example`、`tools/send-frames.py` |
| `rd-switch-<版>-<arch>.tar.gz` | `bin/rd-switch`、`templates/hostapd.conf`、`templates/port.nft`、`etc/switch.conf.example`、`tools/switch-observe.sh` |
| `rd-radius-<版>-<arch>.tar.gz` | `bin/rd-radius`、`lib/`（libfreeradius-eap/radius/server.so、rlm_eap.so、rlm_eap_tls.so、rlm_linelog.so）、`share/freeradius/`（辞書）、`raddb/`、`etc/radius.conf.example` |
| 共通 | `DEPENDS.txt`（`runtime.md` と、`ldd`・`dpkg` で求めた OS パッケージ）、`VERSION`、`MANIFEST.sha256` |

`rd-radius` の同梱ライブラリは、`src/radius/Makefile` の `dist` が次のように集める。

1. `FR_MODULES`（`rlm_eap rlm_eap_tls rlm_linelog`。raddb が読み込むモジュール）を `lib/` に置く。
2. 置いたものと `rd-radius` の `NEEDED` のうち、`$(BUILD)/freeradius/lib` にあるものを推移的に `lib/` へ加える。
3. `patchelf --set-rpath '$ORIGIN'` で、同梱ライブラリの RUNPATH を書き換える（上流の libtool はビルド機の絶対パスを入れるため）。

`mkdist.sh` は次を検査し、外れれば失敗する。

- ELF の RPATH/RUNPATH が `$ORIGIN` 相対だけであること。
- 同梱しない共有ライブラリが、すべて `ldd` で解決でき、dpkg のパッケージが持つものであること。
- ELF の動的セクションとテキストファイルに、`$(BUILD)` とリポジトリの絶対パスが残っていないこと。
- tar は所有者 0:0、group/other の書き込み権なし、時刻 0 で作る。

実機での解決（`src/common/rd_common.c`）:

| 解決するもの | 方法 | 根拠 |
| --- | --- | --- |
| `<prefix>` | `realpath("/proc/self/exe")` の 2 つ上のディレクトリ（`<prefix>/bin/<実行ファイル>`） | `rd_install_prefix` |
| 既定のテンプレート・raddb・ライブラリ・辞書・ログ | `<prefix>/templates`、`<prefix>/raddb`、`<prefix>/lib`、`<prefix>/share/freeradius`、`<prefix>/var/log`（設定で上書きしなかった場合） | `rd_install_path`。呼び出しは各 `main` |
| 設定ファイル中の相対パス | その設定ファイルのあるディレクトリ基準。起動引数 `KEY=VALUE` の相対パスは作業ディレクトリ基準 | `rd_config_load`（項目ごとに基準を保存）、`rd_config_get_path` |
| `rd-radius` が読む共有ライブラリ | 実行ファイルの RUNPATH `$ORIGIN/../lib`。同梱ライブラリどうしは RUNPATH `$ORIGIN` | `src/radius/Makefile` |
| rlm_* モジュール | `libdir`（既定 `<prefix>/lib`）を raddb の `libdir = $ENV{RD_RADIUS_LIBDIR}` で渡す。FreeRADIUS の `fr_dlopenext` は `FR_LIBRARY_PATH` を `libdir` より優先するので、`rd-radius` は起動時に `unsetenv("FR_LIBRARY_PATH")` を呼ぶ | `src/radius/main.c: main` |
| 辞書 | `main_config.dictionary_dir` に `dictdir`（既定 `<prefix>/share/freeradius`） | `src/radius/main.c: main` |

ビルド機のパスやソースツリーには依存しない。VM での確認結果は 11 章に書く。

## 3. common（`src/common/rd_common.h`、`src/common/rd_common.c`）

### 3.1 関数

| 区分 | 関数 | 入力 | 出力・作用 |
| --- | --- | --- | --- |
| 設定 | `rd_config_load` | 設定ファイルのパス、`KEY=VALUE` 引数 | ファイルの `key=value` 行（`#` で始まる行と空行は無視）を読み、引数で上書きする。最大 64 キー。項目ごとに相対パスの基準（ファイルのディレクトリ、または作業ディレクトリ）を保存する。形式誤りは `-1` |
| 設定 | `rd_config_get`、`rd_config_get_required`、`rd_config_get_int` | キー、既定値 | 値を返す。`rd_config_get_required` は未設定、`rd_config_get_int` は数値でない・負の値のとき、メッセージを出して `exit(2)` |
| 設定 | `rd_config_get_path` | キー、既定値（絶対パス） | 相対パスを、その項目の基準ディレクトリで絶対パスに変換して返す。未設定なら既定値（NULL なら必須として `exit(2)`） |
| 配備 | `rd_install_prefix`、`rd_install_path` | —、`<prefix>` からの相対パス | 実行ファイルの位置から `<prefix>` を求め、その下のパスを返す（2.3） |
| ネットワーク | `rd_interface_has_ipv4` | IF 名、IPv4 アドレス | `getifaddrs` で、その IF にアドレスがあるかを返す |
| ネットワーク | `rd_route_source_address` | 宛先 IPv4、ポート | UDP ソケットを `connect` し（パケットは送らない）、`getsockname` で、カーネルが選ぶ送信元アドレスを返す |
| ログ | `rd_log_start_tee` | ディレクトリ、名前 | stdout/stderr をパイプに付け替え、tee スレッド（`tee_thread_main`）が端末と `<dir>/<name>-<時刻>.log`（0600）へ写す。OSS の出力も含む。`rd-switch` と `rd-radius` が使う |
| ログ | `rd_log_start_dual` | ディレクトリ、名前 | ログファイルだけを開く。`rd_log` の行を端末とファイルへ書く。`rd-supplicant` が使う（OSS のログは別ファイル） |
| ログ | `rd_log` | タグ、書式 | `YYYY-mm-ddTHH:MM:SS.uuuuuu [タグ] 本文` の1行を書く |
| ログ | `rd_event` | タグ、段階、対象、結果、理由の書式 | 判定用の事象ログを、`rd_log` の1行として `事象 段階=… 対象=… 結果=… 理由=…` の形で書く（3.3） |
| ログ | `rd_log_close` | — | tee を止めて（`tee_stop_pipe` パイプに1バイト書き、スレッドを join）、ログファイルを閉じる。`atexit` でも呼ばれる。fork した子プロセス（`tee_owner_pid` と異なる PID）では何もしない |
| 秘密 | `rd_read_secret_file` | パス、バッファ | ファイルを読み、末尾の改行を除く。group/world の権限があるファイルや空のファイルは拒否する |
| 秘密 | `rd_secure_wipe` | ポインタ、長さ | `explicit_bzero`（glibc）で 0 を書き、最適化で消されないようにする |
| 秘密 | `rd_is_hex_string` | 文字列、最小長・最大長 | 偶数長の 16 進文字列かを判定する（CAK 32〜64 文字、CKN 2〜64 文字） |
| テンプレート | `rd_render_template_file` | テンプレートのパス、`struct rd_template_var` 配列 | `@NAME@`（英大文字・数字・`_`）を値に置換した文字列を返す。未定義の名前はエラーで、途中結果は消去する。形式に合わない `@` はそのまま出す |
| テンプレート | `rd_create_memfd_file` | 名前、内容 | `memfd_create(MFD_CLOEXEC)` に内容を書いて先頭に戻し、fd を返す。パスには `/proc/self/fd/N` が入る |
| その他 | `rd_make_private_directories` | パス | `mkdir -p` 相当。作るディレクトリのモードは 0700 |

### 3.2 ログの排他と終了処理

- tee スレッドとメインスレッドは、ログファイルへの書き込みを `log_lock`（pthread mutex）で排他する。
- `tee_thread_main` は `poll` で、データ用パイプ（`tee_data_pipe[0]`）と停止用パイプ（`tee_stop_pipe[0]`）を待つ。停止要求を受けると、読み取り側を非ブロックにしてバッファ済みの分だけを写して終わる。組み込みライブラリが書き込み側の複製を持ち続けても終了できるようにするため。
- FreeRADIUS は起動時に、デバッガの有無を調べるため子プロセスを fork する（`fr_store_debug_state`）。その子が `exit()` しても、`rd_log_close` は `tee_owner_pid` を見て親の tee を止めない。

### 3.3 事象ログ（試験の判定用）

既存の英語のログ行（試験スクリプトが参照する `final EAP success confirmed`、`disconnect complete`、`port X authorized (station …) -> open` など）は変えず、判定に使う状態の変化だけを日本語の事象ログとして足す。フレームごとの記録は出さない。秘密の値（秘密鍵、CAK、CKN、SAK、RADIUS 共有秘密）は渡さない。

```
<時刻> [<タグ>] 事象 段階=<処理段階> 対象=<端末またはポート>/<端末 MAC> 結果=<結果> 理由=<取得できた理由、または観測できた事実>
```

同じ接続は、時刻と端末のアクセス NIC の MAC で突き合わせる（端末: `対象=A/52:54:…`、Switch: `対象=<ポート>/52:54:…`、RADIUS: `calling=52-54-…`）。

| 役割 | 段階 | 出す契機と、理由に入れるもの |
| --- | --- | --- |
| 端末 | 接続、EAP | 接続の開始（Identity、期待するサーバー名、期限）。Authenticator からの EAP 要求（回数） |
| 端末 | EAP-TLS サーバー証明書検証 | wpa_supplicant の `CTRL-EVENT-EAP-STATUS`（remote certificate verification）と `CTRL-EVENT-EAP-TLS-CERT-ERROR`（reason、depth、subject、err）。成功時は確認した内容 |
| 端末 | EAP-TLS | 成功（EAP-Success）。失敗（端末が拒否した理由、送受信した TLS アラート。理由を取れない場合は「TLS 交換の後に EAP-Failure」という事実）。タイムアウト（EAP 開始・EAP-Failure の回数、サーバー証明書の検証の到達、wpa_state、最後の理由） |
| 端末 | ポート認可（端末側）、MKA | 最終 EAP 成功の確認、KaY の起動・起動失敗 |
| 端末 | MKA/SA | live/potential peer 数、Key Server、送受信 SA 数が変わったとき（200 ms ごとの `on_periodic_tick` で比べる）。KaY 起動から 60 秒たっても送受信 SA がそろわないとき 1 回だけ「タイムアウト」（動作は変えない。OSS ログ中の ICV 不一致の件数を添える） |
| 端末 | 切断 | Logoff 送信・停止の別、契機（メニュー、認証タイムアウト、シグナル）、直前の状態と SA 数 |
| Switch | 802.1X、802.1X 認証 | hostapd のログ通知（`hostapd_logger` のコールバック）から分類する。EAPOL-Logoff の受信、認証の成功・失敗と、その認証での RADIUS 要求・応答・再送の件数 |
| Switch | ポート認可 | 認可（開）・解除（閉）と契機（802.1X 認証成功、EAPOL-Logoff、hostapd による削除、リース更新の失敗） |
| Switch | RADIUS 要求 | 再送（応答待ち）ごとと、`No response from Authentication server` のとき。応答が届く間は出さない |
| RADIUS | RADIUS 稼働 | 待ち受けの開始と停止（rd-radius） |
| RADIUS | 認可（証明書の CN）、認証・認可 | `decisions.log` の `authz` 行（証明書の検証を通った後の認可判定と理由、証明書の CN・発行者・有効期限・シリアル）と、`accept`・`reject` 行の末尾（拒否は `Module-Failure-Message` の先頭） |

ポート・種別ごとの入出力は、常時のログには出さず、試験の前後に `switch-observe.sh snap/diff` で集計する。

1 つの接続で追える項目:

| 項目 | 端末 | Switch | RADIUS |
| --- | --- | --- | --- |
| 時刻 | 行頭（マイクロ秒、ISO 8601） | 行頭（同左） | `decisions.log` の行頭（秒） |
| 端末・ポート | `対象=<ID>/<アクセス NIC の MAC>` | `対象=<ポートの NIC>/<端末 MAC>` | `user=<EAP Identity>`、`calling=<端末 MAC（ハイフン区切り、大文字）>`、`nas=<ポートの NIC>` |
| 処理段階 | 接続、EAP、EAP-TLS サーバー証明書検証、EAP-TLS、ポート認可（端末側）、MKA、MKA/SA、切断 | 802.1X、802.1X 認証、RADIUS 要求、ポート認可 | 認可（証明書の CN）、認証・認可、RADIUS 稼働 |
| 結果 | 開始、成功、失敗、タイムアウト、TLSアラート送信/受信、Authorized、送受信SA有効、対向確認済み・SA待ち、対向喪失、対向未確認、停止 など | 成功、失敗、再送（応答待ち）、応答なし、EAPOL-Logoff受信、認可（開）、解除（閉）、開けない | 許可、拒否、受理、待受開始、停止 |
| 理由 | 端末が取得できた理由（証明書検証のエラー、TLS アラート）。取れない場合は観測した事実（「TLS 交換の後に EAP-Failure を受信」、EAP 開始・失敗の回数、wpa_state、ICV 不一致の件数） | 契機（認証成功、Logoff、hostapd による削除）、RADIUS の要求・応答・再送の件数 | `Module-Failure-Message` の先頭、CN の認可の理由、証明書の CN・発行者・有効期限・シリアル |

例（QEMU 4 台の T06 R1 の準備で、端末 A が接続したとき。行の一部を省いた）:

```
2026-12-12T05:46:54.946562 [supplicant A] 事象 段階=接続 対象=A/52:54:00:a0:00:01 結果=開始 理由=EAP-TLS を開始（Identity=A、期待するサーバー名=radius.rd-lab.test、期限 30 秒）
2026-12-12T05:46:56.972557 [supplicant A] 事象 段階=EAP-TLS サーバー証明書検証 対象=A/52:54:00:a0:00:01 結果=成功 理由=CA への連鎖・有効期限・サーバー名（radius.rd-lab.test）を確認
2026-12-12 05:46:56 authz user=A calling=52-54-00-A0-00-01 事象 段階=認可（証明書の CN） 結果=許可 理由=CN が既知の端末で、EAP Identity と一致 証明書CN=A 発行者=/CN=rd_lab Local CA …
2026-12-12 05:46:56 accept user=A nas=ens4 nas_ip=192.0.2.2 nas_port_id= calling=52-54-00-A0-00-01 事象 段階=認証・認可 結果=受理 理由=EAP-TLS 成功と認可
2026-12-12T05:46:56.978143 [switch] 事象 段階=ポート認可 対象=ens4/52:54:00:a0:00:01 結果=認可（開） 理由=契機=802.1X 認証成功（RADIUS Access-Accept）
2026-12-12T05:46:56.978164 [switch] 事象 段階=802.1X 認証 対象=ens4/52:54:00:a0:00:01 結果=成功 理由=RADIUS Access-Accept。要求 6 件、応答 6 件、再送 0 件
2026-12-12T05:46:56.978462 [supplicant A] 事象 段階=EAP-TLS 対象=A/52:54:00:a0:00:01 結果=成功 理由=EAP-Success を受信（サーバー証明書の検証=成功）
2026-12-12T05:46:56.983683 [supplicant A] 事象 段階=MKA 対象=A/52:54:00:a0:00:01 結果=開始 理由=自端末の最終 EAP 成功の後に KaY を起動（事前共有 CAK/CKN。値は出力しない）
2026-12-12T05:47:04.404929 [supplicant A] 事象 段階=MKA/SA 対象=A/52:54:00:a0:00:01 結果=送受信SA有効 理由=live=1 potential=0 key_server=yes tx_sa=1 rx_sa=1（前: live=1 tx_sa=0 rx_sa=0）
```

既知の集計不具合: Switch の「802.1X 認証」の RADIUS 要求・応答・再送の件数（`struct access_port` の `radius_requests_sent`、`radius_responses_received`、`radius_retransmissions`）は、認証の成功・失敗の事象を出したときにだけ 0 に戻す。RADIUS の応答がないまま端末側がタイムアウトした試行の件数は、そのポートの次の認証の行に足される（QEMU 4 台の T06 復帰時に `要求 7 件、応答 6 件、再送 3 件` などを観測）。判定には使っておらず、未修正。直すときは、Authenticator が新しい認証を始めた時点（EAP-Request/Identity の送信、または `deauthenticated` の事象）で 0 に戻す。

`decisions.log` の行頭（`<時刻> accept|reject user=… nas=… nas_ip=… nas_port_id=… calling=…`）は変えていない。認可の理由の分類は `check-eap-tls` の中で `control:Tmp-String-0/1` に入れるだけで、判定の条件は変えていない。

## 4. supplicant（`src/supplicant/main.c`）

### 4.1 データと設定

プロセス全体の状態は静的構造体 `st` に置く。

| メンバー | 内容 |
| --- | --- |
| `global` | `wpa_supplicant_init` が返す `struct wpa_global` |
| `auth` | wired ドライバの認証用インターフェース（`struct wpa_supplicant`）。未接続時は NULL |
| `kay` | macsec_linux ドライバの KaY 用インターフェース。KaY 停止時は NULL |
| `eap_success_seen` | 現在の EAP 交換で EAP-Success イベントを受けたか |
| `connect_time` | 接続開始の時刻（認証タイムアウトの起点） |
| `state` | 直近に表示した状態の文字列 |

| 設定キー（`src/supplicant/etc/terminal-{a,b}.conf.example`） | 既定値 | 用途 |
| --- | --- | --- |
| `identity` | 必須 | EAP Identity。証明書の CN と一致させる（A/B） |
| `access_if` | 必須 | Switch につないだ物理 NIC（例 `enp1s0`）。起動時に存在を確かめる |
| `macsec_addr` | 必須 | MACsec IF に付ける IPv4 アドレス/プレフィックス長 |
| `radius_server_name` | 必須 | サーバー証明書の照合名（`domain_match`） |
| `bundle` | 必須 | 自端末の秘密バンドルのディレクトリ |
| `template_dir` | `<prefix>/templates` | `auth.conf`、`kay.conf` の場所 |
| `auth_timeout` | 30 | 接続から最終 EAP 成功までの上限（秒） |
| `eapol_start_period` | 5 | 未認証の間に EAPOL-Start を再送する間隔（秒、最小 1） |
| `log_dir` | `<prefix>/var/log`（例の設定では `/var/log/rd_lab`） | ログの出力先 |

### 4.2 主要関数

| 関数 | 処理 | 呼び出す OSS・OS の機能 |
| --- | --- | --- |
| `main` | 設定読み込み → `rd_log_start_dual` → `access_if` の存在確認（`if_nametoindex`。なければ `access_if ... not found` で終了）→ wpa_supplicant の初期化 → メッセージコールバックと標準入力の登録 → 200 ms 周期の `on_periodic_tick` を登録 → メニュー表示 → イベントループ → 後始末 | `wpa_supplicant_init`、`wpa_msg_register_cb`、`eloop_register_read_sock`、`eloop_register_timeout`、`wpa_supplicant_run`、`wpa_supplicant_deinit` |
| `add_wpa_interface` | テンプレートを展開し、memfd 経由で wpa_supplicant にインターフェースを追加する。展開した文字列は消去し、fd は追加後に閉じる | `rd_render_template_file`、`rd_create_memfd_file`、`wpa_supplicant_add_iface` |
| `connect_access_port` | 認証用インターフェース（driver `wired`、`auth.conf`）を追加し、EAPOL-Start の再送を設定する | `bring_interface_up`（`SIOCSIFFLAGS`）、`eapol_sm_configure` |
| `start_kay` | `mka.cak`、`mka.ckn` を読んで検査し、KaY 用インターフェース（driver `macsec_linux`、`kay.conf`）を追加する。CAK のバッファは消去する | `rd_read_secret_file`、`rd_is_hex_string`、`wpa_supplicant_add_iface`（内部で `ieee802_1x_create_preshared_mka`） |
| `disconnect_access_port(mode)` | `mode` が `DISCONNECT_LOGOFF` なら EAPOL-Logoff を送る。KaY、認証の順にインターフェースを外す | `eapol_sm_notify_logoff`、`wpa_supplicant_remove_iface` |
| `on_wpa_message` | 認証用インターフェースのイベントだけを見る。`CTRL-EVENT-EAP-STARTED` で成功フラグを下ろし、`-SUCCESS` で立て、`-FAILURE` で下ろす | `wpa_msg_register_cb` のコールバック |
| `on_periodic_tick` | 最終 EAP 成功の判定と KaY の起動、認証タイムアウト、MACsec IF のアドレス付与、状態の更新を行い、200 ms 後に自身を再登録する | `os_get_reltime`、`os_reltime_expired` |
| `is_port_authorized` | 最終 EAP 成功を判定する（4.3） | `eapol_sm_failed` |
| `collect_mka_sa_summary` | KaY の principal 参加者について、`live_peers` の数、有効な送信 SA（`in_use && enable_transmit`）、有効な受信 SA（`in_use && enable_receive`）を数える | `ieee802_1x_kay_i.h` の `participant_list`、`txsc->sa_list`、`rxsc_list` |
| `derive_connection_state`、`update_connection_state` | 4 状態を判定し、変化したら `state: X -> Y` をログに出す | — |
| `find_kay_macsec_interface` | `/sys/class/net/*/lower_<access_if>` があり、`uevent` が `DEVTYPE=macsec` の IF を探す | sysfs |
| `ensure_macsec_interface_address` | MACsec IF に設定のアドレスがなければ付与して up にする | `SIOCGIFADDR`、`SIOCSIFADDR`、`SIOCSIFNETMASK` |
| `print_status` | 状態ブロックを表示する（4.6） | `eapol_sm_get_method_name`、`wpa_supplicant_state_txt` |
| `on_stdin_readable`、`print_menu` | 行単位で番号を読み、操作を呼ぶ。EOF でメニューを無効にする | `eloop_unregister_read_sock` |

`eapol_sm_get_status` は、上流では `CONFIG_CTRL_IFACE` のときだけビルドされる。制御インターフェースを含めない構成では使えないため、最終 EAP 成功の判定には使わない。

### 4.3 初期化から MKA 起動まで

```mermaid
sequenceDiagram
    participant U as 操作者
    participant M as src/supplicant/main.c
    participant W as 組み込み wpa_supplicant
    participant K as Linux カーネル
    M->>W: wpa_supplicant_init（INFO、ログファイル）
    M->>W: wpa_msg_register_cb(on_wpa_message)
    U->>M: 1) 接続
    M->>W: add_wpa_interface("wired", auth.conf を memfd で)
    M->>W: eapol_sm_configure(startPeriod, maxStart)
    W-->>M: on_wpa_message: CTRL-EVENT-EAP-STARTED
    W-->>M: on_wpa_message: CTRL-EVENT-EAP-SUCCESS
    loop on_periodic_tick（200 ms）
        M->>M: is_port_authorized()?
    end
    M->>W: start_kay: add_wpa_interface("macsec_linux", kay.conf を memfd で)
    W->>K: MACsec IF（macsec0）と SC/SA を作成
    M->>K: ensure_macsec_interface_address
    W-->>M: collect_mka_sa_summary: 送信 SA・受信 SA が有効
    M->>M: state: authenticated-waiting-mka -> sa-ready
```

- **最終 EAP 成功の判定**（`is_port_authorized`）: 次の3条件をすべて満たすこと。
  1. `eap_success_seen` が真。
  2. `wpa_state == WPA_COMPLETED`。`auth.conf` の `eapol_flags=0` の有線 802.1X では、COMPLETED にはサプリカントポートの Authorized と同時に入る。
  3. `eapol_sm_failed` が偽。
- **KaY の起動**（`on_periodic_tick`）: 認証用インターフェースがあり、KaY がまだなく、`is_port_authorized()` が真のときに1回だけ `start_kay` を呼ぶ。もう一方の端末の状態は見ない。
- **MKA の動作**: KaY 用インターフェースを追加すると、wpa_supplicant が `kay.conf` の `mka_cak`/`mka_ckn` から `ieee802_1x_create_preshared_mka` で MKA の参加者を作る。鍵サーバーの選出、SAK の生成と配布、SA の設定は OSS に任せる。ポリシー: `macsec_policy=1`、`macsec_integ_only=0`（暗号化あり）、`macsec_replay_protect=1`、`macsec_replay_window=0`。カーネルの受信検証は strict。暗号スイートは指定しない（`macsec_csindex` 未指定。wpa_supplicant 2.12 の既定 0 = `src/pae/ieee802_1x_kay.c` の `cipher_suite_tbl[0]` = GCM-AES-128、ICV 16 バイト）。暗号化・受信検証・リプレイ判定はカーネルの MACsec（offload なし）が行い、その結果は `ip -s macsec show` の受信統計に出る: 完全性検証の失敗は `InPktsNotValid`、リプレイ判定は `InPktsLate`（復号の前に PN で判定）、受理は `InPktsOK`。rd-supplicant はこれらの統計を読まず、事象ログにも出さない（T09・T10 は試験スクリプトが直接読む）。
- **SAK の世代交代**: OSS（組み込み wpa_supplicant 2.12 の KaY）の既定のままで、rd_lab は契機を足していない。鍵サーバーは、SAK Use を作るたびに自分の送信 SA の次の PN（カーネルから `secy_get_transmit_next_pn` で読む）と受信の最小 PN、相手の SAK Use の LPN を `pn_exhaustion`（0xC0000000）と比べ、超えていれば新しい SAK を作って配る（ログ `KaY: My OLPN exhaustion` / `My LLPN exhaustion` / `Peer LPN exhaustion`）。ほかの契機は鍵サーバーの選出・参加者の変化と暗号スイートの変更で、`ieee802_1x_kay_new_sak()` は 2.12 に呼び出し元がない。直前の配布から `MKA_LIFE_TIME`（6 秒）たつまでは作らない（`Life time has not elapsed since prior SAK distributed`）。新しい SAK は次の AN（0 → 1 → 2 → 3 → 0）に入り、両端は新しい受信 SA を入れて送信の使用中 AN を切り替え、旧 SA を `MKA_SAK_RETIRE_TIME`（3 秒）の後に消す（T11 では 0.2 秒の分解能で、新旧の SA が重なる期間と約 3 秒後の退役を観測した。0.2 秒より細かい順序は確かめていない）。MACsec IF と MKA の参加者（MI）は作り直さない。rd-supplicant の `collect_mka_sa_summary` は送受信 SA の数の変化を事象 `段階=MKA/SA`（`tx_sa=1 → 2 → 1`）として出すが、AN・PN・鍵識別子は出さない。T11 はそれらを `ip macsec show` の SA の行で観測する。そこに出る `key` は鍵識別子 KI（鍵サーバーの MI 12 バイト＋鍵番号 KN 4 バイト）で、SAK の値ではない。端末の「4) 再接続」は、KaY と MACsec IF を撤去して EAP-TLS からやり直すので、MKA の参加者と MACsec IF（ifindex）が作り直され、接続中の世代交代とは区別できる。CAK/CKN の切り替えは T11 の対象外。
- **送受信 SA の成立**: `collect_mka_sa_summary` で、有効な送信 SA と受信 SA がどちらも 1 以上なら `sa-ready` とする。

### 4.4 切断・再接続・終了

| 操作・事象 | 処理（`src/supplicant/main.c`） | Logoff |
| --- | --- | --- |
| 3) 切断 | `disconnect_access_port(DISCONNECT_LOGOFF)`: `eapol_sm_notify_logoff(auth->eapol, true)` → `remove_wpa_interface(&supplicant.kay)`（MACsec IF と SA はドライバが削除する） → MACsec IF が残っていないかログに出す → `remove_wpa_interface(&supplicant.auth)` | 送る |
| 4) 再接続 | `disconnect_access_port(DISCONNECT_LOGOFF)` の後に `connect_access_port()` | 送る |
| 0) 終了 | `disconnect_access_port(DISCONNECT_STOP)` → `eloop_terminate` | 送らない |
| SIGINT / SIGTERM | `wpa_supplicant_run` が終わった後、`main` が `disconnect_access_port(DISCONNECT_STOP)` → `wpa_supplicant_deinit` → `rd_log_close` | 送らない |
| 認証タイムアウト | `on_periodic_tick` が `disconnect_access_port(DISCONNECT_STOP)` | 送らない |
| 標準入力の EOF | `on_stdin_readable` が読み取りを外し、ログを出して動き続ける | — |

Logoff の直後は、Authenticator が前のセッションを片付けている途中のことがある。hostapd は Logoff の数秒後に端末の情報を消すので、その間に届いた最初の EAPOL-Start は捨てられることがある。このため `connect_access_port` は、`eapol_sm_configure(sm, -1, -1, eapol_start_period, auth_timeout / eapol_start_period + 1)` で、`auth_timeout` 内に EAPOL-Start を再送させる。

### 4.5 タイムアウトと失敗

| 事象 | 処理 |
| --- | --- |
| `auth_timeout` 秒以内に最終 EAP 成功がない | `on_periodic_tick`: `EAP did not succeed within N s; KaY not started` を出して `disconnect_access_port(DISCONNECT_STOP)` |
| EAP-Failure | `on_wpa_message`: 成功フラグを下ろしてログを出す。再試行は wpa_supplicant に任せ、上限は `auth_timeout` |
| CAK/CKN ファイルが不正（権限、空、16 進でない、長さ） | `start_kay`: `KaY not started: invalid CAK file` などを出し、KaY を起動しない（状態は `authenticated-waiting-mka` のまま） |
| テンプレートの未定義プレースホルダ、memfd の失敗、インターフェース追加の失敗 | `add_wpa_interface` が NULL を返す。`connect: failed to start EAP-TLS interface` または `KaY failed to start` を出す |
| 必須設定の欠落 | `rd_config_get_required` が `exit(2)` |

### 4.6 状態表示（メニュー 2）

```
status: state=<disconnected|authenticating|authenticated-waiting-mka|sa-ready>
  auth: wpa_state=<..> eap_success_event=<yes|no> eapol_failed=<yes|no> method=<..> port=<Authorized|Unauthorized>
  kay: running principal=<yes|no> live_peers=<n> key_server=<yes|no> tx_sa_on=<n> rx_sa_on=<n>
  kay policy: protect=<on|off> encrypt=<on|off> validate=<disabled|checked|strict> replay=<on|off> window=<n>
  macsec_if=<IF名|none>
```

認証を止めているときは `auth: stopped`、KaY を止めているときは `kay: stopped` を表示し、`kay policy` 行は出さない。

## 5. switch（`src/switch/main.c`）

構成 B（Linux 4 台、予備確認 B-L）専用。構成 A の商用 Switch は製品の標準機能を使い、このプログラムは使わない。

### 5.1 設定

| 設定キー（`src/switch/etc/switch.conf.example`） | 既定値 | 用途 |
| --- | --- | --- |
| `port_a`、`port_b` | 必須 | 端末 A、端末 B をつなぐアクセス NIC（例 `enp1s0`、`enp2s0`）。IP は付けない |
| `bridge` | `br0` | 作成または利用するブリッジ |
| `radius_if` | 必須 | RADIUS への NIC（例 `enp3s0`）。ブリッジに入れない。hostapd の `radius_client_dev` |
| `nas_addr` | 必須 | `radius_if` に OS で付けた NAS のアドレス。`own_ip_addr` と `radius_client_addr`（RADIUS の送信元） |
| `radius_addr`、`radius_port` | 必須、1812 | RADIUS サーバー |
| `secret_file` | 必須 | RADIUS 共有秘密のファイル |
| `lease` | 10（最小 3） | 開いたポートのリース秒数 |
| `template_dir` | `<prefix>/templates` | `hostapd.conf`、`port.nft` の場所 |
| `log_dir` | `<prefix>/var/log`（例の設定では `/var/log/rd_lab`） | ログの出力先 |

ポートごとの状態は `struct access_port`（`ifname`、カウンタ名用の `label`、`iface`、認可済み端末数 `authorized_stations`、開閉 `is_open`）に持つ。

### 5.2 初期化の順序（`main`）

0. **NIC と経路の確認**（`check_network_topology`）。次のどれかを満たさなければ、nft にもブリッジにも触れずに終了コード 1 で終わる。
   - `port_a`・`port_b`・`radius_if` が存在し（`if_nametoindex`）、互いに異なり、ブリッジ名とも異なること。
   - `rd_interface_has_ipv4(radius_if, nas_addr)` が真であること。
   - `rd_route_source_address(radius_addr)` が `nas_addr` と一致すること。

   満たせば、`access NICs A=... B=...; RADIUS ... via ... from ...` をログに出す。
1. **ポートを閉じる**: `build_ruleset` が `port.nft` に、カウンタ定義と観測用ルールを差し込む。`run_nft_command`（`nft_run_cmd_from_buffer`）で、テーブル `bridge rd_lab` を一括で作り直す。`auth_ports` は空で、`forward` チェーンの policy は drop。どのポートもブリッジに入れる前に、この状態にする。
2. **ブリッジ**（`setup_bridge`）: `SIOCBRADDBR` で作成し、`group_fwd_mask=8`（PAE グループアドレスを転送対象にし、可否は nft で決める）、`stp_state=0`、IPv6 無効を設定する。`SIOCBRADDIF` で2ポートを加え、`SIOCSIFFLAGS` で up にする。
3. **hostapd**: `hostapd_logger_register_cb(on_hostapd_log)`、`eap_server_register_methods`、`eloop_init`、`random_init`、`eloop_register_signal_terminate(on_terminate_signal)` を呼ぶ。`struct hapd_interfaces` に `hostapd_config_read`、`hostapd_reload_config`、`hostapd_for_each_interface`、自作の `init_wired_driver` を `driver_init` に設定する。
4. **ポートごとの NAS**（`create_port_interface`）: `hostapd.conf` を展開する（`PORT`、`NAS_ADDR`、`RADIUS_ADDR`、`RADIUS_PORT`、`RADIUS_SECRET`、`RADIUS_IF`）。テンプレートの `radius_client_addr` と `radius_client_dev` により、hostapd の RADIUS ソケットは `nas_addr` に bind され、`radius_if` に `SO_BINDTODEVICE` される（上流 `src/radius/radius_client.c`）。memfd で `hostapd_init` に渡し、`bss[0]->sta_authorized_cb = on_station_authorized` を設定する。展開した文字列と秘密のバッファは消去する。
5. **ドライバと起動**: `init_wired_driver` が wired ドライバの `hapd_init`（`use_pae_group_addr`、IF 名、自 MAC）と `get_capa` を呼ぶ。これは hostapd main.c の static な `hostapd_driver_init` のうち、MLD を使わない有線ポートに当てはまる部分。その後、`hostapd_setup_interface` を呼ぶ。
6. リース更新タイマー（`on_lease_refresh`、`lease/3` 秒ごと）を登録して `ready: embedded hostapd ...` を出し、`eloop_run` に入る。

### 5.3 nftables のルール（`src/switch/templates/port.nft` と `build_ruleset`）

| チェーン | フック・優先度 | 内容 |
| --- | --- | --- |
| `obs_in` | prerouting −350 | 入力カウンタ `in_<a|b>_<eapol|mka|macsec|plain>`（アクセスポート別） |
| `eapol_local` | prerouting −300 | 認証 EAPOL（0x888E、type≠5）を `meta broute set 1` でブリッジから外し、そのポートの hostapd に渡す |
| `forward` | forward 0、policy drop | `iifname @auth_ports oifname @auth_ports` の MACsec（0x88E5）と MKA（0x888E、type 5）だけを accept する |
| `obs_out` | forward 100 | `forward` が受け入れたフレームだけを、出力カウンタ `out_<a|b>_<種別>` で数える |

- 種別の判定: `eapol` は `0x888e @ll,120,8 != 5`、`mka` は `0x888e @ll,120,8 5`、`macsec` は `0x88e5`、`plain` は `!= { 0x888e, 0x88e5 }`。
- 出力を forward の後段で数えるのは、ブリッジの postrouting では入力デバイスがなく、転送したフレームとブリッジ自身のフレームを区別できないため。

### 5.4 認可の反映（`on_station_authorized`、`on_lease_refresh`）

```mermaid
sequenceDiagram
    participant T as 端末
    participant H as 組み込み hostapd（ポートX）
    participant M as src/switch/main.c
    participant N as nftables
    T->>H: EAP（RADIUS 中継）→ Access-Accept
    H->>M: sta_authorized_cb(authorized=1)<br/>（ap_sta_set_authorized_event から）
    M->>N: add element auth_ports { "X" timeout <lease>s }
    loop lease/3 秒ごと
        M->>N: delete + add（1 バッチでリース更新）
    end
    T->>H: EAPOL-Logoff
    H->>M: sta_authorized_cb(authorized=0)
    M->>N: delete element auth_ports { "X" }
```

- ポートごとに認可済み端末数を数え、0 → 1 で開き、1 → 0 で閉じる。開くのに失敗したらログを出して閉じたままにする。
- 閉じる操作（`close_port`）が失敗したら `close_all_ports`（`flush set`）で全ポートを閉じる。リース更新が失敗したポートも閉じる。
- `rd-switch` が異常終了すると更新が止まり、各要素は `lease` 秒後に nft から消える（fail-closed）。

### 5.5 終了と資源の解放

`eloop_run` が SIGINT/SIGTERM（`on_terminate_signal`）で終わると、次の順で解放する。

1. `close_all_ports`（`ports closed (forward policy drop remains)`）。テーブルと drop の policy は残す。
2. `eloop_cancel_timeout(on_lease_refresh)`。
3. 各 IF について `hostapd_interface_deinit_free`。
4. ドライバの `global_deinit`、`random_deinit`、`eloop_destroy`、`eap_server_unregister_methods`、`nft_ctx_free`、`os_program_deinit`。

起動途中の失敗（ルールの読み込み、ブリッジ、秘密、hostapd の設定や起動）でも、ポートを閉じてから終了コード 1 で終わる。`check_network_topology` の失敗は、ルールを読み込む前なので nft に触れない。

## 6. radius（`src/radius/main.c`）

### 6.1 設定と raddb

| 設定キー（`src/radius/etc/radius.conf.example`） | 既定値 | raddb への渡し方 |
| --- | --- | --- |
| `raddb` | `<prefix>/raddb` | `set_radius_dir` と `$ENV{RD_RADDB}` |
| `bundle` | 必須 | `$ENV{RD_RADIUS_BUNDLE}`（サーバー証明書・鍵・CA） |
| `listen_if` | 任意 | 指定すると、`listen_addr` がその NIC にあることを起動時に確かめる（`rd_interface_has_ipv4`） |
| `listen_addr`、`port` | 必須、1812 | `$ENV{RD_RADIUS_LISTEN_ADDR}`、`$ENV{RD_RADIUS_PORT}` |
| `nas_addr` | 必須 | `$ENV{RD_NAS_ADDR}`（唯一のクライアント） |
| `run_dir` | `<prefix>/var/run` | `$ENV{RD_RUN_DIR}`（pid、`decisions.log`） |
| `log_dir` | `<prefix>/var/log` | tee のログファイル |
| `libdir`、`dictdir` | `<prefix>/lib`、`<prefix>/share/freeradius` | `$ENV{RD_RADIUS_LIBDIR}`、`main_config.dictionary_dir` |
| （`bundle/radius.secret`） | — | `$ENV{RD_RADIUS_SECRET}`（解析後に削除する） |

raddb（`src/radius/raddb/`。配布物では `<prefix>/raddb/`）は静的ファイルで、次のように構成する。

- `clients.conf`: NAS は1台。`require_message_authenticator = yes`。
- `mods-enabled/eap`: EAP-TLS のみ、TLS 1.3 のみ、セッションキャッシュなし。証明書の検証後に `check-eap-tls` を呼ぶ。
- `sites-enabled/rd_lab`:
  - `authorize` は `eap` の `ok`/`updated` で戻り、それ以外は Reject にする。
  - `check-eap-tls` は、`TLS-Client-Cert-Common-Name == User-Name` で、かつ `User-Name` が `A` または `B` のときだけ Accept にする。
  - `post-auth` は `linelog` で判定を1行残す。

### 6.2 起動手順（`main`）

`radiusd -f -l stdout -n radiusd -d RADDB` と同じ初期化を、固定の順序で行う。上流の `src/main/radiusd.c` の `main` に対応する。

1. 設定を読み、`run_dir` を作り、`rd_log_start_tee` を開始する。`unsetenv("FR_LIBRARY_PATH")` を呼び、`listen_if` を指定していれば `listen_addr` を確かめる。`listen ...; NAS ...; libdir ...; dictdir ...; raddb ...` をログに出す。秘密を読み、`RD_*` の環境変数を設定してから、秘密のバッファを消去する。
2. `talloc_init`、`set_radius_dir`、`main_config` の初期値を設定する（デーモン化なし、辞書のディレクトリ）。`fr_log_fp = stdout` と `default_log` を stdout に向ける。
3. `fr_check_lib_magic`、`rad_check_lib_magic`、`ssl_check_consistency` を呼ぶ。続いて `talloc_disable_null_tracking`、`fr_store_debug_state`、`tls_global_init`。
4. `main_config_init` で raddb を解析した直後に、`unsetenv("RD_RADIUS_SECRET")` を呼ぶ（失敗時も同じ）。
5. `fr_talloc_fault_setup`、`radius_event_init`、`modules_init`（rlm_eap、rlm_linelog などを dlopen）、`radlog_init`、`radius_event_start` を呼ぶ。
6. `fr_set_signal(SIGTERM/SIGINT, on_fatal_signal)` を設定し、SIGHUP と SIGPIPE は無視する。続いて `radius_stats_init`、`fr_state_init`。
7. `radius_event_process` を回す。戻り値 `0x80`（HUP）は無視して続ける。

`on_fatal_signal` は、自プロセスなら `radius_signal_self(RADIUS_SIGNAL_SELF_TERM)` でイベントループを止める。子プロセスなら `_exit` で終わる。上流の radiusd 本体が定義するグローバル変数（`radacct_dir`、`radlog_dir`、`log_stripped_names`、`radiusd_version`）は `src/radius/main.c` で定義する。

### 6.3 終了と資源の解放

`radius_event_process` から戻ると、次の順で解放する。

1. SIGTERM を無視にする。
2. `radius_event_free`、`modules_free`、`xlat_free`、`fr_state_delete`、`main_config_free`、`tls_global_cleanup`、`talloc_free`。
3. `stopped (status N)` を出して `rd_log_close` を呼ぶ。

起動中のエラーは `EXIT_FAILURE` で終わる。

## 7. 鍵と秘密の扱い

| 秘密 | 発行時の置き場所 → 配布先 | 読む役割 | OSS への渡し方 | メモリ上の後始末 |
| --- | --- | --- | --- | --- |
| 端末の秘密鍵 `client.key` | `secrets/<a|b>/` → 端末 A/B の `bundle`（例 `/etc/rd_lab/secrets/a`） | supplicant | `auth.conf` の `private_key` にパスだけを書く。鍵は OpenSSL が読む | OSS が保持 |
| CAK `mka.cak`、CKN `mka.ckn` | `secrets/<a|b>/` → 同上 | supplicant | `kay.conf` を展開し、memfd（`/proc/self/fd/N`）で渡す | 展開した文字列と CAK のバッファを `rd_secure_wipe`。memfd は解析後に閉じる |
| RADIUS 共有秘密 `radius.secret` | `secrets/switch/` → Linux Switch の `secret_file`（構成 A では商用 Switch に手で設定）。`secrets/radius/` → RADIUS の `bundle` | switch、radius | switch: `hostapd.conf` を展開して memfd で渡す。radius: 環境変数 `RD_RADIUS_SECRET` | switch: 展開した文字列と秘密のバッファを `rd_secure_wipe`。radius: 秘密のバッファを `rd_secure_wipe`、解析後に `unsetenv` |
| RADIUS サーバーの秘密鍵 `radius.key` | `secrets/radius/` → RADIUS の `bundle` | radius | `mods-enabled/eap` の `private_key_file` にパスを書く | OSS が保持 |
| CA の秘密鍵 | `secrets/issuer/`（配布しない） | どの実行ファイルも読まない | — | 発行用ホストに残す |

- 発行: `scripts/pki.sh init` は、EC P-256 の鍵、有効期間 `PKI_DAYS`（既定 90 日）、RADIUS 共有秘密（128 bit の hex）、CAK（256 bit）、CKN（128 bit）を作る。`umask 077` と `chmod -R go-rwx` で保護し、値は表示しない。
- 配布: 秘密は配布物（tar）に入れない。秘密バンドルは役割ごとに別にコピーする（README 2 章）。設定例（`etc/*.conf.example`）には秘密のパスだけを書く。`mkdist.sh` は配布物の中身を固定のファイル一覧から作り、`secrets/` を参照しない。
- 読み込み: `rd_read_secret_file` は、group/world の権限があるファイルを拒否する。
- ログ: wpa_supplicant と hostapd のログ水準は `MSG_INFO` に固定し、`-K` 相当の鍵の出力はしない。FreeRADIUS は `rad_debug_lvl = 0` にする。
- 検査: `tests/check-secrets.sh` が、証跡ファイルと git の全履歴に、共有秘密、CAK、秘密鍵の base64 行がないことを調べる。
- 制限: 環境変数の文字列とプロセスのヒープは、`unsetenv` の後もすぐには上書きされない。ディスクに書かないことと、ログに出さないことまでを保証の範囲とする。

## 8. タイムアウトと待ち時間

| 項目 | 値 | 根拠 |
| --- | --- | --- |
| 端末の認証上限 | `auth_timeout`（30 秒） | `src/supplicant/main.c: on_periodic_tick` |
| EAPOL-Start の再送 | `eapol_start_period`（5 秒）、回数 `auth_timeout/period + 1` | `src/supplicant/main.c: connect_access_port` |
| 端末の周期処理 | 200 ms | `src/supplicant/main.c: on_periodic_tick` |
| Switch のリース | `lease`（10 秒、最小 3）、更新は `lease/3` 秒ごと | `src/switch/main.c: open_port_with_lease`、`refresh_port_lease`、`on_lease_refresh` |
| hostapd の再認証 | なし（`eap_reauth_period=0`） | `src/switch/templates/hostapd.conf` |
| RADIUS の要求処理上限 | `max_request_time = 30` | `src/radius/raddb/radiusd.conf` |
| EAP セッションの保持 | `timer_expire = 60` | `src/radius/raddb/mods-enabled/eap` |
| 試験の待ち上限 | 認証 35 秒、認可反映 5 秒、両端 SA 60 秒、切断後の認可解除 10 秒、リース切れ `lease+5` 秒 | `tests/netns-lab.sh` |

## 9. 試験の実施方法

実機（構成 A・B）の手順は[テスト仕様書](test-spec.md#実施手順構成-b-のコマンド例構成-a-は観測コマンドを製品の手段に読み替える)に書く。実機では、配布物の `tools/send-frames.py`（端末）で試験フレームを注入し、`tools/switch-observe.sh`（Linux Switch）で `auth_ports` とカウンタの差分を読む。QEMU 4 台による予備確認（T01〜T07）は `tests/qemu4/`（[README](../tests/qemu4/README.md)）で行い、判定は各役割の事象ログ（3.3）、`decisions.log`、`switch-observe.sh` の差分、各機での捕捉による。以下は、ビルド後の予備確認に使う `tests/netns-lab.sh` の流れ。

1. `scripts/pki.sh` で、試験専用の秘密を `OUT_DIR/secrets` に作る（終了時に削除する）。
2. 名前空間 `rd-a`、`rd-b`、`rd-sw`、`rd-r` と veth を作り、構成 B の配線を模擬する（端末 `access0`、Switch `lan-a`/`lan-b`/`ctl-sw`、RADIUS `ctl-r`。アドレスは基本設計 3.2 の表と同じ）。
3. 配布物のディレクトリ `RD_DIST`（既定 `build/dist`。tar を別の場所に展開したものでもよい）から、`rd-radius` と `rd-switch` を `ip netns exec` で直接起動する（stdin は `/dev/null`）。
   - 設定は配布物の `etc/*.conf.example` を使う。NIC 名、アドレス、秘密、ログ先は `KEY=VALUE` で上書きする（`radius_if=ctl-sw`、`listen_if=ctl-r` など）。
   - `rd-radius` は `FR_LIBRARY_PATH=/nonexistent` を付けて起動し、その値に影響されないことを確かめる。
   - `Ready to process requests` と `ready: embedded hostapd` の出力を待つ。
4. 端末は、FIFO を標準入力にした `rd-supplicant` に、メニュー番号を書き込んで操作する。
   - `term_connect`: 1 を書き、`final EAP success confirmed` を待つ。
   - `term_status`: 2 を書き、状態ブロックを読む。
   - `term_disconnect`: 3 を書き、`disconnect complete` を待つ。
5. Switch 側の観測には、nft の `auth_ports` とカウンタ、`switch.console` のポートの認可・解除の行、tcpdump の捕捉を使う。入力を作るため、`tests/send-frames.py` で MACsec、MKA、平文の試験フレームを注入する（受信側では破棄される形式）。
6. 判定は `results.md` に、ID、確認、判定（合格／不合格／観測不足／記録）、観測事実の形で残す。
   - `check_block` は、Switch 入力が 0 なら観測不足、出力が 1 以上なら不合格、入力があって出力 0 なら合格とする。
   - 最後に `check-secrets.sh` で秘密の混入を調べる。

## 10. 試験との対応

実機での観測場所は、テスト仕様書の「観測点」の表に従う。構成 B の Switch 側は、netns と同じ nft カウンタ（`switch-observe.sh`）と、アクセス NIC での tcpdump を使う。構成 A の Switch 側は、製品の手段（ミラー、セッション表、カウンタ）を使う。端末側の観測は、どの構成でも同じ（メニュー「2) 状態」、`ip macsec show`、アクセス NIC での捕捉）。

| ID | 確認する実装 | 観測（`tests/netns-lab.sh` の確認名） |
| --- | --- | --- |
| T01 | Switch: 起動時の閉鎖（5.2）、`forward` の drop と両ポート認可条件（5.3）、`on_station_authorized` のポート単位の反映（5.4）、`eapol_local` による認証 EAPOL の受け入れ。端末: `connect_access_port`、`is_port_authorized`（他端末を待たない） | 「両側未認可: 認可状態」「Aのみ認証（B未起動）: A最終EAP成功・待ち合わせなし」「Aのみ認可: 変化はAポートだけ」「未認可ポートで認証EAPOLが利用可能」「Bのみ認可: 変化はBポートだけ」、各状態での `check_block`（MACsec・平文、双方向）と平文 ping |
| T02 | 端末: `start_kay`、`collect_mka_sa_summary`、`ensure_macsec_interface_address`、`kay.conf` のポリシー。Switch: 両ポート認可時の MKA・MACsec 転送 | 「両ポート認可」「A/B 送受信SA成立（端末状態）」「A/B カーネルMACsec: 暗号化/strict検証」（`ip macsec show`）「MACsec IF 経由の試験データ」（双方向）「Switch観測点の有効性（認可時の転送出力計数）」「平文迂回（access0 直接）の不達」「lan-a/lan-b 転送出力フレームの保護」（捕捉中の MACsec 以外 0、平文マーカー 0） |
| T03 | 端末: `disconnect_access_port(DISCONNECT_LOGOFF)`（Logoff、KaY 撤去）。Switch: `sta_authorized_cb(0)` → `close_port`、他ポートの維持、`forward` による転送停止。復帰: `connect_access_port`、メニュー 4 と `eapol_sm_configure` | (1)「端末A: 送信停止・SA撤去（端末側の観測）」、(2)「Switch: Aポートの認可解除」「Switch: Bポートの認可維持」、(3)「端末Aの送信停止（Switch入力で観測）」（注入なしの 3 秒間）、(4) 注入フレームによる各方向・種別の `check_block`（MKA は宛先 01:80:C2:00:00:03 で注入）と「切断後の平文ping」、「観測スクリプト（tools/switch-observe.sh）の差分とカウンタの一致」（実機の構成 B で使う観測スクリプトの確認）、「EAPOL-Logoff（観測）」「再認証からの復帰（メニュー1）」「再接続（メニュー4, B）」 |
| T08〜T10 | 端末: `kay.conf` のポリシー（4.3 の MKA の動作）。カーネル MACsec の暗号化・受信検証・リプレイ判定（OSS とカーネルの機能で、rd_lab の C コードは変えない）。Switch: 両ポート認可時の MACsec の中継 | `tests/qemu4/t08-10.sh`（T08・T10。`T09_A=1` で `baseline-v0.2.2` の A 側で改変する T09）、`tests/qemu4/t09s.sh`（T09）。`netns-lab.sh` には含まない。`ip macsec show`、ケーブル2 の捕捉の SecTAG（E・C ビット）、受信端末の `ip -s macsec show` の差分と `nstat`、受信端末のアクセス NIC と MACsec IF の捕捉。T09 は Switch の `forward` の後（bridge の forward フック、priority 50）に試験用のテーブル `bridge rdlab_t09s` を一時的に置き、ポート A → ポート B のフレームを書き換える。rd-switch のテーブル `bridge rd_lab` は変えない。観測点は Switch のポート A の入力（改変前）、ポート B の出力（改変後）、端末 B のアクセス NIC と MACsec IF |
| T11 | 端末: 4.3 の SAK の世代交代（OSS の KaY とカーネル MACsec）、`collect_mka_sa_summary` の事象 `段階=MKA/SA`。対照は「4) 再接続」（`disconnect_access_port` → `connect_access_port`） | `tests/qemu4/t11.sh`。契機は鍵サーバーの送信 SA の次の PN を `ip macsec set … pn` で進める試験用の操作。両端の `ip macsec show` の 0.2 秒ごとの記録、OSS ログ（時刻を UTC に直す）、事象ログ、Switch の両ポートの出力の捕捉（AN ごと）、連続 ping を時刻で並べる |
| 追加 | `on_lease_refresh` とリース切れ。端末のメニュー 0 | 「Linux Switch 異常終了時の閉鎖」（SIGKILL）、「端末A/B メニュー0で終了」 |
| 共通 | `rd_log_*`、秘密の扱い（7 章）、配布物からの起動（2.3） | 「RADIUS/Switch 非対話起動」「ログ・捕捉への秘密混入なし」。`results.md` の冒頭に、使った配布物の `VERSION` と展開先を記録する |

T03 では、次の3つを別々の確認として判定する: 端末自身の送信停止・SA 撤去（(1)、(3)）、Switch の認可解除（(2)）、Switch の転送停止（(4)）。端末 A が送信を止めた A→B 方向は、注入なしの時間帯では Switch の入力がない。そのため、その時間帯は観測不足として記録し、注入フレームで判定する（[テスト仕様書](test-spec.md#結果の記録)）。

## 11. 実施状況

| 対象 | 状態 | 内容 |
| --- | --- | --- |
| 構成 A（商用 Switch、B-C） | 未実施 | 機種未選定。T01〜T03 とも未実施 |
| 構成 B（Linux 4 台、物理 NIC とケーブル） | 未実施 | 物理機を使える環境がなかった。手順はテスト仕様書と README まで整えた |
| QEMU 4 台の予備確認（`baseline-v0.2.1`・`baseline-v0.2.2` の配布物） | 実施 | T01〜T07、T08〜T10（MACsec の追加検査）、T09（Switch の中継点での改変）と T11（接続中の SAK 世代交代、`baseline-v0.2.2` の配布物）。[検査結果](test-results.md)。予備確認であり、構成 A・B の結果には転記しない |
| 配布物の作成と再配置での起動（VM） | 実施 | 下の「配布物の確認」 |
| netns 予備確認（VM、配布物から起動） | 実施 | 下の「netns 予備確認」。予備確認であり、構成 A・B の結果には転記しない |

### 配布物の確認（2026-12-11 UTC、VM: Ubuntu 24.04.5 LTS、カーネル 6.8.0-155-generic、gcc 13.3.0、amd64）

最終のソースで、空の `BUILD` から次を一続きに実行した（VM 上の `~/final.sh`。出力は `logs/vm-physdeploy-final-build-and-reloc.log`）。

| 項目 | 結果 |
| --- | --- |
| 役割別ビルド | `make -C src/supplicant`（36 秒）、`make -C src/switch`（25 秒）、`make -C src/radius`（3 分 4 秒）を順に実行し、すべて終了コード 0、警告 0 件。`VERSION=0.2.0-dev` を指定した（VM のコピーには `.git` がないため）。`baseline-v0.2.0` のコミットからビルドすると、既定の `VERSION` は `git describe` により `baseline-v0.2.0` になる |
| 配布物 | `rd-supplicant-0.2.0-dev-amd64.tar.gz`（1,736,394 バイト）、`rd-switch-…`（1,386,977 バイト）、`rd-radius-…`（2,013,945 バイト）。`mkdist.sh` の検査は 3 つとも通過 |
| RPATH/RUNPATH | `rd-radius` は `$ORIGIN/../lib`、同梱の `lib/*.so` 6 個は `$ORIGIN`。`rd-supplicant` と `rd-switch` にはない |
| OS パッケージ（`DEPENDS.txt`） | rd-supplicant: libnl-3-200、libnl-genl-3-200、libnl-route-3-200、libssl3t64。rd-radius: libcrypt1、libssl3t64、libtalloc2。rd-switch: libnftables1、libssl3t64 と、libnftables が使う libgmp10、libjansson4、libmnl0、libnftnl11、libxtables12 |
| 秘密の混入 | 展開した 3 つの配布物に、秘密の名前のファイル（`*.key`、`*.secret`、`mka.*`、`*.pem`）はない。PEM 見出しに一致したのは `bin/rd-supplicant` の中の定数文字列 `-----BEGIN TSS2 PRIVATE KEY-----`（wpa_supplicant の書式定義）だけで、鍵の値ではない |
| 別の絶対パスへの展開 | 3 つの tar を `/srv/rd-reloc-<時刻>/deploy/` に展開し、`MANIFEST.sha256` の照合が通った。そのうえで、ビルド出力（`~/rd-build-v020`、旧 `~/rd-build-v010`）とソースツリー（`~/rd_lab`）の名前を変えて、参照できない状態にした |
| `rd-radius` の探索 | 上の状態で `FR_LIBRARY_PATH=/nonexistent` を付けて起動し、`Ready to process requests` に達した。SIGTERM で `stopped (status 0)` になった。strace で開いた `.so` は、展開先の `lib/` の libfreeradius-* 3 個と rlm_eap、rlm_eap_tls、rlm_linelog、および OS の libc、libcrypt、libcrypto、libssl、libtalloc、OpenSSL の `ossl-modules/legacy.so`。辞書は展開先の `share/freeradius/` から開いた。ビルド出力・ソースツリーへのパスを開こうとした記録は 0 件 |
| 相対パスの設定 | `bundle=../secrets/radius`、`run_dir=../run2`、`log_dir=../log2` と書いた設定ファイルを、作業ディレクトリ `/` から渡した。`rd-radius` は設定ファイルのディレクトリ基準で解決して起動し、ログはその隣の `log2/` に出た |
| `rd-supplicant` | 同じ状態で、ダミー NIC を `access_if` にして起動し、メニューと「2) 状態」を表示して「0) 終了」で終了コード 0。存在しない NIC 名では `access_if nosuch0 not found` で終了した |
| `rd-switch` | 設定例のまま（存在しない NIC 名 `enp1s0`）で起動すると、`access NIC enp1s0 not found` を出し、nft とブリッジに触れずに終了コード 1 で終わった |
| `ldd` | 展開先の 3 つの実行ファイルと同梱ライブラリに `not found` はなく、ビルド出力・ソースツリーへの解決もなかった |

### netns 予備確認（2026-12-11 UTC）

上の展開先（`RD_DIST=/srv/rd-reloc-<時刻>/deploy`）から起動した。ビルド出力は名前を変えて参照できない状態にした。ソースツリーは試験スクリプト（`tests/`、`scripts/pki.sh`）を使うため残した。

| 項目 | 1 回目 | 2 回目 |
| --- | --- | --- |
| 開始 | 15:08:08 | 15:09:30 |
| 判定 | T01 合格、T02 合格、T03 合格。不合格 0、観測不足 0、合格行 52 | 同左（合格行 52） |
| 起動時の確認 | `rd-switch`: `access NICs A=lan-a B=lan-b; RADIUS 192.0.2.1 via ctl-sw from 192.0.2.2`。`rd-radius`: libdir・dictdir が展開先を指した | 同左 |
| T01 | A だけの最終 EAP 成功まで 2 秒。ポート A だけが開いた。未認可の方向は MACsec・平文とも、Switch 入力ありで転送出力 0 | 同左 |
| T02 | 両端の送受信 SA 成立まで 3 秒。GCM-AES-128、encrypt on、validate strict。出力カウンタの有効性: A→B 7/7、B→A 7/7。転送出力の捕捉で、MACsec 以外 0、平文マーカー 0 | 同左 |
| T03 (1)(3) 端末 | 切断後の A は `disconnected`、KaY 停止、MACsec IF なし。注入なしの 3 秒間、lan-a の入力は MACsec 0、MKA 0 | 同左 |
| T03 (2)(4) Switch | 切断から 1 秒以内にポート A の認可を解除し、ポート B を維持した。注入した MACsec・MKA（宛先 01:80:C2:00:00:03）・平文は、各方向とも Switch 入力ありで転送出力 0 | 同左 |
| T03 観測スクリプト | 配布物の `tools/switch-observe.sh` の差分（a/mka 入力 5・b/mka 出力 0、a/macsec 入力 10・b/macsec 出力 0、b/plain 入力 13・a/plain 出力 0）が、直接読んだカウンタと一致した | 同左 |
| T03 復帰 | メニュー 1 で再認証から双方向の MACsec 疎通まで 10 秒。メニュー 4（B）で 13 秒 | 同左 |
| 追加 | `rd-switch` を SIGKILL した後、約 9 秒でリースが切れて両ポートが閉じた | 同左（約 10 秒） |
| 秘密混入 | なし（`check-secrets.sh`） | なし |
| 後片付け | 2 回の後、役割のプロセス・tcpdump・名前空間は残っていない | — |

証跡（`results.md`、各ログ、パケット捕捉、ビルドと再配置確認の出力）は `logs/vm-physdeploy-final-*` に置き、git の管理外とする。表の値は、それらからの転記である。

この最終確認の前にも、同じ手順の途中版で 4 回の netns 予備確認を行い、すべて合格した。その後、`rd_conf_path`（現在の `rd_config_get_path`）から呼ぶ `conf_set`（現在の `config_set_entry`）の解放順序の誤り（相対パスの設定を解決するときに、解放済みの基準パスを複製する）を直した。上表は修正後のソースによる結果である。`baseline-v0.1.0` の時点の VM 予備確認は旧配置（`build/bin/`、`config/`）によるもので、このタグのコミットに記録がある。物理 NIC、ケーブル、NIC ドライバ、リンクの上げ下げに関わる挙動は、netns では確認していない。

## 12. 既知の制約と、OSS の版を上げるときの確認点

| 項目 | 内容 |
| --- | --- |
| KaY の内部構造体 | `collect_mka_sa_summary` と `print_status` は `pae/ieee802_1x_kay_i.h` の内部構造体（参加者、SC、SA、`macsec_*` の各値）を直接読む。wpa_supplicant の版を上げるときは、メンバー名と意味を確認する |
| hostapd main.c の再現 | `init_wired_driver` と `struct hapd_interfaces` の初期化は、上流 `hostapd/main.c`（static 関数）の該当部分を再現したもの。版を上げるときは差分を確認する |
| radiusd.c の再現 | `src/radius/main.c: main` の起動と終了の手順は、上流 `src/main/radiusd.c` の `main` を固定の引数で再現したもの。版を上げるときは差分を確認する |
| 設定の再読み込み | `rd-radius` は SIGHUP を無視する。`rd-switch` と `rd-supplicant` にも再読み込みはなく、設定変更は再起動で行う |
| 端末の識別名 | A/B は `sites-enabled/rd_lab` の条件に固定で書く。`scripts/pki.sh` の CN と合わせる |
| Logoff 後の再接続 | Authenticator の後処理による EAPOL-Start の取りこぼしを、再送で吸収する（4.4）。商用 Switch での挙動は未確認 |
| MKA の対向待ち | KaY 起動後に対向が現れない場合、タイムアウトは設けず、`authenticated-waiting-mka` のまま待つ |
| リースの間隔 | `rd-switch` の異常終了から、ポートが閉じるまでに最大 `lease` 秒かかる |
| 秘密の残留 | 7 章の制限のとおり |
| 配布物の対象 | ビルド機と同じ CPU アーキテクチャと Ubuntu 24.04。OpenSSL、libnl、libnftables、libtalloc は実機の OS パッケージを使う。`DEPENDS.txt` の版はビルド機のもので、実機の版との差は確認しない |
| `rd-radius` の同梱モジュール | `FR_MODULES` に挙げた 3 つだけ。raddb で別のモジュールを使う場合は `src/radius/Makefile` の `FR_MODULES` に加える |
| ビルド機の追加依存 | RUNPATH の書き換えに `patchelf` を使う（実機では不要） |
| 物理 NIC の扱い | 試験用 NIC の NetworkManager 管理外し、IPv6 の自動送信、オフロードは OS 側の設定。`rd-supplicant` と `rd-switch` は NIC の存在だけを確かめる |
| リンクダウン時の認可 | ケーブルを抜いたときのポートの認可は、組み込み hostapd（wired ドライバ）のリンク状態の扱いによる。netns では試験しておらず、物理機での観測項目とする |

## 13. ダミーアテステーション（`feature/tpm-attestation`）

外から見た振る舞いは[基本設計書 13 章](basic-design.md#13-初回接続時のダミーアテステーションfeaturetpm-attestation)。ここでは実装を書く。アテステーションは**ダミー**で、TPM・swtpm・Quote・PCR・IMA は使わない。

### 13.1 追加・変更したファイル

| 役割 | ファイル | 内容 |
| --- | --- | --- |
| 共通 | `src/common/rd_attest_proto.h` | 内側 EAP 方式 `RDATTEST` の定数（EAP 種別 255、ヘッダと各欄の位置、操作、TLV、証拠の形式、長さ） |
| 共通 | `src/common/rd_attest_tlv.{h,c}` | TLV の符号化 `rd_attest_tlv_put`（容量・長さの検査付き）と探索 `rd_attest_tlv_find`（長さが残りを超える TLV で探索をやめる）。端末・Verifier・rlm_rd_attest が共有し、OSS に依存しない。単体試験 `tests/unit/test_rd_attest_tlv.c` |
| 共通 | `src/common/rd_common.{h,c}` | `rd_monotonic_time_us()`（`CLOCK_MONOTONIC` の µs、`int64_t`。読めなければ 0 = 未計測）を追加 |
| 端末 | `src/supplicant/attest_peer.{h,c}` | wpa_supplicant の EAP ピア方式 `RDATTEST`（`eap_peer_method_alloc` → `eap_peer_method_register`）。TEAP の内側方式として動く |
| 端末 | `src/supplicant/attest_evidence.h`、`evidence_dummy.c` | 証拠生成のインターフェース（`struct rd_evidence_producer`）とダミーの生成処理 |
| 端末 | `src/supplicant/main.c` | 方式の登録、設定（`attestation`、`attest_measurement`、`attest_fault`、`teap_compat`）、試行 ID、計測、事象ログ。段階名を `EAP-TLS` から `EAP-TEAP` に変えた |
| 端末 | `src/supplicant/templates/auth.conf`、`wpa_supplicant.config` | `eap=TEAP`、`phase1`（TLS 1.2 のみ、`@TEAP_COMPAT@`）、`phase2="auth=RDATTEST"`。`CONFIG_EAP_TEAP=y` |
| RADIUS | `src/radius/verifier.{h,c}` | Verifier（実行ファイルに組み込み）。登録ファイル、セッション表、nonce、照合、期限の監視スレッド、`decisions.log` への記録、計測 |
| RADIUS | `src/radius/rlm_rd_attest.c` | FreeRADIUS のモジュール（`lib/rlm_rd_attest.so`）。`mode = outer` と `mode = inner` の 2 つのインスタンス |
| RADIUS | `src/radius/raddb/mods-enabled/eap`、`rd_attest`、`sites-enabled/rd_lab`、`mods-enabled/linelog` | TEAP（TLS 1.2）、モジュールのインスタンス、外側の post-auth とトンネル内の仮想サーバー `rd-attest-inner`。`check-eap-tls` と `rd_lab_authz` は使わなくなった（認可は Verifier が行い `authz` 行を書く） |
| RADIUS | `src/radius/main.c`、`Makefile`、`etc/radius.conf.example`、`etc/attest-registry.conf` | Verifier の起動と停止、`FR_MODULES` に `rlm_eap_teap` を追加し `rlm_eap_tls` を外した、モジュールのビルドと同梱、設定 `attest_registry`・`attest_timeout` |
| Switch | `src/switch/main.c` | EAPOL-Start 受信の単調時刻（hostapd の DEBUG 水準のログ "received EAPOL-Start from STA" から）と、ポート認可・認証成功の事象への経過時間の追記。転送と認可の処理は変えていない |
| 試験 | `tests/qemu4/t12.sh`、`t13.sh`、`t13-summary.py`、`probe-connect.py` | T12（機能）、T13（計測と集計）、端末側の観測プログラム |

### 13.2 内側 EAP 方式 `RDATTEST` の形式

EAP 種別 255（RFC 3748 の Experimental）。TEAP の EAP-Payload TLV に入る、通常の EAP-Request/Response。

```
EAP ヘッダ（code, id, length）| type=255 | "RDAT" | ver=1 | op | TLV...
TLV = type（1 バイト）| length（2 バイト、ビッグエンディアン）| value
op: 1 = CHALLENGE（Verifier → 端末）、2 = EVIDENCE（端末 → Verifier）
```

| TLV | 値 | 方向 |
| --- | --- | --- |
| 1 NONCE | 32 バイト。CHALLENGE では発行した nonce、EVIDENCE ではダミー証拠の nonce の写し | 両方 |
| 2 SESSION | 8 バイト。Verifier が発行し、端末はそのまま返す | 両方 |
| 3 FORMAT | 1 バイト。1 = DUMMY（2 = TPM2_QUOTE は予約） | EVIDENCE |
| 4 PRODUCER | 生成処理の名前（`dummy`） | EVIDENCE |
| 5 TRIAL | 試行 ID（ノードをまたぐ記録の対応付け用） | EVIDENCE |
| 6 MEASUREMENT | 32 バイト。試験用の計測値 | EVIDENCE |
| 7 GEN_US | 4 バイト。端末で測った証拠生成時間（µs、参考） | EVIDENCE |
| 16〜18 | `QUOTE_ATTEST`、`QUOTE_SIG`、`PCR_SELECT`（swtpm に差し替えるときの予約） | — |

### 13.3 端末（rd-supplicant）

- `main.c`:
  - `load_settings` → `load_attestation_settings`: `attestation`（`dummy` だけ）、`attest_measurement`（必須、16 進 64 桁。`hexstr2bin`）、`attest_fault`（`rd_attest_fault_parse`）を読み、`supplicant.attest`（`struct rd_attest_peer_ops`）に生成処理 `rd_evidence_dummy_producer(supplicant.measurement)` と通知先を入れる。起動ごとの識別子 `boot_tag` もここで作る。誤りは標準エラーに出して終了コード 2。
  - `start_wpa_supplicant`: `wpa_msg_register_cb` の後に `rd_attest_peer_register(&supplicant.attest)` で方式を登録する。
  - `connect_access_port`: `teap_compat`（空または `freeradius`）をテンプレート変数 `TEAP_COMPAT` で渡し、`start_connection_trial` で試行 ID と時間計測（`struct connection_timing`）を初期化する。
  - 通知先: `current_trial_id`、`on_attest_challenge`（nonce 受信時刻と先頭 8 バイト）、`on_attest_evidence`（証拠の送信時刻と生成時間。送らなかった場合は時刻を残さない）、`mute_eapol_transmit`。
  - 計測行: `log_connection_timing`（SA 成立時は `observe_mka_progress`、失敗時は `handle_eap_failure` と `stop_on_auth_timeout` から。接続ごとに 1 回）。方式選択は `handle_eap_method`（`CTRL-EVENT-EAP-METHOD` の `(TEAP)`）。
- `attest_peer.c: attest_method_process`: CHALLENGE を検査し（マジック、版、操作、NONCE と SESSION の長さ。TLV は `rd_attest_tlv_find`）、`on_challenge` で通知する。`no_response` なら `mute_eapol_transmit` して失敗で終える。`bad_nonce` なら nonce の写しの 1 バイト目を反転する。`build_evidence_tlvs` で SESSION・FORMAT・PRODUCER・TRIAL を詰め、`producer->generate`（前後を `rd_monotonic_time_us` で計測）、GEN_US（32 ビットを超える値は最大値に丸める）を足して EAP-Response を返す。決定は `METHOD_DONE`／`DECISION_COND_SUCC`（最終判断は TEAP の Result に任せる）。
- `no_response` の実現: 認証用インターフェース（`struct wpa_supplicant`）の L2 送信を止める（`supplicant.auth->l2` を `supplicant.muted_l2` に退避して NULL にする。`wpa_ether_send` は `l2` がないと送らない）。切断時（`disconnect_access_port` の中、auth インターフェースの削除の前）に `unmute_eapol_transmit` で戻す。試験専用。
- 事象: `段階=EAP-TEAP 結果=方式選択`（`CTRL-EVENT-EAP-METHOD`）、`段階=アテステーション（ダミー） 結果=nonce受信／証拠送信／証拠なし`、`段階=EAP-TEAP 結果=成功／失敗／タイムアウト`、`段階=計測`（SA 成立・失敗時。接続操作、方式選択、nonce 受信、証拠送信、最終結果、KaY 起動、SA 成立の単調時刻と差）。すべて試行 ID 付き。
- MKA の開始条件（自端末の最終 EAP 成功の後）と事前共有 CAK/CKN は `baseline-v0.2.3` と同じ。

### 13.4 RADIUS（rd-radius、Verifier と rlm_rd_attest）

処理の流れ（`src/radius/raddb/sites-enabled/rd_lab`）:

| 要求 | 仮想サーバー・節 | 処理 |
| --- | --- | --- |
| 外側の各 Access-Request | `rd_lab` authorize の `rd_attest_outer` | EAP-Response/Identity で端末のセッションを初期化し EAP 開始時刻を記録。TEAP（種別 55）の最初の応答で TEAP 開始時刻を記録（`rd_verifier_on_outer_eap_response`） |
| トンネル内の Identity | `rd-attest-inner` の `rd_attest`（authorize で `Auth-Type := rd_attest`、authenticate で処理） | 外側の要求（`request->parent`）から `TLS-Client-Cert-Common-Name`・発行者・有効期限・シリアルを読み、`rd_verifier_issue_challenge` で認可（`authz` 行）と nonce の発行。`build_challenge` で EAP-Request（CHALLENGE）を組み立てて Access-Challenge で返す（`handle_inner_identity`） |
| 外側の Access-Challenge | `rd_lab` の `Post-Auth-Type Challenge` | nonce を載せた Challenge の送信時刻を記録（`rd_verifier_on_outer_challenge`） |
| トンネル内の EVIDENCE | `rd-attest-inner` | `rd_verifier_verify_evidence` で照合（`attest` 行。`handle_inner_evidence`）。OK: EAP-MSK（64 バイトの 0。方式は鍵を導出しない）と EAP-Success を入れた Access-Accept。NG: EAP-Failure と Access-Reject |
| 外側の最終応答 | `rd_lab` の post-auth と `Post-Auth-Type REJECT` | `rd_verifier_check_final_decision`: Accept なら証明書の認可とアテステーションの両方が OK かを確かめ、満たさなければ拒否に変える（EAP-Failure に置き換え、MS-MPPE 鍵・EAP-MSK・EAP-EMSK を消す）。区間の計測を `attest-timing` 行に書き、セッションの判定を消す（次の接続に持ち越さない） |

- セッション表: Calling-Station-Id ごと（最大 64。`find_session`／`find_or_create_session`。空きがなければ EAP の開始が最も古いものを上書き）。状態は `enum attest_state`（`ATTEST_IDLE`／`ATTEST_NONCE_ISSUED`／`ATTEST_PASSED`／`ATTEST_FAILED`）。FreeRADIUS のスレッドプールから呼ばれるので mutex で守る。
- 照合: `parse_evidence`（TLV の取り出し）→ `record_evidence_metadata`（試行 ID は 48 バイト以下のときだけ写す。GEN_US）→ `judge_evidence`（規則の順: 状態、session、形式、nonce、計測値）→ `record_evidence_verdict`（記録）。
- 内側の EAP 応答の検査（`mod_authenticate`）: 符号が Response、ヘッダの長さ欄が受信長以下かつ 5 以上（種別を含む）であること。満たさなければ形式不正として拒否する。
- 期限: 監視スレッド（`sweep_expired_challenges`。続けるかの旗は `atomic_bool`）が 0.2 秒ごとに見て、nonce 発行から `attest_timeout` 秒たっても証拠がない端末を NG（応答なし）にする。応答なしの端末からは外側の要求が来ないので、最終応答（Accept）は作られない。
- nonce と session は `getrandom`。比較は長さ一定の時間で行う（値は秘密ではない）。
- `decisions.log` の行: `authz`、`attest`、`attest-timing`（Verifier が書く）、`accept`、`reject`（`linelog` が書く）。行頭の形 `<時刻> <種類> user=… calling=…` は baseline と同じ。
- `rlm_rd_attest.so` は実行ファイルが公開する Verifier と `rd_attest_tlv` の関数（`-export-dynamic`）を使う。`rd-radius` 以外のプロセスでは読み込めない。

### 13.5 時間の記録と対応付け

| 記録 | ノード | 内容 |
| --- | --- | --- |
| 端末の `段階=計測` | 端末 | 単調時刻（`mono_us`）と区間（ms）。試行 ID |
| `attest-timing` 行 | RADIUS | EAP開始→TEAP開始、証明書認証（TEAP開始→内側Identityと認可）、認可→nonce送信、nonce送信→証拠受信、検証、判定→最終結果、EAP開始→最終結果、端末申告のダミー証拠生成。試行 ID |
| ポート認可の事象 | Switch | EAPOL-Start 受信からの経過（Switch の単調時計） |
| `probe-connect.py` の JSON | 端末 A | EAPOL-Start 送信、EAP-Success 受信、最初の MKPDU、最初の MACsec 送受信、最初の Echo 応答の単調時刻と実時刻 |

区間はすべて同じノードの単調時計の差。各ノードの実時刻は chrony で同期している（QEMU 4 台では、推定のずれは各 0.3 ms 未満、chrony の誤差の上限は ±10〜16 ms）。実時刻は記録の対応付けにだけ使い、ノード間の区間の計算と、数 ms 差の順序の判断には使わない。ノード間の順序は因果（Verifier の OK → Access-Accept → ポート認可）で確かめる。

[基本設計書](basic-design.md) · [テスト仕様書](test-spec.md) · [README](../README.md)
