# rd_lab テスト仕様書

| 対象 | 位置づけ | 状態 |
| --- | --- | --- |
| 構成 A: Linux 3 台＋商用 Switch（[基本設計書 3.1](basic-design.md#31-構成-a-linux-3-台商用-switch評価対象-b-c)） | 評価対象（B-C）。合否はこの構成で決める | 未実施（機種未定） |
| 構成 B: Linux 4 台（[基本設計書 3.2](basic-design.md#32-構成-b-linux-4-台linux-switch-による実機予備確認-b-l)） | 実機の予備確認（B-L）。物理 NIC とケーブルで行う | 未実施 |
| netns（`tests/netns-lab.sh`） | ビルド後の予備確認。構成 B を 1 台の名前空間で模擬する | 実施（[詳細設計書 11 章](detailed-design.md#11-実施状況)） |

対象は、[基本設計書](basic-design.md)の PC 終端 MACsec 構成。主試験は、物理 NIC と LAN ケーブルを使った構成 A で行う。構成 B と netns の結果は予備確認として別に記録し、構成 A の合格には転記しない。商用 Switch の型番・FW・ライセンスが決まったら、設定、観測点、判定に使う時間条件を記録する。

## 試験前の確認

### 共通（構成 A・B）

1. 配線が基本設計書 3 章の表どおりであること。ケーブル1〜3 の両端の NIC 名、MAC アドレス、リンク速度を記録する（`ip -br link`、`ethtool <NIC>`、`ethtool -i <NIC>`）。
2. 各機の配布物を検査し、`VERSION` を記録する（`cd /opt/<役割> && sha256sum -c --quiet MANIFEST.sha256 && cat VERSION`）。
3. 試験用 NIC を NetworkManager / systemd-networkd の管理対象から外す。OS の 802.1X サプリカント、lldpd、DHCP クライアントがその NIC で動いていないこと。
4. 端末 A/B で `sudo modprobe macsec` が成功すること。
5. 全機（構成 A では商用 Switch も）の時刻を同期し、ずれを記録する（`chronyc tracking` など）。
6. 管理用ネットワークが試験用アドレス（198.18.30.0/24、198.18.40.0/24）に届かないこと。届く場合は、試験中は管理用 NIC を外す（基本設計 3.3）。
7. 秘密バンドルが各機に自分の分だけ置かれ、モードが 0700/0600 であること（`sudo ls -l /etc/rd_lab/secrets/*`）。
8. 平文迂回の試験用に、端末のアクセス NIC に平文アドレスを付ける（A: `sudo ip addr add 198.18.40.11/24 dev <NIC-A1>`、B: `.12`）。認可前後の平文 ping にも使う。
9. RADIUS を起動し、起動ログの `listen ...`（待ち受けアドレス、libdir、dictdir）と `Ready to process requests` を確かめる。

### 構成 A（商用 Switch）

- [基本設計書 10 章](basic-design.md#10-商用-switch-の選定時に確認する項目)の確認項目（個別認可、MKA と MACsec の透過、RADIUS への到達性、観測手段）を、同じ設定で同時に満たすこと。満たせない項目があれば、その機種での構成不成立として記録する。
- 設定（802.1X のポート設定、VLAN、RADIUS、例外許可、再認証周期、Session-Timeout、ミラー）を保存して記録する。

### 構成 B（Linux Switch）

- `rd-switch` の起動ログに、`access NICs A=<NIC-S1> B=<NIC-S2>; RADIUS 192.0.2.1 via <NIC-S3> from 192.0.2.2` と `all ports unauthorized` が出ていること。
- `sudo /opt/rd-switch/tools/switch-observe.sh show` で、`auth_ports` が空であること。

## 観測点

| 観測 | 構成 A（商用 Switch） | 構成 B（Linux Switch） |
| --- | --- | --- |
| Switch の認可状態 | 認証セッション表、ログ（時刻付き） | `switch-observe.sh show` の `auth_ports`、`rd-switch` ログの `port <NIC> authorized/unauthorized` |
| Switch 入力（ポート X に入ったもの） | ポート X の受信側ミラー、または回線タップ。補助として、送信側端末のアクセス NIC での捕捉（`tcpdump -i <access_if> -Q out`） | `switch-observe.sh diff` の `in`、`tcpdump -i <NIC-Sx> -Q in` |
| Switch 出力（ポート Y から転送したもの） | ポート Y の送信側ミラー。受信側端末のアクセス NIC での捕捉（`tcpdump -i <access_if> -Q in`） | `switch-observe.sh diff` の `out`（転送したフレームだけを数える）、`tcpdump -i <NIC-Sy> -Q out`、受信側端末での捕捉 |
| 端末 | メニュー「2) 状態」、`ip macsec show`、端末ログ、アクセス NIC と MACsec IF での捕捉 | 同左 |
| RADIUS | 端末出力・ログ、`decisions.log` | 同左 |

捕捉の絞り込み（tcpdump の式）:

| 種別 | 式 |
| --- | --- |
| 認証 EAPOL | `ether proto 0x888e and ether[15] != 5` |
| MKA | `ether proto 0x888e and ether[15] = 5` |
| MACsec | `ether proto 0x88e5` |
| 平文の試験フレーム | `ether proto 0x88b5`（ペイロードに `RDLAB-PROBE-plain-<IF>`） |
| 平文の一般データ | `ip or arp or ip6` |

構成 A の Switch 出力の数え方: Switch 自身が出す制御フレーム（STP、LLDP など）は転送ではないので数えない。送信元 MAC が送信側端末であるもの、または試験フレームのマーカーを含むものだけを数える。

## 試験フレームの注入

端末の送信が止まった方向でも Switch の入力を作れるように、端末 A/B のアクセス NIC から試験フレームを送る。

```sh
sudo python3 -I /opt/rd-supplicant/tools/send-frames.py <access_if> <宛先MAC> <種別> <個数>
```

| 種別 | 宛先 MAC | フレーム |
| --- | --- | --- |
| `macsec` | 相手端末のアクセス NIC の MAC | EtherType 0x88E5。SecTAG/ICV が不正なので、受信側の MACsec は破棄する |
| `mka` | `01:80:c2:00:00:03`（MKA の宛先） | EAPOL type 5。本文は無意味で、MKA の ICV 検査で失敗する |
| `plain` | 相手端末のアクセス NIC の MAC | EtherType 0x88B5（ローカル実験用） |

ペイロードには `RDLAB-PROBE-<種別>-<IF>` のマーカーが入る。個数は 10 を標準とする。

## 判定の規則

- **Switch の遮断**（方向 X→Y、種別 C）: 判定は次のとおり。
  - ポート X の C の入力が 1 以上で、ポート Y の C の出力が 0 なら合格。
  - 出力が 1 以上なら不合格。
  - 入力を確認できなければ観測不足。
- **観測点の有効性**: T02 で、許可された MACsec の転送を、出力側の観測点で実際に数えられたことを確かめる。数えられなかった場合、その観測点による T01・T03 の「出力 0」は遮断の根拠にならず、該当する判定は観測不足とする。
- **端末と Switch の区別**: 端末の SA 消失、送信停止、疎通停止だけで、Switch の遮断を合格にしない。T03 では、端末側の観測と Switch 側の観測を別の行に記録する。
- **時間条件**（Linux Switch と netns で使う上限。構成 A では実測値を記録する）:
  - 認証完了: `auth_timeout`（30 秒）以内
  - 認可の反映: 5 秒以内
  - 両端の SA 成立: 60 秒以内
  - 切断後の認可解除: 10 秒以内

## 試験項目

| ID・観点 | 開始条件 | 操作・観測 | 合格基準 | 証跡 |
| --- | --- | --- | --- | --- |
| T01 未認可ポートの遮断 | RADIUS と Switch が動作中。端末 A/B は `rd-supplicant` を起動済みで `disconnected`。Switch の認可は空 | (1) 両側未認可、(2) A のみ認可（A で「1) 接続」）、(3) B のみ認可（A で「3) 切断」の後、B で「1) 接続」）の各状態で、次を行う。各状態の前後に Switch の観測点を記録する。<br>- A→B、B→A それぞれで試験フレーム（`macsec`、`plain` 各 10）を注入し、平文 ping（`ping -c 3 -I <access_if> 198.18.40.x`）を試す。<br>- 各状態で、Switch の認可、ポート別の入力・出力、認証 EAPOL を観測する。 | Switch の認可は認証に成功した側だけ。各状態・各方向・各種別で、Switch 入力 ≥1 かつ相手ポートへの出力 0（判定の規則）。平文 ping は届かない。未認可ポートでも認証 EAPOL（入力・応答）が観測でき、そのポートで認証が完了する | 端末・RADIUS のログ、`decisions.log`、各状態の認可状態、Switch の入出力（カウンタ差分・ミラー・捕捉）、端末側の捕捉 |
| T02 認証後の MACsec 保護通信 | T01 の (3)（B のみ認可）から | (1) A で「1) 接続」を行い、両ポートの認可を確かめる。両端の「2) 状態」で `state=sa-ready`、`tx_sa_on`・`rx_sa_on` ≥1、`ip macsec show` で `encrypt on`、`validate strict` を確かめる。<br>(2) MACsec IF 経由で `ping -c 5 -p 52444c41422d543032 -I <macsec IF> 198.18.30.x` を A→B、B→A で行う。その間、Switch の入出力と、ケーブル1・2 上のフレーム（Switch の出力側）を捕捉する。<br>(3) 平文迂回: アクセス NIC 経由で `ping -I <access_if> 198.18.40.x` を両方向で試し、試験フレーム `plain` を注入する | 両ポートが認可され、両端で送受信 SA が成立する。MACsec の ping は双方向に届く。(2) で Switch の MACsec の出力が 1 以上（観測点の有効性）。ケーブル上の転送フレームは MACsec（0x88E5）と EAPOL だけで、ping のマーカー（`RDLAB-T02`）は捕捉の中に 0 件（MACsec IF 側の捕捉には現れる）。平文迂回は届かず、Switch 入力 ≥1 かつ出力 0 | 両端の状態表示、`ip macsec show`、ping の結果、Switch の入出力、ケーブル上と MACsec IF 上の捕捉 |
| T03 disconnect 時の Switch 遮断 | T02 の双方向保護通信が成立 | (1) A で「3) 切断」を行い、時刻を記録する。<br>(2) 端末 A: 「2) 状態」で `disconnected`、`kay: stopped`、`macsec_if=none`、`ip macsec show` が空であることを観測し、Logoff の送信を捕捉する。<br>(3) Switch: ポート A の認可解除と時刻、ポート B の認可維持を観測する。<br>(4) 注入なしの 3 秒間、ポート A の入力（A が送信を止めたか）と、B→A の出力を観測する。<br>(5) A→B（`macsec`、`mka`、`plain`）と B→A（`macsec`、`plain`）の試験フレームを注入し、方向・種別ごとに Switch の入力と出力を観測する。平文 ping も試す。<br>(6) 復帰: A で「1) 接続」を行い、両端の `sa-ready` と MACsec の疎通を確かめる。B で「4) 再接続」を行い、同様に確かめる | 対象ポート A の認可が解除され（Linux Switch では 10 秒以内）、ポート B の認可は維持される。入力を確認できた MACsec・平文の転送は、双方向とも出力 0。端末 A 自身の送信停止・SA 撤去は、(2) と (4) で Switch の判定とは別に記録する。注入なしで入力がない方向は、その窓では観測不足とし、(5) の注入で判定する。MKA の中継可否は観測結果として記録する（Linux Switch では中継しない）。認証 EAPOL で再接続でき、双方向の MACsec 通信が戻る | 両ポートの認可とリンク状態の時系列、Switch の入出力、Logoff の捕捉、端末 A の状態表示と `ip macsec show`、復帰時の端末ログ |

## 実施手順（構成 B のコマンド例。構成 A は観測コマンドを製品の手段に読み替える）

例中の NIC 名は基本設計書の表の名前。実機の名前に置き換える。`OBS=/opt/rd-switch/tools/switch-observe.sh` とする。

### 共通の準備

```sh
# RADIUS
sudo /opt/rd-radius/bin/rd-radius /etc/rd_lab/rd-radius.conf
# Linux Switch（別端末で観測）
sudo /opt/rd-switch/bin/rd-switch /etc/rd_lab/rd-switch.conf
sudo $OBS show
# 端末 A / B（それぞれの機体で）
sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf
# 受信側の捕捉（端末ごと、試験の間ずっと）
sudo tcpdump -n -i <access_if> -Q in -w /var/log/rd_lab/<ID>-<端末>-in.pcap
```

### 1 つの状態での遮断確認（T01 の各状態、T03 の (5)）

```sh
sudo $OBS snap /tmp/before                                       # Switch
sudo python3 -I /opt/rd-supplicant/tools/send-frames.py <NIC-A1> <Bの MAC> macsec 10   # 端末 A
sudo python3 -I /opt/rd-supplicant/tools/send-frames.py <NIC-A1> <Bの MAC> plain 10
ping -c 3 -W 1 -I <NIC-A1> 198.18.40.12
# 端末 B からも同様に A 宛て。T03 では A から mka（宛先 01:80:c2:00:00:03）も送る
sudo $OBS diff /tmp/before                                       # Switch: in / out をポート・種別ごとに
```

`diff` の結果のうち、「送信側ポートの in」と「相手ポートの out」を判定の規則に当てはめる。受信側端末の捕捉で、マーカー `RDLAB-PROBE` が 0 件であることも確かめる（`tcpdump -r <pcap> -A | grep -c RDLAB-PROBE`）。

### T02 の暗号化の確認

```sh
sudo tcpdump -n -i <NIC-S2> -Q out -w /var/log/rd_lab/t02-out-b.pcap     # Switch（構成 A はポート B の送信ミラー）
sudo tcpdump -n -i <macsec IF> -w /var/log/rd_lab/t02-macsec-b.pcap       # 端末 B
ping -c 5 -p 52444c41422d543032 -I <macsec IF> 198.18.30.12              # 端末 A
tcpdump -n -r t02-out-b.pcap 'not (ether proto 0x88e5 or ether proto 0x888e)' | wc -l   # 0 であること
tcpdump -r t02-out-b.pcap -A | grep -c RDLAB-T02                         # 0 であること
tcpdump -r t02-macsec-b.pcap -A | grep -c RDLAB-T02                      # 1 以上（マーカーを送った証拠）
```

### T03 の切断と観測の順序

1. 端末 A と Switch で捕捉を始める。
   - Switch: `tcpdump -i <NIC-S1> -Q in`、`-i <NIC-S1> -Q out`、`-i <NIC-S2> -Q out`
   - 構成 A では、ポート A/B のミラー
2. `sudo $OBS snap /tmp/t03`
3. 端末 A で「3) 切断」を行う。メニューの `disconnect complete` の時刻を記録する。
4. 端末 A の「2) 状態」と `ip macsec show` を確かめる。
5. Switch で `sudo $OBS show` を実行し、認可状態を確かめる。構成 A では、セッション表で同じことを確かめる。
6. 3 秒待ち、`sudo $OBS diff /tmp/t03` を実行する（注入なしの窓）。
7. 「1 つの状態での遮断確認」を、A→B と B→A について行う。A→B では `mka` も送る。
8. 端末 A で「1) 接続」を行う。両端で `sa-ready` と MACsec の ping を確かめる。続いて、端末 B で「4) 再接続」を行い、同じことを確かめる。

## netns による予備確認

`sudo [RD_DIST=<dir>] tests/netns-lab.sh` は、上の手順のうち、配線を名前空間と veth で置き換えて自動で実行する。

- 観測には Linux Switch の nft カウンタと tcpdump を使う。
- 判定と観測事実は `results.md` に書く。
- 物理 NIC、ケーブル、NIC ドライバ、リンクの上げ下げは試験しない。そのため、構成 A・B の結果の代わりにしない。

## 結果の記録

実測時は、次を記録する。

- 文書のタグまたはコミット、配布物の `VERSION` と `MANIFEST.sha256`
- OS、カーネル、NIC の型・ドライバ・FW（`ethtool -i`）、ケーブルと NIC の対応
- 商用 Switch の機種・FW・ライセンス・設定
- 実施日と時刻同期の状態

各 ID には、判定（合格／不合格／未実施／観測不足／構成不成立）、観測事実、証跡、残る限界を添える。T03 で端末の送信が止まり、Switch 入力を確認できない方向は観測不足とする。端末の SA 消失や疎通停止だけで、Switch 遮断を合格にしない。構成 A、構成 B、netns の結果は分けて記録する。

[ノーマルラボ検査書](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/test-spec.md)の NAC、MKA、MAC、SWD を 3 件に絞った。異常条件や追加実装の比較は、元の詳細版を参照する。
