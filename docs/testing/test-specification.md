# rd_lab システム試験仕様書

| 項目 | 内容 |
| --- | --- |
| 版 | 4.0（2026-12-21）。EAP-TEAP とアテステーションの構成に合わせて TC-ATT-001〜004 を足し、TC-SEC-004・005・007 を見直した（[7.3](#73-eap-tls-の版からの変更)）。3.0 は、Switch がリンクごとに MACsec/MKA を終端する構成に合わせて、端末間 MACsec を前提とした項目を見直した（[7 章](#7-端末間-macsec-の版からの変更)）。版 2.0 は端末間 MACsec の構成用 |
| 評価対象 | `feature/teap-attestation` ブランチの実装 |
| 主な試験環境 | Ubuntu 24.04 の 1 台の中のネットワーク名前空間（ENV-N） |
| 上位文書 | [試験設計書](test-design.md)（要求 REQ、リスク RISK、評価目的 OBJ、障害検知マトリクス、未確定事項 OI） |
| 手順 | [試験実施手順書](netns-test-procedure.md)（コマンド）。性能の測定の定義は[性能試験計画書](performance-plan.md) |
| 状態 | この体系の 36 件は**どれも正式には実施していない（NOT_RUN）**。端末間 MACsec の構成での過去の結果は、この版の合格の根拠にしない。手順の予行と `tests/netns-lab.sh` の予備確認（SM、P2、P3、TA）も、試験の判定ではない |

この文書は「何を、どの基準で確かめるか」を決める。コマンドは書かない。正式な試験項目は、下の 36 件だけである。確認のパターンが複数あるときは、ID を増やさず、サブケース（C1、R2、K3 など）で分ける。

## 1. 試験項目の一覧

機能 5、セキュリティ 16、アテステーション 4、信頼性 6、性能 5、合計 36 件。

| ID | 名前 | 優先度 | 名前空間 | 検証対象機器 |
| --- | --- | --- | --- | --- |
| [TC-FUN-001](#tc-fun-001-正常開通) | 正常開通 | 高 | 可 | 端末 A・B、Switch、RADIUS |
| [TC-FUN-002](#tc-fun-002-ポート単位の独立した認可) | ポート単位の独立した認可 | 高 | 可 | Switch（主）、端末 A・B |
| [TC-FUN-003](#tc-fun-003-切断と再接続) | 切断と再接続 | 高 | 可 | 端末 A・B、Switch |
| [TC-FUN-004](#tc-fun-004-接続中の-sak-更新) | 接続中の SAK 更新 | 高 | 可 | Switch（鍵サーバー）、端末 A・B |
| [TC-FUN-005](#tc-fun-005-端末の状態遷移の網羅) | 端末の状態遷移の網羅 | 中 | 可 | 端末 A |
| [TC-SEC-001](#tc-sec-001-未認可ポートの遮断) | 未認可ポートの遮断 | 高 | 可 | Switch |
| [TC-SEC-002](#tc-sec-002-認可後の平文迂回の禁止) | 認可後の平文迂回の禁止 | 高 | 可 | Switch |
| [TC-SEC-003](#tc-sec-003-切断後の遮断) | 切断後の遮断 | 高 | 可 | Switch（主）、端末 A |
| [TC-SEC-004](#tc-sec-004-端末証明書の検証) | 端末証明書の検証 | 高 | 可 | RADIUS（主）、Switch、端末 A |
| [TC-SEC-005](#tc-sec-005-認可規則によるなりすましの拒否) | 認可規則によるなりすましの拒否 | 高 | 可 | RADIUS（主）、Switch、端末 A |
| [TC-SEC-006](#tc-sec-006-サーバー認証) | サーバー認証 | 高 | 可 | 端末 A（主）、RADIUS |
| [TC-SEC-007](#tc-sec-007-tls-版の下限) | TLS 版の下限 | 中 | 可 | 端末 A、RADIUS |
| [TC-SEC-008](#tc-sec-008-mka-の鍵の不一致) | MKA の鍵の不一致 | 高 | 可 | Switch、端末 A・B |
| [TC-SEC-009](#tc-sec-009-回線上の機密性) | 回線上の機密性 | 高 | 可 | 端末 A・B、Switch |
| [TC-SEC-010](#tc-sec-010-改変フレームの破棄) | 改変フレームの破棄 | 高 | 可 | Switch、端末 B（受信側） |
| [TC-SEC-011](#tc-sec-011-再提示フレームの破棄) | 再提示フレームの破棄 | 高 | 可 | Switch、端末 B（受信側） |
| [TC-SEC-012](#tc-sec-012-退役未知の-sa-フレームの破棄) | 退役・未知の SA フレームの破棄 | 中 | 可 | Switch、端末 B（受信側） |
| [TC-SEC-013](#tc-sec-013-radius-要求の保護) | RADIUS 要求の保護 | 中 | 可 | RADIUS |
| [TC-SEC-014](#tc-sec-014-タグ付き別種別のフレームによる迂回) | タグ付き・別種別のフレームによる迂回 | 高 | 可 | Switch |
| [TC-SEC-015](#tc-sec-015-認可済みポートへの便乗) | 認可済みポートへの便乗 | 中 | 可 | Switch |
| [TC-SEC-016](#tc-sec-016-正規の資格情報を持つ改変端末) | 正規の資格情報を持つ改変端末 | 中 | 一部 | 端末 A、RADIUS、Switch、端末 B |
| [TC-ATT-001](#tc-att-001-アテステーションの証拠の検証) | アテステーションの証拠の検証 | 高 | 可（swtpm） | RADIUS（主）、端末 A |
| [TC-ATT-002](#tc-att-002-端末tpm-の流用の拒否) | 端末・TPM の流用の拒否 | 高 | 可（swtpm） | RADIUS（主）、端末 A・B |
| [TC-ATT-003](#tc-att-003-アテステーションの中断とタイムアウト) | アテステーションの中断とタイムアウト | 高 | 可（swtpm） | RADIUS、Switch、端末 A |
| [TC-ATT-004](#tc-att-004-認可の条件と順序) | 認可の条件と順序 | 高 | 可（swtpm） | RADIUS（主）、Switch、端末 A |
| [TC-REL-001](#tc-rel-001-radius-停止時の新規認証と既存通信) | RADIUS 停止時の新規認証と既存通信 | 高 | 可 | Switch（主）、RADIUS、端末 A・B |
| [TC-REL-002](#tc-rel-002-radius-復旧後の復帰) | RADIUS 復旧後の復帰 | 高 | 可 | 端末 A、Switch、RADIUS |
| [TC-REL-003](#tc-rel-003-switch-の停止異常終了再起動) | Switch の停止・異常終了・再起動 | 高 | 可 | Switch（主）、端末 A・B |
| [TC-REL-004](#tc-rel-004-端末の異常終了とリンク断) | 端末の異常終了とリンク断 | 中 | 一部 | 端末 A・B、Switch、RADIUS |
| [TC-REL-005](#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | MKA の対向喪失と鍵更新中の MKA の欠落 | 中 | 可 | Switch、端末 A・B |
| [TC-REL-006](#tc-rel-006-繰り返しの接続切断鍵更新) | 繰り返しの接続・切断・鍵更新 | 中 | 可 | 端末 A・B、Switch、RADIUS |
| [TC-PRF-001](#tc-prf-001-開通時間と区間の内訳) | 開通時間と区間の内訳 | 高 | 一部 | 全機器 |
| [TC-PRF-002](#tc-prf-002-認可の反映解除と再接続) | 認可の反映・解除と再接続 | 中 | 一部 | Switch、端末 A |
| [TC-PRF-003](#tc-prf-003-鍵更新の時間と通信断) | 鍵更新の時間と通信断 | 高 | 一部 | Switch、端末 A・B |
| [TC-PRF-004](#tc-prf-004-障害からの復旧時間) | 障害からの復旧時間 | 中 | 一部 | 全機器 |
| [TC-PRF-005](#tc-prf-005-macsec-の有無による通信性能) | MACsec の有無による通信性能 | 低 | 一部 | 端末 A・B、Switch |

「一部」は、一部の条件が実機でしか確かめられないこと、または名前空間の値を実機の値として使えないことを示す（[試験設計書 12 章](test-design.md#12-名前空間と実機の違い)）。

## 2. 全項目に共通の事項

### 2.1 開始状態

| 記号 | 状態 | 確かめ方 |
| --- | --- | --- |
| P0 | 4 つの役割が起動済み。両端 `disconnected`、全ポートが未認可・転送なし | `forward_ports` に要素がない。両端に macsec0 がない。Switch に macsec-a・macsec-b はあるが、SA がない |
| P1 | P0 から B だけを接続した。B は `sa-ready`（相手の端末を待たない） | `forward_ports` が macsec-b だけ |
| P1x | P1 で、A の `rd-supplicant` を終了してある | A のプロセスと macsec0 がない |
| P2 | 基準状態。両端 `sa-ready`、`forward_ports` が macsec-a と macsec-b、双方向の MACsec ping が通る | 手順書 3.2 |

どの状態でも、試験用の nft テーブル・qdisc・近隣エントリ・アドレスが残っていないことを前提にする（手順書 3.10）。

### 2.2 根拠の区別

| 印 | 意味 |
| --- | --- |
| 【規格】 | IEEE 規格または RFC が定める動作。本文と照合していない条項は、番号を書かず「未照合」とする（OI-10） |
| 【OSS】 | wpa_supplicant 2.12、hostapd 2.12、FreeRADIUS 3.2.11、Linux カーネルの実装の動作。規格の要求とは限らない |
| 【rd_lab】 | rd_lab の C ソース・設定テンプレートが決めた動作。規格の要求ではない |

規格への適合は主張しない。

### 2.3 判定

| 判定 | 使う場面 |
| --- | --- |
| PASS | 合格基準を全部満たした |
| FAIL | 合格基準を 1 つでも満たさない |
| INCONCLUSIVE | 証拠が足りない（入力が 0、捕捉の失敗、対照が通らない） |
| CHARACTERIZED | 合格の線がない動作・限界・性能を、決めた条件で記録した。**PASS ではない** |
| BLOCKED | 環境がなくて実施できない |
| NOT_RUN | 実施していない |

- **遮断**: 入力 ≥1 かつ出力 0 で PASS、出力 ≥1 で FAIL、入力 0 で INCONCLUSIVE。出力側が許可された通信を数えられることを、同じ試験の中で示す
- **拒否**: 正規の条件で通ること（対照）を、同じ試験の中で示す。対照が通らなければ INCONCLUSIVE
- ある機器の状態を、別の機器の状態の根拠にしない。端末が MKPDU の途絶に気付いても、Switch や RADIUS が気付いたことにはならない
- 検知できないこと（検知の機構がないこと）を確かめた場合は、その事実が試験の結果である。実装していない検知を合格基準にしない
- サブケースごとに 1 行で判定する。どれか 1 つが FAIL なら、その ID は FAIL
- 正規の設定に戻す接続は、端末ごとに 3 回まで。何回目で成功したかを必ず書く

### 2.4 証跡と秘密

- 証跡は `/var/log/rd_lab/evidence/<ID>/` に置く。pcap と証跡はコミットしない
- 秘密鍵、MSK、CAK、SAK、RADIUS 共有秘密の値を、記録・ログ・報告に書かない。`ip macsec show` の `key` と MKPDU の MI・KN は識別子で、鍵の値ではない
- 試験の最後に `tests/check-secrets.sh` で証跡を走査する
- 実行ごとに、配布物の `VERSION`、Git のコミット、カーネル・iproute2 の版、実施日時（UTC）、実施者を残す

### 2.5 端末状態の変化の固定 ID

TC-SEC-016 で使う。アテステーションを含む版との比較のため、ID と作り方は旧体系から変えていない。

| ID | 変化 |
| --- | --- |
| ST-00 | 基準（配布物のまま） |
| ST-01 | 承認していないプロセスが動いている |
| ST-02 | `rd-supplicant` の実行ファイルに 1 バイト足した複製から起動する |
| ST-03 | `kay.conf` の `macsec_integ_only=1`（暗号化なし）の複製から起動する |
| ST-04 | `kay.conf` の `macsec_replay_protect=0`（リプレイ保護なし）の複製から起動する |
| ST-05 | 別に起動した OS で、同じ資格情報を使う（**名前空間では不可**） |
| ST-06 | ST-00 で接続した後に、ST-01 と設定ファイルの変更を加える |

### 2.6 資格情報の変種

`tests/netns/mkvariants.sh` が作る。値は表示されない。

| 変種 | 内容 | 使う項目 |
| --- | --- | --- |
| C1・C2・C7・C9 | 別の CA、期限切れ、期限前、5 分後に期限が切れる | TC-SEC-004 |
| C3・C6・C10 | 名乗りの不一致、登録外の CN、B の資格情報をポート A で使う | TC-SEC-005 |
| C4・C5・C8 | 端末が信頼する CA が違う、サーバー名が違う、サーバー証明書の期限切れ | TC-SEC-006 |
| k1・k2・k3 | RADIUS の応答を書き換えた raddb の写し。k1: MSK が別の値（CAK と CKN の両方が違う）、k2: Session-Id が別の値（CKN だけが違う）、k3: EAP-Key-Name がない。`mkvariants.sh` ではなく手順の中で作る | TC-SEC-008 |

## 3. 機能（5 件）

### TC-FUN-001 正常開通

手順: [手順書の TC-FUN-001](netns-test-procedure.md#tc-fun-001-正常開通)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-FUN-001・002・004・005・006（OBJ-FUN-01）。優先度 高。名前空間: 可 |
| 試験目的 | 正当な端末 A・B が、それぞれ Switch との間で認証・認可・MKA を経て、Switch を通して MACsec で双方向に通信できることを確かめる。ほかの拒否・遮断の試験の対照になる |
| 検証対象機能 | EAP-TEAP の相互認証とアテステーション、ポートの認可、MSK からの CAK/CKN の導出、リンクごとの MKA による SAK の共有、送受信 SA の設定、Switch での復号と再暗号化、双方向通信 |
| 検証対象機器 | 端末 A・B、Switch、RADIUS |
| 検証対象ソフトウェア | rd-supplicant（`connect_access_port`、`start_kay`、`ensure_macsec_interface_address`）、wpa_supplicant（EAPOL、KaY）、rd-switch（認可、KaY の開始、転送の制御、`macsec_link.c`）、hostapd（Authenticator、KaY）、rd-radius（FreeRADIUS）、カーネル MACsec |
| 根拠 | 【rd_lab】[基本設計書 4・6.1](../basic-design.md)、最終 EAP 成功の後だけ MKA を始める。【OSS】KaY の SAK の配布。【規格】TEAP は RFC 9930、MKA は IEEE 802.1X、MACsec は IEEE 802.1AE（条項は未照合、OI-10） |
| 事前条件 | 状態 P0 |
| 試験シナリオ | (a) B が先に接続し、A が後から接続する。(b) A と B を 1 秒以内に続けて接続する |
| 試験操作 | 端末のメニュー 1。両端が `sa-ready` になったら双方向に ping を 5 回 |
| 観測点 | lan-a・lan-b（EAPOL、MKPDU、MACsec）、ctl-sw（RADIUS）、両端の macsec0、Switch の macsec-a・macsec-b、`forward_ports`、`decisions.log` |
| 観測内容 | EAP-TEAP の成功、アテステーションの成功、Accept、認可と転送の許可の時刻、MKPDU の MI・MN・KN・AN・Live Peer・Key Server・Distributed SAK・SAK Use、送受信 SA、ping |
| 期待結果 | 両端が EAP-TEAP（アテステーションを含む）に成功し、両ポートが認可される。Switch が各リンクの鍵サーバーになり、リンクごとに別の SAK を配る。各リンクの両端が同じ AN・KI の送受信 SA を持つ。転送が許可され、ping が双方向に届く |
| 合格基準 | (a)(b) とも、(1) 認証成功から 5 秒以内に、Switch のログにそのポートの認可が出る。(2) 各端末は、自分の接続操作から 60 秒以内に、相手の状態によらず `sa-ready` になり、その仮想 NIC が `forward_ports` に現れる。(3) ping が双方向 5/5。(4) b の data out ≥1。(5) 端末 A と macsec-a、端末 B と macsec-b の KI がそれぞれ一致し、2 本のリンクの KI は違う。(6) 端末の MKPDU が相手の端末に届かない。(7) 配った秘密と設定に CAK/CKN がなく、各リンクの端末と Switch のログの EAP セッションの表示が一致し、2 本のリンクでは違う。時間は判定の待ち時間の上限で、性能の基準ではない |
| 不合格時の判断 | どこまで進んだかで切り分ける。Accept がない → RADIUS・証明書。Accept があるのに未認可 → rd-switch・hostapd。認可済みで KaY が始まらない → RADIUS の応答の鍵素材。KaY が始まって Live Peer 0 → 両側のログの EAP セッションの表示が同じか。`sa-ready` なのに転送されない → rd-switch のログの 6 条件（eap・authorized・mka・sa・link・aes256）。1 回目だけ失敗し 3 回以内に成功したら、(2) を FAIL とし、失敗した試行のログを残す |
| 観測不足時の判断 | pcap に MKPDU がないときは、`counters` の mka in が増えているかを見る。増えていれば捕捉の誤り、増えていなければ送信されていない。前者は INCONCLUSIVE でやり直す |
| 証跡 | `*-ports.txt`、`*-macsec.txt`、`diff.txt`、pcap 3 本、`mka.txt`、各役割のログ |
| 復旧手順 | そのまま P2 として次に使える。終えるときは両端で `3` → `0` |

### TC-FUN-002 ポート単位の独立した認可

手順: [手順書の TC-FUN-002](netns-test-procedure.md#tc-fun-002-ポート単位の独立した認可)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-FUN-002・003（OBJ-FUN-02、RISK-01）。優先度 高。名前空間: 可 |
| 試験目的 | 片方の端末の認証と鍵の確立が、もう片方のポートの認可・転送に影響せず、相手の端末を待たずに進むことを確かめる |
| 検証対象機能 | ポート単位の認可、リンクごとの MKA、未認可ポートでの認証用 EAPOL の受け付け |
| 検証対象機器 | Switch（主）、端末 A・B |
| 検証対象ソフトウェア | rd-switch（`on_station_authorized`、転送の制御、nft の `forward_ports` と物理 NIC の入口の規則）、hostapd |
| 根拠 | 【rd_lab】基本設計書 4・6.3、`port.nft`。【規格】IEEE 802.1X のポートアクセス制御（条項は未照合） |
| 事前条件 | 状態 P0 |
| 試験シナリオ | (a) A だけ接続する。(b) A を切断し、B だけ接続する |
| 試験操作 | 端末のメニュー 1、3。0.1 秒ごとに `forward_ports` を読む |
| 観測点 | `forward_ports`、lan-a・lan-b（認証用 EAPOL）、端末の状態表示 |
| 観測内容 | 転送を許した仮想 NIC の名前と時刻、未認可のポートの上での EAPOL の往復、端末の状態 |
| 期待結果 | 認証した側だけが認可され、その仮想 NIC だけが許可される。端末は相手を待たずに `sa-ready` になる。相手がいないので、端末間の通信はない |
| 合格基準 | (1) (a) で許可されるのは macsec-a だけ、(b) で（A の切断の後に）許可されるのは macsec-b だけ。(2) 他方の仮想 NIC は観測の間に一度も現れない。(3) 認証した端末が `sa-ready` になる。(4) 認証の前のポートで、EAPOL の要求と応答の両方が観測できる |
| 不合格時の判断 | 他方のポートが開いたら、その時刻の Switch の `段階=ポート認可` の行の対象と契機を見る。重大な欠陥（認可の誤り）として記録する |
| 観測不足時の判断 | `auth-watch.sh` の観測回数が予定の 8 割未満、または Switch が動いていないときは INCONCLUSIVE |
| 証跡 | `a-only.txt`、`b-only.txt`、`*-eapol.pcap`、Switch のログ |
| 復旧手順 | 両端で `3`。P0 に戻る |

### TC-FUN-003 切断と再接続

手順: [手順書の TC-FUN-003](netns-test-procedure.md#tc-fun-003-切断と再接続)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-FUN-008・009・010（OBJ-FUN-03、RISK-14）。優先度 高。名前空間: 可 |
| 試験目的 | 切断の操作で端末と Switch の両方が片付き、再接続で元に戻ることを確かめる |
| 検証対象機能 | EAPOL-Logoff、認可の解除、KaY・MACsec IF・SA の撤去、再認証 |
| 検証対象機器 | 端末 A・B、Switch |
| 検証対象ソフトウェア | rd-supplicant（`disconnect_access_port`、`connect_access_port`）、rd-switch（認可の解除、KaY の停止、転送の停止）、hostapd（Logoff の処理） |
| 根拠 | 【rd_lab】基本設計書 5.1・6.3。【規格】EAPOL-Logoff は IEEE 802.1X（条項は未照合）。【OSS】hostapd の Authenticator 状態機械 |
| 事前条件 | 状態 P2 |
| 試験シナリオ | (a) A をメニュー 3 で切断し、メニュー 1 で接続する。(b) B をメニュー 4 で再接続する |
| 試験操作 | 端末のメニュー 3、2、1、4 |
| 観測点 | lan-a（Logoff）、`forward_ports`、端末 A の macsec0、状態表示 |
| 観測内容 | Logoff の数、macsec-a の転送が止まる時刻、macsec-b の維持、A の 4 項目（state、auth、kay、macsec_if）、Switch の A 側の SA、B の状態、再接続後の SA と ping |
| 期待結果 | Logoff が 1 つ出て、ポート A だけが未認可になり、A 側の KaY と SA が両端から消える。B は `sa-ready` のまま。再接続で双方向の通信に戻る |
| 合格基準 | (1) Logoff が lan-a で観測される。(2) 10 秒以内に macsec-a が `forward_ports` から消え、Switch のログにポート A の解除と KaY の停止が出る。macsec-b は残る。(3) A の表示が `disconnected`・`auth: stopped`・`kay: stopped`・`macsec_if=none`、`ip macsec show` が空。(4) B が `sa-ready` のままで、B の KI が変わらない。(5) 再接続の後、ログの EAP セッションの表示が切断の前と違う（新しい CAK/CKN）。(6) (a)(b) とも 3 回以内の接続で TC-FUN-001 の (2)(3) を満たす。1 回目の成否は別に記録する |
| 不合格時の判断 | Logoff があるのに閉じない → Switch 側。Logoff がない → 端末側。macsec0 が残る → 端末側の撤去の欠陥 |
| 観測不足時の判断 | Logoff が pcap にないが、Switch のログに `EAPOL-Logoff受信` があれば、捕捉の誤りとして取り直す |
| 証跡 | `a-ports.txt`、`a.pcap`、`a-macsec.txt`、ログ |
| 復旧手順 | P2 のまま終わる |

### TC-FUN-004 接続中の SAK 更新

手順: [手順書の TC-FUN-004](netns-test-procedure.md#tc-fun-004-接続中の-sak-更新)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-FUN-007（OBJ-FUN-04、RISK-22）。優先度 高。名前空間: 可 |
| 試験目的 | 接続したまま、片方のリンクだけが新しい SAK に切り替わり、古い SA が片付くこと、もう一方のリンクが影響を受けないこと、更新が PN の閾値を契機にすることを確かめる |
| 検証対象機能 | PN を契機とする SAK の更新、鍵サーバー（Switch）による SAK の配布、新旧 SA の併存、旧 SA の退役、リンクごとの鍵の独立 |
| 検証対象機器 | Switch（鍵サーバー）、端末 A・B |
| 検証対象ソフトウェア | KaY（端末は wpa_supplicant、Switch は hostapd の `src/pae/ieee802_1x_kay.c`、`PENDING_PN_EXHAUSTION` 0xC0000000）と CP（`ieee802_1x_cp.c`、退役 3 秒）、カーネル MACsec |
| 根拠 | 【OSS】閾値 0xC0000000 と退役 3 秒は wpa_supplicant・hostapd の実装。【規格】PN の枯渇の前の更新は IEEE 802.1X（条項は未照合）。【rd_lab】リンクごとに別の EAP セッションの鍵を使う。【OSS】EAP から導出した鍵では Authenticator（Switch）が鍵サーバーになる |
| 事前条件 | 状態 P2 |
| 試験シナリオ | U0: Switch の macsec-a の次の PN を 0xBFFFFF00 に進める（閾値の手前）。U1: 同じく 0xC0000100 に進める（A のリンク）。U2: 端末 B の macsec0 の次の PN を 0xC0000100 に進める（B のリンク） |
| 試験操作 | `ip macsec set … pn`。U1・U2 では両方向に 0.05 秒間隔の ping を流す |
| 観測点 | Switch の macsec-a・macsec-b（SA）、対象のリンクの捕捉（MKPDU、MACsec の AN）、OSS ログ、`decisions.log` |
| 観測内容 | 送信 AN・KI の変化、Distributed SAK、新旧 SA の併存時間、旧 SA の消える時刻、`exhaustion` の行、ping の欠落と最大間隔 |
| 期待結果 | U1・U2 で対象のリンクだけ AN と KI が変わり、約 3 秒の併存の後に旧 SA が消える。新しい SAK は Switch が配る。もう一方のリンクと認証は変わらない。U0 では何も変わらない |
| 合格基準 | U1・U2: (1) Switch の MAC から Distributed SAK が出る。(2) 対象のリンクの両端の送信 AN と KI が変わる。(3) 新しい AN の RX の PN が増える。(4) 切り替えから 30 秒以内に旧 AN が両端から消える。(5) `decisions.log` の行数が変わらない。(6) **もう一方のリンクの AN と KI が変わらない**。U0: 両リンクの AN と KI が変わらない。ping の欠落は記録だけ |
| 不合格時の判断 | `exhaustion` が出て SAK が配られない → Live Peer の有無を見る。配られたのに切り替わらない → CP・カーネル。旧 SA が残る → 退役の欠陥。もう一方のリンクも変わった → 鍵の独立の欠陥（重大） |
| 観測不足時の判断 | PN を進める操作がエラーになった、または監視が更新をまたいでいないときは INCONCLUSIVE |
| 証跡 | `u*-sw-a.*`・`u*-sw-b.*`、`u*-ping-*.txt`、`u*-lan.pcap`、`u*-mka.txt`、OSS ログ |
| 復旧手順 | U0 の後は PN が大きいまま残るので、U1 を続けるか、A でメニュー 4 |

### TC-FUN-005 端末の状態遷移の網羅

手順: [手順書の TC-FUN-005](netns-test-procedure.md#tc-fun-005-端末の状態遷移の網羅)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-FUN-011・001・004・008（OBJ-FUN-05）。優先度 中。名前空間: 可 |
| 試験目的 | 端末の 4 状態で各操作をしたときの移り先が仕様どおりで、表示とカーネルの状態が食い違わないことを確かめる |
| 検証対象機能 | 端末の状態管理、認証のタイムアウト、プロセスの終了処理 |
| 検証対象機器 | 端末 A |
| 検証対象ソフトウェア | rd-supplicant（`derive_connection_state`、`update_connection_state`、`stop_on_auth_timeout`、メニュー処理、シグナル処理） |
| 根拠 | 【rd_lab】[基本設計書 6.2](../basic-design.md#62-端末)、[メニュー操作の資料](../supplicant-operation-and-faults.md) |
| 事前条件 | 状態 P1 |
| 試験シナリオ | 状態 4 つ × 操作（1・3・4・0・待つ）。`authenticated-waiting-mka` は、Switch との間の MKPDU を止めて作る（相手の端末がいなくても `sa-ready` になるため）。ほかに、Ctrl-D（標準入力の終了）と SIGTERM |
| 試験操作 | 状態を作る → 操作 → 状態表示 → カーネルの macsec0 を見る |
| 観測点 | 端末 A のメニューとログ、端末 A の名前空間の macsec0 |
| 観測内容 | `state: X -> Y` の行、`macsec_if=`、`ip link` の macsec0、終了コード |
| 期待結果 | 手順書の表の「→」のとおり移る。`disconnected` から直接 `sa-ready` にならない |
| 合格基準 | (1) 表の「→」の遷移が全部起きる。(2) `disconnected` → `sa-ready` の直接の遷移が 0 件。(3) 認証のタイムアウトで MKA が始まらない。(4) どのセルでも表示の `macsec_if` とカーネルの macsec0 の有無が一致する。(5) 異常終了がない。仕様に定めのないセルの移り先は CHARACTERIZED |
| 不合格時の判断 | 違った遷移のログの前後を残し、OSS の状態（`wpa_state`）と rd_lab の状態のどちらが違うかを書く |
| 観測不足時の判断 | 状態を作れなかったセル（`authenticating` が短すぎるなど）は INCONCLUSIVE とし、RADIUS を止めて作り直す |
| 証跡 | 端末 A のログ（全遷移）、セルごとの結果の表 |
| 復旧手順 | RADIUS を起動し、試験用の規則を消す。メニュー 0 や SIGTERM の後は、ポート A の認可は MKA の失効（約 6〜7 秒）で消える。全ポートが閉じたことを手順書 3.3 で確かめる |

## 4. セキュリティ（16 件）

### TC-SEC-001 未認可ポートの遮断

手順: [手順書の TC-SEC-001](netns-test-procedure.md#tc-sec-001-未認可ポートの遮断)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-001、REQ-FUN-003（OBJ-SEC-01、RISK-01）。優先度 高。名前空間: 可 |
| 試験目的 | 認証に成功していないポートを経由して、どの種類のデータも相手に届かないことを確かめる |
| 検証対象機能 | 物理 NIC の入口の破棄、MACsec の受信検証、転送の許可の 6 条件（EAP 認証・認可・MKA・SA・リンク・暗号スイート）、既定の破棄 |
| 検証対象機器 | Switch |
| 検証対象ソフトウェア | rd-switch、nftables の `netdev rd_lab`（入口）と `bridge rd_lab`（`forward` チェーン。どちらも policy drop）、Linux bridge、カーネル MACsec |
| 根拠 | 【rd_lab】物理 NIC をブリッジに入れず、6 条件がそろった仮想 NIC の間だけを転送することは rd_lab の方針（`port.nft`、`main.c`）。【規格】未認可ポートの遮断の考え方は IEEE 802.1X（条項は未照合） |
| 事前条件 | 状態 P0 |
| 試験シナリオ | 両側未認可、A だけ認可、B だけ認可の 3 状態 × `macsec`・`mka`・`plain` × 2 方向 = 18 通り |
| 試験操作 | 各状態で試験フレームを 10 個ずつ両方向に注入し、平文の ping を試す |
| 観測点 | Switch の入出力カウンタ、受信側の access0、`forward_ports` |
| 観測内容 | 送信側の物理 NIC の in、相手側の仮想 NIC の data out、受信側の目印 `RDLAB-PROBE`、平文 ping |
| 期待結果 | 全部の組で、入力はあり、転送の出力は 0 |
| 合格基準 | (1) `forward_ports` が状態ごとに「空」「macsec-a だけ」「macsec-b だけ」。(2) 18 通り全部で入力 ≥1 かつ data の out 0。(3) 受信側に目印 0 件。(4) 平文 ping の応答 0。(5) 対照: 両側許可の MACsec ping で b の data out ≥1 |
| 不合格時の判断 | 出力 ≥1 が 1 組でもあれば FAIL。漏れた種別・方向・状態と、その時の `nft list ruleset` を残す |
| 観測不足時の判断 | 入力 0 の組は INCONCLUSIVE。(5) が成り立たなければ、出力 0 の組も全部 INCONCLUSIVE（観測点が数えられていない） |
| 証跡 | `*-diff.txt`、`*-ports.txt`、`*-in.pcap`、`summary.txt`、`ok-diff.txt` |
| 復旧手順 | 両端で `3`。P0 に戻る |

### TC-SEC-002 認可後の平文迂回の禁止

手順: [手順書の TC-SEC-002](netns-test-procedure.md#tc-sec-002-認可後の平文迂回の禁止)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-002（OBJ-SEC-01、RISK-11）。優先度 高。名前空間: 可 |
| 試験目的 | 両側が許可された後も、平文が Switch を通らないことを確かめる |
| 検証対象機能 | 物理 NIC の入口での平文の破棄 |
| 検証対象機器 | Switch |
| 検証対象ソフトウェア | nftables の `netdev rd_lab`（`ingress_a`・`ingress_b`） |
| 根拠 | 【rd_lab】平文の全面遮断は rd_lab の方針（基本設計書 4）。規格の要求ではない |
| 事前条件 | 状態 P2 |
| 試験シナリオ | アクセス NIC の平文アドレスでの ping と試験フレーム `plain` を、両方向に送る |
| 試験操作 | 平文 ping 3 回、`plain` 10 個、対照の MACsec ping 3 回 |
| 観測点 | Switch のカウンタ、受信側の access0 |
| 観測内容 | plain の in（捨てた数）、data の in・out、目印の有無 |
| 期待結果 | 平文は入口で捨てられ、ブリッジに入らない。MACsec で受けたものだけが転送される |
| 合格基準 | 両方向とも、(1) plain の in ≥1。(2) data の in・out の増分が、対照の MACsec ping の分だけ。(3) 受信側に目印 0 件。(4) 平文 ping の応答 0。(5) 対照の data out ≥1 |
| 不合格時の判断 | 平文が相手に届いたら FAIL。`netdev rd_lab` の規則と、`ip link show master br0`（物理 NIC が入っていないこと）を見る |
| 観測不足時の判断 | plain の in が 0、または対照が通らなければ INCONCLUSIVE |
| 証跡 | `diff.txt`、`b-in.pcap`、`a-in.pcap` |
| 復旧手順 | 捕捉を止める。P2 のまま |

### TC-SEC-003 切断後の遮断

手順: [手順書の TC-SEC-003](netns-test-procedure.md#tc-sec-003-切断後の遮断)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-003（OBJ-SEC-01、RISK-14）。優先度 高。名前空間: 可 |
| 試験目的 | A を切断した後、A・B の間にどの種別も流れないことを、方向ごとに確かめる |
| 検証対象機能 | 認可を外したポートの遮断 |
| 検証対象機器 | Switch（主）、端末 A |
| 検証対象ソフトウェア | rd-switch（認可の解除、KaY の停止、転送の停止）、nftables の `forward_ports` |
| 根拠 | 【rd_lab】基本設計書 6.3 |
| 事前条件 | 状態 P2 |
| 試験シナリオ | A を切断する。(1) 注入しない 3 秒の窓、(2) 両方向に `macsec`・`mka`・`plain` を注入 |
| 試験操作 | メニュー 3、カウンタの前後、試験フレームの注入、平文 ping |
| 観測点 | Switch のカウンタ、受信側の access0、lan-b |
| 観測内容 | B のリンクの MKPDU が続くこと、A 側へ何も出ないこと、注入した種別の in と data の out |
| 期待結果 | 入力のあった全部の組で data の out 0。B のリンクの MKA は続く |
| 合格基準 | 入力を確かめた全部の方向・種別で出力 0、目印 0 件、平文 ping の応答 0 |
| 不合格時の判断 | 出力 ≥1 は FAIL。切断の時刻、ポートの閉じた時刻、漏れたフレームの時刻を並べる（閉じる前の残りなら、TC-PRF-002 の D-LEAK と合わせて書く） |
| 観測不足時の判断 | 窓の中で入力のない種別は INCONCLUSIVE とし、注入の結果で判定する |
| 証跡 | `window-diff.txt`、`after-disc-diff.txt`、pcap、`ports.txt` |
| 復旧手順 | A でメニュー 1。P2 に戻す |

### TC-SEC-004 端末証明書の検証

手順: [手順書の TC-SEC-004](netns-test-procedure.md#tc-sec-004-端末証明書の検証)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-004、REQ-FUN-004（OBJ-SEC-02、RISK-02）。優先度 高。名前空間: 可 |
| 試験目的 | 発行者・有効期間が正しくない証明書の端末が拒否されることを確かめる |
| 検証対象機能 | RADIUS での端末証明書の連鎖と有効期間の検証、認証失敗時にポートを開かず MKA を始めないこと |
| 検証対象機器 | RADIUS（主）、Switch、端末 A |
| 検証対象ソフトウェア | rd-radius（FreeRADIUS の EAP-TEAP と OpenSSL）、rd-switch、rd-supplicant（`check_authentication_progress`） |
| 根拠 | 【規格】証明書の検証は RFC 5280、TEAP は RFC 9930。【OSS】検証の実装は OpenSSL。失敗時に MKA を始めないのは【rd_lab】 |
| 事前条件 | 状態 P1x。変種の証明書を作ってある |
| 試験シナリオ | C1: 別の CA、C2: 期限切れ、C7: 有効期間の開始が未来、C9: 途中で期限が切れる（期限内は対照、期限後は拒否） |
| 試験操作 | A を変種のバンドルで起動してメニュー 1。失敗の間に試験フレームを注入 |
| 観測点 | `decisions.log`、`forward_ports`、A の access0、Switch のカウンタ |
| 観測内容 | 拒否の理由（OpenSSL のエラー番号 20・10・9）、ポート A の開閉、A の MKPDU の数、注入の行き先 |
| 期待結果 | C1・C2・C7・C9（期限後）は拒否される。C9（期限内）は接続できる |
| 合格基準 | 拒否の 4 変種で、(1) ポート A が一度も開かない。(2) A の `accept` がなく `reject` の理由が上の番号と合う。(3) A の MKPDU 0 件。(4) 注入の出力 0。(5) C9（期限内）が接続できる。期限後に既存の接続が続くかは CHARACTERIZED（再認証がないため続くと予想） |
| 不合格時の判断 | accept が出たら FAIL。証明書の `openssl x509 -dates -issuer` と RADIUS の時刻を残す |
| 観測不足時の判断 | 変種が意図どおりに作れていない（`openssl verify` の結果が違う）、または A の EAP が RADIUS に届いていない場合は INCONCLUSIVE |
| 証跡 | `variants.txt`、変種ごとの `*-ports.txt`・`*-decisions.txt`・`*-diff.txt`・`*-a.pcap` |
| 復旧手順 | A で `3` → `0`。正規の設定で起動し直す |

### TC-SEC-005 認可規則によるなりすましの拒否

手順: [手順書の TC-SEC-005](netns-test-procedure.md#tc-sec-005-認可規則によるなりすましの拒否)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-005（OBJ-SEC-02、RISK-03）。優先度 高。名前空間: 可 |
| 試験目的 | 正しい CA の証明書でも、名乗りと合わない端末・登録外の端末が拒否されることを確かめる |
| 検証対象機能 | 証明書の CN と EAP Identity の照合、登録端末の確認 |
| 検証対象機器 | RADIUS（主）、Switch、端末 A |
| 検証対象ソフトウェア | rd-radius の raddb（`sites-enabled/rd_lab` の認可規則） |
| 根拠 | 【rd_lab】CN による認可規則は rd_lab 独自。規格の要求ではない |
| 事前条件 | 状態 P1x（C10 では B も終了しておく） |
| 試験シナリオ | C3: 証明書 A で B を名乗る。C6: 登録外の C。C10（限界）: B の正規の資格情報をポート A で使う |
| 試験操作 | A を変種の設定で起動してメニュー 1 |
| 観測点 | `decisions.log`、`forward_ports`、A の access0 |
| 観測内容 | `authz` の結果と理由、証明書の CN、`nas=`、ポート A の開閉 |
| 期待結果 | C3・C6 は拒否。C10 は受け入れられる（ポートと端末の結び付けは規則にない） |
| 合格基準 | C3 の理由が「CN と EAP Identity が不一致」、C6 の理由が「CN が登録外の端末」で、どちらもポート A が一度も開かず、A の MKPDU 0 件、注入の出力 0。C10 は CHARACTERIZED |
| 不合格時の判断 | ポートが開いたら FAIL。理由の文が違うだけなら、規則のどの行で拒否されたかを調べて書く |
| 観測不足時の判断 | `authz` の行がない（証明書の検証の段階で落ちた）場合は、認可規則を試せていないので INCONCLUSIVE |
| 証跡 | 変種ごとの 3.9 の証跡、C10 の `decisions.log` と `forward_ports` |
| 復旧手順 | A で `3` → `0`。A・B を正規の設定で起動し直す |

### TC-SEC-006 サーバー認証

手順: [手順書の TC-SEC-006](netns-test-procedure.md#tc-sec-006-サーバー認証)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-006（OBJ-SEC-02、RISK-04）。優先度 高。名前空間: 可 |
| 試験目的 | 端末が、信頼できない RADIUS を拒否することを確かめる |
| 検証対象機能 | 端末でのサーバー証明書の連鎖・名前・有効期間の検証 |
| 検証対象機器 | 端末 A（主）、RADIUS |
| 検証対象ソフトウェア | wpa_supplicant（`ca_cert`、`domain_match`）と OpenSSL、rd-supplicant の `auth.conf` テンプレート |
| 根拠 | 【規格】サーバーの検証は RFC 5216・RFC 9190。【OSS】`domain_match` は wpa_supplicant の機能。【rd_lab】使う名前は `radius_server_name` |
| 事前条件 | 状態 P1x |
| 試験シナリオ | C4: 端末が信頼する CA が違う。C5: 期待するサーバー名が違う。C8: RADIUS の証明書が期限切れ |
| 試験操作 | C4・C5 は A の設定、C8 は RADIUS のバンドルを変えて、A でメニュー 1 |
| 観測点 | 端末 A のログ、RADIUS のログと `decisions.log`、`forward_ports`、A の access0 |
| 観測内容 | 検証の失敗の理由、送った TLS アラート、ポート A、A の MKPDU |
| 期待結果 | 端末が検証に失敗してアラートを送り、認証は成立しない |
| 合格基準 | 3 変種とも、(1) 端末 A に `サーバー証明書検証 … 結果=失敗` の行。(2) `accept` がない。(3) ポート A が一度も開かない。(4) A の MKPDU 0 件 |
| 不合格時の判断 | 認証が成功したら FAIL（中間者に接続しうる）。`auth.conf` の展開後の内容のうち CA と名前の行を確かめる |
| 観測不足時の判断 | 端末の検証の行がなく、タイムアウトだけなら INCONCLUSIVE（RADIUS に届いていない） |
| 証跡 | 3.9 の証跡、T1・T4 のログ |
| 復旧手順 | RADIUS を正規のバンドルで起動し直し、P0 に戻す |

### TC-SEC-007 TLS 版の下限

手順: [手順書の TC-SEC-007](netns-test-procedure.md#tc-sec-007-tls-版の下限)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-007（OBJ-SEC-02、RISK-05）。優先度 中。名前空間: 可 |
| 試験目的 | TLS 1.2 以外の版では認証が成立しないことを確かめる。古い版への引き下げと、鍵の導出が定まっていない TLS 1.3 の両方を拒否する |
| 検証対象機能 | TLS の最小・最大の版の制限 |
| 検証対象機器 | 端末 A、RADIUS |
| 検証対象ソフトウェア | rd-supplicant の `auth.conf`（`phase1`）、raddb の `mods-enabled/eap`（`tls_min_version`・`tls_max_version`）、OpenSSL |
| 根拠 | 【rd_lab】TLS 1.2 だけにすることは rd_lab の設定。【OSS】どちらの TEAP も TLS 1.3 の鍵導出に対応していない（[調査結果](../teap-tls13-investigation.md)）。【規格】TLS 1.2 は RFC 5246 |
| 事前条件 | 状態 P1x。変えた複製を作ってある（製品の配布物は変えない） |
| 試験シナリオ | V0: 正規（対照）。V1: 端末だけ TLS 1.1。V2: 端末だけ TLS 1.3 |
| 試験操作 | A でメニュー 1 |
| 観測点 | A の access0（TLS ハンドシェイク）、`decisions.log`、`forward_ports` |
| 観測内容 | ClientHello・ServerHello の有無と `supported_version`、アラート |
| 期待結果 | V1・V2 は ServerHello が返らずに失敗する。V0 は TLS 1.2（0x0303）で成功する |
| 合格基準 | (1) V1・V2 で ServerHello 0 件、`accept` なし、ポート A が一度も開かない。(2) V0 で ServerHello が 0x0303（`supported_versions` なし）、接続できる |
| 不合格時の判断 | V1・V2 で成功したら FAIL。どちらの側の制限が効いていないかを、ServerHello の版で判断する |
| 観測不足時の判断 | ClientHello が pcap にない、または複製の設定が変わっていないときは INCONCLUSIVE |
| 証跡 | `v*-tls.txt`、3.9 の証跡、複製の設定の該当行 |
| 復旧手順 | 複製を消す |

### TC-SEC-008 MKA の鍵の不一致

手順: [手順書の TC-SEC-008](netns-test-procedure.md#tc-sec-008-mka-の鍵の不一致)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-008（OBJ-SEC-03、RISK-06・19）。優先度 高。名前空間: 可 |
| 試験目的 | 認証に成功していても、端末と Switch の MKA の鍵が一致しない、または導出できないときは、MACsec が成立せず、データが転送されないことを確かめる |
| 検証対象機能 | MSK と Session-Id の検査、CKN の照合、認可だけでは転送しないこと |
| 検証対象機器 | Switch、端末 A・B、RADIUS（応答を変える側） |
| 検証対象ソフトウェア | rd-switch（`read_session_keying`、`start_session`、転送の条件）、KaY（端末と Switch の `ieee802_1x_kay_mkpdu_validity_check` など） |
| 根拠 | 【規格】EAP-Key-Name は RFC 7268 2.2。CAK・CKN による参加者の認証は IEEE 802.1X の MKA（条項は未照合）。【OSS】CKN が違う MKPDU を、ICV の検証の前に捨てるのは実装の順序。CKN も MSK から導出するので、CAK だけが違う条件はこの方法では作れない（CKN が正しく ICV だけが違う MKPDU の拒否は、32 件でも自動試験でも切り分けていない） |
| 事前条件 | A は正規の応答で接続済み。B は終了してある |
| 試験シナリオ | K1: B への応答の MSK が別の値（CAK と CKN の両方が違う）。K2: B への応答の Session-Id が別の値（CKN だけが違う）。K3: B への応答に EAP-Key-Name がない。対照: 正規の応答 |
| 試験操作 | RADIUS を変種の raddb で起動し直し、B を接続して 60 秒待つ |
| 観測点 | lan-b（MKPDU）、`forward_ports`、Switch のログ、両端の状態、B と Switch の OSS ログ |
| 観測内容 | B と Switch の MKPDU、Live Peer の数、SA の数、ICV 不一致の件数、KaY を始めなかった理由、ping |
| 期待結果 | ポート B は認可されるが、B と Switch の間の SA はできず、macsec-b への転送は許可されない。B は約 12 秒ごとに認証からやり直す。A のリンクは影響を受けない |
| 合格基準 | K1〜K3 とも、(1) Switch のログにポート B の認可が出る。(2) K1・K2 では lan-b に両方の MKPDU がある。K3 では Switch のログに `lan-b KaY not started` が出て、Switch の MKPDU がない。(3) 60 秒の間、B と Switch のどちらにも受信 SA がない。(4) `forward_ports` に macsec-b が一度も現れず、MACsec の ping の応答 0。(5) A は `sa-ready` のまま。対照は `sa-ready` |
| 不合格時の判断 | SA ができたら FAIL。raddb の写しの変更した行と、RADIUS がその raddb で動いていることを確かめ直す |
| 観測不足時の判断 | K1・K2 で lan-b にどちらかの MKPDU がなければ、鍵の不一致を試せていないので INCONCLUSIVE |
| 証跡 | `changes.txt`、`k*-diff.txt`、`k*-mka.txt`、状態表示、ICV 不一致の件数 |
| 復旧手順 | B で `3` → `0`。RADIUS を正規の raddb で、B を正規の設定で起動し直す |

### TC-SEC-009 回線上の機密性

手順: [手順書の TC-SEC-009](netns-test-procedure.md#tc-sec-009-回線上の機密性)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-009（OBJ-SEC-04、RISK-07）。優先度 高。名前空間: 可 |
| 試験目的 | 2 本のケーブルの上を流れるデータが、両方向とも暗号化されていることを確かめる。Switch の中では平文になることも確かめて記録する |
| 検証対象機能 | リンクごとの MACsec の暗号化（GCM-AES-256、encrypt on）、Switch での復号と再暗号化 |
| 検証対象機器 | 端末 A・B、Switch |
| 検証対象ソフトウェア | カーネル MACsec、端末と Switch の `kay.conf`（`macsec_integ_only=0`、`macsec_policy=1`） |
| 根拠 | 【規格】SecTAG の E・C ビットは IEEE 802.1AE（条項は未照合）。【rd_lab】暗号化ありは rd_lab の設定 |
| 事前条件 | 状態 P2 |
| 試験シナリオ | 目印 `RDLAB-T08` を入れた ping を両方向に送る |
| 試験操作 | 両端で ping 5 回 |
| 観測点 | lan-a・lan-b（回線）、両端の macsec0、Switch の macsec-a・macsec-b（復号後） |
| 観測内容 | Cipher Suite、encrypt・protect・validate・replay・offload、SecTAG の E・C・SCI・AN・PN、目印の件数 |
| 期待結果 | 回線上は全フレーム E=1・C=1 で目印 0。macsec0 と macsec-a・macsec-b では目印が読める（Switch は平文を扱う） |
| 合格基準 | (1) 両ケーブルの両方向で、E=0 または C=0 のフレーム 0 件、目印 0 件。(2) 両端の macsec0 と Switch の仮想 NIC の捕捉に目印 ≥1。(3) 両端の macsec0 と、Switch の macsec-a・macsec-b の 4 つともカーネルの表示が GCM-AES-256、ICV 16、`protect on`、`encrypt on`、`validate strict`、`replay on window 0`、`offload: off`。(4) Switch から各端末へ出たフレームが MACsec と EAPOL だけ |
| 不合格時の判断 | 目印が回線で読めたら FAIL。どちらの端末の送信かを送信元 MAC で書く |
| 観測不足時の判断 | (2) が 0 件なら、ping が macsec0 を通っていないので INCONCLUSIVE |
| 証跡 | `tci.txt`、pcap 6 本、`*-macsec.txt` |
| 復旧手順 | 捕捉を止める。P2 のまま |

### TC-SEC-010 改変フレームの破棄

手順: [手順書の TC-SEC-010](netns-test-procedure.md#tc-sec-010-改変フレームの破棄)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-010（OBJ-SEC-04、RISK-08）。優先度 高。名前空間: 可 |
| 試験目的 | 途中で 1 バイト書き換えられた MACsec フレームを、受信側（Switch と端末）が捨てることを確かめる |
| 検証対象機能 | MACsec の完全性の検証（ICV、validate strict） |
| 検証対象機器 | Switch（端末 A からの受信）、端末 B（Switch からの受信） |
| 検証対象ソフトウェア | カーネル MACsec（復号と ICV の検証、`InPktsNotValid`） |
| 根拠 | 【規格】完全性の検証は IEEE 802.1AE（条項は未照合）。【OSS】カウンタの名前と増え方は Linux カーネルの実装 |
| 事前条件 | 状態 P2。直前に鍵の更新がない |
| 試験シナリオ | 受信側 2 つ × P: 暗号化された本体の 71 バイト目、I: ICV の 129 バイト目の 4 通り。対照: 改変なし |
| 試験操作 | lan-a の入口、または lan-b の出口に一時的な nft の規則を置き、ping を 1 回送る |
| 観測点 | 改変する NIC の捕捉、受信側の MACsec の統計、B の `IcmpInEchos`、規則の counter |
| 観測内容 | 改変した件数、`InPktsNotValid`・`InPktsOK`・`InPktsLate` の増分、上位の受信数 |
| 期待結果 | 狙った 1 バイトだけが変わって受信側に入り、受信側が捨てる。Switch が捨てたものは macsec-a に現れず、B へ転送されない |
| 合格基準 | 4 通りとも、(1) 規則の counter の合計が 1。(2) 受信側の `InPktsNotValid` +1、`InPktsLate` +0。(3) `IcmpInEchos` +0。(4) 対照の ping が通る。`InPktsOK` は、近隣探索など別のフレームで増えることがあるので、増えたら捕捉の一覧で説明する |
| 不合格時の判断 | 上位に届いたら FAIL（重大）。(2) の別のカウンタが増えた場合は、破棄の理由を書いて、完全性の検証で捨てたことにしない |
| 観測不足時の判断 | 改変の件数が 0 なら INCONCLUSIVE |
| 証跡 | `sw-p-*`・`sw-i-*`・`b-p-*`・`b-i-*`（統計の前後、counter、pcap） |
| 復旧手順 | 規則のテーブルを消し、`nft list tables` で確かめる。近隣エントリを消す |

### TC-SEC-011 再提示フレームの破棄

手順: [手順書の TC-SEC-011](netns-test-procedure.md#tc-sec-011-再提示フレームの破棄)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-011（OBJ-SEC-04、RISK-09）。優先度 高。名前空間: 可 |
| 試験目的 | 一度受け入れたフレームをもう一度送られても、受信側（Switch と端末）が捨てることを確かめる |
| 検証対象機能 | リプレイ保護（window 0） |
| 検証対象機器 | Switch（ケーブル 1 での再送）、端末 B（ケーブル 2 での再送） |
| 検証対象ソフトウェア | カーネル MACsec（PN の検査、`InPktsLate`） |
| 根拠 | 【規格】リプレイ保護は IEEE 802.1AE（条項は未照合）。【rd_lab】window 0 は rd_lab の設定 |
| 事前条件 | 状態 P2。直前に鍵の更新がない |
| 試験シナリオ | 正規の ping の 1 フレームを各ケーブルで取り出し、同じバイト列を同じケーブルで 3 回送る。対照: 新しい ping |
| 試験操作 | lan-a の捕捉から取ったものは A の access0 から、B の access0 の捕捉から取ったものは lan-b から再送 |
| 観測点 | lan-a と B の access0、Switch の macsec-a と B の macsec0 の統計、`IcmpInEchos` |
| 観測内容 | 届いた同じフレームの数、`InPktsLate`・`InPktsOK`・`InPktsNotValid` の増分 |
| 期待結果 | どちらのケーブルでも 3 個とも届き、`InPktsLate` で捨てられる |
| 合格基準 | 両方の受信側で、(1) 同じフレームが 4 個（最初の 1 + 再送 3）届く。(2) `InPktsLate` +3、`InPktsNotValid` +0。(3) `IcmpInEchos` +0。(4) 対照の ping が通る |
| 不合格時の判断 | 上位に届いたら FAIL（重大）。`ip macsec show` の `replay on window 0` を残す |
| 観測不足時の判断 | (1) の数が足りない、または試験中に AN が変わったらやり直す |
| 証跡 | `sent-*.txt`、`found.txt`、`stats-diff.txt`、`a.pcap`・`b.pcap` |
| 復旧手順 | 近隣エントリと `a.hex`・`b.hex` を消す |

### TC-SEC-012 退役・未知の SA フレームの破棄

手順: [手順書の TC-SEC-012](netns-test-procedure.md#tc-sec-012-退役未知の-sa-フレームの破棄)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-012、REQ-FUN-007（OBJ-SEC-04、RISK-10）。優先度 中。名前空間: 可 |
| 試験目的 | 更新で退役した SA のフレーム、知らない SCI のフレーム、**別のリンクのフレーム**が受け入れられないことを確かめる |
| 検証対象機能 | 受信 SC・SA の照合、退役した SA の削除、リンクごとの鍵の独立 |
| 検証対象機器 | Switch（受信側） |
| 検証対象ソフトウェア | カーネル MACsec、hostapd の CP（旧 SA の削除）、rd-switch（リンクごとの鍵） |
| 根拠 | 派生要求（OI-07）。【OSS】どのカウンタが増えるかはカーネルの実装 |
| 事前条件 | 状態 P2 |
| 試験シナリオ | X1: 鍵の更新の後、旧 SA が消えてから、旧 AN のフレームを再提示する。X2: 現在の AN のフレームの SCI を 1 バイト変えて送る。X3: A のリンクの正規のフレームを、B のケーブルから送る |
| 試験操作 | フレームの捕捉、PN の操作による鍵の更新、フレームの再送 |
| 観測点 | Switch の macsec-a（X1・X2）・macsec-b（X3）の統計と捕捉 |
| 観測内容 | 届いたこと（統計の増分）、旧 AN が消えたこと、`InPktsNotUsingSA`・`InPktsNoSCI` などの増分、仮想 NIC の目印 |
| 期待結果 | Switch に届くが、仮想 NIC に渡らず、転送もされない |
| 合格基準 | X1〜X3 とも、(1) 受信側の破棄の統計のどれかが 3 増える。(2) 仮想 NIC の捕捉に目印 0 件。どのカウンタが増えたかは記録だけ |
| 不合格時の判断 | 仮想 NIC に渡ったら FAIL（重大）。X1 では、旧 SA が本当に消えていたかを `ip macsec show macsec-a` で示す |
| 観測不足時の判断 | 届いたことを確かめられない、または X1 で旧 AN が残っていたら INCONCLUSIVE |
| 証跡 | `x1-*`・`x2-*`・`x3-*`、`old.pcap` |
| 復旧手順 | 近隣エントリを消す。P2 のまま |

### TC-SEC-013 RADIUS 要求の保護

手順: [手順書の TC-SEC-013](netns-test-procedure.md#tc-sec-013-radius-要求の保護)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-013（OBJ-SEC-06、RISK-16）。優先度 中。名前空間: 可 |
| 試験目的 | RADIUS が、正しくない要求に答えないことを確かめる |
| 検証対象機能 | Message-Authenticator の必須、共有秘密の検証、NAS の登録の確認 |
| 検証対象機器 | RADIUS |
| 検証対象ソフトウェア | rd-radius（FreeRADIUS の `clients.conf`、`require_message_authenticator = yes`） |
| 根拠 | 【規格】Message-Authenticator は RFC 3579。【rd_lab】必須にすることは rd_lab の設定 |
| 事前条件 | RADIUS が起動済み。端末は操作しない |
| 試験シナリオ | N1: 正規（対照）。N2: Message-Authenticator なし。N3: 共有秘密が違う。N4: 未登録の送信元 |
| 試験操作 | Switch の名前空間から、Access-Request を 3 回ずつ送る |
| 観測点 | ctl-r（RADIUS）、RADIUS のログ、`decisions.log` |
| 観測内容 | 応答の種別と件数、破棄の理由 |
| 期待結果 | N1 だけ Access-Challenge が返る |
| 合格基準 | (1) N1 の応答 ≥1。(2) N2・N3・N4 の応答 0。(3) `decisions.log` の行数が変わらない。ログに理由が出るかは記録だけ（予行では N2 の理由が出なかった） |
| 不合格時の判断 | N2〜N4 に応答があれば FAIL。`clients.conf` の該当行を確かめる |
| 観測不足時の判断 | N1 に応答がなければ全部 INCONCLUSIVE。要求が `ctl-r` の捕捉に写っていない場合も同じ |
| 証跡 | `n*.txt`、`radius.txt`、RADIUS のログ |
| 復旧手順 | 追加したアドレス 192.0.2.3 を消す |

### TC-SEC-014 タグ付き・別種別のフレームによる迂回

手順: [手順書の TC-SEC-014](netns-test-procedure.md#tc-sec-014-タグ付き別種別のフレームによる迂回)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-001・002、REQ-FUN-003（OBJ-SEC-05、RISK-12）。優先度 高。名前空間: 可 |
| 試験目的 | VLAN タグや別の種類のフレームに包んでも、Switch を通り抜けられないことを確かめる |
| 検証対象機能 | 物理 NIC の入口の、EtherType による許可と既定の破棄 |
| 検証対象機器 | Switch |
| 検証対象ソフトウェア | nftables の `netdev rd_lab`・`bridge rd_lab` |
| 根拠 | 【rd_lab】入口で受ける種別を、タグのない認証 EAPOL・MKA・MACsec に限ることは `port.nft` の方針 |
| 事前条件 | (1) 状態 P0、(2) 状態 P2 の 2 つ |
| 試験シナリオ | F1: タグ＋MACsec。F2: タグ＋MKA。F3: タグ＋IPv4。F4: 二重タグ＋IPv4。F5: IPv4・IPv6・ARP のブロードキャスト／マルチキャスト。F6: EAPOL type 0 を相手の MAC 宛て |
| 試験操作 | 種類ごとに 10 個、両方向に注入 |
| 観測点 | lan-a・lan-b、macsec-a・macsec-b、受信側の access0 |
| 観測内容 | 種類ごとの入力の数と、相手への到達の数（フレームの目印で数える） |
| 期待結果 | P0 でも P2 でも、全種類の到達 0 |
| 合格基準 | P0 と P2 の両方で、(1) 全種類（F1〜F6）の到達 0。(2) macsec-a・macsec-b に目印 0 件。(3) どの種類も入力 ≥1 |
| 不合格時の判断 | 到達した種類を FAIL とし、受信端末の上位まで届いたかも調べて書く |
| 観測不足時の判断 | 入力 0 の種類は INCONCLUSIVE（NIC や bridge が送信の前に捨てた可能性） |
| 証跡 | `*-kinds.txt`、`*-diff.txt`、pcap |
| 復旧手順 | 捕捉を止める |

### TC-SEC-015 認可済みポートへの便乗

手順: [手順書の TC-SEC-015](netns-test-procedure.md#tc-sec-015-認可済みポートへの便乗)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-002・008・010（OBJ-SEC-05、RISK-13・19）。優先度 中。名前空間: 可（別の送信元 MAC で模擬する） |
| 試験目的 | A のポートに割り込んだ機器が、平文も MACsec も相手に届けられず、MKA にも入れないことを確かめる |
| 検証対象機能 | ポート単位の認可の範囲、MACsec による、鍵を持たない機器の排除 |
| 検証対象機器 | Switch |
| 検証対象ソフトウェア | nftables の `netdev rd_lab`、hostapd の KaY、カーネル MACsec |
| 根拠 | 【rd_lab】認可はポート単位で、MAC アドレス単位ではない。鍵を持たない機器は、Switch の MACsec の受信検証と MKPDU の ICV で止める |
| 事前条件 | 状態 P2 |
| 試験シナリオ | 送信元 02:00:00:00:00:99 から、平文・MACsec・MKPDU を 10 個ずつ送る |
| 試験操作 | 正規のフレームの送信元だけを書き換えて注入 |
| 観測点 | Switch のカウンタ・統計・OSS ログ、Switch の macsec-a、B の access0、端末 A の状態 |
| 観測内容 | 入口で捨てた平文の数、`InPktsNoSCI` などの増分、ICV 不一致、Live Peer の数、端末 A の表示 |
| 期待結果 | 3 種類とも Switch で捨てられ、B に届かない。正規の通信は続く |
| 合格基準 | (1) B の access0 と Switch の macsec-a に、偽の送信元のフレームが 0 件。(2) Switch の A 側の `live_peers` が 1 のままで、KI が変わらず、正規の ping が通る。端末 A の表示の変化は CHARACTERIZED（予行で `authenticating` への変化を見た。原因は未確認） |
| 不合格時の判断 | (1)(2) のどちらかが崩れたら FAIL |
| 観測不足時の判断 | 偽のフレームが lan-a に入っていなければ INCONCLUSIVE |
| 証跡 | `diff.txt`、`stats-diff.txt`、`icv*.txt`、pcap、A の状態表示 |
| 復旧手順 | 正規の ping が続くことと、A の表示を 60 秒後にも確かめる |

### TC-SEC-016 正規の資格情報を持つ改変端末

手順: [手順書の TC-SEC-016](netns-test-procedure.md#tc-sec-016-正規の資格情報を持つ改変端末)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 要求なし（限界。OBJ-SEC-09、RISK-18）。優先度 中。名前空間: 一部（ST-05 は実機） |
| 試験目的 | ソフトウェアを変えられた端末でも、正規の証明書と鍵があれば受け入れられるという限界を、事実として記録する |
| 検証対象機能 | なし（端末の完全性を検証する機能はこの版にない） |
| 検証対象機器 | 端末 A、RADIUS、Switch、端末 B |
| 検証対象ソフトウェア | rd-supplicant の複製（改変したもの）、カーネル MACsec |
| 根拠 | 【rd_lab】アテステーションはこの版の対象外（基本設計書 9 章）。この限界を合格条件にしない |
| 事前条件 | 状態 P1x。改変した複製を作ってある |
| 試験シナリオ | ST-00〜ST-06（[2.5](#25-端末状態の変化の固定-id)） |
| 試験操作 | 変化を作る → 変化したことを確かめる → 接続 → 通信 → 戻す |
| 観測点 | `sha256sum -c` の結果、`decisions.log`、`forward_ports`、両端の macsec0、lan-a・lan-b |
| 観測内容 | 受け入れられたか、`encrypt`・`replay` の設定、回線上の E・C ビットと目印 |
| 期待結果 | どの ST も ST-00 と同じように受け入れられる。ST-03 では A → Switch の区間が暗号化されず、Switch はそれを受け入れて転送する。Switch → B の区間は、Switch が暗号化し直すので暗号化される |
| 合格基準 | PASS・FAIL は付けない。各 ST で、変化を確かめ、結果を記録できたら CHARACTERIZED |
| 不合格時の判断 | 予想と違う結果（拒否など）は、不合格ではなく発見として、理由を調べて記録する |
| 観測不足時の判断 | 変化したことを確かめられなかった ST は INCONCLUSIVE |
| 証跡 | ST ごとの `.txt`・`.pcap`、`sha256sum` の出力、`decisions.log` |
| 復旧手順 | 複製とプロセスを消し、配布物の `MANIFEST.sha256` が一致することを確かめる |

## 4b. アテステーション（4 件）

TPM は swtpm を使う。結果は手順と判定の正しさを示すもので、**ハードウェアの保護は示さない**。物理 TPM で行うときは、`tpm_tcti` を変え、改変（A2〜A5、B2・B3）を作る中継の代わりの方法を決める必要がある（OI-16）。

### TC-ATT-001 アテステーションの証拠の検証

手順: [手順書の TC-ATT-001](netns-test-procedure.md#tc-att-001-アテステーションの証拠の検証)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-ATT-001・002（OBJ-ATT-01、RISK-25・26）。優先度 高。名前空間: 可（swtpm） |
| 試験目的 | 登録時と違う構成の端末と、偽った・古い証拠を、RADIUS が拒否することを確かめる |
| 検証対象機能 | Quote の署名、nonce とトンネルの値、PCR の選択・値・ハッシュ、期待値、証明書と AK の対応の検証 |
| 検証対象機器 | RADIUS（主）、端末 A |
| 検証対象ソフトウェア | `rlm_rd_teap`（`attest_verifier.c`、`tpm_crypto.c`、`attest_registry.c`）、rd-supplicant（`tpm_device.c`） |
| 根拠 | 【rd_lab】[アテステーション仕様 5 章](../attestation-spec.md#5-判定)。【規格】Quote と PCR の構造は TPM 2.0 Library Part 2・3 |
| 事前条件 | 状態 P1x。端末を登録してある（手順書 2.6） |
| 試験シナリオ | A0: 中継が何も変えない（対照）。A1: PCR 7 を起動の後に拡張。A2: Quote の署名を 1 ビット変える。A3: 別の nonce の Quote（署名は正しい）。A4: 前の接続の Quote を再提示。A5: PCR 4 を拡張し、PCR の値だけを期待値に偽る。A6: 登録の証明書の SHA-256 が違う。A7: A の登録がない。A8: 見ていない PCR 16 を拡張（限界の観測） |
| 試験操作 | 変種ごとに、A でメニュー 1 |
| 観測点 | RADIUS のログ、`decisions.log`、`forward_ports`、A の access0 |
| 観測内容 | アテステーションの結果と理由、Accept の有無、認可、MKPDU の有無 |
| 期待結果 | A1〜A7 は、変種ごとの理由（手順書の表）で拒否される。A0 は接続できる |
| 合格基準 | (1) A1〜A7 で、期待した理由が出て、`accept user=A` 0 件、ポート A が一度も開かず、A が送った MKPDU 0 件。(2) A0 で `sa-ready` になり、ping が通る。A8 は CHARACTERIZED |
| 不合格時の判断 | 認可されたら FAIL。理由が期待と違うときも FAIL（別の検査で止まっただけで、対象の検査は確かめていない） |
| 観測不足時の判断 | CHALLENGE の行がない、または変種が効いたことを示せないときは INCONCLUSIVE |
| 証跡 | 3.9 の証跡、`radius.log` のアテステーションの行、変種を作ったコマンドの出力 |
| 復旧手順 | swtpm を再起動して PCR を戻す。中継を止める。RADIUS を正規の登録で起動し直す |

### TC-ATT-002 端末・TPM の流用の拒否

手順: [手順書の TC-ATT-002](netns-test-procedure.md#tc-att-002-端末tpm-の流用の拒否)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-ATT-002・003（OBJ-ATT-01、RISK-26）。優先度 高。名前空間: 可（swtpm） |
| 試験目的 | 登録していない AK と、別の端末の TPM・Quote・証明書の組合せを拒否することを確かめる |
| 検証対象機能 | AK の照合、MakeCredential・ActivateCredential による EK と AK の確認、証明書と AK の対応 |
| 検証対象機器 | RADIUS（主）、端末 A・B |
| 検証対象ソフトウェア | TC-ATT-001 と同じ |
| 根拠 | 【rd_lab】[アテステーション仕様 4.1・5 章](../attestation-spec.md)。【規格】資格情報は TPM 2.0 Library |
| 事前条件 | 状態 P1x。A・B とも登録してある |
| 試験シナリオ | B1: A の TPM の中の、登録していない別の AK。B2: B の TPM の Quote を A の接続で使う。B3: A の証明書を B の TPM の機体で使う。B4: B の証明書を A の TPM の機体で使う（EAP-TLS の版では受け入れていた。TC-SEC-005 の C10） |
| 試験操作 | 変種ごとに、A でメニュー 1 |
| 観測点 | TC-ATT-001 と同じ。B3・B4 は端末のログも |
| 観測内容 | アテステーションの結果と理由、端末の TPM のエラー、Accept の有無、認可 |
| 期待結果 | B1・B2 は「登録した AK のものでない」で拒否。B3・B4 は端末が資格情報を解けず（`TPM2_ActivateCredential が失敗`）、認可されない |
| 合格基準 | B1〜B4 で、期待した理由が出て、`accept` 0 件、ポート A が一度も開かず、A が送った MKPDU 0 件 |
| 不合格時の判断 | TC-ATT-001 と同じ |
| 観測不足時の判断 | TC-ATT-001 と同じ |
| 証跡 | 3.9 の証跡、`radius.log` のアテステーションの行、変種を作ったコマンドの出力、端末のログ |
| 復旧手順 | 中継を止め、追加した AK（`0x81010003`）を消す。正規の設定で A を接続できることを確かめる |

### TC-ATT-003 アテステーションの中断とタイムアウト

手順: [手順書の TC-ATT-003](netns-test-procedure.md#tc-att-003-アテステーションの中断とタイムアウト)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-ATT-004（OBJ-ATT-02、RISK-27）。優先度 高。名前空間: 可（swtpm） |
| 試験目的 | 途中で通信や TPM が止まったとき、認可せず、直った後に最初からやり直せることを確かめる |
| 検証対象機能 | 応答の期限、EAP セッションの破棄、端末の認証タイムアウト |
| 検証対象機器 | RADIUS、Switch、端末 A |
| 検証対象ソフトウェア | `attest_verifier.c`（期限）、rd-supplicant（`check_authentication_progress`）、FreeRADIUS のセッション管理 |
| 根拠 | 【rd_lab】[アテステーション仕様 6 章](../attestation-spec.md#6-エラー処理) |
| 事前条件 | 状態 P1。A の `rd-supplicant` は起動済みで `disconnected` |
| 試験シナリオ | H1: 期限（10 秒）を過ぎて応答が届く。H2: CHALLENGE の後にリンクを切る。H3: 応答が来ない（45 秒）。H4: TPM がない |
| 試験操作 | A の swtpm を `kill -STOP` で止めてから、A でメニュー 1。CHALLENGE の行が出てから障害を起こす |
| 観測点 | RADIUS のログ、`decisions.log`、`forward_ports`、lan-a |
| 観測内容 | CHALLENGE の時刻、障害の時刻、判定と理由、認可、MKPDU の有無、復旧後の接続 |
| 期待結果 | どれも認可されない。H1 は「期限を過ぎて届いた」。原因を除いた後の接続は成立する |
| 合格基準 | (1) H1〜H4 で、`accept user=A` 0 件、ポート A が一度も開かず、MKPDU 0 件。(2) 復旧後の 1 回目または 2 回目の接続で `sa-ready` になる。B の通信は続く |
| 不合格時の判断 | 認可されたら FAIL。復旧しなければ FAIL |
| 観測不足時の判断 | CHALLENGE の前に障害が起きていたら INCONCLUSIVE |
| 証跡 | lan-a の捕捉、`*-ports.txt`、`*-decisions.txt`、RADIUS のログ |
| 復旧手順 | `kill -CONT`、リンクを上げる、正規の設定で起動し直す |

### TC-ATT-004 認可の条件と順序

手順: [手順書の TC-ATT-004](netns-test-procedure.md#tc-att-004-認可の条件と順序)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-ATT-005・006（OBJ-ATT-02、RISK-25・28）。優先度 高。名前空間: 可（swtpm） |
| 試験目的 | 証明書とアテステーションの両方が成功し、TEAP の Crypto-Binding も成功するまで、ポートも MKA も始まらないことを確かめる |
| 検証対象機能 | 最終判定、認可の順序、再認証での毎回のアテステーション、Crypto-Binding |
| 検証対象機器 | RADIUS（主）、Switch、端末 A |
| 検証対象ソフトウェア | `rlm_rd_teap.c`（`mod_post_auth`）、`sites-enabled/rd_lab`、FreeRADIUS と wpa_supplicant の TEAP |
| 根拠 | 【rd_lab】[アテステーション仕様 5.1](../attestation-spec.md#51-最終判定)。【規格】Crypto-Binding は RFC 9930 |
| 事前条件 | 状態 P1x |
| 試験シナリオ | G0: 両方成功（対照）。G1: 別の CA の証明書。G2: アテステーションの完了前（TPM を止めたまま）の平文・MACsec の注入。G3: 内側の鍵が両端で違う（Crypto-Binding の不一致）。G4: 内側の認可規則を外した RADIUS に、A が B を名乗る。G5: 再開を求める端末の再認証 |
| 試験操作 | 変種ごとに、A でメニュー 1。G5 は接続中に EAPOL-Start を入れる |
| 観測点 | RADIUS のログ、`decisions.log`、lan-a の捕捉、`forward_ports` |
| 観測内容 | アテステーションの成功・認可・最初の MKPDU の時刻、CHALLENGE の数、拒否の理由 |
| 期待結果 | G0 は「アテステーションの成功 → 認可 → 最初の MKPDU」の順。G1 は CHALLENGE を送らずに拒否。G2 は転送 0。G3・G4 はアテステーションに成功しても拒否。G5 は認証のたびにアテステーションが行われる |
| 合格基準 | (1) G0 の 3 つの時刻がこの順。(2) G1〜G4 で `accept` 0 件、ポート A が一度も開かず、MKPDU 0 件。(3) G5 で、Accept の数とアテステーションの成功の数が等しい |
| 不合格時の判断 | 条件が欠けて認可されたら FAIL |
| 観測不足時の判断 | G3・G4 で、アテステーションの成功の行がなければ、対象の検査に届いていないので INCONCLUSIVE |
| 証跡 | lan-a の捕捉、RADIUS のログ、`*-decisions.txt`、変えた raddb の差分 |
| 復旧手順 | RADIUS を正規の raddb で起動し直す |

## 5. 信頼性（6 件）

### TC-REL-001 RADIUS 停止時の新規認証と既存通信

手順: [手順書の TC-REL-001](netns-test-procedure.md#tc-rel-001-radius-停止時の新規認証と既存通信)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-REL-001・002、REQ-SEC-014（OBJ-REL-01、RISK-15）。優先度 高。名前空間: 可（NIC の故障・機体の停止は実機） |
| 試験目的 | RADIUS に届かないとき、新しい認証でポートが開かず、既存の通信は続くことを確かめる。どの機器が何を検知したかを分けて記録する |
| 検証対象機能 | RADIUS の応答待ちと再送、認証のタイムアウト、認可の維持（リース）、代わりの認可をしないこと |
| 検証対象機器 | Switch（主）、RADIUS、端末 A・B |
| 検証対象ソフトウェア | hostapd の `src/radius/radius_client.c`（`radius_client_timer`、`radius_client_retransmit`、`radius_client_auth_failover`）、rd-switch（`on_lease_refresh`、`record_radius_log`）、rd-supplicant（`stop_on_auth_timeout`） |
| 根拠 | 【OSS】再送の間隔 3・6・12・24 秒は hostapd の実装。【rd_lab】30 秒の認証期限、リース 10 秒、`eap_reauth_period=0`、RADIUS サーバーは 1 台だけ。Disconnect-Request は RFC 5176 にあるが、rd_lab は受けない |
| 事前条件 | 状態 P2（R3 は A を切断しておく） |
| 試験シナリオ | R1: プロセスの停止。R2: ケーブル 3 のリンク断（DOWN）。R3: 認証の途中で停止。R4: リンクは UP のまま、要求が届かない。R5: プロセスが固まる（SIGSTOP）。R6: RADIUS の判定だけが届かない。R7: Disconnect-Request を送る |
| 試験操作 | 障害を起こす → 既存の ping を見る → A でメニュー 4（再接続）→ 30 秒待つ → 障害を解く |
| 観測点 | ctl-sw・ctl-r（RADIUS）、`forward_ports`、lan-a・lan-b、全機器の状態（`state_watch.py`） |
| 観測内容 | Switch の再送の回数と間隔、Switch のログ、リンクの状態、既存の ping、ポート A・B、端末の状態、RADIUS の判定行 |
| 期待結果 | 障害の間、Switch は既存の認可を保ち、既存の ping は続く。新しい認証は 30 秒でタイムアウトする。RADIUS の障害を検知するのは、認証の要求を出した Switch だけで、要求がなければ誰も気付かない。R7 は受け付けられない |
| 合格基準 | (1) R1〜R6 で、障害中に切断・接続した端末のポートが認可されず、転送が許可されない。(2) R1・R2・R4・R5 で、触らなかった既存の認可・`sa-ready`・双方向の ping が、障害の 0・60・300 秒後も続く。A が再接続した後も、B は `sa-ready` のまま。(3) 新しい認証の端末が 30 秒（± 2 秒）で `disconnected` に戻り、その試行で MKPDU を送らない。(4) R7 の後も、両方の転送の許可と通信が続く。検知の時刻・再送の間隔は CHARACTERIZED |
| 不合格時の判断 | (1) が崩れたら FAIL（認証なしの認可）。(2) が崩れたら、どの機器の状態が最初に変わったかを `*-watch.txt` で特定する |
| 観測不足時の判断 | 障害が実際に起きていない（R4 の規則の counter が 0、R5 のプロセスが T でない）なら INCONCLUSIVE。要求が ctl-sw に出ていないときは、Switch が送っていないのか、捕捉が遅れたのかを Switch のログの件数で分ける |
| 証跡 | `r*-watch.txt`・`.csv`、`r*-marks.txt`、`r*-times.txt`、`r*-radius.pcap`、Switch・RADIUS のログ |
| 復旧手順 | 障害を解き、`$NS ping -c 1 192.0.2.1`。A でメニュー 1（3 回まで）。P2 に戻す |

### TC-REL-002 RADIUS 復旧後の復帰

手順: [手順書の TC-REL-002](netns-test-procedure.md#tc-rel-002-radius-復旧後の復帰)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-REL-003（OBJ-REL-02、RISK-22）。優先度 高。名前空間: 可 |
| 試験目的 | RADIUS が止まっている間に失敗した端末が、復旧の後に接続できることを、くり返して確かめる |
| 検証対象機能 | 復旧後の再認証、Switch に残った古い要求の扱い |
| 検証対象機器 | 端末 A、Switch、RADIUS |
| 検証対象ソフトウェア | hostapd（RADIUS クライアント、Authenticator 状態機械）、FreeRADIUS、rd-supplicant |
| 根拠 | 【rd_lab】最初の接続に失敗した端末は、手動の接続操作で復帰する。一度つながった後に切れた端末は、自動で再認証をくり返す（`restart_authentication`）。【OSS】古い要求の再送の残り方 |
| 事前条件 | 状態 P1x。RADIUS は止めておく |
| 試験シナリオ | (a) 停止中に A が一度失敗してから RADIUS を戻し、5 秒後に接続する。10 回。(b) 対照: 停止中の接続なし。10 回。(c) RADIUS を戻しても、操作しなければ何も起きないことを 60 秒見る |
| 試験操作 | RADIUS の停止と起動、A の接続（3 回まで） |
| 観測点 | ctl-sw、`decisions.log`、`forward_ports`、端末 A の状態 |
| 観測内容 | 何回目で成功したか、失敗の理由、復旧から Accept・`sa-ready` までの時間、古い要求への応答（`No EAP session matching state`） |
| 期待結果 | 3 回以内に A が `sa-ready`。(c) では A は `disconnected` のまま |
| 合格基準 | (1) (a)(b) の 20 回とも、3 回以内に成功する。1 回目の成功率（分母 10）と (c) は CHARACTERIZED |
| 不合格時の判断 | 3 回で戻らない回があれば FAIL。その回の Switch のログと ctl-sw の捕捉から、要求が出ていたかを見る |
| 観測不足時の判断 | 停止中の接続が失敗していない（RADIUS が止まっていなかった）回は数えず、やり直す |
| 証跡 | `up-*.csv`、`down-*.csv`、`ctl-*.csv`、`summary.txt`、`c-watch.txt`、ログ |
| 復旧手順 | RADIUS と端末 A を起動し直し、P0 に戻す |

### TC-REL-003 Switch の停止・異常終了・再起動

手順: [手順書の TC-REL-003](netns-test-procedure.md#tc-rel-003-switch-の停止異常終了再起動)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-014・001、REQ-FUN-010（OBJ-REL-03、RISK-15）。優先度 高。名前空間: 可（S4 の機体の再起動は実機） |
| 試験目的 | Switch が止まる・落ちる・固まる・再起動するとき、転送が止まる側に倒れ、再起動の後は認証からやり直して戻ることを確かめる。端末が Switch の停止をどう検知するかを記録する |
| 検証対象機能 | 終了時の転送の停止と仮想 NIC の撤去、リースの期限切れによる停止、起動時の全遮断、残った仮想 NIC の作り直し、起動後の自動の再認証 |
| 検証対象機器 | Switch（主）、端末 A・B |
| 検証対象ソフトウェア | rd-switch（`shutdown_switch`、`on_lease_refresh`、転送の制御、`macsec_link.c`）、nftables の timeout 付き集合、hostapd、KaY（対向の喪失） |
| 根拠 | 【rd_lab】リース 10 秒・約 3 秒ごとの更新は rd-switch の実装。【OSS】端末側の検知は KaY の MKA Life Time（6 秒）、再起動後の再認証は hostapd の EAP の開始による |
| 事前条件 | 状態 P2（S5 は A を切断しておく） |
| 試験シナリオ | S1: SIGTERM。S2: SIGKILL。S3: S2 の後に起動し直す。S4: 機体の再起動（実機）。S5: 認証の途中で SIGKILL。S6: 転送だけが止まる（br0 を落とす）。S7: プロセスが固まる（SIGSTOP）→ 再開 |
| 試験操作 | 停止 → 17 秒後に注入 → 起動 → 60 秒待つ → 戻らない端末だけメニュー 4 |
| 観測点 | `forward_ports`、lan-a・lan-b、受信側の access0、全機器の状態 |
| 観測内容 | 停止から転送が止まるまで、端末の SA が消えるまで、リンクの状態（UP のまま）、注入の行き先、再起動後の再認証と復帰の時間 |
| 期待結果 | S1 は直後、S2・S7 は 10 秒以内に転送が止まる。端末は、MKPDU が来なくなってから 5〜8 秒で SA を消す（リースの期限より先のことがある）。起動し直すと、操作なしで再認証して戻る。S6 では br0 だけが止まり、MKA は続くので誰も検知しない |
| 合格基準 | (1) S1 は 1 秒以内、S2・S7 は 15 秒（リース + 5 秒）以内に `forward_ports` が空。(2) S3・S5 は、認証・MKA・SA がそろうまで空のまま。(3) 停止後の注入と、どの条件の平文も、受信側に 0 件。(4) 復旧の後、3 回以内の操作（0 回が期待）で両端 `sa-ready` と双方向の ping に戻る。S7 の再開直後の許可の戻り、端末の検知の時刻、復帰の時間は CHARACTERIZED |
| 不合格時の判断 | (1) が崩れたら、`forward_ports` の `expires` の値と、リースを更新しているプロセスがほかにないかを見る |
| 観測不足時の判断 | 注入の入力が lan-a で確かめられない、またはプロセスが止まっていなければ INCONCLUSIVE |
| 証跡 | `s*-watch.txt`・`.csv`、`s*-marks.txt`、`s*-times.txt`、`s*-a-in.pcap`・`s*-b-in.pcap`、Switch のログ |
| 復旧手順 | rd-switch を起動し、P2 に戻るのを待つ。遅延の qdisc を消す（S5） |

### TC-REL-004 端末の異常終了とリンク断

手順: [手順書の TC-REL-004](netns-test-procedure.md#tc-rel-004-端末の異常終了とリンク断)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-002、REQ-FUN-010（OBJ-REL-04、RISK-13・14）。優先度 中。名前空間: 一部（E8 の機体の停止は実機） |
| 試験目的 | 端末が落ちた・固まった・ケーブルが抜けたとき、その端末への転送だけが止まり、平文が流れず、復帰できることを確かめる |
| 検証対象機能 | Switch によるリンク断と対向の喪失の検知、認可の取り消し、もう一方のリンクの継続、復帰 |
| 検証対象機器 | 端末 A・B、Switch、RADIUS |
| 検証対象ソフトウェア | KaY（`ieee802_1x_participant_timer`）、rd-supplicant（終了処理、`ensure_macsec_interface_address`）、カーネル（リンクの状態）、rd-switch（リンクの監視、転送の制御） |
| 根拠 | 【OSS】MKA Life Time 6 秒、参加者タイマー 2 秒ごと。【rd_lab】リンク断で認可を取り消し、MKA の失効では認可を残して転送だけを止める。Logoff はメニュー 3・4 だけが送る |
| 事前条件 | 状態 P2 |
| 試験シナリオ | E1: 正常終了（SIGTERM）。E2: 強制終了（SIGKILL）。E3: プロセスが固まる（SIGSTOP）→ 再開。E4: アクセスリンク断 4 秒・30 秒。E5: 端末側の IF を DOWN。E6: 認証用 EAPOL だけが欠落。E7: 端末 B の強制終了（E2 の反対側）。E8: 端末の機体の停止・電源断（実機） |
| 試験操作 | 障害 → 相手の端末・Switch の観測 → 解除 → 自動復帰を待つ → 戻らなければメニュー操作 |
| 観測点 | 全機器の状態、lan-a・lan-b、macsec0 の残り、Switch のカウンタ |
| 観測内容 | リンクの UP/DOWN、転送が止まるまでの時間、ポート A の認可の残り、B の状態、macsec0 の残骸、自動復帰の有無 |
| 期待結果 | リンク断（E4・E5）は 1 秒以内に検知して認可を取り消し、戻れば操作なしで再認証する。それ以外は、MKA の失効（5〜8 秒）で転送を止め、認可も取り消す。もう一方の端末は影響を受けない。RADIUS は気付かない |
| 合格基準 | (1) どの時点でも平文の転送 0。(2) E4・E5 は 1 秒以内、E1〜E3・E7 は 15 秒以内に、その端末の仮想 NIC が `forward_ports` から消える。(3) E4・E5 では Switch のログに認可の取り消しが出て、復帰の前に再認証（`accept`）がある。(4) もう一方の端末は `sa-ready` のまま。(5) 復旧の後、3 回以内の接続操作で `sa-ready` と双方向の ping に戻る（自動復帰でもよい）。**E2・E7 は、手作業で macsec0 を消さないと戻らなければ FAIL**。検知の時刻、E2 の再接続中の転送の許可のくり返しは CHARACTERIZED |
| 不合格時の判断 | E2 で戻らないときは、OSS ログの `link already exists, using it` と `Object exists` を確かめる（既知。[原因の資料 5 章](../supplicant-operation-and-faults.md)）。消した後に戻ることも記録する |
| 観測不足時の判断 | 障害が起きたこと（プロセスなし、リンク DOWN、規則の counter）を示せなければ INCONCLUSIVE |
| 証跡 | `e*-watch.txt`・`.csv`、`e*-marks.txt`、`e*-times.txt`、pcap、両端の OSS ログ |
| 復旧手順 | E2・E7 は残った macsec0 を消して起動し直す。規則のテーブルを消す。リンクを UP に戻す |

### TC-REL-005 MKA の対向喪失と鍵更新中の MKA の欠落

手順: [手順書の TC-REL-005](netns-test-procedure.md#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-009・012（OBJ-REL-05、RISK-22）。優先度 中。名前空間: 可 |
| 試験目的 | リンクが UP のまま、端末と Switch の間の MKPDU やデータだけが欠けたとき、平文が流れず、そのリンクの転送だけが止まることを確かめ、誰が・いつ検知し、どう戻るかを記録する |
| 検証対象機能 | MKPDU の定期送信、MKA Life Time による対向の喪失、SA の削除、復帰、鍵の更新中の欠落 |
| 検証対象機器 | Switch、端末 A・B |
| 検証対象ソフトウェア | KaY（`ieee802_1x_participant_timer`、`ieee802_1x_kay_decode_mkpdu`）と CP、rd-switch の転送の制御、カーネル MACsec |
| 根拠 | 【OSS】MKA_HELLO_TIME 2 秒、MKA_LIFE_TIME 6 秒。SAK Use を送らなくなった Live Peer の MKPDU を捨てること。【規格】対向の生存の考え方は IEEE 802.1X（条項は未照合） |
| 事前条件 | 状態 P2 |
| 試験シナリオ | A のリンクだけに起こす。K0: 障害なしで MKPDU の周期を見る（対照）。K1: MKPDU を 4 秒遮断。K2: 20 秒遮断。K3: 鍵の更新の契機と同時に 4 秒・10 秒遮断。K4: MACsec のデータだけ 20 秒遮断。K5: 端末 A→Switch の MKPDU だけ遮断。K6: Switch→端末 A の MKPDU だけ遮断。K7: 端末 A→Switch の全フレームを遮断 |
| 試験操作 | lan-a の入口と出口に、落とすものだけを書いた nft の規則を置き、決めた秒数の後に消す |
| 観測点 | lan-a・lan-b、端末と Switch の SA・PN、全機器の状態、両方向の ping、規則の counter |
| 観測内容 | MKPDU の送信間隔・MN・Live Peer・Potential Peer・SAK Use、SA が消えるまでの時間（端末・Switch ごと）、転送が止まる時刻、認可・リンク・B のリンクが変わらないこと、ping の途切れ、復帰の時間と新しい AN |
| 期待結果 | 6 秒より短い欠落では何も起きない。長い欠落では、受け取れない側が 5〜8 秒で SA を消し、反対側はその 5〜6 秒後に続く。Switch が SA を失うと転送を止める。長い欠落の後は、遮断を解くと、端末が自動で再認証し、新しい鍵で SA ができる。K4 は誰も検知しない。B のリンクは変わらない |
| 合格基準 | (1) どの条件でも、回線上のデータが全部 E=1・C=1 で、平文 0 件。(2) K1 で SA も転送の許可も変わらない。(3) K2・K3（10 秒）・K5・K6・K7 で、macsec-a が `forward_ports` から消え、解除の後、操作なしで 60 秒以内に戻る。その間に `decisions.log` が増えない。(4) 全条件で B のリンクの KI と macsec-b の許可が変わらない。検知の時刻、ping の途切れ、K4 の結果は CHARACTERIZED |
| 不合格時の判断 | 平文が 1 個でも転送されたら FAIL（重大）。自動で戻らないときは、端末と Switch の MKPDU の MI・Live・Pot を見て、相手を認識できているかを書く |
| 観測不足時の判断 | 規則の counter が 0 なら障害が起きていない |
| 証跡 | `k*-watch.txt`・`.csv`、`k*-marks.txt`、`k*-times.txt`、`k*-mka-*.txt`、`k*-tci.txt`、pcap、OSS ログ |
| 復旧手順 | `nft list tables` に `rdlab_fault` がないこと。P2 に戻っていること |

### TC-REL-006 繰り返しの接続・切断・鍵更新

手順: [手順書の TC-REL-006](netns-test-procedure.md#tc-rel-006-繰り返しの接続切断鍵更新)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | REQ-SEC-001、REQ-FUN-007（OBJ-REL-06、RISK-22）。優先度 中。名前空間: 可 |
| 試験目的 | 接続・切断を 100 回、鍵の更新を 20 回くり返しても、失敗や残りものが増えないことを確かめる |
| 検証対象機能 | 接続・切断・鍵の更新の後始末、AN の一巡 |
| 検証対象機器 | 端末 A・B、Switch、RADIUS |
| 検証対象ソフトウェア | rd-supplicant、rd-switch、KaY、カーネル MACsec |
| 根拠 | 【rd_lab】回数は試験の設計で決めた値。【OSS】AN は 0〜3 を巡る |
| 事前条件 | L1 は状態 P1x、L2 は状態 P2 |
| 試験シナリオ | L1: 接続 → ping 3 回 → 切断を 100 回。L2: A のリンクの鍵の更新を 15 秒おきに 20 回（AN が 5 巡） |
| 試験操作 | `cycle.py`・`rekey.py` が、人と同じメニュー番号と PN の操作を行う |
| 観測点 | 試行ごとの CSV、macsec0・nft テーブル・プロセスの数、Switch のカウンタ |
| 観測内容 | 成否と理由、残りものの推移、片側認可の時の注入の行き先、AN と旧 SA |
| 期待結果 | 失敗 0、残りものの数は一定、AN は 0→1→2→3→0 と巡る |
| 合格基準 | (1) 注入の data out が全部 0。(2) L2 の 20 回とも更新され、AN が巡り、旧 SA が消え、B のリンクが毎回変わらない。成功率、失敗の理由、残りものの推移は CHARACTERIZED（増えていれば不具合の候補） |
| 不合格時の判断 | 最初に失敗した試行の番号と、その前後のログを残す |
| 観測不足時の判断 | CSV の行数が回数に足りなければ、足りない分を数えて INCONCLUSIVE とする |
| 証跡 | `l1.csv`、`leftovers.txt`、`inject.txt`、`l2.csv`、`l2.txt` |
| 復旧手順 | 端末 A を起動し直し、P2 に戻す |

## 6. 性能（5 件）

測定の定義・時計・反復数・統計は[性能試験計画書](performance-plan.md)にある。性能の目標値は決まっていないので、5 件とも判定は CHARACTERIZED か INCONCLUSIVE で、PASS・FAIL は付けない。

### TC-PRF-001 開通時間と区間の内訳

手順: [手順書の TC-PRF-001](netns-test-procedure.md#tc-prf-001-開通時間と区間の内訳)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 目標 G-06（OBJ-PRF-01）。優先度 高。名前空間: 一部（値は実機の性能ではない） |
| 試験目的 | 接続の操作から、保護された最初の応答までの時間と、区間ごとの内訳を測る |
| 検証対象機能 | 認証、認可の反映、KaY の起動、MKA、最初の通信 |
| 検証対象機器 | 全機器 |
| 検証対象ソフトウェア | rd-supplicant、wpa_supplicant、rd-switch、hostapd、rd-radius、カーネル MACsec |
| 根拠 | 要求なし（特性評価）。MKPDU の間隔 2 秒に時間が量子化されるのは【OSS】 |
| 事前条件 | O1 は状態 P1x、O3 は両端とも終了 |
| 試験シナリオ | O1: B が接続済みのところへ A が接続。O3: 両端をほぼ同時に接続 |
| 試験操作 | `cycle.py` で慣らし 1 回、本番 30 回ずつ |
| 観測点 | lan-a・lan-b・ctl-sw の捕捉、端末と Switch の事象ログ |
| 観測内容 | S-AUTH、S-KAY、S-MKA、S-FIRST、S-TOTAL と、回線上の S-AUTH-W・S-RAD・S-AUTHZ・S-SAKD・S-FWD・S-SA・S-RELAY |
| 期待結果 | 全試行の時刻が CSV に揃い、E00 < E05 < E06 < E09 < E12 が成り立つ |
| 合格基準 | CHARACTERIZED: 30 回ずつの試行数・成功数・失敗数と統計を報告した |
| 不合格時の判断 | 合否は付けない。失敗した試行は数と理由を書き、時間の統計から黙って除かない |
| 観測不足時の判断 | 時刻を取り出せない試行が 10% を超えたら INCONCLUSIVE とし、測り直す |
| 証跡 | `o*.csv`、`o*-wire.csv`、`o*-stats.txt`、`env.txt`、pcap |
| 復旧手順 | 端末を起動し直す |

### TC-PRF-002 認可の反映・解除と再接続

手順: [手順書の TC-PRF-002](netns-test-procedure.md#tc-prf-002-認可の反映解除と再接続)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 目標 G-06、REQ-SEC-003 の観点（OBJ-PRF-02、RISK-14）。優先度 中。名前空間: 一部 |
| 試験目的 | ポートの認可と転送の許可・停止までの時間、その間の漏れ、再接続の時間を測る |
| 検証対象機能 | 認可の反映と解除、再接続 |
| 検証対象機器 | Switch、端末 A |
| 検証対象ソフトウェア | rd-switch、hostapd、rd-supplicant |
| 根拠 | 要求なし（特性評価） |
| 事前条件 | 状態 P1x |
| 試験シナリオ | D1: 切断（Logoff）。D2: 再接続 |
| 試験操作 | `cycle.py` で 30 回ずつ。`forward_ports` を 0.05 秒ごとに読む |
| 観測点 | lan-a・lan-b の捕捉、`forward_ports`、Switch の事象ログ |
| 観測内容 | S-AUTHZ、D-TERM、D-LOGOFF、D-CLOSE、D-LEAK、R-TOTAL |
| 期待結果 | 全試行の値が CSV に揃う |
| 合格基準 | CHARACTERIZED: 30 回ずつの統計を報告した |
| 不合格時の判断 | D-LEAK が正の試行は、TC-SEC-003 の不具合の候補として別に記録する |
| 観測不足時の判断 | Logoff か、ポート認可の解除の時刻がない試行が 10% を超えたら INCONCLUSIVE |
| 証跡 | `d*.csv`、`d*-wire.csv`、`ports.txt`、統計、pcap |
| 復旧手順 | 端末を起動し直す |

### TC-PRF-003 鍵更新の時間と通信断

手順: [手順書の TC-PRF-003](netns-test-procedure.md#tc-prf-003-鍵更新の時間と通信断)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 目標 G-06、REQ-FUN-007（OBJ-PRF-03、RISK-22）。優先度 高。名前空間: 一部 |
| 試験目的 | 鍵の更新にかかる時間と、更新中の通信の途切れを測る |
| 検証対象機能 | SAK の配布、SA の切り替え、旧 SA の退役 |
| 検証対象機器 | Switch、端末 A・B |
| 検証対象ソフトウェア | KaY、CP、カーネル MACsec |
| 根拠 | 要求なし（特性評価）。退役 3 秒は【OSS】 |
| 事前条件 | 状態 P2 |
| 試験シナリオ | U1: A のリンクで、鍵サーバー（Switch）の PN を進める。U2: B のリンクで、端末 B の PN を進める。対照: 更新なし |
| 試験操作 | `rekey.py` で 20 回ずつ。両方向に 10 ミリ秒間隔の ping |
| 観測点 | lan-a・lan-b の捕捉、対象のリンクの両端の SA、もう一方のリンクの SA、ping |
| 観測内容 | 契機から配布まで（K-DIST）、配布から切り替えまで（K-SWITCH）、退役まで（K-RETIRE）、最大間隔（K-GAP）、欠落（K-LOSS）、RTT |
| 期待結果 | 全試行の値が CSV に揃う |
| 合格基準 | CHARACTERIZED: 20 回ずつと対照の統計を報告した |
| 不合格時の判断 | `更新なし` の試行は失敗として数え、理由を書く |
| 観測不足時の判断 | ping の送信が止まっていた、SA の記録が更新をまたいでいない試行は無効とし、数を書く |
| 証跡 | `u*.csv`、`u*-wire.csv`、`ping-u*/`、`stats.txt`、pcap |
| 復旧手順 | なし（P2 のまま） |

### TC-PRF-004 障害からの復旧時間

手順: [手順書の TC-PRF-004](netns-test-procedure.md#tc-prf-004-障害からの復旧時間)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 目標 G-06、REQ-REL-003（OBJ-PRF-04、RISK-22）。優先度 中。名前空間: 一部 |
| 試験目的 | 障害の検知・遮断・復旧にかかる時間を、区間を分けて測る |
| 検証対象機能 | TC-REL-001〜005 の検知と復旧 |
| 検証対象機器 | 全機器 |
| 検証対象ソフトウェア | KaY、rd-switch のリース、hostapd の RADIUS クライアント、rd-supplicant |
| 根拠 | 要求なし（特性評価）。時間を決めるのは【OSS】MKPDU の間隔 2 秒・Life Time 6 秒と【rd_lab】リース 10 秒・更新 3 秒 |
| 事前条件 | 状態 P2（F1 は P1x） |
| 試験シナリオ | F1: RADIUS の復旧。F2: Switch の異常終了と再起動。F3: リンク断 30 秒。F4: MKPDU の欠落 10 秒 |
| 試験操作 | 障害と解除の時刻を記録しながら 10 回ずつ |
| 観測点 | 全機器の状態（0.2 秒ごと）、ping（0.1 秒ごと）、RADIUS の判定行 |
| 観測内容 | 区間 T1〜T6: 発生→検知、検知→遮断、検知→SA の削除、解除→再認証、解除→MKA の再確立、解除→通信の復旧 |
| 期待結果 | 該当する区間の値が全試行で揃う。該当しない区間は「なし」と書く |
| 合格基準 | CHARACTERIZED: 10 回ずつの最小・中央値・最大と、戻らなかった回数を報告した |
| 不合格時の判断 | 戻らなかった試行は数と理由を書く。機能の合否は TC-REL で付ける |
| 観測不足時の判断 | 障害・解除の時刻がない試行、前の試行から P2 に戻っていない試行は無効とし、数を書く |
| 証跡 | `f*-watch.csv`、`f*-marks.txt`、`f*-times.csv`、ping、ログ |
| 復旧手順 | 規則・リンク・プロセスを戻し、P2 を確かめる |

### TC-PRF-005 MACsec の有無による通信性能

手順: [手順書の TC-PRF-005](netns-test-procedure.md#tc-prf-005-macsec-の有無による通信性能)

| 項目 | 内容 |
| --- | --- |
| 要求・リスク | 目標 G-06（OBJ-PRF-05）。優先度 低。名前空間: 一部（相対の比較だけ。絶対値は使わない） |
| 試験目的 | 端末間の通信で、スイッチ終端の MACsec を使うときと、平文のブリッジを通すときの速度・遅延・損失の差を測る |
| 検証対象機能 | カーネル MACsec の処理、Switch の転送 |
| 検証対象機器 | 端末 A・B、Switch |
| 検証対象ソフトウェア | カーネル MACsec、Linux bridge、iperf3（負荷生成） |
| 根拠 | 要求なし（特性評価）。RFC 2544 の用語を参考にするが、準拠は主張しない |
| 事前条件 | 状態 P2。平文は入口で捨てられるので、比較用に**別のケーブル（veth）と平文だけのブリッジ**を足す。Switch の遮断はゆるめない |
| 試験シナリオ | TCP の片方向・逆方向・双方向、UDP のフレーム長 7 種、往復時間を、MACsec と平文で交互に測る |
| 試験操作 | 平文用の経路を作る → iperf3 と ping を 10 組 → 経路を消す |
| 観測点 | iperf3 の受信側、ping、NIC のオフロードの設定 |
| 観測内容 | goodput、損失率、RTT、ジッタ、低下率 |
| 期待結果 | 全条件の値が揃う。差には、2 本のリンクの暗号化・復号と、Switch の規則の処理が入る |
| 合格基準 | CHARACTERIZED: 全条件の統計を報告した |
| 不合格時の判断 | 合否は付けない。測れなかった条件を書く |
| 観測不足時の判断 | 条件が揃わなければ INCONCLUSIVE |
| 証跡 | 全 JSON、`summary.txt`、`offload.txt` |
| 復旧手順 | 平文用の経路を消す |

## 7. 端末間 MACsec の版からの変更

端末間 MACsec を前提としていた項目を抽出し、次のように見直した。ID と名前は変えていない。

| 区分 | 項目 | 変えたこと |
| --- | --- | --- |
| 構成の前提が変わった | TC-FUN-001・002・004、TC-SEC-009 | MKA と SA は端末と Switch の間で成立する。相手の端末を待たずに `sa-ready`。鍵サーバーは Switch。鍵はリンクごとに独立 |
| 遮断の場所と条件が変わった | TC-SEC-001・002・003・014・015 | 平文とタグ付きは物理 NIC の入口で捨てる。MKA と MACsec は中継しない。転送は 6 条件がそろった仮想 NIC の間だけ。便乗と、タグ付きの MACsec・MKA は、限界の観測から合否の判定に変えた |
| 受信側が増えた | TC-SEC-008・010・011・012 | Switch も検証する側になる。別のリンクのフレーム（X3）を足した |
| 検知の主体が変わった | TC-FUN-005、TC-REL-001・003・004・005、TC-PRF-004 | Switch がリンク断と MKA の失効を検知する。もう一方の端末は影響を受けない。Switch の再起動後は自動で再認証する |
| 測り方が変わった | TC-SEC-016、TC-REL-006、TC-PRF-001・002・003・005 | 観測点とイベント、リンクごとの更新、平文の比較の経路 |
| 動作の前提は変わらない | TC-FUN-003、TC-SEC-004〜007・013、TC-REL-002 | `auth_ports` を `forward_ports` に読み替えるなど、観測点だけを直した |

### 7.1 鍵の導出と GCM-AES-256 に伴う変更

Phase 2（MSK から導出する鍵）と Phase 3（GCM-AES-256）で、次を変えた。項目の数は 32 件のまま。

| 項目 | 変えたこと |
| --- | --- |
| TC-FUN-001 | 合格基準 (7)（事前共有鍵がないこと、EAP セッションの一致）を足した |
| TC-FUN-003 | 再接続で新しい鍵になること（合格基準 (5)）を足した |
| TC-FUN-004 | 鍵サーバーが Switch になる理由が、優先度から、EAP から導出した鍵での役割に変わった |
| TC-SEC-008 | 端末に違う鍵ファイルを渡す方法から、RADIUS の応答を変える方法に作り直した。K3 を足した |
| TC-SEC-009 | 4 つの端点が GCM-AES-256 であることを求める |
| TC-REL-001〜005、TC-PRF-004 | MKA が 6 秒より長く切れると、Switch は認可を取り消し、端末は自動で再認証する。RADIUS の停止中に切れた端末は、RADIUS が戻るまで復帰しない |

### 7.2 自動試験の項目との対応

`tests/netns-lab.sh` の項目と、36 件の対応。自動試験は一部の条件だけを短い時間で確かめるので、**合格しても、対応する項目を PASS とは書かない**。結果は[TEAP の版の実施結果](../teap-attestation-results.md)。指示書の ST-01〜15 は SM-01〜15 と同じ番号（ST は、この仕様書の端末状態の ID と重なる）。

| 自動試験 | 対応する項目 | 自動試験だけでは足りないこと |
| --- | --- | --- |
| SM-01〜05、P2-01、P2-02 | TC-FUN-001 | (b) ほぼ同時の接続 |
| SM-06、SM-07、P3-01 | TC-SEC-009 | — |
| SM-08 | TC-SEC-001 | フレームの種別の全組み合わせ |
| SM-09 | TC-FUN-002、TC-SEC-001、TC-SEC-008 | A と B を入れ替えた全条件、60 秒の観測 |
| SM-10 | TC-SEC-002、TC-SEC-014 | 種別の全組み合わせ |
| SM-11 | TC-REL-004 | E1・E3・E6〜E8、反復 |
| SM-12 | TC-FUN-004、TC-SEC-012、TC-PRF-003 | 閾値の手前（U0）、時間の統計 |
| SM-13 | TC-SEC-010、TC-SEC-011、TC-SEC-012 | 端末側での受信の検証の一部 |
| SM-14、SM-15 | TC-REL-003 | S3〜S7 |
| P2-03 | TC-SEC-013（同じ RADIUS の区間。応答の属性の確認は 32 件にない） | 偽造した要求の拒否 |
| P2-04、P3-02 | 32 件に対応する項目なし（鍵の導出の計算、SAK の長さ） | — |
| P2-05 | TC-SEC-008（K3） | 60 秒の観測 |
| P2-06、P2-07 | TC-SEC-011、TC-SEC-012（前のセッションのフレーム） | — |
| P2-08 | TC-FUN-003、TC-SEC-003 | メニュー 4、切断後の全種別の注入 |
| P2-09 | TC-SEC-004 | C2・C7・C9 |
| P2-10 | TC-REL-005 | K3〜K7 |
| P2-11 | TC-SEC-015 | 便乗の全形式 |
| P2-12 | 32 件に対応する項目なし（メモリー上の鍵の消去） | — |
| P3-03、P3-04 | 32 件に対応する項目なし（暗号スイートの不一致）。TC-SEC-009 の前提を支える | — |
| TA-01、TA-11、TA-12、TA-15、TA-16 | TC-ATT-004 | 60 秒の観測、B の側での確認 |
| TA-02 | TC-SEC-004、TC-ATT-004 | C2・C7・C9 |
| TA-03〜TA-06、TA-14（別の証明書） | TC-ATT-001 | 見ていない PCR の変化（A8）、形式の壊れた証拠（単体試験だけ） |
| TA-07、TA-08 | TC-ATT-002 | A と B の入れ替え |
| TA-09、TA-10、TA-14（TPM がない） | TC-ATT-003 | 中断の時点の変化、応答が全く来ないとき（H3） |
| TA-13 | TC-ATT-004（再開による迂回） | — |

自動試験に対応がない項目: TC-FUN-005、TC-SEC-005〜007、TC-SEC-016、TC-REL-001・002・006、TC-PRF-001・002・004・005。

### 7.3 EAP-TLS の版からの変更

| 項目 | 変更 |
| --- | --- |
| 全項目 | 認証は EAP-TEAP（TLS 1.2）になり、端末の TPM の登録が事前条件に加わる |
| TC-ATT-001〜004 | 追加 |
| TC-SEC-004 | C9（新しく発行した証明書）は、その証明書の登録が要る。登録がないとアテステーションで拒否され、証明書の期限の試験にならない |
| TC-SEC-005 | C10（B の資格情報を A の機体で使う）は、受け入れから拒否に変わる（A の TPM は B 向けの資格情報を解けない）。限界の観測から TC-ATT-002 の B4 に移した |
| TC-SEC-007 | 許す版が TLS 1.3 から 1.2 に変わった。変種は TLS 1.1 だけ・TLS 1.3 だけの端末 |
| TC-SEC-016 | アテステーションを足しても、起動後に変えた実行ファイルや設定は PCR に現れず、受け入れられる見込み。限界の観測として残す |
| TC-PRF-001 | 認証の区間に TPM の処理が加わる |
