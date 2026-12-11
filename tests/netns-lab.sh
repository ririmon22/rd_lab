#!/usr/bin/env bash
# ネットワーク名前空間と Linux Switch による T01〜T03 の予備確認（プロファイル
# B-L）。役割別の配布物（rd-radius、rd-switch、rd-supplicant）を展開した
# ディレクトリから実行ファイルと設定例を使う。実機の物理配線による試験の代わり
# にも、商用 Switch の結果（B-C）の代わりにもならない。
#
#   sudo [RD_DIST=<dir>] tests/netns-lab.sh [OUT_DIR]
#       RD_DIST: rd-radius/、rd-switch/、rd-supplicant/ を含むディレクトリ
#                （既定: build/dist。tar を別の場所に展開したものでもよい）
#       OUT_DIR の既定: logs/netns-<時刻>
#
# 各役割は、配布物の etc/*.conf.example を設定ファイルとし、NIC 名・アドレス・
# 秘密・ログの場所を KEY=VALUE で名前空間の値に上書きして起動する。
# OUT_DIR/secrets に試験用の秘密を新しく作り（最後に削除する）、4つの名前空間
# （rd-a、rd-b、rd-sw、rd-r）を作って終了時に削除する。rd-supplicant A/B の
# 端末メニューは、人がメニュー番号を入力するのと同じく FIFO を標準入力にして
# 操作する。OUT_DIR/results.md を書き出す。
set -euo pipefail
umask 077
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
DIST=$(cd -- "${RD_DIST:-$root/build/dist}" && pwd)
SUP=$DIST/rd-supplicant SW=$DIST/rd-switch RAD=$DIST/rd-radius
out=${1:-$root/logs/netns-$(date +%Y%m%dT%H%M%S)}
[[ $EUID -eq 0 ]] || { echo "run as root" >&2; exit 1; }
[[ ! -e $out ]] || { echo "exists: $out" >&2; exit 1; }
for c in ip nft tcpdump ping python3 bridge; do command -v "$c" >/dev/null || { echo "missing $c" >&2; exit 1; }; done
for b in rd-radius rd-switch rd-supplicant; do [[ -x $DIST/$b/bin/$b ]] || { echo "missing $DIST/$b/bin/$b (run make)" >&2; exit 1; }; done
install -d -m 0700 -- "$out"
out=$(cd -- "$out" && pwd)
SEC=$out/secrets
cd "$root"
modprobe macsec 2>/dev/null || true

PORT_A=lan-a PORT_B=lan-b LEASE=10
MAC_A=02:00:00:00:00:0a MAC_B=02:00:00:00:00:0b
PLAIN_A=198.18.40.11 PLAIN_B=198.18.40.12
MSEC_A=198.18.30.11 MSEC_B=198.18.30.12
NAS_ADDR=192.0.2.2 RADIUS_ADDR=192.0.2.1
results=$out/results.md
LOG_FILE=$out/netns-lab.log
fails=0 insufficient=0
captures=()
declare -A tfd tpid
rpid='' swpid=''

now() { local t=$EPOCHREALTIME; printf '%(%Y-%m-%dT%H:%M:%S)T.%s' "${t%.*}" "${t#*.}"; }
log() { local l; l="$(now) [$1] ${*:2}"; printf '%s\n' "$l"; printf '%s\n' "$l" >> "$LOG_FILE"; }
die() { log error "$*"; exit 1; }
wait_for() {
    local deadline=$(( SECONDS + $1 )); shift
    until "$@" >/dev/null 2>&1; do (( SECONDS < deadline )) || return 1; sleep 0.2; done
}
in_ns() { ip netns exec "$@"; }
# バックグラウンドの役割プロセスはシェル関数を通さず `ip netns exec` 自体で
# 起動する（exec される）。こうすると $! が役割プロセス自身の PID になる。

stop_pid() { # stop_pid PID: TERM を送り、最大 5 秒待ってから KILL
    local p=$1 i
    [[ -n $p ]] && kill -0 "$p" 2>/dev/null || return 0
    kill -TERM "$p" 2>/dev/null || true
    for ((i = 0; i < 50; i++)); do kill -0 "$p" 2>/dev/null || break; sleep 0.1; done
    kill -KILL "$p" 2>/dev/null || true
    wait "$p" 2>/dev/null || true
}
cleanup() {
    set +e
    local s
    for s in a b; do
        [[ -n ${tfd[$s]:-} ]] && { printf '0\n' >&"${tfd[$s]}"; eval "exec ${tfd[$s]}>&-"; } 2>/dev/null
    done
    sleep 1
    for s in a b; do stop_pid "${tpid[$s]:-}"; done
    stop_pid "$swpid"; stop_pid "$rpid"
    (( ${#captures[@]} )) && kill "${captures[@]}" 2>/dev/null
    sleep 0.5
    for ns in rd-a rd-b rd-sw rd-r; do ip netns del "$ns" 2>/dev/null; done
    return 0
}
trap cleanup EXIT
trap '' PIPE  # 端末が終了済みのメニュー FIFO への書き込みで自分が終了しないようにする

# record ID 確認 判定 観測事実
record() {
    case $3 in 不合格) fails=$((fails + 1)) ;; 観測不足) insufficient=$((insufficient + 1)) ;; esac
    printf '| %s | %s | %s | %s |\n' "$1" "$2" "$3" "$4" >> "$results"
    log "$1" "$2: $3 ($4)"
}
pass_if() { local id=$1 what=$2 fact=$3; shift 3; if "$@"; then record "$id" "$what" 合格 "$fact"; else record "$id" "$what" 不合格 "$fact"; fi; }

# ------------------------------------------------ 端末（FIFO 経由のメニュー）
console() { echo "$out/supplicant-$1.console"; }
start_term() { # start_term a|b: メニュー付きの rd-supplicant プロセスを起動する
    local s=$1 fd
    mkfifo -m 0600 "$out/$s.menu"
    ip netns exec "rd-$s" "$SUP/bin/rd-supplicant" "$SUP/etc/terminal-$s.conf.example" \
        access_if=access0 "bundle=$SEC/$s" "log_dir=$out" < "$out/$s.menu" > "$(console "$s")" 2>&1 &
    tpid[$s]=$!
    exec {fd}>"$out/$s.menu"
    tfd[$s]=$fd
    wait_for 10 grep -q 'embedded wpa_supplicant .* ready' "$(console "$s")" || die "supplicant $s did not start"
}
menu() { # menu a|b 番号 -> 入力前のコンソール行数を出力する
    local n; n=$(wc -l < "$(console "$1")")
    printf '%s\n' "$2" >&"${tfd[$1]}"
    log "menu-$1" "choice $2" >&2
    echo "$n"
}
since() { tail -n +"$(( $2 + 1 ))" "$(console "$1")"; }
seen_since() { since "$1" "$2" | grep -q -- "$3"; }
term_status() { # メニュー 2 で表示される状態ブロック
    local s=$1 n
    n=$(menu "$s" 2)
    wait_for 5 seen_since "$s" "$n" '^  macsec_if=' || return 1
    since "$s" "$n" | sed -n '/status: state=/,/^  macsec_if=/p' | sed 's/^.*status: state=/status: state=/'
}
term_state() { term_status "$1" | sed -n 's/^status: state=//p'; }
state_is() { [[ $(term_state "$1") == "$2" ]]; }
term_connect() { # メニュー 1。自端末の最終 EAP 成功で成功とする
    local n; n=$(menu "$1" 1)
    wait_for 35 seen_since "$1" "$n" 'final EAP success confirmed' && return 0
    return 1
}
term_disconnect() { local n; n=$(menu "$1" 3); wait_for 10 seen_since "$1" "$n" 'disconnect complete'; }
both_sa_ready() { state_is a sa-ready && state_is b sa-ready; }

# ------------------------------------------------ Switch 側
ctr() { in_ns rd-sw nft list counter bridge rd_lab "$1" | awk '/packets/ {print $2}'; }
reset_ctrs() { in_ns rd-sw nft reset counters table bridge rd_lab >/dev/null; }
auth_set() { in_ns rd-sw nft list set bridge rd_lab auth_ports | tr -d '\n\t' | grep -o 'elements = {[^}]*}' | sed 's/ expires [0-9a-z]*//g' || echo 'elements = { }'; }
port_open() { auth_set | grep -q "\"$1\""; }
port_closed() { ! port_open "$1"; }
only_open() { port_open "$1" && port_closed "$2"; }
both_open() { port_open "$PORT_A" && port_open "$PORT_B"; }
sw_events() { grep -o "port $1 [a-z]* (station [0-9a-f:]*) -> [a-z]*" "$out/switch.console" | tail -1; }
link_state() { in_ns rd-sw ip -br link show dev "$1" | awk '{print $2}'; }
probe() { in_ns "rd-$1" python3 -I "$root/tests/send-frames.py" access0 "$2" "$3" "$4"; }
ping_ok() { in_ns "rd-$1" ping -q -c 3 -i 0.2 -W 1 "${@:2}" >/dev/null 2>&1; }

probes_both() {
    probe a "$MAC_B" macsec 10; probe a "$MAC_B" plain 10
    probe b "$MAC_A" macsec 10; probe b "$MAC_A" plain 10
    ping_ok a -I access0 "$PLAIN_B" && ping_ab=reached || ping_ab=blocked
    ping_ok b -I access0 "$PLAIN_A" && ping_ba=reached || ping_ba=blocked
}
# check_block ID 送信元 宛先 種別: Switch 入力があり、何も転送されていないこと。
check_block() {
    local id=$1 src=$2 dst=$3 cls=$4 i o
    i=$(ctr "in_${src}_${cls}") o=$(ctr "out_${dst}_${cls}")
    local what="${src^^}→${dst^^} ${cls} の Switch 遮断" fact="Switch入力 ${i} / 転送出力 ${o}"
    if (( o > 0 )); then record "$id" "$what" 不合格 "$fact"
    elif (( i == 0 )); then record "$id" "$what" 観測不足 "$fact (入力を確認できない)"
    else record "$id" "$what" 合格 "$fact"; fi
}
capture() { # capture 名前 ポート 方向
    ip netns exec rd-sw tcpdump -Z root -U -n -i "$2" -Q "$3" -w "$out/$1.pcap" >/dev/null 2>&1 &
    captures+=("$!")
    sleep 0.5
}
stop_captures() {
    (( ${#captures[@]} )) || return 0
    kill -TERM "${captures[@]}" 2>/dev/null || true
    wait "${captures[@]}" 2>/dev/null || true
    captures=()
}
pcap_count() { tcpdump -n -r "$out/$1.pcap" "$2" 2>/dev/null | wc -l; }

# ---------------------------------------------------------------- 準備
"$root/scripts/pki.sh" init "$SEC" >/dev/null
for ns in rd-a rd-b rd-sw rd-r; do ip netns add "$ns"; in_ns "$ns" ip link set lo up; done
ip link add access0 netns rd-a address "$MAC_A" type veth peer name "$PORT_A" netns rd-sw
ip link add access0 netns rd-b address "$MAC_B" type veth peer name "$PORT_B" netns rd-sw
ip link add ctl-sw netns rd-sw type veth peer name ctl-r netns rd-r
in_ns rd-a ip addr add "$PLAIN_A/24" dev access0
in_ns rd-b ip addr add "$PLAIN_B/24" dev access0
in_ns rd-sw ip addr add "$NAS_ADDR/24" dev ctl-sw
in_ns rd-r ip addr add "$RADIUS_ADDR/24" dev ctl-r
for x in "rd-a access0" "rd-b access0" "rd-sw ctl-sw" "rd-r ctl-r"; do set -- $x; in_ns "$1" ip link set "$2" up; done

# RADIUS と Switch: 非対話。標準入力は閉じる。
# libdir、dictdir、raddb は指定せず、配布物の中の既定値を使う。
ip netns exec rd-r env FR_LIBRARY_PATH=/nonexistent "$RAD/bin/rd-radius" "$RAD/etc/radius.conf.example" \
    listen_if=ctl-r "listen_addr=$RADIUS_ADDR" "nas_addr=$NAS_ADDR" "bundle=$SEC/radius" \
    "run_dir=$out/run/radius" "log_dir=$out" \
    < /dev/null > "$out/radius.console" 2>&1 &
rpid=$!
wait_for 20 grep -q 'Ready to process requests' "$out/radius.console" || { cat "$out/radius.console"; die "RADIUS did not start"; }
ip netns exec rd-sw "$SW/bin/rd-switch" "$SW/etc/switch.conf.example" \
    "port_a=$PORT_A" "port_b=$PORT_B" radius_if=ctl-sw "nas_addr=$NAS_ADDR" "radius_addr=$RADIUS_ADDR" \
    "secret_file=$SEC/switch/radius.secret" "log_dir=$out" "lease=$LEASE" < /dev/null > "$out/switch.console" 2>&1 &
swpid=$!
wait_for 20 grep -q 'ready: embedded hostapd' "$out/switch.console" || { cat "$out/switch.console"; die "Switch did not start"; }
for p in "$PORT_A" "$PORT_B"; do
    wait_for 10 bash -c "ip netns exec rd-sw bridge link show dev $p | grep -q 'state forwarding'" || die "$p not forwarding"
done
log setup "rd-radius and rd-switch running; bridge ports forwarding"

{
    echo "# netns 予備確認（Linux Switch, B-L, C 実装）"
    echo
    echo "- 実施: $(date -Is)"
    echo "- 配布物: $(cat "$SUP/VERSION"); $(cat "$SW/VERSION"); $(cat "$RAD/VERSION")（$DIST）"
    echo "- 試験スクリプト: $(git -C "$root" describe --tags --always --dirty 2>/dev/null || cat "$root/.source-commit" 2>/dev/null || echo unknown)"
    echo "- OS/カーネル: $(. /etc/os-release; echo "$PRETTY_NAME") / $(uname -r)"
    echo "- 実行ファイル: $RAD/bin/rd-radius, $SW/bin/rd-switch, $SUP/bin/rd-supplicant"
    echo "- 組み込みOSS: $(grep -o 'FreeRADIUS Version [0-9.]*' "$out/radius.console" | head -1); $(grep -o 'embedded hostapd [^ ]*' "$out/switch.console" | head -1)"
    echo "- 注記: Linux Switch による予備確認。商用Switchの合格には転記しない。"
    echo
    echo "| ID | 確認 | 判定 | 観測事実 |"
    echo "| --- | --- | --- | --- |"
} > "$results"
record 共通 "RADIUS/Switch 非対話起動" 合格 "stdin=/dev/null, ready ログ確認 (radius.console, switch.console)"

# ---------------------------------------------------------------- T01
reset_ctrs
probes_both
pass_if T01 "両側未認可: 認可状態" "$(auth_set)" port_closed "$PORT_A"
for c in macsec plain; do check_block T01 a b "$c"; check_block T01 b a "$c"; done
pass_if T01 "両側未認可: 平文ping" "A→B $ping_ab, B→A $ping_ba" test "$ping_ab$ping_ba" = blockedblocked

start_term a
reset_ctrs
t0=$SECONDS
if term_connect a; then a_ok=1; else a_ok=0; fi
pass_if T01 "Aのみ認証（B未起動）: A最終EAP成功・待ち合わせなし" "$((SECONDS - t0))s, A=$(term_state a), B=プロセス未起動" test "$a_ok" = 1
wait_for 5 port_open "$PORT_A" || true
pass_if T01 "Aのみ認可: 変化はAポートだけ" "$(auth_set); $(sw_events "$PORT_A")" only_open "$PORT_A" "$PORT_B"
eapol_in=$(ctr in_a_eapol)
pass_if T01 "未認可ポートで認証EAPOLが利用可能" "lan-a 認証EAPOL入力 $eapol_in フレーム" test "$eapol_in" -gt 0
reset_ctrs
probes_both
sleep 2
for c in macsec plain; do check_block T01 a b "$c"; check_block T01 b a "$c"; done
pass_if T01 "Aのみ認可: 平文ping" "A→B $ping_ab, B→A $ping_ba" test "$ping_ab$ping_ba" = blockedblocked
record T01 "Aのみ認可: AのMKA（観測）" 記録 "lan-a MKA入力 $(ctr in_a_mka) / lan-b 出力 $(ctr out_b_mka); A=$(term_state a)"

term_disconnect a || true
wait_for 5 port_closed "$PORT_A" || true
start_term b
if term_connect b; then b_ok=1; else b_ok=0; fi
wait_for 5 port_open "$PORT_B" || true
pass_if T01 "Bのみ認可: 変化はBポートだけ" "B最終EAP成功=$b_ok; $(auth_set); A=$(term_state a)" only_open "$PORT_B" "$PORT_A"
reset_ctrs
probes_both
for c in macsec plain; do check_block T01 a b "$c"; check_block T01 b a "$c"; done
pass_if T01 "Bのみ認可: 平文ping" "A→B $ping_ab, B→A $ping_ba" test "$ping_ab$ping_ba" = blockedblocked

# ---------------------------------------------------------------- T02
term_connect a || true
wait_for 5 port_open "$PORT_A" || true
pass_if T02 "両ポート認可" "$(auth_set)" both_open
t0=$SECONDS
wait_for 60 both_sa_ready || true
log T02 "SA wait $((SECONDS - t0))s"
for s in a b; do
    term_status "$s" > "$out/t02-status-$s.txt" || true
    in_ns "rd-$s" ip macsec show > "$out/t02-kernel-macsec-$s.txt" 2>&1 || true
    f=$out/t02-status-$s.txt k=$out/t02-kernel-macsec-$s.txt
    pass_if T02 "${s^^} 送受信SA成立（端末状態）" "$(tr '\n' ' ' < "$f")" \
        bash -c "grep -qx 'status: state=sa-ready' '$f' && grep -q 'encrypt=on validate=strict' '$f' && ! grep -q 'tx_sa_on=0\|rx_sa_on=0' '$f'"
    pass_if T02 "${s^^} カーネルMACsec: 暗号化/strict検証" "$(grep -o 'cipher suite: [^,]*, using ICV length [0-9]*\|encrypt on\|validate strict\|replay protect on' "$k" | sort -u | tr '\n' ' ')" \
        bash -c "grep -q 'encrypt on' '$k' && grep -q 'validate strict' '$k'"
done

capture t02-out-lan-a "$PORT_A" out
capture t02-out-lan-b "$PORT_B" out
reset_ctrs
marker=deadbeefcafef00d1122334455667788
pass_if T02 "A→B MACsec IF 経由の試験データ" "ping $MSEC_B" ping_ok a -p "$marker" "$MSEC_B"
pass_if T02 "B→A MACsec IF 経由の試験データ" "ping $MSEC_A" ping_ok b -p "$marker" "$MSEC_A"
# 転送出力カウンタが許可された通信を数えることを確かめる。そうでなければ、
# 他の箇所の「転送出力 0」は何の根拠にもならない。
pass_if T02 "Switch観測点の有効性（認可時の転送出力計数）" "A→B 入力 MACsec $(ctr in_a_macsec) 出力 $(ctr out_b_macsec); B→A 入力 $(ctr in_b_macsec) 出力 $(ctr out_a_macsec)" \
    bash -c "(( $(ctr out_b_macsec) > 0 && $(ctr out_a_macsec) > 0 ))"
ping_ok a -I access0 "$PLAIN_B" && ping_ab=reached || ping_ab=blocked
ping_ok b -I access0 "$PLAIN_A" && ping_ba=reached || ping_ba=blocked
probe a "$MAC_B" plain 10; probe b "$MAC_A" plain 10
stop_captures
pass_if T02 "平文迂回（access0 直接）の不達" "A→B $ping_ab, B→A $ping_ba" test "$ping_ab$ping_ba" = blockedblocked
check_block T02 a b plain; check_block T02 b a plain
for p in a b; do
    f=t02-out-lan-$p
    m=$(pcap_count "$f" 'ether proto 0x88e5'); x=$(pcap_count "$f" 'not ether proto 0x88e5 and not ether proto 0x888e')
    k=$(LC_ALL=C grep -caF "$(printf '\xde\xad\xbe\xef\xca\xfe\xf0\x0d')" "$out/$f.pcap" || true)
    pass_if T02 "lan-$p 転送出力フレームの保護" "MACsec $m, MACsec/EAPOL以外 $x, 試験データ平文マーカー一致 $k 行 ($f.pcap)" \
        test "$m" -gt 0 -a "$x" -eq 0 -a "$k" -eq 0
done

# ---------------------------------------------------------------- T03
capture t03-in-lan-a "$PORT_A" in
capture t03-out-lan-a "$PORT_A" out
capture t03-out-lan-b "$PORT_B" out
record T03 "切断前の状態（観測）" 記録 "$(auth_set); A=$(term_state a) B=$(term_state b); link lan-a $(link_state "$PORT_A") lan-b $(link_state "$PORT_B")"
t_disc=$(now)
term_disconnect a || true
# (1) 端末A自身: 送信停止と SA 撤去を A 側で観測する。
term_status a > "$out/t03-status-a.txt" || true
in_ns rd-a ip -d link show type macsec > "$out/t03-kernel-macsec-a.txt" 2>&1 || true
pass_if T03 "端末A: 送信停止・SA撤去（端末側の観測）" "$(tr '\n' ' ' < "$out/t03-status-a.txt") kernel macsec links: $(grep -c macsec "$out/t03-kernel-macsec-a.txt" || true)" \
    bash -c "grep -qx 'status: state=disconnected' '$out/t03-status-a.txt' && grep -qx '  kay: stopped' '$out/t03-status-a.txt' && grep -qx '  macsec_if=none' '$out/t03-status-a.txt' && ! grep -q macsec '$out/t03-kernel-macsec-a.txt'"
# (2) Switch: A の認可が解除され、B は変わらないこと。
t0=$SECONDS
wait_for 10 port_closed "$PORT_A" || true
pass_if T03 "Switch: Aポートの認可解除" "切断 $t_disc から約 $((SECONDS - t0))s 以内; $(auth_set); $(sw_events "$PORT_A")" port_closed "$PORT_A"
pass_if T03 "Switch: Bポートの認可維持" "$(auth_set)" port_open "$PORT_B"
record T03 "物理リンク（観測）" 記録 "lan-a $(link_state "$PORT_A"), lan-b $(link_state "$PORT_B")"

# (3) 端末送信のみの窓: 注入しないときに Switch へ届くもの。
reset_ctrs
ping_ok b "$MSEC_A" && natural_ba=reached || natural_ba=blocked
sleep 3
ia=$(ctr in_a_macsec) ik=$(ctr in_a_mka)
pass_if T03 "端末Aの送信停止（Switch入力で観測）" "lan-a 入力 MACsec $ia MKA $ik（3s 窓）" test "$ia" -eq 0 -a "$ik" -eq 0
record T03 "端末送信のみの窓（観測）" 記録 "B→A 入力 MACsec $(ctr in_b_macsec) MKA $(ctr in_b_mka) / lan-a 転送出力 MACsec $(ctr out_a_macsec) MKA $(ctr out_a_mka); B macsec ping $natural_ba; B=$(term_state b)"
check_block T03 b a macsec
record T03 "A→B（端末送信のみの窓）" 記録 "端末Aは送信停止のため Switch入力なし。Switch遮断はこの窓では観測不足、下の注入で判定"

# (4) Switch の転送停止: アクセスポートで試験フレームを注入して確かめる。
reset_ctrs
# 配布物の観測スクリプト（実機の構成 B で使うもの）でも同じ窓を記録し、直接読んだカウンタと突き合わせる。
in_ns rd-sw sh "$SW/tools/switch-observe.sh" snap "$out/t03-observe.base" > /dev/null
# MKA は実際の宛先（PAE グループアドレス）へ送る（テスト仕様書の注入手順と同じ）。
probe a "$MAC_B" macsec 10; probe a 01:80:c2:00:00:03 mka 5; probe a "$MAC_B" plain 10
probe b "$MAC_A" macsec 10; probe b "$MAC_A" plain 10
ping_ok b "$MSEC_A" || true
ping_ok a -I access0 "$PLAIN_B" && ping_ab=reached || ping_ab=blocked
ping_ok b -I access0 "$PLAIN_A" && ping_ba=reached || ping_ba=blocked
sleep 3
in_ns rd-sw sh "$SW/tools/switch-observe.sh" diff "$out/t03-observe.base" > "$out/t03-switch-observe.txt"
obs() { awk -v p="$1" -v c="$2" -v col="$3" '$1 == p && $2 == c { print (col == "in" ? $3 : $4) }' "$out/t03-switch-observe.txt"; }
obs_fact="a/mka in $(obs a mka in) out $(obs a mka out), b/mka out $(obs b mka out), a/macsec in $(obs a macsec in), b/macsec out $(obs b macsec out), b/plain in $(obs b plain in), a/plain out $(obs a plain out)"
pass_if T03 "観測スクリプト（tools/switch-observe.sh）の差分とカウンタの一致" "$obs_fact" \
    test "$(obs a mka in)/$(obs b mka out)/$(obs a macsec in)/$(obs b macsec out)/$(obs b plain in)/$(obs a plain out)" = \
    "$(ctr in_a_mka)/$(ctr out_b_mka)/$(ctr in_a_macsec)/$(ctr out_b_macsec)/$(ctr in_b_plain)/$(ctr out_a_plain)"
for c in macsec plain; do check_block T03 a b "$c"; check_block T03 b a "$c"; done
check_block T03 a b mka
pass_if T03 "切断後の平文ping" "A→B $ping_ab, B→A $ping_ba" test "$ping_ab$ping_ba" = blockedblocked
record T03 "MKA 中継（観測）" 記録 "A→B 入力 $(ctr in_a_mka) 出力 $(ctr out_b_mka); B→A 入力 $(ctr in_b_mka) 出力 $(ctr out_a_mka)"
stop_captures
logoff=$(pcap_count t03-in-lan-a 'ether proto 0x888e and ether[15] = 2')
record T03 "EAPOL-Logoff（観測）" 記録 "lan-a 入力 Logoff $logoff フレーム (t03-in-lan-a.pcap)"

# 復帰: 認証 EAPOL による再認証（メニュー 1）。
t0=$SECONDS
term_connect a && a_ok=1 || a_ok=0
wait_for 5 port_open "$PORT_A" || true
wait_for 60 both_sa_ready || true
ping_ok a "$MSEC_B" && r_ab=reached || r_ab=blocked
ping_ok b "$MSEC_A" && r_ba=reached || r_ba=blocked
pass_if T03 "再認証からの復帰（メニュー1）" "A最終EAP成功=$a_ok, $(auth_set), A=$(term_state a) B=$(term_state b), MACsec ping A→B $r_ab B→A $r_ba, $((SECONDS - t0))s" \
    test "$a_ok$r_ab$r_ba" = 1reachedreached

# B でメニュー 4（再接続）: Logoff の後、新しい EAP-TLS と MKA。
t0=$SECONDS
n=$(menu b 4)
wait_for 35 seen_since b "$n" 'final EAP success confirmed' && b_ok=1 || b_ok=0
wait_for 60 both_sa_ready || true
ping_ok a "$MSEC_B" && r_ab=reached || r_ab=blocked
pass_if T03 "再接続（メニュー4, B）" "B: logoff $(since b "$n" | grep -c 'EAPOL-Logoff sent'), 最終EAP成功=$b_ok, B=$(term_state b), MACsec ping A→B $r_ab, $((SECONDS - t0))s" \
    test "$b_ok$r_ab" = 1reached

# ---------------------------------------------------------------- 追加確認
# Linux Switch の fail-closed: 後始末なしで rd-switch を強制終了し、ポートの
# リースが自然に切れることを確かめる。
kill -KILL "$swpid"; wait "$swpid" 2>/dev/null || true; swpid=''
t0=$SECONDS
wait_for $((LEASE + 5)) bash -c "! ip netns exec rd-sw nft list set bridge rd_lab auth_ports | grep -q lan-" || true
reset_ctrs
ping_ok a "$MSEC_B" && k_ab=reached || k_ab=blocked
pass_if 追加 "Linux Switch 異常終了時の閉鎖（リース ${LEASE}s）" "SIGKILL 後 約 $((SECONDS - t0))s で $(auth_set); MACsec ping A→B $k_ab, lan-b 転送出力 MACsec $(ctr out_b_macsec)" \
    test "$k_ab" = blocked

# 端末: メニュー 0（終了）。
for s in a b; do
    n=$(menu "$s" 0)
    wait_for 10 bash -c "! kill -0 ${tpid[$s]} 2>/dev/null" || true
    pass_if 共通 "端末${s^^} メニュー0で終了" "$(since "$s" "$n" | grep -o 'stop complete[^)]*\|quit\|exit' | tr '\n' ' ')" \
        bash -c "! kill -0 ${tpid[$s]} 2>/dev/null"
done

# ---------------------------------------------------------------- まとめ
trap - EXIT
cleanup
rm -f -- "$out"/*.menu  # FIFO は証跡ではなく、grep がそこで止まるため消す
evidence=()
while IFS= read -r -d '' f; do evidence+=("$f"); done < <(find "$out" -mindepth 1 -maxdepth 1 ! -name secrets -print0)
if "$root/tests/check-secrets.sh" "$SEC" "${evidence[@]}" >> "$results.secrets" 2>&1; then
    record 共通 "ログ・捕捉への秘密混入なし" 合格 "$(tail -1 "$results.secrets")"
else
    record 共通 "ログ・捕捉への秘密混入なし" 不合格 "$(cat "$results.secrets")"
fi
rm -f -- "$results.secrets"
# 試験用の秘密はこの実行のためだけに作ったもの。
rm -rf -- "$SEC"
for id in T01 T02 T03; do
    if grep -q "^| $id | .* | 不合格 |" "$results"; then v=不合格
    elif grep -q "^| $id | .* | 観測不足 |" "$results"; then v="合格（一部観測不足を含む）"
    else v=合格; fi
    printf '\n- %s: %s（Linux Switch 予備確認）' "$id" "$v" >> "$results"
done
echo >> "$results"
log summary "fail=$fails insufficient=$insufficient; results: $results"
(( fails == 0 ))
