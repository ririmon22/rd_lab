# rd_lab

[基本設計書](docs/basic-design.md)と[テスト仕様書](docs/test-spec.md)に基づく、RADIUS / IEEE 802.1X / MACsec の最小構成ラボ。この README は実装の構成、ビルド、起動・停止の手順だけを扱う。仕様と判定基準は上の2本を、関数・処理の流れ・秘密の扱い・試験との対応は[詳細設計書](docs/detailed-design.md)を参照する。

- 基準タグ: `baseline-v0.1.0`（C 実装・基本設計・詳細設計・テスト仕様）。以前に予定していた `docs-v0.1.0` は作成していない
- 初版で確認する範囲: T01–T03
- 範囲外: TEAP、独自鍵配送、アテステーション、VLAN/ACL

## 構成

各役割の実行ファイルは C で書いた自前の main で、採用 OSS の機能を**同じプロセス内で**呼び出す。EAP-TLS、RADIUS、MKA、暗号は OSS（と OpenSSL）が処理する。MACsec のデータ処理は Linux カーネルが行う。別プロセスの wpa_supplicant / hostapd / radiusd は起動せず、外部コマンドも呼ばない。

| 役割 | 実行ファイル | 組み込む OSS（版は通常ラボと同じ固定版） | 組み込み方 | ソース・設定 |
| --- | --- | --- | --- | --- |
| 端末A/B（同一実行ファイル） | `rd-supplicant` | wpa_supplicant 2.12 | 上流 Makefile で `CONFIG_MAIN=main_none` としてビルドしたオブジェクトを、main_none.o を除いてリンク | `supplicant/`, `config/supplicant-{a,b}.conf`, `config/supplicant/` |
| Linux Switch（予備確認のみ） | `rd-switch` | hostapd 2.12.1、libnftables | 上流 Makefile でビルドしたオブジェクトを、hostapd/main.o を除いてリンク | `switch/`, `config/switch.conf`, `config/switch-linux/` |
| RADIUS | `rd-radius` | FreeRADIUS 3.2.11 | 上流 configure/make で `build/freeradius` に導入。radiusd ターゲットのオブジェクトを radiusd.o を除いてリンクし、libfreeradius-{server,radius,eap} と rlm_* モジュール（dlopen）を使う | `radius/`, `config/radius.conf`, `config/radius/` |
| 商用Switch | — | 製品機能（未選定） | — | 下記「商用Switch」の要件と観測点 |
| 証明書・秘密 | — | OpenSSL（コマンド） | 発行用ホストで1回実行 | `scripts/pki.sh` |

呼び出す主な入口:

| 役割 | 入口（OSS の関数） |
| --- | --- |
| 端末 | `wpa_supplicant_init`, `wpa_supplicant_add_iface`（認証: wired ドライバ / KaY: macsec_linux ドライバ）, `wpa_supplicant_remove_iface`, `wpa_supplicant_run`, `eapol_sm_notify_logoff`, `eapol_sm_configure`, `eapol_sm_failed`, `wpa_msg_register_cb`, KaY の参加者・SA 状態（`ieee802_1x_kay_i.h`） |
| Linux Switch | `hostapd_init`（`hostapd_config_read`）, ドライバの `hapd_init`, `hostapd_setup_interface`, `sta_authorized_cb`, `hostapd_logger_register_cb`, `eap_server_register_methods`, `eloop_run`, `hostapd_interface_deinit_free`, `nft_run_cmd_from_buffer` |
| RADIUS | `tls_global_init`, `main_config_init`, `radius_event_init`, `modules_init`, `radius_event_start`, `fr_state_init`, `radius_event_process`, 終了処理（`radius_event_free`, `modules_free`, `main_config_free`, `tls_global_cleanup`） |

自前のコードはソースと同じ上流の CFLAGS でコンパイルする。そのため、OSS の構造体レイアウトはリンクするオブジェクトと一致する。上流ソースへのパッチは当てない。

## ビルド（Ubuntu 24.04）

```sh
sudo apt install build-essential pkg-config libssl-dev libnl-3-dev libnl-genl-3-dev \
    libnl-route-3-dev libnftables-dev libtalloc-dev
make OSS_SOURCES=<dir> supplicant   # build/bin/rd-supplicant
make OSS_SOURCES=<dir> switch       # build/bin/rd-switch
make OSS_SOURCES=<dir> radius       # build/bin/rd-radius と build/freeradius/
make OSS_SOURCES=<dir> all          # 3つとも。make clean で build/ を削除
```

- `<dir>` には固定版の配布 tar を置く: `wpa_supplicant-2.12.tar.gz`, `hostapd-2.12.1.tar.gz`, `freeradius-server-3.2.11.tar.gz`。展開前に SHA-256 を照合する（値は `common/oss.mk`）。
- 上流のビルド設定は `supplicant/wpa_supplicant.config` と `switch/hostapd.config`。どちらも制御インターフェース（wpa_ctrl / hostapd_cli 用）を含めない。FreeRADIUS は `--without-rlm_sql --without-pcre` で configure する。
- 上流 Makefile の変数（OBJS, CFLAGS, LIBS）は `common/print.mk` を足して読み出す。上流のファイルは変更しない。
- `BUILD=<dir>` で出力先を変えられる。`rd-radius` は `build/freeradius/lib` を rpath に持つ。

## 1. 証明書と秘密（発行用 Ubuntu 24.04）

```sh
scripts/pki.sh init            # secrets/ に役割別バンドルを作る（既存なら拒否）
```

| バンドル | 内容 | 配布先 |
| --- | --- | --- |
| `secrets/issuer/` | CA 秘密鍵・CA 証明書 | 発行用ホストに残す |
| `secrets/radius/` | ca.pem, radius.pem/key（SAN = radius.rd-lab.test）, radius.secret | RADIUS |
| `secrets/switch/` | radius.secret | Linux Switch。商用Switchでは NAS の RADIUS 設定に入力する |
| `secrets/a/`, `secrets/b/` | ca.pem, client.pem/key（CN = A/B）, mka.cak, mka.ckn（A/B 共通） | 各端末の自機分だけ |

- 証明書は EC P-256、有効期間 `PKI_DAYS`（既定 90 日）。
- CAK は 256 bit、CKN は 128 bit。RADIUS 共有秘密は 128 bit の hex。いずれも乱数で生成する。
- 秘密ファイルは group/world から読める場合に読み込みを拒否する。
- 秘密は OSS の設定パーサへメモリ上で渡す。端末と Linux Switch は memfd（`/proc/self/fd/N`）、RADIUS は自プロセスの環境変数 `$ENV{RD_RADIUS_SECRET}` を使い、読み込み後に消す。展開済みの設定ファイルはディスクに書かない。
- OSS のログは鍵を出さない水準（wpa_supplicant/hostapd は INFO、FreeRADIUS はデバッグなし）に固定する。実値はコミットにも含めない（`.gitignore`）。
- CRL 配布とセッション再開は初版で使わない（TLS セッションキャッシュは無効）。

## 2. RADIUS（非対話）

```sh
sudo build/bin/rd-radius config/radius.conf          # フォアグラウンド。Ctrl-C / SIGTERM で停止
sudo build/bin/rd-radius config/radius.conf listen_addr=192.0.2.1   # KEY=VALUE で上書き
```

- メニューはなく、標準入力も読まない。状態はターミナルと `logs/radius-<時刻>.log` に出す。
- raddb は `config/radius/`（静的ファイル）。サイト固有の値は `config/radius.conf` から `$ENV{RD_*}` として渡す。
- EAP-TLS のみを受け付け、TLS 1.3 に固定する。クライアントは `nas_addr` の1台だけで、Message-Authenticator を必須にする。
- 認可の条件は、検証済みクライアント証明書の CN が A または B であり、かつ EAP Identity と一致すること。各要求は独立に判定し、他方の端末は待たない。
- 判定は `run/radius/decisions.log` にも1行ずつ残す（NAS-Identifier、NAS-Port-Id、Calling-Station-Id を含む）。
- 設定の再読み込み（SIGHUP）は行わない。設定を変えるときは再起動する。

## 3. 端末A/B（対話メニュー）

```sh
sudo build/bin/rd-supplicant config/supplicant-a.conf    # 端末A（Bは supplicant-b.conf）
```

```
=== rd-supplicant A (access0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| メニュー | 動作 |
| --- | --- |
| 1) 接続 | アクセス IF で EAP-TLS を開始する。自端末の最終 EAP 成功（EAP-Success、かつ wpa_state COMPLETED）を確認した後に KaY（MKA）を起動する。`auth_timeout` 秒で失敗とし、KaY は起動しない |
| 2) 状態 | `state=disconnected / authenticating / authenticated-waiting-mka / sa-ready`、認証状態、KaY（principal、live peer、key server、送受信 SA）、MACsec ポリシー、macsec IF を1回表示する |
| 3) 切断 | EAPOL-Logoff を送る → KaY を停止する（macsec IF と SA を撤去）→ 認証を停止する |
| 4) 再接続 | 3) の後に 1) |
| 0) 終了 | Logoff なしで停止して終了する |

- サーバー証明書は CA 検証と `domain_match`（`radius_server_name`）で確認する。TLS は 1.3 だけを使う。
- KaY は事前共有 CAK/CKN による標準 MKA を使う。設定は encrypt on、validate strict、replay protect（window 0）。対向待ちと SAK の共有は OSS に任せる。KaY が作った macsec IF には `macsec_addr` を付与する。
- EAPOL-Start は `eapol_start_period`（既定 5 s）ごとに再送する。Logoff 直後は、Authenticator が前のセッションを片付けている間に最初の Start を捨てることがあるため。
- 自端末のログは `logs/supplicant-<ID>-<時刻>.log`、組み込み wpa_supplicant のログは `logs/supplicant-<ID>-wpa-<時刻>.log`。

## 4. 商用Switch（評価対象・機種未定）

製品固有のコマンドは仮定せず、機器の標準機能を使う。選定時に、次の機能が**同じ設定で同時に**使えることを製品資料と実機で確認する。どれかが使えない場合は、その機種での構成不成立として記録する。

| 必要な機能 | 設定する項目（製品の用語に読み替える） |
| --- | --- |
| 802.1X Authenticator / RADIUS 中継（EAP pass-through） | A/B を収容する2ポートで 802.1X ポート制御を auto にする。RADIUS サーバー（`config/radius.conf` の `listen_addr`:1812）、共有秘密（`secrets/switch/radius.secret`）、送信元（`nas_addr`）を設定する。Message-Authenticator を送ること |
| ポート単位の独立した認可 | single-host 相当のモード。一方のポートの認証が他方に影響しないこと |
| 未認可時の閉鎖 | 認証失敗時・RADIUS 障害時の例外許可（guest/critical/fail-open 等）を無効にし、初期値を記録する |
| MKA 透過（EAPOL type 5, 宛先 01:80:c2:00:00:03） | 認可ポート間で中継する。Switch 自身の MKA/MACsec 終端は無効にする |
| MACsec フレーム透過（EtherType 0x88e5） | 認可ポート間で中継する。平文の一般データは A/B 間で中継しない |
| Logoff・認可解除 | EAPOL-Logoff による対象ポートの認可解除。再認証周期・Session-Timeout の値を記録する |

| 試験 | Switch で取る観測 |
| --- | --- |
| 共通 | ポートごとの認可状態（認証セッション表・ログ）、リンク状態、時刻同期した Switch ログ |
| T01 | 各ポートの入力と転送出力。ミラー（SPAN）か両アクセス回線のタップで、EAPOL / MKA / MACsec / 平文を区別する。ポートカウンタで代用する場合は区別できる範囲を記録する |
| T02 | 両ポートの認可、A↔B 双方向の MACsec フレームの出力、平文迂回の不達 |
| T03 | Logoff の受信、対象ポートの認可解除時刻、他方ポートの認可維持。**切断後の Switch 入力と出力を方向ごとに確認**し、入力を確認できない方向は観測不足とする。端末側の送信停止・SA 撤去（rd-supplicant の「2) 状態」）とは別に記録する |

商用機での入力確認には、切断後に端末A/Bのアクセス IF から試験フレームを注入する（`tests/send-frames.py IF DST_MAC macsec|mka|plain COUNT`）。端末の送信が止まった方向でも、Switch の入力を作るために使う。転送出力の観測点は、認可時に許可された転送を実際に数えることを先に確かめる。そうでない限り「出力 0」は遮断の根拠にならない。

## 5. Linux Switch（予備確認のみ。商用機の合格には転記しない）

```sh
sudo build/bin/rd-switch config/switch.conf    # フォアグラウンド。Ctrl-C / SIGTERM で停止
```

- メニューはなく、標準入力も読まない。状態はターミナルと `logs/switch-<時刻>.log` に出す。
- Linux bridge（`group_fwd_mask` 8、IPv6 無効）を作り、ポートごとに組み込み hostapd の wired NAS を1つ動かす。`sta_authorized_cb` でそのポートだけを nft の `auth_ports` に出し入れする。
- 転送してよいのは、両ポートとも認可済みの場合の MKA と MACsec だけ。認証 EAPOL はブリッジせず、そのポートの hostapd が受ける。平文は常に転送しない。
- fail-closed: 起動時はポートを閉じる。開いたポートは `lease` 秒（既定 10）のリースで、rd-switch が lease/3 ごとに更新する。プロセスが異常終了すると、リース切れでポートが閉じる。正常終了時は全ポートを閉じる（forward の drop は残す）。
- 入出力カウンタは `in|out_<a|b>_<eapol|mka|macsec|plain>`。入力は prerouting で数える。出力は forward フックの policy チェーンの後で数えるので、実際に転送したフレームだけが入る。

netns による一括予備確認（root が必要。`make all` の後に実行する。テスト用の秘密はその場で生成し、終了時に削除する）:

```sh
sudo tests/netns-lab.sh               # logs/netns-<時刻>/results.md に判定と観測事実
sudo RD_BIN=<dir> RD_FR_PREFIX=<dir> tests/netns-lab.sh   # build/ 以外に出力した場合
tests/check-secrets.sh SECRETS_DIR LOG_DIR...   # ログ・捕捉・git 履歴への秘密混入確認
```

- RADIUS と Switch は stdin を閉じて起動する。端末A/Bのメニューは FIFO から番号を入力して操作する。
- T03 では、端末A自身の送信停止と SA 撤去（「2) 状態」とカーネルの macsec IF）、Switch 入力に届いたもの（無注入の窓）、Switch の転送停止（注入フレームの入力と出力）を分けて判定する。
- 待ち時間の上限: 認証 `auth_timeout`（30 s）、認可反映 5 s、両端 SA 成立 60 s、切断後の認可解除 10 s。実測値は results.md に記録する。

## 6. 結果の記録

[テスト仕様書](docs/test-spec.md#結果の記録)に従い、次を記録する。

- 文書タグ、実装コミット、OSS/OS 版
- 機種・FW・ライセンス・設定、実施日
- ID ごとの判定（合格／不合格／未実施／観測不足／構成不成立）、観測事実、証跡、残る限界

Linux Switch の結果は予備確認（B-L）として、商用機（B-C）とは分けて記録する。
