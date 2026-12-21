## 対象と前提（rd-switch、Linux Switch。予備確認プロファイル B-L 専用）

- CPU アーキテクチャ: 配布物の名前の末尾（ビルド機と同じ。例 amd64）。
- OS: Ubuntu 24.04 LTS（ビルド機と同じ版）。root で起動する（ブリッジと MACsec 仮想 NIC の作成、nftables、raw ソケット）。
- カーネル機能:
  - `CONFIG_MACSEC`（モジュール `macsec`）。アクセスポートごとの MACsec を Switch で終端する
  - `CONFIG_BRIDGE`（モジュール `bridge`）
  - `CONFIG_NF_TABLES` と、netdev ファミリーの ingress フック、bridge ファミリー（`nf_tables`、`nft_meta_bridge`、set の timeout）
  - `CONFIG_PACKET`（EAPOL と MKA の送受信）
- 確認: `sudo nft list tables` が動くこと、`sudo modprobe -a macsec bridge`
- NIC は3つ: A 側アクセス NIC（`port_a`）、B 側アクセス NIC（`port_b`）、RADIUS への NIC（`radius_if`、`nas_addr` を OS で設定済み）。アクセス NIC には IP を付けず、NetworkManager / systemd-networkd の管理対象から外す。ブリッジにも入れない（rd-switch が MACsec 仮想 NIC だけをブリッジに入れる）。
- rd-switch は nftables の `netdev rd_lab` と `bridge rd_lab` だけを作り直す。どちらも終了後に残り、平文と転送を遮断し続ける。他のテーブルが、アクセス NIC の入口で EAPOL・MKA・MACsec を落とさないこと。
- 秘密のファイルは RADIUS 共有秘密だけ。MKA の CAK・CKN は、認証のたびに RADIUS から届く MSK から導出し、メモリーだけに持つ。Switch は端末間の通信の平文を扱うので、信頼できる機体に置く。
