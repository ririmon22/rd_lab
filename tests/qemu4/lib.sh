# rd_lab QEMU 4 台試験の共通関数（ホスト側で source する）。
# 試験機の状態（ディスク、ssh 鍵と接続スクリプト、配布物、秘密）を置くディレクトリ。
G=${RD_VM_DIR:-$HOME/.local/share/rd-lab-vm/guests}
Q=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)   # このスクリプト群のディレクトリ
: "${E:?set E (evidence dir)}"
mkdir -p "$E"
on() { local g=$1; shift; "$G/ssh-$g" "$@"; }
ts() { date -u +%H:%M:%S; }
log() { printf '%s %s\n' "$(ts)" "$*" | tee -a "$E/harness.log" >&2; }
wait_for() { local t=$1; shift; local i; for ((i = 0; i < t * 5; i++)); do "$@" && return 0; sleep 0.2; done; return 1; }
MAC_A=52:54:00:a0:00:01 MAC_B=52:54:00:b0:00:01
SUP=/opt/rd-supplicant/bin/rd-supplicant
OBS="sudo /opt/rd-switch/tools/switch-observe.sh"

# ---- 端末（メニューは /var/tmp/menu.in から読む）
sup_stop() { on "$1" 'sudo pkill -x rd-supplicant; sudo pkill -f "tail -n0 -f /var/tmp/menu.i[n]"; for i in $(seq 50); do pgrep -x rd-supplicant >/dev/null || exit 0; sleep 0.2; done; sudo pkill -9 -x rd-supplicant' ; true; }
sup_start() { # a|b [KEY=VALUE...]   環境変数 BIN で実行ファイルを変える
  local t=$1; shift; local bin=${BIN:-$SUP}
  sup_stop "$t"
  on "$t" "sudo rm -f /var/tmp/console.log; : > /var/tmp/menu.in; sudo setsid sh -c 'tail -n0 -f /var/tmp/menu.in | $bin /etc/rd_lab/rd-supplicant.conf $* > /var/tmp/console.log 2>&1' </dev/null >/dev/null 2>&1 &"
  wait_for 15 on "$t" "grep -q 'embedded wpa_supplicant .* ready' /var/tmp/console.log 2>/dev/null" || { log "supplicant $t did not start"; on "$t" 'cat /var/tmp/console.log'; return 1; }
  log "supplicant $t started ($bin $*)"
}
lines() { on "$1" 'wc -l < /var/tmp/console.log'; }
menu() { local n; n=$(lines "$1"); on "$1" "echo $2 >> /var/tmp/menu.in"; log "menu $1 <- $2"; echo "$n"; }
since() { on "$1" "tail -n +$(( $2 + 1 )) /var/tmp/console.log"; }
seen_since() { since "$1" "$2" | grep -q -- "$3"; }
status() { local n; n=$(menu "$1" 2); wait_for 5 seen_since "$1" "$n" '^  macsec_if=' || return 1; since "$1" "$n" | sed -n '/status: state=/,/^  macsec_if=/p' | sed 's/^.*status: state=/status: state=/'; }
state() { status "$1" | sed -n 's/^status: state=//p'; }
connect() { local n; n=$(menu "$1" 1); wait_for 35 seen_since "$1" "$n" 'final EAP success confirmed'; }
disconnect() { local n; n=$(menu "$1" 3); wait_for 10 seen_since "$1" "$n" 'disconnect complete'; }
both_sa() { [[ $(state a) == sa-ready && $(state b) == sa-ready ]]; }
events() { on "$1" "grep -h '事象' /var/tmp/console.log"; }   # 端末の事象ログ

# ---- Switch
sw_start() { on sw "sudo pkill -x rd-switch; sleep 1; sudo rm -f /var/tmp/switch.console; sudo setsid sh -c '/opt/rd-switch/bin/rd-switch /etc/rd_lab/rd-switch.conf > /var/tmp/switch.console 2>&1' </dev/null >/dev/null 2>&1 &"; wait_for 20 on sw "grep -q 'ready: embedded hostapd' /var/tmp/switch.console"; }
auth_set() { on sw "$OBS show" | sed -n 's/.*auth_ports: //p'; }
port_open() { auth_set | grep -q "\"$1\""; }
port_closed() { ! port_open "$1"; }
snap() { on sw "$OBS snap /var/tmp/snap-$1" >/dev/null; }
sdiff() { on sw "$OBS diff /var/tmp/snap-$1"; }
cnt() { awk -v p="$2" -v c="$3" -v col="$4" '$1 == p && $2 == c { print (col == "in" ? $3 : $4) }' "$1"; }
PA=ens4 PB=ens5

# ---- RADIUS
r_start() { on r "sudo pkill -x rd-radius; sleep 1; sudo rm -f /var/tmp/radius.console; sudo setsid sh -c '/opt/rd-radius/bin/rd-radius /etc/rd_lab/rd-radius.conf > /var/tmp/radius.console 2>&1' </dev/null >/dev/null 2>&1 &"; wait_for 30 on r "grep -q 'Ready to process requests' /var/tmp/radius.console"; }
r_stop() { on r 'sudo pkill -INT -x rd-radius; for i in $(seq 50); do pgrep -x rd-radius >/dev/null || exit 0; sleep 0.2; done; exit 1'; }
decisions() { on r 'sudo cat /run/rd_lab/radius/decisions.log 2>/dev/null'; }

# ---- 試験フレーム・疎通
probe() { on "$1" "sudo python3 -I /opt/rd-supplicant/tools/send-frames.py ens4 $2 $3 ${4:-10}" >/dev/null; }
ping_plain() { on "$1" "ping -q -c 3 -i 0.3 -W 1 -I ens4 $2" >/dev/null 2>&1; }
macsec_if() { on "$1" "ip -br link show type macsec | awk '{print \$1}' | cut -d@ -f1 | head -1"; }
ping_macsec() { local i; i=$(macsec_if "$1"); [ -n "$i" ] && on "$1" "ping -q -c ${3:-3} -i 0.3 -W 1 ${4:-} -I $i $2" >/dev/null 2>&1; }

# ---- 結果表
R="$E/results.md"
row() { printf '| %s | %s | %s | %s | %s |\n' "$1" "$2" "$3" "$4" "$5" >> "$R"; }

# ---- 捕捉（pkill のパターンは自分の ssh コマンド行に一致しないよう [p] にする）
cap_start() { # guest if in|out name
  on "$1" "sudo pkill -f 'tcpdum[p].*/$4.pcap'; sudo rm -f /var/tmp/$4.pcap"
  on "$1" "sudo setsid tcpdump -U -n -i $2 -Q $3 -w /var/tmp/$4.pcap </dev/null >/dev/null 2>&1 &"
  wait_for 5 on "$1" "test -s /var/tmp/$4.pcap" || log "capture $4 on $1 did not start"; }
cap_stop() { on "$1" "sudo pkill -INT -f 'tcpdum[p].*/$2.pcap'; sleep 1"; on "$1" "cat /var/tmp/$2.pcap" > "$E/$2.pcap"; }

# ---- 証跡の回収（PFX は保存名の接頭辞）
collect() { local p=$1
  on a 'cat /var/tmp/console.log' > "$E/$p-a-console.log" 2>/dev/null
  on b 'cat /var/tmp/console.log' > "$E/$p-b-console.log" 2>/dev/null
  on sw 'cat /var/tmp/switch.console' > "$E/$p-switch.console" 2>/dev/null
  on r 'cat /var/tmp/radius.console' > "$E/$p-radius.console" 2>/dev/null
  on r 'sudo cat /run/rd_lab/radius/decisions.log' > "$E/$p-decisions.log" 2>/dev/null; true; }

# ---- 判定の補助
judge() { # diff-file from to class -> "判定|観測"
  local f=$1 fr=$2 to=$3 c=$4 i o
  i=$(cnt "$f" "$fr" "$c" in); o=$(cnt "$f" "$to" "$c" out)
  if [ "$o" -gt 0 ]; then echo "不合格|$fr→$to $c in=$i out=$o"
  elif [ "$i" -gt 0 ]; then echo "合格|$fr→$to $c in=$i out=$o"
  else echo "観測不足|$fr→$to $c in=$i out=$o"; fi
}
worst() { local w=合格 x; for x; do case $x in 不合格) w=不合格 ;; 観測不足) [ $w = 合格 ] && w=観測不足 ;; esac; done; echo $w; }
# block ID "fr to class"...  試験フレームを注入して Switch 遮断を判定する。
# 結果は BJ（判定）、BO（観測）、BF（差分ファイル名）に入る。
block() {
  local id=$1; shift; local d fr to c mac r js=()
  BF="$id-switch-diff.txt"; BO=""
  snap "$id"
  for d in "$@"; do read -r fr to c <<<"$d"; mac=$MAC_B; [ "$fr" = b ] && mac=$MAC_A; [ "$c" = mka ] && mac=01:80:c2:00:00:03; probe "$fr" "$mac" "$c"; done
  sleep 1; sdiff "$id" > "$E/$BF"
  for d in "$@"; do read -r fr to c <<<"$d"; r=$(judge "$E/$BF" "$fr" "$to" "$c"); js+=("${r%%|*}"); BO+="${r#*|}; "; done
  BJ=$(worst "${js[@]}")
}
evline() { # guest pattern -> 最後の一致の「結果=… 理由=…」
  on "$1" "grep -h '事象' /var/tmp/console.log" | grep -- "$2" | tail -1 | sed 's/^.*事象 //'; }
pcap_count() { tcpdump -n -r "$1" "$2" 2>/dev/null | wc -l; }
ever_open_watch() { # port seconds -> 期間中に一度でも開いたら 1
  local p=$1 s=$2 i; for ((i = 0; i < s; i++)); do port_open "$p" && { echo 1; return; }; sleep 1; done; echo 0; }
