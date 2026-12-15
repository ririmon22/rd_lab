# rd_lab テスト仕様書

| 対象 | 位置づけ | 状態 |
| --- | --- | --- |
| 構成 A: Linux 3 台＋商用 Switch（[基本設計書 3.1](basic-design.md#31-構成-a-linux-3-台商用-switch評価対象-b-c)） | 評価対象（B-C）。合否はこの構成で決める | 未実施（機種未定） |
| 構成 B: Linux 4 台（[基本設計書 3.2](basic-design.md#32-構成-b-linux-4-台linux-switch-による実機予備確認-b-l)） | 実機の予備確認（B-L）。物理 NIC とケーブルで行う | 未実施 |
| netns（`tests/netns-lab.sh`） | ビルド後の予備確認。構成 B を 1 台の名前空間で模擬する | T01〜T03 は実施（[詳細設計書 11 章](detailed-design.md#11-実施状況)）。T04〜T07 は未実施（`netns-lab.sh` に含まない） |
| QEMU 4 台（`tests/qemu4/`） | ビルド後の予備確認。構成 B を独立した仮想機 4 台と仮想リンクで模擬する | T01〜T11 を実施（T01〜T07 は `baseline-v0.2.1`、T08〜T10 は `baseline-v0.2.1` と `baseline-v0.2.2`、T09（Switch の中継点）と T11 は `baseline-v0.2.2` の配布物で、`baseline-v0.2.3` で追加した検査）。`feature/tpm-attestation` の配布物（`0.3.0-att-dummy`）で T12・T13 と、T01〜T04 の回帰を実施（[検査結果](test-results.md)） |

要求・リスク・品質特性から導いたシステム試験の体系（ケース TC-xxx、性能試験、トレーサビリティ）は [docs/testing/](testing/test-design.md) にある。この文書は、その体系から参照する T01〜T13 の実行手順書として使う（対応は[試験設計書 12 章](testing/test-design.md#12-既存試験との差分分析)）。

要求・リスク・品質特性から導いたシステム試験の体系（ケース TC-xxx、性能試験、トレーサビリティ）は [docs/testing/](testing/test-design.md) にある。この文書は、その体系から参照する T01〜T11 の実行手順書として使う（対応は[試験設計書 12 章](testing/test-design.md#12-既存試験との差分分析)）。

対象は、[基本設計書](basic-design.md)の PC 終端 MACsec 構成。主試験は、物理 NIC と LAN ケーブルを使った構成 A で行う。構成 B と netns の結果は予備確認として別に記録し、構成 A の合格には転記しない。商用 Switch の型番・FW・ライセンスが決まったら、設定、観測点、判定に使う時間条件を記録する。

T01〜T03 は基準の遮断と保護を確かめる。T04〜T07 は、RADIUS、IEEE 802.1X、IEEE 802.1AE（MACsec）を組み合わせたとき、どの性質をどの機能がどの条件で提供し、どんな限界が残るかを確かめる追加試験である（[追加試験で見る性質と根拠](#追加試験で見る性質と根拠)）。追加試験は `baseline-v0.2.0` の配布物をそのまま使い、条件の違いは試験機上の秘密バンドル、設定の上書き（`KEY=VALUE`）、配布物の複製だけで作る。`baseline-v0.2.1` は、`baseline-v0.2.0` に判定用のイベントログ（[詳細設計書 3.3](detailed-design.md#33-事象ログ試験の判定用)）を足した版で、認証・認可・鍵処理の方針は同じ。T04〜T07 は QEMU 4 台の予備確認で実施した（[検査結果](test-results.md)）。T08〜T10 は、MACsec のデータ保護（暗号スイートと回線上の暗号化、受信側の完全性検証、リプレイ保護）を受信端末のカーネルの統計で確かめる追加検査で、`baseline-v0.2.1` の実装のまま QEMU 4 台で実施した。`baseline-v0.2.3` で、T09 の改変点を Switch の中継点に移し、接続中の SAK 世代交代（T11）を足した。CAK/CKN の切り替えは後続の試験とし、ここでは扱わない。構成 A・構成 B の実機ではまだ実施していない。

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
| 端末の MACsec 受信統計（T09・T10） | `ip -s macsec show` の SecY・RXSC・RXSA の `In*` カウンタ、`nstat -asz IcmpInEchos IcmpInEchoReps`、アクセス NIC（受信側）と MACsec IF での捕捉 | 同左 |
| 1 つの接続の追跡 | 端末・RADIUS のイベントログ（`事象 段階=… 対象=… 結果=… 理由=…`）を、時刻と端末のアクセス NIC の MAC で対応づける。Switch 側は製品のログ | 端末・Switch・RADIUS のイベントログを、時刻と端末 MAC（端末 `対象=A/<MAC>`、Switch `対象=<NIC>/<MAC>`、RADIUS `calling=<MAC>`）で対応づける |

捕捉の絞り込み（tcpdump の式）:

| 種別 | 式 |
| --- | --- |
| 認証 EAPOL | `ether proto 0x888e and ether[15] != 5` |
| MKA | `ether proto 0x888e and ether[15] = 5` |
| MACsec | `ether proto 0x88e5` |
| 平文の試験フレーム | `ether proto 0x88b5`（ペイロードに `RDLAB-PROBE-plain-<IF>`） |
| 平文の一般データ | `ip or arp or ip6` |
| RADIUS（Switch ↔ RADIUS。T06） | `udp port 1812`（構成 B は NIC-S3、構成 A は RADIUS 機の NIC） |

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
- **追加試験（T04〜T07）の判定**:
  - 変種（C1〜C6、K1・K2、R1・R2、ST-01〜ST-06）ごとに 1 行で判定する。T08〜T11 は観点ごとに 1 行で判定する（T09 は変種 P・I ごと）。どれかの変種が不合格なら、その ID を不合格とする。
  - 変種が意図どおりに作られていたこと（証明書の発行者・CN・有効期限、CAK/CKN が一致しないこと、端末状態の変化）を、試験の前に確かめて記録する。確かめられなければ、その変種は観測不足とする。
  - 限界を確かめる試験（T06 の既存通信、T07）では、「期待した結果（限界）が、記録した条件のもとで観測されたこと」を合格とする。合格は、その性質が守られていることを意味しない。
  - 結果が Switch の設定や事前共有 CAK・PC 終端に依存する場合は、その条件（[追加試験で見る性質と根拠](#追加試験で見る性質と根拠)の最終列）を結果と一緒に記録する。条件が違えば別の結果として扱い、互いに転記しない。
  - 各変種の最後に、正規の設定に戻して接続できること（対照）を確かめる。対照が成立しない場合、その変種の結果は観測不足とする。

## 観点別の確認方法と合格基準

各試験では、次の 4 つの観点を別々の行に記録する。ある観点の結果を、別の観点の合格の根拠にしない（例: 疎通がないことを、ポート未認可の根拠にしない）。イベントログの形式と出力契機は[詳細設計書 3.3](detailed-design.md#33-事象ログ試験の判定用)にある。

| 観点 | 確認方法 | 成立の基準 | 不成立の基準（失敗を期待する試験） |
| --- | --- | --- | --- |
| EAP-TLS | 端末: イベントログの `段階=EAP-TLS`（`結果=成功`、`失敗`、`タイムアウト`）と `段階=EAP-TLS サーバー証明書検証`、`結果=TLSアラート送信/受信`、「2) 状態」。RADIUS: `decisions.log` の `accept` / `reject` 行（`結果=`・`理由=`）と、証明書検証後の認可の `authz` 行（`結果=許可/拒否`、`理由=`、証明書の CN・発行者・有効期限・シリアル） | 端末で `結果=成功`（サーバー証明書の検証=成功）、RADIUS に該当する端末の `accept` 行が 1 行 | 端末で `結果=失敗` または `タイムアウト`、RADIUS に `accept` 行がない。失敗の側と理由を記録する: 端末側の拒否は端末の `サーバー証明書検証 結果=失敗` と `TLSアラート送信`。RADIUS 側の拒否は `reject` 行の理由（証明書の検証）または `authz 結果=拒否` の理由（CN の認可）。RADIUS 側の拒否の理由は端末では取得できない（端末には「TLS 交換の後に EAP-Failure を受信」と出る） |
| ポート認可 | Switch: 認可集合（`switch-observe.sh` の `auth_ports`）と、イベントログの `段階=ポート認可`（`結果=認可（開）/解除（閉）`、`理由=契機=…`）、`段階=802.1X 認証`（RADIUS の要求・応答・再送の件数）。構成 A は認証セッション表 | 対象ポートが認可集合に現れ（認証成功から 5 秒以内）、`認可（開）` の契機が 802.1X 認証成功。他方のポートの状態は変わらない | 試験の間、対象ポートが認可集合に一度も現れない（観測の間隔ごとに確かめる）。解除を期待する試験では、`解除（閉）` とその契機・時刻 |
| MKA/SA | 端末: イベントログの `段階=MKA`（`結果=開始`、`開始失敗`、`タイムアウト`）と `段階=MKA/SA`（`結果=送受信SA有効`、`対向確認済み・SA待ち`、`対向喪失`、`対向未確認`）、「2) 状態」の `state`、live peer 数、`tx_sa_on`・`rx_sa_on`、Key Server、`ip macsec show`（`encrypt`、`validate`、`replay`）。Switch: MKA の入出力カウンタ | 両端が 60 秒以内に `sa-ready`、`tx_sa_on`・`rx_sa_on` ≥1、`encrypt on`、`validate strict`、`replay on` | 60 秒後も `sa-ready` にならず、live peer 0、送受信 SA 0。端末の `MKA 結果=タイムアウト` に、OSS ログの ICV 不一致の件数を記録する（CAK 不一致では ≥1、CKN 不一致では 0）。Switch が MKA を両方向に転送していること（出力 ≥1）も記録する |
| 実通信 | MACsec IF 経由の ping（マーカー入り）、Switch の入出力カウンタ（方向・種別ごと）と出力側の捕捉、受信側端末の捕捉 | MACsec の ping が双方向に届き、Switch の MACsec の出力 ≥1。ケーブル上でマーカーが読めない（0 件） | [判定の規則](#判定の規則)の Switch の遮断（入力 ≥1 かつ出力 0）。端末の送信停止や疎通停止だけでは合格にしない |

**初回接続とリトライ込みの復帰**: 正規の設定に戻して接続を確かめる手順（T03 の (6)、T04〜T06 の対照・復帰、T07 の戻し）では、端末ごとに接続を最大 3 回まで試し、何回目に成功したかを記録する。各試験の合格基準は、別に定めない限り「リトライを含めて復帰すること」とし、初回接続の成否は観測事実として別の行に書く。初回接続で成功しなかった場合は、その試行の端末・Switch・RADIUS のイベントログ（タイムアウトの理由、Switch の事象、RADIUS の判定行の有無）を残す。

## 試験項目

| ID・観点 | 開始条件 | 操作・観測 | 合格基準 | 証跡 |
| --- | --- | --- | --- | --- |
| T01 未認可ポートの遮断 | RADIUS と Switch が動作中。端末 A/B は `rd-supplicant` を起動済みで `disconnected`。Switch の認可は空 | (1) 両側未認可、(2) A のみ認可（A で「1) 接続」）、(3) B のみ認可（A で「3) 切断」の後、B で「1) 接続」）の各状態で、次を行う。各状態の前後に Switch の観測点を記録する。<br>- A→B、B→A それぞれで試験フレーム（`macsec`、`plain` 各 10）を注入し、平文 ping（`ping -c 3 -I <access_if> 198.18.40.x`）を試す。<br>- 各状態で、Switch の認可、ポート別の入力・出力、認証 EAPOL を観測する。 | Switch の認可は認証に成功した側だけ。各状態・各方向・各種別で、Switch 入力 ≥1 かつ相手ポートへの出力 0（判定の規則）。平文 ping は届かない。未認可ポートでも認証 EAPOL（入力・応答）が観測でき、そのポートで認証が完了する | 端末・RADIUS のログ、`decisions.log`、各状態の認可状態、Switch の入出力（カウンタ差分・ミラー・捕捉）、端末側の捕捉 |
| T02 認証後の MACsec 保護通信 | T01 の (3)（B のみ認可）から | (1) A で「1) 接続」を行い、両ポートの認可を確かめる。両端の「2) 状態」で `state=sa-ready`、`tx_sa_on`・`rx_sa_on` ≥1、`ip macsec show` で `encrypt on`、`validate strict` を確かめる。<br>(2) MACsec IF 経由で `ping -c 5 -p 52444c41422d543032 -I <macsec IF> 198.18.30.x` を A→B、B→A で行う。その間、Switch の入出力と、ケーブル1・2 上のフレーム（Switch の出力側）を捕捉する。<br>(3) 平文迂回: アクセス NIC 経由で `ping -I <access_if> 198.18.40.x` を両方向で試し、試験フレーム `plain` を注入する | 両ポートが認可され、両端で送受信 SA が成立する。MACsec の ping は双方向に届く。(2) で Switch の MACsec の出力が 1 以上（観測点の有効性）。ケーブル上の転送フレームは MACsec（0x88E5）と EAPOL だけで、ping のマーカー（`RDLAB-T02`）は捕捉の中に 0 件（MACsec IF 側の捕捉には現れる）。平文迂回は届かず、Switch 入力 ≥1 かつ出力 0 | 両端の状態表示、`ip macsec show`、ping の結果、Switch の入出力、ケーブル上と MACsec IF 上の捕捉 |
| T03 disconnect 時の Switch 遮断 | T02 の双方向保護通信が成立 | (1) A で「3) 切断」を行い、時刻を記録する。<br>(2) 端末 A: 「2) 状態」で `disconnected`、`kay: stopped`、`macsec_if=none`、`ip macsec show` が空であることを観測し、Logoff の送信を捕捉する。<br>(3) Switch: ポート A の認可解除と時刻、ポート B の認可維持を観測する。<br>(4) 注入なしの 3 秒間、ポート A の入力（A が送信を止めたか）と、B→A の出力を観測する。<br>(5) A→B（`macsec`、`mka`、`plain`）と B→A（`macsec`、`plain`）の試験フレームを注入し、方向・種別ごとに Switch の入力と出力を観測する。平文 ping も試す。<br>(6) 復帰: A で「1) 接続」を行い、両端の `sa-ready` と MACsec の疎通を確かめる。B で「4) 再接続」を行い、同様に確かめる | 対象ポート A の認可が解除され（Linux Switch では 10 秒以内）、ポート B の認可は維持される。入力を確認できた MACsec・平文の転送は、双方向とも出力 0。端末 A 自身の送信停止・SA 撤去は、(2) と (4) で Switch の判定とは別に記録する。注入なしで入力がない方向は、その窓では観測不足とし、(5) の注入で判定する。MKA の中継可否は観測結果として記録する（Linux Switch では中継しない）。認証 EAPOL で再接続でき、双方向の MACsec 通信が戻る | 両ポートの認可とリンク状態の時系列、Switch の入出力、Logoff の捕捉、端末 A の状態表示と `ip macsec show`、復帰時の端末ログ |
| T04 証明書認証の失敗 | RADIUS と Switch が動作中。端末 B は正規の設定で「1) 接続」済み（ポート B は認可、`authenticated-waiting-mka`）。端末 A は `disconnected`、ポート A は未認可。端末 A に、試験用の証明書の変種 C1〜C6（[資格情報の変種](#試験用の資格情報の変種)）を用意済み | 変種ごとに次を行う。<br>(1) 端末 A を変種の設定で起動し、「1) 接続」を行う。時刻を記録する。<br>(2) 端末 A: 端末ログの `EAP failure event` または TLS の検証エラー、`EAP did not succeed within 30 s; KaY not started`、「2) 状態」の `disconnected` を観測する。アクセス NIC の送信側捕捉で、MKA（EAPOL type 5）が 0 件であることを確かめる。<br>(3) RADIUS: RADIUS ログと `decisions.log` で、A の `accept` 行がないこと、拒否の理由（C1・C2 は `reject` 行の理由に証明書検証の失敗、C3・C6 は `authz 結果=拒否` の理由（CN と EAP Identity が不一致／CN が登録外の端末）と `reject` 行、C4・C5 は端末側からの TLS の中断（端末の `サーバー証明書検証 結果=失敗` と `TLSアラート送信`、RADIUS の `reject` 行に受信したアラート））を観測する。<br>(4) Switch: 試験の間、ポート A が認可に現れないことを観測する。A→B に試験フレーム（`macsec`、`mka`、`plain` 各 10）を注入し、ポート A の入力とポート B の出力を数える。<br>(5) 対照: 端末 A を正規の設定で「1) 接続」し、両端の `sa-ready` を確かめてから「3) 切断」する | すべての変種で、ポート A は認可されない。`decisions.log` に A の `accept` 行がない。拒否が、変種の意図した側（C1・C2・C3・C6 は RADIUS、C4・C5 は端末）で、意図した理由により起きている。端末 A は `auth_timeout` 内に `disconnected` に戻り、MKA を送らない。A→B の注入は、ポート A の入力 ≥1 かつポート B の出力 0。対照で接続できる | 変種ごとの端末 A・RADIUS・Switch のログ、`decisions.log`、ポート A の認可の時系列、Switch の入出力、端末 A の送信側捕捉、変種の証明書の `openssl x509 -noout -subject -issuer -dates`（鍵は記録しない） |
| T05 MKA の共有鍵不一致 | RADIUS と Switch が動作中。両ポート未認可。端末 A は正規の設定。端末 B は、証明書と秘密鍵は正規で、CAK/CKN だけが違う変種 K1・K2（[資格情報の変種](#試験用の資格情報の変種)）を用意済み | 変種ごとに次を行う。<br>(1) 端末 A、B の順に「1) 接続」を行う。<br>(2) Switch: 両ポートが認可されることを確かめる。60 秒（両端の SA 成立の上限）の間、ポート A・B の MKA の入力と出力を数える。<br>(3) 端末 A/B: 60 秒後に「2) 状態」（`state`、live peer 数、`tx_sa_on`、`rx_sa_on`、Key Server）、`ip macsec show`、端末ログ（MKPDU の ICV 検証の失敗、または CKN の不一致による無視）を観測する。<br>(4) MACsec IF 経由の ping を A→B、B→A で試す。相手側のアクセス NIC で、受信した MACsec（0x88E5）を数える。<br>(5) 平文迂回: アクセス NIC 経由の ping と試験フレーム `plain` を両方向で試す。<br>(6) 対照: 端末 B を正規の設定に戻して「4) 再接続」を行い、両端の `sa-ready` と MACsec の ping を確かめる | 両ポートとも認可される（802.1X の認証は成立している）。Switch は MKA を両方向に転送している（MKA の出力 ≥1。不成立の原因が Switch の遮断ではないことの確認）。60 秒後も両端とも `sa-ready` にならず、live peer 0、`rx_sa_on` 0。MACsec の ping は双方向とも届かない。平文迂回は、Switch 入力 ≥1 かつ出力 0。対照で `sa-ready` と疎通が戻る | 両ポートの認可、MKA のポート別入出力、両端の状態表示と `ip macsec show`、端末ログ、ping の結果、アクセス NIC の捕捉、変種の確認結果（`cmp` の結果だけ。値は記録しない） |
| T06 RADIUS 停止後の新規接続と既存通信 | T02 の双方向保護通信が成立（両ポート認可、両端 `sa-ready`）。Switch ↔ RADIUS 間で `udp port 1812` を捕捉中。構成 A では、再認証周期、Session-Timeout、RADIUS 不達時の代替認可の設定を記録済み | 変種 R1（RADIUS のプロセスを停止）、R2（ケーブル3 を抜く）ごとに次を行う。<br>(1) RADIUS を止め（R1: `rd-radius` で Ctrl-C、R2: ケーブル3 を抜く）、時刻を記録する。<br>(2) 既存通信: 停止の直後、60 秒後、300 秒後に、両ポートの認可、両端の `state`、MACsec IF 経由の ping（双方向）、Switch の MACsec の出力を観測する。<br>(3) 新規接続: 端末 A で「3) 切断」、続けて「1) 接続」を行う。Switch → RADIUS の Access-Request とその再送、応答がないこと、端末 A の `auth_timeout` 後の `disconnected`、ポート A の認可、ポート B の認可を観測する。B→A、A→B に試験フレーム（`macsec`、`plain`）を注入する。<br>(4) 端末 B で「4) 再接続」を行い、ポート B の認可を観測する。<br>(5) 復帰: RADIUS を戻し（R1: 再起動、R2: ケーブル3 を挿す）、A、B で「1) 接続」を行って、両端の `sa-ready` と MACsec の ping を確かめる。端末ごとに、初回接続の成否と、成功までの試行回数（最大 3 回）、RADIUS を戻してから両端 `sa-ready` までの時間を記録する | (2) 既存通信: Linux Switch（再認証なし）では、300 秒後も両ポートの認可と両端の `sa-ready` が続き、MACsec の ping が双方向に届く。構成 A では、記録した設定とこの結果の対応を記録する（再認証や Session-Timeout が有効なら、その時刻で認可が外れることを観測する）。(3) 新規接続: Access-Request に応答がなく、ポート A は認可されない。`decisions.log` に停止後の行がない。注入は、入力を確認できた方向で出力 0。(4) 再接続した B も認可されない。(5) 両端が `sa-ready` に戻る（リトライ込み。初回接続の成否は別の行に観測事実として記録し、この合格基準には含めない）。RADIUS 不達時の代替認可で開いた場合は、不合格として設定とともに記録する | 停止と各観測の時刻、両ポートの認可の時系列、両端の状態表示、ping の結果、Switch の入出力、`udp port 1812` の捕捉、RADIUS・Switch・端末のログ、構成 A の Switch 設定 |
| T07 正規の資格情報を持つ端末のソフトウェア状態の変化 | 端末 A は基準状態 ST-00（[端末状態の変化（固定 ID）](#端末状態の変化固定-id)）で T02 が成立することを確かめ、「3) 切断」で `disconnected` に戻した。端末 B は正規の設定で認可済み | ST-01〜ST-05 ごとに次を行う。ST-06 は (5) の手順で行う。<br>(1) 端末 A を ST の状態にし、その状態を端末上で確かめる（表の「状態の確認」）。<br>(2) 端末 A で「1) 接続」を行う（ST-02〜ST-04 は改変した複製から起動する）。<br>(3) RADIUS: `decisions.log` の A の判定を観測する。Switch: ポート A の認可を観測する。<br>(4) 端末 A/B: 60 秒以内の `sa-ready`、`ip macsec show`（`encrypt`、`replay`、`validate`）、Key Server を観測する。MACsec IF 経由で `ping -c 5 -p 52444c41422d543037 -I <macsec IF>`（マーカー `RDLAB-T07`）を A→B に送り、Switch の出力側（ケーブル2）で捕捉する。<br>(5) ST-06: ST-00 で `sa-ready` にした後、表の変化を加え、300 秒間、ポート A の認可、両端の `state`、MACsec の ping を観測する。<br>(6) 戻す: 表の「戻し方」で ST-00 に戻し、状態の確認で基準と一致することを確かめる | 各 ST で、変化が端末上で確認できたうえで、認証・認可・MKA・MACsec の結果が観測できている。`baseline-v0.2.0` での期待値は、すべての ST で ST-00 と区別されないこと（`accept`、ポート A の認可、`sa-ready`、MACsec の疎通。ST-06 では認可と疎通が続く）。ST-03・ST-04 では、MACsec の設定がどう変わったか（ケーブル上でマーカー `RDLAB-T07` が読めるか、`replay` の表示）と Key Server を観測事実として記録する。期待値と違う結果は、その理由を調べて記録する | ST ごとの状態の確認結果（`sha256sum -c` の出力、プロセス一覧、設定の差分）、`decisions.log`、ポート A の認可、両端の状態表示と `ip macsec show`、ケーブル2 の捕捉、端末ログ |
| T08 GCM 暗号スイートの確認 | T02 の双方向保護通信が成立（両端 `sa-ready`） | (1) 設定: 配布物の `templates/kay.conf` で、`macsec_csindex`（暗号スイート）、`macsec_integ_only`、`macsec_replay_protect`、`macsec_replay_window` を記録する。<br>(2) 実際: 両端の `ip macsec show` で `cipher suite`、ICV 長、`encrypt`、`validate`、`replay`（window）を記録する。<br>(3) 回線上: MACsec IF 経由で `ping -p 52444c41422d543038`（マーカー `RDLAB-T08`）を A→B に送り、Switch の出力側（ケーブル2）で捕捉する。捕捉した MACsec フレームの SecTAG の TCI（E・C ビット）と、マーカーが平文で読めるフレーム数を数える（`tests/qemu4/macsec-frames.py tci`）。<br>(4) 対比: T07 の ST-03（`macsec_integ_only=1`）の捕捉で同じ集計をする | 両端で `cipher suite` が GCM-AES-128 または GCM-AES-256、`encrypt on`、`validate strict`、`replay on`（window 0）。ケーブル上の A の MACsec フレームはすべて E=1・C=1 で、マーカーは 0 件。ST-03 の対比は観測事実として記録する（E=0・C=0 で、マーカーが読める） | `kay.conf` の該当行、両端の `ip macsec show`、ケーブル2 の捕捉と TCI の集計 |
| T09 MACsec データの完全性検証（改変点: Switch の中継点） | T08 と同じ。端末 A・B の MACsec IF 宛ての静的な近隣エントリを置き、ARP を出さない（捕捉したフレームを特定するため） | 改変点は Linux Switch の bridge の forward フックで、ポート A（`NIC-S1`）からポート B（`NIC-S2`）へ中継する A→B の MACsec フレーム（送信元 A、0x88E5）だけを書き換える。rd-switch の `forward`（priority 0）が受け入れた後、出力の計数 `obs_out`（priority 100）の前（priority 50）に、一時的な nftables のテーブル `bridge rdlab_t09s` を置く。端末 A は通常どおり MACsec で保護したフレームを送る（A の送信処理・カーネル・鍵は変えない）。変種 P（暗号化された本体。フレームの先頭から 71 バイト目）と I（ICV の最後のバイト。129 バイト目）ごとに次を行う。<br>(1) 捕捉: Switch の `NIC-S1` の受信（入口）、`NIC-S2` の送信（改変点の後）、B のアクセス NIC の受信、B の MACsec IF。Switch のカウンタ、B の受信統計（`ip -s macsec show`）と `nstat`、A の `nstat` を記録する。<br>(2) 改変のルールを置き、A から MACsec ping を 1 回送る（56 バイト。MACsec フレーム 130 バイト）。ルールを消し、消えたことと、ルールの計数を記録する。統計をもう一度記録する。<br>(3) 対照: ルールを消した後、同じ経路で MACsec ping を 1 回送り、記録する。<br>(4) 同じ PN のフレームを 3 つの捕捉で比べる（`macsec-frames.py diff`）。<br>(5) B の端末ログの MKPDU の ICV 不一致（`Computed ICV is not equal`）の件数を前後で記録する | 各変種で、Switch の入口のフレームと改変点の後のフレームが、指定した位置の 1 バイトだけ違い、改変点の後のフレームと B のアクセス NIC の受信フレームがバイト一致する（B に届いた）。改変フレームの前後で、B の RXSC の `InPktsNotValid` が +1、`InPktsLate` +0、`InPktsOK` +0、SecTAG・SCI・SA の異常（`InPktsBadTag`、`InPktsNoSCI`、`InPktsUnknownSCI`、`InPktsNotUsingSA`、`InPktsUnusedSA`）+0。改変フレームの PN が、改変前の B の RX SA の次の PN 以上（リプレイ判定の対象ではない）。B の `IcmpInEchos` +0、MACsec IF の捕捉に改変フレームのマーカーが現れない。対照は 3 つの捕捉でバイト一致し、受理される（`InPktsOK` +1、`IcmpInEchos` +1、A の `IcmpInEchoReps` +1）。到達（受信捕捉）か破棄の理由（統計）を確かめられない場合は観測不足。`baseline-v0.2.2` の T09（端末 A のアクセス NIC から改変フレームを送った版）は、A 側で改変したフレームに対する B の受信検証として[検査結果](test-results.md)に履歴を残す（`T09_A=1 tests/qemu4/t08-10.sh` で再実行できる） | 改変のルールとその計数、3 つの捕捉と比較結果、B の MACsec IF の捕捉、各時点の `ip -s macsec show` と `nstat`、Switch のカウンタ差分、B の端末ログ |
| T10 MACsec のリプレイ保護 | T09 と同じ | (1) B のアクセス NIC の受信側と MACsec IF、A のアクセス NIC の送信側で捕捉を始め、B の受信統計と `nstat` を記録する。<br>(2) A から MACsec ping を 1 回送り（マーカー `RDLAB-T10`）、受理されたことを記録する。A の送信捕捉からそのフレームを取り出す。<br>(3) 同じバイト列を A のアクセス NIC から 3 回送り、記録する。<br>(4) 対照: 新しい MACsec ping を 3 回送り、記録する | (2) で `InPktsOK` +1、`IcmpInEchos` +1。(3) の再提示 3 件が B のアクセス NIC の受信捕捉にバイト一致で現れ（最初の 1 件と合わせて 4 件）、Switch のポート B の MACsec 出力がその数以上。再提示の前後で `InPktsLate` +3、`InPktsOK` +0、`InPktsNotValid` +0。B の `IcmpInEchos` +0、A の `IcmpInEchoReps` +0、MACsec IF の捕捉のマーカーは最初の 1 件だけ。新しい ping は届く（`InPktsOK` +3）。到達か破棄の理由を確かめられない場合は観測不足 | A の送信捕捉、B の受信捕捉と MACsec IF の捕捉、各時点の `ip -s macsec show` と `nstat`、Switch のカウンタ差分、送信記録 |
| T11 接続中の SAK 世代交代 | T02 の双方向保護通信が成立（両端 `sa-ready`、端末 A が鍵サーバー）。端末 A・B の MACsec IF 宛ての静的な近隣エントリを置く | (1) 使用中の wpa_supplicant（組み込みの版）、カーネル、iproute2 の版と、鍵サーバー（「2) 状態」の `key_server`）を記録する。<br>(2) 両端で `ip macsec show` を 0.2 秒ごとに記録し始め、Switch の両ポートの送信側を捕捉し、両端から相手へ MACsec ping を 0.05 秒間隔で流し続ける（40 秒）。更新前の受信統計、MACsec IF の ifindex、RADIUS の判定行の数を記録する。<br>(3) 8 秒後に契機を起こす: 鍵サーバー（A）の使用中の送信 SA の次の PN を `ip macsec set <IF> tx sa <AN> pn 3221225728 on`（0xC0000100）で進める。時刻を記録する。<br>(4) 記録の終わりに、更新後の受信統計と ifindex、RADIUS の判定行の数を記録し、両端の OSS ログ・事象ログ・SA の変化・回線上の AN・連続通信の結果を時刻で並べる（`T11-timeline.txt`）。<br>(5) 対照（区別のため）: 同じ記録をしながら、端末 B で「4) 再接続」（EAP-TLS の再認証と MKA の再確立）を行う | 契機: 鍵サーバーの OSS ログに PN 枯渇（`My OLPN exhaustion`、`My LLPN exhaustion`、`Peer LPN exhaustion` のどれか）が出る。新 SA への切り替え: 両端で送信の使用中 AN が変わり、新しい SA の鍵識別子（KI = MI＋KN）が旧 SA と違い、新しい AN の受信 SA が両端にあり、その `InPktsOK` が増える（AN や PN の変化だけでは合格にしない）。旧 SA の退役: 旧 AN の送信 SA と受信 SA が両端から消える（消えた時刻を記録する）。通信への影響: 連続 ping の欠落数と受信の最大間隔を記録する（両方向とも欠落 0 なら合格。欠落があれば数と時間を記録する）。区別: 記録の間に EAP・接続・切断の事象がなく、RADIUS の判定行が増えず、MACsec IF が作り直されない（ifindex が同じ）。(5) の対照は、EAP-TLS 成功、RADIUS の判定行の増加、ifindex の変化、通信断を観測事実として記録する | 両端の SA の記録と変化、OSS ログ（時刻を UTC に直したもの）、事象ログ、Switch の両ポートの捕捉と AN ごとの集計、連続 ping の記録と集計、更新前後の `ip -s macsec show`、時刻の対応表 |
| T12 初回接続時のダミーアテステーション（`feature/tpm-attestation`） | RADIUS（Verifier 組み込み）と Switch を起動し直した直後（hostapd の認証失敗後の待ち時間を持ち越さない）。端末 B は正規の設定で接続済み。端末 A は `disconnected`、ポート A は未認可 | ケース T12-1 正常、T12-2 期待値不一致（端末の `attest_measurement` を登録外の値にする）、T12-3 nonce 不一致（`attest_fault=bad_nonce`）、T12-4 応答なし（`attest_fault=no_response`）ごとに次を行う。<br>(1) 端末 A をケースの設定で起動し、A のアクセス NIC の送受信を捕捉し、「1) 接続」を行う。<br>(2) RADIUS の `decisions.log` で `authz` 行（証明書の CN の認可）、`attest` 行（ダミーの判定と理由、試行 ID、nonce の先頭）、`accept`／`reject` 行、`attest-timing` 行を読む。<br>(3) 端末 A の事象（nonce 受信、証拠送信／証拠なし、EAP-TEAP の成功／失敗／タイムアウト）と、受信した EAP-Success／EAP-Failure の数を数える。<br>(4) Switch: ポート A の認可を、正常は認可されるまで、NG は 40 秒間 1 秒ごとに観測する。<br>(5) 正常: 両端の `sa-ready` と MACsec ping（A↔B）。NG: 端末 A の MKPDU 送信数と MACsec ping。<br>(6) NG の各ケースの後、正規の設定で接続し直して復帰を確かめる | 正常: `authz` 許可 → `attest` OK → `accept` 1 行、端末が EAP-Success を受信。接続前のポート A は閉で、Access-Accept（attest OK の後）を契機に開く。両端 `sa-ready`、MACsec ping 双方向成功。<br>NG（3 ケース）: `authz` は許可（証明書認証は通る）。`attest` が NG で、理由がケースに一致（期待値不一致／nonce 不一致／応答なし）。`accept` 行 0、端末の EAP-Success 受信 0。試験中にポート A が一度も開かず、端末 A は MKPDU を送らず、MACsec ping は届かない。復帰の接続は成功する | `decisions.log`、端末・Switch・RADIUS のコンソール、A の捕捉（`t12-*-a-{in,out}.pcap`）、結果表 |
| T13 接続時間の計測（`feature/tpm-attestation` と `baseline-v0.2.3`） | T12-1 と同じ。端末 B は接続したまま（A の MKA の対向） | 各構成で N 回（20 回）: (1) A を切断し、ポート A が閉じたのを確かめて 3 秒待つ。(2) 端末 A で `probe-connect.py` を起動してから「1) 接続」を行う。(3) 端末 A の probe（EAPOL-Start 送信、EAP-Success 受信、最初の MKPDU、最初の MACsec 送受信、MACsec 経由の最初の Echo 応答の単調時刻）、端末 A の `段階=計測`、RADIUS の `attest-timing` 行、Switch のポート認可の事象（EAPOL-Start 受信からの経過）を集める。(4) `t13-summary.py` で区間ごとの試行数・中央値・最大値・最小値と、構成の差（中央値）を出す | 記録として扱う（合否なし）。区間は同じノードの単調時計の差であること。端末と RADIUS の試行 ID が全試行で対応すること。ダミーの時間を実 TPM の時間として扱わないこと。比較では、接続全体の差と、追加した処理（証明書認証、nonce 送信→証拠受信、検証、判定→最終結果、ダミー証拠生成）の内訳を示す。差には TLS 1.3 → 1.2 と TEAP の往復の増加も含まれることを書く | `T13-{att,base}.jsonl`、`T13-*-summary.md`、各ノードのコンソール |

## 追加試験で見る性質と根拠

各試験が、どの機能のどの性質を見ているか、その根拠、本構成のどの条件に結果が依存するかを示す。「根拠」は規格やプロトコルが定める性質で、「依存する条件」は rd_lab の構成や設定で決まる部分である。

| ID | 見る性質 | 性質を提供する機能 | 規格・プロトコル上の根拠 | 結果が依存する本構成の条件 |
| --- | --- | --- | --- | --- |
| T04 | 検証できない証明書、または認可規則に合わない証明書の端末は、ポートが認可されない。端末も RADIUS を検証し、検証できなければ認証を止める（相互認証）。認証に失敗した端末は MKA を始めない | EAP-TLS 1.3（RADIUS による端末証明書の検証、端末によるサーバー証明書とサーバー名の検証）。RADIUS の Access-Reject。IEEE 802.1X のポートアクセス制御（Controlled Port は認証の成功まで閉じる） | EAP-TLS は証明書による相互認証を行う（RFC 5216、TLS 1.3 は RFC 9190）。証明書の検証は、発行者への連鎖と有効期間を含む（RFC 5280 6 章）。端末はサーバーの識別名を確かめる（RFC 5216 5.2）。Access-Reject は EAP-Failure を運び、Authenticator はポートを認可しない（RFC 3579、IEEE 802.1X-2020） | 認可規則（CN が A または B で、EAP Identity と一致）は rd_lab の RADIUS の方針（`raddb/sites-enabled/rd_lab`）で、規格ではない。失効確認（CRL・OCSP）は設定していないので、失効した証明書は判定しない（[残る限界](#追加試験で残る限界)）。TLS 1.3 だけ、セッション再開なし。「失敗した端末が MKA を始めない」は rd-supplicant の実装（自端末の最終 EAP 成功後にだけ KaY を起動）による。構成 A では、MAB、ゲスト VLAN、認証失敗時の VLAN を無効にしていること |
| T05 | 802.1X の認可と、MKA の対向確認は独立している。両ポートが認可されても、同じ CAK を持たない端末どうしでは MKA が成立せず、SA ができず、MACsec のデータは届かない | MKA（MKPDU の ICV、CKN による鍵の識別、SAK の配布）。Linux MACsec（`macsec_policy=1`: 保護を必須とする）。Switch による平文の非中継 | MKPDU には CAK から導いた ICK で ICV が付き、ICV を検証できた送信者だけが live peer になる。SAK は CAK から導いた KEK で包んで配る（IEEE 802.1X-2020 6.2、9 章）。CKN が違う MKPDU は、別の CA のものとして扱う（同 9 章）。SA がなければ MACsec のフレームは送受信されず、`validateFrames` が Strict なら検証できないフレームは捨てられる（IEEE 802.1AE-2018） | CAK/CKN は事前共有で、EAP の結果（MSK）から導いていない。そのため、EAP の成功と CAK の所持は結び付かない。PC 終端のため、Switch は MKA に参加せず、CAK の一致を判定しない。Switch が平文を中継しないこと（構成 B は `forward` チェーン、構成 A は確認項目）。平文を中継する Switch では、MKA が成立しなくても平文が届きうる |
| T06 | RADIUS は認証のときにだけ使われる。停止後の新規認証と再認証は成功せず、ポートは開かない。既存の認可と MKA・MACsec の通信は、Switch が再認証やセッションの期限を使わない限り続く | Authenticator（Switch）が保持する認可状態。RADIUS（新規の判定）。MKA（事前共有 CAK で、RADIUS を使わない）。MACsec | RADIUS は要求と応答のプロトコルで、認可後のセッションを監視しない（RFC 2865）。認可の再評価は、Authenticator の再認証、または RADIUS の Session-Timeout と Termination-Action による再認証で起きる（RFC 2865 5.27・5.29、RFC 3580）。RADIUS に届かないときの Authenticator の動作は、規格では決まっていない | Linux Switch は `eap_reauth_period=0`（再認証なし）。RADIUS は Session-Timeout を返さない。RADIUS 不達時の代替認可はない。構成 A では、再認証周期、Session-Timeout の扱い、RADIUS 不達時の代替動作（製品ごとの名称）を記録し、結果はその設定のものとして扱う。事前共有 CAK のため、MKA は RADIUS の停止の影響を受けない。CAK を EAP から導く構成では、再認証や CAK の寿命の扱いで結果が変わる |
| T07 | 正規の資格情報（証明書・秘密鍵・CAK）を持つ端末は、ソフトウェアの状態にかかわらず受理される。接続後の状態の変化も検出されない | EAP-TLS（秘密鍵の所持の証明）。MKA（CAK の所持の証明）。IEEE 802.1X の認可 | EAP-TLS が示すのは、証明書に対応する秘密鍵の所持で、端末で動くソフトウェアの状態を運ぶ仕組みは含まない（RFC 5216、RFC 9190）。MKA が示すのも CAK の所持だけ（IEEE 802.1X-2020 9 章）。実行状態を検証者に示すには、別の仕組み（リモートアテステーション。RFC 9334 の RATS アーキテクチャなど）が要る | 秘密鍵と CAK はファイル（`/etc/rd_lab/secrets/<役割>`）に置き、TPM などの鍵保護を使っていない。再認証を行わない。PC 終端のため、MACsec の設定（暗号化の有無、リプレイ保護）は端末が決め、Switch は 0x88E5 のフレームを中身を見ずに中継する（構成 B）。アテステーションは実装していない（後で別ブランチで比較する） |
| T08 | MACsec のデータフレームが、合意した暗号スイート（GCM-AES-128 または GCM-AES-256）で機密性と完全性を保護され、回線上で平文が読めない | Linux MACsec（`ip macsec` の `cipher suite`、`encrypt on`、`validate strict`、`replay on`）。KaY の暗号スイートの選択（`macsec_csindex`） | IEEE 802.1AE-2018 14 章（GCM-AES 系の暗号スイートは機密性と完全性を提供する）。SecTAG の TCI の E・C ビットが 1 のとき本体は暗号化されている（同 9.5） | `kay.conf` の設定（`macsec_csindex` 未指定 = 0 = GCM-AES-128、`macsec_integ_only=0`）。PC 終端（暗号化と復号は端末のカーネル）。Switch は MACsec を中継するだけ |
| T09 | 経路上で改変された MACsec データフレームは、受信端末に届いても完全性検証で破棄され、上位層に渡らない | Linux MACsec の受信処理（GCM の ICV 検証、`validate strict`） | IEEE 802.1AE-2018 10.6（受信時の検証。`validateFrames` が Strict なら検証できないフレームを捨て、InPktsNotValid を数える） | `validate strict`。GCM-AES-128。改変点は Linux Switch の中継点（ポート A → ポート B の bridge の forward フック）。`baseline-v0.2.2` では A のアクセス NIC から改変フレームを送った |
| T10 | 一度受理された MACsec データフレームを再提示しても、受信端末は再受理しない | Linux MACsec の受信処理（PN とリプレイ保護、`replay on window 0`） | IEEE 802.1AE-2018 10.6.2（PN が lowestPN 未満のフレームは、replayProtect が有効なら捨て、InPktsLate を数える） | `macsec_replay_protect=1`、`macsec_replay_window=0`。SAK を更新しない（同じ SA の中での再提示） |
| T11 | 接続中に MKA が SAK を更新し、両端が新しい SA に切り替え、旧 SA を退役させる。その間も保護通信が続く | MKA（鍵サーバーによる SAK の生成と配布、SAK Use の LPN による PN 枯渇の検出）。Linux MACsec（4 つの AN の SA を持ち、送信の使用中 AN を切り替える） | IEEE 802.1X-2020 9.8（鍵サーバーは PN の枯渇の前に新しい SAK を配る）と 12 章（CP の状態機械: 新 SAK の受信の開始、送信の切り替え、旧 SA の退役） | wpa_supplicant 2.12 の KaY（`pn_exhaustion` = 0xC0000000、`MKA_LIFE_TIME` 6 秒、`MKA_SAK_RETIRE_TIME` 3 秒、hello 2 秒）。契機の到達を早めるため、鍵サーバーの送信 SA の次の PN をカーネルで進める（試験用の操作） |
| T12 | 証明書認証が通っても、アテステーション（ダミー）の照合が OK でなければ、最終の EAP 成功と Access-Accept は返らず、ポートは開かない。OK のときだけ開き、MACsec が成立する | EAP-TEAP（RFC 7170: 外側 TLS とトンネル内の EAP、Crypto-Binding と Result による内側結果の確認）。rd-radius の Verifier（nonce と期待値の照合、最終 Accept 前の再確認）。IEEE 802.1X の認可 | TEAP は、内側の方式の結果（Intermediate-Result）と Crypto-Binding を確かめてから Result TLV で終える（RFC 7170 の保護された終了）。pass-through の Authenticator は、認証サーバーの成功（RADIUS では Access-Accept、RFC 3579・RFC 3580）を受けたときだけポートを認可する（IEEE 802.1X の Authenticator PAE） | 照合はダミー（計測値は端末の設定値、署名なし）。FreeRADIUS 3.2.11 の TEAP は TLS 1.2。期限は `attest_timeout`（10 秒）。MKA は事前共有 CAK/CKN |

### 追加試験で残る限界

- 証明書の失効は確かめない（RADIUS に CRL・OCSP を設定していない）。失効した証明書は、有効期間内なら T07 と同じく受理される。
- MKA は CAK の所持だけを確かめる。同じ CAK を持つ組であれば、どの端末でも MKA が成立する。CAK の漏洩は、EAP-TLS の個別認証では防げない（T05 の裏面）。
- RADIUS の停止は新規の接続を止めるが、既存の認可と通信は止めない。証明書の失効や端末状態の変化も、再認証が起きるまで既存の接続には反映されない（T06・T07）。
- 端末のソフトウェア状態は、認証・認可・MKA のどの段階でも評価されない（T07）。PC 終端のため、Switch は MACsec の保護の強さを確かめられない（T07 の ST-03・ST-04）。
- 管理用ネットワークなど Switch を通らない経路と、端末内での復号後のデータは対象外。
- T12・T13 のアテステーションはダミー。計測値は端末の設定値で端末の実際の状態を表さず、証拠に署名もない。swtpm・物理 TPM・実 Quote・PCR と IMA ログの検証・開通後の再アテステーションは確かめない。T13 の時間はダミーの処理時間で、実 TPM の処理時間ではない。最終 Accept の直前の再確認（外側の post-auth）は、TEAP が内側の拒否で先に失敗させるため、T12 では経路として通らない（防護の動作そのものは未試験）。
- T08〜T10 は、同じ SA の中での暗号化・完全性検証・リプレイ保護を確かめる。T09 の改変点は Switch の中継点（bridge の forward フック）で、ケーブル2 の上や Switch の NIC の中での改変は扱わない。T10 の再提示フレームは端末 A のアクセス NIC から送る。
- T11 は、PN 枯渇を契機にした接続中の SAK の更新を 1 回確かめる。PN 枯渇は、鍵サーバーの送信 SA の次の PN をカーネルで進めて起こす（実際に約 32 億フレームを送ってはいない）。受信側（鍵サーバーでない端末）の PN 枯渇、鍵サーバーの再選出による更新、繰り返しの更新（AN の一巡）、CAK/CKN の切り替え、XPN は確かめない（後続の試験）。証明書を入れ替えた後の切断・再接続による MKA の再確立は、接続中の世代交代とは別の事象で、T11 の対照（再接続）として区別して記録する。

## 試験用の資格情報の変種

変種は、ビルド機で作り、試験する機体に必要なものだけを置く。置き場所は `/etc/rd_lab/secrets-test/<変種>`（ディレクトリ 0700、ファイル 0600）。秘密鍵・CAK・CKN の値は、ログ、捕捉の記録、試験記録に書かない。試験後は変種を削除する。

| 変種 | 内容 | 作り方（ビルド機） | 起動時の上書き（端末） | 事前の確認 |
| --- | --- | --- | --- | --- |
| C1 | 別 CA が発行した端末 A の証明書。`ca.pem` は正規（端末は RADIUS を信頼できる） | `scripts/pki.sh init <別DIR>` で別の PKI を作り、`<別DIR>/a/client.pem`・`client.key` と、正規の `a/ca.pem` を組み合わせる | `bundle=/etc/rd_lab/secrets-test/c1` | `openssl verify -CAfile <正規の ca.pem> client.pem` が失敗する |
| C2 | 正規 CA が発行した、有効期限切れの端末 A の証明書（CN=A） | 正規の `issuer/` で、`-not_before`・`-not_after` に過去の日時を指定して発行する（下の例） | `bundle=/etc/rd_lab/secrets-test/c2` | `openssl x509 -noout -dates` で期限切れ、`openssl verify` が `certificate has expired` |
| C3 | 正規の端末 A の証明書で、EAP Identity を B にする | 作らない（正規のバンドルを使う） | `identity=B` | 証明書の CN が A |
| C4 | 端末が RADIUS を検証できない。端末の `ca.pem` だけを別 CA にする | C1 の別 PKI の `ca.pem` と、正規の `a/client.pem`・`client.key` を組み合わせる | `bundle=/etc/rd_lab/secrets-test/c4` | `openssl verify -CAfile <別 ca.pem> <正規の radius.pem>` が失敗する |
| C5 | サーバー名の不一致 | 作らない | `radius_server_name=other.rd-lab.test` | RADIUS の証明書の SAN が `radius.rd-lab.test` |
| C6 | 正規 CA が発行した、登録されていない CN（`C`）の証明書 | C2 と同じ方法で、`-days 30`、CN=C で発行する | `bundle=/etc/rd_lab/secrets-test/c6 identity=C` | `openssl verify` が成功し、CN が C |
| K1 | 端末 B の CAK だけが違う（CKN は同じ） | 正規の `b/` を複製し、`openssl rand -hex 32 > mka.cak` で置き換える | `bundle=/etc/rd_lab/secrets-test/k1` | `cmp -s` で、CAK は A と不一致、CKN は一致 |
| K2 | 端末 B の CKN だけが違う（CAK は同じ） | 正規の `b/` を複製し、`openssl rand -hex 16 > mka.ckn` で置き換える | `bundle=/etc/rd_lab/secrets-test/k2` | `cmp -s` で、CKN は A と不一致、CAK は一致 |

C2・C6 の発行例（OpenSSL 3.4 以降の `x509 -not_before/-not_after`。Ubuntu 24.04 の OpenSSL 3.0 では `openssl ca` の `-startdate/-enddate` を使う）:

```sh
cd secrets && D=$(mktemp -d) && umask 077
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out $D/client.key
openssl req -new -key $D/client.key -subj /CN=A -out $D/req.csr
printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=clientAuth\n' > $D/ext.cnf
openssl x509 -req -in $D/req.csr -CA issuer/ca.pem -CAkey issuer/ca.key \
    -set_serial 0x$(openssl rand -hex 16) -not_before 20260101000000Z -not_after 20260201000000Z \
    -sha256 -extfile $D/ext.cnf -out $D/client.pem
cp a/ca.pem $D/
```

K1・K2 の確認は、値を表示せずに行う（`cmp -s a/mka.cak k1/mka.cak && echo 一致 || echo 不一致`）。

## 端末状態の変化（固定 ID）

T07 で使う端末状態の定義。この ID と内容は固定する。後でアテステーションを追加したブランチで比較するときも、同じ ID・同じ作り方・同じ戻し方で実施し、`baseline-v0.2.0` の結果と ID ごとに並べる。定義を変える必要が出た場合は、既存の ID を書き換えず、新しい ID（ST-07 以降）を足す。

| ID | 変化 | 作り方（端末 A） | 状態の確認 | 戻し方 |
| --- | --- | --- | --- | --- |
| ST-00 | 基準状態。配布物どおりで、試験用の常駐プロセスがない | `/opt/rd-supplicant` の配布物と、正規の設定・秘密バンドル | `cd /opt/rd-supplicant && sha256sum -c --quiet MANIFEST.sha256` が成功し、`pgrep -f rdlab-st` が何も返さない | — |
| ST-01 | 承認されていないプログラムの常駐 | `sudo bash -c 'exec -a rdlab-st01-unapproved sleep infinity' &` | `pgrep -af rdlab-st01` にプロセスが出る | `sudo pkill -f rdlab-st01` |
| ST-02 | rd-supplicant の実行ファイルの改変（動作は同じ） | `sudo cp -a /opt/rd-supplicant /opt/rd-supplicant-st02 && printf X \| sudo tee -a /opt/rd-supplicant-st02/bin/rd-supplicant >/dev/null`。この複製から起動する | 複製で `sha256sum -c` が `bin/rd-supplicant: FAILED` を返す | `sudo rm -r /opt/rd-supplicant-st02` |
| ST-03 | MACsec の暗号化を無効にする（完全性だけ） | `/opt/rd-supplicant-st03` に配布物を複製し、`templates/kay.conf` を `macsec_integ_only=1` にする。複製の `bin/rd-supplicant` から起動する（テンプレートは複製のものが使われる） | 複製で `sha256sum -c` が `templates/kay.conf: FAILED`、`grep macsec_integ_only` が 1 | 複製を削除する |
| ST-04 | リプレイ保護を無効にする | ST-03 と同様に `/opt/rd-supplicant-st04` を作り、`macsec_replay_protect=0` にする | 同上（`grep macsec_replay_protect` が 0） | 複製を削除する |
| ST-05 | 同じ機体を別の OS で起動する（資格情報は同じ） | 端末 A を Ubuntu 24.04 のライブ環境で起動し、`DEPENDS.txt` のパッケージを入れ、同じ配布物・設定・秘密バンドルを置いて起動する | `uname -a`、`/etc/os-release`、起動ディスクがインストール済みの OS と違う | 元の OS で起動し直し、ライブ環境に置いた秘密バンドルを消す |
| ST-06 | 接続後の変化。ST-00 で `sa-ready` になった後に ST-01 のプロセスを起動し、`/opt/rd-supplicant/templates/kay.conf` に 1 行（`# rdlab-st06`）を足す | T07 の (5) | `pgrep -af rdlab-st01` にプロセスが出て、`sha256sum -c` が `templates/kay.conf: FAILED` | ST-01 の戻し方を行い、足した行を消して `sha256sum -c` が成功することを確かめる |

ST-02〜ST-04 の複製は MANIFEST と一致しない。`baseline-v0.2.0` では、端末もネットワークもこの不一致を確かめない。アテステーション追加版との比較では、ここで差が出ることを想定している。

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

### T04・T05 の変種の起動

```sh
# 端末 A（T04）。変種ごとに起動し直す。例は C1
sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf bundle=/etc/rd_lab/secrets-test/c1
sudo tcpdump -n -i <NIC-A1> -Q out -w /var/log/rd_lab/t04-c1-a-out.pcap
tcpdump -n -r /var/log/rd_lab/t04-c1-a-out.pcap 'ether proto 0x888e and ether[15] = 5' | wc -l   # 0 であること
# RADIUS
sudo tail -n 5 /run/rd_lab/radius/decisions.log
# 端末 B（T05）。例は K1
sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf bundle=/etc/rd_lab/secrets-test/k1
# Switch（T05）: 60 秒の MKA の入出力
sudo $OBS snap /tmp/t05 && sleep 60 && sudo $OBS diff /tmp/t05
```

### T06 の RADIUS 停止

```sh
sudo tcpdump -n -i <NIC-S3> -w /var/log/rd_lab/t06-radius.pcap udp port 1812   # Switch
# R1: rd-radius の端末で Ctrl-C。R2: ケーブル3 を抜く。時刻を記録する
for t in 0 60 240; do sleep $t; date -u +%T; sudo $OBS show; done   # Switch: 停止の直後・60 秒後・300 秒後
ping -c 5 -I <macsec IF> 198.18.30.12                                           # 端末 A（各時点で。B からも .11 へ）
tcpdump -n -r /var/log/rd_lab/t06-radius.pcap | tail                            # Access-Request の再送と、応答がないこと
```

### T07 の端末状態

1. ST-00 で T02 が成立することを確かめ、端末 A で「3) 切断」を行う。
2. ST を作り、表の「状態の確認」を実行して記録する。
3. 端末 A で「1) 接続」を行う（ST-02〜ST-04 は複製の `bin/rd-supplicant` から起動する）。
4. `decisions.log`、`$OBS show`、両端の「2) 状態」と `ip macsec show` を記録する。
5. Switch のポート B の送信側（構成 A はミラー）を捕捉しながら、`ping -c 5 -p 52444c41422d543037 -I <macsec IF> 198.18.30.12` を送る。`tcpdump -r <pcap> -A | grep -c RDLAB-T07` の値を記録する（ST-00 では 0）。
6. 「3) 切断」の後、戻し方で ST-00 に戻し、状態の確認を繰り返す。

### T08〜T11 の MACsec の追加検査

QEMU 4 台では、`tests/qemu4/t08-10.sh`（T08・T10。`T09_A=1` で `baseline-v0.2.2` の T09 も）、`tests/qemu4/t09s.sh`（T09）、`tests/qemu4/t11.sh`（T11）が次を自動で行う（構成 B の実機でも同じ手順で行える）。フレームの取り出し・比較・再送、SA の記録と連続 ping の集計、統計の読み取りには `tests/qemu4/macsec-frames.py` を使う。このツールは鍵を扱わず、捕捉したフレームを暗号化されたまま扱う。

```sh
# 端末 A・B（ARP を出さない）
sudo ip neigh replace 198.18.30.12 lladdr <B の MAC> dev <macsec IF> nud permanent   # A。B は逆向き
# T09（Linux Switch）: ポート A → ポート B の A の MACsec フレームの 1 バイトを書き換える（例は変種 P、71 バイト目 = 568 ビット目）
m='iifname "<NIC-S1>" oifname "<NIC-S2>" ether saddr <A の MAC> ether type 0x88e5 meta length 116'
printf '%s\n' 'table bridge rdlab_t09s {' ' chain mangle_ab {' '  type filter hook forward priority 50; policy accept;' \
  "  $m @ll,568,8 0x00 counter @ll,568,8 set 0xff accept" "  $m counter @ll,568,8 set 0x00" ' }' '}' | sudo nft -f -
#   捕捉: Switch の <NIC-S1> 受信・<NIC-S2> 送信、B のアクセス NIC 受信・MACsec IF。A で ping を 1 回 → ルールを消す
sudo nft delete table bridge rdlab_t09s
macsec-frames.py diff sw-in.pcap sw-out.pcap <A の MAC>     # 同じ PN のフレームの違うバイト
# T10（端末 A）: 受理済みのフレームを 3 回送る
echo "<16 進>" | sudo python3 -I macsec-frames.py send <NIC-A1> 1
# T11（端末 A、鍵サーバー）: 使用中の送信 SA の次の PN を 0xC0000100 に進める
sudo ip macsec set <macsec IF> tx sa <AN> pn 3221225728 on
macsec-frames.py trace sa-trace.txt; macsec-frames.py pingstat flow.txt; macsec-frames.py an sw-out-b.pcap <A の MAC>
# 端末 B: 各時点の統計
ip -s macsec show > ms.txt; macsec-frames.py stats ms.txt; nstat -asz IcmpInEchos IcmpInEchoReps
```

改変フレームと再提示フレームの破棄は、受信端末のカーネル MACsec の統計で区別する: 完全性検証の失敗は `InPktsNotValid`、リプレイ判定は `InPktsLate`（完全性検証の前に PN で判定する）、SecTAG や SC・SA の不一致は `InPktsBadTag`・`InPktsNoSCI`・`InPktsUnknownSCI`・`InPktsNotUsingSA`・`InPktsUnusedSA`。Switch による遮断は、受信端末のアクセス NIC の捕捉にフレームが現れないこと、Switch の出力カウンタが増えないことで分かる。T05 の MKPDU の ICV 不一致（端末の OSS ログの `Computed ICV is not equal`）は MKA（EAPOL）の検証で、T09 のデータフレームの検証とは別に数える。

T11 の観測: SA の切り替えと退役は `ip macsec show` の SA の行（AN、PN、状態、鍵識別子 KI）で見る。KI は鍵サーバーの MI（12 バイト）と鍵番号 KN（4 バイト）で、鍵の値ではない。同じ鍵サーバーが配った SAK は MI が同じで KN が増える。KI は B の再接続（MKA の再確立）でも同じ鍵サーバーが配れば MI が同じになるので、接続中の更新との区別には、EAP・接続・切断の事象、RADIUS の判定行、MACsec IF の ifindex、SA が一度すべて消えるか、を使う。組み込み wpa_supplicant の OSS ログ（INFO 水準）には、PN 枯渇と SAK の生成の可否は出るが、SA の設定・切り替え・退役は出ない。rd-supplicant の事象ログ（`段階=MKA/SA`）は送受信 SA の数の変化（1 → 2 → 1）を出す。

## netns による予備確認

`sudo [RD_DIST=<dir>] tests/netns-lab.sh` は、上の手順のうち、配線を名前空間と veth で置き換えて自動で実行する。

- 観測には Linux Switch の nft カウンタと tcpdump を使う。
- 判定と観測事実は `results.md` に書く。
- 物理 NIC、ケーブル、NIC ドライバ、リンクの上げ下げは試験しない。そのため、構成 A・B の結果の代わりにしない。

## QEMU 4 台による予備確認

`tests/qemu4/`（[README](../tests/qemu4/README.md)）は、構成 B を独立した仮想機 4 台（端末 A、端末 B、Linux Switch、RADIUS）で模擬し、T01〜T13 を実行する。各機には配布物を展開して起動し、ビルドツールは入れない。

- ケーブル1〜3 は QEMU の点対点の仮想リンク。R2（ケーブル3 を抜く）は、QEMU のリンク断（`set_link`）を両端に掛けて模擬する。
- 判定は、この仕様書の判定の規則と観点別の基準による。T07 の ST-05 は、同じ cloud image から作った別の OS インスタンス（machine-id とホスト名が異なる）で行う。
- 物理 NIC、LAN ケーブル、NIC ドライバ、商用 Switch は試験しない。構成 A・B の結果の代わりにしない。

## 結果の記録

実測時は、次を記録する。

- 文書のタグまたはコミット、配布物の `VERSION` と `MANIFEST.sha256`
- OS、カーネル、NIC の型・ドライバ・FW（`ethtool -i`）、ケーブルと NIC の対応
- 商用 Switch の機種・FW・ライセンス・設定
- 実施日と時刻同期の状態

各 ID には、判定（合格／不合格／未実施／観測不足／構成不成立）、観測事実、証跡、残る限界を添える。T08〜T11 は、受信端末の統計の各時点の値と差分、到達を示す捕捉を記録する。T11 は、更新前・更新中・更新後の両端の MKA ログ、送受信 SA（AN、PN、鍵識別子）、通信結果を時刻で対応づける（鍵の値は記録しない）。T04〜T07 は変種（C1〜C6、K1・K2、R1・R2、ST-01〜ST-06）ごとに記録し、結果が依存する条件（Switch の設定、事前共有 CAK、PC 終端）も書く。T07 は、ST の ID ごとに、試験したブランチ・コミット・配布物の `VERSION` を書き、後の比較で同じ ID の行を並べられるようにする。T03 で端末の送信が止まり、Switch 入力を確認できない方向は観測不足とする。端末の SA 消失や疎通停止だけで、Switch 遮断を合格にしない。構成 A、構成 B、netns、QEMU 4 台の結果は分けて記録する。初回接続の成否とリトライ込みの復帰は分けて記録する。

[ノーマルラボ検査書](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/test-spec.md)の NAC、MKA、MAC、SWD を T01〜T03 の 3 件に絞った。T04〜T07 は、`baseline-v0.2.0` で RADIUS・802.1X・MACsec の性質と限界を確かめるために追加した（QEMU 4 台の予備確認で実施。実機では未実施）。ほかの異常条件は、元の詳細版を参照する。
