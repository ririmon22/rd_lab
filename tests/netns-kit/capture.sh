#!/usr/bin/env bash
# 証跡DIRごとに tcpdump を起動/停止する。別の試験の捕捉は停止しない。
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
[[ $EUID == 0 && -f /run/rd-lab-manual-owner/path && $(cat /run/rd-lab-manual-owner/path) == "$LAB" ]] || { echo "setup を先に実行" >&2; exit 1; }
act=${1:?start/stop}; id=${2:?TC-ID}; shift 2
bash "$KIT/lab.sh" begin "$id" >/dev/null
e=$EV/$id
# starttime と実行ファイルを照合して、PID 再利用時の誤停止を避ける。
token() { awk '{print $22}' "/proc/$1/stat" 2>/dev/null; }
active() { [[ $(token "$1" || :) == "$2" && $(cat "/proc/$1/comm" 2>/dev/null || :) == tcpdump ]]; }
start() {
    local ns=$1 nic=$2 name=$3; shift 3
    case $ns in rd-a|rd-b|rd-sw|rd-r) ;; *) echo "不正な名前空間" >&2; return 1;; esac
    [[ $name =~ ^[a-zA-Z0-9_.-]+\.pcap$ && ! -e $e/$name && ! -e $e/$name.pid ]] || { echo "既存/不正な名前: $name" >&2; return 1; }
    local pid i
    printf '+ '; printf '%q ' ip netns exec "$ns" tcpdump -Z root -U -n -i "$nic" -w "$e/$name" "$@"; echo
    nohup ip netns exec "$ns" tcpdump -Z root -U -n -i "$nic" -w "$e/$name" "$@" > "$e/$name.capture.log" 2>&1 </dev/null &
    pid=$!
    for ((i=0;i<50;i++)); do
        if grep -q 'listening on' "$e/$name.capture.log" && kill -0 "$pid" 2>/dev/null; then
            printf '%s %s\n' "$pid" "$(token "$pid")" > "$e/$name.pid"
            return
        fi
        kill -0 "$pid" 2>/dev/null || break
        sleep .1
    done
    kill -INT "$pid" 2>/dev/null || :
    cat "$e/$name.capture.log" >&2; return 1
}
case $act in
    start)
        if (($#)); then start "$@"; else
            start rd-sw lan-a lan-a.pcap
            start rd-sw lan-b lan-b.pcap
            start rd-sw ctl-sw radius.pcap udp port 1812
        fi ;;
    stop)
        sleep 2
        shopt -s nullglob
        files=("$e"/*.pcap.pid)
        for f in "${files[@]}"; do
            read -r pid stamp < "$f"
            if active "$pid" "$stamp"; then kill -INT "$pid"; fi
        done
        for f in "${files[@]}"; do
            read -r pid stamp < "$f"
            for ((i=0;i<50;i++)); do active "$pid" "$stamp" || break; sleep .1; done
            if active "$pid" "$stamp"; then echo "未停止: $pid" >&2; exit 1; fi
            rm -- "$f"; cat "${f%.pid}.capture.log"
        done
        if [[ -n ${SUDO_UID:-} ]]; then chown -R "$SUDO_UID:$SUDO_GID" "$e"; fi ;;
    *) echo "start/stop TC-ID [rd-sw lan-a NAME.pcap FILTER...]" >&2; exit 2 ;;
esac
