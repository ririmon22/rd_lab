# rd_lab 基本設計書

状態は設計初版。商用Switchの型番・FW・ライセンスは未定。実装と実機評価は未実施。

## 目的

標準OSSと商用Switchで、未認可の一般通信を止められるか、認可後にA/B間をMACsecで保護できるか、切断時にSwitchが何を止めるかを確認する。

```mermaid
flowchart LR
    A["端末A<br/>wpa_supplicant / Linux MACsec"]
    S["商用Switch<br/>802.1X Authenticator / NAS"]
    B["端末B<br/>wpa_supplicant / Linux MACsec"]
    R["FreeRADIUS / OpenSSL"]
    A ---|"アクセス回線"| S
    S ---|"アクセス回線"| B
    S ---|"RADIUS / UDP 1812"| R
```

## 基準動作

1. **認証と認可** — A/Bは各ポートからEAPOLで認証を始める。SwitchがEAPをRADIUSに中継し、各端末とFreeRADIUSがEAP-TLS 1.3で相互認証する。Switchはその結果を対象ポートだけに反映する。片側の認証成功は、もう片側の認証を待たない。
2. **鍵合意と保護通信** — 各端末は自端末の最終EAP成功後に標準MKAを開始する。A/B一組に事前配置したCAK/CKNを使い、wpa_supplicantのKaYが対向確認とSAK共有を行う。両端の送受信SA成立後にA/B間の通信をLinux MACsecで暗号化・検証する。SwitchはMKAとMACsecフレームを中継し、MACsecの終端はA/Bとする。平文の試験データを迂回転送させない。
3. **切断** — 端末のdisconnectで自身のKaY・SAを回収する。EAPOL Logoff等の発生、Switchの対象ポートの認可解除、実際の転送停止は独立して観測する。もう片側の認可と物理リンク状態も記録する。

Ubuntu 24.04の発行環境でラボCAと端末別・サーバー用証明書を用意する。端末はCAとサーバー名を検証し、サーバーは検証済みの端末証明書に基づき認可する。秘密鍵・CAK・RADIUS共有秘密は役割別に保護し、証跡へ出さない。RADIUSとSwitchは非対話運用でログを採取し、操作メニューは端末側のみとする。

## 評価の境界

| 機能 | 担当と確認範囲 |
| --- | --- |
| IEEE 802.1X | Switchのポートアクセス制御と、端末間のMKA。製品選定時に個別認可とMKA・MACsec透過が同時に使えるかを確認する。 |
| IEEE 802.1AE | A/B間のデータフレーム保護。暗号化・受信検証・リプレイ制御は設定に依存する。今回の試験は通常通信の暗号化を中心に観測する。 |
| EAP-TLS / RADIUS | EAP-TLSは証明書と秘密鍵の所持に基づく相互認証。UDP RADIUS上の全属性の機密性は評価の保証範囲外。 |
| 残る限界 | 個別の証明書認証と事前共有CAKによるMKAの対向確認は独立する。端末の実行状態、802.1AR DevIDとしての適合、証明書失効時の既存接続の即時遮断は基準の保証範囲外。 |

商用機で必要な透過ができなければ、その機種での構成不成立として記録する。hostapd/Linux Switchは予備確認用で、商用機の結果は機種と設定ごとに記録する。追加比較の候補や詳細試験はノーマルラボに置く。

## 版管理

設計・試験仕様の基準を `docs-v0.1.0` とする。次の文書基準には新しい `docs-vX.Y.Z` タグを付け、既存タグの参照先を固定する。実測時は対象コードのコミットSHAまたは実装タグと、使用した文書タグを併記する。

[テスト仕様書](test-spec.md) · [ノーマルラボ採用仕様](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/oss-baseline-spec.md) · [保証範囲と根拠](https://github.com/ririmon22/radius-normal-flow-lab/blob/59408b2ea8a19e4e0a75aca39fdde7484c30b186/docs/security-assurance-design.md)
