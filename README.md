# rd_lab

RADIUS / IEEE 802.1X / MACsec の最小構成ラボ。MACsec と MKA は、端末どうしではなく、端末ごとに Switch のアクセスポートで終端する（端末 A ⇔ Switch ⇔ 端末 B の 2 区間を、別々の鍵で保護する）。ビルドしたディレクトリから直接起動でき、別の物理 Linux 機に置いて有線 LAN でも試験できる。この README は、ビルド、起動、配布、各機での設定・起動・停止の手順を扱う。

- 仕様: [基本設計書](docs/basic-design.md)（構成・配線・外から見た動作）、[詳細設計書](docs/detailed-design.md)（ソース・関数・処理の流れ・配備時のパス）、[端末のメニュー操作と障害時の内部動作](docs/supplicant-operation-and-faults.md)（各番号の処理、リンク断・異常終了、実機との違い）、[MKA・MACsec 技術資料](docs/mka_macsec_technical_reference.md)。作業の指示は[スイッチ終端への変更](docs/switch-terminated-macsec-instructions.md)と[Phase 2・3](docs/phase2-phase3-instructions.md)
- 試験（36 件。機能 5、セキュリティ 16、アテステーション 4、信頼性 6、性能 5）: [試験仕様書](docs/testing/test-specification.md)（目的と合格基準）、[試験実施手順書](docs/testing/netns-test-procedure.md)（名前空間での操作）、[試験設計書](docs/testing/test-design.md)（要求・リスク、異常検知の仕組みと障害検知マトリクス、制限事項）、[性能試験計画書](docs/testing/performance-plan.md)、[トレーサビリティ表](docs/testing/traceability.md)
- この構成で実行した試験: `tests/netns-lab.sh` の 47 項目（SM-01〜15、P2-01〜12、P3-01〜04、TA-01〜16。[実施結果](docs/teap-attestation-results.md)）。上の 36 件は、この構成に合わせて見直したが、まだ正式に実施していない
- ビルド構成・権限の簡素化（2026-12-21）の[変更内容と試験結果](docs/build-simplification.md)
- 過去の試験（旧体系 T01〜T11。**端末間 MACsec の版の結果で、いまの構成の合格には使わない**）: [検査結果](docs/test-results.md)（QEMU 4 台の予備確認）、[旧 ID と新しい項目の対応](docs/test-spec.md)
- 基準タグ（どれも端末間 MACsec の版）: `baseline-v0.2.3`（`baseline-v0.2.2` の実装のまま、T09 の改変点を Switch の中継点に移した検査と、接続中の SAK 世代交代の検査 T11 を足した版）。`baseline-v0.2.2`（`baseline-v0.2.1` の実装のまま、MACsec の追加検査 T08〜T10 と検査結果を足した版。アテステーション導入の比較基準）も固定のまま残す。`baseline-v0.2.1`（`baseline-v0.2.0` に試験判定用の事象ログと QEMU 4 台の試験・検査結果を足した版。方針は同じ）も固定のまま残す。`baseline-v0.2.0`（Ubuntu 24.04 での役割別ビルド、実機への配布、有線試験手順）は固定のまま残す。前の基本形 `baseline-v0.1.0`（単一機の netns 予備確認まで）は固定のまま残す
- 範囲外: TEAP、独自の鍵導出・鍵配送、アテステーション、VLAN/ACL の動的割り当て

## 構成

| 構成 | 機器 | 用途 |
| --- | --- | --- |
| 構成 A | Linux 3 台（端末 A、端末 B、RADIUS）＋商用 Switch（機種未定） | 評価対象（B-C） |
| 構成 B | Linux 4 台（端末 A、端末 B、RADIUS、Linux Switch） | 実機での予備確認（B-L）。商用機の合格には転記しない |

物理配線図と、NIC・接続先・IP の対応表は[基本設計書 3 章](docs/basic-design.md#3-システム構成と物理配線)にある。VM や netns による試験は、ビルド後の予備確認に限って使う（[6 章](#6-netns-による予備確認ビルド機または-vm)）。

| 役割 | 実行ファイル | 組み込む OSS | ソース | 配布先 |
| --- | --- | --- | --- | --- |
| 端末 A/B（同一実行ファイル） | `rd-supplicant` | wpa_supplicant 2.12（Supplicant、KaY） | `src/supplicant/` | 端末 A、端末 B |
| RADIUS | `rd-radius` | FreeRADIUS 3.2.11 | `src/radius/` | RADIUS |
| Linux Switch（構成 B のみ） | `rd-switch` | hostapd 2.12（Authenticator、KaY）、libnftables、libnl | `src/switch/` | Linux Switch |
| 共有コード・ビルド定義 | — | — | `src/common/` | （各実行ファイルに組み込む） |

各実行ファイルは C の main を持ち、OSS の機能を**同じプロセス内で**呼ぶ。EAP-TEAP（TLS 1.2）、RADIUS、MKA、暗号は OSS と OpenSSL が処理し、端末の TPM によるアテステーションは TEAP の内側方式として自作のコードが行う（[仕様](docs/attestation-spec.md)）。MACsec の暗号化・復号は、端末でも Switch でも Linux カーネルが行う（[責務の分担](docs/basic-design.md#35-責務の分担)）。MKA の鍵（CAK/CKN）は配らない。接続のたびに、端末と Switch が TEAP の MSK から導出する（[鍵の流れ](docs/basic-design.md#41-認証から-sa-までの鍵の流れ)）。MACsec の暗号スイートは、全区間で GCM-AES-256。別プロセスの wpa_supplicant / hostapd / radiusd は起動せず、wpa_ctrl も外部コマンドも使わない。対話メニューは `rd-supplicant` にだけあり、`rd-radius` と `rd-switch` は非対話で動く。

## 1. ビルド機での作業（Ubuntu 24.04）

### 1.1 ビルド

```sh
sudo apt install build-essential pkg-config patchelf curl libssl-dev libnl-3-dev \
    libnl-genl-3-dev libnl-route-3-dev libnftables-dev libtalloc-dev libtss2-dev
make                      # 3 役割すべて。make -j4 のように並列でもよい
make -C src/radius        # 1 役割だけなら、次のどれか
make -C src/switch
make -C src/supplicant
make clean                # build/ を消す
```

- 出力は `build/rd-radius/`、`build/rd-switch/`、`build/rd-supplicant/`。実行ファイル、ライブラリ、設定例、テンプレートだけが入り、そのまま起動できる（[1.2](#12-ビルドしたディレクトリから起動する)）。
- OSS は固定版（wpa_supplicant 2.12、hostapd 2.12、FreeRADIUS 3.2.11）を使う。リリース tar は `oss-src/` になければ配布元から取得し、展開する前に SHA-256 を照合する（版・URL・値は `src/common/oss.mk`）。ネットワークのない機体では、3 つの tar を `oss-src/` に置いてから `make` する。別の場所にあるときは `make OSS_SOURCES=<dir>` とする。`make clean` は `oss-src/` を消さない。
- `sudo make` はしない。生成物が root の所有になり、一般ユーザーで消せなくなる。

### 1.2 ビルドしたディレクトリから起動する

リポジトリの一番上で行う。設定例に、NIC 名・アドレス・秘密・ログの場所だけを `KEY=VALUE` で上書きする。

```sh
scripts/pki.sh init                       # 初回だけ。secrets/ を作る（1.3）
# 初回だけ。端末の TPM を登録し、attest/ を作る（1.5）
sudo modprobe macsec
# RADIUS、Linux Switch、端末 A を、それぞれのターミナル（またはそれぞれの機体・名前空間）で起動する
sudo build/rd-radius/bin/rd-radius build/rd-radius/etc/radius.conf.example \
    listen_if=<RADIUS側NIC> bundle=secrets/radius run_dir=run/radius log_dir=logs \
    attest_registry=attest/registry.conf
sudo build/rd-switch/bin/rd-switch build/rd-switch/etc/switch.conf.example \
    port_a=<A側NIC> port_b=<B側NIC> radius_if=<RADIUS側NIC> \
    secret_file=secrets/switch/radius.secret log_dir=logs
sudo build/rd-supplicant/bin/rd-supplicant build/rd-supplicant/etc/terminal-a.conf.example \
    access_if=<NIC> bundle=secrets/a log_dir=logs
```

アドレスの設定、機体ごとの設定ファイルの作り方、メニューの使い方は [4 章](#4-各実機での設定起動停止)にある（パスの `/opt/` は `build/` に読み替える）。3 役割を 1 台で動かして確かめるだけなら、名前空間・配線・秘密まで自動で用意する `sudo tests/netns-lab.sh` が早い（[6 章](#6-netns-による予備確認ビルド機または-vm)）。

### 1.3 証明書と秘密（発行用ホスト。ビルド機と兼ねてよい）

```sh
scripts/pki.sh init            # secrets/ に役割別バンドルを作る（既存なら拒否）。git 管理外
```

| バンドル | 内容 | 配布先 |
| --- | --- | --- |
| `secrets/issuer/` | CA 秘密鍵、CA 証明書 | どこにも配らない（発行用ホストに残す） |
| `secrets/a/`、`secrets/b/` | ca.pem、client.pem/key（CN = A/B） | それぞれ端末 A、端末 B だけ |
| `secrets/radius/` | ca.pem、radius.pem/key（SAN = radius.rd-lab.test）、radius.secret | RADIUS だけ |
| `secrets/switch/` | radius.secret | Linux Switch だけ（構成 A では商用 Switch の RADIUS の設定に手で入力する） |

- 証明書は EC P-256 で、有効期間は `PKI_DAYS`（既定 90 日）。
- RADIUS 共有秘密は 128 bit の hex。乱数で作り、値は表示しない。
- MKA の CAK/CKN のファイルはない。端末と Switch の設定にも、鍵の項目はない。
- 秘密ファイルが group/world から読めると、各役割は読み込みを拒否する。
- 前の版で作った `secrets/` も使える。`mka.cak`・`mka.ckn` は読まないので、各機から消してよい。前の版の設定ファイルに `mka_bundle` が残っていても無視する。
- 秘密はディスクに展開しない。OSS へはメモリ上で渡す（memfd または自プロセスの環境変数）。OSS のログは鍵を出さない水準に固定する。

### 1.4 ログ・試験結果の権限

秘密を含まない生成物（ログ、試験結果、pcap、ビルドの出力、設定例）は、ファイル 0644、ディレクトリ 0755 で作る。`sudo` で起動した役割と試験が作るログ・ディレクトリ・試験結果は、実行元のユーザーの所有になる。そのため、一般ユーザーのまま閲覧・コピー・編集・削除ができる。

- 例外は RADIUS の `decisions.log`。組み込みの FreeRADIUS が作るので root の所有（0644）になる。閲覧・コピーと、`run_dir` を役割が作った場合の削除は、一般ユーザーでできる。
- root で直接ログインして起動した場合（`sudo` を使わない場合）は、root の所有になる。
- 既にあるディレクトリの権限は変えない。
- 秘密（`secrets/`、`/etc/rd_lab/secrets/`）は 0700/0600 のまま。group/world から読める秘密ファイルは、各役割が読み込みを拒否する。

前の版で作った生成物（0700/0600、root の所有）は、次のように直す。途中で止まった試験の結果には試験用の `secrets/` が残っていることがあるので、それは除く。

```sh
D=logs                                    # または /var/log/rd_lab、build など
sudo chown -R "$USER:" "$D"
find "$D" -name secrets -prune -o -type d -exec chmod 0755 {} + -o -type f -exec chmod 0644 {} +
```

`build/` は実行ファイルを含むので、`chown` の後に `make clean` して作り直すほうが確実。

### 1.5 端末の TPM の登録（アテステーション）

RADIUS は、登録した TPM を持ち、登録時と同じ PCR の値で起動した端末だけを認可する。端末ごとに 1 回、**正しい状態で起動した直後に**、その端末で行う（`tpm2-tools` が要る）。

```sh
sudo apt install tpm2-tools
sudo TPM2TOOLS_TCTI=device:/dev/tpmrm0 scripts/attest-enroll.sh A secrets/a/client.pem enroll-a
```

- `enroll-a/` に `A.ak.pub`、`A.ek.pub`、`registry.conf` ができる。秘密は含まない。3 つを RADIUS の 1 つのディレクトリ（設定の `attest_registry` のある場所。例 `/etc/rd_lab/attest/`）に置く。B も同じようにし、`registry.conf` は A の行の下に B の行を足す。RADIUS を再起動すると反映する。
- 見る PCR は既定で 0、2、4、7。4 番目の引数で変えられる。ファームウェア、ブートローダー、セキュアブートの設定を更新すると値が変わるので、登録し直す。
- 物理 TPM の代わりに swtpm を使うときは、`tpm_tcti` と `TPM2TOOLS_TCTI` を `swtpm:path=<ソケット>` にする（[手順](docs/testing/netns-test-procedure.md#26-tpmswtpmの準備と登録)）。
- 端末の証明書を発行し直したときも、登録し直す（証明書と AK を結び付けているため）。

## 2. 別の機体へ配布する（必要なときだけ）

### 2.1 配布用の tar を作る

```sh
make dist      # build/dist/rd-<役割>-<版>-<arch>.tar.gz を作る
```

通常のビルドと試験には要らない。`scripts/mkdist.sh` が、ビルドの出力に次を足して tar にする。

| 追加するもの | 内容 |
| --- | --- |
| `tools/` | 試験の補助。端末は `send-frames.py`（試験フレーム送信）、Switch は `switch-observe.sh`（転送の許可・カウンタの観測） |
| `DEPENDS.txt` | 必要なカーネル機能と、`ldd`・`dpkg` で求めた OS のパッケージ一覧 |
| `VERSION` | 名前・版（`git describe`）・CPU アーキテクチャ |
| `MANIFEST.sha256` | 中身のファイルのチェックサム |

- 実行ファイルとライブラリの RUNPATH が `$ORIGIN` 相対だけであること、ビルド機のパスが残っていないこと、使う共有ライブラリがすべて OS のパッケージで解決できることを検査し、外れれば失敗する。
- 展開先の絶対パスに依存しない。実行ファイルは自分の位置（`/proc/self/exe`）から `<展開先>` を求め、`templates/`、`raddb/`、`lib/`、`share/freeradius/` の既定値に使う。
- 秘密は入れない。設定例も秘密を含まない。
- 対象は、ビルド機と同じ CPU アーキテクチャと Ubuntu 24.04。

### 2.2 コピーする

ビルド機から、SSH などの管理用ネットワークでコピーする。試験用の有線リンク（アクセス回線、RADIUS 回線）は使わない。

```sh
# 配布物（ホスト名は例）
scp build/dist/rd-supplicant-*-amd64.tar.gz term-a:/tmp/
scp build/dist/rd-supplicant-*-amd64.tar.gz term-b:/tmp/
scp build/dist/rd-radius-*-amd64.tar.gz     radius:/tmp/
scp build/dist/rd-switch-*-amd64.tar.gz     lsw:/tmp/      # 構成 B のみ

# 秘密: 各機に自分の分だけ。モード 0700/0600 を保ち、所有者は root にする
tar -C secrets -cf - a      | ssh term-a 'sudo install -d -m 0700 /etc/rd_lab/secrets && sudo tar --no-same-owner -C /etc/rd_lab/secrets -xf -'
tar -C secrets -cf - b      | ssh term-b 'sudo install -d -m 0700 /etc/rd_lab/secrets && sudo tar --no-same-owner -C /etc/rd_lab/secrets -xf -'
tar -C secrets -cf - radius | ssh radius 'sudo install -d -m 0700 /etc/rd_lab/secrets && sudo tar --no-same-owner -C /etc/rd_lab/secrets -xf -'
tar -C secrets -cf - switch | ssh lsw    'sudo install -d -m 0700 /etc/rd_lab/secrets && sudo tar --no-same-owner -C /etc/rd_lab/secrets -xf -'
```

## 3. 各実機の準備（共通）

```sh
# 配布物の展開と検査（例は端末。<役割> は rd-supplicant / rd-radius / rd-switch）
sudo tar -C /opt -xzf /tmp/<役割>-*-amd64.tar.gz
cd /opt/<役割> && sha256sum -c --quiet MANIFEST.sha256 && cat VERSION
sudo apt install $(sed -n 's/^apt install: //p' /opt/<役割>/DEPENDS.txt)
# 機体ごとの設定（秘密を含まない）
sudo install -d -m 0755 /etc/rd_lab
sudo install -m 0644 /opt/<役割>/etc/<例>.conf.example /etc/rd_lab/<役割>.conf
sudoedit /etc/rd_lab/<役割>.conf     # NIC 名・アドレス・秘密の場所・ログ出力先を直す
```

- NIC 名は `ip -br link` で確認する。試験用の NIC は NetworkManager / systemd-networkd の管理対象から外す。例: `nmcli device set <NIC> managed no`。OS の 802.1X サプリカントも動かさない。
- 設定ファイルの相対パスは、そのファイルのあるディレクトリ基準で解決する。起動時の `KEY=VALUE` 引数で一時的に上書きでき、その相対パスは作業ディレクトリ基準になる。
- ログは `log_dir`（例 `/var/log/rd_lab`）に出る。各役割は起動時に、なければそのディレクトリを作る（0755。ログは 0644。[1.4](#14-ログ試験結果の権限)）。

## 4. 各実機での設定・起動・停止

### 4.1 RADIUS（非対話）

```sh
# /etc/rd_lab/rd-radius.conf: listen_if（RADIUS 側 NIC）、listen_addr、nas_addr、bundle、run_dir、log_dir
sudo ip addr add 192.0.2.1/24 dev <RADIUS側NIC> && sudo ip link set <RADIUS側NIC> up   # OS の設定で恒久化してよい
sudo /opt/rd-radius/bin/rd-radius /etc/rd_lab/rd-radius.conf     # フォアグラウンド
# 停止: Ctrl-C または sudo pkill -TERM -x rd-radius
```

- 起動ログに `listen ... libdir /opt/rd-radius/lib; dictdir /opt/rd-radius/share/freeradius` と `Ready to process requests` が出れば待ち受け中。
- `nas_addr` は構成 A では商用 Switch の RADIUS 送信元アドレス、構成 B では Linux Switch の `nas_addr`。
- 判定は `run_dir/decisions.log` にも1行ずつ残る。SIGHUP による再読み込みはしない。設定を変えたら再起動する。

### 4.2 端末 A / 端末 B（対話メニュー）

```sh
# /etc/rd_lab/rd-supplicant.conf: 端末 A は terminal-a.conf.example、B は terminal-b.conf.example から作る
#   access_if（Switch につないだ NIC）、macsec_addr、bundle（/etc/rd_lab/secrets/a または b）、log_dir
sudo modprobe macsec
sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf
```

```
=== rd-supplicant A (enp1s0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| メニュー | 動作 |
| --- | --- |
| 1) 接続 | アクセス NIC で EAP-TEAP を始め、途中で TPM の Quote を示す。自端末の最終 EAP 成功を確認してから、その EAP セッションの鍵で KaY（MKA）を起動する。`auth_timeout` 秒以内に成功しなければ失敗とし、KaY は起動しない |
| 2) 状態 | `state=disconnected / authenticating / authenticated-waiting-mka / sa-ready`、認証、KaY（principal、live peer、key server、送受信 SA）、MACsec ポリシー、MACsec IF を表示する |
| 3) 切断 | EAPOL-Logoff を送り、KaY を止め（MACsec IF と SA を撤去）、認証を止める |
| 4) 再接続 | 3) の後に 1) |
| 0) 終了 | Logoff なしで止めて終了する（Ctrl-C / SIGTERM も同じ） |

MKA が切れたとき（Switch の停止、長い不通など）は、端末が自動で認証からやり直す。`3) 切断` を選ぶまで続ける。暗号スイートが GCM-AES-256 でなければ、切断して `disconnected` に戻る。

### 4.3 Linux Switch（構成 B のみ。非対話）

```sh
# /etc/rd_lab/rd-switch.conf: port_a / port_b（A/B 側アクセス NIC）、radius_if（RADIUS 側 NIC）、
#   nas_addr（radius_if に OS で付けたアドレス）、radius_addr、secret_file、
#   mka_priority、log_dir
sudo modprobe macsec
sudo ip addr add 192.0.2.2/24 dev <RADIUS側NIC> && sudo ip link set <RADIUS側NIC> up
sudo /opt/rd-switch/bin/rd-switch /etc/rd_lab/rd-switch.conf      # フォアグラウンド
# 停止: Ctrl-C または sudo pkill -TERM -x rd-switch（全ポートの転送を止めてから終わる）
sudo /opt/rd-switch/tools/switch-observe.sh show                 # 転送の許可とカウンタ（要 nftables パッケージ）
```

- 起動時に、転送を許す前に次を確かめる。満たさなければ起動しない。
  - `port_a`・`port_b`・`radius_if` が存在し、互いに異なること
  - `nas_addr` が `radius_if` に付いていること
  - カーネルの経路表で、RADIUS 宛ての送信元が `nas_addr` になること
- アクセス NIC ごとに MACsec 仮想 NIC（`macsec-a`、`macsec-b`）を作り、**仮想 NIC だけ**をブリッジ（`bridge`、既定 br0）に入れる。アクセス NIC そのものはブリッジに入れない。
- アクセス NIC の入口では、認証 EAPOL、MKA、MACsec だけを通し、平文は常に捨てる。認証 EAPOL と MKA は組み込み hostapd が受け、MACsec はカーネルが検証・復号して仮想 NIC に渡す。
- 端末間の転送は、両ポートとも「EAP 認証・認可・MKA・送受信 SA・リンク・暗号スイート（GCM-AES-256）」がすべてそろっている間だけ許す。
- リンクが切れると認可を取り消す。通信に戻るには再認証が要る（端末は動いていれば自動でやり直す）。
- MKA が切れたときも認可を取り消す。同じ鍵では復帰せず、新しい認証で鍵を作り直す。そのため復帰には RADIUS が要る。
- 1 つのポートで使えるのは、先に認可された端末 1 台だけ。
- fail-closed: 起動時は全ポートの転送を止める。許したポートは `lease` 秒（既定 10）のリースで、プロセスが異常終了するとリース切れで止まる。

### 4.4 商用 Switch（構成 A。機種未定）

製品固有のコマンドは仮定しない。機種選定時に、[基本設計書 10 章](docs/basic-design.md#10-商用-switch-の選定時に確認する項目)の項目（個別認可、EAP の MSK から CAK を導出する MKA と、GCM-AES-256 の MACsec の終端、平文の遮断、RADIUS への到達性、観測手段）が、同じ設定で同時に成り立つことを確かめる。共有秘密は `secrets/switch/radius.secret` の値を、RADIUS の宛先は `listen_addr`:1812 を設定する。

## 5. 実機試験

試験の主な対象は名前空間の環境で、実機で行うときは[試験実施手順書 3.12](docs/testing/netns-test-procedure.md#312-実機で行うときの読み替え)の読み替えを使う。名前空間の結果を実機の保証とはしない（[違い](docs/testing/test-design.md#12-名前空間と実機の違い)）。次の順で起動する。

1. RADIUS
2. Switch（構成 B は `rd-switch`。構成 A は商用 Switch の 802.1X 設定）
3. 端末 A/B

試験用の追加パッケージ:

| 機器 | パッケージ | 用途 |
| --- | --- | --- |
| 全機 | `tcpdump` | 捕捉 |
| 端末 | `iputils-ping`、`python3` | 疎通、`tools/send-frames.py` |
| Linux Switch | `nftables` | `tools/switch-observe.sh` |

## 6. netns による予備確認（ビルド機または VM）

正式な試験は[試験実施手順書](docs/testing/netns-test-procedure.md)を見ながら人が行う。ここのスクリプトは、スイッチ終端の構成が動くかを自動で見るためのもので、出力の IDのうち SM は[スイッチ終端への変更の指示](docs/switch-terminated-macsec-instructions.md)の 5 章、P2・P3 は [Phase 2・3 の指示](docs/phase2-phase3-instructions.md)の 4 章・5 章に対応する（[内容](docs/detailed-design.md#9-試験の実施方法)）。

物理試験の前に、3 役割が組み合わせて動くことを1台で確かめる。名前空間と veth で構成 B を模擬する。物理 NIC とケーブルによる実機試験の代わりにはならない。

```sh
sudo tests/netns-lab.sh                       # make の出力（build/）を使う。結果は logs/netns-<時刻>/results.md
sudo RD_DIST=<dir> tests/netns-lab.sh         # 配布用の tar を <dir> に展開したものを使う
sudo tests/netns-lab.sh --group basic OUT_DIR # 1 つの組だけ（basic / attack / fault / keys / keying / session / cipher）
tests/check-secrets.sh SECRETS_DIR LOG_DIR... # ログ・捕捉・git 履歴への秘密混入確認
```

- 各役割は、`etc/*.conf.example` を設定に使い、NIC 名・アドレス・秘密・ログ先だけを `KEY=VALUE` で上書きして起動する。
- `rd-radius` は `FR_LIBRARY_PATH` に存在しないパスを入れて起動する。`build/rd-radius/lib/` だけからモジュールを読むことを確かめるため。
- 結果は、`sudo` を実行したユーザーの所有になる（0644/0755）。
- 互いに依存しない 7 つの組を、別々の名前空間で同時に動かす（全体で約 1 分半）。
- 試験用の秘密はその場で作り、終了時に削除する。

### 共通処理の単体試験

`src/common/rd_common.c`（設定、秘密ファイル、テンプレート、memfd、ログとディレクトリの権限、経路、ログの書式）と `src/common/rd_eap_session.c`（EAP Session-Id の検査）を、OSS を使わずにホストで確かめる。root 権限は不要で、ループバックだけを使う。

```sh
make -C tests/unit              # 96 項目。失敗した項目は条件・期待値・実測値を出す
make -C tests/unit SANITIZE=1   # ASan・UBSan を有効にする（切り替えるときは先に make -C tests/unit clean）
```

## 7. 結果の記録

[試験仕様書 2.4](docs/testing/test-specification.md#24-証跡と秘密)と[トレーサビリティ表 6 章](docs/testing/traceability.md#6-実行結果の記録の形式)に従う。主な記録項目は次のとおり。

- Git のコミット（配布用の tar を使ったときは `VERSION` と `MANIFEST.sha256`）
- 機器・NIC・ケーブルの対応
- OS とカーネルの版
- 商用 Switch の機種・FW・設定
- ID ごとの判定と観測事実（EAP-TEAP、アテステーション、ポート認可、MKA/SA、実通信を分ける）
- 各役割の事象ログ（`事象 段階=…`）と `decisions.log`。時刻と端末 MAC で同じ接続を突き合わせる

構成 B（Linux Switch）、netns、QEMU 4 台の結果は予備確認として、構成 A（商用 Switch）とは分けて記録する。
