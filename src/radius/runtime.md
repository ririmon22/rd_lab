## 対象と前提（rd-radius）

- CPU アーキテクチャ: 配布物の名前の末尾（ビルド機と同じ。例 amd64）。
- OS: Ubuntu 24.04 LTS（ビルド機と同じ版）。
- 特別なカーネル機能は使わない（UDP 1812 で待ち受ける）。
- FreeRADIUS は OS のパッケージを使わない。配布物の `lib/`（libfreeradius-*.so、rlm_*.so）と `share/freeradius/`（辞書）を、実行ファイルの位置から見つける。展開先はどこでもよい。環境変数 `FR_LIBRARY_PATH` は無視する（起動時に消す）。
- OS の freeradius サービスが同じポートで動いていないこと（`ss -lun 'sport = :1812'`）。
- `listen_addr` は RADIUS 側 NIC に OS で設定しておく。NAS（Switch）から UDP 1812 に届くこと（ファイアウォールを含む）。
- `feature/tpm-attestation`: 認証方式は EAP-TEAP（外側 TLS 1.2）。Verifier（ダミーアテステーション）は rd-radius の中で動き、`lib/rlm_rd_attest.so` が FreeRADIUS の処理から呼ぶ。期待値の登録 `attest_registry`（既定は `etc/attest-registry.conf`）が読めないと起動しない。証拠の期限は `attest_timeout`（秒）。
