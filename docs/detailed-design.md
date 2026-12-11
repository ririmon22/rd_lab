# rd_lab 詳細設計書

| 項目 | 内容 |
| --- | --- |
| 版 | `baseline-v0.1.0` |
| 上位文書 | [基本設計書](basic-design.md)（外から見た振る舞い）、[テスト仕様書](test-spec.md)（T01〜T03 の判定基準） |
| 対象 | `common/`、`supplicant/`、`switch/`、`radius/` の C ソースと各 `build.mk`、`Makefile`、`config/`、`scripts/pki.sh`、`tests/` |

この文書は、基本設計の振る舞いを内部でどう実現するかを、現行コードを追える粒度で書く。対象はモジュール分割、主要関数、データ、処理の流れ、異常時の処理、資源と秘密の扱い。処理の根拠には `ファイル: 関数名` の形でソースを示す。OSS の関数は、採用版のソースで確認した名前を書く。

## 1. モジュール構成

```mermaid
flowchart TB
    subgraph own["自作（C）"]
        C["common/rd_common.c<br/>設定・ログ・秘密・テンプレート・memfd"]
        SU["supplicant/rd_supplicant.c<br/>main・メニュー・状態判定"]
        SW["switch/rd_switch.c<br/>main・ブリッジ・nft・認可反映"]
        RA["radius/rd_radius.c<br/>main・起動手順・シグナル"]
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
| 最上位 | `Makefile` | 役割別ターゲット `supplicant`、`switch`、`radius`、`all`、`clean` |
| `common/` | `rd_common.h`、`rd_common.c` | 3 役割が共有する関数（OSS のヘッダに依存しない） |
| `common/` | `oss.mk`、`print.mk` | OSS の tar の照合・展開。上流 Makefile の変数の読み出し |
| `supplicant/` | `rd_supplicant.c`、`build.mk`、`wpa_supplicant.config` | 端末 A/B |
| `switch/` | `rd_switch.c`、`build.mk`、`hostapd.config` | Linux 補助 Switch |
| `radius/` | `rd_radius.c`、`build.mk`、`fr-sources.mk` | RADIUS |
| `config/` | `*.conf`、`supplicant/`、`switch-linux/`、`radius/` | 役割の設定（秘密なし）、OSS のテンプレートと静的設定 |
| `scripts/` | `pki.sh` | 証明書と秘密の発行 |
| `tests/` | `netns-lab.sh`、`send-frames.py`、`check-secrets.sh` | VM での T01〜T03 予備確認、試験フレーム注入、秘密混入検査 |

各役割の実行ファイルは単一プロセス・単一スレッドのイベントループ（OSS の `eloop`）で動く。例外は `rd-switch` と `rd-radius` のログ用 tee スレッドと、FreeRADIUS が内部で使うスレッドプール。自作コードは外部コマンドを起動しない。OSS の制御インターフェース（wpa_ctrl、hostapd_cli）も使わない。

## 2. ビルドと組み込み方

### 2.1 共通（`Makefile`、`common/oss.mk`、`common/print.mk`）

- `Makefile`: `make -f <役割>/build.mk` を呼ぶ。`BUILD`（既定 `build/`）と `OSS_SOURCES`（tar の置き場所）を下位に渡す。
- `common/oss.mk`: `$(OSS)/<名前>/.extracted` ルールで、tar の SHA-256 を照合してから `build/oss/` に展開する。

  | OSS | 採用版 | SHA-256 |
  | --- | --- | --- |
  | wpa_supplicant | 2.12 | `08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6` |
  | hostapd | 2.12.1 | `994bfae6b4277401eb34a605c8183505408ee85eda4d9648366a4300aa04931c` |
  | FreeRADIUS | 3.2.11 | `6cc6be535ca33ad13080b7d4114b75f810a946f11ae0788f54557a271066b114` |

- `common/print.mk`: 上流 Makefile に `-f` で追加し、`rd-print-<変数>` で上流が計算した `OBJS`、`CFLAGS`、`LIBS` などを表示する。結果は `build/obj/<役割>-vars.mk` に保存して `include` する。上流のファイルは変更せず、パッチも当てない。
- 自作のソースは、組み込む OSS と同じ `CFLAGS` でコンパイルする。そのため、参照する OSS の構造体のレイアウトはリンクするオブジェクトと一致する。

### 2.2 役割別

| 役割 | ビルド設定 | リンク方法 | 主な依存ライブラリ |
| --- | --- | --- | --- |
| `rd-supplicant` | `supplicant/wpa_supplicant.config`（wired、macsec_linux、MACsec、EAP-TLS、TLS 1.3、OpenSSL、libnl。制御インターフェースなし） | 上流の `CONFIG_MAIN=main_none` でオブジェクトを `build/obj/wpa` に作り、`main_none.o` を除いた `OBJS` を `rd_supplicant.o`、`rd_common.o` とリンクする（`supplicant/build.mk`） | libnl-3、libnl-genl-3、libnl-route-3、libssl、libcrypto |
| `rd-switch` | `switch/hostapd.config`（wired ドライバ、OpenSSL、`CONFIG_NO_CTRL_IFACE`、`CONFIG_NO_VLAN`） | 上流のオブジェクトを `build/obj/hostapd` に作り、`hostapd/main.o` を除いた `OBJS` を自作オブジェクトと libnftables にリンクする（`switch/build.mk`） | libcrypto、libnftables |
| `rd-radius` | `configure --prefix=build/freeradius --without-rlm_sql --without-pcre` の後に `make` と `make install` | `radius/fr-sources.mk` が上流の `src/main/radiusd.mk` の `SOURCES` から `radiusd.c` を除いて表示する。対応する `build/objs/src/main/*.o` を自作オブジェクトとリンクする。`-lfreeradius-server -lfreeradius-radius -lfreeradius-eap`、`-Wl,-export-dynamic`（dlopen する rlm_* のため）、`-Wl,-rpath,build/freeradius/lib` を付ける（`radius/build.mk`） | libfreeradius-*、libssl、libcrypto、libtalloc、libcrypt |

## 3. common（`common/rd_common.h`、`common/rd_common.c`）

### 3.1 関数

| 区分 | 関数 | 入力 | 出力・作用 |
| --- | --- | --- | --- |
| 設定 | `rd_conf_load` | 設定ファイルのパス、`KEY=VALUE` 引数 | ファイルの `key=value` 行（`#` で始まる行と空行は無視）を読み、引数で上書きする。最大 64 キー。形式誤りは `-1` |
| 設定 | `rd_conf`、`rd_conf_req`、`rd_conf_int` | キー、既定値 | 値を返す。`rd_conf_req` は未設定、`rd_conf_int` は数値でない・負の値のとき、メッセージを出して `exit(2)` |
| 設定 | `rd_conf_path` | キー、既定値 | 相対パスを作業ディレクトリ基準の絶対パスに変換し、設定値を置き換えて返す |
| ログ | `rd_log_tee` | ディレクトリ、名前 | stdout/stderr をパイプに付け替え、tee スレッド（`tee_main`）が端末と `<dir>/<name>-<時刻>.log`（0600）へ写す。OSS の出力も含む。`rd-switch` と `rd-radius` が使う |
| ログ | `rd_log_dual` | ディレクトリ、名前 | ログファイルだけを開く。`rd_log` の行を端末とファイルへ書く。`rd-supplicant` が使う（OSS のログは別ファイル） |
| ログ | `rd_log` | タグ、書式 | `YYYY-mm-ddTHH:MM:SS.uuuuuu [タグ] 本文` の1行を書く |
| ログ | `rd_log_close` | — | tee を止めて（`tee_stop` パイプに1バイト書き、スレッドを join）、ログファイルを閉じる。`atexit` でも呼ばれる。fork した子プロセス（`tee_pid` と異なる PID）では何もしない |
| 秘密 | `rd_read_secret` | パス、バッファ | ファイルを読み、末尾の改行を除く。group/world の権限があるファイルや空のファイルは拒否する |
| 秘密 | `rd_wipe` | ポインタ、長さ | `volatile` 経由で 0 を書き、最適化で消されないようにする |
| 秘密 | `rd_is_hex` | 文字列、最小長・最大長 | 偶数長の 16 進文字列かを判定する（CAK 32〜64 文字、CKN 2〜64 文字） |
| テンプレート | `rd_render_file` | テンプレートのパス、`struct rd_var` 配列 | `@NAME@`（英大文字・数字・`_`）を値に置換した文字列を返す。未定義の名前はエラーで、途中結果は消去する。形式に合わない `@` はそのまま出す |
| テンプレート | `rd_memfd` | 名前、内容 | `memfd_create(MFD_CLOEXEC)` に内容を書いて先頭に戻し、fd を返す。パスには `/proc/self/fd/N` が入る |
| その他 | `rd_mkdir_private` | パス | `mkdir -p` 相当。作るディレクトリのモードは 0700 |

### 3.2 ログの排他と終了処理

- tee スレッドとメインスレッドは、ログファイルへの書き込みを `log_lock`（pthread mutex）で排他する。
- `tee_main` は `poll` で、データ用パイプ（`tee_pipe[0]`）と停止用パイプ（`tee_stop[0]`）を待つ。停止要求を受けると、読み取り側を非ブロックにしてバッファ済みの分だけを写して終わる。組み込みライブラリが書き込み側の複製を持ち続けても終了できるようにするため。
- FreeRADIUS は起動時に、デバッガの有無を調べるため子プロセスを fork する（`fr_store_debug_state`）。その子が `exit()` しても、`rd_log_close` は `tee_pid` を見て親の tee を止めない。

## 4. supplicant（`supplicant/rd_supplicant.c`）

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

| 設定キー（`config/supplicant-{a,b}.conf`） | 既定値 | 用途 |
| --- | --- | --- |
| `identity` | 必須 | EAP Identity。証明書の CN と一致させる（A/B） |
| `access_if` | 必須 | アクセス IF（例 `access0`） |
| `macsec_addr` | 必須 | MACsec IF に付ける IPv4 アドレス/プレフィックス長 |
| `radius_server_name` | 必須 | サーバー証明書の照合名（`domain_match`） |
| `bundle` | 必須 | 自端末の秘密バンドルのディレクトリ |
| `template_dir` | `config/supplicant` | `auth.conf`、`kay.conf` の場所 |
| `auth_timeout` | 30 | 接続から最終 EAP 成功までの上限（秒） |
| `eapol_start_period` | 5 | 未認証の間に EAPOL-Start を再送する間隔（秒、最小 1） |
| `log_dir` | `logs` | ログの出力先 |

### 4.2 主要関数

| 関数 | 処理 | 呼び出す OSS・OS の機能 |
| --- | --- | --- |
| `main` | 設定読み込み → `rd_log_dual` → wpa_supplicant の初期化 → メッセージコールバックと標準入力の登録 → 200 ms 周期の `tick` を登録 → メニュー表示 → イベントループ → 後始末 | `wpa_supplicant_init`、`wpa_msg_register_cb`、`eloop_register_read_sock`、`eloop_register_timeout`、`wpa_supplicant_run`、`wpa_supplicant_deinit` |
| `add_iface` | テンプレートを展開し、memfd 経由で wpa_supplicant にインターフェースを追加する。展開した文字列は消去し、fd は追加後に閉じる | `rd_render_file`、`rd_memfd`、`wpa_supplicant_add_iface` |
| `do_connect` | 認証用インターフェース（driver `wired`、`auth.conf`）を追加し、EAPOL-Start の再送を設定する | `if_up`（`SIOCSIFFLAGS`）、`eapol_sm_configure` |
| `start_kay` | `mka.cak`、`mka.ckn` を読んで検査し、KaY 用インターフェース（driver `macsec_linux`、`kay.conf`）を追加する。CAK のバッファは消去する | `rd_read_secret`、`rd_is_hex`、`wpa_supplicant_add_iface`（内部で `ieee802_1x_create_preshared_mka`） |
| `do_disconnect(logoff)` | `logoff` が真なら EAPOL-Logoff を送る。KaY、認証の順にインターフェースを外す | `eapol_sm_notify_logoff`、`wpa_supplicant_remove_iface` |
| `on_msg` | 認証用インターフェースのイベントだけを見る。`CTRL-EVENT-EAP-STARTED` で成功フラグを下ろし、`-SUCCESS` で立て、`-FAILURE` で下ろす | `wpa_msg_register_cb` のコールバック |
| `tick` | 最終 EAP 成功の判定と KaY の起動、認証タイムアウト、MACsec IF のアドレス付与、状態の更新を行い、200 ms 後に自身を再登録する | `os_get_reltime`、`os_reltime_expired` |
| `auth_authorized` | 最終 EAP 成功を判定する（4.3） | `eapol_sm_failed` |
| `sa_view` | KaY の principal 参加者について、`live_peers` の数、有効な送信 SA（`in_use && enable_transmit`）、有効な受信 SA（`in_use && enable_receive`）を数える | `ieee802_1x_kay_i.h` の `participant_list`、`txsc->sa_list`、`rxsc_list` |
| `current_state`、`update_state` | 4 状態を判定し、変化したら `state: X -> Y` をログに出す | — |
| `find_macsec_if` | `/sys/class/net/*/lower_<access_if>` があり、`uevent` が `DEVTYPE=macsec` の IF を探す | sysfs |
| `ensure_macsec_addr` | MACsec IF に設定のアドレスがなければ付与して up にする | `SIOCGIFADDR`、`SIOCSIFADDR`、`SIOCSIFNETMASK` |
| `do_status` | 状態ブロックを表示する（4.6） | `eapol_sm_get_method_name`、`wpa_supplicant_state_txt` |
| `on_stdin`、`show_menu` | 行単位で番号を読み、操作を呼ぶ。EOF でメニューを無効にする | `eloop_unregister_read_sock` |

`eapol_sm_get_status` は、上流では `CONFIG_CTRL_IFACE` のときだけビルドされる。制御インターフェースを含めない構成では使えないため、最終 EAP 成功の判定には使わない。

### 4.3 初期化から MKA 起動まで

```mermaid
sequenceDiagram
    participant U as 操作者
    participant M as rd_supplicant.c
    participant W as 組み込み wpa_supplicant
    participant K as Linux カーネル
    M->>W: wpa_supplicant_init（INFO、ログファイル）
    M->>W: wpa_msg_register_cb(on_msg)
    U->>M: 1) 接続
    M->>W: add_iface("wired", auth.conf を memfd で)
    M->>W: eapol_sm_configure(startPeriod, maxStart)
    W-->>M: on_msg: CTRL-EVENT-EAP-STARTED
    W-->>M: on_msg: CTRL-EVENT-EAP-SUCCESS
    loop tick（200 ms）
        M->>M: auth_authorized()?
    end
    M->>W: start_kay: add_iface("macsec_linux", kay.conf を memfd で)
    W->>K: MACsec IF（macsec0）と SC/SA を作成
    M->>K: ensure_macsec_addr
    W-->>M: sa_view: 送信 SA・受信 SA が有効
    M->>M: state: authenticated-waiting-mka -> sa-ready
```

- **最終 EAP 成功の判定**（`auth_authorized`）: 次の3条件をすべて満たすこと。
  1. `eap_success_seen` が真。
  2. `wpa_state == WPA_COMPLETED`。`auth.conf` の `eapol_flags=0` の有線 802.1X では、COMPLETED にはサプリカントポートの Authorized と同時に入る。
  3. `eapol_sm_failed` が偽。
- **KaY の起動**（`tick`）: 認証用インターフェースがあり、KaY がまだなく、`auth_authorized()` が真のときに1回だけ `start_kay` を呼ぶ。もう一方の端末の状態は見ない。
- **MKA の動作**: KaY 用インターフェースを追加すると、wpa_supplicant が `kay.conf` の `mka_cak`/`mka_ckn` から `ieee802_1x_create_preshared_mka` で MKA の参加者を作る。鍵サーバーの選出、SAK の生成と配布、SA の設定は OSS に任せる。ポリシー: `macsec_policy=1`、`macsec_integ_only=0`（暗号化あり）、`macsec_replay_protect=1`、`macsec_replay_window=0`。カーネルの受信検証は strict。
- **送受信 SA の成立**: `sa_view` で、有効な送信 SA と受信 SA がどちらも 1 以上なら `sa-ready` とする。

### 4.4 切断・再接続・終了

| 操作・事象 | 処理（`rd_supplicant.c`） | Logoff |
| --- | --- | --- |
| 3) 切断 | `do_disconnect(true)`: `eapol_sm_notify_logoff(auth->eapol, true)` → `remove_iface(&st.kay)`（MACsec IF と SA はドライバが削除する） → MACsec IF が残っていないかログに出す → `remove_iface(&st.auth)` | 送る |
| 4) 再接続 | `do_disconnect(true)` の後に `do_connect()` | 送る |
| 0) 終了 | `do_disconnect(false)` → `eloop_terminate` | 送らない |
| SIGINT / SIGTERM | `wpa_supplicant_run` が終わった後、`main` が `do_disconnect(false)` → `wpa_supplicant_deinit` → `rd_log_close` | 送らない |
| 認証タイムアウト | `tick` が `do_disconnect(false)` | 送らない |
| 標準入力の EOF | `on_stdin` が読み取りを外し、ログを出して動き続ける | — |

Logoff の直後は、Authenticator が前のセッションを片付けている途中のことがある。hostapd は Logoff の数秒後に端末の情報を消すので、その間に届いた最初の EAPOL-Start は捨てられることがある。このため `do_connect` は、`eapol_sm_configure(sm, -1, -1, eapol_start_period, auth_timeout / eapol_start_period + 1)` で、`auth_timeout` 内に EAPOL-Start を再送させる。

### 4.5 タイムアウトと失敗

| 事象 | 処理 |
| --- | --- |
| `auth_timeout` 秒以内に最終 EAP 成功がない | `tick`: `EAP did not succeed within N s; KaY not started` を出して `do_disconnect(false)` |
| EAP-Failure | `on_msg`: 成功フラグを下ろしてログを出す。再試行は wpa_supplicant に任せ、上限は `auth_timeout` |
| CAK/CKN ファイルが不正（権限、空、16 進でない、長さ） | `start_kay`: `KaY not started: invalid CAK file` などを出し、KaY を起動しない（状態は `authenticated-waiting-mka` のまま） |
| テンプレートの未定義プレースホルダ、memfd の失敗、インターフェース追加の失敗 | `add_iface` が NULL を返す。`connect: failed to start EAP-TLS interface` または `KaY failed to start` を出す |
| 必須設定の欠落 | `rd_conf_req` が `exit(2)` |

### 4.6 状態表示（メニュー 2）

```
status: state=<disconnected|authenticating|authenticated-waiting-mka|sa-ready>
  auth: wpa_state=<..> eap_success_event=<yes|no> eapol_failed=<yes|no> method=<..> port=<Authorized|Unauthorized>
  kay: running principal=<yes|no> live_peers=<n> key_server=<yes|no> tx_sa_on=<n> rx_sa_on=<n>
  kay policy: protect=<on|off> encrypt=<on|off> validate=<disabled|checked|strict> replay=<on|off> window=<n>
  macsec_if=<IF名|none>
```

認証を止めているときは `auth: stopped`、KaY を止めているときは `kay: stopped` を表示し、`kay policy` 行は出さない。

## 5. switch（`switch/rd_switch.c`）

予備確認（B-L）専用。商用 Switch は製品の標準機能を使い、このプログラムは使わない。

### 5.1 設定

| 設定キー（`config/switch.conf`） | 既定値 | 用途 |
| --- | --- | --- |
| `port_a`、`port_b` | 必須 | アクセスポートの IF 名（例 `lan-a`、`lan-b`） |
| `bridge` | `br0` | 作成または利用するブリッジ |
| `nas_addr` | 必須 | NAS の送信元 IP（`own_ip_addr`） |
| `radius_addr`、`radius_port` | 必須、1812 | RADIUS サーバー |
| `secret_file` | 必須 | RADIUS 共有秘密のファイル |
| `lease` | 10（最小 3） | 開いたポートのリース秒数 |
| `template_dir` | `config/switch-linux` | `hostapd.conf`、`port.nft` の場所 |
| `log_dir` | `logs` | ログの出力先 |

ポートごとの状態は `struct port`（`name`、カウンタ名用の `label`、`iface`、認可済み端末数 `authorized`、開閉 `open`）に持つ。

### 5.2 初期化の順序（`main`）

1. **ポートを閉じる**: `build_ruleset` が `port.nft` に、カウンタ定義と観測用ルールを差し込む。`nft_run`（`nft_run_cmd_from_buffer`）で、テーブル `bridge rd_lab` を一括で作り直す。`auth_ports` は空で、`forward` チェーンの policy は drop。どのポートもブリッジに入れる前に、この状態にする。
2. **ブリッジ**（`setup_bridge`）: `SIOCBRADDBR` で作成し、`group_fwd_mask=8`（PAE グループアドレスを転送対象にし、可否は nft で決める）、`stp_state=0`、IPv6 無効を設定する。`SIOCBRADDIF` で2ポートを加え、`SIOCSIFFLAGS` で up にする。
3. **hostapd**: `hostapd_logger_register_cb(on_logger)`、`eap_server_register_methods`、`eloop_init`、`random_init`、`eloop_register_signal_terminate(handle_term)` を呼ぶ。`struct hapd_interfaces` に `hostapd_config_read`、`hostapd_reload_config`、`hostapd_for_each_interface`、自作の `driver_init` を設定する。
4. **ポートごとの NAS**（`port_iface`）: `hostapd.conf` を展開する（`PORT`、`NAS_ADDR`、`RADIUS_ADDR`、`RADIUS_PORT`、`RADIUS_SECRET`）。memfd で `hostapd_init` に渡し、`bss[0]->sta_authorized_cb = on_sta_authorized` を設定する。展開した文字列と秘密のバッファは消去する。
5. **ドライバと起動**: `driver_init` が wired ドライバの `hapd_init`（`use_pae_group_addr`、IF 名、自 MAC）と `get_capa` を呼ぶ。これは hostapd main.c の static な `hostapd_driver_init` のうち、MLD を使わない有線ポートに当てはまる部分。その後、`hostapd_setup_interface` を呼ぶ。
6. リース更新タイマー（`lease_refresh`、`lease/3` 秒ごと）を登録して `ready: embedded hostapd ...` を出し、`eloop_run` に入る。

### 5.3 nftables のルール（`config/switch-linux/port.nft` と `build_ruleset`）

| チェーン | フック・優先度 | 内容 |
| --- | --- | --- |
| `obs_in` | prerouting −350 | 入力カウンタ `in_<a|b>_<eapol|mka|macsec|plain>`（アクセスポート別） |
| `eapol_local` | prerouting −300 | 認証 EAPOL（0x888E、type≠5）を `meta broute set 1` でブリッジから外し、そのポートの hostapd に渡す |
| `forward` | forward 0、policy drop | `iifname @auth_ports oifname @auth_ports` の MACsec（0x88E5）と MKA（0x888E、type 5）だけを accept する |
| `obs_out` | forward 100 | `forward` が受け入れたフレームだけを、出力カウンタ `out_<a|b>_<種別>` で数える |

- 種別の判定: `eapol` は `0x888e @ll,120,8 != 5`、`mka` は `0x888e @ll,120,8 5`、`macsec` は `0x88e5`、`plain` は `!= { 0x888e, 0x88e5 }`。
- 出力を forward の後段で数えるのは、ブリッジの postrouting では入力デバイスがなく、転送したフレームとブリッジ自身のフレームを区別できないため。

### 5.4 認可の反映（`on_sta_authorized`、`lease_refresh`）

```mermaid
sequenceDiagram
    participant T as 端末
    participant H as 組み込み hostapd（ポートX）
    participant M as rd_switch.c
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
- 閉じる操作（`port_close`）が失敗したら `close_all_ports`（`flush set`）で全ポートを閉じる。リース更新が失敗したポートも閉じる。
- `rd-switch` が異常終了すると更新が止まり、各要素は `lease` 秒後に nft から消える（fail-closed）。

### 5.5 終了と資源の解放

`eloop_run` が SIGINT/SIGTERM（`handle_term`）で終わると、次の順で解放する。

1. `close_all_ports`（`ports closed (forward policy drop remains)`）。テーブルと drop の policy は残す。
2. `eloop_cancel_timeout(lease_refresh)`。
3. 各 IF について `hostapd_interface_deinit_free`。
4. ドライバの `global_deinit`、`random_deinit`、`eloop_destroy`、`eap_server_unregister_methods`、`nft_ctx_free`、`os_program_deinit`。

起動途中の失敗（ルールの読み込み、ブリッジ、秘密、hostapd の設定や起動）でも、ポートを閉じてから終了コード 1 で終わる。

## 6. radius（`radius/rd_radius.c`）

### 6.1 設定と raddb

| 設定キー（`config/radius.conf`） | 既定値 | raddb への渡し方 |
| --- | --- | --- |
| `raddb` | `config/radius` | `set_radius_dir` と `$ENV{RD_RADDB}` |
| `bundle` | `secrets/radius` | `$ENV{RD_RADIUS_BUNDLE}`（サーバー証明書・鍵・CA） |
| `listen_addr`、`port` | 必須、1812 | `$ENV{RD_RADIUS_LISTEN_ADDR}`、`$ENV{RD_RADIUS_PORT}` |
| `nas_addr` | 必須 | `$ENV{RD_NAS_ADDR}`（唯一のクライアント） |
| `run_dir` | `run/radius` | `$ENV{RD_RUN_DIR}`（pid、`decisions.log`） |
| `log_dir` | `logs` | tee のログファイル |
| `libdir`、`dictdir` | 必須 | `$ENV{RD_RADIUS_LIBDIR}`、`main_config.dictionary_dir` |
| （`bundle/radius.secret`） | — | `$ENV{RD_RADIUS_SECRET}`（解析後に削除する） |

raddb（`config/radius/`）は静的ファイルで、次のように構成する。

- `clients.conf`: NAS は1台。`require_message_authenticator = yes`。
- `mods-enabled/eap`: EAP-TLS のみ、TLS 1.3 のみ、セッションキャッシュなし。証明書の検証後に `check-eap-tls` を呼ぶ。
- `sites-enabled/rd_lab`:
  - `authorize` は `eap` の `ok`/`updated` で戻り、それ以外は Reject にする。
  - `check-eap-tls` は、`TLS-Client-Cert-Common-Name == User-Name` で、かつ `User-Name` が `A` または `B` のときだけ Accept にする。
  - `post-auth` は `linelog` で判定を1行残す。

### 6.2 起動手順（`main`）

`radiusd -f -l stdout -n radiusd -d RADDB` と同じ初期化を、固定の順序で行う。上流の `src/main/radiusd.c` の `main` に対応する。

1. 設定を読み、`run_dir` を作り、`rd_log_tee` を開始する。秘密を読み、`RD_*` の環境変数を設定してから、秘密のバッファを消去する。
2. `talloc_init`、`set_radius_dir`、`main_config` の初期値を設定する（デーモン化なし、辞書のディレクトリ）。`fr_log_fp = stdout` と `default_log` を stdout に向ける。
3. `fr_check_lib_magic`、`rad_check_lib_magic`、`ssl_check_consistency` を呼ぶ。続いて `talloc_disable_null_tracking`、`fr_store_debug_state`、`tls_global_init`。
4. `main_config_init` で raddb を解析した直後に、`unsetenv("RD_RADIUS_SECRET")` を呼ぶ（失敗時も同じ）。
5. `fr_talloc_fault_setup`、`radius_event_init`、`modules_init`（rlm_eap、rlm_linelog などを dlopen）、`radlog_init`、`radius_event_start` を呼ぶ。
6. `fr_set_signal(SIGTERM/SIGINT, sig_fatal)` を設定し、SIGHUP と SIGPIPE は無視する。続いて `radius_stats_init`、`fr_state_init`。
7. `radius_event_process` を回す。戻り値 `0x80`（HUP）は無視して続ける。

`sig_fatal` は、自プロセスなら `radius_signal_self(RADIUS_SIGNAL_SELF_TERM)` でイベントループを止める。子プロセスなら `_exit` で終わる。上流の radiusd 本体が定義するグローバル変数（`radacct_dir`、`radlog_dir`、`log_stripped_names`、`radiusd_version`）は `rd_radius.c` で定義する。

### 6.3 終了と資源の解放

`radius_event_process` から戻ると、次の順で解放する。

1. SIGTERM を無視にする。
2. `radius_event_free`、`modules_free`、`xlat_free`、`fr_state_delete`、`main_config_free`、`tls_global_cleanup`、`talloc_free`。
3. `stopped (status N)` を出して `rd_log_close` を呼ぶ。

起動中のエラーは `EXIT_FAILURE` で終わる。

## 7. 鍵と秘密の扱い

| 秘密 | 置き場所 | 読む役割 | OSS への渡し方 | メモリ上の後始末 |
| --- | --- | --- | --- | --- |
| 端末の秘密鍵 `client.key` | `secrets/<a|b>/` | supplicant | `auth.conf` の `private_key` にパスだけを書く。鍵は OpenSSL が読む | OSS が保持 |
| CAK `mka.cak`、CKN `mka.ckn` | `secrets/<a|b>/` | supplicant | `kay.conf` を展開し、memfd（`/proc/self/fd/N`）で渡す | 展開した文字列と CAK のバッファを `rd_wipe`。memfd は解析後に閉じる |
| RADIUS 共有秘密 `radius.secret` | `secrets/switch/`、`secrets/radius/` | switch、radius | switch: `hostapd.conf` を展開して memfd で渡す。radius: 環境変数 `RD_RADIUS_SECRET` | switch: 展開した文字列と秘密のバッファを `rd_wipe`。radius: 秘密のバッファを `rd_wipe`、解析後に `unsetenv` |
| RADIUS サーバーの秘密鍵 `radius.key` | `secrets/radius/` | radius | `mods-enabled/eap` の `private_key_file` にパスを書く | OSS が保持 |
| CA の秘密鍵 | `secrets/issuer/` | どの実行ファイルも読まない | — | 発行用ホストに残す |

- 発行: `scripts/pki.sh init` は、EC P-256 の鍵、有効期間 `PKI_DAYS`（既定 90 日）、RADIUS 共有秘密（128 bit の hex）、CAK（256 bit）、CKN（128 bit）を作る。`umask 077` と `chmod -R go-rwx` で保護し、値は表示しない。
- 読み込み: `rd_read_secret` は、group/world の権限があるファイルを拒否する。
- ログ: wpa_supplicant と hostapd のログ水準は `MSG_INFO` に固定し、`-K` 相当の鍵の出力はしない。FreeRADIUS は `rad_debug_lvl = 0` にする。
- 検査: `tests/check-secrets.sh` が、証跡ファイルと git の全履歴に、共有秘密、CAK、秘密鍵の base64 行がないことを調べる。
- 制限: 環境変数の文字列とプロセスのヒープは、`unsetenv` の後もすぐには上書きされない。ディスクに書かないことと、ログに出さないことまでを保証の範囲とする。

## 8. タイムアウトと待ち時間

| 項目 | 値 | 根拠 |
| --- | --- | --- |
| 端末の認証上限 | `auth_timeout`（30 秒） | `rd_supplicant.c: tick` |
| EAPOL-Start の再送 | `eapol_start_period`（5 秒）、回数 `auth_timeout/period + 1` | `rd_supplicant.c: do_connect` |
| 端末の周期処理 | 200 ms | `rd_supplicant.c: tick` |
| Switch のリース | `lease`（10 秒、最小 3）、更新は `lease/3` 秒ごと | `rd_switch.c: port_open`、`lease_refresh` |
| hostapd の再認証 | なし（`eap_reauth_period=0`） | `config/switch-linux/hostapd.conf` |
| RADIUS の要求処理上限 | `max_request_time = 30` | `config/radius/radiusd.conf` |
| EAP セッションの保持 | `timer_expire = 60` | `config/radius/mods-enabled/eap` |
| 試験の待ち上限 | 認証 35 秒、認可反映 5 秒、両端 SA 60 秒、切断後の認可解除 10 秒、リース切れ `lease+5` 秒 | `tests/netns-lab.sh` |

## 9. 試験の実施方法（`tests/netns-lab.sh`）

1. `scripts/pki.sh` で、試験専用の秘密を `OUT_DIR/secrets` に作る（終了時に削除する）。
2. 名前空間 `rd-a`、`rd-b`、`rd-sw`、`rd-r` と veth を作り、基本設計 3.2 のアドレスを付ける。
3. `rd-radius` と `rd-switch` を `ip netns exec` で直接起動する（stdin は `/dev/null`）。`Ready to process requests` と `ready: embedded hostapd` の出力を待つ。
4. 端末は、FIFO を標準入力にした `rd-supplicant` に、メニュー番号を書き込んで操作する。
   - `term_connect`: 1 を書き、`final EAP success confirmed` を待つ。
   - `term_status`: 2 を書き、状態ブロックを読む。
   - `term_disconnect`: 3 を書き、`disconnect complete` を待つ。
5. Switch 側の観測には、nft の `auth_ports` とカウンタ、`switch.console` のポートの認可・解除の行、tcpdump の捕捉を使う。入力を作るため、`tests/send-frames.py` で MACsec、MKA、平文の試験フレームを注入する（受信側では破棄される形式）。
6. 判定は `results.md` に、ID、確認、判定（合格／不合格／観測不足／記録）、観測事実の形で残す。
   - `check_block` は、Switch 入力が 0 なら観測不足、出力が 1 以上なら不合格、入力があって出力 0 なら合格とする。
   - 最後に `check-secrets.sh` で秘密の混入を調べる。

## 10. 試験との対応

| ID | 確認する実装 | 観測（`tests/netns-lab.sh` の確認名） |
| --- | --- | --- |
| T01 | Switch: 起動時の閉鎖（5.2）、`forward` の drop と両ポート認可条件（5.3）、`on_sta_authorized` のポート単位の反映（5.4）、`eapol_local` による認証 EAPOL の受け入れ。端末: `do_connect`、`auth_authorized`（他端末を待たない） | 「両側未認可: 認可状態」「Aのみ認証（B未起動）: A最終EAP成功・待ち合わせなし」「Aのみ認可: 変化はAポートだけ」「未認可ポートで認証EAPOLが利用可能」「Bのみ認可: 変化はBポートだけ」、各状態での `check_block`（MACsec・平文、双方向）と平文 ping |
| T02 | 端末: `start_kay`、`sa_view`、`ensure_macsec_addr`、`kay.conf` のポリシー。Switch: 両ポート認可時の MKA・MACsec 転送 | 「両ポート認可」「A/B 送受信SA成立（端末状態）」「A/B カーネルMACsec: 暗号化/strict検証」（`ip macsec show`）「MACsec IF 経由の試験データ」（双方向）「Switch観測点の有効性（認可時の転送出力計数）」「平文迂回（access0 直接）の不達」「lan-a/lan-b 転送出力フレームの保護」（捕捉中の MACsec 以外 0、平文マーカー 0） |
| T03 | 端末: `do_disconnect(true)`（Logoff、KaY 撤去）。Switch: `sta_authorized_cb(0)` → `port_close`、他ポートの維持、`forward` による転送停止。復帰: `do_connect`、メニュー 4 と `eapol_sm_configure` | (1)「端末A: 送信停止・SA撤去（端末側の観測）」、(2)「Switch: Aポートの認可解除」「Switch: Bポートの認可維持」、(3)「端末Aの送信停止（Switch入力で観測）」（注入なしの 3 秒間）、(4) 注入フレームによる各方向・種別の `check_block`（MKA を含む）と「切断後の平文ping」、「EAPOL-Logoff（観測）」「再認証からの復帰（メニュー1）」「再接続（メニュー4, B）」 |
| 追加 | `lease_refresh` とリース切れ。端末のメニュー 0 | 「Linux Switch 異常終了時の閉鎖」（SIGKILL）、「端末A/B メニュー0で終了」 |
| 共通 | `rd_log_*`、秘密の扱い（7 章） | 「RADIUS/Switch 非対話起動」「ログ・捕捉への秘密混入なし」 |

T03 では、次の3つを別々の確認として判定する: 端末自身の送信停止・SA 撤去（(1)、(3)）、Switch の認可解除（(2)）、Switch の転送停止（(4)）。端末 A が送信を止めた A→B 方向は、注入なしの時間帯では Switch の入力がない。そのため、その時間帯は観測不足として記録し、注入フレームで判定する（[テスト仕様書](test-spec.md#結果の記録)）。

## 11. 実施状況

| 対象 | 状態 | 内容 |
| --- | --- | --- |
| 商用 Switch（B-C） | 未実施 | 機種未選定。T01〜T03 とも未実施 |
| Linux 補助 Switch（B-L）、VM | 実施 | 下表。予備確認であり、商用機の合格には転記しない |

VM 予備確認（2026-12-11 実施。時刻は UTC）:

| 項目 | 1回目 | 2回目 |
| --- | --- | --- |
| 開始 | 14:00:06 | 14:01:29 |
| 対象のソース | `baseline-v0.1.0` と同じ内容（`docs/` と `README.md` を除く 32 ファイルの SHA-256 が一致） | 同左 |
| 環境 | Ubuntu 24.04.5 LTS、カーネル 6.8.0-155-generic、gcc 13.3.0 | 同左 |
| ビルド | 空の `BUILD` から `make all`（OSS の照合・展開から）。警告・エラーとも 0 件、所要 約 4 分 | 1回目の実行ファイルを使用 |
| 判定 | T01 合格、T02 合格、T03 合格。不合格 0、観測不足 0、合格行 51 | 同左（合格行 51） |
| T01 | A だけの最終 EAP 成功まで 2 秒。ポート A だけが開いた。未認可の方向は MACsec・平文とも、Switch 入力ありで転送出力 0 | 同左（2 秒） |
| T02 | 両端の送受信 SA 成立まで 3 秒。カーネル設定は GCM-AES-128、encrypt on、validate strict。出力カウンタの有効性: A→B 入力 7・出力 7、B→A 入力 7・出力 7。転送出力の捕捉で、MACsec 以外 0、平文マーカー 0 | 同左（SA 3 秒。有効性: A→B 8/8、B→A 7/7） |
| T03 (1)(3) 端末 | 切断後の A の状態は `disconnected`、KaY 停止、MACsec IF なし。注入なしの 3 秒間、lan-a の入力は MACsec 0、MKA 0 | 同左 |
| T03 (2)(4) Switch | 切断から 1 秒以内にポート A の認可を解除し、ポート B は維持した。注入した MACsec・MKA・平文は、各方向とも Switch 入力ありで転送出力 0 | 同左 |
| T03 復帰 | メニュー 1 で再認証から双方向の MACsec 疎通まで 10 秒。メニュー 4（B）で 13 秒 | 同左（11 秒、13 秒） |
| 追加 | `rd-switch` を SIGKILL した後、約 10 秒でリースが切れて両ポートが閉じた | 同左 |
| 秘密混入 | なし（`check-secrets.sh`） | なし |


証跡（`results.md`、各ログ、パケット捕捉）は `logs/` に置き、git の管理外とする。表の値は `results.md` と試験ログからの転記である。`results.md` の「文書基準」行は、`tests/netns-lab.sh` が固定文字列「706088c（docs-v0.1.0 予定）」を出力したもの。実際の文書基準は `baseline-v0.1.0` である（12 章）。

この版より前に、未コミットの作業ツリーで同じ VM 試験を2回実施しており、結果はどちらも合格だった。さらにその前の、シェルスクリプトと Ubuntu パッケージの OSS による試験では、Switch の転送出力カウンタがブリッジの postrouting に置かれていて、計数されていなかった。そのため、そのときの「転送出力 0」は遮断の根拠にならない。上表の結果はどれにも当たらず、この版のソースで取り直したものである。

## 12. 既知の制約と、OSS の版を上げるときの確認点

| 項目 | 内容 |
| --- | --- |
| KaY の内部構造体 | `sa_view` と `do_status` は `pae/ieee802_1x_kay_i.h` の内部構造体（参加者、SC、SA、`macsec_*` の各値）を直接読む。wpa_supplicant の版を上げるときは、メンバー名と意味を確認する |
| hostapd main.c の再現 | `driver_init` と `struct hapd_interfaces` の初期化は、上流 `hostapd/main.c`（static 関数）の該当部分を再現したもの。版を上げるときは差分を確認する |
| radiusd.c の再現 | `rd_radius.c: main` の起動と終了の手順は、上流 `src/main/radiusd.c` の `main` を固定の引数で再現したもの。版を上げるときは差分を確認する |
| 設定の再読み込み | `rd-radius` は SIGHUP を無視する。`rd-switch` と `rd-supplicant` にも再読み込みはなく、設定変更は再起動で行う |
| 端末の識別名 | A/B は `sites-enabled/rd_lab` の条件に固定で書く。`scripts/pki.sh` の CN と合わせる |
| Logoff 後の再接続 | Authenticator の後処理による EAPOL-Start の取りこぼしを、再送で吸収する（4.4）。商用 Switch での挙動は未確認 |
| MKA の対向待ち | KaY 起動後に対向が現れない場合、タイムアウトは設けず、`authenticated-waiting-mka` のまま待つ |
| リースの間隔 | `rd-switch` の異常終了から、ポートが閉じるまでに最大 `lease` 秒かかる |
| 秘密の残留 | 7 章の制限のとおり |
| 試験結果の文書基準の表示 | `tests/netns-lab.sh` は `results.md` に「文書基準: 706088c（docs-v0.1.0 予定）」を固定で書く。`docs-v0.1.0` タグは存在せず、基準は `baseline-v0.1.0`。今回はコメント以外を変えない方針のため、出力文字列は変えていない |

[基本設計書](basic-design.md) · [テスト仕様書](test-spec.md) · [README](../README.md)
