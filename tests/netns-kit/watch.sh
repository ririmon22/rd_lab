#!/usr/bin/env bash
# 障害観測の共通セット（手順書3.13）。観測だけ行い、障害の注入・解除は別シェルで手動。
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
id=${1:?TC-ID}; x=${2:?条件名}; seconds=${3:?秒数}
[[ $x =~ ^[a-zA-Z0-9_-]+$ && $seconds =~ ^[1-9][0-9]*$ ]] || exit 2
lab begin "$id"
cd "$EV/$id"
# capture.sh はこの ID の管理対象をまとめて止めるため、並行する管理型捕捉は禁止。
shopt -s nullglob
active=(*.pcap.pid)
(("${#active[@]}" == 0)) || { echo "先に同じIDの捕捉を停止してください" >&2; exit 1; }
pids=()
cleanup() {
    local p
    for p in "${pids[@]}"; do kill -INT "$p" 2>/dev/null || :; done
    for p in "${pids[@]}"; do wait "$p" 2>/dev/null || :; done
    bash "$KIT/capture.sh" stop "$id"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
bash "$KIT/capture.sh" start "$id" rd-sw lan-a "$x-lan-a.pcap"
bash "$KIT/capture.sh" start "$id" rd-sw lan-b "$x-lan-b.pcap"
bash "$KIT/capture.sh" start "$id" rd-sw ctl-sw "$x-radius.pcap"
printf '+ %s\n' "$NA ping -D -n -i 0.1 -w $seconds -I macsec0 $B_SEC" "$NB ping -D -n -i 0.1 -w $seconds -I macsec0 $A_SEC"
$NA ping -D -n -i 0.1 -w "$seconds" -I macsec0 "$B_SEC" > "$x-ab.txt" 2>&1 & pids+=("$!")
$NB ping -D -n -i 0.1 -w "$seconds" -I macsec0 "$A_SEC" > "$x-ba.txt" 2>&1 & pids+=("$!")
echo "観測開始: $x / $seconds 秒（3秒以上待ってから障害を入れる）"
printf '+ python3 %s/state_watch.py %s --csv %s-watch.csv --counters %s-counters.csv\n' "$T" "$seconds" "$x" "$x"
python3 "$T/state_watch.py" "$seconds" --csv "$x-watch.csv" --counters "$x-counters.csv" | tee "$x-watch.txt"
