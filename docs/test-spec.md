# 旧テスト仕様書（T01〜T11）の案内

**この文書は置き換えられた。** いまの試験は [docs/testing/](testing/test-design.md) の 32 件で、ここには手順も判定基準も置かない（二重管理を避けるため）。過去の[検査結果](test-results.md)と[リファクタリング報告書](refactoring-report.md)が旧い ID（T01〜T11）を使っているので、対応だけを残す。

| 見たいもの | 場所 |
| --- | --- |
| いまの試験項目と合格基準 | [試験仕様書](testing/test-specification.md) |
| いまの手順（コマンド） | [試験実施手順書](testing/netns-test-procedure.md) |
| 旧いテスト仕様書の全文（過去の結果を読むとき） | `git show a35b931:docs/test-spec.md` |

旧い結果は、旧い条件と判定の記録である。新しい ID の結果として扱わない。

## 旧 ID と新しい項目の対応

| 旧 ID | 旧い名前 | 新しい項目 |
| --- | --- | --- |
| T01 | 未認可ポートの遮断 | TC-SEC-001、TC-FUN-002 |
| T02 | 認証後の MACsec 保護通信 | TC-FUN-001、TC-SEC-002、TC-SEC-009 |
| T03 | 切断時の遮断 | TC-FUN-003、TC-SEC-003 |
| T04 | 証明書の変種 | TC-SEC-004、TC-SEC-005、TC-SEC-006 |
| T05 | MKA の鍵の不一致 | TC-SEC-008 |
| T06 | RADIUS の停止 | TC-REL-001、TC-REL-002 |
| T07 | 端末のソフトウェア状態の変化 | TC-SEC-016 |
| T08 | 暗号スイートと回線上の暗号化 | TC-SEC-009 |
| T09 | 改変フレーム | TC-SEC-010 |
| T10 | 再提示フレーム | TC-SEC-011 |
| T11 | 接続中の SAK の世代交代 | TC-FUN-004、TC-PRF-003 |

旧体系の全 52 件との対応は、[試験設計書 13 章](testing/test-design.md#13-旧体系との対応)にある。

以下の見出しは、過去の結果からのリンクのために残している。

## 試験前の確認

[手順書 2 章・3 章](testing/netns-test-procedure.md#2-環境の作成)に移した。

## 判定の規則

[試験仕様書 2.3](testing/test-specification.md#23-判定)に移した。旧い語の対応: 合格 = PASS、不合格 = FAIL、観測不足 = INCONCLUSIVE、未実施 = NOT_RUN、構成不成立 = BLOCKED、記録・観測 = CHARACTERIZED。

## 観点別の確認方法と合格基準

各項目の「観測点」「観測内容」「合格基準」に分けた（[試験仕様書](testing/test-specification.md)）。

## 試験用の資格情報の変種

[試験仕様書 2.6](testing/test-specification.md#26-資格情報の変種)に移した。C1〜C6・K1・K2 の名前は変えていない。

## 端末状態の変化（固定 ID）

[試験仕様書 2.5](testing/test-specification.md#25-端末状態の変化の固定-id)に移した。ST-00〜ST-06 の意味は変えていない。

### T08〜T11 の MACsec の追加検査

TC-SEC-009・010・011 と TC-FUN-004 の[手順](testing/netns-test-procedure.md#5-セキュリティtc-sec)に移した。

## 結果の記録

[試験仕様書 2.4](testing/test-specification.md#24-証跡と秘密)と[トレーサビリティ表 6 章](testing/traceability.md#6-実行結果の記録の形式)に移した。
