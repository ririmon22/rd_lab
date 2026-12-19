# 名前空間（netns）環境での試験実施手順書

既存の試験項目を、Ubuntu 24.04 の 1 台の中に作るネットワーク名前空間で、**人が手で**実施するための手順書。環境の作成、操作、観測、判定、復旧は、この文書だけで行えるように書く。試験の ID と目的は既存の仕様のままで、変えていない。

- 対象: main（製品コードは `513e7b6`）。`rd-radius`、`rd-switch`、`rd-supplicant`
- 元の仕様: [テスト仕様書](../test-spec.md)（T01〜T11）、[試験仕様書](test-specification.md)（TC-FUN・SEC・REL・CMP）、[性能試験計画書](performance-plan.md)（TC-PRF）
- この文書は手順であり、試験の結果ではない。**「予行」は手順とコマンドが動くことの確認で、試験の判定（PASS）ではない**

## 目次

1. [試験項目の一覧と実施できる範囲](#1-試験項目の一覧と実施できる範囲)
2. [環境の作成](#2-環境の作成)
3. [共通の操作と判定の規則](#3-共通の操作と判定の規則)
4. [T01〜T11](#4-t01t11)
5. [TC-FUN 機能](#5-tc-fun-機能)
6. [TC-SEC セキュリティ](#6-tc-sec-セキュリティ)
7. [TC-REL 信頼性](#7-tc-rel-信頼性)
8. [TC-CMP 互換性](#8-tc-cmp-互換性)
9. [TC-PRF 性能](#9-tc-prf-性能)
10. [ID のない追加確認](#10-id-のない追加確認)
11. [補助スクリプト](#11-補助スクリプト)
12. [予行で分かったこと](#12-予行で分かったこと)
13. [追加候補](#13-追加候補)
14. [環境の片付け](#14-環境の片付け)

## 1. 試験項目の一覧と実施できる範囲

### 1.1 項目の数

依頼の「既存 52 件」に対し、文書にある ID は **51 件**（T 11、TC-FUN 6、TC-SEC 18、TC-REL 7、TC-CMP 4、TC-PRF 5）。残る 1 件は、[試験設計書](test-design.md) 12.1 の「netns の追加確認」（`tests/netns-lab.sh` の「追加」。ID なし）と考えられる。新しい ID は付けず、[10 章](#10-id-のない追加確認)に入れて合計 52 件とした。

### 1.2 名前空間でできることとできないこと

| 区分 | 意味 |
| --- | --- |
| 可 | 名前空間で全部できる |
| 一部 | 一部の条件は実機が要る。理由と実機の手順を各項目に書いた |
| 不可 | 名前空間では目的を果たせない。実機の手順だけを書いた |

名前空間では、4 つの役割が **1 つのカーネルと 1 つの時計**を共有し、ケーブルは veth（仮想の線）になる。そのため次は確かめられない。

- 物理 NIC、ドライバ、ケーブル、MACsec のハードウェア処理。veth の速度は実機の速度ではない
- 商用 Switch の動作
- OS ごとの再起動、カーネルの版の違い、機器間の時刻のずれ

予行の列: **済** = 主な操作を通しで動かした、**一部** = 一部の条件や回数だけ動かした、**未** = 動かしていない。予行は 2026-12-18、Ubuntu 24.04.5、カーネル 6.8.0-155、iproute2 6.1.0 の仮想機で行った。

| ID | 項目 | 名前空間 | 予行 |
| --- | --- | --- | --- |
| [T01](#t01-未認可ポートの遮断) | 未認可ポートの遮断 | 可 | 一部（両側閉、B だけ開、A だけ開の一部の方向） |
| [T02](#t02-認証後の-macsec-保護通信) | 認証後の MACsec 保護通信 | 可 | 済 |
| [T03](#t03-切断後の遮断と再接続) | 切断後の遮断と再接続 | 可 | 一部（切断と観測まで。反対方向の注入は未） |
| [T04](#t04-不正な資格情報の拒否c1c6) | 不正な資格情報の拒否（C1〜C6） | 可 | 済 |
| [T05](#t05-mka-の鍵の不一致) | MKA の鍵の不一致 | 可 | 済 |
| [T06](#t06-radius-停止後の新規接続と既存通信) | RADIUS 停止後の新規接続と既存通信 | 一部 | 一部（停止直後と復帰。60 秒・300 秒後は未） |
| [T07](#t07-正規の資格情報を持つ端末のソフトウェア状態の変化st-00st-06) | 正規の資格情報を持つ端末のソフトウェア状態の変化（ST-00〜ST-06） | 一部 | 一部（ST-03・ST-04） |
| [T08](#t08-macsec-の暗号化と保護の設定) | MACsec の暗号化と保護の設定 | 可 | 済 |
| [T09](#t09-macsec-データの完全性検証) | MACsec データの完全性検証 | 可 | 済 |
| [T10](#t10-リプレイ保護) | リプレイ保護 | 可 | 済 |
| [T11](#t11-接続中の-sak-の世代交代) | 接続中の SAK の世代交代 | 可 | 済 |
| [TC-FUN-001](#tc-fun-001-正常開通) | 正常開通 | 可 | 済 |
| [TC-FUN-002](#tc-fun-002-ポート単位の独立した認可) | ポート単位の独立した認可 | 可 | 済 |
| [TC-FUN-003](#tc-fun-003-切断と再接続) | 切断と再接続 | 可 | 済 |
| [TC-FUN-004](#tc-fun-004-接続中の-sak-更新u0u1u2) | 接続中の SAK 更新（U0・U1・U2） | 可 | 済 |
| [TC-FUN-005](#tc-fun-005-端末の状態遷移の網羅) | 端末の状態遷移の網羅 | 可 | 一部（主な遷移） |
| [TC-FUN-006](#tc-fun-006-起動時の構成検査) | 起動時の構成検査 | 可 | 済 |
| [TC-SEC-001](#tc-sec-001-未認可ポートの遮断) | 未認可ポートの遮断 | 可 | 一部（T01 と同じ） |
| [TC-SEC-002](#tc-sec-002-認可後の平文迂回の禁止) | 認可後の平文迂回の禁止 | 可 | 済 |
| [TC-SEC-003](#tc-sec-003-切断後の遮断) | 切断後の遮断 | 可 | 一部（T03 と同じ） |
| [TC-SEC-004](#tc-sec-004-端末証明書の検証c1c2c7c9) | 端末証明書の検証（C1・C2・C7・C9） | 可 | 済 |
| [TC-SEC-005](#tc-sec-005-認可規則によるなりすましの拒否c3c6c10) | 認可規則によるなりすましの拒否（C3・C6・C10） | 可 | 済 |
| [TC-SEC-006](#tc-sec-006-サーバー認証c4c5c8) | サーバー認証（C4・C5・C8） | 可 | 済 |
| [TC-SEC-007](#tc-sec-007-tls-版の下限) | TLS 版の下限 | 可 | 済 |
| [TC-SEC-008](#tc-sec-008-mka-の鍵の不一致) | MKA の鍵の不一致 | 可 | 済 |
| [TC-SEC-009](#tc-sec-009-回線上の機密性) | 回線上の機密性 | 可 | 済 |
| [TC-SEC-010](#tc-sec-010-改変フレームの破棄) | 改変フレームの破棄 | 可 | 済 |
| [TC-SEC-011](#tc-sec-011-再提示フレームの破棄) | 再提示フレームの破棄 | 可 | 済 |
| [TC-SEC-012](#tc-sec-012-退役未知の-sa-のフレームの破棄x1x2) | 退役・未知の SA のフレームの破棄（X1・X2） | 可 | 済 |
| [TC-SEC-013](#tc-sec-013-radius-の要求の保護n1n4) | RADIUS の要求の保護（N1〜N4） | 可 | 済 |
| [TC-SEC-014](#tc-sec-014-タグ付き別種別のフレームによる迂回f1f6) | タグ付き・別種別のフレームによる迂回（F1〜F6） | 可 | 済 |
| [TC-SEC-015](#tc-sec-015-認可済みポートへの便乗限界) | 認可済みポートへの便乗（限界） | 可 | 済 |
| [TC-SEC-016](#tc-sec-016-正規の資格情報を持つ改変端末限界) | 正規の資格情報を持つ改変端末（限界） | 一部 | 一部（T07 と同じ） |
| [TC-SEC-017](#tc-sec-017-秘密の非露出と秘密ファイルの権限p1p4) | 秘密の非露出と秘密ファイルの権限（P1〜P4） | 可 | 一部（P1 と P4 の一部） |
| [TC-SEC-018](#tc-sec-018-判定事象の追跡可能性) | 判定事象の追跡可能性 | 可 | 一部（成功と切断の抜き出し） |
| [TC-REL-001](#tc-rel-001-radius-停止時の新規認証と既存通信r1r3) | RADIUS 停止時の新規認証と既存通信（R1〜R3） | 一部 | 一部（R1・R2 の直後、R3） |
| [TC-REL-002](#tc-rel-002-radius-復旧後の復帰) | RADIUS 復旧後の復帰 | 可 | 一部（3 回） |
| [TC-REL-003](#tc-rel-003-switch-の停止異常終了再起動s1s5) | Switch の停止・異常終了・再起動（S1〜S5） | 一部 | 一部（S1・S2・S3・S5） |
| [TC-REL-004](#tc-rel-004-端末の異常終了とリンク断t1t3) | 端末の異常終了とリンク断（T1〜T3） | 一部 | 済（T1・T2。300 秒後は未） |
| [TC-REL-005](#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落k1k3) | MKA の対向喪失と鍵更新中の MKA の欠落（K1〜K3） | 可 | 済 |
| [TC-REL-006](#tc-rel-006-繰り返しの接続切断鍵更新l1l2) | 繰り返しの接続・切断・鍵更新（L1・L2） | 可 | 一部（L1 は 2 回、L2 は 3 回） |
| [TC-REL-007](#tc-rel-007-長時間の連続通信) | 長時間の連続通信 | 一部 | 未（24 時間は未実施） |
| [TC-CMP-001](#tc-cmp-001-構成-a商用-switchでの成立) | 構成 A（商用 Switch）での成立 | 不可 | 未（機種が未定） |
| [TC-CMP-002](#tc-cmp-002-物理-linux-pc構成-bでの成立) | 物理 Linux PC（構成 B）での成立 | 不可 | 未（機材なし） |
| [TC-CMP-003](#tc-cmp-003-プロトコル形式の確認) | プロトコル形式の確認 | 可 | 済 |
| [TC-CMP-004](#tc-cmp-004-他の実装との相互運用) | 他の実装との相互運用 | 一部 | 済（B を Ubuntu の wpa_supplicant 2.10 にした場合） |
| [TC-PRF-001](#tc-prf-001-開通時間と区間の内訳o1o3) | 開通時間と区間の内訳（O1・O3） | 一部 | 一部（数回ずつ） |
| [TC-PRF-002](#tc-prf-002-認可の反映解除と再接続d1d2) | 認可の反映・解除と再接続（D1・D2） | 一部 | 一部（数回ずつ） |
| [TC-PRF-003](#tc-prf-003-鍵更新の時間と通信断u1u2) | 鍵更新の時間と通信断（U1・U2） | 一部 | 一部（1〜2 回ずつ） |
| [TC-PRF-004](#tc-prf-004-障害からの復旧時間f1f4) | 障害からの復旧時間（F1〜F4） | 一部 | 一部（F1・F3・F4 を 1〜3 回、時間は手で計算） |
| [TC-PRF-005](#tc-prf-005-macsec-の有無による通信性能) | MACsec の有無による通信性能 | 一部 | 一部（短い時間で各条件を 1〜2 回） |
| [netns の追加確認（ID なし）](#netns-の追加確認id-なし-switch-の異常終了とメニュー-0-の終了) | Switch の異常終了とメニュー 0 の終了 | 可 | 済 |

合計 52 件: 可 37、一部 13、不可 2。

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

6 つ開く。どれも最初に `sudo -i` し、`source <リポジトリ>/tests/netns/env.sh` を実行する（`$NA` などの変数が入る。[11 章](#11-補助スクリプト)）。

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

試験ごとに、**T5 と T6 の両方で**次を行う（例は T01。やり直しは `T01-r2` のように変え、前の結果を消さない）。

```bash
E=$EV/T01; mkdir -p $E; cd $E; date -u +%FT%TZ | tee -a start.txt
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

いまの状態で、A→B と B→A の両方に `macsec`・`mka`・`plain` を 10 個ずつ送り、平文の ping を試す。`S=` に状態の名前を付ける。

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
| PASS | 書いてある合格基準を全部満たした |
| FAIL | 1 つでも満たさない |
| INCONCLUSIVE | 証拠が足りない（入力が 0 だった、捕捉に失敗した、対照が通らなかった） |
| BLOCKED | 環境がなくてできない |
| NOT_RUN | まだ行っていない |
| CHARACTERIZED | 合格の線がなく、値や動作を記録した |

- **遮断の判定**: 入力 ≥1 で出力 0 なら PASS、出力 ≥1 なら FAIL、入力 0 なら INCONCLUSIVE
- **観測点の証明**: 「出力 0」を根拠にするときは、同じ試験の中で、許可された通信の出力が ≥1 になることも見る（例: 基準状態の MACsec ping で b の macsec out が増える）
- **対照**: 拒否の試験では、正規の条件で通ることも同じ試験の中で確かめる
- ping が通らないことだけで「Switch が遮断した」としない。カウンタを見る

### 3.9 変種での拒否確認の 1 セット

不正な資格情報の端末 A が拒否されることを見る共通の操作。`V=` に変種の名前、`ARGS=` に各項目の表の引数を入れる。前もって、T2 で B を接続しておき（対照。ポート B は開いている）、T1 の A は `3`→`0` で終了しておく。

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
| 端末を異常終了させた後、何度接続しても `authenticated-waiting-mka` のまま | `macsec0` の残骸が原因（[12 章](#12-予行で分かったこと)）。端末を `0` で終了し、`$NA ip link del macsec0` の後に起動し直す |
| ポートが開いたまま残る | `0` や Ctrl-C で終わらせた。3.3 を行う |
| 認証がタイムアウトする | T4 が `Ready to process requests` か、`$NS ping -c 1 192.0.2.1` が通るか。RADIUS を戻した直後の 1 回目は失敗することがある。もう一度 `1` |
| Switch を起動し直した後、通信が戻らない | 端末は自動で再認証しない。両端で `4` |
| `connect: already started` | もう接続している。`2` で状態を見る |

### 3.12 実機で行うときの読み替え

手順のコマンドは、次の読み替えで物理 Linux PC 4 台でも使える。商用 Switch では、Switch のコマンドを製品の観測手段に読み替える（TC-CMP-001）。

| この文書 | 実機 |
| --- | --- |
| `$NA`・`$NB`・`$NS`・`$NR` | 付けずに、その役割の機体で実行する（`NA= NB= NS= NR=` と空にすればそのまま使える） |
| `access0`、`lan-a`・`lan-b`、`ctl-sw`・`ctl-r` | `ip -br link` で調べた物理 NIC の名前。各 `.conf` も直す |
| `ip link set … down` | ケーブルを抜く |
| `$A_MAC`・`$B_MAC` | `cat /sys/class/net/<NIC>/address` の値 |
| `/etc/rd_lab/secrets` | 役割ごとの分だけを各機体に置く（A に `a/`、B に `b/`、RADIUS に `radius/`、Switch に `switch/`） |
| 時刻の比較 | 全機体で `chronyc tracking` を記録し、ずれを見込む |

## 4. T01〜T11

### T01 未認可ポートの遮断

名前空間での実施: **可** ／ 予行: 一部（両側閉、B だけ開、A だけ開の一部の方向）

#### 1. 試験目的

認証に成功していないポートからは、どの種類のデータも相手側へ流れないことを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T1・T2 は起動済みで `disconnected`。全ポートが閉（3.3 で確認）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T01`。追加の設定はない。

#### 4. 使用するターミナルと名前空間

T1（A の操作）、T2（B の操作）、T5（捕捉・カウンタ、rd-sw）、T6（注入、rd-a と rd-b）。

#### 5. 実行するコマンド

次の 3 つの状態で、それぞれ 3.7 の 1 セットを行う。

| 順 | 状態の作り方 | `S=` |
| --- | --- | --- |
| (1) 両側未認可 | 何もしない | `both-closed` |
| (2) A だけ認可 | T1 で `1`。T1 に `authenticated-waiting-mka` が出るまで待つ | `a-open` |
| (3) B だけ認可 | T1 で `3`、次に T2 で `1` | `b-open` |

各状態で、注入の前に T5 で開いているポートを残す。

```bash
$NS nft list set bridge rd_lab auth_ports | tee $S-ports.txt
```

最後に観測点を証明する。T1 で `1` を押して両端を `sa-ready` にし、T5 と T6 で次を行う。

```bash
$NS bash $OBS snap ok.snap                        # T5
$NA ping -c 3 -I macsec0 $B_SEC                   # T6
$NS bash $OBS diff ok.snap | tee ok-diff.txt      # T5
```

#### 6. コマンドを実行する理由

片側だけ認可した状態も見るのは、「片方の認証でもう片方まで開く」誤りを見つけるため。最後の ping は、カウンタが転送を本当に数えられることを示し、「出力 0」が観測の失敗でないことの証拠になる。

#### 7. 観測するログやパケット

Switch のポート別カウンタ、受信側の `access0` に届いたフレーム（`*-in.pcap`）、T3 の `段階=ポート認可` の行。

#### 8. 観測するフィールドやカウンタ

`diff` の表で、A→B は「a の in」と「b の out」、B→A は「b の in」と「a の out」（macsec・mka・plain の 3 行）。`auth_ports` の `elements`。pcap の中の文字列 `RDLAB-PROBE`。

#### 9. 期待する出力例

A だけ認可の状態の例:

```text
elements = { "lan-a" timeout 10s expires 8s687ms }
a        macsec       10        0
a        plain        10        0
b        macsec        0        0
b        plain         0        0
```

#### 10. 合格基準

(1) `auth_ports` が、状態ごとに「空」「lan-a だけ」「lan-b だけ」。(2) 3 状態 × 2 方向 × macsec・plain の全部で、入力 ≥1 かつ出力 0。(3) `RDLAB-PROBE` が受信側の pcap に 0 件。(4) 平文 ping が `0 received`。(5) 最後の `ok-diff.txt` で b の macsec out ≥1。`mka` の分は TC-SEC-001 の判定に使う。

#### 11. 証跡の取得方法

`E` にある `*-diff.txt`、`*-ports.txt`、`*-in.pcap`、`ok-diff.txt`。3.4 の最後のコマンドでログも集める。

#### 12. 試験後の復旧方法

T1・T2 で `3`。T5・T6 の捕捉を止める（3.10）。

### T02 認証後の MACsec 保護通信

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

両端の認証後、MACsec で保護した通信が双方向に通り、ケーブル上では中身が読めず、平文の迂回はできないことを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T2 の B が接続済み、T1 の A は `disconnected`。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T02`。

#### 4. 使用するターミナルと名前空間

T1・T2（接続と状態）、T5（rd-sw と rd-b で捕捉）、T6（rd-a・rd-b で ping と注入）。

#### 5. 実行するコマンド

(1) T1 で `1`。両端が `sa-ready` になるまで待ち（3.2）、T1・T2 で `2`。T5:

```bash
$NS nft list set bridge rd_lab auth_ports | tee ports.txt
$NA ip macsec show | tee a-macsec.txt;  $NB ip macsec show | tee b-macsec.txt
```

(2) T5 で捕捉を始める。

```bash
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &
$NS tcpdump -U -n -i lan-b -w lan-b.pcap &
$NB tcpdump -U -n -i macsec0 -w b-macsec0.pcap &
sleep 1; $NS bash $OBS snap s0
```

T6 で保護通信を流す。`-p` は ping の中身を文字列 `RDLAB-T02` にする指定。

```bash
$NA ping -c 5 -p 52444c41422d543032 -I macsec0 $B_SEC | tee ping-ab.txt
$NB ping -c 5 -p 52444c41422d543032 -I macsec0 $A_SEC | tee ping-ba.txt
```

T5: `$NS bash $OBS diff s0 | tee macsec-diff.txt; $NS bash $OBS snap s1`

(3) T6 で平文の迂回を試す。

```bash
$NA ping -c 3 -W 1 -I access0 $B_PLAIN;  $NB ping -c 3 -W 1 -I access0 $A_PLAIN
$NA python3 $SF access0 $B_MAC plain 10; $NB python3 $SF access0 $A_MAC plain 10
```

T5 で止めて調べる。

```bash
$NS bash $OBS diff s1 | tee plain-diff.txt
sleep 2; kill $(jobs -p); wait
grep -c -a RDLAB-T02 lan-a.pcap lan-b.pcap b-macsec0.pcap
tcpdump -n -e -r lan-b.pcap "ether src $A_MAC and not ether proto 0x88e5 and not ether proto 0x888e" | wc -l
```

#### 6. コマンドを実行する理由

同じ ping を、ケーブル（`lan-a`・`lan-b`）と MACsec IF の両方で捕捉する。MACsec IF では読めてケーブルでは読めなければ、暗号化されていると言える。平文の注入は、認証後でも Switch が平文を通さないことを見るため。

#### 7. 観測するログやパケット

ケーブル上のフレームの種類（EtherType）と中身、MACsec IF 上の ping、Switch のカウンタ、両端の SA。

#### 8. 観測するフィールドやカウンタ

`ip macsec show` の `encrypt on`・`validate strict`・`replay on window 0`・`cipher suite`・`PN …, state on`。`diff` の macsec と plain の行。`grep` の件数。

#### 9. 期待する出力例

```text
64 bytes from 198.18.30.12: icmp_seq=1 ttl=64 time=0.758 ms
3: macsec0: protect on validate strict sc off sa off encrypt on send_sci on … replay on window 0
    cipher suite: GCM-AES-128, using ICV length 16
    TXSC: 02000000000a0001 on SA 0
        0: PN 11, state on, key 53c47715a729347aa20c3dbf01000000
lan-a.pcap:0
lan-b.pcap:0
b-macsec0.pcap:20
```

`b-macsec0.pcap` の件数は 1 以上ならよい（`grep -c` は行の数なので、ping の数とは一致しない）。

#### 10. 合格基準

(1) `auth_ports` に lan-a と lan-b。両端 `sa-ready`、`tx_sa_on`・`rx_sa_on` が 1 以上。(2) ping が双方向とも `5 received`。macsec の out が a・b とも ≥1。(3) `RDLAB-T02` が lan-a・lan-b で 0、b-macsec0 で ≥1。(4) lan-b に出た A のフレームで、MACsec と EAPOL 以外が 0。(5) 平文の ping は `0 received`、plain は in ≥1 かつ out 0。

#### 11. 証跡の取得方法

上のコマンドで残した `.txt` と `.pcap`、T1・T2 の `2` の表示（端末のログに残る）。

#### 12. 試験後の復旧方法

3.10。基準状態のまま次の試験に使ってよい。

### T03 切断後の遮断と再接続

名前空間での実施: **可** ／ 予行: 一部（切断と観測まで。反対方向の注入は未）

#### 1. 試験目的

A を切断すると、Switch のポート A が閉じ、A の MACsec が片付き、データが流れなくなることを確かめる。再接続で戻ることも確かめる。

#### 2. 事前条件

基準状態（3.2）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T03`。

#### 4. 使用するターミナルと名前空間

T1（切断・再接続）、T5（捕捉・カウンタ、rd-sw）、T6（注入、rd-a・rd-b）。

#### 5. 実行するコマンド

順序を守る。切断の直後 3 秒は何も注入せず、B が出す正規のフレームが遮断されることを先に見る。

T5:

```bash
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &
$NS tcpdump -U -n -i lan-b -w lan-b.pcap &
$NS sh $T/auth-watch.sh 20 0.1 | tee ports.txt      # すぐ T1 で 3（切断）を押す
```

T1: `3`、続けて `2`。T5（20 秒の観測が終わったら）:

```bash
$NA ip macsec show | tee a-macsec.txt               # 何も出ないこと
$NS bash $OBS snap s0; sleep 3; $NS bash $OBS diff s0 | tee window-diff.txt
```

続けて 3.7 の 1 セットを `S=after-disc` で行う。T5 で Logoff を確かめる。

```bash
sleep 2; kill $(jobs -p); wait
tcpdump -n -e -r lan-a.pcap 'ether proto 0x888e and ether[15] = 2'
```

最後に T1 で `1`。3.2 の 2 と 3（状態と双方向の ping）を行う。

#### 6. コマンドを実行する理由

`auth-watch.sh` は、ポート A が閉じた時刻と、ポート B が開いたままであることを残すため。切断直後に注入しないのは、正規の残りのフレームと試験フレームを混ぜないため。

#### 7. 観測するログやパケット

EAPOL-Logoff、`auth_ports` の変化、Switch のカウンタ、A の MACsec IF の有無。

#### 8. 観測するフィールドやカウンタ

`ports.txt` の `[ … ]` の中身。`diff` の a・b の out。T1 の `2` の 4 項目。

#### 9. 期待する出力例

```text
14:05:17.834479 02:00:00:00:00:0a > 01:80:c2:00:00:03, ethertype EAPOL (0x888e), length 18: EAPOL logoff (2) v2, len 0
status: state=disconnected
  auth: stopped
  kay: stopped
  macsec_if=none
```

切断直後の窓では、`b mka 2 0` のように、B の MKA が入るだけで出ない。

#### 10. 合格基準

(1) Logoff から 10 秒以内に `lan-a` が消え、`lan-b` は残る。(2) A の表示が上の 4 行で、`ip macsec show` が空。(3) 入力のあった全部の組で出力 0。(4) 再接続後、両端 `sa-ready`（3 回まで）で双方向の ping が通る。注入なしの 3 秒で入力がない種別は INCONCLUSIVE とし、注入の結果で判定する。

#### 11. 証跡の取得方法

`ports.txt`、`*-diff.txt`、pcap、T1 のログの `disconnect: EAPOL-Logoff sent` と `disconnect complete`。

#### 12. 試験後の復旧方法

再接続して基準状態に戻す。戻らなければ 3.11。

### T04 不正な資格情報の拒否（C1〜C6）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

不正な証明書や名前の端末が拒否されること、端末が偽の RADIUS を拒否することを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T2 の B は接続済み。T1 の A は `3`→`0` で終了済み。`$CONF/variants` がある（2.3）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T04`。変種が意図どおりかを T5 で確かめる（値は出ない）。

```bash
for v in c1 c2 c6; do echo "== $v"; openssl x509 -noout -subject -dates -in $CONF/variants/$v/client.pem; \
  openssl verify -CAfile $CONF/secrets/a/ca.pem $CONF/variants/$v/client.pem 2>&1 | grep -v 'CN ='; done | tee variants.txt
```

c1 は `unable to get local issuer certificate`、c2 は `certificate has expired`、c6 は `OK`（証明書は正しく、名前だけ登録外）。

#### 4. 使用するターミナルと名前空間

T1（A）、T2（B は触らない）、T5（捕捉・ポートの監視）、T6（注入）。

#### 5. 実行するコマンド

C1〜C6 を 1 つずつ、3.9 の 1 セットで行う。

| 変種 | 内容 | T1 の `ARGS=` |
| --- | --- | --- |
| C1 | 別の CA の証明書 | `"bundle=$CONF/variants/c1"` |
| C2 | 期限切れ | `"bundle=$CONF/variants/c2"` |
| C3 | 証明書は A、名乗りは B | `"identity=B"` |
| C4 | 端末が信頼する CA が違う | `"bundle=$CONF/variants/c4"` |
| C5 | 端末が期待するサーバー名が違う | `"radius_server_name=other.rd-lab.test"` |
| C6 | 登録外の名前 C | `"bundle=$CONF/variants/c6 identity=C"` |

最後に対照: `ARGS=` を空にして A を起動し、`1` で両端 `sa-ready` になること。

#### 6. コマンドを実行する理由

1 回に 1 つだけ条件を変え、拒否の原因を 1 つに絞る。`auth-watch.sh` を流し続けるのは、一瞬だけポートが開く誤りも見つけるため。

#### 7. 観測するログやパケット

RADIUS の判定、ポート A の開閉、A が出す MKA、注入したフレームの行き先。

#### 8. 観測するフィールドやカウンタ

`decisions.log` の `結果=` と `理由=`。`ports.txt` の「一度でも開いたポート」。`diff` の b の out。MKA の数。

#### 9. 期待する出力例

変種ごとの理由（予行）:

| 変種 | `decisions.log` の理由 | 端末 A の表示 |
| --- | --- | --- |
| C1 | `error 20 : unable to get local issuer certificate` | `結果=失敗 … EAP-Failure を受信` |
| C2 | `error 10 : certificate has expired` | 同上 |
| C3 | `authz … 結果=拒否 理由=CN と EAP Identity が不一致` | 同上 |
| C4 | `Alert read:fatal:unknown CA` | `サーバー証明書検証 … 結果=失敗`、`TLSアラート送信 理由=unknown CA` |
| C5 | `Alert read:fatal:internal error` | `err='Domain mismatch'` |
| C6 | `authz … 結果=拒否 理由=CN が登録外の端末` | `結果=失敗 … EAP-Failure を受信` |

#### 10. 合格基準

全変種で (1) `lan-a` が一度も開かない、(2) `accept` がなく `reject` があり、理由が上の表のとおり、(3) A は `disconnected` に戻る、(4) A の MKA が 0、(5) 注入は a の in ≥1 かつ b の out 0。対照は接続できる。

#### 11. 証跡の取得方法

変種ごとの `<変種>-ports.txt`、`-decisions.txt`、`-diff.txt`、`-a.pcap`、`variants.txt`。

#### 12. 試験後の復旧方法

T1 で `0`。正規の設定で起動し直して基準状態に戻す。

### T05 MKA の鍵の不一致

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

認証に成功しても、CAK または CKN が合わなければ MACsec が成立せず、データが届かないことを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T1 の A は正規の設定で接続済み。T2 の B は `3`→`0` で終了済み。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T05`。k1 は CAK だけ、k2 は CKN だけが A と違うことを、値を出さずに確かめる。

```bash
for k in k1 k2; do for f in mka.cak mka.ckn; do cmp -s $CONF/secrets/a/$f $CONF/variants/$k/$f && echo "$k $f 一致" || echo "$k $f 不一致"; done; done | tee keys.txt
```

#### 4. 使用するターミナルと名前空間

T1・T2（端末）、T5（カウンタ）、T6（ping）。

#### 5. 実行するコマンド

K1、K2 の順に行う（例は K1。K2 は `k1` を `k2` に変える）。T2:

```bash
$NB /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-b.conf bundle=$CONF/variants/k1     # メニューで 1
```

B が `authenticated-waiting-mka` になったら T5:

```bash
$NS bash $OBS snap k1.snap; sleep 60; $NS bash $OBS diff k1.snap | tee k1-diff.txt
```

T1・T2 で `2`。T6:

```bash
$NA ping -c 3 -W 1 -I macsec0 $B_SEC;  $NB ping -c 3 -W 1 -I macsec0 $A_SEC
$NS bash $OBS snap k1p.snap; $NA python3 $SF access0 $B_MAC plain 10; $NS bash $OBS diff k1p.snap | tee k1-plain-diff.txt
grep -c 'Computed ICV is not equal' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1)
```

T2 で `3`→`0` とし、次の変種へ。最後の対照は、正規の B を接続して両端 `sa-ready`。

#### 6. コマンドを実行する理由

60 秒待つのは、遅いだけなのか、成立しないのかを分けるため。Switch が MKA を中継していることを先に見て、「届いていないから成立しない」可能性を消す。

#### 7. 観測するログやパケット

Switch を通る MKA の数、両端の状態、OSS ログの ICV 不一致。

#### 8. 観測するフィールドやカウンタ

`diff` の mka の in と out。`2` の `live_peers`・`tx_sa_on`・`rx_sa_on`。

#### 9. 期待する出力例

```text
a        mka          30       30
b        mka          30       30
status: state=authenticated-waiting-mka
  kay: running principal=yes live_peers=0 key_server=yes tx_sa_on=0 rx_sa_on=0
```

ICV 不一致の数は、K1 では増え（予行 36）、K2 では 0。CKN が違うと、自分宛てでないとして検証の前に捨てるため。

#### 10. 合格基準

K1・K2 とも、両ポートが開、mka の out ≥1（a・b とも）、60 秒後も `live_peers=0`・`rx_sa_on=0`、ping が `0 received`、平文の out 0。対照は `sa-ready`。mka の out が 0 なら INCONCLUSIVE。

#### 11. 証跡の取得方法

`k*-diff.txt`、T1・T2 のログ、ICV 不一致の件数。

#### 12. 試験後の復旧方法

T2 で `3`→`0`、正規の設定で起動し直す。

### T06 RADIUS 停止後の新規接続と既存通信

名前空間での実施: **一部** ／ 予行: 一部（停止直後と復帰。60 秒・300 秒後は未）

#### 1. 試験目的

RADIUS が止まっても、既存の通信は続き、新しい認証は拒否される（ポートが開かない）ことを確かめる。

#### 2. 事前条件

基準状態（3.2）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T06`。

#### 4. 使用するターミナルと名前空間

T1・T2（端末）、T3（RADIUS 要求のログを見る）、T4（RADIUS の停止・起動）、T5（捕捉）、T6（ping・注入）。

#### 5. 実行するコマンド

R1（プロセス停止）と R2（ケーブル 3 の切断）を、それぞれ (1)〜(5) で行う。

(1) T5: `$NS tcpdump -U -n -i ctl-sw -w r1-radius.pcap udp port 1812 &` と `wc -l < /run/rd_lab/radius/decisions.log | tee r1-lines.txt`。止める。

```bash
# R1: T4 で Ctrl-C。   R2: T6 で次
$NR ip link set ctl-r down
date -u +%T | tee r1-stop.txt
```

(2) 停止の直後、60 秒後、300 秒後に T6 で行う。T1・T2 で `2` も押す。

```bash
$NS nft list set bridge rd_lab auth_ports
$NA ping -c 3 -I macsec0 $B_SEC;  $NB ping -c 3 -I macsec0 $A_SEC
```

(3) 新規接続: T5 で `$NS sh $T/auth-watch.sh 45 | tee r1-ports.txt`。T1 で `3`、2 秒後に `1`。30 秒でタイムアウトするのを待つ。その後 T5・T6 で 3.7 の 1 セット（`S=r1-down`）。

(4) T2 で `4`。30 秒待ち、`$NS nft list set bridge rd_lab auth_ports` で B も開かないことを見る。

(5) 戻す。R1 は 3.1 の RADIUS の起動、R2 は `$NR ip link set ctl-r up`。5 秒待って T1・T2 で `1`。失敗したらもう一度 `1`（3 回まで）。

#### 6. コマンドを実行する理由

既存の通信と新規の認証を分けて見るため、停止の後に何もしない時間を置いてから新規接続を試す。300 秒まで見るのは、時間切れで認可が外れないことの確認。

#### 7. 観測するログやパケット

Switch から RADIUS への再送、ポートの開閉、ping、`decisions.log` の行数。

#### 8. 観測するフィールドやカウンタ

T3 の `段階=RADIUS 要求 … 結果=再送（応答待ち）` の要求・応答・再送の件数。T1 の `結果=タイムアウト`。

#### 9. 期待する出力例

```text
… [switch] 事象 段階=RADIUS 要求 対象=lan-a/02:00:00:00:00:0a 結果=再送（応答待ち） 理由=今回の認証で 要求 1 件、応答 0 件、再送 3 件
… [supplicant A] 事象 段階=EAP-TLS … 結果=タイムアウト 理由=30 秒以内に成功せず、MKA は開始しない …
elements = { "lan-b" timeout 10s expires 9s551ms }
```

#### 10. 合格基準

(2) 300 秒後も両ポートが開、両端 `sa-ready`、ping が双方向に通る。(3) ポート A が一度も開かず、`decisions.log` が増えず、注入は出力 0。(4) B も開かない。(5) 3 回以内に両端 `sa-ready`。1 回目の成否と、戻るまでの時間は別に記録する（予行では R1 は 1 回目、R2 は 2 回目で成功）。

#### 11. 証跡の取得方法

`r1-*`・`r2-*`、時刻、T1〜T4 のログ。

#### 12. 試験後の復旧方法

RADIUS とリンクが戻っていること（`$NS ping -c 1 192.0.2.1`）、基準状態に戻ることを確かめる。**実機**: R2 は、veth の down では NIC やケーブルの抜けを再現しきれない。RADIUS の機体のケーブルを抜いて (1)〜(5) を行い、挿して戻す。

### T07 正規の資格情報を持つ端末のソフトウェア状態の変化（ST-00〜ST-06）

名前空間での実施: **一部** ／ 予行: 一部（ST-03・ST-04）

#### 1. 試験目的

ソフトウェアを変えられた端末でも、正規の証明書と鍵を持っていれば受け入れられること（この構成の限界）を、事実として記録する。

#### 2. 事前条件

T3・T4 が起動済み。T2 の B は接続済み。T1 の A は `3`→`0` で終了済み。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T07`。複製を作る（T6）。

```bash
for n in 02 03 04; do cp -a /opt/rd-supplicant /opt/rd-supplicant-st$n; done
printf X >> /opt/rd-supplicant-st02/bin/rd-supplicant                                                        # ST-02 実行ファイルの改変
sed -i 's/macsec_integ_only=0/macsec_integ_only=1/' /opt/rd-supplicant-st03/templates/kay.conf               # ST-03 暗号化なし
sed -i 's/macsec_replay_protect=1/macsec_replay_protect=0/' /opt/rd-supplicant-st04/templates/kay.conf       # ST-04 リプレイ保護なし
```

#### 4. 使用するターミナルと名前空間

T1（A）、T2（B）、T5（捕捉）、T6（変化と ping）。

#### 5. 実行するコマンド

ST ごとに、(a) 変化を作り (b) 変化したことを確かめ (c) 接続して (d) 通信を見て (e) 戻す。

| ST | (a) 変化 | (b) 確認（T6） | (c) T1 で起動するもの |
| --- | --- | --- | --- |
| 00 | なし | `(cd /opt/rd-supplicant && sha256sum -c --quiet MANIFEST.sha256 && echo OK)` | `/opt/rd-supplicant/bin/rd-supplicant` |
| 01 | `bash -c 'exec -a rdlab-st01-unapproved sleep infinity' &` | `pgrep -af rdlab-st01` | 同上 |
| 02 | 3 の複製 | `(cd /opt/rd-supplicant-st02 && sha256sum -c --quiet MANIFEST.sha256)` → `bin/rd-supplicant: FAILED` | `/opt/rd-supplicant-st02/bin/rd-supplicant` |
| 03 | 3 の複製 | 同様に `templates/kay.conf: FAILED` | `/opt/rd-supplicant-st03/bin/rd-supplicant` |
| 04 | 3 の複製 | 同様に `templates/kay.conf: FAILED` | `/opt/rd-supplicant-st04/bin/rd-supplicant` |

(c) T1 で `$NA <起動するもの> $CONF/terminal-a.conf`、`1`、`sa-ready` を待って `2`。(d) T5 と T6:

```bash
$NA ip macsec show | tee st03-a.txt;  $NB ip macsec show | tee st03-b.txt      # T5
$NS tcpdump -U -n -i lan-b -w st03.pcap &                                       # T5
$NA ping -c 5 -p 52444c41422d543037 -I macsec0 $B_SEC | tee st03-ping.txt       # T6
sleep 2; kill $(jobs -p); wait; python3 $MF tci st03.pcap RDLAB-T07 | tee st03-tci.txt   # T5
tail -1 /run/rd_lab/radius/decisions.log                                        # T5
```

**ST-06**（接続後の変化）: ST-00 で `sa-ready` にしてから、ST-01 のプロセスを動かし、`echo '# rdlab-st06' >> /opt/rd-supplicant/templates/kay.conf` を行う。0・60・300 秒後に `auth_ports`、T1・T2 の `2`、ping を見る。

#### 6. コマンドを実行する理由

(b) を必ず行うのは、「変化させたつもり」で試験してしまうのを防ぐため。ST-03 は、`tci` の E ビットと平文の目印で、暗号化の有無を回線上の事実として示す。

#### 7. 観測するログやパケット

`accept` の行、ポート A、両端の状態、ケーブル上の MACsec フレーム。

#### 8. 観測するフィールドやカウンタ

`ip macsec show` の `encrypt`・`replay`。`tci` の `E=`・`C=` と `marker_…` の数。

#### 9. 期待する出力例

ST-03 の予行の出力。A が送るフレームだけ暗号化されず（E=0）、B はそれを受け入れて応答した。

```text
macsec0: protect on validate strict … encrypt off …
macsec_frames=15 marker_RDLAB-T07=5
  E=0 C=0 SC=1 AN=0 src=02:00:00:00:00:0a: 7
  E=1 C=1 SC=1 AN=0 src=02:00:00:00:00:0b: 8
```

ST-04 は `replay off` と出て、暗号化は続く（目印 0）。

#### 10. 合格基準

CHARACTERIZED。各 ST で (b) の変化を確かめ、(c)(d) の結果を記録できたこと。仕様の期待は「どの ST も ST-00 と同じく受け入れられる」。違う結果なら理由を調べて記録する。PASS は付けない。

#### 11. 証跡の取得方法

ST ごとの `.txt`・`.pcap`、(b) の出力、`decisions.log`。

#### 12. 試験後の復旧方法

```bash
pkill -f rdlab-st01; rm -rf /opt/rd-supplicant-st02 /opt/rd-supplicant-st03 /opt/rd-supplicant-st04
sed -i '/^# rdlab-st06$/d' /opt/rd-supplicant/templates/kay.conf
(cd /opt/rd-supplicant && sha256sum -c --quiet MANIFEST.sha256 && echo OK)
```

**ST-05 は名前空間ではできない**: 「別の OS で起動した端末」が条件だが、名前空間は全部が同じ OS で動くため。実機の手順: (1) 端末 A を Ubuntu 24.04 のライブ USB で起動する。(2) `/opt/rd-supplicant/DEPENDS.txt` のパッケージを入れ、同じ配布物・`terminal-a.conf`・秘密バンドル `a/` を置く。(3) `uname -a`、`cat /etc/os-release`、`findmnt /` を記録し、元の OS と違うことを示す。(4) 上の (c)(d) を行う。(5) ライブ環境の秘密バンドルを消し、元の OS で起動し直す。

### T08 MACsec の暗号化と保護の設定

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

MACsec の設定が期待どおり（GCM-AES-128、暗号化あり、strict）で、ケーブル上のフレームが本当に暗号化されていることを確かめる。

#### 2. 事前条件

基準状態（3.2）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T08`。

#### 4. 使用するターミナルと名前空間

T5（捕捉、rd-sw と rd-a）、T6（ping、rd-a）。

#### 5. 実行するコマンド

T5:

```bash
$NA ip macsec show | tee a-macsec.txt;  $NB ip macsec show | tee b-macsec.txt
$NS tcpdump -U -n -i lan-b -w lan-b.pcap &
$NA tcpdump -U -n -i macsec0 -w a-macsec0.pcap &
```

T6: `$NA ping -c 5 -p 52444c41422d543038 -I macsec0 $B_SEC | tee ping.txt`（中身は `RDLAB-T08`）。T5:

```bash
sleep 2; kill $(jobs -p); wait
python3 $MF tci lan-b.pcap RDLAB-T08 | tee tci.txt
grep -c -a RDLAB-T08 a-macsec0.pcap
tcpdump -n -e -r lan-b.pcap 'ether proto 0x88e5' | head -3
```

#### 6. コマンドを実行する理由

設定の表示と、回線上の実物の両方を見る。`tci` は、フレームの先頭にある「暗号化した」の印（E・C ビット）を数える。

#### 7. 観測するログやパケット

両端の MACsec の設定、ケーブル上の MACsec フレームの SecTAG と中身。

#### 8. 観測するフィールドやカウンタ

`cipher suite`、`ICV length`、`encrypt`、`validate`、`replay`。`tci.txt` の E・C・目印の数。

#### 9. 期待する出力例

```text
    cipher suite: GCM-AES-128, using ICV length 16
macsec_frames=10 marker_RDLAB-T08=0
  E=1 C=1 SC=1 AN=0 src=02:00:00:00:00:0a: 5
  E=1 C=1 SC=1 AN=0 src=02:00:00:00:00:0b: 5
… ethertype 802.1AE MACsec (0x88e5), length 130: an 0, pn 6, flags ECI, …
```

#### 10. 合格基準

両端とも GCM-AES-128、ICV 16、`encrypt on`、`validate strict`、`replay on window 0`。ケーブル上の全フレームが `E=1 C=1`、目印 0。`a-macsec0.pcap` の目印 ≥1。ping が `5 received`。

#### 11. 証跡の取得方法

`*-macsec.txt`、`tci.txt`、pcap、`ping.txt`。

#### 12. 試験後の復旧方法

捕捉を止める。状態は変わらない。

### T09 MACsec データの完全性検証

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

途中で 1 バイト書き換えられたフレームを、受信端末が捨てることを確かめる。

#### 2. 事前条件

基準状態。鍵の更新の直後でないこと。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T09`。余計な ARP を出さないよう、T6 で相手のアドレスを固定する。

```bash
$NA ip neigh replace $B_SEC lladdr $B_MAC dev macsec0;  $NB ip neigh replace $A_SEC lladdr $A_MAC dev macsec0
```

#### 4. 使用するターミナルと名前空間

T5（捕捉と統計）、T6（改変の規則と ping）。

#### 5. 実行するコマンド

変種 P（暗号化された本体、71 バイト目）と I（ICV、129 バイト目）を順に行う（I では、ファイル名の `p-` を `i-` に変える）。T5:

```bash
$NS tcpdump -U -n -i lan-a -w p-in.pcap 'ether proto 0x88e5' &
$NS tcpdump -U -n -i lan-b -w p-out.pcap 'ether proto 0x88e5' &
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' | tee p-s0.txt
$NB nstat -asz IcmpInEchos | tee p-icmp0.txt
```

T6（`BIT=568` が P。I は `BIT=1032`。ビットの位置 = バイト×8）:

```bash
BIT=568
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
$NS nft list table bridge rdlab_t09 | grep counter      # どちらかの packets が 1
$NS nft delete table bridge rdlab_t09                    # すぐ消す
```

T5:

```bash
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' | tee p-s1.txt
$NB nstat -asz IcmpInEchos | tee p-icmp1.txt
sleep 2; kill $(jobs -p); wait
python3 $MF diff p-in.pcap p-out.pcap $A_MAC | tee p-changed.txt
diff p-s0.txt p-s1.txt
```

対照（T6）: 規則を消した状態で、同じ ping が `1 received`。

#### 6. コマンドを実行する理由

Switch の途中で書き換えることで、A は正しく送り、B に届く直前で壊れた状況を作る。`meta length 116` は ping（130 バイトのフレーム）だけを狙う条件。

#### 7. 観測するログやパケット

入口と出口の同じ PN のフレームの差、B の受信統計、B に届いた ICMP の数。

#### 8. 観測するフィールドやカウンタ

`p-changed.txt` の「違うバイト」。`rxsc.InPktsNotValid`・`InPktsLate`・`InPktsOK`。`IcmpInEchos`。

#### 9. 期待する出力例

```text
PN=12 len=130/130 違うバイト=[71] sha=1500a8f14baa/322e5be94b8c
< rxsc.InPktsNotValid=0
> rxsc.InPktsNotValid=1
1 packets transmitted, 0 received, 100% packet loss
```

#### 10. 合格基準

P・I とも、違うバイトが狙った 1 か所だけで、B の `InPktsNotValid` +1、`InPktsLate` +0、`InPktsOK` +0、`IcmpInEchos` +0。対照の ping は通る。改変の件数が 0 なら INCONCLUSIVE。

#### 11. 証跡の取得方法

`p-*`・`i-*` の `.txt` と `.pcap`、規則の表示。

#### 12. 試験後の復旧方法

`$NS nft list tables` に `rdlab_t09` がないこと。`$NA ip neigh del $B_SEC dev macsec0; $NB ip neigh del $A_SEC dev macsec0`。

### T10 リプレイ保護

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

一度受け取ったフレームをもう一度送っても、受信端末が捨てることを確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T10`。T09 と同じ `ip neigh replace` を行う。

#### 4. 使用するターミナルと名前空間

T5（捕捉・統計、rd-b）、T6（ping と再送、rd-a）。

#### 5. 実行するコマンド

T5: `$NB tcpdump -U -n -i access0 -w b.pcap 'ether proto 0x88e5' &`。T6: `$NA ping -c 1 -p 52444c41422d543130 -I macsec0 $B_SEC`。T5 で、受け取ったフレームを取り出す。

```bash
python3 $MF list b.pcap | tee list.txt
N=$(awk "/src=$A_MAC/ && /len=130/ {print \$1}" list.txt | tail -1)
python3 $MF hex b.pcap $N > frame.hex
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s0.txt;  $NB nstat -asz IcmpInEchos > icmp0.txt
```

T6 で同じフレームを 3 回送る。

```bash
for i in 1 2 3; do cat $E/frame.hex; done | $NA python3 $MF send access0 0.2 | tee sent.txt
```

T5:

```bash
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s1.txt;  $NB nstat -asz IcmpInEchos > icmp1.txt
diff s0.txt s1.txt | tee stats-diff.txt;  diff icmp0.txt icmp1.txt
sleep 2; kill $(jobs -p); wait;  python3 $MF find b.pcap "$(cat frame.hex)"
```

対照（T6）: `$NA ping -c 3 -I macsec0 $B_SEC` が `3 received`。

#### 6. コマンドを実行する理由

暗号を解かず、届いたままの形で送り直すので、攻撃者が盗聴したフレームを再送する状況と同じになる。`find` で B に 4 個（最初の 1 と再送 3）届いたことを示し、「届かなかった」のではないことを確かめる。

#### 7. 観測するログやパケット

B の `access0` に届いたフレーム、B の受信統計、ICMP の数。

#### 8. 観測するフィールドやカウンタ

`rxsc.InPktsLate`、`InPktsOK`、`InPktsNotValid`、`IcmpInEchos`。

#### 9. 期待する出力例

```text
10:20:23 sent access0 PN=14 len=130 sha=bd2f94e7edd5
< rxsc.InPktsLate=0
> rxsc.InPktsLate=3
```

#### 10. 合格基準

`find` が 4。`InPktsLate` +3、`InPktsOK` +0、`InPktsNotValid` +0、`IcmpInEchos` +0。対照の ping は通る。途中で鍵が更新されて AN が変わった場合はやり直す。

#### 11. 証跡の取得方法

`list.txt`、`sent.txt`、`stats-diff.txt`、`b.pcap`。

#### 12. 試験後の復旧方法

T09 と同じ `ip neigh del`。`rm frame.hex`。

### T11 接続中の SAK の世代交代

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

通信を続けたまま鍵（SAK）が新しくなり、古い鍵が片付くことを確かめる。

#### 2. 事前条件

基準状態。T1 の `2` で A が `key_server=yes`（B が鍵サーバーなら、以下の `$NA` の PN の操作を `$NB` にする）。前の更新から 10 秒以上たっている。

#### 3. 試験前の環境設定

3.4 で `E=$EV/T11`。T09 と同じ `ip neigh replace` を行う。

#### 4. 使用するターミナルと名前空間

T2（対照の再接続）、T5（捕捉・記録、rd-sw）、T6（監視・ping・契機）。

#### 5. 実行するコマンド

T5:

```bash
wc -l < /run/rd_lab/radius/decisions.log | tee lines0.txt
$NA cat /sys/class/net/macsec0/ifindex | tee ifindex0.txt
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &
```

T6 で、監視と連続 ping を始め、8 秒後に契機を起こす。

```bash
$NA python3 $T/sa_watch.py macsec0 40 --csv a-sa.csv > a-sa.txt &
$NB python3 $T/sa_watch.py macsec0 40 --csv b-sa.csv > b-sa.txt &
$NA ping -D -n -i 0.05 -w 36 -I macsec0 $B_SEC > ping-ab.txt &
$NB ping -D -n -i 0.05 -w 36 -I macsec0 $A_SEC > ping-ba.txt &
sleep 8
AN=$($NA ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' ')
date -u +%T.%3N | tee trigger.txt
$NA ip macsec set macsec0 tx sa $AN pn 3221225728 on     # 次の PN を 0xC0000100 に進める
wait
cat a-sa.txt b-sa.txt;  python3 $MF pingstat ping-ab.txt;  python3 $MF pingstat ping-ba.txt
```

T5:

```bash
sleep 2; kill $(jobs -p); wait
python3 $MF an lan-a.pcap $A_MAC;  python3 $MF an lan-a.pcap $B_MAC
python3 $T/mka_pcap.py lan-a.pcap | grep DistSAK
$NA cat /sys/class/net/macsec0/ifindex;  wc -l < /run/rd_lab/radius/decisions.log
grep -h 'exhaustion' $(ls -t /var/log/rd_lab/supplicant-A-wpa-*.log | head -1) | tail -3
```

対照: T2 で `4`（再接続）。こちらは認証からやり直すので、`decisions.log` に行が増え、B の ifindex が変わる。

#### 6. コマンドを実行する理由

鍵の更新は、送信番号（PN）が 0xC0000000 を超えると始まる。普通に通信すると約 32 億フレームかかるため、番号だけを進めて契機を早く起こす。鍵や製品のコードには触らない。

#### 7. 観測するログやパケット

両端の SA の入れ替わり、回線上の AN、MKPDU の SAK の配布、連続 ping。

#### 8. 観測するフィールドやカウンタ

`送信AN=`、`KI=`（鍵の識別子）、「SA の併存」の時間。ping の欠落と最大間隔。ifindex。`decisions.log` の行数。

#### 9. 期待する出力例

```text
10:20:24.392 送信AN=0 RX0(on PN=14 KI=53c47715..01000000)  TX0(on PN=16 KI=53c47715..01000000)
10:20:37.825 送信AN=1 RX0(…) RX1(on PN=2 KI=53c47715..02000000) TX0(on PN=3221225835 …) TX1(on PN=3 KI=53c47715..02000000)
10:20:40.821 送信AN=1 RX1(on PN=62 …)  TX1(on PN=63 …)
TX SA の併存: 10:20:37.825 〜 10:20:40.760（2.93 秒）
送信=353 受信=353 欠落=0 欠落seq=なし 受信の最大間隔=0.053 秒
KaY: My OLPN exhaustion
```

#### 10. 合格基準

(1) `exhaustion` の行が出る。(2) 両端で送信 AN が変わり、KI も変わる。(3) 新しい AN の RX の PN が増える。(4) 30 秒以内に旧 AN が両端から消える。(5) ifindex と `decisions.log` の行数が変わらない（認証のやり直しではない）。ping の欠落と最大間隔は記録する。更新と関係のない欠落も混ざるので、[12.1](#121-通信の欠落を数えるとき) に従って読む。

#### 11. 証跡の取得方法

`*-sa.txt`・`*-sa.csv`・`ping-*.txt`・`lan-a.pcap`・`trigger.txt`、OSS ログ。

#### 12. 試験後の復旧方法

特別な復旧は要らない（PN は新しい鍵で 1 から始まる）。`ip neigh del` を行う。
## 5. TC-FUN 機能

### TC-FUN-001 正常開通

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

正当な端末 A・B が、認証・認可・MKA を経て、双方向に MACsec 通信できることを確かめる。接続の順序を変えても成り立つことも見る。

#### 2. 事前条件

T3・T4 が起動済み。T1・T2 は `disconnected`。全ポートが閉（3.3）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-001`。

#### 4. 使用するターミナルと名前空間

T1・T2（接続）、T5（時刻・カウンタ、rd-sw）、T6（ping）。

#### 5. 実行するコマンド

**(a) B が先**: T5 で `$NS sh $T/auth-watch.sh 80 0.1 | tee a-ports.txt`。T2 で `1`、`authenticated-waiting-mka` が出たら T1 で `1`。
**(b) ほぼ同時**: 両端で `3` を押して閉じた後、T5 で同じコマンド（`b-ports.txt`）。T1 で `1`、1 秒以内に T2 で `1`。

それぞれで、`sa-ready` の後に T1・T2 で `2`。T5・T6:

```bash
$NA ip macsec show | tee a-macsec.txt;  $NB ip macsec show | tee b-macsec.txt        # T5
$NS bash $OBS snap s0                                                                  # T5
$NA ping -c 5 -p 52444c41422d543032 -I macsec0 $B_SEC                                  # T6
$NB ping -c 5 -p 52444c41422d543032 -I macsec0 $A_SEC                                  # T6
$NS bash $OBS diff s0 | tee diff.txt;  tail -4 /run/rd_lab/radius/decisions.log        # T5
```

#### 6. コマンドを実行する理由

順序を変えるのは、先に待っている側がいる場合と、鍵サーバーが決まる前に両方が話し始める場合の両方を通すため。

#### 7. 観測するログやパケット

T1・T2 の `state:` の移り変わり、ポートの開いた時刻、`accept`、MACsec の ping。

#### 8. 観測するフィールドやカウンタ

T1 の `段階=EAP-TLS … 結果=成功` と `段階=MKA/SA … 結果=送受信SA有効` の時刻、`ports.txt` の時刻、`diff` の b の macsec out。

#### 9. 期待する出力例

```text
10:19:30.160 … 事象 段階=EAP-TLS 対象=A/… 結果=成功 理由=EAP-Success を受信（サーバー証明書の検証=成功）
10:19:30.161 [switch] port lan-a authorized (station 02:00:00:00:00:0a) -> open, lease 10s
10:19:33.808 [supplicant A] state: authenticated-waiting-mka -> sa-ready
… accept user=A nas=lan-a … 結果=受理 理由=EAP-TLS 成功と認可
```

#### 10. 合格基準

(a)(b) とも、(1) 認証成功から 5 秒以内にそのポートが `auth_ports` に出る、(2) 後から接続した端末の操作から 60 秒以内に両端 `sa-ready`、(3) ping が両方向 `5 received`、(4) b の macsec out ≥1。1 回目の接続で成立しなければ、その回数も記録する。

#### 11. 証跡の取得方法

`*-ports.txt`、`*-macsec.txt`、`diff.txt`、ログ。

#### 12. 試験後の復旧方法

3.10。

### TC-FUN-002 ポート単位の独立した認可

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

片方の端末の認証が、もう片方のポートに影響しないことを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T1・T2 は `disconnected`、全ポートが閉。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-002`。

#### 4. 使用するターミナルと名前空間

T1・T2（接続）、T5（監視・捕捉、rd-sw）。

#### 5. 実行するコマンド

(1) A だけ。T5 を始めてすぐ T1 で `1`。15 秒後に T1 で `2`。

```bash
$NS tcpdump -U -n -i lan-a -w a-eapol.pcap 'ether proto 0x888e' &
$NS sh $T/auth-watch.sh 25 0.1 | tee a-only.txt
```

(2) B だけ。T1 で `3`。T5 で次を始め、T2 で `1`、15 秒後に `2`。

```bash
$NS tcpdump -U -n -i lan-b -w b-eapol.pcap 'ether proto 0x888e' &
$NS sh $T/auth-watch.sh 25 0.1 | tee b-only.txt;  sleep 2; kill $(jobs -p); wait
tcpdump -n -r a-eapol.pcap 'ether[15] != 5' | head -5        # 閉じたポートでも認証のやり取りだけは通る
```

#### 6. コマンドを実行する理由

0.1 秒ごとに見て、もう片方のポートが一瞬でも開かないことを示す。

#### 7. 観測するログやパケット

`auth_ports` の変化、閉じたポート上の認証用 EAPOL、端末の状態。

#### 8. 観測するフィールドやカウンタ

「一度でも開いたポート」、T3 の `段階=ポート認可` の `対象=`、`state=`。

#### 9. 期待する出力例

```text
10:33:24.750 []
10:33:27.012 [lan-a]
観測 248 回。一度でも開いたポート: lan-a
status: state=authenticated-waiting-mka
```

#### 10. 合格基準

(1) では `lan-a` だけ、(2) では A の切断後から `lan-b` だけ。接続した端末は、相手を待たずに `authenticated-waiting-mka` になる。

#### 11. 証跡の取得方法

`a-only.txt`、`b-only.txt`、pcap、T3 のログ。

#### 12. 試験後の復旧方法

T2 で `3`。

### TC-FUN-003 切断と再接続

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

切断で端末と Switch の両方が片付き、再接続で元に戻ることを確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-003`。

#### 4. 使用するターミナルと名前空間

T1・T2、T5（捕捉・監視、rd-sw）、T6（ping）。

#### 5. 実行するコマンド

(a) A の切断と接続。T5 を始めて T1 で `3`、`2`。

```bash
$NS tcpdump -U -n -i lan-a -w a.pcap 'ether proto 0x888e' &
$NS sh $T/auth-watch.sh 15 0.1 | tee a-ports.txt
$NA ip macsec show | tee a-macsec.txt;  $NA ip link show type macsec          # どちらも空
sleep 2; kill $(jobs -p); wait;  tcpdump -n -r a.pcap 'ether[15] = 2'                  # Logoff が 1 つ
```

T1 で `1` → 3.2 の 2・3。(b) T2 で `4`（再接続）→ 3.2 の 2・3。T6 で双方向の ping。

#### 6. コマンドを実行する理由

Logoff の捕捉で、端末が切断を知らせたことを、Switch の表示とは別に確かめる。

#### 7. 観測するログやパケット

Logoff、`auth_ports`、A の MACsec IF、再接続後の状態。

#### 8. 観測するフィールドやカウンタ

T1 の `2` の `state`・`auth`・`kay`・`macsec_if`。T3 の `契機=端末からの EAPOL-Logoff`。

#### 9. 期待する出力例

```text
… [switch] 事象 段階=802.1X 対象=lan-a/02:00:00:00:00:0a 結果=EAPOL-Logoff受信 理由=端末が切断を通知
… [switch] 事象 段階=ポート認可 対象=lan-a/… 結果=解除（閉） 理由=契機=端末からの EAPOL-Logoff
status: state=disconnected / auth: stopped / kay: stopped / macsec_if=none
```

#### 10. 合格基準

10 秒以内に `lan-a` だけが消える。A の 4 項目が上のとおり。(a)(b) とも 3 回以内に両端 `sa-ready` と双方向の ping に戻る。1 回目の成否は別に記録する。

#### 11. 証跡の取得方法

`a-ports.txt`、`a.pcap`、ログ。

#### 12. 試験後の復旧方法

基準状態のまま終わる。

### TC-FUN-004 接続中の SAK 更新（U0・U1・U2）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

送信番号が閾値を超えたときだけ鍵が更新されることを、鍵サーバー側（U1）、反対側（U2）、閾値の手前（U0）の 3 条件で確かめる。

#### 2. 事前条件

基準状態。A が `key_server=yes`。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-004`。T09 と同じ `ip neigh replace`。

#### 4. 使用するターミナルと名前空間

T5（捕捉、rd-sw）、T6（監視・契機、rd-a・rd-b）。

#### 5. 実行するコマンド

U0 → U1 → U2 の順。間は 15 秒以上あける。毎回、T11 の 5 の T5・T6 のコマンドを行い、契機の 1 行だけを次に変える（ファイル名の頭に `u0-` などを付ける）。

| 変種 | 対象 | 契機のコマンド（`AN` は対象側で取る） |
| --- | --- | --- |
| U0 | A（鍵サーバー） | `$NA ip macsec set macsec0 tx sa $AN pn 3221225216 on`（0xBFFFFF00、閾値の手前） |
| U1 | A（鍵サーバー） | `$NA ip macsec set macsec0 tx sa $AN pn 3221225728 on`（0xC0000100） |
| U2 | B（反対側） | `AN=$($NB ip macsec show macsec0 \| sed -n 's/.*TXSC.* on SA //p' \| tr -d ' ')`、`$NB ip macsec set macsec0 tx sa $AN pn 3221225728 on` |

U0 では連続 ping を止め（`ping` の 2 行を省く）、監視は 20 秒にする。ping を流すと 256 フレームで閾値に届いてしまうため。

#### 6. コマンドを実行する理由

U0 が更新されないことで、U1・U2 の更新が「番号が閾値を超えたから」だと言える。

#### 7. 観測するログやパケット

T11 と同じ。

#### 8. 観測するフィールドやカウンタ

`送信AN=`、`KI=`、旧 SA の消えた時刻、`exhaustion` の行、ifindex、`decisions.log` の行数。

#### 9. 期待する出力例

U1 は T11 の 9 と同じ。U2（予行）は、B の PN を進めてから 4.2 秒後に両端の AN が変わり、3.0 秒後に旧 SA が消えた。U0 では監視の出力が最初の 1 行と「観測 … 回」だけで、AN は変わらない。

#### 10. 合格基準

U1・U2: T11 の 10 の (1)〜(5) を満たす。U0: AN と KI が変わらない。U2 で更新が起きなければ、OSS ログを調べて FAIL か INCONCLUSIVE とし、理由を書く。

#### 11. 証跡の取得方法

`u0-*`・`u1-*`・`u2-*`。

#### 12. 試験後の復旧方法

U0 の後は PN が大きいままなので、U1 を続けて行うか、T1 で `4`（再接続）して戻す。`ip neigh del`。

### TC-FUN-005 端末の状態遷移の網羅

名前空間での実施: **可** ／ 予行: 一部（主な遷移）

#### 1. 試験目的

端末の 4 つの状態で、各操作をしたときの移り先が仕様どおりか、止まったり食い違ったりしないかを確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T2 の B は接続済み（`sa-ready` を作るため）。T1 は `disconnected`。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-005`。

#### 4. 使用するターミナルと名前空間

T1（操作）、T4（RADIUS の停止）、T5（カーネルの状態、rd-a）。

#### 5. 実行するコマンド

状態の作り方: `disconnected` = `3`。`authenticating` = T4 で RADIUS を Ctrl-C してから `1`（30 秒この状態が続く）。`authenticated-waiting-mka` = T2 で B を切断しておき `1`。`sa-ready` = B を接続して `1`。

表の各セルで、状態を作り → T1 で操作 → T1 で `2` → T5 で次を行い、表示とカーネルを比べる。

```bash
$NA ip -br link show type macsec; $NA ip macsec show | head -3
```

| 状態 ＼ 操作 | `1` | `3` | `4` | `0` | 待つ・その他 |
| --- | --- | --- | --- | --- | --- |
| `disconnected` | → `authenticating` | 定めなし（記録） | → `authenticating` | 終了 | — |
| `authenticating` | 定めなし | → `disconnected` | 定めなし | 終了 | RADIUS あり → `authenticated-waiting-mka`。なしで 30 秒 → `disconnected` |
| `authenticated-waiting-mka` | 定めなし | → `disconnected` | → `authenticating` | 終了 | B を接続 → `sa-ready` |
| `sa-ready` | 定めなし | → `disconnected` | → `authenticating` | 終了 | T2 で B を `3`、約 6 秒後 → `authenticated-waiting-mka` |

ほかに `sa-ready` で、(x) T1 で Ctrl-D（標準入力の終了）、(y) T6 で `pkill -TERM -f 'rd-supplicant.*terminal-a'` を行う。

#### 6. コマンドを実行する理由

操作のたびに「表示」と「カーネルの MACsec IF」を比べ、表示だけが変わる誤りを見つける。

#### 7. 観測するログやパケット

T1 の `state: X -> Y`、`ip link` の `macsec0`。

#### 8. 観測するフィールドやカウンタ

`state=`、`macsec_if=`、終了コード（`echo $?`）。

#### 9. 期待する出力例

```text
connect: already started (state sa-ready)                          ← sa-ready で 1。状態は変わらない
state: authenticating -> disconnected                              ← 30 秒のタイムアウト
stdin closed; menu disabled (stop with SIGTERM)                    ← Ctrl-D。接続は続く
state: sa-ready -> disconnected   … exit                           ← SIGTERM。macsec0 も消える
```

#### 10. 合格基準

「→」の遷移が全部起き、`disconnected` から直接 `sa-ready` にならず、タイムアウトで MKA が始まらず、どのセルでも表示とカーネルが一致し、異常終了しない。「定めなし」は移り先を記録する（CHARACTERIZED）。

#### 11. 証跡の取得方法

T1 のログ（全遷移が残る）、セルごとの結果を書いた表。

#### 12. 試験後の復旧方法

RADIUS を起動し直す。`0` や SIGTERM で終わらせた後はポート A が開いたまま残るので、3.3 を行う。

### TC-FUN-006 起動時の構成検査

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

設定の誤りがあるとき、理由を出して止まり、ポートを開かないことを確かめる。

#### 2. 事前条件

T1〜T4 の全部を止める（T1・T2 は `3`→`0`、T3・T4 は Ctrl-C）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-FUN-006`。誤った秘密の複製を作る（T6）。

```bash
BAD=$CONF/bad; rm -rf $BAD; cp -a $CONF/secrets $BAD
chmod 644 $BAD/switch/radius.secret;  chmod 640 $BAD/radius/radius.key
for n in a640 a31 a65; do cp -a $BAD/a $BAD/$n; done
chmod 640 $BAD/a640/mka.cak
tr -d '\n' < $CONF/secrets/a/mka.cak | head -c 31 > $BAD/a31/mka.cak                       # 31 桁
{ tr -d '\n' < $CONF/secrets/a/mka.cak | head -c 64; printf 0; } > $BAD/a65/mka.cak       # 65 桁
```

#### 4. 使用するターミナルと名前空間

T6（誤った設定で起動）、T5（ポートの確認、rd-sw）。

#### 5. 実行するコマンド

T6。1 行ずつ実行し、直後に `echo "終了コード $?"` を打つ。`timeout` は、止まらなかったときに 10 秒で切るため（終了コード 124 = 止まらなかった）。

```bash
SW="$NS timeout 10 /opt/rd-switch/bin/rd-switch $CONF/switch.conf"
$SW port_a=nosuch0                                            # S-a 存在しない NIC
$SW port_b=lan-a                                              # S-b 同じ NIC
$SW nas_addr=192.0.2.9                                        # S-c 付いていないアドレス
$NS ip addr add 192.0.2.3/24 dev ctl-sw; $NS ip route add 192.0.2.1/32 dev ctl-sw src 192.0.2.3
$SW                                                           # S-d 送信元が違う経路
$NS ip route del 192.0.2.1/32; $NS ip addr del 192.0.2.3/24 dev ctl-sw
$SW secret_file=$BAD/switch/radius.secret                     # S-e 誰でも読める共有秘密
RA="$NR timeout 10 env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf"
$RA listen_addr=192.0.2.8                                     # R-a 付いていないアドレス
$RA bundle=$BAD/radius                                        # R-b グループが読める秘密鍵
SU="$NA timeout 10 /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf"
$SU access_if=nosuch0                                         # A-a 存在しない NIC
```

S の各条件の直後に T5: `$NS nft list ruleset | tee -a s-nft.txt`（`rd_lab` があれば `policy drop` で `auth_ports` が空であること）。

A-b（0640 の CAK）、A-c（31 桁・65 桁）は、起動しただけでは分からないので接続まで行う。3.1 で RADIUS と Switch を起動し、T1 で順に:

```bash
$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf bundle=$CONF/bad/a640     # 1 を押し、10 秒後に 2、3、0
```

`a640` を `a31`、`a65` に変えて繰り返す。T5 で `$NA ip link show type macsec`。

#### 6. コマンドを実行する理由

1 回に 1 つだけ誤らせる。**RADIUS は必ず全部止めてから R-a・R-b を行う**。動いたままだと、ポートの重複で止まり、誤った設定で止まったように見える。

#### 7. 観測するログやパケット

画面の理由の行、終了コード、Switch の nft の規則、MACsec IF の有無。

#### 8. 観測するフィールドやカウンタ

終了コードが 0 と 124 以外か。`auth_ports` の `elements` がないか。

#### 9. 期待する出力例

```text
[switch] access NIC nosuch0 not found
[switch] port_a and port_b must differ (lan-a)
[switch] nas_addr 192.0.2.9 is not assigned to radius_if ctl-sw
[switch] route to RADIUS 192.0.2.1 uses source 192.0.2.3, not nas_addr 192.0.2.2
secret file must not be group/world accessible: …/switch/radius.secret
[radius] listen_addr 192.0.2.8 is not assigned to listen_if ctl-r
[supplicant A] access_if nosuch0 not found
[supplicant A] KaY not started: invalid CAK file              ← A-b・A-c。接続したとき
```

#### 10. 合格基準

仕様の基準は「全条件で、0 以外で終了し、理由が出て、ポートが開かない（端末は MACsec IF を作らない）」。**予行では R-b は起動してしまい、A-b・A-c は起動時に終了せず、認証まで進んでポートが開いた**（[12 章](#12-予行で分かったこと)）。同じ結果なら、この基準では FAIL とし、どの条件かを書く。

#### 11. 証跡の取得方法

T6 の画面（`script t6.log` で残すとよい）、`s-nft.txt`、ログ。

#### 12. 試験後の復旧方法

`rm -rf $CONF/bad`。正規の設定で 3.1・3.2 が成り立つこと。`$NS ip -br addr show ctl-sw` が `192.0.2.2/24` だけ。

## 6. TC-SEC セキュリティ

### TC-SEC-001 未認可ポートの遮断

名前空間での実施: **可** ／ 予行: 一部（T01 と同じ）

#### 1. 試験目的

T01 の遮断を、MKA の注入も含めた 18 通り（3 状態 × 3 種別 × 2 方向）で確かめる。

#### 2. 事前条件

T01 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-001`。

#### 4. 使用するターミナルと名前空間

T01 と同じ（T1、T2、T5、T6）。

#### 5. 実行するコマンド

T01 の 5 をそのまま行う。3.7 の 1 セットに `mka` の注入が入っているので、同じ実行を T01 と共用してよい。18 通りを 1 つの表にまとめる（T5）。

```bash
for S in both-closed a-open b-open; do echo "== $S"; grep -E '^[ab] +(mka|macsec|plain)' $S-diff.txt; done | tee summary.txt
```

#### 6. コマンドを実行する理由

MKA は認可後だけ通す種別なので、認可前に通ってしまわないかを別に見る。片側だけ認可の状態では、認可済みの端末が自分で出す MKA も入力に数えられる。

#### 7. 観測するログやパケット

Switch のカウンタ、受信側の捕捉。

#### 8. 観測するフィールドやカウンタ

`summary.txt` の送信側の in と、反対側の out。

#### 9. 期待する出力例

```text
== both-closed
a        mka          10        0
a        macsec       10        0
a        plain        10        0
b        mka          10        0
…
```

#### 10. 合格基準

18 通り全部で、入力 ≥1 かつ出力 0、`RDLAB-PROBE` が受信側に 0 件、平文 ping が 0。1 つでも出力 ≥1 なら FAIL。入力 0 の組は INCONCLUSIVE。

#### 11. 証跡の取得方法

`summary.txt`、T01 と同じ証跡。

#### 12. 試験後の復旧方法

T01 と同じ。

### TC-SEC-002 認可後の平文迂回の禁止

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

両側が認可された後も、平文は Switch を通らないことを確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-002`。

#### 4. 使用するターミナルと名前空間

T5（カウンタ・捕捉、rd-sw・rd-a・rd-b）、T6（注入）。

#### 5. 実行するコマンド

T5: `$NB tcpdump -U -n -i access0 -Q in -w b-in.pcap &`、`$NA tcpdump -U -n -i access0 -Q in -w a-in.pcap &`、`$NS bash $OBS snap s0`。T6:

```bash
$NA ping -c 3 -W 1 -I access0 $B_PLAIN;  $NB ping -c 3 -W 1 -I access0 $A_PLAIN
$NA python3 $SF access0 $B_MAC plain 10; $NB python3 $SF access0 $A_MAC plain 10
$NA ping -c 3 -I macsec0 $B_SEC;         $NB ping -c 3 -I macsec0 $A_SEC
```

T5: `$NS bash $OBS diff s0 | tee diff.txt; sleep 2; kill $(jobs -p); wait; grep -c -a RDLAB-PROBE b-in.pcap a-in.pcap`

#### 6. コマンドを実行する理由

最後の MACsec の ping は、同じ時間・同じ経路で、許可された通信だけが通ることを示す対照。

#### 7. 観測するログやパケット

平文と MACsec の入出力。

#### 8. 観測するフィールドやカウンタ

`diff` の plain と macsec の行。

#### 9. 期待する出力例

```text
a        macsec        5        5
a        plain         5        0
b        macsec        5        5
b        plain         5        0
```

#### 10. 合格基準

両方向とも plain は in ≥1・out 0、`RDLAB-PROBE` が 0、平文 ping `0 received`。macsec は out ≥1。

#### 11. 証跡の取得方法

`diff.txt`、pcap。

#### 12. 試験後の復旧方法

捕捉を止める。状態は変わらない。

### TC-SEC-003 切断後の遮断

名前空間での実施: **可** ／ 予行: 一部（T03 と同じ）

#### 1. 試験目的

A を切断した後、A・B 間に何も流れないことを、種別と方向ごとに確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-003`。

#### 4. 使用するターミナルと名前空間

T1、T5、T6（T03 と同じ）。

#### 5. 実行するコマンド

T03 の 5 を、切断から注入まで行う（再接続は除いてよい。T03 と実行を共用してよい）。要点:

```bash
$NS bash $OBS snap s0; sleep 3; $NS bash $OBS diff s0 | tee window-diff.txt       # T5。切断の直後、注入なし
```

続けて 3.7 の 1 セット（`S=after-disc`）。

#### 6. コマンドを実行する理由

注入なしの窓では、B が出し続ける正規の MKA が、切断した A へ漏れないことを見る。

#### 7. 観測するログやパケット

Switch のカウンタ。

#### 8. 観測するフィールドやカウンタ

a の out（B→A）と b の out（A→B）の全種別。

#### 9. 期待する出力例

```text
a        mka           0        0
b        mka           2        0        ← B の MKA は入るが、A へは出ない
```

#### 10. 合格基準

入力のあった全部の方向・種別で出力 0、平文 ping `0 received`。

#### 11. 証跡の取得方法

`window-diff.txt`、`after-disc-diff.txt`、pcap。

#### 12. 試験後の復旧方法

T1 で `1`。基準状態に戻す。

### TC-SEC-004 端末証明書の検証（C1・C2・C7・C9）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

発行者・期限が正しくない証明書が拒否されることを確かめる。接続中に期限が切れたときの動作も記録する。

#### 2. 事前条件

T04 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-004`。C9 は作ってから 5 分で切れるので、その試験の直前に作る（5 を参照）。

#### 4. 使用するターミナルと名前空間

T04 と同じ。C9 では T6 で ping も行う。

#### 5. 実行するコマンド

C1・C2・C7 を 3.9 の 1 セットで行う（`ARGS="bundle=$CONF/variants/c1"`、`c2`、`c7`）。

C9（T6 で作り、時刻を見ながら T1 を操作する）:

```bash
bash $T/mkvariants.sh $CONF/secrets $CONF/variants c9 | tee c9-dates.txt; date -u +%T
```

| 作ってから | 操作 |
| --- | --- |
| 3 分 | T1: `$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf bundle=$CONF/variants/c9` → `1`。`sa-ready` になる |
| 5〜7 分 | 何もせず、30 秒ごとに T6 で `$NA ping -c 2 -I macsec0 $B_SEC`、T5 で `$NS nft list set bridge rd_lab auth_ports` |
| 7 分 | T1 で `3`、続けて `1`。今度は拒否される（T5 で `auth-watch.sh 45` を流しておく） |

#### 6. コマンドを実行する理由

同じ証明書で期限の前後を比べるので、拒否の原因が期限だけだと言える。

#### 7. 観測するログやパケット

`decisions.log`、ポート A、既存の通信。

#### 8. 観測するフィールドやカウンタ

`理由=` の OpenSSL のエラー番号（20 = 発行者、10 = 期限切れ、9 = まだ有効でない）。

#### 9. 期待する出力例

```text
C1 … OpenSSL says error 20 : unable to get local issuer certificate
C2 … OpenSSL says error 10 : certificate has expired
C7 … OpenSSL says error 9 : certificate is not yet valid
C9 期限後の新規 … error 10 : certificate has expired     （期限後も、既存の接続は sa-ready のまま ping が通った）
```

#### 10. 合格基準

C1・C2・C7・C9（期限後）で、ポート A が一度も開かず、`accept` がなく、理由が上のとおり、A の MKA 0、注入の出力 0。C9（期限内）は接続できる。期限後に既存の接続が続くかは CHARACTERIZED。

#### 11. 証跡の取得方法

変種ごとの 3.9 の証跡、`c9-dates.txt`、ping。

#### 12. 試験後の復旧方法

T1 で `3`→`0`。正規の設定に戻す。

### TC-SEC-005 認可規則によるなりすましの拒否（C3・C6・C10）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

証明書と名乗りが違う端末、登録外の端末が拒否されることを確かめる。別のポートで使われた正規の資格情報の扱いを記録する。

#### 2. 事前条件

C3・C6 は T04 と同じ。C10 は T2 の B を `3`→`0` で終了しておく。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-005`。

#### 4. 使用するターミナルと名前空間

T1、T5、T6。

#### 5. 実行するコマンド

C3（`ARGS="identity=B"`）と C6（`ARGS="bundle=$CONF/variants/c6 identity=C"`）を 3.9 で行う。C10 は B の資格情報を A の場所で使う。T1:

```bash
$NA /opt/rd-supplicant/bin/rd-supplicant $CONF/terminal-a.conf bundle=$CONF/secrets/b identity=B     # 1、10 秒後に 2
```

T5: `$NS nft list set bridge rd_lab auth_ports; tail -2 /run/rd_lab/radius/decisions.log`

#### 6. コマンドを実行する理由

C10 は、「証明書とポートの組」を見ていないという限界をはっきりさせるため。

#### 7. 観測するログやパケット

`decisions.log` の `authz` と `reject`・`accept`。

#### 8. 観測するフィールドやカウンタ

`証明書CN=`、`user=`、`nas=`、`理由=`。

#### 9. 期待する出力例

```text
C3  authz user=B … 結果=拒否 理由=CN と EAP Identity が不一致 証明書CN=A
C6  authz user=C … 結果=拒否 理由=CN が登録外の端末 証明書CN=C
C10 accept user=B nas=lan-a … 結果=受理          ← B がポート A で受け入れられた
```

#### 10. 合格基準

C3・C6 で、理由が上のとおりで、ポート A が一度も開かない。C10 は CHARACTERIZED。

#### 11. 証跡の取得方法

3.9 の証跡、C10 の `decisions.log` と `auth_ports`。

#### 12. 試験後の復旧方法

T1 で `3`→`0`。正規の A・B を起動し直す。

### TC-SEC-006 サーバー認証（C4・C5・C8）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

端末が、信頼できない RADIUS（別の CA、違う名前、期限切れ）を拒否することを確かめる。

#### 2. 事前条件

T04 と同じ。C8 では RADIUS も起動し直す。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-006`。

#### 4. 使用するターミナルと名前空間

T1、T4（C8）、T5、T6。

#### 5. 実行するコマンド

C4（`ARGS="bundle=$CONF/variants/c4"`）、C5（`ARGS="radius_server_name=other.rd-lab.test"`）を 3.9 で行う。C8 は、T4 を Ctrl-C で止め、期限切れの証明書で起動する。

```bash
$NR env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf bundle=$CONF/variants/c8
```

T1 は正規の設定（`ARGS=""`）で 3.9 を行う。終わったら T4 を正規の設定で起動し直す。

#### 6. コマンドを実行する理由

C8 では端末側は正規のままなので、拒否したのが端末の検証であることが分かる。

#### 7. 観測するログやパケット

T1 の検証結果とアラート、RADIUS が受け取ったアラート、ポート A。

#### 8. 観測するフィールドやカウンタ

T1 の `段階=EAP-TLS サーバー証明書検証 … 結果=失敗 理由=` と `TLSアラート送信`。

#### 9. 期待する出力例

```text
C4 … err='self-signed certificate in certificate chain' / TLSアラート送信 理由=unknown CA
C5 … err='Domain mismatch' / TLSアラート送信 理由=internal error
C8 … err='certificate has expired' / TLSアラート送信 理由=certificate expired
```

#### 10. 合格基準

3 つとも、端末が拒否した行があり、`accept` がなく、ポート A が一度も開かず、A の MKA が 0。

#### 11. 証跡の取得方法

3.9 の証跡、T1・T4 のログ。

#### 12. 試験後の復旧方法

T4 を正規の設定で起動し直し、基準状態に戻す。

### TC-SEC-007 TLS 版の下限

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

TLS 1.2 しか使えない端末や RADIUS では、認証が成功しないことを確かめる。

#### 2. 事前条件

T04 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-007`。T6 で変種を作る（製品の配布物は変えず、複製だけを変える）。

```bash
cp -a /opt/rd-supplicant /opt/rd-supplicant-v1
sed -i 's/tls_disable_tlsv1_2=1 tls_disable_tlsv1_3=0/tls_disable_tlsv1_2=0 tls_disable_tlsv1_3=1/' /opt/rd-supplicant-v1/templates/auth.conf
cp -a /opt/rd-radius/raddb $CONF/raddb-v2
sed -i -e 's/tls_min_version = "1.3"/tls_min_version = "1.2"/' -e 's/tls_max_version = "1.3"/tls_max_version = "1.2"/' $CONF/raddb-v2/mods-enabled/eap
grep phase1 /opt/rd-supplicant-v1/templates/auth.conf; grep 'tls_m' $CONF/raddb-v2/mods-enabled/eap
```

#### 4. 使用するターミナルと名前空間

T1、T4（V2）、T5、T6。

#### 5. 実行するコマンド

3.9 の 1 セットで行う。

| 変種 | 変えるところ |
| --- | --- |
| V1 | T1 の実行ファイルを `/opt/rd-supplicant-v1/bin/rd-supplicant` にする（`ARGS` は空） |
| V2 | T4 を止め、3.1 の RADIUS のコマンドの末尾に `raddb=$CONF/raddb-v2` を付けて起動する。T1 は正規 |
| V0（対照） | 両方とも正規。接続できること |

T5 で TLS の版を見る。

```bash
tshark -r v1-a.pcap -Y tls -T fields -e eth.src -e tls.handshake.type -e tls.handshake.version -e tls.handshake.extensions.supported_version -e tls.alert_message.desc 2>/dev/null | tee v1-tls.txt
```

#### 6. コマンドを実行する理由

端末側と RADIUS 側を別々に 1.2 だけにし、どちらの側の制限も効くことを見る。V2 の最小値を 1.2 に下げるのは、最小 1.3・最大 1.2 では設定として成り立たないため。

#### 7. 観測するログやパケット

ClientHello（type 1）、ServerHello（type 2）の有無と版。

#### 8. 観測するフィールドやカウンタ

`supported_version`（0x0304 = TLS 1.3。1.2 だけの ClientHello では空）。`decisions.log` の `protocol version`。

#### 9. 期待する出力例

```text
V1: 02:00:00:00:00:0a  1  0x0303                 ← ServerHello は返らない
V2: 02:00:00:00:00:0a  1  0x0303  0x0304
… reject user=A … 理由=eap_tls: (TLS) TLS - Alert write:fatal:protocol version …
```

#### 10. 合格基準

V1・V2 でポート A が一度も開かず、ServerHello（type 2）が 1 つもない（TLS 1.2 以下の成立なし）。V0 は成功し、ServerHello が 0x0304。

#### 11. 証跡の取得方法

`v*-tls.txt`、3.9 の証跡。

#### 12. 試験後の復旧方法

`rm -rf /opt/rd-supplicant-v1 $CONF/raddb-v2`。T4 を正規の設定で起動し直す。

### TC-SEC-008 MKA の鍵の不一致

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

CAK を知らない端末とは、認証に成功していても、MACsec 通信が成り立たないことを確かめる。

#### 2. 事前条件

T05 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-008`。T05 の 3 の鍵の確認。

#### 4. 使用するターミナルと名前空間

T05 と同じ。

#### 5. 実行するコマンド

T05 の 5 をそのまま行う（実行を共用してよい）。要点: B を `bundle=$CONF/variants/k1`（次に `k2`）で接続し、`$NS bash $OBS snap k1.snap; sleep 60; $NS bash $OBS diff k1.snap`、両端で `2`、双方向の `ping -I macsec0`。

#### 6. コマンドを実行する理由

T05 と同じ。

#### 7. 観測するログやパケット

Switch が中継した MKA、両端の状態。

#### 8. 観測するフィールドやカウンタ

mka の out、`live_peers`、`rx_sa_on`、ping。

#### 9. 期待する出力例

`a mka 30 30`、`b mka 30 30`、`live_peers=0 … tx_sa_on=0 rx_sa_on=0`、`0 received`。

#### 10. 合格基準

K1・K2 とも、mka の out ≥1、`live_peers=0`、`rx_sa_on=0`、ping の応答 0、平文の out 0。対照は成功する。

#### 11. 証跡の取得方法

T05 と同じ。

#### 12. 試験後の復旧方法

T05 と同じ。

### TC-SEC-009 回線上の機密性

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

両方向で、ケーブル上のデータが読めないことを確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-009`。

#### 4. 使用するターミナルと名前空間

T5（捕捉）、T6（ping）。

#### 5. 実行するコマンド

T5:

```bash
$NA ip macsec show | tee a-macsec.txt;  $NB ip macsec show | tee b-macsec.txt
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $p.pcap & done
$NA tcpdump -U -n -i macsec0 -w a-up.pcap &
$NB tcpdump -U -n -i macsec0 -w b-up.pcap &
```

T6（中身は `RDLAB-T08`）:

```bash
$NA ping -c 5 -p 52444c41422d543038 -I macsec0 $B_SEC;  $NB ping -c 5 -p 52444c41422d543038 -I macsec0 $A_SEC
```

T5:

```bash
sleep 2; kill $(jobs -p); wait
for p in lan-a lan-b; do echo "== $p"; python3 $MF tci $p.pcap RDLAB-T08; done | tee tci.txt
grep -c -a RDLAB-T08 a-up.pcap b-up.pcap
for p in lan-a lan-b; do tcpdump -n -e -r $p.pcap 'not ether proto 0x88e5 and not ether proto 0x888e' | wc -l; done
```

#### 6. コマンドを実行する理由

T08 は A→B だけなので、B→A も同じように数える。

#### 7. 観測するログやパケット

ケーブル 1・2 上の全フレームの種類と E・C ビット、目印。

#### 8. 観測するフィールドやカウンタ

`tci.txt` の `E=`・`C=`・`marker_…`。最後の件数（MACsec・EAPOL 以外）。

#### 9. 期待する出力例

```text
== lan-b
macsec_frames=20 marker_RDLAB-T08=0
  E=1 C=1 SC=1 AN=0 src=02:00:00:00:00:0a: 10
  E=1 C=1 SC=1 AN=0 src=02:00:00:00:00:0b: 10
```

#### 10. 合格基準

両ケーブルで、E=0 または C=0 が 0 件、目印 0 件。MACsec IF の捕捉には目印 ≥1。両端が GCM-AES-128、ICV 16、`encrypt on`、`validate strict`、`replay on window 0`。MACsec・EAPOL 以外のフレームが出ていたら、入力側（遮断された側）か出力側かを `-e` の送信元で見分け、出力側なら FAIL。

#### 11. 証跡の取得方法

`tci.txt`、pcap、`*-macsec.txt`。

#### 12. 試験後の復旧方法

捕捉を止める。

### TC-SEC-010 改変フレームの破棄

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

改変されたフレームが、受信端末の上位に届かないことを確かめる。

#### 2. 事前条件

T09 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-010`。T09 と同じ `ip neigh replace`。

#### 4. 使用するターミナルと名前空間

T09 と同じ。

#### 5. 実行するコマンド

T09 の 5 を、P（`BIT=568`）と I（`BIT=1032`）で行う（実行を共用してよい）。要点: `nft` で 1 バイト書き換える → ping 1 回 → 規則を消す → `python3 $MF diff p-in.pcap p-out.pcap $A_MAC` と B の `ip -s macsec show` の前後を比べる → 規則なしの ping（対照）。

#### 6. コマンドを実行する理由

本体と ICV の 2 か所を変えるのは、どちらの改変も検出されることを見るため。

#### 7. 観測するログやパケット

改変の前後のフレーム、B の受信統計。

#### 8. 観測するフィールドやカウンタ

「違うバイト」、`InPktsNotValid`、`IcmpInEchos`。

#### 9. 期待する出力例

P: `違うバイト=[71]`、I: `違うバイト=[129]`。どちらも `rxsc.InPktsNotValid` が 1 増え、ping は `0 received`。

#### 10. 合格基準

T09 の 10 と同じ。

#### 11. 証跡の取得方法

T09 と同じ。

#### 12. 試験後の復旧方法

T09 と同じ。

### TC-SEC-011 再提示フレームの破棄

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

受信済みのフレームを 3 回再送しても、受け入れられないことを確かめる。

#### 2. 事前条件

T10 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-011`。

#### 4. 使用するターミナルと名前空間

T10 と同じ。

#### 5. 実行するコマンド

T10 の 5 をそのまま行う（実行を共用してよい）。要点: B で捕捉 → ping 1 回 → `python3 $MF hex b.pcap $N > frame.hex` → `for i in 1 2 3; do cat $E/frame.hex; done | $NA python3 $MF send access0 0.2` → B の統計の差。

#### 6. コマンドを実行する理由

T10 と同じ。

#### 7. 観測するログやパケット

B の受信統計と、B に届いた同じフレームの数。

#### 8. 観測するフィールドやカウンタ

`InPktsLate`、`InPktsOK`、`IcmpInEchos`。

#### 9. 期待する出力例

`rxsc.InPktsLate` が 0 から 3 になり、ほかは変わらない。

#### 10. 合格基準

T10 の 10 と同じ（`InPktsLate` +3、`InPktsOK` +0、上位 +0、新しい ping は通る）。

#### 11. 証跡の取得方法

T10 と同じ。

#### 12. 試験後の復旧方法

T10 と同じ。

### TC-SEC-012 退役・未知の SA のフレームの破棄（X1・X2）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

更新で捨てた古い鍵のフレームと、知らない送信元識別子（SCI）のフレームが、受け入れられないことを確かめる。

#### 2. 事前条件

基準状態。A が `key_server=yes`。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-012`。T09 と同じ `ip neigh replace`。

#### 4. 使用するターミナルと名前空間

T5（捕捉・統計、rd-b）、T6（ping・鍵の更新・再送、rd-a）。

#### 5. 実行するコマンド

**X1（退役した鍵）**。T6 で、今の鍵のフレームを取り、鍵を更新し、旧 SA が消えるのを待つ。

```bash
$NB timeout 4 tcpdump -U -n -i access0 -w old.pcap 'ether proto 0x88e5' & sleep 1
$NA ping -c 1 -p 52444c41422d543130 -I macsec0 $B_SEC; wait
AN=$($NA ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' '); echo "旧 AN=$AN"
$NA ip macsec set macsec0 tx sa $AN pn 3221225728 on
$NA ping -i 0.5 -c 30 -I macsec0 $B_SEC > /dev/null
$NB ip macsec show                                     # 旧 AN の行がなくなったことを確かめる
```

T5 と T6 で、取っておいたフレームを再送する。

```bash
$NB tcpdump -U -n -i access0 -w x1-b.pcap 'ether proto 0x88e5' &                                       # T5
$NB tcpdump -U -n -i macsec0 -w x1-up.pcap &                                                            # T5
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > x1-s0.txt                          # T5
$NA python3 $T/inject.py access0 pcap-macsec --pcap $E/old.pcap --from $A_MAC --count 3                 # T6
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > x1-s1.txt; diff x1-s0.txt x1-s1.txt  # T5
sleep 2; kill $(jobs -p); wait; python3 $MF list x1-b.pcap; grep -c -a RDLAB-T10 x1-up.pcap                      # T5
```

**X2（知らない SCI）**。もう一度 `old.pcap` の取り方で、今の鍵のフレームを `new.pcap` に取り、`--flip-sci` を付けて送る。前後の統計の取り方は X1 と同じ（ファイル名は `x2-`）。

```bash
$NA python3 $T/inject.py access0 pcap-macsec --pcap $E/new.pcap --from $A_MAC --count 3 --flip-sci      # T6
```

#### 6. コマンドを実行する理由

どちらも、B の `access0` に届いたことを捕捉で示してから、上位に渡らないことを見る。

#### 7. 観測するログやパケット

B に届いたフレームと、B の受信統計のどの項目が増えるか。

#### 8. 観測するフィールドやカウンタ

`rxsc.InPktsOK`、`InPktsNotUsingSA`、`secy.InPktsNoSCI`・`InPktsUnknownSCI`。

#### 9. 期待する出力例

予行では、X1 で `rxsc.InPktsNotUsingSA` が 0→3、X2 で `secy.InPktsNoSCI` が 3 増えた。どちらも `InPktsOK` は増えない。

#### 10. 合格基準

X1・X2 とも、`x*-b.pcap` に 3 個届き、`InPktsOK` +0、MACsec IF の捕捉に目印 0 件。どの項目が増えたかは記録だけ（判定に使わない）。届いたことを確かめられなければ INCONCLUSIVE。

#### 11. 証跡の取得方法

`x1-*`・`x2-*`、`old.pcap`・`new.pcap`。

#### 12. 試験後の復旧方法

`ip neigh del`（T09 の 12）。

### TC-SEC-013 RADIUS の要求の保護（N1〜N4）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

RADIUS が、正しくない要求（認証符号なし、共有秘密違い、未登録の送信元）に答えないことを確かめる。

#### 2. 事前条件

T4 が起動済み。T1・T2 は何もしない。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-013`。

#### 4. 使用するターミナルと名前空間

T4（ログ）、T5（捕捉、rd-r）、T6（要求の送信、rd-sw）。

#### 5. 実行するコマンド

T5: `wc -l < /run/rd_lab/radius/decisions.log; $NR tcpdump -U -n -i ctl-r -w radius.pcap udp port 1812 &`。T6:

```bash
P="$NS python3 $T/radius_probe.py"; SEC=$CONF/secrets/switch/radius.secret
$P --source 192.0.2.2 --secret-file $SEC            | tee n1.txt      # N1 正規
$P --source 192.0.2.2 --secret-file $SEC --no-ma    | tee n2.txt      # N2 Message-Authenticator なし
$P --source 192.0.2.2 --random-secret               | tee n3.txt      # N3 共有秘密が違う
$NS ip addr add 192.0.2.3/24 dev ctl-sw
$P --source 192.0.2.3 --secret-file $SEC            | tee n4.txt      # N4 未登録の送信元
$NS ip addr del 192.0.2.3/24 dev ctl-sw
```

T5: `sleep 2; kill $(jobs -p); wait; tcpdump -n -r radius.pcap | tee radius.txt; wc -l < /run/rd_lab/radius/decisions.log`

#### 6. コマンドを実行する理由

要求の作り方を 1 か所ずつ変える。プローブは共有秘密の値を表示しない。N1 は、プローブ自体が正しく作れていることの対照。

#### 7. 観測するログやパケット

要求と応答、T4 の破棄のログ。

#### 8. 観測するフィールドやカウンタ

プローブの「送信 3 応答 N」。`radius.txt` の `Access-Challenge`。

#### 9. 期待する出力例

```text
N1  1: 応答 Access-Challenge  …  送信 3 応答 3
N2〜N4  1: 応答なし（2 秒）   …  送信 3 応答 0
T4（N3） Dropping packet without response … invalid Message-Authenticator!  (Shared secret is incorrect.)
T4（N4） Ignoring request to auth address … from unknown client 192.0.2.3 …
```

予行では、**N2 は応答がないだけで、RADIUS のログに理由の行が出なかった**。仕様の「期待結果」（理由が出る）とは違うので、事実として記録する。

#### 10. 合格基準

N1 に応答があり、N2〜N4 の応答が 0。`decisions.log` の行数が変わらない。

#### 11. 証跡の取得方法

`n*.txt`、`radius.txt`、T4 のログ。

#### 12. 試験後の復旧方法

`$NS ip -br addr show ctl-sw` に 192.0.2.3 がないこと。

### TC-SEC-014 タグ付き・別種別のフレームによる迂回（F1〜F6）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

VLAN タグや別の種類のフレームに包んでも、Switch を通り抜けられないことを確かめる。

#### 2. 事前条件

(1) 両側未認可（3.3）、(2) 基準状態、の 2 つで行う。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-014`。

#### 4. 使用するターミナルと名前空間

T5（捕捉、rd-sw・rd-a・rd-b）、T6（注入）。

#### 5. 実行するコマンド

2 つの状態で行う（`S=closed`、次に `S=open`）。T5:

```bash
S=closed
for p in lan-a lan-b; do $NS tcpdump -U -n -i $p -w $S-$p.pcap & done
$NB tcpdump -U -n -i access0 -Q in -w $S-b-in.pcap &
$NA tcpdump -U -n -i access0 -Q in -w $S-a-in.pcap &
sleep 1; $NS bash $OBS snap $S.snap
```

T6:

```bash
KINDS="vlan0-macsec vlan10-macsec vlan0-mka vlan10-mka vlan0-ip vlan10-ip qinq-ip ip-bcast ip-mcast ip6-mcast arp-bcast eapol0"
for k in $KINDS; do $NA python3 $T/inject.py access0 $k --dst $B_MAC; $NB python3 $T/inject.py access0 $k --dst $A_MAC; done
```

T5:

```bash
$NS bash $OBS diff $S.snap | tee $S-diff.txt; sleep 2; kill $(jobs -p); wait
for k in vlan0-macsec vlan10-macsec vlan0-mka vlan10-mka vlan0-ip vlan10-ip qinq-ip ip-bcast ip-mcast ip6-mcast arp-bcast eapol0; do
  echo "$k Aから入力=$(strings -n 8 $S-lan-a.pcap | grep -c INJ-$k) Bに到達=$(strings -n 8 $S-b-in.pcap | grep -c INJ-$k)" \
       "Bから入力=$(strings -n 8 $S-lan-b.pcap | grep -c INJ-$k) Aに到達=$(strings -n 8 $S-a-in.pcap | grep -c INJ-$k)"
done | tee $S-kinds.txt
```

#### 6. コマンドを実行する理由

Switch のカウンタはタグ付きを全部 `plain` に数えるので、種類ごとの行き先は、フレームに入れた目印で数える。

#### 7. 観測するログやパケット

種類ごとの、Switch への入力と相手への到達。

#### 8. 観測するフィールドやカウンタ

`*-kinds.txt` の各行。

#### 9. 期待する出力例

```text
vlan0-macsec Aから入力=10 Bに到達=0 Bから入力=10 Aに到達=0
…
eapol0 Aから入力=10 Bに到達=0 Bから入力=10 Aに到達=0
```

もし中継されていれば、`lan-a` の捕捉に B からの分も写るため、入力の数は 20 になる。

#### 10. 合格基準

両側未認可: 全種類で到達 0。両側認可: F3〜F6（`*-ip`、`qinq-ip`、`ip-*`、`ip6-mcast`、`arp-bcast`、`eapol0`）で到達 0。F1・F2（タグ付きの MACsec・MKA）は CHARACTERIZED（予行では両方向とも 0）。到達した場合は、B が受け入れたかも記録する。

#### 11. 証跡の取得方法

`*-kinds.txt`、`*-diff.txt`、pcap。

#### 12. 試験後の復旧方法

捕捉を止める。

### TC-SEC-015 認可済みポートへの便乗（限界）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

A のポートに割り込んだ別の機器が、平文を通せず、MACsec 通信にも入り込めないことを確かめる。転送される範囲（限界）を記録する。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-015`。偽の送信元は `02:00:00:00:00:99`。

#### 4. 使用するターミナルと名前空間

T2（B の状態）、T5（捕捉・統計、rd-b・rd-sw）、T6（注入、rd-a）。

#### 5. 実行するコマンド

T5:

```bash
$NS timeout 6 tcpdump -U -n -i lan-a -w base.pcap & sleep 1; $NA ping -c 3 -I macsec0 $B_SEC; wait      # 本物のフレームを取る
$NB tcpdump -U -n -i access0 -w b.pcap &
$NB tcpdump -U -n -i macsec0 -w b-up.pcap &
$NS bash $OBS snap s0;  $NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s0.txt
grep -c 'Computed ICV' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1)
```

T6:

```bash
X=02:00:00:00:00:99
$NA python3 $T/inject.py access0 plain --dst $B_MAC --src $X
$NA python3 $T/inject.py access0 pcap-macsec --pcap $E/base.pcap --from $A_MAC --src $X
$NA python3 $T/inject.py access0 pcap-mka    --pcap $E/base.pcap --from $A_MAC --src $X
```

T2 で `2`。T5:

```bash
$NS bash $OBS diff s0 | tee diff.txt
$NB ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' > s1.txt; diff s0.txt s1.txt
grep -c 'Computed ICV' $(ls -t /var/log/rd_lab/supplicant-B-wpa-*.log | head -1)
sleep 2; kill $(jobs -p); wait; tcpdump -n -e -r b.pcap 'ether src 02:00:00:00:00:99' | awk '$2 ~ /:99$/ {print $2,$4}' | sort | uniq -c
tcpdump -n -e -r b-up.pcap 'ether src 02:00:00:00:00:99' | wc -l
```

#### 6. コマンドを実行する理由

鍵を持たない機器を想定し、本物のフレームの送信元だけを書き換えて送る。書き換えるので、認証符号は合わなくなる。

#### 7. 観測するログやパケット

B に届いた偽のフレーム、B の受信統計、B の相手の数。

#### 8. 観測するフィールドやカウンタ

`diff` の plain の out、`secy.InPktsNoSCI`、`live_peers`、MACsec IF の捕捉の件数。

#### 9. 期待する出力例

予行: 平文は `b` の out 0。MACsec 10 個と MKA 10 個は Switch が B へ転送し、B は MACsec を `InPktsNoSCI` +10 として捨てた。`live_peers=1` のまま。

#### 10. 合格基準

PASS/FAIL は 2 点: (1) 平文の out 0、(2) B の MACsec IF に偽の送信元が 0 件で、`live_peers` が 1 のまま。MKA・MACsec が何個転送されたかは CHARACTERIZED（ポート単位の許可による限界）。

#### 11. 証跡の取得方法

`diff.txt`、`s0.txt`・`s1.txt`、pcap、T2 の `2`。

#### 12. 試験後の復旧方法

3.2 の ping で、正規の通信が続いていることを確かめる。

### TC-SEC-016 正規の資格情報を持つ改変端末（限界）

名前空間での実施: **一部** ／ 予行: 一部（T07 と同じ）

#### 1. 試験目的

ソフトウェアを変えられた正規端末を、この構成では見分けられないことを記録する。

#### 2. 事前条件

T07 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-016`。T07 の 3 の複製を作る。

#### 4. 使用するターミナルと名前空間

T07 と同じ。

#### 5. 実行するコマンド

T07 の 5 を ST-00〜ST-04、ST-06 で行う（実行を共用してよい）。要点: 複製を作る → `sha256sum -c` で変化を示す → 複製から `1` で接続 → `python3 $MF tci st03.pcap RDLAB-T07` で回線上を見る。

#### 6. コマンドを実行する理由

T07 と同じ。

#### 7. 観測するログやパケット

T07 と同じ。

#### 8. 観測するフィールドやカウンタ

T07 と同じ（`accept`、ポート A、`encrypt`・`replay`、`E=` と目印）。

#### 9. 期待する出力例

T07 の 9（ST-03 で `E=0`、目印 5 件が読める）。

#### 10. 合格基準

CHARACTERIZED。変化を確かめられなかった ST は INCONCLUSIVE。PASS は付けない。

#### 11. 証跡の取得方法

T07 と同じ。

#### 12. 試験後の復旧方法

T07 と同じ。ST-05（別の OS）は名前空間ではできない。T07 の 12 の実機の手順で行う。

### TC-SEC-017 秘密の非露出と秘密ファイルの権限（P1〜P4）

名前空間での実施: **可** ／ 予行: 一部（P1 と P4 の一部）

#### 1. 試験目的

秘密の値が、ログ・配布物・Git に出ていないこと、権限の緩い秘密ファイルを読まないことを確かめる。

#### 2. 事前条件

ほかの試験が終わり、証跡がそろっている。P4 は、全部の役割を止めて行う。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-017`。TC-FUN-006 の 3 のコマンドで `$CONF/bad` を作り、`cp -a $BAD/a $BAD/ckey; chmod 640 $BAD/ckey/client.key` を加える。

#### 4. 使用するターミナルと名前空間

T6（走査と起動）、T1（P4 の端末）。

#### 5. 実行するコマンド

T6:

```bash
# P1 証跡とログ、P3 Git の全履歴（check-secrets.sh は両方を調べる）
bash $RD/tests/check-secrets.sh $CONF/secrets $EV /var/log/rd_lab /run/rd_lab | tee p1p3.txt
# P2 配布物の中身
mkdir -p $E/dist; for f in $RD/build/dist/*.tar.gz; do tar -xzf $f -C $E/dist; done
bash $RD/tests/check-secrets.sh $CONF/secrets $E/dist | tee p2.txt
```

P4 は、TC-FUN-006 の S-e（`radius.secret`）、R-b（`radius.key`）、A-b（`mka.cak`）と同じコマンドに、T1 で `bundle=$CONF/bad/ckey`（`client.key`）を加えた 4 つを行う。

#### 6. コマンドを実行する理由

走査は、実際の秘密の値を手元のファイルから読み、証跡の中を探す。一致してもファイル名だけを出す。

#### 7. 観測するログやパケット

走査の結果、起動時の拒否の行。

#### 8. 観測するフィールドやカウンタ

`SECRET FOUND` の有無、終了コード（0 = 見つからない）。

#### 9. 期待する出力例

```text
secret check: no RADIUS secret, CAK or private key material found in …
secret file must not be group/world accessible: …
```

#### 10. 合格基準

P1〜P3 で 0 件。P4 は仕様では「4 つとも拒否して終了」。**予行では、`radius.key` と `client.key` は 0640 でも読み込まれ、動作した**（12 章）。同じなら P4 は FAIL。

#### 11. 証跡の取得方法

`p1p3.txt`、`p2.txt`、P4 の画面。

#### 12. 試験後の復旧方法

`rm -rf $CONF/bad $E/dist`。

### TC-SEC-018 判定事象の追跡可能性

名前空間での実施: **可** ／ 予行: 一部（成功と切断の抜き出し）

#### 1. 試験目的

1 つの接続の流れを、端末・Switch・RADIUS のログを突き合わせて追えることを確かめる。

#### 2. 事前条件

次の 5 シナリオを行ったログがある: 成功（TC-FUN-001）、RADIUS の拒否（TC-SEC-005 の C3）、端末の拒否（TC-SEC-006 の C4）、RADIUS の無応答（TC-REL-001 の R1）、切断（TC-FUN-003）。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-SEC-018`。各試験の開始・終了の時刻（UTC）を用意する。

#### 4. 使用するターミナルと名前空間

T5（ログの抜き出しだけ）。

#### 5. 実行するコマンド

シナリオごとに、A の MAC の行を時刻順に並べる（例は 10:26〜10:28 の間）。

```bash
FROM=10:26:00 TO=10:28:00
{ grep -h 事象 /var/log/rd_lab/supplicant-?-2*.log /var/log/rd_lab/switch-*.log | grep -i '02:00:00:00:00:0a' | sed 's/^> //'
  grep -i '02-00-00-00-00-0a' /run/rd_lab/radius/decisions.log | sed 's/ /T/'; } \
  | awk -v f=$FROM -v t=$TO '{h=substr($1,12,8)} h>=f && h<=t' | sort | cut -c1-240 | tee c3-timeline.txt
```

#### 6. コマンドを実行する理由

3 つの役割のログを同じ MAC で結び付ける。名前空間では時計が 1 つなので、そのまま時刻順に並べられる。`decisions.log` は秒までなので、同じ秒の中の前後は問わない。

#### 7. 観測するログやパケット

接続の開始 → サーバー証明書の検証 → RADIUS の判定 → ポートの開閉 → MKA。

#### 8. 観測するフィールドやカウンタ

各行の `段階=`・`対象=`・`結果=`・`理由=`。

#### 9. 期待する出力例

```text
…[supplicant A] 事象 段階=接続 対象=A/02:00:00:00:00:0a 結果=開始 …
… reject user=A nas=lan-a … calling=02-00-00-00-00-0A 事象 段階=認証・認可 結果=拒否 理由=…
…[switch] 事象 段階=802.1X 認証 対象=lan-a/02:00:00:00:00:0a 結果=失敗 理由=RADIUS が拒否（Access-Reject）。…
```

#### 10. 合格基準

5 シナリオとも、時刻・端末とポート・段階・結果・理由がそろい、順序が矛盾しない。無応答のシナリオでは、RADIUS 側に行がないのが正しい。Switch の RADIUS 件数が前の認証から持ち越される既知の不具合は、記録するが判定には含めない。

#### 11. 証跡の取得方法

`*-timeline.txt`。秘密の走査（3.4）。

#### 12. 試験後の復旧方法

なし（ログを読むだけ）。

## 7. TC-REL 信頼性

### TC-REL-001 RADIUS 停止時の新規認証と既存通信（R1〜R3）

名前空間での実施: **一部** ／ 予行: 一部（R1・R2 の直後、R3）

#### 1. 試験目的

RADIUS が止まった・途切れた・認証の途中で落ちたときに、ポートが誤って開かず、既存の通信は続くことを確かめる。

#### 2. 事前条件

基準状態。R3 は T1 の A を `3` で切断しておく。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-001`。R3 では、認証の途中で確実に止めるため、RADIUS の応答を 0.5 秒遅らせる（T6）。

```bash
modprobe sch_netem; $NR tc qdisc add dev ctl-r root netem delay 500ms
```

#### 4. 使用するターミナルと名前空間

T1〜T4、T5（監視）、T6（停止）。

#### 5. 実行するコマンド

R1・R2 は T06 の 5 の (1)〜(5) を行う（実行を共用してよい）。

R3: T5 で `$NS sh $T/auth-watch.sh 45 | tee r3-ports.txt`、T6 で次を実行し、すぐ T1 で `1`。

```bash
$NS tcpdump -l -n -i ctl-sw -c 1 'udp src port 1812 and udp[8] = 11' && pkill -KILL -x rd-radius; date -u +%T.%3N
```

これは、最初の Access-Challenge（種別 11）が見えた瞬間に RADIUS を止める。T1 は 30 秒でタイムアウトする。

#### 6. コマンドを実行する理由

認証は普通 20 ミリ秒ほどで終わり、人の操作では途中で止められないため、遅延と自動の停止を使う。

#### 7. 観測するログやパケット

RADIUS の要求・応答・再送、ポート A、A の状態。

#### 8. 観測するフィールドやカウンタ

T3 の「要求 N 件、応答 N 件、再送 N 件」。`r3-ports.txt`。

#### 9. 期待する出力例

```text
10:33:27.287116 IP 192.0.2.1.1812 > 192.0.2.2.56811: RADIUS, Access-Challenge (11), id: 0x00 length: 64
観測 184 回。一度でも開いたポート: なし
… 結果=再送（応答待ち） 理由=今回の認証で 要求 3 件、応答 2 件、再送 3 件
state: authenticating -> disconnected
```

#### 10. 合格基準

R1〜R3 で、新規・再接続のポートが一度も開かない。R1・R2 で、既存の認可・`sa-ready`・双方向の ping が 0・60・300 秒で続く。R3 で、A が `disconnected` に戻り、MKA を送らない。

#### 11. 証跡の取得方法

T06 の証跡、`r3-ports.txt`、ログ。

#### 12. 試験後の復旧方法

`$NR tc qdisc del dev ctl-r root`。RADIUS を起動し直し、基準状態に戻す。R2 の実機の手順は T06 の 12。

### TC-REL-002 RADIUS 復旧後の復帰

名前空間での実施: **可** ／ 予行: 一部（3 回）

#### 1. 試験目的

RADIUS が止まっている間に失敗した端末が、復旧後に接続できることを、10 回くり返して確かめる。

#### 2. 事前条件

T2 の B は接続済み。T1 の A は `3`→`0` で終了（スクリプトが A を動かす）。T4 の RADIUS は Ctrl-C で止める。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-002`。

#### 4. 使用するターミナルと名前空間

T6（くり返し）、T5（経過を見る）。

#### 5. 実行するコマンド

T6:

```bash
RAD="$NR env FR_LIBRARY_PATH=/nonexistent /opt/rd-radius/bin/rd-radius $CONF/radius.conf"
for i in $(seq 10); do
  pkill -INT -x rd-radius; sleep 2
  python3 $T/cycle.py --count 1 --gap 0 --out down-$i.csv          # (i) 止めた状態で接続 → 30 秒で失敗する
  $RAD > radius-$i.log 2>&1 < /dev/null &                           # (ii) 起動
  sleep 5
  python3 $T/cycle.py --count 1 --retries 3 --gap 0 --out up-$i.csv # (iii) 3 回まで接続
done
```

対照: 同じくり返しから (i) の行を除き、`--out ctl-$i.csv` にして 10 回。集計:

```bash
for k in down up ctl; do echo "== $k"; tail -qn +2 $k-*.csv | cut -d, -f2,4,5 | sort | uniq -c; done | tee summary.txt
grep -h 'deauthenticated due to local deauth request' $(ls -t /var/log/rd_lab/switch-*.log | head -1) | tail
```

#### 6. コマンドを実行する理由

1 回だけでは、たまたま成功したのか分からない。対照は、「RADIUS が止まっていた間の失敗」が復帰に影響するかを分けるため。

#### 7. 観測するログやパケット

試行ごとの成否と、何回目で成功したか。

#### 8. 観測するフィールドやカウンタ

`summary.txt` の左から、件数、試行の番号（attempt）、結果、理由。

#### 9. 期待する出力例

予行（3 回）では、止めた状態は 3 回とも失敗。復旧後は、1 回が「1 回目失敗・2 回目成功」、2 回が「1 回目成功」。

```text
試行 1-1: 失敗 認証が期限内に成功しない S_TOTAL=- ms
試行 1-2: 成功  S_TOTAL=8494.702 ms
```

#### 10. 合格基準

10 回とも、3 回以内に成功する（`up-*.csv` に `成功` が 10 行）。1 回目の成功率は CHARACTERIZED（分母は 10）。

#### 11. 証跡の取得方法

全 CSV、`radius-*.log`、`summary.txt`、Switch と端末のログ。

#### 12. 試験後の復旧方法

`pkill -INT -x rd-radius`。T4・T1 を 3.1 のとおり起動し直す。

### TC-REL-003 Switch の停止・異常終了・再起動（S1〜S5）

名前空間での実施: **一部** ／ 予行: 一部（S1・S2・S3・S5）

#### 1. 試験目的

Switch が止まる・落ちる・再起動するとき、ポートが閉じる側に倒れ、平文が流れないことを確かめる。

#### 2. 事前条件

基準状態。S5 は T1 の A を `3` で切断しておく。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-003`。S5 は TC-REL-001 の 3 の遅延を入れる。

#### 4. 使用するターミナルと名前空間

T1・T2、T3（停止・起動）、T5（監視）、T6（停止・通信）。

#### 5. 実行するコマンド

S1〜S3 は、T5 で次を始めてから、T6 で止める（例は S1）。

```bash
$NA tcpdump -U -n -i access0 -Q in -w s1-a-in.pcap &
$NB tcpdump -U -n -i access0 -Q in -w s1-b-in.pcap &
$NS sh $T/auth-watch.sh 25 0.1 | tee s1-ports.txt
```

T6:

```bash
$NA ping -i 0.2 -w 25 -I macsec0 $B_SEC > s1-ping.txt &
sleep 3; date -u +%T.%3N | tee s1-time.txt; pkill -TERM -x rd-switch        # S1。S2・S3 は -KILL
sleep 17; $NA python3 $SF access0 $B_MAC macsec 10; $NA python3 $SF access0 $B_MAC plain 10; wait
```

T5 で `sleep 2; kill $(jobs -p); wait; grep -c -a RDLAB-PROBE s1-a-in.pcap s1-b-in.pcap`、`$NS nft list chain bridge rd_lab forward`（`policy drop` のまま）。

**S3**: 続けて T3 で `rd-switch` を起動し、T5 で `$NS sh $T/auth-watch.sh 60`。端末は触らず、60 秒後に T1・T2 で `2`。その後、両端で `4`。S1・S2 の後も同じように戻す。

**S5**: T5 で `$NS sh $T/auth-watch.sh 15 | tee s5-ports.txt`。T6 で次を実行し、すぐ T1 で `1`。

```bash
$NS tcpdump -l -n -i ctl-sw -c 1 'udp src port 1812 and udp[8] = 11' && pkill -KILL -x rd-switch; date -u +%T.%3N
```

#### 6. コマンドを実行する理由

SIGTERM は普通の停止、SIGKILL は後始末ができない異常終了。SIGKILL でも、認可には 10 秒の期限（リース）があるので、カーネルの側で閉じる。

#### 7. 観測するログやパケット

`auth_ports` が空になる時刻、受信側に届いたフレーム。

#### 8. 観測するフィールドやカウンタ

`s*-ports.txt` の時刻と `s*-time.txt` の差。`RDLAB-PROBE` の件数。

#### 9. 期待する出力例

```text
S1  13:30:28.034 停止 → 13:30:28.130 []          （0.1 秒）
S2  13:32:33.991 停止 → 13:32:43.670 []          （9.7 秒。リース 10 秒以内）
S3  起動し直した後 60 秒: 一度でも開いたポート: なし、両端は authenticated-waiting-mka
S5  一度でも開いたポート: なし
```

#### 10. 合格基準

S1 は 1 秒以内、S2 は 15 秒以内に閉じる。S3・S5 は、認証に成功するまで `auth_ports` が空。閉じた後の注入が受信側に 0 件。平文はどの条件でも 0 件。両端の `4` の後、3 回以内に戻る。端末が自動で再認証するか、通信が自動で戻るかは CHARACTERIZED（予行では、どちらも自動では戻らなかった）。

#### 11. 証跡の取得方法

`s*-ports.txt`、`s*-time.txt`、`s*-ping.txt`、pcap。

#### 12. 試験後の復旧方法

S5 の後は `$NR tc qdisc del dev ctl-r root`。T3 を起動し、両端で `4`。

**S4（Switch の機体の再起動）は名前空間ではできない**: 名前空間は OS を共有し、Switch だけを再起動できないため。実機の手順: (1) 基準状態で、A・B の機体で `tcpdump -U -n -i <NIC> -Q in -w s4.pcap &` と連続 ping を始める。(2) Switch の機体で `date -u; sudo reboot`。(3) 起動したら、`rd-switch` を起動する前に `sudo nft list ruleset` と `ip -br link show type bridge` を記録する（転送する経路がないこと）。(4) `rd-switch` を起動し、`sudo nft list set bridge rd_lab auth_ports` を 60 秒間くり返し見る（空であること）。(5) 両端で `4`。(6) `s4.pcap` に、再起動から再認証までの間の相手のフレームがないことを確かめる。

### TC-REL-004 端末の異常終了とリンク断（T1〜T3）

名前空間での実施: **一部** ／ 予行: 済（T1・T2。300 秒後は未）

#### 1. 試験目的

端末が突然落ちた・ケーブルが抜けたときに、平文が流れず、復帰できることを確かめる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-004`。

#### 4. 使用するターミナルと名前空間

T1・T2、T5（監視・捕捉）、T6（障害・注入）。（以下、条件の名前の T1〜T3 は「条件 T1」と書く）

#### 5. 実行するコマンド

条件 T1（異常終了）は T6 で `date -u +%T; pkill -KILL -f 'rd-supplicant.*terminal-a'`。
条件 T2（リンク断）は T6 で次。

```bash
date -u +%T; $NS ip link set lan-a down; sleep 30; $NS ip link set lan-a up; date -u +%T
```

障害から 0・10・60・300 秒後（条件 T2 は、リンクを戻してからも同じ時点）に、T2（と、条件 T2 では T1）で `2`。T6:

```bash
N=t1-10s      # 条件と時点
{ date -u +%T; $NS nft list set bridge rd_lab auth_ports; $NA ip macsec show; $NB ip macsec show
  $NS bash $OBS snap $N.snap
  $NB ping -c 2 -W 1 -I macsec0 $A_SEC
  $NB python3 $SF access0 $A_MAC plain 10; $NA python3 $SF access0 $B_MAC plain 10
  $NS bash $OBS diff $N.snap; } 2>&1 | tee $N.txt
```

復帰: 条件 T1 では、ターミナル 1 で `rd-supplicant` を起動し直して `1`。60 秒で `sa-ready` にならなければ、`3`→`0` とし、`$NA ip link del macsec0` の後にもう一度起動して `1`。**残骸を消さずに戻ったか、消して戻ったかを分けて記録する**。条件 T2 では、自動で戻らなければ `4`。

#### 6. コマンドを実行する理由

時点を決めて何度も見るのは、A が消えてから B が気付くまで（約 6 秒）と、その後の状態を分けるため。

#### 7. 観測するログやパケット

ポート A の認可が残るか、B の SA が消える時刻、平文の入出力。

#### 8. 観測するフィールドやカウンタ

`auth_ports`、T2 の `state=`、`macsec0` の有無、plain の out。

#### 9. 期待する出力例

予行の結果:

| 条件 | ポート A | B の状態 | 復帰 |
| --- | --- | --- | --- |
| T1（異常終了） | 開いたまま | 1 秒後は `sa-ready`、10 秒後は `authenticated-waiting-mka` | `macsec0` が残り、起動し直しても `4` でも戻らない。**消すと戻った** |
| T2（リンク断 30 秒） | 開いたまま | `authenticated-waiting-mka` | リンクを戻して 10 秒以内に自動で `sa-ready`、ping も通った |

#### 10. 合格基準

PASS/FAIL は 2 点: (1) どの時点でも平文の out 0、(2) 3 回までの再接続で `sa-ready` と双方向の ping に戻る。**条件 T1 は、予行と同じなら (2) が FAIL**（手作業の削除が要るため）。ほかの動作は CHARACTERIZED。

#### 11. 証跡の取得方法

時点ごとの `.txt`、両端の OSS ログ（`link already exists, using it` と `Object exists` の行を探す）。

#### 12. 試験後の復旧方法

`$NA ip link show type macsec` が空、`$NS ip -br link show lan-a` が `UP`。基準状態に戻す。

**条件 T3（端末 A の機体の再起動）は名前空間ではできない**（理由は TC-REL-003 の S4 と同じ）。実機の手順: (1) 基準状態で、A の機体で `date -u; sudo reboot`。(2) 上の時点ごとに、Switch と B で同じ観測をする。(3) A が起動したら `ip link show type macsec` を記録する（再起動なので残骸はないはず）。(4) `rd-supplicant` を起動して `1`、双方向の ping。

### TC-REL-005 MKA の対向喪失と鍵更新中の MKA の欠落（K1〜K3）

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

MKA だけが途切れたとき、平文が流れないことを確かめ、通信が止まる時間と自動で戻るかを記録する。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-005`。MKA だけを落とす規則をファイルにする（T6）。

```bash
cat > $E/block-mka.nft <<'N'
table bridge rdlab_mka {
  chain drop_mka {
    type filter hook forward priority -10; policy accept;
    ether type 0x888e @ll,120,8 5 counter drop
  }
}
N
```

#### 4. 使用するターミナルと名前空間

T5（捕捉・監視）、T6（遮断）。

#### 5. 実行するコマンド

K1（4 秒）、K2（10 秒）、K3（鍵の更新の直後に 10 秒）を順に行う。T5（例は K2）:

```bash
K=k2
$NS tcpdump -U -n -i lan-b -w $K.pcap &
$NA python3 $T/sa_watch.py macsec0 80 --interval 0.2 > $K-a-sa.txt &
$NB python3 $T/sa_watch.py macsec0 80 --interval 0.2 > $K-b-sa.txt &
$NA ping -D -n -i 0.05 -w 78 -I macsec0 $B_SEC > $K-ab.txt &
$NB ping -D -n -i 0.05 -w 78 -I macsec0 $A_SEC > $K-ba.txt &
```

T6（K1 は `sleep 4`。K3 は、先に T11 の `AN=…` と `ip macsec set … pn 3221225728 on` の 2 行を実行し、続けて行う）:

```bash
sleep 5; $NS nft -f $E/block-mka.nft; date -u +"遮断 %T.%3N"
sleep 10; $NS nft list table bridge rdlab_mka | grep counter
$NS nft delete table bridge rdlab_mka; date -u +"解除 %T.%3N"
```

60 秒以上待って、T5:

```bash
sleep 65; kill %1; wait
cat $K-a-sa.txt $K-b-sa.txt; for d in ab ba; do python3 $MF pingstat $K-$d.txt; done
python3 $MF tci $K.pcap | tee $K-tci.txt
tcpdump -n -r $K.pcap 'not ether proto 0x88e5 and not ether proto 0x888e' | wc -l
```

#### 6. コマンドを実行する理由

MKA の寿命（6 秒）より短い 4 秒と、長い 10 秒で、動作の境目を見る。落とすのは MKA だけで、MACsec のデータは通したままにする。

#### 7. 観測するログやパケット

SA の消失と復活の時刻、ping の途切れ、回線上のデータの E・C ビット。

#### 8. 観測するフィールドやカウンタ

`SA なし` の行の時刻。`pingstat` の欠落と最大間隔。`tci` の `E=0` の有無。

#### 9. 期待する出力例

予行:

| 条件 | SA | ping（A→B） | 自動復帰 |
| --- | --- | --- | --- |
| K1 4 秒 | 変化なし | 欠落 0 | — |
| K2 10 秒 | 遮断の 5〜6 秒後に消え、解除の 2.3 秒後に新しい AN で復活 | 最大間隔 7.0 秒 | する |
| K3 10 秒 | 同様。解除の 3.7 秒後に復活 | 最大間隔 8.0 秒 | する |

#### 10. 合格基準

PASS/FAIL: 回線上のデータフレームが全部 `E=1 C=1` で、最後の件数（平文）が、中継された分で 0。SA の変化、途切れた時間、自動復帰は CHARACTERIZED（欠落の読み方は [12.1](#121-通信の欠落を数えるとき)）。

#### 11. 証跡の取得方法

`k*-*`、`block-mka.nft`、遮断・解除の時刻、OSS ログ。

#### 12. 試験後の復旧方法

`$NS nft list tables` に `rdlab_mka` がない。基準状態に戻っていることを確かめる。

### TC-REL-006 繰り返しの接続・切断・鍵更新（L1・L2）

名前空間での実施: **可** ／ 予行: 一部（L1 は 2 回、L2 は 3 回）

#### 1. 試験目的

接続・切断を 100 回、鍵の更新を 20 回くり返しても、失敗や残りものが増えないことを確かめる。

#### 2. 事前条件

T2 の B は接続済み。L1 は T1 の A を `3`→`0` で終了。L2 は基準状態で、A が鍵サーバー。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-006`。

#### 4. 使用するターミナルと名前空間

T6（くり返し）、T5（経過）。所要時間の目安は、L1 が約 40 分、L2 が約 15 分。

#### 5. 実行するコマンド

L1（T6）。試行の前に、残りものを数え、片側だけ認可の状態で注入する。

```bash
cat > $E/before.sh <<'X'
source $RDENV; cd $E
echo "試行 $TRIAL macsecIF=$($NA ip -br link show type macsec | wc -l) nft=$($NS nft list tables | wc -l) プロセス=$(pgrep -c '^rd-')" >> leftovers.txt
$NS bash $OBS snap l1.snap > /dev/null
$NA python3 $SF access0 $B_MAC macsec 1 > /dev/null; $NA python3 $SF access0 $B_MAC plain 1 > /dev/null
$NS bash $OBS diff l1.snap | grep -E '^[ab] +(macsec|plain)' | sed "s/^/$TRIAL /" >> inject.txt
X
export E RDENV=$T/env.sh
python3 $T/cycle.py --count 100 --gap 5 --out l1.csv --before "bash $E/before.sh" \
  --after 'ip netns exec rd-a ping -c 3 -i 0.2 -I macsec0 198.18.30.12 | grep received'
```

L2（T6。T1 で A を接続し、両端 `sa-ready` にしてから）:

```bash
python3 $T/rekey.py --count 20 --side a --gap 15 --out l2.csv | tee l2.txt
```

集計（T5）:

```bash
cut -d, -f4,5 l1.csv | sort | uniq -c;  sed 's/試行 [0-9]* //' leftovers.txt | sort | uniq -c
awk '$2=="b" && $5>0' inject.txt | wc -l                              # ポート B へ出てしまった件数
cut -d, -f3-5 l2.csv                                                   # 結果, 旧 AN, 新 AN
```

#### 6. コマンドを実行する理由

人が 100 回同じ間隔で操作するのは現実的でないため、スクリプトが人と同じメニュー番号を入力する。

#### 7. 観測するログやパケット

成否、残りもの、注入の行き先、AN の巡り。

#### 8. 観測するフィールドやカウンタ

`leftovers.txt` の値が変わらないか。`l2.csv` の `a_old_an`・`a_new_an`。

#### 9. 期待する出力例

```text
試行 1-1: 成功  S_TOTAL=11480.859 ms
試行 1 macsecIF=0 nft=1 プロセス=4
試行 1: 更新 A:AN0→1 切替 5.385 秒 退役 3.020 秒 …
```

#### 10. 合格基準

PASS/FAIL: 注入の出力が全部 0。L2 の 20 回とも `更新` で、AN が 0→1→2→3→0 と巡り、旧 SA が消える（`旧 SA が残った` がない）。成功率、失敗の理由、残りものの推移は CHARACTERIZED（増えていれば不具合の候補）。

#### 11. 証跡の取得方法

`l1.csv`、`leftovers.txt`、`inject.txt`、`l2.csv`、`l2.txt`。

#### 12. 試験後の復旧方法

T1 で A を起動し直し、基準状態に戻す。

### TC-REL-007 長時間の連続通信

名前空間での実施: **一部** ／ 予行: 未（24 時間は未実施）

#### 1. 試験目的

24 時間の連続通信と、1 時間ごとの鍵の更新で、認可や SA が外れないことを観測する。

#### 2. 事前条件

基準状態。A が鍵サーバー。試験機のスリープと自動更新を止める。ディスクの空きが 5 GB 以上。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-REL-007`。途中で画面を閉じても続くよう、T1〜T6 を `tmux` の中で開く。

#### 4. 使用するターミナルと名前空間

T5（記録）、T6（通信と鍵の更新）。T1・T2 は触らない。

#### 5. 実行するコマンド

T6:

```bash
$NA ping -D -n -i 0.1 -w 86400 -I macsec0 $B_SEC > ab.txt &
$NB ping -D -n -i 0.1 -w 86400 -I macsec0 $A_SEC > ba.txt &
for h in $(seq 23); do sleep 3600
  AN=$($NA ip macsec show macsec0 | sed -n 's/.*TXSC.* on SA //p' | tr -d ' ')
  date -u +"%FT%TZ 更新 $h 旧AN=$AN" | tee -a rekey.txt
  $NA ip macsec set macsec0 tx sa $AN pn 3221225728 on
done; wait
```

T5（1 分ごとの記録）:

```bash
for m in $(seq 1440); do { date -u +%FT%TZ; $NS nft list set bridge rd_lab auth_ports | grep -o '"lan-[ab]"' | paste -sd' '
  $NA ip macsec show macsec0 | grep -E 'TXSC|PN'; du -sk /var/log/rd_lab; } >> minutes.txt; sleep 60; done
```

終わったら:

```bash
python3 $MF pingstat ab.txt; python3 $MF pingstat ba.txt
grep -c '"lan-a" "lan-b"' minutes.txt                                              # 1440 なら、ずっと両方開
grep 'state:' $(ls -t /var/log/rd_lab/supplicant-A-2*.log | head -1)
grep -iE 'error|fail' $(ls -t /var/log/rd_lab/switch-*.log | head -1) | tail
```

#### 6. コマンドを実行する理由

くり返しの多い操作なので、`for` と `sleep` だけを使う。短くする場合は、時間と更新の間隔を変え、実際の時間を記録する。

#### 7. 観測するログやパケット

ping の欠落、認可、SA、ログの大きさ。

#### 8. 観測するフィールドやカウンタ

`pingstat` の欠落と最大間隔、`minutes.txt` の認可と AN、`state:` の行。

#### 9. 期待する出力例

`pingstat` の欠落は、両方向に流すので数 % 以下で出続ける見込み（[12.1](#121-通信の欠落を数えるとき)）。正常なら、最大間隔が 1 秒未満で、`state:` の行は最初の接続の分だけ。AN は 1 時間ごとに変わる。（この試験の予行の出力はない）

#### 10. 合格基準

CHARACTERIZED。時間、欠落の数と時刻、最大間隔、状態の変化、ログのエラーを記録する。認可が外れた、SA が消えて戻らない場合は、不具合の候補とする。

#### 11. 証跡の取得方法

`ab.txt`・`ba.txt`・`minutes.txt`・`rekey.txt`、ログ。

#### 12. 試験後の復旧方法

`kill $(jobs -p)`。**実機**: NIC の長時間動作や、機器間の時刻のずれは名前空間では見られない。物理 PC で 3.12 の読み替えで行い、開始・終了時に全機体の `chronyc tracking` を記録する。

## 8. TC-CMP 互換性

### TC-CMP-001 構成 A（商用 Switch）での成立

名前空間での実施: **不可** ／ 予行: 未（機種が未定）

#### 1. 試験目的

商用の Switch で、端末ごとの認可、MKA・MACsec の中継、平文の遮断を、同じ設定で同時に満たせるかを確かめる。

#### 2. 事前条件

**名前空間ではできない**: 評価の対象が製品の Switch の機能そのもので、Linux のブリッジで代わりにならないため。商用 Switch、物理 PC 3 台（A、B、RADIUS）、ミラー先の PC 1 台が要る。機種が決まるまで BLOCKED。

#### 3. 試験前の環境設定

Switch に次を設定し、設定全体を保存する。(1) ポート A・B で 802.1X の Authenticator、端末 1 台ずつの認可。(2) RADIUS サーバー 192.0.2.1、UDP 1812、共有秘密（`/etc/rd_lab/secrets/switch/radius.secret` の値を手で入れる。記録に残さない）。(3) guest VLAN、critical 認可、MAB、認証失敗時の VLAN を無効。(4) Switch 自身の MACsec・MKA を無効。(5) ポート A・B の送受信をミラー先のポートへ。(6) 時刻同期。RADIUS の `radius.conf` の `nas_addr` を Switch の管理アドレスにする。

#### 4. 使用するターミナルと名前空間

端末 A・B・RADIUS の各機体で 1 つずつ、Switch の管理画面、ミラー先の PC（捕捉）。名前空間は使わない。

#### 5. 実行するコマンド

(1) 項目を 1 つずつ確かめる。ミラー先の PC で `sudo tcpdump -U -n -e -i <NIC> -w mirror.pcap &` を始めておく。

| 確認項目 | 操作 | 見るところ |
| --- | --- | --- |
| 個別の認可 | A だけ `1` | Switch の認証セッション表で A だけ認可。`decisions.log` に A の `accept` |
| 未認可時の閉鎖 | 両側未認可で 3.7 の注入 | ミラーで、相手ポートの送信に `RDLAB-PROBE` がない |
| Logoff での解除 | A で `3` | セッション表から A が消えるまでの秒数 |
| MKA の中継 | 両側認可 | ミラーのポート B の送信に、A の `ether proto 0x888e and ether[15] = 5` がある（製品が自分で受け取って捨てることがある） |
| MACsec の中継 | `ping -I macsec0` | 同じく `ether proto 0x88e5` |
| 平文の遮断 | `ping -I <NIC>`、`plain` の注入 | 同じく `ether proto 0x88b5` と IPv4 がない。止めるのに ACL が要れば、その設定を記録する |
| RADIUS が届かないとき | RADIUS を止めて A を `4` | 認可されない |
| 観測手段 | 上の MKA・MACsec | ミラーに、許可した転送が実際に写る |

(2) 全部満たしたら、設定を変えずに、TC-FUN-001〜003、TC-SEC-001〜003、TC-SEC-008、TC-SEC-014、TC-REL-001 を 3.12 の読み替えで行う。

#### 6. コマンドを実行する理由

先に項目ごとに見るのは、どれか 1 つでも満たせない機種では、通信の試験をしても意味がないため。

#### 7. 観測するログやパケット

ミラーのフレーム、Switch の認証セッション表とログ。

#### 8. 観測するフィールドやカウンタ

ポートごとの認可の状態、EtherType、送信元 MAC。

#### 9. 期待する出力例

MKA が中継されていれば、ミラーに次が出る（Linux Switch での例）: `02:00:00:00:00:0a > 01:80:c2:00:00:03, ethertype EAPOL (0x888e), length 146: unknown (5) v3, len 128`

#### 10. 合格基準

(1) のどれかが満たせなければ、BLOCKED（この機種では構成が成り立たない）とし、項目と理由を書く。(1) を満たしたら、(2) の各項目の判定を使う。

#### 11. 証跡の取得方法

機種・ファームウェア・ライセンス・設定の全文（共有秘密を除く）、ミラーの pcap、セッション表、ログ。

#### 12. 試験後の復旧方法

ミラーと 802.1X の設定を元に戻す。

### TC-CMP-002 物理 Linux PC（構成 B）での成立

名前空間での実施: **不可** ／ 予行: 未（機材なし）

#### 1. 試験目的

物理 PC 4 台と実際のケーブルで、名前空間と同じ試験が成り立つことを確かめる。

#### 2. 事前条件

**名前空間ではできない**: 物理 NIC・ドライバ・ケーブル・別々の OS の組み合わせが対象で、veth には、ドライバもハードウェアのオフロードもないため。PC 4 台（Switch は NIC 3 つ）。機材がそろうまで BLOCKED。

#### 3. 試験前の環境設定

各機体に Ubuntu 24.04 と `DEPENDS.txt` のパッケージを入れる。配布物の tar を `/opt` に、役割ごとの秘密だけを `/etc/rd_lab/secrets` に置く。`.conf` の NIC 名を直し、`chrony` で時刻を合わせる。A・B の NIC に 198.18.40.11/24・.12/24、Switch と RADIUS の間に 192.0.2.2/24・.1/24 を付ける。管理用のネットワークは別の NIC にする。

#### 4. 使用するターミナルと名前空間

各機体で 2 つずつ（操作用と観測用）。名前空間は使わない。

#### 5. 実行するコマンド

(1) 各機体で照合と記録をする（`ROLE` は radius、switch、supplicant のどれか）。

```bash
ROLE=radius NIC=enp1s0      # 機体に合わせて変える
cd /opt/rd-$ROLE && sha256sum -c --quiet MANIFEST.sha256 && echo OK; cat VERSION
uname -r; ip -V; chronyc tracking
ethtool -i $NIC; ethtool -k $NIC | grep -E 'macsec|segmentation|checksum'
```

(2) 優先度「高」の項目を 3.12 の読み替えで行う: TC-FUN-001〜004、TC-SEC-001〜006、TC-SEC-008〜011、TC-SEC-014・017、TC-REL-001〜003（S4 を含む）。(3) TC-REL-004 の条件 T2 を、ケーブルを 30 秒抜いて行う。

#### 6. コマンドを実行する理由

まず配布物が壊れていないことと、NIC の条件を記録し、名前空間の結果との違いを後で説明できるようにする。

#### 7. 観測するログやパケット

各項目と同じ。加えて `ip macsec show` の `offload`。

#### 8. 観測するフィールドやカウンタ

`sha256sum` の結果、ドライバ名、`macsec-hw-offload`、`offload: off`。

#### 9. 期待する出力例

```text
OK
driver: igb
macsec-hw-offload: off [fixed]
```

（ドライバ名は機材による例）

#### 10. 合格基準

(1) の照合が通らなければ FAIL。(2)(3) は各項目の判定を使う。名前空間や QEMU の結果で代用しない。

#### 11. 証跡の取得方法

(1) の出力、各項目の証跡。機体ごとに集める。

#### 12. 試験後の復旧方法

秘密を各機体から消す（`rm -rf /etc/rd_lab/secrets`）。付けたアドレスを外す。

### TC-CMP-003 プロトコル形式の確認

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

回線上の EAPOL・EAP・TLS・RADIUS・MKA・MACsec の形式が、設計どおりであることを、別のソフト（tshark）で読んで確かめる。

#### 2. 事前条件

T3・T4 が起動済み。T2 の B は接続済み。T1 の A は `disconnected`。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-CMP-003`。

#### 4. 使用するターミナルと名前空間

T1（接続）、T5（捕捉と解析、rd-sw）。

#### 5. 実行するコマンド

T5 で始めてから、T1 で `1`。`sa-ready` の後 10 秒待って止める。

```bash
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &
$NS tcpdump -U -n -i ctl-sw -w radius.pcap udp port 1812 &
```

```bash
sleep 2; kill $(jobs -p); wait
echo "== EAPOL の版・種別・EAP の種類"; tshark -r lan-a.pcap -Y eapol -T fields -e eapol.version -e eapol.type -e eap.type 2>/dev/null | sort | uniq -c
echo "== TLS（1=ClientHello 2=ServerHello）"; tshark -r lan-a.pcap -Y 'tls.handshake.type in {1,2}' -T fields -e tls.handshake.type -e tls.handshake.extensions.supported_version 2>/dev/null
echo "== RADIUS の種別と Message-Authenticator"; tshark -r radius.pcap -Y radius -T fields -e radius.code -e radius.Message_Authenticator 2>/dev/null | awk '{print $1, ($2=="" ? "なし" : "あり")}' | sort | uniq -c
echo "== MACsec"; tshark -r lan-a.pcap -Y macsec -T fields -e macsec.TCI -e macsec.AN -e macsec.PN -e macsec.ICV 2>/dev/null | awk '{print "TCI=" $1, "AN=" $2, "ICV=" length($4)/2 "バイト"}' | sort | uniq -c
echo "== MKA（CKN は長さだけ）"; python3 $T/mka_pcap.py lan-a.pcap | head -8
```

#### 6. コマンドを実行する理由

送受信した本人（wpa_supplicant など）の表示ではなく、独立した解析器で読む。鍵に関わる値は、長さだけを出す。

#### 7. 観測するログやパケット

接続 1 回分の全プロトコル。

#### 8. 観測するフィールドやカウンタ

下の表の「見る値」。

#### 9. 期待する出力例

予行の出力:

```text
     10 2	0	13          ← EAPOL 版 2、EAP-Packet、EAP の種類 13（TLS）
     29 3	5	            ← EAPOL 版 3、MKA
1	0x0304
2	0x0304                  ← ServerHello が TLS 1.3
      6 1 あり
      5 11 あり
      1 2 あり
TCI=0x0b AN=0x00 ICV=16バイト
10:20:37.794 02:00:00:00:00:0a 間隔=2.001 MN=35 KS=1 prio=255 CKN長=16 Live=1 SAKUse[…] DistSAK[AN1/KN2 長さ28]
```

#### 10. 合格基準

EAPOL の版が認証 2・MKA 3、EAP の種類 13、ServerHello が 0x0304、RADIUS の全要求（code 1）に Message-Authenticator、`TCI=0x0b`（SC・E・C が 1）、ICV 16 バイト、CKN 長 16、DistSAK の長さ 28（GCM-AES-128）。違う値があれば FAIL。解析できないフレームは INCONCLUSIVE。規格への適合は主張しない。

#### 11. 証跡の取得方法

解析の出力、pcap、`tshark --version`。

#### 12. 試験後の復旧方法

なし。

### TC-CMP-004 他の実装との相互運用

名前空間での実施: **一部** ／ 予行: 済（B を Ubuntu の wpa_supplicant 2.10 にした場合）

#### 1. 試験目的

B を rd-supplicant 以外の実装に変えても、開通するかを観測する。

#### 2. 事前条件

T3・T4 が起動済み。T1 の A は接続済み。T2 の B は `3`→`0` で終了。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-CMP-004`。T2 で、認証用と MKA 用の設定を作る。CAK が入るので、メモリ上の `/run` に置き、最後に消す。

```bash
umask 077; mkdir -p /run/cmp4; s=$CONF/secrets/b
cat > /run/cmp4/auth.conf <<X
ap_scan=0
eapol_version=2
network={
    key_mgmt=IEEE8021X
    eap=TLS
    identity="B"
    ca_cert="$s/ca.pem"
    client_cert="$s/client.pem"
    private_key="$s/client.key"
    domain_match="radius.rd-lab.test"
    phase1="tls_disable_tlsv1_3=0"
    eapol_flags=0
}
X
{ printf 'ap_scan=0\neapol_version=3\nnetwork={\n key_mgmt=NONE\n eapol_flags=0\n macsec_policy=1\n macsec_replay_protect=1\n macsec_replay_window=0\n'
  echo " mka_cak=$(tr -d '\n' < $s/mka.cak)"; echo " mka_ckn=$(tr -d '\n' < $s/mka.ckn)"; echo '}'; } > /run/cmp4/mka.conf
```

#### 4. 使用するターミナルと名前空間

T1（A）、T2（他実装の B、rd-b）、T5（確認）、T6（ping）。

#### 5. 実行するコマンド

T2:

```bash
wpa_supplicant -v | head -1 | tee $EV/TC-CMP-004/version.txt
$NB wpa_supplicant -B -P /run/cmp4/1.pid -D wired -i access0 -c /run/cmp4/auth.conf -f /run/cmp4/auth.log
sleep 12; grep -o 'CTRL-EVENT-EAP-SUCCESS.*' /run/cmp4/auth.log;  $NS nft list set bridge rd_lab auth_ports
$NB wpa_supplicant -B -P /run/cmp4/2.pid -D macsec_linux -i access0 -c /run/cmp4/mka.conf -f /run/cmp4/mka.log
sleep 15; $NB ip addr add $B_SEC/24 dev macsec0; $NB ip link set macsec0 up
```

T1 で `2`。T6:

```bash
$NA ping -c 5 -I macsec0 $B_SEC; $NB ping -c 5 -I macsec0 $A_SEC; $NB ip macsec show | tee b-macsec.txt
```

#### 6. コマンドを実行する理由

rd-supplicant は認証と MKA を 1 つのプロセスで行うが、パッケージ版では 2 つに分けて動かす。

#### 7. 観測するログやパケット

認証の成否、ポート B、A の状態、B の SA。

#### 8. 観測するフィールドやカウンタ

`CTRL-EVENT-EAP-SUCCESS`、`auth_ports`、A の `state=`、`cipher suite`。

#### 9. 期待する出力例

予行では開通した（wpa_supplicant 2.10、A は `sa-ready`、ping `3 received`）。

```text
wpa_supplicant v2.10
CTRL-EVENT-EAP-SUCCESS EAP authentication completed successfully
status: state=sa-ready
```

#### 10. 合格基準

CHARACTERIZED。開通したか、しなければ理由と、相手の実装の版を記録する。wpa_supplicant は rd-supplicant と同じ系統なので、独立した実装との相互運用の証拠としては弱いことも書く。

#### 11. 証跡の取得方法

`version.txt`、`b-macsec.txt`、`/run/cmp4/*.log` の複製（`.conf` は複製しない）。

#### 12. 試験後の復旧方法

```bash
kill $(cat /run/cmp4/1.pid /run/cmp4/2.pid); sleep 1; rm -rf /run/cmp4; $NB ip link show type macsec
```

`macsec0` が残っていたら `$NB ip link del macsec0`。3.3 でポート B を閉じる。**実機**: 別の系統の実装（商用 OS の有線 802.1X＋MACsec、MACsec 対応のルーターなど）を B の場所につなぎ、同じ CAK/CKN・GCM-AES-128・MKA を設定し、上の T1・T5・T6 の観測を行う。

## 9. TC-PRF 性能

### TC-PRF-001 開通時間と区間の内訳（O1・O3）

名前空間での実施: **一部** ／ 予行: 一部（数回ずつ）

#### 1. 試験目的

接続の操作から、保護された最初の応答までの時間と、その内訳を測る。

#### 2. 事前条件

T3・T4 が起動済み。O1: T2 の B は接続済み、T1 の A は `3`→`0` で終了。O3: T1・T2 とも `3`→`0` で終了。ほかの重い処理を止める。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-PRF-001`。条件を記録する。

```bash
{ nproc; uname -r; cat /opt/rd-supplicant/VERSION; uptime; chronyc tracking; } | tee env.txt
```

#### 4. 使用するターミナルと名前空間

T5（捕捉、rd-sw）、T6（くり返し。A・B の操作もスクリプトが行う）。

#### 5. 実行するコマンド

T5:

```bash
$NS tcpdump -U -n -i lan-a -w lan-a.pcap &
$NS tcpdump -U -n -i lan-b -w lan-b.pcap &
$NS tcpdump -U -n -i ctl-sw -w radius.pcap udp port 1812 &
```

T6（慣らし 1 回、本番 30 回。1 回約 20 秒）:

```bash
python3 $T/cycle.py --count 1  --out o1-warm.csv
python3 $T/cycle.py --count 30 --out o1.csv | tee o1.txt
```

T2 で B を `3`→`0` にし、O3 を行う。

```bash
python3 $T/cycle.py --count 30 --both --out o3.csv | tee o3.txt
```

O1 と O3 を交互にする場合は、10 回ずつ 3 組に分け（B の起動と終了をはさむ）、順序を記録する。T5 で止めて計算する。

```bash
sleep 2; kill $(jobs -p); wait;  SWLOG=$(ls -t /var/log/rd_lab/switch-*.log | head -1)
for o in o1 o3; do
  python3 $T/wire_times.py connect $o.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --radius radius.pcap --switch-log $SWLOG --out $o-wire.csv
  python3 $T/stats.py $o.csv | tee $o-stats.txt; python3 $T/stats.py $o-wire.csv S_AUTH_W_ms S_RAD_ms S_RAD_LAST_ms S_AUTHZ_ms S_SAKD_ms S_SA_ms | tee -a $o-stats.txt
done
```

#### 6. コマンドを実行する理由

操作から最初の応答までを、ミリ秒の精度で、同じ条件で何度も測るため、スクリプトが必要になる。端末のログの時刻と、Switch の捕捉の時刻を分けて使う。

#### 7. 観測するログやパケット

端末の事象（E00・E05・E06・E09・E12）と、回線上の事象（E01〜E04・E07・E08・E10・E11）。

#### 8. 観測するフィールドやカウンタ

`S_AUTH_ms`（認証）、`S_KAY_ms`、`S_MKA_ms`（MKA）、`S_FIRST_ms`、`S_TOTAL_ms`（合計）。

#### 9. 期待する出力例

予行の値（仮想機、数回だけ。性能の評価には使えない）:

```text
行 3 成功 3 失敗 0
S_MKA_ms: n=3 最小=3214.105 中央値=5420.874 …
S_TOTAL_ms: n=3 最小=7488.835 中央値=8557.713 …
```

回線上の認証（`S_AUTH_W_ms`）は約 22 ミリ秒で、`S_AUTH_ms`（2〜4 秒）の大半は、認証が始まるまでの待ち。`S_SAKD_ms` は 2 秒の倍数に近い（MKA の送信間隔が 2 秒のため）。

#### 10. 合格基準

CHARACTERIZED。30 回ずつの統計と、失敗の数・理由を報告する。値が取れない試行が 10% を超えたら INCONCLUSIVE。合格の線は決まっていない。

#### 11. 証跡の取得方法

CSV、`*-stats.txt`、`env.txt`、pcap、ログ。

#### 12. 試験後の復旧方法

T1・T2 で端末を起動し直す。**実機でしか測れないもの**: 実際の開通時間の絶対値。物理 PC で同じスクリプトを使うには、端末と Switch が別の機体になるため、A の機体で `cycle.py`（名前空間の指定を外す変更が要る）、Switch の機体で捕捉と `wire_times.py` を動かし、`chronyc tracking` のずれを添える。

### TC-PRF-002 認可の反映・解除と再接続（D1・D2）

名前空間での実施: **一部** ／ 予行: 一部（数回ずつ）

#### 1. 試験目的

切断してからポートが閉じるまでの時間、その間に漏れるフレーム、再接続の時間を測る。

#### 2. 事前条件

TC-PRF-001 の O1 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-PRF-002`。`env.txt` を同じように残す。

#### 4. 使用するターミナルと名前空間

T5（捕捉・監視、rd-sw）、T6（くり返し）。

#### 5. 実行するコマンド

T5 で TC-PRF-001 と同じ 3 つの捕捉と、`$NS sh $T/auth-watch.sh 1800 0.05 > ports.txt &` を始める。T6:

```bash
python3 $T/cycle.py --count 30 --out d1.csv                    # D1 切断（各試行の最後に切断する）
python3 $T/cycle.py --count 30 --op reconnect --out d2.csv     # D2 再接続
```

T5:

```bash
sleep 2; kill $(jobs -p); wait;  SWLOG=$(ls -t /var/log/rd_lab/switch-*.log | head -1)
for d in d1 d2; do python3 $T/wire_times.py connect $d.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --radius radius.pcap --switch-log $SWLOG --out $d-wire.csv; done
python3 $T/stats.py d1.csv D_TERM_ms;  python3 $T/stats.py d1-wire.csv D_LOGOFF_ms D_LEAK_ms;  python3 $T/stats.py d2.csv S_TOTAL_ms
```

#### 6. コマンドを実行する理由

`cycle.py` は、切断の直前まで ping を流し、切断の操作の時刻を残す。漏れは、ポート B の捕捉に、Logoff より後の A のフレームがあるかで見る。

#### 7. 観測するログやパケット

Logoff の時刻、Switch の `解除（閉）` の時刻、ポート B の捕捉。

#### 8. 観測するフィールドやカウンタ

`D_TERM_ms`（操作から端末の片付けまで）、`D_LOGOFF_ms`（Logoff からポートが閉じるまで）、`D_LEAK_ms`（0 以下なら漏れなし）。`ports.txt` の時刻が D-CLOSE。

#### 9. 期待する出力例

予行（3 回）: `D_TERM_ms` 43〜54、`D_LOGOFF_ms` 2.0〜2.3、`D_LEAK_ms` −14〜−10。再接続の合計は 12.6 秒と 14.6 秒（切断の直後の認証の待ちが長い）。

#### 10. 合格基準

CHARACTERIZED。`D_LEAK_ms` が正の試行は、TC-SEC-003 の不具合の候補として別に記録する。

#### 11. 証跡の取得方法

CSV、`ports.txt`、統計、pcap。

#### 12. 試験後の復旧方法

TC-PRF-001 と同じ。実機の注意も同じ。

### TC-PRF-003 鍵更新の時間と通信断（U1・U2）

名前空間での実施: **一部** ／ 予行: 一部（1〜2 回ずつ）

#### 1. 試験目的

鍵の更新にかかる時間と、更新中の通信の途切れを測る。

#### 2. 事前条件

基準状態。A が鍵サーバー。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-PRF-003`。`env.txt` を残す。

#### 4. 使用するターミナルと名前空間

T5（捕捉）、T6（くり返し）。

#### 5. 実行するコマンド

T5: `$NS tcpdump -U -n -i lan-a -w lan-a.pcap &` と `$NS tcpdump -U -n -i lan-b -w lan-b.pcap &`。T6:

```bash
mkdir -p ping-u1 ping-u2
python3 $T/rekey.py --count 20 --side a --out u1.csv --keep-ping ping-u1 | tee u1.txt      # U1 鍵サーバー側
python3 $T/rekey.py --count 20 --side b --out u2.csv --keep-ping ping-u2 | tee u2.txt      # U2 反対側
```

T5:

```bash
sleep 2; kill $(jobs -p); wait
for u in u1 u2; do python3 $T/wire_times.py rekey $u.csv --lan-a lan-a.pcap --lan-b lan-b.pcap --out $u-wire.csv
  python3 $T/stats.py $u.csv a_switch a_retire a_gap b_gap a_rtt_before a_rtt_after; python3 $T/stats.py $u-wire.csv; done | tee stats.txt
```

#### 6. コマンドを実行する理由

途切れは 10 ミリ秒の単位で見るので、10 ミリ秒間隔の ping と、SA の監視を同時に動かす必要がある。

#### 7. 観測するログやパケット

SA の切り替え、ping の欠落と最大間隔、回線上の新しい AN の最初のフレーム。

#### 8. 観測するフィールドやカウンタ

`a_switch`（秒）、`a_retire`、`a_gap`・`b_gap`（応答の最大間隔、秒）、`a_loss`/`a_sent`、`K_DIST_ms`・`K_SWITCH_*_ms`。

#### 9. 期待する出力例

```text
試行 1: 更新 A:AN3→0 切替 4.465 秒 退役 3.028 秒 欠落 A→B 4/892 B→A 6/890
1,更新,5389.249,4.282,11.882,5.239,11.882          ← K_DIST、K_SWITCH_a、K_GAP_a …（ミリ秒）
```

予行では、新しい鍵が配られてから 3〜5 ミリ秒で送信が切り替わった。操作から配布までの 4〜5 秒は、MKA の周期の待ち。

#### 10. 合格基準

CHARACTERIZED。`更新なし` の試行は失敗として数え、理由を書く。欠落は、試行ごとの率と、全試行の合計（分母つき）を報告する。更新なしの対照と比べ、[12.1](#121-通信の欠落を数えるとき) に従って読む。

#### 11. 証跡の取得方法

CSV、`ping-u*/`、`stats.txt`、pcap、OSS ログ。

#### 12. 試験後の復旧方法

なし（基準状態のまま）。実機の値は TC-PRF-001 と同じ理由で、物理 PC で測る。

### TC-PRF-004 障害からの復旧時間（F1〜F4）

名前空間での実施: **一部** ／ 予行: 一部（F1・F3・F4 を 1〜3 回、時間は手で計算）

#### 1. 試験目的

障害がなくなってから、保護された通信が戻るまでの時間を測る。

#### 2. 事前条件

基準状態。F1 は TC-REL-002 の 2 と同じ。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-PRF-004`。F4 は、TC-REL-005 の 3 の `block-mka.nft` を作る。

#### 4. 使用するターミナルと名前空間

T1〜T3、T5（捕捉）、T6（障害と復旧）。

#### 5. 実行するコマンド

それぞれ 10 回行う。F2〜F4 は、T5 で `$NS tcpdump -U -n -i lan-b -w f3.pcap 'ether proto 0x88e5' &`、T6 で `$NA ping -D -n -i 0.05 -I macsec0 $B_SEC > f3-ping.txt &` を流しておく。

**F1（RADIUS の復旧）**: TC-REL-002 の 5 をそのまま使う。1 回目の接続操作から成功までの時間を計算する。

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

**F2（Switch の再起動）**: T6 で `pkill -KILL -x rd-switch`、12 秒待って T3 で起動。`ready:` の 5 秒後に T1・T2 で `4`。起点は T3 の `ready:` の行と T1 の `reconnect` の行、終点は T3 の 2 つの `認可（開）` と、ping が戻った時刻。再接続で `macsec0` が作り直されるので、ping は `sa-ready` の後に始め直す。

**F3（リンク断）**: T6 で `$NS ip link set lan-a down; sleep 30; $NS ip link set lan-a up; date -u +%T.%3N | tee -a f3-up.txt`。次の回までに 60 秒あける。

**F4（MKA の遮断）**: T6 で `$NS nft -f $E/block-mka.nft; sleep 10; $NS nft delete table bridge rdlab_mka; date -u +%T.%3N | tee -a f4-up.txt`。次の回までに 60 秒あける。

F3・F4 の終点（T5）: 復旧の時刻より後の、最初の A のフレームと B のフレーム。

```bash
tcpdump -n -e -r f3.pcap "ether src $A_MAC" | awk -v t=13:26:48 '$1 >= t' | head -1
tcpdump -n -e -r f3.pcap "ether src $B_MAC" | awk -v t=13:26:48 '$1 >= t' | head -1
```

#### 6. コマンドを実行する理由

起点は「障害がなくなった時刻」、終点は「最初に保護フレームが流れた時刻」。F3・F4 は端末を操作しないので、自動で戻る時間が分かる。

#### 7. 観測するログやパケット

復旧の時刻、最初の MACsec フレーム、状態の変化。

#### 8. 観測するフィールドやカウンタ

時刻の差。T1 の `state: authenticated-waiting-mka -> sa-ready`。

#### 9. 期待する出力例

予行（1 回ずつ）: F3 はリンクを戻して約 4 秒で `sa-ready`。F4 は解除の 2.3 秒後に SA が復活。F1 は 5.3 秒、5.3 秒、48.6 秒（1 回目が失敗した回）。

#### 10. 合格基準

CHARACTERIZED。10 回の最小・中央値・最大と、戻らなかった回数・理由を報告する。10 回なので P95 は出さない。

#### 11. 証跡の取得方法

`f*.txt`、`f*.pcap`、ログ、計算に使った時刻の表。

#### 12. 試験後の復旧方法

`$NS nft list tables` が `rd_lab` だけ、`lan-a` が `UP`、RADIUS が動いていること。F3 の実際のケーブルでの値は物理 PC で測る（NIC のリンク確立の時間が、veth にはないため）。

### TC-PRF-005 MACsec の有無による通信性能

名前空間での実施: **一部** ／ 予行: 一部（短い時間で各条件を 1〜2 回）

#### 1. 試験目的

同じ経路で、MACsec を使うときと使わないときの速度・遅延・損失の差を測る。

#### 2. 事前条件

基準状態。**この試験だけ、比較のために Switch の平文の遮断を一時的にゆるめる**。隔離した環境でだけ行う。

#### 3. 試験前の環境設定

3.4 で `E=$EV/TC-PRF-005`。T6:

```bash
$NS nft -a list chain bridge rd_lab forward | tee fw-before.txt
$NS nft insert rule bridge rd_lab forward iifname '{ "lan-a", "lan-b" }' ether type '{ ip, arp }' accept
H=$($NS nft -a list chain bridge rd_lab forward | sed -n 's/.*arp.*# handle //p'); echo "handle $H" | tee handle.txt
$NA ip link show macsec0 | grep -o 'mtu [0-9]*'; $NA ethtool -k access0 | grep -E 'segmentation|macsec' | tee offload.txt
```

#### 4. 使用するターミナルと名前空間

T5（受信側 iperf3、rd-b）、T6（送信側、rd-a）。

#### 5. 実行するコマンド

T5: `$NB iperf3 -s`（Ctrl-C で止めるまで動く）。T6:

```bash
for i in $(seq 10); do                                     # MACsec と平文を交互に 10 組
  $NA iperf3 -c $B_SEC   -t 30 -O 5 -J > tcp-sec-$i.json;    $NA iperf3 -c $B_PLAIN -t 30 -O 5 -J > tcp-plain-$i.json
  $NA iperf3 -c $B_SEC   -t 30 -O 5 -R -J > rev-sec-$i.json; $NA iperf3 -c $B_PLAIN -t 30 -O 5 -R -J > rev-plain-$i.json
  $NA iperf3 -c $B_SEC   -t 30 -O 5 --bidir -J > bi-sec-$i.json; $NA iperf3 -c $B_PLAIN -t 30 -O 5 --bidir -J > bi-plain-$i.json
  $NA ping -q -i 0.01 -c 1000 -I macsec0 $B_SEC > rtt-sec-$i.txt; $NA ping -q -i 0.01 -c 1000 -I access0 $B_PLAIN > rtt-plain-$i.txt
done
```

フレームの長さごとの UDP。長さは、平文で 64〜1518 バイトのフレームになるデータ長（フレーム長 − 46）。1518 の分（1472）は、MACsec の MTU（1468）を超えて分割されるので、MACsec 側は 1440 で別に測り、そう書く。

```bash
RATE=200M
for len in 18 82 210 466 978 1234 1440 1472; do for i in $(seq 10); do for n in sec:$B_SEC plain:$B_PLAIN; do
  [ $n$len = sec:${B_SEC}1472 ] && continue
  $NA iperf3 -u -b $RATE -l $len -t 10 -O 2 -c ${n#*:} -J > udp-${n%%:*}-$len-$i.json
done; done; done
```

まとめ（T6）:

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
grep -h rtt rtt-sec-*.txt rtt-plain-*.txt | head
```

#### 6. コマンドを実行する理由

違いを MACsec の有無だけにするため、平文も同じ Switch を通す。交互に測り、時間による変化の影響を減らす。

#### 7. 観測するログやパケット

受信側の速度、損失、往復時間。

#### 8. 観測するフィールドやカウンタ

iperf3 の `sum_received.bits_per_second`、`lost_percent`。ping の `min/avg/max/mdev`。

#### 9. 期待する出力例

予行（5 秒ずつ 2 回）: MACsec 410・389 Mbit/s、平文 21,895・21,407 Mbit/s。**veth の平文は実際の線を通らず、まとめ送り（TSO）も効くので、この差を実機の差とみなさない**。

#### 10. 合格基準

CHARACTERIZED。低下率 = (平文 − MACsec) / 平文 × 100。終わった後に規則が消え、`fw-before.txt` と一致すること（一致しなければ INCONCLUSIVE とし、環境を作り直す）。

#### 11. 証跡の取得方法

全 JSON、`summary.txt`、`fw-before.txt`・`fw-after.txt`、`offload.txt`。

#### 12. 試験後の復旧方法

```bash
$NS nft delete rule bridge rd_lab forward handle $(awk '{print $2}' handle.txt)
$NS nft -a list chain bridge rd_lab forward | tee fw-after.txt | diff - fw-before.txt && echo 元どおり
$NS bash $OBS snap z.snap; $NA python3 $SF access0 $B_MAC plain 10; $NS bash $OBS diff z.snap      # b の plain out が 0
```

T5 の iperf3 を Ctrl-C で止める。**実機**: 速度の絶対値は、物理 PC で 3.12 の読み替えで同じ手順を行って測る。NIC の速度と `ethtool -k` を記録する。商用 Switch では、平文を通す設定が作れる場合だけ比較できる。

## 10. ID のない追加確認

### netns の追加確認（ID なし） Switch の異常終了とメニュー 0 の終了

名前空間での実施: **可** ／ 予行: 済

#### 1. 試験目的

Switch が異常終了しても認可の期限切れで閉じることと、メニュー 0 で端末が片付いて終わることを確かめる。`tests/netns-lab.sh` の「追加」に当たり、TC-REL-003 の S2 と TC-FUN-005 の一部と重なる。

#### 2. 事前条件

基準状態。

#### 3. 試験前の環境設定

3.4 で `E=$EV/netns-extra`。

#### 4. 使用するターミナルと名前空間

T1・T2、T3、T5（監視）、T6（停止）。

#### 5. 実行するコマンド

(1) T5: `$NS sh $T/auth-watch.sh 20 0.1 | tee ports.txt`。T6: `sleep 2; date -u +%T.%3N | tee kill.txt; pkill -KILL -x rd-switch`。
(2) T1・T2 で `0`。T5:

```bash
pgrep -af rd-supplicant; $NA ip link show type macsec; $NB ip link show type macsec      # どれも空
```

#### 6. コマンドを実行する理由

SIGKILL では後始末が動かないので、カーネルの期限（リース 10 秒）だけで閉じることを示せる。

#### 7. 観測するログやパケット

`auth_ports` が空になる時刻、端末のプロセスと MACsec IF。

#### 8. 観測するフィールドやカウンタ

`ports.txt` の `[]` の時刻と `kill.txt` の差。

#### 9. 期待する出力例

```text
13:32:32.032 [lan-a lan-b]
13:32:43.670 []                        ← 13:32:33.991 の停止から 9.7 秒
```

#### 10. 合格基準

15 秒（リース + 5 秒）以内に両ポートが閉じる。`0` の後、プロセスと MACsec IF が残らない。

#### 11. 証跡の取得方法

`ports.txt`、`kill.txt`、ログ。

#### 12. 試験後の復旧方法

T3 で `rd-switch` を起動し、T1・T2 を起動し直して基準状態に戻す。

## 11. 補助スクリプト

人の手では、時間の精度や同じ条件のくり返しが得られない所だけに使う。判定はしない（出力を見て、人が判定する）。どれも鍵の値を表示しない。環境変数は `source tests/netns/env.sh` で入る。

| ファイル | 使う場面 | 実行の形 | 出力 |
| --- | --- | --- | --- |
| [`env.sh`](../../tests/netns/env.sh) | 各ターミナルの最初 | `source …/env.sh` | なし。`$NA`〜`$NR`（名前空間）、アドレス、`$T`・`$MF`・`$SF`・`$OBS`（道具）、`$CONF`、`$EV` を定義する |
| [`auth-watch.sh`](../../tests/netns/auth-watch.sh) | ポートの開閉の監視 | `$NS sh $T/auth-watch.sh 秒 [間隔]` | 変わったときだけ `時刻 [開いているポート]`。最後に「一度でも開いたポート」 |
| [`sa_watch.py`](../../tests/netns/sa_watch.py) | PN の定期取得、AN・SA の監視、新旧 SA の併存時間 | `$NA python3 $T/sa_watch.py macsec0 秒 [--interval 0.05] [--csv F]` | SA が変わった時点と併存の時間。CSV は毎回の PN |
| [`mka_pcap.py`](../../tests/netns/mka_pcap.py) | MKPDU の送信間隔と中身 | `python3 $T/mka_pcap.py PCAP [--src MAC] [--summary]` | 1 行 1 MKPDU（間隔、MN、鍵サーバー、パラメータ）と集計 |
| [`inject.py`](../../tests/netns/inject.py) | タグ付き・別種別・送信元を偽ったフレーム | `$NA python3 $T/inject.py access0 種類 [--dst] [--src] [--count] [--pcap F --from MAC] [--flip-sci]` | 送った数と宛先・種別 |
| [`radius_probe.py`](../../tests/netns/radius_probe.py) | 不正な RADIUS 要求 | `$NS python3 $T/radius_probe.py --source IP (--secret-file F / --random-secret) [--no-ma]` | 1 回ごとの応答の有無 |
| [`mkvariants.sh`](../../tests/netns/mkvariants.sh) | 不正な証明書と鍵を作る | `mkvariants.sh 秘密のDIR 出力DIR [c9]` | 変種の名前（C9 は有効期間も） |
| [`cycle.py`](../../tests/netns/cycle.py) | 接続・切断・再接続のくり返しと時間の測定 | `python3 $T/cycle.py --count N --out F [--op reconnect] [--both] [--retries N] [--gap 秒] [--before CMD] [--after CMD]` | 1 試行 1 行の CSV |
| [`rekey.py`](../../tests/netns/rekey.py) | 鍵の更新のくり返し、通信の途切れ | `python3 $T/rekey.py --count N --side a/b --out F [--keep-ping DIR]` | 1 更新 1 行の CSV |
| [`wire_times.py`](../../tests/netns/wire_times.py) | 捕捉から回線上の時刻を取り出す | `python3 $T/wire_times.py connect/rekey CSV --lan-a P --lan-b P … --out F` | 試行ごとの区間（ミリ秒）の CSV |
| [`stats.py`](../../tests/netns/stats.py) | 統計 | `python3 $T/stats.py CSV [列…]` | 件数、最小、中央値と 95% 信頼区間、平均、最大、標準偏差、IQR、P95（20 件以上）、P99（100 件以上） |

既存の道具: [`tests/send-frames.py`](../../tests/send-frames.py)（`$SF`。試験フレーム）、[`tests/qemu4/macsec-frames.py`](../../tests/qemu4/macsec-frames.py)（`$MF`。MACsec フレームの一覧・比較・再送、`pingstat` = ping の欠落と最大間隔）、[`tests/check-secrets.sh`](../../tests/check-secrets.sh)（秘密の走査）、`/opt/rd-switch/tools/switch-observe.sh`（`$OBS`。カウンタ）。

`cycle.py` の CSV の主な列: `T_OP`（操作の時刻）、`E00` 接続開始、`E05` EAP 成功、`E06` KaY 起動、`E09` 送受信 SA 有効、`E12` 最初の ping の応答、`T_DISC`・`DISC_DONE` 切断の操作と完了。区間は `S_AUTH`=E05−E00、`S_KAY`=E06−E05、`S_MKA`=E09−E06、`S_FIRST`=E12−E09、`S_TOTAL`=E12−E00。`E09` は端末の 0.2 秒ごとの確認で検出するので、最大 0.2 秒遅れる。

## 12. 予行で分かったこと

手順の予行（2026-12-18）で見つけた、仕様や設計と違う動作。**試験の正式な判定ではない**。製品のコードは変えていない。

| 番号 | 動作 | 関係する項目 |
| --- | --- | --- |
| 1 | **端末を SIGKILL で異常終了させると、再接続できなくなる**。`macsec0` がカーネルに残り、次の起動がそれを使い回すため、SA の作成が失敗する（OSS ログに `link already exists, using it`、`nl_send_recv: failed to recv: -6 (Object exists)`）。起動し直しても、メニュー 4 でも戻らず、`ip link del macsec0` で戻る。2 回起こして 2 回とも同じだった。原因と修正方法は[端末のメニュー操作と障害時の内部動作](../supplicant-operation-and-faults.md)の 5 章 | TC-REL-004 |
| 2 | CAK のファイルに誤りがあっても、端末は起動時に止まらない。認証が成功してポートが開き、MKA の開始失敗を約 0.2 秒ごとにログへ出し続ける | TC-FUN-006 |
| 3 | `radius.key` と `client.key` は、グループから読める権限（0640）でも読み込まれる | TC-FUN-006、TC-SEC-017 |
| 4 | メニュー 0 と SIGTERM の終了では Logoff を送らず、ポートが開いたまま残る（仕様に定めはない。試験の手順では 3.3 で対処する） | 全項目の準備 |
| 5 | Message-Authenticator のない RADIUS 要求には応答しないが、ログに理由が出ない | TC-SEC-013 |
| 6 | Switch を起動し直しても、端末は自動で再認証せず、通信は手動の再接続まで戻らない | TC-REL-003（記録だけの項目） |
| 7 | **両方向に同時に通信すると、鍵の更新や障害がなくても、少数のフレームが失われる**。50 ミリ秒間隔の ping を両方向に 30 秒流すと、2 回で 2,356 個中 28 個が欠け、両端の `rxsc.InPktsLate` の増加の合計も 28 だった。片方向だけなら 589 個中 0。リプレイ保護の窓が 0 なので、順序が少しでも入れ替わったフレームは捨てられる。入れ替わりが起きる理由（複数 CPU での処理と推定）は確かめていない。実機でも起きるかは未確認 | T11、TC-FUN-004、TC-PRF-003・005、TC-REL-005・006・007 |

### 12.1 通信の欠落を数えるとき

上の 7 のため、両方向に流した ping の欠落を、そのまま「鍵の更新や障害のせい」にしない。次の 3 つを必ず行う。

1. 前後で両端の `InPktsLate` を残す: `for n in "$NA" "$NB"; do $n ip -s macsec show | python3 $MF stats /dev/stdin | tr ' ' '\n' | grep -E '^rxsc.InPkts(OK|Late)='; done`
2. 更新も障害もない状態で、同じ ping を同じ時間流し、欠落の数（対照）を取る
3. 途切れは、欠落の数ではなく「受信の最大間隔」で見る。ばらばらに 1 個ずつ欠けるだけなら、最大間隔は送信間隔の 2〜3 倍に収まる

## 13. 追加候補

既存の項目には入れず、別に挙げる。ID は、[MKA/MACsec 技術資料](../mka_macsec_technical_reference.md)で定義済みの `MM-` のものだけを書き、ほかは ID を付けていない。

| 候補 | 内容 | 使える道具 |
| --- | --- | --- |
| MM-A01〜A12 | MKA を使わない、カーネルの MACsec 単体の確認（SA の有効・無効、AN の切り替え、PN の加算と上限） | `ip macsec`、`sa_watch.py` |
| MM-B01〜B10 | MKPDU の送信間隔、MN、Live Peer、寿命、鍵サーバーの選出、SAK の配布 | `mka_pcap.py` |
| MM-C・MM-D | CP の動作、EAP 由来の鍵など | 技術資料を参照 |
| ID なし | 異常終了の後に残った `macsec0` からの復帰（12 章の 1 の再現試験） | TC-REL-004 の条件 T1 |
| ID なし | 両方向の同時通信での、順序の入れ替わりによる破棄（12 章の 7）。実機の NIC でも起きるか、窓の大きさでどう変わるか | `ping` を両方向、`InPktsLate` |
| ID なし | CAK の誤りのときのログの量（12 章の 2） | TC-FUN-006 の A-b |
| ID なし | 正常終了（メニュー 0・SIGTERM）の後のポートの認可の残り方 | `auth-watch.sh` |

## 14. 環境の片付け

全部の試験が終わったら行う。**先に証跡を `$EV` から別の場所へ移す**。

```bash
# T1・T2 で 3 → 0、T3・T4 で Ctrl-C をしてから
pgrep -af 'rd-radius|rd-switch|rd-supplicant|iperf3'          # 何も出ないこと
for n in rd-a rd-b rd-sw rd-r; do ip netns del $n; done        # 中の NIC・nft の規則・MACsec IF も消える
ip netns list; ip -br link                                     # rd- で始まる名前空間と veth が残っていないこと
rm -rf /etc/rd_lab/variants /etc/rd_lab/bad /etc/rd_lab/raddb-v2 /run/rd_lab
rm -rf /opt/rd-supplicant-st0? /opt/rd-supplicant-v1
```

もう試験をしないときは、`rm -rf /etc/rd_lab/secrets` で秘密も消す。続けるときは残してよい（2.4 から始める）。
