## 対象と前提（rd-supplicant、端末 A/B 共通）

- CPU アーキテクチャ: 配布物の名前の末尾（ビルド機と同じ。例 amd64）。
- OS: Ubuntu 24.04 LTS（ビルド機と同じ版）。root で起動する（MACsec IF の作成、アドレス設定、raw ソケット）。
- カーネル機能:
  - `CONFIG_MACSEC`（モジュール `macsec`。Ubuntu で入っていなければ `linux-modules-extra-$(uname -r)`）
  - `CONFIG_PACKET`（EAPOL の送受信）
  - generic netlink（wpa_supplicant が `macsec` ファミリーを使う）
- 確認: `sudo modprobe macsec && echo ok`
- アクセス NIC（設定の `access_if`）は NetworkManager / systemd-networkd の管理対象から外し、他の 802.1X サプリカント（OS の wpa_supplicant など）を動かさない。
- `feature/tpm-attestation`: 認証方式は EAP-TEAP（外側 TLS 1.2）で、トンネル内でダミーアテステーション（内側 EAP 方式 `RDATTEST`）を行う。設定 `attest_measurement`（試験用の計測値、16 進 64 桁）は必須。`attest_fault` は試験用の故障注入で、通常は `none`。
