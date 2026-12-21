## 対象と前提（rd-supplicant、端末 A/B 共通）

- CPU アーキテクチャ: 配布物の名前の末尾（ビルド機と同じ。例 amd64）。
- OS: Ubuntu 24.04 LTS（ビルド機と同じ版）。root で起動する（MACsec IF の作成、アドレス設定、raw ソケット）。
- カーネル機能:
  - `CONFIG_MACSEC`（モジュール `macsec`。Ubuntu で入っていなければ `linux-modules-extra-$(uname -r)`）
  - `CONFIG_PACKET`（EAPOL の送受信）
  - generic netlink（wpa_supplicant が `macsec` ファミリーを使う）
- 確認: `sudo modprobe macsec && echo ok`
- アクセス NIC（設定の `access_if`）は NetworkManager / systemd-networkd の管理対象から外し、他の 802.1X サプリカント（OS の wpa_supplicant など）を動かさない。
- TPM 2.0（設定の `tpm_tcti`）。物理 TPM は `/dev/tpmrm0`、試験は swtpm。接続方法のライブラリは実行時に読み込むので、下の一覧に出ない: 物理 TPM は `libtss2-tcti-device0t64`、swtpm は `libtss2-tcti-swtpm0t64`。
- EK と AK は、先に `tools/attest-enroll.sh`（`tpm2-tools` が要る）で TPM に作る。
