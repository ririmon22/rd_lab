## 対象と前提（rd-switch、Linux Switch。予備確認プロファイル B-L 専用）

- CPU アーキテクチャ: 配布物の名前の末尾（ビルド機と同じ。例 amd64）。
- OS: Ubuntu 24.04 LTS（ビルド機と同じ版）。root で起動する（ブリッジ作成、nftables、raw ソケット）。
- カーネル機能:
  - `CONFIG_BRIDGE`（モジュール `bridge`）、`group_fwd_mask` の sysfs
  - `CONFIG_NF_TABLES` と bridge ファミリー（`nf_tables`、`nft_meta_bridge`、set の timeout）
  - `CONFIG_PACKET`（EAPOL の送受信）
- 確認: `sudo nft list tables` が動くこと、`sudo modprobe bridge`
- NIC は3つ: A 側アクセス NIC（`port_a`）、B 側アクセス NIC（`port_b`）、RADIUS への NIC（`radius_if`、`nas_addr` を OS で設定済み）。アクセス NIC には IP を付けず、NetworkManager / systemd-networkd の管理対象から外す。
- 他の nftables テーブル（ufw など）が bridge の forward で MACsec/EAPOL を落とさないこと。rd-switch は `bridge rd_lab` テーブルだけを作り直す。
