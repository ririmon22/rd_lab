# QEMU 4 台による T01〜T13

構成 B（Linux 4 台）を QEMU/KVM の仮想機 4 台で模して、[テスト仕様書](../../docs/test-spec.md)の T01〜T13 を行うスクリプト。結果は[検査結果](../../docs/test-results.md)にまとめた。物理 NIC・LAN ケーブル・商用 Switch の試験の代わりにはならない。

| 機体 | 試験用 NIC | 役割 |
| --- | --- | --- |
| `rd-sw` | `ens4`（ポート A）、`ens5`（ポート B）、`ens6`（RADIUS 側、192.0.2.2/24） | `rd-switch` |
| `rd-a` | `ens4`（198.18.40.11/24） | `rd-supplicant`（端末 A） |
| `rd-b` | `ens4`（198.18.40.12/24） | `rd-supplicant`（端末 B） |
| `rd-r` | `ens4`（192.0.2.1/24） | `rd-radius` |

試験用のリンクは QEMU の socket ネットワーク（点対点の L2）で、ケーブル1〜3 に当たる。管理 NIC（`ens3`）は機体ごとに独立した user ネットワークで、機体どうしは届かない。ホストからは ssh の転送ポート（22241〜22244）で操作する。

## 準備

```sh
export RD_VM_DIR=$HOME/.local/share/rd-lab-vm/guests   # 既定値。ディスク、ssh 鍵、配布物、秘密を置く（git 管理外）
tests/qemu4/mkguests.sh <noble-server-cloudimg-amd64.img>
# ビルド機（Ubuntu 24.04）で: make -C src/<役割>（3 役割）と、
#   tests/qemu4/mkvariants.sh（正規の PKI と変種 C1〜C6・K1・K2。値は表示しない）
# 配布物を $RD_VM_DIR/dist/ に、秘密を $RD_VM_DIR/sec/sec と $RD_VM_DIR/sec/sec-test にコピーする
tests/qemu4/lab.sh up                                   # 4 台を起動（MEM=700 が既定）
tests/qemu4/deploy.sh $RD_VM_DIR/dist $RD_VM_DIR/sec/sec   # 展開、MANIFEST の確認、設定、秘密の配置
```

変種のバンドルは、端末 A に C1・C2・C4・C6、端末 B に K1・K2 を `/etc/rd_lab/secrets-test/<変種>` へ置く（ディレクトリ 0700、ファイル 0600、所有者 root）。`deploy.sh` はこれを行わないので、たとえば次のように置く:

```sh
(cd $RD_VM_DIR/sec/sec-test && tar -cf - c1 c2 c4 c6)       | $RD_VM_DIR/ssh-a "sudo mkdir -p -m 0700 /etc/rd_lab/secrets-test && sudo tar -C /etc/rd_lab/secrets-test --no-same-owner -xf - && sudo chmod -R go-rwx /etc/rd_lab/secrets-test"
(cd $RD_VM_DIR/sec/sec-test && tar -cf - k1 k2)             | $RD_VM_DIR/ssh-b "sudo mkdir -p -m 0700 /etc/rd_lab/secrets-test && sudo tar -C /etc/rd_lab/secrets-test --no-same-owner -xf - && sudo chmod -R go-rwx /etc/rd_lab/secrets-test"
```

C3・C5 は正規のバンドルに起動時の上書き（`identity=B`、`radius_server_name=other.rd-lab.test`）を付けるので、バンドルは作らない。試験後は `/etc/rd_lab/secrets-test` を消す。

## 実行

```sh
export E=$PWD/logs/vm4-$(date -u +%Y%m%dT%H%M)          # 証跡（git 管理外）
printf '| 試験ID・変種 | 観点 | 判定 | 観測事実 | 証跡 |\n| --- | --- | --- | --- | --- |\n' > $E/results.md
tests/qemu4/t0103.sh; tests/qemu4/t04.sh; tests/qemu4/t05.sh; tests/qemu4/t06.sh
tests/qemu4/t07.sh; tests/qemu4/t07-st05.sh            # ST-05 は端末 A を別の OS インスタンス（a2）で起動し直す
V021=<T02・T07 の証跡ディレクトリ> tests/qemu4/t08-10.sh   # T08・T10（T08 は V021 の T02・T07 の証跡も集計する）。T09_A=1 で v0.2.2 の T09（A 側で改変）も
tests/qemu4/t09s.sh                                     # T09: Switch の中継点（ens4→ens5 の bridge の forward フック）で改変
tests/qemu4/t11.sh                                      # T11: 接続中の SAK 世代交代と、対照の再接続（DUR=記録の秒数、既定 40）
# feature/tpm-attestation（ダミーアテステーション）の配布物で:
tests/qemu4/t12.sh                                      # T12: 正常・期待値不一致・nonce 不一致・応答なし（各ケースの後に正規の設定で復帰）
LABEL=att N=20 tests/qemu4/t13.sh                       # T13: 接続時間の計測（この版）
# baseline-v0.2.3 の rd-supplicant・rd-radius（と、この版の rd-switch）を deploy.sh で置いてから:
EAPM=EAP-TLS LABEL=base N=20 tests/qemu4/t13.sh         # T13: 比較の基準
python3 -I tests/qemu4/t13-summary.py $E/T13-att.jsonl $E/T13-base.jsonl   # 区間ごとの試行数・中央値・最大値と差
tests/qemu4/secret-scan.sh $E                           # 証跡に秘密の値がないことを確かめる（件数だけ出す）
tests/qemu4/lab.sh down
```

- T06 は 300 秒の観測を含むので、1 変種で 7〜8 分かかる。R2 は `lab.sh mon <機体> 'set_link c3 off'` でケーブル3 の両端を落とす。
- 復帰は 1 台につき 3 回まで接続を試し、何回目で成功したかを記録する（初回接続の成否とリトライ込みの復帰を分けるため）。
- T10（と `T09_A=1` の T09）は `macsec-frames.py` を端末 A の `/var/tmp` に一時的に置いて送信に使い、終了時に消す。`T09_A=1` の T09 の準備では、端末 B のアクセス NIC の ingress に一時的な nftables のルール（0x88E5 を破棄）を置き、改変フレームを送る前に消す。
- `t09s.sh` は、Switch に試験用のテーブル `bridge rdlab_t09s`（priority 50）を変種ごとに置いて消し、消えたことと計数を記録する。比較は `macsec-frames.py diff`。
- `t11.sh` は、鍵サーバー（端末 A）の送信 SA の次の PN を `ip macsec set … pn 3221225728` で進めて、OSS の PN 枯渇による SAK の更新を起こす（ソフトウェアは変えない）。両端の `ip macsec show` を 0.2 秒ごとに記録し（`macsec-frames.py trace`）、連続 ping（`pingstat`）、Switch の捕捉（`an`）、OSS ログ（sudo で読む）、事象ログを `T11-timeline.txt` に時刻順に並べる。SAK の値は記録しない（`ip macsec show` の `key` は鍵識別子）。ゲストのカーネルは `macsec` モジュールのある版にそろえ、自動更新は止めておく（T08〜T10 の前に、端末 B で自動更新が macsec モジュールのないカーネルを入れていた）。
- `t12.sh` は、ケースごとに RADIUS と Switch を起動し直す（hostapd の認証失敗後の待ち時間 quietPeriod を持ち越さない）。NG のケースは端末 A を `attest_measurement=<登録外の値>`、`attest_fault=bad_nonce`、`attest_fault=no_response` の上書きで起動する。判定はすべてダミーアテステーション。
- `t13.sh` は、端末 A に `probe-connect.py` を `/var/tmp` に一時的に置き、各試行の接続操作の直前に起動する（EAPOL-Start、EAP-Success、MKPDU、MACsec、MACsec 経由の Echo 応答の単調時刻を JSON で出す。フレームの中身は記録しない）。端末の `段階=計測`、RADIUS の `attest-timing` 行、Switch のポート認可の事象（EAPOL-Start からの経過）と合わせて `$E/T13-<LABEL>.jsonl` に 1 行ずつ書く。ダミーの時間は実 TPM の処理時間ではない。
- 結果表の方式の行名は `EAPM`（既定 `EAP-TEAP`。baseline の配布物では `EAPM=EAP-TLS`）。
- 各スクリプトは `$E/results.md` に 1 行ずつ追記し、各役割のログ（`collect`）、`switch-observe.sh` の差分、パケット捕捉を `$E` に残す。
