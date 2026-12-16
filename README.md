# rd_lab

RADIUS / IEEE 802.1X / MACsec の最小構成ラボ。複数の物理 Linux 機に役割別の配布物を置き、有線 LAN で試験する。この README は、ビルド、配布、各機での設定・起動・停止の手順を扱う。

- 仕様: [基本設計書](docs/basic-design.md)（構成・配線・外から見た動作）、[詳細設計書](docs/detailed-design.md)（ソース・関数・処理の流れ・配備時のパス）、[テスト仕様書](docs/test-spec.md)（T01〜T13 の操作・観測・判定）、[検査結果](docs/test-results.md)（QEMU 4 台の予備確認）
- システム試験の設計（このブランチの版）: [試験設計書](docs/testing/test-design.md)（目的・要求・脅威・品質特性・技法・既存試験との差分・未解決事項。アテステーションの要求とリスクを含む）、[試験仕様書](docs/testing/test-specification.md)（ケース）、[性能試験計画書](docs/testing/performance-plan.md)（到達時間の計測と基準構成との比較）、[トレーサビリティ表](docs/testing/traceability.md)
- 基準タグ: `baseline-v0.2.3`（`baseline-v0.2.2` の実装のまま、T09 の改変点を Switch の中継点に移した検査と、接続中の SAK 世代交代の検査 T11 を足した版）。`baseline-v0.2.2`（`baseline-v0.2.1` の実装のまま、MACsec の追加検査 T08〜T10 と検査結果を足した版。アテステーション導入の比較基準）も固定のまま残す。`baseline-v0.2.1`（`baseline-v0.2.0` に試験判定用の事象ログと QEMU 4 台の試験・検査結果を足した版。方針は同じ）も固定のまま残す。`baseline-v0.2.0`（Ubuntu 24.04 での役割別ビルド、実機への配布、有線試験手順）は固定のまま残す。前の基本形 `baseline-v0.1.0`（単一機の netns 予備確認まで）は固定のまま残す
- 範囲: T01〜T11（T04〜T07 は性質と限界を確かめる追加試験、T08〜T10 は MACsec の暗号スイート・完全性検証・リプレイ保護、T11 は接続中の SAK 世代交代の追加検査）。範囲外: TEAP、独自鍵配送、アテステーション、VLAN/ACL の動的割り当て
- このブランチ `feature/tpm-attestation`（レビュー前。main へのマージとタグはレビュー後）: `baseline-v0.2.3` から分岐し、初回接続時の**ダミー**アテステーションを足した。認証方式は EAP-TEAP（FreeRADIUS 3.2.11 の制約で外側 TLS は 1.2）で、同じ EAP セッションのトンネル内で、rd-radius に組み込んだ Verifier が nonce を送り、端末のダミー証拠（nonce の写しと試験用の計測値）を照合する。証明書認証とアテステーションの両方が OK のときだけ最終の EAP-Success／Access-Accept を返す。MACsec は従来どおり事前共有 CAK/CKN。TPM・swtpm・Quote・PCR・IMA は使わない（[基本設計書 13 章](docs/basic-design.md#13-初回接続時のダミーアテステーションfeaturetpm-attestation)、[検査結果 8 章](docs/test-results.md#8-t12t13-初回接続時のダミーアテステーションfeaturetpm-attestation)）

## 構成

| 構成 | 機器 | 用途 |
| --- | --- | --- |
| 構成 A | Linux 3 台（端末 A、端末 B、RADIUS）＋商用 Switch（機種未定） | 評価対象（B-C） |
| 構成 B | Linux 4 台（端末 A、端末 B、RADIUS、Linux Switch） | 実機での予備確認（B-L）。商用機の合格には転記しない |

物理配線図と、NIC・接続先・IP の対応表は[基本設計書 3 章](docs/basic-design.md#3-システム構成と物理配線)にある。VM や netns による試験は、ビルド後の予備確認に限って使う（[6 章](#6-netns-による予備確認ビルド機または-vm)）。

| 役割 | 実行ファイル | 組み込む OSS | ソース | 配布先 |
| --- | --- | --- | --- | --- |
| 端末 A/B（同一実行ファイル） | `rd-supplicant` | wpa_supplicant 2.12 | `src/supplicant/` | 端末 A、端末 B |
| RADIUS | `rd-radius` | FreeRADIUS 3.2.11 | `src/radius/` | RADIUS |
| Linux Switch（構成 B のみ） | `rd-switch` | hostapd 2.12.1、libnftables | `src/switch/` | Linux Switch |
| 共有コード・ビルド定義 | — | — | `src/common/` | （各実行ファイルに組み込む） |

各実行ファイルは C の main を持ち、OSS の機能を**同じプロセス内で**呼ぶ。EAP-TLS 1.3（このブランチでは EAP-TEAP と、トンネル内のダミーアテステーション。Verifier は rd-radius に組み込む）、RADIUS、MKA（事前共有 CAK/CKN）、暗号は OSS と OpenSSL が処理し、MACsec のデータ処理は Linux カーネルが行う。別プロセスの wpa_supplicant / hostapd / radiusd は起動せず、wpa_ctrl も外部コマンドも使わない。対話メニューは `rd-supplicant` にだけあり、`rd-radius` と `rd-switch` は非対話で動く。

## 1. ビルド機での作業（Ubuntu 24.04）

### 1.1 ビルド

```sh
sudo apt install build-essential pkg-config patchelf libssl-dev libnl-3-dev \
    libnl-genl-3-dev libnl-route-3-dev libnftables-dev libtalloc-dev
# <dir> に固定版の配布 tar を置く（展開前に SHA-256 を照合する。値は src/common/oss.mk）:
#   wpa_supplicant-2.12.tar.gz  hostapd-2.12.1.tar.gz  freeradius-server-3.2.11.tar.gz
make -C src/supplicant OSS_SOURCES=<dir>   # 端末 A/B 用
make -C src/radius     OSS_SOURCES=<dir>   # RADIUS 用
make -C src/switch     OSS_SOURCES=<dir>   # Linux Switch 用（構成 B のみ）
make OSS_SOURCES=<dir> all                 # 3 つとも（ルートの Makefile は上の 3 つを呼ぶだけ）
```

- 出力は `build/dist/` に置かれる。`build/dist/<役割>/` は展開済みの中身、`build/dist/<役割>-<版>-<arch>.tar.gz` は配布する tar。
- `BUILD=<絶対パス>` で出力先を変えられる。`VERSION=` で配布物の版名を指定できる。既定は `git describe`。
- `make -C src/<役割> clean` でその役割を、`make clean` で `build/` 全体を消す。
- 配布物を作るときに `src/common/mkdist.sh` が次の点を検査する。どれかに当たればビルドは失敗する。
  - ELF の RPATH/RUNPATH が `$ORIGIN` 相対だけであること
  - ビルド機のパス（`build/`、リポジトリ）が残っていないこと
  - 同梱しない共有ライブラリがすべて OS のパッケージで解決できること

### 1.2 配布物の中身

| 配布物 | 中身 | OS 側で入れるもの |
| --- | --- | --- |
| `rd-supplicant-<版>-<arch>.tar.gz` | `bin/rd-supplicant`、`templates/`（auth.conf、kay.conf）、`etc/terminal-{a,b}.conf.example`、`tools/send-frames.py`（試験フレーム送信） | `libssl3t64 libnl-3-200 libnl-genl-3-200 libnl-route-3-200`。カーネルの `macsec` モジュール |
| `rd-radius-<版>-<arch>.tar.gz` | `bin/rd-radius`、`lib/`（同梱の libfreeradius-*.so と rlm_eap、rlm_eap_teap、rlm_linelog、rlm_rd_attest）、`share/freeradius/`（辞書）、`raddb/`、`etc/radius.conf.example`、`etc/attest-registry.conf`（ダミーアテステーションの期待値） | `libssl3t64 libtalloc2 libcrypt1`（一覧は `DEPENDS.txt`） |
| `rd-switch-<版>-<arch>.tar.gz` | `bin/rd-switch`、`templates/`（hostapd.conf、port.nft）、`etc/switch.conf.example`、`tools/switch-observe.sh`（認可状態・カウンタの観測） | `libssl3t64 libnftables1`（と、その依存の libnftnl11 など。一覧は `DEPENDS.txt`）。カーネルの `bridge`、`nf_tables`（bridge ファミリー） |

- どの配布物にも `DEPENDS.txt`、`VERSION`、`MANIFEST.sha256` が入る。
  - `DEPENDS.txt`: 対象 CPU アーキテクチャ、OS、必要なカーネル機能と、ビルド機で `ldd` と `dpkg` から求めたパッケージ一覧。
  - `VERSION`: 配布物の名前・版・arch。
  - `MANIFEST.sha256`: 中身のファイルのチェックサム。
- 配布物は展開先の絶対パスに依存しない。実行ファイルは自分の位置（`/proc/self/exe`）から `<展開先>` を求め、`templates/`、`raddb/`、`lib/`、`share/freeradius/` の既定値に使う。`rd-radius` の RUNPATH は `$ORIGIN/../lib`、同梱ライブラリの RUNPATH は `$ORIGIN`。
- 配布物には秘密を入れない。設定例も秘密を含まない。
- 対象: ビルド機と同じ CPU アーキテクチャ（`<arch>`。`dpkg --print-architecture` の値）と Ubuntu 24.04。他の版の OS は対象外。

### 1.3 証明書と秘密（発行用ホスト。ビルド機と兼ねてよい）

```sh
scripts/pki.sh init            # secrets/ に役割別バンドルを作る（既存なら拒否）。git 管理外
```

| バンドル | 内容 | 配布先 |
| --- | --- | --- |
| `secrets/issuer/` | CA 秘密鍵、CA 証明書 | どこにも配らない（発行用ホストに残す） |
| `secrets/a/`、`secrets/b/` | ca.pem、client.pem/key（CN = A/B）、mka.cak、mka.ckn（A/B 共通） | それぞれ端末 A、端末 B だけ |
| `secrets/radius/` | ca.pem、radius.pem/key（SAN = radius.rd-lab.test）、radius.secret | RADIUS だけ |
| `secrets/switch/` | radius.secret | Linux Switch だけ（構成 A では商用 Switch の RADIUS 設定に手で入力する） |

- 証明書は EC P-256 で、有効期間は `PKI_DAYS`（既定 90 日）。
- CAK は 256 bit、CKN は 128 bit、RADIUS 共有秘密は 128 bit の hex。いずれも乱数で作り、値は表示しない。
- 秘密ファイルが group/world から読めると、各役割は読み込みを拒否する。
- 秘密はディスクに展開しない。OSS へはメモリ上で渡す（memfd または自プロセスの環境変数）。OSS のログは鍵を出さない水準に固定する。

## 2. 配布物と秘密を各機へコピーする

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
- ログは `log_dir`（例 `/var/log/rd_lab`）に出る。各役割は起動時にそのディレクトリを作る（0700）。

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
- このブランチ: Verifier（ダミーアテステーション）の設定は `attest_registry`（省略時は配布物の `etc/attest-registry.conf`。端末名と期待値の組）と `attest_timeout`（nonce 送信から証拠受信までの期限、既定 10 秒）。起動ログに `[verifier] 事象 段階=Verifier 稼働` が出る。`decisions.log` に `authz`（証明書の CN の認可）、`attest`（ダミーの判定 OK/NG と理由）、`attest-timing`（区間の計測）の行が増える。

### 4.2 端末 A / 端末 B（対話メニュー）

```sh
# /etc/rd_lab/rd-supplicant.conf: 端末 A は terminal-a.conf.example、B は terminal-b.conf.example から作る
#   access_if（Switch につないだ NIC）、macsec_addr、bundle（/etc/rd_lab/secrets/a または b）、log_dir
#   このブランチ: attestation=dummy、attest_measurement（試験用の計測値、16 進 64 桁、必須）、
#   attest_fault（試験用の故障注入 none|bad_nonce|no_response）、teap_compat（空または freeradius）
sudo modprobe macsec
sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf
```

```
=== rd-supplicant A (enp1s0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| メニュー | 動作 |
| --- | --- |
| 1) 接続 | アクセス NIC で EAP-TLS を始める。自端末の最終 EAP 成功を確認してから KaY（MKA）を起動する。`auth_timeout` 秒以内に成功しなければ失敗とし、KaY は起動しない |
| 2) 状態 | `state=disconnected / authenticating / authenticated-waiting-mka / sa-ready`、認証、KaY（principal、live peer、key server、送受信 SA）、MACsec ポリシー、MACsec IF を表示する |
| 3) 切断 | EAPOL-Logoff を送り、KaY を止め（MACsec IF と SA を撤去）、認証を止める |
| 4) 再接続 | 3) の後に 1) |
| 0) 終了 | Logoff なしで止めて終了する（Ctrl-C / SIGTERM も同じ） |

### 4.3 Linux Switch（構成 B のみ。非対話）

```sh
# /etc/rd_lab/rd-switch.conf: port_a / port_b（A/B 側アクセス NIC）、radius_if（RADIUS 側 NIC）、
#   nas_addr（radius_if に OS で付けたアドレス）、radius_addr、secret_file、log_dir
sudo ip addr add 192.0.2.2/24 dev <RADIUS側NIC> && sudo ip link set <RADIUS側NIC> up
sudo /opt/rd-switch/bin/rd-switch /etc/rd_lab/rd-switch.conf      # フォアグラウンド
# 停止: Ctrl-C または sudo pkill -TERM -x rd-switch（全ポートを閉じてから終わる）
sudo /opt/rd-switch/tools/switch-observe.sh show                 # 認可状態とカウンタ（要 nftables パッケージ）
```

- 起動時に、ポートを開く前に次を確かめる。満たさなければ起動しない。
  - `port_a`・`port_b`・`radius_if` が存在し、互いに異なること
  - `nas_addr` が `radius_if` に付いていること
  - カーネルの経路表で、RADIUS 宛ての送信元が `nas_addr` になること
- アクセス NIC 2 つをブリッジ（`bridge`、既定 br0）に入れる。転送してよいのは、両ポートとも認可済みのときの MKA と MACsec だけ。認証 EAPOL はそのポートの組み込み hostapd が受け、平文は常に転送しない。
- fail-closed: 起動時は全ポートを閉じる。開いたポートは `lease` 秒（既定 10）のリースで、プロセスが異常終了するとリース切れで閉じる。

### 4.4 商用 Switch（構成 A。機種未定）

製品固有のコマンドは仮定しない。機種選定時に、[基本設計書 10 章](docs/basic-design.md#10-商用-switch-の選定時に確認する項目)の項目（個別認可、MKA と MACsec の透過、RADIUS への到達性、観測手段）が、同じ設定で同時に成り立つことを確かめる。共有秘密は `secrets/switch/radius.secret` の値を、RADIUS の宛先は `listen_addr`:1812 を設定する。

## 5. 実機試験

手順と判定は[テスト仕様書](docs/test-spec.md)に従う。次の順で起動する。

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

物理試験の前に、配布物が組み合わせて動くことを1台で確かめる。名前空間と veth で構成 B を模擬する。物理 NIC とケーブルによる実機試験の代わりにはならない。

```sh
sudo tests/netns-lab.sh                       # build/dist の配布物を使う。logs/netns-<時刻>/results.md
sudo RD_DIST=<dir> tests/netns-lab.sh         # tar を別の場所に展開した配布物を使う
tests/check-secrets.sh SECRETS_DIR LOG_DIR... # ログ・捕捉・git 履歴への秘密混入確認
```

- 各役割は、配布物の `etc/*.conf.example` を設定に使い、NIC 名・アドレス・秘密・ログ先だけを `KEY=VALUE` で上書きして起動する。
- `rd-radius` は `FR_LIBRARY_PATH` に存在しないパスを入れて起動する。配布物の `lib/` だけからモジュールを読むことを確かめるため。
- 試験用の秘密はその場で作り、終了時に削除する。

### 共通処理の単体試験

`src/common/rd_common.c`（設定、秘密ファイル、テンプレート、memfd、ディレクトリ、経路、ログの書式、単調時計）と `src/common/rd_attest_tlv.c`（RDATTEST の TLV の符号化と探索。境界と不正な長さを含む）を、OSS を使わずにホストで確かめる。root 権限は不要で、ループバックだけを使う。

```sh
make -C tests/unit              # rd_common 86 項目、rd_attest_tlv 37 項目。失敗した項目は条件・期待値・実測値を出す
make -C tests/unit SANITIZE=1   # ASan・UBSan を有効にする
```

### QEMU 4 台による予備確認

独立した仮想機 4 台（端末 A・B、Linux Switch、RADIUS）に配布物を展開し、T01〜T11 を行う。手順は [tests/qemu4/README.md](tests/qemu4/README.md)、結果は[検査結果](docs/test-results.md)。物理 NIC・ケーブル・商用 Switch の試験の代わりにはならない。

## 7. 結果の記録

[テスト仕様書の「結果の記録」](docs/test-spec.md#結果の記録)に従う。主な記録項目は次のとおり。

- 配布物の `VERSION` と `MANIFEST.sha256`
- 機器・NIC・ケーブルの対応
- OS とカーネルの版
- 商用 Switch の機種・FW・設定
- ID ごとの判定と観測事実（EAP-TLS、ポート認可、MKA/SA、実通信を分ける）
- 各役割の事象ログ（`事象 段階=…`）と `decisions.log`。時刻と端末 MAC で同じ接続を突き合わせる

構成 B（Linux Switch）、netns、QEMU 4 台の結果は予備確認として、構成 A（商用 Switch）とは分けて記録する。
