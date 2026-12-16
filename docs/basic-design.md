# rd_lab 基本設計書

| 項目 | 内容 |
| --- | --- |
| 版 | `feature/tpm-attestation`（`baseline-v0.2.3` から分岐。初回接続時のダミーアテステーションを EAP-TEAP のトンネル内に足した版。レビュー前で、タグは付けていない）。1〜12 章は `baseline-v0.2.3` の記述で、この版で変わる点は [13 章](#13-初回接続時のダミーアテステーションfeaturetpm-attestation)にまとめ、1〜12 章の該当箇所には参照を置く |
| 実装 | 役割別の C 実行ファイル `rd-supplicant`、`rd-radius`、`rd-switch`。ソースは `src/<役割>/`。役割ごとに配布物（tar）を作り、各物理 Linux 機に展開して起動する（[詳細設計書](detailed-design.md)） |
| 評価の状態 | 構成 A（商用 Switch）: 機種未選定で未実施。構成 B（Linux Switch 4 台構成）: 実機は未実施。予備確認として、VM の netns（T01〜T03）と QEMU 4 台（T01〜T11、[検査結果](test-results.md)）を実施（[詳細設計書 11 章](detailed-design.md#11-実施状況)） |
| 試験仕様 | [テスト仕様書](test-spec.md)（T01〜T13 の手順）、[検査結果](test-results.md)。要求・リスクから導いたシステム試験の体系は [docs/testing/](testing/test-design.md) |

この文書は、外から見た振る舞いを定める。対象は、物理構成と配線、機器間のやり取り、操作、状態、ログ、試験との対応。内部の関数や処理手順、配布物のパス解決は[詳細設計書](detailed-design.md)に書く。

## 1. 目的

標準 OSS と商用 Switch で、次の 3 点を物理 LAN 上で確かめる。

1. 未認可ポートの一般通信を止められるか。
2. 認可後に、端末 A/B 間を MACsec で保護できるか。
3. 切断時に、Switch が何を止めるか。

MACsec は Switch ではなく、端末 A/B（Linux PC）で終端する。これを基準構成（PC 終端 MACsec）とする。

## 2. 対象範囲

| 区分 | 内容 |
| --- | --- |
| 対象 | IEEE 802.1X によるポート単位の認証・認可（EAP-TLS 1.3、RADIUS）。端末ごとの最終 EAP 成功の後に始める、事前共有 CAK/CKN による標準 MKA。A/B 間の MACsec（暗号化、厳格な受信検証、リプレイ保護）。切断と再認証による復帰 |
| 配備 | Ubuntu 24.04 のビルド機で役割別の配布物を作り、各物理 Linux 機にコピーして起動する。実機ではソースの取得もビルドもしない |
| 試験 | T01 未認可ポートの遮断、T02 認証後の MACsec 保護通信、T03 disconnect 時の Switch 遮断（[テスト仕様書](test-spec.md)）。主試験は物理 NIC と LAN ケーブルで行う。VM/netns は、ビルド後の予備確認に限って使う |
| 対象外 | 独自の鍵配送、VLAN/ACL の動的割り当て、Switch での MACsec 終端、証明書失効の即時反映、RADIUS アカウンティング。`baseline-v0.2.3` では TEAP とアテステーションも対象外。`feature/tpm-attestation` では、EAP-TEAP と初回接続時の**ダミー**アテステーションを対象にする（[13 章](#13-初回接続時のダミーアテステーションfeaturetpm-attestation)）。swtpm・物理 TPM・実 Quote・PCR と IMA ログの検証・開通後の再アテステーションは引き続き対象外 |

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
        PA["ポートA<br/>802.1X auto"]
        PB["ポートB<br/>802.1X auto"]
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
| 商用 Switch | ポート A / ポート B | 端末 A / 端末 B | なし | 認証 EAPOL を終端し、MKA・MACsec を中継する |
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
        SA["NIC-S1（port_a）"]
        SB["NIC-S2（port_b）"]
        BR["br0（rd-switch が作成）<br/>nft bridge rd_lab"]
        SR["NIC-S3（radius_if）<br/>192.0.2.2/24 = nas_addr"]
        SA --- BR
        SB --- BR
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
| Linux Switch | NIC-S1（`port_a`）、NIC-S2（`port_b`） | 端末 A、端末 B | なし（ブリッジ `br0` のポート） | 認証 EAPOL（組み込み hostapd が受ける）、MKA・MACsec（両ポート認可時だけ転送） |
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
- 端末 A/B が管理用ネットワークでもつながっている場合、その経路は Switch を通らない別経路になる。T02 の「平文迂回」は、アクセス回線上の迂回（NIC-A1 ↔ NIC-B1）だけを対象にする。管理用ネットワークを抜いて試験するか、その経路が試験用アドレスに届かないことを試験前に確かめる（[テスト仕様書](test-spec.md#試験前の確認)）。

### 3.4 役割と配布物

| 役割 | 配布物（実行ファイル） | 置く機器 | 責務 | 操作 |
| --- | --- | --- | --- | --- |
| 端末 A/B | `rd-supplicant`（A/B 共通。機体ごとの設定・証明書・秘密鍵で区別） | 端末 A、端末 B | EAP-TLS で自端末を認証する。自端末の最終 EAP 成功後に MKA を始め、Linux MACsec で A/B 間を保護する。切断時は EAPOL-Logoff を送り、自身の KaY と SA を撤去する | 対話メニュー |
| RADIUS | `rd-radius`（FreeRADIUS のライブラリとモジュールを同梱） | RADIUS | EAP-TLS（TLS 1.3）の相手として端末証明書を検証し、認可を判定する | 非対話 |
| Linux Switch | `rd-switch` | Linux Switch（構成 B） | ポート単位の 802.1X 認可、EAP の RADIUS 中継、認可ポート間の MKA・MACsec の中継、未認可ポートの遮断。入出力カウンタによる観測点も持つ | 非対話 |
| 商用 Switch | 製品機能 | 構成 A | Linux Switch と同じ責務を、製品の標準機能で果たす | 製品の標準機能（固有コマンドは仮定しない） |
| 証明書・秘密の発行 | `scripts/pki.sh` | 発行用ホスト（ビルド機と兼ねてよい） | ラボ CA、端末・サーバー証明書、RADIUS 共有秘密、CAK/CKN を役割別に発行する | 発行時に 1 回 |

## 4. 通信の経路と終端

| 通信 | 通るケーブル・機器 | 終端 | 内容 |
| --- | --- | --- | --- |
| 認証 EAPOL（EtherType 0x888E、type 0/1/2） | ケーブル1（または2）、Switch のポート A（または B） | 端末のサプリカント ↔ Switch の Authenticator（ポートごと） | EAPOL-Start、EAP-Request/Response、EAPOL-Logoff。未認可でも通す。もう一方の端末へは転送しない |
| EAP-TLS 1.3（`feature/tpm-attestation` では EAP-TEAP、TLS 1.2。[13 章](#13-初回接続時のダミーアテステーションfeaturetpm-attestation)） | 端末 → ケーブル1/2 → Switch → ケーブル3 → RADIUS | 端末 ↔ RADIUS | 相互認証。Switch は中継するだけ（pass-through。EAPOL と RADIUS の EAP-Message の詰め替え） |
| RADIUS（UDP 1812） | ケーブル3（構成 A はポート R と管理 VLAN、構成 B は NIC-S3 ↔ NIC-R1） | Switch の NAS（`nas_addr`）↔ RADIUS（`listen_addr`） | Access-Request / Challenge / Accept / Reject。Message-Authenticator 必須。共有秘密で保護する |
| MKA（EAPOL type 5、宛先 01:80:C2:00:00:03） | ケーブル1 → Switch → ケーブル2（逆方向も） | 端末 A の KaY ↔ 端末 B の KaY | 事前共有 CAK/CKN で対向を確かめ、SAK を共有する。Switch は認可ポート間で中継し、自身では終端しない |
| MACsec（EtherType 0x88E5） | ケーブル1 → Switch → ケーブル2（逆方向も） | 端末 A/B の Linux カーネル | GCM-AES-128 による暗号化と、厳格な受信検証。Switch は認可ポート間で中継するだけ |
| 平文の一般データ | ケーブル1/2 → Switch | 中継しない | 未認可時も認可後も A/B 間では転送しない（MACsec の迂回を防ぐ） |

```mermaid
sequenceDiagram
    participant A as 端末A
    participant S as Switch（商用 / Linux）
    participant R as RADIUS
    participant B as 端末B
    A->>S: EAPOL-Start（ケーブル1）
    S->>A: EAP-Request/Identity
    A->>S: EAP-Response/Identity
    S->>R: Access-Request（ケーブル3、EAP-Message）
    R-->>A: EAP-TLS 1.3（Switch が EAPOL と RADIUS で中継）
    R->>S: Access-Accept
    S->>A: EAP-Success
    Note over S: ポートAだけを認可
    Note over A: 自端末の最終 EAP 成功を確認して KaY を起動
    Note over B: B も独立に同じ手順（A を待たない）
    A->>B: MKA（ケーブル1 → Switch → ケーブル2）
    B->>A: MKA
    Note over A,B: SAK 共有・送受信 SA 成立
    A->>B: MACsec データ（Switch は中継のみ）
```

## 5. 外部インターフェース

### 5.1 端末 A/B のメニュー（対話はサプリカントだけ）

起動: `sudo /opt/rd-supplicant/bin/rd-supplicant /etc/rd_lab/rd-supplicant.conf`（A と B は同じ実行ファイル。設定の `identity`、`access_if`、`macsec_addr`、`bundle` が異なる）

```
=== rd-supplicant A (enp1s0) state=disconnected ===
 1) 接続  2) 状態  3) 切断  4) 再接続  0) 終了
```

| 番号 | 操作 | 外から見える結果 |
| --- | --- | --- |
| 1 | 接続 | アクセス NIC で EAP-TLS を始める。自端末の最終 EAP 成功後にだけ MKA を始める。`auth_timeout`（既定 30 秒）内に成功しなければ認証を止め、MKA は始めない |
| 2 | 状態 | 端末の状態、認証状態、KaY（参加者、対向数、鍵サーバー、送受信 SA 数）、MACsec のポリシー、MACsec IF 名を 1 回表示する |
| 3 | 切断 | EAPOL-Logoff を送り、KaY を止め（MACsec IF と SA を撤去）、認証を止める |
| 4 | 再接続 | 3 の後に 1 を行う |
| 0 | 終了 | Logoff を送らずに止めて終了する |

端末の状態は次の 4 つで、「2) 状態」とログ（`state: X -> Y`）で外から確かめられる。

| 状態 | 意味 |
| --- | --- |
| `disconnected` | 認証を動かしていない |
| `authenticating` | EAP 認証中。最終 EAP 成功をまだ確認していない |
| `authenticated-waiting-mka` | 自端末の最終 EAP 成功を確認した。送受信 SA はまだそろっていない（対向待ちを含む） |
| `sa-ready` | 送信 SA と受信 SA がどちらも有効 |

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
| 端末・Linux Switch・RADIUS | 判定用の事象ログ: `事象 段階=… 対象=… 結果=… 理由=…`。端末は EAP-TLS の成功・失敗・タイムアウトと取得できた理由（サーバー証明書の検証、TLS アラート）、MKA の開始、対向と送受信 SA の変化、切断と契機。Switch はポートの認可・解除と契機、802.1X 認証の結果、RADIUS の再送・応答なし。RADIUS は CN による認可と認証の判定の理由。時刻と端末 MAC で同じ接続を突き合わせる（[詳細設計書 3.3](detailed-design.md#33-事象ログ試験の判定用)）。秘密の値は出さない | 各役割のログ、`run_dir/decisions.log` |
| 端末 | 組み込み wpa_supplicant のログ（INFO 水準。鍵は出さない） | `log_dir/supplicant-<ID>-wpa-<時刻>.log` |
| 端末 | カーネルの MACsec 設定と SA、アクセス NIC 上のフレーム | `ip macsec show`、`tcpdump -i <access_if>` |
| Linux Switch | 起動時の NIC と RADIUS 経路の確認結果、ポートの認可・解除（`port <NIC> authorized ... -> open` など）、hostapd の INFO ログ、停止 | 端末出力と `log_dir/switch-<時刻>.log` |
| Linux Switch | 認可済みポートの集合、ポート・種別ごとの入出力カウンタ | nftables の `bridge rd_lab` テーブル（`auth_ports`、`in_/out_<a|b>_<eapol|mka|macsec|plain>`）。配布物の `tools/switch-observe.sh` で読む |
| Linux Switch | アクセス NIC 上のフレーム | `tcpdump -i <port_a / port_b>`（入力と、転送された出力の両方が見える） |
| RADIUS | 起動（待ち受けアドレス、libdir、dictdir）、`Login OK` / `Login incorrect`、停止 | 端末出力と `log_dir/radius-<時刻>.log` |
| RADIUS | 最終判定（利用者、NAS、ポート、端末 MAC、判定の理由）、証明書検証後の CN による認可（`authz` 行。証明書の CN・発行者・有効期限・シリアル） | `run_dir/decisions.log` |
| 商用 Switch | 認証セッション表、ポートの認可状態、ログ、ポートカウンタ、ミラー | 製品の標準機能（10 章の確認項目） |

### 5.4 設定と秘密

- 秘密を含まない設定は機体ごとの `key=value` ファイルで、配布物の `etc/*.conf.example` から作る。NIC 名、試験用 IP、NAS と RADIUS のアドレス、秘密の場所、ログ出力先を指定する。起動引数の `KEY=VALUE` で上書きできる。
- OSS 用のテンプレートと静的な raddb は配布物の中にあり、既定では実行ファイルの位置から見つける。
- 秘密は `scripts/pki.sh` が `secrets/` に役割別バンドルとして作る。端末の秘密鍵、RADIUS の秘密鍵、RADIUS 共有秘密、CAK/CKN がこれに当たる。
- 秘密バンドルは、配布物とは別に、必要な機器にだけコピーする。
  - 端末 A には `a/`、端末 B には `b/`、RADIUS には `radius/`、Linux Switch には `switch/` を置く。
  - 商用 Switch には共有秘密の値を手で設定する。
- 秘密ファイルのモードは 0700/0600 とする。group/world から読めるファイルは、各実行ファイルが読み込みを拒否する。
- 秘密の実値は、配布物、Git、ログ、パケット捕捉、展開済み設定ファイルに出さない。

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
| 片側認可 | 認可側だけ開 | なし（両ポートの認可が転送の条件） | MKA、MACsec、平文 |
| 両側認可 | 両方開 | MKA、MACsec | 平文 |
| MACsec 通信 | 両方開 | MACsec で保護したデータ | 平文の迂回 |
| 切断後 | 切断側だけ閉 | なし | 切断側を経由する MACsec、平文（MKA は 10 章の確認項目） |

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
| 片側の認証成功 | `authenticated-waiting-mka`。KaY は MKA を送り始める | その側のポートだけ認可。MKA は、他方が未認可の間は転送しない | 変化なし |
| 両側の認証成功 | `sa-ready`（MKA 成立後） | 両ポート認可。MKA・MACsec を中継 | `sa-ready` |
| 3) 切断 | EAPOL-Logoff を送る。MACsec IF と SA を撤去し、送信を止める。`disconnected` | Logoff を受けて対象ポートの認可を外す。対象ポートを経由する MACsec・平文の転送を止める | 認可は維持。対向からの MKA・MACsec が届かなくなる。状態表示の変化（MKA の対向喪失後の SA の扱い）は OSS に任せ、観測として記録する（VM 予備確認では切断の約 4 秒後も `sa-ready` の表示だった） |
| 1) 接続（復帰） | 再認証。MKA 成立後に `sa-ready` | 対象ポートを再び認可 | `sa-ready` |
| ケーブルを抜く（Logoff なし） | 送信できない | リンクダウン。認可の扱いは製品・設定による（Linux Switch では hostapd のリンク状態の扱いによる）。観測として記録する | 対向を失う |

T03 では、端末自身の送信停止・SA 撤去と、Switch の認可解除・転送停止を区別する。Switch の判定は、Switch の入力と出力の観測による（8 章）。

## 7. 異常時の振る舞い

| 事象 | 外から見える振る舞い |
| --- | --- |
| 端末の認証が `auth_timeout` 内に成功しない（RADIUS 拒否・不達を含む） | 端末は認証を止めて `disconnected` に戻る。MKA は始めない。Switch のポートは閉じたまま |
| サーバー証明書の検証失敗（CA 不一致・サーバー名不一致） | EAP-TLS が失敗し、上と同じになる |
| 端末証明書の CN が A/B でない、または EAP Identity と一致しない | RADIUS が Access-Reject を返し、`decisions.log` に `authz`（拒否と理由）と reject を残す |
| RADIUS が応答しない（停止・回線断） | Switch は RADIUS 要求を再送し、応答がなければ「応答なし」を記録する。新しい認証は成立せずポートは閉じたまま、端末は `auth_timeout` で `disconnected` に戻る。認可済みのポートと確立済みの MACsec は、再認証がないので続く。QEMU 4 台の予備確認では、RADIUS を戻した直後の端末 A の初回接続が失敗し、2 回目で成功した（[検査結果 4 章](test-results.md#4-t06-radius-停止後の新規接続と既存通信)） |
| 片側だけ認証 | その側のポートだけが認可される。もう一方の端末を待たない |
| 対向の KaY がいない | `authenticated-waiting-mka` のまま、MKA の対向待ちを続ける（OSS に任せる） |
| 端末の標準入力が閉じた | メニューを無効にし、ログに残して動き続ける（停止は SIGTERM） |
| 設定の NIC 名が存在しない | `rd-supplicant` は `access_if ... not found`、`rd-switch` は `access NIC ... not found` を出して起動しない |
| Linux Switch で `nas_addr` が `radius_if` にない、または RADIUS への経路が別の送信元を使う | `rd-switch` は理由をログに出し、ポートを開かずに終了する |
| RADIUS で `listen_addr` が `listen_if` にない | `rd-radius` は理由をログに出して終了する |
| RADIUS の同梱ライブラリ・モジュールが見つからない | `rd-radius` は FreeRADIUS のエラーを出して終了する（配布物の `lib/` を確認する） |
| `rd-switch` が異常終了した | 開いていたポートは、リース（既定 10 秒）が切れたときに閉じる |
| `rd-switch` / `rd-radius` の正常停止 | Switch は全ポートを閉じる（転送は drop のまま）。RADIUS は要求処理を止める |
| 起動時の設定・秘密の誤り | ログに理由を出して終了する（Switch はポートを閉じてから終了する） |

## 8. 試験との対応

| ID | 基本設計上の確認点 | 対応する状態遷移 | 主な観測場所 |
| --- | --- | --- | --- |
| T01 | 未認可ポートで一般データが通らない。片側の認証はその側の認可だけを変える。未認可でも認証 EAPOL は使える | 未認可 → 片側認可（A のみ、B のみ） | Switch の認可状態、Switch のポート A/B の入力と出力 |
| T02 | 両側の最終 EAP 成功の後、MKA で両端の送受信 SA が成立する。データはケーブル1・2 を通り、MACsec で双方向に届く。回線上は暗号化されている。アクセス回線上の平文の迂回は届かない | 片側認可 → 両側認可 → MACsec 通信 | 端末の状態とカーネル MACsec、ケーブル上のフレーム（Switch の出力側） |
| T03 | 片側の切断で、次の 3 点を分けて観測する: 端末自身の送信停止・SA 撤去、Switch の認可解除、Switch の転送停止。他方の認可は維持される。再認証で復帰する | MACsec 通信 → 片側認可 → 両側認可 | 端末の状態、Switch の認可状態、Switch のポートの入力と出力 |

判定基準と操作は[テスト仕様書](test-spec.md)に従う。Switch の入力を確認できない方向は観測不足とする。端末の SA 消失や疎通停止だけで、Switch の遮断を合格にしない。

## 9. 基準構成で守れる範囲と残る限界

| 区分 | 内容 |
| --- | --- |
| 守れる範囲 | 未認可ポートからの一般データの遮断（Switch の機能による）。端末ごとに独立した証明書による相互認証（EAP-TLS 1.3、サーバー名照合）。A/B 間のデータの暗号化と厳格な受信検証（MACsec、リプレイ保護 window 0）。アクセス回線上の平文迂回の禁止。切断時の対象ポートの認可解除 |
| IEEE 802.1X | Switch のポートアクセス制御と端末間の MKA。個別の認可と MKA・MACsec の透過を同時に使えるかは、製品選定時に確かめる |
| IEEE 802.1AE | A/B 間のデータフレームを保護する。暗号化、受信検証、リプレイ制御は設定に依存する。GCM-AES-128 による暗号化、改変されたデータフレームの破棄、受理済みフレームの再提示の破棄を、QEMU 4 台の T08〜T10 で確かめた（[検査結果 6 章](test-results.md#6-t08t10-macsec-の追加検査)）。Switch の中継点で改変されたフレームの破棄（T09）と、接続中の SAK の世代交代（T11。PN 枯渇を契機にした 1 回、通信の欠落なし）も確かめた（[検査結果 7 章](test-results.md#7-t09switch-の中継点t11-とt08t10-の回帰確認baseline-v023-の検査)）。CAK/CKN の切り替えは未確認 |
| EAP-TLS / RADIUS | EAP-TLS は、証明書と秘密鍵の所持に基づく相互認証。UDP RADIUS 上の全属性の機密性は保証範囲外。RADIUS 回線（ケーブル3）は試験用の閉じた回線とする |
| 配備 | 配布物はビルド機と同じ CPU アーキテクチャと OS 版（Ubuntu 24.04）が対象。OS の共有ライブラリ（OpenSSL など）は実機側のパッケージを使うので、その版はビルド機と実機で異なりうる（`DEPENDS.txt` にビルド機の版を記録する） |
| 残る限界 | 個別の証明書認証と、事前共有 CAK による MKA の対向確認は独立している（同じ CAK を持つ組であれば MKA は成立する）。端末の実行状態、802.1AR DevID としての適合、証明書失効時の既存接続の即時遮断は保証範囲外。管理用ネットワークなど、Switch を通らない別経路は試験の対象外。Switch の遮断は商用機でも物理の Linux Switch でも未確認（QEMU 4 台の予備確認だけ）。端末のソフトウェア状態の変化（未承認プロセス、改変した実行ファイル・設定、別の OS インスタンス、接続後の変更）は検出されず、正規の資格情報があれば接続が受け入れられる（[検査結果 5 章](test-results.md#5-t07-端末のソフトウェア状態の変化基準構成の観測)）。`feature/tpm-attestation` のダミーアテステーションで変わる点と残る点は [13.6](#136-守れる範囲と残る限界この版) |

## 10. 商用 Switch の選定時に確認する項目

機種は未定。次の項目が**同じ設定で同時に**成り立つことを、製品資料と実機で確かめる。どれかが成り立たない場合は、その機種での構成不成立として記録する。

| 区分 | 確認項目 | 確かめ方・記録すること |
| --- | --- | --- |
| 個別認可 | 802.1X Authenticator と EAP の RADIUS 中継（pass-through、Message-Authenticator の送信） | `decisions.log` に A/B が別々に記録されること |
| 個別認可 | ポート単位の独立した認可（single-host 相当。一方の認証が他方に影響しない） | A だけ認証したとき、ポート B が未認可のままであること |
| 個別認可 | 未認可時の閉鎖と、例外許可（guest / critical / fail-open など）の無効化 | 初期値と設定値を記録する |
| 個別認可 | EAPOL-Logoff による対象ポートの認可解除。再認証周期、Session-Timeout、リンクダウン時の扱い | 設定値と、Logoff から認可解除までの時間を記録する |
| MKA と MACsec の透過 | 認可ポート間での MKA（EAPOL type 5、宛先 01:80:C2:00:00:03）の中継。Switch 自身の MKA/MACsec 終端は無効にする | 宛先 01:80:C2:00:00:03 を Switch が自分で消費しないこと（製品によっては、802.1X 有効ポートで PAE グループ宛てを中継しない） |
| MKA と MACsec の透過 | 認可ポート間での MACsec（EtherType 0x88E5）の中継。A/B 間で平文を中継しないこと（A/B 間の平文を止める設定が必要か） | ACL などで平文を止める場合、その設定は 802.1X の認可と独立した追加設定として記録する |
| MKA と MACsec の透過 | 切断後の MKA の中継可否 | 観測結果として記録する（テスト仕様書 T03） |
| RADIUS への到達性 | NAS の送信元アドレス（RADIUS の `nas_addr` と一致すること）、RADIUS への経路（ポート R の管理 VLAN または管理ポート）、共有秘密、UDP 1812 | RADIUS の起動ログと `decisions.log` で、NAS のアドレスを確かめる |
| RADIUS への到達性 | RADIUS 不達時の動作（タイムアウト、再送、critical 認可の無効） | 設定値を記録する |
| 観測手段 | ポートごとの認可状態（認証セッション表、ログ）と時刻 | Switch の時刻を試験機と同期する |
| 観測手段 | ポートごとの入力と転送出力を、EAPOL、MKA、MACsec、平文に分けて観測する手段（ミラー（SPAN）、両アクセス回線のタップ、種別ごとのカウンタ） | ミラーで EAPOL・MKA（スロープロトコル宛て）が写るかを確かめる。転送出力の観測点は、許可された転送を実際に数えることを先に確かめる |

Linux Switch（構成 B）との比較:

| 観点 | Linux Switch（構成 B、予備確認） | 商用 Switch（構成 A、評価対象） |
| --- | --- | --- |
| 実装 | `rd-switch`: Linux ブリッジ、組み込み hostapd、nftables | 製品の標準機能 |
| 転送の条件 | 両ポートとも認可済みのときだけ、MKA と MACsec を転送する。平文は常に遮断する | 上の確認項目を製品の設定で満たせるかを確かめる |
| fail-closed | 起動時は閉。異常終了時はリース切れで閉。正常終了時は全ポートを閉 | 例外許可の無効化を確かめる |
| 観測点 | nft の入出力カウンタ（転送後に数える）、アクセス NIC での tcpdump | 上の確認項目で決めた手段 |
| 結果の扱い | 予備確認。商用機の合格には転記しない | 機種、FW、ライセンス、設定ごとに記録する |

## 11. 版管理

- `baseline-v0.1.0` は、単一機の netns 予備確認までの基本形を指す既存タグで、付け替えない。
- この物理機配備版の基準タグは `baseline-v0.2.0` とする。
- `baseline-v0.2.1` は、`baseline-v0.2.0` に試験判定用の事象ログ、テスト仕様書の観点別の基準、QEMU 4 台の試験スクリプトと[検査結果](test-results.md)を足した版。認証・認可・鍵処理の方針は変えていない。`baseline-v0.2.0` は付け替えない。
- `baseline-v0.2.2` は、`baseline-v0.2.1` の実装（C ソース・設定・テンプレート）を変えずに、MACsec の追加検査 T08〜T10（暗号スイートと回線上の暗号化、受信側の完全性検証、リプレイ保護）の手順・スクリプト・検査結果を足した版。アテステーション導入の比較基準とする。`baseline-v0.2.1` は付け替えない。
- `baseline-v0.2.3` は、`baseline-v0.2.2` の実装を変えずに、T09 の改変点を Switch の中継点に移した検査と、接続中の SAK 世代交代の検査 T11 の手順・スクリプト・検査結果を足した版。`baseline-v0.2.2` の T09（A 側で改変）は検査結果に履歴として残す。`baseline-v0.2.2` は付け替えない。
- `feature/tpm-attestation` は `baseline-v0.2.3` から分岐した、初回接続時のダミーアテステーションの作業ブランチ。main へのマージとタグ付けはレビュー後に行う。`baseline-v0.2.3` は比較の基準で、付け替えない。
- 実測時は、配布物の `VERSION`（`git describe` の値）と `MANIFEST.sha256` を記録する。

## 12. 現行実装・既存文書との差異

この章の事実は、この版の作成時に現行ファイルと照合して確かめたもの。

| 対象ファイル | 記述 | 確認できた事実 |
| --- | --- | --- |
| `docs/test-spec.md` の T01 | 「両側未認可、Aのみ認可、Bのみ認可の各状態」 | `tests/netns-lab.sh` は「A のみ」を A の接続で、「B のみ」を A の切断後の B の接続で作る。実機手順（テスト仕様書）も同じ順序にした |
| `docs/test-spec.md` の T03 | 「MKAの中継可否は製品・設定の観測結果として記録」 | Linux Switch は両ポートの認可を転送の条件にする（`src/switch/templates/port.nft` の `forward` チェーン）。そのため切断後は MKA も中継しない |
| `baseline-v0.1.0` の `README.md` | `make OSS_SOURCES=<dir> supplicant` で `build/bin/` に出力。設定は `config/` | この版では `make -C src/<役割>` で `build/dist/` に配布物を作る。設定例は `src/<役割>/etc/`、テンプレートは `src/<役割>/templates/`、raddb は `src/radius/raddb/` に移した |
| `baseline-v0.1.0` の `rd-radius` | rpath にビルド機の `build/freeradius/lib` を持つ | この版では `$ORIGIN/../lib` に変えた。同梱ライブラリの RUNPATH も `$ORIGIN` にした（[詳細設計書 2.3](detailed-design.md#23-配布物と実機でのパス解決)） |

## 13. 初回接続時のダミーアテステーション（`feature/tpm-attestation`）

この章は `feature/tpm-attestation` で足した振る舞いを定める。アテステーションは**ダミー**で、端末の実際の状態は測らない。TPM、swtpm、Quote、PCR、IMA ログは使わない。ログ・試験結果には「ダミー」と書き、ダミーの処理時間を実 TPM の処理時間として扱わない。

### 13.1 通信の流れ

端末ごとに、**同じ外側 EAP セッション（EAP-TEAP、RFC 7170）の中で**次の順に進む。どれかが NG か応答なしなら、最終の EAP-Success／Access-Accept は返らず、Switch のポートは開かない。

1. TLS トンネルの確立と証明書認証（TEAP の外側 TLS。サーバー証明書の検証は端末、クライアント証明書の検証は RADIUS）
2. トンネル内の EAP-Identity と、証明書の CN による認可（CN = トンネル内の Identity = 外側の User-Name、登録済みの端末）
3. トンネル内のダミーアテステーション（内側 EAP 方式 `RDATTEST`）: Verifier が nonce を送り、端末が nonce と試験用の計測値を返し、Verifier が照合する
4. TEAP の Crypto-Binding と Result（両者の成功の確認）
5. 最終の EAP-Success と Access-Accept。Access-Accept には TEAP が導出した EAP 鍵素材（MS-MPPE-Recv/Send-Key、EAP-MSK、EAP-EMSK）が入り、Switch に渡る
6. Switch がポートを認可し、端末は自端末の最終 EAP 成功の後に KaY を起動する。MKA は従来どおり**事前共有 CAK/CKN**（EAP の鍵素材は MKA に使わない）

```mermaid
sequenceDiagram
    participant A as 端末A（rd-supplicant）
    participant S as Switch（rd-switch）
    participant R as RADIUS（rd-radius: FreeRADIUS + Verifier）
    A->>S: EAPOL-Start
    S->>A: EAP-Request/Identity
    A->>R: EAP-Response/Identity（Switch が RADIUS に中継）
    R-->>A: EAP-TEAP: TLS 1.2 ハンドシェイク（サーバー証明書・クライアント証明書）
    Note over R: 外側 TLS でクライアント証明書を検証
    R->>A: トンネル内 EAP-Request/Identity
    A->>R: トンネル内 EAP-Response/Identity
    Note over R: Verifier: CN の認可（authz 行）→ nonce 発行
    R->>A: トンネル内 EAP-Request（RDATTEST、CHALLENGE: nonce）
    Note over A: ダミー証拠生成（nonce の写し + 試験用計測値）
    A->>R: トンネル内 EAP-Response（RDATTEST、EVIDENCE）
    Note over R: Verifier: nonce と登録済み期待値を照合（attest 行 OK/NG）
    R-->>A: TEAP Crypto-Binding・Result（OK のときだけ）
    Note over R: post-auth: 証明書認証とアテステーションの両方が OK か再確認
    R->>S: Access-Accept（EAP 鍵素材を含む）
    S->>A: EAP-Success
    Note over S: ポートAを認可（ここで初めて開く）
    Note over A: KaY 起動（事前共有 CAK/CKN）→ MKA → SA → MACsec
```

NG のとき: 期待値不一致・nonce 不一致では、Verifier の NG を受けて内側の方式が Access-Reject になり、TEAP は EAP-Failure と Access-Reject を返す。応答なしでは、期限（既定 10 秒）で Verifier が NG を記録し、端末からの応答がないので Access-Accept は作られない（hostapd の再送の後、端末は 30 秒で接続をあきらめる）。どの場合も Switch のポートは閉じたまま。

### 13.2 TEAP の採用と、現行 OSS で必要な構成変更

TEAP を第一候補として、組み込みの OSS（wpa_supplicant 2.12、hostapd 2.12.1、FreeRADIUS 3.2.11）で使える機能を先に確かめた。OSS のソースは変更していない。

| 区分 | 確かめた事実 | この版での扱い |
| --- | --- | --- |
| 端末（wpa_supplicant 2.12） | EAP-TEAP のピアがある（`CONFIG_EAP_TEAP`、defconfig では「experimental」）。内側の EAP 方式は `phase2="auth=<方式名>"` で選び、方式は `eap_peer_method_register` で外から登録できる。鍵を出さない内側方式は IMSK が 0 になる。`phase1` の `teap_compat=freeradius` は Crypto-Binding の鍵導出を FreeRADIUS 向けに変える | `CONFIG_EAP_TEAP=y` を追加。内側方式 `RDATTEST`（EAP 種別 255 = RFC 3748 の Experimental）を rd-supplicant に組み込み、wpa_supplicant 本体に登録する（外部プロセスや wpa_ctrl は使わない）。`teap_compat` は未指定と `freeradius` の両方で相互運用を確認（内側方式が MSK/EMSK を出さないため差が出ない）。既定は未指定 |
| Switch（hostapd 2.12.1） | pass-through の Authenticator は EAP 方式に依存しない。TEAP は往復が増えるだけ | 変更なし（計測用のログだけ追加） |
| RADIUS（FreeRADIUS 3.2.11） | `rlm_eap_teap` がある。**TLS 1.3 を使わない**（`mod_session_init` の "Disallow TLS 1.3 for now"）。`require_client_cert`、`authority_identity`（必須）がある。内側方式の名前による指定は辞書の EAP 種別（56 未満）に限られ、`user_eap_type`/`machine_eap_type` は SIM・TLS・MSCHAPv2・PWD だけ。トンネル内の処理は `virtual_server` の仮想サーバーに渡せ、そこが返す Access-Challenge の EAP-Message は TEAP の EAP-Payload TLV になる。内側の Access-Accept に EAP-MSK があれば内側成功として Crypto-Binding と Result に進み、完了時に MS-MPPE 鍵・EAP-MSK・EAP-EMSK を Access-Accept に入れる | TEAP 専用の TLS 設定を **TLS 1.2 だけ**にする（baseline の EAP-TLS は TLS 1.3 だけ）。トンネル内の仮想サーバー `rd-attest-inner` で、Verifier をつなぐモジュール `rlm_rd_attest` が内側 EAP を処理する。内側の EAP-Request/Identity を TEAP に送らせるため `default_eap_type = tls` を指定する（`rd-attest-inner` は `rlm_eap` を呼ばないので EAP-TLS は動かない） |

現行 OSS で TEAP を使うための構成変更の選択肢（TLS の版）:

| 選択肢 | 内容 | 評価 |
| --- | --- | --- |
| (1) TEAP を TLS 1.2 で使う（**採用**） | FreeRADIUS の TEAP 用 `tls-config` を `tls_min_version = tls_max_version = "1.2"`、端末の `phase1` を `tls_disable_tlsv1_2=0 tls_disable_tlsv1_3=1` にする | OSS の変更なしで使える。外側の TLS が baseline（TLS 1.3）より古い版になる。接続時間の差の一部はこの変更による（[検査結果 8 章](test-results.md#8-t12t13-初回接続時のダミーアテステーションfeaturetpm-attestation)） |
| (2) FreeRADIUS の TEAP に TLS 1.3 を通す変更を加える | `rlm_eap_teap` の TLS 1.3 禁止を外し、RFC 9427 の鍵導出に合わせる | OSS の改変になる。端末側（wpa_supplicant）の TEAP の TLS 1.3 対応と鍵導出の一致も確かめる必要がある。今回は行わない |
| (3) TEAP の TLS 1.3 に対応した新しい版の FreeRADIUS（4.x 系など）に上げる | 版の更新 | 組み込み方（rd-radius）と raddb の作り直しが要る。今回は行わない |

上流の状況（2026-12-17 に確認）: FreeRADIUS は 3.2 系の最新リリースが 3.2.11 で、`v3.2.x` ブランチの `rlm_eap_teap.c` も TLS 1.3 を許さない（`eaptls_session` の `allow_tls13` が `false`）。`master`（4.x 系）には `rlm_eap_teap` がない。hostap の `master` も、TEAP では TLS 1.3 を既定で無効にし（`eap_tls_common.c`）、TLS 1.3 の鍵導出は未実装（`eap_teap_common.c` の "TODO: TLS-PRF for TLSv1.3"）。このため (3) は現時点で選べず、TLS 1.3 にするには (2) を端末側と RADIUS 側の両方に行う必要がある。鍵導出の両端を自作することになり、相互運用はこのラボの組み合わせでしか確かめられない。この版は (1) のまま。

標準の EAP-TLS への独自データの追加や、別経路の独自プロトコルへの置き換えは行っていない。独自なのはトンネル内の EAP 方式（種別 255）の中身だけで、TEAP の EAP-Payload TLV に入る標準の EAP パケットとして運ぶ。

### 13.3 Verifier と判定

- Verifier は rd-radius の実行ファイルに組み込む（`src/radius/verifier.c`）。FreeRADIUS のモジュール `rlm_rd_attest`（同じプロセスに読み込む）が、外側の要求処理（`rd_lab` サーバー）とトンネル内の要求処理（`rd-attest-inner`）から Verifier を呼ぶ。既存の FreeRADIUS 連携とアテステーション判定を、同じ接続（端末の Calling-Station-Id ごとの EAP セッション）の処理で管理する。
- 証明書の認可（baseline の `check-eap-tls` と同じ規則）は、トンネル内の Identity を受けたときに Verifier が行い、`decisions.log` に `authz` 行を書く。
- Verifier は nonce（32 バイト、乱数）と session（8 バイト）を発行し、証拠の session・nonce（一致）・形式（ダミー）・計測値（登録済みの期待値と一致）を照合する。結果を `attest` 行（`段階=アテステーション（ダミー） 結果=OK|NG 理由=…`）に書く。期限（`attest_timeout`、既定 10 秒）内に証拠が届かなければ「応答なし」で NG にする。
- 最終の Access-Accept の直前（外側の post-auth）に、証明書の認可とアテステーションの両方が OK であることを Verifier に再確認する。満たさなければ Access-Reject に変え、EAP-Message を EAP-Failure に置き換え、鍵素材を消す（TEAP が内側の拒否で失敗させるので通常は到達しない防護）。
- 期待値の登録（`etc/attest-registry.conf`）は端末名（証明書の CN）と試験用の計測値（SHA-256 の形の 32 バイト）の組。秘密ではない。

### 13.4 ダミーの範囲と、swtpm への差し替え

| 区分 | この版（ダミー） | 後で swtpm に差し替えるとき |
| --- | --- | --- |
| 端末の証拠生成 | `evidence_dummy.c`: nonce の写しと、設定 `attest_measurement`（試験用の計測値）を返す | 同じインターフェース（`struct rd_evidence_producer`）で、swtpm の Quote を作る生成処理を足す。nonce を Quote の qualifyingData に入れ、`QUOTE_ATTEST`・`QUOTE_SIG`・`PCR_SELECT` の TLV（予約済み）で返す |
| 証拠の形式 | `FORMAT = DUMMY` | `FORMAT = TPM2_QUOTE`（予約済み） |
| Verifier の照合 | nonce と計測値の一致だけ | AK の公開鍵による署名検証、Quote 内の nonce、PCR の期待値、IMA ログの照合（今回は対象外） |
| 開通後 | 再アテステーションなし | 対象外（今回） |

### 13.5 時間計測

端末内・サーバー内の経過時間は単調時計（`CLOCK_MONOTONIC`）の差で記録する。ノードをまたぐ記録は、試行 ID（`<Identity>-<起動ごとの 6 桁>-<連番>`。端末が証拠に入れ、Verifier が同じ ID を記録する）と実時刻で対応付ける。ノードの実時刻の差は区間の計算に使わない。

| 区間 | 計測点 |
| --- | --- |
| 証明書認証の開始から完了まで | RADIUS: TEAP の最初の応答 → トンネル内 Identity と CN の認可 |
| 端末のダミー証拠生成時間 | 端末: 生成処理の呼び出しの前後（ダミー。TPM の時間ではない） |
| RADIUS の nonce 送信から証拠受信まで | RADIUS: nonce を載せた Access-Challenge の送信直前 → 証拠を含む要求の処理開始 |
| Verifier の検証時間 | RADIUS: 照合の前後 |
| 判定から最終 EAP 結果を返すまで | RADIUS: Verifier の判定 → 外側の最終応答（post-auth） |
| EAPOL-Start から Switch のポート開通 | Switch: EAPOL-Start の受信 → ポートの認可 |
| EAPOL-Start から MKA/SA 成立、最初の双方向通信成功まで | 端末 A の観測プログラム（`tests/qemu4/probe-connect.py`）: EAPOL-Start の送信 → 最初の MACsec の受信 → MACsec 経由の最初の Echo 応答 |

### 13.6 守れる範囲と残る限界（この版）

- 守れる範囲: 証明書認証が通っても、ダミーの照合が OK にならなければ最終成功が返らず、ポートは開かない（期待値不一致・nonce 不一致・応答なしで確認。[検査結果 8 章](test-results.md#8-t12t13-初回接続時のダミーアテステーションfeaturetpm-attestation)）。nonce は接続ごとに新しく、別の接続の証拠は session・nonce が一致しない（照合の規則による。過去の証拠そのものを再提示する試験はしていない）。
- 残る限界: 計測値は端末の設定値で、端末の実際の状態を表さない（改変された端末も同じ値を返せる）。証拠に署名がなく、TPM による保護もない。トンネル内で運ぶので回線上の改変・盗聴からは TLS で守られるが、端末自身が偽ることは防げない。開通後の状態変化は検出しない。MKA は事前共有 CAK/CKN なので、アテステーションの結果と MACsec の鍵は結び付いていない。TEAP の外側 TLS は 1.2。

[テスト仕様書](test-spec.md) · [詳細設計書](detailed-design.md) · [README](../README.md) · [ノーマルラボ採用仕様](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/oss-baseline-spec.md) · [保証範囲と根拠](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/security-assurance-design.md)
