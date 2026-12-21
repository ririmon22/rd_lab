# rd_lab 要求と試験のトレーサビリティ表

| 項目 | 内容 |
| --- | --- |
| 版 | 4.0（2026-12-21）。アテステーションの要求と試験を足した。3.0 は、端末と Switch の間の MACsec、MSK から導出する鍵、GCM-AES-256 の構成に合わせた。32 件の ID は変えていない |
| 対象 | [試験設計書](test-design.md)の要求（REQ）・リスク（RISK）・評価目的（OBJ）・障害（FLT）と、[試験仕様書](test-specification.md)の 36 件、[手順書](netns-test-procedure.md)の手順 |
| 結果の状態 | 36 件はどれも、この構成で正式には実施していない（**NOT_RUN**）。自動試験の結果は、予備の証拠として 5.1 節に分けて書く。「過去の体系の結果」は、旧体系の T01〜T11 を QEMU 4 台で実行した結果（[検査結果](../test-results.md)、[リファクタリング報告書](../refactoring-report.md)）で、**構成が違う（端末間 MACsec、事前共有鍵、GCM-AES-128）ので、この版の証拠にしない**。手順の予行も判定ではない |

根拠の略号（BD、DD、TS）は[試験設計書 4 章](test-design.md#4-要求一覧)と同じ。

## 1. 要求 → 試験

| 要求 ID | 根拠 | 試験項目 | 結果 | 過去の体系の結果（端末間 MACsec の構成。この版の証拠にしない） |
| --- | --- | --- | --- | --- |
| REQ-FUN-001 | BD 2・4・5.1、`auth.conf` | [TC-FUN-001](test-specification.md#tc-fun-001-正常開通)、[TC-FUN-005](test-specification.md#tc-fun-005-端末の状態遷移の網羅) | NOT_RUN | T02 合格（2026-12-12、`baseline-v0.2.1` の配布物。`fbacc7a` の配布物の回帰でも合格） |
| REQ-FUN-002 | BD 4・6.3・7 | [TC-FUN-001](test-specification.md#tc-fun-001-正常開通)、[TC-FUN-002](test-specification.md#tc-fun-002-ポート単位の独立した認可) | NOT_RUN | T01 合格 |
| REQ-FUN-003 | BD 4、`port.nft` | [TC-FUN-002](test-specification.md#tc-fun-002-ポート単位の独立した認可)、[TC-SEC-001](test-specification.md#tc-sec-001-未認可ポートの遮断)、[TC-SEC-014](test-specification.md#tc-sec-014-タグ付き別種別のフレームによる迂回) | NOT_RUN | T01 合格（未認可ポートでの認証） |
| REQ-FUN-004 | BD 5.1・7 | [TC-FUN-001](test-specification.md#tc-fun-001-正常開通)、[TC-FUN-005](test-specification.md#tc-fun-005-端末の状態遷移の網羅)、[TC-SEC-004](test-specification.md#tc-sec-004-端末証明書の検証) | NOT_RUN | T04 合格（MKA 0 件） |
| REQ-FUN-005 | BD 4・4.1・6.1 | [TC-FUN-001](test-specification.md#tc-fun-001-正常開通)、[TC-FUN-003](test-specification.md#tc-fun-003-切断と再接続) | NOT_RUN | T02 合格 |
| REQ-FUN-006 | BD 1・6.1、DD 5.2 | [TC-FUN-001](test-specification.md#tc-fun-001-正常開通) | NOT_RUN | T02 合格 |
| REQ-FUN-007 | BD 9、DD 4.3、TS T11（OSS の既定動作） | [TC-FUN-004](test-specification.md#tc-fun-004-接続中の-sak-更新)、[TC-SEC-012](test-specification.md#tc-sec-012-退役未知の-sa-フレームの破棄)、[TC-REL-006](test-specification.md#tc-rel-006-繰り返しの接続切断鍵更新)、[TC-PRF-003](test-specification.md#tc-prf-003-鍵更新の時間と通信断) | NOT_RUN | T11 合格（1 回、鍵サーバーの契機） |
| REQ-FUN-008 | BD 5.1・6.3 | [TC-FUN-003](test-specification.md#tc-fun-003-切断と再接続)、[TC-FUN-005](test-specification.md#tc-fun-005-端末の状態遷移の網羅) | NOT_RUN | T03 合格 |
| REQ-FUN-009 | BD 6.3、TS 判定の規則 | [TC-FUN-003](test-specification.md#tc-fun-003-切断と再接続) | NOT_RUN | T03 合格（約 1 秒で解除） |
| REQ-FUN-010 | BD 6.1・6.3 | [TC-FUN-003](test-specification.md#tc-fun-003-切断と再接続)、[TC-REL-003](test-specification.md#tc-rel-003-switch-の停止異常終了再起動)、[TC-REL-004](test-specification.md#tc-rel-004-端末の異常終了とリンク断) | NOT_RUN | T03 合格 |
| REQ-FUN-011 | BD 5.1・6.2 | [TC-FUN-005](test-specification.md#tc-fun-005-端末の状態遷移の網羅) | NOT_RUN | T02・T03 で状態表示を観測に使った（遷移の網羅はない） |
| REQ-FUN-012 | BD 3.2・7 | **対象外** | — | なし |
| REQ-SEC-001 | BD 4・6.1 | [TC-SEC-001](test-specification.md#tc-sec-001-未認可ポートの遮断)、[TC-SEC-014](test-specification.md#tc-sec-014-タグ付き別種別のフレームによる迂回)、[TC-REL-003](test-specification.md#tc-rel-003-switch-の停止異常終了再起動)、[TC-REL-006](test-specification.md#tc-rel-006-繰り返しの接続切断鍵更新) | NOT_RUN | T01 合格（MACsec・平文） |
| REQ-SEC-002 | BD 4・6.1 | [TC-SEC-002](test-specification.md#tc-sec-002-認可後の平文迂回の禁止)、[TC-SEC-014](test-specification.md#tc-sec-014-タグ付き別種別のフレームによる迂回)、[TC-SEC-015](test-specification.md#tc-sec-015-認可済みポートへの便乗)、[TC-REL-004](test-specification.md#tc-rel-004-端末の異常終了とリンク断) | NOT_RUN | T02 (3)・T05 (5) 合格 |
| REQ-SEC-003 | BD 6.3 | [TC-SEC-003](test-specification.md#tc-sec-003-切断後の遮断)、[TC-PRF-002](test-specification.md#tc-prf-002-認可の反映解除と再接続) | NOT_RUN | T03 合格 |
| REQ-SEC-004 | BD 7、TS T04 | [TC-SEC-004](test-specification.md#tc-sec-004-端末証明書の検証) | NOT_RUN | T04 C1・C2 合格 |
| REQ-SEC-005 | BD 7、`sites-enabled/rd_lab` | [TC-SEC-005](test-specification.md#tc-sec-005-認可規則によるなりすましの拒否) | NOT_RUN | T04 C3・C6 合格 |
| REQ-SEC-006 | BD 7・9、`auth.conf` | [TC-SEC-006](test-specification.md#tc-sec-006-サーバー認証) | NOT_RUN | T04 C4・C5 合格 |
| REQ-SEC-007 | BD 2、`auth.conf`、`mods-enabled/eap` | [TC-SEC-007](test-specification.md#tc-sec-007-tls-版の下限) | NOT_RUN | なし |
| REQ-ATT-001 | [仕様](../attestation-spec.md) 5 | [TC-ATT-001](test-specification.md#tc-att-001-アテステーションの証拠の検証) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-01・03・13 |
| REQ-ATT-002 | [仕様](../attestation-spec.md) 4.1・5 | [TC-ATT-001](test-specification.md#tc-att-001-アテステーションの証拠の検証)、[TC-ATT-002](test-specification.md#tc-att-002-端末tpm-の流用の拒否) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-04〜08 |
| REQ-ATT-003 | [仕様](../attestation-spec.md) 4.1・5 | [TC-ATT-002](test-specification.md#tc-att-002-端末tpm-の流用の拒否) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-07・08・14 |
| REQ-ATT-004 | [仕様](../attestation-spec.md) 6 | [TC-ATT-003](test-specification.md#tc-att-003-アテステーションの中断とタイムアウト) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-09・10・14 |
| REQ-ATT-005 | [仕様](../attestation-spec.md) 5.1 | [TC-ATT-004](test-specification.md#tc-att-004-認可の条件と順序) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-02・13・15・16 |
| REQ-ATT-006 | [仕様](../attestation-spec.md) 5.1、BD 6 | [TC-ATT-004](test-specification.md#tc-att-004-認可の条件と順序) | NOT_RUN | なし（新しい要求）。予備の証拠は TA-01・11・12 |
| REQ-SEC-008 | BD 7・9 | [TC-SEC-008](test-specification.md#tc-sec-008-mka-の鍵の不一致)、[TC-SEC-015](test-specification.md#tc-sec-015-認可済みポートへの便乗) | NOT_RUN | T05 合格 |
| REQ-SEC-009 | BD 4・9、`kay.conf` | [TC-SEC-009](test-specification.md#tc-sec-009-回線上の機密性)、[TC-REL-005](test-specification.md#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | NOT_RUN | T08 合格（A→B） |
| REQ-SEC-010 | BD 9、`kay.conf` | [TC-SEC-010](test-specification.md#tc-sec-010-改変フレームの破棄)、[TC-SEC-015](test-specification.md#tc-sec-015-認可済みポートへの便乗) | NOT_RUN | T09 合格（Switch の中継点、P・I） |
| REQ-SEC-011 | BD 9、`kay.conf` | [TC-SEC-011](test-specification.md#tc-sec-011-再提示フレームの破棄) | NOT_RUN | T10 合格 |
| REQ-SEC-012 | 派生（REQ-FUN-007 と REQ-SEC-011 から。OI-07） | [TC-SEC-012](test-specification.md#tc-sec-012-退役未知の-sa-フレームの破棄)、[TC-REL-005](test-specification.md#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | NOT_RUN | なし |
| REQ-SEC-013 | BD 4、`clients.conf`（`require_message_authenticator = yes`） | [TC-SEC-013](test-specification.md#tc-sec-013-radius-要求の保護) | NOT_RUN | なし |
| REQ-SEC-014 | BD 7・10 | [TC-REL-001](test-specification.md#tc-rel-001-radius-停止時の新規認証と既存通信)、[TC-REL-003](test-specification.md#tc-rel-003-switch-の停止異常終了再起動) | NOT_RUN | T06 合格（代替認可なし）、netns の Switch の SIGKILL（リース切れで閉）合格 |
| REQ-SEC-015 | BD 5.4、DD 7 | **対象外** | — | 証跡の走査で一致 0 件（いまの版でも、自動試験のログと捕捉に一致 0 件） |
| REQ-SEC-016 | BD 5.3、DD 3.3 | **対象外** | — | T04・T06 の判定に事象ログを使った（追跡できること自体の判定はない） |
| REQ-REL-001 | BD 7 | [TC-REL-001](test-specification.md#tc-rel-001-radius-停止時の新規認証と既存通信) | NOT_RUN | T06 R1・R2 合格 |
| REQ-REL-002 | BD 7、`hostapd.conf` | [TC-REL-001](test-specification.md#tc-rel-001-radius-停止時の新規認証と既存通信) | NOT_RUN | T06 R1・R2 合格（300 秒） |
| REQ-REL-003 | TS 初回接続とリトライ込みの復帰 | [TC-REL-002](test-specification.md#tc-rel-002-radius-復旧後の復帰)、[TC-PRF-004](test-specification.md#tc-prf-004-障害からの復旧時間) | NOT_RUN | T06 リトライ込みで合格（R1・R2 とも初回接続は失敗。復帰まで 88・89 秒） |
| REQ-CMP-001 | BD 10 | **対象外** | — | なし（構成 A は未実施） |
| REQ-CMP-002 | BD 2・9 | **対象外** | — | VM への配布物の再配置での起動（物理 PC ではない） |

| 指標 | 値 |
| --- | --- |
| 要求網羅率（項目に対応づいた要求 / 設計書の全要求） | 34 / 39（87%） |
| 対象外の要求 | REQ-FUN-012、REQ-SEC-015、REQ-SEC-016、REQ-CMP-001、REQ-CMP-002。対象の項目を絞ったため、正式な試験がない |
| 実行率（正式に実行した項目 / 全項目） | 0 / 36 |

網羅は対応づけがあることだけを示し、要求が満たされたことも、リスクがないことも意味しない。複数の項目がある要求は、全部の結果が出るまで充足と書かない。

## 2. 試験 → 要求・リスク・障害

| 試験項目 | 手順 | 要求 | 評価 ID | リスク | 障害 ID |
| --- | --- | --- | --- | --- | --- |
| [TC-FUN-001](test-specification.md#tc-fun-001-正常開通) | [手順](netns-test-procedure.md#tc-fun-001-正常開通) | REQ-FUN-001、REQ-FUN-002、REQ-FUN-004、REQ-FUN-005、REQ-FUN-006 | OBJ-FUN-01 | — | — |
| [TC-FUN-002](test-specification.md#tc-fun-002-ポート単位の独立した認可) | [手順](netns-test-procedure.md#tc-fun-002-ポート単位の独立した認可) | REQ-FUN-002、REQ-FUN-003 | OBJ-FUN-02 | RISK-01 | — |
| [TC-FUN-003](test-specification.md#tc-fun-003-切断と再接続) | [手順](netns-test-procedure.md#tc-fun-003-切断と再接続) | REQ-FUN-005、REQ-FUN-008、REQ-FUN-009、REQ-FUN-010 | OBJ-FUN-03 | RISK-14 | — |
| [TC-FUN-004](test-specification.md#tc-fun-004-接続中の-sak-更新) | [手順](netns-test-procedure.md#tc-fun-004-接続中の-sak-更新) | REQ-FUN-007 | OBJ-FUN-04 | RISK-22 | — |
| [TC-FUN-005](test-specification.md#tc-fun-005-端末の状態遷移の網羅) | [手順](netns-test-procedure.md#tc-fun-005-端末の状態遷移の網羅) | REQ-FUN-011、REQ-FUN-001、REQ-FUN-004、REQ-FUN-008 | OBJ-FUN-05 | — | — |
| [TC-SEC-001](test-specification.md#tc-sec-001-未認可ポートの遮断) | [手順](netns-test-procedure.md#tc-sec-001-未認可ポートの遮断) | REQ-SEC-001、REQ-FUN-003 | OBJ-SEC-01 | RISK-01 | — |
| [TC-SEC-002](test-specification.md#tc-sec-002-認可後の平文迂回の禁止) | [手順](netns-test-procedure.md#tc-sec-002-認可後の平文迂回の禁止) | REQ-SEC-002 | OBJ-SEC-01 | RISK-11 | — |
| [TC-SEC-003](test-specification.md#tc-sec-003-切断後の遮断) | [手順](netns-test-procedure.md#tc-sec-003-切断後の遮断) | REQ-SEC-003 | OBJ-SEC-01 | RISK-14 | — |
| [TC-SEC-004](test-specification.md#tc-sec-004-端末証明書の検証) | [手順](netns-test-procedure.md#tc-sec-004-端末証明書の検証) | REQ-SEC-004、REQ-FUN-004 | OBJ-SEC-02 | RISK-02 | — |
| [TC-SEC-005](test-specification.md#tc-sec-005-認可規則によるなりすましの拒否) | [手順](netns-test-procedure.md#tc-sec-005-認可規則によるなりすましの拒否) | REQ-SEC-005 | OBJ-SEC-02 | RISK-03 | — |
| [TC-SEC-006](test-specification.md#tc-sec-006-サーバー認証) | [手順](netns-test-procedure.md#tc-sec-006-サーバー認証) | REQ-SEC-006 | OBJ-SEC-02 | RISK-04 | — |
| [TC-SEC-007](test-specification.md#tc-sec-007-tls-版の下限) | [手順](netns-test-procedure.md#tc-sec-007-tls-版の下限) | REQ-SEC-007 | OBJ-SEC-02 | RISK-05 | — |
| [TC-SEC-008](test-specification.md#tc-sec-008-mka-の鍵の不一致) | [手順](netns-test-procedure.md#tc-sec-008-mka-の鍵の不一致) | REQ-SEC-008 | OBJ-SEC-03 | RISK-06、RISK-19 | — |
| [TC-SEC-009](test-specification.md#tc-sec-009-回線上の機密性) | [手順](netns-test-procedure.md#tc-sec-009-回線上の機密性) | REQ-SEC-009 | OBJ-SEC-04 | RISK-07、RISK-24 | — |
| [TC-SEC-010](test-specification.md#tc-sec-010-改変フレームの破棄) | [手順](netns-test-procedure.md#tc-sec-010-改変フレームの破棄) | REQ-SEC-010 | OBJ-SEC-04 | RISK-08 | — |
| [TC-SEC-011](test-specification.md#tc-sec-011-再提示フレームの破棄) | [手順](netns-test-procedure.md#tc-sec-011-再提示フレームの破棄) | REQ-SEC-011 | OBJ-SEC-04 | RISK-09 | — |
| [TC-SEC-012](test-specification.md#tc-sec-012-退役未知の-sa-フレームの破棄) | [手順](netns-test-procedure.md#tc-sec-012-退役未知の-sa-フレームの破棄) | REQ-SEC-012、REQ-FUN-007 | OBJ-SEC-04 | RISK-10 | — |
| [TC-SEC-013](test-specification.md#tc-sec-013-radius-要求の保護) | [手順](netns-test-procedure.md#tc-sec-013-radius-要求の保護) | REQ-SEC-013 | OBJ-SEC-06 | RISK-16 | — |
| [TC-SEC-014](test-specification.md#tc-sec-014-タグ付き別種別のフレームによる迂回) | [手順](netns-test-procedure.md#tc-sec-014-タグ付き別種別のフレームによる迂回) | REQ-SEC-001、REQ-SEC-002、REQ-FUN-003 | OBJ-SEC-05 | RISK-12 | — |
| [TC-SEC-015](test-specification.md#tc-sec-015-認可済みポートへの便乗) | [手順](netns-test-procedure.md#tc-sec-015-認可済みポートへの便乗) | REQ-SEC-002、REQ-SEC-008、REQ-SEC-010 | OBJ-SEC-05 | RISK-13、RISK-19 | — |
| [TC-SEC-016](test-specification.md#tc-sec-016-正規の資格情報を持つ改変端末) | [手順](netns-test-procedure.md#tc-sec-016-正規の資格情報を持つ改変端末) | なし（特性評価・限界） | OBJ-SEC-09 | RISK-18 | — |
| [TC-ATT-001](test-specification.md#tc-att-001-アテステーションの証拠の検証) | [手順](netns-test-procedure.md#tc-att-001-アテステーションの証拠の検証) | REQ-ATT-001、REQ-ATT-002 | OBJ-ATT-01 | RISK-25、RISK-26 | — |
| [TC-ATT-002](test-specification.md#tc-att-002-端末tpm-の流用の拒否) | [手順](netns-test-procedure.md#tc-att-002-端末tpm-の流用の拒否) | REQ-ATT-002、REQ-ATT-003 | OBJ-ATT-01 | RISK-26 | — |
| [TC-ATT-003](test-specification.md#tc-att-003-アテステーションの中断とタイムアウト) | [手順](netns-test-procedure.md#tc-att-003-アテステーションの中断とタイムアウト) | REQ-ATT-004 | OBJ-ATT-02 | RISK-27 | — |
| [TC-ATT-004](test-specification.md#tc-att-004-認可の条件と順序) | [手順](netns-test-procedure.md#tc-att-004-認可の条件と順序) | REQ-ATT-005、REQ-ATT-006 | OBJ-ATT-02 | RISK-25、RISK-28 | — |
| [TC-REL-001](test-specification.md#tc-rel-001-radius-停止時の新規認証と既存通信) | [手順](netns-test-procedure.md#tc-rel-001-radius-停止時の新規認証と既存通信) | REQ-REL-001、REQ-REL-002、REQ-SEC-014 | OBJ-REL-01 | RISK-15 | FLT-10、FLT-11、FLT-12 |
| [TC-REL-002](test-specification.md#tc-rel-002-radius-復旧後の復帰) | [手順](netns-test-procedure.md#tc-rel-002-radius-復旧後の復帰) | REQ-REL-003 | OBJ-REL-02 | RISK-22 | FLT-11 |
| [TC-REL-003](test-specification.md#tc-rel-003-switch-の停止異常終了再起動) | [手順](netns-test-procedure.md#tc-rel-003-switch-の停止異常終了再起動) | REQ-SEC-014、REQ-SEC-001、REQ-FUN-010 | OBJ-REL-03 | RISK-15 | FLT-06、FLT-07、FLT-08、FLT-09 |
| [TC-REL-004](test-specification.md#tc-rel-004-端末の異常終了とリンク断) | [手順](netns-test-procedure.md#tc-rel-004-端末の異常終了とリンク断) | REQ-SEC-002、REQ-FUN-010 | OBJ-REL-04 | RISK-13、RISK-14 | FLT-01、FLT-02、FLT-03、FLT-04、FLT-05、FLT-15 |
| [TC-REL-005](test-specification.md#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | [手順](netns-test-procedure.md#tc-rel-005-mka-の対向喪失と鍵更新中の-mka-の欠落) | REQ-SEC-009、REQ-SEC-012 | OBJ-REL-05 | RISK-22 | FLT-13、FLT-14、FLT-16、FLT-17 |
| [TC-REL-006](test-specification.md#tc-rel-006-繰り返しの接続切断鍵更新) | [手順](netns-test-procedure.md#tc-rel-006-繰り返しの接続切断鍵更新) | REQ-SEC-001、REQ-FUN-007 | OBJ-REL-06 | RISK-22 | — |
| [TC-PRF-001](test-specification.md#tc-prf-001-開通時間と区間の内訳) | [手順](netns-test-procedure.md#tc-prf-001-開通時間と区間の内訳) | なし（特性評価・限界） | OBJ-PRF-01 | — | — |
| [TC-PRF-002](test-specification.md#tc-prf-002-認可の反映解除と再接続) | [手順](netns-test-procedure.md#tc-prf-002-認可の反映解除と再接続) | REQ-SEC-003 | OBJ-PRF-02 | RISK-14 | — |
| [TC-PRF-003](test-specification.md#tc-prf-003-鍵更新の時間と通信断) | [手順](netns-test-procedure.md#tc-prf-003-鍵更新の時間と通信断) | REQ-FUN-007 | OBJ-PRF-03 | RISK-22 | — |
| [TC-PRF-004](test-specification.md#tc-prf-004-障害からの復旧時間) | [手順](netns-test-procedure.md#tc-prf-004-障害からの復旧時間) | REQ-REL-003 | OBJ-PRF-04 | RISK-22 | FLT-11、FLT-13 |
| [TC-PRF-005](test-specification.md#tc-prf-005-macsec-の有無による通信性能) | [手順](netns-test-procedure.md#tc-prf-005-macsec-の有無による通信性能) | なし（特性評価・限界） | OBJ-PRF-05 | — | — |

機能 5、セキュリティ 16、アテステーション 4、信頼性 6、性能 5、合計 36 件。

## 3. リスク → 試験

| リスク | 優先度 | 試験項目 | 残るリスク |
| --- | --- | --- | --- |
| RISK-01 未認証機器 | 高 | TC-FUN-002、TC-SEC-001 | 商用 Switch での成立は未確認 |
| RISK-02 不正な証明書 | 高 | TC-SEC-004 | 失効は扱わない（RISK-20） |
| RISK-03 なりすまし | 高 | TC-SEC-005 | ポートと端末の結び付けがない（C10） |
| RISK-04 偽サーバー | 中 | TC-SEC-006 | — |
| RISK-05 TLS 版の引き下げ | 中 | TC-SEC-007 | 暗号スイートは 1 つに固定 |
| RISK-06 CAK なしでの MKA 参加 | 高 | TC-SEC-008 | 接続中の鍵の漏洩（RISK-19） |
| RISK-07 盗聴 | 高 | TC-SEC-009 | 相手の暗号化なしを受け入れる（OI-09） |
| RISK-08 改変 | 高 | TC-SEC-010 | ケーブル上・NIC の中の改変は未評価 |
| RISK-09 再送 | 高 | TC-SEC-011 | — |
| RISK-10 退役・未知の SA | 中 | TC-SEC-012 | 要求は派生（OI-07） |
| RISK-11 平文迂回 | 高 | TC-SEC-002 | Switch を通らない経路は対象外 |
| RISK-12 タグ・別種別での迂回 | 高 | TC-SEC-014 | 列挙した形式に限る |
| RISK-13 便乗 | 中 | TC-SEC-015、TC-REL-004 | 2 台目の機器で、使用中の端末の通信が途切れることがある（試験設計書 L-13） |
| RISK-14 切断後の残留 | 高 | TC-FUN-003、TC-SEC-003、TC-REL-004、TC-PRF-002 | Logoff のない停止の後、MKA の失効まで約 6〜7 秒残る（OI-05、同 L-02） |
| RISK-15 障害時の fail-open | 高 | TC-REL-001、TC-REL-003 | Switch は、認証の要求を出すまで RADIUS の停止を検知しない。異常終了ではリースの 10 秒が残る（試験設計書 11 章） |
| RISK-16 RADIUS の偽造 | 中 | TC-SEC-013 | RADIUS の属性の機密性は範囲外 |
| RISK-17 秘密の漏洩 | 高 | なし | 使用中の鍵はメモリーにある。終わった接続の鍵の消去は、自動試験 P2-12 だけで確認。**この体系では試験しない** |
| RISK-18 乗っ取られた正規端末 | 中（限界） | TC-SEC-016 | 対策なし（限界として記録） |
| RISK-19 接続中の CAK の漏洩 | 低（限界） | TC-SEC-008、TC-SEC-015 | 影響は 1 つの接続に限られる。RADIUS 回線の盗聴と共有秘密の漏洩が重なる場合は対策なし |
| RISK-20 失効した証明書 | 中（限界） | なし | 対策なし（OI-08） |
| RISK-21 追跡不能 | 中 | なし | ログの改ざん防止は範囲外。**この体系では試験しない** |
| RISK-22 鍵更新・障害後の不通 | 中 | TC-FUN-004、TC-REL-002、TC-REL-005、TC-REL-006、TC-PRF-003、TC-PRF-004 | 自動で戻らない障害がある（同 L-03）。復帰が約 40 秒かかることがある（同 L-12） |
| RISK-23 Switch の乗っ取り | 中（限界） | なし | 対策なし。Switch は平文と両区間の鍵を持つ |
| RISK-24 暗号スイートの引き下げ | 中 | TC-SEC-009 | 不一致の条件は、自動試験 P3-03・P3-04 だけで確認 |
| RISK-25 起動の構成の変化・偽り | 高 | TC-ATT-001、TC-ATT-004 | 選んだ PCR に現れない変化は検出しない。期待値が正しい構成のものかは、登録する人が保証する |
| RISK-26 TPM・Quote の流用 | 高 | TC-ATT-001、TC-ATT-002 | EK が本物の TPM のものかは確かめない |
| RISK-27 アテステーションの中断 | 中 | TC-ATT-003 | TPM が止まると、端末はほかの処理も止まる |
| RISK-28 アテステーションの省略 | 高 | TC-ATT-004 | — |

## 4. 障害 → 試験

検知の機構と時間は[障害検知マトリクス](test-design.md#103-障害検知マトリクス)。

| 障害 | 試験項目とサブケース | 名前空間 |
| --- | --- | --- |
| FLT-01 端末 A の停止（機体の停止・電源断） | TC-REL-004 E8 | **不可**（プロセスの終了 E1・E2 とリンク断 E4 で分けて模擬） |
| FLT-02 端末 B の停止 | TC-REL-004 E7・E8 | 一部（プロセスの終了だけ） |
| FLT-03 端末プロセスの正常終了（メニュー 0、SIGTERM） | TC-REL-004 E1 | 可 |
| FLT-04 端末プロセスの強制終了（SIGKILL）・停止（SIGSTOP） | TC-REL-004 E2・E3・E7 | 可 |
| FLT-05 端末のアクセスリンク断 | TC-REL-004 E4・E5 | 可（veth） |
| FLT-06 Switch プロセスの正常終了（SIGTERM） | TC-REL-003 S1 | 可 |
| FLT-07 Switch プロセスの強制終了（SIGKILL） | TC-REL-003 S2・S3・S5 | 可 |
| FLT-08 Switch の転送機能だけの停止（br0 の DOWN、中継の破棄） | TC-REL-003 S6 | 可 |
| FLT-09 Switch の認証機能だけの停止（プロセスが固まる） | TC-REL-003 S7 | 可 |
| FLT-10 Switch–RADIUS 間の通信途絶 | TC-REL-001 R2・R4 | 可 |
| FLT-11 RADIUS プロセスの停止 | TC-REL-001 R1・R3・R5、TC-REL-002、TC-PRF-004 F1 | 可 |
| FLT-12 RADIUS の応答の欠落（Accept だけ） | TC-REL-001 R6 | 可 |
| FLT-13 MKA フレームだけの欠落 | TC-REL-005 K1・K2、TC-PRF-004 F4 | 可 |
| FLT-14 MACsec のデータだけの欠落 | TC-REL-005 K4 | 可 |
| FLT-15 認証の EAPOL だけの欠落 | TC-REL-004 E6 | 可 |
| FLT-16 一方向だけの途絶 | TC-REL-005 K5〜K7 | 可 |
| FLT-17 鍵更新中の途絶 | TC-REL-005 K3 | 可 |

## 5. 旧体系との対応

旧 ID（T01〜T11、TC-FUN-006、TC-SEC-017・018、TC-REL-007、TC-CMP-001〜004）と32 件（TC-ATT を足す前）の対応は、[試験設計書 13 章](test-design.md#13-旧体系との対応)にある。過去の結果は旧い ID のまま残し、書き換えない。

### 5.1 自動試験による予備の証拠

2026-12-21、`feature/teap-attestation` をビルドし、名前空間で `tests/netns-lab.sh` を実行した。47 項目（SM 15、P2 12、P3 4、TA 16）がすべて合格（[実施結果](../teap-attestation-results.md)）。TPM は swtpm。**36 件の判定ではない**。36 件との対応と、足りない条件は[試験仕様書 7.2](test-specification.md#72-自動試験の項目との対応)にある。

| 要求 | 予備の証拠 |
| --- | --- |
| REQ-FUN-001・002・005・006 | SM-01〜05、P2-01〜04 |
| REQ-FUN-007 | SM-12 |
| REQ-FUN-008〜010 | P2-06、P2-08 |
| REQ-SEC-001〜003 | SM-08、SM-09、SM-10、P2-08 |
| REQ-SEC-004 | P2-09（別の CA だけ） |
| REQ-SEC-008 | SM-09、P2-05 |
| REQ-SEC-009 | SM-06、SM-07、P3-01〜04 |
| REQ-SEC-010〜012 | SM-13、SM-12、P2-07 |
| REQ-SEC-014 | SM-11、SM-14、SM-15、P2-10 |
| REQ-ATT-001〜006 | TA-01〜16 |
| REQ-SEC-005 | TA-16（認可規則を外したときの最終判定） |
| 予備の証拠がない要求 | REQ-FUN-003・004・011 の網羅、REQ-SEC-006・007・013、REQ-REL-001〜003 |

## 6. 実行結果の記録の形式

実行したら、サブケースごとに 1 行ずつ足す。再試験で初回の FAIL を上書きしない。この版では行がない。

| 実行 ID | 項目 ID・サブケース / 版 | 実行日時（UTC） | 環境 / `VERSION` / Git SHA | 実測の結果 | 判定 | 証跡のパス | 不具合 ID | 制約 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
