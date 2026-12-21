#!/usr/bin/env bash
# ネットワーク名前空間で、スイッチ終端の MACsec/MKA を確かめる（予備確認、プロファイル
# B-L）。役割別の配布物（rd-radius、rd-switch、rd-supplicant）の実行ファイルと設定例を
# 使う。実機の物理配線による試験や、商用 Switch の試験の代わりにはならない。
#
#   sudo [RD_DIST=<dir>] tests/netns-lab.sh [OUT_DIR]
#   sudo [RD_DIST=<dir>] tests/netns-lab.sh --group basic|attack|fault OUT_DIR
#       RD_DIST: rd-radius/、rd-switch/、rd-supplicant/ を含むディレクトリ
#                （既定: build/dist。tar を別の場所に展開したものでもよい）
#       OUT_DIR の既定: logs/netns-<時刻>
#
# 確認は互いに依存しない 3 つの組に分かれ、--group なしではすべてを同時に実行する。
# 各組は専用の名前空間（rd-<組>-a、-b、-sw、-r）と秘密を作り、終了時に削除する。
#   basic   ST-01〜ST-10  認証、MKA、SA、仮想 NIC、疎通、暗号化、遮断、平文の迂回、切断
#   attack  ST-12、ST-13  SAK 更新の独立、不正・改変・再送、CAK 不一致
#   fault   ST-11、ST-14、ST-15  リンク断、端末の異常終了、Switch の異常終了と再起動
# ST-01〜ST-15 は docs/switch-terminated-macsec-instructions.md 5 章の番号に対応する。
#
# rd-supplicant の端末メニューは、人が番号を入力するのと同じく FIFO を標準入力にして操作
# する。判定と観測事実を OUT_DIR/results.md に書き出す。
set -euo pipefail
umask 077
export PYTHONDONTWRITEBYTECODE=1
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
DIST=$(cd -- "${RD_DIST:-$root/build/dist}" && pwd)
SUP=$DIST/rd-supplicant SW=$DIST/rd-switch RAD=$DIST/rd-radius
GROUPS_ALL=(basic attack fault)
group=''
if [[ ${1:-} == --group ]]; then group=${2:?group}; shift 2; [[ " ${GROUPS_ALL[*]} " == *" $group "* ]] || { echo "unknown group: $group" >&2; exit 2; }; fi
out=${1:-$root/logs/netns-$(date +%Y%m%dT%H%M%S)}
[[ $EUID -eq 0 ]] || { echo "run as root" >&2; exit 1; }
[[ ! -e $out ]] || { echo "exists: $out" >&2; exit 1; }
for c in ip nft tcpdump ping python3 bridge; do command -v "$c" >/dev/null || { echo "missing $c" >&2; exit 1; }; done
for b in rd-radius rd-switch rd-supplicant; do [[ -x $DIST/$b/bin/$b ]] || { echo "missing $DIST/$b/bin/$b (run make)" >&2; exit 1; }; done
install -d -m 0700 -- "$out"
out=$(cd -- "$out" && pwd)
modprobe macsec 2>/dev/null || true

# ------------------------------------------------ 全体: 3 つの組を同時に実行してまとめる
if [[ -z $group ]]; then
    pids=() status=0
    for g in "${GROUPS_ALL[@]}"; do
        "$root/tests/netns-lab.sh" --group "$g" "$out/$g" > "$out/$g.console" 2>&1 &
        pids+=("$!")
    done
    for p in "${pids[@]}"; do wait "$p" || status=1; done
    {
        echo "# netns 予備確認（スイッチ終端 MACsec/MKA、Linux Switch）"
        echo
        echo "- 実施: $(date -Is)"
        echo "- 配布物: $(cat "$SUP/VERSION"); $(cat "$SW/VERSION"); $(cat "$RAD/VERSION")（$DIST）"
        echo "- 試験スクリプト: $(git -C "$root" describe --tags --always --dirty 2>/dev/null || cat "$root/.source-commit" 2>/dev/null || echo unknown)"
        echo "- OS/カーネル: $(. /etc/os-release; echo "$PRETTY_NAME") / $(uname -r)"
        echo "- 組み込みOSS: $(grep -ho 'FreeRADIUS Version [0-9.]*' "$out"/basic/radius.console | head -1); $(grep -ho 'embedded hostapd [^ ]*' "$out"/basic/switch.console | head -1)"
        echo "- 注記: 名前空間と veth による予備確認。実機・商用 Switch の合格には転記しない。"
        echo
        echo "| ID | 確認 | 判定 | 観測事実 |"
        echo "| --- | --- | --- | --- |"
        for g in "${GROUPS_ALL[@]}"; do cat "$out/$g/results.md" 2>/dev/null; done | sort -s -t'|' -k2,2
        echo
        for n in $(seq -w 1 15); do
            rows=$(cat "$out"/*/results.md 2>/dev/null | grep "^| ST-$n |" || true)
            if [[ -z $rows ]]; then v=未実施
            elif grep -q '| 不合格 |' <<< "$rows"; then v=不合格
            elif grep -q '| 観測不足 |' <<< "$rows"; then v=観測不足
            else v=合格; fi
            echo "- ST-$n: $v"
        done
    } > "$out/results.md"
    for g in "${GROUPS_ALL[@]}"; do grep -q '^終了: ' "$out/$g/done" 2>/dev/null || { echo "- 組 $g は最後まで実行できていない（$g.console を参照）" >> "$out/results.md"; status=1; }; done
    cat "$out/results.md"
    exit "$status"
fi

# ------------------------------------------------ 1 つの組
SEC=$out/secrets
cd "$root"
PORT_A=lan-a PORT_B=lan-b LEASE=10
MAC_A=02:00:00:00:00:0a MAC_B=02:00:00:00:00:0b
PLAIN_A=198.18.40.11 PLAIN_B=198.18.40.12
MSEC_A=198.18.30.11 MSEC_B=198.18.30.12
NAS_ADDR=192.0.2.2 RADIUS_ADDR=192.0.2.1
NS=rd-$group
FRAMES=$root/tests/qemu4/macsec-frames.py INJECT=$root/tests/netns/inject.py
MARK=deadbeefcafef00d1122334455667788
MARK_BYTES=$(printf '\xde\xad\xbe\xef\xca\xfe\xf0\x0d')
results=$out/results.md
LOG_FILE=$out/netns-lab.log
fails=0 insufficient=0
captures=()
declare -A tfd tpid
rpid='' swpid=''
: > "$results"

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
    for s in a b sw r; do ip netns del "$NS-$s" 2>/dev/null; done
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
start_term() { # start_term a|b [バンドル]: メニュー付きの rd-supplicant を起動する
    local s=$1 fd
    rm -f -- "$out/$s.menu"
    mkfifo -m 0600 "$out/$s.menu"
    [[ -e $(console "$s") ]] && mv -- "$(console "$s")" "$(console "$s").$SECONDS"
    ip netns exec "$NS-$s" "$SUP/bin/rd-supplicant" "$SUP/etc/terminal-$s.conf.example" \
        access_if=access0 "bundle=${2:-$SEC/$s}" "log_dir=$out" < "$out/$s.menu" > "$(console "$s")" 2>&1 &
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
seen_since() { since "$1" "$2" | grep -- "$3"; }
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
    wait_for 35 seen_since "$1" "$n" 'final EAP success confirmed'
}
term_disconnect() { local n; n=$(menu "$1" 3); wait_for 10 seen_since "$1" "$n" 'disconnect complete'; }
term_quit() { menu "$1" 0 >/dev/null; wait_for 10 dead "${tpid[$1]}"; }
dead() { ! kill -0 "$1" 2>/dev/null; }

# ------------------------------------------------ Switch 側
start_switch() { # start_switch 端末出力のファイル
    ip netns exec "$NS-sw" "$SW/bin/rd-switch" "$SW/etc/switch.conf.example" \
        "port_a=$PORT_A" "port_b=$PORT_B" radius_if=ctl-sw "nas_addr=$NAS_ADDR" "radius_addr=$RADIUS_ADDR" \
        "secret_file=$SEC/switch/radius.secret" "mka_bundle=$SEC/switch" "log_dir=$out" "lease=$LEASE" \
        < /dev/null > "$1" 2>&1 &
    swpid=$!
    wait_for 20 grep -q 'ready: embedded hostapd' "$1" || { cat "$1"; die "Switch did not start"; }
}
sw() { in_ns "$NS-sw" "$@"; }
ctr() { # ctr in_a_plain | in_a_data ...: カウンタのパケット数
    local family=netdev; [[ $1 == *_data ]] && family=bridge
    sw nft list counter "$family" rd_lab "$1" | awk '/packets/ {print $2}'
}
reset_ctrs() { sw nft reset counters table netdev rd_lab >/dev/null; sw nft reset counters table bridge rd_lab >/dev/null; }
forward_set() { sw nft list set bridge rd_lab forward_ports | tr -d '\n\t' | grep -o 'elements = {[^}]*}' | sed 's/ expires [0-9a-z]*//g' || echo 'elements = { }'; }
port_open() { forward_set | grep -q "\"macsec-$1\""; }
port_closed() { ! port_open "$1"; }
both_open() { port_open a && port_open b; }
both_closed() { port_closed a && port_closed b; }
only_open() { port_open "$1" && port_closed "$2"; }
probe() { in_ns "$NS-$1" python3 -I "$root/tests/send-frames.py" access0 "$2" "$3" "$4"; }
inject() { in_ns "$NS-$1" python3 -I "$INJECT" access0 "${@:2}" >> "$out/inject.log"; }
ping_ok() { in_ns "$NS-$1" ping -q -c 3 -i 0.2 -W 1 "${@:2}" >/dev/null 2>&1; }
reach() { if ping_ok "$@"; then echo 届いた; else echo 届かない; fi; }
macsec_ping_both() { ping_ok a "$MSEC_B" && ping_ok b "$MSEC_A"; }
# 転送の許可から双方向の疎通までの時間を測る。結果は recovered_s（秒）、20 秒以内に通らなければ「なし」
wait_traffic() {
    local start=$EPOCHREALTIME
    if wait_for 20 macsec_ping_both; then recovered_s=$(awk "BEGIN {printf \"%.1f\", $EPOCHREALTIME - $start}"); else recovered_s=なし; fi
}
key_id() { sw ip macsec show "macsec-$1" | awk '/TXSC:/ {an=$NF} $1 == an":" {print $NF; exit}'; }
tx_an() { sw ip macsec show "macsec-$1" | awk '/TXSC:/ {print $NF}'; }
sa_active() { [[ $(sw ip macsec show "macsec-$1" | awk '/TXSC:/ {s="t"} /RXSC:/ {s="r"} /state on/ {c[s]++} END {print (c["t"]>0) (c["r"]>0)}') == 11 ]]; }
key_id_changed() { [[ $(key_id "$1") != "$2" && -n $(key_id "$1") ]]; }
switch_log_since() { tail -n +"$(( $1 + 1 ))" "$swlog"; }
switch_logged() { switch_log_since "$1" | grep -- "$2"; }

capture() { # capture 名前 名前空間 IF 方向
    ip netns exec "$NS-$2" tcpdump --immediate-mode -Z root -U -n -i "$3" -Q "$4" -w "$out/$1.pcap" >/dev/null 2>&1 &
    captures+=("$!")
    sleep 0.4
}
stop_captures() {
    (( ${#captures[@]} )) || return 0
    sleep 0.3
    kill -TERM "${captures[@]}" 2>/dev/null || true
    wait "${captures[@]}" 2>/dev/null || true
    captures=()
}
pcap_count() { tcpdump -n -r "$out/$1.pcap" "${2:-}" 2>/dev/null | wc -l; }
mark_count() { LC_ALL=C grep -oaF "${2:-$MARK_BYTES}" "$out/$1.pcap" | wc -l || true; }

# 両方向に、平文・偽 MACsec・偽 MKA を物理 NIC へ入れ、どちらの端末にも何も届かないことを
# 受信側の捕捉で確かめる。転送を許している間は、正規の通信を暗号化したフレームが対向の MAC の
# まま届くので、MACsec を数えない（偽 MACsec は目印で調べる）。
# blocked_both ID 名前 条件の説明 [許可中]
blocked_both() {
    local id=$1 name=$2 what=$3 only=${4:+and not ether proto 0x88e5} s peer in_all=1 leaks=0 fact='' n pa pb
    capture "$name-rx-a" a access0 in; capture "$name-rx-b" b access0 in
    reset_ctrs
    probe a "$MAC_B" macsec 5; probe a 01:80:c2:00:00:03 mka 5; probe a "$MAC_B" plain 5
    probe b "$MAC_A" macsec 5; probe b 01:80:c2:00:00:03 mka 5; probe b "$MAC_A" plain 5
    pa=$(reach a -I access0 "$PLAIN_B"); pb=$(reach b -I access0 "$PLAIN_A")
    stop_captures
    for s in a b; do
        peer=$([[ $s == a ]] && echo b || echo a)
        for c in macsec mka plain; do n=$(ctr "in_${s}_$c"); fact+="${s^^} $c 入力 $n, "; (( n > 0 )) || in_all=0; done
        n=$(mark_count "$name-rx-$peer" RDLAB-PROBE); leaks=$((leaks + n)); fact+="${peer^^} で受信 $n; "
        n=$(tcpdump -n -r "$out/$name-rx-$peer.pcap" "ether src $([[ $s == a ]] && echo $MAC_A || echo $MAC_B) $only" 2>/dev/null | wc -l)
        leaks=$((leaks + n)); fact+="対向の MAC からの${only:+暗号化されていない}フレーム $n; "
    done
    fact+="平文ping A→B $pa B→A $pb; 転送出力 A $(ctr out_a_data) B $(ctr out_b_data)"
    if (( leaks > 0 )) || [[ $pa$pb != 届かない届かない ]]; then record "$id" "$what" 不合格 "$fact"
    elif (( ! in_all )); then record "$id" "$what" 観測不足 "$fact（入力を確認できない）"
    else record "$id" "$what" 合格 "$fact"; fi
}

# ------------------------------------------------ 準備
"$root/scripts/pki.sh" init "$SEC" >/dev/null
for s in a b sw r; do ip netns add "$NS-$s"; in_ns "$NS-$s" ip link set lo up; done
ip link add access0 netns "$NS-a" address "$MAC_A" type veth peer name "$PORT_A" netns "$NS-sw"
ip link add access0 netns "$NS-b" address "$MAC_B" type veth peer name "$PORT_B" netns "$NS-sw"
ip link add ctl-sw netns "$NS-sw" type veth peer name ctl-r netns "$NS-r"
in_ns "$NS-a" ip addr add "$PLAIN_A/24" dev access0
in_ns "$NS-b" ip addr add "$PLAIN_B/24" dev access0
sw ip addr add "$NAS_ADDR/24" dev ctl-sw
in_ns "$NS-r" ip addr add "$RADIUS_ADDR/24" dev ctl-r
for x in "a access0" "b access0" "sw ctl-sw" "r ctl-r"; do set -- $x; in_ns "$NS-$1" ip link set "$2" up; done

# RADIUS と Switch: 非対話。標準入力は閉じる。
# libdir、dictdir、raddb は指定せず、配布物の中の既定値を使う。
ip netns exec "$NS-r" env FR_LIBRARY_PATH=/nonexistent "$RAD/bin/rd-radius" "$RAD/etc/radius.conf.example" \
    listen_if=ctl-r "listen_addr=$RADIUS_ADDR" "nas_addr=$NAS_ADDR" "bundle=$SEC/radius" \
    "run_dir=$out/run/radius" "log_dir=$out" \
    < /dev/null > "$out/radius.console" 2>&1 &
rpid=$!
wait_for 20 grep -q 'Ready to process requests' "$out/radius.console" || { cat "$out/radius.console"; die "RADIUS did not start"; }
swlog=$out/switch.console

connect_both() { # 両端末を接続し、両ポートの転送が許されるまで待つ
    start_term a; start_term b
    term_connect a || die "A の認証に失敗"
    term_connect b || die "B の認証に失敗"
    wait_for 30 both_open || die "両ポートの転送が許されない: $(forward_set)"
}

# ------------------------------------------------ basic
run_basic() {
    start_switch "$swlog"
    local members s f k ab ba
    members=$(sw bridge link show | awk '{print $2}' | sort | tr '\n' ' ')
    sw ip -d link show type macsec > "$out/st04-links.txt"
    pass_if ST-04 "MACsec 仮想 NIC を生成し、ブリッジには仮想 NIC だけを登録" "ブリッジのポート: $members" \
        test "$members" = "macsec-a@lan-a: macsec-b@lan-b: "
    sw ip macsec show > "$out/st04-macsec.txt"
    pass_if ST-04 "仮想 NIC の設定（暗号化、strict、リプレイ保護、オフロードなし）" "$(grep -o 'cipher suite: [^,]*\|encrypt o[nf]*\|validate [a-z]*\|replay on window 0\|offload: [a-z]*' "$out/st04-macsec.txt" | sort | uniq -c | tr -s ' \n' ' ')" \
        test "$(grep -c 'validate strict' "$out/st04-macsec.txt")/$(grep -c 'encrypt on' "$out/st04-macsec.txt")/$(grep -c 'replay on window 0' "$out/st04-macsec.txt")/$(grep -c 'offload: off' "$out/st04-macsec.txt")" = 2/2/2/2

    pass_if ST-08 "両側未認可: 転送を許したポート" "$(forward_set)" both_closed
    blocked_both ST-08 st08 "両側未認可: 端末間の遮断"

    start_term a; start_term b
    pass_if ST-01 "A の EAP-TLS 認証" "最終 EAP 成功を A のログで確認" term_connect a
    wait_for 30 port_open a || true
    pass_if ST-09 "A だけ認可: 転送を許したポート" "$(forward_set); A=$(term_state a) B=$(term_state b)" only_open a b
    blocked_both ST-09 st09a "A だけ認可: 物理 NIC に入れたフレームの遮断"
    reset_ctrs
    ab=$(reach a "$MSEC_B")
    pass_if ST-09 "A だけ認可: A の MACsec 通信も B へ転送しない" "A→B $ab, macsec-a 入力 $(ctr in_a_data), macsec-b への転送 $(ctr out_b_data)" \
        test "$ab" = 届かない -a "$(ctr in_a_data)" -gt 0 -a "$(ctr out_b_data)" -eq 0
    term_disconnect a || true
    wait_for 5 port_closed a || true
    pass_if ST-01 "B の EAP-TLS 認証" "最終 EAP 成功を B のログで確認" term_connect b
    wait_for 30 port_open b || true
    pass_if ST-09 "B だけ認可: 転送を許したポート" "$(forward_set)" only_open b a
    blocked_both ST-09 st09b "B だけ認可: 物理 NIC に入れたフレームの遮断"

    capture st02-rx-b b access0 in
    capture st02-rx-a a access0 in
    term_connect a || true
    wait_for 30 both_open || true
    sleep 4
    stop_captures
    sw ip macsec show > "$out/st03-switch-macsec.txt"
    local ka kb
    ka=$(key_id a) kb=$(key_id b)
    for s in a b; do
        term_status "$s" > "$out/st03-status-$s.txt" || true
        in_ns "$NS-$s" ip macsec show > "$out/st03-terminal-macsec-$s.txt"
        f=$out/st03-status-$s.txt k=$(key_id "$s")
        pass_if ST-02 "${s^^}－Switch 間の MKA。Switch が Key Server" "$(grep -o "port lan-$s MKA: established=yes.*" "$swlog" | tail -1); 端末: $(grep -o 'live_peers=.*' "$f")" \
            bash -c "grep 'port lan-$s MKA: established=yes live_peers=1 key_server=yes' '$swlog' >/dev/null && grep -q 'live_peers=1 key_server=no' '$f'"
        pass_if ST-03 "${s^^}－Switch 間の送受信 SA" "$(head -1 "$f"); Switch の SA は送受信とも on; 端末と Switch の鍵識別子の一致" \
            bash -c "grep -qx 'status: state=sa-ready' '$f' && grep -q 'key $k' '$out/st03-terminal-macsec-$s.txt'"
        pass_if ST-03 "${s^^} 側の Switch カーネルの SA" "送信 AN $(tx_an "$s")、鍵識別子 $k" sa_active "$s"
    done
    pass_if ST-02 "SAK がリンクごとに独立（鍵識別子が異なる）" "A $ka / B $kb" test -n "$ka" -a -n "$kb" -a "$ka" != "$kb"
    pass_if ST-02 "MKA を端末間で転送しない" "相手端末の MAC からの EAPOL: A で $(pcap_count st02-rx-a "ether proto 0x888e and ether src $MAC_B"), B で $(pcap_count st02-rx-b "ether proto 0x888e and ether src $MAC_A"); Switch からの MKA: A で $(pcap_count st02-rx-a 'ether proto 0x888e and ether[15] = 5'), B で $(pcap_count st02-rx-b 'ether proto 0x888e and ether[15] = 5')" \
        test "$(pcap_count st02-rx-a "ether proto 0x888e and ether src $MAC_B")$(pcap_count st02-rx-b "ether proto 0x888e and ether src $MAC_A")" = 00 \
        -a "$(pcap_count st02-rx-a 'ether proto 0x888e and ether[15] = 5')" -gt 0 -a "$(pcap_count st02-rx-b 'ether proto 0x888e and ether[15] = 5')" -gt 0

    for s in a b; do capture "st06-lan-$s" sw "lan-$s" inout; capture "st07-macsec-$s" sw "macsec-$s" inout; done
    reset_ctrs
    ab=0 ba=0
    ping_ok a -p "$MARK" "$MSEC_B" && ab=1
    ping_ok b -p "$MARK" "$MSEC_A" && ba=1
    stop_captures
    pass_if ST-05 "MACsec 経由の端末間 ping" "A→B $ab, B→A $ba（1=成功）; 転送 A→B $(ctr out_b_data) B→A $(ctr out_a_data)" test "$ab$ba" = 11
    for s in a b; do
        local n x e
        n=$(pcap_count "st06-lan-$s" 'ether proto 0x88e5'); x=$(pcap_count "st06-lan-$s" 'not ether proto 0x88e5 and not ether proto 0x888e')
        e=$(python3 -I "$FRAMES" tci "$out/st06-lan-$s.pcap" | grep -c 'E=0' || true)
        pass_if ST-06 "lan-$s の暗号化" "MACsec $n、MACsec/EAPOL 以外 $x、E=0 の種類 $e、試験データの一致 $(mark_count "st06-lan-$s")" \
            test "$n" -gt 0 -a "$x" -eq 0 -a "$e" -eq 0 -a "$(mark_count "st06-lan-$s")" -eq 0
        n=$(pcap_count "st07-macsec-$s" 'icmp'); x=$(pcap_count "st07-macsec-$s" 'ether proto 0x88e5')
        pass_if ST-07 "macsec-$s の復号済みフレーム" "ICMP $n、MACsec $x、試験データの一致 $(mark_count "st07-macsec-$s")" \
            test "$n" -ge 12 -a "$x" -eq 0 -a "$(mark_count "st07-macsec-$s")" -ge 12
    done

    capture st10-macsec-a sw macsec-a in; capture st10-macsec-b sw macsec-b in
    blocked_both ST-10 st10 "両側許可中: 物理 NIC に入れた平文・偽フレームの遮断" 許可中
    capture st10-rx-b b access0 in; capture st10-macsec-a2 sw macsec-a in
    reset_ctrs
    for k in vlan0-ip vlan10-ip qinq-ip vlan0-macsec vlan0-mka ip-bcast ip-mcast ip6-mcast arp-bcast plain; do inject a "$k" --dst "$MAC_B" --count 3; done
    stop_captures
    pass_if ST-10 "両側許可中: タグ付き・ブロードキャスト等の平文" "10 種を各 3 件注入。lan-a で破棄 $(ctr in_a_plain)、macsec-a に出現 $(mark_count st10-macsec-a2 RDLAB-INJ)、B で受信 $(mark_count st10-rx-b RDLAB-INJ)" \
        test "$(ctr in_a_plain)" -ge 24 -a "$(mark_count st10-macsec-a2 RDLAB-INJ)" -eq 0 -a "$(mark_count st10-rx-b RDLAB-INJ)" -eq 0
    pass_if ST-10 "注入後も正規の通信は成立（対照）" "MACsec ping 双方向" macsec_ping_both

    # 既存メニューの維持: 切断（3）、接続（1）、再接続（4）、終了（0）
    local n
    term_disconnect a || true
    wait_for 5 port_closed a || true
    pass_if メニュー "A の切断: A だけ転送停止" "$(forward_set); A=$(term_state a) B=$(term_state b); A→B $(reach a "$MSEC_B")" only_open b a
    term_connect a || true
    wait_for 30 both_open || true
    pass_if メニュー "A の接続: 復帰" "$(forward_set); MACsec ping 双方向" macsec_ping_both
    n=$(menu b 4)
    wait_for 35 seen_since b "$n" 'final EAP success confirmed' || true
    sleep 1; wait_for 30 both_open || true
    pass_if メニュー "B の再接続: 復帰" "Logoff $(since b "$n" | grep -c 'EAPOL-Logoff sent'); $(forward_set); MACsec ping 双方向" macsec_ping_both
    term_quit a || true; term_quit b || true
    pass_if メニュー "0 で終了" "両端末のプロセスが終了" bash -c "! kill -0 ${tpid[a]} 2>/dev/null && ! kill -0 ${tpid[b]} 2>/dev/null"

    stop_pid "$swpid"; swpid=''
    pass_if ST-14 "正常終了: 仮想 NIC を撤去し、物理 NIC の平文破棄は残る" "$(tail -1 "$swlog"); 残った仮想 NIC $(sw ip -o link show type macsec | wc -l)、破棄の規則 $(sw nft list chain netdev rd_lab ingress_a | grep -c 'policy drop')" \
        test "$(sw ip -o link show type macsec | wc -l)/$(sw nft list chain netdev rd_lab ingress_a | grep -c 'policy drop')" = 0/1
}

# ------------------------------------------------ attack
rekey() { # rekey a|b 手段 コマンド...: 1 つのリンクだけ SAK を更新し、もう一方が変わらないことを確かめる
    local s=$1 how=$2 other ks ko an lost ok=1; shift 2
    other=$([[ $s == a ]] && echo b || echo a)
    ks=$(key_id "$s") ko=$(key_id "$other") an=$(tx_an "$s")
    in_ns "$NS-a" ping -q -c 300 -i 0.05 -W 1 "$MSEC_B" > "$out/st12-ping-$s.txt" 2>&1 &
    local pp=$!
    sleep 1
    "$@"
    wait_for 12 key_id_changed "$s" "$ks" || ok=0
    wait "$pp" || true
    lost=$(grep -o '[0-9]* packets transmitted, [0-9]* received' "$out/st12-ping-$s.txt")
    [[ $(key_id "$other") == "$ko" ]] || ok=0
    sa_active "$s" || ok=0; both_open || ok=0
    pass_if ST-12 "${s^^} 側だけの SAK 更新（$how）" "${s^^} の鍵識別子 $ks → $(key_id "$s")（AN $an → $(tx_an "$s")）、${other^^} は $ko → $(key_id "$other"); 更新中の ping: $lost; $(forward_set)" test "$ok" = 1
}
rx_stats() { sw ip -s macsec show macsec-a > "$out/$1"; python3 -I "$FRAMES" stats "$out/$1"; }
stat_sum() { tr ' ' '\n' <<< "$1" | awk -F= -v k="$2" '$1 ~ "[.]" k "$" {s += $2} END {print s + 0}'; }
# 送った不正フレームが macsec-a に現れず、カーネルの受信統計のどれかで数えられたことを確かめる
drop_check() { # drop_check 名前 確認 統計名(|区切り) コマンド...
    local name=$1 what=$2 keys=$3 before after k d total=0 fact='' seen; shift 3
    before=$(rx_stats "$name-before.txt")
    capture "$name" sw macsec-a in
    "$@" >> "$out/inject.log" 2>&1
    stop_captures
    after=$(rx_stats "$name-after.txt")
    for k in ${keys//|/ }; do d=$(( $(stat_sum "$after" "$k") - $(stat_sum "$before" "$k") )); total=$((total + d)); fact+="$k +$d "; done
    seen=$(pcap_count "$name" "ether src $MAC_A and icmp")
    if (( seen > 0 )); then record ST-13 "$what" 不合格 "$fact; macsec-a に出現 $seen"
    elif (( total < 5 )); then record ST-13 "$what" 観測不足 "$fact; macsec-a に出現 0（破棄の統計を確認できない）"
    else record ST-13 "$what" 合格 "$fact; macsec-a に出現 0"; fi
}
send_hex() { in_ns "$NS-$1" python3 -I "$FRAMES" send access0 0.02 < "$2"; }

run_attack() {
    # CAK/CKN が両ポートで同じなら起動しない
    cp -r "$SEC/switch" "$SEC/same"; cp "$SEC/same/a/mka.cak" "$SEC/same/b/"
    local rc=0
    timeout 10 ip netns exec "$NS-sw" "$SW/bin/rd-switch" "$SW/etc/switch.conf.example" \
        "port_a=$PORT_A" "port_b=$PORT_B" radius_if=ctl-sw "nas_addr=$NAS_ADDR" "radius_addr=$RADIUS_ADDR" \
        "secret_file=$SEC/switch/radius.secret" "mka_bundle=$SEC/same" "log_dir=$out" < /dev/null > "$out/same-key.console" 2>&1 || rc=$?
    pass_if 鍵 "両ポートで同じ CAK なら起動を拒否" "終了コード $rc; $(grep -o 'ports A and B must.*' "$out/same-key.console" || true)" \
        test "$rc" = 1 -a -n "$(grep 'must use different' "$out/same-key.console" || true)"

    start_switch "$swlog"
    # 認可済みでも MKA が成立しなければ転送しない: B の端末だけ別の CAK
    cp -r "$SEC/b" "$SEC/b-bad"; openssl rand -hex 32 > "$SEC/b-bad/mka.cak"
    start_term a; start_term b "$SEC/b-bad"
    term_connect a || true; term_connect b || true
    wait_for 30 port_open a || true
    sleep 10
    local ab; ab=$(reach a "$MSEC_B")
    pass_if ST-09 "B は認可済み・MKA 未成立（CAK 不一致）: B を遮断" "$(forward_set); B=$(term_state b); $(grep -o 'port lan-b authorized' "$swlog" | tail -1); A→B $ab" \
        bash -c "[[ '$(forward_set)' != *macsec-b* && '$ab' == 届かない ]] && grep 'port lan-b authorized' '$swlog' >/dev/null"
    term_quit b || true
    start_term b
    term_connect b || true
    wait_for 30 both_open || true
    pass_if ST-13 "正規の通信（対照）" "$(forward_set)" macsec_ping_both

    # 不正・改変・再送。A の正規フレームを lan-a で捕捉して使う
    capture st13-valid sw lan-a in
    ping_ok a -c 10 -p "$MARK" "$MSEC_B" || true
    stop_captures
    python3 -I - "$out/st13-valid.pcap" "$out" "$FRAMES" <<'PY'
import importlib.util, struct, sys
spec = importlib.util.spec_from_file_location("frames", sys.argv[3])
frames = importlib.util.module_from_spec(spec); spec.loader.exec_module(frames)
valid = frames.macsec(sys.argv[1])
def save(name, items):
    with open(f"{sys.argv[2]}/{name}.hex", "w") as f:
        f.writelines(x.hex() + "\n" for x in items)
def changed(frame, step, position):
    """未使用の PN にし（再送の検査で先に落ちないように）、position のバイトを反転する。"""
    x = bytearray(frame)
    x[16:20] = struct.pack(">I", struct.unpack(">I", x[16:20])[0] + 1000 + step)
    if position is not None:
        x[position] ^= 0xFF
    return bytes(x)
last = valid[-1]
save("replay", valid[:10])
save("payload", [changed(last, i, len(last) // 2) for i in range(10)])
save("icv", [changed(last, i, -1) for i in range(10)])
save("pn", [changed(last, i, None) for i in range(10)])
other = bytearray(last); other[27] ^= 0xFF
save("sci", [bytes(other)] * 10)
PY
    drop_check st13-replay "再送（使用済みの PN）" "InPktsLate|InPktsDelayed" send_hex a "$out/replay.hex"
    drop_check st13-payload "本体の改変" "InPktsNotValid" send_hex a "$out/payload.hex"
    drop_check st13-icv "ICV の改変" "InPktsNotValid" send_hex a "$out/icv.hex"
    drop_check st13-pn "PN だけの改変" "InPktsNotValid" send_hex a "$out/pn.hex"
    drop_check st13-sci "未知の SCI" "InPktsNoSCI|InPktsUnknownSCI" send_hex a "$out/sci.hex"
    drop_check st13-bogus "形式が不正な MACsec フレーム" "InPktsBadTag|InPktsNoSCI|InPktsUnknownSCI|InPktsNotValid|InPktsNotUsingSA" probe a "$MAC_B" macsec 10
    # A のリンクのフレームを B のリンクへ入れても通らない（SAK が独立）
    capture st13-cross sw macsec-b in
    send_hex b "$out/pn.hex" >> "$out/inject.log"
    send_hex b "$out/replay.hex" >> "$out/inject.log"
    stop_captures
    pass_if ST-13 "A のリンクのフレームを B のリンクへ注入" "20 件注入、macsec-b に出現 $(pcap_count st13-cross "ether src $MAC_A")" test "$(pcap_count st13-cross "ether src $MAC_A")" -eq 0
    # MKA の再送・偽造でリンクが落ちない
    capture st13-mka sw lan-a in; sleep 5; stop_captures
    local ka; ka=$(key_id a)
    inject a pcap-mka --pcap "$out/st13-mka.pcap" --from "$MAC_A" --count 10
    probe a 01:80:c2:00:00:03 mka 10
    sleep 3
    pass_if ST-13 "MKA の再送・偽造の後も SA と転送を維持" "鍵識別子 $ka → $(key_id a); $(forward_set)" bash -c "[[ '$ka' == '$(key_id a)' ]]"
    pass_if ST-13 "攻撃後の正規の通信（対照）" "$(forward_set)" macsec_ping_both

    rekey a "Switch の送信 PN を閾値の先へ" sw ip macsec set macsec-a tx sa "$(tx_an a)" pn 3221225728 on
    rekey b "端末 B の送信 PN を閾値の先へ" in_ns "$NS-b" ip macsec set macsec0 tx sa "$(tx_an b)" pn 3221225728 on
}

# ------------------------------------------------ fault
run_fault() {
    start_switch "$swlog"
    connect_both
    pass_if ST-11 "障害前の通信（対照）" "$(forward_set)" macsec_ping_both
    local n t0 rec
    # 1. 片側のリンク断と復旧
    n=$(wc -l < "$swlog")
    in_ns "$NS-a" ip link set access0 down
    t0=$SECONDS
    wait_for 5 port_closed a || true
    pass_if ST-11 "A のリンク断: A だけ転送停止・認可取り消し" "約 $((SECONDS - t0)) 秒以内; $(forward_set); $(switch_logged "$n" 'link lost' | head -1 | sed 's/.*port/port/')" \
        bash -c "[[ '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]]"
    sleep 3
    in_ns "$NS-a" ip link set access0 up
    t0=$SECONDS rec=自動
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; wait_for 60 both_open || true; }
    wait_traffic
    pass_if ST-11 "A のリンク復旧: 再認証して復帰" "$rec、約 $((SECONDS - t0)) 秒; 再認証 $(switch_logged "$n" 'port lan-a authorized' | wc -l) 回; $(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
    # 2. 監視周期より短い断
    sleep 2
    n=$(wc -l < "$swlog")
    in_ns "$NS-a" ip link set access0 down; in_ns "$NS-a" ip link set access0 up
    sleep 1; t0=$SECONDS rec=自動
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; wait_for 60 both_open || true; }
    pass_if ST-11 "瞬断も検出して再認証を求める" "$(switch_logged "$n" 'link lost' | wc -l) 回検出、再認証 $(switch_logged "$n" 'port lan-a authorized' | wc -l) 回、$rec; $(forward_set)" \
        bash -c "tail -n +$((n + 1)) '$swlog' | grep 'lan-a link lost' >/dev/null && tail -n +$((n + 1)) '$swlog' | grep 'port lan-a authorized' >/dev/null"
    wait_traffic
    pass_if ST-11 "瞬断後の通信" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし

    # 3. 端末の異常終了: リンクも認可も残るが、MKA が失効したら止める
    n=$(wc -l < "$swlog")
    kill -KILL "${tpid[a]}"; wait "${tpid[a]}" 2>/dev/null || true
    t0=$SECONDS
    wait_for 15 port_closed a || true
    pass_if ST-11 "端末 A の異常終了: MKA の失効で転送停止" "約 $((SECONDS - t0)) 秒; $(switch_logged "$n" 'lan-a forwarding blocked' | head -1 | sed 's/.*port/port/'); $(forward_set)" \
        bash -c "[[ '$(forward_set)' != *macsec-a* ]] && tail -n +$((n + 1)) '$swlog' | grep 'lan-a forwarding blocked (eap=yes authorized=yes mka=no' >/dev/null"
    # 強制終了した端末には、古い SA を持つ macsec0 が残る（既知の制約。残したままでは、端末の
    # KaY が同じ受信 SC を作れず復帰しない）。手順どおり削除してから接続する。
    record ST-11 "端末 A の強制終了で残った macsec0（既知の制約）" 記録 "残った数 $(in_ns "$NS-a" ip -o link show type macsec | wc -l)。削除してから再接続する"
    in_ns "$NS-a" ip link delete macsec0 2>/dev/null || true
    start_term a
    term_connect a || true
    wait_for 40 both_open || true
    wait_traffic
    pass_if ST-11 "端末 A の再起動と再接続（macsec0 の削除後）" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし

    # 4. Switch の異常終了
    kill -KILL "$swpid"; wait "$swpid" 2>/dev/null || true; swpid=''
    t0=$SECONDS
    wait_for $((LEASE + 5)) both_closed || true
    local took=$((SECONDS - t0)) ab
    reset_ctrs
    ab=$(reach a "$MSEC_B")
    pass_if ST-14 "SIGKILL: リース切れで転送停止（リース ${LEASE} 秒）" "約 $took 秒で $(forward_set); MACsec ping A→B $ab、macsec-b への転送 $(ctr out_b_data)" \
        test "$ab" = 届かない -a "$(ctr out_b_data)" = 0 -a "$(forward_set)" = 'elements = { }'
    blocked_both ST-14 st14 "SIGKILL 後: 物理 NIC に入れた平文・偽フレームの遮断"

    # 5. Switch の再起動
    swlog=$out/switch-restart.console
    sw ip -o link show type macsec > "$out/st15-leftover.txt"
    start_switch "$swlog"
    pass_if ST-15 "再起動直後は全ポート遮断" "$(forward_set); 前回の仮想 NIC の残り $(wc -l < "$out/st15-leftover.txt") を作り直し" both_closed
    t0=$SECONDS rec="端末の操作なし"
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; menu b 4 >/dev/null; wait_for 60 both_open || true; }
    wait_traffic
    pass_if ST-15 "再認証・MKA を経て復旧" "$rec、約 $((SECONDS - t0)) 秒; 再認証 A $(grep -c 'port lan-a authorized' "$swlog") 回 B $(grep -c 'port lan-b authorized' "$swlog") 回; $(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
}

"run_$group"

# ------------------------------------------------ まとめ
trap - EXIT
cleanup
rm -f -- "$out"/*.menu  # FIFO は証跡ではなく、grep がそこで止まるため消す
evidence=()
while IFS= read -r -d '' f; do evidence+=("$f"); done < <(find "$out" -mindepth 1 -maxdepth 1 ! -name secrets -print0)
if "$root/tests/check-secrets.sh" "$SEC" "${evidence[@]}" > "$out/secret-check.txt" 2>&1; then
    record 秘密 "ログ・捕捉への秘密の混入なし（$group）" 合格 "共有秘密・CAK・秘密鍵の値を照合"
else
    record 秘密 "ログ・捕捉への秘密の混入なし（$group）" 不合格 "$(head -c 300 "$out/secret-check.txt" | tr '\n' ' ')"
fi
rm -rf -- "$SEC"  # この実行のためだけに作った試験用の秘密
echo "終了: $(date -Is) fail=$fails insufficient=$insufficient" > "$out/done"
log summary "group=$group fail=$fails insufficient=$insufficient; results: $results"
(( fails == 0 && insufficient == 0 ))
