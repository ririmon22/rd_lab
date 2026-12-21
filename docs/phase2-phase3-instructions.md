# rd_lab：Phase 2・Phase 3 実装指示書

## 1. 目的・作業ブランチ

既存の `feature/switch-terminated-macsec` ブランチを取得し、Phase 1 の実装を維持して、Phase 2（EAP 由来の MKA 鍵管理）、Phase 3（GCM-AES-256）を順番に実装・検証する。

対象リポジトリ: ririmon22/rd_lab

- `main` および既存 baseline タグは変更しない。main へのマージは行わない。
- 既存の `docs/switch-terminated-macsec-instructions.md` は Phase 1 の指示として残す。本書は Phase 2 以降における鍵管理・暗号スイートの要求について優先する。
- 既存の作業を失わないように、作業前に git status、リモートとの差分、HEAD のコミットIDを確認する。
- Phase 1 の検証・修正、Phase 2、Phase 3 を別々のコミットにする。各段階で試験結果と未検証事項を残す。
- 完了後に同じ feature ブランチへ push する。既存の Draft PR がなければ main を base とする Draft PR を作成する。PR 作成権限がない場合は比較URLを報告する。

## 2. 固定する構成・制約

| 項目 | 要求 |
| --- | --- |
| OS | Ubuntu 24.04 LTS |
| wpa_supplicant | 2.12 |
| hostapd | 2.12（ユーザー承認済み。2.12.1 へ戻さない） |
| FreeRADIUS | 3.2.11 |
| EAP | EAP-TLS 1.3 のみ |
| 終端 | 端末A－Switch、端末B－Switch の独立したリンク |
| MACsec データ処理 | Linux カーネル、オフロードなし |
| MKA | 既存 OSS の KaY を使用。独自 MKA・独自 KDF を実装しない |
| 実行方式 | 現行の役割別 C 実行ファイル、同一プロセス内 OSS 呼び出しを維持 |
| 対象外 | TEAP、Attestation、商用機の適合保証、Windows/WSL 専用の実装変更 |

固定版で実現できない仕様がある場合は、根拠となる上流コードと制約、対応案を提示する。未承認の OSS バージョン変更、独自方式への置き換え、セキュリティ要件の緩和は行わない。

## 3. Phase 1 の完了確認（Phase 2 着手前）

- 現在のスイッチ終端実装をレビューし、Ubuntu 24.04 で配布物を再ビルドする。
- 既存の `tests/netns-lab.sh` の ST-01〜ST-15 を実行し、各結果を記録する。
- ポートごとの独立した MKA/SA、Switch が Key Server、MACsec 仮想 NIC だけのブリッジ転送、平文迂回防止、fail-closed、異常終了時のリース遮断を確認する。
- 未認可ポート、認可済み・MKA 未確立、SA 無効、リンク断でデータ転送が成立しないことを確認する。
- 問題があれば修正してから進む。重大な不合格・観測不足が残る場合、後続の本実装に進む前に理由と残課題を報告する。
- Phase 1 実行結果を保存し、後の回帰試験の比較基準とする。旧端末間 MACsec の試験結果を流用しない。

## 4. Phase 2：事前共有 CAK/CKN の廃止

### 4.1 目標と認証・鍵管理の処理順

端末A－Switch、端末B－Switch が、それぞれ独立した EAP-TLS 認証セッションから得る MSK を使用して、標準 IEEE 802.1X の方式で CAK/CKN を導出する。CAK を事前配布しない。

1. Supplicant と EAP サーバー（FreeRADIUS）が EAP-TLS 1.3 で相互認証する。
2. RFC 9190 に従って EAP 鍵素材・EAP Session-Id を取得する。
3. FreeRADIUS が認証・認可に成功した場合に限り、標準の AAA 鍵配送により対応する鍵素材を NAS（Switch）へ渡す。
4. Supplicant と Switch が、同一 EAP セッション、対向のアドレス等、採用する IEEE 802.1X の規定に従って CAK/CKN を導出する。
5. 当該リンクの KaY が MKA を実行し、Switch を Key Server として優先し、SAK を生成・配布する。
6. EAP 成功・認可・MKA の保護状態・送受信 SA・リンク状態が成立している場合のみ、当該ポートのデータ転送を許可する。

MSK、EMSK、CAK、CKN、ICK、KEK、SAK の役割・導出元・寿命・保有主体を混同しない。EMSK を NAS に配送しない。EAP Session-Id を TLS の legacy_session_id、RADIUS State、Acct-Session-Id と同一視しない。

### 4.2 既存 OSS の調査・実装

- RFC 9190（EAP-TLS 1.3）、RFC 5247（EAP 鍵管理）、IEEE 802.1X および関連 RADIUS 属性の仕様を参照する。
- wpa_supplicant 2.12 の EAPOL 鍵取得・Session-Id 取得・KaY actor 生成、hostapd 2.12 の RADIUS Access-Accept 処理・MSK 取得・Session-Id 取得・KaY actor 生成を、実際の採用版ソースで追跡する。
- MS-MPPE-Send-Key / MS-MPPE-Recv-Key / EAP-Key-Name と内部 MSK・EAP Session-Id の対応、長さ・連結順・認証済み応答との結合を確認する。属性が存在することを推測で前提としない。
- FreeRADIUS 3.2.11 の EAP-TLS 1.3 処理が必要な属性を正しく出力できることを確認する。設定・既存機能による対応を優先する。
- 確認対象の候補は upstream の `wpa_supplicant/wpas_kay.c`、`src/ap/wpa_auth_kay.c`、`src/ap/ieee802_1x.c`、`src/eapol_supp/`、`src/pae/`、RADIUS クライアント処理と FreeRADIUS の EAP/TLS モジュール。実際の関数名と呼び出し経路は採用版で確定する。
- 現行では wired 認証用インスタンスと macsec_linux KaY 用インスタンスが分かれている。既存 KaY actor 生成を利用できる構成を優先して検討する。インスタンスを分ける必要がある場合は、認証済みセッションの鍵素材をメモリ内で安全に受け渡す最小限の接続処理だけを実装する。
- 鍵素材・対向 MAC・ポート・EAP セッション・認証状態を対応付け、古いセッション、他ポート、別端末の鍵素材を流用しない。
- 必要な標準属性がない、長さが不正、認証が成立しない、KDF または KaY 起動に失敗した場合は fail-closed とする。独自のセッションID、独自 KDF、独自鍵配送、PSK フォールバックは禁止する。

### 4.3 自作側の変更

- `src/supplicant/main.c`、認証・KaY テンプレート、`src/switch/main.c`、Switch の認証・KaY テンプレート、必要な FreeRADIUS 設定を更新する。
- `scripts/pki.sh` から CAK/CKN 生成・事前配布を削除する。証明書発行と NAS－RADIUS の共有秘密は維持する。
- `mka_bundle`、`mka.cak`、`mka.ckn` など旧方式固有の配備・設定・読み込み処理を削除する。MKA 用 PSK 設定を配布物に残さない。
- 接続・状態確認・切断・再接続の既存メニューを維持する。
- 新規認証、再認証、切断、リンク断、認可取り消し、MKA/SA 異常時のライフサイクルを明示する。旧認証の鍵と許可が残らないようにする。
- 認証セッションの更新による CAK/CKN 更新と、同一 MKA セッション内での SAK 世代交代を区別する。
- 鍵素材は必要最小限・メモリ内に限定する。ログ、標準出力、設定テンプレート、コマンドライン、環境変数、永続ファイル、Git、試験証跡に秘密値を出さない。不要なコピーを避け、失敗・切断・終了時に消去する。

### 4.4 Phase 2 合格条件

- CAK/CKN ファイルを生成・配布しない新規環境で、両リンクが EAP-TLS 1.3 → MKA → SA 有効 → 双方向疎通となる。
- 片側だけ認証した場合、そのリンクが独立して MKA を確立できるが、未認可側への転送はできない。
- 認証失敗、必要な鍵素材の欠落・不正・セッション不一致時に、データ転送を許可しない。
- 再認証で新しい認証セッションに基づく鍵に移行する。旧セッションの鍵で通信できないことを確認する。
- Phase 1 の正常系・異常系を回帰確認する。
- 鍵本体を表示せず、セッション・MKA actor・SCI/SA/鍵識別子、実通信、キー管理処理の確認によって証跡を残す。
- この段階では MACsec データ暗号スイートを GCM-AES-128 のまま維持し、Phase 2 単独の動作を確認してコミットする。

## 5. Phase 3：GCM-AES-256

### 5.1 実装要求

- Phase 2 の成立後に、MACsec のデータ暗号スイートを GCM-AES-256 に変更する。
- 端末 A/B、Switch ポート A/B の全4終端で同一スイートを使用する。
- wpa_supplicant 2.12、hostapd 2.12 の `macsec_csindex`、KaY の cipher suite table、Linux MACsec ドライバと Netlink API の対応値・鍵長を採用版コードで確認する。
- Switch 側の `src/switch/macsec_link.c` は仮想 NIC を事前生成するため、生成時と KaY が設定する暗号スイートの整合を確認する。振る舞いは設定値だけでなくカーネルの実状態で検証する。
- 各リンクで独立した 256 bit SAK を既存 MKA で生成・配布し、カーネルへ設定する。
- AES-256 の SAK と、MSK 由来の CAK・ICK・KEK の鍵長は区別する。CAK を無条件に 256 bit に変更せず、標準および固定版 OSS の対応に従う。
- GCM-AES-256 を必須とする。AES-128 への意図しないネゴシエーション・フォールバックでデータ転送を許可しない。実際のカーネル暗号スイートと MKA の状態を確認して転送を制御する。
- strict 受信検証、protect/encrypt 有効、リプレイ保護、window 0、オフロードなしを維持する。
- XPN への変更は今回の対象外とする。PN 枯渇前の SAK 更新・旧 SA 廃棄を維持する。

### 5.2 Phase 3 合格条件

- 4終端の `ip macsec show` で GCM-AES-256、暗号化・保護・strict・リプレイ保護・オフロード無効を確認する。
- 両リンクの有効な SCI/SC/SA と双方向 ping、回線上で暗号化されたデータ、Switch 内の復号済みフレームを確認する。
- 256 bit SAK の生成・設定経路を採用版ソースと鍵長（秘密値非出力）で確認する。
- スイート不一致・AES-128 のみの対向等ではデータ転送不可であることを確認する。
- 改変、リプレイ、旧 SA、未知 SA、平文迂回の破棄を確認する。
- 片側リンクの SAK 更新が他方のリンクの MKA/SA に影響しないことを確認する。接続中の SAK 更新、PN の監視、切断・再接続、Switch 停止・異常終了・再起動後の動作を確認する。
- Phase 1 および Phase 2 の全試験を回帰確認する。

## 6. 試験・証跡

- Ubuntu 24.04 の既存 netns 環境と試験スクリプトを継続利用する。必要に応じて QEMU 4 台で追加確認する。
- 上記の Phase 2・3 の試験と既存 ST-01〜ST-15、および正式試験体系との対応表を作る。旧前提（端末間 MACsec、PSK 不一致、Switch 透過）を使う項目は新しい構成で意味を定義し直す。
- 試験は入力条件、期待値、観測点、実測値、合否、証跡を記録する。
- EAP/RADIUS、MKA、カーネル SA、実通信、スイッチ転送制御を別々に観測する。単に ping が成功・失敗しただけで合格としない。
- 旧ログの転記、未実施・観測不足の PASS 化は禁止する。netns の合格を商用 Switch や物理 NIC の適合保証としない。
- 試験用の秘密は Git に含めない。パケット捕捉やログが秘密を含まないことも確認する。生証跡を公開リポジトリへ安易に登録しない。
- 役割別配布物のビルド、MANIFEST、DEPENDS、ランタイムパスと秘密分離も検証する。RADIUS は既存の Ubuntu 24.04 配布物の形式を維持し、動作専用のオフライン WSL2 へ持ち込める構成を損なわない。

## 7. ドキュメント

既存のドキュメントを改修して、Phase 3 完了時点の実装と一致させる。

- README、基本設計書、詳細設計書、端末操作・障害時の説明、MKA/MACsec 技術資料
- 試験仕様書、試験設計書、試験実施手順書、性能試験計画、トレーサビリティ表
- 配備・証明書・秘密管理、OSS バージョン、実行時依存関係、試験結果
- 認証から MSK、CAK/CKN、MKA、SAK、カーネル SA への処理経路と責務を図・関数名・規格根拠で示す。
- 日本語のファイル・関数ヘッダ、既存 C コーディング規約、理解しやすい関数名・変数名を維持する。
- 不要な抽象化、無関係なリファクタリングは行わない。

## 8. 完了報告

Phase ごとに以下を報告する。

- 変更概要、変更ファイル・関数、旧処理と新処理、OSS の利用箇所、採用規格と根拠。
- ビルド結果、試験 ID ごとの合否・未実施・観測不足、証跡の保存場所。
- 未検証事項・制約・残課題。実現困難な場合は理由と対応候補。
- 各 Phase のコミット ID、最終ブランチ名、Draft PR または比較 URL。

Phase 3 の完了後も TEAP/Attestation には着手しない。
