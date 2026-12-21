# アテステーション仕様（TEAP の内側方式 RDATTEST 版 3）

端末の TPM 2.0 が作った Quote を、TEAP のトンネルの中で RADIUS（Verifier）が検証する。初回の
ネットワーク認証と再認証のたびに行う。通信中の定期的なアテステーションは対象外。

## 1. 方式の選定

| 候補 | 調査した結果 | 採否 |
| --- | --- | --- |
| RFC 9930 の既存の TLV | アテステーションの証拠を運ぶ TLV は定義されていない | 使えない |
| Vendor-Specific TLV | FreeRADIUS 3.2.11 の `eap_teap_verify` は認証段階でこの TLV を拒否し、wpa_supplicant 2.12 の `eap_teap_parse_tlv` は処理しない。両方の OSS の改修が要る | 不採用 |
| EAP-Payload TLV の中の EAP 方式 | どちらの OSS も内側の EAP 方式を差し替えられる。方式が作る MSK・EMSK が Crypto-Binding に入る | **採用** |

EAP Type は 255（RFC 3748 の Experimental）を使う。公開の標準ではなく、rd_lab の端末と RADIUS の間
だけで通じる。内側で EAP-TLS は行わない。証明書の相互認証は外側の TLS で済んでいる。

## 2. 登場するもの

| もの | 場所 | 役割 |
| --- | --- | --- |
| EK（ECC P-256） | 端末の TPM `0x81010001` | 資格情報を復号する鍵。TPM の外に出ない |
| AK（ECC P-256、制限付き署名鍵） | 端末の TPM `0x81010002` | Quote に署名する鍵。TPM の外に出ない |
| 登録ファイル | RADIUS の `attest_registry` | 端末名、証明書の SHA-256、AK、EK、PCR の期待値。秘密は含まない |

登録は `scripts/attest-enroll.sh` で行う。TPM の接続先は `tpm_tcti` だけで決まり、swtpm と物理 TPM で
プログラムは変わらない。

## 3. シーケンス

```
端末 (rd-supplicant)                               RADIUS (rd-radius)
  |== TEAP Phase 1: TLS 1.2、証明書の相互認証 ==========|
  |<- EAP-Payload TLV [EAP-Request/Identity] ----------|
  |-- EAP-Payload TLV [EAP-Response/Identity] -------->| CN・Identity の認可規則
  |                                                    | 登録と証明書の照合、nonce と秘密の生成
  |<- EAP-Payload TLV [EAP-Request/255 CHALLENGE] -----| 期限（attest_timeout）の開始
  | TPM2_Quote、TPM2_PCR_Read、TPM2_ActivateCredential |
  |-- EAP-Payload TLV [EAP-Response/255 EVIDENCE] ---->| 判定（5 章）
  |<- Crypto-Binding、Intermediate-Result、Result -----| 内側の MSK・EMSK を TEAP に渡す
  |-- Crypto-Binding、Intermediate-Result、Result ---->|
  |<- EAP-Success（Access-Accept: MSK、EAP-Key-Name）--|
```

CHALLENGE と EVIDENCE は 1 つのトンネルに 1 回だけで、やり直しはできない。やり直すには新しい TLS
ハンドシェイクが要る。

## 4. メッセージ形式

EAP Type 255 の後ろは次の形。数値はビッグエンディアン。

```
"RDAT"（4 バイト） | 版 = 3（1） | 操作（1） | TLV ...
TLV: 種類（1） | 長さ（2） | 値
```

| 操作 | TLV（種類） | 値 |
| --- | --- | --- |
| 1 CHALLENGE | NONCE（1） | 乱数 32 バイト |
| | PCR_SELECT（2） | `TPML_PCR_SELECTION`。SHA-256 バンクの、登録にある PCR |
| | CREDENTIAL（3） | `TPM2B_ID_OBJECT`。暗号化した秘密 32 バイト |
| | CREDENTIAL_SECRET（4） | `TPM2B_ENCRYPTED_SECRET`。一時鍵の公開点 |
| 2 EVIDENCE | QUOTE（5） | `TPMS_ATTEST` |
| | SIGNATURE（6） | `TPMT_SIGNATURE`（ECDSA P-256、SHA-256） |
| | PCR_VALUES（7） | 選んだ PCR の値（32 バイトずつ、番号順） |

- 全体は 1280 バイト以下。TLV が末尾で過不足なく終わらない、または種類が重複するものは拒否する。
- TPM の構造は TPM 2.0 Library Part 2 のワイヤ形式で、変換は tpm2-tss（libtss2-mu）が行う。
- 実装: `src/common/rd_attest_message.c`

### 4.1 結び付けと鍵

```
トンネル固有の値 = TLS exporter（RFC 5705、ラベル "EXPERIMENTAL rd_lab RDATTEST tunnel binding"、
                   コンテキストなし、32 バイト）
qualifyingData   = SHA-256("rd_lab RDATTEST v3 qualifying data" ‖ 0x00 ‖ nonce ‖ トンネル固有の値)
内側の MSK ‖ EMSK = HKDF-SHA256(salt = qualifyingData, 入力 = 資格情報の秘密,
                   info = "rd_lab RDATTEST v3 MSK EMSK", 128 バイト)
```

- Quote は qualifyingData を含むので、別の接続・別のトンネルでは使えない。exporter の値を接続に
  固有にするため、Extended Master Secret（RFC 7627）のない TLS 1.2 は拒否する。
- 内側の MSK・EMSK は rd_lab の方式が作る鍵で、TEAP の Crypto-Binding への入力にだけ使う。TEAP の最終の
  MSK と、そこからの CAK/CKN の導出は OSS が行う。
- 資格情報は TPM 2.0 の MakeCredential で作る。登録した EK と AK の両方を持つ TPM だけが秘密を
  取り出せる。接続のたびに行うので、AK と EK が同じ TPM にあることも毎回確かめられる。
- 実装: `src/common/rd_attest_keys.c`、`src/radius/tpm_crypto.c`、`src/supplicant/tpm_device.c`

## 5. 判定

`src/radius/attest_verifier.c`。上から順に確かめ、最初の不成立で不合格にする。理由は RADIUS の
ログと `decisions.log` の `authz` 行に残す。

| # | 時点 | 条件 | 防ぐもの |
| --- | --- | --- | --- |
| 1 | CHALLENGE の前 | 端末名の登録があり、証明書の SHA-256 が登録と一致 | 未登録の端末、別の証明書との組合せ |
| 2 | EVIDENCE | CHALLENGE の後の最初の EVIDENCE で、期限の前に届いた | やり直し、遅れた応答 |
| 3 | | 形式が正しく、TPM が作った Quote（magic と種類）である | 壊れた入力、別の種類の証拠 |
| 4 | | 登録した AK の署名である | 改ざん、未登録の AK、別の端末の AK |
| 5 | | qualifyingData が、今回の nonce とトンネルの値と一致 | 古い Quote の再提示、別の接続への中継 |
| 6 | | PCR の選択が、求めたものと一致 | 都合の悪い PCR を外すこと |
| 7 | | PCR の値のハッシュが、Quote の pcrDigest と一致 | PCR の値だけの偽り |
| 8 | | PCR の値が、登録した期待値と一致 | 起動した構成の変更 |
| 9 | Crypto-Binding | 資格情報の秘密から作った鍵が両端で一致（TEAP が確認） | EK を持たない機体、中間者 |

### 5.1 最終判定

Access-Accept は、次のすべてを満たしたときだけ返る。

| 条件 | 確かめる所 |
| --- | --- |
| サーバー証明書の検証 | 端末の wpa_supplicant（`ca_cert`、`domain_match`） |
| 端末証明書の検証 | RADIUS の rlm_eap_teap（`require_client_cert = yes`） |
| 端末の認可規則（CN が A か B で、外側・内側の Identity と一致） | `sites-enabled/rd_lab` の `rd-inner` の authorize |
| アテステーションの成功 | `attest_verifier.c`（表の 1〜8） |
| Crypto-Binding と、両端の TEAP の Result が成功 | rlm_eap_teap と、端末の eap_teap.c |
| 上をすべて通った後の再確認: 同じトンネルで合格した端末の名前が User-Name と一致 | `rlm_rd_teap.c` の `mod_post_auth` |

最後の再確認は、内側の仮想サーバーの設定を誤っても、合格していない端末を認可しないためのもの。
成立しなければ EAP-Success を EAP-Failure に置き換え、鍵の属性を消して Access-Reject にする。

セッション再開は使わない。RADIUS はセッションを保存せず（`cache { enable = no }`）、端末はチケットを
求めず、再開したハンドシェイクのトンネルは `teap_tunnel.c` が受け付けない。

## 6. エラー処理

| 起きたこと | 端末 | RADIUS | 結果 |
| --- | --- | --- | --- |
| 判定の不合格 | EAP-Failure を受け、理由は表示できない | 理由を記録し、Access-Reject | 認可しない |
| EVIDENCE が期限より遅い | 同上 | 「期限を過ぎて届いた」 | 認可しない |
| EVIDENCE が来ない | `auth_timeout` で止める | 応答せず、EAP セッションは 60 秒で消える | 認可しない |
| TPM がない、AK・EK がない、資格情報を解けない | 理由を記録し、EVIDENCE を返さない | Result TLV の失敗を受け、または応答なしで終わる | 認可しない |
| 途中のリンク断 | 接続し直すと最初から | 前の状態は使わない | 認可しない |
| 登録ファイルの誤り | - | 起動しない（行番号と理由を表示） | 全端末を認可しない |

## 7. 保証しないこと

- **EK が本物の TPM のものか。** 登録のとき EK 証明書を確かめない。端末を手元で管理できる場所で登録する。
- **期待値が正しい構成のものか。** 登録したときの PCR の値をそのまま期待値にする。
- **swtpm での結果は、ハードウェアの保護を示さない。** 手順と判定が正しく動くことだけを示す。
- Event Log は使わない。PCR の値の意味（どの起動部品が変わったか）は示さず、期待値との一致だけを見る。
  起動部品を更新すると期待値が変わるので、登録し直す。
- 認証の後に端末の状態が変わっても、次の認証まで検出しない。
- 端末は TPM の応答を待つ間、ほかの処理を止める（tpm2-tss の同期の API を使うため）。再認証の途中で TPM が
  6 秒以上止まると MKA が失効し、通信も止まる。
- 端末が EAP で名乗る識別情報（Identity-Type TLV、RFC 9930）は、どちらの OSS も送らない。
