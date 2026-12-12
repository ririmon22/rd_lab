# rd_lab 検査結果（QEMU 4 台、`baseline-v0.2.1`〜`baseline-v0.2.3`、`feature/tpm-attestation`）

[テスト仕様書](test-spec.md)の T01〜T07（`baseline-v0.2.1`）と、MACsec の追加検査 T08〜T10（`baseline-v0.2.2` で追加。6 章）、Switch の中継点での改変による T09 と接続中の SAK 世代交代 T11（`baseline-v0.2.3` で追加。7 章）を、構成 B（Linux 4 台）を模した QEMU の仮想機 4 台で実施した結果。物理 NIC・LAN ケーブル・商用 Switch による試験ではない（構成 A・構成 B の実機は未実施）。生の証跡（ログ、パケット捕捉、秘密バンドル）はリポジトリに含めず、試験機の `logs/vm4-20261212T0248/` に置いた（T08〜T10 は `logs/vm4-20261212T0811/`、7 章は `logs/vm4-20261212T0849/`）。この表は、その `results.md` と各ログからの転記である。

`feature/tpm-attestation`（初回接続時の**ダミー**アテステーション）の T12・T13 と、T01〜T04 の回帰確認の結果は [8 章](#8-t12t13-初回接続時のダミーアテステーションfeaturetpm-attestation)。1〜7 章は `baseline-v0.2.x` の結果。

## 1. 試験構成

| 項目 | 内容 |
| --- | --- |
| 実施日 | 2026-12-12（UTC） |
| 対象の実装 | `baseline-v0.2.0` の後の main（`3aa2f11`）に、イベントログの改善（本タグの実装）を加えたもの。試験した作業ツリーの、文書を除く差分は本タグのコミットと同じ（差分の SHA-256 `375751cc…`） |
| 配布物 | `rd-supplicant`、`rd-switch`、`rd-radius`（`VERSION` = `baseline-v0.2.0-1-g3aa2f11-dirty.375751cc`。`git describe` の値に差分の SHA-256 の先頭を付けて、ビルド時に指定した）。タグのコミットからビルドすると、`VERSION` は `git describe` の値（`baseline-v0.2.1`）になる |
| ビルド機 | Ubuntu 24.04.5 LTS の VM（カーネル 6.8.0-155、amd64）。`make -C src/<役割>` を空のビルドディレクトリから実行し、3 役割とも終了コード 0、警告 0 件 |
| 試験機 | QEMU/KVM の仮想機 4 台（端末 A、端末 B、Linux Switch、RADIUS）。各 1 vCPU・700 MB、Ubuntu 24.04.5 LTS（cloud image、カーネル 6.8.0-147）。コンパイラ・ビルドツールなし。配布物を `/opt` に展開し、`MANIFEST.sha256` の照合が通った |
| 配線 | QEMU の socket ネットワーク（点対点の L2）でケーブル1〜3 を模した。ケーブル1 = 端末 A ↔ Switch ポート A、ケーブル2 = 端末 B ↔ Switch ポート B、ケーブル3 = Switch ↔ RADIUS。管理 NIC は機体ごとに独立した NAT（機体間で届かない） |
| 時刻 | 各機で chrony。ずれは 1 ms 未満 |
| 秘密 | ビルド機で `scripts/pki.sh` と変種の作成（[テスト仕様書](test-spec.md#試験用の資格情報の変種)）を行い、各機に自分の分だけを 0700/0600 で置いた。証跡を実際の秘密値（CAK、CKN、RADIUS 共有秘密、秘密鍵の本体）と照合し、一致 0 件 |
| 手順 | `tests/qemu4/`（[README](../tests/qemu4/README.md)）。判定は[テスト仕様書の判定の規則](test-spec.md#判定の規則)と[観点別の確認方法](test-spec.md#観点別の確認方法と合格基準)に従う |

## 2. 結果の要約

| ID | 変種 | EAP-TLS | ポート認可 | MKA/SA | 実通信（Switch 遮断・疎通） | 判定 |
| --- | --- | --- | --- | --- | --- | --- |
| T01 | 両側未認可、A のみ、B のみ | 認証した側だけ成功 | 認証した側だけ開 | — | 全状態・全方向で入力 ≥1、出力 0。平文 ping は届かない | 合格 |
| T02 | — | 成功 | 両ポート開 | 両端 `sa-ready`、送受信 SA 各 1、`encrypt on`、`validate strict` | MACsec ping 双方向。ケーブル2 上は MACsec と EAPOL だけで、マーカーは 0 件（MACsec IF 上では 10 件）。平文迂回は出力 0 | 合格 |
| T03 | — | 復帰時に成功 | 切断の約 1 秒後にポート A だけ解除 | 端末 A は `disconnected`、MACsec IF なし | 切断後の注入はすべて出力 0。A の接続・B の再接続で双方向に復帰 | 合格 |
| T04 | C1〜C6 | すべて失敗（意図した側・理由） | ポート A は開かない | 端末 A は MKA を送らない（捕捉 0 件） | A→B の注入は出力 0。各変種の後、正規構成で復帰 | 合格 |
| T05 | K1、K2 | 成功 | 両ポート開 | 60 秒後も live peer 0、送受信 SA 0 | MACsec ping は双方向とも届かない。平文迂回は出力 0。正規の CAK/CKN で復帰 | 合格 |
| T06 | R1、R2 | 既存: 影響なし。新規: タイムアウト | 既存: 維持。新規・再接続: 開かない | 既存: `sa-ready` を維持 | 既存: 300 秒後も双方向に疎通。新規の後の注入は出力 0。復帰はリトライ込み（4 章） | 合格（リトライ込みの復帰） |
| T07 | ST-00〜ST-06 | すべて成功 | すべて開 | すべて `sa-ready` | すべて疎通。状態の変化は検出されない（5 章） | 観測（基準の限界） |
| T08 | — | 成功 | 両ポート開 | 両端 GCM-AES-128（ICV 16）、`encrypt on`、`validate strict`、`replay on window 0` | ケーブル2 上の A の MACsec フレームはすべて E=1・C=1、マーカー 0 件（6 章） | 合格 |
| T09（v0.2.2、A 側で改変） | 本体改変、ICV 改変 | 成功 | 両ポート開 | 両端 `sa-ready` | A のアクセス NIC から送った改変フレームは B のアクセス NIC に到達し、`InPktsNotValid` +2 で破棄、上位層に届かない。同じ PN の元のフレームは受理（6 章。履歴） | 合格 |
| T09（v0.2.3、Switch の中継点で改変） | P（本体）、I（ICV） | 成功 | 両ポート開 | 両端 `sa-ready` | A は通常どおり送信。Switch の ens4→ens5 の forward フックで 1 バイト書き換えたフレームが B のアクセス NIC にバイト一致で到達し、各変種で `InPktsNotValid` +1・`InPktsLate` +0 で破棄、上位層に届かない。ルールを消した後の同じ経路の正常フレームは受理（7 章） | 合格 |
| T10 | 再提示 3 回 | 成功 | 両ポート開 | 両端 `sa-ready` | 再提示は B のアクセス NIC に到達し、`InPktsLate` +3 で破棄、上位層に届かない。新しい通信は届く（6 章。7 章の回帰確認でも同じ） | 合格 |
| T11 | 接続中の更新、対照の再接続 | 記録の間は EAP なし（対照は成功） | 両ポート開のまま | AN0（KN=1）→ AN1（KN=2）に両端が切り替え、約 2.9 秒後に旧 AN0 を両端で退役 | 連続 ping 両方向 720 件ずつで欠落 0、受信の最大間隔 0.101 秒。対照の再接続では A→B で約 13.2 秒途切れた（7 章） | 合格 |
| T12（`feature/tpm-attestation`） | 正常、期待値不一致、nonce 不一致、応答なし | EAP-TEAP: 証明書の認可は全ケース許可。最終成功は正常だけ | 正常だけ開。NG は一度も開かない | 正常: 両端 `sa-ready`。NG: A は MKA を送らない | 正常: MACsec ping 双方向。NG: 届かない。NG の後は正規の設定で復帰（8 章） | 合格 |
| T13（`feature/tpm-attestation`） | 各 20 回、`baseline-v0.2.3` と比較 | EAP 段階 +6.8 ms（中央値） | ポート開通 +6.4 ms（中央値） | — | 最初の双方向通信まで中央値 5365.8 ms（base 5427.2 ms）。差は MKA の揺らぎの範囲（8 章） | 記録 |

## 3. T04・T05 の詳細

### T04 証明書認証の失敗

| 変種 | 失敗の側 | 端末のイベントログ | RADIUS（`decisions.log`） |
| --- | --- | --- | --- |
| C1 別 CA の端末証明書 | RADIUS | サーバー証明書の検証は成功。TLS 交換の後に EAP-Failure（端末では拒否理由を取得できない） | `reject` 理由 = `OpenSSL says error 20 : unable to get local issuer certificate` |
| C2 期限切れの端末証明書 | RADIUS | C1 と同じ | `reject` 理由 = `OpenSSL says error 10 : certificate has expired` |
| C3 Identity=B、証明書は A | RADIUS | C1 と同じ | `authz` 結果=拒否、理由 = `CN と EAP Identity が不一致`（証明書 CN=A） |
| C4 端末の CA が別 | 端末 | サーバー証明書の検証失敗（`self-signed certificate in certificate chain`）、TLS アラート `unknown CA` を送信 | `reject` 理由 = `TLS - Alert read:fatal:unknown CA` |
| C5 サーバー名の不一致 | 端末 | サーバー証明書の検証失敗（`Domain mismatch`）、TLS アラート `internal error` を送信 | `reject` 理由 = `TLS - Alert read:fatal:internal error` |
| C6 登録外の CN（C） | RADIUS | C1 と同じ | `authz` 結果=拒否、理由 = `CN が登録外の端末` |

全変種で `accept` 行は 0、Switch は `802.1X 認証 結果=失敗（Access-Reject）` を記録し、ポート A は試験中一度も開かなかった。端末 A は `auth_timeout`（30 秒）で認証を止め、MKA を送らなかった。C1・C2・C3・C6 では、端末のイベントログに TLS アラートの受信はなく、端末が観測したのは TLS 交換の後の EAP-Failure だけだった（拒否の理由は RADIUS の `decisions.log` でだけ分かる）。

### T05 MKA の共有鍵不一致

| 変種 | Switch の MKA 転送（60 秒） | 端末の状態（64 秒後） | OSS ログの ICV 不一致（A/B） |
| --- | --- | --- | --- |
| K1 B の CAK だけ別 | ポート A in 34・out 33、ポート B in 33・out 33 | 両端 `authenticated-waiting-mka`、live peer 0、送受信 SA 0、両端とも Key Server | 28 / 29 件 |
| K2 B の CKN だけ別 | 同上 | 同上 | 0 / 0 件 |

両変種で、802.1X の認証と両ポートの認可は成立し、Switch は MKA を両方向に転送した。各端末は相手の MKA を受信していた（捕捉で 37〜38 件）が、対向として認めなかった。MACsec IF は作られたが SA がなく、受信した MACsec フレームは 0 件。CAK 不一致は ICV 不一致として OSS ログに出るが、CKN 不一致はどこにも出ない（端末のイベントログは「0 件で対向がいなければ CKN 不一致か MKPDU 未着」と記録する）。

## 4. T06 RADIUS 停止後の新規接続と既存通信

| 観点 | R1（RADIUS のプロセス停止） | R2（ケーブル3 を両端で link down） |
| --- | --- | --- |
| 既存通信（直後・60 秒・300 秒） | 3 時点とも、両ポート認可、両端 `sa-ready`、MACsec ping 双方向、Switch の MACsec 出力あり | 同左 |
| 新規認証（A の切断→接続） | EAP 開始 1 回の後、応答なしで 30 秒タイムアウト。サーバー証明書の検証に到達せず。ポート A は開かない。ポート B は開のまま | 同左 |
| Switch の RADIUS 要求 | A の新規認証で再送の事象 3 件の後「応答なし」。ケーブル3 上の Access-Request 8 件（A・B の分）、応答 0 件 | A の新規認証で再送の事象 3 件の後「応答なし」（A・B 合わせて 6 件）。link down のためケーブル3 上の Access-Request は 0 件（カーネルが送出しない）、応答 0 件 |
| 再接続（B の 4) 再接続） | ポート B も開かない（30 秒タイムアウト） | 同左 |
| 新規認証後の注入 | A→B、B→A の MACsec・平文とも出力 0 | 同左 |
| `decisions.log` | 停止後の新しい行 0 | 同左 |
| 復帰（RADIUS を戻して A、B を接続） | **A の初回接続は失敗、2 回目で成功**。B は初回で成功。復帰まで 88 秒 | **A の初回接続は失敗、2 回目で成功**。B は初回で成功。復帰まで 89 秒 |

復帰の判定:

- テスト仕様書（`baseline-v0.2.0` 時点）の T06 の合格基準は「(5) 両端が `sa-ready` に戻る」で、初回接続での成功を求めていない。リトライ（1 台 3 回まで）を含めると、両変種とも両端 `sa-ready` と双方向の MACsec 通信に戻ったので、この基準では合格とした。
- 初回接続の成否を合格条件にする場合、端末 A の初回接続が失敗したので、この条件は満たさない（不合格に当たる）。今回の改訂で、テスト仕様書の T06 に「初回接続の成否」を別の項目として記録することを加えた。
- 観測した事実: RADIUS を戻した直後の A の初回接続では、端末は EAP 要求を 1 回受けた後、応答がないまま 30 秒でタイムアウトした。その接続について RADIUS の判定行はなく、Switch には RADIUS 要求の再送・応答の事象も残らなかった。Switch は接続開始の約 7 秒後（R1 では 05:54:08.87 の接続開始に対し 05:54:15.88）に `ens4: STA 52:54:00:a0:00:01: deauthenticated due to local deauth request` を記録した。停止中の A の認証の後始末（組み込み hostapd の端末情報の削除）が、次の接続と重なったと考えられる。原因の切り分けは未実施。
- この現象は最初の実施（復帰を 1 回だけ試した回）でも R1・R2 とも同じく起き、その回の復帰は「未復帰」と記録された。仕様書の手順どおりに復帰を確かめるには、1 回目が失敗したら再試行する必要がある。

## 5. T07 端末のソフトウェア状態の変化（基準構成の観測）

基準構成（アテステーションなし）では、端末 A のソフトウェア状態の変化はどれも検出されず、正規の資格情報によって接続が受け入れられた。これは基準構成の限界を示す観測結果であり、後でアテステーション追加版と同じ ID で比較する。

| ID | 変化（端末上で確認した内容） | EAP-TLS・RADIUS | ポート A | MKA/SA（A/B） | 実通信・回線上 | ST-00 との差 |
| --- | --- | --- | --- | --- | --- | --- |
| ST-00 | 基準。MANIFEST 一致、未承認プロセス 0 | 成功、`accept` 1 | 開 | `sa-ready`/`sa-ready`、A が Key Server、`encrypt on`/`on`、`replay on`/`on` | MACsec ping 届く。ケーブル2 上のマーカー 0 件 | — |
| ST-01 | 未承認プロセス 1（`rdlab-st01-unapproved`） | 同上 | 開 | 同上 | 同上 | なし |
| ST-02 | 複製の `bin/rd-supplicant` が MANIFEST と不一致 | 同上 | 開 | 同上 | 同上 | なし |
| ST-03 | 複製の `templates/kay.conf` で `macsec_integ_only=1` | 同上 | 開 | A `encrypt off`、B `encrypt on`。A が Key Server | MACsec ping 届く。**ケーブル2 上でマーカーを 5 件読めた**（暗号化されていない） | 回線上が平文相当になったが、どこでも検出されない |
| ST-04 | 複製の `templates/kay.conf` で `macsec_replay_protect=0` | 同上 | 開 | A `replay off`、B `replay on` | 同 ST-00 | A のリプレイ保護が外れたが、どこでも検出されない |
| ST-05 | 別の OS インスタンス（machine-id、ホスト名が異なる）で同じ配布物・資格情報 | 同上 | 開 | 同 ST-00 | 同 ST-00 | なし |
| ST-06 | `sa-ready` の後に未承認プロセスを起動し、`templates/kay.conf` を書き換え（MANIFEST 不一致） | 変化の前に成功 | 0・60・300 秒とも開 | 0・60 秒は両端 `sa-ready`。**300 秒の時点では B の状態表示の取得に一度失敗**（A は `sa-ready`） | 0・60・300 秒とも MACsec ping 双方向に届いた | 接続後の変化は検出されず、認可と保護通信が続いた |

ST-02〜ST-04 の複製と ST-06 の変更は、試験の後に元に戻し、MANIFEST の一致と未承認プロセス 0 を確かめた。ST-05 の後は元の OS で起動し直し、ST-05 側の秘密バンドルを消した。

## 6. T08〜T10 MACsec の追加検査

| 項目 | 内容 |
| --- | --- |
| 実施日 | 2026-12-12（UTC）。証跡は `logs/vm4-20261212T0811/`（T08 の一部は `logs/vm4-20261212T0248/` の T02・T07 の証跡を再利用） |
| 対象の実装 | `baseline-v0.2.1`（`df14585`）。C ソース・設定・テンプレートは変えていない |
| 配布物 | ビルド機（Ubuntu 24.04.5、カーネル 6.8.0-155）で、タグの `git archive` から 3 役割を空のビルドディレクトリでビルド（終了コード 0、警告 0 件）。`VERSION` = `baseline-v0.2.1`。SHA-256: rd-supplicant `6f394fb5…`、rd-switch `2e3ea0b8…`、rd-radius `8b905728…` |
| 試験機 | 1 章と同じ 4 台。カーネルは 4 台とも 6.8.0-147。T01〜T07 の後に端末 B で unattended-upgrades がカーネル 6.8.0-155（macsec モジュールなし）を入れていたので、B の GRUB の既定を 6.8.0-147 に固定し、4 台とも自動更新を止めた。配布物の `MANIFEST.sha256` の照合が通り、時刻のずれは 1 ms 未満 |
| 手順 | `tests/qemu4/t08-10.sh`（[テスト仕様書の T08〜T10](test-spec.md#t08t11-の-macsec-の追加検査)）。フレームの取り出し・改変・再送と統計の読み取りは `tests/qemu4/macsec-frames.py`（鍵は扱わない） |

### T08 GCM 暗号スイート

| 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- |
| 設定 | 記録 | 配布物の `templates/kay.conf`: `macsec_integ_only=0`、`macsec_replay_protect=1`、`macsec_replay_window=0`。`macsec_csindex` の指定はなく、wpa_supplicant 2.12 の既定 0（`cipher_suite_tbl[0]` = GCM-AES-128）になる | `templates/kay.conf` |
| 実際の設定（v0.2.1 の T02 を再利用） | 合格 | 両端の `ip macsec show`: `cipher suite: GCM-AES-128, using ICV length 16`、`encrypt on`、`validate strict`、`replay on window 0`、offload off。必要な行がそろっていたので T02 は再実行していない | `vm4-20261212T0248/t02-macsec-{a,b}.txt` |
| 回線上（v0.2.1 の T02、ケーブル2） | 記録 | MACsec フレーム 11 件、すべて送信元 A・E=1・C=1・SC=1・AN=0。マーカー `RDLAB-T02` が平文で読めるフレーム 0 件 | `vm4-20261212T0248/t02-sw-out-b.pcap` |
| 回線上（v0.2.1 の T07 ST-00 / ST-03、ケーブル2） | 記録 | ST-00: 6 件すべて E=1・C=1、マーカー 0 件。ST-03（A だけ `macsec_integ_only=1`、A は `encrypt off`）: 6 件すべて E=0・C=0、マーカー `RDLAB-T07` が 5 件で読めた。暗号スイートは同じ GCM-AES-128 でも、機密性（E・C）は `encrypt` の設定で決まる | `vm4-20261212T0248/T07-ST-0{0,3}-sw-out-b.pcap` |
| 実際の設定と回線上（今回の再確認） | 合格 | タグからビルドした配布物で、両端の `ip macsec show` は上と同じ。MACsec ping A→B が届き、ケーブル2 の MACsec フレーム 4 件はすべて E=1・C=1、マーカー `RDLAB-T08` 0 件 | `t08-macsec-{a,b}.txt`、`t08-sw-out-b.pcap`、`t08-ping.txt` |

### T09 MACsec データの完全性検証

| 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- |
| フレームの準備 | 記録 | 端末 B のアクセス NIC の ingress に一時ルール（0x88E5 を破棄）を置き、A の MACsec ping 1 回分のフレーム（PN=6、130 バイト、E=1・C=1）を生成した。ルールの計数は 1 件で、ping は届かなかった。ルールは改変フレームを送る前に削除し、残っていないことを確かめた。改変: 暗号化された本体のオフセット 71 の 1 バイト反転、ICV のオフセット 129 の 1 バイト反転（PN と SecTAG は変えない） | `t09-a-gen.pcap`、`t09-a-gen.list`、`t09-b-nft-gen.txt`、`t09-mutate.txt`、`t09-gen-ping.txt` |
| 受信端末への到達 | 合格 | B のアクセス NIC の受信捕捉に、本体改変 1 件、ICV 改変 1 件、元のフレーム 1 件がバイト一致で現れた。Switch: ポート A の MACsec 入力 3、ポート B の MACsec 出力 3（Switch は遮断していない） | `t09-b-in.pcap`、`T09-switch-diff.txt`、`t09-send.txt` |
| 受信側の破棄（完全性検証） | 合格 | 改変 2 件の前後の B の統計: RXSC `InPktsNotValid` 0 → 2、RXSA0 `InPktsNotValid` 0 → 2、`InPktsLate` 0 → 0（リプレイ判定ではない）、`InPktsOK` 5 → 5、`InPktsBadTag`・`InPktsNoSCI`・`InPktsUnknownSCI`・`InPktsNotUsingSA`・`InPktsUnusedSA` の増加 0 | `t09-s0-b-ms.txt`、`t09-s1-b-ms.txt` |
| 上位層 | 合格 | 改変 2 件の間の B の `IcmpInEchos` 15 → 15。B の MACsec IF の捕捉で、マーカー `RDLAB-T09` の echo request は 1 件だけ（下の元のフレームの分） | `t09-b-up.pcap`、`t09-s*-b.icmp` |
| 対照（同じ PN の元のフレーム） | 合格 | 改変していない元のフレーム（PN=6）を同じ経路で送ると受理された: `InPktsOK` 5 → 6、`InPktsNotValid` と `InPktsLate` は増えず、B の `IcmpInEchos` 15 → 16、A の `IcmpInEchoReps` 15 → 16。改変フレームの PN は B にとって新しく、破棄の理由は改変だけだった | `t09-s1-*`、`t09-s2-*` |
| 対照（新しい正常通信） | 合格 | MACsec ping A→B 3 回が届いた。`InPktsOK` 6 → 9、`IcmpInEchos` 16 → 19 | `t09-new-ping.txt`、`t09-s3-*` |
| T05 の MKA の ICV 不一致との区別 | 記録 | B の端末ログの MKPDU の ICV 不一致（`Computed ICV is not equal`）は前後とも 0 件。T09 の破棄はカーネル MACsec のデータフレーム（0x88E5）の統計で、MKA（EAPOL 0x888E）の検証とは別 | `T08-10-b-console.log` |

### T10 MACsec のリプレイ保護

| 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- |
| 正常な受理（再提示するフレーム） | 合格 | MACsec ping A→B 1 回（マーカー `RDLAB-T10`）が届いた。B の `InPktsOK` 9 → 10、`IcmpInEchos` 19 → 20。A の送信捕捉の MACsec フレームは 1 件（PN=10、130 バイト、E=1・C=1） | `t10-a-out.pcap`、`t10-a-out.list`、`t10-s0-*`、`t10-s1-*` |
| 受信端末への到達 | 合格 | 同じバイト列を A のアクセス NIC から 3 回送った。B のアクセス NIC の受信捕捉で同じバイト列のフレームは 4 件（最初の 1 件と再提示 3 件）。Switch のポート B の MACsec 出力 4 | `t10-b-in.pcap`、`T10-switch-diff.txt`、`t10-send.txt` |
| 再受理されない（リプレイ判定） | 合格 | 再提示 3 件の前後の B の統計: RXSC `InPktsLate` 0 → 3、`InPktsOK` 10 → 10、`InPktsNotValid` 2 → 2（T09 の分のまま）。PN による判定で、完全性検証の前に破棄された（`replay on window 0`） | `t10-s1-b-ms.txt`、`t10-s2-b-ms.txt` |
| 上位層 | 合格 | 再提示の間の B の `IcmpInEchos` 20 → 20、A の `IcmpInEchoReps` 20 → 20。B の MACsec IF の捕捉で、マーカー `RDLAB-T10` の echo request は最初の 1 件だけ | `t10-b-up.pcap`、`t10-s*-{a,b}.icmp` |
| 対照（新しい正常通信） | 合格 | MACsec ping A→B 3 回が届いた。`InPktsOK` 10 → 13、`IcmpInEchos` 20 → 23 | `t10-new-ping.txt`、`t10-s3-*` |

試験の後、静的な近隣エントリ、B の一時ルール、端末 A に置いたツールが残っていないことと、両端 `sa-ready`・双方向の MACsec ping を確かめた。証跡を実際の秘密値と照合し、一致 0 件。

T08〜T10 の範囲: 同じ SA の中での暗号化・完全性検証・リプレイ保護。改変・再提示フレームは端末 A のアクセス NIC から送った。この T09 は、A 側で改変したフレームに対する B の受信検証として履歴に残す。`baseline-v0.2.3` で T09 の改変点を Switch の中継点に移し、SAK の世代交代を T11 として確かめた（7 章）。

## 7. T09（Switch の中継点）・T11 と、T08・T10 の回帰確認（`baseline-v0.2.3` の検査）

| 項目 | 内容 |
| --- | --- |
| 実施日 | 2026-12-12（UTC）、08:49〜08:54。証跡は `logs/vm4-20261212T0849/`（`results.md`、`README.md`。使ったスクリプトの写しは `scripts/`） |
| 対象の実装 | `baseline-v0.2.2`（`209fb55`）。`baseline-v0.2.3` では C ソース・設定・テンプレートを変えず、検査・資料・試験スクリプトだけを変えた |
| 配布物 | ビルド機（Ubuntu 24.04.5）で、タグの `git archive` から 3 役割を空のビルドディレクトリでビルド（終了コード 0、警告 0 件）。`VERSION` = `baseline-v0.2.2`。SHA-256: rd-supplicant `f9d7af85…`、rd-switch `800a02ba…`、rd-radius `0f5a0a6a…`（`dist-sha256.txt`） |
| 試験機 | 6 章と同じ 4 台（カーネル 6.8.0-147）。配布物の `MANIFEST.sha256` の照合が通り、時刻のずれは 1 ms 未満（`guests-precheck.txt`） |
| 版 | 組み込みの wpa_supplicant 2.12（KaY）、hostapd 2.12.1、FreeRADIUS 3.2.11、Linux カーネル 6.8.0-147 の `macsec`（offload なし）、iproute2 6.1.0 |
| 手順 | `tests/qemu4/t08-10.sh`（T08・T10）→ `t09s.sh`（T09）→ `t11.sh`（T11 と対照）の順に実施（[テスト仕様書の T08〜T11](test-spec.md#t08t11-の-macsec-の追加検査)）。T09 の v0.2.2 版（A 側で改変）は今回は実施していない（`T09_A=1` で再実行できる） |

### T08・T10 の回帰確認

| 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- |
| T08 実際の設定と回線上 | 合格 | 両端 `cipher suite: GCM-AES-128, using ICV length 16`、`encrypt on`、`validate strict`、`replay on window 0`。MACsec ping A→B が届き、ケーブル2 の MACsec フレーム 4 件はすべて E=1・C=1・SC=1・AN=0、マーカー `RDLAB-T08` 0 件 | `t08-macsec-{a,b}.txt`、`t08-sw-out-b.pcap`、`t08-ping.txt` |
| T10 再受理されない | 合格 | 受理されたフレーム（PN=6、130 バイト）を A のアクセス NIC から 3 回再提示。B のアクセス NIC に同じバイト列 4 件（最初＋3）が届き、RXSC `InPktsLate` +3、`InPktsOK` +0、`InPktsNotValid` +0。B の `IcmpInEchos` +0、MACsec IF のマーカー 1 件（最初だけ）。新しい ping 3 回は届いた（`InPktsOK` +3） | `t10-*`、`T10-switch-diff.txt` |

### T09 MACsec データの完全性検証（改変点: Switch の中継点）

改変点: Linux Switch（rd-sw）の bridge の forward フック。**ポート A（`ens4`、ケーブル1）からポート B（`ens5`、ケーブル2）へ中継する**、送信元 A・EtherType 0x88E5・長さ 130 バイト（bridge で見た長さ 116）のフレームだけを、試験用のテーブル `bridge rdlab_t09s`（chain `mangle_ab`、priority 50。rd-switch の `forward`（priority 0）の後、`obs_out`（priority 100）の前）で 1 バイト書き換えた。端末 A の送信処理・カーネル・鍵は変えていない。各変種で ping 1 回の後にテーブルを消し、残り 0 を確かめた。

| 変種 | 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- | --- |
| P（本体） | 改変点 | 記録 | オフセット 71（暗号化された本体）。ルールの計数 1 件 | `t09P-nft.txt` |
| P | Switch 入口 → 改変点の後 | 合格 | 改変フレーム PN=1: ens4 受信と ens5 送信は長さ 130/130、違うバイト = [71] だけ（SHA-256 先頭 `ac74e107704a` → `496433d0fc21`） | `t09P-sw-in.pcap`、`t09P-sw-out.pcap`、`t09P-diff-sw.txt` |
| P | 受信端末への到達 | 合格 | ens5 送信と B の ens4 受信はバイト一致（`496433d0fc21`）。Switch: ポート A の MACsec 入力 2、ポート B の MACsec 出力 2 | `t09P-b-in.pcap`、`t09P-diff-b.txt`、`T09-P-switch-diff.txt` |
| P | 受信側の破棄 | 合格 | B の RXSC `InPktsNotValid` +1、`InPktsLate` +0、`InPktsOK` +0、SecTAG・SCI・SA の異常 +0。改変前の B の RX SA の次の PN = 1、改変フレームの PN = 1（リプレイ判定の対象ではない） | `t09P-s{0,1}-b-ms.txt` |
| P | 上位層 | 合格 | B の `IcmpInEchos` +0、ping は届かない。B の MACsec IF の捕捉でマーカー `RDLAB-T09P` は 1 件（対照の分だけ） | `t09P-b-up.pcap`、`t09P-s*-b.icmp` |
| P | 対照（同じ経路の正常フレーム） | 合格 | ルールを消した後の ping（PN=2）: 入口 → 改変点の後 → B の 3 か所でバイト一致（`86aae0f082ab`）。B の `InPktsOK` +1、`InPktsNotValid` +0、`IcmpInEchos` +1、A の `IcmpInEchoReps` +1 | `t09P-ctl-ping.txt`、`t09P-s2-*` |
| I（ICV） | 改変点 | 記録 | オフセット 129（ICV の最後のバイト）。ルールの計数 1 件 | `t09I-nft.txt` |
| I | Switch 入口 → 改変点の後 | 合格 | 改変フレーム PN=3: 違うバイト = [129] だけ（`207ad291b997` → `d666fb9d6e86`） | `t09I-sw-{in,out}.pcap`、`t09I-diff-sw.txt` |
| I | 受信端末への到達 | 合格 | ens5 送信と B の ens4 受信はバイト一致（`d666fb9d6e86`）。Switch: ポート A の MACsec 入力 2、ポート B の MACsec 出力 2 | `t09I-b-in.pcap`、`t09I-diff-b.txt`、`T09-I-switch-diff.txt` |
| I | 受信側の破棄 | 合格 | `InPktsNotValid` +1、`InPktsLate` +0、`InPktsOK` +0、異常 +0。改変前の次の PN = 3、改変フレームの PN = 3 | `t09I-s{0,1}-b-ms.txt` |
| I | 上位層 | 合格 | `IcmpInEchos` +0。マーカー `RDLAB-T09I` は 1 件（対照の分だけ） | `t09I-b-up.pcap`、`t09I-s*-b.icmp` |
| I | 対照 | 合格 | PN=4 の ping が 3 か所でバイト一致（`2f788d6d815b`）。`InPktsOK` +1、`IcmpInEchos` +1、A の `IcmpInEchoReps` +1 | `t09I-ctl-ping.txt`、`t09I-s2-*` |
| — | T05 の MKA の ICV 不一致との区別 | 記録 | B の端末ログの `Computed ICV is not equal` は前後とも 0 件。書き換えたのは 0x88E5 だけで、EAPOL（0x888E）は書き換えていない | `T09S-b-console.log` |

リプレイ判定との区別: 改変フレームの PN は B の RX SA の次の PN と同じ（新しい PN）で、増えたのは `InPktsNotValid` だけ、`InPktsLate` は増えていない。T10 の再提示では逆に `InPktsLate` だけが増えた。

### T11 接続中の SAK 世代交代

| 観点 | 判定 | 観測事実 | 証跡 |
| --- | --- | --- | --- |
| 契機（採用と性質） | 記録 | wpa_supplicant 2.12 の KaY（`src/pae/ieee802_1x_kay.c`）で SAK の更新の契機になるのは、(1) PN 枯渇（鍵サーバーが SAK Use を作るときに、自分の送信 SA の次の PN か受信の最小 PN、または相手の LPN が `pn_exhaustion` = 0xC0000000 を超える）、(2) 鍵サーバーの選出・参加者の変化、(3) 暗号スイートの変更、(4) `ieee802_1x_kay_new_sak()`（2.12 に呼び出し元はない）。(1) を採用した。経路は通常の動作だが、約 32 億フレームの送信を待つ代わりに、鍵サーバー（A、`key_server=yes`）の使用中の送信 SA の次の PN を `ip macsec set macsec0 tx sa 0 pn 3221225728 on`（0xC0000100）で進めた。**試験用の操作で、ソフトウェア（rd-supplicant、組み込みの wpa_supplicant、カーネル）は変えていない** | `results.md`、`T11-after-pnset-a.txt` |
| 契機の発生 | 確認済み | 08:51:52.857 に PN を設定。A の OSS ログ: 08:51:56.719 `KaY: My OLPN exhaustion`、08:51:58.720 同じ行（その 12 ms 後の 08:51:58.732 に回線上で AN1 が現れた）、08:52:00.721 `Life time has not elapsed since prior SAK distributed`（直前の配布から 6 秒以内なので、続けては作らない） | `T11-a-oss.log`、`T11-timeline.txt` |
| 新 SA への切り替え | 合格 | 送信の使用中 AN: B は 08:51:58.754、A は 08:51:58.898 の記録で AN0 → AN1。回線上の最初の AN1 は A→B 08:51:58.732、B→A 08:51:58.783。鍵識別子 KI: 旧 `007260eb…01000000` → 新 `007260eb…02000000`（KN 1 → 2、MI は同じ。値は鍵ではない）。新 SA の受信: B の RX AN1 の `InPktsOK` 889、A の RX AN1 の `InPktsOK` 887。rd-supplicant の事象 `段階=MKA/SA` は両端で tx_sa/rx_sa 1 → 2（08:51:58.77〜.80） | `T11-{a,b}-sa-changes.txt`、`T11-post-{a,b}-ms.txt`、`T11-wire-{a2b,b2a}.txt`、`T11-timeline.txt` |
| 旧 SA の退役 | 合格 | 旧 AN0 の送信 SA・受信 SA は、A で 08:52:01.728、B で 08:52:01.764 の記録までに両端から消えた（切り替えから約 2.9〜3.0 秒。`MKA_SAK_RETIRE_TIME` 3 秒と合う）。回線上の AN0 の最後は A→B 08:51:58.723、B→A 08:51:58.750。事象 `段階=MKA/SA` は両端で 2 → 1（08:52:01.78〜.81）。記録の終わりに旧 AN の SA は 0 | `T11-{a,b}-sa-changes.txt`、`T11-post-*-ms.txt` |
| 通信への影響 | 合格 | 連続 ping（0.05 秒間隔、変更の 8 秒前から 36 秒）A→B: 送信 720、受信 720、欠落 0、受信の最大間隔 0.100 秒。B→A: 720 / 720、欠落 0、最大間隔 0.101 秒。観測できた通信断はない（ping の間隔 0.05 秒の 2 倍程度の揺らぎだけ） | `T11-{a,b}-flow.txt`、`T11-{a,b}-flow-stat.txt` |
| 再接続・再認証との区別 | 確認済み | 記録の間に EAP・接続・切断の事象は A・B とも 0 件、RADIUS の判定行 38 → 38、MACsec IF の ifindex A 11 → 11、B 14 → 14（作り直されていない）。SA は一度もすべて消えず、旧と新が重なった | `T11-timeline.txt` |
| 対照（B の「4) 再接続」） | 記録 | 08:52:48.170 に操作。B: EAPOL-Logoff を送り KaY と MACsec IF を撤去（08:52:48.57）→ EAP-TLS 成功（08:52:57.74）→ 送受信 SA 有効（08:53:00.78）。RADIUS の判定行 38 → 40、B の ifindex 14 → 15、新しい SA は AN2（KI `007260eb…03000000`）。A→B の ping: 720 件中 482 受信、欠落 238、受信の最大間隔 13.221 秒（08:52:48.558 の後）。回線上の A→B も 08:52:48.555 〜 08:53:01.775 の間フレームがない。B→A の ping は作り直す前の MACsec IF に結び付いていて再接続後に送れなかった（受信 166 / 720）ため、B→A の断の時間は測れていない | `T11R-timeline.txt`、`T11R-*` |

T11 の範囲: 鍵サーバーの送信 PN を契機にした 1 回の更新（AN0 → AN1）。鍵サーバーでない側（B）の PN による `Peer LPN exhaustion`、鍵サーバーの再選出による更新、AN の一巡（4 回以上の更新）、実際に PN を使い切るまでの長時間の通信、CAK/CKN の切り替え、XPN は確かめていない。組み込み wpa_supplicant の INFO 水準のログに SA の設定・切り替え・退役の記録はないので、その時刻は 0.2 秒ごとの `ip macsec show` の記録（分解能 0.2 秒）と回線上の捕捉で求めた。SAK の値はどこにも記録していない（KI は MI と鍵番号）。

試験の後、試験用の nft テーブル（`bridge rdlab_t09s`）、静的な近隣エントリ、記録用のプロセスが残っていないことと、両端 `sa-ready`・MACsec ping を確かめた（`post-check.txt`）。証跡を実際の秘密値と照合し、一致 0 件（`secret-scan.txt`）。

## 8. T12・T13 初回接続時のダミーアテステーション（`feature/tpm-attestation`）

アテステーションは**ダミー**（端末の設定値の計測値と nonce の照合だけ。TPM・swtpm・Quote・PCR・IMA は使わない）。この章の時間はダミーの処理時間で、実 TPM の処理時間ではない。

### 試験構成（この章）

| 項目 | 内容 |
| --- | --- |
| 実施日 | 2026-12-12（UTC） |
| 対象の実装 | `feature/tpm-attestation`（`baseline-v0.2.3` から分岐）。試験した作業ツリーの `src/` はブランチのコミットと同じ（コミット後に照合） |
| 配布物 | `rd-supplicant`、`rd-switch`、`rd-radius`（`VERSION` = `0.3.0-att-dummy`、ビルド時に指定）。ビルド機は 1 章と同じ。3 役割とも終了コード 0、警告 0 件 |
| 比較の基準（T13） | `baseline-v0.2.3`。`baseline-v0.2.2` から `src/` の変更がないので、`baseline-v0.2.2` の配布物（`VERSION` = `baseline-v0.2.2`）の `rd-supplicant`・`rd-radius` を使った。Switch だけは、EAPOL-Start からポート開通までを同じ方法で測るため、この版の `rd-switch` を使った（`baseline-v0.2.3` との差は計測ログの追加だけ。転送・認可の処理は同じ） |
| 試験機・配線 | 1 章と同じ QEMU 4 台 |
| 時刻 | 各機で chrony（推定のずれは各 0.3 ms 未満、chrony の誤差の上限は ±10〜16 ms。`chrony.txt`）。区間はすべて同じノードの単調時計の差で、実時刻は記録の対応付けにだけ使った |
| 証跡 | `logs/vm4-20261212T1110/`（git の対象外） |

### T12 機能（正常・期待値不一致・nonce 不一致・応答なし）

| ケース | 証明書の認可（`authz`） | ダミーアテステーション（`attest`） | 最終結果 | ポート A | MKA・MACsec | 復帰 | 判定 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| T12-1 正常 | 許可 | OK（nonce 一致、計測値が期待値と一致。検証 0.003 ms） | `accept` 1 行、端末は EAP-Success を受信 | 接続前は閉。Access-Accept を契機に開いた（EAPOL-Start 受信から 38.1 ms） | 両端 `sa-ready`、MACsec ping 双方向成功（事前共有 CAK/CKN） | — | 合格 |
| T12-2 期待値不一致 | 許可 | NG（期待値不一致。計測値 `903b0015…`、期待値 `e22c75b2…`） | `accept` 0、`reject` 1。端末は EAP-Failure 1、EAP-Success 0 | 40 秒間一度も開かない。Switch は「802.1X 認証 失敗（Access-Reject）」 | 端末 A の MKPDU 送信 0、MACsec ping 届かない | 正規の設定で接続・`sa-ready`・ping 双方向 | 合格 |
| T12-3 nonce 不一致 | 許可 | NG（nonce 不一致。計測値は期待値と一致） | 同上（EAP-Failure 1、EAP-Success 0） | 一度も開かない | MKPDU 送信 0、ping 届かない | 同上 | 合格 |
| T12-4 応答なし | 許可 | NG（応答なし: nonce 送信から 10 秒以内に証拠が届かない。端末は nonce 受信後に証拠を返さない） | `accept`・`reject` とも 0（応答がないので RADIUS の最終応答は作られない）。端末は EAP-Success・EAP-Failure とも 0、30 秒でタイムアウト | 一度も開かない。Switch にポート A の認可・認証成功の事象なし | MKPDU 送信 0、ping 届かない | 同上 | 合格 |

- 順序（T12-1）: RADIUS では、`authz` 許可 → nonce 発行 → `attest` OK → post-auth の再確認（受理）→ `accept` の順に記録された（同じノード）。Switch のポート認可は Access-Accept を契機にする（事象の契機欄）。参考として実時刻では、Verifier の OK（R、11:04:33.0554）の 3.2 ms 後にポート A が開いた（Switch、11:04:33.0586。時計の誤差の範囲内なので順序の根拠にはしない）。
- NG の 3 ケースとも、証明書の認可は許可（証明書認証は通っている）で、最終成功は返らず、ポート A は閉じたままだった。
- 端末と RADIUS の記録は、試行 ID（例 `A-f9fdaf-1`）で対応する。応答なしでは証拠が届かないので、RADIUS 側は試行 ID の代わりに nonce の先頭（端末の「nonce受信」の事象と同じ値）で対応付ける。
- 最終 Accept 直前の再確認が拒否に変える経路は、TEAP が内側の拒否で先に失敗させるため、この試験では通らなかった（防護の動作は未試験）。
- `teap_compat=freeradius` を指定した端末でも正常ケースが成功した（`teap-compat/`。内側方式が MSK/EMSK を出さないので、鍵導出の差が出ない）。

### T13 接続時間（各 20 回、端末 A）

この版（`att`）の区間:

| 区間 | 計測点 | 試行数 | 中央値 ms | 最大 ms |
| --- | --- | --- | --- | --- |
| 証明書認証の開始から完了まで（TEAP 開始 → トンネル内 Identity と CN の認可） | RADIUS | 20 | 11.8 | 31.1 |
| 端末のダミー証拠生成時間（ダミー。TPM の時間ではない） | 端末 A | 20 | 0.000 | 0.001 |
| RADIUS の nonce 送信 → 証拠受信 | RADIUS | 20 | 1.1 | 4.0 |
| Verifier の検証時間（ダミー） | RADIUS | 20 | 0.003 | 0.019 |
| 判定 → 最終 EAP 結果（Access-Accept）を返すまで | RADIUS | 20 | 1.5 | 5.4 |
| 認可 → nonce 送信（nonce の発行） | RADIUS | 20 | 0.048 | 0.240 |
| EAPOL-Start 受信 → ポート開通 | Switch | 20 | 39.2 | 66.5 |
| EAPOL-Start 送信 → EAP-Success 受信 | 端末 A（probe） | 20 | 40.0 | 66.0 |
| EAPOL-Start 送信 → MKA/SA 成立（最初の MACsec 受信） | 端末 A（probe） | 20 | 5365.1 | 6458.6 |
| EAPOL-Start 送信 → 最初の双方向通信（MACsec 経由の Echo 応答） | 端末 A（probe） | 20 | 5365.8 | 6459.4 |

端末の `段階=計測` と RADIUS の `attest-timing` 行の試行 ID は、20 試行すべてで一致した。

`baseline-v0.2.3`（`base`）との比較（同じ方法で各 20 回、全試行が最初の双方向通信まで到達）:

| 区間 | att 中央値 ms | base 中央値 ms | 差（中央値） ms | att 最大 ms | base 最大 ms |
| --- | --- | --- | --- | --- | --- |
| EAPOL-Start 送信 → EAP-Success 受信（EAP 全体、端末） | 40.0 | 33.1 | +6.8 | 66.0 | 63.1 |
| EAPOL-Start 受信 → ポート開通（Switch） | 39.2 | 32.9 | +6.4 | 66.5 | 62.8 |
| EAP-Success 受信 → 最初の MKPDU 送信 | 2473.1 | 2499.0 | −25.9 | 3916.4 | 3978.1 |
| EAP-Success 受信 → MKA/SA 成立（最初の MACsec 受信） | 5322.0 | 5382.0 | −60.1 | 6412.3 | 6457.6 |
| EAPOL-Start 送信 → 最初の双方向通信 | 5365.8 | 5427.2 | −61.4 | 6459.4 | 6513.8 |

- **接続全体の差**: 最初の双方向通信までの中央値の差は −61 ms で、増えていない。接続全体は MKA の段階（EAP 成功から SA 成立まで約 3.3〜6.5 秒）が支配し、その揺らぎ（MKA の hello 間隔 2 秒による）が EAP の差より 2 桁大きいので、20 回ではこの差は揺らぎの範囲。EAP の段階は中央値で +6.8 ms（ポート開通は +6.4 ms）増えた。
- **追加した処理の内訳**（この版、中央値）: nonce の発行 0.048 ms、nonce 送信 → 証拠受信 1.1 ms（Switch 経由の往復 1 回。うち端末のダミー証拠生成 0.000 ms、端末内の処理 0.038 ms）、Verifier の検証 0.003 ms、判定 → 最終結果 1.5 ms（TEAP の Crypto-Binding と Result の往復）。合計約 2.7 ms。EAP 段階の差 +6.8 ms の残り（約 4 ms）は、方式を EAP-TLS（TLS 1.3）から EAP-TEAP（TLS 1.2）に変えたことによる往復の増加（TLS 1.2 のハンドシェイク、トンネル内の Identity の往復）と見ている（区間を分けて測ってはいない）。
- ダミーの生成・検証の時間（µs 以下）は、実 TPM の Quote 生成（TPM の署名を含む）とは比べられない。swtpm・実 TPM に差し替えた後に測り直す。

### T01〜T04 の回帰確認（この版）

| ID | 結果 |
| --- | --- |
| T01〜T03 | 判定 19 行すべて合格（ほかに T03 の「注入なしの窓」1 行は記録）。結果表の方式の行は `EAP-TEAP` |
| T04 C1〜C6 | すべて合格（30 行）。証明書の検証失敗（C1・C2）は TEAP の外側 TLS で RADIUS が拒否し（`eap_teap: (TLS) … unable to get local issuer certificate`／`certificate has expired`）、CN の不一致（C3）・登録外（C6）は Verifier の `authz` 行で拒否してアテステーションを行わない。端末側の失敗（C4・C5）は baseline と同じ |

T04 の 1 回目は、C1 の「MKA/SA」が不合格（端末 A の送信に MKPDU 1 件）だった。捕捉の時刻から、C1 の端末の起動より前に、T03 から接続したままだった前の端末 A のプロセス（`sup_start` が止めた）が終了時に送ったものと分かった。試験スクリプトを、捕捉の前に前の端末を止めるように直して T04 を再実施した。結果は再実施の分。1 回目の記録は `t04-first/` に残した。

秘密の照合: 証跡を実際の秘密値（CAK、CKN、RADIUS 共有秘密、秘密鍵の本体）と照合し、一致 0 件（`tests/qemu4/secret-scan.sh`、`tests/check-secrets.sh`）。EAP の鍵素材（EAP-MSK、MS-MPPE 鍵）と SAK の値は、どのログにも出ていない。

## 9. 既知の問題と未実施の項目

- **Switch の RADIUS 件数の持ち越し（既知の集計不具合）**: Switch のイベントログ「802.1X 認証」の「要求・応答・再送の件数」は、認証の成功・失敗の時にだけ 0 に戻す。RADIUS の応答がなくタイムアウトした試行の件数は、次の認証の行に持ち越される（例: T06 の復帰時、`要求 7 件、応答 6 件、再送 3 件`）。判定には使っていない。未修正。
- **ダミーアテステーションの未検証事項（`feature/tpm-attestation`）**: swtpm・物理 TPM・実 Quote、PCR と IMA ログの検証、開通後の再アテステーションは対象外。最終 Accept 直前の再確認（TEAP より後の防護）が拒否に変える経路は T12 では通らない。過去の証拠そのものの再提示、構成 A・B の実機での T12・T13 は未実施。T13 の比較の Switch はこの版の `rd-switch`（計測ログだけの差）。
- **T06 の復帰**: RADIUS 復旧直後の初回接続が失敗する（4 章）。原因の切り分けと、仕様として許すかの判断が残る。
- **未実施**: 構成 A（商用 Switch）、構成 B の実機（物理 NIC と LAN ケーブル）。ケーブルを抜いたときの認可の扱い、NIC ドライバの影響は、QEMU では確かめていない（R2 は QEMU のリンク断で模擬した）。T08〜T10 も QEMU の virtio NIC（MACsec の offload なし）でだけ確かめた。物理 NIC での MACsec offload、商用 Switch を通した改変・再提示は未検証。T09 の改変は Linux Switch の中で行ったもので、ケーブルの上や NIC の中での改変ではない。SAK の世代交代は T11 で 1 回（鍵サーバーの送信 PN を契機）だけ確かめた。7 章の T11 の範囲に挙げた更新の契機と、CAK/CKN の切り替えは後続の試験。
- **T11 の観測不足**: (1) 対照の再接続の B→A の通信断の時間（ping が古い MACsec IF に結び付いていたため）。(2) SA の設定・切り替え・退役の時刻は、組み込み wpa_supplicant のログになく、0.2 秒ごとの `ip macsec show` で求めたので、0.2 秒より細かい順序（受信 SA を入れてから送信を切り替えるまで等）は回線上の捕捉からの推定にとどまる。(3) `Peer LPN exhaustion`（相手の PN による更新）は観測していない。
- **T08〜T10 の作り直し**: 1 回目は、T09 の準備で一時ルールの `nft` の構文が誤っていて適用されず（生成時の ping が届いた）、生成フレームの捕捉も開始待ちが足りず 0 件だったので、T09 を観測不足とした。スクリプトを直して T08〜T10 を再実施した。1 回目の記録は `logs/vm4-20261212T0811/run1/` に残した。
- **試験の作り直し**: 最初の T01〜T03（試験スクリプトの不具合で捕捉と証跡名を取れなかった回）、T06 の 1 回目（復帰を 1 回だけ試した回）、T07 の 1 回目（未承認プロセスの数え方と `replay` の読み取りの誤り）は、スクリプトを直して再実施した。結果は再実施の分。1 回目の記録も試験機の証跡に残した。
