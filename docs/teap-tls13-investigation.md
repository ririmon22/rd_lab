# EAP-TEAP の TLS 1.3 対応 調査報告

> **このブランチ（`feature/teap-attestation`）での位置づけ（2026-12-21）**
>
> - 本書は `feature/tpm-attestation` で 2026-12-19 に行った調査の写し。対象の OSS は FreeRADIUS 3.2.11、wpa_supplicant 2.12 で、このブランチと同じ。Switch の hostapd は 2.12 を使う（本書の表記は 2.12.1。TEAP の中身を見ないので結論は変わらない）。
> - **判断: TLS 1.3 は採用せず、TLS 1.2 で実装する。** 両方の OSS で鍵導出（session_key_seed、IMSK、IMCK、MSK/EMSK）、Session-Id、NewSessionTicket、再開の処理を同時に直す必要があり、大規模な改修になるため。版の制限を外すだけでつながるが、両端が同じ誤った導出をするだけで、対応したことにはならない（5 章、10.1 節）。
> - **追加で分かったこと（TLS 1.2 でも起きる）:** FreeRADIUS 3.2.11 の `eaptls_gen_eap_key`（`libeap/mppe_keys.c`）は、TLS 1.2 では方式によらず `Type ‖ client_random ‖ server_random`（65 バイト）を Session-Id にする。TEAP の Session-Id は `Type ‖ tls-unique`（13 バイト。3.8 節）で、wpa_supplicant 2.12 の `eap_teap_session_id` はこちらを使う。そのまま EAP-Key-Name で返すと CKN が一致せず、MKA が成立しない。rd-radius は `src/radius/teap_tunnel.c` でトンネルから規格どおりの値を読んで返す（OSS は変更しない）。
> - 本文の「現在の構成」「現在の実装」は `feature/tpm-attestation` を指す。MACsec の鍵が事前共有であるという記述（9 章の最後の行など）は、このブランチには当てはまらない。CAK/CKN は TEAP の MSK から導出する。

| 項目 | 内容 |
|---|---|
| 調査日 | 2026-12-19 |
| 対象ブランチ | `feature/tpm-attestation`（`7d62ea4`）。rd_lab の実装は変更していない |
| 対象 OSS | FreeRADIUS 3.2.11、wpa_supplicant 2.12、hostapd 2.12.1（`src/common/oss.mk` の SHA-256 と一致する tar） |
| 対象規格 | RFC 3748、7170、9190、9427、9930（補助: RFC 8446 7.5 節） |
| 想定構成 | Phase 1 = 証明書による相互認証、Phase 2 = TPM アテステーション。両方成功したときだけポートを認可し、その後 MKA/MACsec。接続中の定期アテステーションなし |

本書では事実の出どころを次の印で区別する。

- **[規格]** RFC の本文で確認した要求
- **[OSS]** OSS のソースで確認した動作
- **[実測]** 今回、rd_lab の外の使い捨て環境で動かして確認した結果（[10.1 節](#101-今回の確認実験実測)）
- **[提案]** 本書の設計案や見積もり。規格の要求でも、実装済みの事実でもない

行番号は、断りがなければ上記の版のもの。FreeRADIUS のパスは `src/`、wpa_supplicant と hostapd のパスは `src/` からの相対で書く。

## 1. 結論

1. **FreeRADIUS と wpa_supplicant は、最新版も開発版も TEAP の TLS 1.3 に未対応。** 版の更新だけでは解決しない。未マージの対応 PR も見つからなかった。
2. **禁止フラグを外すと TLS 1.3 で「成功」するが、対応したことにはならない。** 両側とも TLS 1.2 用の鍵導出を使い続けるため、同じ間違い同士で値が合う。端末側の 1 か所だけを RFC 9427 どおりにすると、Crypto-Binding の不一致で拒否された **[実測]**。
3. **「Phase 1 で相互認証、Phase 2 はアテステーションだけ」は、規格上も OSS の構造上も可能。** RFC 9930 は TLS 1.3 でクライアント証明書を Phase 1 で送ることを推奨している。
4. **ただし、TLS の版とは別に 3 つの課題がある。** 現在の内側方式が鍵を出さないこと（MSK が全部 0）、外側の Identity-Type TLV がないこと、証拠が TLS トンネルに結び付いていないこと。
5. **推奨は (a) 現行 OSS で TLS 1.2 を継続。** その間に上の 3 課題を解く。TLS 1.3 は (b) OSS 改修として別ブランチで、FreeRADIUS と wpa_supplicant を同時に直す。条件は [12 章](#12-選択肢の比較と推奨)。

## 2. FreeRADIUS が TEAP で TLS 1.3 を禁止している理由

| 箇所 | 内容 **[OSS]** |
|---|---|
| `modules/rlm_eap/types/rlm_eap_teap/rlm_eap_teap.c` `mod_session_init` L328–330 | コメント `Disallow TLS 1.3 for now.` の直後に `eaptls_session(handler, inst->tls_conf, client_cert, false)`。第 4 引数が `allow_tls13` |
| `main/tls.c` `tls_new_session` L648–670 | `allow_tls13` が偽で設定の上限が 1.3 なら、警告 `There is no standard for using this EAP method with TLS 1.3` を出し、`SSL_set_max_proto_version(new_tls, TLS1_2_VERSION)` で 1.2 に下げる |
| `raddb/mods-available/eap` L590 付近 | TLS 1.3 の対応は EAP-TLS、TTLS、PEAP だけと説明 |
| 他方式の `eaptls_session` 呼び出し | TLS、TTLS、PEAP は `true`、FAST と TEAP は `false` |

- 警告文の理由は「標準がない」。この行は TEAP の最初の実装（コミット `3aac110c48`、2023-06-06）から変わっていない。RFC 9427 の発行も 2023 年 6 月で、**標準がないという理由は現在は成り立たない**。
- 一方、鍵導出などの実装は TLS 1.2 用のまま（[5 章](#5-tls-の版の制限だけを外した場合に不足する処理)）なので、**禁止自体は現在も妥当な安全策**である。
- 「今も外していない理由」を開発者が述べた文書は見つからなかった。上の 2 点はソースからの判断。

## 3. FreeRADIUS の最新版・開発ブランチ・PR の状況

| 対象 | 状況 |
|---|---|
| 最新リリース | 3.2.11（2026-11-26）。採用版と同じ |
| `v3.2.x`（`312acd9370`、2026-12-19。3.2.12 の準備中） | `rlm_eap_teap.c:330` は `false` のまま。3.2.11 以降の TEAP の変更（`eap_teap.c`）は長さ検査などの堅牢化だけ。「異なる EAP 方式で TLS セッションを再開しない」修正が入り、これは RFC 9427 4 章の MUST に当たる |
| `master`（4.x、`707730815d`、2026-12-19） | `rlm_eap_teap` が存在しない。TEAP 自体が使えない。履歴に追加も削除もなく、3.2 系から移植されていない状態 |
| PR・Issue（GitHub の検索） | "TEAP" は 16 件。未クローズの PR は #5893（マシン認証だけの構成）で TLS 1.3 とは無関係。"TEAP tls13"、"RFC9930"、"teap exporter" は 0 件 |

検索で見つからなかったという結果であり、非公開の作業がないことまでは保証しない。

## 4. wpa_supplicant の対応状況

| 箇所（2.12） | 内容 **[OSS]** |
|---|---|
| `eap_peer/eap_tls_common.c` `eap_tls_params_from_conf` L184–191 | FAST、TEAP、TTLS、PEAP では `TLS_CONN_DISABLE_TLSv1_3` を立てる。コメントは「EAP peer の実装は TLS v1.3 の変更にまだ対応していない」 |
| 同 `eap_tls_params_flags` L86–88 | `phase1="tls_disable_tlsv1_3=0"` でフラグは消せる。**設定だけで版の制限は外れるが、TEAP の処理は 1.3 用にならない** |
| `eap_common/eap_teap_common.c` `eap_teap_tls_prf` L73–84 | `/* TODO: TLS-PRF for TLSv1.3 */`。常に TLS 1.2 の PRF を使う |
| `eap_peer/eap_teap.c` | `tls_v13` を見る分岐が 1 つもない。`eap_tls.c`、`eap_peap.c`、`eap_ttls.c` にはある |
| `wpa_supplicant/defconfig` L105–125 | TEAP は既定で無効。実験的で本番向けではないと注記。`CONFIG_EAP_TLSV1_3` は EAP-TLS 用 |

新しい版も同じだった。

- **2.12.1（2026-12-01）、2.12.2（2026-12-07）**: 2.12.2 のソースを確認した。TODO と禁止は残っている。
- **開発版（`git.w1.fi` の main、調査日に取得）**: `eap_teap.c` と `eap_teap_common.c` の 2.12 との差はデバッグ出力だけ。2026 年 10〜12 月のメーリングリストの件名に TEAP の TLS 1.3 対応はない。
- ChangeLog 2.12 の「RFC 9930 に基づくプロトコル変更」は、S-IMCK の選び方など TLS 1.2 側の修正で、TLS 1.3 対応ではない。

## 5. TLS の版の制限だけを外した場合に不足する処理

| # | 不足 | 規格の要求 **[規格]** | 現在の動作 **[OSS]** | 影響 |
|---|---|---|---|---|
| G1 | session_key_seed の context | RFC 9427 2.2 節: context に Type（0x37）を渡す | FreeRADIUS `eap_teap_init_keys`（`eap_teap.c` L65）、wpa `eap_teap_derive_key_auth`（L169）とも context なし | 以降の全鍵が規格と異なる |
| G2 | IMSK、IMCK の導出 | 同 2.2 節: TLS-Exporter を使い、IMCK はラベルと連結順も変わる | FreeRADIUS `eap_teap_derive_imck`（L91）、wpa `eap_teap_derive_imck`（L121）とも TLS 1.2 PRF | Crypto-Binding が規格準拠の相手と一致しない |
| G3 | 最終 MSK/EMSK | 同 2.2 節: TLS-Exporter、ラベルは `EXPORTER: …` で始まる | FreeRADIUS `eap_teap_validate_crypto_binding`（L1840、L1850）、wpa `eap_teap_derive_eap_msk`／`_emsk` とも TLS 1.2 PRF | 下位層に渡る鍵が規格と異なる |
| G4 | Session-Id | RFC 9930 3.8 節、RFC 9427 2.1 節: `Type ‖ TLS-Exporter("EXPORTER_EAP_TLS_Method-Id", Type, 64)` | wpa `eap_teap_session_id`（L656）は Finished の値（tls-unique）。FreeRADIUS `eaptls_gen_eap_key`（`mppe_keys.c`）は 1.3 用の処理がある | 両端で Session-Id が食い違う |
| G5 | NewSessionTicket の受信 | RFC 9427 3 章: ハンドシェイク後のチケットを扱えること | wpa `eap_teap_decrypt` は復号結果が 4 バイト未満なら失敗 | チケットだけが届くと認証が失敗する **[実測]** |
| G6 | NewSessionTicket の送信時期 | 同 3 章: 内側の認証が終わるまで送らない（SHOULD NOT）。**内側の認証が成功していないチケットでの再開は不可（MUST NOT）** | FreeRADIUS は `cache` 有効時、クライアントの Finished の直後に送る **[実測]** | チケットの扱いを誤るとアテステーションの迂回になりうる |
| G7 | 再開時の成功通知 | RFC 9427 4 章: 再開時はサーバーが 0x00 を 1 バイト送り、端末は確認する（MUST） | FreeRADIUS `eaptls_operation`（`eap_tls.c` L891–920）は 0x00 を送るが、TEAP はその後も Phase 2 を始める。wpa の TEAP は 0x00 を TLV として扱い「短すぎる」で失敗。再開処理は `#if 0 /* TODO */` | 再開が規格どおり動かない |
| G8 | Finished と同時のアプリケーションデータ | RFC 9427 3 章: ハンドシェイク完了後、次の往復の前に確認する（MUST） | wpa は `eap_teap_process` の `res == 2` で処理済み。FreeRADIUS は `eap_teap_process` L2061 に TODO があり、空のパケットを 1 往復はさむ **[実測]** | 往復が 1 回増える。相手の実装によっては止まる可能性 |
| G9 | 出力長 | RFC 9427 2.1 節: 1.3 では exporter の出力が要求長に依存するので、正しい長さを渡す（MUST） | 今は TEAP で未使用。改修時の注意点 | hostapd の PEAP で実際に起きた不具合（2.12.1 で修正） |

G1〜G3 は、両端が同じ OSS の組だと**一致してしまうので通信成功では見つからない**。これが「通信が成立しただけでは対応とみなさない」ことの具体的な根拠になる。

なお 0-RTT は FreeRADIUS が `SSL_CTX_set_max_early_data(ctx, 0)`（`main/tls.c` L4754）で無効にしており、追加は不要。

### 5.1 規格側の曖昧な点

実装前に相互運用試験か IETF への確認が要る。

- RFC 9930 は概要で「TEAP の仕様をすべてこの文書へ移した」とするが、1 章で「TLS 1.3 の鍵導出は RFC 9427 の定義を使う（MUST）」と書いている。6 章の式は TLS 1.2 用なので、**1.3 の式は RFC 9427 2.2 節だけにある**。
- RFC 9427 2.2 節の IMSK の式は「EMSK または MSK」を入力とする。一方 TLS 1.2 の規定では、EMSK がなければ MSK を**そのまま写す**。MSK だけの内側方式で、1.3 のときに exporter を通すのか写すのか、解釈が分かれうる。
- 両 RFC に試験ベクタはなく、調査日時点で登録された正誤表もない。

## 6. TLS 1.3 対応に必要な変更箇所

### 6.1 FreeRADIUS 3.2.11

| ファイル | 関数 | 変更 **[提案]** |
|---|---|---|
| `modules/rlm_eap/types/rlm_eap_teap/rlm_eap_teap.c` | `mod_session_init` | 下記がすべて済んだ後に `allow_tls13` を真にする。既定は無効とし、設定で有効化 |
| 同 | `mod_process` | 再開時に Phase 2 を省くか続けるかの判定（rd_lab では再開を拒否） |
| `…/rlm_eap_teap/eap_teap.c` | `eap_teap_init_keys` | 1.3 のとき context = 0x37（G1） |
| 同 | `eap_teap_derive_imck` | 1.3 用の IMSK・IMCK（G2） |
| 同 | `eap_teap_validate_crypto_binding` | 1.3 用の MSK・EMSK（G3） |
| 同 | `eap_teap_append_crypto_binding` | Compound MAC は `SSL_CIPHER_get_handshake_digest` の HMAC で、規格と一致。変更不要の見込み |
| 同 | `eap_teap_process` | Finished 後の最初の TLV を同じ往復で送る（G8） |
| `modules/rlm_eap/libeap/mppe_keys.c` | `TLS_PRF` の隣に追加 | TLS-Exporter の共通関数。`SSL_export_keying_material` の戻り値を呼び出し元に返す（今の `eaptls_gen_keys_only` は失敗をログに書くだけで、呼び出し元に伝えない） |
| `modules/rlm_eap/libeap/eap_tls.c` | `eaptls_operation` | TEAP の再開時の 0x00（G7） |
| `main/tls.c` | チケットの設定（L4900、L4913 付近） | 内側の認証後に送る（G6）。再開を使わないなら変更不要 |

### 6.2 wpa_supplicant 2.12

| ファイル | 関数 | 変更 **[提案]** |
|---|---|---|
| `eap_common/eap_teap_common.{c,h}` | `eap_teap_tls_prf`、`eap_teap_derive_imck`、`eap_teap_derive_eap_msk`、`eap_teap_derive_eap_emsk` | 1.3 では TLS-Exporter。**現在の引数は暗号スイート番号だけなので、TLS 接続を渡す形に API が変わる**（G2、G3） |
| `eap_peer/eap_teap.c` | `eap_teap_derive_key_auth` | context = 0x37（G1） |
| 同 | `eap_teap_get_cmk`、`eap_teap_derive_msk` | 上の API 変更に追随 |
| 同 | `eap_teap_session_id` | 既存の `eap_peer_tls_derive_session_id`（1.3 対応済み）を使う（G4） |
| 同 | `eap_teap_decrypt`、`eap_teap_process` | チケットだけの受信、0x00 の受信（G5、G7） |
| `eap_peer/eap_tls_common.c` | `eap_tls_params_from_conf` | 上が済んだ後に既定を見直す |

`eap_teap_tls_mac` は 0x1301〜0x1305 のハッシュをすでに持ち、変更不要。`eap_common/` は hostapd と共通なので、API を変えると `eap_server/eap_server_teap.c` も直すことになる。

### 6.3 hostapd 2.12.1（Switch）

pass-through の Authenticator は EAP 方式の中身を見ないので、**変更不要**。

## 7. TLS 1.2 と TLS 1.3 の違い

| 項目 | TLS 1.2 の TEAP | TLS 1.3 の TEAP | 根拠 |
|---|---|---|---|
| ハンドシェイク | 証明書は平文で流れる。隠すには再ネゴシエーションか Phase 2 の EAP-TLS | クライアント証明書は暗号化される。Phase 1 で送ることを推奨。再ネゴシエーションはない | RFC 9930 3.4.1、3.6.5 節 |
| session_key_seed | Exporter、context なし、40 バイト | Exporter、**context = 0x37**、40 バイト | RFC 9930 6.1 節／RFC 9427 2.2 節 |
| IMSK（EMSK から） | `TLS-PRF(EMSK, "TEAPbindkey@ietf.org", 00 00 40)` の先頭 32 バイト | `TLS-Exporter("TEAPbindkey@ietf.org", EMSK, 32)` | RFC 9930 6.2.1 節／RFC 9427 2.2 節 |
| IMCK | `TLS-PRF(S-IMCK[j-1], "Inner Methods Compound Keys", IMSK)` の 60 バイト | `TLS-Exporter("EXPORTER: Inner Methods Compound Keys", S-IMCK[j-1] ‖ IMSK[j], 60)` | RFC 9930 6.2.2 節／RFC 9427 2.2 節 |
| 最終 MSK/EMSK | `TLS-PRF(S-IMCK[n], "Session Key Generating Function")` など、各 64 バイト | `TLS-Exporter("EXPORTER: Session Key Generating Function", S-IMCK[n], 64)` など | RFC 9930 6.4 節／RFC 9427 2.2 節 |
| TLS Exporter の性質 | PRF ベース。長く取って切り詰めても同じ値。context なしと空の context は別の値 | HKDF ベース。**長さが違えば別の値**。context なしと空は同じ値 | RFC 8446 7.5 節、RFC 9427 2.1 節 |
| Crypto-Binding | Compound MAC はネゴシエートした MAC、20 バイトに切り詰め | TLV の形式と BUFFER は同じ。MAC は HKDF のハッシュの HMAC | RFC 9930 6.3 節／RFC 9427 2.2 節 |
| 認証結果の通知 | Phase 2 の Result TLV と Crypto-Binding | 完全な認証では同じ。**0x00 は使わない**。再開時だけ 0x00 | RFC 9930 3.6.6、8.4.1 節、RFC 9427 1、4 章 |
| 状態遷移 | Finished の後は次の往復で Phase 2 | Finished の後にチケットやアプリケーションデータが来る。「Finished 受信 = ネゴシエーション終了」と仮定できない | RFC 9427 3 章、RFC 9190 2.5 節 |
| セッション再開 | Session ID か SessionTicket（RFC 5077） | PSK（NewSessionTicket）。期限は最長 7 日。PAC は廃止 | RFC 9930 3.5 節、RFC 9427 2.2、4 章、RFC 9190 2.1.2、5.7 節 |
| Session-Id | `Type ‖ tls-unique` | `Type ‖ Method-Id` | RFC 9930 3.8 節 |

RFC 7170 は RFC 9930 で廃止された。鍵導出は 5.1〜5.4 節にあり、TLS 1.2 だけを前提にしている。

## 8. Phase 1 で相互認証、Phase 2 でアテステーションだけを行う構成

### 8.1 規格上の可否: 可能

| 論点 | 規格 **[規格]** |
|---|---|
| Phase 1 での相互認証 | RFC 9930 3.2 節: 対応は MUST。3.6.5 節: TLS 1.3 では Phase 1 でのクライアント証明書を推奨 |
| Phase 2 の省略 | RFC 9930 3.6 節: 両者が Phase 1 で認証済みでも Phase 2 は行う。8.4.1 節: Phase 2 のデータがなければサーバーは拒否（MUST） |
| 内側の認証なしの成功 | RFC 9930 3.6 節、8.4.1 節: Result と Crypto-Binding だけで終えてもよい。**つまりアテステーションの強制は規格ではなく rd_lab のポリシー** |
| 独自の内側方式 | RFC 9930 3.6 節: 可能。Crypto-Binding の計算、Intermediate-Result、Result への対応が MUST |
| EAP の方式列 | RFC 3748 2.1 節: 外側で 2 方式を続けるのは禁止。トンネル内なら禁止の対象外 |
| 最終判定 | RFC 9930 3.6.6、8.6 節: 保護された Result の交換より前の平文 EAP-Success は受け入れない（MUST NOT） |

### 8.2 運び方: EAP-Payload TLV を継続

| 方法 | 現行 OSS **[OSS]** | 評価 |
|---|---|---|
| EAP-Payload TLV（現在の `RDATTEST`、EAP 種別 255） | 両端とも無改修で動く | **推奨** |
| Vendor-Specific TLV | FreeRADIUS `eap_teap_verify` は認証段階で想定外の TLV として拒否。wpa は処理しない | 両端の OSS 改修が必要。利点がない |

### 8.3 現在の実装に残る課題（TLS 1.2 でも 1.3 でも同じ）

| # | 課題 | 根拠 | 現状 |
|---|---|---|---|
| A1 | **内側方式が鍵を出さない** | RFC 9930 3.6.5 節: Crypto-Binding できない内側 EAP 方式は許してはならない（MUST NOT）。6.2.1 節: 全 0 の MSK は中間者攻撃に弱い | `rlm_rd_attest.c` の `handle_inner_evidence` は 64 バイトの 0 を `EAP-MSK` として返す。FreeRADIUS の `process_reply`（`eap_teap.c` L1090）は MSK の**有無**だけを見るので通る |
| A2 | **外側の Identity-Type TLV がない** | RFC 9930 8.4.1 節: Phase 1 でクライアント証明書を送る端末は、外側 TLV に Identity-Type を含める（MUST） | wpa が外側 TLV を送るのは試験用コードだけ（L1262）。FreeRADIUS は MAC 計算用に保存するだけで中身を見ない |
| A3 | **証拠がトンネルに結び付いていない** | AI_CODING_GUIDELINES の SEC-07。RFC 3748 7.4 節（中間者攻撃） | nonce とセッション番号だけ。別端末の TPM に証拠を作らせる中継を検出できない |
| A4 | 端末側がアテステーションの実施を必須にしていない | プロジェクトの要求 | wpa（`eap_teap.c` L1012–1021）は、クライアント証明書があれば内側なしの成功を条件付きで受け入れる。実施の強制はサーバー側だけにある |

A1 は、現在の構成では Phase 1 の相互認証が中間者攻撃をある程度防ぐ（RFC 3748 7.4 節の対策 [a]）。それでも RFC 9930 への準拠は主張できない。

対策案 **[提案]**:

- **A3**: TPM Quote の `qualifyingData` を `Hash(nonce ‖ TLS-Exporter の値 ‖ 端末証明書のハッシュ)` にする。両端でトンネルから内側方式へ exporter の値を渡す経路が要る。専用のラベルを決め、TEAP のラベルは流用しない。
- **A1**: Verifier が乱数を TPM2_MakeCredential で暗号化し、正しい TPM だけが TPM2_ActivateCredential で取り出せるようにして、そこから MSK と EMSK（各 64 バイト）を導出する。独自の鍵交換になるので、実装前に暗号設計のレビューが必須。
- 証明書の秘密鍵も TPM 内に置き、AK と結び付けると、認証した端末と計測した端末が同じであることを示しやすい。

> **追記（2026-12-20）:** A1 と A3 は、RDATTEST 版 2 で構造を実装した（TPM の中身はダミーなので、保証にはまだならない）。A2 と A4 は残っている。8.4 節は版 1 の観測。詳細はアテステーション仕様書（`feature/tpm-attestation` の `docs/tpm-attestation-spec.md`）。

### 8.4 Crypto-Binding の動作と設定（TLS 1.2、現在の構成）

**追加の設定は不要**。両側とも有効・無効を切り替える項目がなく、常に必須として動く **[OSS]**。

- FreeRADIUS 3.2.11: `rlm_eap_teap.c` の `teap` の設定項目に該当するものはない。内側の成功後に必ず Crypto-Binding を送る（`eap_teap.c` の `process_reply`、`eap_teap_append_crypto_binding`）。応答は `eap_teap_validate_crypto_binding` が版、nonce、Compound MAC を検査し、有効な応答がなければ完了段階（`COMPLETE`）に進まない。
- wpa_supplicant 2.12: Crypto-Binding のない Result または Intermediate-Result の成功を拒否する（`eap_teap.c` の `eap_teap_process_decrypted`）。
- `teap_compat=freeradius` は有効化の設定ではなく、EMSK がある場合などの鍵の連鎖の違いを合わせるもの。`RDATTEST` は内側が 1 回で EMSK もないため不要で、空のままでよい。

確認の結果 **[実測]**（2026-12-19、Ubuntu 24.04 VM の名前空間、Linux Switch、内側方式 `RDATTEST`、TLS 1.2、各 1 回）。端末の故障は使い捨ての改変で注入し、RADIUS はデバッグ表示だけを有効にした。

| 条件 | 判定した箇所の観測 | 端末 A のポート | RADIUS の最終応答 |
|---|---|---|---|
| 正常（対照、A と B） | 双方向の Crypto-Binding、Flags=2（MSK のみ） | 開く。A・B 間の MACsec も成立 | Access-Accept（A、B 各 1） |
| 端末の Compound MAC を 1 ビット変更 | RADIUS: `Crypto-Binding TLV (MSK) mis-match` | 閉じたまま | Access-Reject |
| 端末の nonce を 1 ビット変更 | RADIUS: `Crypto-Binding nonce mis-match` | 閉じたまま | Access-Reject |
| 端末が Crypto-Binding を送らない | RADIUS: 完了に進まず `Result = Failure` を返す | 閉じたまま | Access-Reject |
| 端末側の検証鍵（CMK）を 1 ビット変更 | 端末: `MSK Compound MAC did not match` | 閉じたまま | Access-Reject |

拒否した 4 条件では、A から試験フレーム（平文と MACsec の形）を送っても B のポートへの転送は 0 だった（この時点で B も未認可。Switch への入力数は記録していないので、参考の観測とする）。検証用のビルド、鍵、ログは削除した。

**この結果が示すのは、検査の処理が働くことまで。** `RDATTEST` の MSK は全 0（8.3 節の A1）なので、Compound MAC はトンネルの鍵だけで計算でき、「トンネルの相手」と「アテステーションに答えた主体」が同じことは証明しない。これは設定では直せず、内側方式の変更が必要になる。

- 内側方式が両端だけの知る秘密から MSK を作る（例: Verifier が乱数を端末の TPM にしか復号できない形で送る、TPM2_MakeCredential / ActivateCredential の仕組み）**[提案]**。
- 証拠の署名対象にトンネル固有の値を入れる（8.3 節の A3）のと合わせて、実 TPM の方式とともに設計する **[提案]**。
- ダミーのまま固定値や公開値から MSK を作っても、全 0 と同じく結び付けにはならない。

## 9. 規格・OSS・rd_lab の分担

| 処理 | 規格の要求 | OSS の実装 | rd_lab で追加が必要 |
|---|---|---|---|
| Phase 1 の相互認証 | RFC 9930 3.2、3.4.1 節 | あり（`require_client_cert`） | なし（設定済み） |
| Phase 1 を TLS 1.3 で行う | RFC 9930 3.2 節は 1.2 以上。**1.3 は必須ではない** | 版の交渉は可能だが両側で禁止 | OSS の改修 |
| TLS 1.3 用の鍵導出 | RFC 9427 2.2 節 | **なし（両側）** | OSS の改修 |
| TLS 1.3 用の Session-Id | RFC 9427 2.1 節 | FreeRADIUS あり、wpa の TEAP なし | wpa の改修 |
| Crypto-Binding、Result | RFC 9930 3.6.6、4.2.13 節 | あり（TLS 1.2 の導出） | なし |
| チケット、0x00 | RFC 9427 3、4 章 | TEAP では不完全 | 再開を使わないなら「再開の拒否」の確認だけ |
| セッション再開 | RFC 9930 3.5 節: 対応は MUST。RFC 9427 4 章: サーバーは再開を断ってよい | wpa の TEAP は未対応。FreeRADIUS は再開しても Phase 2 を行う | **無効のままにする**（毎回アテステーションするため）。準拠を主張するなら未対応と明記 |
| 外側の Identity-Type | RFC 9930 8.4.1 節 | なし（両側） | OSS の改修、または逸脱として記録 |
| アテステーションの中身 | 規定なし | なし | 内側方式と Verifier（ダミーは実装済み、TPM は未実装） |
| 内側方式の MSK/EMSK | RFC 9930 3.6.5、6.2.1 節、RFC 3748 7.10 節 | 受け取る仕組みはある | **必要（A1）** |
| 証拠とトンネルの結び付け | 専用の規定は確認していない（根拠未確認） | exporter の値を内側へ渡す仕組みはない | **必要（A3）** |
| 両方成功のときだけ認可 | RFC 3748 4.2 節（認証失敗なら Success を送らない） | 内側の失敗で TEAP 全体を拒否 | 実装済み（post-auth での再確認） |
| 認可後の MKA/MACsec | RFC の範囲外 | KaY | 実装済み（事前共有 CAK。**TEAP の MSK は使っていない**） |

最後の行は重要で、rd_lab では MSK が MKA に使われない。**MSK が間違っていても MACsec は開通する**ので、MACsec の開通も TLS 1.3 対応の証拠にはならない。

## 10. 試験方法

### 10.1 今回の確認実験（実測）

既存の Ubuntu 24.04 VM（OpenSSL 3.0.13）に rd_lab とは別のディレクトリを作り、FreeRADIUS 3.2.11 と `eapol_test`（wpa_supplicant 2.12）を上流のソースからビルドした。外側はクライアント証明書必須、内側は EAP-MSCHAPv2、`teap_compat=freeradius`。証明書は使い捨て。各条件 1 回の実行で、性能評価ではない。

| ID | サーバー | 端末 | 結果 |
|---|---|---|---|
| A | 無改修（上限 1.3 に設定） | 既定 | 成功。TLS 1.2。サーバーは「標準がない」の警告を出す |
| B | 無改修（同上） | `tls_disable_tlsv1_3=0` | 成功。**TLS 1.2 に下がる** |
| C | `allow_tls13` を `true` にしただけ | `tls_disable_tlsv1_3=0` | **成功。TLS 1.3**（スイート 0x1302）。MPPE 鍵も両端で一致 |
| D | C と同じ | C + session_key_seed だけ RFC 9427 どおり | **拒否**。端末が `MSK Compound MAC did not match`、Error TLV 2001 |
| E | C + `cache { enable = yes }` | C と同じ | **失敗**。Phase 2 の前に NewSessionTicket が届き、端末が `Too short Phase 2 TLV frame (len=0)` |

C の Session-Id は 49 バイト（種別 1 + Finished 48）で、規格の 65 バイトと異なる（G4）。D は「規格の鍵導出に一部だけ合わせた端末」で、完全な準拠実装ではない。現在の OSS の値が規格と違うことを示すための条件である。

この実験は内側方式 `RDATTEST`、Switch、MACsec を含まない。ログに使い捨ての鍵が出るため、環境とログは削除した。

### 10.2 TLS 1.3 対応を確認する試験

| ID | 観点 | 方法 | 合格条件 |
|---|---|---|---|
| T13-01 | 鍵導出の正しさ（G1〜G3） | 固定の exporter secret から RFC 9427 2.2 節の式を、**OSS とは別の実装**で計算して比べる | 全中間値が一致。長さ違い・context なしは不一致になる |
| T13-02 | 独立実装との相互運用 | TLS 1.3 の TEAP に対応した別系統の製品（11 章）と接続 | 両端の MSK が一致 |
| T13-03 | 版の確認 | パケットと両端のログで版を確認 | `supported_versions` とログが 1.3 |
| T13-04 | 旧導出の拒否 | 片側だけ旧導出にする | Crypto-Binding の不一致で拒否、ポートは閉じたまま |
| T13-05 | Compound MAC、nonce、Flags の改ざん | 内側 TLV を 1 ビット変える | Error TLV 2001 で拒否 |
| T13-06 | 版のダウングレード | 片側を 1.2 だけにする | 1.3 必須の設定では拒否 |
| T13-07 | チケット（G5、G6） | チケットを単独、データと同時、複数で送る | 端末が失敗しない。内側の完了前には送られない |
| T13-08 | 再開による迂回 | アテステーション前に切断し、チケットで再開を試みる。成功後のチケットでも試みる | 必ず完全な認証とアテステーションになる |
| T13-09 | 早すぎる成功 | Phase 2 の前に平文 EAP-Success、0x00 を送る | 端末が受け入れない |
| T13-10 | 判定表 | 証明書 OK/NG × アテステーション OK/NG/応答なし/nonce 不一致 | 両方 OK のときだけ認可。拒否時はデータが相手に届かない |
| T13-11 | Session-Id | 両端の値を比べる | 65 バイトで一致 |
| T13-12 | HelloRetryRequest、フラグメント | 異なる曲線の順序、小さい断片サイズ | 成功 |
| T13-13 | TLS 1.2 の回帰 | 既存の T12、T13 と無改修の端末 | 従来と同じ結果 |
| T13-14 | 異常入力 | Phase 2 の TLV のファジング、ASan/UBSan | クラッシュ、リークなし |

**T13-01 と T13-02 の両方が合格するまでは「TLS 1.3 対応」としない。** T13-02 の相手が用意できない場合は「自作同士で確認、相互運用は未確認」と書く。

## 11. TEAP の TLS 1.3 に対応した他の実装

| 実装 | 種別 | TEAP + TLS 1.3 | 評価 |
|---|---|---|---|
| hostapd 2.12.1 の EAP サーバー（`eap_server/eap_server_teap.c`） | OSS、C | 未対応。context なし、TLS 1.2 PRF（wpa と共通）、Session-Id は tls-unique。`tls_flags` の既定でも 1.3 は無効 | FreeRADIUS と同じ改修が必要 |
| radiusward（`ef69d82`、2026-12-18） | OSS、Java 25、Apache-2.0 | **1.3 で接続するが鍵導出は規格と異なる。** `TeapKeys.java` は「TLS 1.3 でも TLS 1.2 の PRF」と明記。ADR 0041 は外側のクライアント証明書と 1.3 専用の鍵導出を対象外とする | 想定構成に使えない。公開履歴も数日分しかない |
| radius-teap-tester（`bec0fb3`） | OSS、Python、試験用の端末 | README に「TLS 1.2 のみ」 | 1.2 の試験には使える |
| FreeRADIUS 4.x | OSS、C | TEAP なし | 不可 |
| Cisco ISE 3.4 | 商用 | リリースノートで TEAP サーバーの TLS 1.3 を許可。ただし「対応するクライアント OS がなく、社内の試験条件で確認」 | 相互運用の相手の候補 |
| Radiator Policy Server | 商用 | 製品ページに TEAP の TLS 1.3 対応と記載。鍵導出の詳細は未確認 | 相互運用の相手の候補 |

**調べた範囲では、規格どおりの鍵導出で TEAP の TLS 1.3 に対応した OSS はない。** radiusward は、接続の成立だけでは対応と言えないことのもう一つの実例である。radiusward と商用製品は動かしておらず、ソースや公開文書での確認。

参照:
[Cisco ISE 3.4 リリースノート](https://www.cisco.com/c/en/us/td/docs/security/ise/3-4/release_notes/cisco-identity-services-engine-release-notes-34.html)、
[Radiator Policy Server](https://radiatorsoftware.com/products/radiator-policy-server/)、
[radiusward](https://github.com/radiusward/radiusward-server)、
[radius-teap-tester](https://github.com/d4edalvs/radius-teap-tester)、
[hostap PEAP の TLS 1.3 修正](https://lists.infradead.org/pipermail/hostap/2026-October/045633.html)

## 12. 選択肢の比較と推奨

### 12.1 OSS 改修の規模とリスク

規模は変更箇所からの見積もり **[提案]** で、実際に書いた量ではない。

| 対象 | 規模の目安 |
|---|---|
| FreeRADIUS | 4〜5 ファイル、200 行前後。再開も対応するならさらに増える |
| wpa_supplicant | 4〜5 ファイル、200 行前後。共通関数の API 変更により hostapd のサーバー側にも波及 |
| rd_lab のビルド | 今は SHA-256 で照合した tar を無改修で使う。パッチの適用と照合の仕組みが要る |
| 試験 | T13-01〜14。実装より大きくなる見込み |

| リスク | 内容 | 対策 |
|---|---|---|
| 両端が同じ間違いをする | 自作同士では鍵導出の誤りが見えない | T13-01、T13-02 |
| 認証の迂回 | チケットや再開の扱いの誤りでアテステーションが飛ばされる | 再開を無効にし、T13-08 で確認 |
| 失敗の見落とし | exporter の失敗を無視すると未初期化や 0 の鍵を使う | 戻り値を確認し、失敗なら拒否 |
| 保守 | 上流のセキュリティ修正のたびに取り込みが必要。TEAP は直近でも修正が続いている | パッチを小さく保ち、上流へ提案 |
| 鍵の露出 | FreeRADIUS の `RDEBUGHEX` は鍵をデバッグログに出す。wpa 2.12 は `-K` なしでも S-IMCK を出す（`eap_teap.c` L156、2.12.2 で修正） | 現在の rd_lab はデバッグ出力を使わない設定で、影響しない。改修中の調査で注意 |

### 12.2 比較

| 観点 | (a) 現行 OSS・TLS 1.2 | (b) 現行 OSS を改修・TLS 1.3 | (c) OSS の版を更新 | (d) 別の OSS |
|---|---|---|---|---|
| 実現できるか | できる（実装済み） | できる見込み | **できない**（対応版がない） | **できない**（準拠する OSS がない） |
| 規格 | RFC 9930 は TLS 1.2 を認める | RFC 9427 への準拠は自分で示す | — | — |
| クライアント証明書の秘匿 | なし（平文） | あり | — | — |
| OSS の改修 | なし | 両端で必要 | なし | 移行が必要 |
| 安全上のリスク | 低 | 中〜高（鍵導出と状態遷移） | 低 | 高（成熟度が不明） |
| アテステーション開発への影響 | すぐ進められる | 先に TLS の作業が必要 | — | 作り直し |

### 12.3 推奨

**(a) を採用し、(b) は独立した作業として条件付きで進める。**

理由:

1. TLS 1.2 の TEAP は RFC 9930 で認められており、規格違反ではない。想定構成の認可条件もそのまま満たせる。
2. いま安全性を左右しているのは TLS の版より、8.3 節の A1 と A3。TLS 1.3 にしても解決しない。
3. (c) と (d) は現時点で選べない。

TLS 1.2 で失うものは、主に端末証明書の秘匿である。閉じたラボで、証明書に個人情報を入れなければ影響は小さい。秘匿が必須要件なら (b) を優先する。

進め方:

1. **TLS 1.2 のまま** A3（証拠とトンネルの結び付け）、A1（内側方式の鍵）、A2（Identity-Type）の順に設計とレビューを行う。結び付けに使う exporter は 1.2 と 1.3 で同じ API なので、後で 1.3 に移しても使える。
2. 1.2 の暗号スイートを ECDHE + AES-GCM に絞る。現在の `mods-enabled/eap` には `cipher_list` の指定がない。
3. 上流に TEAP の TLS 1.3 対応の予定を問い合わせ、5.1 節の曖昧な点も確認する。
4. (b) は、相互運用の相手（T13-02）の見通しが立ってから別ブランチで始める。FreeRADIUS と wpa_supplicant を同時に直し、版の制限の解除は最後にする。
5. 別件として、wpa_supplicant と hostapd の 2.12.2 への更新を検討する。TLS 1.3 は変わらないが、鍵のログ出力と MACsec の修正が入っている。

TLS 1.3 を TEAP より優先する場合の代案として、EAP-TTLS か PEAP がある。FreeRADIUS が TLS 1.3 を許可し、wpa_supplicant にも 1.3 用の分岐がある。PEAP は TEAP に似た Result TLV を持ち、成否をトンネル内で確認し合える。EAP-TTLS にはない。FreeRADIUS 3.2.11 の PEAP と EAP-TTLS には Crypto-Binding がない。どちらもセッション再開時に Phase 2 を飛ばすため、再開は無効にする。今回は試していない。

## 13. 未確認事項

- `RDATTEST` を使った TLS 1.3 の接続（今回の実験は内側 EAP-MSCHAPv2 だけ）
- セッション再開の実際の動作（G7 はソースからの判断。`eapol_test` の TEAP は再開を試みない）
- 外側の Identity-Type TLV を送ったときの FreeRADIUS の動作
- 商用製品と radiusward の実機での動作
- 実 TPM の Quote や ActivateCredential の所要時間と、EAP のタイムアウトへの影響
- アテステーションの証拠とトンネルの結び付けに関する、調査対象以外の規格
