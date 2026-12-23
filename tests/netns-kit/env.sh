# 作業ディレクトリから source scripts/env.sh。証跡DIRに移動しても絶対パスは維持する。
KIT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
LAB=$(cd -- "$KIT/.." && pwd)
export RD_LAB_ROOT="$LAB"
export TZ=UTC
RD=$KIT/helpers
T=$RD/tests/netns
MF=$T/macsec-frames.py SF=$RD/tests/send-frames.py OBS=$RD/tests/switch-observe.sh
CONF=$LAB/config LOG=$LAB/logs RUN=$LAB/run EV=$LAB/evidence
NA="ip netns exec rd-a" NB="ip netns exec rd-b" NS="ip netns exec rd-sw" NR="ip netns exec rd-r"
A_MAC=02:00:00:00:00:0a B_MAC=02:00:00:00:00:0b PAE_MAC=01:80:c2:00:00:03
A_SEC=198.18.30.11 B_SEC=198.18.30.12 A_PLAIN=198.18.40.11 B_PLAIN=198.18.40.12
lab() { bash "$KIT/lab.sh" "$@"; }
# T5/T6 は同じ ID を指定。既存ディレクトリは削除・初期化しない。
case_begin() { I=$1; E=$EV/$I; lab begin "$I" && cd -- "$E"; }
