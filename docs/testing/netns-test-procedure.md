# 名前空間（netns）環境での試験実施手順書

[試験仕様書](test-specification.md)の 32 件を、Ubuntu 24.04 の 1 台の中に作るネットワーク名前空間で、**人が手で**実施するための手順書。作業者がコマンドを打ち、出力を見て、どの機器のどの機能が働いたかを自分で確かめられるように書く。

- 対象: main（製品コードは `513e7b6`）。`rd-radius`、`rd-switch`、`rd-supplicant`
- 目的・合格基準・不合格時と観測不足時の判断は[試験仕様書](test-specification.md)、障害検知の仕組みは[試験設計書](test-design.md)、性能の測定の定義は[性能試験計画書](performance-plan.md)にある。ここには操作だけを書く
- **「予行」は、手順とコマンドが動くことの確認で、試験の判定（PASS）ではない**。32 件はどれも正式には NOT_RUN

## 目次

1. [試験項目の一覧と読み方](#1-試験項目の一覧と読み方)
2. [環境の作成](#2-環境の作成)
3. [共通の操作と判定の規則](#3-共通の操作と判定の規則)
4. [機能（TC-FUN）](#4-機能tc-fun)
5. [セキュリティ（TC-SEC）](#5-セキュリティtc-sec)
6. [信頼性（TC-REL）](#6-信頼性tc-rel)
7. [性能（TC-PRF）](#7-性能tc-prf)
8. [補助スクリプト](#8-補助スクリプト)
9. [予行で分かったこと](#9-予行で分かったこと)
10. [環境の片付け](#10-環境の片付け)

## 1. 試験項目の一覧と読み方

「名前空間」が「一部」の項目は、一部の条件が実機でしかできないか、値を実機の値として使えない。日付は 2026 年。

| ID | 名前 | 名前空間 | 手順の予行 |
| --- | --- | --- | --- |
| [TC-FUN-001](#tc-fun-001-正常開通) | 正常開通 | 可 | 済（12-18） |
| [TC-FUN-002](#tc-fun-002-ポート単位の独立した認可) | ポート単位の独立した認可 | 可 | 済（12-18） |
| [TC-FUN-003](#tc-fun-003-切断と再接続) | 切断と再接続 | 可 | 済（12-18） |
| [TC-FUN-004](#tc-fun-004-接続中の-sak-更新) | 接続中の SAK 更新 | 可 | 済（12-18） |
| [TC-FUN-005](#tc-fun-005-端末の状態遷移の網羅) | 端末の状態遷移の網羅 | 可 | 主な遷移（12-18） |
| [TC-SEC-001](#tc-sec-001-未認可ポートの遮断) | 未認可ポートの遮断 | 可 | 済（12-18） |
| [TC-SEC-002](#tc-sec-002-認可後の平文迂回の禁止) | 認可後の平文迂回の禁止 | 可 | 済（12-18） |
| [TC-SEC-003](#tc-sec-003-切断後の遮断) | 切断後の遮断 | 可 | 済（12-18） |
| [TC-SEC-004](#tc-sec-004-端末証明書の検証) | 端末証明書の検証 | 可 | 済（12-18） |
| [TC-SEC-005](#tc-sec-005-認可規則によるなりすましの拒否) | 認可規則によるなりすましの拒否 | 可 | 済（12-18） |
| [TC-SEC-006](#tc-sec-006-サーバー認証) | サーバー認証 | 可 | 済（12-18） |
| [TC-SEC-007](#tc-sec-007-tls-版の下限) | TLS 版の下限 | 可 | 済（12-18） |
| [TC-SEC-008](#tc-sec-008-mka-の鍵の不一致) | MKA の鍵の不一致 | 可 | 済（12-18） |
| [TC-SEC-009](#tc-sec-009-回線上の機密性) | 回線上の機密性 | 可 | 済（12-18） |
| [TC-SEC-010](#tc-sec-010-改変フレームの破棄) | 改変フレームの破棄 | 可 | 済（12-18） |
| [TC-SEC-011](#tc-sec-011-再提示フレームの破棄) | 再提示フレームの破棄 | 可 | 済（12-18） |
| [TC-SEC-012](#tc-sec-012-退役未知の-sa-フレームの破棄) | 退役・未知の SA フレームの破棄 | 可 | 済（12-18） |
| [TC-SEC-013](#tc-sec-013-radius-要求の保護) | RADIUS 要求の保護 | 可 | 済（12-18） |
| [TC-SEC-014](#tc-sec-014-タグ付き別種別のフレームによる迂回) | タグ付き・別種別のフレームによる迂回 | 可 | 済（12-18） |
| [TC-SEC-015](#tc-sec-015-認可済みポートへの便乗) | 認可済みポートへの便乗 | 可 | 済（12-18） |
| [TC-SEC-016](#tc-sec-016-正規の資格情報を持つ改変端末) | 正規の資格情報を持つ改変端末 | 一部 | ST-03・04 だけ（12-18） |
| [TC-REL-001](#tc-rel-001-radius-停止時の新規認証と既存通信) | RADIUS 停止時の新規認証と既存通信 | 可 | R1〜R7（12-18・19）。60・300 秒の観測は未実施 |
| [TC-REL-002](#tc-rel-002-radius-復旧後の復帰) | RADIUS 復旧後の復帰 | 可 | 3 回だけ（12-18）。(c) は未実施 |
| [TC-REL-003](#tc-rel-003-switch-の停止異常終了再起動) | Switch の停止・異常終了・再起動 | 可 | S1〜S3・S5〜S7（12-18・19） |
| [TC-REL-004](#tc-rel-004-端末の異常終了とリンク断) | 端末の異常終了とリンク断 | 一部 | E1〜E7（12-18・19）。60・300 秒の観測は未実施 |
| [TC-REL-005](#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | MKA の対向喪失と鍵更新中の MKA の欠落 | 可 | K0〜K7（12-18・19） |
| [TC-REL-006](#tc-rel-006-繰り返しの接続切断鍵更新) | 繰り返しの接続・切断・鍵更新 | 可 | 数回だけ（12-18） |
| [TC-PRF-001](#tc-prf-001-開通時間と区間の内訳) | 開通時間と区間の内訳 | 一部 | 数回だけ（12-18） |
| [TC-PRF-002](#tc-prf-002-認可の反映解除と再接続) | 認可の反映・解除と再接続 | 一部 | 3 回だけ（12-18） |
| [TC-PRF-003](#tc-prf-003-鍵更新の時間と通信断) | 鍵更新の時間と通信断 | 一部 | 数回だけ（12-18） |
| [TC-PRF-004](#tc-prf-004-障害からの復旧時間) | 障害からの復旧時間 | 一部 | F4 は 3 回、ほかは 1 回ずつ（12-19） |
| [TC-PRF-005](#tc-prf-005-macsec-の有無による通信性能) | MACsec の有無による通信性能 | 一部 | 短い時間で 1〜2 回（12-18） |

### 1.1 手順の読み方

- **開始状態** P0・P1・P1x・P2 は[仕様書 2.1](test-specification.md#21-開始状態)。P2 が基準状態（両端 `sa-ready`、3.2）。前の項目が終わった状態をそのまま使ってよいが、書いてある状態であることを最初に確かめる
- **〔T5・rd-sw〕** は、打つターミナルと名前空間。`$NS` などの接頭辞が名前空間を指定する。1 つのブロックに T5 と T6 の両方があるときは、行末の `# T5` に従う。「操作 1、2…」の順に行う
- **I=** は証跡の場所の名前（3.4）。変数（`S=`、`X=` など）は、使うターミナルごとに入れる
- `| tee ファイル` が、出力の保存先。**判定** の行に、仕様書の合格基準の番号と、見るファイルを書く
- 捕捉は「操作する前に始め、操作の後に 2 秒待って止める」。開始と終了の時刻は pcap の中に残る

## 2. 環境の作成

### 2.1 構成

```text
 rd-a（端末A）                rd-sw（Switch）                 rd-b（端末B）
  macsec0 198.18.30.11                                        macsec0 198.18.30.12
  access0 198.18.40.11 ===== lan-a [br0 + nftables] lan-b ===== access0 198.18.40.12
  02:00:00:00:00:0a                ctl-sw 192.0.2.2             02:00:00:00:00:0b
                                     |
                                   ctl-r 192.0.2.1
                                  rd-r（RADIUS）
```

- `access0` は物理 NIC の役、`lan-a`・`lan-b` は Switch のポート A・B の役をする。`br0` は `rd-switch` が、`macsec0` は `rd-supplicant` が作る
- `198.18.40.x` は平文の確認用、`198.18.30.x` は MACsec 経由の保護通信用

### 2.2 必要なもの

root で行う。隔離した試験機を使う。名前空間の中だけで通信するので、外のネットワークには試験フレームが出ない。

```bash
sudo apt-get install -y iproute2 nftables tcpdump tshark iperf3 iputils-ping python3 binutils openssl ethtool wpasupplicant tmux
```

ビルドは README の手順で行い、`build/dist/rd-radius`、`rd-switch`、`rd-supplicant` ができていること。

### 2.3 配置（初回だけ）

リポジトリの一番上で、`sudo -i` した root のシェルから行う（`cd <リポジトリ>` を先に行う）。

```bash
for r in radius switch supplicant; do rm -rf /opt/rd-$r; cp -r build/dist/rd-$r /opt/; done
chown -R root:root /opt/rd-radius /opt/rd-switch /opt/rd-supplicant
umask 077
mkdir -p /etc/rd_lab /var/log/rd_lab/evidence
scripts/pki.sh init /etc/rd_lab/secrets                      # CA・証明書・CAK などを作る（値は表示されない）
tests/netns/mkvariants.sh /etc/rd_lab/secrets /etc/rd_lab/variants   # 試験用の不正な証明書と鍵
cp /opt/rd-radius/etc/radius.conf.example /etc/rd_lab/radius.conf
cp /opt/rd-switch/etc/switch.conf.example /etc/rd_lab/switch.conf
cp /opt/rd-supplicant/etc/terminal-a.conf.example /etc/rd_lab/terminal-a.conf
cp /opt/rd-supplicant/etc/terminal-b.conf.example /etc/rd_lab/terminal-b.conf
sed -i 's/^listen_if=.*/listen_if=ctl-r/' /etc/rd_lab/radius.conf
sed -i -e 's/^port_a=.*/port_a=lan-a/' -e 's/^port_b=.*/port_b=lan-b/' -e 's/^radius_if=.*/radius_if=ctl-sw/' /etc/rd_lab/switch.conf
sed -i 's/^access_if=.*/access_if=access0/' /etc/rd_lab/terminal-a.conf /etc/rd_lab/terminal-b.conf
```

### 2.4 名前空間と配線（OS を起動するたび）

```bash
modprobe macsec
for n in rd-a rd-b rd-sw rd-r; do ip netns add $n; ip -n $n link set lo up; done
# ケーブル 1（A—Switch）、ケーブル 2（B—Switch）、ケーブル 3（Switch—RADIUS）
ip link add access0 netns rd-a address 02:00:00:00:00:0a type veth peer name lan-a netns rd-sw
ip link add access0 netns rd-b address 02:00:00:00:00:0b type veth peer name lan-b netns rd-sw
ip link add ctl-sw netns rd-sw type veth peer name ctl-r netns rd-r
ip -n rd-a link set access0 up;  ip -n rd-b link set access0 up
ip -n rd-sw link set lan-a up;   ip -n rd-sw link set lan-b up
ip -n rd-sw link set ctl-sw up;  ip -n rd-r link set ctl-r up
ip -n rd-sw addr add 192.0.2.2/24 dev ctl-sw
ip -n rd-r  addr add 192.0.2.1/24 dev ctl-r
ip -n rd-a  addr add 198.18.40.11/24 dev access0
ip -n rd-b  addr add 198.18.40.12/24 dev access0
ip netns exec rd-sw ping -c 1 192.0.2.1        # 「1 received」なら Switch と RADIUS がつながった
```

### 2.5 ターミナルの割り当て

6 つ開く。どれも最初に `sudo -i` し、`source <リポジトリ>/tests/netns/env.sh` を実行する（`$NA` などの変数が入る。[8 章](#8-補助スクリプト)）。

| ターミナル | 役割 | 名前空間 | 使い方 |
| --- | --- | --- | --- |
| 1 | 端末 A | rd-a | `rd-supplicant` のメニューを操作する |
| 2 | 端末 B | rd-b | 同上 |
| 3 | Switch | rd-sw | `rd-switch` を動かしたままにする |
| 4 | RADIUS | rd-r | `rd-radius` を動かしたままにする |
| 5 | 捕捉・観測 | 主に rd-sw | `tcpdump`、カウンタ、状態の表示 |
| 6 | 通信・注入 | rd-a / rd-b | `ping`、試験フレームの送信、障害の注入 |

コマンドの先頭の `$NA`・`$NB`・`$NS`・`$NR` が、どの名前空間で動かすかを表す（例: `$NA ping …` は端末 A の中の ping）。「T1」は「ターミナル 1」の略。

## 3. 共通の操作と判定の規則

### 3.1 役割の起動

上から順に行い、右の行が出てから次へ進む。

| ターミナル | コマンド | 待つ行 |
| --- | --- | --- |
| 4 | `$NR env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf` | `Ready to process requests` |
| 3 | `$NS /opt/rd-switch/bin/rd-switch $CONF/switch.conf` | `ready: embedded hostapd …` |
| 1 | `$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf` | メニュー（`state=disconnected`） |
| 2 | `$NB /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-b.conf` | 同上 |

`FR_LIBRARY_PATH=/nonexistent` は、OS に入っている FreeRADIUS の部品を読まず、配布物の部品だけで動くことを保証するため。T1・T2 は数字と Enter で操作する（1 接続、2 状態、3 切断、4 再接続、0 終了）。

### 3.2 基準状態を作る（両端 `sa-ready`）

1. T2 で `1`、続けて T1 で `1`
2. 10〜20 秒待ち、T1・T2 で `2`。両方が次のようになればよい

```text
status: state=sa-ready
  auth: wpa_state=COMPLETED eap_success_event=yes eapol_failed=no method=TLS port=Authorized
  kay: running principal=yes live_peers=1 key_server=yes tx_sa_on=1 rx_sa_on=1
  kay policy: protect=on encrypt=on validate=strict replay=on window=0
  macsec_if=macsec0
```

3. T6: `$NA ping -c 3 -I macsec0 $B_SEC` と `$NB ping -c 3 -I macsec0 $A_SEC` が `3 received`

60 秒待っても `sa-ready` にならなければ T1 で `4`。3 回までとし、何回目で成功したかを記録する。`key_server=yes` の側が鍵サーバー（予行では常に A）。

### 3.3 全ポートを閉じた状態を作る

T1・T2 で `3`（切断）。**先に `0`（終了）を押さない**。`0` は切断を Switch に知らせない（EAPOL-Logoff を送らない）ので、ポートが開いたまま残る。T5 で確かめる。

```bash
$NS nft list set bridge rd_lab auth_ports      # 「elements」の行がなければ全ポートが閉
```

開いたままのときは、その端末で `1`→接続後に `3`、または T3 の `rd-switch` を Ctrl-C で止めて起動し直す。

### 3.4 証跡の置き場所

試験ごとに、**T5 と T6 の両方で**次を行う（`I=` の値は各項目の最初にある。やり直しは `I=TC-FUN-001-r2` のように変え、前の結果を消さない）。

```bash
I=TC-FUN-001; E=$EV/$I; mkdir -p $E; cd $E; date -u +%FT%TZ | tee -a start.txt
```

- T5・T6 のコマンドの出力は、末尾に `| tee <ファイル名>` を付けて残す
- T1〜T4 の画面は、自動で `/var/log/rd_lab/` に残る（`supplicant-A-*.log`、OSS の詳細は `supplicant-A-wpa-*.log`、`switch-*.log`、`radius-*.log`）。RADIUS の判定は `/run/rd_lab/radius/decisions.log`
- 試験の終わりに T5 で集める

```bash
cp -p $(ls -t /var/log/rd_lab/supplicant-A-2*.log | head -1) $(ls -t /var/log/rd_lab/supplicant-B-2*.log | head -1) \
      $(ls -t /var/log/rd_lab/switch-*.log | head -1) $(ls -t /var/log/rd_lab/radius-*.log | head -1) \
      /run/rd_lab/radius/decisions.log $E/
cat /opt/rd-*/VERSION > $E/versions.txt; uname -r >> $E/versions.txt; ip -V >> $E/versions.txt
bash $RD/tests/check-secrets.sh $CONF/secrets $E      # 「no … found」なら秘密の値は入っていない
```

証跡（とくに pcap）はコミットしない。秘密鍵・CAK・共有秘密の値を記録に書かない。`ip macsec show` の `key` は鍵の識別子で、鍵の値ではない。

### 3.5 捕捉の始め方と止め方

```bash
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &      # 始める（「listening on」を待ってから操作する）
sleep 2; kill $(jobs -p); wait                  # 止める（T5 で始めた捕捉を全部止める）
```

止める前の `sleep 2` は省かない。送った直後に止めると、最後の 1 秒ほどのフレームが pcap に書かれず、「届かなかった」と見誤る。止めたときの表示が `0 packets captured` なのに `received by filter` が 1 以上なら、書かれていないので、その回はやり直す。

| 見たいもの | tcpdump のフィルタ |
| --- | --- |
| 認証の EAPOL | `ether proto 0x888e and ether[15] != 5` |
| MKA（MKPDU） | `ether proto 0x888e and ether[15] = 5` |
| 切断の通知（Logoff） | `ether proto 0x888e and ether[15] = 2` |
| MACsec | `ether proto 0x88e5` |
| 平文の試験フレーム | `ether proto 0x88b5` |
| RADIUS | `udp port 1812`（`ctl-sw` で捕捉） |

`lan-a`・`lan-b` の捕捉には、入る方向と出る方向の両方が写る。**`lan-b` で送信元が A のフレーム = Switch が B へ中継したもの**。

### 3.6 Switch のカウンタ

```bash
$NS bash $OBS show             # いまの値
$NS bash $OBS snap s0          # 値を s0 に保存する
$NS bash $OBS diff s0          # s0 からの増分
```

```text
port     class        in      out
a        macsec       10        0      ← ポート A に 10 個入り、ポート A からは 0 個出た
b        macsec        0        0      ← ポート B から 0 個出た（A→B は遮断された）
```

A→B を見るときは「a の in」と「b の out」、B→A は「b の in」と「a の out」を見る。`plain` は、EAPOL・MKA・MACsec 以外の全部（タグ付きフレームも含む）。OS が自発的に出すフレームも数えるので、注入した数より 1〜2 多いことがある。

### 3.7 遮断確認の 1 セット

[TC-SEC-001](#tc-sec-001-未認可ポートの遮断)・[003](#tc-sec-003-切断後の遮断) で使う。いまの状態で、A→B と B→A の両方に `macsec`・`mka`・`plain` を 10 個ずつ送り、平文の ping を試す。`S=` に状態の名前を付ける。

T5（受信側の捕捉を始める）:

```bash
S=both-closed
$NB tcpdump -U -n -i access0 -Q in -w $S-b-in.pcap &
$NA tcpdump -U -n -i access0 -Q in -w $S-a-in.pcap &
sleep 1; $NS bash $OBS snap $S.snap
```

T6（送る）:

```bash
$NA python3 $SF access0 $B_MAC macsec 10;  $NB python3 $SF access0 $A_MAC macsec 10
$NA python3 $SF access0 $PAE_MAC mka 10;   $NB python3 $SF access0 $PAE_MAC mka 10
$NA python3 $SF access0 $B_MAC plain 10;   $NB python3 $SF access0 $A_MAC plain 10
$NA ping -c 3 -W 1 -I access0 $B_PLAIN;    $NB ping -c 3 -W 1 -I access0 $A_PLAIN
```

T5（止めて見る）:

```bash
$NS bash $OBS diff $S.snap | tee $S-diff.txt
sleep 2; kill $(jobs -p); wait
grep -a -o 'RDLAB-PROBE[a-z-]*' $S-b-in.pcap $S-a-in.pcap | sort | uniq -c      # 何も出なければ、相手に届いていない
```

### 3.8 判定の規則

| 判定 | 使う場面 |
| --- | --- |
| PASS | [仕様書](test-specification.md)に書いてある合格基準を全部満たした |
| FAIL | 1 つでも満たさない |
| INCONCLUSIVE | 証拠が足りない（入力が 0 だった、捕捉に失敗した、対照が通らなかった） |
| BLOCKED | 環境がなくてできない |
| NOT_RUN | まだ行っていない |
| CHARACTERIZED | 合格の線がなく、値や動作を記録した。PASS ではない |

- **遮断の判定**: 入力 ≥1 で出力 0 なら PASS、出力 ≥1 なら FAIL、入力 0 なら INCONCLUSIVE
- **観測点の証明**: 「出力 0」を根拠にするときは、同じ試験の中で、許可された通信の出力が ≥1 になることも見る（例: 基準状態の MACsec ping で b の macsec out が増える）
- **対照**: 拒否の試験では、正規の条件で通ることも同じ試験の中で確かめる
- ping が通らないことだけで「Switch が遮断した」としない。カウンタを見る

### 3.9 変種での拒否確認の 1 セット

[TC-SEC-004](#tc-sec-004-端末証明書の検証)〜[007](#tc-sec-007-tls-版の下限) で使う。不正な資格情報の端末 A が拒否されることを見る共通の操作。`V=` に変種の名前、`ARGS=` に各項目の表の引数を入れる。前もって、T2 で B を接続しておき（対照。ポート B は開いている）、T1 の A は `3`→`0` で終了しておく。

T5:

```bash
V=c1
$NA tcpdump -U -n -i access0 -w $V-a.pcap &
$NS bash $OBS snap $V.snap
wc -l < /run/rd_lab/radius/decisions.log | tee $V-lines.txt
$NS sh $T/auth-watch.sh 45 | tee $V-ports.txt        # すぐ次の T1 の操作をする。45 秒で終わる
```

T1:

```bash
ARGS="bundle=$CONF/variants/c1"
$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf $ARGS     # メニューが出たら 1
```

T6（`1` を押して 15 秒後）: `$NA python3 $SF access0 $B_MAC macsec 10; $NA python3 $SF access0 $B_MAC plain 10`

T5（45 秒たったら）:

```bash
$NS bash $OBS diff $V.snap | tee $V-diff.txt
tail -n +$(( $(cat $V-lines.txt) + 1 )) /run/rd_lab/radius/decisions.log | tee $V-decisions.txt
sleep 2; kill $(jobs -p); wait
tcpdump -n -r $V-a.pcap "ether src $A_MAC and ether proto 0x888e and ether[15] = 5" | wc -l    # A が出した MKA の数
```

予行での出力（C1）:

```text
10:26:28.817 [lan-b]
観測 155 回。一度でも開いたポート: lan-b                          ← lan-a が出ないこと
… reject user=A nas=lan-a … 結果=拒否 理由=eap_tls: (TLS) OpenSSL says error 20 : unable to get local issuer certificate …
a        macsec       10        0
b        macsec        0        0                                   ← B へ出ていない
0                                                                   ← A は MKA を送っていない
```

T1 には 30 秒後に `結果=タイムアウト 理由=30 秒以内に成功せず、MKA は開始しない` と `state: authenticating -> disconnected` が出る。終わったら T1 で `0`。

### 3.10 試験後の復旧（共通）

1. T5・T6: `kill $(jobs -p) 2>/dev/null; wait`
2. 試験用の nft テーブルが残っていないこと: `$NS nft list tables` が `table bridge rd_lab` の 1 行だけ
3. T1・T2 で `3`→`0`。`$NA ip link show type macsec` と `$NB ip link show type macsec` が空
4. 正規の設定で 3.1 のとおり起動し、3.2 の基準状態に戻ることを確かめる
5. 続けて別の試験をするときは、3.3 で全ポートを閉じてから始める

### 3.11 困ったとき

| 症状 | 原因と対処 |
| --- | --- |
| 端末を異常終了させた後、何度接続しても `authenticated-waiting-mka` のまま | `macsec0` の残骸が原因（[9 章](#9-予行で分かったこと)）。端末を `0` で終了し、`$NA ip link del macsec0` の後に起動し直す |
| ポートが開いたまま残る | `0` や Ctrl-C で終わらせた。3.3 を行う |
| 認証がタイムアウトする | T4 が `Ready to process requests` か、`$NS ping -c 1 192.0.2.1` が通るか。RADIUS を戻した直後の 1 回目は失敗することがある。もう一度 `1` |
| Switch を起動し直した後、通信が戻らない | 端末は自動で再認証しない。両端で `4` |
| `connect: already started` | もう接続している。`2` で状態を見る |

### 3.12 実機で行うときの読み替え

手順のコマンドは、次の読み替えで物理 Linux PC 4 台でも使える。商用 Switch では、Switch のコマンドを製品の観測手段に読み替える（[試験設計書 12 章](test-design.md#12-名前空間と実機の違い)の差に注意する）。

| この文書 | 実機 |
| --- | --- |
| `$NA`・`$NB`・`$NS`・`$NR` | 付けずに、その役割の機体で実行する（`NA= NB= NS= NR=` と空にすればそのまま使える） |
| `access0`、`lan-a`・`lan-b`、`ctl-sw`・`ctl-r` | `ip -br link` で調べた物理 NIC の名前。各 `.conf` も直す |
| `ip link set … down` | ケーブルを抜く |
| `$A_MAC`・`$B_MAC` | `cat /sys/class/net/<NIC>/address` の値 |
| `/etc/rd_lab/secrets` | 役割ごとの分だけを各機体に置く（A に `a/`、B に `b/`、RADIUS に `radius/`、Switch に `switch/`） |
| 時刻の比較 | 全機体で `chronyc tracking` を記録し、ずれを見込む |

### 3.13 障害観測の 1 セット

TC-REL-001〜005 と TC-PRF-004 で使う。**障害の発生前・発生中・検知後・復旧後**を、全部の機器について 1 つの時刻の軸で残す。ある機器が気付いても、ほかの機器が気付いたとは限らないので、機器ごとに別の列で見る。

**1. 観測を始める**〔T5〕`X` は条件の名前、`D` は観測の秒数。P2 から始める

```bash
X=k2; D=60
for p in lan-a lan-b ctl-sw; do f=$X-$p.pcap; [ $p = ctl-sw ] && f=$X-radius.pcap; $NS timeout $D tcpdump -U -n -i $p -w $f & done
$NA ping -D -n -i 0.1 -w $D -I macsec0 $B_SEC > $X-ab.txt &
$NB ping -D -n -i 0.1 -w $D -I macsec0 $A_SEC > $X-ba.txt &
python3 $T/state_watch.py $D --csv $X-watch.csv --counters $X-counters.csv | tee $X-watch.txt
```

`state_watch.py` は、0.2 秒ごとに全機器の状態を読み、**変わったときだけ**表示する（読むだけで、何も変えない）。

| 項目 | 読む元 | 何が分かるか |
| --- | --- | --- |
| `A link`・`B link` | 端末の `access0` の UP と搬送波 | リンク断か、リンク UP のままの障害か |
| `A process`・`A state` | `/proc`、端末のログの `state:` | プロセスの生死（`T` は停止中）、端末が自分をどう見ているか |
| `A macsec0`・`A sa`・`A tx_an` | `ip macsec show` | MACsec IF と送受信 SA・AN。プロセスが死んでもカーネルに残ることがある |
| `switch link_a`・`link_b`・`link_radius` | Switch の IF | Switch 側から見たリンク |
| `switch auth_ports` | nft の集合（認可リース） | ポートの許可。**端末の状態とは独立** |
| `radius decisions` | `decisions.log` の行数 | RADIUS が判定をしたか |

**2. 障害を起こして、解く**〔T6〕時刻を必ず残す。各項目の表のコマンドの前後に入れる

```bash
X=k2
mark() { echo "$(date +%s.%3N) $1" | tee -a $X-marks.txt; }
# mark fault; <起こすコマンド>      … 決めた秒数待つ …      <解くコマンド>; mark clear
```

起こすのは、T5 で観測を始めて 3 秒以上たってから。

**3. 終わったら計算する**〔T5〕

```bash
wait
python3 $T/fault_times.py $X-watch.csv $X-marks.txt --ping ab=$X-ab.txt --ping ba=$X-ba.txt | tee $X-times.txt
python3 $T/mka_pcap.py $X-lan-a.pcap --src $A_MAC > $X-mka-a.txt         # A が送った MKPDU
python3 $T/mka_pcap.py $X-lan-b.pcap --src $B_MAC > $X-mka-b.txt         # B が送った MKPDU
tail -qn 3 $X-mka-a.txt $X-mka-b.txt
for p in lan-a lan-b; do echo "== $p"; python3 $MF tci $X-$p.pcap RDLAB; done | tee $X-tci.txt      # E=1 C=1 だけであること
{ tcpdump -n -e -r $X-lan-b.pcap "ether src $A_MAC and not ether proto 0x88e5 and not ether proto 0x888e"
  tcpdump -n -e -r $X-lan-a.pcap "ether src $B_MAC and not ether proto 0x88e5 and not ether proto 0x888e"; } 2>/dev/null | tee $X-plain-relay.txt | wc -l   # 中継された平文。0
```

出力の読み方（TC-REL-005 の K5 の予行。A→B の MKPDU だけを落とした。一部）:

```text
04:34:37.455 B      state: sa-ready -> authenticated-waiting-mka            ← 受け取れない B が先に気付く
04:34:37.455 B      sa: RX0:on:a305b2aa..01000000 TX0:on:a305b2aa..01000000 -> なし
04:34:42.863 A      state: sa-ready -> authenticated-waiting-mka            ← 送れている A は約 5 秒遅れる
（switch auth_ports と link の行は出ない）                                    ← Switch は気付かず、ポートは開いたまま
04:34:54.680 B      sa: なし -> RX1:on:a305b2aa..02000000 TX1:on:a305b2aa..02000000   ← 解除の後、新しい AN で復活
```

```text
  発生→A_state離脱: 10.6
  発生→B_state離脱: 5.2
  発生→ポートA閉: 変化なし
  解除→RADIUS判定: 変化なし          ← 再認証は起きていない
  解除→A_sa-ready: 2.6
  解除→ab最初の応答: 2.3
```

`fault_times.py` の「発生→」は検知と遮断、「解除→」は復旧の時間。**`変化なし` は、失敗ではなく「その機器は気付かなかった」という結果**である。分解能は 0.2 秒（ping は 0.1 秒）。

**4. 後始末**〔T6〕次の条件の前に必ず行う

```bash
$NS nft list tables; $NR nft list tables                        # bridge rd_lab だけ。rdlab_fault が残っていたら nft delete table
$NR tc qdisc show dev ctl-r | grep netem; $NS ip -br link       # netem がないこと。lan-a・lan-b・br0・ctl-sw が UP
ps -eo stat,args | grep '[r]d-' | grep '^T'                     # 止まったままのプロセスがないこと
```

3.2 の P2 に戻ったことを確かめ、30 秒以上あけてから次の条件に進む。

**観測できないとき**: フレームが pcap にない場合は、まず「送っていない」のか「捕捉の誤り」かを分ける。(1) `$NS bash $OBS show` の該当する種別の `in` が増えていれば、フレームは来ている（捕捉の誤り。フィルタと IF を見直す）。(2) `in` も増えないなら、端末の OSS ログとプロセスの状態を見る（送っていない）。(3) lan-a にあって lan-b になければ、Switch で止まっている。

### 3.14 近隣エントリを固定する

鍵の更新やフレームの再送の前後に、余計な ARP を混ぜないために行う。終わったら必ず消す。

```bash
$NA ip neigh replace $B_SEC lladdr $B_MAC dev macsec0 nud permanent
$NB ip neigh replace $A_SEC lladdr $A_MAC dev macsec0 nud permanent
# 終わったら
$NA ip neigh del $B_SEC dev macsec0; $NB ip neigh del $A_SEC dev macsec0
```

## 4. 機能（TC-FUN）

### TC-FUN-001 正常開通

開始状態: **P0**。`I=TC-FUN-001`（3.4）。サブケース: (a) B が先、(b) ほぼ同時。

| 観測点 | 通信とフィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a（A の入口） | `ether proto 0x888e or ether proto 0x88e5` | 操作 1 から操作 4 まで（約 90 秒） | `a-lan-a.pcap` |
| lan-b（B 側） | 同上 | 同上 | `a-lan-b.pcap` |
| ctl-sw（RADIUS） | `udp port 1812` | 同上 | `a-radius.pcap` |

**操作 1**〔T5・rd-sw〕捕捉とポートの監視を始める。確認する機能: なし（準備）

```bash
S=a       # サブケース (b) では S=b
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $S-$p.pcap 'ether proto 0x888e or ether proto 0x88e5' & done
$NS tcpdump -U -n -i ctl-sw -w $S-radius.pcap 'udp port 1812' &
sleep 1; $NS sh $T/auth-watch.sh 80 0.1 | tee $S-ports.txt
```

**操作 2**〔T2・T1〕すぐに接続する。確認する機能: EAP-TLS、認可、MKA
- (a): T2 で `1`。`authenticated-waiting-mka` が出たら T1 で `1`。(b): T1 で `1`、1 秒以内に T2 で `1`
- 見るところ: T1・T2 の `段階=EAP-TLS … 結果=成功` → `段階=MKA … 結果=開始` → `state: authenticated-waiting-mka -> sa-ready` の順
- 期待: 後の操作から 60 秒以内に両端 `sa-ready`。`1`・`2` の表示は端末のログに残る

**操作 3**〔T5・T6〕SA と双方向の通信を見る。確認する機能: 送受信 SA、MACsec 通信

```bash
$NA ip macsec show | tee $S-a-macsec.txt;  $NB ip macsec show | tee $S-b-macsec.txt     # T5
$NS bash $OBS snap $S.snap                                                               # T5
$NA ping -c 5 -I macsec0 $B_SEC | tee $S-ping-ab.txt;  $NB ping -c 5 -I macsec0 $A_SEC | tee $S-ping-ba.txt   # T6
$NS bash $OBS diff $S.snap | tee $S-diff.txt;  tail -4 /run/rd_lab/radius/decisions.log | tee $S-decisions.txt # T5
```

- 見るところ: `TXSC` と `RXSC` の `state on` と `key`。期待: A の TX と B の RX の `key`（KI）が同じ。ping は `5 received`。`b macsec` の out ≥1

**操作 4**〔T5〕捕捉を止めて、MKPDU の中身を読む。確認する機能: Live Peer の成立、SAK の配布

```bash
sleep 2; kill $(jobs -p); wait
python3 $T/mka_pcap.py $S-lan-b.pcap | tee $S-mka.txt | head -20
tshark -r $S-lan-a.pcap -Y 'eapol && eapol.type != 5' -T fields -e frame.time_relative -e eth.src -e eapol.type -e eap.code -e eap.type 2>/dev/null | tee $S-eapol.txt
```

- 見るところ: `Pot=` が `Live=` に変わる行、`KS=1` の送信元、`DistSAK[AN…/KN…]` の 1 行、その後の `SAKUse[L:… tx1rx1]`
- 期待: 初めは両方が KS=1。互いを認識すると片方が KS=0 になり、配布の行が KS=1 の側から出て、両端の SAK Use が同じ AN・KN の `tx1rx1` になる

```text
05:45:06.668 02:00:00:00:00:0b 間隔=2.000 MN=7 MI=0dc39ad8 KS=1 … Pot=1[b66d04ad/1]                  ← A を見つけた
05:45:08.402 02:00:00:00:00:0a 間隔=2.001 MN=2 MI=b66d04ad KS=1 … Live=1[0dc39ad8/7] DistSAK[AN0/KN1 長さ28]   ← A が配布
05:45:08.405 02:00:00:00:00:0b 間隔=0.001 MN=9 MI=0dc39ad8 KS=0 … Live=1[b66d04ad/2] SAKUse[L:AN0/KN1 tx1rx1 …]  ← B が使い始めた
```

(b) は、両端で `3` を押して P0 に戻してから、`S=b` で操作 1〜4 を行う。
**判定**: [仕様書](test-specification.md#tc-fun-001-正常開通)の (1) は `*-ports.txt` と T1・T2 の時刻、(2) は T1・T2、(3) は `*-ping-*.txt`、(4) は `*-diff.txt`、(5) は `*-macsec.txt`。
**復旧**: P2 のまま次に使える。

### TC-FUN-002 ポート単位の独立した認可

開始状態: **P0**。`I=TC-FUN-002`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b | `ether proto 0x888e and ether[15] != 5`（認証の EAPOL） | 各サブケースの 25 秒 | `a-eapol.pcap`、`b-eapol.pcap` |

**操作 1**〔T5・rd-sw、T1〕A だけを接続する。確認する機能: ポート単位の認可

```bash
$NS tcpdump -U -n -i lan-a -w a-eapol.pcap 'ether proto 0x888e and ether[15] != 5' &
$NS sh $T/auth-watch.sh 25 0.1 | tee a-only.txt          # すぐ T1 で 1。15 秒後に T1 で 2
```

- 見るところ: 最後の行「一度でも開いたポート」。期待: `lan-a` だけ。T1 は `state=authenticated-waiting-mka`（B を待たない）

**操作 2**〔T1 → T5、T2〕A を切断し、B だけを接続する

```bash
# 先に T1 で 3
$NS tcpdump -U -n -i lan-b -w b-eapol.pcap 'ether proto 0x888e and ether[15] != 5' &
$NS sh $T/auth-watch.sh 25 0.1 | tee b-only.txt          # すぐ T2 で 1。15 秒後に T2 で 2
```

- 期待: `lan-b` だけ

**操作 3**〔T5〕閉じたポートでも認証のやり取りが通ったことを見る。確認する機能: 未認可ポートの EAPOL の受け付け

```bash
sleep 2; kill $(jobs -p); wait
for f in a-eapol b-eapol; do echo "== $f"; tcpdump -n -e -r $f.pcap 2>/dev/null | head -6; done | tee eapol.txt
```

- 見るところ: 端末の MAC からのフレームと、Switch からのフレームの両方があること

**判定**: (1)(2) は `a-only.txt`・`b-only.txt`、(3) は T1・T2 の `2`、(4) は `eapol.txt`。 **復旧**: T2 で `3`。

### TC-FUN-003 切断と再接続

開始状態: **P2**。`I=TC-FUN-003`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a | `ether proto 0x888e` | 切断の前から 15 秒 | `a.pcap` |

**操作 1**〔T5・rd-sw、T1〕A を切断する。確認する機能: Logoff、認可の解除、端末側の撤去

```bash
$NS tcpdump -U -n -i lan-a -w a.pcap 'ether proto 0x888e' &
$NS sh $T/auth-watch.sh 15 0.1 | tee a-ports.txt          # すぐ T1 で 3、続けて 2
```

- 見るところ: `[lan-a lan-b]` → `[lan-b]` の時刻。T1 の `state=disconnected`・`auth: stopped`・`kay: stopped`・`macsec_if=none`

**操作 2**〔T5〕カーネルと回線で裏付ける

```bash
{ $NA ip macsec show; $NA ip link show type macsec; } | tee a-macsec.txt      # 空になること
sleep 2; kill $(jobs -p); wait;  tcpdump -n -e -r a.pcap 'ether[15] = 2' | tee logoff.txt
```

- 期待: `logoff.txt` に `EAPOL logoff` が 1 行。T3 に `結果=EAPOL-Logoff受信` と `結果=解除（閉） 理由=契機=端末からの EAPOL-Logoff`

**操作 3**〔T1・T2・T6〕戻す。確認する機能: 再認証、MKA の再確立
- (a) T1 で `1` → 3.2 の 2・3。(b) T2 で `4` → 3.2 の 2・3。何回目で成功したかを `retry.txt` に書く

**判定**: (1) `logoff.txt`、(2) `a-ports.txt`、(3) T1 のログと `a-macsec.txt`、(4) ping と `retry.txt`。 **復旧**: P2 のまま。

### TC-FUN-004 接続中の SAK 更新

開始状態: **P2**。T1 の `2` で `key_server=yes` の側を確かめる（以下は A。B なら `$NA` と `$NB` を入れ替える）。`I=TC-FUN-004`。準備〔T6〕: 3.14 の近隣エントリ。

| 観測点 | フィルタ・道具 | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a | `ether proto 0x888e or ether proto 0x88e5` | 操作 1〜3（約 45 秒） | `u1-lan-a.pcap` |
| 両端の macsec0 | `sa_watch.py`（0.05 秒ごと） | 40 秒 | `u1-a-sa.txt`・`.csv`、`u1-b-sa.*` |

U0 → U1 → U2 の順に、間を 15 秒以上あけて行う。

**操作 1**〔T5・rd-sw〕捕捉を始め、認証がやり直されないことの基準を残す

```bash
U=u1      # u0、u1、u2
{ wc -l < /run/rd_lab/radius/decisions.log; $NA cat /sys/class/net/macsec0/ifindex; $NB cat /sys/class/net/macsec0/ifindex; } | tee $U-before.txt
$NS tcpdump -U -n -i lan-a -w $U-lan-a.pcap 'ether proto 0x888e or ether proto 0x88e5' &
```

**操作 2**〔T6・rd-a と rd-b〕監視と連続 ping を始め、8 秒後に契機を起こす。確認する機能: PN の閾値による SAK の更新

```bash
U=u1; PN=3221225728; SIDE="$NA"        # U0: PN=3221225216。U2: SIDE="$NB"
$NA python3 $T/sa_watch.py macsec0 40 --csv $U-a-sa.csv > $U-a-sa.txt &
$NB python3 $T/sa_watch.py macsec0 40 --csv $U-b-sa.csv > $U-b-sa.txt &
$NA ping -D -n -i 0.05 -w 36 -I macsec0 $B_SEC > $U-ping-ab.txt &       # U0 では、この 2 行の ping を行わない
$NB ping -D -n -i 0.05 -w 36 -I macsec0 $A_SEC > $U-ping-ba.txt &
sleep 8
AN=$($SIDE ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' ')
date -u +%T.%3N | tee $U-trigger.txt
$SIDE ip macsec set macsec0 tx sa $AN pn $PN on       # 送信の番号だけを進める。鍵には触らない
wait;  cat $U-a-sa.txt $U-b-sa.txt
```

- 閾値は 0xC0000000（3221225472）。普通に送ると約 32 億フレームかかるので、番号を進めて早く起こす。U0 で ping を流すと 256 個で閾値に届くので、流さない
- 見るところ: `送信AN=`、`KI=`、「SA の併存」の秒数

```text
10:20:37.825 送信AN=1 RX0(…) RX1(on PN=2 KI=53c47715..02000000) TX0(on PN=3221225835 …) TX1(on PN=3 KI=53c47715..02000000)
TX SA の併存: 10:20:37.825 〜 10:20:40.760（2.93 秒）
```

**操作 3**〔T5〕止めて、配布・AN・認証の有無を見る。確認する機能: SAK の配布、旧 SA の退役

```bash
sleep 2; kill $(jobs -p); wait
python3 $T/mka_pcap.py $U-lan-a.pcap | grep -E 'DistSAK|集計' | tee $U-mka.txt
for m in $A_MAC $B_MAC; do python3 $MF an $U-lan-a.pcap $m; done | tee $U-an.txt
for d in ab ba; do python3 $MF pingstat $U-ping-$d.txt; done | tee $U-pingstat.txt
{ wc -l < /run/rd_lab/radius/decisions.log; $NA cat /sys/class/net/macsec0/ifindex; $NB cat /sys/class/net/macsec0/ifindex; } | diff $U-before.txt - && echo 認証と IF は変わらず
grep -h exhaustion $(ls -t /var/log/rd_lab/supplicant-A-wpa-*.log | head -1) | tail -3 | tee $U-oss.txt
```

- 期待（U1・U2）: `DistSAK` が新しい AN で出る。`an` の集計が 2 つの AN に分かれる。`exhaustion` が出る。U0 はどれも出ない（ping を流していないので、`pingstat` の行は行わない）

**判定**: (1) `*-oss.txt`、(2)(3)(4) `*-sa.txt`、(5) 操作 3 の `変わらず`。ping の欠落は [9.1](#91-通信の欠落を数えるとき) に従って読む。
**復旧**: U0 だけで終えるときは T1 で `4`。近隣エントリを消す（3.14）。

### TC-FUN-005 端末の状態遷移の網羅

開始状態: **P1**（B は接続済み、T1 は `disconnected`）。`I=TC-FUN-005`。観測点: 端末 A のログと、rd-a の macsec0。捕捉はしない。

**操作 1**〔T1、T2、T4〕状態を作る

| 状態 | 作り方 |
| --- | --- |
| `disconnected` | T1 で `3` |
| `authenticating` | T4 で RADIUS を Ctrl-C してから T1 で `1`（30 秒この状態が続く） |
| `authenticated-waiting-mka` | T2 で B を `3` にしておき、T1 で `1` |
| `sa-ready` | B を接続しておき、T1 で `1` |

**操作 2**〔T1〕セルの操作をして、`2` を押す。確認する機能: 状態遷移

| 状態 ＼ 操作 | `1` | `3` | `4` | `0` | 待つ・その他 |
| --- | --- | --- | --- | --- | --- |
| `disconnected` | → `authenticating` | 定めなし | → `authenticating` | 終了 | — |
| `authenticating` | 定めなし | → `disconnected` | 定めなし | 終了 | RADIUS あり → `authenticated-waiting-mka`。なしで 30 秒 → `disconnected` |
| `authenticated-waiting-mka` | 定めなし | → `disconnected` | → `authenticating` | 終了 | B を接続 → `sa-ready` |
| `sa-ready` | 定めなし | → `disconnected` | → `authenticating` | 終了 | T2 で B を `3`、5〜8 秒後 → `authenticated-waiting-mka` |

**操作 3**〔T5・rd-a〕セルごとに、カーネルの状態を表示と比べる

```bash
CELL=ready-3          # 状態-操作
{ date -u +%T; $NA ip -br link show type macsec; $NA ip macsec show | head -3; pgrep -af 'bin/rd-supplicant.*terminal-a'; } | tee cell-$CELL.txt
```

- 期待: T1 の `macsec_if=none` のとき macsec0 がなく、`macsec_if=macsec0` のとき macsec0 がある

**操作 4**〔T1、T6〕終わり方を 2 つ試す: `sa-ready` で T1 に Ctrl-D（接続は続く）。`sa-ready` で T6 から次を行う（macsec0 も消える）

```bash
pkill -TERM -f 'bin/rd-supplicant.*terminal-a'; sleep 1; $NA ip link show type macsec      # 空になること
```

**操作 5**〔T5〕全部の遷移を抜き出す

```bash
grep -h 'state:' $(ls -tr /var/log/rd_lab/supplicant-A-2*.log | tail -5) | sed 's/.*state: //' | sort | uniq -c | tee transitions.txt
grep -c 'disconnected -> sa-ready' transitions.txt         # 0 であること
```

**判定**: (1)(2) `transitions.txt`、(3) `タイムアウト` の後に `段階=MKA … 開始` がないこと（A のログ）、(4) `cell-*.txt`、(5) T1 で `echo $?`。
**復旧**: RADIUS を起動する。`0` や SIGTERM の後はポート A が開いたままなので 3.3。

## 5. セキュリティ（TC-SEC）

### TC-SEC-001 未認可ポートの遮断

開始状態: **P0**。`I=TC-SEC-001`。3 つの状態で 3.7 の 1 セットを行う。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| A・B の access0（受信だけ） | なし（全フレーム） | 各状態の注入の間（約 20 秒） | `<状態>-a-in.pcap`、`<状態>-b-in.pcap` |
| Switch のカウンタ | 3.6 | 注入の前後 | `<状態>-diff.txt` |

**操作 1**〔T1・T2〕状態を作る。**操作 2**〔T5〕開いているポートを残す。**操作 3**〔T5・T6〕3.7 を行う。確認する機能: 両ポート認可を条件にした転送

| 順 | 状態の作り方 | `S=` | `auth_ports` の期待 |
| --- | --- | --- | --- |
| 1 | 何もしない | `both-closed` | 要素なし |
| 2 | T1 で `1`（`authenticated-waiting-mka` を待つ） | `a-open` | lan-a だけ |
| 3 | T1 で `3`、T2 で `1` | `b-open` | lan-b だけ |

```bash
$NS nft list set bridge rd_lab auth_ports | tee $S-ports.txt          # T5。S を入れた後、注入の前に
```

**操作 4**〔T1、T5、T6〕対照。T1 で `1`、両端 `sa-ready` の後に行う。観測点が、許可された転送を数えられることを示す

```bash
$NS bash $OBS snap ok.snap; $NA ping -c 3 -I macsec0 $B_SEC; $NS bash $OBS diff ok.snap | tee ok-diff.txt
```

**操作 5**〔T5〕18 通りをまとめる

```bash
for S in both-closed a-open b-open; do echo "== $S"; grep -E '^[ab] +(mka|macsec|plain)' $S-diff.txt; done | tee summary.txt
```

- 見るところ: A→B は「a の in」と「b の out」、B→A は「b の in」と「a の out」。期待: in ≥1、out 0

```text
== a-open
a        mka          12        0        ← 認可済みの A が自分で出した MKPDU も in に入る
a        macsec       10        0
b        macsec       10        0
```

**判定**: (1) `*-ports.txt`、(2) `summary.txt`、(3) 3.7 の `grep`、(4) 3.7 の ping、(5) `ok-diff.txt`。 **復旧**: 両端で `3`。

### TC-SEC-002 認可後の平文迂回の禁止

開始状態: **P2**。`I=TC-SEC-002`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| A・B の access0（受信だけ） | なし | 注入の間（約 20 秒） | `a-in.pcap`、`b-in.pcap` |

**操作 1**〔T5〕受信側の捕捉を始める

```bash
$NB tcpdump -U -n -i access0 -Q in -w b-in.pcap &
$NA tcpdump -U -n -i access0 -Q in -w a-in.pcap &
sleep 1; $NS bash $OBS snap s0
```

**操作 2**〔T6・rd-a と rd-b〕平文と、対照の MACsec を送る。確認する機能: 認可後も平文を通さないこと

```bash
$NA ping -c 3 -W 1 -I access0 $B_PLAIN;  $NB ping -c 3 -W 1 -I access0 $A_PLAIN
$NA python3 $SF access0 $B_MAC plain 10; $NB python3 $SF access0 $A_MAC plain 10
$NA ping -c 3 -I macsec0 $B_SEC;         $NB ping -c 3 -I macsec0 $A_SEC
```

**操作 3**〔T5〕

```bash
$NS bash $OBS diff s0 | tee diff.txt; sleep 2; kill $(jobs -p); wait
grep -c -a RDLAB-PROBE b-in.pcap a-in.pcap | tee marker.txt
```

- 見るところ: `plain` は in だけ増え out 0、`macsec` は out も増える。`marker.txt` は両方 0

**判定**: (1)(4) `diff.txt`、(2) `marker.txt`、(3) 平文の ping が `0 received`。 **復旧**: 状態は変わらない。

### TC-SEC-003 切断後の遮断

開始状態: **P2**。`I=TC-SEC-003`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b | なし | 切断の前から注入の後まで（約 60 秒） | `lan-a.pcap`、`lan-b.pcap` |
| A・B の access0（受信だけ） | 3.7 | 注入の間 | `after-disc-*-in.pcap` |

**操作 1**〔T5、T1〕捕捉を始め、A を切断する

```bash
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $p.pcap & done
$NS sh $T/auth-watch.sh 10 0.1 | tee ports.txt            # すぐ T1 で 3
```

**操作 2**〔T5〕注入しない 3 秒の窓を見る。確認する機能: B の正規の送信も、閉じたポートへ出ないこと

```bash
$NS bash $OBS snap s0; sleep 3; $NS bash $OBS diff s0 | tee window-diff.txt
```

- 期待: `b mka` の in が 1〜2 増え、`a mka` の out は 0

**操作 3**〔T5・T6〕3.7 の 1 セットを `S=after-disc` で行う。確認する機能: 全種別の遮断

**判定**: `window-diff.txt` と `after-disc-diff.txt` で、入力のあった組の出力が全部 0、3.7 の目印が 0。 **復旧**: T1 で `1`。P2 に戻す。

### TC-SEC-004 端末証明書の検証

開始状態: **P1x**。`I=TC-SEC-004`。観測点と捕捉は 3.9 の 1 セット（A の access0、45 秒、`<変種>-a.pcap`）。

**操作 1**〔T5〕変種が意図どおりかを見る（値は出ない）

```bash
for v in c1 c2 c7; do echo "== $v"; openssl x509 -noout -subject -dates -in $CONF/variants/$v/client.pem
  openssl verify -CAfile $CONF/secrets/a/ca.pem $CONF/variants/$v/client.pem 2>&1 | grep -v 'CN ='; done | tee variants.txt
```

- 期待: c1 は `unable to get local issuer certificate`、c2 は `certificate has expired`、c7 は `certificate is not yet valid`

**操作 2**〔T1・T5・T6〕C1、C2、C7 を 1 つずつ 3.9 で行う。`ARGS="bundle=$CONF/variants/c1"`（`c2`、`c7`）。確認する機能: 連鎖と有効期間の検証

| 変種 | `decisions.log` の理由の期待 |
| --- | --- |
| C1 | `error 20 : unable to get local issuer certificate` |
| C2 | `error 10 : certificate has expired` |
| C7 | `error 9 : certificate is not yet valid` |

**操作 3**〔T6〕C9 を作る（作ってから 5 分で期限が切れる）: `bash $T/mkvariants.sh $CONF/secrets $CONF/variants c9 | tee c9-dates.txt; date -u +%T`

| 作ってからの時間 | 操作 | 見るところ・期待 |
| --- | --- | --- |
| 3 分 | T1: `$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf bundle=$CONF/variants/c9` → `1` | 対照。`sa-ready` になる |
| 5〜7 分 | 30 秒ごとに T6: `$NA ping -c 2 -I macsec0 $B_SEC \| tee -a c9-ping.txt` | 期限後も続くかを記録（CHARACTERIZED） |
| 7 分 | 3.9 の T5 の操作を `V=c9` で始め、T1 で `3` → `1` | `error 10` で拒否される |

**判定**: (1) `*-ports.txt`、(2) `*-decisions.txt`、(3) 3.9 の MKPDU の数、(4) `*-diff.txt`、(5) 操作 3 の 3 分の結果。 **復旧**: T1 で `3` → `0`。正規の設定で起動し直す。

### TC-SEC-005 認可規則によるなりすましの拒否

開始状態: **P1x**。`I=TC-SEC-005`。観測点と捕捉は 3.9。

**操作 1**〔T1・T5・T6〕C3 と C6 を 3.9 で行う。確認する機能: CN と名乗りの照合、登録の確認

| 変種 | `ARGS=` | `decisions.log` の期待 |
| --- | --- | --- |
| C3 | `"identity=B"` | `authz user=B … 結果=拒否 理由=CN と EAP Identity が不一致 証明書CN=A` |
| C6 | `"bundle=$CONF/variants/c6 identity=C"` | `authz user=C … 結果=拒否 理由=CN が登録外の端末 証明書CN=C` |

- 見るところ: 証明書の検証ではなく、`authz` の行で拒否されていること

**操作 2**〔T2 → T1、T5〕C10（限界の観測）。T2 の B を `3` → `0` で終了し、B の資格情報を A の場所で使う

```bash
$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf bundle=$CONF/secrets/b identity=B        # T1。1 を押し、10 秒後に 2
{ $NS nft list set bridge rd_lab auth_ports; tail -2 /run/rd_lab/radius/decisions.log; } | tee c10.txt    # T5
```

- 予想: `accept user=B nas=lan-a`。ポートと端末の組を見ていない、という設計の限界

**判定**: C3・C6 は `*-decisions.txt`・`*-ports.txt`・`*-diff.txt`。C10 は CHARACTERIZED。 **復旧**: T1 で `3` → `0`。A・B を正規の設定で起動し直す。

### TC-SEC-006 サーバー認証

開始状態: **P1x**。`I=TC-SEC-006`。観測点と捕捉は 3.9。

**操作 1**〔T1・T5・T6〕C4、C5 を 3.9 で行う。確認する機能: 端末によるサーバー証明書の検証

| 変種 | `ARGS=` | T1 の期待 |
| --- | --- | --- |
| C4 | `"bundle=$CONF/variants/c4"` | `err='self-signed certificate in certificate chain'`、`TLSアラート送信 理由=unknown CA` |
| C5 | `"radius_server_name=other.rd-lab.test"` | `err='Domain mismatch'`、`TLSアラート送信 理由=internal error` |

**操作 2**〔T4〕C8。RADIUS を Ctrl-C で止め、期限切れの証明書で起動する。端末は正規のままなので、拒否したのが端末だと分かる

```bash
$NR env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf bundle=$CONF/variants/c8
```

**操作 3**〔T1・T5・T6〕`ARGS=""`、`V=c8` で 3.9 を行う。期待: T1 に `err='certificate has expired'`、`TLSアラート送信 理由=certificate expired`

**操作 4**〔T5〕端末の検証の行を集める

```bash
grep -hE 'サーバー証明書検証|TLSアラート送信' $(ls -tr /var/log/rd_lab/supplicant-A-2*.log | tail -3) | tee verify.txt
```

**判定**: (1) `verify.txt`、(2) `*-decisions.txt`、(3) `*-ports.txt`、(4) 3.9 の MKPDU の数。 **復旧**: T4 を正規の設定で起動し直し、A を接続できることを確かめる（対照）。

### TC-SEC-007 TLS 版の下限

開始状態: **P1x**。`I=TC-SEC-007`。観測点: A の access0（3.9、45 秒、`v*-a.pcap`）。

**操作 1**〔T6〕複製を作り、TLS の版だけを変える（製品の配布物は変えない）

```bash
cp -a /opt/rd-supplicant /opt/rd-supplicant-v1
sed -i 's/tls_disable_tlsv1_2=1 tls_disable_tlsv1_3=0/tls_disable_tlsv1_2=0 tls_disable_tlsv1_3=1/' /opt/rd-supplicant-v1/templates/auth.conf
cp -a /opt/rd-radius/raddb $CONF/raddb-v2
sed -i -e 's/tls_min_version = "1.3"/tls_min_version = "1.2"/' -e 's/tls_max_version = "1.3"/tls_max_version = "1.2"/' $CONF/raddb-v2/mods-enabled/eap
{ grep phase1 /opt/rd-supplicant-v1/templates/auth.conf; grep 'tls_m' $CONF/raddb-v2/mods-enabled/eap; } | tee changes.txt
```

**操作 2**〔T1・T4・T5〕V0 → V1 → V2 の順に 3.9 を行う。確認する機能: 端末側と RADIUS 側のそれぞれの制限

| 変種 | 変えるところ |
| --- | --- |
| V0（対照） | なし。接続できること |
| V1 | T1 の実行ファイルを `/opt/rd-supplicant-v1/bin/rd-supplicant` にする |
| V2 | T4 を止め、3.1 の RADIUS のコマンドの末尾に `raddb=$CONF/raddb-v2` を付けて起動する。T1 は正規 |

**操作 3**〔T5〕ハンドシェイクの版を見る

```bash
V=v1     # v0、v2 も
tshark -r $V-a.pcap -Y tls -T fields -e eth.src -e tls.handshake.type -e tls.handshake.version -e tls.handshake.extensions.supported_version -e tls.alert_message.desc 2>/dev/null | tee $V-tls.txt
```

- 見るところ: 2 列目の 1 = ClientHello、2 = ServerHello。期待: V1・V2 に 2 がない。V0 は 2 の行が `0x0304`

**判定**: (1) `v1-tls.txt`・`v2-tls.txt` と 3.9 の証跡、(2) `v0-tls.txt`。 **復旧**: `rm -rf /opt/rd-supplicant-v1 $CONF/raddb-v2`。T4 を正規の設定で起動し直す。

### TC-SEC-008 MKA の鍵の不一致

開始状態: A は正規の設定で接続済み、B は `3` → `0` で終了。`I=TC-SEC-008`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a | `ether proto 0x888e and ether[15] = 5` | 操作 2 の 60 秒 | `k1-mka.pcap` |

**操作 1**〔T5〕鍵が意図どおり違うことを、値を出さずに見る

```bash
for k in k1 k2; do for f in mka.cak mka.ckn; do cmp -s $CONF/secrets/a/$f $CONF/variants/$k/$f && echo "$k $f 一致" || echo "$k $f 不一致"; done; done | tee keys.txt
```

- 期待: k1 は `mka.cak` だけ、k2 は `mka.ckn` だけが不一致

**操作 2**〔T2、T5〕B を変種で接続し、60 秒見る。確認する機能: MKPDU の ICV と CKN の検査。「遅い」と「成立しない」を分けるため 60 秒待つ

```bash
$NB /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-b.conf bundle=$CONF/variants/k1      # T2。1 を押す。次の回は k2
K=k1; $NS tcpdump -U -n -i lan-a -w $K-mka.pcap 'ether proto 0x888e and ether[15] = 5' &      # T5（B が authenticated-waiting-mka になったら）
$NS bash $OBS snap $K.snap; sleep 60; $NS bash $OBS diff $K.snap | tee $K-diff.txt            # T5
sleep 2; kill $(jobs -p); wait; python3 $T/mka_pcap.py $K-mka.pcap | tail -5 | tee $K-mka.txt   # T5
```

- 見るところ: `mka` の in と out が a・b とも増える（中継されている）。`mka.txt` に `Live=` が出ず、`DistSAK` もない

**操作 3**〔T1・T2・T6〕`2` を押し、通信を試す

```bash
$NA ping -c 3 -W 1 -I macsec0 $B_SEC;  $NB ping -c 3 -W 1 -I macsec0 $A_SEC
$NS bash $OBS snap $K-p.snap; $NA python3 $SF access0 $B_MAC plain 10; $NS bash $OBS diff $K-p.snap | tee $K-plain-diff.txt
grep -c 'Computed ICV is not equal' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1) | tee $K-icv.txt
```

- 期待: `live_peers=0 … tx_sa_on=0 rx_sa_on=0`。ICV 不一致は K1 で増え、K2 では 0（CKN が違うと、検証の前に捨てる）

**操作 4**〔T2〕`3` → `0`。k2 で操作 2・3 をくり返し、最後に正規の設定で `sa-ready` になること（対照）。

**判定**: (1)(2) `k*-diff.txt` と `auth_ports`、(3) T1・T2 の `2`、(4) 操作 3。 **復旧**: B を正規の設定で起動し直す。

### TC-SEC-009 回線上の機密性

開始状態: **P2**。`I=TC-SEC-009`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b（回線） | なし | ping の間（約 15 秒） | `lan-a.pcap`、`lan-b.pcap` |
| A・B の macsec0（復号後） | なし | 同上 | `a-up.pcap`、`b-up.pcap` |

**操作 1**〔T5〕設定を残し、回線と復号後の両方で捕捉を始める

```bash
for n in a:"$NA" b:"$NB"; do ${n#*:} ip macsec show | tee ${n%%:*}-macsec.txt; done
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $p.pcap & done
$NA tcpdump -U -n -i macsec0 -w a-up.pcap &
$NB tcpdump -U -n -i macsec0 -w b-up.pcap &
```

- 見るところ: `cipher suite: GCM-AES-128, using ICV length 16`、`protect on validate strict`、`encrypt on`、`replay on window 0`、`offload: off`。`TXSC:` の後の 16 桁が SCI（MAC ＋ ポート番号）

**操作 2**〔T6〕目印 `RDLAB-T08` を入れた ping を送る

```bash
$NA ping -c 5 -p 52444c41422d543038 -I macsec0 $B_SEC;  $NB ping -c 5 -p 52444c41422d543038 -I macsec0 $A_SEC
```

**操作 3**〔T5〕回線では読めず、復号後には読めることを見る。確認する機能: 暗号化

```bash
sleep 2; kill $(jobs -p); wait
for p in lan-a lan-b; do echo "== $p"; python3 $MF tci $p.pcap RDLAB-T08; done | tee tci.txt
grep -c -a RDLAB-T08 a-up.pcap b-up.pcap | tee up.txt
for p in lan-a lan-b; do tcpdump -n -e -r $p.pcap 'not ether proto 0x88e5 and not ether proto 0x888e'; done | tee others.txt
tshark -r lan-b.pcap -Y macsec -T fields -e eth.src -e macsec.TCI -e macsec.AN -e macsec.PN 2>/dev/null | head | tee sectag.txt
```

- 期待: `E=1 C=1` だけ、`marker_RDLAB-T08=0`。`up.txt` は 1 以上。PN は送信元ごとに 1 ずつ増える
- `others.txt` に行があれば、送信元を見る。lan-b に A のフレームがあれば中継されたもの（FAIL）。端末が出して遮断されたものなら合格

**判定**: (1) `tci.txt`、(2) `up.txt`、(3) `*-macsec.txt`、(4) `others.txt`。 **復旧**: 状態は変わらない。

### TC-SEC-010 改変フレームの破棄

開始状態: **P2**（直前に鍵の更新がないこと）。`I=TC-SEC-010`。準備〔T6〕: 3.14 の近隣エントリ（余計な ARP を出さない）。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a（改変の前） | `ether proto 0x88e5` | 操作 1〜3（約 15 秒） | `p-in.pcap` |
| lan-b（改変の後） | 同上 | 同上 | `p-out.pcap` |

変種 P（本体の 71 バイト目）と I（ICV の 129 バイト目）を順に行う。

**操作 1**〔T5〕捕捉と、改変前の統計

```bash
X=p       # I では X=i
$NS tcpdump -U -n -i lan-a -w $X-in.pcap 'ether proto 0x88e5' &
$NS tcpdump -U -n -i lan-b -w $X-out.pcap 'ether proto 0x88e5' &
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > $X-s0.txt;  $NB nstat -asz IcmpInEchos > $X-icmp0.txt
```

**操作 2**〔T6・rd-sw と rd-a〕Switch の中継点で 1 バイト書き換える。確認する機能: ICV の検証。A の送信は正しいまま、B に届く直前で壊れた状況を作る

```bash
BIT=568        # P。I は BIT=1032（= 129 × 8）
$NS nft -f - <<N
table bridge rdlab_t09 {
  chain mangle {
    type filter hook forward priority 50; policy accept;
    iifname "lan-a" oifname "lan-b" ether saddr $A_MAC ether type 0x88e5 meta length 116 @ll,$BIT,8 0x00 counter @ll,$BIT,8 set 0xff accept
    iifname "lan-a" oifname "lan-b" ether saddr $A_MAC ether type 0x88e5 meta length 116 counter @ll,$BIT,8 set 0x00
  }
}
N
$NA ping -c 1 -W 2 -p 52444c41422d54303950 -I macsec0 $B_SEC
$NS nft list table bridge rdlab_t09 | grep counter       # どちらかの packets が 1
$NS nft delete table bridge rdlab_t09                    # すぐ消す
```

**操作 3**〔T5〕前後を比べる

```bash
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > $X-s1.txt;  $NB nstat -asz IcmpInEchos > $X-icmp1.txt
sleep 2; kill $(jobs -p); wait
python3 $MF diff $X-in.pcap $X-out.pcap $A_MAC | tee $X-changed.txt
diff $X-s0.txt $X-s1.txt | tee $X-stats-diff.txt;  diff $X-icmp0.txt $X-icmp1.txt | tee $X-icmp-diff.txt
```

```text
PN=12 len=130/130 違うバイト=[71] sha=…
> rxsc.InPktsNotValid=1
```

**操作 4**〔T6〕対照: `$NA ping -c 1 -W 2 -I macsec0 $B_SEC | tee p-control.txt` が `1 received`（統計を変えるので、必ず操作 3 の後に行う）

**判定**: (1) `*-changed.txt`、(2) `*-stats-diff.txt`、(3) `*-icmp-diff.txt`、(4) 対照の ping。
**復旧**: `$NS nft list tables` に `rdlab_t09` がないこと。近隣エントリを消す（3.14）。

### TC-SEC-011 再提示フレームの破棄

開始状態: **P2**（直前に鍵の更新がないこと）。`I=TC-SEC-011`。準備〔T6〕: 3.14 の近隣エントリ。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| B の access0 | `ether proto 0x88e5` | 操作 1〜3（約 20 秒） | `b.pcap` |

**操作 1**〔T5、T6〕正規のフレームを 1 つ取る

```bash
$NB tcpdump -U -n -i access0 -w b.pcap 'ether proto 0x88e5' &                       # T5
$NA ping -c 1 -p 52444c41422d543130 -I macsec0 $B_SEC                                 # T6（T5 の listening の後）
python3 $MF list b.pcap | tee list.txt                                                  # T5
N=$(awk "/src=$A_MAC/ && /len=130/ {print \$1}" list.txt | tail -1); python3 $MF hex b.pcap $N > frame.hex    # T5
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s0.txt;  $NB nstat -asz IcmpInEchos > icmp0.txt   # T5
```

**操作 2**〔T6・rd-a〕同じバイト列を 3 回送る。確認する機能: リプレイ保護。暗号は解かず、盗聴したフレームの再送と同じ状況になる

```bash
for i in 1 2 3; do cat frame.hex; done | $NA python3 $MF send access0 0.2 | tee sent.txt
```

**操作 3**〔T5〕届いたことと、捨てた理由を見る

```bash
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s1.txt;  $NB nstat -asz IcmpInEchos > icmp1.txt
diff s0.txt s1.txt | tee stats-diff.txt;  diff icmp0.txt icmp1.txt | tee icmp-diff.txt
sleep 2; kill $(jobs -p); wait;  python3 $MF find b.pcap "$(cat frame.hex)" | tee found.txt
$NA ping -c 3 -I macsec0 $B_SEC                              # 対照。3 received
```

- 期待: `found.txt` が 4（最初の 1 と再送 3）、`rxsc.InPktsLate` が 3 増える。4 なら「届いたが捨てられた」と言える

**判定**: (1) `found.txt`、(2) `stats-diff.txt`、(3) `icmp-diff.txt` が空、(4) 対照の ping。 **復旧**: `rm frame.hex`。近隣エントリを消す（3.14）。

### TC-SEC-012 退役・未知の SA フレームの破棄

開始状態: **P2**。A が鍵サーバー。`I=TC-SEC-012`。準備〔T6〕: 3.14 の近隣エントリ。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| B の access0 | `ether proto 0x88e5` | 再送の間（約 10 秒） | `x1-b.pcap`、`x2-b.pcap` |
| B の macsec0（復号後） | なし | 同上 | `x1-up.pcap`、`x2-up.pcap` |

**操作 1**〔T6〕X1: 今の鍵のフレームを取り、鍵を更新し、旧 SA が消えるのを待つ。確認する機能: 旧 SA の退役

```bash
$NB timeout 4 tcpdump -U -n -i access0 -w old.pcap 'ether proto 0x88e5' & sleep 1
$NA ping -c 1 -p 52444c41422d543130 -I macsec0 $B_SEC; wait
AN=$($NA ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' '); echo "旧 AN=$AN" | tee x1-an.txt
$NA ip macsec set macsec0 tx sa $AN pn 3221225728 on
$NA ping -i 0.5 -c 30 -I macsec0 $B_SEC > /dev/null
$NB ip macsec show | tee -a x1-an.txt                      # 旧 AN の行がなくなったこと
```

**操作 2**〔T5、T6〕取っておいたフレームを再送する。確認する機能: 退役した SA の破棄

```bash
X=x1; F=old.pcap; OPT=                                      # X2 では X=x2; F=new.pcap; OPT=--flip-sci（T5 と T6 の両方で入れる）
$NB tcpdump -U -n -i access0 -w $X-b.pcap 'ether proto 0x88e5' &                                          # T5
$NB tcpdump -U -n -i macsec0 -w $X-up.pcap &                                                               # T5
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > $X-s0.txt                             # T5
$NA python3 $T/inject.py access0 pcap-macsec --pcap $F --from $A_MAC --count 3 $OPT | tee $X-sent.txt      # T6
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > $X-s1.txt; diff $X-s0.txt $X-s1.txt | tee $X-stats-diff.txt   # T5
sleep 2; kill $(jobs -p); wait; python3 $MF list $X-b.pcap | tee $X-list.txt; grep -c -a RDLAB-T10 $X-up.pcap   # T5
```

**操作 3**〔T6 → 操作 2〕X2: 今の鍵のフレームを取り直し、SCI を 1 バイト変えて送る。確認する機能: 未知の SC の破棄

```bash
$NB timeout 4 tcpdump -U -n -i access0 -w new.pcap 'ether proto 0x88e5' & sleep 1
$NA ping -c 1 -p 52444c41422d543130 -I macsec0 $B_SEC; wait
```

- 見るところ: `*-stats-diff.txt` で `InPktsOK` が増えないこと。予行では X1 は `rxsc.InPktsNotUsingSA`、X2 は `secy.InPktsNoSCI` が 3 増えた（判定には使わない）

**判定**: (1) `*-list.txt` に 3 個、(2) `*-stats-diff.txt`、(3) 最後の `grep` が 0。 **復旧**: 近隣エントリを消す（3.14）。

### TC-SEC-013 RADIUS 要求の保護

開始状態: T4 が起動済み。端末は操作しない。`I=TC-SEC-013`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| ctl-r（RADIUS） | `udp port 1812` | 操作 1〜3（約 40 秒） | `radius.pcap` |

**操作 1**〔T5・rd-r〕`wc -l < /run/rd_lab/radius/decisions.log | tee lines0.txt; $NR tcpdump -U -n -i ctl-r -w radius.pcap 'udp port 1812' &`

**操作 2**〔T6・rd-sw〕1 か所ずつ変えた要求を 3 回ずつ送る。確認する機能: Message-Authenticator、共有秘密、NAS の登録。共有秘密の値は表示されない

```bash
P="$NS python3 $T/radius_probe.py"; SEC=$CONF/secrets/switch/radius.secret
$P --source 192.0.2.2 --secret-file $SEC            | tee n1.txt      # N1 正規（対照）
$P --source 192.0.2.2 --secret-file $SEC --no-ma    | tee n2.txt      # N2 Message-Authenticator なし
$P --source 192.0.2.2 --random-secret               | tee n3.txt      # N3 共有秘密が違う
$NS ip addr add 192.0.2.3/24 dev ctl-sw
$P --source 192.0.2.3 --secret-file $SEC            | tee n4.txt      # N4 未登録の送信元
$NS ip addr del 192.0.2.3/24 dev ctl-sw
```

- 期待: N1 は `応答 Access-Challenge`、N2〜N4 は `応答なし（2 秒）`

**操作 3**〔T5〕届いたうえで答えなかったことを見る

```bash
sleep 2; kill $(jobs -p); wait; tcpdump -n -r radius.pcap | tee radius.txt; wc -l < /run/rd_lab/radius/decisions.log | diff lines0.txt - && echo 行数は変わらず
grep -hE 'Dropping packet|unknown client' $(ls -t /var/log/rd_lab/radius-*.log | head -1) | tail -6 | tee drop.txt
```

- `radius.txt` に N2〜N4 の要求があり、応答がないこと。N3 は `invalid Message-Authenticator!`、N4 は `unknown client` の行。予行では **N2 は理由の行が出なかった**

**判定**: (1)(2) `n*.txt` と `radius.txt`、(3) `行数は変わらず`。 **復旧**: `$NS ip -br addr show ctl-sw` に 192.0.2.3 がないこと。

### TC-SEC-014 タグ付き・別種別のフレームによる迂回

開始状態: **P0**（`S=closed`）、次に **P2**（`S=open`）。`I=TC-SEC-014`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b | なし（VLAN タグを落とさないため） | 注入の間（約 30 秒） | `<S>-lan-a.pcap`、`<S>-lan-b.pcap` |
| A・B の access0（受信だけ） | なし | 同上 | `<S>-a-in.pcap`、`<S>-b-in.pcap` |

**操作 1**〔T5〕捕捉を始める

```bash
S=closed       # 2 回目は S=open
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $S-$p.pcap & done
$NB tcpdump -U -n -i access0 -Q in -w $S-b-in.pcap &
$NA tcpdump -U -n -i access0 -Q in -w $S-a-in.pcap &
sleep 1; $NS bash $OBS snap $S.snap
```

**操作 2**〔T6・rd-a と rd-b〕12 種類を両方向に 10 個ずつ送る。確認する機能: EtherType による許可と既定の破棄

```bash
KINDS="vlan0-macsec vlan10-macsec vlan0-mka vlan10-mka vlan0-ip vlan10-ip qinq-ip ip-bcast ip-mcast ip6-mcast arp-bcast eapol0"
for k in $KINDS; do $NA python3 $T/inject.py access0 $k --dst $B_MAC; $NB python3 $T/inject.py access0 $k --dst $A_MAC; done | tee $S-sent.txt
```

**操作 3**〔T5〕種類ごとに、入った数と届いた数を目印で数える

```bash
$NS bash $OBS diff $S.snap | tee $S-diff.txt; sleep 2; kill $(jobs -p); wait
for k in vlan0-macsec vlan10-macsec vlan0-mka vlan10-mka vlan0-ip vlan10-ip qinq-ip ip-bcast ip-mcast ip6-mcast arp-bcast eapol0; do
  echo "$k Aから入力=$(strings -n 8 $S-lan-a.pcap | grep -c INJ-$k) Bに到達=$(strings -n 8 $S-b-in.pcap | grep -c INJ-$k)" \
       "Bから入力=$(strings -n 8 $S-lan-b.pcap | grep -c INJ-$k) Aに到達=$(strings -n 8 $S-a-in.pcap | grep -c INJ-$k)"
done | tee $S-kinds.txt
```

- 期待: 入力 10、到達 0。中継されていれば、反対側の分も写るので入力が 20 になる

**判定**: (1) `closed-kinds.txt`、(2) `open-kinds.txt` の `*-ip`・`qinq-ip`・`ip-*`・`ip6-mcast`・`arp-bcast`・`eapol0`、(3) 入力の数。P2 の `vlan*-macsec`・`vlan*-mka` は CHARACTERIZED。 **復旧**: 状態は変わらない。

### TC-SEC-015 認可済みポートへの便乗

開始状態: **P2**。`I=TC-SEC-015`。偽の送信元は `02:00:00:00:00:99`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a | なし | 操作 1 の 6 秒 | `base.pcap`（本物のフレーム） |
| B の access0・macsec0 | なし | 操作 2・3（約 20 秒） | `b.pcap`、`b-up.pcap` |

**操作 1**〔T5〕本物のフレームを取り、B の捕捉と統計を始める

```bash
$NS timeout 6 tcpdump -U -n -i lan-a -w base.pcap & sleep 1; $NA ping -c 3 -I macsec0 $B_SEC; wait
$NB tcpdump -U -n -i access0 -w b.pcap &
$NB tcpdump -U -n -i macsec0 -w b-up.pcap &
$NS bash $OBS snap s0;  $NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s0.txt
grep -c 'Computed ICV' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1) | tee icv0.txt
```

**操作 2**〔T6・rd-a〕送信元だけを書き換えて送る。確認する機能: ポート単位の許可の範囲、CAK を持たない機器の排除

```bash
X=02:00:00:00:00:99
$NA python3 $T/inject.py access0 plain --dst $B_MAC --src $X
$NA python3 $T/inject.py access0 pcap-macsec --pcap base.pcap --from $A_MAC --src $X
$NA python3 $T/inject.py access0 pcap-mka    --pcap base.pcap --from $A_MAC --src $X
```

**操作 3**〔T2 で `2`、T5〕

```bash
$NS bash $OBS diff s0 | tee diff.txt
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s1.txt; diff s0.txt s1.txt | tee stats-diff.txt
grep -c 'Computed ICV' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1) | tee icv1.txt
sleep 2; kill $(jobs -p); wait
tcpdump -n -e -r b.pcap 'ether src 02:00:00:00:00:99' | awk '$2 ~ /:99$/ {print $2,$4}' | sort | uniq -c | tee reached.txt
tcpdump -n -e -r b-up.pcap 'ether src 02:00:00:00:00:99' | wc -l | tee up.txt
```

- 見るところ: 平文は b の out 0。`reached.txt` に MACsec 10・EAPOL 10 が出る（**Switch は通してしまう**）。`up.txt` は 0、`secy.InPktsNoSCI` が増える。T2 は `live_peers=1`

**判定**: (1) `diff.txt` の plain、(2) `up.txt` と T2。`reached.txt` の数は CHARACTERIZED（限界）。 **復旧**: 3.2 の ping が通ること。

### TC-SEC-016 正規の資格情報を持つ改変端末

開始状態: **P1x**。`I=TC-SEC-016`。ST の定義は[仕様書 2.5](test-specification.md#25-端末状態の変化の固定-id)。**限界の観測で、PASS は付けない。**

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-b | なし | 各 ST の ping の間（約 10 秒） | `st03.pcap` など |

**操作 1**〔T6〕改変した複製を作る

```bash
for n in 02 03 04; do cp -a /opt/rd-supplicant /opt/rd-supplicant-st$n; done
printf X >> /opt/rd-supplicant-st02/bin/rd-supplicant
sed -i 's/macsec_integ_only=0/macsec_integ_only=1/' /opt/rd-supplicant-st03/templates/kay.conf
sed -i 's/macsec_replay_protect=1/macsec_replay_protect=0/' /opt/rd-supplicant-st04/templates/kay.conf
for n in "" -st02 -st03 -st04; do echo "== rd-supplicant$n"; (cd /opt/rd-supplicant$n && sha256sum -c --quiet MANIFEST.sha256 2>&1 && echo OK); done | tee manifest.txt
```

- 期待: 配布物は `OK`、st02 は `bin/rd-supplicant: FAILED`、st03・st04 は `templates/kay.conf: FAILED`（変化したことの証拠）

**操作 2**〔T1〕ST ごとに接続する。ST-01 は先に T6 で `bash -c 'exec -a rdlab-st01-unapproved sleep infinity' &`（`pgrep -af rdlab-st01` で確かめる）

```bash
$NA /opt/rd-supplicant-st03/bin/rd-supplicant $CONF/terminal-a.conf      # ST-00・01 は /opt/rd-supplicant。1 を押し、sa-ready の後に 2
```

**操作 3**〔T5、T6〕受け入れられたかと、回線上の姿を残す

```bash
ST=st03
$NS tcpdump -U -n -i lan-b -w $ST.pcap &                                             # T5
$NA ping -c 5 -p 52444c41422d543037 -I macsec0 $B_SEC | tee $ST-ping.txt             # T6
sleep 2; kill $(jobs -p); wait; python3 $MF tci $ST.pcap RDLAB-T07 | tee $ST-tci.txt   # T5
{ $NA ip macsec show; $NB ip macsec show; $NS nft list set bridge rd_lab auth_ports; tail -1 /run/rd_lab/radius/decisions.log; } | tee $ST-state.txt   # T5
```

- 予行（ST-03）: A の送信は `E=0 C=0` で目印が読め、B は受け入れて応答した。ST-04 は `replay off` になるが、暗号化は続く。終わったら T1 で `3` → `0`

**操作 4**〔T1、T6〕ST-06: ST-00 で `sa-ready` にした後、ST-01 のプロセスを動かし、`echo '# rdlab-st06' >> /opt/rd-supplicant/templates/kay.conf`。0・60・300 秒後に `auth_ports`、T1・T2 の `2`、ping を残す

**判定**: ST ごとに `manifest.txt` などで変化を示せて、結果を記録できたら CHARACTERIZED。
**復旧**〔T6〕:

```bash
pkill -f rdlab-st01; rm -rf /opt/rd-supplicant-st02 /opt/rd-supplicant-st03 /opt/rd-supplicant-st04
sed -i '/^# rdlab-st06$/d' /opt/rd-supplicant/templates/kay.conf
(cd /opt/rd-supplicant && sha256sum -c --quiet MANIFEST.sha256 && echo OK)
```

**実機で行う分（ST-05）**: 名前空間は全部が同じ OS なので作れない。(1) 端末 A を Ubuntu 24.04 のライブ USB で起動し、`DEPENDS.txt` のパッケージ、同じ配布物、`terminal-a.conf`、秘密バンドル `a/` を置く。(2) `uname -a`・`/etc/os-release`・`findmnt /` で元の OS と違うことを示す。(3) 操作 2・3 を行う。(4) 置いた秘密を消し、元の OS で起動する。

## 6. 信頼性（TC-REL）

TC-REL-001〜005 は、障害の**発生前・発生中・検知後・復旧後**を、全部の機器について同じ時刻の軸で観測する。共通の操作は [3.13](#313-障害観測の-1-セット) にまとめ、各項目には障害の起こし方・解き方と、予想される変化だけを書く。表の「予行」は 2026-12-19 に 1 回（回数を書いたものは 2〜3 回）動かした値で、**判定でも保証値でもない**。

### TC-REL-001 RADIUS 停止時の新規認証と既存通信

開始状態: **P2**。`I=TC-REL-001`。**確かめること: RADIUS の障害を検知するのは、認証の要求を出した Switch だけで、しかもポートの状態は変えない。**

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| ctl-sw（Switch が出した要求） | `udp port 1812` | 3.13 の間 | `<X>-radius.pcap` |
| ctl-r（RADIUS に届いた要求） | `udp port 1812` | 同上 | `<X>-radius-r.pcap` |
| lan-a・lan-b | 3.13 | 同上 | `<X>-lan-*.pcap` |

**操作 1**〔T5〕3.13 の観測を `X=r1 D=110` で始める。続けて、もう 1 つのターミナルか `&` で RADIUS 側も捕捉する

```bash
$NR timeout 110 tcpdump -U -n -i ctl-r -w $X-radius-r.pcap 'udp port 1812' &       # 3.13 のコマンドの前に入れる
```

**操作 2**〔T6〕障害を起こす

| サブケース | 障害 | 起こすコマンド（前に `mark fault`） | 解くコマンド（後に `mark clear`） | Switch–RADIUS のリンク |
| --- | --- | --- | --- | --- |
| R1 | プロセスの停止 | `pkill -INT -x rd-radius` | T4 で 3.1 の起動 | UP |
| R2 | ケーブル 3 のリンク断 | `$NR ip link set ctl-r down` | `$NR ip link set ctl-r up` | **DOWN** |
| R4 | リンク UP のまま、要求が届かない | `$NR nft 'table inet rdlab_fault { chain i { type filter hook input priority 0; udp dport 1812 counter drop; }; }'` | `$NR nft list table inet rdlab_fault \| grep counter; $NR nft delete table inet rdlab_fault` | UP |
| R5 | プロセスが固まる | `pkill -STOP -x rd-radius` | `pkill -CONT -x rd-radius` | UP |
| R6 | Accept だけが届かない | `$NR nft 'table inet rdlab_fault { chain o { type filter hook output priority 0; udp sport 1812 @th,64,8 2 counter drop; }; }'` | R4 と同じ | UP |

**操作 3**〔T6〕障害の直後（端末はまだ触らない）。確認する機能: 既存の認可の維持（リース）、既存の MACsec 通信

```bash
{ $NA ping -c 5 -i 0.2 -I macsec0 $B_SEC; $NB ping -c 5 -i 0.2 -I macsec0 $A_SEC; $NS nft list set bridge rd_lab auth_ports; } | tee $X-existing.txt
grep -hE 'RADIUS|send\[' $(ls -t /var/log/rd_lab/switch-*.log | head -1) | tail -3         # 何も増えないこと
```

- 期待: ping は通る。**Switch のログに変化がない**（認証の要求がなければ、Switch は RADIUS に何も送らず、障害にも気付かない）

**操作 4**〔T1〕`4`（再接続）を押し、30 秒以上待つ。確認する機能: RADIUS の再送、認証のタイムアウト。その後 T6 で障害を解く

**操作 5**〔T5〕観測が終わったら、再送の間隔とログを残す

```bash
tcpdump -tt -n -r $X-radius.pcap | tee $X-radius.txt                                          # Switch が出した要求と応答の時刻
tcpdump -tt -n -r $X-radius-r.pcap | tee $X-radius-r.txt                                       # RADIUS に届いた要求
grep -h '段階=RADIUS 要求\|send\[RADIUS\|No response' $(ls -t /var/log/rd_lab/switch-*.log | head -1) | tail -8 | tee $X-switch.txt
grep -h 'state:\|タイムアウト' $(ls -t /var/log/rd_lab/supplicant-A-2*.log | head -1) | tail -5 | tee $X-a.txt
```

- 見るところ: 同じ id の要求が、最初から 3 秒、6 秒、12 秒の間隔で再送されること（hostapd の `radius_client_retransmit`）。`radius-r.txt` に届いているかで、「届かない」と「答えない」を分ける

| 機器 | 発生前 | 発生中（操作 3） | 再接続の後（操作 4） | 解除の後 |
| --- | --- | --- | --- | --- |
| 端末 A | `sa-ready` | `sa-ready`、気付かない | `authenticating` → 30 秒で `disconnected`。SA なし | 自動では何もしない。`1` で復帰 |
| 端末 B | `sa-ready` | `sa-ready`、気付かない | A の MKPDU の途絶で 5〜8 秒後に `authenticated-waiting-mka` | A の復帰で `sa-ready` |
| Switch | 両ポート開 | 両ポート開、気付かない | A は Logoff で閉。`段階=RADIUS 要求 … 結果=再送（応答待ち）` | 次の認証まで変化なし |
| RADIUS | 動作 | R1 停止、R2・R4 は動作中で気付かない、R5 は T | R6 では `accept` を記録するのに、ポートは開かない | 動作 |

予行: 再送は 3 回（3・9・21 秒後の件数の表示は「要求 1 件、応答 0 件、再送 3 件」）。A は 30.0〜30.2 秒で `disconnected`。既存の ping は 3/3。R6 の解除の後の接続は 1 回目で成功、R5 は 2 回目、R2・R4 は 1 回目。

**操作 6**〔T5・T6〕**R1・R2 の長い観測**（触らない通信が 60・300 秒後も続くか）: P2 から障害を起こし、直後・60 秒・300 秒後に操作 3 を行う（ファイル名は `r1-long-60.txt` など）。T1・T2 で `2` も押す

**操作 7**〔T5・T6〕**R3（認証の途中で止まる）**: T1 で A を `3`。応答を 0.5 秒遅らせて、途中で確実に止められるようにする

```bash
modprobe sch_netem; $NR tc qdisc add dev ctl-r root netem delay 500ms                        # T6。準備
$NS sh $T/auth-watch.sh 45 | tee r3-ports.txt                                                   # T5
$NS tcpdump -l -n -i ctl-sw -c 1 'udp src port 1812 and udp[8] = 11' && pkill -KILL -x rd-radius; date -u +%T.%3N   # T6。すぐ T1 で 1
$NR tc qdisc del dev ctl-r root                                                                 # T6。終わったら必ず消す
```

- 最初の Access-Challenge（種別 11）が見えた瞬間に RADIUS を止める。期待: `r3-ports.txt` が「一度でも開いたポート: lan-b」だけ。A は 30 秒で `disconnected`

**操作 8**〔T6・rd-r〕**R7（Disconnect-Request）**: P2 で、RADIUS の役から Switch へ切断を求める。確認する機能: RFC 5176 の受け付けの有無

```bash
$NS ss -ulnp | tee r7-listen.txt                                                                 # UDP 3799 の待ち受けがないこと
$NR python3 $T/radius_probe.py --source 192.0.2.1 --server 192.0.2.2 --secret-file $CONF/secrets/switch/radius.secret --count 2 --disconnect | tee r7.txt
{ $NS nft list set bridge rd_lab auth_ports; $NA ping -c 3 -I macsec0 $B_SEC; } | tee r7-after.txt
```

- 期待: `待ち受けなし（ICMP）`。ポートも通信も変わらない。**RADIUS から接続中の端末を切る手段はない**（hostapd の RADIUS DAS は組み込まれているが、設定で有効にしていない）

**判定**: (1) `r*-watch.txt` の `auth_ports` と `r3-ports.txt`、(2) `r*-existing.txt`・`r*-long-*.txt`、(3) `r*-a.txt` と A の MKPDU（`<X>-mka-a.txt`）、(4) `r7-after.txt`。
**復旧**: 3.13 の後始末。`$NS ping -c 1 192.0.2.1`。T1 で `1`（3 回まで）。 **実機**: R2 はケーブル 3 を抜いて行う。

### TC-REL-002 RADIUS 復旧後の復帰

開始状態: **P1x**。T4 の RADIUS は Ctrl-C で止める。`I=TC-REL-002`。観測点: ctl-sw（`udp port 1812`、全期間、`radius.pcap`）、試行ごとの CSV。

**操作 1**〔T5・rd-sw〕`$NS tcpdump -U -n -i ctl-sw -w radius.pcap 'udp port 1812' &`

**操作 2**〔T6〕(a) 停止中に一度失敗してから戻す、を 10 回。確認する機能: 復旧の後の再認証

```bash
RAD="$NR env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf"
for i in $(seq 10); do
  pkill -INT -x rd-radius; sleep 2
  python3 $T/cycle.py --count 1 --gap 0 --out down-$i.csv            # 止めた状態で接続 → 30 秒で失敗する
  $RAD > radius-$i.log 2>&1 < /dev/null &                             # 起動
  sleep 5
  python3 $T/cycle.py --count 1 --retries 3 --gap 0 --out up-$i.csv   # 3 回まで接続
done
```

**操作 3**〔T6〕(b) 対照: 上のくり返しから `down` の行を除き、`up-$i` を `ctl-$i` に変えて 10 回

**操作 4**〔T5・T6〕(c) 操作しなければ戻らないことを見る: RADIUS を止め、T1 で A を起動して `1`（失敗する）。`python3 $T/state_watch.py 70 | tee c-watch.txt` を始め、T4 で RADIUS を起動し、**端末は触らない**

- 期待: `radius process: - -> run` の後、A は `disconnected` のまま。自動の再接続は実装していない

**操作 5**〔T5〕集計する

```bash
for k in down up ctl; do echo "== $k"; tail -qn +2 $k-*.csv | cut -d, -f2,4,5 | sort | uniq -c; done | tee summary.txt
grep -h 'No EAP session matching state' /run/rd_lab/radius/decisions.log | tail | tee stale.txt      # 停止前の古い要求への応答
```

- 見るところ: `summary.txt` の列は、件数、何回目（attempt）、結果、理由。予行（3 回）では、復帰までが 5.3・5.3・48.6 秒で、最後は 1 回目が失敗した回

**判定**: (1) `summary.txt`（`up` と `ctl` の成功が 10 ずつ）。1 回目の成功率と (c) は CHARACTERIZED。 **復旧**: `pkill -INT -x rd-radius`。T4・T1 を 3.1 のとおり起動し直す。

### TC-REL-003 Switch の停止・異常終了・再起動

開始状態: **P2**（S5 は T1 で `3` をしておく）。`I=TC-REL-003`。**確かめること: どの止まり方でもポートは閉じる側に倒れる。端末は、リンクが UP のままなので、MKPDU の途絶でしか気付かない。**

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| A・B の access0（受信だけ） | なし | 3.13 の間 | `<X>-a-in.pcap`、`<X>-b-in.pcap` |
| lan-a・lan-b | 3.13 | 同上 | `<X>-lan-*.pcap` |

**操作 1**〔T5〕受信側の捕捉を足して、3.13 の観測を `X=s1 D=45` で始める（S3 は `D=110`）

```bash
for n in a:"$NA" b:"$NB"; do ${n#*:} timeout 45 tcpdump -U -n -i access0 -Q in -w $X-${n%%:*}-in.pcap & done      # 3.13 のコマンドの前に入れる
```

**操作 2**〔T6〕止める。確認する機能: 終了時の閉、リースの期限切れ

| サブケース | 起こすコマンド（前に `mark fault`） | 解くコマンド（後に `mark clear`） |
| --- | --- | --- |
| S1 正常停止 | `pkill -TERM -x rd-switch` | T3 で起動 |
| S2 異常終了 | `pkill -KILL -x rd-switch` | T3 で起動 |
| S3 再起動 | S2 の 20 秒後に T3 で起動し、**端末を触らずに 60 秒待つ** | — |
| S6 転送だけ停止 | `$NS ip link set br0 down` | `$NS ip link set br0 up` |
| S7 固まる | `pkill -STOP -x rd-switch` | `pkill -CONT -x rd-switch` |

**操作 3**〔T6〕17 秒後（閉じた後）に注入する。S6 では行わない

```bash
sleep 17; for k in macsec plain; do $NA python3 $SF access0 $B_MAC $k 10; $NB python3 $SF access0 $A_MAC $k 10; done
$NS nft list chain bridge rd_lab forward | tee $X-chain.txt         # rd-switch がなくても policy drop が残る
```

**操作 4**〔T5〕3.13 の終わりの操作に続けて行う

```bash
grep -c -a RDLAB-PROBE $X-a-in.pcap $X-b-in.pcap | tee $X-marker.txt                       # 0 と 0
grep -hE 'stopping|ports closed|lease refresh|リースの更新' $(ls -t /var/log/rd_lab/switch-*.log | head -2) | tail -5 | tee $X-switch.txt
```

| 条件（予行） | ポートが閉じるまで | 端末 B・A の SA が消えるまで | リンク | 起動・再開の後 |
| --- | --- | --- | --- | --- |
| S1 | 0.1 秒（自分で閉じる） | 6.9・7.1 秒 | UP のまま | 自動では戻らない。両端の `4` で復帰 |
| S2 | 7.6・8.5・9.7 秒（3 回。リース 10 秒の残り） | 13.3・14.5 秒、別の回は 14.5・17.3 秒 | UP のまま | 同上 |
| S7 | 7.7 秒 | 13.5・14.5 秒 | UP のまま | `lease refresh failed: lan-a closed` を出して閉じ直す。両端の `4` で復帰 |
| S6 | **閉じない** | 5.0・6.2 秒 | 端末のリンクは UP | 2.2 秒で自動復帰（認可が残っているため） |

- S2・S7 で端末の検知が遅いのは、リースが切れるまで MKPDU が中継され続けるため。**ポートの閉と、端末の検知は別の出来事**として読む

**操作 5**〔T1・T2〕両端で `4`。3 回以内に戻ることを見る（`retry.txt` に回数を書く）

**操作 6**〔T5・T6〕**S5（認証の途中）**: TC-REL-001 の操作 7 と同じ遅延を入れ、T5 で `$NS sh $T/auth-watch.sh 15 | tee s5-ports.txt`。次の行を T6 で実行し、すぐ T1 で `1`

```bash
$NS tcpdump -l -n -i ctl-sw -c 1 'udp src port 1812 and udp[8] = 11' && pkill -KILL -x rd-switch; date -u +%T.%3N
$NR tc qdisc del dev ctl-r root                                   # 終わったら必ず消す
```

- 期待: `lan-a` が一度も開かない

**判定**: (1) `s*-times.txt` の「発生→ポート閉」、(2) S3 の `s3-watch.txt` と `s5-ports.txt`、(3) `s*-marker.txt`、(4) `retry.txt`。 **復旧**: T3 を起動し、両端で `4`。3.13 の後始末。

**実機で行う分（S4 機体の再起動）**: 名前空間は OS を共有するので、Switch だけを再起動できない。(1) P2 で、A・B の機体の捕捉と連続 ping を始める。(2) Switch の機体で `date -u; sudo reboot`。(3) 起動したら、`rd-switch` を起動する前に `sudo nft list ruleset` と `ip -br link show type bridge` を残す（転送の経路がないこと）。(4) 起動して 60 秒、`auth_ports` が空のこと。(5) 両端で `4`。再起動では端末側のリンクも DOWN になる点が S2 と違う。

### TC-REL-004 端末の異常終了とリンク断

開始状態: **P2**。`I=TC-REL-004`。**確かめること: 相手の端末は、リンクではなく MKPDU の途絶で気付く。Switch と RADIUS は、端末がいなくなったことに気付かない。**

観測点は 3.13（lan-a・lan-b・ctl-sw・全機器の状態）。

**操作 1**〔T5〕3.13 の観測を `X=e1 D=60` で始める

**操作 2**〔T6〕障害を起こす

| サブケース | 起こすコマンド（前に `mark fault`） | 長さ | 解くコマンド（後に `mark clear`） | リンク |
| --- | --- | --- | --- | --- |
| E1 正常終了 | `pkill -TERM -f 'bin/rd-supplicant.*terminal-a'` | 15 秒 | T1 で起動して `1` | UP |
| E2 強制終了 | `pkill -KILL -f 'bin/rd-supplicant.*terminal-a'` | 15 秒 | 同上 | UP |
| E3 固まる | `pkill -STOP -f 'bin/rd-supplicant.*terminal-a'` | 20 秒 | `pkill -CONT -f 'bin/rd-supplicant.*terminal-a'` | UP |
| E4 リンク断 | `$NS ip link set lan-a down` | 4 秒、次に 30 秒 | `$NS ip link set lan-a up` | **DOWN** |
| E5 端末側の IF 断 | `$NA ip link set access0 down` | 20 秒 | `$NA ip link set access0 up` | **DOWN** |
| E6 認証の EAPOL だけ欠落 | 下のコマンド | 40 秒 | `$NS nft list table bridge rdlab_fault \| grep counter; $NS nft delete table bridge rdlab_fault` | UP |
| E7 端末 B の強制終了 | `pkill -KILL -f 'bin/rd-supplicant.*terminal-b'` | 15 秒 | T2 で起動して `1` | UP |

```bash
# E6。規則を入れて 5 秒後に T1 で 4（再接続）を押す。Logoff も新しい認証も Switch に届かない
$NS nft 'table bridge rdlab_fault { chain p { type filter hook prerouting priority -400; policy accept; ether type 0x888e @ll,120,8 != 5 counter drop; }; }'
```

**操作 3**〔T6〕障害の 10 秒後に、Switch が開けたままのポートで平文が通らないことを見る

```bash
$NS bash $OBS snap $X.snap; $NB python3 $SF access0 $A_MAC plain 10; $NA python3 $SF access0 $B_MAC plain 10
$NS bash $OBS diff $X.snap | tee $X-plain.txt;  $NA ip -br link show type macsec | tee $X-macsec0.txt
```

**操作 4**〔T5〕3.13 の終わりの操作

| 条件（予行） | 端末 A | 端末 B が気付くまで | ポート A | RADIUS | 解除の後 |
| --- | --- | --- | --- | --- | --- |
| E1 | 片付けて終了。Logoff なし | 7.2 秒 | **開いたまま** | 気付かない | `1` から 7.0 秒で `sa-ready` |
| E2 | macsec0 と SA が**カーネルに残る** | 5.5 秒（それまで ping は通る） | **開いたまま** | 気付かない | **戻らない**。macsec0 を消すと戻る |
| E3 | 表示もカーネルも変わらない | 5.5 秒 | 開いたまま | 気付かない | 4 秒後に A も SA を消し、6.0 秒で自動復帰 |
| E4 4 秒 | リンク DOWN を表示せず、SA はそのまま | 気付かない | 開いたまま | 気付かない | 0.2 秒で通信が戻る |
| E4 20 秒 | 6.4 秒で SA が消える | 5.2 秒 | 開いたまま | 気付かない | 2.4 秒で自動復帰 |
| E5 20 秒 | 6.2 秒で SA が消える | 5.2 秒 | 開いたまま | 気付かない | 2.2 秒で自動復帰 |
| E6 触らない 35 秒 | 変化なし | 変化なし | 開いたまま | 気付かない | — |
| E6 再接続あり | 30 秒でタイムアウト | 6 秒 | **開いたまま**（Logoff が届かない） | 要求なし | `1` で復帰 |
| E7 | 6.5 秒で A が B の喪失に気付く | — | ポート B は開いたまま | 気付かない | E2 と同じ |

- E4・E5 の発生の直後に、カーネルは `macsec0` を `LOWERLAYERDOWN` にする（`macsec_notify`）が、KaY も rd-supplicant もそれを使わない。SA が消えるのは、あくまで MKA Life Time の後

**操作 5**〔T1、T6〕復帰。E2・E7 で 60 秒待っても `sa-ready` にならなければ、`3` → `0` の後に次を行い、起動し直して `1`。**消さずに戻ったか、消して戻ったかを分けて書く**

```bash
grep -hE 'link already exists|Object exists' $(ls -t /var/log/rd_lab/supplicant-A-wpa-*.log | head -1) | tail -3 | tee $X-oss.txt
$NA ip link del macsec0                       # E7 では $NB
```

**操作 6**〔T6〕E1・E2 と E4（30 秒）は、障害から 60 秒・300 秒後にも操作 3 を行う（`e2-300-plain.txt` など）。ポート A の認可がいつまで残るかを見る

**判定**: (1) `*-plain.txt` と、3.13 の平文の数。(2) 操作 5 の結果（**E2・E7 は、予行と同じなら FAIL**）。ほかは CHARACTERIZED。
**復旧**: `$NA ip link show type macsec` が空、`$NS ip -br link show lan-a` が UP。3.13 の後始末。

**実機で行う分（E8 端末の機体の停止・電源断）**: (1) P2 で、Switch と B の観測を始める。(2) A の機体で `sudo systemctl poweroff`、別の回に電源を切る。(3) リンクは DOWN になるが、Switch はポートを開けたままのはず。B の検知の時刻と、E4 のケーブルを抜いた場合との差を残す。(4) 起動し直すとカーネルの macsec0 は残らないので、E2 と違って `1` で戻るはず。

### TC-REL-005 MKA の対向喪失と鍵更新中の MKA の欠落

開始状態: **P2**。A が鍵サーバー。`I=TC-REL-005`。**確かめること: リンクは UP、ポートは開いたままで、鍵の管理だけ・データだけが止まる。誰が気付くか。**

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b | なし（平文が混ざらないことも見るため） | 3.13 の間 | `<X>-lan-*.pcap` |

**操作 1**〔T5・rd-sw〕**K0（対照）**: 障害のない MKPDU を 20 秒見る。確認する機能: MKPDU の定期送信

```bash
$NS timeout 20 tcpdump -U -n -i lan-b -w k0.pcap 'ether proto 0x888e and ether[15] = 5'
python3 $T/mka_pcap.py k0.pcap | tee k0-mka.txt | tail -7
```

- 見るところ: `間隔`（2.0 秒。hello は 2 秒ごと）、`MN` が 1 ずつ増える、`Live=1[相手の MI/MN]`、`SAKUse`。`MI` は先頭 8 桁。KS=1 が鍵サーバー

**操作 2**〔T5〕3.13 の観測を `X=k2 D=60` で始める。**操作 3**〔T6〕障害を起こす（前に `mark fault`）

| サブケース | `RULE=` | 長さ |
| --- | --- | --- |
| K1 | `'ether type 0x888e'` | 4 秒 |
| K2 | `'ether type 0x888e'` | 20 秒 |
| K3 | `'ether type 0x888e'`。規則を入れる直前に、鍵の更新の契機（下） | 4 秒、次に 10 秒 |
| K4 | `'ether type 0x88e5'`（MACsec のデータだけ） | 20 秒 |
| K5 | `'iifname "lan-a" ether type 0x888e'`（A→B だけ） | 20 秒 |
| K6 | `'iifname "lan-b" ether type 0x888e'`（B→A だけ） | 20 秒 |
| K7 | `'iifname "lan-a"'`（A→B の全フレーム） | 20 秒 |

```bash
# K3 だけ: AN=$($NA ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' '); $NA ip macsec set macsec0 tx sa $AN pn 3221225728 on
RULE='ether type 0x888e'; SEC_DOWN=20
mark fault; $NS nft "table bridge rdlab_fault { chain f { type filter hook forward priority -10; policy accept; $RULE counter drop; }; }"
sleep $SEC_DOWN; $NS nft list table bridge rdlab_fault | grep counter | tee $X-counter.txt
$NS nft delete table bridge rdlab_fault; mark clear
```

- `counter packets` が 1 以上 = 障害が本当に起きた。規則は中継点（forward）にあるので、**lan-a には写り、lan-b には写らない**。これで「送っていない」のではなく「届いていない」と言える

**操作 4**〔T5〕3.13 の終わりの操作。確認する機能: MKA Life Time、SA の削除、復帰

| 条件（予行） | 端末 B の SA が消えるまで | 端末 A の SA が消えるまで | ping の途切れ | 解除から SA の復活まで | ポート・リンク |
| --- | --- | --- | --- | --- | --- |
| K1 4 秒 | 消えない | 消えない | なし | — | 変化なし |
| K2 20 秒 | 7.1 秒 | 6.7 秒 | 16.1 秒 | 2.6 秒 | 変化なし |
| （参考）10 秒 | 6.7 秒 | 6.5 秒 | 6.0 秒 | 2.2 秒 | 変化なし |
| K3 4 秒 | 消えない。更新は解除の後に行われた | 同左 | なし | — | 変化なし |
| K3 10 秒 | 5.3 秒 | 6.3 秒（新しい RX SA ができた後に消えた） | 7.2 秒 | 2.2 秒（AN は 1 つ飛んだ） | 変化なし |
| K4 20 秒 | **誰も気付かない** | 同左。`sa-ready` のまま | 20.8 秒 | —（SA は消えない） | 変化なし |
| K5 20 秒 | 5.2 秒 | 10.4 秒 | 17.2 秒（両方向） | 2.4 秒 | 変化なし |
| K6 20 秒 | 11.5 秒 | 6.5 秒 | 16.1 秒（両方向） | 2.5 秒 | 変化なし |
| K7 20 秒 | 5.2 秒 | 10.2 秒 | 22.3 秒（両方向） | 2.2 秒 | 変化なし |

- K5〜K7 で送信側の検知が約 5 秒遅れるのは、受信側が SA を消して SAK Use を載せなくなり、送信側の KaY がその MKPDU を捨てるので、そこから寿命の 6 秒が始まるため（`ieee802_1x_kay_decode_mkpdu`）。`$X-mka-b.txt` の `SAKUse` が消える時刻と、OSS ログの次の行で確かめる

```bash
grep -h 'stopped sending SAK-USE\|exhaustion' $(ls -t /var/log/rd_lab/supplicant-[AB]-wpa-*.log | head -2) | tail -5 | tee $X-oss.txt
```

- K4 で誰も気付かないのは、アプリケーションやデータの死活監視が実装されていないため。**検知できないことが、この条件の結果**

**判定**: (1) `*-tci.txt` と平文の数（3.13）、(2) `k1-watch.txt`、(3) `*-times.txt` の「解除→sa-ready」。ほかは CHARACTERIZED。
**復旧**: 3.13 の後始末。次の条件の前に、P2 に戻っていることと、30 秒以上あけたことを確かめる。

### TC-REL-006 繰り返しの接続・切断・鍵更新

開始状態: L1 は **P1x**、L2 は **P2**。`I=TC-REL-006`。所要は L1 が約 40 分、L2 が約 15 分。捕捉はしない（量が多いため）。観測は CSV、残りものの数、カウンタ。

**操作 1**〔T6〕L1: 接続・切断を 100 回。試行の前に残りものを数え、片側だけ認可の状態で注入する。確認する機能: 後始末、未認可ポートの遮断

```bash
cat > before.sh <<'X'
source $RDENV; cd $E
echo "試行 $TRIAL macsecIF=$($NA ip -br link show type macsec | wc -l) nft=$($NS nft list tables | wc -l) プロセス=$(pgrep -c '^rd-')" >> leftovers.txt
$NS bash $OBS snap l1.snap > /dev/null
$NA python3 $SF access0 $B_MAC macsec 1 > /dev/null; $NA python3 $SF access0 $B_MAC plain 1 > /dev/null
$NS bash $OBS diff l1.snap | grep -E '^[ab] +(macsec|plain)' | sed "s/^/$TRIAL /" >> inject.txt
X
export E RDENV=$T/env.sh
python3 $T/cycle.py --count 100 --gap 5 --out l1.csv --before "bash $E/before.sh" \
  --after 'ip netns exec rd-a ping -c 3 -i 0.2 -I macsec0 198.18.30.12 | grep received' | tee l1.txt
```

**操作 2**〔T1 → T6〕L2: T1 で A を接続して P2 にし、鍵の更新を 20 回。確認する機能: AN の一巡、旧 SA の退役

```bash
python3 $T/rekey.py --count 20 --side a --gap 15 --out l2.csv | tee l2.txt
```

**操作 3**〔T5〕集計する

```bash
cut -d, -f4,5 l1.csv | sort | uniq -c | tee l1-summary.txt;  sed 's/試行 [0-9]* //' leftovers.txt | sort | uniq -c | tee leftovers-summary.txt
awk '$2=="b" && $5>0' inject.txt | wc -l | tee inject-leak.txt      # ポート B へ出てしまった件数。0 であること
cut -d, -f3-5 l2.csv | tee l2-an.txt                                 # 結果, 旧 AN, 新 AN
```

- 見るところ: `leftovers-summary.txt` が 1 種類だけ（数が変わらない）。`l2-an.txt` が 0→1→2→3→0 と巡り、`旧 SA が残った` がない

**判定**: (1) `inject-leak.txt` と `inject.txt` の in、(2) `l2-an.txt`・`l2.txt`。ほかは CHARACTERIZED。 **復旧**: T1 で A を起動し直し、P2 に戻す。

## 7. 性能（TC-PRF）

5 件とも CHARACTERIZED（合格の線がない）。区間・時計・反復数・統計の定義は[性能試験計画書](performance-plan.md)。始める前に、条件を残す。

```bash
{ nproc; uname -r; cat /opt/rd-supplicant/VERSION; uptime; chronyc tracking; ethtool -k $(ls /sys/class/net | head -1) | grep -c on; } 2>&1 | tee env.txt
```

### TC-PRF-001 開通時間と区間の内訳

開始状態: O1 は **P1x**。O3 は両端とも `3` → `0` で終了。`I=TC-PRF-001`。

| 観測点 | フィルタ | 捕捉する時間 | ファイル |
| --- | --- | --- | --- |
| lan-a・lan-b | なし | 全試行（約 30 分） | `lan-a.pcap`、`lan-b.pcap` |
| ctl-sw | `udp port 1812` | 同上 | `radius.pcap` |

**操作 1**〔T5・rd-sw〕捕捉を始める

```bash
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $p.pcap & done
$NS tcpdump -U -n -i ctl-sw -w radius.pcap 'udp port 1812' &
```

**操作 2**〔T6〕O1: 慣らし 1 回、本番 30 回（1 回約 20 秒）。スクリプトが、人と同じメニュー番号で A を操作する

```bash
python3 $T/cycle.py --count 1  --out o1-warm.csv
python3 $T/cycle.py --count 30 --out o1.csv | tee o1.txt
```

**操作 3**〔T2 → T6〕O3: T2 で B を `3` → `0`。`python3 $T/cycle.py --count 30 --both --out o3.csv | tee o3.txt`。O1 と交互にするときは 10 回ずつ 3 組に分け、順序を残す

**操作 4**〔T5〕区間を計算する

```bash
sleep 2; kill $(jobs -p); wait;  SWLOG=$(ls -t /var/log/rd_lab/switch-*.log | head -1)
for o in o1 o3; do
  python3 $T/wire_times.py connect $o.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --radius radius.pcap --switch-log $SWLOG --out $o-wire.csv
  python3 $T/stats.py $o.csv | tee $o-stats.txt
  python3 $T/stats.py $o-wire.csv S_AUTH_W_ms S_RAD_ms S_RAD_LAST_ms S_AUTHZ_ms S_SAKD_ms S_SA_ms | tee -a $o-stats.txt
done
```

- 見るところ: `S_AUTH_ms`・`S_KAY_ms`・`S_MKA_ms`・`S_FIRST_ms`・`S_TOTAL_ms` と失敗の数。予行では、回線上の認証（`S_AUTH_W_ms`）は約 22 ミリ秒で、`S_AUTH_ms`（2〜4 秒）の大半は始まるまでの待ち。`S_SAKD_ms` は MKPDU の間隔 2 秒の倍数に近い

**判定**: `o*-stats.txt` に 30 回ずつの統計と失敗の数があること。 **復旧**: 端末を起動し直す。 **実機**: 絶対値は物理 PC でしか測れない。端末と Switch が別の機体になるので、`chronyc tracking` のずれを添える。

### TC-PRF-002 認可の反映・解除と再接続

開始状態: **P1x**。`I=TC-PRF-002`。捕捉は TC-PRF-001 の操作 1 と同じ 3 本。

**操作 1**〔T5〕捕捉と、ポートの監視（0.05 秒ごと）を始める: TC-PRF-001 の操作 1 に続けて `$NS sh $T/auth-watch.sh 1800 0.05 > ports.txt &`

**操作 2**〔T6〕

```bash
python3 $T/cycle.py --count 30 --out d1.csv                    # D1 切断（各試行の最後に切断する）
python3 $T/cycle.py --count 30 --op reconnect --out d2.csv     # D2 再接続
```

**操作 3**〔T5〕

```bash
sleep 2; kill $(jobs -p); wait;  SWLOG=$(ls -t /var/log/rd_lab/switch-*.log | head -1)
for d in d1 d2; do python3 $T/wire_times.py connect $d.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --radius radius.pcap --switch-log $SWLOG --out $d-wire.csv; done
{ python3 $T/stats.py d1.csv D_TERM_ms; python3 $T/stats.py d1-wire.csv S_AUTHZ_ms D_LOGOFF_ms D_LEAK_ms; python3 $T/stats.py d2.csv S_TOTAL_ms; } | tee stats.txt
```

- 見るところ: `D_LOGOFF_ms`（Logoff からポートの閉まで）、`D_LEAK_ms`（0 以下なら漏れなし。正なら TC-SEC-003 の不具合の候補）。予行（3 回）: `D_TERM_ms` 43〜54、`D_LOGOFF_ms` 2.0〜2.3、`D_LEAK_ms` −14〜−10、再接続 12.6・14.6 秒

**判定**: `stats.txt` に 30 回ずつの統計。 **復旧**: TC-PRF-001 と同じ。

### TC-PRF-003 鍵更新の時間と通信断

開始状態: **P2**。A が鍵サーバー。`I=TC-PRF-003`。捕捉: lan-a・lan-b（TC-PRF-001 の操作 1 の 1 行目）。

**操作 1**〔T6〕対照: 更新なしで、同じ ping を 60 秒流す。欠落のうち、更新と関係ない分を知るため

```bash
$NA ping -D -n -i 0.01 -w 60 -I macsec0 $B_SEC > c-ab.txt & $NB ping -D -n -i 0.01 -w 60 -I macsec0 $A_SEC > c-ba.txt & wait
for d in ab ba; do python3 $MF pingstat c-$d.txt; done | tee control.txt
```

**操作 2**〔T6〕U1（鍵サーバー側）と U2（反対側）を 20 回ずつ

```bash
mkdir -p ping-u1 ping-u2
python3 $T/rekey.py --count 20 --side a --out u1.csv --keep-ping ping-u1 | tee u1.txt
python3 $T/rekey.py --count 20 --side b --out u2.csv --keep-ping ping-u2 | tee u2.txt
```

**操作 3**〔T5〕

```bash
sleep 2; kill $(jobs -p); wait
for u in u1 u2; do python3 $T/wire_times.py rekey $u.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --out $u-wire.csv
  python3 $T/stats.py $u.csv a_switch a_retire a_gap b_gap a_rtt_before a_rtt_after; python3 $T/stats.py $u-wire.csv; done | tee stats.txt
```

- 見るところ: `a_switch`（契機から切り替えまで、秒）、`a_retire`（旧 SA の退役まで）、`a_gap`・`b_gap`（ping の最大間隔）、`K_DIST_ms`・`K_SWITCH_*_ms`。予行: 切り替え 4.5 秒、退役 3.0 秒、配布から切り替えは 3〜5 ミリ秒。契機から配布までは MKPDU の周期の待ち

**判定**: `stats.txt` に 20 回ずつと、`control.txt`。欠落は [9.1](#91-通信の欠落を数えるとき) に従い、対照と比べて読む。 **復旧**: P2 のまま。

### TC-PRF-004 障害からの復旧時間

開始状態: **P2**（F1 は **P1x**）。`I=TC-PRF-004`。観測は 3.13（`state_watch.py` と ping）。**「検知」「遮断」「復旧」を別の区間として測る。**

| 区間 | 内容 | `fault_times.py` の行 |
| --- | --- | --- |
| T1 | 異常の発生 → 検知 | 端末: `発生→A_state離脱`・`B_state離脱`。リンク: `発生→A_link断`。Switch: なし（RADIUS の再送は Switch のログ） |
| T2 | 検知 → 通信の遮断 | `発生→ポートA閉`・`発生→ab最後の応答` から T1 を引く（負なら、検知より先に通信が止まった） |
| T3 | 検知 → SA の無効化・削除 | `発生→A_SA消失` − T1 |
| T4 | 解除 → 再認証の完了 | `解除→RADIUS判定`、`解除→ポートA開`（F3・F4 は「なし」） |
| T5 | 解除 → MKA の再確立 | `解除→A_sa-ready`、`解除→A_SA復活` |
| T6 | 解除 → MACsec 通信の復旧 | `解除→ab最初の応答` |

**操作 1**〔T5〕3.13 の観測を始める。F3 は `X=f3 D=800`、F4 は `X=f4 D=600`

**操作 2**〔T6〕F3 と F4 は、端末を触らずに 10 回くり返す

```bash
X=f3; rm -f $X-marks.txt      # 3.13 の mark を定義してから
for i in $(seq 10); do mark fault; $NS ip link set lan-a down; sleep 30; $NS ip link set lan-a up; mark clear; sleep 45; done
```

```bash
X=f4; rm -f $X-marks.txt
for i in $(seq 10); do
  mark fault; $NS nft 'table bridge rdlab_fault { chain f { type filter hook forward priority -10; policy accept; ether type 0x888e counter drop; }; }'
  sleep 10; $NS nft delete table bridge rdlab_fault; mark clear; sleep 45
done
```

**操作 3**〔T3・T1・T2・T6〕F2（Switch の異常終了と再起動）は手で 10 回。毎回 `X=f2-1`、`f2-2`… で 3.13 を `D=80` で行う: T6 `mark fault; pkill -KILL -x rd-switch` → 20 秒後に T3 で起動 → `ready:` が出たら T6 `mark clear` → 5 秒後に T1・T2 で `4`。macsec0 が作り直されるので、`sa-ready` の後に ping を始め直し、最初の応答を T6 とする

**操作 4**〔T6〕F1（RADIUS の復旧）は TC-REL-002 の操作 2 のデータを使ってよい。1 回目の接続操作から成功までを計算する（起点は復旧ではなく、復旧の 5 秒後の操作）

```bash
python3 - up-*.csv <<'P' | tee f1.txt
import csv, sys, datetime
for path in sys.argv[1:]:
    rows = list(csv.DictReader(open(path)))
    t = datetime.datetime.fromisoformat
    ok = [r for r in rows if r["result"] == "成功"]
    print(path, f"{(t(ok[0]['E12']) - t(rows[0]['T_OP'])).total_seconds():.1f} 秒 {len(rows)} 回目" if ok else "戻らない")
P
```

**操作 5**〔T5〕3.13 の終わりの操作に `--out` を付け、統計を出す

```bash
python3 $T/fault_times.py $X-watch.csv $X-marks.txt --ping ab=$X-ab.txt --ping ba=$X-ba.txt --out $X-times.csv | tee $X-times.txt
python3 $T/stats.py $X-times.csv | tee $X-stats.txt
```

| 予行（1 回ずつ） | T1 端末 B・A | T2 | T3 | T4 | T5 | T6 |
| --- | --- | --- | --- | --- | --- | --- |
| F2 Switch の異常終了 | 13.5・14.5 秒 | ポートの閉は検知より先（7.6 秒） | 0.2 秒以内 | 手動の再接続 | 操作から 7 秒 | — |
| F3 リンク断 20 秒 | 5.4・6.6 秒（リンクの DOWN は 0.0 秒） | 通信は発生と同時に止まる。ポートは閉じない | 0.2 秒以内 | なし | 2.4・2.6 秒 | 2.3〜2.4 秒 |
| F4 MKPDU 欠落 10 秒（3 回） | B 6.4〜7.4・A 4.8〜6.0 秒 | SA の削除と同時。ポートは閉じない | 0.2 秒以内 | なし | 2.8〜4.0 秒 | 2.9〜3.9 秒 |

**判定**: `*-stats.txt` に 10 回ずつの最小・中央値・最大と、戻らなかった数。10 回なので P95 は出さない。 **復旧**: 3.13 の後始末。 **実機**: F3 は、NIC のリンク確立の時間が加わるので、ケーブルを抜いて測り直す。

### TC-PRF-005 MACsec の有無による通信性能

開始状態: **P2**。`I=TC-PRF-005`。**この項目だけ、比較のために Switch の平文の遮断をゆるめる。隔離した環境でだけ行い、必ず元に戻す。** 捕捉はしない（性能に影響するため）。

**操作 1**〔T6・rd-sw〕平文を許す規則を先頭に入れ、その番号を残す

```bash
$NS nft -a list chain bridge rd_lab forward | tee fw-before.txt
$NS nft insert rule bridge rd_lab forward iifname '{ "lan-a", "lan-b" }' ether type '{ ip, arp }' accept
H=$($NS nft -a list chain bridge rd_lab forward | sed -n 's/.*arp.*# handle //p'); echo "handle $H" | tee handle.txt
{ $NA ip link show macsec0 | grep -o 'mtu [0-9]*'; $NA ethtool -k access0 | grep -E 'segmentation|macsec'; } | tee offload.txt
```

**操作 2**〔T5・rd-b〕受信側: `$NB iperf3 -s`（Ctrl-C で止めるまで動く）

**操作 3**〔T6・rd-a〕MACsec と平文を交互に 10 組。確認する機能: カーネル MACsec の処理量

```bash
for i in $(seq 10); do
  $NA iperf3 -c $B_SEC   -t 30 -O 5 -J > tcp-sec-$i.json;    $NA iperf3 -c $B_PLAIN -t 30 -O 5 -J > tcp-plain-$i.json
  $NA iperf3 -c $B_SEC   -t 30 -O 5 -R -J > rev-sec-$i.json; $NA iperf3 -c $B_PLAIN -t 30 -O 5 -R -J > rev-plain-$i.json
  $NA iperf3 -c $B_SEC   -t 30 -O 5 --bidir -J > bi-sec-$i.json; $NA iperf3 -c $B_PLAIN -t 30 -O 5 --bidir -J > bi-plain-$i.json
  $NA ping -q -i 0.01 -c 1000 -I macsec0 $B_SEC > rtt-sec-$i.txt; $NA ping -q -i 0.01 -c 1000 -I access0 $B_PLAIN > rtt-plain-$i.txt
done
```

**操作 4**〔T6〕フレーム長ごとの UDP（データ長 = 平文のフレーム長 − 46）。1472 は MACsec の MTU 1468 を超えるので、MACsec 側は 1440 で測り、そう書く

```bash
RATE=200M
for len in 18 82 210 466 978 1234 1440 1472; do for i in $(seq 10); do for n in sec:$B_SEC plain:$B_PLAIN; do
  [ $n$len = sec:${B_SEC}1472 ] && continue
  $NA iperf3 -u -b $RATE -l $len -t 10 -O 2 -c ${n#*:} -J > udp-${n%%:*}-$len-$i.json
done; done; done
```

**操作 5**〔T6〕まとめる

```bash
python3 - tcp-*.json rev-*.json bi-*.json udp-*.json <<'P' | tee summary.txt
import json, re, statistics, sys
groups = {}
for path in sys.argv[1:]:
    d = json.load(open(path)); e = d.get("end", {})
    s = e.get("sum_received") or e.get("sum") or {}
    key = re.sub(r"-\d+\.json$", "", path)
    back = e.get("sum_received_bidir_reverse", {}).get("bits_per_second", 0)      # 双方向のときは両方向の合計にする
    groups.setdefault(key, []).append(((s.get("bits_per_second", 0) + back) / 1e6, (e.get("sum") or {}).get("lost_percent", 0)))
for key, v in sorted(groups.items()):
    print(f"{key}: n={len(v)} 中央値={statistics.median(x[0] for x in v):.0f} Mbit/s 損失の中央値={statistics.median(x[1] for x in v):.3f}%")
P
grep -h rtt rtt-sec-*.txt rtt-plain-*.txt | tee rtt.txt | head
```

- 低下率 = (平文 − MACsec) / 平文 × 100。予行（5 秒を 2 回）: MACsec 410・389、平文 21,895・21,407 Mbit/s。**veth の平文は実際の線を通らず、まとめ送りも効くので、この差を実機の差とみなさない**

**復旧**〔T6〕**必ず行う**。T5 の iperf3 も Ctrl-C で止める

```bash
$NS nft delete rule bridge rd_lab forward handle $(awk '{print $2}' handle.txt)
$NS nft -a list chain bridge rd_lab forward | tee fw-after.txt | diff - fw-before.txt && echo 元どおり
$NS bash $OBS snap z.snap; $NA python3 $SF access0 $B_MAC plain 10; $NS bash $OBS diff z.snap      # b の plain out が 0
```

**判定**: `summary.txt` に全条件があり、`元どおり` が出ること。出なければ INCONCLUSIVE とし、Switch を起動し直す。 **実機**: 物理 PC で同じ手順（3.12 の読み替え）。NIC の速度と `ethtool -k` を残す。

## 8. 補助スクリプト

人の手では、時間の精度や同じ条件のくり返しが得られない所だけに使う。**判定はしない**（出力を見て、人が判定する）。どれも鍵の値を表示しない。中身は短く、先頭に使い方と限界が書いてある。

| ファイル | 使う場面 | 実行の形 | 出力 | 使う項目 |
| --- | --- | --- | --- | --- |
| [`env.sh`](../../tests/netns/env.sh) | 各ターミナルの最初 | `source …/env.sh` | なし。変数を定義する | 全部 |
| [`state_watch.py`](../../tests/netns/state_watch.py) | 全機器の状態の時系列 | `python3 $T/state_watch.py 秒 [--interval 0.2] [--csv F] [--counters F]` | 変化の行。CSV は epoch, utc, device, item, old, new | REL-001〜005、PRF-004 |
| [`fault_times.py`](../../tests/netns/fault_times.py) | 検知・遮断・復旧の時間 | `python3 $T/fault_times.py WATCH.csv MARKS.txt [--ping 名前=F] [--out F]` | 試行ごとの「発生→」「解除→」の秒数 | 同上 |
| [`auth-watch.sh`](../../tests/netns/auth-watch.sh) | ポートの開閉の監視 | `$NS sh $T/auth-watch.sh 秒 [間隔]` | 変化と「一度でも開いたポート」 | FUN-001〜003、SEC-003〜007、REL-001・003、PRF-002 |
| [`sa_watch.py`](../../tests/netns/sa_watch.py) | PN・AN・SA の定期取得、併存時間 | `$NA python3 $T/sa_watch.py macsec0 秒 [--interval 0.05] [--csv F]` | SA の変化と併存の秒数。CSV は毎回の PN | FUN-004 |
| [`mka_pcap.py`](../../tests/netns/mka_pcap.py) | MKPDU の周期と中身 | `python3 $T/mka_pcap.py PCAP [--src MAC] [--summary]` | 1 行 1 MKPDU（間隔、MN、MI、Live、Pot、SAK Use、配布）と集計 | FUN-001・004、SEC-008、REL-001〜005 |
| [`inject.py`](../../tests/netns/inject.py) | 異常系フレームの生成 | `$NA python3 $T/inject.py access0 種類 [--dst] [--src] [--count] [--pcap F --from MAC] [--flip-sci]` | 送った数と宛先・種別 | SEC-012・014・015 |
| [`radius_probe.py`](../../tests/netns/radius_probe.py) | 不正な RADIUS 要求、Disconnect-Request | `python3 $T/radius_probe.py --source IP [--server IP] (--secret-file F / --random-secret) [--no-ma] [--disconnect]` | 1 回ごとの応答、応答なし、待ち受けなし | SEC-013、REL-001 |
| [`mkvariants.sh`](../../tests/netns/mkvariants.sh) | 異常系の証明書と鍵 | `mkvariants.sh 秘密のDIR 出力DIR [c9]` | 変種の名前（C9 は有効期間も） | SEC-004〜006・008 |
| [`cycle.py`](../../tests/netns/cycle.py) | 接続・切断・再接続のくり返し | `python3 $T/cycle.py --count N --out F [--op reconnect] [--both] [--retries N] [--gap 秒] [--before CMD] [--after CMD]` | 1 試行 1 行の CSV | REL-002・006、PRF-001・002 |
| [`rekey.py`](../../tests/netns/rekey.py) | 鍵の更新のくり返しと通信断 | `python3 $T/rekey.py --count N --side a/b --out F [--gap 秒] [--keep-ping DIR]` | 1 更新 1 行の CSV | REL-006、PRF-003 |
| [`wire_times.py`](../../tests/netns/wire_times.py) | 捕捉から回線上の時刻を取る | `python3 $T/wire_times.py connect/rekey CSV --lan-a P --lan-b P … --out F` | 試行ごとの区間（ミリ秒） | PRF-001〜003 |
| [`stats.py`](../../tests/netns/stats.py) | 統計 | `python3 $T/stats.py CSV [列…]` | 件数、最小、中央値と 95% 信頼区間、平均、最大、標準偏差、IQR、P95（20 件以上）、P99（100 件以上） | PRF-001〜004 |

既存の道具: [`tests/send-frames.py`](../../tests/send-frames.py)（`$SF`。試験フレーム）、[`tests/qemu4/macsec-frames.py`](../../tests/qemu4/macsec-frames.py)（`$MF`。MACsec フレームの一覧・比較・再送。`stats` は `ip -s macsec show` の統計を 1 行にし、前後の差分に使う。`pingstat` は ping の欠落と最大間隔）、[`tests/check-secrets.sh`](../../tests/check-secrets.sh)（秘密の走査）、`/opt/rd-switch/tools/switch-observe.sh`（`$OBS`。カウンタの差分）。

`cycle.py` の CSV の主な列: `T_OP`（操作の時刻）、`E00` 接続開始、`E05` EAP 成功、`E06` KaY 起動、`E09` 送受信 SA 有効、`E12` 最初の ping の応答、`T_DISC`・`DISC_DONE` 切断の操作と完了。区間は `S_AUTH`=E05−E00、`S_KAY`=E06−E05、`S_MKA`=E09−E06、`S_FIRST`=E12−E09、`S_TOTAL`=E12−E00。`E09` は端末の 0.2 秒ごとの確認で検出するので、最大 0.2 秒遅れる。

## 9. 予行で分かったこと

手順の予行（2026-12-18・19）で見つけた、仕様や設計と違う動作。**試験の正式な判定ではない**。製品のコードは変えていない。設計への追加の候補は[試験設計書 11 章](test-design.md#11-現行実装の制限事項と追加設計候補)にまとめた。

| 番号 | 動作 | 関係する項目 |
| --- | --- | --- |
| 1 | **端末を SIGKILL で異常終了させると、再接続できなくなる**。`macsec0` がカーネルに残り、次の起動がそれを使い回すため、SA の作成が失敗する（OSS ログに `link already exists, using it`、`Object exists`）。`ip link del macsec0` で戻る。原因と修正方法は[端末のメニュー操作と障害時の内部動作](../supplicant-operation-and-faults.md)の 5 章 | TC-REL-004 |
| 2 | CAK のファイルに誤りがあっても、端末は起動時に止まらない。認証が成功してポートが開き、MKA の開始の失敗を約 0.2 秒ごとにログへ出し続ける | なし（対象外） |
| 3 | `radius.key` と `client.key` は、グループから読める権限（0640）でも読み込まれる | なし（対象外） |
| 4 | メニュー 0、SIGTERM、異常終了では Logoff を送らず、ポートが開いたまま残る。リンク断でも閉じない | TC-REL-004、全項目の準備 |
| 5 | Message-Authenticator のない RADIUS 要求には応答しないが、ログに理由が出ない | TC-SEC-013 |
| 6 | Switch を起動し直しても、端末は自動で再認証せず、通信は手動の再接続まで戻らない | TC-REL-003 |
| 7 | **両方向に同時に通信すると、鍵の更新や障害がなくても、少数のフレームが失われる**。50 ミリ秒間隔の ping を両方向に 30 秒流すと、2 回で 2,356 個中 28 個が欠け、両端の `rxsc.InPktsLate` の増加の合計も 28 だった。片方向だけなら 589 個中 0。リプレイ保護の窓が 0 なので、順序が少しでも入れ替わったフレームは捨てられる。入れ替わりが起きる理由（複数 CPU での処理と推定）は確かめていない | TC-FUN-004、TC-REL-001〜005、TC-PRF-003〜005 |
| 8 | 片方向だけの障害では、送れている側の検知が、受け取れない側より約 5 秒遅れる | TC-REL-005 |
| 9 | MACsec のデータだけが欠けても、誰も検知しない。端末は `sa-ready` のまま | TC-REL-005 |
| 10 | RADIUS の Accept が失われると、RADIUS のログには許可が残るのに、Switch はポートを開かない | TC-REL-001 |

### 9.1 通信の欠落を数えるとき

上の 7 のため、両方向に流した ping の欠落を、そのまま「鍵の更新や障害のせい」にしない。次の 3 つを必ず行う。

1. 前後で両端の `InPktsLate` を残す: `for n in "$NA" "$NB"; do $n ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' | grep -E '^rxsc.InPkts(OK|Late)='; done`
2. 更新も障害もない状態で、同じ ping を同じ時間流し、欠落の数（対照）を取る
3. 途切れは、欠落の数ではなく「受信の最大間隔」で見る。ばらばらに 1 個ずつ欠けるだけなら、最大間隔は送信間隔の 2〜3 倍に収まる

## 10. 環境の片付け

全部の試験が終わったら行う。**先に証跡を `$EV` から別の場所へ移す**。

```bash
# T1・T2 で 3 → 0、T3・T4 で Ctrl-C をしてから
pgrep -af 'rd-radius|rd-switch|rd-supplicant|iperf3'          # 何も出ないこと
for n in rd-a rd-b rd-sw rd-r; do ip netns del $n; done        # 中の NIC・nft の規則・MACsec IF も消える
ip netns list; ip -br link                                     # rd- で始まる名前空間と veth が残っていないこと
rm -rf /etc/rd_lab/variants /etc/rd_lab/raddb-v2 /run/rd_lab
rm -rf /opt/rd-supplicant-st0? /opt/rd-supplicant-v1
```

もう試験をしないときは、`rm -rf /etc/rd_lab/secrets` で秘密も消す。続けるときは残してよい（2.4 から始める）。
