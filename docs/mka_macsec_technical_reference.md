# MKA と MACsec の技術調査資料（rd_lab）

| 項目 | 内容 |
| --- | --- |
| 対象ブランチ | `main`（`6dc48db`）。調査時点の作業ツリーに未コミットの変更はない |
| 調査日 | 2026-12-17 |
| 目的 | MKA（IEEE 802.1X の鍵合意）と MACsec（IEEE 802.1AE）について、規格・OSS の実装・rd_lab の利用状態を区別して整理し、rd_lab の責務と、追加すべき試験項目を定める |
| いまの構成との関係 | 本文は、端末間 MACsec（事前共有 CAK、GCM-AES-128）だった `main` の調査記録として残す。いまのブランチ（端末と Switch の間の MACsec、MSK から導出する鍵、GCM-AES-256）との違いは [0.5 節](#05-いまの構成との違いphase-3-完了時点)にまとめた。食い違うところは 0.5 節が正しい |
| 作業範囲 | 調査と文書化だけ。C ソース、ビルド構成、試験スクリプトは変えていない。試験は定義しただけで、実行していない |
| 関連文書 | [基本設計書](basic-design.md)、[詳細設計書](detailed-design.md)、[検査結果](test-results.md)、[システム試験設計書](testing/test-design.md)、[システム試験仕様書](testing/test-specification.md)、[トレーサビリティ表](testing/traceability.md) |
| 試験 ID | 8 章と 9.1 節の「試験項目」は、いまの 32 件（[試験仕様書](testing/test-specification.md)）。本文の T01〜T11 は、旧体系の試験とその結果を指す（[対応](test-spec.md)） |

## 0. 根拠の区別と表記の規則

### 0.1 3 つの区分

この資料では、根拠を次の 3 つに分けて書く。区分をまたいだ推論はしない。規格にあるから OSS にある、OSS にあるから rd_lab で有効、とは判断しない。

| 区分 | 記号 | 何を根拠にするか | この資料での確認方法 |
| --- | --- | --- | --- |
| IEEE 規格の仕様 | **［規格］** | IEEE 802.1X、IEEE 802.1AE の本文 | **規格本文は参照できなかった**（有償・要ログイン）。そのため、条項番号と規定内容は原則として「未確認」とする。OSS のソースコメントが条項を挙げている場合は「OSS が参照する条項（本文は未照合）」と書き、規格の内容としては確定しない |
| OSS の実装 | **［OSS］** | 使用中の版のソースコード | 下の 0.3 の版のソースを読んで確かめた。ファイル名・関数名・行番号は、その版に固有 |
| rd_lab の独自実装・制御 | **［rd_lab］** | rd_lab のソース、テンプレート、設計書、試験結果 | `main`（`6dc48db`）のファイルと、検査結果に記録された実測 |

「実装済み」は、ソースにその処理があることを指す。動作を確かめたかどうかは、別に「確認状況」として書く。QEMU 4 台の試験で観測したものだけを「観測済み」とし、それ以外を検証済みとは書かない。

### 0.2 規格の版と、版の違い

| 文書 | 位置づけ | 本調査での扱い |
| --- | --- | --- |
| IEEE Std 802.1X-2010 | wpa_supplicant 2.12 の MKA 実装（`src/pae/`）がコメントで参照する版 | OSS の参照先として記録。本文は未照合 |
| IEEE Std 802.1X-2020 | 802.1X の改訂版として公開されている（[IEEE 802.1 のページ](https://1.ieee802.org/security/802-1ae/) ほか公開情報）。rd_lab の既存文書（test-spec の T07・T11 の根拠欄）が 802.1X-2020 の 9 章・9.8・12 章を挙げている | **最新版かどうかは本調査で確認できなかった**。既存文書の条項番号も、本調査では本文と照合していない |
| IEEE Std 802.1AE-2006 | Linux カーネルの `drivers/net/macsec.c` と wpa_supplicant の SecY の型（`ieee802_1x_kay.h`）が、コメントで参照する版 | OSS の参照先として記録。本文は未照合 |
| IEEE Std 802.1AEbw-2013 | XPN（64 ビットの PN）を加えた追補。カーネルのコメントは「802.11AEbw-2013」と書いている（`macsec_validate_skb`。802.1AEbw の誤記と考えられるが、推測なので未確認とする） | XPN の扱いを比べる箇所で参照 |
| IEEE Std 802.1AE-2018 | 802.1AE の改訂版。rd_lab の既存文書（T08〜T10 の根拠欄）が 14 章・10.6・10.6.2 を挙げている | 本文は未照合。既存文書の条項番号も、本調査では照合していない |
| IEEE Std 802.1AEdk-2023 | 802.1AE-2018 の追補 4（MAC Privacy protection。2023-08-18 公開。[IEEE 802.1 のページ](https://1.ieee802.org/security/802-1aedk/)） | rd_lab と使用中の OSS は扱っていない。OSS に実装はない（`src/pae/` とカーネルの `macsec.c` に該当する処理は見当たらない） |
| IEEE Std 802.1Xbx-2014 | XPN 用の MKA の拡張を含むとされる追補 | **本調査では内容も存在も確認していない**。名前だけを挙げ、XPN の MKA 側の要件は「未確認」とする |

版の違いで分かっていること:

- wpa_supplicant 2.12 は、MKA を 802.1X-2010 の条項番号で実装している。XPN の暗号スイート（GCM-AES-XPN-128/256）は実装していない（4 章、9 章）。
- カーネル 6.8 は、802.1AE-2006 の条項番号をコメントに残したまま、XPN（802.1AEbw）にも対応している。
- 802.1X-2010 と 802.1X-2020、802.1AE-2006 と 802.1AE-2018 の条項番号の対応、規定の差分は、**本文を参照できないため未確認**。この資料で「規格の章番号」に入れた値は、OSS のコメントが挙げる番号であり、その番号が最新版でも同じ内容を指すとは限らない。

### 0.3 調査に使ったソースの版

| 対象 | 版・識別子 | 入手元と照合 |
| --- | --- | --- |
| wpa_supplicant（端末に組み込み） | 2.12（リリース tar） | ビルド機の `~/oss-src/wpa_supplicant-2.12.tar.gz`。SHA-256 `08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6` は `src/common/oss.mk` の固定値と一致 |
| hostapd（Linux Switch に組み込み） | 2.12.1 | `main` の Switch は `CONFIG_MACSEC` を有効にしていない（`src/switch/hostapd.config`）。MKA・MACsec には関与しないので、本調査ではソースを読んでいない |
| Linux カーネル（試験機） | Ubuntu `6.8.0-147.147-generic`（上流 6.8.12 ベース。`/proc/version_signature` で確認） | Ubuntu の `linux-source-6.8.0_6.8.0-147.147_all.deb`（SHA-256 `3bed6fe7e849829050324edb77f00147c1e0322d64e7646279fe3525b39dc33b`、`Makefile` は 6.8.12）から `drivers/net/macsec.c`、`include/net/macsec.h`、`include/uapi/linux/if_macsec.h` を取り出した。上流 v6.8.12 の `macsec.c` とは差分があり（Ubuntu の追加修正。例: SC=0・ES=0 のフレームの SCI の推定、`macsec_active_sci`）、**本資料の行番号は Ubuntu 版のもの** |
| iproute2（試験機） | Ubuntu パッケージ `6.1.0-1ubuntu6.4`（`ip -V` は `iproute2-6.1.0`） | 上流タグ `v6.1.0` の `ip/ipmacsec.c` を参照した。Ubuntu の追加パッチとの差分は**未確認** |
| 試験機の NIC | QEMU の virtio NIC | `ethtool -k` で `macsec-hw-offload: off [fixed]`。オフロードは使えない |
| rd_lab | `main` `6dc48db` | — |

ソースの参照は `ファイル:行` で書く。行番号はこの節の版のもの。

### 0.4 rd_lab（main）の MKA・MACsec の構成（前提）

| 項目 | 内容（［rd_lab］） |
| --- | --- |
| MACsec の終端 | 端末 A・B（PC 終端）。Linux Switch は MKA（EAPOL type 5）と MACsec（0x88E5）を、両ポートが認可済みのときだけ中継する（`src/switch/templates/port.nft` の `forward` チェーン、ブリッジの `group_fwd_mask=8`）。Switch 自身は MKA も MACsec も終端しない |
| MKA の鍵 | **事前共有 CAK/CKN**。`scripts/pki.sh` が CAK 32 バイト（`openssl rand -hex 32`）と CKN 16 バイトを作り、A と B に同じ値を置く。EAP の MSK からの CAK の導出は**使っていない** |
| KaY の起動 | 端末自身の最終 EAP 成功の後に、`rd-supplicant` が組み込みの wpa_supplicant に 2 つ目のインターフェース（ドライバ `macsec_linux`、`templates/kay.conf`）を追加する。ここで wpa_supplicant が `ieee802_1x_create_preshared_mka` で MKA の参加者を作る（[詳細設計書 4.3](detailed-design.md#43-初期化から-mka-起動まで)） |
| 認証用インターフェース | ドライバ `wired`、`templates/auth.conf`。`macsec_policy` を書いていないので、このインターフェースには KaY がない。EAP 成功時の `ieee802_1x_notify_create_actor`（`wpa_supplicant/wpas_glue.c:323`）は、`wpa_s->kay` が NULL なので何もしない（`wpas_kay.c:313`） |
| MACsec の設定（`kay.conf`） | `macsec_policy=1`、`macsec_integ_only=0`（暗号化あり）、`macsec_replay_protect=1`、`macsec_replay_window=0`、`eapol_version=3`。`macsec_csindex`、`mka_priority`、`macsec_port`、`macsec_offload`、`macsec_icv_indicator` は指定なし（既定値: 0、255、1、0、0） |
| rd_lab が自分で行う MACsec の操作 | MACsec IF に IP アドレスを付けて UP にする（`ensure_macsec_interface_address`、`src/supplicant/main.c:316`）。KaY の内部状態を読んで状態表示と事象ログに出す（`collect_mka_sa_summary`、読み取りだけ）。切断時に KaY のインターフェースを削除する。**SA・SC・鍵・PN をカーネルに直接設定する処理はない** |

### 0.5 いまの構成との違い（Phase 3 完了時点）

`feature/switch-terminated-macsec` の `622b4a2` の構成。端末は wpa_supplicant 2.12、Switch は hostapd 2.12 の KaY を使う（同じ `src/pae/` の実装）。

| 項目 | 本文（`main`） | いまの構成 | 本文の関係する節 |
| --- | --- | --- | --- |
| MACsec の終端 | 端末 A と端末 B | 端末と Switch。区間 A と B は独立 | 0.4、1.7、4.3 |
| Switch の役割 | MKA と MACsec を中継する | 両方を終端する。復号したデータを、条件のそろった仮想 NIC の間だけで転送する | 1.7 |
| CAK/CKN | 事前共有。32 バイトと 16 バイト | EAP-TLS の MSK と Session-Id から導出。各 16 バイト | 2.3、2.4、FN-19、FN-20 |
| 参加者を作る関数 | `ieee802_1x_create_preshared_mka` | 端末 `ieee802_1x_notify_create_actor`、Switch `ieee802_1x_notify_create_actor_hapd` | 2.3 |
| Key Server | 優先度と MAC で選ぶ | Switch。EAP から導出した鍵では、Authenticator が必ず担う | 2.5、F-16 |
| 参加者の寿命 | 相手がいなくても残る | 対向を失うと約 6 秒で消える。応答がなければ送信は 5 回まで。端末は新しい認証からやり直す | 2.4、4.1、F-17 |
| 暗号スイート | GCM-AES-128、SAK 16 バイト | GCM-AES-256（`macsec_csindex=1`）、SAK 32 バイト | 0.4、2.6、7.1、F-14 |
| Distributed SAK の本体 | 28 バイト（ID なし） | 暗号スイートの ID 8 バイトと、包んだ SAK 40 バイトを含む | 2.6、3.1 |
| KEK・ICK | 32 バイト | 16 バイト（CAK と同じ長さ） | 2.1 |

認証から SA までの処理の流れ:

| 段階 | 端末 | Switch | 根拠 |
| --- | --- | --- | --- |
| 1. 認証と MSK | EAP-TLS 1.3。TLS の exporter から MSK 64 バイトを得る | EAP を中継する | RFC 9190 2.3 |
| 2. MSK の受け渡し | — | Access-Accept の MS-MPPE-Recv-Key・Send-Key を hostapd が復号する | RFC 2548、RFC 7268 |
| 3. Session-Id | 自分の TLS から作る（65 バイト、先頭 0x0D） | EAP-Key-Name を要求して受け取る | RFC 9190 2.3、RFC 7268 2.2 |
| 4. 開始の判断 | `check_authentication_progress` → `start_kay` → `create_mka_actor` | `on_station_authorized` → `synchronize_kay_with_session` → `start_session` → `start_kay` | rd_lab |
| 5. CAK・CKN | `ieee802_1x_cak_aes_cmac`、`ieee802_1x_ckn_aes_cmac`（2.3 節の式） | 同じ関数 | OSS。IEEE 802.1X の本文は未照合 |
| 6. KEK・ICK | `ieee802_1x_kek_aes_cmac`、`ieee802_1x_ick_aes_cmac` | 同じ関数 | OSS（同上） |
| 7. MKA | 対向を確かめ、SAK を受け取って展開する | `ieee802_1x_kay_generate_new_sak` で 256 bit の SAK を作り、KEK で包んで配る | OSS（同上） |
| 8. SA の設定 | `driver_macsec_linux.c` → netlink → `macsec0` | 同じドライバ → `macsec-a`・`macsec-b` | OSS、カーネル |
| 9. 使ってよいかの判断 | `is_macsec_ready`（SA と暗号スイート） | `is_forwarding_permitted`（6 条件） | rd_lab |

担当の分け方:

| 担当 | すること |
| --- | --- |
| FreeRADIUS | 証明書の検証、MSK と Session-Id の生成、応答への格納 |
| wpa_supplicant、hostapd | EAP、CAK から SAK までの鍵の導出と消去、MKA、カーネルへの SA の設定 |
| Linux カーネル | GCM-AES-256 による暗号化・復号、完全性とリプレイの検査 |
| rd_lab | どのセッションの鍵で KaY を動かすか、いつ捨てるか、転送を許すか。**鍵の値は読まない** |

`eap_mka_keys.py`（試験用）で、段階 5〜7 の計算を製品とは別に行い、回線上の MKPDU の CKN・ICV・SAK の長さと一致することを確かめた（[P2-04、P3-02](phase2-phase3-results.md)）。CAK・KEK・ICK は 128 bit なので、SAK が 256 bit でも全体の強度は 256 bit とは言えない。

本文の発見事項のうち、F-01（鍵が EAP と結び付いていない）は解消した。F-17（送信が 5 回まで）はこの構成に当てはまるので、12 秒で認証からやり直す処理を入れた。F-03（Key Server が「MACsec 不要」と助言すると平文を許す）は、鍵を持つのが Switch だけになり、Switch は物理 NIC の入口で平文を捨てるが、端末自身の動作は試験していない。

---

## 1. MKA と MACsec の関係

### 1.1 IEEE 802.1X と IEEE 802.1AE の関係

| 規格 | 主な役割 | rd_lab で使う部分 |
| --- | --- | --- |
| IEEE 802.1X（ポートベースのネットワークアクセス制御） | PAE（Port Access Entity）、EAPOL、EAP によるポートの認証と認可、MKA（MACsec Key Agreement）、鍵の階層（CAK → ICK・KEK、SAK の配布） | EAPOL・EAP-TLS による認証（Switch の Authenticator と端末の Supplicant）。MKA（端末どうし。事前共有 CAK） |
| IEEE 802.1AE（MAC Security） | SecY（MAC Security Entity）がフレームを保護する: SecTAG、暗号スイート（GCM-AES）、ICV、PN によるリプレイ保護、SC・SA の管理 | Linux カーネルの `macsec` ドライバ（端末 A・B） |

802.1AE だけでは、どの鍵（SAK）をどの SA に入れるかは決まらない。鍵の生成、配布、切り替えは 802.1X の MKA が担う。逆に MKA は、データフレームを自分で暗号化しない。**MKA が制御プレーン、MACsec の SecY がデータプレーン**である。

```mermaid
flowchart TB
    subgraph CP["制御プレーン（ユーザー空間: 組み込み wpa_supplicant 2.12）"]
        PAE["PAE<br/>EAPOL の送受信<br/>（Supplicant / Authenticator）"]
        KAY["KaY（Key Agreement Entity）<br/>MKA: 参加者・ピア・鍵サーバー選出<br/>SAK の生成・配布<br/>src/pae/ieee802_1x_kay.c"]
        CPM["CP（Controlled Port の状態機械）<br/>SA の導入・切り替え・退役の順序<br/>src/pae/ieee802_1x_cp.c"]
        DRV["SecY 操作の層<br/>src/pae/ieee802_1x_secy_ops.c<br/>→ src/drivers/driver_macsec_linux.c"]
        PAE --> KAY
        KAY <--> CPM
        KAY --> DRV
        CPM --> DRV
    end
    subgraph DP["データプレーン（Linux カーネル 6.8.0-147）"]
        SECY["SecY = MACsec 仮想 IF（macsec0）<br/>drivers/net/macsec.c<br/>TX SC/SA、RX SC/SA、GCM-AES、PN、統計"]
        PHY["物理 NIC（ens4 など）<br/>= 共通ポート（Uncontrolled Port 側）"]
        SECY -->|"0x88E5 のフレームを送る"| PHY
        PHY -->|"rx_handler（macsec_handle_frame）"| SECY
    end
    DRV -->|"Netlink: rtnetlink（IF の作成・属性）<br/>Generic Netlink "macsec"（SC・SA・PN）"| SECY
    PAE -->|"EAPOL（0x888E）: l2_packet で物理 NIC から直接送受信"| PHY
```

### 1.2 KaY、SecY、CP、PAE の役割

| 要素 | 規格上の位置づけ（［規格］） | 使用中の OSS での実体（［OSS］） | rd_lab の関与（［rd_lab］） |
| --- | --- | --- | --- |
| PAE | 802.1X のポートアクセスの実体。Supplicant・Authenticator・KaY を含む。条項は未確認 | wpa_supplicant の EAPOL 状態機械（`src/eapol_supp/`）と KaY | 認証用と KaY 用の 2 つのインターフェースを、同じアクセス NIC に順に追加する |
| KaY | MKA を実行する実体。条項は未確認（OSS は 802.1X-2010 の 9 章を参照） | `struct ieee802_1x_kay`、`struct ieee802_1x_mka_participant`（`src/pae/ieee802_1x_kay.h`、`ieee802_1x_kay_i.h`） | 設定（`kay.conf`）を渡すだけ。状態を読み取って表示する |
| CP（Controlled Port） | Controlled Port の状態機械。SA の導入と切り替えを SecY に指示する。OSS は 802.1X-2010 の 12 章を参照（本文未照合） | `src/pae/ieee802_1x_cp.c`。状態 INIT、CHANGE、ALLOWED、AUTHENTICATED、SECURED、RECEIVE、RECEIVING、READY、TRANSMIT、TRANSMITTING、ABANDON、RETIRE | 関与しない |
| SecY | データフレームを保護する実体。802.1AE で定義（条項は未確認） | Linux の MACsec 仮想 IF（`struct macsec_secy`、`include/net/macsec.h`） | IP アドレスを付けるだけ |
| Controlled Port / Uncontrolled Port | 保護されたフレームだけを上位に渡すポートと、保護しないポート | Controlled Port = MACsec 仮想 IF（`macsec0`）。Uncontrolled Port = 物理 NIC（EAPOL・MKA はここを通る）。CP の `controlled_port_enabled` は MACsec IF の `IFF_UP` に対応する（`driver_macsec_linux.c:182` `try_commit`） | MACsec IF の UP は rd-supplicant も行う（`bring_interface_up`）。CP が下げた IF を rd-supplicant が上げ直すかは**未確認**（10 章の MM-C06 で確かめる） |

### 1.3 wpa_supplicant と Linux カーネルの責務分担

| 機能 | wpa_supplicant 2.12（ユーザー空間） | Linux カーネル `macsec`（データプレーン） | rd_lab |
| --- | --- | --- | --- |
| EAP 認証 | ○ | — | 起動・監視 |
| CAK/CKN の取得 | ○（PSK を設定から読む、または MSK から導出） | — | PSK のファイルを読み、テンプレートに入れる |
| ICK・KEK の導出 | ○（`ieee802_1x_key.c`） | — | — |
| MKPDU の作成・ICV・検証 | ○（`ieee802_1x_kay.c`） | — | — |
| ピアの管理、生存確認、鍵サーバー選出 | ○ | — | — |
| SAK の生成と暗号化配布（AES Key Wrap） | ○ | — | — |
| SC・SA の作成・有効化・削除の判断と順序 | ○（KaY と CP） | 指示どおりに作る | — |
| SA への SAK の設定 | ○（Netlink で渡す） | 保持して暗号化に使う | — |
| フレームの暗号化・ICV の付与・検証 | — | ○ | — |
| PN の加算、リプレイ判定 | 読み取りと設定だけ（LPN の通知、PN 枯渇の判定） | ○ | — |
| PN 枯渇時の送信停止 | 枯渇の前に鍵を更新する（`pn_exhaustion` 0xC0000000） | 0xFFFFFFFF を使った後に送信 SA を無効化する | — |
| 統計 | 読むだけ | ○ | 試験スクリプトが `ip -s macsec show` で読む |

### 1.4 Netlink によるカーネル制御（概要）

wpa_supplicant の `macsec_linux` ドライバは 2 種類の Netlink を使う（詳細は 8 章）。

- **rtnetlink**（libnl-route の `rtnl_link_*`）: MACsec 仮想 IF の作成・削除と、SecY の属性（`IFLA_MACSEC_*`: SCI、暗号スイート、protect、encrypt、replay、window、offload、encoding SA）の設定。IF の UP/DOWN。
- **Generic Netlink ファミリ `macsec`**（`MACSEC_CMD_*`）: 受信 SC、送信 SA・受信 SA の作成・更新・削除、PN の取得（`MACSEC_CMD_GET_TXSC` のダンプ）と設定、オフロードの更新。

### 1.5 MACsec 仮想 IF と物理 NIC の関係

```text
            上位層（IP: 198.18.30.x/24。rd-supplicant が付ける）
                         │
                ┌────────┴────────┐
                │  macsec0        │  ← Controlled Port（SecY）
                │  TX SC（SCI=自MAC+port 1）│     送信: 平文 → SecTAG+暗号文+ICV
                │  RX SC（相手の SCI）×n   │     受信: 検証に通ったものだけ上へ
                └────────┬────────┘
                         │ real_dev
   EAPOL/MKA（0x888E） ──┤
   l2_packet で直接       │
                ┌────────┴────────┐
                │  ens4（物理 NIC） │  ← Uncontrolled Port 側
                └────────┬────────┘   受信: 0x88E5 → macsec_handle_frame
                         │            それ以外 → handle_not_macsec
                     ケーブル1        （EAPOL・平文は物理 NIC の上位へ PASS）
```

- 物理 NIC で受けた 0x88E5 以外のフレーム（EAPOL、MKPDU、平文）は、`handle_not_macsec`（`macsec.c:1006`）で `RX_HANDLER_PASS` され、物理 NIC の上位層に渡る。`validate_frames=strict` なら MACsec IF には渡さず `InPktsNoTag` を数える（`macsec.c:1098`）。
- つまり、**平文は MACsec IF には入らないが、物理 NIC には届く**。物理 NIC に IP アドレスがあれば、そこで平文通信が成り立つ。rd_lab の端末は物理 NIC に IP を付けない（試験の平文迂回のときだけ付ける）。A↔B 間の平文の中継は、Switch の nftables が止める（［rd_lab］）。

### 1.6 オフロード有効時と無効時の違い

| 項目 | オフロードなし（rd_lab の QEMU） | オフロードあり（PHY / MAC） |
| --- | --- | --- |
| 暗号化・検証の場所 | カーネルの `macsec_encrypt` / `macsec_decrypt`（crypto API の AEAD） | NIC または PHY のハードウェア。`macsec_start_xmit` はオフロード時に暗号化せずに real_dev へ渡す（`macsec.c:3488` 以降） |
| PN・統計 | カーネルが管理 | ドライバ（`struct macsec_ops`）経由。挙動はハードウェアによる |
| 受信の振り分け | SecTAG の SCI で RX SC を探す | ハードウェアが SecTAG を外す。メタデータ（`md_dst`）がない場合、宛先 MAC で MACsec IF に振り分ける。カーネルのコメントは、この経路はブロードキャスト・マルチキャストと平文を区別できず安全でない、と書いている（`macsec_handle_frame` 内のコメント、`macsec.c:1057`） |
| 設定 | `macsec_offload=0`（既定） | wpa_supplicant の `macsec_offload=1/2`。libnl が `LIBNL_HAS_OFFLOAD` を持たないと、0 以外はエラー（`driver_macsec_linux.c:486`） |
| rd_lab での状態 | 使用（virtio NIC は `macsec-hw-offload: off [fixed]`） | **ハードウェア依存**。未評価 |

### 1.7 平文通信経路と MACsec 通信経路

```mermaid
flowchart LR
    subgraph A["端末A"]
        A_IP["IP 198.18.30.11<br/>（macsec0）"]
        A_M["macsec0"]
        A_P["ens4"]
        A_IP --> A_M --> A_P
        A_P2["ens4 に試験時だけ<br/>198.18.40.11（平文）"]
    end
    subgraph S["Linux Switch（main）"]
        SA["ポート A"]
        SB["ポート B"]
        NFT["nft bridge rd_lab forward<br/>両ポート認可時: 0x88E5 と MKA だけ accept<br/>それ以外: drop"]
        SA --> NFT --> SB
    end
    subgraph B["端末B"]
        B_P["ens4"] --> B_M["macsec0"] --> B_IP["198.18.30.12"]
    end
    A_P -->|"MACsec（E=1, C=1）"| SA
    A_P2 -.->|"平文: Switch で drop"| SA
    SB --> B_P
```

### 1.8 MACsec 通信中の MKA の並行動作

MACsec でデータを送っている間も、KaY は MKPDU を送り続ける（5 章）。MKPDU は EAPOL（0x888E）で、MACsec IF を通らない。物理 NIC から `l2_packet` で直接送る（`ieee802_1x_participant_send_mkpdu`、`ieee802_1x_kay.c:2505`）。したがって MKPDU は暗号化されず、MKPDU 自身の ICV（AES-CMAC）で守られる。MKA が止まると、MACsec のデータが流れていてもピアは寿命切れになり、SA が消える（5.4 節）。

### 1.9 MACsec 単体でできることと、MKA の制御が必要なこと

| 機能 | MACsec（カーネル）だけでできるか | 根拠（［OSS］） |
| --- | --- | --- |
| 与えられた SAK でのフレームの暗号化・完全性保護 | できる | `macsec_encrypt`（`macsec.c:592`） |
| 受信フレームの完全性検証、改変フレームの破棄 | できる | `macsec_decrypt`、`macsec_post_decrypt`（`macsec.c:734`） |
| リプレイ保護（window） | できる | `macsec_handle_frame` の PN 判定（`macsec.c:1240` 付近）と `macsec_post_decrypt` |
| PN 枯渇時の送信停止 | できる（停止するだけ） | `tx_sa_update_pn`（`macsec.c:476`）→ `__macsec_pn_wrapped`（`macsec.c:459`） |
| SAK の生成 | **できない** | カーネルには鍵を生成するコードがない。SA の鍵は `MACSEC_SA_ATTR_KEY` で外から渡す必要がある（`validate_add_txsa` は KEY を必須とする、`macsec.c:1979`） |
| 鍵の交換・配布、相手の認証 | **できない** | 同上。Netlink の要求に従って SA を作るだけ |
| 鍵の更新（PN 枯渇の前の切り替え） | **できない** | 送信 SA の切り替え（encoding SA）は外からの `IFLA_MACSEC_ENCODING_SA` の指示による（`macsec_changelink_common`、`macsec.c:3870`） |
| 相手の生存確認 | **できない** | カーネルには MKA に当たる処理がない |
| 認証結果に基づく開通 | **できない** | 認可の判断は KaY・CP と、Switch の 802.1X が担う |

---

## 2. 鍵と識別子

### 2.1 用語一覧

正式名称は OSS のソース・コメントにある名称を書く（規格本文での表記は未確認）。

| 略称 | 正式名称 | 用途 | 生成主体 | 管理主体 | 保持場所（rd_lab main） | 更新条件 | 使用箇所 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| MSK | Master Session Key | EAP の成功で得る鍵素材。802.1X では CAK・CKN の導出元にできる | EAP 方式（EAP-TLS の TLS エクスポート。端末と RADIUS） | EAPOL 状態機械（端末）、RADIUS → Authenticator | 端末の wpa_supplicant のメモリ。**main では MKA に使っていない** | EAP の認証ごと | main: なし。wpa_supplicant の `ieee802_1x_notify_create_actor`（`wpas_kay.c:303`）が使う設計 |
| CA | Connectivity Association | 同じ CAK を持つ参加者の集まり | 概念（設定で決まる） | 各 KaY | — | CAK の変更 | MKPDU の CKN で区別する |
| CAK | Secure Connectivity Association Key | CA の長期鍵。ICK・KEK・SAK の導出元 | main: `scripts/pki.sh`（ビルド機、`openssl rand -hex 32` = 32 バイト）。EAP 方式なら MSK から導出（16 バイト） | rd-supplicant（ファイルを読みテンプレートへ）、KaY（`participant->cak`） | 秘密バンドル `a/mka.cak`・`b/mka.cak`（0600）→ memfd で wpa_supplicant へ → 参加者のメモリ | main: 手動で入れ替えるだけ（自動更新なし） | ICK・KEK・SAK の KDF |
| CKN | CAK Name | CAK の識別子。MKPDU に平文で載る | main: `pki.sh`（16 バイト）。EAP 方式なら MSK と EAP Session-Id から導出（16 バイト） | 同上 | `a/mka.ckn`・`b/mka.ckn` → 参加者 | CAK と同時 | MKPDU の Basic Parameter Set、KEK・ICK の KDF の Context（先頭 16 バイト） |
| KEK | Key Encrypting Key | SAK を AES Key Wrap で包む鍵 | KaY（`ieee802_1x_kek_aes_cmac`、`ieee802_1x_key.c:137`） | KaY | 参加者のメモリ（`participant->kek`）。長さ = CAK の長さ（main は 32 バイト） | 参加者を作るとき（CAK ごと） | Distributed SAK の作成・展開 |
| ICK | ICV Key | MKPDU の ICV（AES-CMAC）の鍵 | KaY（`ieee802_1x_ick_aes_cmac`、`ieee802_1x_key.c:158`） | KaY | 参加者のメモリ。長さ = CAK の長さ | 参加者を作るとき | MKPDU の ICV の計算と検証 |
| SAK | Secure Association Key | データフレームを暗号化する鍵 | 鍵サーバーの KaY（`ieee802_1x_kay_generate_new_sak`、`ieee802_1x_kay.c:2135`） | KaY（`struct data_key`）、カーネル（SA の crypto tfm） | KaY のメモリ、カーネルの SA。GCM-AES-128 なので 16 バイト | 鍵サーバーの選出・参加者の変化、PN 枯渇、暗号スイートの変更（6 章） | 送信 SA・受信 SA |
| SC | Secure Channel | 1 送信者から受信者への一方向の通信路。SA の入れ物 | 送信 SC: KaY が参加者を作るとき（= MACsec IF の作成）。受信 SC: ピアを live peer にしたとき | KaY、カーネル | カーネルの SecY（`tx_sc`、`rx_sc` のリスト） | 参加者・ピアの作成と削除 | 送受信 |
| SCI | Secure Channel Identifier | SC の識別子。MAC アドレス 6 バイト＋ポート番号 2 バイト | KaY（自分の MAC と `macsec_port`、既定 1） | KaY、カーネル | MKPDU の Basic Parameter Set、SecTAG（SC=1 のとき） | 変わらない | 受信 SC の検索（`find_rx_sc`） |
| SA | Secure Association | 1 つの SAK で保護される SC 内の関係。AN で区別 | KaY が CP の指示で作る | KaY、カーネル | カーネルの `tx_sc.sa[AN]`、`rx_sc.sa[AN]`（各 4 つ） | SAK ごと | 送受信 |
| AN | Association Number | SC の中の SA の番号（2 ビット、0〜3） | 鍵サーバー（`dist_an`。新しい SAK ごとに +1、3 の次は 0） | KaY | SecTAG の TCI の下位 2 ビット、Distributed SAK の DAN | 新しい SAK ごと | 受信 SA の検索、送信 SA の選択 |
| PN | Packet Number | フレームごとの番号。GCM の IV の一部とリプレイ判定 | カーネル（送信 SA ごと） | カーネル。KaY は読み取りと設定 | SecTAG（4 バイト）、`tx_sa->next_pn`、`rx_sa->next_pn` | フレームごとに +1。新しい SA で 1 から | 暗号化・リプレイ判定 |
| XPN | Extended Packet Number | 64 ビットの PN。SecTAG には下位 32 ビットだけ載る | カーネル（XPN の暗号スイートのとき） | カーネル | `tx_sa->next_pn`（64 ビット）、SSCI・salt | — | **wpa_supplicant 2.12 は対応していない**（9 章 F-13） |
| KN | Key Number | 鍵サーバーが SAK に付ける 32 ビットの番号 | 鍵サーバー（`dist_kn`。1 から +1） | KaY | Distributed SAK、SAK Use、KI | 新しい SAK ごと | KI の一部 |
| KI | Key Identifier | SAK の識別子 = 鍵サーバーの MI（12 バイト）＋KN（4 バイト） | 鍵サーバー | KaY、カーネル（`MACSEC_SA_ATTR_KEYID`、16 バイト） | `ip macsec show` の SA の行の `key` 欄 | 新しい SAK ごと | SAK Use、SA の識別。**値は鍵ではない** |
| MI | Member Identifier | MKA の参加者の 96 ビットの乱数の識別子 | KaY（`reset_participant_mi`、`os_get_random`） | KaY | MKPDU の Basic Parameter Set、ピアのリスト | 参加者の作成、MI の衝突、鍵サーバーの喪失など（5 章） | ピアの識別、KI |
| MN | Message Number | 参加者が MKPDU ごとに +1 する 32 ビットの番号 | KaY（`ieee802_1x_mka_encode_basic_body` で +1） | KaY | MKPDU の Basic Parameter Set、ピアのリストの各項目 | MKPDU ごと | 生存確認、MKPDU のリプレイ対策 |
| ICV | Integrity Check Value | MKPDU では AES-CMAC の値（16 バイト）。MACsec では GCM のタグ（rd_lab は 16 バイト） | MKPDU: KaY。MACsec: カーネル | — | MKPDU の末尾、MACsec フレームの末尾 | フレームごと | 完全性の検証 |

### 2.2 鍵と識別子の関係

```mermaid
flowchart TB
    subgraph EAP["EAP（main では MKA に未使用）"]
        MSK["MSK（先頭 16 バイトを使用）"]
        SID["EAP Session-Id"]
    end
    subgraph PSK["事前共有（main で使用）"]
        PCAK["mka.cak（32 バイト）"]
        PCKN["mka.ckn（16 バイト）"]
    end
    CAK["CAK"]
    CKN["CKN"]
    MSK -->|"KDF 'IEEE8021 EAP CAK'<br/>Context = 2 つの MAC（小さい順）"| CAK
    MSK -->|"KDF 'IEEE8021 EAP CKN'<br/>Context = Session-Id ‖ 2 つの MAC"| CKN
    SID --> CKN
    PCAK --> CAK
    PCKN --> CKN
    CAK -->|"KDF 'IEEE8021 ICK'<br/>Context = CKN 先頭 16 バイト"| ICK["ICK"]
    CAK -->|"KDF 'IEEE8021 KEK'<br/>Context = CKN 先頭 16 バイト"| KEK["KEK"]
    CAK -->|"KDF 'IEEE8021 SAK'<br/>Context = 乱数 ‖ ピアの MI… ‖ 自分の MI ‖ KN"| SAK["SAK（16 バイト）"]
    ICK -->|"AES-CMAC"| MICV["MKPDU の ICV"]
    KEK -->|"AES Key Wrap"| WSAK["Distributed SAK（24 バイト）"]
    SAK --> WSAK
    SAK --> SA["SA（AN 0〜3）<br/>KI = 鍵サーバーの MI ‖ KN"]
    SA --> SC["SC（SCI = MAC ‖ port）"]
    SA --> PN["PN（SA ごと、1 から）"]
```

### 2.3 EAP（EAP-TLS など）由来の鍵素材から CAK・CKN を導出する方法

［OSS］wpa_supplicant 2.12（`wpas_kay.c:303` `ieee802_1x_notify_create_actor`、`ieee802_1x_key.c`）:

1. EAPOL 状態機械から MSK を取り出し、先頭 16 バイトだけを使う（`DEFAULT_KEY_LEN` 16、`ieee802_1x_auth_get_msk`、`wpas_kay.c:274`）。
2. EAP Session-Id を取り出す（`eapol_sm_get_session_id`）。取れなければ MKA を作らない（`Could not get EAP Session Id`）。
3. `CAK = KDF(MSK, "IEEE8021 EAP CAK", MAC1 ‖ MAC2, 128)`。MAC1・MAC2 は自分と相手の MAC アドレスを小さい順に並べたもの（`joint_two_mac`、`ieee802_1x_key.c:21`）。
4. `CKN = KDF(MSK, "IEEE8021 EAP CKN", Session-Id ‖ MAC1 ‖ MAC2, 128)`。
5. KDF は AES-CMAC によるカウンタ形式（`aes_kdf`、`ieee802_1x_key.c:34`: 入力 = カウンタ 1 バイト ‖ ラベル ‖ 0x00 ‖ Context ‖ 出力ビット長 2 バイト）。
6. 端末（Supplicant）は `EAP_EXCHANGE` モード、`is_authenticator=false` で参加者を作る。この場合、端末は鍵サーバーになれない（`can_be_key_server=false`、`ieee802_1x_kay.c:3666` 以降）。Authenticator 側が鍵サーバーになる設計。

ソースのコメントは、これらの式の根拠として 802.1X-2010 の 6.2.1（KDF）と 6.2.2（CAK・CKN）を挙げている。**規格本文との照合は未実施**。

［rd_lab］main はこの経路を使っていない（0.4 節）。`feature/switch-macsec-eap-keys` ブランチ（作業中、未コミット）で、Switch が各ポートで MKA を終端し、EAP の鍵素材から CAK・CKN を導出する構成を開発している。本資料の対象外。

### 2.4 事前共有 CAK（PSK）と EAP 由来の CAK の違い

| 観点 | PSK（main） | EAP 由来（wpa_supplicant の EAP_EXCHANGE） |
| --- | --- | --- |
| 参加者の作成 | `ieee802_1x_create_preshared_mka`（`wpas_kay.c:377`）。KaY 用インターフェースの設定時 | `ieee802_1x_notify_create_actor`。EAP の成功時（`wpas_glue.c:323`） |
| モード | `PSK` | `EAP_EXCHANGE` |
| 鍵サーバーになれるか | なれる（`can_be_key_server=true`）。選出で決まる | Supplicant はなれない。Authenticator が必ずなる（`is_obliged_key_server`） |
| 参加者の寿命 | ピアが現れなくても参加者を消さない（`mka_life` を使わない、`ieee802_1x_kay.c:3818` 付近のコメント） | ピアが `MKA_LIFE_TIME`（6 秒）以内に現れなければ参加者を消す |
| MKPDU の送信回数 | 制限なし | 有効な MKPDU を受けない間は `MAX_RETRY_CNT`（5）回まで（`ieee802_1x_participant_timer`、`ieee802_1x_kay.c:2558`） |
| EAP セッションとの結び付き | **ない**。同じ CAK を持つ機器なら、どの EAP セッションとも無関係に MKA が成り立つ（[基本設計書 9 章](basic-design.md#9-基準構成で守れる範囲と残る限界)の残る限界） | ある。CKN に Session-Id が入る |
| CAK の配布 | 秘密バンドルを手で置く | 配らない（両端で導出） |
| CAK の長さ | 16 または 32 バイト（main は 32） | 16 バイト（`DEFAULT_KEY_LEN`） |

### 2.5 鍵サーバー（Key Server）の選出

［OSS］`ieee802_1x_kay_elect_key_server`（`ieee802_1x_kay.c:2287`）:

- 選出は live peer のリストが変わるたびに行う（MKPDU を受けてピアを live にしたとき、ピアが寿命切れになったとき）。
- 候補は、MKPDU の Basic Parameter Set で Key Server フラグを立てているピアと、自分（`can_be_key_server` のとき）。
- 比較は `compare_priorities`（`ieee802_1x_kay.c:2270`）: Key Server Priority の数値が小さいほうが勝つ。同じなら **MAC アドレス（SCI の先頭 6 バイト）** を `memcmp` で比べ、小さいほうが勝つ。**ポート番号は比べない**。自分と同じ値（同じ優先度・同じ MAC）のピアがいると「duplicate MAC」として選出しない。
- EAP_EXCHANGE で Authenticator のときは、比較せず自分が鍵サーバーになる（`is_obliged_key_server`）。

［rd_lab］A・B とも `mka_priority` 未指定 = 255（`DEFAULT_PRIO_NOT_KEY_SERVER`、`ieee802_1x_defs.h:84`）。名前は「鍵サーバーにならない」だが、2.12 の選出処理はこの値を特別扱いしない（`compare_priorities` は数値を比べるだけ）。したがって **MAC アドレスの小さい端末が鍵サーバーになる**（ソースからの推論。T11 では端末 A が `key_server=yes` だったことを記録しているが、規則そのものは試験していない。MM-B07）。

［規格］鍵サーバーの選出規則の条項と、優先度 255 の意味は**未確認**。

### 2.6 SAK の生成と暗号化配送

［OSS］

1. 生成（`ieee802_1x_kay_generate_new_sak`、`ieee802_1x_kay.c:2135`）: 鍵サーバーだけ。live peer が 1 つ以上必要。直前の配布から `MKA_LIFE_TIME`（6 秒）経っていなければ作らない。`SAK = KDF(CAK, "IEEE8021 SAK", 乱数(SAK 長) ‖ 全 live peer の MI ‖ 自分の MI ‖ KN, SAK 長)`（`ieee802_1x_sak_aes_cmac`、`ieee802_1x_key.c:205`）。KN の値は、ホストのバイト順のまま Context に入れている（`os_memcpy(..., &kay->dist_kn, ...)`）。KN = `dist_kn`（1 から）、AN = `dist_an`（0 から。生成のたびに +1、3 の次は 0）。
2. 配送（`ieee802_1x_mka_encode_dist_sak_body`、`ieee802_1x_kay.c:1616`）: `aes_wrap(KEK, SAK)`。GCM-AES-128 では包んだ SAK は 24 バイト。既定の暗号スイート（`macsec_csindex=0`）では暗号スイートの ID を載せない（パラメータセットの本体 28 バイト）。それ以外では 8 バイトの ID を前に置く。
3. 受信（`ieee802_1x_mka_decode_dist_sak_body`、`ieee802_1x_kay.c:1687`）: 鍵サーバーでない principal だけが受け付ける。送信者が live peer で、選出した鍵サーバーの SCI であることを確かめてから `aes_unwrap`。同じ KI の SAK がすでにあれば何もしない。CP に新しい SAK を通知する（`ieee802_1x_cp_signal_newsak`）。

### 2.7 送信 SC と受信 SC、送信 SA と受信 SA の関係

```text
端末A（SCI_A = MAC_A:0001）                    端末B（SCI_B = MAC_B:0001）
┌───────────────────────────┐                ┌───────────────────────────┐
│ TX SC (SCI_A)             │  ──────────▶   │ RX SC (SCI_A)             │
│   TX SA[AN=0] SAK#1 PN=…  │   SecTAG       │   RX SA[AN=0] SAK#1 next=…│
│   TX SA[AN=1] SAK#2 PN=…  │   (SC=1,       │   RX SA[AN=1] SAK#2       │
│   encoding_sa = 使用中の AN│    AN, PN)     │                           │
│ RX SC (SCI_B)             │  ◀──────────   │ TX SC (SCI_B)             │
│   RX SA[AN=0] SAK#1       │                │   TX SA[AN=0] SAK#1       │
└───────────────────────────┘                └───────────────────────────┘
```

- 各端末は送信 SC を 1 つ（自分の SCI。MACsec IF と同じ寿命）と、live peer ごとに受信 SC を 1 つ持つ。
- 同じ SAK（同じ KI・同じ AN）を、送信 SA と、すべての受信 SC の受信 SA に入れる（`ieee802_1x_kay_create_sas`、`ieee802_1x_kay.c:2908`）。MKA では、1 つの CA の中で SAK は全員共通。
- 送信 SA と受信 SA は SC ごとに独立した PN を持つ。送信 SA の PN は送信者のカーネルが、受信 SA の `next_pn`（リプレイ判定の基準）は受信者のカーネルが持つ。

### 2.8 AN が 2 ビットである理由と「最大 4 SA」の意味

- ［OSS］SecTAG の TCI/AN オクテットの下位 2 ビットが AN（`MACSEC_AN_MASK`、`macsec_fill_sectag` で `h->tci_an |= tx_sc->encoding_sa`）。カーネルは SC ごとに `sa[MACSEC_NUM_AN]`、`MACSEC_NUM_AN = 4`（`include/net/macsec.h:18`、コメント「2 bits for the association number」）。
- 「最大 4 SA」は、**1 つの SC の中で同時に識別できる SA の数**の上限（AN のフィールド幅による）。受信側は、フレームの AN だけで 4 つの SA から鍵を選べる。
- ［規格］AN が 2 ビットである設計上の理由（鍵の世代の重なりを何世代まで許すか）の記述は**未確認**。

### 2.9 最大 4 SA と、有効な鍵の世代数の違い

| 観点 | 値 | 根拠 |
| --- | --- | --- |
| カーネルが SC ごとに持てる SA | 4（AN 0〜3） | `MACSEC_NUM_AN` |
| wpa_supplicant 2.12 の CP が同時に扱う SAK | 最大 2 世代（latest = `lki` と old = `oki`） | `struct ieee802_1x_cp_sm` の `lki`・`oki`（`ieee802_1x_cp.c`）、SAK Use の Latest Key と Old Key |
| 定常状態で SA に入っている SAK | 1 世代（RETIRE の状態では、使用中の鍵が `oki` 側にある。`ieee802_1x_mka_encode_sak_use_body` のコメント「The CP will spend most of it's time in RETIRE where only the old key is populated」） | `ieee802_1x_cp.c` の `SM_STATE(CP, RETIRE)` |
| 更新の途中で重なる世代 | 2 世代（RECEIVE〜TRANSMITTING。T11 で 0.2 秒の分解能で観測） | [検査結果 7 章](test-results.md#t11-接続中の-sak-世代交代) |

4 つの AN は「4 世代を同時に有効にする」ためではなく、新旧の 2 世代が重なる間も AN が重ならないようにし、AN を巡回して使う（4 回の更新で一巡する）ための空間として使われている。同じ AN を再利用するとき、KaY はその AN の古い SA を先に消してから作る（`ieee802_1x_kay_create_sas` の `while ((rxsa = lookup_rxsa_by_an(...)))`）。

### 2.10 SA の生成、有効化、無効化、削除の違い

| 操作 | 意味 | KaY の関数 → Netlink | カーネルでの結果 |
| --- | --- | --- | --- |
| 生成 | SA の枠を作り、SAK・KI・PN を入れる。まだ使わない | `secy_create_transmit_sa` / `secy_create_receive_sa` → `MACSEC_CMD_ADD_TXSA` / `ADD_RXSA`（ACTIVE は `enable_transmit` / `enable_receive` の値。作成時は偽） | `sa[AN]` に登録。`active=0` の SA は `macsec_txsa_get` / `macsec_rxsa_get` が NULL を返す（使われない） |
| 有効化 | その SA で送る・受ける | `secy_enable_transmit_sa` → `MACSEC_CMD_UPD_TXSA`（ACTIVE=1）＋ rtnetlink の `IFLA_MACSEC_ENCODING_SA`。`secy_enable_receive_sa` → `UPD_RXSA`（ACTIVE=1） | 送信: encoding SA がその AN になり、`secy->operational` が真になる。受信: その AN のフレームを受理できる |
| 無効化 | SA を残したまま使わない | `secy_disable_transmit_sa` / `secy_disable_receive_sa` → `UPD_TXSA` / `UPD_RXSA`（ACTIVE=0） | 送信: encoding SA が無効なら `operational=false`、送信は破棄。受信: その AN のフレームは `InPktsNotUsingSA`（strict）で破棄 |
| 削除 | SA の枠と鍵を消す | `secy_delete_*_sa` → `DEL_TXSA` / `DEL_RXSA`。KaY は削除の前に必ず無効化する（`ieee802_1x_delete_transmit_sa`、`ieee802_1x_kay.c:2546`） | `sa[AN]` が空になり、鍵（tfm）は RCU の後に解放される |

---

## 3. MKPDU の詳細

### 3.1 フレームフォーマット（wpa_supplicant 2.12 の実装）

以下は、wpa_supplicant 2.12 の構造体（`src/pae/ieee802_1x_kay_i.h`）とエンコード処理から書き起こした形式。**規格の図（OSS のコメントは 802.1X-2010 の Figure 11-8〜11-13 を挙げる）との照合は未実施**。ビット位置は、各オクテットの最上位ビットを左に書く。

#### Ethernet ヘッダと EAPOL ヘッダ

```text
オフセット  サイズ  フィールド                 値（rd_lab main）              設定主体
0           6       宛先 MAC                   01:80:C2:00:00:03（PAE グループ）  KaY（pae_group_addr、ieee802_1x_kay.c:2454）
6           6       送信元 MAC                 自分の MAC（actor_sci.addr）       KaY
12          2       EtherType                  0x888E                            KaY
14          1       EAPOL Protocol Version     3（CONFIG_MACSEC のとき）          KaY（EAPOL_VERSION、eapol_common.h:36）
15          1       EAPOL Packet Type          5（EAPOL-MKA）                     KaY
16          2       Packet Body Length         以下の MKPDU 本体の長さ             KaY
18          …       MKPDU 本体（パラメータセットの並び ＋ ICV）
```

受信側は、EAPOL の版が 3 未満の MKPDU を捨てる（`kay_l2_receive`、`ieee802_1x_kay.c:3436`）。

#### パラメータセットの共通ヘッダ（Basic 以外）

```text
オクテット 1: Parameter Set Type
オクテット 2: 種類ごとのフラグ（なければ予約 0）
オクテット 3: 上位 4 ビット = 種類ごとのフラグまたは予約 | 下位 4 ビット = Body Length の上位 4 ビット
オクテット 4: Body Length の下位 8 ビット
（Body Length は 12 ビット。ヘッダ 4 オクテットを含まない。本体は 4 オクテット境界まで 0 で埋める）
```

#### Basic Parameter Set（必須、先頭）

```text
オクテット  ビット7 6 5 4 3 2 1 0
1           MKA Version Identifier（= 1、MKA_VERSION_ID）
2           Key Server Priority（rd_lab: 255）
3           [KS][MD][Cap(2)][Body Length 上位 4]
            KS  = Key Server（自分が鍵サーバーである、またはなりうる）
            MD  = MACsec Desired
            Cap = MACsec Capability（0〜3）
4           Body Length 下位 8
5-12        Actor SCI（MAC 6 ＋ ポート 2。rd_lab: ポート 1）
13-24       Actor MI（12）
25-28       Actor MN（4、ビッグエンディアン）
29-32       Algorithm Agility（00 80 C2 01）
33-         CAK Name（CKN。1〜32 オクテット。rd_lab main: 16）、4 オクテット境界まで 0 埋め
Body Length = 28 ＋ CKN の長さ（rd_lab main: 44）
```

#### Live Peer List（type 1）と Potential Peer List（type 2）

```text
1      Type（1 または 2）
2      予約
3      [予約 4][Body Length 上位 4]
4      Body Length 下位 8
5-     ピアごとに 16 オクテット: MI（12）＋ MN（4）
Body Length = 16 × ピア数
```

#### MACsec SAK Use（type 3）

```text
1      Type = 3
2      [LAN(2)][LTx][LRx][OAN(2)][OTx][ORx]
3      [PTx][PRx][予約][Delay Protect][Body Length 上位 4]
4      Body Length 下位 8
5-16   Latest Key: Key Server MI（12）
17-20  Latest Key: KN（4）
21-24  Latest Key: Lowest Acceptable PN（LLPN）
25-36  Old Key: Key Server MI（12）
37-40  Old Key: KN（4）
41-44  Old Key: Lowest Acceptable PN（OLPN）
Body Length = 40（MACsec を使う場合）、0（使わない場合。PTx=PRx=1）
```

#### Distributed SAK（type 4）

```text
1      Type = 4
2      [DAN(2)][Confidentiality Offset(2)][予約 4]
3      [予約 4][Body Length 上位 4]
4      Body Length 下位 8
5-8    KN（4）
9-     既定の暗号スイート（GCM-AES-128）: AES Key Wrap した SAK（24）
       それ以外: 暗号スイート ID（8）＋ 包んだ SAK（GCM-AES-256 なら 40）
Body Length = 28（GCM-AES-128）、0（MACsec を使わない助言）、36 以上（その他）
```

#### Distributed CAK（type 5）、KMD（type 6）、Announcement（type 7）

wpa_supplicant 2.12 は**送らない**。受け取ったときは長さだけを確かめ（Distributed CAK は 28 以上、KMD は 5 以上）、内容は使わない（`ieee802_1x_mka_decode_dist_cak_body` 等、`ieee802_1x_kay.c:1964`〜`2015`。Announcement は何もしない）。

#### ICV と ICV Indicator（type 255）

```text
既定（ICV 16 オクテット、macsec_icv_indicator=0）:
  パラメータセットの最後に ICV（16 オクテット）をそのまま置く。ヘッダなし。
ICV Indicator を使う場合（macsec_icv_indicator=1、または ICV 長が 16 以外）:
  1: Type = 255、2: 予約、3-4: Body Length、5-: ICV
ICV = AES-CMAC(ICK, Ethernet ヘッダの先頭から ICV の直前まで)
```

ICV の計算範囲は、Ethernet の宛先 MAC から ICV の直前まで（`ieee802_1x_mka_encode_icv_body` は `wpabuf_head(buf)` からの全体を入力にする。`ieee802_1x_kay.c:1888`）。

#### rd_lab main での大きさ（計算値。回線上の長さとの照合は未実施）

| 構成 | MKPDU 本体（バイト） | Ethernet フレーム（FCS 除く） |
| --- | --- | --- |
| Basic（48）＋ ICV（16）| 64 | 82 |
| Basic ＋ Potential Peer 1（20）＋ ICV | 84 | 102 |
| Basic ＋ Live Peer 1（20）＋ SAK Use（44）＋ ICV | 128 | 146 |
| 上 ＋ Distributed SAK（32） | 160 | 178 |

### 3.2 パラメータセットの必須・条件付き

［OSS］送信するかどうかは `mka_body_handler[]`（`ieee802_1x_kay.c:2029`）の `body_present` で決まり、この順（type の番号順）に並ぶ。

| パラメータセット | 送る条件（`body_present`） | 区分 |
| --- | --- | --- |
| Basic | 常に | 必須 |
| Live Peer List | live peer が 1 つ以上 | 条件付き |
| Potential Peer List | potential peer が 1 つ以上 | 条件付き |
| SAK Use | `to_use_sak`（SAK を受け取った、または作った後） | 条件付き |
| Distributed SAK | 鍵サーバーで、`to_dist_sak` かつ新しい鍵がある（全員が使い始めるまで毎回） | 条件付き |
| Distributed CAK、KMD、Announcement | 送らない | 未実装 |
| ICV（または ICV Indicator ＋ ICV） | 常に | 必須 |

受信側の規則（［OSS］`ieee802_1x_kay_decode_mkpdu`、`ieee802_1x_kay.c:3238`）: 同じ種類のパラメータセットが 2 つあれば 2 つ目を無視する。live peer がいったん SAK Use を送り始めたのに送らなくなると、その MKPDU を捨てる。SAK Use のない MKPDU が `MAX_MISSING_SAK_USE`（10）回を超えたら捨てる（その結果、ピアは寿命切れになる）。

［規格］どのパラメータセットが規格上必須か・条件付きかは**未確認**。

### 3.3 場面ごとの MKPDU の内容の比較（rd_lab main、2 者の CA、ソースからの推論）

| 場面 | Basic（KS フラグ） | Live | Potential | SAK Use | Dist SAK | 備考 |
| --- | --- | --- | --- | --- | --- | --- |
| MKA 開始時（相手を知らない） | ○（KS=1: まだ他者を鍵サーバーと決めていない） | — | — | — | — | 最初の送信は 0〜2 秒の乱数の遅延の後（`os_random() % hello_time`） |
| 相手を見つけた（potential） | ○ | — | ○（相手の MI・MN） | — | — | 相手は自分の MI・MN を見て、自分を live にする |
| 生存確認が成立（live） | ○ | ○ | 相手がまだ potential なら ○ | — | — | live にした時点で鍵サーバーを選出する |
| 鍵サーバー選出後 | ○（鍵サーバー: KS=1、他方: KS=0） | ○ | — | — | — | `is_elected` の後、KS フラグは選出結果を表す |
| 初回 SAK 配送（鍵サーバー） | ○ | ○ | — | ○（LAN=0、LKN=1、LRx・LTx は CP の進行で立つ） | ○（DAN=0、KN=1） | 相手が SAK Use で同じ KI を返すまで Dist SAK を付け続ける |
| 初回 SAK 受信後（非鍵サーバー） | ○ | ○ | — | ○ | — | `to_use_sak` が立つ |
| MACsec 通信中の定期送信 | ○ | ○ | — | ○（Old Key 側に使用中の鍵、LLPN/OLPN に送信 PN） | — | 2 秒ごと。LPN は 2 秒前に読んだ送信 PN − 1 |
| SAK 更新時（鍵サーバー） | ○ | ○ | — | ○（Latest = 新、Old = 旧） | ○（新しい DAN・KN） | 契機は 6 章 |
| 新旧 SA の切り替え時 | ○ | ○ | — | ○（LRx→LTx の順に立つ。ORx は旧鍵の退役まで） | 全員が使い始めたら外れる | CP の状態の進行とともに、MKPDU が即時にも送られる（`ieee802_1x_kay_enable_new_info`） |

T11 の検査では、回線上の MKPDU のパラメータセットを場面ごとに確かめてはいない（MM-B02 で確かめる）。

### 3.4 MKPDU の完全性保護と MACsec データフレームの完全性保護の違い

| 観点 | MKPDU | MACsec データフレーム |
| --- | --- | --- |
| 鍵 | ICK（CAK から導出。CA 全員で共通） | SAK（鍵サーバーが生成。CA 全員で共通） |
| アルゴリズム | AES-CMAC（ICV 16 バイト。CAK が 32 バイトなら AES-256 の CMAC） | GCM-AES-128（タグ 16 バイト） |
| 機密性 | なし（MKPDU は平文。CKN、MI、MN、KI が読める。SAK は KEK で包む） | あり（`encrypt on` のとき） |
| 検証する主体 | KaY（ユーザー空間） | カーネルの SecY |
| リプレイ対策 | MN（ピアごとに単調増加でなければ捨てる） | PN とリプレイウィンドウ |
| 検証失敗時 | MKPDU を捨てる（`Computed ICV is not equal to Received ICV`）。カウンタなし（ログだけ） | フレームを捨て、`InPktsNotValid` を数える |
| 通る経路 | 物理 NIC（EAPOL、Uncontrolled Port） | MACsec IF（Controlled Port） |
| rd_lab の確認 | T05（CAK 不一致。ICV 不一致のログ） | T09（改変）、T10（再提示） |

---

## 4. MKA の定期動作と死活監視

### 4.1 規格と wpa_supplicant 2.12 の照合

［規格］の列は、本文を参照できないため、OSS のコメントが挙げる条項を参考として示すにとどめる。

| 項目 | ［規格］（本文未照合） | ［OSS］wpa_supplicant 2.12 | ［rd_lab］ |
| --- | --- | --- | --- |
| MKPDU の自発的な定期送信 | 未確認 | `ieee802_1x_participant_timer`（`ieee802_1x_kay.c:2558`）が `mka_hello_time / 1000` 秒ごとに自分を登録し直し、毎回 MKPDU を送る。CP の状態が進んだときにも即時に送る（`ieee802_1x_kay_enable_new_info`） | 既定のまま |
| MKA Hello Time | 未確認 | `MKA_HELLO_TIME` 2000 ms（`ieee802_1x_kay.h:23`）。`MKA_BOUNDED_HELLO_TIME` 500 ms は定義だけで、hello time を 500 ms にする設定はない（Delay Protect の判定に使うだけ） | 2 秒 |
| MKA Life Time | 未確認 | `MKA_LIFE_TIME` 6000 ms（`ieee802_1x_kay.h:25`）。live peer の `expire` = 受信時刻（秒）＋ 6 | 6 秒 |
| Live Peer と Potential Peer | OSS のコメントは 802.1X-2010 9.4.3 を挙げる | 知らない MI の MKPDU（ICV が正しい）を受けると potential に入れる。相手の MKPDU のピアリストに自分の MI と「最近の MN」があれば live に移す（`ieee802_1x_mka_i_in_peerlist`、`ieee802_1x_kay.c:1042`）。「最近の MN」は自分が最後に送った MN か、その 1 つ前（規格が範囲を定めていないとコメントにある） | — |
| MI の管理 | 未確認 | 参加者の作成時に乱数。次のときに作り直す: 相手が自分と同じ MI を使っている、相手の peer list に自分の MI が自分より大きい MN で載っている、鍵サーバーが寿命切れで消えた、SAK Use の復号に失敗し Dist SAK もない（`reset_participant_mi`、`ieee802_1x_kay.c:786`） | — |
| MN の管理 | 未確認 | 送るたびに +1（`ieee802_1x_mka_encode_basic_body`）。受信: 既知のピアの MN が増えていなければ MKPDU を捨てる（`The peer MN did not increase`） | — |
| MKPDU のリプレイ対策 | 未確認 | 上の MN の単調増加の判定と、ICV（ICK）。ピアごとの MN は `u32` | — |
| 対向機器の生存確認 | 未確認 | live peer の `expire` は、SAK Use を含めてすべてのパラメータセットの処理に成功した MKPDU を受けたときだけ延びる（`ieee802_1x_kay.c:3409` 付近） | — |
| MKA タイムアウト | 未確認 | タイマー（2 秒ごと）で `now > peer->expire` のピアを消す。時刻は `time(NULL)` の秒単位なので、最後の有効な MKPDU から消えるまでの時間は約 6〜9 秒の幅がありうる（ソースからの推論。実測なし） | — |
| タイムアウト後の SA の制御 | 未確認 | 消したピアの受信 SC（と SA）を削除。live peer が 0 になったら、送信 SA をすべて無効化・削除し、CP を PENDING にして CHANGE に入れる（CHANGE で Controlled Port を無効 = MACsec IF を DOWN、latest/old の SA を削除）（4.3 節） | rd-supplicant は状態を `authenticated-waiting-mka` に戻して表示する。独自の処理はしない |
| MKA 接続喪失後の通信停止条件 | 未確認 | 送信: 送信 SA がない → `operational=false` → 破棄。さらに IF が DOWN。受信: 受信 SC がない → strict で `InPktsNoSCI` で破棄 | — |
| 再接続時の処理 | 未確認 | PSK: 参加者は残るので、相手の MKPDU が届けば potential → live → 選出 → 新しい SAK（新しい KN・次の AN）。鍵サーバーが消えた側は MI を作り直す。EAP_EXCHANGE: 参加者が消えていれば、新しい EAP 認証が必要 | 「4) 再接続」は KaY ごと作り直す（MI・IF も新しくなる） |

### 4.2 検知機構の違い

| 機構 | 何を検知するか | 検知する主体 | 検知までの時間 | 検知後の動作（rd_lab main） | 根拠 |
| --- | --- | --- | --- | --- | --- |
| 物理リンクダウン | 自分の NIC のキャリア断 | カーネル（NIC ドライバ）。Switch では hostapd（`wired` ドライバ） | 即時（NIC による） | **KaY はリンク状態を参照しない**（`src/pae/` に carrier・リンク状態を扱う処理はない。`activate` の `ON_OPER_UP` は MIB 表示の文字列だけ）。リンク断の結果 MKPDU が届かなくなり、MKA タイムアウトで処理される。Switch のポートの認可がリンク断でどうなるかは観測扱い（TC-REL-004） | ［OSS］grep の結果。［rd_lab］基本設計書 6.3 |
| MKA タイムアウト | 相手の KaY から有効な MKPDU が来ない | 自分の KaY | 約 6〜9 秒（推論） | ピアと受信 SC を削除、最後のピアなら送信 SA も削除し IF を DOWN | 4.1 節 |
| RADIUS Disconnect-Request | 認証サーバー側からのセッション終了の指示 | Authenticator（Switch の hostapd、DAE） | — | **使っていない**。rd_lab の `hostapd.conf` に `radius_das_*` の設定がなく、FreeRADIUS 側も送らない。hostapd 2.12.1 のビルド設定での DAE の有効可否は未確認。仮に Switch がポートの認可を外しても、main の構成では Switch が MKA を中継しなくなるだけで、端末の SA は MKA タイムアウトまで残る | ［rd_lab］`src/switch/templates/hostapd.conf` |
| アプリケーションレベルの死活監視 | 上位層の疎通 | アプリケーション | 監視の周期による | rd_lab は持たない | — |

### 4.3 物理リンクが UP のまま MKA が停止した場合

例: 相手の rd-supplicant が停止・ハングした、相手の KaY だけが止まった、経路上で MKPDU だけが落ちる（TC-REL-005 の模擬）。

```mermaid
sequenceDiagram
    participant A as 端末A の KaY/CP
    participant KA as 端末A カーネル（macsec0）
    participant B as 端末B の KaY（停止）
    Note over B: MKPDU の送信が止まる（リンクは UP）
    loop 2 秒ごと
        A->>A: participant_timer: now > peer.expire ?
        A-->>B: MKPDU（届いても応答なし）
    end
    Note over A: 最後の有効な MKPDU から約 6〜9 秒
    A->>KA: 受信 SC（B）を削除（DEL_RXSA, DEL_RXSC）
    A->>KA: 送信 SA を無効化・削除（UPD_TXSA active=0, DEL_TXSA）
    A->>A: CP: connect=PENDING → CHANGE
    A->>KA: Controlled Port 無効（macsec0 を DOWN）
    Note over KA: 送信: operational=false で破棄<br/>受信: SC なし → InPktsNoSCI で破棄
    Note over A: PSK の参加者は残り、MKPDU を送り続ける
    B-->>A: （B が復帰すれば）MKPDU
    A->>A: potential → live → 鍵サーバー選出 → 新 SAK
```

- 平文には落ちない: 送信 SA がなくなると、`protect_frames` が真のままなので `macsec_start_xmit` は `operational=false` で破棄する（`macsec.c:3526` 付近）。CHANGE の状態は `protect_frames` を変えない（INIT と CHANGE は Controlled Port を無効にするだけ）。
- ［rd_lab］CP が MACsec IF を DOWN にした後で、rd-supplicant の周期処理（`ensure_macsec_interface_address`）が IF を UP に戻すかどうかは、ソースからは判断できなかった（アドレスがすでにあれば何もしない作りなら戻さない）。**未確認**（MM-C06）。

### 4.4 MKA による死活監視が保証する範囲と、保証できない範囲

| 保証する範囲（ソースからの推論。動作確認はしていない） | 保証できない範囲 |
| --- | --- |
| 同じ CAK を持つ相手の KaY が、MKPDU を送り続けていること（約 6〜9 秒の粒度） | 相手のデータプレーン（カーネル、アプリケーション）が動いていること |
| MKPDU が経路上で改変・再送されていないこと（ICV と MN） | 相手が誰か（CAK を持つ機器なら誰でも同じ。PSK の限界） |
| 相手が使っている SAK の KI と LPN | 片方向だけの断（相手の MKPDU は届くが自分のデータが届かない）。MKPDU が通る経路とデータの経路は同じ物理リンクだが、Switch の nft で扱いが分かれている（main） |
| | 6 秒より短い断。MKPDU が数回落ちても、寿命内に 1 つ届けば検知しない |
| | 端末のソフトウェアの完全性（T07） |

---

## 5. SA の切り替えと鍵更新

### 5.1 SAK の更新の判断（wpa_supplicant 2.12 の契機）

| 契機 | 判断する主体 | 条件 | 根拠 | 区分 |
| --- | --- | --- | --- | --- |
| 自分の送信 PN の枯渇の手前 | 鍵サーバー | SAK Use を作るときに、`lrx` なら LLPN、そうでなければ OLPN が `pn_exhaustion`（0xC0000000）を超える | `ieee802_1x_mka_encode_sak_use_body`（`ieee802_1x_kay.c:1291`）、`PENDING_PN_EXHAUSTION`（`:33`） | OSS 独自の値（規格の値かは未確認） |
| 相手の PN の枯渇の手前 | 鍵サーバー | 相手の SAK Use の LPN（その相手の最新の鍵）が `pn_exhaustion` を超える | `ieee802_1x_mka_decode_sak_use_body`（`:1385`） | 同上 |
| 鍵サーバーの選出・参加者の変化 | 鍵サーバー | 選出されたとき `new_sak=true` | `ieee802_1x_kay_elect_key_server` | ［OSS］ |
| 暗号スイートの変更 | 鍵サーバー | `ieee802_1x_kay_change_cipher_suite` | `:3939` | ［OSS］。rd_lab は呼ばない |
| 明示的な要求 | — | `ieee802_1x_kay_new_sak`（`:3917`） | **2.12 に呼び出し元がない**（制御インターフェースからも使えない） | ［OSS］ |
| 時間による周期的な更新 | — | **実装なし** | — | — |

制約: 直前の配布から `MKA_LIFE_TIME`（6 秒）経たないと新しい SAK を作らない（`ieee802_1x_kay_generate_new_sak`）。

［規格］周期的な鍵更新が規格上必須か、PN 枯渇の閾値を規格が定めているかは**未確認**。

### 5.2 CP の状態遷移（wpa_supplicant 2.12）

```mermaid
stateDiagram-v2
    [*] --> INIT
    INIT --> CHANGE
    CHANGE --> ALLOWED: connect=UNAUTHENTICATED
    CHANGE --> AUTHENTICATED: connect=AUTHENTICATED（MACsec を使わない）
    CHANGE --> SECURED: connect=SECURE
    ALLOWED --> CHANGE: connect 変化
    AUTHENTICATED --> CHANGE: connect 変化
    SECURED --> CHANGE: connect 変化
    SECURED --> RECEIVE: new_sak
    RECEIVE --> RECEIVING: using_receive_sas（受信 SA 有効）
    RECEIVING --> ABANDON: new_sak / connect 変化
    RECEIVING --> READY: 自分は鍵サーバーでない
    RECEIVING --> TRANSMIT: 鍵サーバーで、全員が受信中 / Controlled Port 無効 / transmit_when（6 秒）経過
    READY --> ABANDON: new_sak / connect 変化
    READY --> TRANSMIT: 鍵サーバーが送信を始めた（相手の SAK Use の LTx）
    TRANSMIT --> TRANSMITTING: using_transmit_sa（送信 SA 有効）
    TRANSMITTING --> RETIRE: retire_when 経過（旧鍵あり: 3 秒、なし: 0） / connect 変化
    RETIRE --> RECEIVE: new_sak
    RETIRE --> CHANGE: connect 変化
    ABANDON --> RECEIVE: new_sak
    ABANDON --> RETIRE: connect 変化
```

各状態の動作（［OSS］`ieee802_1x_cp.c:109`〜`353`）:

| 状態 | SecY への主な操作 |
| --- | --- |
| INIT / CHANGE | Controlled Port 無効。CHANGE は latest・old の SA を削除し、KI を消す |
| ALLOWED / AUTHENTICATED | **Controlled Port 有効、protect_frames=false**、validate=Checked、replay off。MACsec を使わずに Controlled Port を開く状態 |
| SECURED | protect・replay・validate を設定値に、暗号スイートを設定 |
| RECEIVE | 新しい SAK で受信 SA と送信 SA を作り（`create_sas`）、受信 SA を有効化（`enable_rx_sas`） |
| RECEIVING | LRx=1。送信の待ち時間 `transmit_when` = `MKA_LIFE_TIME`（6 秒）を始める |
| TRANSMIT | Controlled Port 有効、LTx=1、送信 SA を有効化（encoding SA を新しい AN に） |
| TRANSMITTING | OTx=0。旧鍵の受信があれば `retire_when` = `MKA_SAK_RETIRE_TIME`（3 秒） |
| RETIRE | 旧鍵（oki）の SA を削除し、latest を old に移す |
| ABANDON | latest の SA を削除する |

### 5.3 鍵更新のシーケンス（鍵サーバー A、相手 B）

```mermaid
sequenceDiagram
    participant KA as A: KaY/CP（鍵サーバー）
    participant DA as A: カーネル
    participant KB as B: KaY/CP
    participant DB as B: カーネル
    Note over KA: SAK Use 作成時に OLPN > 0xC0000000 → new_sak
    KA->>KA: participant_timer: generate_new_sak（KN+1, AN+1）
    KA->>DA: RECEIVE: ADD_RXSA（新 AN, 受信）, ADD_TXSA（新 AN, inactive）
    KA->>DA: UPD_RXSA active=1（新 AN の受信を有効化）
    KA->>KB: MKPDU（SAK Use: Latest=新 KI, Dist SAK: 新 AN・KN・包んだ SAK）
    KB->>KB: unwrap → CP new_sak → RECEIVE
    KB->>DB: ADD_RXSA / ADD_TXSA（新 AN）, UPD_RXSA active=1
    KB->>KA: MKPDU（SAK Use: Latest=新 KI, LRx=1）
    Note over KA: 全員が受信中（all_receiving）→ TRANSMIT
    KA->>DA: UPD_TXSA active=1 ＋ encoding_sa=新 AN
    KA->>KB: MKPDU（SAK Use: LTx=1）
    Note over KB: 鍵サーバーが送信中（server_transmitting）→ TRANSMIT
    KB->>DB: UPD_TXSA active=1 ＋ encoding_sa=新 AN
    Note over KA,KB: TRANSMITTING: 旧 AN の受信 SA は 3 秒間残る（新旧併存）
    KA->>DA: RETIRE: 旧 AN の SA を無効化・削除
    KB->>DB: RETIRE: 旧 AN の SA を無効化・削除
```

T11 では、この流れ（AN0 → AN1、新旧の重なり、約 2.9〜3.0 秒後の旧 AN の退役、欠落 0）を QEMU で 1 回観測した（[検査結果 7 章](test-results.md#t11-接続中の-sak-世代交代)）。図の Netlink の順序は、ソースからの推論で、回線上・ログで個々に確かめたものではない。

### 5.4 要点の整理

| 問い | 答え | 区分 |
| --- | --- | --- |
| 何世代の鍵が同時に有効になるか | 最大 2 世代（更新中）。定常は 1 世代 | ［OSS］2.9 節 |
| 旧鍵の有効期間を誰が判断するか | 各端末の CP（TRANSMITTING の `retire_when` = 3 秒）。鍵サーバーが一括で決めるのではない | ［OSS］ |
| AN の割り当てと再利用 | 鍵サーバーが `dist_an` を 0→1→2→3→0 と巡回させる。再利用時は同じ AN の古い SA を消してから作る | ［OSS］ |
| KN と AN の違い | KN は 32 ビットで単調増加し、鍵サーバーの MI と組で KI になる（鍵の識別）。AN は 2 ビットで SecTAG に載り、受信側が SA を選ぶ（巡回する） | ［OSS］ |
| SAK 更新と CAK 更新の違い | SAK 更新は MKA の中で自動（参加者・MI・MACsec IF は変わらない）。CAK の更新は、wpa_supplicant 2.12 では新しい参加者（新しい CKN）を作り直すことになる（Distributed CAK は未実装）。main では手動で秘密バンドルを入れ替える | ［OSS］［rd_lab］ |
| 鍵更新時に EAP-TLS の再認証が必要か | 不要。SAK 更新は CAK のまま行う（T11 で、記録の間に EAP の事象・RADIUS の判定行の増加がないことを観測） | ［OSS］＋観測 |
| 周期的な鍵更新は規格上必須か | **未確認**。wpa_supplicant 2.12 に時間による更新はない | ［規格］未確認 |
| wpa_supplicant に実装されている鍵更新条件 | 5.1 節の表 | ［OSS］ |
| 設定で変わる動作 | `macsec_csindex`（SAK 長と Dist SAK の形式）、`mka_priority`（鍵サーバー）、`macsec_replay_window` | 設定依存 |

### 5.5 鍵更新時の通信の継続性

- 受信 SA を先に有効にし、全員が受信できるようになってから送信を切り替え、旧鍵の受信 SA を 3 秒残すので、送受信の切り替えの間のフレームはどちらの SA でも受理される。
- 受信側の新しい SA の `next_pn` は 1（`ieee802_1x_kay_init_receive_sa(rxsc, an, 1, key)`）。送信側の新しい SA の PN は `latest_sak->next_pn`（初期値 1。相手の SAK Use で更新されることがある）。
- 鍵サーバーの送信の切り替えは、相手が受信中になるか、`transmit_when`（6 秒）の経過で行う。相手が新しい SAK を受け取れないまま 6 秒経つと、鍵サーバーは新しい SA で送り始め、相手はそのフレームを `InPktsNotUsingSA`（strict）で捨てる（ソースからの推論。未確認）。

---

## 6. MACsec 単体のデータ処理（Linux カーネル 6.8.0-147）

行番号は Ubuntu 6.8.0-147.147 の `drivers/net/macsec.c`。

### 6.1 送信

| 項目 | 処理 | 根拠 |
| --- | --- | --- |
| 送信 SA の選択 | `tx_sc->sa[tx_sc->encoding_sa]`。その SA がないか `active=0` なら `operational=false` にして破棄（`-EINVAL`） | `macsec_encrypt`（`:592`、コメント「10.5.1 TX SA assignment」） |
| protect off のとき | 暗号化せず、SecTAG も付けずに real_dev へ送る（`OutPktsUntagged`） | `macsec_start_xmit`（`:3488`、コメント「10.5」） |
| operational=false のとき | 破棄（`tx_dropped`）。物理 NIC へは送らない | `macsec_start_xmit` |
| SecTAG の生成 | EtherType 0x88E5、TCI: SC（SCI を載せる。既定 `send_sci` 真）、ES・SCB（SCI を載せないとき）、E・C（encrypt なら両方 1）、AN。PN 4 バイト。短いフレームは SL | `macsec_fill_sectag`（`:302`、コメント「IEEE 802.1AE-2006 10.5.3」）、`macsec_set_shortlen` |
| PN の加算 | フレームごとに `tx_sa_update_pn`: 現在の値を使い、XPN でなければ下位 32 ビットを +1 | `:476` |
| GCM の IV | 非 XPN: SCI（8）‖ PN（4）。XPN: (SSCI ‖ PN64) XOR salt | `macsec_fill_iv`、`macsec_fill_iv_xpn`（`:437`〜`452`） |
| 暗号化と ICV | encrypt: SecTAG までを AAD、本体を暗号化。非 encrypt: 全体を AAD（完全性だけ）。ICV（タグ）を末尾に付ける | `macsec_encrypt` |
| MTU 超過 | `OutPktsTooLong` で破棄 | 同上 |

### 6.2 PN、XPN、枯渇

| 項目 | 内容 | 根拠 |
| --- | --- | --- |
| PN の初期値 | SA の作成時に Netlink の `MACSEC_SA_ATTR_PN` で与える。0 は拒否（`validate_add_txsa`、`:1979`）。wpa_supplicant は 1（または相手の LPN） | `macsec_add_txsa`（`:2004`） |
| PN の加算条件 | 暗号化のたびに +1（送信が成功したかに関係なく、`macsec_encrypt` の中で加算）。送信がなければ増えない。MKPDU は MACsec IF を通らないので PN を使わない | `tx_sa_update_pn` |
| 32 ビット PN と 64 ビット XPN | 非 XPN: PN は 32 ビット（SecTAG と同じ）。XPN: 64 ビット（SecTAG には下位 32 ビット、上位は受信側が推定）。XPN は暗号スイート `GCM-AES-XPN-128/256` を選んだときだけ（`macsec_changelink_common`、`:3903`〜`3917`） | `include/net/macsec.h:47` `union pn` |
| PN の上限 | 非 XPN: 0xFFFFFFFF が最後に使える値。XPN: 2^64−1 | `tx_sa_update_pn` |
| 枯渇時の送信 SA の無効化 | 0xFFFFFFFF を使った直後、`next_pn` が 0 になり `__macsec_pn_wrapped`: `tx_sa->active=false`、`protect_frames` なら `secy->operational=false` | `:459`、`:476` |
| 枯渇後のフレームの破棄箇所 | 次のフレームは `macsec_start_xmit` の `!secy->operational` で破棄（`tx_dropped`）。仮に到達しても `macsec_encrypt` で SA が inactive（`macsec_txsa_get` が NULL）、または PN=0 で破棄（`-ENOLINK`） | `:3526` 付近、`:616`、`:651` 付近 |
| 枯渇時に物理 NIC から送信されるか | 0xFFFFFFFF のフレームまでは送られる。それ以降は MACsec IF の中で破棄され、物理 NIC には渡らない（オフロードなしの場合のソースからの推論。オフロード時はハードウェア依存）。**動作確認はしていない**（MM-A08〜A10） | 同上 |
| 復帰 | `MACSEC_CMD_UPD_TXSA` で ACTIVE=1 にし直すか、別の AN の SA を encoding SA にする（`operational` は encoding SA の active で決まる、`:2411`、`:3876`）。PN だけを設定し直しても active は戻らない | `macsec_upd_txsa`（`:2356`） |

［規格］PN の上限・枯渇時の規定の条項は**未確認**。

### 6.3 受信

`macsec_handle_frame`（`:1125`）の流れ:

```text
物理 NIC で受信
  ├─ EtherType != 0x88E5 → handle_not_macsec（:1006）
  │     strict: MACsec IF には渡さず InPktsNoTag。物理 NIC の上位へは PASS
  │     非 strict: MACsec IF にも複製して渡す（InPktsUntagged）
  ├─ TCI が E=1・C=0（予約の組み合わせ）→ PASS（Controlled Port に渡さない）
  ├─ SCI の決定: SC=1 なら SecTAG の SCI。SC=0・ES=0 で SecY が 1 つなら、その唯一の RX SC の SCI（Ubuntu 版の追加）
  │     SCI が 0 → 破棄
  ├─ RX SC の検索（find_rx_sc）。見つからない → nosci:
  │     C=1 または strict → InPktsNoSCI で破棄。それ以外は Controlled Port へ（InPktsUnknownSCI）
  ├─ SecTAG の妥当性（macsec_validate_skb、:399）: 長さ、V=0、ES/SCB と SC の排他、予約ビット、PN != 0（非 XPN）
  │     不正 → InPktsBadTag で破棄
  ├─ RX SA の取得（AN で sa[AN]、active のもの）。ない →
  │     C=1 または strict → InPktsNotUsingSA で破棄。それ以外 → InPktsUnusedSA で渡す
  ├─ リプレイの事前判定（replay_protect のとき）: PN < next_pn − window → InPktsLate で破棄（復号しない）
  ├─ 復号・ICV 検証（macsec_decrypt）
  └─ macsec_post_decrypt（:734）:
        リプレイの再判定（InPktsLate）
        ICV 不一致: C=1 または strict → InPktsNotValid で破棄。check → InPktsInvalid。disabled → InPktsUnchecked
        正常: PN < lowest → InPktsDelayed、それ以外 InPktsOK。next_pn = PN+1（大きくなるときだけ）
```

| 項目 | 内容 |
| --- | --- |
| 受信 SA の識別 | SCI（SC の検索）と AN（SA の選択）。PN は SA の選択に使わない |
| リプレイ保護 | `next_pn`（受理した最大の PN＋1）から window を引いた値より小さい PN を捨てる。rd_lab は window 0 なので、受理済みの最大より小さい PN と同じ PN は捨てる |
| リプレイウィンドウ | `IFLA_MACSEC_WINDOW`。XPN では最大 2^30−1（`MACSEC_XPN_MAX_REPLAY_WINDOW`、`:237`）。replay を有効にするときは window の指定が必須（`macsec_validate_attr`） |
| 改変フレームの破棄 | GCM のタグ検証の失敗。strict なら `InPktsNotValid` で破棄（T09 で観測） |
| 無効な SA のフレーム | 上の「RX SA の取得」。strict なら破棄（TC-SEC-012 で定義、未実施） |
| 既定の validate | strict（`MACSEC_VALIDATE_DEFAULT`、`:80`）。wpa_supplicant 2.12 は validate を**カーネルに設定しない**（9 章 F-12）ので、rd_lab では常に strict |

### 6.4 統計カウンタ

| 階層 | カウンタ | 増える条件 |
| --- | --- | --- |
| SecY | `OutPktsUntagged` | protect off で送った |
| SecY | `OutPktsTooLong` | MTU 超過 |
| SecY | `InPktsUntagged` / `InPktsNoTag` | SecTAG なしを受けた（非 strict / strict） |
| SecY | `InPktsBadTag` | SecTAG の妥当性違反 |
| SecY | `InPktsUnknownSCI` / `InPktsNoSCI` | RX SC がない（非 strict / strict または C=1） |
| SecY | `InPktsOverrun` | 定義あり（6.8 の macsec.c での加算箇所は見当たらない） |
| TX SC / TX SA | `OutPktsProtected` / `OutPktsEncrypted`、`OutOctets*` | 送信（encrypt の有無で分かれる） |
| RX SC / RX SA | `InPktsOK`、`InPktsInvalid`、`InPktsNotValid`、`InPktsNotUsingSA`、`InPktsUnusedSA` | 6.3 節 |
| RX SC | `InPktsLate`、`InPktsDelayed`、`InPktsUnchecked`、`InOctetsValidated` / `InOctetsDecrypted` | 6.3 節 |
| netdev | `tx_dropped`、`rx_dropped`、`rx_errors` | 破棄（`DEV_STATS_INC`） |

送信側の PN 枯渇には専用のカウンタがない（`tx_dropped` が増えるだけ）。

### 6.5 MACsec 単体では鍵の生成・交換をしないことの根拠

- `drivers/net/macsec.c` の SA の鍵は、`macsec_add_txsa` / `macsec_add_rxsa` で Netlink の `MACSEC_SA_ATTR_KEY` から受け取り、`init_tx_sa` / `init_rx_sa` → `macsec_alloc_tfm`（`:1368`）で crypto API に設定するだけ。KEY は作成時に必須（`validate_add_txsa`）。
- 鍵を変える Netlink の操作はない: 更新（`validate_upd_sa`、`:2333`）は KEY・KEYID・SSCI・SALT を含むと拒否する。鍵を変えるには、SA を削除して作り直すしかない。
- カーネルの `macsec` には、EAPOL・MKPDU を扱うコードも、乱数で鍵を作るコードもない（0x888E は `handle_not_macsec` で上位に渡すだけ）。

---

## 7. Netlink による MACsec の制御

### 7.1 制御の一覧（要求元は wpa_supplicant 2.12 の KaY、要求先は Linux カーネル 6.8.0-147）

wpa_supplicant 側の関数は「KaY/CP の呼び出し → `secy_*`（`ieee802_1x_secy_ops.c`）→ `wpas_*`（`wpas_kay.c`）→ `macsec_drv_*`（`driver_macsec_linux.c`）」の順に呼ばれる。表には最初と最後を書く。

| 制御 | Netlink（種類・コマンド） | 主要属性 | wpa_supplicant 側 | カーネル側 | 処理結果 | iproute2 の対応コマンド |
| --- | --- | --- | --- | --- | --- | --- |
| MACsec 仮想 IF 生成（= 送信 SC の作成） | rtnetlink `RTM_NEWLINK`（libnl `rtnl_link_add`、`NLM_F_CREATE`） | `IFLA_LINK`（物理 NIC）、`IFLA_MACSEC_SCI`、`IFLA_MACSEC_CIPHER_SUITE`（設定済みなら） | `secy_create_transmit_sc`（`ieee802_1x_secy_ops.c:384`）→ `macsec_drv_create_transmit_sc`（`driver_macsec_linux.c:1154`） | `macsec_newlink`（`macsec.c:4154`）→ `macsec_add_dev`（`:4108`） | `macsecN` が作られる。既定: protect on、validate strict、encrypt off、encoding SA 0、send_sci on（`:4132`〜`4144`） | `ip link add link ens4 macsec0 type macsec sci …` |
| IF 削除（送信 SC の削除） | rtnetlink `RTM_DELLINK` | — | `macsec_drv_delete_transmit_sc`（`:1245`） | `macsec_dellink`（`:4049`） | IF と全 SC・SA が消える | `ip link del macsec0` |
| SecY の属性の変更 | rtnetlink `RTM_NEWLINK`（既存 IF。`rtnl_link_add` を flags 0 で） | `IFLA_MACSEC_PROTECT`、`_ENCRYPT`、`_REPLAY_PROTECT`、`_WINDOW`、`_OFFLOAD`、`_ENCODING_SA` | `try_commit`（`:182`）。`macsec_drv_enable_protect_frames`（`:420`）、`_enable_encrypt`（`:440`）、`_set_replay_protect`（`:461`）、`_set_offload`（`:486`） | `macsec_changelink`（`:3937`）→ `macsec_changelink_common`（`:3861`） | 属性が変わる | `ip link set macsec0 type macsec encrypt on replay on window 0 …` |
| Controlled Port の有効・無効 | rtnetlink（`rtnl_link_change`、IFF_UP） | `ifi_flags` | `macsec_drv_enable_controlled_port`（`:534`）→ `try_commit` | `dev_change_flags` → `macsec_dev_open` / `macsec_dev_stop`（`:3606`、`:3661`） | IF の UP/DOWN | `ip link set macsec0 up/down` |
| 暗号化設定 | 上の属性変更（`IFLA_MACSEC_ENCRYPT`） | — | `macsec_drv_enable_encrypt` | `macsec_changelink_common` | `tx_sc.encrypt` | `ip link set … type macsec encrypt on` |
| リプレイ保護設定 | 上の属性変更 | `IFLA_MACSEC_REPLAY_PROTECT`、`IFLA_MACSEC_WINDOW` | `macsec_drv_set_replay_protect` | `macsec_changelink_common`（`:3924`） | `replay_protect`、`replay_window` | `ip link set … type macsec replay on window 0` |
| 暗号スイート設定 | IF 作成時の `IFLA_MACSEC_CIPHER_SUITE` | 0x0080020001000001（GCM-AES-128、カーネルの `MACSEC_DEFAULT_CIPHER_ID` と同じ値）または 0x0080C20001000002 | `macsec_drv_set_current_cipher_suite`（`:514`。値を保存し、次の IF 作成で使う） | `macsec_changelink_common`（`:3903`〜`3917`）、`macsec_newlink` | `key_len`、`xpn` | `ip link add … type macsec cipher gcm-aes-128` |
| 検証モード（validate） | **送らない** | — | `secy_cp_control_validate_frames` は値を保存するだけ（`ieee802_1x_secy_ops.c:20`）。`macsec_drv_create_receive_sc` は引数を受けるがログに出すだけ | — | カーネルの既定 strict のまま | `ip link set … type macsec validate strict` |
| オフロード設定 | rtnetlink の `IFLA_MACSEC_OFFLOAD`（libnl に `LIBNL_HAS_OFFLOAD` があるとき） | 0 / 1（PHY）/ 2（MAC） | `macsec_drv_set_offload`（`:486`） | `macsec_changelink_common`（`:3967`）→ `macsec_update_offload`（`:2653`）。Genl の `MACSEC_CMD_UPD_OFFLOAD`（`macsec_upd_offload`、`:2701`）は wpa_supplicant は使わない | オフロードの切り替え | `ip macsec offload macsec0 mac` |
| 受信 SC 生成 | Genl `MACSEC_CMD_ADD_RXSC` | `MACSEC_ATTR_IFINDEX`、`MACSEC_ATTR_RXSC_CONFIG`{`MACSEC_RXSC_ATTR_SCI`} | `secy_create_receive_sc`（`:260`）→ `macsec_drv_create_receive_sc`（`:875`） | `macsec_add_rxsc`（`:1911`） | RX SC（active） | `ip macsec add macsec0 rx sci …` |
| 受信 SC 削除 | Genl `MACSEC_CMD_DEL_RXSC` | 同上 | `macsec_drv_delete_receive_sc`（`:915`） | `macsec_del_rxsc`（`:2208`） | RX SC とその SA の削除 | `ip macsec del macsec0 rx sci …` |
| 送信 SA 生成（SAK 設定） | Genl `MACSEC_CMD_ADD_TXSA` | `MACSEC_ATTR_SA_CONFIG`{`AN`、`PN`（u32）、`KEYID`（16）、`KEY`、`ACTIVE`} | `secy_create_transmit_sa`（`:426`）→ `macsec_drv_create_transmit_sa`（`:1285`） | `macsec_add_txsa`（`:2004`） | TX SA（ACTIVE の値で active）。encoding SA なら operational | `ip macsec add macsec0 tx sa 0 pn 1 off key ID KEY` |
| 送信 SA 有効化・送信 SA 切り替え | Genl `MACSEC_CMD_UPD_TXSA`（ACTIVE=1）＋ rtnetlink `IFLA_MACSEC_ENCODING_SA` | `AN`、`ACTIVE` | `secy_enable_transmit_sa`（`:468`）→ `macsec_drv_enable_transmit_sa`（`:1416`。`set_active_tx_sa` の後、`encoding_sa` を設定して `try_commit`） | `macsec_upd_txsa`（`:2356`）、`macsec_changelink_common`（`:3870`） | 送信に使う AN が変わる | `ip macsec set macsec0 tx sa 1 on` ＋ `ip link set macsec0 type macsec encodingsa 1` |
| 送信 SA 無効化 | Genl `MACSEC_CMD_UPD_TXSA`（ACTIVE=0） | `AN`、`ACTIVE` | `macsec_drv_disable_transmit_sa`（`:1445`） | `macsec_upd_txsa` | encoding SA なら operational=false | `ip macsec set macsec0 tx sa 0 off` |
| 送信 SA 削除 | Genl `MACSEC_CMD_DEL_TXSA` | `AN` | `secy_delete_transmit_sa`（`:447`）→ `macsec_drv_delete_transmit_sa`（`:1340`） | `macsec_del_txsa`（`:2271`） | SA と鍵の削除 | `ip macsec del macsec0 tx sa 0` |
| 受信 SA 生成（SAK 設定） | Genl `MACSEC_CMD_ADD_RXSA` | `RXSC_CONFIG`{SCI}、`SA_CONFIG`{`AN`、`ACTIVE`、`PN`（u32）、`KEYID`、`KEY`} | `secy_create_receive_sa`（`:300`）→ `macsec_drv_create_receive_sa`（`:951`） | `macsec_add_rxsa`（`:1760`） | RX SA | `ip macsec add macsec0 rx sci … sa 0 pn 1 on key ID KEY` |
| 受信 SA 有効化・無効化 | Genl `MACSEC_CMD_UPD_RXSA` | `AN`、`ACTIVE` | `macsec_drv_enable_receive_sa`（`:1091`）、`_disable_receive_sa`（`:1111`）（`set_active_rx_sa`、`:1050`） | `macsec_upd_rxsa`（`:2450`） | その AN の受理の可否 | `ip macsec set macsec0 rx sci … sa 0 on/off` |
| 受信 SA 削除 | Genl `MACSEC_CMD_DEL_RXSA` | `AN` | `macsec_drv_delete_receive_sa`（`:1010`） | `macsec_del_rxsa`（`:2142`） | SA の削除 | `ip macsec del macsec0 rx sci … sa 0` |
| 送信 PN の取得 | Genl `MACSEC_CMD_GET_TXSC`（ダンプ） | 応答の `MACSEC_ATTR_TXSA_LIST`{`AN`、`PN`} | `secy_get_transmit_next_pn`（`:197`）→ `macsec_drv_get_transmit_next_pn`（`:805`）→ `do_dump`（`:689`） | `macsec_dump_txsc`（`:3338`） | 次の PN | `ip macsec show` |
| 送信 PN の設定 | Genl `MACSEC_CMD_UPD_TXSA` | `AN`、`PN`（u32） | `macsec_drv_set_transmit_next_pn`（`:825`） | `macsec_upd_txsa`（PN 長は非 XPN で 4 バイトを要求） | `next_pn` の変更 | `ip macsec set macsec0 tx sa 0 pn N`（T11 で使った） |
| 受信 PN の取得・設定 | Genl `GET_TXSC` のダンプ / `UPD_RXSA` | `RXSC_LIST`…`PN` / `AN`、`PN` | `macsec_drv_get_receive_lowest_pn`（`:736`）/ `macsec_drv_set_receive_lowest_pn`（`:758`） | `macsec_dump_txsc` / `macsec_upd_rxsa` | 受信 SA の `next_pn` | `ip macsec set macsec0 rx sci … sa 0 pn N` |

### 7.2 注意点

- wpa_supplicant 2.12 は PN を `NLA_U32` で送る（`driver_macsec_linux.c:550` のポリシーと `NLA_PUT_U32`）。XPN の SA（64 ビット PN、SSCI、salt）は作れない。
- 送信 SA の切り替えは、Genl の ACTIVE と rtnetlink の encoding SA の 2 つの要求に分かれる。間に別の要求が入ると、一時的に encoding SA と active の組が合わない時間がありうる（`operational` の計算は各要求で行われる）。影響は未確認。
- `macsec_drv_set_receive_lowest_pn` は、KaY が更新した `sa->lowest_pn` ではなく `sa->next_pn` を送る（`:782`）。この経路は Delay Protect が有効なとき（hello time ≤ 0.5 秒）にだけ使われ、rd_lab（2 秒）では通らない。OSS の不整合の可能性として記録する（F-15）。

---

## 8. 規格と OSS 実装のトレーサビリティ

列の意味: 「規格の章番号」は、規格本文を参照できないので、OSS のソースコメントが挙げる番号を「OSS 参照」として書く（本文未照合）。コメントがなければ「未確認」。「OSS 実装状況」は 実装済み／部分実装／未実装／未確認／設定依存／ハードウェア依存。「rd_lab での利用状況」は main のもの。

| 機能ID | 機能名 | 機能概要 | 規格番号および版 | 規格の章番号 | 規格上の要件 | 実装主体 | ソースファイル | 関数名 | 定数名および設定値 | OSS実装状況 | rd_labでの利用状況 | 対応する試験項目ID | 根拠および参照先 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| FN-01 | MKPDU の送信 | EAPOL-MKA を PAE グループ宛てに送る | 802.1X-2010（OSS 参照） | 未確認 | 未確認 | wpa_supplicant | `src/pae/ieee802_1x_kay.c` | `ieee802_1x_kay_encode_mkpdu`、`ieee802_1x_participant_send_mkpdu` | `pae_group_addr` 01:80:C2:00:00:03、`EAPOL_VERSION` 3 | 実装済み | 利用（PSK） | TC-FUN-001、MM-B01、MM-B02 | `ieee802_1x_kay.c:2454`〜`2545` |
| FN-02 | MKPDU の受信検証 | 宛先・長さ・CKN・Algorithm Agility・ICV の検査 | 802.1X-2010 | OSS 参照: 11.4、11.11.2 | 未確認 | wpa_supplicant | 同上 | `kay_l2_receive`、`ieee802_1x_kay_mkpdu_validity_check` | 最小 32 オクテット、4 の倍数、CKN 1〜32 | 実装済み | 利用 | TC-SEC-008、MM-B09、MM-B10 | `:3102`、`:3436` |
| FN-03 | Basic Parameter Set | 版、優先度、KS、MD、能力、SCI、MI、MN、Agility、CKN | 802.1X-2010 | OSS 参照: Figure 11-8 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c`、`ieee802_1x_kay_i.h` | `ieee802_1x_mka_encode_basic_body`、`_decode_basic_body` | `MKA_VERSION_ID` 1、`MKA_ALGO_AGILITY_2009` 00 80 C2 01 | 実装済み | 利用 | TC-FUN-001、MM-B02 | `:743`、`:800` |
| FN-04 | Live / Potential Peer List | ピアの MI・MN の通知と、自分が載っているかの判定 | 802.1X-2010 | OSS 参照: Figure 11-9、9.4.3 | 未確認 | wpa_supplicant | 同上 | `ieee802_1x_mka_i_in_peerlist`、`_decode_live_peer_body`、`_decode_potential_peer_body` | MN の許容: 最後と 1 つ前 | 実装済み | 利用 | MM-B04 | `:1042`〜`1218` |
| FN-05 | MKA の生存確認・寿命 | live peer の寿命切れでピア・SC を削除 | 802.1X-2010 | 未確認 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c`、`ieee802_1x_kay.h` | `ieee802_1x_participant_timer` | `MKA_HELLO_TIME` 2000、`MKA_LIFE_TIME` 6000 | 実装済み | 利用（既定値） | TC-REL-005、MM-B05、MM-B06、MM-C06 | `:2558`、`kay.h:23`〜`26` |
| FN-06 | MKPDU のリプレイ対策 | MN が増えない MKPDU を捨てる | 802.1X-2010 | 未確認 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c` | `ieee802_1x_mka_decode_basic_body` | — | 実装済み | 利用 | MM-B03、MM-B10 | `:800` 以降 |
| FN-07 | 鍵サーバー選出 | 優先度と MAC で選ぶ | 802.1X-2010 | OSS 参照: Table 9-2（優先度の既定値） | 未確認 | wpa_supplicant | `ieee802_1x_kay.c`、`src/common/ieee802_1x_defs.h` | `ieee802_1x_kay_elect_key_server`、`compare_priorities` | `mka_priority` 既定 255 | 実装済み（ポートを比べない） | 利用（既定値。MAC の小さい側） | MM-B07 | `:2270`、`:2287` |
| FN-08 | MACsec の使用の決定 | 鍵サーバーが MACsec の使用と能力を決める | 802.1X-2010 | 未確認 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c` | `ieee802_1x_kay_decide_macsec_use` | `macsec_policy`=1 → SHOULD_ENCRYPT | 実装済み | 利用 | MM-C08 | `:2387` |
| FN-09 | 鍵の導出（KDF） | AES-CMAC の KDF で CAK・CKN・ICK・KEK・SAK | 802.1X-2010 | OSS 参照: 6.2.1、6.2.2、9.3.3、9.8.1 | 未確認 | wpa_supplicant | `src/pae/ieee802_1x_key.c` | `aes_kdf`、`ieee802_1x_*_aes_cmac` | ラベル `IEEE8021 EAP CAK` など | 実装済み | ICK・KEK・SAK: 利用。CAK・CKN の導出: 未使用（PSK） | TC-FUN-001（間接）、MM-D03 | `ieee802_1x_key.c:34`〜`210` |
| FN-10 | MKPDU の ICV | AES-CMAC(ICK) | 802.1X-2010 | OSS 参照: 9.4.1 | 未確認 | wpa_supplicant | 同上 | `ieee802_1x_icv_aes_cmac`、`ieee802_1x_mka_encode_icv_body` | ICV 16、`macsec_icv_indicator` 0 | 実装済み | 利用 | TC-SEC-008、MM-B09 | `:179`、`kay.c:1888` |
| FN-11 | SAK の生成 | 鍵サーバーが SAK を作る | 802.1X-2010 | OSS 参照: 9.8、9.8.1 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c` | `ieee802_1x_kay_generate_new_sak` | SAK 16（csindex 0） | 実装済み | 利用 | TC-FUN-001、TC-FUN-004、MM-B08 | `:2135` |
| FN-12 | SAK の配送 | Distributed SAK（AES Key Wrap） | 802.1X-2010 | OSS 参照: Figure 11-11、11-12、9.8 | 未確認 | wpa_supplicant | 同上 | `ieee802_1x_mka_encode_dist_sak_body`、`_decode_dist_sak_body` | 包んだ SAK 24 | 実装済み | 利用 | MM-B08 | `:1616`、`:1687` |
| FN-13 | SAK Use | 使用中の鍵・LPN の通知 | 802.1X-2010 | OSS 参照: Figure 11-10 | 未確認 | wpa_supplicant | 同上 | `ieee802_1x_mka_encode_sak_use_body`、`_decode_sak_use_body`、`ieee802_1x_mka_get_lpn` | — | 実装済み | 利用 | TC-FUN-004、MM-B02 | `:1248`〜`1580` |
| FN-14 | PN 枯渇の手前での鍵更新 | LPN が閾値を超えたら新 SAK | 802.1X-2010（OSS のコメントは Clause 9） | 未確認 | 未確認 | wpa_supplicant | 同上 | 同上 | `PENDING_PN_EXHAUSTION` 0xC0000000 | 実装済み（閾値は OSS 独自） | 利用（既定） | TC-FUN-004、MM-C05 | `:33`、`:1291`、`:1385` |
| FN-15 | 周期的な鍵更新 | 時間で SAK を更新 | 未確認 | 未確認 | 未確認 | — | — | — | — | 未実装 | 未使用 | — | 5.1 節 |
| FN-16 | CP 状態機械 | SA の導入・切り替え・退役 | 802.1X-2010 | OSS 参照: 12 章 | 未確認 | wpa_supplicant | `src/pae/ieee802_1x_cp.c` | `SM_STEP(CP)` ほか | `MKA_SAK_RETIRE_TIME` 3000、`transmit_delay` = `MKA_LIFE_TIME` | 実装済み | 利用 | TC-FUN-004、MM-C01 | `ieee802_1x_cp.c:109`〜`500` |
| FN-17 | Distributed CAK | CAK の配布 | 802.1X-2010 | OSS 参照: Figure 11-13 | 未確認 | wpa_supplicant | `ieee802_1x_kay.c` | `ieee802_1x_mka_decode_dist_cak_body` | — | 部分実装（受信時の長さ検査だけ） | 未使用 | MM-B10 | `:1964` |
| FN-18 | KMD、Announcement | 鍵管理ドメイン、告知 | 802.1X-2010 | 未確認 | 未確認 | wpa_supplicant | 同上 | `_decode_kmd_body`、`_decode_announce_body` | — | 部分実装（受信だけ。内容は使わない） | 未使用 | MM-B10 | `:1988`、`:2011` |
| FN-19 | EAP 由来の CAK・CKN | MSK と Session-Id から導出 | 802.1X-2010 | OSS 参照: 6.2.2 | 未確認 | wpa_supplicant | `wpa_supplicant/wpas_kay.c` | `ieee802_1x_notify_create_actor` | MSK 先頭 16、CAK 16、CKN 16 | 実装済み | **未使用**（main は PSK） | MM-D03 | `wpas_kay.c:303` |
| FN-20 | 事前共有 CAK（PSK） | 設定の CAK/CKN で参加者を作る | 未確認 | 未確認 | 未確認 | wpa_supplicant ＋ rd_lab | `wpas_kay.c`、`src/supplicant/main.c`、`templates/kay.conf` | `ieee802_1x_create_preshared_mka`、`start_kay` | CAK 32、CKN 16 | 実装済み | 利用 | TC-SEC-008 | `wpas_kay.c:377`、[詳細設計書 4.3](detailed-design.md#43-初期化から-mka-起動まで) |
| FN-21 | XPN（MKA 側） | 64 ビット PN、SSCI・salt の合意 | 802.1AEbw-2013、802.1Xbx-2014（未確認） | 未確認 | 未確認 | wpa_supplicant | — | — | `cipher_suite_tbl` に XPN なし。PN は `u32` | 未実装 | 未使用 | —（対象外） | `ieee802_1x_kay.c:42`、`ieee802_1x_kay.h` |
| FN-22 | SecTAG の生成 | TCI・AN・SL・PN・SCI | 802.1AE-2006（カーネル参照） | OSS 参照: 10.5.3 | 未確認 | カーネル | `drivers/net/macsec.c` | `macsec_fill_sectag` | `MACSEC_TCI_*` | 実装済み | 利用 | TC-SEC-009、MM-A06 | `macsec.c:302` |
| FN-23 | 送信 SA の割り当て | encoding SA で送る | 802.1AE-2006 | OSS 参照: 10.5.1 | 未確認 | カーネル | 同上 | `macsec_encrypt` | `DEFAULT_ENCODING_SA` 0 | 実装済み | 利用 | TC-FUN-004、MM-A05 | `:592` |
| FN-24 | GCM-AES による暗号化と ICV | AEAD | 802.1AE-2006 / 2018 | 既存文書は 802.1AE-2018 の 14 章を挙げる（本調査で未照合） | 未確認 | カーネル | 同上 | `macsec_encrypt`、`macsec_decrypt`、`macsec_alloc_tfm` | GCM-AES-128、ICV 16 | 実装済み（オフロード時はハードウェア依存） | 利用 | TC-SEC-009、TC-SEC-010 | `:592`、`:881`、`:1368` |
| FN-25 | PN の加算と枯渇時の停止 | 0xFFFFFFFF の後に SA を無効化 | 802.1AE | 未確認 | 未確認 | カーネル | 同上 | `tx_sa_update_pn`、`__macsec_pn_wrapped` | — | 実装済み | 利用（未到達） | MM-A06〜A10、MM-C05 | `:459`、`:476` |
| FN-26 | XPN（データプレーン） | 64 ビット PN | 802.1AEbw-2013 | 未確認 | 未確認 | カーネル | 同上 | `macsec_fill_iv_xpn`、`macsec_post_decrypt` | `MACSEC_CIPHER_ID_GCM_AES_XPN_*`、`MACSEC_XPN_MAX_REPLAY_WINDOW` | 実装済み | 未使用（wpa_supplicant が未対応） | —（対象外） | `:437`、`:3911` |
| FN-27 | 受信の検証と破棄 | SecTAG、SC、SA、ICV の検証と統計 | 802.1AE-2006 | OSS 参照: 10.6、10.6.1、10.6.5、Figure 10-5 | 未確認 | カーネル | 同上 | `macsec_handle_frame`、`macsec_validate_skb`、`macsec_post_decrypt`、`handle_not_macsec` | `MACSEC_VALIDATE_DEFAULT` strict | 実装済み | 利用 | TC-SEC-010、TC-SEC-011、TC-SEC-012、MM-A03、MM-A04 | `:399`、`:734`、`:1006`、`:1125` |
| FN-28 | リプレイ保護 | PN と window | 802.1AE-2006 | OSS 参照: Figure 10-5 | 未確認 | カーネル（設定は wpa_supplicant） | 同上 | 同上 | `macsec_replay_protect`=1、`macsec_replay_window`=0 | 実装済み | 利用 | TC-SEC-011 | 同上 |
| FN-29 | 検証モードの設定 | validateFrames | 802.1AE | 未確認 | 未確認 | wpa_supplicant → カーネル | `ieee802_1x_secy_ops.c`、`driver_macsec_linux.c` | `secy_cp_control_validate_frames`、`macsec_drv_create_receive_sc` | CP の値（Strict/Checked）はカーネルに渡らない | 部分実装（カーネルに設定しない） | カーネル既定の strict | MM-A12 | `secy_ops.c:20`、`driver_macsec_linux.c:875` |
| FN-30 | Confidentiality Offset | 暗号化しない先頭オクテット数 | 802.1X-2010 | OSS 参照: Table 11-6 | 未確認 | wpa_supplicant | 同上 | `secy_cp_control_confidentiality_offset` | 能力表は 0/30/50 を名乗る | 部分実装（カーネルに設定しない。カーネルに offset の設定はない） | 0 | —（記録のみ） | `secy_ops.c:128` |
| FN-31 | MACsec の能力の取得 | SecY の能力 | 802.1X-2010 | OSS 参照: Table 11-6 | 未確認 | wpa_supplicant | `driver_macsec_linux.c` | `macsec_drv_get_capability` | 固定で `MACSEC_CAP_INTEG_AND_CONF` | 部分実装（実機に問い合わせない） | 利用 | —（記録のみ） | `:403` |
| FN-32 | オフロード | PHY / MAC での処理 | 802.1AE（範囲外の可能性。未確認） | 未確認 | 未確認 | カーネル＋ドライバ | `macsec.c`、`driver_macsec_linux.c` | `macsec_update_offload`、`macsec_drv_set_offload` | `macsec_offload` 0 | ハードウェア依存（libnl の版にも依存） | 未使用（virtio は不可） | MM-A11 | `macsec.c:2653`、`driver_macsec_linux.c:486` |
| FN-33 | Controlled Port の開閉 | CP の指示で IF を UP/DOWN | 802.1X-2010 | OSS 参照: 12 章 | 未確認 | wpa_supplicant → カーネル | `ieee802_1x_cp.c`、`driver_macsec_linux.c` | `secy_cp_control_enable_port`、`macsec_drv_enable_controlled_port` | — | 実装済み | 利用（rd-supplicant も UP にする） | MM-C06 | `driver_macsec_linux.c:534` |
| FN-34 | MACsec を使わない認証済みポート | AUTHENTICATED 状態で protect off | 802.1X-2010 | OSS 参照: 12 章 | 未確認 | wpa_supplicant | `ieee802_1x_cp.c` | `SM_STATE(CP, AUTHENTICATED)` | 鍵サーバーが「MACsec 不要」と助言したとき | 実装済み | 到達しない想定（両端 MACsec Desired）。未確認 | MM-C08 | `ieee802_1x_cp.c:185` |
| FN-35 | Switch での MKA・MACsec の中継 | 認可済みポート間だけ中継 | —（rd_lab 独自のポリシー） | — | — | rd_lab | `src/switch/templates/port.nft`、`src/switch/main.c` | `forward` チェーン、`group_fwd_mask` | `BRIDGE_GROUP_FWD_MASK_PAE` "8" | —（OSS ではない） | 利用 | TC-SEC-001〜003、TC-SEC-008 | `port.nft`、`main.c:66` |
| FN-36 | MACsec IF のアドレス設定と状態表示 | IP の付与、KaY の状態の読み取り | — | — | — | rd_lab | `src/supplicant/main.c` | `ensure_macsec_interface_address`、`collect_mka_sa_summary` | `macsec_addr` | — | 利用 | TC-FUN-001、TC-SEC-016 | `main.c:316`、`:433` |

---

## 9. rd_lab に追加する試験項目

### 9.1 既存試験との重複の確認

既存の試験 ID（TC-FUN/SEC/REL/PRF の 32 件）は変更しない。追加候補は `MM-` で始まる新しい ID とする。追加候補はすべて**定義のみ**で、正式な 32 件には含まない。試験コードはなく、実施していない。

| 候補 | 既存の対応 | 判断 |
| --- | --- | --- |
| MACsec 仮想 IF 生成 | TC-FUN-001（MKA 経由で `ip macsec show` を見る） | MKA を使わない単体の確認がない → **MM-A01** |
| 送信 SA の有効化・無効化 | なし | **MM-A02** |
| 受信 SA の有効化・無効化 | なし | **MM-A03** |
| SA 削除後の通信 | TC-SEC-012 X1（MKA 経由、未実施） | 単体の確認がない → **MM-A04** |
| 送信 SA 切り替え | TC-FUN-004（MKA 経由） | 単体の encoding SA の切り替えがない → **MM-A05** |
| PN の正常加算 | なし | **MM-A06** |
| 通信停止中の PN | なし | **MM-A07** |
| PN 上限到達 / 枯渇後の送信 SA / 枯渇後の物理 NIC 送信 | なし（TC-FUN-004 は 0xC0000100 までで、上限には達していない） | **MM-A08、MM-A09、MM-A10** |
| ICV 異常の検出 | TC-SEC-010 | 追加しない |
| リプレイフレームの破棄 | TC-SEC-011（window 0） | 追加しない（window > 0 は rd_lab で使わないので対象外） |
| 無効な SA のフレーム | TC-SEC-012（X1・X2） | 追加しない |
| オフロード有無による差 | なし | **MM-A11**（ハードウェア依存） |
| （追加）protect off・非 strict のときの平文の扱い | なし | **MM-A12** |
| MKPDU 定期送信・送信間隔 | なし | **MM-B01** |
| MKPDU フォーマット確認 | TC-FUN-001（MKPDU の中身を見るが、形式は判定しない） | 場面ごとのパラメータセットの構成がない → **MM-B02** |
| MN の正常更新 | なし | **MM-B03** |
| Live Peer List の更新 | なし | **MM-B04** |
| 対向の生存確認・MKA Life Time | TC-REL-005（MKA 遮断。SA の変化は CHARACTERIZED） | 寿命の境界と、ピアの削除の時刻を判定する項目がない → **MM-B05** |
| 物理リンク維持での MKA 停止検知 | TC-REL-005 K2（リンク UP のまま MKPDU だけを止める。検知の時刻は CHARACTERIZED） | **MM-B06** |
| Key Server 選出 | なし（TC-FUN-004 で記録だけ） | **MM-B07** |
| SAK 生成・配送 | TC-FUN-001（結果だけ） | 配送の形式・回数がない → **MM-B08** |
| MKPDU の完全性検証 | TC-SEC-008（CAK の不一致） | 正しい CAK で改変した MKPDU がない → **MM-B09** |
| 異常な MKPDU | なし | **MM-B10** |
| 初回 SAK 設定・初回 SA 有効化 | TC-FUN-001（結果だけ） | 順序がない → **MM-C01** |
| MACsec 通信中の MKPDU 送受信 | なし | **MM-C02** |
| 鍵更新時の新 SA 生成・新旧併存・継続性・旧 SA の廃棄時間 | TC-FUN-004 | 追加しない |
| 旧 SA 廃棄後のフレーム破棄 | TC-SEC-012 X1 | 追加しない |
| AN の切り替えと再利用 | TC-REL-006（AN の一巡） | 同じ AN を再利用するときの旧 SA の扱いを判定する項目がない → **MM-C03** |
| 新 SA の PN の初期化 | なし | **MM-C04** |
| PN 枯渇前の鍵更新 | TC-FUN-004（U1・U2・U0） | 追加しない |
| （追加）鍵更新できないときの PN 枯渇 | なし | **MM-C05** |
| MKA 接続喪失後の通信停止 | TC-REL-005（平文 0 だけを判定） | SA の撤去・Controlled Port・送信停止の判定がない → **MM-C06** |
| MKA 再接続後の通信復旧 | TC-REL-005（自動復帰は CHARACTERIZED） | → **MM-C07** |
| 平文への意図しないフォールバック | TC-REL-005（MKA 欠落時の平文 0） | 鍵サーバーの助言（AUTHENTICATED）、片側の integ_only の経路がない → **MM-C08、MM-C09** |
| MKA 開始条件・認証失敗時の MKA 抑止 | TC-SEC-004（MKA を送らない）、TC-FUN-001 | 追加しない |
| Attestation と MKA 開始の関係 | main にアテステーションはない | **MM-D01**（main では N/A） |
| Disconnect-Request 後の SA 制御 | rd_lab は Disconnect-Request を受け付けない（TC-REL-001 R7 で観測） | **MM-D02**（N/A。設計判断待ち） |
| 物理リンク切断時の処理 | TC-REL-004 E4・E5 | 追加しない |
| 対向機器停止時の処理 | TC-REL-004 E1〜E3 | 追加しない |
| （追加）EAP セッションと MKA の結び付き | なし（main は PSK） | **MM-D03**（main では N/A） |

### 9.1.1 正式な 32 件との対応

| 試験項目 | 関係する機能 ID（8 章） | この資料の観点 |
| --- | --- | --- |
| TC-FUN-001 | FN-01〜FN-13、FN-16、FN-20、FN-36 | MKPDU の送受信、ピアの認識、SAK の配布、SA の有効化 |
| TC-FUN-002 | FN-35 | 未認可の間は MKA を中継しない |
| TC-FUN-003 | FN-33、FN-36 | 切断での SA と IF の撤去 |
| TC-FUN-004 | FN-13、FN-14、FN-16、FN-23、FN-25 | PN の閾値、SAK の更新、旧 SA の退役 |
| TC-FUN-005 | FN-36 | 状態表示と KaY の状態の一致 |
| TC-SEC-001〜003 | FN-35 | 中継の許可の条件 |
| TC-SEC-004〜007 | —（EAP-TLS。この資料の対象外） | 認証に失敗したら MKA を始めない |
| TC-SEC-008 | FN-02、FN-10、FN-20 | MKPDU の ICV と CKN の検査 |
| TC-SEC-009 | FN-22、FN-24 | SecTAG、暗号化 |
| TC-SEC-010 | FN-24、FN-27 | ICV の検証 |
| TC-SEC-011 | FN-28 | リプレイ保護 |
| TC-SEC-012 | FN-16、FN-27 | 退役した SA・未知の SC |
| TC-SEC-013 | —（RADIUS） | — |
| TC-SEC-014・015 | FN-02、FN-27、FN-35 | 中継の範囲、鍵を持たない機器の排除 |
| TC-SEC-016 | FN-08、FN-22、FN-28 | 設定を変えた端末の観測 |
| TC-REL-001・002 | FN-05 | RADIUS の障害が MKA に影響しないこと |
| TC-REL-003・004 | FN-05、FN-33、FN-35 | 相手・Switch の停止の、MKA による検知 |
| TC-REL-005 | FN-01、FN-05、FN-12〜FN-14、FN-16 | MKPDU の周期、寿命、欠落と復帰 |
| TC-REL-006 | FN-14、FN-16 | AN の一巡 |
| TC-PRF-001・002 | FN-01、FN-11、FN-12、FN-16 | MKA の確立の時間 |
| TC-PRF-003 | FN-14、FN-16 | 鍵の更新の時間 |
| TC-PRF-004 | FN-05、FN-16 | 検知と再確立の時間 |
| TC-PRF-005 | FN-24 | 暗号化の負荷 |

障害のときに、どの機構が何を検知するかは[試験設計書 10 章](testing/test-design.md#10-異常検知の仕組みと障害検知マトリクス)にある。

### 9.2 試験環境の記号

| 記号 | 内容 |
| --- | --- |
| ENV-Q | 既存の QEMU 4 台（[試験設計書 2.2](testing/test-design.md#22-試験環境の区別)） |
| ENV-U（新規） | 1 台の Linux（QEMU の端末 A でよい）の中の 2 つのネットワーク名前空間と veth ペア。MKA を使わず `ip macsec` で静的に SA を作る。鍵は試験用の乱数で、ログには KI だけを残す |
| ENV-L / ENV-C | 構成 B の実機 / 構成 A（商用 Switch）。いずれも未整備・機種未定 |

「実施可否」の値: 可（新規の試験コードが要る）／BLOCKED（環境がない）／N/A（main に対象機能がない）。

### 9.3 A. MACsec 単体試験

| 試験ID | 試験分類 | 試験項目 | 検証観点 | 検証内容 | 事前条件 | 試験方法 | 確認対象 | 合格基準 | 担当機能 | 対応する規格 | OSS実装上の根拠 | 実施可否 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| MM-A01 | A. MACsec 単体 | MACsec 仮想 IF の生成と既定値 | 既定の安全側の値 | MKA なしで作った IF の既定値と、SA がない状態の送受信 | ENV-U。veth の両端に名前空間 | `ip link add … type macsec`（属性を指定しない）→ `ip -d link show`、`ip macsec show`。SA なしで ping を送る | protect、validate、encrypt、encodingsa、send_sci、`tx_dropped`、veth の捕捉 | 記録: protect on・validate strict・encrypt **off**・encodingsa 0。判定: SA なしの送信は veth に 0x88E5 も平文も出ない（`tx_dropped` が増える） | カーネル | 802.1AE（条項未確認） | `macsec_add_dev`（`macsec.c:4108`、`:4132`〜`4144`）、`macsec_start_xmit` | 可（新規コード） |
| MM-A02 | A | 送信 SA の有効化・無効化 | 無効な SA で送らない | encoding SA を off にしたときの送信 | MM-A01 ＋ 送受信 SA を静的に設定、疎通あり | `ip macsec set … tx sa 0 off` → ping → `on` → ping | `ip -s macsec show`、`tx_dropped`、veth の捕捉 | off の間: veth に 0x88E5 0 件・平文 0 件、`tx_dropped` 増加。on で疎通が戻る | カーネル | 未確認 | `macsec_upd_txsa`（`:2356`、operational の更新）、`macsec_txsa_get` | 可 |
| MM-A03 | A | 受信 SA の有効化・無効化 | 無効な SA のフレームを渡さない | 受信 SA を off にしたときの受信 | MM-A02 と同じ | 受信側で `ip macsec set … rx sci … sa 0 off` → 送信側から ping → `on` | 受信側の `InPktsNotUsingSA`、`InPktsOK`、MACsec IF の捕捉 | off の間: `InPktsNotUsingSA` 増加、`InPktsOK` +0、上位層 0。on で `InPktsOK` が増える | カーネル | 未確認（カーネルのコメントは 10.6.1） | `macsec_handle_frame`（`:1125`、RX SA の取得） | 可 |
| MM-A04 | A | SA 削除後の通信 | 削除した SA を使わない | 送信 SA・受信 SA を削除した後の送受信 | MM-A02 と同じ | (1) 送信側の TX SA を削除して ping。(2) 作り直した後、受信側の RX SA を削除して ping | `tx_dropped`、`InPktsNotUsingSA`、捕捉 | (1) veth に 0x88E5 0 件。(2) 受信側で破棄、上位層 0 | カーネル | 未確認 | `macsec_del_txsa`（`:2271`）、`macsec_del_rxsa`（`:2142`） | 可 |
| MM-A05 | A | 送信 SA の切り替え | AN の切り替えで鍵が変わる | encoding SA を 0 → 1 に変えたときの送信 AN と受信 | AN0・AN1 に別の鍵の送受信 SA | 連続 ping 中に `ip link set … type macsec encodingsa 1` | 捕捉の AN、各 SA の `OutPktsEncrypted`・`InPktsOK` | 切り替え後のフレームは AN=1。受信は AN1 の SA で受理。欠落数を記録 | カーネル | 未確認（コメントは 10.5.1） | `macsec_changelink_common`（`:3870`） | 可 |
| MM-A06 | A | PN の正常加算 | PN が 1 ずつ増える | 送信ごとの PN | SA の PN=1 | ping を 10 回 | 捕捉の SecTAG の PN、`ip macsec show` の次の PN | PN が 1,2,…,10 と連続し、次の PN が 11 | カーネル | 未確認 | `tx_sa_update_pn`（`:476`） | 可 |
| MM-A07 | A | 通信停止中の PN | 送らなければ増えない | 無送信の間の PN | MM-A06 の後 | 60 秒送らない（MKA は使っていない） | 次の PN の前後 | 増えない | カーネル | 未確認 | 同上 | 可 |
| MM-A08 | A | PN 上限到達 | 上限の前後の挙動 | 0xFFFFFFFF を使った後の送信 | 送信 SA の PN を 0xFFFFFFF0 に設定 | ping を 20 回、1 回ずつ | 捕捉の最後の PN、`tx_dropped`、ping の応答 | 0xFFFFFFFF のフレームまでが veth に出て、以降は出ない。PN=0 のフレームは出ない | カーネル | 未確認 | `tx_sa_update_pn`、`__macsec_pn_wrapped`（`:459`） | 可 |
| MM-A09 | A | PN 枯渇後の送信 SA の状態 | 枯渇で SA が無効になる | MM-A08 の後の SA と SecY の状態 | MM-A08 の後 | `ip macsec show`、`ip -d link show` | 送信 SA の state、次の PN、`operational`（表示されれば） | 送信 SA が off（inactive）。`ip macsec set … tx sa 0 on` で再有効化した場合の挙動を記録 | カーネル | 未確認 | 同上、`macsec_upd_txsa` | 可 |
| MM-A10 | A | PN 枯渇後の物理 NIC からの送信 | 枯渇後に平文も暗号文も出ない | MM-A08 の後の送信 | MM-A08 の後 | 30 秒間 ping。物理（veth）側で全フレームを捕捉 | 捕捉の 0x88E5・平文の件数、`tx_dropped` | 0x88E5 0 件、平文 0 件、`tx_dropped` が送信数だけ増える | カーネル | 未確認 | `macsec_start_xmit`（`:3488`、`operational`） | 可 |
| MM-A11 | A | オフロード有無による動作差 | ハードウェアでも同じ保護 | MM-A01〜A10 と T08〜T10 をオフロードありで再実施 | MACsec オフロード対応 NIC、libnl の対応 | `ip macsec offload … mac`（または `phy`）で同じ手順 | 同上、ドライバの統計 | オフロードなしと同じ判定（平文の受け渡しがないことを含む）。差は記録 | カーネル、NIC ドライバ、ハードウェア | 未確認 | `macsec_update_offload`（`:2653`）、`handle_not_macsec` のコメント（オフロード時の受信の制約） | BLOCKED（ハードウェア依存。virtio は不可） |
| MM-A12 | A | protect off・非 strict の平文の扱い | 設定次第で平文が通ること（フォールバックの根拠） | protect off の送信、validate check の受信 | MM-A02 と同じ | (1) 送信側 `protect off` で ping。(2) 受信側 `validate check` で、送信側の物理 IF から平文を送る | `OutPktsUntagged`、`InPktsUntagged`、`InPktsNoTag`、捕捉 | 記録（CHARACTERIZED）: (1) 平文が veth に出る。(2) check では MACsec IF に平文が渡る、strict では渡らない。rd_lab の設定（strict）で平文が渡らないことを判定に使う | カーネル | 未確認（コメントは 10.5、10.6） | `macsec_start_xmit`、`handle_not_macsec`（`:1006`） | 可 |

### 9.4 B. MKA 単体・機能確認試験

| 試験ID | 試験分類 | 試験項目 | 検証観点 | 検証内容 | 事前条件 | 試験方法 | 確認対象 | 合格基準 | 担当機能 | 対応する規格 | OSS実装上の根拠 | 実施可否 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| MM-B01 | B. MKA | MKPDU の定期送信と送信間隔 | 自発的な定期送信 | MKA 成立後の各端末の MKPDU の送信間隔 | ENV-Q。TC-FUN-001 の状態（両端 `sa-ready`） | Switch の両ポートで EAPOL type 5 を 120 秒捕捉。送信元ごとに間隔を求める | 捕捉の時刻、送信元、件数 | 各端末の間隔の中央値が 2 秒（± 0.5 秒）。間隔が 6 秒を超えない。即時送信（間隔 < 2 秒）の件数を記録 | wpa_supplicant KaY | 未確認 | `ieee802_1x_participant_timer`、`MKA_HELLO_TIME` 2000 | 可（新規コード） |
| MM-B02 | B | MKPDU の場面ごとの構成 | パラメータセットの有無と並び | 開始・potential・live・初回 SAK・定常・更新（T11 の操作）の各場面 | ENV-Q。両端 `disconnected` から | A・B を順に接続し、T11 の PN 操作を行う。Switch で全 MKPDU を捕捉し、パラメータセットの種類・長さ・フラグ（KS、MD、LAN、LTx、LRx、OAN、DAN、KN）を復号（鍵は扱わない。包んだ SAK の値は出さない） | 捕捉、3.3 節の表 | 3.3 節の表と一致（Basic と ICV が常にあり、Dist SAK は鍵サーバーからだけ、SAK Use の後に置かれる等）。違いは記録して原因を調べる | KaY | 未確認（OSS は Figure 11-8〜11-12 を参照） | `mka_body_handler[]`（`:2029`）、`ieee802_1x_kay_encode_mkpdu` | 可（新規の解析コード） |
| MM-B03 | B | MN の正常更新 | MN の単調増加 | 各参加者の MN | MM-B01 の捕捉 | 送信元・MI ごとに MN の並びを確かめる | 捕捉 | 同じ MI の MN は送信ごとに 1 ずつ増える。重複・減少 0 | KaY | 未確認 | `ieee802_1x_mka_encode_basic_body` | 可 |
| MM-B04 | B | Live Peer List の更新 | potential → live の遷移 | 接続直後の peer list の変化 | ENV-Q。A 接続済み、B を接続 | B の接続から 20 秒捕捉 | 捕捉の Live/Potential Peer List と MI・MN | B の MI が A の Potential → Live に移る。Live に載る MN は、相手が直前に送った MN か 1 つ前 | KaY | 未確認（コメントは 9.4.3） | `ieee802_1x_mka_i_in_peerlist`（`:1042`） | 可 |
| MM-B05 | B | MKA Life Time と生存確認 | 寿命の境界 | MKPDU を遮断したときのピア削除までの時間 | ENV-Q。TC-FUN-001 の状態。TC-REL-005 と同じ遮断用の nft テーブル（W-07） | 両方向の EAPOL type 5 を 4 秒、8 秒、12 秒遮断（各 1 回、間に 30 秒） | OSS ログ `Live peer removed`、`ip macsec show`（0.2 秒ごと）、最後に届いた MKPDU の時刻 | 4 秒: ピアは消えない。12 秒: ピアが消え SA が撤去される。消えた場合の、最後の有効な MKPDU からの時間が 6〜9 秒（推論値。外れたら記録して原因を調べる）。8 秒は記録 | KaY | 未確認 | `ieee802_1x_participant_timer`、`MKA_LIFE_TIME` 6000 | 可（W-07 の後） |
| MM-B06 | B | 物理リンク維持での MKA 停止検知 | リンク UP のまま相手の KaY が止まる | B の rd-supplicant を SIGSTOP（リンクは UP） | ENV-Q。TC-FUN-001 の状態 | B を SIGSTOP、30 秒後に SIGCONT | A の OSS ログ、A の `ip macsec show`、A のリンク状態、回線上の A の送信 | A でピアが MKA Life Time の範囲で消え、SA が撤去される。その間 A のリンクは UP のまま。A から平文は出ない。SIGCONT 後の挙動は MM-C07 で判定 | KaY | 未確認 | 4.3 節 | 可 |
| MM-B07 | B | Key Server の選出 | 選出の規則 | 優先度と MAC による選出 | ENV-Q | (1) 既定（両端 255）で接続し、鍵サーバーと MAC を記録。(2) MAC の大きい側の `kay.conf` の複製に `mka_priority=16` を入れて接続 | 「2) 状態」の `key_server`、MKPDU の KS フラグ、Dist SAK の送信元 | (1) MAC の小さい側が鍵サーバー。(2) 優先度 16 の側が鍵サーバー | KaY | 未確認（コメントは Table 9-2） | `compare_priorities`（`:2270`）、`ieee802_1x_kay_elect_key_server`（`:2287`） | 可（設定の複製で行う。配布物は変えない） |
| MM-B08 | B | SAK の生成と配送 | 鍵サーバーだけが配る | 初回の Dist SAK の送信元・回数・形式 | MM-B02 の捕捉 | Dist SAK を含む MKPDU を抜き出す | 送信元、DAN、KN、本体長、相手の SAK Use の LKN | 送信元は鍵サーバーだけ。DAN=0、KN=1、本体長 28。相手が同じ KI を SAK Use で返した後、Dist SAK は付かなくなる。SAK の値は出さない | KaY | 未確認（コメントは 9.8） | `ieee802_1x_mka_encode_dist_sak_body`（`:1616`）、`_dist_sak_body_present` | 可 |
| MM-B09 | B | MKPDU の完全性検証 | 正しい CAK の MKPDU の改変 | 回線上で ICV または本体を 1 ビット変えた MKPDU | ENV-Q。TC-FUN-001 の状態 | Switch の forward フック（T09 と同じ方式）で、A→B の MKPDU の ICV の 1 バイト（P2: Basic の MN の 1 バイト）を 1 回だけ書き換える | B の OSS ログ `Computed ICV is not equal`、B の peer の MN、SA の状態 | B は改変 MKPDU を捨てる（ログ 1 件）。次の正常な MKPDU で生存確認が続き、SA は撤去されない | KaY | 未確認（コメントは 9.4.1、11.11.2） | `ieee802_1x_kay_mkpdu_validity_check`（`:3102`） | 可（W-04 相当の注入コード） |
| MM-B10 | B | 異常な MKPDU の受信 | 不正形式の拒否と副作用のなさ | 長さ < 32、4 の倍数でない、ユニキャスト宛て、EAPOL 版 2、未知の Agility、CKN 長 0 または 33、MN が増えない再送、同じ種類の重複、Dist CAK/KMD 付き | ENV-Q。TC-FUN-001 の状態 | A のアクセス NIC から、捕捉した正規の MKPDU を加工して送る（ICV は再計算しない＝鍵を扱わない。ICV の前で落ちる検査と、ICV の後の検査を分けて記録する） | B の OSS ログ、B の SA、B のプロセスの生存 | すべて捨てられ、B の SA と通信に変化がない。B のプロセスが落ちない。ICV を必要とする検査（MN の再送など）は、ICV で落ちることだけを確かめ、MN の判定は MM-B03 の観測で補う（限界として記録） | KaY | 未確認（コメントは 11.4、11.11.2） | `kay_l2_receive`（`:3436`）、`ieee802_1x_kay_mkpdu_validity_check`、`ieee802_1x_kay_decode_mkpdu` | 可（新規の注入コード） |

### 9.5 C. MKA・MACsec 連携試験

| 試験ID | 試験分類 | 試験項目 | 検証観点 | 検証内容 | 事前条件 | 試験方法 | 確認対象 | 合格基準 | 担当機能 | 対応する規格 | OSS実装上の根拠 | 実施可否 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| MM-C01 | C. 連携 | 初回 SAK の設定と SA の有効化の順序 | 受信が先、送信が後 | B の接続から両端の SA が有効になるまで | ENV-Q。A 接続済み | B を接続。両端の `ip macsec show` を 0.05 秒ごと（W-03 の後）、Switch で MKPDU・0x88E5 を捕捉 | 各 SA の作成・有効化の時刻、最初の 0x88E5 の時刻 | 各端末で受信 SA の有効化が送信 SA の有効化より先。最初のデータフレームは両端の受信 SA の有効化の後。鍵サーバーの送信開始は、相手の SAK Use（LRx=1）の後か、Dist SAK から 6 秒以内 | KaY、CP、カーネル | 未確認（コメントは 12 章） | `ieee802_1x_cp.c`（RECEIVE〜TRANSMITTING） | 可 |
| MM-C02 | C | MACsec 通信中の MKPDU の送受信 | データと MKPDU の並行 | 連続通信中の MKPDU | ENV-Q。TC-FUN-001 の状態 | 両方向に連続 ping（0.05 秒）を 60 秒流しながら捕捉 | MKPDU の間隔、MKPDU が 0x888E のまま（暗号化されない）、MACsec の統計に MKPDU が入らない | MKPDU の間隔が MM-B01 と同じ範囲。MKPDU はすべて EtherType 0x888E。`OutPktsEncrypted` の増加と ping の送信数が合う | KaY、カーネル | 未確認 | `ieee802_1x_participant_send_mkpdu`（`l2_packet`） | 可 |
| MM-C03 | C | AN の再利用時の旧 SA の扱い | 同じ AN を使い回すときに古い鍵が残らない | 4 回の更新で AN0 に戻るとき | ENV-Q。TC-REL-006 の AN の一巡の手順と同時に実施できる | T11 の PN 操作を 4 回（各 20 秒空ける） | 各回の AN と KI、AN0 の SA の KI の変化、AN0 に戻った直後の受信統計 | 5 回目の AN0 の SA の KI は 1 回目と違う。同じ AN に 2 つの SA が同時にない。旧 KI のフレームは受理されない（TC-SEC-012 X1 と組み合わせる） | KaY、カーネル | 未確認 | `ieee802_1x_kay_create_sas`（`:2908`、同じ AN の SA を先に削除） | 可 |
| MM-C04 | C | 新しい SA の PN の初期化 | 鍵を変えたら PN を戻す | 更新後の最初のフレームの PN | ENV-Q。T11 の手順 | T11 の PN 操作で更新させる | 回線上の新 AN の最初の PN、両端の新しい送信 SA の次の PN | 新しい AN の最初のフレームの PN が小さい値（1、または相手の SAK Use の LPN）で、旧 SA の PN（0xC0000100 付近）を引き継がない | KaY、カーネル | 未確認 | `ieee802_1x_kay_init_data_key`（`next_pn=1`）、`ieee802_1x_kay_create_sas` | 可 |
| MM-C05 | C | 鍵更新できないときの PN 枯渇 | 更新できなくても平文に落ちない | 鍵サーバーが更新を作れない状態での PN の上限到達 | ENV-Q。TC-FUN-004 の状態。MKA を遮断する nft テーブル | MKA を片方向（B→A）だけ遮断した直後に、A の送信 PN を 0xFFFFFF00 に進め、A から ping を流す | A の送信 SA の状態、回線上の 0x88E5 と平文、`tx_dropped`、B の受信統計 | 0xFFFFFFFF の後、A から 0x88E5 も平文も出ない（MM-A10 と同じ）。MKA 遮断を解いた後の復帰は記録 | カーネル、KaY | 未確認 | `__macsec_pn_wrapped`、`ieee802_1x_kay_generate_new_sak`（live peer がないと作らない） | 可（W-07 の後） |
| MM-C06 | C | MKA 接続喪失後の通信停止 | 鍵管理が止まったら保護通信も止まる | MKA の寿命切れの後の SA・Controlled Port・送信 | ENV-Q。TC-FUN-001 の状態 | MKA を両方向で 15 秒遮断（データの 0x88E5 は通す） | 両端の `ip macsec show`、MACsec IF の UP/DOWN、回線上の 0x88E5 と平文、rd-supplicant の状態表示 | 寿命切れの後: 両端で送受信 SA 0、MACsec IF が DOWN（または送信が破棄される）、回線上に新しい 0x88E5 も平文も出ない。rd-supplicant が IF を UP に戻すかを記録（4.3 節の未確認事項） | KaY、CP、カーネル、rd-supplicant | 未確認 | `ieee802_1x_participant_timer`（live peer 0 の処理）、`SM_STATE(CP, CHANGE)` | 可（W-07 の後） |
| MM-C07 | C | MKA 再接続後の通信復旧 | 操作なしで戻るか | MM-C06・MM-B06 の後に MKA を戻す | MM-C06 または MM-B06 の直後 | 遮断を解く / SIGCONT | 新しい KI（KN の増加）、MI の作り直しの有無、復旧までの時間、ping | 操作なしで、新しい KI の SA で双方向の疎通が戻る（PSK の参加者は残るため）。戻らなければ FAIL とせず、原因（rd-supplicant の IF の扱いなど）を調べて記録（CHARACTERIZED） | KaY | 未確認 | `ieee802_1x_kay_create_mka`（PSK は `mka_life` なし）、`reset_participant_mi` | 可 |
| MM-C08 | C | 平文への意図しないフォールバック（鍵サーバーの助言） | MACsec 不要の助言で平文にならない | 鍵サーバーが MACsec Desired=0 を示したとき | ENV-Q。同じ CAK を持つ試験用の参加者（MKPDU を作るため CAK を扱う試験コード。鍵の値は出さない） | 試験用の参加者が鍵サーバーになるように優先度 0 で MKPDU を送り、Dist SAK の本体長 0（MACsec 不要）を助言する | 被試験端末の CP の状態（AUTHENTICATED に入るか）、MACsec IF の protect、回線上の平文、Switch の転送 | 記録: 被試験端末が AUTHENTICATED に入るか、平文を出すか。判定: Switch（main）を通して相手端末に平文が届かない（`port.nft` が 0x88E5 と MKA 以外を落とす）。端末が平文を出す場合は設計上の不足（F-03）として記録 | KaY、CP、rd_lab の Switch | 未確認（コメントは 12 章） | `ieee802_1x_kay_decide_macsec_use`（`:2387`）、`_decode_dist_sak_body`（本体長 0）、`SM_STATE(CP, AUTHENTICATED)` | 要検討（試験コードが CAK を扱うため、秘密の扱いの承認が要る） |
| MM-C09 | C | 片側の設定による機密性の低下 | 相手が暗号化しないフレームを受け入れるか | 片側だけ `macsec_integ_only=1`（T07 ST-03 と同じ変種）での受信側の判断 | ENV-Q | A を ST-03 の設定で接続し、B で受信 | B の `InPktsOK`、回線上の E・C ビットとマーカー | 記録: B が E=0・C=0 のフレームを受理する（T07 ST-03 ではマーカーが回線上で読めた）。判定はしない（rd_lab に「相手に暗号化を求める」要求がないため。F-04） | カーネル、KaY | 未確認 | `macsec_post_decrypt`（E ビットで受理を分けない）、`ieee802_1x_kay_init`（`SHOULD_SECURE`） | 可（T07 の変種を再利用） |

### 9.6 D. システム連携試験

| 試験ID | 試験分類 | 試験項目 | 検証観点 | 検証内容 | 事前条件 | 試験方法 | 確認対象 | 合格基準 | 担当機能 | 対応する規格 | OSS実装上の根拠 | 実施可否 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| MM-D01 | D. システム | アテステーション結果と MKA 開始条件 | アテステーション NG で MKA を始めない | アテステーションの成否と MKPDU の送信 | アテステーションを持つ構成（`feature/tpm-attestation` 以降） | アテステーション NG の変種で接続 | 端末の MKPDU の送信の有無、SA | NG では MKPDU 0 件、SA 0 | rd_lab、FreeRADIUS | —（rd_lab 独自） | — | N/A（main にアテステーションはない） |
| MM-D02 | D | RADIUS Disconnect-Request 後の SA 制御 | 認証サーバー側からの切断で保護通信が止まる | Disconnect-Request の受信後のポートと SA | Switch の DAE の設定と、RADIUS からの送信手段 | RADIUS から Disconnect-Request を送る | Switch のポート、端末の SA、回線上のフレーム | 要求の確定後に定める | rd_lab（未実装）、hostapd | RFC の確認が要る（未確認） | rd_lab の `hostapd.conf` に `radius_das_*` なし | N/A（未実装。設計判断が先） |
| MM-D03 | D | EAP セッションと MKA の結び付き | 別の EAP セッションの鍵で MKA が成り立たない | CAK が EAP セッションから導出されるか | EAP 由来の CAK を使う構成 | 新しい EAP セッションで CKN が変わることを確かめる | CKN（値ではなく変化の有無。または長さとハッシュの比較） | 再認証ごとに CKN が変わる | wpa_supplicant、hostapd、FreeRADIUS | 802.1X（条項未確認） | `ieee802_1x_notify_create_actor`（`wpas_kay.c:303`） | N/A（main は PSK。`feature/switch-macsec-eap-keys` で対象） |

---

## 10. 発見事項の一覧

### 10.1 設計上の不足（rd_lab）

| ID | 内容 | 根拠 | 影響 | 対応の候補 |
| --- | --- | --- | --- | --- |
| F-01 | main の MKA は事前共有 CAK で、EAP セッションと結び付いていない。同じ CAK を持つ機器なら MKA が成り立つ | 2.4 節、基本設計書 9 章 | 端末ごとの証明書認証の結果が、MACsec の鍵に反映されない | EAP 由来の CAK（`feature/switch-macsec-eap-keys` で開発中） |
| F-02 | KaY はリンク状態を参照しない。リンク断・相手の停止は MKA タイムアウトでしか検知されず、その間（約 6〜9 秒）SA が残る | 4.2 節 | 切断の検知が遅い。古い SA が残る時間がある | 要求として許容時間を決める（MM-B05、MM-B06 で実測） |
| F-03 | 鍵サーバーが「MACsec 不要」と助言すると、端末の CP は AUTHENTICATED に入り、protect off で Controlled Port を開く | 5.2 節、FN-34 | CAK を持つ機器が鍵サーバーになれば、相手に平文を送らせうる。main では Switch が平文を中継しないので A↔B 間の平文は止まるが、端末自身の判断では止まらない | MM-C08 で確かめる。必要なら rd-supplicant が SA なし・protect off を検知して IF を止める |
| F-04 | 受信側は、相手が暗号化しない（E=0・C=0）フレームでも ICV が正しければ受理する。rd_lab は相手に暗号化を求める手段を持たない | T07 ST-03、6.3 節 | 片側の設定変更で、回線上の機密性が失われる | 要求として「暗号化必須」を定めるか判断する（MM-C09） |
| F-05 | RADIUS Disconnect-Request（DAE）を使っていない | 4.2 節 | 認証サーバー側からセッションを止められない | 要求の確認（MM-D02） |
| F-06 | 周期的な鍵更新がない（OSS にもない） | 5.1 節 | SAK の使用期間は PN の消費量だけで決まる | 要求として必要か判断する |
| F-07 | MKA 喪失後に CP が MACsec IF を DOWN にしたとき、rd-supplicant の周期処理が IF を UP に戻すかが不明 | 4.3 節 | 戻す場合、Controlled Port の制御と rd-supplicant の動作が食い違う | MM-C06 で確かめ、設計書に書く |
| F-08 | rd-supplicant は、MKA の寿命切れ・SA の撤去を事象ログで「SA 数の変化」としてしか出さず、原因（対向なし、PN 枯渇、ICV 不一致）を区別しない | 詳細設計書 4.3 | 試験の判定に OSS ログの読み取りが要る | 事象ログの拡張を検討（実装変更は本作業の範囲外） |

### 10.2 試験の不足

| ID | 内容 | 追加候補 |
| --- | --- | --- |
| G-01 | MKA を使わない MACsec 単体の確認がない（SA の有効・無効・削除、PN の加算） | MM-A01〜A07 |
| G-02 | PN の上限到達と、その後に何も送られないことを確かめていない（T11 は 0xC0000100 で止めた） | MM-A08〜A10、MM-C05 |
| G-03 | MKPDU の送信間隔、MN、ピアリスト、場面ごとの構成を確かめていない | MM-B01〜B04、MM-B02 |
| G-04 | MKA Life Time の境界と、リンク UP のままの MKA 停止を判定していない（TC-REL-005 は平文 0 だけ） | MM-B05、MM-B06、MM-C06 |
| G-05 | 鍵サーバーの選出規則を確かめていない | MM-B07 |
| G-06 | 正しい CAK で改変した MKPDU、形式の不正な MKPDU の扱いを確かめていない | MM-B09、MM-B10 |
| G-07 | 平文へのフォールバックの経路（鍵サーバーの助言、片側の integ_only）を判定していない | MM-A12、MM-C08、MM-C09 |
| G-08 | オフロードありの動作を確かめていない | MM-A11（ハードウェア依存） |
| G-09 | 規格の条項との照合をしていない（既存の OI-10 と同じ）。既存文書（test-spec の T07〜T11 の根拠欄）が挙げる 802.1X-2020・802.1AE-2018 の条項番号も、本調査では照合できなかった | 規格本文の入手（IEEE GET Program などで入手できるかを確認） |
| G-10 | iproute2 の Ubuntu パッチと上流 v6.1.0 の差を確かめていない | `apt-get source iproute2` で比較 |

### 10.3 OSS の制限事項

| ID | 対象 | 内容 | 根拠 | rd_lab への影響 |
| --- | --- | --- | --- | --- |
| F-09 | wpa_supplicant 2.12 | Distributed CAK、KMD、Announcement を送らない（受信時は長さの検査だけ） | FN-17、FN-18 | CAK の配布・切り替えは MKA ではできない |
| F-10 | wpa_supplicant 2.12 | `ieee802_1x_kay_new_sak` に呼び出し元がなく、手動・周期の鍵更新ができない | 5.1 節 | 試験で更新させるには PN を進める必要がある（T11） |
| F-11 | wpa_supplicant 2.12 | MKA の版は 1 で固定（`MKA_VERSION_ID`）。相手の版が大きくてもログを出すだけ | `ieee802_1x_kay_i.h:16`、`:800` | 他実装との相互運用は未確認（いまの試験の対象外） |
| F-12 | wpa_supplicant 2.12 | validateFrames と Confidentiality Offset をカーネルに設定しない。CP の AUTHENTICATED・ALLOWED の validate=Checked はカーネルに反映されず、カーネルの strict のまま | FN-29、FN-30 | rd_lab では strict が保たれる（安全側）。設計書の記述と OSS の意図がずれる点に注意 |
| F-13 | wpa_supplicant 2.12 | XPN（GCM-AES-XPN）に対応しない（暗号スイート表になく、PN は 32 ビット、Netlink も u32） | FN-21 | 高速回線では PN の枯渇が早い。rd_lab では XPN を使えない |
| F-14 | wpa_supplicant 2.12 | GCM-AES-128 の暗号スイート ID を 0x0080020001000001 としている（GCM-AES-256 は 0x0080C20001000002）。カーネルはこの値を `MACSEC_DEFAULT_CIPHER_ID`（旧来の値）として受け付ける。既定の暗号スイートでは Dist SAK に ID を載せないので、回線上の形式には現れない。規格上の正しい値は未確認 | `ieee802_1x_defs.h:13`、`if_macsec.h` | 現状は影響なし。`macsec_csindex` を変える場合と相互運用で確認が要る |
| F-15 | wpa_supplicant 2.12 | `macsec_drv_set_receive_lowest_pn` が KaY の `lowest_pn` ではなく `next_pn` を送る | 7.2 節 | Delay Protect（hello ≤ 0.5 秒）のときだけの経路。rd_lab は通らない |
| F-16 | wpa_supplicant 2.12 | 鍵サーバーの選出で、優先度が同じときに MAC だけを比べ、ポート番号を比べない。優先度 255（`DEFAULT_PRIO_NOT_KEY_SERVER`）も特別扱いしない | 2.5 節 | rd_lab は MAC の小さい端末が鍵サーバーになる |
| F-17 | wpa_supplicant 2.12 | EAP_EXCHANGE では、有効な MKPDU を受けない間の MKPDU の送信が 5 回まで（PSK は無制限） | 2.4 節 | main（PSK）は影響なし。EAP 由来の CAK の構成では、相手の起動が遅いと MKA が成り立たないことがある |
| F-18 | wpa_supplicant 2.12 | タイマーの時刻が `time(NULL)` の秒単位で、寿命の判定に約 1 秒の粒度がある | 4.1 節 | 寿命切れまでの時間に幅が出る（MM-B05 で実測） |
| F-19 | wpa_supplicant 2.12 | 同じ SCI のピアが新しい MI を使うと、古いピアが寿命切れになるまで新しい MI の MKPDU を無視する（古いピアの寿命を約 3 秒に縮める） | `ieee802_1x_mka_decode_basic_body` のコメント | 相手の KaY の再起動後、復帰に数秒の遅れ |
| F-20 | wpa_supplicant 2.12 | `macsec_drv_get_capability` が固定値（`INTEG_AND_CONF`）を返し、実際の SecY に問い合わせない | FN-31 | オフロードの NIC で能力が違う場合に合わない可能性 |
| F-21 | Linux カーネル 6.8 | オフロード時に `md_dst` を使わないドライバでは、受信の振り分けが宛先 MAC だけで、平文と MACsec を区別できない（カーネルのコメントが「insecure」と明記） | 1.6 節 | オフロードを使うときは NIC ごとに確認が要る（MM-A11） |
| F-22 | Linux カーネル 6.8 | PN 枯渇の専用カウンタがなく、`tx_dropped` の増加でしか分からない | 6.4 節 | 試験では SA の状態と合わせて判定する |
| F-23 | Linux カーネル（Ubuntu 6.8.0-147） | 上流 v6.8.12 と `macsec.c` に差がある（Ubuntu の追加修正。SC=0・ES=0 のフレームの SCI の推定など） | 0.3 節 | 上流の版番号だけで挙動を判断しない |

---

## 付録 A. 調査で読んだ主な箇所

| ファイル | 主な関数・定義 |
| --- | --- |
| `wpa_supplicant-2.12/src/pae/ieee802_1x_kay.c` | 定数（`:27`〜`:42`）、パラメータセットの encode/decode（`:714`〜`:2016`）、`mka_body_handler`（`:2029`）、`generate_new_sak`（`:2135`）、`elect_key_server`（`:2287`）、`decide_macsec_use`（`:2387`）、`participant_timer`（`:2558`）、`create_sas`〜`enable_new_info`（`:2908`〜`:3099`）、`mkpdu_validity_check`（`:3102`）、`decode_mkpdu`（`:3238`）、`kay_l2_receive`（`:3436`）、`kay_init`（`:3495`）、`create_mka`（`:3666`） |
| `wpa_supplicant-2.12/src/pae/ieee802_1x_kay.h`、`ieee802_1x_kay_i.h` | タイマー定数、SC・SA の構造体、パラメータセットの構造体 |
| `wpa_supplicant-2.12/src/pae/ieee802_1x_cp.c` | CP の状態と遷移（`:109`〜`:500`） |
| `wpa_supplicant-2.12/src/pae/ieee802_1x_key.c` | KDF と各鍵の導出（`:21`〜`:210`） |
| `wpa_supplicant-2.12/src/pae/ieee802_1x_secy_ops.c` | SecY 操作（`:20`〜`:559`） |
| `wpa_supplicant-2.12/wpa_supplicant/wpas_kay.c` | KaY の作成（`:196`）、MSK からの導出（`:303`）、PSK（`:377`） |
| `wpa_supplicant-2.12/src/drivers/driver_macsec_linux.c` | `try_commit`（`:182`）、各 `macsec_drv_*` |
| `linux-source-6.8.0（6.8.0-147.147）/drivers/net/macsec.c` | 送信（`:302`〜`:735`、`:3488`）、受信（`:734`〜`:1366`）、Netlink（`:1664`〜`:3452`）、rtnetlink（`:3818`〜`:4300`） |
| `include/net/macsec.h`、`include/uapi/linux/if_macsec.h` | `MACSEC_NUM_AN`、TCI、`union pn`、Netlink のコマンドと属性、暗号スイート ID |
| `iproute2 v6.1.0/ip/ipmacsec.c` | `ip macsec` のコマンドと Netlink の対応（`:94`〜`:116`、`:396`〜`:408`） |
| rd_lab `main` | `src/supplicant/templates/kay.conf`、`auth.conf`、`src/supplicant/main.c`、`src/switch/templates/port.nft`、`src/switch/main.c`、`scripts/pki.sh`、docs 一式 |

## 付録 B. 参照した公開情報

- IEEE 802.1 Security Task Group, 802.1AE: MAC Security（MACsec）: https://1.ieee802.org/security/802-1ae/
- IEEE 802.1 Security Task Group, 802.1AEdk: MAC Privacy protection: https://1.ieee802.org/security/802-1aedk/

規格本文（IEEE Std 802.1X、IEEE Std 802.1AE の各版）は参照していない。
