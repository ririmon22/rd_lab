# rd_lab 基本設計書

| 項目 | 内容 |
| --- | --- |
| 版 | TEAP とアテステーションの版（ブランチ `feature/teap-attestation`、2026-12-21）。スイッチ終端 MACsec の版（`feature/switch-terminated-macsec`）の EAP-TLS を EAP-TEAP に替え、端末の TPM によるアテステーションを認可の条件に加えた。MKA と MACsec の構成は変えていない。基準タグはまだ付けていない |
| 実装 | 役割別の C 実行ファイル `rd-supplicant`、`rd-radius`、`rd-switch`。ソースは `src/<役割>/`。役割ごとに配布物（tar）を作り、各物理 Linux 機に展開して起動する（[詳細設計書](detailed-design.md)） |
| 評価の状態 | 構成 A（商用 Switch）: 機種未選定で未実施。構成 B（Linux Switch 4 台構成）: 実機は未実施。予備確認として、VM の netns で自動試験（SM、P2、P3、TA）を実施（[TEAP の版の結果](teap-attestation-results.md)）。TPM は swtpm で、物理 TPM では未実施。旧体系の T01〜T11 の結果（[検査結果](test-results.md)）は端末間 MACsec の版のもので、この版の評価には使わない |
| 試験仕様 | [試験仕様書](testing/test-specification.md)（36 件）、[試験設計書](testing/test-design.md)、[試験実施手順書](testing/netns-test-procedure.md)。この体系ではまだ正式に実施していない。旧体系（T01〜T11）の結果は[検査結果](test-results.md) |

この文書は、外から見た振る舞いを定める。対象は、物理構成と配線、機器間のやり取り、操作、状態、ログ、試験との対応。内部の関数や処理手順、配布物のパス解決は[詳細設計書](detailed-design.md)に書く。

## 1. 目的

標準 OSS と商用 Switch で、次の 3 点を物理 LAN 上で確かめる。

1. 未認可ポートの一般通信を止められるか。
2. 認可後に、端末 A/B 間の通信を、端末と Switch の間の区間ごとに MACsec で保護できるか。
3. 切断時に、Switch が何を止めるか。

MACsec と MKA は、端末ごとに Switch のアクセスポートで終端する（スイッチ終端 MACsec）。端末 A と Switch、Switch と端末 B は、互いに独立した 2 つの区間で、CAK/CKN も SAK も別である。CAK/CKN は事前に配らず、端末ごとの EAP-TEAP の MSK から、接続のたびに導出する。

認可するのは、証明書の相互認証と、端末の TPM によるアテステーション（起動した構成が登録時と同じことの証明）の**両方**に成功した端末だけである。両方を 1 つの TEAP の中で行い、EAP-TLS の後に別の認証を足すことはしない。方式とメッセージは[アテステーション仕様](attestation-spec.md)に書く。

`baseline-v0.2.3` までの構成（PC 終端 MACsec）との違い:

| 観点 | 変更前（PC 終端） | 変更後（スイッチ終端） |
| --- | --- | --- |
| MACsec の区間 | 端末 A ↔ 端末 B の 1 区間。Switch は暗号化フレームを中継する | 端末 A ↔ Switch、Switch ↔ 端末 B の 2 区間。Switch で復号し、もう一方の区間の鍵で暗号化し直す |
| MKA の相手 | もう一方の端末 | Switch の、そのポートの KaY |
| Key Server | 端末どうしの選出 | Switch（`mka_priority` が端末より小さい） |
| CAK/CKN | 事前共有。A と B で共通 | 区間と EAP セッションごとに別。端末と Switch が MSK から導出し、ファイルには置かない |
| 暗号スイート | GCM-AES-128 | GCM-AES-256（全区間。GCM-AES-128 では通信しない） |
| ブリッジのポート | アクセス NIC（物理 NIC） | MACsec 仮想 NIC（`macsec-a`、`macsec-b`）だけ |
| 転送を許す条件 | 両ポートの認可 | 両ポートで、EAP 認証・認可・MKA・送受信 SA・リンク・暗号スイートがすべて成立 |
| Switch の中でのデータ | 暗号化されたまま（Switch も読めない） | **平文になる**（Switch を信頼する。9 章） |

## 2. 対象範囲

| 区分 | 内容 |
| --- | --- |
| 対象 | IEEE 802.1X によるポート単位の認証・認可（EAP-TEAP、TLS 1.2、RADIUS）。初回の認証と再認証のたびに行う、TPM 2.0 によるアテステーション。端末ごとの最終 EAP 成功の後に始める、端末と Switch の間の標準 MKA。その CAK/CKN の、TEAP の最終 MSK からの導出。アクセスポートごとの MACsec の終端（暗号化、厳格な受信検証、リプレイ保護）と、復号したデータの端末間の転送。切断・リンク断と再認証による復帰 |
| 配備 | Ubuntu 24.04 のビルド機で役割別の配布物を作り、各物理 Linux 機にコピーして起動する。実機ではソースの取得もビルドもしない |
| 試験 | 未認可ポートの遮断（TC-SEC-001）、認証後の MACsec 保護通信（TC-FUN-001）、切断時の Switch 遮断（TC-SEC-003）、アテステーションの判定（TC-ATT-001）ほか、計 36 件（[試験仕様書](testing/test-specification.md)）。主な環境は Ubuntu 24.04 の名前空間。物理 NIC・ケーブル・商用 Switch の評価には、名前空間の結果を使わない（[違い](testing/test-design.md#12-名前空間と実機の違い)） |
| 対象外 | 通信中の定期的なアテステーション、Event Log の検証、TLS 1.3 の TEAP（[調査結果](teap-tls13-investigation.md)）、MACsec の鍵の独自の導出・配送、VLAN/ACL の動的割り当て、端末間（エンドツーエンド）の MACsec、事前共有の CAK/CKN、証明書失効の即時反映、RADIUS アカウンティング |

## 3. システム構成と物理配線

### 3.1 構成 A: Linux 3 台＋商用 Switch（評価対象 B-C）

```mermaid
flowchart LR
    subgraph TA["端末A（Linux PC）"]
        A1["rd-supplicant<br/>access_if = NIC-A1"]
    end
    subgraph TB["端末B（Linux PC）"]
        B1["rd-supplicant<br/>access_if = NIC-B1"]
    end
    subgraph CS["商用Switch（機種未定）"]
        PA["ポートA<br/>802.1X auto<br/>MKA・MACsec 終端"]
        PB["ポートB<br/>802.1X auto<br/>MKA・MACsec 終端"]
        PR["ポートR<br/>802.1X なし・管理 VLAN"]
        MG["管理 IF（NAS）<br/>192.0.2.2/24"]
    end
    subgraph RS["RADIUS（Linux PC）"]
        R1["rd-radius<br/>listen_if = NIC-R1"]
    end
    A1 ===|"ケーブル1（アクセス回線A）"| PA
    B1 ===|"ケーブル2（アクセス回線B）"| PB
    R1 ===|"ケーブル3（RADIUS 回線）"| PR
    PR -.- MG
```

| 機器 | NIC（設定キー） | 接続先 | IP（例） | この NIC を通る通信 |
| --- | --- | --- | --- | --- |
| 端末 A | NIC-A1（`access_if`） | 商用 Switch ポート A（ケーブル1） | NIC には付けない（平文迂回の試験時だけ 198.18.40.11/24）。MACsec IF（rd-supplicant が作る `macsec0` など）に 198.18.30.11/24（`macsec_addr`） | 認証 EAPOL、MKA、MACsec、（試験用の平文） |
| 端末 B | NIC-B1（`access_if`） | 商用 Switch ポート B（ケーブル2） | 同上（.12） | 同上 |
| RADIUS | NIC-R1（`listen_if`） | 商用 Switch ポート R（ケーブル3） | 192.0.2.1/24（`listen_addr`。OS で設定） | RADIUS（UDP 1812） |
| 商用 Switch | ポート A / ポート B | 端末 A / 端末 B | なし | 認証 EAPOL、MKA、MACsec をポートごとに終端する |
| 商用 Switch | ポート R と管理 IF | RADIUS | 192.0.2.2/24（NAS の送信元。RADIUS の `nas_addr`） | RADIUS |

- ポート A とポート B は同じアクセス VLAN（A/B 用）に置き、その VLAN には Switch の IP を持たせない。ポート R は A/B と別の管理 VLAN に置き、NAS の IP はその VLAN に持たせる。VLAN 番号と設定方法は製品の用語に読み替える（10 章）。
- 製品に専用の管理ポート（OOB）があり、そこから RADIUS に届く場合は、ポート R の代わりに管理ポートを使ってよい。その場合も、RADIUS 回線は A/B のアクセス VLAN と分ける。

### 3.2 構成 B: Linux 4 台（Linux Switch による実機予備確認 B-L）

```mermaid
flowchart LR
    subgraph TA["端末A（Linux PC）"]
        A1["rd-supplicant<br/>access_if = NIC-A1"]
    end
    subgraph TB["端末B（Linux PC）"]
        B1["rd-supplicant<br/>access_if = NIC-B1"]
    end
    subgraph LS["Linux Switch（Linux PC、NIC 3 枚）"]
        SA["NIC-S1（port_a）<br/>nft netdev rd_lab"]
        SB["NIC-S2（port_b）<br/>nft netdev rd_lab"]
        MA["macsec-a（仮想 NIC）"]
        MB["macsec-b（仮想 NIC）"]
        BR["br0（rd-switch が作成）<br/>nft bridge rd_lab"]
        SR["NIC-S3（radius_if）<br/>192.0.2.2/24 = nas_addr"]
        SA ---|"復号・暗号化"| MA
        SB ---|"復号・暗号化"| MB
        MA ---|"平文"| BR
        MB ---|"平文"| BR
    end
    subgraph RS["RADIUS（Linux PC）"]
        R1["rd-radius<br/>listen_if = NIC-R1<br/>192.0.2.1/24"]
    end
    A1 ===|"ケーブル1（アクセス回線A）"| SA
    B1 ===|"ケーブル2（アクセス回線B）"| SB
    SR ===|"ケーブル3（RADIUS 回線、直結）"| R1
```

| 機器 | NIC（設定キー） | 接続先 | IP（例） | この NIC を通る通信 |
| --- | --- | --- | --- | --- |
| 端末 A | NIC-A1（`access_if`） | Linux Switch NIC-S1（ケーブル1） | 構成 A と同じ | 認証 EAPOL、MKA、MACsec、（試験用の平文） |
| 端末 B | NIC-B1（`access_if`） | Linux Switch NIC-S2（ケーブル2） | 構成 A と同じ | 同上 |
| Linux Switch | NIC-S1（`port_a`）、NIC-S2（`port_b`） | 端末 A、端末 B | なし（**ブリッジには入れない**） | 認証 EAPOL と MKA（組み込み hostapd が受ける）、MACsec（カーネルが検証・復号する）。ほかは入口で捨てる |
| Linux Switch | `macsec-a`、`macsec-b`（rd-switch が NIC-S1・S2 の上に作る仮想 NIC） | `br0` | なし（ブリッジ `br0` のポート） | 復号した端末のデータ。条件がそろったポートどうしだけで転送する |
| Linux Switch | NIC-S3（`radius_if`） | RADIUS NIC-R1（ケーブル3） | 192.0.2.2/24（`nas_addr`。OS で設定） | RADIUS |
| RADIUS | NIC-R1（`listen_if`） | Linux Switch NIC-S3 | 192.0.2.1/24（`listen_addr`） | RADIUS |

`rd-switch` は起動時に、NIC の役割と RADIUS への経路を確かめる。確認項目は次のとおりで、満たさなければポートを開かずに終了する。

- `port_a`、`port_b`、`radius_if` が存在し、互いに異なること。
- `nas_addr` が `radius_if` に付いていること。
- カーネルの経路表で、RADIUS 宛ての送信元が `nas_addr` になること。

組み込み hostapd は、RADIUS へのパケットを `radius_if` に束縛して `nas_addr` から送る。

### 3.3 管理用ネットワーク（両構成共通）

- 配布物と秘密のコピー、SSH での操作には、試験用ケーブル（1〜3）と別の管理用ネットワークを使ってよい。
- 管理用ネットワークは試験の経路に含めない。試験用アドレス（198.18.30.0/24、198.18.40.0/24、192.0.2.0/24）を管理用ネットワークへ経路付けしない。
- 端末 A/B が管理用ネットワークでもつながっている場合、その経路は Switch を通らない別経路になる。平文迂回の試験（TC-SEC-002）は、アクセス回線上の迂回（NIC-A1 ↔ NIC-B1）だけを対象にする。管理用ネットワークを抜いて試験するか、その経路が試験用アドレスに届かないことを試験前に確かめる。

### 3.4 役割と配布物

| 役割 | 配布物（実行ファイル） | 置く機器 | 責務 | 操作 |
| --- | --- | --- | --- | --- |
| 端末 A/B | `rd-supplicant`（A/B 共通。機体ごとの設定・証明書・秘密鍵で区別） | 端末 A、端末 B | EAP-TEAP で自端末を認証し、その中で TPM の Quote を示す。自端末の最終 EAP 成功後に、MSK から CAK/CKN を導出して Switch と MKA を始め、Linux MACsec で Switch までの区間を保護する。切断時は EAPOL-Logoff を送り、自身の KaY と SA を撤去する | 対話メニュー |
| RADIUS | `rd-radius`（FreeRADIUS のライブラリとモジュールを同梱） | RADIUS | EAP-TEAP の相手として端末証明書を検証し、アテステーションの証拠を判定し（Verifier）、両方から認可を決める | 非対話 |
| Linux Switch | `rd-switch` | Linux Switch（構成 B） | ポート単位の 802.1X 認可、EAP の RADIUS 中継、ポートごとの MKA（Key Server）と MACsec の終端、条件のそろったポート間のデータの転送、それ以外の遮断。カウンタによる観測点も持つ | 非対話 |
| 商用 Switch | 製品機能 | 構成 A | Linux Switch と同じ責務を、製品の標準機能で果たす | 製品の標準機能（固有コマンドは仮定しない） |
| 証明書・秘密の発行 | `scripts/pki.sh` | 発行用ホスト（ビルド機と兼ねてよい） | ラボ CA、端末・サーバー証明書、RADIUS 共有秘密を役割別に発行する（MKA の鍵は発行しない） | 発行時に 1 回 |
| 端末の登録 | `scripts/attest-enroll.sh` | 各端末（正しい状態で起動した直後） | TPM に EK と AK を作り、AK・EK の公開鍵、証明書の SHA-256、PCR の期待値を書き出す。RADIUS に置く（秘密は含まない） | 登録時に 1 回。起動部品を更新したらやり直す |

### 3.5 責務の分担

「認証できた」「認可した」「MKA が成立した」「MACsec で通信できる」は、別々の主体が別々に決める。どれか 1 つの成功を、ほかの成功の代わりにしない。

| 機能 | 何を決めるか | 実行する主体（端末側） | 実行する主体（Switch・RADIUS 側） | しないこと |
| --- | --- | --- | --- | --- |
| 認証 | 相手が、信頼する CA の証明書と秘密鍵を持つか（TEAP の外側の TLS の相互認証） | wpa_supplicant の Supplicant（`rd-supplicant` の中） | FreeRADIUS（`rd-radius` の中）が検証する。hostapd の Authenticator は EAP を中継し、結果を受け取るだけ | データを保護しない。CAK/SAK は作らず、その元になる MSK だけを両端に残す |
| アテステーション | 端末が登録した TPM を持ち、登録時と同じ構成で起動しているか | `rd-supplicant` の内側方式 RDATTEST（自作）が、TPM に Quote を作らせて送るだけ。合否は決めない | `rd-radius` の Verifier（自作のモジュール `rlm_rd_teap`）が、登録と照合して合否を決める | 起動後の変化は見ない。Switch は関わらない（中身も見えない） |
| 認可 | そのポートの端末に、接続を許すか | —（自端末の最終 EAP 成功を確かめるだけ） | RADIUS が、CN と Identity の規則、アテステーションの合格、TEAP の Crypto-Binding と Result がそろったときだけ Accept にし、hostapd がポートを Authorized にする | **転送は許さない**。認可は KaY を始める条件の 1 つ |
| MKA（KaY） | 同じ EAP セッションの MSK から CAK/CKN を導出した相手が今いるか。どの SAK を使うか | wpa_supplicant の KaY | hostapd の KaY（ポートごとに 1 つ）。Key Server として SAK を作り、配り、更新する | 端末の証明書は見ない。データの暗号化はしない |
| MACsec | フレームの暗号化・復号、完全性の検証、リプレイの判定 | Linux カーネル（`macsec0`） | Linux カーネル（`macsec-a`、`macsec-b`） | 相手がだれかを判断しない。鍵は KaY から渡される |
| Linux カーネル | 上の MACsec に加え、ブリッジでの転送と nftables の規則の実行 | NIC、`macsec0` | 物理 NIC の入口で平文を捨てる（netdev）。許可されたポート間だけ転送する（bridge）。リースの期限切れで許可を消す | 許可の判断はしない（規則と集合は `rd-switch` が書く） |
| hostapd（組み込み） | — | — | 認証用インターフェース（Authenticator・RADIUS クライアント）と、KaY 用インターフェース（MKA・カーネルへの SA の設定）。同じプロセスで、別々に動く | 端末間の転送を決めない。認証の結果から KaY を始めない（`rd-switch` が始める） |
| rd-switch（自作） | 転送を許すか | — | hostapd の認証・認可・MKA・SA と、NIC のリンク、カーネルの暗号スイートを読み、全部そろったポートだけに転送を許す。どの EAP セッションの鍵で KaY を動かすか、仮想 NIC とブリッジの用意、リースの更新 | 暗号、EAP、鍵導出、MKA のプロトコル処理は自作しない。鍵の値は読まない |

## 4. 通信の経路と終端

| 通信 | 通るケーブル・機器 | 終端 | 内容 |
| --- | --- | --- | --- |
| 認証 EAPOL（EtherType 0x888E、type 0/1/2） | ケーブル1（または2）、Switch のポート A（または B） | 端末のサプリカント ↔ Switch の Authenticator（ポートごと） | EAPOL-Start、EAP-Request/Response、EAPOL-Logoff。未認可でも受け付ける。もう一方の端末へは転送しない |
| EAP-TEAP（TLS 1.2） | 端末 → ケーブル1/2 → Switch → ケーブル3 → RADIUS | 端末 ↔ RADIUS | Phase 1 で証明書の相互認証、Phase 2 でアテステーションと Crypto-Binding。Switch は中継するだけ（pass-through。EAPOL と RADIUS の EAP-Message の詰め替え） |
| RADIUS（UDP 1812） | ケーブル3（構成 A はポート R と管理 VLAN、構成 B は NIC-S3 ↔ NIC-R1） | Switch の NAS（`nas_addr`）↔ RADIUS（`listen_addr`） | Access-Request / Challenge / Accept / Reject。Message-Authenticator 必須。Access-Accept は MSK（MS-MPPE-Recv-Key・Send-Key。共有秘密で暗号化）と EAP Session-Id（EAP-Key-Name）を運ぶ |
| MKA（EAPOL type 5、宛先 01:80:C2:00:00:03） | ケーブル1（または2）だけ | 端末の KaY ↔ Switch の、そのポートの KaY | EAP セッションの MSK から導出した CAK/CKN で対向を確かめ、Switch が SAK を配る。もう一方の端末へは転送しない |
| MACsec（EtherType 0x88E5） | ケーブル1（または2）だけ | 端末の Linux カーネル ↔ Switch の Linux カーネル | GCM-AES-256 による暗号化と、厳格な受信検証。Switch は復号し、もう一方の区間の SAK で暗号化し直して送る |
| 復号した端末のデータ | Switch の中（`macsec-a` ↔ `br0` ↔ `macsec-b`） | Switch の中だけ | 両ポートの条件がそろっている間だけ転送する。ケーブルには出ない |
| 平文の一般データ | ケーブル1/2 → Switch の NIC の入口 | 入口で捨てる | 認可の前でも後でも受け付けない（MACsec の迂回を防ぐ） |

```mermaid
sequenceDiagram
    participant A as 端末A
    participant S as Switch（商用 / Linux）
    participant R as RADIUS
    participant B as 端末B
    A->>S: EAPOL-Start（ケーブル1）
    S->>A: EAP-Request/Identity
    A->>S: EAP-Response/Identity
    S->>R: Access-Request（ケーブル3、EAP-Message、EAP-Key-Name の要求）
    R-->>A: TEAP Phase 1: TLS 1.2 のトンネル、証明書の相互認証（以下、Switch が EAPOL と RADIUS で中継）
    R-->>A: TEAP Phase 2: CHALLENGE（nonce、PCR の選択、AK・EK 向けの資格情報）
    A-->>R: EVIDENCE（TPM の Quote、署名、PCR の値）
    Note over R: アテステーションの判定（不合格ならここで Access-Reject）
    R-->>A: Crypto-Binding、Result（双方向）
    Note over R: 最終判定（条件がすべてそろったときだけ受理）
    R->>S: Access-Accept（MSK-A、EAP Session-Id-A）
    S->>A: EAP-Success
    Note over S: ポートAだけを認可し、ポートAの KaY を起動（転送はまだ止めたまま）
    Note over A: 自端末の最終 EAP 成功を確認して KaY を起動
    Note over A,S: それぞれが MSK-A から CAK/CKN-A を導出
    A->>S: MKA（CAK/CKN-A）
    S->>A: MKA（Switch が Key Server。SAK-A を配る）
    Note over A,S: 区間 A の送受信 SA 成立。ポートAの転送を許可
    Note over B,S: B も独立に同じ手順（MSK-B、CAK/CKN-B、SAK-B。A を待たない）
    A->>S: MACsec（SAK-A）
    Note over S: 復号 → macsec-a → br0 → macsec-b → 暗号化
    S->>B: MACsec（SAK-B）
```

### 4.1 認証から SA までの鍵の流れ

鍵は、認証のたびに、次の順に作られる。A と B の流れは独立している。

```mermaid
flowchart TB
    TLS["TEAP の外側の TLS 1.2<br/>端末 ↔ RADIUS"] -->|"session_key_seed"| IMCK["TEAP の鍵（S-IMCK、CMK）<br/>CMK で Crypto-Binding を確かめる"]
    ATT["アテステーションの内側の鍵<br/>資格情報の秘密、nonce、トンネルの値から導出"] -->|"内側の MSK・EMSK"| IMCK
    IMCK --> MSK["最終の MSK（64 バイト）と EAP Session-Id（13 バイト）<br/>端末と RADIUS が、それぞれ計算する"]
    MSK -->|"端末の中"| KT["端末: CAK・CKN を導出"]
    MSK -->|"Access-Accept<br/>MS-MPPE-Recv/Send-Key、EAP-Key-Name"| KS["Switch: CAK・CKN を導出"]
    KT <-->|"MKA: CKN と ICV で、同じ鍵を持つ相手か確かめる"| KS
    KS -->|"KEK で包んだ SAK（256 bit）"| KT
    KT --> SAT["端末カーネルの SA（macsec0）"]
    KS --> SAS["Switch カーネルの SA（macsec-a / macsec-b）"]
```

| 鍵 | 長さ | 作る人 | 寿命 |
| --- | --- | --- | --- |
| 内側の MSK・EMSK | 各 512 bit | 端末と RADIUS（rd_lab の内側方式。資格情報を解けた TPM の端末だけが同じ値になる） | TEAP の Crypto-Binding への入力にだけ使い、すぐ消す |
| MSK | 512 bit | 端末と RADIUS（TEAP の S-IMCK から OSS が導出）。Switch には RADIUS が渡す | EAP セッション。再認証の開始、切断、認可の取り消しで消える |
| EAP Session-Id | 13 バイト | 同上（`0x37` と、TLS の tls-unique の 12 バイト）。鍵の名前で、秘密ではない | 同上 |
| CAK、CKN | 各 128 bit | 端末と Switch が、MSK の先頭 16 バイト、両者の MAC、Session-Id から別々に導出する | 1 つの EAP セッション。再認証に成功すると作り直す |
| KEK、ICK | 各 128 bit | 端末と Switch が CAK から導出する | CAK と同じ |
| SAK | 256 bit | Switch（Key Server）が作り、KEK で包んで配る | MKA の動作中。PN が尽きる前や参加者の変化で更新する。CAK は変わらない |

- **CAK/CKN の更新**は新しい認証でだけ起こる。**SAK の更新**は、同じ CAK のまま接続中に起こる。両者は別のもの。
- RADIUS の内部にある EMSK は、Switch に渡さない。
- Session-Id は、TLS の legacy_session_id、RADIUS の State、Acct-Session-Id のどれとも別のもの。
- SAK は 256 bit だが、それを守る CAK と KEK は 128 bit。使っている版の OSS が、EAP から導出する CAK を 128 bit に固定しているため。全体の強度を 256 bit とは言えない。
- アテステーションの成功は、2 通りで認可に結び付く。Verifier の判定と、内側の鍵が Crypto-Binding に入ること。後者により、EK と AK を持たない機体は、判定をすり抜けても TEAP が成立しない。
- 根拠: RFC 9930（TEAP の鍵、Crypto-Binding、MSK、Session-Id）、RFC 5705（トンネル固有の値の exporter）、RFC 7268 2.2（EAP-Key-Name）、RFC 5247（EMSK の扱い）。IEEE 802.1X の本文は確認しておらず、導出の計算は OSS の実装と、別に書いた計算との一致で確かめた（[実施結果](phase2-phase3-results.md)の P2-04）。

## 5. 外部インターフェース

### 5.1 端末 A/B のメニュー（対話はサプリカントだけ）

起動: `sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf`（A と B は同じ実行ファイル。設定の `identity`、`access_if`、`macsec_addr`、`bundle` が異なる）

```
=== rd-supplicant A (enp1s0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| 番号 | 操作 | 外から見える結果 |
| --- | --- | --- |
| 1 | 接続 | アクセス NIC で EAP-TEAP を始める（途中で TPM を使う）。自端末の最終 EAP 成功後にだけ MKA を始める。`auth_timeout`（既定 30 秒）内に成功しなければ認証を止め、MKA は始めない |
| 2 | 状態 | 端末の状態、認証状態、KaY（参加者、対向数、鍵サーバー、送受信 SA 数）、MACsec のポリシー、MACsec IF 名を 1 回表示する |
| 3 | 切断 | EAPOL-Logoff を送り、KaY を止め（MACsec IF と SA を撤去）、認証を止める |
| 4 | 再接続 | 3 の後に 1 を行う |
| 0 | 終了 | Logoff を送らずに止めて終了する |

端末の状態は次の 4 つで、「2) 状態」とログ（`state: X -> Y`）で外から確かめられる。

| 状態 | 意味 |
| --- | --- |
| `disconnected` | 認証を動かしていない |
| `authenticating` | EAP 認証中。最終 EAP 成功をまだ確認していない |
| `authenticated-waiting-mka` | 自端末の最終 EAP 成功を確認した。Switch との送受信 SA はまだそろっていない（対向待ちを含む） |
| `sa-ready` | Switch との送信 SA と受信 SA がどちらも有効。**もう一方の端末と通信できることは意味しない**（相手がいなくても、1 台だけで `sa-ready` になる） |

### 5.2 Switch と RADIUS の非対話運転

| 役割 | 起動 | 停止 | 標準入力・メニュー |
| --- | --- | --- | --- |
| RADIUS | `sudo /opt/rd-radius/bin/rd-radius /etc/rd_lab/rd-radius.conf [KEY=VALUE...]` | SIGTERM / SIGINT（Ctrl-C） | 読まない。メニューなし |
| Linux Switch | `sudo /opt/rd-switch/bin/rd-switch /etc/rd_lab/rd-switch.conf [KEY=VALUE...]` | SIGTERM / SIGINT | 読まない。メニューなし |
| 商用 Switch | 製品の標準設定 | 製品の手順 | — |

展開先 `/opt/<役割>` と設定の場所は例であり、どこに展開してもよい。どちらもフォアグラウンドで動き、状態を端末と `log_dir` のファイルへ同時に出す。設定を変えるときは再起動する（RADIUS は SIGHUP による再読み込みをしない）。

### 5.3 外から観測できる状態とログ

| 機器 | 観測できるもの | 場所 |
| --- | --- | --- |
| 端末 | 操作、状態遷移、EAP の成功・失敗、KaY の起動・停止、MACsec IF の作成 | 端末出力と `log_dir/supplicant-<ID>-<時刻>.log` |
| 端末・Linux Switch・RADIUS | 判定用の事象ログ: `事象 段階=… 対象=… 結果=… 理由=…`。端末は EAP-TEAP の成功・失敗・タイムアウト、アテステーションの応答または応答できない理由と取得できた理由（サーバー証明書の検証、TLS アラート）、MKA の開始、対向と送受信 SA の変化、切断と契機。Switch はポートの認可・解除と契機、MKA と送受信 SA の変化、転送の許可・遮断とその時の条件、802.1X 認証の結果、RADIUS の再送・応答なし。RADIUS はアテステーションの判定と理由、認可と認証の判定の理由。時刻と端末 MAC で同じ接続を突き合わせる（[詳細設計書 3.3](detailed-design.md#33-事象ログ試験の判定用)）。秘密の値は出さない | 各役割のログ、`run_dir/decisions.log` |
| 端末 | 組み込み wpa_supplicant のログ（INFO 水準。鍵は出さない） | `log_dir/supplicant-<ID>-wpa-<時刻>.log` |
| 端末 | カーネルの MACsec 設定と SA、アクセス NIC 上のフレーム | `ip macsec show`、`tcpdump -i <access_if>` |
| Linux Switch | 起動時の NIC と RADIUS 経路の確認結果、ポートの認可・解除（`port <NIC> authorized (station ..)` など）、KaY の開始・停止、MKA の状態、転送の許可・遮断（`port <NIC> forwarding allowed via macsec-a (eap=yes authorized=yes mka=yes sa=yes link=yes aes256=yes)` など）、hostapd の INFO ログ、停止 | 端末出力と `log_dir/switch-<時刻>.log` |
| Linux Switch | 転送を許したポートの集合、ポート・種別ごとのカウンタ | nftables の `bridge rd_lab`（`forward_ports`、復号後のデータの `in_/out_<a|b>_data`）と `netdev rd_lab`（NIC の入口の `in_<a|b>_<eapol|mka|macsec|plain>`。`plain` は捨てた数）。配布物の `tools/switch-observe.sh` で読む |
| Linux Switch | 区間ごとの MACsec の設定・SA・受信統計 | `ip -s macsec show`（`macsec-a`、`macsec-b`） |
| Linux Switch | アクセス NIC 上のフレーム（暗号化されたもの）と、復号後のフレーム | `tcpdump -i <port_a / port_b>`、`tcpdump -i macsec-a` / `macsec-b` |
| RADIUS | 起動（待ち受けアドレス、libdir、dictdir）、`Login OK` / `Login incorrect`、停止 | 端末出力と `log_dir/radius-<時刻>.log` |
| RADIUS | 最終判定（利用者、NAS、ポート、端末 MAC、判定の理由）、証明書検証後の、CN とアテステーションによる認可（`authz` 行。証明書の CN・発行者・有効期限・シリアル） | `run_dir/decisions.log` |
| 商用 Switch | 認証セッション表、ポートの認可状態、ログ、ポートカウンタ、ミラー | 製品の標準機能（10 章の確認項目） |

### 5.4 設定と秘密

- 秘密を含まない設定は機体ごとの `key=value` ファイルで、配布物の `etc/*.conf.example` から作る。NIC 名、試験用 IP、NAS と RADIUS のアドレス、秘密の場所、ログ出力先を指定する。起動引数の `KEY=VALUE` で上書きできる。
- OSS 用のテンプレートと静的な raddb は配布物の中にあり、既定では実行ファイルの位置から見つける。
- 秘密は `scripts/pki.sh` が `secrets/` に役割別バンドルとして作る。端末の秘密鍵、RADIUS の秘密鍵、RADIUS 共有秘密がこれに当たる。MKA の CAK/CKN はファイルにせず、各プロセスのメモリーだけに持つ。
- 秘密バンドルは、配布物とは別に、必要な機器にだけコピーする。
  - 端末 A には `a/`、端末 B には `b/`、RADIUS には `radius/`、Linux Switch には `switch/`（RADIUS 共有秘密）を置く。
  - 端末は自分の区間の鍵だけを導出でき、もう一方の区間の鍵は知りえない。
  - 商用 Switch には共有秘密だけを手で設定する。
- 秘密を含まない生成物（ログ、試験結果、設定例）のモードは 0755/0644 とし、一般ユーザーが読めるようにする。
- 端末の AK と EK の秘密鍵は TPM の中だけにある。RADIUS に置く登録（`attest_registry`）は公開鍵と期待値で、秘密ではないが、書き換えられると判定が変わるので、root だけが書けるようにする。
- 秘密ファイルのモードは 0700/0600 とする。group/world から読めるファイルは、各実行ファイルが読み込みを拒否する。
- 秘密の実値は、配布物、Git、ログ、パケット捕捉、展開済み設定ファイルに出さない。

## 6. 状態の遷移

### 6.1 システム全体（認可から切断までの流れ）

```mermaid
stateDiagram-v2
    [*] --> 両側遮断: 起動（両ポートの転送を止める）
    両側遮断 --> 片側だけ許可: A（または B）で 認証・認可・MKA・SA・リンクが成立
    片側だけ許可 --> 両側許可: 他方でも成立（待ち合わせなし）
    両側許可 --> 片側だけ許可: 片側の Logoff・リンク断・MKA の対向喪失・SA の無効化
    片側だけ許可 --> 両側遮断: もう一方も不成立
```

ポートごとの状態は、次の順に進む。どの段階でも、端末間の転送は「両側許可」のときだけである。

| ポートの状態 | 認証・認可 | KaY（Switch 側） | 送受信 SA | そのポートの転送 |
| --- | --- | --- | --- | --- |
| 未認可 | なし | 止まっている | なし | 遮断 |
| 認可済み・MKA 待ち | 済み | 動いている | なし | 遮断 |
| 許可 | 済み | Live Peer あり | 送受信とも有効 | 許可 |
| 許可の後に MKA だけ失敗 | 済みのまま | 対向喪失 | なし | 遮断（MKA が戻れば、再認証なしで許可に戻る） |
| 切断・リンク断の後 | 取り消し | 止める | なし | 遮断（再認証が要る） |

| システムの状態 | A/B 間で通るもの | 通らないもの |
| --- | --- | --- |
| 両側遮断 | なし | すべて |
| 片側だけ許可 | なし（許可側の MACsec は Switch で復号されるが、そこで止まる） | すべて |
| 両側許可 | MACsec で受け取り、検証に通ったデータ | ケーブルに直接流した平文、タグ付きフレーム、認証 EAPOL、MKA、偽の MACsec |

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

### 6.3 認可と切断時の、外から見える動作

| 事象 | 端末（切断側） | Switch | 端末（他方） |
| --- | --- | --- | --- |
| 片側の認証成功 | `authenticated-waiting-mka` → `sa-ready`（Switch と MKA が成立する。他方を待たない） | その側のポートだけ認可し、KaY を始める。SA の成立後に、その側だけ転送を許す。他方が不成立なので A/B 間は通らない | 変化なし |
| 両側の認証成功 | `sa-ready` | 両ポートの転送を許す。復号して、もう一方の区間の鍵で暗号化し直す | `sa-ready` |
| 3) 切断 | EAPOL-Logoff を送る。MACsec IF と SA を撤去し、送信を止める。`disconnected` | Logoff を受けて対象ポートの認可を外し、その場で転送を止め、KaY を止める（SA も消える） | **変化なし**（`sa-ready` のまま。Switch との区間は独立している）。相手からのデータだけが届かなくなる |
| 1) 接続（復帰） | 再認証。MKA 成立後に `sa-ready` | 対象ポートを再び認可し、SA の成立後に転送を許す | `sa-ready` のまま |
| ケーブルを抜く・ばたつく（Logoff なし） | 送信できない | リンクの変化を見つけ（0.2 秒ごと。短い断もカーネルの変化回数で分かる）、転送を止めて認可を取り消す | 変化なし |
| ケーブルを戻す | 操作なしで再認証される（名前空間で約 8 秒） | 再認証の後に転送を許す | 変化なし |
| 端末のプロセスが落ちる（リンクは UP） | MKPDU が止まる | MKA の対向喪失（6 秒）で SA を消し、転送を止め、認可も取り消す | 変化なし |

切断の試験（TC-FUN-003・TC-SEC-003）では、端末自身の送信停止・SA 撤去と、Switch の認可解除・転送停止を区別する。Switch の判定は、Switch の入力と出力の観測による（8 章）。

## 7. 異常時の振る舞い

| 事象 | 外から見える振る舞い |
| --- | --- |
| 端末の認証が `auth_timeout` 内に成功しない（RADIUS 拒否・不達を含む） | 端末は認証を止めて `disconnected` に戻る。MKA は始めない。Switch のポートは閉じたまま |
| サーバー証明書の検証失敗（CA 不一致・サーバー名不一致） | TEAP の TLS が失敗し、上と同じになる。アテステーションには進まない |
| 端末証明書の CN が A/B でない、または EAP Identity と一致しない | RADIUS が Access-Reject を返し、`decisions.log` に `authz`（拒否と理由）と reject を残す |
| アテステーションの不合格（PCR の値、Quote の署名・nonce、登録した AK・証明書が違う） | RADIUS が Access-Reject を返し、理由を自分のログと `decisions.log` に残す。端末には理由は伝わらない。ポートは閉じたまま、MKA も始めない |
| アテステーションの応答が `attest_timeout`（既定 10 秒）を過ぎた、または来ない | 遅れた応答は拒否する。来なければ RADIUS は受理せず、端末は `auth_timeout` で `disconnected` に戻る |
| 端末の TPM がない、AK・EK がない | 端末は理由をログに出して応答しない。認可されない |
| RADIUS の登録ファイルに誤りがある | `rd-radius` は行番号と理由を出して起動しない |
| RADIUS が応答しない（停止・回線断） | Switch は RADIUS 要求を再送し、応答がなければ「応答なし」を記録する。新しい認証は成立せずポートは閉じたまま、端末は `auth_timeout` で `disconnected` に戻る。認可済みのポートと確立済みの MACsec は、再認証がないので続く設計（この版では未確認）。端末間 MACsec の版の QEMU 4 台の予備確認では、RADIUS を戻した直後の端末 A の初回接続が失敗し、2 回目で成功した（[検査結果 4 章](test-results.md#4-t06-radius-停止後の新規接続と既存通信)） |
| 片側だけ認証 | その側のポートだけが認可され、端末は 1 台だけで `sa-ready` になる。A/B 間は通らない |
| RADIUS の応答に MSK か EAP-Key-Name がない、長さが違う | 認証と認可は成功するが、Switch は KaY を始めず、転送は遮断のまま。端末は約 12 秒待って認証からやり直し、`3) 切断` まで繰り返す |
| 端末と Switch で CAK か CKN が違う（MSK か Session-Id の不一致） | 認証と認可は成功するが、MKA が成立しない。端末は `authenticated-waiting-mka` になり、転送は遮断のまま。約 12 秒でやり直す |
| 端末か Switch の暗号スイートが GCM-AES-256 でない | 転送しない。端末は自分から切断して `disconnected` に戻る |
| MKA の対向喪失（端末の停止、MKPDU の欠落） | その区間の SA が消え、転送を止める。認可を取り消し、端末は認証からやり直す（新しい鍵になる）。もう一方の区間は変わらない |
| 端末の標準入力が閉じた | メニューを無効にし、ログに残して動き続ける（停止は SIGTERM） |
| 設定の NIC 名が存在しない | `rd-supplicant` は `access_if ... not found`、`rd-switch` は `access NIC ... not found` を出して起動しない |
| Linux Switch で `nas_addr` が `radius_if` にない、または RADIUS への経路が別の送信元を使う | `rd-switch` は理由をログに出し、ポートを開かずに終了する |
| RADIUS で `listen_addr` が `listen_if` にない | `rd-radius` は理由をログに出して終了する |
| RADIUS の同梱ライブラリ・モジュールが見つからない | `rd-radius` は FreeRADIUS のエラーを出して終了する（配布物の `lib/` を確認する） |
| `rd-switch` が異常終了した | 許していた転送は、リース（既定 10 秒）が切れたときに止まる。それまではカーネルに残った SA で通信が続く。NIC の入口の平文の破棄は残る |
| `rd-switch` を起動し直した | 残っていた仮想 NIC を SA ごと作り直し、全ポートの転送を止めた状態から始める。端末は操作なしで再認証される（名前空間で約 4 秒） |
| `rd-switch` / `rd-radius` の正常停止 | Switch は全ポートの転送を止め、仮想 NIC を削除する（nftables の規則は残り、平文は捨てたまま）。RADIUS は要求処理を止める |
| 起動時の設定・秘密の誤り | ログに理由を出して終了する（Switch はポートを閉じてから終了する） |

## 8. 試験との対応

| ID | 基本設計上の確認点 | 対応する状態遷移 | 主な観測場所 |
| --- | --- | --- | --- |
| TC-SEC-001、TC-FUN-002 | 未認可ポートで一般データが通らない。片側の認証はその側の認可・MKA・転送だけを変える。未認可でも認証 EAPOL は使える | 両側遮断 → 片側だけ許可（A のみ、B のみ） | Switch の `forward_ports`、NIC の入口と仮想 NIC のカウンタ |
| TC-FUN-001、TC-SEC-002・009 | 区間ごとに、最終 EAP 成功の後、端末と Switch の送受信 SA が成立する。A/B 間のデータが双方向に届く。両方のケーブル上は暗号化されている。平文の迂回は Switch の入口で捨てられる | 片側だけ許可 → 両側許可 | 端末と Switch の状態とカーネル MACsec、ケーブル上のフレーム、`macsec-a`・`macsec-b` の復号後のフレーム |
| TC-ATT-001〜004 | アテステーションに合格した端末だけが認可される。合格の前と不合格の後は、ポートも MKA も始まらない | 両側遮断のまま、または両側許可 → 片側だけ許可 | RADIUS のログ、Switch の `forward_ports`、アクセス回線の捕捉 |
| TC-FUN-003、TC-SEC-003 | 片側の切断で、次の 3 点を分けて観測する: 端末自身の送信停止・SA 撤去、Switch の認可解除、Switch の転送停止。他方の認可・MKA・SA は維持される。再認証で復帰する | 両側許可 → 片側だけ許可 → 両側許可 | 端末の状態、Switch の認可と `forward_ports`、NIC の入口と仮想 NIC のカウンタ |

基本の状態遷移に当たる項目だけを挙げた。全 36 件の判定基準は[試験仕様書](testing/test-specification.md)、操作は[試験実施手順書](testing/netns-test-procedure.md)に従う。Switch の入力を確認できない方向は観測不足とする。端末の SA 消失や疎通停止だけで、Switch の遮断を合格にしない。

## 9. 基準構成で守れる範囲と残る限界

| 区分 | 内容 |
| --- | --- |
| 守れる範囲 | 未認可ポートからの一般データの遮断（Switch の機能による）。端末ごとに独立した証明書による相互認証（TEAP の TLS 1.2、サーバー名照合）。登録した TPM を持ち、登録時と同じ PCR の値で起動した端末だけの認可。端末と Switch の間の各区間での、データの暗号化と厳格な受信検証（MACsec、リプレイ保護 window 0）。片方の区間の鍵が漏れても、もう一方の区間の鍵は別であること。アクセス回線上の平文迂回の禁止。切断・リンク断での対象ポートの認可解除 |
| IEEE 802.1X | Switch のポートアクセス制御と、端末と Switch の間の MKA。個別の認可と MKA・MACsec の終端を同時に使えるかは、製品選定時に確かめる |
| IEEE 802.1AE | 端末と Switch の間のデータフレームを、区間ごとに保護する。暗号化、受信検証、リプレイ制御は設定に依存する。GCM-AES-256 による暗号化、改変・再提示・未知の SCI のフレームの Switch での破棄、区間ごとに独立した SAK の更新を、名前空間で確かめた（SM-06、SM-12、SM-13。[詳細設計書 11 章](detailed-design.md#11-実施状況)）。再認証による CAK/CKN の切り替えも確かめた（P2-06）。実機では未確認 |
| TEAP / RADIUS | TEAP の外側の TLS は、証明書と秘密鍵の所持に基づく相互認証。TLS は 1.2 で、組み込む OSS の TEAP が 1.3 の鍵導出に対応していないため（[調査結果](teap-tls13-investigation.md)）。暗号スイートは ECDHE-ECDSA-AES256-GCM-SHA384 だけにし、前方秘匿性がある。UDP RADIUS 上の全属性の機密性は保証範囲外。**この回線の Access-Accept は MSK を運ぶ**。守るのは共有秘密による暗号化（RFC 2548）だけなので、回線を盗聴され、かつ共有秘密が漏れると、MACsec の鍵が分かる。RADIUS 回線（ケーブル3）は試験用の閉じた回線とする |
| 配備 | 配布物はビルド機と同じ CPU アーキテクチャと OS 版（Ubuntu 24.04）が対象。OS の共有ライブラリ（OpenSSL など）は実機側のパッケージを使うので、その版はビルド機と実機で異なりうる（`DEPENDS.txt` にビルド機の版を記録する） |
| 信頼の前提 | **Switch はデータを平文で扱う**。端末間 MACsec の版と違い、Switch が乗っ取られると、データの盗聴と改変を端末は検出できない。Switch は両区間の鍵をメモリーに持つので、Switch の機体の保護が必要。RADIUS サーバーも、全端末の MSK を知る |
| 残る限界 | 1 つのポートで使えるのは 1 台だけ。同じ線に 2 台目をつなぐと、転送はされないが、使用中の端末の通信が再認証で途切れることがある。端末の実行状態、802.1AR DevID としての適合、証明書失効時の既存接続の即時遮断は保証範囲外。管理用ネットワークなど、Switch を通らない別経路は試験の対象外。Switch の遮断は商用機でも物理の Linux Switch でも未確認（名前空間の予備確認だけ）。アテステーションが見るのは、選んだ PCR（既定 0、2、4、7）に記録された起動の部品だけ。起動後のプロセス、実行ファイル、設定の変化は、PCR に記録されないので検出しない。EK が本物の TPM のものかは登録のときに確かめず、swtpm の結果はハードウェアの保護を示さない（[アテステーション仕様 7 章](attestation-spec.md#7-保証しないこと)） |

## 10. 商用 Switch の選定時に確認する項目

機種は未定。次の項目が**同じ設定で同時に**成り立つことを、製品資料と実機で確かめる。どれかが成り立たない場合は、その機種での構成不成立として記録する。

| 区分 | 確認項目 | 確かめ方・記録すること |
| --- | --- | --- |
| 個別認可 | 802.1X Authenticator と EAP の RADIUS 中継（pass-through、Message-Authenticator の送信） | `decisions.log` に A/B が別々に記録されること |
| 個別認可 | ポート単位の独立した認可（single-host 相当。一方の認証が他方に影響しない） | A だけ認証したとき、ポート B が未認可のままであること |
| 個別認可 | 未認可時の閉鎖と、例外許可（guest / critical / fail-open など）の無効化 | 初期値と設定値を記録する |
| 個別認可 | EAPOL-Logoff による対象ポートの認可解除。再認証周期、Session-Timeout、リンクダウン時の扱い | 設定値と、Logoff から認可解除までの時間を記録する |
| MKA と MACsec の終端 | アクセスポート（ホスト向けのポート）での MACsec の終端に対応し、ライセンスを満たすこと。暗号スイート GCM-AES-256、暗号化あり、受信検証 strict、リプレイ保護 window 0 | 設定値と、ポートごとの MACsec の統計を記録する |
| MKA と MACsec の終端 | 802.1X の EAP の MSK から CAK/CKN を導出する方式の MKA を使えること。RADIUS に EAP-Key-Name を要求し、Access-Accept の値を CKN の導出に使うこと | できなければ、CAK の導出方式の違いとして構成不成立と記録する |
| MKA と MACsec の終端 | Switch が Key Server になること（端末の優先度は 255）。端末 A と B の SAK が別であること | 端末の `ip macsec show` の鍵識別子が A と B で違うこと |
| MKA と MACsec の終端 | MKA が成立するまで通信を許さない設定（must-secure 相当）。平文を受け付けないこと、MKA をもう一方の端末へ転送しないこと | 認可済みで MKA が不成立のとき（鍵の不一致）に、データも平文も通らないこと |
| RADIUS への到達性 | NAS の送信元アドレス（RADIUS の `nas_addr` と一致すること）、RADIUS への経路（ポート R の管理 VLAN または管理ポート）、共有秘密、UDP 1812 | RADIUS の起動ログと `decisions.log` で、NAS のアドレスを確かめる |
| RADIUS への到達性 | RADIUS 不達時の動作（タイムアウト、再送、critical 認可の無効） | 設定値を記録する |
| 観測手段 | ポートごとの認可状態（認証セッション表、ログ）と時刻 | Switch の時刻を試験機と同期する |
| 観測手段 | ポートごとの入力と転送出力を、EAPOL、MKA、MACsec、平文に分けて観測する手段（ミラー（SPAN）、両アクセス回線のタップ、種別ごとのカウンタ） | ミラーで EAPOL・MKA（スロープロトコル宛て）が写るかを確かめる。転送出力の観測点は、許可された転送を実際に数えることを先に確かめる |

Linux Switch（構成 B）との比較:

| 観点 | Linux Switch（構成 B、予備確認） | 商用 Switch（構成 A、評価対象） |
| --- | --- | --- |
| 実装 | `rd-switch`: 組み込み hostapd（Authenticator と KaY）、カーネル MACsec、Linux ブリッジ、nftables | 製品の標準機能 |
| 転送の条件 | 両ポートとも認証・認可・MKA・送受信 SA・リンクが成立しているときだけ、復号したデータを転送する。ケーブル上の平文は入口で捨てる | 上の確認項目を製品の設定で満たせるかを確かめる |
| fail-closed | 起動時は遮断。異常終了時はリース切れで遮断。正常終了時は全ポートを遮断 | 例外許可の無効化を確かめる |
| 観測点 | nft のカウンタ（NIC の入口、仮想 NIC の入力と転送後の出力）、アクセス NIC と仮想 NIC での tcpdump、`ip -s macsec show` | 上の確認項目で決めた手段 |
| 結果の扱い | 予備確認。商用機の合格には転記しない | 機種、FW、ライセンス、設定ごとに記録する |

## 11. 版管理

- `baseline-v0.1.0` は、単一機の netns 予備確認までの基本形を指す既存タグで、付け替えない。
- この物理機配備版の基準タグは `baseline-v0.2.0` とする。
- `baseline-v0.2.1` は、`baseline-v0.2.0` に試験判定用の事象ログ、テスト仕様書の観点別の基準、QEMU 4 台の試験スクリプトと[検査結果](test-results.md)を足した版。認証・認可・鍵処理の方針は変えていない。`baseline-v0.2.0` は付け替えない。
- `baseline-v0.2.2` は、`baseline-v0.2.1` の実装（C ソース・設定・テンプレート）を変えずに、MACsec の追加検査 T08〜T10（暗号スイートと回線上の暗号化、受信側の完全性検証、リプレイ保護）の手順・スクリプト・検査結果を足した版。アテステーション導入の比較基準とする。`baseline-v0.2.1` は付け替えない。
- `baseline-v0.2.3` は、`baseline-v0.2.2` の実装を変えずに、T09 の改変点を Switch の中継点に移した検査と、接続中の SAK 世代交代の検査 T11 の手順・スクリプト・検査結果を足した版。`baseline-v0.2.2` の T09（A 側で改変）は検査結果に履歴として残す。`baseline-v0.2.2` は付け替えない。
- スイッチ終端 MACsec の版（`feature/switch-terminated-macsec`）には、まだ基準タグを付けていない。上のタグはどれも端末間 MACsec の版で、CAK/CKN の配り方が違うので、新旧の端末と Switch を混ぜて使えない。
- TEAP の版（`feature/teap-attestation`）は、EAP 方式も Session-Id も違うので、EAP-TLS の版の端末・RADIUS と混ぜて使えない。比較には `feature/switch-terminated-macsec`（`bd43d6d`）を使う。
- 実測時は、配布物の `VERSION`（`git describe` の値）と `MANIFEST.sha256` を記録する。

## 12. 現行実装・既存文書との差異

この章の事実は、この版の作成時に現行ファイルと照合して確かめたもの。

| 対象ファイル | 記述 | 確認できた事実 |
| --- | --- | --- |
| 旧テスト仕様書の T01 | 「両側未認可、Aのみ認可、Bのみ認可の各状態」 | `tests/netns-lab.sh` は「A のみ」を A の接続で、「B のみ」を A の切断後の B の接続で作る。当時の実機手順も同じ順序にした |
| 旧テスト仕様書の T03 | 「MKAの中継可否は製品・設定の観測結果として記録」 | 端末間 MACsec の版だけの話。この版では MKA を中継しない（Switch が終端する） |
| `baseline-v0.1.0` の `README.md` | `make OSS_SOURCES=<dir> supplicant` で `build/bin/` に出力。設定は `config/` | この版では `make` で `build/rd-<役割>/` に出力し、`make dist` で `build/dist/` に配布用の tar を作る。設定例は `src/<役割>/etc/`、テンプレートは `src/<役割>/templates/`、raddb は `src/radius/raddb/` に移した |
| `baseline-v0.1.0` の `rd-radius` | rpath にビルド機の `build/freeradius/lib` を持つ | この版では `$ORIGIN/../lib` に変えた。同梱ライブラリの RUNPATH も `$ORIGIN` にした（[詳細設計書 2.3](detailed-design.md#23-出力ディレクトリ配布物とパス解決)） |

[試験仕様書](testing/test-specification.md) · [詳細設計書](detailed-design.md) · [README](../README.md) · [ノーマルラボ採用仕様](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/oss-baseline-spec.md) · [保証範囲と根拠](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/security-assurance-design.md)
