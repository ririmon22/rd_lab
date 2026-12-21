# rd_lab 詳細設計書

| 項目 | 内容 |
| --- | --- |
| 版 | TEAP とアテステーションの版（ブランチ `feature/teap-attestation`、2026-12-21）。スイッチ終端 MACsec の版（`feature/switch-terminated-macsec`）から、EAP 方式とアテステーション、認可の条件を変えた。端末間 MACsec の `baseline-v0.2.3` は端末間 MACsec（実装は `baseline-v0.2.1` と同じ。`baseline-v0.2.2` で MACsec の追加検査 T08〜T10 の観測方法を、`baseline-v0.2.3` で T09 の Switch の中継点での改変と T11 の SAK の世代交代の観測方法を足した。`baseline-v0.2.1` は `baseline-v0.2.0` に試験判定用の事象ログを足した版。認証・認可・鍵処理の方針は同じ） |
| 上位文書 | [基本設計書](basic-design.md)（外から見た振る舞い）、[試験仕様書](testing/test-specification.md)（36 件の判定基準）、[アテステーション仕様](attestation-spec.md)（メッセージと判定）、[検査結果](test-results.md)（旧体系 T01〜T11） |
| 対象 | `src/common/`、`src/supplicant/`、`src/switch/`、`src/radius/` の C ソース、Makefile、設定例・テンプレート・raddb、ルートの `Makefile`、`scripts/`、`tests/` |

この文書は、基本設計の振る舞いを内部でどう実現するかを、現行コードを追える粒度で書く。対象はモジュール分割、主要関数、データ、処理の流れ、異常時の処理、資源と秘密の扱い、ビルド成果物と実機に配備したときのパス解決。処理の根拠には `ファイル: 関数名` の形でソースを示す。OSS の関数は、採用版のソースで確認した名前を書く。

## 1. モジュール構成

```mermaid
flowchart TB
    subgraph own["自作（C）"]
        C["src/common/rd_common.c<br/>設定・配備先・ログ・経路確認・秘密・テンプレート・memfd"]
        MS["src/common/rd_mka_status.c<br/>KaY の MKA・SA の状態の読み取り"]
        AM["src/common/rd_attest_message.c・rd_attest_keys.c<br/>アテステーションのメッセージ・鍵の導出"]
        SU["src/supplicant/main.c<br/>main・メニュー・状態判定"]
        AP["src/supplicant/attest_peer.c・tpm_device.c<br/>内側方式 RDATTEST・TPM の操作"]
        SW["src/switch/main.c<br/>main・NIC/経路/鍵の確認・ブリッジ・nft・KaY の開始停止・転送の許可"]
        ML["src/switch/macsec_link.c<br/>MACsec 仮想 NIC の作成・削除"]
        RA["src/radius/main.c<br/>main・起動手順・シグナル"]
        RT["src/radius/rlm_rd_teap.c ほか<br/>FreeRADIUS のモジュール: トンネルの値・Verifier・最終判定"]
    end
    subgraph oss["組み込む OSS（同じプロセス内）"]
        W["wpa_supplicant 2.12 のオブジェクト<br/>（main_none.o を除く）"]
        H["hostapd 2.12 のオブジェクト<br/>（Authenticator・KaY。hostapd/main.o を除く）"]
        F["FreeRADIUS 3.2.11 の radiusd オブジェクト<br/>（radiusd.o を除く）＋ libfreeradius-*<br/>＋ rlm_* モジュール（dlopen）"]
        N["libnftables"]
        O["OpenSSL / libnl / talloc"]
        T["tpm2-tss（libtss2）"]
    end
    K["Linux カーネル<br/>MACsec・ブリッジ・nftables"]
    SU --> C
    SW --> C
    SU --> MS
    SW --> MS
    SW --> ML
    ML --> O
    RA --> C
    SU --> AP
    AP --> AM
    AP --> T
    AP -->|"内側の EAP 方式として登録"| W
    F -->|"dlopen"| RT
    RT --> AM
    RT --> T
    SU --> W
    SW --> H
    SW --> N
    RA --> F
    W --> O
    H --> O
    F --> O
    W --> K
    H --> K
    SW --> K
    N --> K
```

| ディレクトリ | ファイル | 内容 |
| --- | --- | --- |
| 最上位 | `Makefile` | `make -C src/<役割>` を呼ぶ（`all`、`radius`、`switch`、`supplicant`）。`dist` は配布用の tar の作成、`clean` は `build/` の削除 |
| `src/common/` | `rd_common.h`、`rd_common.c` | 3 役割が共有する関数（OSS のヘッダに依存しない） |
| `src/common/` | `rd_mka_status.h`、`rd_mka_status.c` | 端末と Switch が共有する、KaY の MKA・SA の状態の読み取り（hostap の内部ヘッダを使う。各役割が自分の hostap と同じ `CFLAGS` でコンパイルする） |
| `src/common/` | `rd_eap_session.h`、`rd_eap_session.c` | EAP Session-Id の検査・比較・ログ用の短い表示（OSS のヘッダに依存しない） |
| `src/common/` | `rd_attest_message.{h,c}`、`rd_attest_keys.{h,c}` | アテステーションのメッセージの符号化・復号、qualifyingData と内側の鍵の導出（端末と RADIUS が共有） |
| `src/common/` | `rd_macsec_cipher.h`、`rd_macsec_cipher.c` | カーネルの MACsec 仮想 NIC の暗号スイートが GCM-AES-256 かを、libnl で読んで確かめる |
| `src/common/` | `oss.mk` | 3 役割の Makefile の共通部分（OSS の版・URL・SHA-256、取得・照合・展開、上流 Makefile の変数の読み出し） |
| `src/supplicant/` | `attest_peer.{c,h}`、`tpm_device.{c,h}`、`teap_layout_check.c` | 内側方式 RDATTEST の端末側、TPM の操作（ESYS）、組み込む OSS の構造体の前提のコンパイル時の検査 |
| `src/supplicant/` | `main.c`、`Makefile`、`wpa_supplicant.config`、`templates/`（auth.conf、kay.conf）、`etc/terminal-{a,b}.conf.example`、`runtime.md` | 端末 A/B |
| `src/switch/` | `main.c`、`macsec_link.{c,h}`、`Makefile`、`hostapd.config`、`templates/`（hostapd.conf、kay.conf、port.nft）、`etc/switch.conf.example`、`runtime.md` | Linux Switch |
| `src/radius/` | `rlm_rd_teap.c`、`teap_tunnel.{c,h}`、`attest_registry.{c,h}`、`attest_verifier.{c,h}`、`tpm_crypto.{c,h}` | モジュール `rd_teap`（6.4） |
| `src/radius/` | `main.c`、`Makefile`、`raddb/`、`etc/radius.conf.example`、`runtime.md` | RADIUS |
| `scripts/` | `attest-enroll.sh` | 端末の TPM の登録（配布物の `tools/` にも入る） |
| `scripts/` | `pki.sh`、`mkdist.sh` | 証明書と秘密の発行（役割別バンドル。MKA の鍵は発行しない）、配布用の tar の作成（`make dist`） |
| `tests/` | `netns-lab.sh`、`send-frames.py`、`switch-observe.sh`、`check-secrets.sh`、`unit/`、`netns/` | netns 予備確認、試験フレーム注入、Linux Switch の観測、秘密混入検査、[試験実施手順書](testing/netns-test-procedure.md)の補助スクリプト（`netns/`）、共通処理の単体試験（`unit/`）。`send-frames.py` と `switch-observe.sh` は配布用の tar の `tools/` にも入る |

各役割の実行ファイルは単一プロセス・単一スレッドのイベントループ（OSS の `eloop`）で動く。例外は `rd-switch` と `rd-radius` のログ用 tee スレッドと、FreeRADIUS が内部で使うスレッドプール。自作コードは外部コマンドを起動しない。OSS の制御インターフェース（wpa_ctrl、hostapd_cli）も使わない。

## 2. ビルドと組み込み方

### 2.1 共通（`Makefile`、`src/common/oss.mk`）

- `make` で 3 役割、`make -C src/<役割>` で 1 役割をビルドする。引数は要らない。出力は `build/rd-<役割>/` で、そのまま起動できる。権限は、実行ファイルとディレクトリが 0755、ほかが 0644。
- `src/common/oss.mk`: 各役割の Makefile が include する。
  - `ROOT`（リポジトリ）、`BUILD`（`<リポジトリ>/build`）、`OSS`（`build/oss`）を決める。
  - `build/oss/<名前>/.extracted` ルールで、リリース tar が `oss-src/`（`OSS_SOURCES` で変えられる）になければ取得し、SHA-256 を照合してから `build/oss/` に展開する。

  | OSS | 採用版 | SHA-256 |
  | --- | --- | --- |
  | wpa_supplicant | 2.12 | `08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6` |
  | hostapd | 2.12 | `f43502561c28ba47ab77e18e1a973d07361c68cc8b14178e619bd5796b70eabd` |
  | FreeRADIUS | 3.2.11 | `6cc6be535ca33ad13080b7d4114b75f810a946f11ae0788f54557a271066b114` |

- `oss.mk` の `PRINT_VARIABLE`: 上流の Makefile に `--eval` で足すルールで、`rd-print-<変数>` を make すると、上流が計算した `OBJS`、`CFLAGS`、`LIBS` などを表示する。結果は `build/obj/<役割>/vars.mk` に保存して `include` する。上流のファイルは変更せず、パッチも当てない。
- hostapd と wpa_supplicant は `-fno-tree-dse -fno-dse` を付けてビルドする（`hostapd.config`、`wpa_supplicant.config`）。OSS の KaY は CAK・KEK・ICK を消去してから解放するが、解放の直前の書き込みは最適化で取り除かれ、鍵がメモリーに残ることを観測したため（7 章）。
- 自作のソースは、組み込む OSS と同じ `CFLAGS` でコンパイルする。そのため、参照する OSS の構造体のレイアウトはリンクするオブジェクトと一致する。

### 2.2 役割別

| 役割 | ビルド設定 | リンク方法 | 主な依存ライブラリ |
| --- | --- | --- | --- |
| `rd-supplicant` | `src/supplicant/wpa_supplicant.config`（wired、macsec_linux、MACsec、EAP-TEAP、OpenSSL、libnl。制御インターフェースなし） | 上流の `CONFIG_MAIN=main_none` でオブジェクトを `build/obj/wpa` に作り、`main_none.o` を除いた `OBJS` を `main.o`、`rd_common.o` とリンクする（`src/supplicant/Makefile`） | libnl-3、libnl-genl-3、libnl-route-3、libssl、libcrypto、libtss2-esys・mu・tctildr |
| `rd-switch` | `src/switch/hostapd.config`（wired と macsec_linux のドライバ、`CONFIG_MACSEC`、`CONFIG_L2_PACKET`、libnl、OpenSSL、`CONFIG_NO_CTRL_IFACE`、`CONFIG_NO_VLAN`）。`CONFIG_L2_PACKET=y` がないと、上流の Makefile は何も送受信しない `l2_packet_none` をリンクし、MKPDU が出ない | 上流のオブジェクトを `build/obj/hostapd` に作り、`hostapd/main.o` を除いた `OBJS` を自作オブジェクトと libnftables にリンクする（`src/switch/Makefile`） | libcrypto、libnftables、libnl-3、libnl-genl-3、libnl-route-3 |
| `rd-radius` | `configure --prefix=build/freeradius --without-rlm_sql --without-pcre` の後に `make` と `make install` | 上流の `src/main/radiusd.mk` の `SOURCES` を読み出して `radiusd.c` を除き、対応する `build/objs/src/main/*.o` を自作オブジェクトとリンクする。`-lfreeradius-server -lfreeradius-radius -lfreeradius-eap`、`-Wl,-export-dynamic`（dlopen する rlm_* のため）、`-Wl,-rpath,'$ORIGIN/../lib'` を付ける（`src/radius/Makefile`） | libfreeradius-*、libssl、libcrypto、libtalloc、libcrypt |

### 2.3 出力ディレクトリ・配布物とパス解決

通常のビルドは、次だけを `build/rd-<役割>/` に置く。

| 役割 | 中身（`<prefix>` はこのディレクトリ、または tar の展開先。例 `/opt/rd-radius`） |
| --- | --- |
| `rd-supplicant` | `bin/rd-supplicant`、`templates/auth.conf`、`templates/kay.conf`、`etc/terminal-{a,b}.conf.example` |
| `rd-switch` | `bin/rd-switch`、`templates/hostapd.conf`、`templates/kay.conf`、`templates/port.nft`、`etc/switch.conf.example` |
| `rd-radius` | `bin/rd-radius`、`lib/`（libfreeradius-eap/radius/server.so、rlm_eap.so、rlm_eap_teap.so、rlm_linelog.so、自作の rlm_rd_teap.so）、`share/freeradius/`（辞書）、`raddb/`、`etc/radius.conf.example` |

`rd-radius` の同梱ライブラリは、`src/radius/Makefile` の `FR_LIBRARIES` に挙げた 6 つ。上流は RUNPATH に `build/freeradius/lib` の絶対パスを入れるので、`patchelf --set-rpath '$ORIGIN'` で書き換える。

`make dist` は、`scripts/mkdist.sh` で上の中身を `build/dist/rd-<役割>/` に写し、`tools/`（試験の補助）、`DEPENDS.txt`（`runtime.md` と、`ldd`・`dpkg` で求めた OS パッケージ）、`VERSION`、`MANIFEST.sha256` を足して `rd-<役割>-<版>-<arch>.tar.gz` にする。次を検査し、外れれば失敗する。

- ELF の RPATH/RUNPATH が `$ORIGIN` 相対だけであること。
- 同梱しない共有ライブラリが、すべて `ldd` で解決でき、dpkg のパッケージが持つものであること。
- ELF の動的セクションとテキストファイルに、リポジトリの絶対パスが残っていないこと。
- tar は所有者 0:0、group/other の書き込み権なし、時刻 0 で作る。

実機での解決（`src/common/rd_common.c`）:

| 解決するもの | 方法 | 根拠 |
| --- | --- | --- |
| `<prefix>` | `realpath("/proc/self/exe")` の 2 つ上のディレクトリ（`<prefix>/bin/<実行ファイル>`） | `rd_install_path` |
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
| 配備 | `rd_install_path` | `<prefix>` からの相対パス | 実行ファイルの位置から `<prefix>` を求め、その下のパスを返す（2.3） |
| ネットワーク | `rd_interface_has_ipv4` | IF 名、IPv4 アドレス | `getifaddrs` で、その IF にアドレスがあるかを返す |
| ネットワーク | `rd_route_source_address` | 宛先 IPv4、ポート | UDP ソケットを `connect` し（パケットは送らない）、`getsockname` で、カーネルが選ぶ送信元アドレスを返す |
| ログ | `rd_log_start_tee` | ディレクトリ、名前 | stdout/stderr をパイプに付け替え、tee スレッド（`tee_thread_main`）が端末と `<dir>/<name>-<時刻>.log` へ写す。OSS の出力も含む。`rd-switch` と `rd-radius` が使う |
| ログ | `rd_log_start_dual` | ディレクトリ、名前 | ログファイルだけを開く。`rd_log` の行を端末とファイルへ書く。`rd-supplicant` が使う（OSS のログは別ファイル） |
| ログ | `rd_open_log_file` | ディレクトリ、名前 | `<dir>/<name>-<時刻>.log` を追記用に開く。umask によらず 0644 で作り、sudo での実行なら所有者を `SUDO_UID`・`SUDO_GID` にする。上の 2 つが内部で使うほか、`rd-supplicant` が wpa_supplicant のログ（何もしなければ 0640）を先に作るのに使う |
| ログ | `rd_make_directories` | パス | `mkdir -p` 相当。新しく作るディレクトリは umask によらず 0755 で、所有者は `rd_open_log_file` と同じ。既存のものは変えない。`rd-radius` は `run_dir` にも使う |
| ログ | `rd_log` | タグ、書式 | `YYYY-mm-ddTHH:MM:SS.uuuuuu [タグ] 本文` の1行を書く |
| ログ | `rd_event` | タグ、段階、対象、結果、理由の書式 | 判定用の事象ログを、`rd_log` の1行として `事象 段階=… 対象=… 結果=… 理由=…` の形で書く（3.3） |
| ログ | `rd_log_close` | — | tee を止めて（`tee_stop_pipe` パイプに1バイト書き、スレッドを join）、ログファイルを閉じる。`atexit` でも呼ばれる。fork した子プロセス（`tee_owner_pid` と異なる PID）では何もしない |
| 秘密 | `rd_read_secret_file` | パス、バッファ | ファイルを読み、末尾の改行を除く。group/world の権限があるファイルや空のファイルは拒否する |
| 秘密 | `rd_secure_wipe` | ポインタ、長さ | `explicit_bzero`（glibc）で 0 を書き、最適化で消されないようにする |
| テンプレート | `rd_render_template_file` | テンプレートのパス、`struct rd_template_var` 配列 | `@NAME@`（英大文字・数字・`_`）を値に置換した文字列を返す。未定義の名前はエラーで、途中結果は消去する。形式に合わない `@` はそのまま出す |
| テンプレート | `rd_render_template_memfd` | テンプレートのパス、`struct rd_template_var` 配列 | `rd_render_template_file` の結果を `memfd_create(MFD_CLOEXEC)` に書いて先頭に戻し、展開した文字列を消去して fd を返す。パスには `/proc/self/fd/N` が入る |

### 3.2 ログの排他と終了処理

- tee スレッドとメインスレッドは、ログファイルへの書き込みを `log_lock`（pthread mutex）で排他する。
- `tee_thread_main` は `poll` で、データ用パイプ（`tee_data_pipe[0]`）と停止用パイプ（`tee_stop_pipe[0]`）を待つ。停止要求を受けると、読み取り側を非ブロックにしてバッファ済みの分だけを写して終わる。組み込みライブラリが書き込み側の複製を持ち続けても終了できるようにするため。
- FreeRADIUS は起動時に、デバッガの有無を調べるため子プロセスを fork する（`fr_store_debug_state`）。その子が `exit()` しても、`rd_log_close` は `tee_owner_pid` を見て親の tee を止めない。

### 3.3 事象ログ（試験の判定用）

既存の英語のログ行（試験スクリプトが参照する `final EAP success confirmed`、`disconnect complete`、`port X authorized (station …)` など）は変えず、判定に使う状態の変化だけを日本語の事象ログとして足す。フレームごとの記録は出さない。秘密の値（秘密鍵、CAK、CKN、SAK、RADIUS 共有秘密）は渡さない。

```
<時刻> [<タグ>] 事象 段階=<処理段階> 対象=<端末またはポート>/<端末 MAC> 結果=<結果> 理由=<取得できた理由、または観測できた事実>
```

同じ接続は、時刻と端末のアクセス NIC の MAC で突き合わせる（端末: `対象=A/52:54:…`、Switch: `対象=<ポート>/52:54:…`、RADIUS: `calling=52-54-…`）。

| 役割 | 段階 | 出す契機と、理由に入れるもの |
| --- | --- | --- |
| 端末 | 接続、EAP | 接続の開始（Identity、期待するサーバー名、期限）。Authenticator からの EAP 要求（回数） |
| 端末 | EAP-TEAP サーバー証明書検証 | wpa_supplicant の `CTRL-EVENT-EAP-STATUS`（remote certificate verification）と `CTRL-EVENT-EAP-TLS-CERT-ERROR`（reason、depth、subject、err）。成功時は確認した内容 |
| 端末 | アテステーション | 応答（TPM の処理時間）、または応答できない理由。判定はしない |
| 端末 | EAP-TEAP | 成功（EAP-Success）。失敗（端末が拒否した理由、送受信した TLS アラート。理由を取れない場合は「TLS 交換の後に EAP-Failure」という事実）。タイムアウト（EAP 開始・EAP-Failure の回数、サーバー証明書の検証の到達、wpa_state、最後の理由） |
| 端末 | ポート認可（端末側）、MKA | 最終 EAP 成功の確認、KaY の起動・起動失敗 |
| 端末 | MKA/SA | live/potential peer 数、Key Server、送受信 SA 数が変わったとき（200 ms ごとの `on_periodic_tick` で比べる）。KaY 起動から 60 秒たっても送受信 SA がそろわないとき 1 回だけ「タイムアウト」（動作は変えない。OSS ログ中の ICV 不一致の件数を添える） |
| 端末 | 切断 | Logoff 送信・停止の別、契機（メニュー、認証タイムアウト、シグナル）、直前の状態と SA 数 |
| Switch | 802.1X、802.1X 認証 | hostapd のログ通知（`hostapd_logger` のコールバック）から分類する。EAPOL-Logoff の受信、認証の成功・失敗と、その認証での RADIUS 要求・応答・再送の件数 |
| Switch | ポート認可 | 認可・解除と契機（802.1X 認証成功、EAPOL-Logoff、認証の失敗、物理リンクの断、hostapd による削除）。**転送の可否は表さない** |
| Switch | MKA、MKA/SA | KaY の開始失敗。Live Peer 数、Key Server、送受信 SA 数が変わったとき（`送受信SA有効`／`未成立`） |
| Switch | データ転送 | 転送の許可・遮断と、その時の 5 つの条件（`eap=… authorized=… mka=… sa=… link=…`）。リースの更新の失敗、nftables の更新の失敗 |
| Switch | RADIUS 要求 | 再送（応答待ち）ごとと、`No response from Authentication server` のとき。応答が届く間は出さない |
| RADIUS | RADIUS 稼働 | 待ち受けの開始と停止（rd-radius） |
| RADIUS | アテステーション | CHALLENGE の送信（PCR の数、期限）と、判定の結果・理由（標準出力と RADIUS のログ） |
| RADIUS | 認可（証明書の CN とアテステーション）、認証・認可 | `decisions.log` の `authz` 行（証明書の検証を通った後の認可判定と理由、証明書の CN・発行者・有効期限・シリアル）と、`accept`・`reject` 行の末尾（拒否は `Module-Failure-Message` の先頭） |

ポート・種別ごとの入出力は、常時のログには出さず、試験の前後に `switch-observe.sh snap/diff` で集計する。

1 つの接続で追える項目:

| 項目 | 端末 | Switch | RADIUS |
| --- | --- | --- | --- |
| 時刻 | 行頭（マイクロ秒、ISO 8601） | 行頭（同左） | `decisions.log` の行頭（秒） |
| 端末・ポート | `対象=<ID>/<アクセス NIC の MAC>` | `対象=<ポートの NIC>/<端末 MAC>` | `user=<EAP Identity>`、`calling=<端末 MAC（ハイフン区切り、大文字）>`、`nas=<ポートの NIC>` |
| 処理段階 | 接続、EAP、EAP-TEAP サーバー証明書検証、アテステーション、EAP-TEAP、ポート認可（端末側）、MKA、MKA/SA、切断 | 802.1X、802.1X 認証、RADIUS 要求、ポート認可、MKA、MKA/SA、データ転送 | アテステーション、認可（証明書の CN とアテステーション）、認証・認可、RADIUS 稼働 |
| 結果 | 開始、成功、失敗、タイムアウト、TLSアラート送信/受信、Authorized、送受信SA有効、対向確認済み・SA待ち、対向喪失、対向未確認、停止 など | 成功、失敗、再送（応答待ち）、応答なし、EAPOL-Logoff受信、認可、解除、送受信SA有効、未成立、許可、遮断、許可できない | 許可、拒否、受理、待受開始、停止 |
| 理由 | 端末が取得できた理由（証明書検証のエラー、TLS アラート）。取れない場合は観測した事実（「TLS 交換の後に EAP-Failure を受信」、EAP 開始・失敗の回数、wpa_state、ICV 不一致の件数） | 契機（認証成功、Logoff、リンクの断、hostapd による削除）、転送の 6 条件、RADIUS の要求・応答・再送の件数 | `Module-Failure-Message` の先頭、CN の認可の理由、証明書の CN・発行者・有効期限・シリアル |

例（**端末間 MACsec・EAP-TLS の版**の QEMU 4 台の T06 R1 の準備で、端末 A が接続したとき。行の一部を省いた。いまの版では、ポート認可の結果は `認可`、端末の `key_server` は `no` になり、Switch に `段階=MKA/SA` と `段階=データ転送` の行が加わる。`段階=MKA` の理由は「EAP セッション xxxxxxxx の MSK から CAK/CKN を導出」になる）:

```
2026-12-12T05:46:54.946562 [supplicant A] 事象 段階=接続 対象=A/52:54:00:a0:00:01 結果=開始 理由=EAP-TLS を開始（Identity=A、期待するサーバー名=radius.rd-lab.test、期限 30 秒）
2026-12-12T05:46:56.972557 [supplicant A] 事象 段階=EAP-TLS サーバー証明書検証 対象=A/52:54:00:a0:00:01 結果=成功 理由=CA への連鎖・有効期限・サーバー名（radius.rd-lab.test）を確認
2026-12-12 05:46:56 authz user=A calling=52-54-00-A0-00-01 事象 段階=認可（証明書の CN） 結果=許可 理由=CN が既知の端末で、EAP Identity と一致 証明書CN=A 発行者=/CN=rd_lab Local CA …
2026-12-12 05:46:56 accept user=A nas=ens4 nas_ip=192.0.2.2 nas_port_id= calling=52-54-00-A0-00-01 事象 段階=認証・認可 結果=受理 理由=EAP-TLS 成功と認可
2026-12-12T05:46:56.978143 [switch] 事象 段階=ポート認可 対象=ens4/52:54:00:a0:00:01 結果=認可（開） 理由=契機=802.1X 認証成功（RADIUS Access-Accept）
2026-12-12T05:46:56.978164 [switch] 事象 段階=802.1X 認証 対象=ens4/52:54:00:a0:00:01 結果=成功 理由=RADIUS Access-Accept。要求 6 件、応答 6 件、再送 0 件
2026-12-12T05:46:56.978462 [supplicant A] 事象 段階=EAP-TLS 対象=A/52:54:00:a0:00:01 結果=成功 理由=EAP-Success を受信（サーバー証明書の検証=成功）
2026-12-12T05:46:56.983683 [supplicant A] 事象 段階=MKA 対象=A/52:54:00:a0:00:01 結果=開始 理由=自端末の最終 EAP 成功の後に、EAP セッション 7d42d6df の MSK から CAK/CKN を導出
2026-12-12T05:47:04.404929 [supplicant A] 事象 段階=MKA/SA 対象=A/52:54:00:a0:00:01 結果=送受信SA有効 理由=live=1 potential=0 key_server=yes tx_sa=1 rx_sa=1（前: live=1 tx_sa=0 rx_sa=0）
```

既知の集計不具合: Switch の「802.1X 認証」の RADIUS 要求・応答・再送の件数（`struct access_port` の `radius_requests_sent`、`radius_responses_received`、`radius_retransmissions`）は、認証の成功・失敗の事象を出したときにだけ 0 に戻す。RADIUS の応答がないまま端末側がタイムアウトした試行の件数は、そのポートの次の認証の行に足される（QEMU 4 台の T06 復帰時に `要求 7 件、応答 6 件、再送 3 件` などを観測）。判定には使っておらず、未修正。直すときは、Authenticator が新しい認証を始めた時点（EAP-Request/Identity の送信、または `deauthenticated` の事象）で 0 に戻す。

`decisions.log` の行頭（`<時刻> accept|reject user=… nas=… nas_ip=… nas_port_id=… calling=…`）は変えていない。認可の理由の分類は `rd-inner` の中で `control:Tmp-String-0/1` に入れるだけで、判定の条件は変えていない。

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
| `is_automatic_retry` | MKA の失効による自動の再認証中。認証の期限が来ても止めずに続ける |
| `has_new_eap_session` | 成功した EAP セッションで、まだ KaY を起動していない |
| `has_reauth_failed` | KaY の動作中に再認証が失敗した |
| `session_id` | KaY の鍵を導出した EAP セッションの Session-Id（鍵の名前。秘密ではない） |
| `mka_ready_time`、`has_established_mka` | SA を最後に確認した時刻と、この KaY で SA が成立したか |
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
| `tpm_tcti` | 必須 | TPM の接続先。物理 TPM は `device:/dev/tpmrm0`、swtpm は `swtpm:path=<ソケット>` |
| `tpm_ek_handle`、`tpm_ak_handle` | `0x81010001`、`0x81010002` | EK と AK の永続ハンドル |

### 4.2 主要関数

| 関数 | 処理 | 呼び出す OSS・OS の機能 |
| --- | --- | --- |
| `main` | 設定読み込み → `rd_log_start_dual` → `access_if` の存在確認（`if_nametoindex`。なければ `access_if ... not found` で終了）→ wpa_supplicant の初期化 → メッセージコールバックと標準入力の登録 → 200 ms 周期の `on_periodic_tick` を登録 → メニュー表示 → イベントループ → 後始末 | `wpa_supplicant_init`、`wpa_msg_register_cb`、`eloop_register_read_sock`、`eloop_register_timeout`、`wpa_supplicant_run`、`wpa_supplicant_deinit` |
| `add_wpa_interface` | テンプレートを展開し、memfd 経由で wpa_supplicant にインターフェースを追加する。fd は追加後に閉じる | `rd_render_template_memfd`、`wpa_supplicant_add_iface` |
| `connect_access_port` | 認証用インターフェース（driver `wired`、`auth.conf`）を追加し、EAPOL-Start の再送を設定する | `bring_interface_up`（`SIOCSIFFLAGS`）、`eapol_sm_configure` |
| `start_kay` | KaY 用インターフェース（driver `macsec_linux`、`kay.conf`）を追加する。参加者はまだ作らない | `wpa_supplicant_add_iface`（内部で `ieee802_1x_alloc_kay_sm`） |
| `create_mka_actor` | EAP Session-Id の形式を確かめ、MSK から CAK/CKN を導出させて、KaY の参加者を作る（4.3） | `eapol_sm_get_session_id`、`ieee802_1x_notify_create_actor` |
| `stop_kay` | KaY 用インターフェースを外す。OSS が鍵を消去し、SA と MACsec IF を撤去する | `wpa_supplicant_remove_iface` |
| `check_authentication_progress` | 最終 EAP 成功なら KaY を起動する（動いていれば作り直す）。期限切れなら止める | — |
| `check_mka_session` | 参加者を作り、暗号スイートの違い（KaY を作った直後の設定の誤りと、Key Server の指定に従った変化の両方）、MKA の失効、未成立（12 秒）、再認証の失敗を見つけて、切断または再認証する | — |
| `restart_authentication` | 接続を捨て、Logoff を送らずに認証からやり直す | — |
| `is_macsec_ready` | 送受信 SA があり、KaY とカーネルの暗号スイートがどちらも GCM-AES-256 かを判定する | `rd_macsec_uses_required_cipher` |
| `disconnect_access_port(mode)` | `mode` が `DISCONNECT_LOGOFF` なら EAPOL-Logoff を送る。KaY、認証の順にインターフェースを外す | `eapol_sm_notify_logoff`、`wpa_supplicant_remove_iface` |
| `on_wpa_message` | 認証用インターフェースのイベントだけを見る。`CTRL-EVENT-EAP-STARTED` で成功フラグを下ろし、`-SUCCESS` で立て、`-FAILURE` で下ろす | `wpa_msg_register_cb` のコールバック |
| `on_periodic_tick` | 最終 EAP 成功の判定と KaY の起動、認証タイムアウト、MACsec IF のアドレス付与、状態の更新を行い、200 ms 後に自身を再登録する | `os_get_reltime`、`os_reltime_expired` |
| `is_port_authorized` | 最終 EAP 成功を判定する（4.3） | `eapol_sm_failed` |
| `collect_mka_status` | KaY の MKA・SA の状態を読む。本体は `src/common/rd_mka_status.c` の `rd_mka_status_collect`（Switch と共用）で、principal 参加者の Live Peer 数、有効な送信 SA（`in_use && enable_transmit`）、有効な受信 SA（`in_use && enable_receive`）を数える | `ieee802_1x_kay_i.h` の `participant_list`、`txsc->sa_list`、`rxsc_list` |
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
    M->>W: create_mka_actor: ieee802_1x_notify_create_actor（MSK → CAK/CKN）
    W->>K: MACsec IF（macsec0）と SC/SA を作成
    M->>K: ensure_macsec_interface_address
    W-->>M: collect_mka_status: 送信 SA・受信 SA が有効
    M->>M: state: authenticated-waiting-mka -> sa-ready
```

- **最終 EAP 成功の判定**（`is_port_authorized`）: 次の3条件をすべて満たすこと。
  1. `eap_success_seen` が真。
  2. `wpa_state == WPA_COMPLETED`。`auth.conf` の `eapol_flags=0` の有線 802.1X では、COMPLETED にはサプリカントポートの Authorized と同時に入る。
  3. `eapol_sm_failed` が偽。
- **KaY の起動**（`check_authentication_progress`）: 新しい EAP セッションが成功し、`is_port_authorized()` が真のときに `start_kay` を呼ぶ。動作中に再認証が成功したときも、古い KaY を鍵ごと捨ててから呼ぶ。Switch の KaY の状態も、もう一方の端末の状態も見ない。先に始まった側は MKPDU を送りながら待つ。
- **参加者の作成**（`create_mka_actor`）: `start_kay` の次の周期で呼ぶ。wpa_supplicant は追加したインターフェースの準備の中で KaY を作り直すので、同じ周期で作ると参加者が消える。`ieee802_1x_notify_create_actor` は 1 つのインターフェースから EAPOL（MSK、Session-Id）と KaY の両方を読むため、呼び出しの間だけ、認証用インターフェースの `kay` に KaY 用インターフェースの KaY を入れ、直後に NULL へ戻す。CAK/CKN の導出は OSS が行い、値は `main.c` に渡らない。失敗しても事前共有鍵などには切り替えない。
- **MKA の動作**: MKA の相手は Switch の、自分のポートの KaY。EAP から導出した鍵では、Authenticator である Switch が鍵サーバーになる。SAK の生成と配布、SA の設定は OSS に任せる。ポリシー: `macsec_policy=1`、`macsec_integ_only=0`（暗号化あり）、`macsec_replay_protect=1`、`macsec_replay_window=0`。カーネルの受信検証は strict。暗号スイートは `macsec_csindex=1`（`src/pae/ieee802_1x_kay.c` の `cipher_suite_tbl[1]` = GCM-AES-256、SAK 32 バイト、ICV 16 バイト）。鍵サーバーが別の暗号スイートを指定すると、端末の KaY は設定に関係なく従うので、`check_mka_session` と `is_macsec_ready` が実際の状態を確かめ、GCM-AES-256 でなければ切断する。暗号化・受信検証・リプレイ判定はカーネルの MACsec（offload なし）が行い、その結果は `ip -s macsec show` の受信統計に出る: 完全性検証の失敗は `InPktsNotValid`、リプレイ判定は `InPktsLate`（復号の前に PN で判定）、受理は `InPktsOK`。rd-supplicant も rd-switch もこれらの統計を読まず、事象ログにも出さない（試験スクリプトが直接読む）。
- **SAK の世代交代**: Switch の KaY（鍵サーバー）が区間ごとに行う（5.7）。以下の OSS の動作は、端末と Switch で同じソース（hostap 2.12 の `src/pae`）による。既定のままで、rd_lab は契機を足していない。鍵サーバーは、SAK Use を作るたびに自分の送信 SA の次の PN（カーネルから `secy_get_transmit_next_pn` で読む）と受信の最小 PN、相手の SAK Use の LPN を `pn_exhaustion`（0xC0000000）と比べ、超えていれば新しい SAK を作って配る（ログ `KaY: My OLPN exhaustion` / `My LLPN exhaustion` / `Peer LPN exhaustion`）。ほかの契機は鍵サーバーの選出・参加者の変化と暗号スイートの変更で、`ieee802_1x_kay_new_sak()` は 2.12 に呼び出し元がない。直前の配布から `MKA_LIFE_TIME`（6 秒）たつまでは作らない（`Life time has not elapsed since prior SAK distributed`）。新しい SAK は次の AN（0 → 1 → 2 → 3 → 0）に入り、両端は新しい受信 SA を入れて送信の使用中 AN を切り替え、旧 SA を `MKA_SAK_RETIRE_TIME`（3 秒）の後に消す（端末間 MACsec の版の T11 では 0.2 秒の分解能で、新旧の SA が重なる期間と約 3 秒後の退役を観測した。0.2 秒より細かい順序は確かめていない）。MACsec IF と MKA の参加者（MI）は作り直さない。rd-supplicant は送受信 SA の数の変化を事象 `段階=MKA/SA`（`tx_sa=1 → 2 → 1`）として出すが、AN・PN・鍵識別子は出さない。T11 はそれらを `ip macsec show` の SA の行で観測する。そこに出る `key` は鍵識別子 KI（鍵サーバーの MI 12 バイト＋鍵番号 KN 4 バイト）で、SAK の値ではない。端末の「4) 再接続」は、KaY と MACsec IF を撤去して EAP-TEAP からやり直すので、MKA の参加者と MACsec IF（ifindex）が作り直され、接続中の世代交代とは区別できる。CAK/CKN は、SAK の世代交代では変わらない。変わるのは、新しい EAP セッションで KaY を作り直したときだけ。
- **送受信 SA の成立**: `collect_mka_status` で、有効な送信 SA と受信 SA がどちらも 1 以上で、暗号スイートが GCM-AES-256（`is_macsec_ready`）なら `sa-ready` とする。Switch との区間だけの状態で、もう一方の端末とは関係しない。

### 4.4 切断・再接続・終了

| 操作・事象 | 処理（`src/supplicant/main.c`） | Logoff |
| --- | --- | --- |
| 3) 切断 | `disconnect_access_port(DISCONNECT_LOGOFF)`: `eapol_sm_notify_logoff(auth->eapol, true)` → `remove_wpa_interface(&supplicant.kay)`（MACsec IF と SA はドライバが削除する） → MACsec IF が残っていないかログに出す → `remove_wpa_interface(&supplicant.auth)` | 送る |
| 4) 再接続 | `disconnect_access_port(DISCONNECT_LOGOFF)` の後に `connect_access_port()` | 送る |
| 0) 終了 | `disconnect_access_port(DISCONNECT_STOP)` → `eloop_terminate` | 送らない |
| SIGINT / SIGTERM | `wpa_supplicant_run` が終わった後、`main` が `disconnect_access_port(DISCONNECT_STOP)` → `wpa_supplicant_deinit` → `rd_log_close` | 送らない |
| 認証タイムアウト | `on_periodic_tick` が `disconnect_access_port(DISCONNECT_STOP)` | 送らない |
| MKA の失効・未成立、再認証の失敗 | `restart_authentication`: `disconnect_access_port(DISCONNECT_STOP)` の後に `connect_access_port()`。成立するか、利用者が切断するまで繰り返す | 送らない |
| 暗号スイートが GCM-AES-256 でない | `check_mka_session` が `disconnect_access_port(DISCONNECT_STOP)`。自動ではやり直さない | 送らない |
| 標準入力の EOF | `on_stdin_readable` が読み取りを外し、ログを出して動き続ける | — |

Logoff の直後は、Authenticator が前のセッションを片付けている途中のことがある。hostapd は Logoff の数秒後に端末の情報を消すので、その間に届いた最初の EAPOL-Start は捨てられることがある。このため `connect_access_port` は、`eapol_sm_configure(sm, -1, -1, eapol_start_period, auth_timeout / eapol_start_period + 1)` で、`auth_timeout` 内に EAPOL-Start を再送させる。

### 4.5 タイムアウトと失敗

| 事象 | 処理 |
| --- | --- |
| `auth_timeout` 秒以内に最終 EAP 成功がない | `on_periodic_tick`: `EAP did not succeed within N s; KaY not started` を出して `disconnect_access_port(DISCONNECT_STOP)` |
| EAP-Failure | `on_wpa_message`: 成功フラグを下ろしてログを出す。再試行は wpa_supplicant に任せ、上限は `auth_timeout` |
| EAP セッションから CAK/CKN を導出できない | `create_mka_actor`: `KaY not started: no usable EAP keying material` を出す。12 秒後に認証からやり直す |
| 送受信 SA が 12 秒成立しない（`MKA_SESSION_TIMEOUT_S`） | `check_mka_session`: 事象ログ `段階=MKA 結果=タイムアウト` に対向と ICV 不一致の数を出し、認証からやり直す |
| 成立していた MKA の対向を失った | `check_mka_session`: `re-authenticating: MKA の失効` を出し、認証からやり直す |
| テンプレートの未定義プレースホルダ、memfd の失敗、インターフェース追加の失敗 | `add_wpa_interface` が NULL を返す。`connect: failed to start EAP-TEAP interface` または `KaY failed to start` を出す |
| 必須設定の欠落 | `rd_config_get_required` が `exit(2)` |

### 4.6 状態表示（メニュー 2）

```
status: state=<disconnected|authenticating|authenticated-waiting-mka|sa-ready>
  auth: wpa_state=<..> eap_success_event=<yes|no> eapol_failed=<yes|no> method=<..> port=<Authorized|Unauthorized>
  kay: running principal=<yes|no> live_peers=<n> key_server=<yes|no> tx_sa_on=<n> rx_sa_on=<n>
  kay policy: cipher=<GCM-AES-256|not-ready> protect=<on|off> encrypt=<on|off> validate=<disabled|checked|strict> replay=<on|off> window=<n>
  macsec_if=<IF名|none>
```

認証を止めているときは `auth: stopped`、KaY を止めているときは `kay: stopped` を表示し、`kay policy` 行は出さない。

## 5. switch（`src/switch/`）

構成 B（Linux 4 台、予備確認 B-L）専用。構成 A の商用 Switch は製品の標準機能を使い、このプログラムは使わない。MACsec と MKA をポートごとに終端する。主体ごとの責務は[基本設計書 3.5](basic-design.md#35-責務の分担)。

### 5.1 設定

| 設定キー（`src/switch/etc/switch.conf.example`） | 既定値 | 用途 |
| --- | --- | --- |
| `port_a`、`port_b` | 必須 | 端末 A、端末 B をつなぐアクセス NIC（例 `enp1s0`、`enp2s0`）。IP は付けない |
| `bridge` | `br0` | 作成または利用するブリッジ。入れるのは MACsec 仮想 NIC だけ |
| `radius_if` | 必須 | RADIUS への NIC（例 `enp3s0`）。ブリッジに入れない。hostapd の `radius_client_dev` |
| `nas_addr` | 必須 | `radius_if` に OS で付けた NAS のアドレス。`own_ip_addr` と `radius_client_addr`（RADIUS の送信元） |
| `radius_addr`、`radius_port` | 必須、1812 | RADIUS サーバー |
| `secret_file` | 必須 | RADIUS 共有秘密のファイル |
| `mka_priority` | 16（0〜254） | MKPDU に載せる Key Server 優先度。EAP から導出した鍵では、値に関係なく Switch が Key Server になる |
| `lease` | 10（最小 3） | 転送の許可のリース秒数 |
| `template_dir` | `<prefix>/templates` | `hostapd.conf`、`kay.conf`、`port.nft` の場所 |
| `log_dir` | `<prefix>/var/log`（例の設定では `/var/log/rd_lab`） | ログの出力先 |

MACsec 仮想 NIC の名前は `macsec-a`、`macsec-b` に固定する。

### 5.2 ポートの状態と hostapd インターフェース

ポートごとの状態は `struct access_port` に持つ。所有者は `src/switch/main.c` だけで、hostapd の eloop（単一スレッド）からだけ触る。

| メンバー | 内容 |
| --- | --- |
| `ifname`、`macsec_ifname`、`label` | アクセス NIC、対応する仮想 NIC、`a`/`b`（秘密のディレクトリ名とカウンタ名） |
| `auth_iface` | 認証用の hostapd インターフェース。常に動く |
| `kay_iface` | KaY 用の hostapd インターフェース。認可の間だけ動き、それ以外は NULL |
| `station_addr`、`has_unused_stations` | ポートを使っている端末の MAC と、ほかに認証を通った（使わせない）端末がいるか |
| `session_id` | KaY の鍵を導出した EAP セッションの Session-Id |
| `session_start_time`、`has_established_mka`、`kay_start_failed` | セッションの経過を判断するための値 |
| `conditions` | 転送を許す 6 つの条件（下の表） |
| `is_forwarding` | nftables の `forward_ports` に入れてある |
| `carrier_changes` | 直近に読んだリンクの変化回数 |

1 ポートに hostapd インターフェースを 2 つ使う。同じアクセス NIC の上で、同じ eloop で動く。

| 種類 | テンプレート | ドライバ | 担当 | 動く期間 |
| --- | --- | --- | --- | --- |
| 認証用 | `hostapd.conf` | `wired` | 802.1X Authenticator、RADIUS クライアント（NAS） | 起動から停止まで |
| KaY 用 | `kay.conf` | `macsec_linux` | MSK から導出した CAK/CKN の MKA、カーネルへの SA の設定 | EAP セッションごと。認可から、認可解除または再認証の成功まで |

- 2 つに分けた理由: 認証用に `macsec_linux` を使うと、EAPOL を受けるたびに端末の登録と MKA の作成が結び付き、認可の前に MKA が始まる。分けると「認可してから MKA」の順序を rd-switch が決められる。
- KaY 用は `ieee8021x` を使わず、`max_num_sta=0` で端末の登録をさせない。`start_kay` が上流の公開関数 `ieee802_1x_alloc_kay_sm_hapd` と `ieee802_1x_notify_create_actor_hapd` を呼び、**認証用インターフェースの端末（`sta`）を、KaY 用インターフェースの KaY に結び付ける**。MSK の取り出しと CAK/CKN の導出は OSS の中で終わる。1 つのインターフェースにまとめないのは、hostapd が新しい MAC を見るたびに KaY を作り直し、ほかの機器がフレームを 1 つ送るだけで動作中の MKA が消えるため。

転送を許す条件（`struct forwarding_conditions`）。**6 つを別々に管理し、全部そろったときだけ転送する**（`is_forwarding_permitted`）。

| 条件 | 意味 | 読み方 |
| --- | --- | --- |
| `eap_authenticated` | 端末の EAP 認証が成功し、そのセッションの鍵で KaY を始めた | `start_session`（鍵素材が使えなければ不成立のまま） |
| `station_authorized` | hostapd がポートを認可している | `sta_authorized_cb`（`on_station_authorized`） |
| `mka_established` | 主参加者がいて、Live Peer が 1 以上で、KaY が MACsec の使用を決めている | `rd_mka_status_collect`（0.2 秒ごと） |
| `sa_enabled` | 使用中の送信 SA と受信 SA が両方ある | 同上 |
| `link_up` | アクセス NIC のリンクがある | sysfs の `carrier`、`carrier_changes`（0.2 秒ごと） |
| `has_required_cipher` | KaY とカーネルの仮想 NIC の両方が GCM-AES-256。ログでは `aes256=` | `rd_mka_status_collect` と `rd_macsec_uses_required_cipher`（netlink。0.2 秒ごと） |

### 5.3 初期化の順序（`main`）

0. **設定・NIC の確認**（`check_network_topology`）。次のどれかを満たさなければ、nft にもブリッジにも触れずに終了コード 1 で終わる。
   - `port_a`・`port_b`・`radius_if` が存在し（`if_nametoindex`）、互いに異なり、ブリッジ名とも異なること。
   - `rd_interface_has_ipv4(radius_if, nas_addr)` が真であること。
   - `rd_route_source_address(radius_addr)` が `nas_addr` と一致すること。
1. **転送を止める**（`load_packet_filter`）: `build_ruleset` が `port.nft` に NIC 名を差し込み、`run_nft_command`（`nft_run_cmd_from_buffer`）で、テーブル `netdev rd_lab` と `bridge rd_lab` を 1 回のバッチで作り直す。`forward_ports` は空で、NIC の入口と `forward` の policy は drop。仮想 NIC をブリッジに入れる前に、この状態にする。
2. **ブリッジと仮想 NIC**（`setup_bridge`）:
   - `create_bridge`: `SIOCBRADDBR` で作り、`group_fwd_mask=0`（リンクローカルのグループ宛てを転送しない）、`stp_state=0`、IPv6 無効にする。
   - `setup_access_port`（ポートごと）: アクセス NIC がブリッジに入っていれば外す。前回の異常終了で残った仮想 NIC は、古い SA ごと消す（`rd_macsec_link_delete`）。作り直して（`rd_macsec_link_create`）ブリッジに入れ、アクセス NIC を up にする。仮想 NIC は down のままで、MKA が成立したときに hostapd のドライバが up にする。
3. **hostapd ライブラリ**（`init_hostapd_library`）: `hostapd_logger_register_cb(on_hostapd_log)`、`eap_server_register_methods`、`eloop_init`、`random_init`、`eloop_register_signal_terminate(on_terminate_signal)`。`struct hapd_interfaces` に `hostapd_config_read`、`hostapd_reload_config`、`hostapd_for_each_interface`、自作の `init_interface_driver` を `driver_init` に設定する。
4. **認証用インターフェース**（`create_auth_interfaces`、`start_auth_interfaces`）: `hostapd.conf` を展開し、memfd で `hostapd_init` に渡し、`bss[0]->sta_authorized_cb = on_station_authorized` を設定する。`init_interface_driver` がドライバの `hapd_init` と `get_capa` を呼び（上流 main.c の static な `hostapd_driver_init` のうち、有線に当てはまる部分）、`hostapd_setup_interface` で動かす。`radius_client_addr` と `radius_client_dev` により、RADIUS のソケットは `nas_addr` に bind され、`radius_if` に束縛される。
5. リースの更新（`on_lease_refresh`、`lease/3` 秒ごと）と監視（`on_monitor_ports`、0.2 秒ごと）を登録して `ready: embedded hostapd ...` を出し、`eloop_run` に入る。

### 5.4 MACsec 仮想 NIC（`src/switch/macsec_link.c`）

`rd_macsec_link_create` が libnl で `macsec-a`・`macsec-b` を作る。hostapd の `macsec_linux` ドライバは、親 NIC、SCI、暗号スイートが同じ仮想 NIC がすでにあれば、作らずにそれを使う（ログ `link already exists, using it`）。これを使って、名前とブリッジへの登録を rd-switch が決め、SA の設定は hostapd に任せる。

| 項目 | 値 |
| --- | --- |
| SCI | アクセス NIC の MAC ＋ ポート 1（KaY と同じ値） |
| 暗号スイート | GCM-AES-256、ICV 16 バイト。作った後は変えられない。`kay.conf` の `macsec_csindex` と違えば、ドライバが見つけられず KaY は起動しない |
| 送信 | `protect on`、`encrypt on` |
| 受信 | `validate strict`、リプレイ保護あり、窓 0 |
| オフロード | なし（指定しない） |

- KaY を止めると、SA はドライバが消し、仮想 NIC は残る（SA のない `macsec-a` は何も送受信できない）。
- 正常終了では `delete_macsec_links` が仮想 NIC を消す。異常終了では残り、次の起動で作り直す。
- MKA の成立時に hostapd のログに出る `set_offload` 非対応の行は、オフロードを使わないので影響しない。

### 5.5 nftables のルール（`src/switch/templates/port.nft`）

| テーブル・チェーン | フック・優先度 | 内容 |
| --- | --- | --- |
| `netdev rd_lab` の `ingress_a`・`ingress_b` | アクセス NIC の ingress −500、policy drop | 認証 EAPOL（0x888E、type≠5）、MKA（0x888E、type 5）、MACsec（0x88E5）だけを accept する。**ほかは平文として捨てる**。種別ごとに `in_<a|b>_<eapol|mka|macsec|plain>` で数える |
| `bridge rd_lab` の `obs_in` | prerouting −350 | 仮想 NIC から入った復号済みフレームを `in_<a|b>_data` で数える |
| `bridge rd_lab` の `forward` | forward 0、policy drop | EAPOL と MACsec は、復号した中身であっても捨てる。`iifname @forward_ports oifname @forward_ports` だけを accept する |
| `bridge rd_lab` の `obs_out` | forward 100 | `forward` が通したフレームだけを `out_<a|b>_data` で数える |
| `bridge rd_lab` の `input` | input 0、policy drop | Switch 自身は端末からのデータを受けない |

- 入口で通した EAPOL・MKA・MACsec も、アクセス NIC がブリッジに入っていないので、もう一方の端末へは転送されない。EAPOL と MKA は hostapd が受け、MACsec はカーネルが検証・復号して仮想 NIC に渡す。
- 平文は、MACsec の処理より前の入口で捨てる。VLAN タグ付き、二重タグ、ブロードキャスト、マルチキャストも同じ規則で捨てる。
- `forward_ports` は timeout 付きの集合で、要素（`macsec-a`、`macsec-b`）は rd-switch が更新し続ける間だけ残る。

### 5.6 認可・MKA・転送の制御

```mermaid
sequenceDiagram
    participant T as 端末
    participant H as hostapd（認証用）
    participant M as src/switch/main.c
    participant Y as hostapd（KaY 用）
    participant K as カーネル（MACsec・nft）
    T->>H: EAP（RADIUS 中継）→ Access-Accept（MSK、EAP-Key-Name）
    H->>M: on_station_authorized(1)
    M->>H: read_session_keying: Session-Id の形式、MSK の有無と長さ
    M->>Y: start_kay: hostapd_init（kay.conf）→ notify_create_actor_hapd（MSK → CAK/CKN）
    Note over M: eap=yes authorized=yes。転送はまだ遮断
    T->>Y: MKPDU
    Y->>T: MKPDU（Key Server として SAK を配布）
    Y->>K: macsec-a に送受信 SA を設定
    loop on_monitor_ports（0.2 秒ごと）
        M->>Y: rd_mka_status_collect
        M->>K: carrier・carrier_changes を読む
    end
    Note over M: 6 条件がそろった
    M->>K: add element forward_ports { "macsec-a" timeout <lease>s }
    loop lease/3 秒ごと
        M->>K: delete + add（1 バッチでリース更新）
    end
    T->>H: EAPOL-Logoff
    H->>M: on_station_authorized(0)
    M->>K: delete element forward_ports { "macsec-a" }
    M->>Y: stop_kay（次の監視で。SA はドライバが消す）
```

| 関数 | 処理 |
| --- | --- |
| `on_station_authorized` | 認可: 端末の MAC と条件を記録し、監視をすぐに予約する。**転送は許さない**。すでに別の端末が使っていれば、引き継がせない。解除: その場で転送を止め、KaY の停止を予約する |
| `monitor_port` | 1. リンク断を調べ、端末がいれば認可を取り消す。2. `synchronize_kay_with_session`。3. MKA・SA・暗号スイートの状態を条件に写す。4. `update_forwarding`。5. `end_failed_session` |
| `synchronize_kay_with_session` | KaY を、認可した端末の今の EAP セッションに合わせる。Session-Id が変わっていれば（再認証の成功）、転送を止め、古い KaY を鍵ごと捨てて作り直す。再認証の途中は、結果が出るまで古い KaY を使う |
| `read_session_keying` | Session-Id が 13 バイトで先頭が 0x37（TEAP）、MSK が 64 バイトであることを確かめる。鍵の値は読まない |
| `end_failed_session` | MKA が失効した、または 12 秒成立しないときに、認可を取り消す |
| `update_forwarding` | 条件の全体を見て、転送を許す・止める唯一の関数。変わったときだけログと事象ログを出す |
| `start_session`、`start_kay` | 鍵素材を確かめ、`kay.conf` を memfd で渡して KaY を始める。失敗したら、このセッションでは再試行せず、遮断のままにする |
| `detect_link_loss` | `carrier` が 0、または `carrier_changes` が前回と違えば「断があった」とする。0.2 秒より短い断も分かる |
| `revoke_authorization` | 転送を止め、`hostapd_free_stas` で端末の認証状態を消す。再び通信するには再認証が要る |
| `on_lease_refresh` | 許しているポートのリースを更新する。失敗したら、そのポートを止める |
| `block_forwarding` | 1 ポートを止める。失敗したら全ポートを止める（`flush set`） |

- KaY の開始・停止を `on_station_authorized` の中で行わず、eloop に戻ってから行う（`schedule_monitor_now`）。hostapd のコールバックの途中で hostapd のインターフェースを作成・削除しないため。
- MKA と SA の変化を hostapd は通知しないので、0.2 秒ごとに読む。MKA の対向喪失で転送が止まるまでは、MKA の 6 秒に、最大 0.2 秒が加わる。
- MKA が切れたときは、認可も取り消す。EAP から導出した鍵では、OSS の KaY は対向を失うと約 6 秒で参加者を消し、応答がなければ 5 回（約 10 秒）で送信をやめる（`MAX_RETRY_CNT`）。同じ鍵では復帰しないので、端末に新しい EAP セッションを始めさせる。
- 「再認証」は 3 つの場合に起こる: 端末のやり直し、認可の取り消しの後、端末と同じ MAC の EAPOL-Start。hostapd からの定期的な再認証は使わない（`eap_reauth_period=0`）。
- `rd-switch` が異常終了・停止すると、リースの更新が止まり、各要素は `lease` 秒後に消える（fail-closed）。それまでは、カーネルに残った SA で通信が続く。

### 5.7 SAK の配布と更新

- SAK は、ポートごとの KaY が別々に作る。区間 A と B の SAK は独立で、片方の更新は、もう一方の SA と通信に影響しない。
- Key Server は Switch（EAP から導出した鍵では Authenticator が担う）。更新の契機は hostapd の KaY の既定のまま（どちらかの PN が `0xC0000000` を超える、参加者の変化）で、rd-switch は契機を足していない。直前の配布から 6 秒たつまでは作らない。
- 旧 SA は、切り替えの約 3 秒後に消える（OSS の動作）。
- SAK は 256 bit。KEK（128 bit）で包んで配る。SAK の更新では CAK/CKN は変わらない。

### 5.8 終了と資源の解放

`eloop_run` が SIGINT/SIGTERM（`on_terminate_signal`）で終わると、`shutdown_switch` が次の順で解放する。

1. `block_all_ports`（`ports closed (forward policy drop remains)`）。先に転送を止めるのは、解放の途中で落ちても許したままにしないため。
2. リースの更新を取り消し、`stop_kay`、認証用インターフェースの `hostapd_interface_deinit_free`、監視の取り消し。
3. `delete_macsec_links`（仮想 NIC の削除）。nftables のテーブルは残すので、アクセス NIC の平文は捨て続ける。
4. ドライバの `global_deinit`、`random_deinit`、`eloop_destroy`、`eap_server_unregister_methods`、`nft_ctx_free`、`os_program_deinit`。

起動途中の失敗（ルールの読み込み、ブリッジ、秘密、hostapd の設定や起動）でも、転送を止めてから終了コード 1 で終わる。5.3 の 0 の失敗は、ルールを読み込む前なので nft に触れない。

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
| `attest_registry` | 必須 | `$ENV{RD_ATTEST_REGISTRY}`（端末ごとの証明書・AK・EK・PCR の期待値） |
| `attest_timeout` | 10 | `$ENV{RD_ATTEST_TIMEOUT}`（CHALLENGE から EVIDENCE までの秒数） |
| `libdir`、`dictdir` | `<prefix>/lib`、`<prefix>/share/freeradius` | `$ENV{RD_RADIUS_LIBDIR}`、`main_config.dictionary_dir` |
| （`bundle/radius.secret`） | — | `$ENV{RD_RADIUS_SECRET}`（解析後に削除する） |

raddb（`src/radius/raddb/`。配布物では `<prefix>/raddb/`）は静的ファイルで、次のように構成する。

- `clients.conf`: NAS は1台。`require_message_authenticator = yes`。
- `mods-enabled/eap`: EAP-TEAP のみ、TLS 1.2 のみ、暗号スイートは 1 つ、クライアント証明書が必須、セッションキャッシュなし。内側は仮想サーバー `rd-inner` で処理する。
- `sites-enabled/rd_lab`:
  - 外側の `authorize` は、`rd_teap` でトンネルの値を読んでから `eap` を呼び、`ok`/`updated` で戻る。それ以外は Reject にする。
  - `rd-inner` の `authorize` は、`TLS-Client-Cert-Common-Name` と外側・内側の `User-Name` が一致し、`A` または `B` のときだけ `rd_teap`（アテステーション）に進む。Accept を直接返す経路はない。
  - 外側の `post-auth` は、`rd_teap` で最終判定を行い、Switch が EAP-Key-Name を要求していれば EAP Session-Id を返し（RFC 7268 2.2）、`linelog` で判定を1行残す。MSK は `rlm_eap_teap` が MS-MPPE-Recv-Key・Send-Key に入れる。EMSK は内部の属性で、パケットに載らない。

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

### 6.3 アテステーションと最終判定（`rlm_rd_teap`）

`rd-radius` が dlopen する FreeRADIUS のモジュール。FreeRADIUS のソースは変えていない。

| 時点 | 関数 | 処理 |
| --- | --- | --- |
| 起動 | `rlm_rd_teap.c: mod_instantiate`、`attest_registry.c` | 登録を読む。鍵の種類と属性が合わなければ起動しない |
| 外側の authorize | `teap_tunnel.c: rd_teap_tunnel_find` | EAP の State からセッションを探し、TLS 1.2・EMS・再開なしを確かめて、トンネル固有の値、Session-Id、証明書の SHA-256 を写す。アテステーションの状態は、そのトンネルの SSL に結び付けて持つ |
| 内側の authenticate | `send_challenge` → `attest_verifier.c` | 登録と証明書を照合し、nonce と資格情報を作る |
| 内側の authenticate | `check_evidence` → `attest_verifier.c` | 判定する。合格なら内側の MSK・EMSK を `rlm_eap_teap` に渡す |
| 外側の post-auth | `mod_post_auth` | 最終判定。合格した端末名が User-Name と一致しなければ `refuse_access_accept` で拒否に変える。一致すれば EAP-Key-Name を入れる |

アテステーションの状態（`attest_verifier.h`）。1 つの TLS のトンネルに 1 つで、戻る遷移はない。

```mermaid
stateDiagram-v2
    [*] --> NOT_STARTED: TLS のトンネル
    NOT_STARTED --> WAITING: 登録と証明書が一致、CHALLENGE を送信
    NOT_STARTED --> FAILED: 登録がない・証明書が違う
    WAITING --> PASSED: EVIDENCE がすべての条件を満たす
    WAITING --> FAILED: 期限切れ・条件の不成立
    PASSED --> 認可: Crypto-Binding・Result の成功と、端末名の一致
    PASSED --> 拒否: 上のどれかの不成立
    FAILED --> 拒否
    認可 --> [*]: Access-Accept → KaY の開始
    拒否 --> [*]: Access-Reject（やり直しは新しいトンネルから）
```

- FreeRADIUS 3.2.11 の `eaptls_gen_eap_key` は、TLS 1.2 の TEAP の Session-Id を 65 バイトの別の値にする。端末（wpa_supplicant の `eap_teap_session_id`）と CKN が合わないので、このモジュールが tls-unique から正しい 13 バイトを作る。
- FreeRADIUS は SSL の拡張データの番号 10〜18 を固定で使う。自作の番号は、それより後ろを確保する。

### 6.4 TEAP の内部処理と、OSS・自作の分担

| 処理 | 端末 | RADIUS | 担当 | 根拠 |
| --- | --- | --- | --- | --- |
| 外側の TLS、証明書の検証 | wpa_supplicant `eap_teap.c: eap_teap_process` | `rlm_eap_teap/eap_teap.c: eap_teap_process` | OSS・OpenSSL | RFC 9930、RFC 5246 |
| 内側の Identity、方式の選択 | `eap_teap_phase2_request` | `eap_teap_phase2` → `rd-inner` | OSS。認可規則は raddb | RFC 9930 |
| CHALLENGE / EVIDENCE | `attest_peer.c`、`tpm_device.c` | `rlm_rd_teap.c`、`attest_verifier.c`、`tpm_crypto.c` | **自作**（EAP Type 255） | rd_lab の方式。TPM の構造は TPM 2.0 Library |
| TPM の通信・構造の変換 | libtss2-esys・mu・tctildr | libtss2-mu | OSS | TPM 2.0 Library Part 2・3 |
| トンネル固有の値 | OpenSSL の exporter（`attest_peer.c` が呼ぶ） | 同（`teap_tunnel.c`） | OpenSSL | RFC 5705、RFC 7627 |
| 鍵の混合（S-IMCK、CMK） | `eap_teap_common.c: eap_teap_derive_imck` | `eap_teap_derive_imck` | OSS | RFC 9930 |
| Crypto-Binding | `eap_teap_process_crypto_binding` | `eap_teap_append_crypto_binding`、`eap_teap_validate_crypto_binding` | OSS | RFC 9930 |
| 最終の MSK | `eap_teap_derive_msk` | `eap_teap_process` の後の MS-MPPE 属性 | OSS | RFC 9930、RFC 2548 |
| 最終判定 | — | `mod_post_auth` | **自作** | rd_lab の要求 |
| CAK/CKN の導出、MKA | `ieee802_1x_notify_create_actor` | （Switch の hostapd の KaY） | OSS | IEEE 802.1X（本文は未照合） |
| 暗号化・復号 | Linux カーネル | （Switch の Linux カーネル） | カーネル | IEEE 802.1AE（本文は未照合） |

TEAP からの鍵の流れ: 外側の TLS の `session_key_seed` に、内側の MSK・EMSK を `eap_teap_derive_imck` で混ぜて S-IMCK と CMK を作る。CMK で両端が Crypto-Binding を確かめ、S-IMCK から最終の MSK を作る。RADIUS は MSK を Access-Accept で Switch に渡し、端末と Switch の KaY が CAK/CKN を導出する。

### 6.5 終了と資源の解放

`radius_event_process` から戻ると、次の順で解放する。

1. SIGTERM を無視にする。
2. `radius_event_free`、`modules_free`、`xlat_free`、`fr_state_delete`、`main_config_free`、`tls_global_cleanup`、`talloc_free`。
3. `stopped (status N)` を出して `rd_log_close` を呼ぶ。

起動中のエラーは `EXIT_FAILURE` で終わる。

## 7. 鍵と秘密の扱い

| 秘密 | 発行時の置き場所 → 配布先 | 読む役割 | OSS への渡し方 | メモリ上の後始末 |
| --- | --- | --- | --- | --- |
| 端末の秘密鍵 `client.key` | `secrets/<a|b>/` → 端末 A/B の `bundle`（例 `/etc/rd_lab/secrets/a`） | supplicant | `auth.conf` の `private_key` にパスだけを書く。鍵は OpenSSL が読む | OSS が保持 |
| MSK（EAP セッションごと） | ファイルなし。端末は TLS から、Switch は Access-Accept から得る | supplicant、switch | OSS の中だけ | 再認証の開始、切断、認可の取り消しで、OSS が解放する |
| CAK・CKN・KEK・ICK・SAK（区間とセッションごと） | ファイルなし。MSK から導出、または MKA で配る | supplicant、switch | OSS の KaY の中だけ | KaY の停止で OSS が消去する。消去が最適化で消えないように、2.1 のフラグでビルドする |
| RADIUS 共有秘密 `radius.secret` | `secrets/switch/` → Linux Switch の `secret_file`（構成 A では商用 Switch に手で設定）。`secrets/radius/` → RADIUS の `bundle` | switch、radius | switch: `hostapd.conf` を展開して memfd で渡す。radius: 環境変数 `RD_RADIUS_SECRET` | switch: 展開した文字列と秘密のバッファを `rd_secure_wipe`。radius: 秘密のバッファを `rd_secure_wipe`、解析後に `unsetenv` |
| RADIUS サーバーの秘密鍵 `radius.key` | `secrets/radius/` → RADIUS の `bundle` | radius | `mods-enabled/eap` の `private_key_file` にパスを書く | OSS が保持 |
| CA の秘密鍵 | `secrets/issuer/`（配布しない） | どの実行ファイルも読まない | — | 発行用ホストに残す |

- 発行: `scripts/pki.sh init` は、EC P-256 の鍵、有効期間 `PKI_DAYS`（既定 90 日）、RADIUS 共有秘密（128 bit の hex）を作る。MKA の鍵は作らない。`umask 077` と `chmod -R go-rwx` で保護し、値は表示しない。
- 配布: 秘密は配布物（tar）に入れない。秘密バンドルは役割ごとに別にコピーする（README 2 章）。設定例（`etc/*.conf.example`）には秘密のパスだけを書く。`make` も `make dist` も `secrets/` を参照しない。
- 権限: 秘密は 0700/0600、秘密を含まない生成物（ログ、`run_dir`、試験結果、ビルドの出力）は 0755/0644 にする（README 1.4）。
- 読み込み: `rd_read_secret_file` は、group/world の権限があるファイルを拒否する。
- ログ: wpa_supplicant と hostapd のログ水準は `MSG_INFO` に固定し、`-K` 相当の鍵の出力はしない。FreeRADIUS は `rad_debug_lvl = 0` にする。
- 検査: `tests/check-secrets.sh` が、証跡ファイルと git の全履歴に、共有秘密と秘密鍵の base64 行がないことを調べる。ラボ試験の keys 組は、別に導出した MSK・CAK・KEK・ICK・SAK の値もないことを調べる。
- メモリー: 終わったセッションの MSK・CAK・KEK・ICK・SAK が、端末と Switch のプロセスの書き込み可能な領域に残らないことを、名前空間で確かめた（P2-12）。使用中のセッションの鍵は残っている。`rd-radius` は調べていない。
- 制限: 環境変数の文字列とプロセスのヒープは、`unsetenv` の後もすぐには上書きされない。ディスクに書かないことと、ログに出さないことまでを保証の範囲とする。

## 8. タイムアウトと待ち時間

| 項目 | 値 | 根拠 |
| --- | --- | --- |
| 端末の認証上限 | `auth_timeout`（30 秒） | `src/supplicant/main.c: on_periodic_tick` |
| EAPOL-Start の再送 | `eapol_start_period`（5 秒）、回数 `auth_timeout/period + 1` | `src/supplicant/main.c: connect_access_port` |
| 端末の周期処理 | 200 ms | `src/supplicant/main.c: on_periodic_tick` |
| Switch のリース | `lease`（10 秒、最小 3）、更新は `lease/3` 秒ごと | `src/switch/main.c: allow_forwarding_with_lease`、`refresh_forwarding_lease`、`on_lease_refresh` |
| Switch の監視 | 200 ms（認証・認可・MKA・SA・リンク） | `src/switch/main.c: on_monitor_ports` |
| MKPDU の間隔、対向喪失 | 2 秒、6 秒 | OSS（`src/pae/ieee802_1x_kay.h` の `MKA_HELLO_TIME`、`MKA_LIFE_TIME`） |
| MKA が成立しないときに、セッションをやめるまで | 12 秒 | `src/supplicant/main.c`、`src/switch/main.c` の `MKA_SESSION_TIMEOUT_S`（自作の値。OSS が約 10 秒で送信をやめるため） |
| hostapd の再認証 | なし（`eap_reauth_period=0`） | `src/switch/templates/hostapd.conf` |
| RADIUS の要求処理上限 | `max_request_time = 30` | `src/radius/raddb/radiusd.conf` |
| EAP セッションの保持 | `timer_expire = 60` | `src/radius/raddb/mods-enabled/eap` |
| 試験の待ち上限 | 認証 35 秒、認証後の転送の許可 30 秒、切断後の遮断 5 秒、復旧 60 秒 | `tests/netns-lab.sh` |

## 9. 試験の実施方法

正式な試験の手順は[試験実施手順書](testing/netns-test-procedure.md)に書く（実機は 3.12 の読み替え）。この章は、ビルド後の予備確認に使う `tests/netns-lab.sh` の仕組みを扱う。確認の ID のうち SM-01〜15 は[実装指示](switch-terminated-macsec-instructions.md)の 5 章に、P2-01〜12 と P3-01〜04 は [Phase 2・3 の指示](phase2-phase3-instructions.md)の合格条件に対応する。

1. 確認を 7 つの組（`basic`、`attack`、`fault`、`keys`、`keying`、`session`、`cipher`）に分け、並行に実行する。`--group` で 1 組だけも実行できる。組ごとに名前空間 `rd-<組>-a`、`-b`、`-sw`、`-r` と veth、秘密、ログを分けるので、互いに影響しない。
2. 秘密は組ごとに `scripts/pki.sh` で作り、終了時に削除する。
3. `make` の出力 `build/`（`RD_DIST` で、配布用の tar を展開したディレクトリに変えられる）から、`rd-radius`、`rd-switch`、`rd-supplicant` を `ip netns exec` で直接起動する。設定は `etc/*.conf.example` を使い、NIC 名、アドレス、秘密、ログ先を `KEY=VALUE` で上書きする。
4. 端末は、FIFO を標準入力にした `rd-supplicant` に、メニュー番号を書き込んで操作する。
5. 観測には、集合 `forward_ports`、nftables のカウンタ（`netdev rd_lab` と `bridge rd_lab`）、`ip -s macsec show`、Switch と端末のログ、物理 NIC と MACsec 仮想 NIC での tcpdump を使う。
6. 判定は `results.md` に、ID、確認、判定（合格／不合格／観測不足／記録）、観測事実の形で残す。最後に `check-secrets.sh` で秘密の混入を調べる。結果は 0644/0755 で、所有者は `sudo` の実行元のユーザーにする。

主な判定の関数は次のとおり。

| 関数 | 判定 |
| --- | --- |
| `blocked_both` | 両方のアクセス NIC に、MACsec、MKA、平文の試験フレームを入れる。Switch の入力カウンタが増え、転送出力と相手端末の受信がないときだけ合格とする。入力が 0 なら観測不足 |
| `drop_check` | 改変・再送したフレームを Switch の物理 NIC に入れる。該当するカーネル MACsec の統計が増え、MACsec 仮想 NIC にフレームが現れないときに合格とする |
| `rekey` | 送信 PN を閾値の先へ進め、対象のリンクの鍵識別子だけが変わることと、その間の ping の損失を調べる |
| `bad_keying` | RADIUS の応答を書き換えた raddb（試験用の写し）で認証させ、認可されても転送が許されないことを調べる |
| `watch_mismatch` | 暗号スイートの不一致のとき、約 15 秒の間、転送の許可も `sa-ready` もないことを調べる |
| `eap_mka_keys.py` | RADIUS の応答から CAK/CKN・SAK を製品とは別の計算で求め、MKPDU の CKN・ICV と照合する。プロセスのメモリーも走査する。鍵の値は表示しない |

実機では、配布用の tar に入る `tools/send-frames.py`（端末）で試験フレームを注入し、`tools/switch-observe.sh`（Linux Switch）で `forward_ports` とカウンタの差分を読む。旧体系の T01〜T11 を QEMU 4 台で行うスクリプト（`tests/qemu4/`）は、この版には使えないので外した。タグ `baseline-v0.2.3` にある。

## 10. 試験との対応

端末側の観測は、どの構成でも同じ（メニュー「2) 状態」、`ip macsec show`、アクセス NIC での捕捉）。

| ID | 確認すること | 確認する実装 |
| --- | --- | --- |
| SM-01 | 両端末の EAP 認証 | 端末 `connect_access_port`、Switch の認証用 hostapd インターフェース（5.2） |
| SM-02 | リンクごとの MKA。Key Server は Switch | 端末 `start_kay`、Switch の KaY 用インターフェースと `kay.conf`（5.2、5.6） |
| SM-03 | リンクごとの送受信 SA | 端末 `collect_mka_sa_summary`、Switch の監視（5.6） |
| SM-04 | MACsec 仮想 NIC の生成とブリッジの構成 | `src/switch/macsec_link.c`（5.4） |
| SM-05 | MACsec を通した端末間の通信 | 5.4〜5.6 の全体 |
| SM-06 | 両ケーブル上の暗号化 | `kay.conf` のポリシー、カーネル MACsec |
| SM-07 | Switch の MACsec 仮想 NIC での復号 | カーネル MACsec、5.4 |
| SM-08 | 両側未認可での遮断 | 起動時の遮断（5.3）、nftables のルール（5.5） |
| SM-09 | 片側だけ認可、認可済みで MKA 未成立のときの遮断 | 転送の 6 条件（5.6） |
| SM-10 | 許可中の平文・タグ付き・偽フレームの遮断 | 物理 NIC の ingress の規則（5.5） |
| SM-11 | リンク断、瞬断、端末の異常終了 | リンクの監視、認可の取り消し、MKA の失効（5.6） |
| SM-12 | リンクごとの SAK 更新 | 5.7 |
| SM-13 | 再送・改変・未知の SCI・他リンクのフレームの破棄 | カーネル MACsec、リンクごとの鍵（5.6） |
| SM-14 | 正常終了と SIGKILL の後の遮断 | 終了処理（5.8）、転送のリース（5.6） |
| SM-15 | 再起動後の復旧 | 残った仮想 NIC の作り直し（5.3、5.4） |
| P2-01〜04 | 事前共有鍵なしの成立、同じセッションからの導出、RADIUS の属性、導出の計算 | 4.3、5.6、6.1 |
| P2-05、P2-09 | 鍵素材の不備と認証失敗での遮断 | `read_session_keying`（5.6） |
| P2-06〜08、P2-10 | 再認証・再接続・MKA の失効での鍵の作り直し | `synchronize_kay_with_session`、`end_failed_session`、`check_mka_session` |
| P2-11 | 使用中のポートの 2 台目の端末 | `on_station_authorized` |
| P2-12 | 終わったセッションの鍵の消去 | 2.1、7 章 |
| P3-01〜04 | GCM-AES-256 と、暗号スイートの不一致での遮断 | 4.3、5.2、5.4 |
| 追加 | メニュー操作、秘密の混入 | 4.4、7 章 |

36 項目の試験仕様との対応は[追跡表](testing/traceability.md)に書く。

## 11. 実施状況

| 対象 | 状態 | 内容 |
| --- | --- | --- |
| いまの版（MSK から導出する鍵、GCM-AES-256）: ビルドと netns 予備確認（VM） | 実施 | 31 項目すべて合格。[Phase 1〜3 の実施結果](phase2-phase3-results.md) |
| 事前共有鍵のスイッチ終端の版: ビルドと netns 予備確認（VM） | 過去の記録 | 下の「スイッチ終端の版の確認」。鍵の方式と暗号スイートが違う |
| 36 項目の試験仕様 | 未実施 | 全項目 NOT_RUN。予備確認の結果は転記しない |
| スイッチ終端の版: 構成 B（Linux 4 台、物理 NIC とケーブル）、QEMU 4 台 | 未実施 | 物理 NIC のドライバ、リンクの上げ下げ、性能は確認していない |
| 構成 A（商用 Switch） | 未実施 | 機種未選定。アクセスポートごとに MKA/MACsec を終端できる機種が必要 |
| 端末間 MACsec の版（`baseline-v0.2.3` まで）の結果 | 過去の記録 | [検査結果](test-results.md)と、下の 2026-12-11 の 2 つの節。構成が違うため、この版の合格の根拠にはしない |

### スイッチ終端の版の確認（2026-12-21 UTC、コミット ff153c6）

環境: VM、Ubuntu 24.04.5 LTS、カーネル 6.8.0-155-generic、amd64。

| 項目 | 結果 |
| --- | --- |
| 役割別ビルド | rd-switch 25 秒、rd-supplicant 29 秒、rd-radius 136 秒。すべて終了コード 0、警告 0 件 |
| ユニット試験 | 83 件の検査で不合格 0 |
| 配布物 | rd-switch 1,639,702 バイト、rd-supplicant 1,751,550 バイト、rd-radius 2,017,762 バイト |
| `tests/netns-lab.sh` | SM-01〜SM-15 はすべて合格。不合格 0、観測不足 0。メニュー、鍵、秘密の確認も合格 |
| SAK 更新（SM-12） | 片方のリンクの更新で、もう片方の鍵識別子は不変。更新中の ping は 300 回中 300 回成功（A 側、B 側とも） |
| リンク断（SM-11） | 転送停止は 1 秒未満。復旧後は端末の操作なしで再認証し、約 7 秒で再び許可 |
| 端末の異常終了（SM-11） | 約 7 秒で転送停止（MKA の失効） |
| rd-switch の SIGKILL（SM-14） | 約 9 秒で転送停止（リース 10 秒）。再起動後は約 6 秒で再び許可（SM-15） |

時間は 1 回の実行の観測値で、性能の評価ではない。試験スクリプトは、ff153c6 のものから確認の ID だけを ST から SM に変えて使った。

確認していないこと: 物理 NIC、QEMU、商用 Switch、長時間の動作、性能、SA だけが無効になる状態の単独での確認、通信中の RADIUS の停止。

端末を SIGKILL で終わらせると `macsec0` が残り、削除するまで再接続できない。既知の制約で、この版でも変わらない（[詳細](supplicant-operation-and-faults.md)）。

### 過去の記録: 端末間 MACsec の版の配布物の確認（2026-12-11 UTC、VM: Ubuntu 24.04.5 LTS、カーネル 6.8.0-155-generic、gcc 13.3.0、amd64）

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

### 過去の記録: 端末間 MACsec の版の netns 予備確認（2026-12-11 UTC）

T01〜T03 は旧体系の ID（[旧試験仕様](test-spec.md)）。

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
| KaY の内部構造体 | `rd_mka_status_collect`（端末と Switch）と `print_status` は `pae/ieee802_1x_kay_i.h` の内部構造体（参加者、SC、SA、`macsec_*` の各値）を直接読む。wpa_supplicant・hostapd の版を上げるときは、メンバー名と意味を確認する |
| hostapd の KaY の使い方 | `start_kay` は、端末の接続を待たずに `ieee802_1x_create_preshared_mka_hapd(hapd, NULL)` を直接呼ぶ。仮想 NIC は、`macsec_linux` ドライバが親 NIC と SCI の同じものを再利用する動作に頼る。版を上げるときは両方を確認する |
| hostapd の内部状態 | `is_station_authenticated` は `eapol_auth_sm_i.h` の `auth_pae_state` を直接読む |
| hostapd 2.12 の既知の修正 | 2.12.1 に入った修正（RADIUS の Message-Authenticator の長さの検査、認証の再開の処理）は、2.12 には含まれない |
| hostapd main.c の再現 | `init_interface_driver` と `struct hapd_interfaces` の初期化は、上流 `hostapd/main.c`（static 関数）の該当部分を再現したもの。版を上げるときは差分を確認する |
| radiusd.c の再現 | `src/radius/main.c: main` の起動と終了の手順は、上流 `src/main/radiusd.c` の `main` を固定の引数で再現したもの。版を上げるときは差分を確認する |
| 設定の再読み込み | `rd-radius` は SIGHUP を無視する。`rd-switch` と `rd-supplicant` にも再読み込みはなく、設定変更は再起動で行う |
| 端末の識別名 | A/B は `sites-enabled/rd_lab` の条件に固定で書く。`scripts/pki.sh` の CN と合わせる |
| Logoff 後の再接続 | Authenticator の後処理による EAPOL-Start の取りこぼしを、再送で吸収する（4.4）。商用 Switch での挙動は未確認 |
| MKA の対向待ち | KaY 起動後に対向（端末では Switch、Switch では端末）が現れない場合、タイムアウトは設けず、`authenticated-waiting-mka` のまま待つ |
| リースの間隔 | `rd-switch` の異常終了から、転送が止まるまでに最大 `lease` 秒かかる。その間は、カーネルに残った SA で通信が続く |
| 端末の異常終了の後の `macsec0` | 端末が強制終了すると `macsec0` が残り、次の接続で MKA が成立しない。手で消すまで戻らない（[原因と修正方法](supplicant-operation-and-faults.md)。未修正）。Switch 側は起動時に作り直すので、この問題はない |
| Switch での平文 | 復号したデータは Switch の中を平文で通る。Switch の機体の保護に頼る |
| 秘密の残留 | 7 章の制限のとおり |
| 配布物の対象 | ビルド機と同じ CPU アーキテクチャと Ubuntu 24.04。OpenSSL、libnl、libnftables、libtalloc は実機の OS パッケージを使う。`DEPENDS.txt` の版はビルド機のもので、実機の版との差は確認しない |
| `rd-radius` の同梱モジュール | `rlm_eap`、`rlm_eap_teap`、`rlm_linelog` と、自作の `rlm_rd_teap` だけ。raddb で別のモジュールを使う場合は `src/radius/Makefile` の `FR_LIBRARIES` に加える |
| ビルド機の追加依存 | RUNPATH の書き換えに `patchelf` を使う（実機では不要） |
| 物理 NIC の扱い | 試験用 NIC の NetworkManager 管理外し、IPv6 の自動送信、オフロードは OS 側の設定。`rd-supplicant` と `rd-switch` は NIC の存在だけを確かめる |
| リンク断 | hostapd の wired ドライバはリンクの変化を見ないので、rd-switch が sysfs を 0.2 秒ごとに読んで認可を取り消す。名前空間（veth）で確かめた。物理 NIC では未確認 |

[基本設計書](basic-design.md) · [試験仕様書](testing/test-specification.md) · [README](../README.md)
