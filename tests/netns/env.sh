# 名前空間の手動試験で、各ターミナルの最初に source する変数の定義（処理はしない）。
#   source <リポジトリ>/tests/netns/env.sh
# 使い方と試験手順は docs/testing/netns-test-procedure.md を参照。

# 名前空間の中でコマンドを実行する接頭辞。例: $NA ping ... は端末 A の中の ping
NA="ip netns exec rd-a"    # 端末 A
NB="ip netns exec rd-b"    # 端末 B
NS="ip netns exec rd-sw"   # Linux Switch
NR="ip netns exec rd-r"    # RADIUS

# アドレス（SEC = MACsec IF 経由の保護通信、PLAIN = アクセス NIC 直接の平文）
A_MAC=02:00:00:00:00:0a  B_MAC=02:00:00:00:00:0b
A_SEC=198.18.30.11       B_SEC=198.18.30.12
A_PLAIN=198.18.40.11     B_PLAIN=198.18.40.12
PAE_MAC=01:80:c2:00:00:03   # EAPOL・MKA の宛先（PAE グループアドレス）

# ファイルの場所
RD=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)   # リポジトリ
T=$RD/tests/netns                         # 名前空間試験の補助スクリプト
MF=$RD/tests/qemu4/macsec-frames.py       # MACsec フレームの解析・再送（既存）
SF=$RD/tests/send-frames.py               # 試験フレームの注入（既存）
OBS=/opt/rd-switch/tools/switch-observe.sh   # Switch の認可状態とカウンタ（配布物）
CONF=/etc/rd_lab                          # 設定ファイルと秘密
EV=/var/log/rd_lab/evidence               # 証跡の置き場所

export TZ=UTC   # ログ・捕捉・コマンドの時刻を UTC にそろえる
