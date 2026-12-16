# rd_lab 要求と試験のトレーサビリティ表（`feature/tpm-attestation`）

| 項目 | 内容 |
| --- | --- |
| 版 | 1.1-att（2026-12-15。評価対象の注記を足した。対応は変えていない） |
| 対象 | [システム試験設計書](test-design.md)の要求（REQ）・リスク（RISK）・評価目的（OBJ）と、[システム試験仕様書](test-specification.md)・[性能試験計画書](performance-plan.md)のケース（TC） |
| 結果の状態 | この体系のケースはどれも実行していない（NOT_RUN）。「既存の実行」の列は、既存の T01〜T13 を ENV-Q で実行した結果（[既存の検査結果](../test-results.md)）で、この体系のケースの判定ではない。条件・反復数・判定の語が違うので、部分的な証拠としてだけ扱う |
| 既存の実行の区別 | 「ブランチ」= このブランチの配布物（`VERSION` = `0.3.0-att-dummy`、2026-12-12）での実行（T01〜T04、T12、T13）。「基準」= `baseline-v0.2.x` の配布物での実行（T05〜T11 など）。基準の結果は、認証方式が違うので、このブランチの証拠として数えない。「ブランチ」の実行は main を取り込む前の製品コード（`31873b8`）によるもの。取り込み後のコードでの T01〜T13 の再実行の結果は[リファクタリング報告書 12 章](../refactoring-report.md#12-featuretpm-attestation-への取り込みとアテステーションのコードの整理)にある（同じ判定かどうかの比較で、この体系のケースの判定ではない） |

## 1. 要求 → 試験

| 要求 ID | 根拠 | リスク | 評価 ID | ケース | 既存の実行（ENV-Q、部分的な証拠） | この体系での結果 | 未評価の範囲 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| REQ-FUN-001 | BD 13.1・13.2 | — | OBJ-FUN-01 | TC-FUN-001、TC-FUN-005、TC-ATT-001、TC-PRF-001 | ブランチ: T02 合格（EAP-TEAP）、T12-1 合格 | NOT_RUN | 両端同時の接続、ENV-L・ENV-C |
| REQ-FUN-002 | BD 4・6.3・7 | RISK-01 | OBJ-FUN-02 | TC-FUN-002、TC-FUN-001 | ブランチ: T01 合格 | NOT_RUN | 両端同時の接続（O3）、ENV-L・ENV-C |
| REQ-FUN-003 | BD 4、`port.nft` | RISK-01 | OBJ-FUN-02 | TC-FUN-002、TC-SEC-001、TC-SEC-014 | ブランチ: T01 合格（未認可ポートでの認証。TEAP で往復が増えても完了） | NOT_RUN | 認証用 EAPOL を相手端末へ転送しないこと（TC-SEC-014 の F6） |
| REQ-FUN-004 | BD 5.1・7 | RISK-02〜04、23 | OBJ-SEC-02、OBJ-ATT-01 | TC-SEC-004〜007、TC-FUN-005、TC-ATT-002、TC-ATT-006 | ブランチ: T04 合格（MKA 0 件）、T12-2〜4 合格（MKPDU 送信 0） | NOT_RUN | タイムアウトの経路の状態遷移、方式の省略 |
| REQ-FUN-005 | BD 4・6.1 | — | OBJ-FUN-01 | TC-FUN-001 | ブランチ: T02 合格 | NOT_RUN | ENV-L・ENV-C |
| REQ-FUN-006 | BD 1・6.1 | — | OBJ-FUN-01 | TC-FUN-001、TC-REL-007 | ブランチ: T02 合格 | NOT_RUN | 長時間（TC-REL-007） |
| REQ-FUN-007 | BD 9、DD 4.3 | RISK-22 | OBJ-FUN-04 | TC-FUN-004、TC-REL-006、TC-PRF-003 | 基準: T11 合格（1 回）。ブランチ: なし | NOT_RUN | このブランチの配布物での全体 |
| REQ-FUN-008 | BD 5.1・6.3 | RISK-14 | OBJ-FUN-03 | TC-FUN-003、TC-FUN-005 | ブランチ: T03 合格 | NOT_RUN | 各状態からの切断 |
| REQ-FUN-009 | BD 6.3 | RISK-14 | OBJ-FUN-03 | TC-FUN-003、TC-PRF-002 | ブランチ: T03 合格 | NOT_RUN | 解除の時間の分布 |
| REQ-FUN-010 | BD 6.1・6.3 | RISK-22 | OBJ-FUN-03 | TC-FUN-003、TC-REL-003、TC-REL-004 | ブランチ: T03 合格 | NOT_RUN | 異常終了・リンク断・Switch の再起動の後 |
| REQ-FUN-011 | BD 5.1・6.2 | — | OBJ-FUN-05 | TC-FUN-005 | ブランチ: T02・T03 で状態表示を観測に使った（遷移の網羅はない） | NOT_RUN | 状態×イベントの表の全セル |
| REQ-FUN-012 | BD 3.2・7、runtime.md | RISK-15、31 | OBJ-FUN-06 | TC-FUN-006 | なし | NOT_RUN | 全体（登録・計測値の検査を含む） |
| REQ-SEC-001 | BD 4・6.1 | RISK-01 | OBJ-SEC-01 | TC-SEC-001、TC-SEC-014、TC-REL-003、TC-REL-006 | ブランチ: T01 合格（MACsec・平文） | NOT_RUN | MKA の注入、タグ付き・別種別、Switch の再起動の直後 |
| REQ-SEC-002 | BD 4 | RISK-11 | OBJ-SEC-01 | TC-SEC-002、TC-SEC-014、TC-SEC-015、TC-REL-004 | ブランチ: T02 (3) 合格。基準: T05 (5) 合格 | NOT_RUN | タグ付きの平文、便乗、異常終了の後 |
| REQ-SEC-003 | BD 6.3 | RISK-14 | OBJ-SEC-01 | TC-SEC-003、TC-PRF-002 | ブランチ: T03 合格 | NOT_RUN | 解除までの残留の時間（D-LEAK） |
| REQ-SEC-004 | BD 7・13.2 | RISK-02 | OBJ-SEC-02 | TC-SEC-004 | ブランチ: T04 C1・C2 合格（TEAP の外側 TLS で拒否） | NOT_RUN | 期限前（C7）、期間の境界（C9） |
| REQ-SEC-005 | BD 13.3、`verifier.c` | RISK-03 | OBJ-SEC-02 | TC-SEC-005 | ブランチ: T04 C3・C6 合格（Verifier の `authz` で拒否） | NOT_RUN | 別のポートでの正規の資格情報（C10、限界） |
| REQ-SEC-006 | `auth.conf` | RISK-04 | OBJ-SEC-02 | TC-SEC-006 | ブランチ: T04 C4・C5 合格 | NOT_RUN | 期限切れのサーバー証明書（C8） |
| REQ-SEC-007 | BD 13.2、`auth.conf`、`mods-enabled/eap` | RISK-05、30 | OBJ-SEC-02 | TC-SEC-007、TC-CMP-003 | なし | NOT_RUN | 全体。1.2 の受容は OI-18 |
| REQ-SEC-008 | BD 9 | RISK-06 | OBJ-SEC-03 | TC-SEC-008、TC-SEC-015 | 基準: T05 合格。ブランチ: なし | NOT_RUN | このブランチの配布物での全体 |
| REQ-SEC-009 | `kay.conf` | RISK-07 | OBJ-SEC-04 | TC-SEC-009、TC-REL-005、TC-CMP-003 | ブランチ: T02 合格（回線上のマーカー 0 件）。基準: T08 合格 | NOT_RUN | このブランチの暗号スイートの確認（T08 相当）、B→A |
| REQ-SEC-010 | `kay.conf` | RISK-08 | OBJ-SEC-04 | TC-SEC-010、TC-SEC-015 | 基準: T09 合格。ブランチ: なし | NOT_RUN | このブランチの配布物、ケーブル上・NIC の中での改変 |
| REQ-SEC-011 | `kay.conf` | RISK-09 | OBJ-SEC-04 | TC-SEC-011 | 基準: T10 合格。ブランチ: なし | NOT_RUN | このブランチの配布物、SA をまたぐ再提示 |
| REQ-SEC-012 | 派生（OI-07） | RISK-10 | OBJ-SEC-04 | TC-SEC-012、TC-REL-005 | なし | NOT_RUN | 全体 |
| REQ-SEC-013 | `clients.conf` | RISK-16 | OBJ-SEC-06 | TC-SEC-013、TC-CMP-003 | なし | NOT_RUN | 全体 |
| REQ-SEC-014 | BD 7・10 | RISK-15 | OBJ-REL-01、OBJ-REL-03 | TC-REL-001、TC-REL-003、TC-FUN-006 | 基準: T06 合格、netns の Switch の SIGKILL 合格。ブランチ: なし | NOT_RUN | このブランチの配布物、正常停止、再起動、認証・アテステーションの途中の停止 |
| REQ-SEC-015 | BD 5.4、DD 7 | RISK-17 | OBJ-SEC-07 | TC-SEC-017、TC-FUN-006 | ブランチ: 証跡の走査で一致 0 件（EAP の鍵素材と SAK の値はどのログにもない） | NOT_RUN | 権限の誤った秘密ファイルの拒否、配布物の走査、鍵素材の属性名の検索 |
| REQ-SEC-016 | BD 5.3・13.5、DD 3.3 | RISK-21 | OBJ-SEC-08 | TC-SEC-018 | ブランチ: T04・T12 の判定に事象ログを使った（追跡できること自体の判定はない） | NOT_RUN | 全体 |
| REQ-REL-001 | BD 7 | RISK-15 | OBJ-REL-01 | TC-REL-001 | 基準: T06 R1・R2 合格。ブランチ: なし | NOT_RUN | このブランチの配布物、認証の途中（R3）、nonce の後（R4） |
| REQ-REL-002 | BD 7 | RISK-22 | OBJ-REL-01 | TC-REL-001 | 基準: T06 R1・R2 合格（300 秒）。ブランチ: なし | NOT_RUN | このブランチの配布物、ENV-C の再認証の設定での結果 |
| REQ-REL-003 | TS（復帰） | RISK-22 | OBJ-REL-02 | TC-REL-002、TC-PRF-004 | 基準: T06 リトライ込みで合格（初回接続は失敗）。ブランチ: なし | NOT_RUN | このブランチの配布物、初回の失敗の頻度と原因（OI-04） |
| REQ-CMP-001 | BD 10 | RISK-01、11 | OBJ-CMP-01 | TC-CMP-001 | なし（構成 A は未実施） | NOT_RUN（BLOCKED の見込み） | 全体（BLOCKED の見込み: OI-02） |
| REQ-CMP-002 | BD 2・9 | — | OBJ-CMP-02 | TC-CMP-002 | VM への配布物の配置での起動（物理 PC ではない） | NOT_RUN（BLOCKED の見込み） | 物理 PC と NIC（BLOCKED の見込み: OI-03） |
| REQ-ATT-001 | BD 13.1・13.3 | RISK-24 | OBJ-ATT-01、02 | TC-ATT-001、TC-ATT-003 | ブランチ: T12-1 合格（1 回） | NOT_RUN | nonce の接続ごとの新しさ（反復） |
| REQ-ATT-002 | BD 13.1・13.4 | — | OBJ-ATT-01 | TC-ATT-001 | ブランチ: T12-1 合格 | NOT_RUN | — |
| REQ-ATT-003 | BD 13.3、`verifier.c` | RISK-24、25 | OBJ-ATT-01、02 | TC-ATT-001〜004 | ブランチ: T12-1〜4 合格（OK、期待値不一致、nonce 不一致、応答なし） | NOT_RUN | 他端末の計測値、session 不一致、形式、期限の境界 |
| REQ-ATT-004 | BD 13.1・13.6 | RISK-23 | OBJ-ATT-01、04 | TC-ATT-002、TC-ATT-006、TC-REL-001 | ブランチ: T12-2〜4 合格（ポート A は一度も開かない） | NOT_RUN | 方式の省略、RADIUS の再起動の途中 |
| REQ-ATT-005 | `verifier.c`、TS T04 | RISK-03 | OBJ-ATT-06 | TC-ATT-008、TC-SEC-005 | ブランチ: T04 C3・C6 合格（`authz` で拒否しアテステーションを行わない） | NOT_RUN | nonce が発行されないことの明示の確認 |
| REQ-ATT-006 | BD 13.3、`rlm_rd_attest.c` | RISK-28 | OBJ-ATT-05 | TC-ATT-007 | なし（経路を通っていない。BD 13.6） | NOT_RUN | 全体（W-17） |
| REQ-ATT-007 | 派生（OI-19） | RISK-27 | OBJ-ATT-02 | TC-ATT-005 | なし | NOT_RUN | 全体 |
| REQ-ATT-008 | `mods-enabled/eap`、`rlm_rd_attest.c` | RISK-23 | OBJ-ATT-04 | TC-ATT-006、TC-CMP-003 | なし（T12-4 の応答なしは REQ-ATT-004 の証拠） | NOT_RUN | 全体 |
| REQ-ATT-009 | 派生（OI-20） | RISK-26 | OBJ-ATT-03 | TC-ATT-004 | なし | NOT_RUN | 全体 |
| REQ-ATT-010 | BD 13.3・13.5 | RISK-21 | OBJ-ATT-06 | TC-ATT-008、TC-ATT-001、TC-SEC-018 | ブランチ: T12 で試行 ID（応答なしは nonce の先頭）で対応付けた。T13 の 20 試行すべてで試行 ID が一致 | NOT_RUN | 突き合わせの判定（全接続） |
| REQ-ATT-011 | BD 13.5 | — | OBJ-PRF-07 | TC-PRF-006、TC-PRF-001 | ブランチ: T13 で記録（各構成 20 回） | NOT_RUN | 反復数、差の信頼区間、構成の交互の実施 |

### 1.1 網羅と実行の集計

| 指標 | 分子 / 分母 | 値 |
| --- | --- | --- |
| 要求網羅率（ケースに対応づいた適用要求の数 / 適用要求の総数） | 44 / 44 | 100% |
| この体系のケースの実行率（実行したケース / 全ケース 49。試験仕様書 43、性能 6） | 0 / 49 | 0% |
| このブランチの配布物の既存の実行による部分的な証拠がある要求 / 適用要求 | 26 / 44 | 59% |
| 基準構成の配布物の実行だけがある要求（このブランチの証拠ではない） | 8 / 44 | REQ-FUN-007、REQ-SEC-008、REQ-SEC-010、REQ-SEC-011、REQ-SEC-014、REQ-REL-001、REQ-REL-002、REQ-REL-003 |
| 既存の実行による証拠がない要求 | 10 / 44 | REQ-FUN-012、REQ-SEC-007、REQ-SEC-012、REQ-SEC-013、REQ-CMP-001、REQ-CMP-002、REQ-ATT-006、REQ-ATT-007、REQ-ATT-008、REQ-ATT-009 |

要求網羅率 100% は、どの要求にもケースが対応づいていることを示すだけで、要求が満たされていることも、リスクがないことも意味しない。1 つの要求に複数のケースがあるとき、要求の充足は、対応する全ケースの結果が出るまで判断しない。

## 2. 試験 → 要求（逆方向）

| ケース | 要求 | 評価 ID | リスク | 既存との対応 |
| --- | --- | --- | --- | --- |
| TC-FUN-001 | REQ-FUN-001・002・004・005・006 | OBJ-FUN-01 | — | T02（ブランチ） |
| TC-FUN-002 | REQ-FUN-002・003 | OBJ-FUN-02 | RISK-01 | T01 |
| TC-FUN-003 | REQ-FUN-008・009・010 | OBJ-FUN-03 | RISK-14 | T03 |
| TC-FUN-004 | REQ-FUN-007 | OBJ-FUN-04 | RISK-22 | T11 |
| TC-FUN-005 | REQ-FUN-011・001・004・008 | OBJ-FUN-05 | — | 新規 |
| TC-FUN-006 | REQ-FUN-012、REQ-SEC-014・015 | OBJ-FUN-06 | RISK-15、17、31 | 新規 |
| TC-SEC-001 | REQ-SEC-001、REQ-FUN-003 | OBJ-SEC-01 | RISK-01 | T01 |
| TC-SEC-002 | REQ-SEC-002 | OBJ-SEC-01 | RISK-11 | T02 (3) |
| TC-SEC-003 | REQ-SEC-003 | OBJ-SEC-01 | RISK-14 | T03 |
| TC-SEC-004 | REQ-SEC-004、REQ-FUN-004 | OBJ-SEC-02 | RISK-02 | T04 C1・C2 |
| TC-SEC-005 | REQ-SEC-005 | OBJ-SEC-02 | RISK-03 | T04 C3・C6 |
| TC-SEC-006 | REQ-SEC-006 | OBJ-SEC-02 | RISK-04 | T04 C4・C5 |
| TC-SEC-007 | REQ-SEC-007 | OBJ-SEC-02 | RISK-05、30 | 新規 |
| TC-SEC-008 | REQ-SEC-008 | OBJ-SEC-03 | RISK-06 | T05 |
| TC-SEC-009 | REQ-SEC-009 | OBJ-SEC-04 | RISK-07 | T08、T02 |
| TC-SEC-010 | REQ-SEC-010 | OBJ-SEC-04 | RISK-08 | T09 |
| TC-SEC-011 | REQ-SEC-011 | OBJ-SEC-04 | RISK-09 | T10 |
| TC-SEC-012 | REQ-SEC-012、REQ-FUN-007 | OBJ-SEC-04 | RISK-10 | 新規 |
| TC-SEC-013 | REQ-SEC-013 | OBJ-SEC-06 | RISK-16 | 新規 |
| TC-SEC-014 | REQ-SEC-001・002 | OBJ-SEC-05 | RISK-12 | 新規 |
| TC-SEC-015 | REQ-SEC-002・008・010（限界の観測を含む） | OBJ-SEC-05 | RISK-13、19 | 新規 |
| TC-SEC-016 | なし（限界） | OBJ-SEC-09 | RISK-18、29 | T07（基準） |
| TC-SEC-017 | REQ-SEC-015 | OBJ-SEC-07 | RISK-17 | 走査（既存）＋新規（鍵素材の属性名の検索） |
| TC-SEC-018 | REQ-SEC-016、REQ-ATT-010 | OBJ-SEC-08 | RISK-21 | 新規 |
| TC-REL-001 | REQ-REL-001・002、REQ-SEC-014、REQ-ATT-004 | OBJ-REL-01 | RISK-15、31 | T06 R1・R2（基準）＋R3・R4 |
| TC-REL-002 | REQ-REL-003 | OBJ-REL-02 | RISK-22 | T06 (5) |
| TC-REL-003 | REQ-SEC-014・001、REQ-FUN-010 | OBJ-REL-03 | RISK-15 | netns の SIGKILL＋新規 |
| TC-REL-004 | REQ-SEC-002、REQ-FUN-010（観測が主） | OBJ-REL-04 | RISK-13、14 | 新規 |
| TC-REL-005 | REQ-SEC-009・012（観測が主） | OBJ-REL-05 | RISK-22 | 新規 |
| TC-REL-006 | REQ-SEC-001、REQ-FUN-007（観測が主） | OBJ-REL-06 | RISK-22 | 新規 |
| TC-REL-007 | REQ-FUN-006・007（観測） | OBJ-REL-07 | RISK-22 | 新規 |
| TC-CMP-001 | REQ-CMP-001 | OBJ-CMP-01 | RISK-01、11 | BD 10 |
| TC-CMP-002 | REQ-CMP-002 | OBJ-CMP-02 | — | 新規 |
| TC-CMP-003 | REQ-SEC-007・009・013、REQ-ATT-008 | OBJ-CMP-03 | RISK-05、07、16、30 | 新規 |
| TC-CMP-004 | なし（候補） | OBJ-CMP-04 | — | 新規 |
| TC-PRF-001 | （G-06） | OBJ-PRF-01 | — | 新規 |
| TC-PRF-002 | （G-06）、REQ-SEC-003 の観点 | OBJ-PRF-02 | RISK-14 | 新規 |
| TC-PRF-003 | （G-06）、REQ-FUN-007 | OBJ-PRF-03 | RISK-22 | T11 の一部 |
| TC-PRF-004 | （G-06）、REQ-REL-003 | OBJ-PRF-04 | RISK-22 | T06 の復帰時間の一部 |
| TC-PRF-005 | （G-06） | OBJ-PRF-05 | — | 新規 |
| TC-PRF-006 | （G-06）、REQ-ATT-011 | OBJ-PRF-07 | — | T13（ブランチ） |
| TC-ATT-001 | REQ-ATT-001・002・003・010 | OBJ-ATT-01 | RISK-23 | T12-1（ブランチ） |
| TC-ATT-002 | REQ-ATT-003・004、REQ-FUN-004 | OBJ-ATT-01 | RISK-23、25 | T12-2〜4（ブランチ）＋新規 |
| TC-ATT-003 | REQ-ATT-001・003・007 | OBJ-ATT-02 | RISK-24 | 新規 |
| TC-ATT-004 | REQ-ATT-009・004 | OBJ-ATT-03 | RISK-26 | 新規 |
| TC-ATT-005 | REQ-ATT-007・004 | OBJ-ATT-02 | RISK-27 | 新規 |
| TC-ATT-006 | REQ-ATT-008・004、REQ-FUN-004 | OBJ-ATT-04 | RISK-23 | 新規 |
| TC-ATT-007 | REQ-ATT-006 | OBJ-ATT-05 | RISK-28 | 新規 |
| TC-ATT-008 | REQ-ATT-005・010、REQ-SEC-016 | OBJ-ATT-06 | RISK-21 | T04 C3・C6、T12（ブランチ） |

ケースの数は、TC-FUN 6、TC-SEC 18、TC-REL 7、TC-CMP 4、TC-ATT 8（以上が試験仕様書の 43 件）、TC-PRF 6（性能試験計画書）。要求に対応しないケース（TC-SEC-016、TC-CMP-004、TC-PRF-001・005）は、限界の記録・特性評価・候補として、評価目的とリスクに対応づけている。「既存との対応」の「ブランチ」「基準」は、1 章の既存の実行の区別と同じ。

## 3. リスク → 試験

| リスク | 優先度 | ケース | 残留リスク |
| --- | --- | --- | --- |
| RISK-01 未認証機器 | 高 | TC-SEC-001、TC-FUN-002、TC-CMP-001 | ENV-C での成立は未確認 |
| RISK-02 不正な証明書 | 高 | TC-SEC-004 | 失効は扱わない（RISK-20） |
| RISK-03 なりすまし | 高 | TC-SEC-005 | ポートと端末の結び付けがない（C10） |
| RISK-04 偽サーバー | 中 | TC-SEC-006 | — |
| RISK-05 TLS 版の引き下げ | 中 | TC-SEC-007、TC-CMP-003 | 外側 TLS（1.2）の暗号スイートは固定していない（OI-15） |
| RISK-06 CAK なしでの MKA 参加 | 高 | TC-SEC-008、TC-SEC-015 | CAK の漏洩（RISK-19） |
| RISK-07 盗聴 | 高 | TC-SEC-009 | 相手の暗号化なしを受け入れる（OI-09） |
| RISK-08 改変 | 高 | TC-SEC-010 | ケーブル上・NIC の中の改変は未評価 |
| RISK-09 再送 | 高 | TC-SEC-011 | — |
| RISK-10 退役・未知の SA | 中 | TC-SEC-012 | 要求は派生（OI-07） |
| RISK-11 平文迂回 | 高 | TC-SEC-002 | Switch を通らない経路は対象外 |
| RISK-12 タグ・別種別での迂回 | 高 | TC-SEC-014 | 列挙した形式に限る |
| RISK-13 便乗 | 中 | TC-SEC-015、TC-REL-004 | ポート単位の認可のため、MKA・MACsec は転送される（OI-16） |
| RISK-14 切断後の残留 | 高 | TC-SEC-003、TC-FUN-003、TC-PRF-002、TC-REL-004 | Logoff のない停止の後の認可（OI-05） |
| RISK-15 障害時の fail-open | 高 | TC-REL-001、TC-REL-003、TC-FUN-006 | — |
| RISK-16 RADIUS の偽造 | 中 | TC-SEC-013 | RADIUS の属性の機密性は範囲外 |
| RISK-17 秘密の漏洩 | 高 | TC-SEC-017 | メモリ上の消去は範囲外 |
| RISK-18 乗っ取られた正規端末 | 中（限界） | TC-SEC-016 | ダミーのアテステーションでは検出しない（限界として記録） |
| RISK-19 CAK の漏洩 | 中（限界） | TC-SEC-015、TC-SEC-008 | 対策なし |
| RISK-20 失効した証明書 | 中（限界） | なし（機能なし） | 対策なし（OI-08） |
| RISK-21 追跡不能 | 中 | TC-SEC-018 | ログの改ざん防止は範囲外 |
| RISK-22 鍵更新・障害後の不通 | 中 | TC-FUN-004、TC-REL-002・004〜007、TC-PRF-003・004 | 復旧の要求がない（OI-05・06・14） |
| RISK-23 アテステーションの省略 | 高 | TC-ATT-002、TC-ATT-006 | Result・Crypto-Binding の偽造は扱わない（OSS の TEAP の範囲） |
| RISK-24 証拠の再提示 | 中 | TC-ATT-003 | トンネルの外からの再提示は TLS に依存（TC-CMP-003） |
| RISK-25 別端末の計測値 | 中 | TC-ATT-002 | 計測値は設定値なので、端末が正しい値を知れば通る（RISK-29） |
| RISK-26 形式の誤った証拠 | 中 | TC-ATT-004 | 網羅的な入力は単体試験の候補（W-18） |
| RISK-27 古い判定の流用 | 中 | TC-ATT-005 | 同じ MAC の 2 台の同時接続は近似（OI-19） |
| RISK-28 NG 後の Accept | 中 | TC-ATT-007 | 試験用の構成が作れなければ BLOCKED（W-17） |
| RISK-29 乗っ取られた端末のダミー証拠 | 中（限界） | TC-SEC-016 | 対策なし（ダミー。OI-21） |
| RISK-30 外側 TLS 1.2 | 中 | TC-SEC-007、TC-CMP-003 | 受容の判断が未定（OI-18） |
| RISK-31 Verifier の障害時の fail-open | 中 | TC-FUN-006、TC-REL-001 | Verifier の内部の異常（メモリ不足など）は作らない |

## 4. 実行結果の記録の形式

実行したら、次の表に 1 行ずつ足す（規約 12.3）。この版では行がない。

| 実行 ID | ケース ID / 版 | 実行日時（UTC） | 環境 / 配布物の `VERSION` / Git SHA | 実測の結果 | 判定 | 証拠のパス | 不具合 ID | 制約 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
