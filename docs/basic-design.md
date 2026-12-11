# rd_lab 基本設計書

| 項目 | 内容 |
| --- | --- |
| 版 | `baseline-v0.1.0`（基本形：C実装・基本設計・詳細設計・テスト仕様） |
| 実装 | C の役割別実行ファイル `rd-supplicant`、`rd-switch`、`rd-radius`（[詳細設計書](detailed-design.md)） |
| 評価の状態 | Linux 補助 Switch による VM 予備確認（B-L）を実施。商用 Switch（B-C）は機種未選定で未実施 |
| 試験仕様 | [テスト仕様書](test-spec.md)（T01〜T03） |

この文書は、外から見た振る舞いを定める。対象は、機器間のやり取り、操作、状態、ログ、試験との対応。内部の関数や処理手順は[詳細設計書](detailed-design.md)に書く。

## 1. 目的

標準 OSS と商用 Switch で、次の3点を確かめる。

1. 未認可ポートの一般通信を止められるか。
2. 認可後に、端末 A/B 間を MACsec で保護できるか。
3. 切断時に、Switch が何を止めるか。

MACsec は Switch ではなく端末 A/B（Linux PC）で終端する。これを基準構成（PC 終端 MACsec）とする。

## 2. 対象範囲

| 区分 | 内容 |
| --- | --- |
| 対象 | IEEE 802.1X によるポート単位の認証・認可（EAP-TLS 1.3、RADIUS）。端末ごとの最終 EAP 成功後に始める、事前共有 CAK/CKN による標準 MKA。A/B 間の MACsec（暗号化、厳格な受信検証、リプレイ保護）。切断と再認証による復帰 |
| 試験 | T01 未認可ポートの遮断、T02 認証後の MACsec 保護通信、T03 disconnect 時の Switch 遮断（[テスト仕様書](test-spec.md)） |
| 対象外 | TEAP、独自の鍵配送、アテステーション、VLAN/ACL、Switch での MACsec 終端、証明書失効の即時反映、RADIUS アカウンティング |

## 3. システム構成

### 3.1 基準構成（商用 Switch・PC 終端 MACsec）

```mermaid
flowchart LR
    subgraph A["端末A（Linux PC）"]
        A1["rd-supplicant A<br/>組み込み wpa_supplicant 2.12"]
        A2["Linux MACsec<br/>（カーネル）"]
    end
    subgraph B["端末B（Linux PC）"]
        B1["rd-supplicant B<br/>組み込み wpa_supplicant 2.12"]
        B2["Linux MACsec<br/>（カーネル）"]
    end
    S["商用Switch（機種未選定）<br/>802.1X Authenticator / RADIUS NAS<br/>MKA・MACsec を中継"]
    R["RADIUS サーバー<br/>rd-radius<br/>組み込み FreeRADIUS 3.2.11"]
    P["発行用ホスト<br/>scripts/pki.sh"]
    A ---|"アクセス回線"| S
    S ---|"アクセス回線"| B
    S ---|"RADIUS / UDP 1812"| R
    P -. "役割別バンドル（証明書・秘密）" .-> A
    P -.-> B
    P -.-> R
    P -. "共有秘密（NAS に入力）" .-> S
```

### 3.2 予備確認構成（Linux 補助 Switch）

商用 Switch の代わりに、Linux 上の `rd-switch` を置く。Linux ブリッジ、ポートごとに組み込んだ hostapd 2.12.1、nftables で構成する。VM のネットワーク名前空間で T01〜T03 を一括実行する（`tests/netns-lab.sh`）。この結果は予備確認（B-L）であり、商用機の合格（B-C）には転記しない。

| 名前空間 | 役割 | IF とアドレス（`tests/netns-lab.sh` の値） |
| --- | --- | --- |
| rd-a / rd-b | 端末 A / B | `access0`（平文 198.18.40.11 / .12）、KaY が作る `macsec0`（198.18.30.11 / .12） |
| rd-sw | Linux 補助 Switch | `lan-a`、`lan-b`（ブリッジ `br0` のポート）、`ctl-sw`（NAS 192.0.2.2） |
| rd-r | RADIUS | `ctl-r`（192.0.2.1、UDP 1812） |

### 3.3 役割

| 役割 | 実行ファイル | 責務 | 操作 |
| --- | --- | --- | --- |
| 端末 A/B | `rd-supplicant`（A/B 共通。設定ファイルで区別） | EAP-TLS で自端末を認証する。自端末の最終 EAP 成功後に MKA を開始し、Linux MACsec で A/B 間を保護する。切断時は EAPOL-Logoff を送り、自身の KaY と SA を撤去する | 対話メニュー |
| 商用 Switch | 製品機能 | ポート単位の 802.1X 認可、EAP の RADIUS 中継、認可ポート間の MKA・MACsec 中継、未認可ポートの遮断 | 製品の標準機能（固有コマンドは仮定しない） |
| Linux 補助 Switch | `rd-switch` | 上記と同じ役割を予備確認用に提供する。さらに入出力カウンタで観測点を提供する | 非対話 |
| RADIUS | `rd-radius` | EAP-TLS（TLS 1.3）の相手として端末証明書を検証し、認可を判定する | 非対話 |
| 証明書・秘密の発行 | `scripts/pki.sh` | ラボ CA、端末・サーバー証明書、RADIUS 共有秘密、CAK/CKN を役割別に発行する | 発行時に1回実行 |

## 4. 通信の経路と終端

| 通信 | 通る機器 | 終端 | 内容 |
| --- | --- | --- | --- |
| 認証 EAPOL（EtherType 0x888E、type 0/1/2） | 端末 ↔ Switch のアクセスポート | 端末のサプリカント ↔ Switch の Authenticator（ポートごと） | EAPOL-Start、EAP-Request/Response、EAPOL-Logoff。未認可でも通す。もう一方の端末へは転送しない |
| EAP-TLS 1.3 | 端末 → Switch（EAPOL）→ RADIUS（EAP-Message） | 端末 ↔ RADIUS | 相互認証。Switch は中継するだけ（pass-through） |
| RADIUS（UDP 1812） | Switch ↔ RADIUS | Switch の NAS ↔ RADIUS | Access-Request / Challenge / Accept / Reject。Message-Authenticator 必須。共有秘密で保護する |
| MKA（EAPOL type 5、宛先 01:80:C2:00:00:03） | 端末 A → Switch → 端末 B（逆方向も） | 端末 A の KaY ↔ 端末 B の KaY | 事前共有 CAK/CKN で対向を確認し、SAK を共有する。Switch は認可ポート間で中継し、自身では終端しない |
| MACsec（EtherType 0x88E5） | 端末 A → Switch → 端末 B（逆方向も） | 端末 A/B の Linux カーネル | GCM-AES-128 の暗号化と、厳格な受信検証。Switch は認可ポート間で中継するだけ |
| 平文の一般データ | 端末 → Switch | 中継しない | 未認可時も認可後も A/B 間では転送しない（MACsec の迂回を防ぐ） |

```mermaid
sequenceDiagram
    participant A as 端末A
    participant S as Switch
    participant R as RADIUS
    participant B as 端末B
    A->>S: EAPOL-Start（認証 EAPOL）
    S->>A: EAP-Request/Identity
    A->>S: EAP-Response/Identity
    S->>R: Access-Request（EAP-Message）
    R-->>A: EAP-TLS 1.3（Switch が EAPOL と RADIUS で中継）
    R->>S: Access-Accept
    S->>A: EAP-Success
    Note over S: ポートAだけを認可
    Note over A: 自端末の最終 EAP 成功を確認して KaY を起動
    Note over B: B も独立に同じ手順（A を待たない）
    A->>B: MKA（Switch が認可ポート間で中継）
    B->>A: MKA
    Note over A,B: SAK 共有・送受信 SA 成立
    A->>B: MACsec データ（Switch は中継のみ）
```

## 5. 外部インターフェース

### 5.1 端末 A/B のメニュー（対話はサプリカントだけ）

起動: `sudo build/bin/rd-supplicant config/supplicant-a.conf`（B は `supplicant-b.conf`）

```
=== rd-supplicant A (access0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| 番号 | 操作 | 外から見える結果 |
| --- | --- | --- |
| 1 | 接続 | EAP-TLS を開始する。自端末の最終 EAP 成功後にだけ MKA を開始する。`auth_timeout`（既定 30 秒）内に成功しなければ認証を止め、MKA は始めない |
| 2 | 状態 | 端末の状態、認証状態、KaY（参加者、対向数、鍵サーバー、送受信 SA 数）、MACsec のポリシー、MACsec IF 名を1回表示する |
| 3 | 切断 | EAPOL-Logoff を送り、KaY を止め（MACsec IF と SA を撤去）、認証を止める |
| 4 | 再接続 | 3 の後に 1 を行う |
| 0 | 終了 | Logoff を送らずに停止して終了する |

端末の状態は次の4つで、「2) 状態」とログ（`state: X -> Y`）で外から確認できる。

| 状態 | 意味 |
| --- | --- |
| `disconnected` | 認証を動かしていない |
| `authenticating` | EAP 認証中。最終 EAP 成功をまだ確認していない |
| `authenticated-waiting-mka` | 自端末の最終 EAP 成功を確認した。送受信 SA はまだそろっていない（対向待ちを含む） |
| `sa-ready` | 送信 SA と受信 SA がどちらも有効 |

### 5.2 Switch と RADIUS の非対話運転

| 役割 | 起動 | 停止 | 標準入力・メニュー |
| --- | --- | --- | --- |
| RADIUS | `sudo build/bin/rd-radius config/radius.conf [KEY=VALUE...]` | SIGTERM / SIGINT（Ctrl-C） | 読まない。メニューなし |
| Linux 補助 Switch | `sudo build/bin/rd-switch config/switch.conf [KEY=VALUE...]` | SIGTERM / SIGINT | 読まない。メニューなし |
| 商用 Switch | 製品の標準設定 | 製品の手順 | — |

どちらもフォアグラウンドで動き、状態を端末と `logs/` のファイルへ同時に出す。設定を変えるときは再起動する（RADIUS は SIGHUP による再読み込みをしない）。

### 5.3 外から観測できる状態とログ

| 役割 | 観測できるもの | 場所 |
| --- | --- | --- |
| 端末 | 操作、状態遷移、EAP 成功・失敗、KaY の起動・停止、MACsec IF の作成 | 端末出力と `logs/supplicant-<ID>-<時刻>.log` |
| 端末 | 組み込み wpa_supplicant のログ（INFO 水準。鍵は出さない） | `logs/supplicant-<ID>-wpa-<時刻>.log` |
| 端末 | カーネルの MACsec 設定と SA | `ip macsec show`（OS 標準の観測手段） |
| Linux 補助 Switch | 起動、ポートの認可・解除（`port lan-a authorized ... -> open` など）、hostapd の INFO ログ、停止 | 端末出力と `logs/switch-<時刻>.log` |
| Linux 補助 Switch | 認可済みポートの集合、ポート・種別ごとの入出力カウンタ | nftables の `bridge rd_lab` テーブル（`auth_ports`、`in_/out_<a|b>_<eapol|mka|macsec|plain>`） |
| RADIUS | 起動、`Login OK` / `Login incorrect`、停止 | 端末出力と `logs/radius-<時刻>.log` |
| RADIUS | 最終判定（利用者、NAS、ポート、端末 MAC） | `run/radius/decisions.log` |
| 商用 Switch | 認証セッション表、ポートの認可状態、ログ、ポートカウンタ、ミラー | 製品の標準機能（[10 章の確認事項](#10-linux-補助-switch-と商用-switch-の区別)） |

### 5.4 設定と秘密

- 秘密を含まない設定: `config/supplicant-{a,b}.conf`、`config/switch.conf`、`config/radius.conf`（`key=value` 形式。起動引数の `KEY=VALUE` で上書きできる）。
- OSS 用のテンプレートと静的設定: `config/supplicant/`、`config/switch-linux/`、`config/radius/`。
- 秘密: `scripts/pki.sh` が `secrets/` に役割別バンドルとして作る。端末の秘密鍵、RADIUS の秘密鍵、RADIUS 共有秘密、CAK/CKN が該当する。git 管理外で、モードは 0700/0600。group/world から読めるファイルは各実行ファイルが読み込みを拒否する。
- 秘密の実値は、ログ、パケット捕捉、展開済み設定ファイル、コミットに出さない。

## 6. 状態の遷移

### 6.1 システム全体（T01〜T03 の流れ）

```mermaid
stateDiagram-v2
    [*] --> 未認可: 起動（両ポート閉）
    未認可 --> 片側認可: A（または B）の最終 EAP 成功
    片側認可 --> 両側認可: 他方の最終 EAP 成功（待ち合わせなし）
    両側認可 --> MACsec通信: MKA で送受信 SA 成立
    MACsec通信 --> 片側認可: 片側が切断（Logoff・認可解除）
    片側認可 --> 両側認可: 切断した側が再認証
    片側認可 --> 未認可: 認可側も切断
```

| 状態 | Switch のポート | A/B 間で通るもの | 通らないもの |
| --- | --- | --- | --- |
| 未認可 | 両方閉 | なし（各端末と Switch の間の認証 EAPOL だけ） | MKA、MACsec、平文 |
| 片側認可 | 認可側だけ開 | なし（転送は両ポート認可が条件） | MKA、MACsec、平文 |
| 両側認可 | 両方開 | MKA、MACsec | 平文 |
| MACsec 通信 | 両方開 | MACsec で保護したデータ | 平文の迂回 |
| 切断後 | 切断側だけ閉 | なし | 切断側を経由する MKA、MACsec、平文 |

### 6.2 端末

```mermaid
stateDiagram-v2
    [*] --> disconnected
    disconnected --> authenticating: 1) 接続 / 4) 再接続
    authenticating --> authenticated_waiting_mka: 最終 EAP 成功（KaY 起動）
    authenticating --> disconnected: auth_timeout 超過
    authenticated_waiting_mka --> sa_ready: 送受信 SA 有効
    sa_ready --> authenticated_waiting_mka: SA 無効化（対向喪失など）
    authenticating --> disconnected: 3) 切断 / 0) 終了
    authenticated_waiting_mka --> disconnected: 3) 切断 / 0) 終了
    sa_ready --> disconnected: 3) 切断 / 0) 終了
```

図の `authenticated_waiting_mka`、`sa_ready` は、表示上の `authenticated-waiting-mka`、`sa-ready` と同じ状態を指す。

## 7. 異常時の振る舞い

| 事象 | 外から見える振る舞い |
| --- | --- |
| 端末の認証が `auth_timeout` 内に成功しない（RADIUS 拒否・不達を含む） | 端末は認証を止めて `disconnected` に戻る。MKA は始めない。Switch のポートは閉じたまま |
| サーバー証明書の検証失敗（CA 不一致・サーバー名不一致） | EAP-TLS が失敗し、上と同じになる |
| 端末証明書の CN が A/B でない、または EAP Identity と不一致 | RADIUS が Access-Reject を返し、`decisions.log` に reject を残す |
| 片側だけ認証 | その側のポートだけが認可される。もう一方の端末を待たない |
| 対向の KaY がいない | `authenticated-waiting-mka` のまま、MKA の対向待ちを続ける（OSS に任せる） |
| 端末の標準入力が閉じた | メニューを無効にし、ログに残して動き続ける（停止は SIGTERM） |
| `rd-switch` が異常終了した | 開いていたポートは、リース（既定 10 秒）が切れたときに閉じる |
| `rd-switch` / `rd-radius` の正常停止 | Switch は全ポートを閉じる（転送は drop のまま）。RADIUS は要求処理を止める |
| 起動時の設定・秘密の誤り | ログに理由を出して終了する（Switch はポートを閉じてから終了する） |

## 8. 試験との対応

| ID | 基本設計上の確認点 | 対応する状態遷移 |
| --- | --- | --- |
| T01 | 未認可ポートで一般データが通らない。片側の認証はその側の認可だけを変える。未認可でも認証 EAPOL は使える | 未認可 → 片側認可（A のみ、B のみ） |
| T02 | 両側の最終 EAP 成功の後、MKA で両端の送受信 SA が成立する。データは MACsec で双方向に届き、回線上は暗号化されている。平文の迂回は届かない | 片側認可 → 両側認可 → MACsec 通信 |
| T03 | 片側の切断で、次の3点を分けて観測する: 端末自身の送信停止・SA 撤去、Switch の認可解除、Switch の転送停止。他方の認可は維持される。再認証で復帰する | MACsec 通信 → 片側認可 → 両側認可 |

判定基準と証跡は[テスト仕様書](test-spec.md)に従う。Switch の入力を確認できない方向は観測不足とする。端末の SA 消失や疎通停止だけで、Switch の遮断を合格にしない。

## 9. 基準構成で守れる範囲と残る限界

| 区分 | 内容 |
| --- | --- |
| 守れる範囲 | 未認可ポートからの一般データの遮断（Switch の機能に依存）。端末ごとに独立した証明書による相互認証（EAP-TLS 1.3、サーバー名照合）。A/B 間のデータの暗号化と厳格な受信検証（MACsec、リプレイ保護 window 0）。平文の迂回の禁止。切断時の対象ポートの認可解除 |
| IEEE 802.1X | Switch のポートアクセス制御と端末間の MKA。個別の認可と MKA・MACsec の透過を同時に使えるかは、製品選定時に確認する |
| IEEE 802.1AE | A/B 間のデータフレームを保護する。暗号化、受信検証、リプレイ制御は設定に依存する。今回の試験は通常通信の暗号化を中心に観測する |
| EAP-TLS / RADIUS | EAP-TLS は、証明書と秘密鍵の所持に基づく相互認証。UDP RADIUS 上の全属性の機密性は保証範囲外 |
| 残る限界 | 個別の証明書認証と、事前共有 CAK による MKA の対向確認は独立している（同じ CAK を持つ組であれば MKA は成立する）。端末の実行状態、802.1AR DevID としての適合、証明書失効時の既存接続の即時遮断は保証範囲外。Switch の遮断は商用機で未確認 |

## 10. Linux 補助 Switch と商用 Switch の区別

| 観点 | Linux 補助 Switch（B-L、予備確認） | 商用 Switch（B-C、評価対象） |
| --- | --- | --- |
| 実装 | `rd-switch`: Linux ブリッジ、組み込み hostapd、nftables | 製品の標準機能。固有コマンドは仮定しない |
| ポートの認可 | hostapd の認可イベントで、nft の集合 `auth_ports` を更新する | 製品の 802.1X ポート制御（auto、single-host 相当） |
| 転送の条件 | 両ポートとも認可済みのときだけ、MKA と MACsec を転送する。平文は常に遮断する | 同じ条件を製品の設定で満たせるかを確認する |
| fail-closed | 起動時は閉。異常終了時はリース切れで閉。正常終了時は全ポートを閉 | 認証失敗時・RADIUS 障害時の例外許可（guest/critical/fail-open など）を無効にし、初期値を記録する |
| 観測点 | nft の入出力カウンタ（転送後に数える）、ポートでの tcpdump | 認証セッション表、ログ、ポートカウンタ、ミラー（SPAN）またはタップ |
| 結果の扱い | 予備確認。商用機の合格には転記しない | 機種、FW、ライセンス、設定ごとに記録する |
| 状態 | VM で T01〜T03 を実施（[詳細設計書 11 章](detailed-design.md#11-実施状況)） | 未選定・未実施 |

商用 Switch で確認すること（同じ設定で同時に満たせること。満たせなければ、その機種での構成不成立として記録する）:

1. 802.1X Authenticator と EAP の RADIUS 中継（pass-through、Message-Authenticator の送信）。
2. ポート単位の独立した認可。
3. 未認可時の閉鎖と、例外許可の無効化。
4. 認可ポート間での MKA（EAPOL type 5）の透過。Switch 自身の MKA/MACsec 終端は無効にする。
5. 認可ポート間での MACsec（0x88E5）の透過。A/B 間で平文を中継しないこと。
6. EAPOL-Logoff による対象ポートの認可解除。再認証周期と Session-Timeout を記録する。
7. 試験用の観測点。ポートごとの入力と転送出力を、EAPOL、MKA、MACsec、平文に分けて観測できること。転送出力の観測点は、許可された転送を実際に数えることを先に確かめる。

## 11. 版管理

- この基本形（C 実装、基本設計、詳細設計、テスト仕様）の基準タグは `baseline-v0.1.0` とする。
- 以前の版で予定していた文書タグ `docs-v0.1.0` は作成していない（`baseline-v0.1.0` の作成時点で、origin にタグは1つもなかった）。
- 実測時は、対象コードのコミット SHA または実装タグと、使用した文書のタグを併記する。
- 既存タグの付け替えはしない。次の基準には新しいタグを付ける。

## 12. 現行実装・既存文書との差異

このセクションに記載する事実は、`baseline-v0.1.0` の作成時に、現行のファイルと照合して確認したものである。

| 対象ファイル | 記述 | 確認できた事実 |
| --- | --- | --- |
| `docs/basic-design.md`（改訂前） | 「実装と実機評価は未実施」 | C 実装はコミット 472780a で追加済み。Linux 補助 Switch による VM 予備確認を実施済み。商用機は未実施（本改訂で反映） |
| `docs/test-spec.md` | 「3件とも未実施」 | 商用 Switch（B-C）については現在も正しい。Linux 補助 Switch（B-L）の VM 予備確認は実施済み。テスト仕様書は判定基準として変更していない |
| `docs/basic-design.md`（改訂前）、`README.md`（改訂前） | 文書基準 `docs-v0.1.0` | そのタグは存在しない。基準は `baseline-v0.1.0` とする（11 章） |
| `docs/test-spec.md` の T01 | 「両側未認可、Aのみ認可、Bのみ認可の各状態」 | `tests/netns-lab.sh` は「A のみ」を A の接続、「B のみ」を A の切断後の B の接続で作る（B だけの状態のときは A は切断済み） |
| `docs/test-spec.md` の T03 | 「MKAの中継可否は製品・設定の観測結果として記録」 | Linux 補助 Switch は、両ポート認可を転送の条件にする（`config/switch-linux/port.nft` の `forward` チェーン）。そのため切断後は MKA も中継しない（VM 予備確認の観測は[詳細設計書 11 章](detailed-design.md#11-実施状況)） |

[テスト仕様書](test-spec.md) · [詳細設計書](detailed-design.md) · [README](../README.md) · [ノーマルラボ採用仕様](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/oss-baseline-spec.md) · [保証範囲と根拠](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/security-assurance-design.md)
