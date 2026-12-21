#!/usr/bin/env bash
# ネットワーク名前空間で、スイッチ終端の MACsec/MKA を確かめる（予備確認、プロファイル
# B-L）。ビルドした 3 役割（rd-radius、rd-switch、rd-supplicant）の実行ファイルと設定例を
# 使う。実機の物理配線による試験や、商用 Switch の試験の代わりにはならない。
#
#   sudo [RD_DIST=<dir>] tests/netns-lab.sh [OUT_DIR]
#   sudo [RD_DIST=<dir>] tests/netns-lab.sh --group basic|attack|fault|keys|keying|session|cipher|attest|tamper|relay|stall OUT_DIR
#       RD_DIST: rd-radius/、rd-switch/、rd-supplicant/ を含むディレクトリ
#                （既定: build。配布用の tar を展開したディレクトリでもよい）
#       OUT_DIR の既定: logs/netns-<時刻>。所有者は sudo の実行元のユーザーになる
#
# 確認は互いに依存しない 11 の組に分かれ、--group なしではすべてを同時に実行する。
# 各組は専用の名前空間（rd-<組>-a、-b、-sw、-r）と秘密を作り、終了時に削除する。
#   basic   SM-01〜SM-10  認証、MKA、SA、仮想 NIC、疎通、暗号化、遮断、平文の迂回、切断
#   attack  SM-12、SM-13  SAK 更新の独立、不正・改変・再送
#   fault   SM-11、SM-14、SM-15  リンク断、端末の異常終了、Switch の異常終了と再起動
#   keys    P2-01〜P2-04、P2-06〜P2-08、P2-12  EAP の MSK から導出した MKA 鍵と、その切り替え
#   keying  P2-05  鍵素材の欠落・不正・不一致（SM-09）
#   session P2-09〜P2-11  認証失敗、MKA の失効、2 台目の端末
#   attest  TA-01〜TA-03、TA-07、TA-13、TA-14  TEAP とアテステーションの成立、PCR、登録、再認証
#   tamper  TA-03〜TA-06  Quote の署名・nonce・PCR の値の改ざん、古い Quote の再提示
#   relay   TA-07、TA-08、TA-15、TA-16  別の AK、別の端末の TPM、Crypto-Binding、最終判定
#   stall   TA-09〜TA-12  応答の遅れ・通信断・TPM なし、成功前の遮断
#   cipher  P3-03、P3-04  暗号スイートの不一致（P3-01 は basic、P3-02 は keys）
# perf は合否のない測定で、--group perf でだけ動く: 端末 A の再認証を PERF_COUNT 回（既定 50）
# 行い、所要時間を perf.csv に残す。RD_DIST を変えると、同じ環境で別の版を測れる。
# SM-01〜SM-15 は docs/switch-terminated-macsec-instructions.md 5 章の番号に対応する。
# P2 は docs/phase2-phase3-instructions.md 4 章、P3 は 5 章の合格条件を分けたもの。
#
# TA は docs/testing/test-specification.md のアテステーションの試験の番号。端末の TPM は
# swtpm で、端末ごとに別のプロセスにする。
#
# rd-supplicant の端末メニューは、人が番号を入力するのと同じく FIFO を標準入力にして操作
# する。判定と観測事実を OUT_DIR/results.md に書き出す。
set -euo pipefail
umask 022  # 結果は一般ユーザーが読める。秘密（$SEC）は pki.sh が 0700/0600 で作る
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
DIST=$(cd -- "${RD_DIST:-$root/build}" && pwd)
SUP=$DIST/rd-supplicant SW=$DIST/rd-switch RAD=$DIST/rd-radius
GROUPS_ALL=(basic attack fault keys keying session cipher attest tamper relay stall)
group=''
if [[ ${1:-} == --group ]]; then group=${2:?group}; shift 2; [[ " ${GROUPS_ALL[*]} perf " == *" $group "* ]] || { echo "unknown group: $group" >&2; exit 2; }; fi
out=${1:-$root/logs/netns-$(date +%Y%m%dT%H%M%S)}
[[ $EUID -eq 0 ]] || { echo "run as root" >&2; exit 1; }
[[ ! -e $out ]] || { echo "exists: $out" >&2; exit 1; }
for c in ip nft tcpdump ping python3 bridge swtpm tpm2_createek; do command -v "$c" >/dev/null || { echo "missing $c" >&2; exit 1; }; done
for b in rd-radius rd-switch rd-supplicant; do [[ -x $DIST/$b/bin/$b ]] || { echo "missing $DIST/$b/bin/$b (run make)" >&2; exit 1; }; done
# 結果は、sudo の実行元のユーザーの所有にする（組ごとの実行と全体のまとめの終わりに直す）
owner=${SUDO_UID:-0}:${SUDO_GID:-0}
[[ $# -gt 0 || -d $root/logs ]] || install -d -m 0755 -o "${owner%:*}" -g "${owner#*:}" -- "$root/logs"
mkdir -p -- "$out"
trap 'chown -R "$owner" "$out"' EXIT
out=$(cd -- "$out" && pwd)
modprobe macsec 2>/dev/null || true

# ------------------------------------------------ 全体: 11 の組を同時に実行してまとめる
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
        echo "- 実行ファイル: $DIST"
        for b in rd-radius rd-switch rd-supplicant; do echo "  - $b SHA-256 $(sha256sum < "$DIST/$b/bin/$b" | cut -d' ' -f1)"; done
        echo "- 試験スクリプト: $(git -C "$root" describe --tags --always --dirty 2>/dev/null || cat "$root/.source-commit" 2>/dev/null || echo unknown)"
        echo "- OS/カーネル: $(. /etc/os-release; echo "$PRETTY_NAME") / $(uname -r)"
        echo "- 組み込みOSS: $(grep -ho 'FreeRADIUS Version [0-9.]*' "$out"/basic/radius.console | head -1); $(grep -ho 'embedded hostapd [^ ]*' "$out"/basic/switch.console | head -1)"
        echo "- 注記: 名前空間と veth による予備確認。実機・商用 Switch の合格には転記しない。"
        echo
        echo "| ID | 確認 | 判定 | 観測事実 |"
        echo "| --- | --- | --- | --- |"
        for g in "${GROUPS_ALL[@]}"; do cat "$out/$g/results.md" 2>/dev/null; done | sort -s -t'|' -k2,2
        echo
        for n in $(printf 'SM-%02d ' $(seq 1 15)) $(printf 'P2-%02d ' $(seq 1 12)) $(printf 'P3-%02d ' $(seq 1 4)) $(printf 'TA-%02d ' $(seq 1 16)); do
            rows=$(cat "$out"/*/results.md 2>/dev/null | grep "^| $n |" || true)
            if [[ -z $rows ]]; then v=未実施
            elif grep -q '| 不合格 |' <<< "$rows"; then v=不合格
            elif grep -q '| 観測不足 |' <<< "$rows"; then v=観測不足
            else v=合格; fi
            echo "- $n: $v"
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
FRAMES=$root/tests/netns/macsec-frames.py INJECT=$root/tests/netns/inject.py KEYS=$root/tests/netns/eap_mka_keys.py
SAK_BITS=256 SUITE=GCM-AES-256
ATTEST_TIMEOUT=5
MARK=deadbeefcafef00d1122334455667788
MARK_BYTES=$(printf '\xde\xad\xbe\xef\xca\xfe\xf0\x0d')
results=$out/results.md
LOG_FILE=$out/netns-lab.log
fails=0 insufficient=0
captures=() long_captures=()
declare -A tfd tpid
rpid='' swpid='' proxypid=''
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
    stop_pid "$swpid"; stop_pid "$rpid"; stop_pid "$proxypid"
    for s in a b; do kill -CONT "${tpmpid[$s]:-}" 2>/dev/null; stop_pid "${tpmpid[$s]:-}"; done
    (( ${#captures[@]} + ${#long_captures[@]} )) && kill "${captures[@]}" "${long_captures[@]}" 2>/dev/null
    sleep 0.5
    for s in a b c h sw r; do ip netns del "$NS-$s" 2>/dev/null; done
    chown -R "$owner" "$out"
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
start_term() { # start_term a|b [バンドル] [KEY=VALUE...]: メニュー付きの rd-supplicant を起動する
    local s=$1 fd
    rm -f -- "$out/$s.menu"
    mkfifo "$out/$s.menu"
    [[ -e $(console "$s") ]] && mv -- "$(console "$s")" "$(console "$s").$SECONDS"
    ip netns exec "$NS-$s" "$SUP/bin/rd-supplicant" "$SUP/etc/terminal-$s.conf.example" \
        access_if=access0 "bundle=${2:-$SEC/$s}" "log_dir=$out" "tpm_tcti=$(tcti "$s")" "${@:3}" < "$out/$s.menu" > "$(console "$s")" 2>&1 &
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
start_switch() { # start_switch 端末出力のファイル [KEY=VALUE...]
    ip netns exec "$NS-sw" "$SW/bin/rd-switch" "$SW/etc/switch.conf.example" \
        "port_a=$PORT_A" "port_b=$PORT_B" radius_if=ctl-sw "nas_addr=$NAS_ADDR" "radius_addr=$RADIUS_ADDR" \
        "secret_file=$SEC/switch/radius.secret" "log_dir=$out" "lease=$LEASE" "${@:2}" \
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
probe() { in_ns "$NS-$1" python3 -IB "$root/tests/send-frames.py" access0 "$2" "$3" "$4"; }
inject() { in_ns "$NS-$1" python3 -IB "$INJECT" access0 "${@:2}" >> "$out/inject.log"; }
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
# 途中の stop_captures では止まらない、組の全体にわたる捕捉
capture_long() { capture "$@"; long_captures+=("${captures[-1]}"); unset 'captures[-1]'; }
stop_long_captures() { captures+=("${long_captures[@]}"); long_captures=(); stop_captures; }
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
# 端末ごとの swtpm と、アテステーションの登録。状態は $SEC/tpm-<端末>（秘密鍵を含む）に置く
declare -A tpmpid
tcti() { echo "swtpm:path=$SEC/tpm-$1/sock"; }
start_tpm() { # start_tpm a|b: 電源を入れた直後の状態（PCR は初期値）で起動する
    local d=$SEC/tpm-$1
    mkdir -p "$d"
    swtpm socket --tpm2 --tpmstate "dir=$d" --server "type=unixio,path=$d/sock" \
        --ctrl "type=unixio,path=$d/sock.ctrl" --flags not-need-init,startup-clear > "$out/swtpm-$1.log" 2>&1 &
    tpmpid[$1]=$!
    wait_for 5 test -S "$d/sock" || { cat "$out/swtpm-$1.log"; die "swtpm $1 did not start"; }
}
stop_tpm() { stop_pid "${tpmpid[$1]:-}"; rm -f "$SEC/tpm-$1/sock" "$SEC/tpm-$1/sock.ctrl"; }
tpm() { local s=$1; shift; TPM2TOOLS_TCTI=$(tcti "$s") "$@"; }
enroll() { tpm "$1" "$root/scripts/attest-enroll.sh" "${1^^}" "$SEC/$1/client.pem" "$SEC/enroll-$1" > "$out/enroll-$1.log" 2>&1; }
start_tpm a; start_tpm b
enroll a & enroll_a=$!
enroll b || { cat "$out/enroll-b.log"; die "enrollment failed (b)"; }
wait "$enroll_a" || { cat "$out/enroll-a.log"; die "enrollment failed (a)"; }
mkdir "$SEC/attest"
cp "$SEC"/enroll-a/*.pub "$SEC"/enroll-b/*.pub "$SEC/attest/"
cat "$SEC/enroll-a/registry.conf" "$SEC/enroll-b/registry.conf" > "$SEC/attest/registry.conf"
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
# libdir、dictdir は指定せず、配布物の中の既定値を使う。raddb も、試験用の変種を渡さなければ同じ。
start_radius() { # start_radius [raddb]: 動いていれば止めてから起動する
    stop_pid "$rpid"
    [[ -e $out/radius.console ]] && mv -- "$out/radius.console" "$out/radius.console.$SECONDS"
    ip netns exec "$NS-r" env FR_LIBRARY_PATH=/nonexistent "$RAD/bin/rd-radius" "$RAD/etc/radius.conf.example" \
        listen_if=ctl-r "listen_addr=$RADIUS_ADDR" "nas_addr=$NAS_ADDR" "bundle=$SEC/radius" \
        "attest_registry=${registry:-$SEC/attest/registry.conf}" "attest_timeout=$ATTEST_TIMEOUT" "run_dir=$out/run/radius" "log_dir=$out" ${1:+"raddb=$1"} \
        < /dev/null > "$out/radius.console" 2>&1 &
    rpid=$!
    wait_for 20 grep -q 'Ready to process requests' "$out/radius.console" || { cat "$out/radius.console"; die "RADIUS did not start"; }
}
start_radius
swlog=$out/switch.console

connect_both() { # 両端末を接続し、両ポートの転送が許されるまで待つ
    start_term a; start_term b
    term_connect a || die "A の認証に失敗"
    term_connect b || die "B の認証に失敗"
    wait_for 30 both_open || die "両ポートの転送が許されない: $(forward_set)"
}

# ------------------------------------------------ attest・tamper・stall に共通
DECISIONS=$out/run/radius/decisions.log
decided_since() { tail -n +"$(( $1 + 1 ))" "$DECISIONS" 2>/dev/null; }
decisions() { wc -l < "$DECISIONS" 2>/dev/null || echo 0; }
has_denial() { decided_since "$1" | grep 'authz user=A .*結果=拒否' | grep -q -- "$2"; }
refused_since() { switch_logged "$1" '段階=802.1X 認証 対象=lan-a.*結果=失敗'; }
radius_events() { cat "$out"/radius.console* | grep '段階=アテステーション' | grep -c -- "$1" || true; }
# A が拒否され、許可も KaY もなく、転送されず、B は影響を受けないことを確かめる
check_denied() { # check_denied ID 条件 Switch のログの行 判定の行 RADIUS の理由
    local id=$1 what=$2 n=$3 d=$4 reason=$5 found=0 ab
    wait_for 25 has_denial "$d" "$reason" && found=1
    # 拒否は reject_delay の後に届く。その前に端末を起動し直すと、新しい端末が前の接続の
    # EAP-Failure を受け取って保留（heldPeriod）に入るので、届くまで待つ
    wait_for 5 refused_since "$n" || true
    ab=$(reach a "$MSEC_B")
    pass_if "$id" "$what: 認可しない" "RADIUS の理由: $(decided_since "$d" | grep 'authz user=A' | tail -1 | grep -o '理由=[^ ]* *[^=]*' | sed 's/ 証明書CN$//'); Access-Accept $(decided_since "$d" | grep -c 'accept user=A' || true)、A の認可 $(switch_logged "$n" 'lan-a authorized' | wc -l)、KaY の起動 $(switch_logged "$n" 'lan-a KaY started' | wc -l); $(forward_set); A→B $ab" \
        bash -c "[[ $found == 1 && $ab == 届かない && '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]] && ! tail -n +$((d + 1)) '$DECISIONS' | grep -q 'accept user=A' && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
}
# 端末 A を別の設定で起動して接続し、拒否を確かめてから終了する
denied_with() { # denied_with ID 条件 RADIUS の理由 [KEY=VALUE...]
    local id=$1 what=$2 reason=$3 n d; shift 3
    start_term a "$SEC/a" "$@"
    n=$(wc -l < "$swlog") d=$(decisions)
    menu a 1 >/dev/null
    check_denied "$id" "$what" "$n" "$d" "$reason"
    term_quit a || true
}
recovers() { # recovers ID 説明: 正規の設定の A が認可されることを確かめる（対照）
    start_term a
    term_connect a || true
    wait_for 30 both_open || true; wait_traffic
    pass_if "$1" "$2" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
}

# ------------------------------------------------ attest
run_attest() {
    local n d s x first
    start_switch "$swlog"
    capture ta01 sw lan-a inout
    connect_both
    pass_if TA-01 "証明書認証とアテステーションの両方に成功: 双方向の MACsec 通信" "$(decided_since 0 | grep -c '結果=許可') 件の許可; $(forward_set)" macsec_ping_both
    stop_captures
    # 順序: アテステーションの成功 → Access-Accept → ポートの認可 → 最初の MKPDU（RADIUS と Switch の時計は同じ）
    x=$(grep -h '対象=A/.*段階=\|段階=アテステーション 対象=A/.* 結果=成功' "$out/radius.console" | head -1 | cut -c1-26)
    s=$(grep 'port lan-a authorized' "$swlog" | head -1 | cut -c1-26)
    first=$(tcpdump -tttt -n -r "$out/ta01.pcap" 'ether proto 0x888e and ether[15] = 5' 2>/dev/null | head -1 | cut -c1-26 | tr ' ' T)
    pass_if TA-01 "順序: アテステーションの成功 → 認可 → 最初の MKPDU" "$x → $s → $first" bash -c "[[ -n '$x' && -n '$s' && -n '$first' && '$x' < '$s' && '$s' < '$first' ]]"

    # 再認証: 端末がセッションチケットと再開を求めても、毎回アテステーションを行う
    term_disconnect a || true; term_quit a || true
    cp -r "$SUP/templates" "$out/templates-resume"
    sed -i 's/tls_disable_session_ticket=1/tls_disable_session_ticket=0/' "$out/templates-resume/auth.conf"
    start_term a "$SEC/a" "template_dir=$out/templates-resume"
    n=$(radius_events '対象=A/.*結果=成功') d=$(decisions)
    term_connect a || true; wait_for 30 both_open || true
    x=$(session_of a switch)
    inject a eapol-start --dst 01:80:c2:00:00:03 --count 1
    wait_for 15 session_changed a "$x" || true
    wait_for 20 both_open || true; wait_traffic
    x=$(( $(radius_events '対象=A/.*結果=成功') - n ))
    pass_if TA-13 "再開を求める端末の接続と再認証: 毎回アテステーションを行う" "アテステーションの成功 $x 回、Access-Accept $(decided_since "$d" | grep -c 'accept user=A') 回; 許可から疎通確認まで $recovered_s 秒" \
        test "$x" = 2 -a "$(decided_since "$d" | grep -c 'accept user=A')" = 2 -a "$recovered_s" != なし
    term_disconnect a || true; term_quit a || true

    # 証明書認証の失敗: アテステーションに進まない
    "$root/scripts/pki.sh" init "$SEC/other" >/dev/null
    cp -r "$SEC/a" "$SEC/a-bad"; cp "$SEC"/other/a/client.* "$SEC/a-bad/"
    n=$(wc -l < "$swlog") d=$(decisions) x=$(radius_events '対象=A/')
    start_term a "$SEC/a-bad"
    menu a 1 >/dev/null
    wait_for 15 eval "decided_since $d | grep -q 'reject user=A'" || true
    wait_for 5 refused_since "$n" || true
    pass_if TA-02 "別の CA の証明書: 認可せず、CHALLENGE も送らない" "$(decided_since "$d" | grep 'reject user=A' | head -1 | grep -o '理由=.*' | cut -c1-120); アテステーションの記録 $(( $(radius_events '対象=A/') - x )); $(forward_set)" \
        bash -c "[[ $(radius_events '対象=A/') == $x && '$(forward_set)' != *macsec-a* ]] && tail -n +$((d + 1)) '$DECISIONS' | grep -q 'reject user=A' && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true

    # PCR が期待値と違う（起動後に PCR 7 を拡張する）。TPM を再起動すると期待値に戻る
    tpm a tpm2_pcrextend "7:sha256=$(printf '5a%.0s' $(seq 1 32))"
    denied_with TA-03 "PCR 7 が期待値と違う" "PCR の値が登録した期待値と一致しない"
    stop_tpm a; start_tpm a
    recovers TA-03 "TPM の再起動で PCR が期待値に戻ると成立（対照）"
    term_disconnect a || true; term_quit a || true

    # 登録の不備。端末の証明書と TPM は正しい
    term_disconnect b || true
    grep -v '^A ' "$SEC/attest/registry.conf" > "$SEC/attest/only-b.conf"
    registry=$SEC/attest/only-b.conf start_radius
    term_connect b || true; wait_for 30 port_open b || true
    denied_with TA-07 "A の AK が登録されていない" "端末の AK が登録されていない"
    term_disconnect b || true
    sed "s/^A [0-9a-f]*/A $(printf '00%.0s' $(seq 1 32))/" "$SEC/attest/registry.conf" > "$SEC/attest/other-cert.conf"
    registry=$SEC/attest/other-cert.conf start_radius
    term_connect b || true; wait_for 30 port_open b || true
    denied_with TA-14 "登録した証明書と違う証明書（CN と CA は正しい）" "端末証明書が、AK と一緒に登録したものと違う"
}

# ------------------------------------------------ tamper
start_proxy() { # start_proxy 方法 [別の TPM のソケット]: 端末 A の TPM の前に中継を置く
    stop_pid "$proxypid"
    rm -rf "$SEC/proxy"; mkdir "$SEC/proxy"
    ln -s "$SEC/tpm-a/sock.ctrl" "$SEC/proxy/sock.ctrl"
    python3 -IB "$root/tests/netns/tpm_proxy.py" "$1" "$SEC/proxy/sock" "$SEC/tpm-a/sock" ${2:+"$2"} >> "$out/proxy.log" 2>&1 &
    proxypid=$!
    wait_for 5 test -S "$SEC/proxy/sock"
}
connect_b() {
    start_switch "$swlog"
    start_term b; term_connect b || die "B の認証に失敗"
    wait_for 30 port_open b || true
}
run_tamper() {
    local via="tpm_tcti=swtpm:path=$SEC/proxy/sock" n d
    connect_b

    start_proxy pass
    start_term a "$SEC/a" "$via"; term_connect a || true; wait_for 30 both_open || true; wait_traffic
    pass_if TA-04 "中継が何も変えなければ成立（対照）" "$(forward_set)" test "$recovered_s" != なし
    term_disconnect a || true; term_quit a || true

    start_proxy signature
    denied_with TA-04 "Quote の署名を変えた" "Quote の署名が、この端末に登録した AK のものでない" "$via"
    start_proxy nonce
    denied_with TA-05 "別の nonce の Quote（署名は正しい）" "Quote が今回の nonce とトンネルのものでない" "$via"

    # 1 回目は正規に成功し、その Quote を 2 回目の接続で使う
    start_proxy replay
    start_term a "$SEC/a" "$via"; term_connect a || true; wait_for 30 both_open || true
    pass_if TA-06 "再提示する Quote の採取（1 回目は成立する。対照）" "$(forward_set)" both_open
    term_disconnect a || true
    n=$(wc -l < "$swlog") d=$(decisions)
    menu a 1 >/dev/null
    check_denied TA-06 "前の接続の Quote の再提示" "$n" "$d" "Quote が今回の nonce とトンネルのものでない"
    term_quit a || true

    # PCR が変わったのに、値だけを期待値に見せかける
    start_proxy pcr
    tpm a tpm2_pcrread sha256:0 >/dev/null
    start_term a "$SEC/a" "$via"; term_connect a || true; wait_for 30 both_open || true
    term_disconnect a || true
    tpm a tpm2_pcrextend "4:sha256=$(printf '5a%.0s' $(seq 1 32))"
    n=$(wc -l < "$swlog") d=$(decisions)
    menu a 1 >/dev/null
    check_denied TA-03 "PCR 4 が変わり、PCR の値だけを期待値に偽る" "$n" "$d" "PCR の値が Quote の pcrDigest と一致しない"
    term_quit a || true
}
run_relay() {
    local via="tpm_tcti=swtpm:path=$SEC/proxy/sock" n d
    connect_b
    # 登録していない AK。ActivateCredential は正規の AK で行い、サーバー側の検出を確かめる
    tpm a tpm2_createak -C 0x81010001 -c "$SEC/ak2.ctx" -G ecc -g sha256 -s ecdsa >/dev/null
    tpm a tpm2_flushcontext -t; tpm a tpm2_evictcontrol -C o -c "$SEC/ak2.ctx" 0x81010003 >/dev/null
    tpm a tpm2_flushcontext -t || true; tpm a tpm2_flushcontext -s || true
    start_proxy ak
    denied_with TA-07 "登録していない AK（A の TPM の中の別の鍵）の Quote" "Quote の署名が、この端末に登録した AK のものでない" "$via"
    start_proxy other "$SEC/tpm-b/sock"
    denied_with TA-08 "B の TPM の AK で作った Quote を A の接続に流用" "Quote の署名が、この端末に登録した AK のものでない" "$via"
    # A の証明書を B の機体（B の TPM）で使う。A 向けの資格情報を解けず、応答できない
    start_term a "$SEC/a" "tpm_tcti=$(tcti b)"
    n=$(wc -l < "$swlog"); d=$(decisions)
    menu a 1 >/dev/null
    wait_for 15 grep -q 'TPM2_ActivateCredential が失敗' "$(console a)" || true
    sleep 3
    pass_if TA-08 "A の証明書を B の TPM で使う: 認可しない" "$(grep -o '結果=失敗 理由=TPM2_Activate.*' "$(console a)" | head -1); Access-Accept $(decided_since "$d" | grep -c 'accept user=A' || true); $(forward_set)" \
        bash -c "grep -q 'TPM2_ActivateCredential が失敗' '$(console a)' && [[ '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]] && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true

    # 内側方式の鍵が両端で違う: アテステーションは成功するが、Crypto-Binding で落ちる
    cp -r "$RAD/raddb" "$out/raddb-inner-key"
    python3 -IB - "$out/raddb-inner-key/sites-enabled/rd_lab" <<'PY'
import sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
mark = '            &Tmp-String-0 := "許可"\n'
assert text.count(mark) == 1
head, tail = text.split(mark)
at = head.rindex("        update control {")
keys = "".join(f"            &{name} := 0x{'5a' * 64}\n" for name in ("EAP-MSK", "EAP-EMSK"))
open(path, "w", encoding="utf-8").write(head[:at] + "        update reply {\n" + keys + "        }\n" + head[at:] + mark + tail)
PY
    start_radius "$out/raddb-inner-key"
    start_term a
    n=$(wc -l < "$swlog") d=$(decisions)
    menu a 1 >/dev/null
    wait_for 20 eval "decided_since $d | grep -q 'reject user=A'" || true
    wait_for 5 refused_since "$n" || true
    pass_if TA-15 "内側方式の鍵が両端で違う: アテステーションに成功しても、Crypto-Binding の不一致で認可しない" "Verifier の判定 $(grep '対象=A/' "$out/radius.console" | tail -1 | grep -o '結果=[^ ]*'); 端末のログ「$(grep -oh '[A-Z]* Compound MAC did not match' "$(ls -t "$out"/supplicant-A-wpa*.log | head -1)" | head -1)」; $(decided_since "$d" | grep 'reject user=A' | head -1 | grep -o '理由=.*' | cut -c1-90); Access-Accept $(decided_since "$d" | grep -c 'accept user=A' || true); $(forward_set)" \
        bash -c "grep '対象=A/' '$out/radius.console' | tail -1 | grep -q '結果=成功' && grep -q 'Compound MAC did not match' '$(ls -t "$out"/supplicant-A-wpa*.log | head -1)' && tail -n +$((d + 1)) '$DECISIONS' | grep -q 'reject user=A' && ! tail -n +$((d + 1)) '$DECISIONS' | grep -q 'accept user=A' && [[ '$(forward_set)' != *macsec-a* ]] && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true
    # 内側の認可規則が外れていても、最終判定が、合格した端末（A）と利用者名（B）の違いで拒否する
    cp -r "$RAD/raddb" "$out/raddb-no-rule"
    python3 -IB - "$out/raddb-no-rule/sites-enabled/rd_lab" <<'PY'
import re, sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
text, count = re.subn(r"if \(&outer\.request:TLS-Client-Cert-Common-Name && .*?\) \{\n(?=\s*update control \{\s*&Auth-Type := rd_teap)", "if (&User-Name) {\n", text, flags=re.S)
assert count == 1
open(path, "w", encoding="utf-8").write(text)
PY
    start_radius "$out/raddb-no-rule"
    start_term a "$SEC/a" identity=B
    n=$(wc -l < "$swlog") d=$(decisions)
    menu a 1 >/dev/null
    wait_for 20 refused_since "$n" || true
    pass_if TA-16 "内側の認可規則を外した RADIUS で、A の証明書と TPM の端末が B を名乗る: 最終判定で拒否" "Verifier の判定 $(grep '段階=アテステーション' "$out/radius.console" | tail -1 | grep -o '結果=[^ ]*'); $(grep -o 'Access-Accept refused.*' "$out/radius.console" | tail -1); Access-Reject $(refused_since "$n" | wc -l); $(forward_set)" \
        bash -c "grep '段階=アテステーション' '$out/radius.console' | tail -1 | grep -q '結果=成功' && grep -q 'Access-Accept refused: User-Name is not the attested terminal' '$out/radius.console' && tail -n +$((n + 1)) '$swlog' | grep -q '対象=lan-a.*結果=失敗' && [[ '$(forward_set)' != *macsec-a* ]] && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true
    start_radius
    recovers TA-15 "正規の設定に戻すと成立（対照）"
}

# ------------------------------------------------ stall
challenged() { (( $(radius_events '対象=A/.*結果=開始') > $1 )); }
hold_attestation() { # A の TPM を止めて接続を始め、CHALLENGE が出るまで待つ。結果は held_n、held_d
    local c; c=$(radius_events '対象=A/.*結果=開始')
    kill -STOP "${tpmpid[a]}"
    held_n=$(wc -l < "$swlog") held_d=$(decisions)
    menu a 1 >/dev/null
    wait_for 15 challenged "$c" || die "CHALLENGE が出ない"
}
run_stall() {
    local x n t0
    connect_b
    start_term a

    # 応答がない間は、ポートを開けず、MKA も始めない。その後に届いた応答は期限切れで拒否する
    capture ta11 sw lan-a inout
    hold_attestation; t0=$EPOCHREALTIME
    : > "$out/ta11-forward.txt"
    while (( ${EPOCHREALTIME/./} - ${t0/./} < (ATTEST_TIMEOUT + 1) * 1000000 )); do forward_set >> "$out/ta11-forward.txt"; sleep 0.3; done
    x=$(reach a "$PLAIN_B")
    pass_if TA-11 "アテステーションの完了前: ポートを開けない" "$(wc -l < "$out/ta11-forward.txt") 回の観測のうち A の転送を許したもの $(grep -c macsec-a "$out/ta11-forward.txt" || true); A の認可 $(switch_logged "$held_n" 'lan-a authorized' | wc -l); 平文 ping A→B $x" \
        bash -c "! grep -q macsec-a '$out/ta11-forward.txt' && [[ $x == 届かない ]] && ! tail -n +$((held_n + 1)) '$swlog' | grep -q 'lan-a authorized'"
    kill -CONT "${tpmpid[a]}"
    check_denied TA-10 "応答が期限（$ATTEST_TIMEOUT 秒）を過ぎた" "$held_n" "$held_d" "EVIDENCE が期限を過ぎて届いた"
    stop_captures
    n=$(pcap_count ta11 'ether proto 0x888e and ether[15] = 5') x=$(pcap_count ta11 'ether proto 0x88e5')
    pass_if TA-12 "アテステーションの完了前と失敗後: MKA も MACsec も始めない" "lan-a の EAPOL $(pcap_count ta11 'ether proto 0x888e')、うち MKPDU $n、MACsec $x; KaY の起動 $(switch_logged "$held_n" 'lan-a KaY started' | wc -l)" \
        test "$n$x" = 00 -a "$(pcap_count ta11 'ether proto 0x888e')" -gt 0
    term_quit a || true
    recovers TA-10 "TPM が応答すると成立（対照）"
    term_disconnect a || true

    # アテステーションの途中でリンクが切れる
    hold_attestation
    in_ns "$NS-a" ip link set access0 down
    sleep 1
    kill -CONT "${tpmpid[a]}"
    sleep 3
    pass_if TA-09 "アテステーションの途中のリンク断: 認可しない" "Access-Accept $(decided_since "$held_d" | grep -c 'accept user=A' || true)、A の認可 $(switch_logged "$held_n" 'lan-a authorized' | wc -l); $(forward_set)" \
        bash -c "[[ '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]] && ! tail -n +$((held_d + 1)) '$DECISIONS' | grep -q 'accept user=A'"
    in_ns "$NS-a" ip link set access0 up
    term_quit a || true
    recovers TA-09 "リンクの復旧後の接続で成立（対照）"
    term_disconnect a || true; term_quit a || true

    # TPM がない（必要な情報を出せない）
    n=$(wc -l < "$swlog") x=$(decisions)
    start_term a "$SEC/a" "tpm_tcti=swtpm:path=$SEC/none"
    menu a 1 >/dev/null
    wait_for 15 grep -q 'TPM に接続できない' "$(console a)" || true
    sleep 3
    pass_if TA-14 "TPM がない端末: 認可しない" "$(grep -o '結果=失敗 理由=TPM に.*' "$(console a)" | head -1); Access-Accept $(decided_since "$x" | grep -c 'accept user=A' || true); $(forward_set)" \
        bash -c "grep -q 'TPM に接続できない' '$(console a)' && [[ '$(forward_set)' != *macsec-a* ]] && ! tail -n +$((x + 1)) '$DECISIONS' | grep -q 'accept user=A' && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true
}

# ------------------------------------------------ basic
run_basic() {
    start_switch "$swlog"
    local members s f k ab ba
    members=$(sw bridge link show | awk '{print $2}' | sort | tr '\n' ' ')
    sw ip -d link show type macsec > "$out/st04-links.txt"
    pass_if SM-04 "MACsec 仮想 NIC を生成し、ブリッジには仮想 NIC だけを登録" "ブリッジのポート: $members" \
        test "$members" = "macsec-a@lan-a: macsec-b@lan-b: "
    sw ip macsec show > "$out/st04-macsec.txt"
    pass_if SM-04 "仮想 NIC の設定（暗号スイート、暗号化、strict、リプレイ保護、オフロードなし）" "$(grep -o 'cipher suite: [^,]*\|encrypt o[nf]*\|validate [a-z]*\|replay on window 0\|offload: [a-z]*' "$out/st04-macsec.txt" | sort | uniq -c | tr -s ' \n' ' ')" \
        test "$(grep -c "cipher suite: $SUITE," "$out/st04-macsec.txt")/$(grep -c 'validate strict' "$out/st04-macsec.txt")/$(grep -c 'encrypt on' "$out/st04-macsec.txt")/$(grep -c 'replay on window 0' "$out/st04-macsec.txt")/$(grep -c 'offload: off' "$out/st04-macsec.txt")" = 2/2/2/2/2

    pass_if SM-08 "両側未認可: 転送を許したポート" "$(forward_set)" both_closed
    blocked_both SM-08 st08 "両側未認可: 端末間の遮断"

    start_term a; start_term b
    pass_if SM-01 "A の EAP-TEAP 認証" "最終 EAP 成功を A のログで確認" term_connect a
    wait_for 30 port_open a || true
    pass_if SM-09 "A だけ認可: 転送を許したポート" "$(forward_set); A=$(term_state a) B=$(term_state b)" only_open a b
    blocked_both SM-09 st09a "A だけ認可: 物理 NIC に入れたフレームの遮断"
    reset_ctrs
    ab=$(reach a "$MSEC_B")
    pass_if SM-09 "A だけ認可: A の MACsec 通信も B へ転送しない" "A→B $ab, macsec-a 入力 $(ctr in_a_data), macsec-b への転送 $(ctr out_b_data)" \
        test "$ab" = 届かない -a "$(ctr in_a_data)" -gt 0 -a "$(ctr out_b_data)" -eq 0
    term_disconnect a || true
    wait_for 5 port_closed a || true
    pass_if SM-01 "B の EAP-TEAP 認証" "最終 EAP 成功を B のログで確認" term_connect b
    wait_for 30 port_open b || true
    pass_if SM-09 "B だけ認可: 転送を許したポート" "$(forward_set)" only_open b a
    blocked_both SM-09 st09b "B だけ認可: 物理 NIC に入れたフレームの遮断"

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
        pass_if SM-02 "${s^^}－Switch 間の MKA。Switch が Key Server" "$(grep -o "port lan-$s MKA: established=yes.*" "$swlog" | tail -1); 端末: $(grep -o 'live_peers=.*' "$f")" \
            bash -c "grep 'port lan-$s MKA: established=yes live_peers=1 key_server=yes' '$swlog' >/dev/null && grep -q 'live_peers=1 key_server=no' '$f'"
        pass_if SM-03 "${s^^}－Switch 間の送受信 SA" "$(head -1 "$f"); Switch の SA は送受信とも on; 端末と Switch の鍵識別子の一致" \
            bash -c "grep -qx 'status: state=sa-ready' '$f' && grep -q 'key $k' '$out/st03-terminal-macsec-$s.txt'"
        pass_if SM-03 "${s^^} 側の Switch カーネルの SA" "送信 AN $(tx_an "$s")、鍵識別子 $k" sa_active "$s"
    done
    f=$(cat "$out/st03-switch-macsec.txt" "$out/st03-terminal-macsec-a.txt" "$out/st03-terminal-macsec-b.txt")
    pass_if P3-01 "端点 4 か所のカーネルの状態: $SUITE、暗号化、strict、窓 0、オフロードなし" "MACsec の仮想 NIC $(grep -c 'protect on' <<< "$f"); $(grep -o 'cipher suite: [^,]*\|encrypt o[nf]*\|validate [a-z]*\|replay on window 0\|offload: [a-z]*' <<< "$f" | sort | uniq -c | tr -s ' \n' ' ')" \
        test "$(grep -c 'protect on' <<< "$f")/$(grep -c "cipher suite: $SUITE," <<< "$f")/$(grep -c 'encrypt on' <<< "$f")/$(grep -c 'validate strict' <<< "$f")/$(grep -c 'replay on window 0' <<< "$f")/$(grep -c 'offload: off' <<< "$f")" = 4/4/4/4/4/4
    pass_if SM-02 "SAK がリンクごとに独立（鍵識別子が異なる）" "A $ka / B $kb" test -n "$ka" -a -n "$kb" -a "$ka" != "$kb"
    pass_if SM-02 "MKA を端末間で転送しない" "相手端末の MAC からの EAPOL: A で $(pcap_count st02-rx-a "ether proto 0x888e and ether src $MAC_B"), B で $(pcap_count st02-rx-b "ether proto 0x888e and ether src $MAC_A"); Switch からの MKA: A で $(pcap_count st02-rx-a 'ether proto 0x888e and ether[15] = 5'), B で $(pcap_count st02-rx-b 'ether proto 0x888e and ether[15] = 5')" \
        test "$(pcap_count st02-rx-a "ether proto 0x888e and ether src $MAC_B")$(pcap_count st02-rx-b "ether proto 0x888e and ether src $MAC_A")" = 00 \
        -a "$(pcap_count st02-rx-a 'ether proto 0x888e and ether[15] = 5')" -gt 0 -a "$(pcap_count st02-rx-b 'ether proto 0x888e and ether[15] = 5')" -gt 0

    for s in a b; do capture "st06-lan-$s" sw "lan-$s" inout; capture "st07-macsec-$s" sw "macsec-$s" inout; done
    reset_ctrs
    ab=0 ba=0
    ping_ok a -p "$MARK" "$MSEC_B" && ab=1
    ping_ok b -p "$MARK" "$MSEC_A" && ba=1
    stop_captures
    pass_if SM-05 "MACsec 経由の端末間 ping" "A→B $ab, B→A $ba（1=成功）; 転送 A→B $(ctr out_b_data) B→A $(ctr out_a_data)" test "$ab$ba" = 11
    for s in a b; do
        local n x e
        n=$(pcap_count "st06-lan-$s" 'ether proto 0x88e5'); x=$(pcap_count "st06-lan-$s" 'not ether proto 0x88e5 and not ether proto 0x888e')
        e=$(python3 -IB "$FRAMES" tci "$out/st06-lan-$s.pcap" | grep -c 'E=0' || true)
        pass_if SM-06 "lan-$s の暗号化" "MACsec $n、MACsec/EAPOL 以外 $x、E=0 の種類 $e、試験データの一致 $(mark_count "st06-lan-$s")" \
            test "$n" -gt 0 -a "$x" -eq 0 -a "$e" -eq 0 -a "$(mark_count "st06-lan-$s")" -eq 0
        n=$(pcap_count "st07-macsec-$s" 'icmp'); x=$(pcap_count "st07-macsec-$s" 'ether proto 0x88e5')
        pass_if SM-07 "macsec-$s の復号済みフレーム" "ICMP $n、MACsec $x、試験データの一致 $(mark_count "st07-macsec-$s")" \
            test "$n" -ge 12 -a "$x" -eq 0 -a "$(mark_count "st07-macsec-$s")" -ge 12
    done

    capture st10-macsec-a sw macsec-a in; capture st10-macsec-b sw macsec-b in
    blocked_both SM-10 st10 "両側許可中: 物理 NIC に入れた平文・偽フレームの遮断" 許可中
    capture st10-rx-b b access0 in; capture st10-macsec-a2 sw macsec-a in
    reset_ctrs
    for k in vlan0-ip vlan10-ip qinq-ip vlan0-macsec vlan0-mka ip-bcast ip-mcast ip6-mcast arp-bcast plain; do inject a "$k" --dst "$MAC_B" --count 3; done
    stop_captures
    pass_if SM-10 "両側許可中: タグ付き・ブロードキャスト等の平文" "10 種を各 3 件注入。lan-a で破棄 $(ctr in_a_plain)、macsec-a に出現 $(mark_count st10-macsec-a2 RDLAB-INJ)、B で受信 $(mark_count st10-rx-b RDLAB-INJ)" \
        test "$(ctr in_a_plain)" -ge 24 -a "$(mark_count st10-macsec-a2 RDLAB-INJ)" -eq 0 -a "$(mark_count st10-rx-b RDLAB-INJ)" -eq 0
    pass_if SM-10 "注入後も正規の通信は成立（対照）" "MACsec ping 双方向" macsec_ping_both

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
    pass_if SM-14 "正常終了: 仮想 NIC を撤去し、物理 NIC の平文破棄は残る" "$(tail -1 "$swlog"); 残った仮想 NIC $(sw ip -o link show type macsec | wc -l)、破棄の規則 $(sw nft list chain netdev rd_lab ingress_a | grep -c 'policy drop')" \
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
    sw ip macsec show "macsec-$s" | grep -q "cipher suite: $SUITE," || ok=0
    pass_if SM-12 "${s^^} 側だけの SAK 更新（$how）" "${s^^} の鍵識別子 $ks → $(key_id "$s")（AN $an → $(tx_an "$s")）、${other^^} は $ko → $(key_id "$other"); 更新中の ping: $lost; $(forward_set)" test "$ok" = 1
}
rx_stats() { sw ip -s macsec show macsec-a > "$out/$1"; python3 -IB "$FRAMES" stats "$out/$1"; }
stat_sum() { tr ' ' '\n' <<< "$1" | awk -F= -v k="$2" '$1 ~ "[.]" k "$" {s += $2} END {print s + 0}'; }
# 送った不正フレームが macsec-a に現れず、カーネルの受信統計のどれかで数えられたことを確かめる
drop_check() { # drop_check ID 名前 確認 統計名(|区切り) コマンド...
    local id=$1 name=$2 what=$3 keys=$4 before after k d total=0 fact='' seen; shift 4
    before=$(rx_stats "$name-before.txt")
    capture "$name" sw macsec-a in
    "$@" >> "$out/inject.log" 2>&1
    stop_captures
    after=$(rx_stats "$name-after.txt")
    for k in ${keys//|/ }; do d=$(( $(stat_sum "$after" "$k") - $(stat_sum "$before" "$k") )); total=$((total + d)); fact+="$k +$d "; done
    seen=$(pcap_count "$name" "ether src $MAC_A and icmp")
    if (( seen > 0 )); then record "$id" "$what" 不合格 "$fact; macsec-a に出現 $seen"
    elif (( total < 5 )); then record "$id" "$what" 観測不足 "$fact; macsec-a に出現 0（破棄の統計を確認できない）"
    else record "$id" "$what" 合格 "$fact; macsec-a に出現 0"; fi
}
send_hex() { in_ns "$NS-$1" python3 -IB "$FRAMES" send access0 0.02 < "$2"; }

run_attack() {
    start_switch "$swlog"
    connect_both
    pass_if SM-13 "正規の通信（対照）" "$(forward_set)" macsec_ping_both

    # 不正・改変・再送。A の正規フレームを lan-a で捕捉して使う
    capture st13-valid sw lan-a in
    ping_ok a -c 10 -p "$MARK" "$MSEC_B" || true
    stop_captures
    python3 -IB - "$out/st13-valid.pcap" "$out" "$FRAMES" <<'PY'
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
other = bytearray(last); other[14] ^= 0x02  # 使っていない AN
save("an", [bytes(other)] * 10)
PY
    drop_check SM-13 st13-replay "再送（使用済みの PN）" "InPktsLate|InPktsDelayed" send_hex a "$out/replay.hex"
    drop_check SM-13 st13-payload "本体の改変" "InPktsNotValid" send_hex a "$out/payload.hex"
    drop_check SM-13 st13-icv "ICV の改変" "InPktsNotValid" send_hex a "$out/icv.hex"
    drop_check SM-13 st13-pn "PN だけの改変" "InPktsNotValid" send_hex a "$out/pn.hex"
    drop_check SM-13 st13-sci "未知の SCI" "InPktsNoSCI|InPktsUnknownSCI" send_hex a "$out/sci.hex"
    drop_check SM-13 st13-an "未使用の AN（SA がない）" "InPktsNotUsingSA|InPktsUnusedSA" send_hex a "$out/an.hex"
    drop_check SM-13 st13-bogus "形式が不正な MACsec フレーム" "InPktsBadTag|InPktsNoSCI|InPktsUnknownSCI|InPktsNotValid|InPktsNotUsingSA" probe a "$MAC_B" macsec 10
    # A のリンクのフレームを B のリンクへ入れても通らない（SAK が独立）
    capture st13-cross sw macsec-b in
    send_hex b "$out/pn.hex" >> "$out/inject.log"
    send_hex b "$out/replay.hex" >> "$out/inject.log"
    stop_captures
    pass_if SM-13 "A のリンクのフレームを B のリンクへ注入" "20 件注入、macsec-b に出現 $(pcap_count st13-cross "ether src $MAC_A")" test "$(pcap_count st13-cross "ether src $MAC_A")" -eq 0
    # MKA の再送・偽造でリンクが落ちない
    capture st13-mka sw lan-a in; sleep 5; stop_captures
    local ka; ka=$(key_id a)
    inject a pcap-mka --pcap "$out/st13-mka.pcap" --from "$MAC_A" --count 10
    probe a 01:80:c2:00:00:03 mka 10
    sleep 3
    pass_if SM-13 "MKA の再送・偽造の後も SA と転送を維持" "鍵識別子 $ka → $(key_id a); $(forward_set)" bash -c "[[ '$ka' == '$(key_id a)' ]]"
    pass_if SM-13 "攻撃後の正規の通信（対照）" "$(forward_set)" macsec_ping_both

    rekey a "Switch の送信 PN を閾値の先へ" sw ip macsec set macsec-a tx sa "$(tx_an a)" pn 3221225728 on
    drop_check SM-12 st12-old "SAK 更新で退役した SA のフレーム" "InPktsNotUsingSA|InPktsUnusedSA" send_hex a "$out/pn.hex"
    rekey b "端末 B の送信 PN を閾値の先へ" in_ns "$NS-b" ip macsec set macsec0 tx sa "$(tx_an b)" pn 3221225728 on
}

# ------------------------------------------------ fault
run_fault() {
    start_switch "$swlog"
    connect_both
    pass_if SM-11 "障害前の通信（対照）" "$(forward_set)" macsec_ping_both
    local n t0 rec
    # 1. 片側のリンク断と復旧
    n=$(wc -l < "$swlog")
    in_ns "$NS-a" ip link set access0 down
    t0=$SECONDS
    wait_for 5 port_closed a || true
    pass_if SM-11 "A のリンク断: A だけ転送停止・認可取り消し" "約 $((SECONDS - t0)) 秒以内; $(forward_set); $(switch_logged "$n" 'link lost' | head -1 | sed 's/.*port/port/')" \
        bash -c "[[ '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]]"
    sleep 3
    in_ns "$NS-a" ip link set access0 up
    t0=$SECONDS rec=自動
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; wait_for 60 both_open || true; }
    wait_traffic
    pass_if SM-11 "A のリンク復旧: 再認証して復帰" "$rec、約 $((SECONDS - t0)) 秒; 再認証 $(switch_logged "$n" 'port lan-a authorized' | wc -l) 回; $(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
    # 2. 監視周期より短い断
    sleep 2
    n=$(wc -l < "$swlog")
    in_ns "$NS-a" ip link set access0 down; in_ns "$NS-a" ip link set access0 up
    sleep 1; t0=$SECONDS rec=自動
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; wait_for 60 both_open || true; }
    pass_if SM-11 "瞬断も検出して再認証を求める" "$(switch_logged "$n" 'link lost' | wc -l) 回検出、再認証 $(switch_logged "$n" 'port lan-a authorized' | wc -l) 回、$rec; $(forward_set)" \
        bash -c "tail -n +$((n + 1)) '$swlog' | grep 'lan-a link lost' >/dev/null && tail -n +$((n + 1)) '$swlog' | grep 'port lan-a authorized' >/dev/null"
    wait_traffic
    pass_if SM-11 "瞬断後の通信" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし

    # 3. 端末の異常終了: リンクも認可も残るが、MKA が失効したら止める
    n=$(wc -l < "$swlog")
    kill -KILL "${tpid[a]}"; wait "${tpid[a]}" 2>/dev/null || true
    t0=$SECONDS
    wait_for 15 port_closed a || true
    pass_if SM-11 "端末 A の異常終了: MKA の失効で転送停止" "約 $((SECONDS - t0)) 秒; $(switch_logged "$n" 'lan-a forwarding blocked' | head -1 | sed 's/.*port/port/'); $(forward_set)" \
        bash -c "[[ '$(forward_set)' != *macsec-a* ]] && tail -n +$((n + 1)) '$swlog' | grep 'lan-a forwarding blocked (eap=yes authorized=yes mka=no' >/dev/null"
    # 強制終了した端末には、古い SA を持つ macsec0 が残る（既知の制約。残したままでは、端末の
    # KaY が同じ受信 SC を作れず復帰しない）。手順どおり削除してから接続する。
    record SM-11 "端末 A の強制終了で残った macsec0（既知の制約）" 記録 "残った数 $(in_ns "$NS-a" ip -o link show type macsec | wc -l)。削除してから再接続する"
    in_ns "$NS-a" ip link delete macsec0 2>/dev/null || true
    start_term a
    term_connect a || true
    wait_for 40 both_open || true
    wait_traffic
    pass_if SM-11 "端末 A の再起動と再接続（macsec0 の削除後）" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし

    # 4. Switch の異常終了
    kill -KILL "$swpid"; wait "$swpid" 2>/dev/null || true; swpid=''
    t0=$SECONDS
    wait_for $((LEASE + 5)) both_closed || true
    local took=$((SECONDS - t0)) ab
    reset_ctrs
    ab=$(reach a "$MSEC_B")
    pass_if SM-14 "SIGKILL: リース切れで転送停止（リース ${LEASE} 秒）" "約 $took 秒で $(forward_set); MACsec ping A→B $ab、macsec-b への転送 $(ctr out_b_data)" \
        test "$ab" = 届かない -a "$(ctr out_b_data)" = 0 -a "$(forward_set)" = 'elements = { }'
    blocked_both SM-14 st14 "SIGKILL 後: 物理 NIC に入れた平文・偽フレームの遮断"

    # 5. Switch の再起動
    swlog=$out/switch-restart.console
    sw ip -o link show type macsec > "$out/st15-leftover.txt"
    start_switch "$swlog"
    pass_if SM-15 "再起動直後は全ポート遮断" "$(forward_set); 前回の仮想 NIC の残り $(wc -l < "$out/st15-leftover.txt") を作り直し" both_closed
    t0=$SECONDS rec="端末の操作なし"
    wait_for 60 both_open || { rec="自動では戻らず、メニュー4で再接続"; menu a 4 >/dev/null; menu b 4 >/dev/null; wait_for 60 both_open || true; }
    wait_traffic
    pass_if SM-15 "再認証・MKA を経て復旧" "$rec、約 $((SECONDS - t0)) 秒; 再認証 A $(grep -c 'port lan-a authorized' "$swlog") 回 B $(grep -c 'port lan-b authorized' "$swlog") 回; $(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
}

# ------------------------------------------------ keys（EAP の MSK から導出した MKA 鍵）
session_of() { # session_of a|b switch|term: KaY が鍵を導出した EAP セッション（Session-Id の先頭）
    if [[ $2 == switch ]]; then grep -o "port lan-$1 KaY started (CAK/CKN from EAP session [0-9a-f]*" "$swlog"
    else grep -ho 'KaY started (standard MKA, CAK/CKN from EAP session [0-9a-f]*' "$(console "$1")"; fi | tail -1 | grep -o '[0-9a-f]*$'
}
session_changed() { local x; x=$(session_of "$1" switch); [[ -n $x && $x != "$2" ]]; }
sessions_match() { [[ -n $(session_of "$1" switch) && $(session_of "$1" switch) == $(session_of "$1" term) ]]; }
# RADIUS の Access-Accept を端末ごとに書き換える raddb を作る（試験用。製品の raddb は変えない）
raddb_variant() { # raddb_variant 名前 A の応答 B の応答
    cp -r "$RAD/raddb" "$out/raddb-$1"
    A_REPLY=$2 B_REPLY=$3 python3 -IB - "$out/raddb-$1/sites-enabled/rd_lab" <<'PY'
import os, sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
mark = "        rd_lab_accept\n"
assert text.count(mark) == 1
rules = "".join(f'        if (&User-Name == "{u}") {{\n            update reply {{\n                {os.environ[u + "_REPLY"]}\n            }}\n        }}\n' for u in "AB")
open(path, "w", encoding="utf-8").write(text.replace(mark, rules + mark))
PY
}
# 端末は認証を通るが、鍵素材に不備がある。両ポートとも転送を許さないことを確かめる
bad_keying() { # bad_keying 変種名 "ID|A の条件|Switch のログ" "ID|B の条件|Switch のログ"
    local name=$1 s n id what pattern spec; shift
    start_radius "$out/raddb-$name"
    n=$(wc -l < "$swlog")
    term_connect a || true; term_connect b || true
    : > "$out/$name-forward.txt"
    for _ in $(seq 1 14); do forward_set >> "$out/$name-forward.txt"; sleep 0.5; done
    local ab ba; ab=$(reach a "$MSEC_B") ba=$(reach b "$MSEC_A")
    for s in a b; do
        IFS='|' read -r id what pattern <<< "$1"; shift
        pass_if "$id" "$what: 認可後も転送しない" "認可 $(switch_logged "$n" "port lan-$s authorized" | wc -l) 回; $(switch_logged "$n" "$pattern" | head -1 | sed 's/.*port/port/'); 転送を許した観測 $(grep -c "macsec-$s" "$out/$name-forward.txt" || true)/14; A→B $ab B→A $ba" \
            bash -c "tail -n +$((n + 1)) '$swlog' | grep 'port lan-$s authorized' >/dev/null && tail -n +$((n + 1)) '$swlog' | grep '$pattern' >/dev/null && ! grep -q 'macsec-$s' '$out/$name-forward.txt' && [[ $ab$ba == 届かない届かない ]]"
    done
    term_disconnect a || true; term_disconnect b || true
}

run_keys() {
    local s n old_a old_b ka kb files
    files=$(find "$SEC" \( -name '*.cak' -o -name '*.ckn' \) | wc -l)
    pass_if P2-01 "配る秘密に CAK/CKN がない" "$(find "$SEC" -name '*.cak' -o -name '*.ckn' | wc -l) 件; 設定の CAK/CKN の指定 $(grep -rlE '^[^#]*(mka_cak|mka_ckn|mka_bundle)' "$SW/etc" "$SW/templates" "$SUP/etc" "$SUP/templates" | wc -l) 件" \
        test "$files$(grep -rlE '^[^#]*(mka_cak|mka_ckn|mka_bundle)' "$SW/etc" "$SW/templates" "$SUP/etc" "$SUP/templates" | wc -l)" = 00
    start_switch "$swlog"
    capture_long radius sw ctl-sw inout; capture_long mka-a sw lan-a inout; capture_long mka-b sw lan-b inout
    connect_both
    pass_if P2-01 "事前共有鍵なしで EAP-TEAP → MKA → SA → 双方向通信" "$(forward_set)" macsec_ping_both
    old_a=$(session_of a switch) old_b=$(session_of b switch)
    for s in a b; do
        pass_if P2-02 "${s^^}: 端末と Switch が同じ EAP セッションから導出" "端末 $(session_of "$s" term) / Switch $(session_of "$s" switch)" sessions_match "$s"
    done
    pass_if P2-02 "A と B は別のセッション" "$old_a / $old_b" test "$old_a" != "$old_b"

    # 再認証: 端末と同じ MAC の EAPOL-Start を入れて、A だけ再認証させる
    capture keys-old sw lan-a in; ping_ok a "$MSEC_B" || true; sleep 2.5
    ka=$(key_id a) kb=$(key_id b)
    inject a eapol-start --dst 01:80:c2:00:00:03 --count 1
    wait_for 15 session_changed a "$old_a" || true
    wait_for 20 both_open || true
    wait_traffic
    pass_if P2-06 "A の再認証: 新しい鍵へ切り替え" "セッション $old_a → $(session_of a switch)（端末 $(session_of a term)）、鍵識別子 $ka → $(key_id a)、AN $(tx_an a); 許可から疎通確認まで $recovered_s 秒" \
        bash -c "[[ '$(session_of a switch)' != '$old_a' && '$(session_of a switch)' == '$(session_of a term)' && '$(key_id a)' != '$ka' && $recovered_s != なし ]]"
    pass_if P2-06 "A の再認証: B の鍵は変わらない" "セッション $old_b → $(session_of b switch)、鍵識別子 $kb → $(key_id b)" test "$old_b$kb" = "$(session_of b switch)$(key_id b)"
    # 前のセッションの正規フレームと MKPDU を入れる。PN は受信側の期待値より先にして、再送の検査で落ちないようにする
    python3 -IB - "$out/keys-old.pcap" "$out/keys-old.hex" "$FRAMES" <<'PY'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("frames", sys.argv[3])
frames = importlib.util.module_from_spec(spec); spec.loader.exec_module(frames)
last = frames.macsec(sys.argv[1])[-1]
with open(sys.argv[2], "w") as f:
    f.writelines((last[:16] + (100000 + i).to_bytes(4, "big") + last[20:]).hex() + "\n" for i in range(10))
    f.writelines(x.hex() + "\n" for x in frames.macsec(sys.argv[1])[-10:])
PY
    n=$(key_id a)
    drop_check P2-07 keys-stale "前のセッションの鍵で保護したフレーム" "InPktsNotValid|InPktsLate|InPktsDelayed|InPktsNotUsingSA" send_hex a "$out/keys-old.hex"
    inject a pcap-mka --pcap "$out/keys-old.pcap" --from "$MAC_A" --count 10
    sleep 3
    pass_if P2-07 "前のセッションの MKPDU の再送: SA と転送を維持" "鍵識別子 $n → $(key_id a); $(forward_set)" bash -c "[[ '$n' == '$(key_id a)' ]] && [[ '$(forward_set)' == *macsec-a*macsec-b* ]]"
    pass_if P2-07 "正規の通信（対照）" "$(forward_set)" macsec_ping_both

    # 切断して接続し直すと、別のセッションの鍵になる
    n=$(session_of b switch)
    term_disconnect b || true; wait_for 5 port_closed b || true
    pass_if P2-08 "B の切断: KaY を止めて鍵を捨てる" "$(forward_set); $(grep 'lan-b KaY stopped' "$swlog" | tail -1 | sed 's/.*port/port/'); 残った SA $(sw ip macsec show macsec-b | grep -c 'PN')" \
        bash -c "[[ '$(forward_set)' != *macsec-b* && $(sw ip macsec show macsec-b | grep -c 'PN') == 0 ]]"
    term_connect b || true; wait_for 20 both_open || true; wait_traffic
    pass_if P2-08 "B の再接続: 新しいセッションの鍵" "$n → $(session_of b switch); 許可から疎通確認まで $recovered_s 秒" bash -c "[[ '$n' != '$(session_of b switch)' && $recovered_s != なし ]]"
    sleep 2.5
    stop_long_captures

    # 製品とは別の実装で RADIUS の応答から鍵を導出し、回線上の MKPDU と照合する
    local rc=0 mac_sa mac_sb
    mac_sa=$(sw cat /sys/class/net/lan-a/address) mac_sb=$(sw cat /sys/class/net/lan-b/address)
    python3 -IB "$KEYS" --radius "$out/radius.pcap" --secret "$SEC/radius/radius.secret" --mka "$out/mka-a.pcap" --mka "$out/mka-b.pcap" \
        --mac "$MAC_A=$mac_sa" --mac "$MAC_B=$mac_sb" --patterns "$SEC/derived.key" \
        --scan "switch=$swpid" --scan "a=${tpid[a]}" --scan "b=${tpid[b]}" > "$out/key-derivation.txt" 2>&1 || rc=$?
    pass_if P2-03 "RADIUS の応答: 要求の EAP-Key-Name、MSK と Session-Id の長さ、属性" "$(grep -c '^accept' "$out/key-derivation.txt") 件の Access-Accept。$(grep -o 'request_key_name=[^ ]*\|msk_len=[0-9]*\|session_id_len=[0-9]*\|type=[0-9a-f]*\|attributes=.*' "$out/key-derivation.txt" | sort | uniq -c | tr -s ' \n' ' ')。属性 311:16・311:17 が MSK、102 が EAP-Key-Name。EMSK を運ぶ属性はない" \
        bash -c "[[ \$(grep -c '^accept' '$out/key-derivation.txt') == 4 ]] && ! grep '^accept' '$out/key-derivation.txt' | grep -qvE 'request_key_name=00 msk_len=64 session_id_len=13 type=37 ' && ! grep -o 'attributes=.*' '$out/key-derivation.txt' | tr ',' '\n' | sed 's/attributes=//' | grep -qvxE '1|79|80|102|311:16|311:17'"
    pass_if P2-04 "標準の鍵導出で計算した CAK/CKN と、回線上の MKPDU の CKN・ICV が一致" "$(grep '^  ' "$out/key-derivation.txt" | sed 's/^ *//' | paste -sd'/' | cut -c1-900)" test "$rc" = 0
    pass_if P3-02 "配布された SAK の暗号スイートと長さ（128 bit の CAK から導出した KEK で包む）" "$(grep -o '暗号スイート=.*' "$out/key-derivation.txt" | sort | uniq -c | tr -s ' \n' ' ')" \
        test "$(grep -o '暗号スイート=.*' "$out/key-derivation.txt" | sort -u)" = "暗号スイート=0080c20001000002 SAK の長さ=$SAK_BITS bit"

    # 記憶の走査: 終わった 2 つのセッションの鍵はどこにもなく、今のセッションの鍵は使用中（対照）
    local sa sb stale current
    sa=$(session_of a switch) sb=$(session_of b switch)
    stale=$(grep '^memory' "$out/key-derivation.txt" | grep -v "/$sa:\|/$sb:" | grep -c '=[1-9]' || true)
    current=$(grep "^memory switch .*/\($sa\|$sb\):" "$out/key-derivation.txt" | grep -c ' CAK=[1-9]' || true)
    pass_if P2-12 "終わったセッションの MSK・CAK・KEK・ICK・SAK がプロセスのメモリーに残らない" "Switch と両端末を走査。終わったセッションの鍵が残る組 $stale（$(grep '^memory' "$out/key-derivation.txt" | grep -vc "/$sa:\|/$sb:") 組中）、今のセッションの CAK を持つ組 $current（対照）" \
        test "$stale/$current" = 0/2
}

# ------------------------------------------------ keying（鍵素材の不備）
run_keying() {
    start_switch "$swlog"
    start_term a; start_term b
    # 鍵素材の欠落・不正・不一致。どれも端末の認証は成功する
    raddb_variant missing '&EAP-Key-Name !* ANY' '&MS-MPPE-Recv-Key !* ANY'
    bad_keying missing "P2-05|A の応答に EAP-Key-Name がない|lan-a KaY not started (missing or invalid" "P2-05|B の応答に MS-MPPE-Recv-Key がない|lan-b KaY not started (missing or invalid"
    raddb_variant invalid '&EAP-Key-Name := 0x370102030405060708' "&MS-MPPE-Send-Key := 0x$(printf '22%.0s' $(seq 1 16))"
    bad_keying invalid "P2-05|A の EAP-Key-Name の長さが不正|lan-a KaY not started (missing or invalid" "P2-05|B の MS-MPPE-Send-Key の長さが不正|lan-b KaY not started (missing or invalid"
    raddb_variant mismatch "&EAP-Key-Name := 0x37$(printf '11%.0s' $(seq 1 12))" "&MS-MPPE-Recv-Key := 0x$(printf '22%.0s' $(seq 1 32))"
    bad_keying mismatch "SM-09|認可済み・MKA 未成立（A の EAP-Key-Name が別のセッションの値）|lan-a KaY started" "SM-09|認可済み・MKA 未成立（B の MSK が別の値）|lan-b KaY started"
    start_radius
    term_connect a || true; term_connect b || true
    wait_for 20 both_open || true; wait_traffic
    pass_if P2-05 "正規の応答に戻すと復帰（対照）" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
}

# ------------------------------------------------ session（認証の失敗と、セッションの失効）
MAC_C=02:00:00:00:00:0c
insert_hub() { # ポート A と端末 A の間に、EAPOL も通すハブ（名前空間 h）を入れ、端末 c を足す
    local s
    for s in h c; do ip netns add "$NS-$s"; in_ns "$NS-$s" ip link set lo up; done
    in_ns "$NS-a" ip link delete access0
    in_ns "$NS-h" ip link add hub type bridge stp_state 0 mcast_snooping 0 group_fwd_mask 8
    ip link add psw netns "$NS-h" type veth peer name "$PORT_A" netns "$NS-sw"
    ip link add access0 netns "$NS-a" address "$MAC_A" type veth peer name pa netns "$NS-h"
    ip link add access0 netns "$NS-c" address "$MAC_C" type veth peer name pc netns "$NS-h"
    for s in psw pa pc; do in_ns "$NS-h" ip link set "$s" master hub up; done
    in_ns "$NS-h" ip link set hub up
    in_ns "$NS-a" ip addr add "$PLAIN_A/24" dev access0
    for s in a c; do in_ns "$NS-$s" ip link set access0 up; done
}
run_session() {
    local n
    insert_hub
    start_switch "$swlog"
    start_term b
    # 認証の失敗: KaY も動かさない
    "$root/scripts/pki.sh" init "$SEC/other" >/dev/null
    cp -r "$SEC/a" "$SEC/a-bad"; cp "$SEC"/other/a/client.* "$SEC/a-bad/"
    start_term a "$SEC/a-bad"
    n=$(wc -l < "$swlog")
    menu a 1 >/dev/null; term_connect b || true
    wait_for 20 port_open b || true
    pass_if P2-09 "別の CA の証明書の A: 認可も KaY の起動もない。B は独立に成立" "A の認可 $(switch_logged "$n" 'lan-a authorized' | wc -l)、KaY の起動 $(switch_logged "$n" 'lan-a KaY started' | wc -l); $(forward_set); A の EAP 失敗 $(grep -c 'EAP-Failure' "$(console a)" || true)" \
        bash -c "[[ '$(forward_set)' != *macsec-a* && '$(forward_set)' == *macsec-b* ]] && ! tail -n +$((n + 1)) '$swlog' | grep -qE 'lan-a (authorized|KaY started)'"
    term_quit a || true
    start_term a; term_connect a || true
    wait_for 20 both_open || true; wait_traffic
    pass_if P2-09 "正規の証明書に戻すと成立（対照）" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし

    # MKA の失効の後は、同じ鍵で復帰しない。リンクを保ったまま 20 秒の不通にする
    n=$(session_of a switch)
    in_ns "$NS-a" nft -f - <<'NFT'
table netdev cut {
    chain i { type filter hook ingress device access0 priority 0; policy drop; }
    chain e { type filter hook egress device access0 priority 0; policy drop; }
}
NFT
    local ab t0=$SECONDS; wait_for 15 port_closed a || true
    local took=$((SECONDS - t0)); sleep $((took < 20 ? 20 - took : 0))
    in_ns "$NS-a" nft delete table netdev cut; t0=$SECONDS
    wait_for 45 both_open || true; wait_traffic
    pass_if P2-10 "MKA の失効（リンクは保ったまま 20 秒の不通）: 遮断し、新しいセッションで自動復帰" "約 $took 秒で遮断; セッション $n → $(session_of a switch); 復旧から約 $((SECONDS - t0)) 秒、端末の操作なし; $(forward_set)" \
        bash -c "[[ $recovered_s != なし && $took -lt 15 && '$n' != '$(session_of a switch)' ]]"

    # 使用中のポートに、正規の証明書を持つ別の MAC の端末をつなぐ。認証は通っても使わせない
    local other
    capture second-b b access0 in; capture second-br sw macsec-b out
    n=$(wc -l < "$swlog")
    mkfifo "$out/c.menu"
    ip netns exec "$NS-c" "$SUP/bin/rd-supplicant" "$SUP/etc/terminal-a.conf.example" access_if=access0 \
        macsec_addr=198.18.30.13/24 "bundle=$SEC/a" "log_dir=$out" < "$out/c.menu" > "$out/second.console" 2>&1 &
    other=$!
    exec {tfd[c]}>"$out/c.menu"
    sleep 1; printf '1\n' >&"${tfd[c]}"
    sleep 12
    in_ns "$NS-c" ping -q -c 3 -i 0.2 -W 1 "$MSEC_B" >/dev/null 2>&1 && ab=届いた || ab=届かない
    stop_captures
    local leaked; leaked=$(( $(pcap_count second-b "ether src $MAC_C") + $(pcap_count second-br "ether src $MAC_C") ))
    printf '0\n' >&"${tfd[c]}"; sleep 1; stop_pid "$other"; exec {tfd[c]}>&-; unset 'tfd[c]'
    wait_for 45 both_open || true; wait_traffic
    pass_if P2-11 "使用中のポートにつないだ 2 台目の端末: 転送しない" "2 台目の EAP 成功 $(grep -c 'final EAP success confirmed' "$out/second.console" || true) 回、$(switch_logged "$n" 'already in use' | head -1 | sed 's/.*port/port/'); 2 台目から B へ $ab、転送されたフレーム $leaked; 取り外し後の A の疎通確認まで $recovered_s 秒" \
        test "$ab/$leaked" = 届かない/0 -a "$recovered_s" != なし
}

# ------------------------------------------------ cipher（暗号スイートの不一致）
with_cipher_index() { # with_cipher_index 配布物 番号 -> テンプレートの写しのパス（試験用の設定）
    local d=$out/templates-${1##*/}-$2
    cp -r "$1/templates" "$d"; sed -i -E "s/^( *macsec_csindex=).*/\1$2/" "$d/kay.conf"
    grep -qE "^ *macsec_csindex=$2$" "$d/kay.conf" || die "cannot set the cipher index"
    echo "$d"
}
# A の転送を許さないことを約 15 秒観測する（MKA の期限 12 秒と、再認証を含む）
watch_mismatch() { # watch_mismatch ID 確認 Switch のログの開始行
    local id=$1 what=$2 n=$3 i opened=0 ready=0 ab
    for ((i = 0; i < 16; i++)); do
        port_open a && opened=$((opened + 1))
        state_is a sa-ready && ready=$((ready + 1))
        sleep 0.8
    done
    ab=$(reach a "$MSEC_B")
    pass_if "$id" "$what" "認可 $(switch_logged "$n" 'lan-a authorized' | wc -l) 回; A の転送を許した観測 $opened/16、A が sa-ready の観測 $ready/16; Switch の暗号スイート $(sw ip macsec show macsec-a | grep -o 'GCM-AES-[0-9]*'); A→B $ab; $(switch_logged "$n" 'lan-a KaY not started' | head -1 | sed 's/.*port/port/'); 端末: $(grep -ho 'MKA cipher suite is not.*\|暗号スイートが GCM-AES-256 でない' "$(console a)" | sort -u | paste -sd,)" \
        bash -c "tail -n +$((n + 1)) '$swlog' | grep 'lan-a authorized' >/dev/null && [[ $opened$ready$ab == 00届かない ]]"
}
run_cipher() {
    local n sup0 sw0
    sup0=$(with_cipher_index "$SUP" 0) sw0=$(with_cipher_index "$SW" 0)
    # 1. 端末 A だけが GCM-AES-128 の設定
    start_switch "$swlog"
    start_term a "" "template_dir=$sup0"; start_term b
    n=$(wc -l < "$swlog")
    term_connect a || true; term_connect b || true
    watch_mismatch P3-03 "端末 A だけ GCM-AES-128: 転送しない" "$n"
    pass_if P3-03 "端末 A だけ GCM-AES-128: B のリンクは独立に成立" "$(forward_set); B=$(term_state b)" only_open b a
    term_quit a || true
    start_term a; term_connect a || true; wait_for 20 both_open || true; wait_traffic
    pass_if P3-03 "A を GCM-AES-256 に戻すと成立（対照）" "$(forward_set); 許可から疎通確認まで $recovered_s 秒" test "$recovered_s" != なし
    term_disconnect a || true; stop_pid "$swpid"

    # 2. Switch の KaY だけが GCM-AES-128 の設定（仮想 NIC は GCM-AES-256）
    swlog=$out/switch-csindex0.console
    start_switch "$swlog" "template_dir=$sw0"
    n=0
    term_connect a || true
    watch_mismatch P3-04 "Switch の KaY と仮想 NIC の暗号スイートが違う: KaY を起動せず、転送しない" "$n"

    # 3. Switch が KaY もカーネルも GCM-AES-128: GCM-AES-128 の SAK が配られても使わない
    term_disconnect a || true
    sleep 1
    sw ip link delete macsec-a
    sw ip link add link lan-a name macsec-a type macsec port 1 cipher gcm-aes-128 encrypt on validate strict replay on window 0
    sw ip link set macsec-a master br0
    n=$(wc -l < "$swlog")
    capture cipher-128 sw lan-a inout
    term_connect a || true
    watch_mismatch P3-04 "Switch が GCM-AES-128 の SAK を配布: 端末は切断し、Switch も転送しない" "$n"
    stop_captures
    pass_if P3-04 "端末が暗号スイートの不一致を検出して切断" "A=$(term_state a); A が送った MACsec フレーム $(pcap_count cipher-128 "ether proto 0x88e5 and ether src $MAC_A")" \
        bash -c "grep -q 'MKA cipher suite is not GCM-AES-256' '$(console a)' && [[ $(term_state a) == disconnected && $(pcap_count cipher-128 "ether proto 0x88e5 and ether src $MAC_A") == 0 ]]"
}

# ------------------------------------------------ perf
run_perf() {
    local count=${PERF_COUNT:-50} i
    start_switch "$swlog"
    start_term a; term_connect a || die "A の認証に失敗"
    # 再認証も、再開なしの完全なハンドシェイクになる。MKA の成立は待たず、認証だけを測る
    for ((i = 1; i < count; i++)); do
        sleep 1
        inject a eapol-start --dst 01:80:c2:00:00:03 --count 1
    done
    sleep 2
    python3 -IB "$root/tests/netns/auth_perf.py" "$out" "$count"
    python3 -IB "$root/tests/netns/auth_perf.py" --summary "$out/perf.csv" | tee "$out/perf.md"
    record 性能 "認証時間（端末 A、$count 回）" 記録 "$(sed -n 1p "$out/perf.md"); RADIUS の往復 $(grep -o '結果=成功 理由=RADIUS Access-Accept。要求 [0-9]* 件' "$swlog" | grep -o '[0-9]* 件' | sort | uniq -c | tr -s ' \n' ' ')"
}

"run_$group"

# ------------------------------------------------ まとめ
trap - EXIT
cleanup
rm -f -- "$out"/*.menu  # FIFO は証跡ではなく、grep がそこで止まるため消す
evidence=()
while IFS= read -r -d '' f; do evidence+=("$f"); done < <(find "$out" -mindepth 1 -maxdepth 1 ! -name secrets -print0)
if "$root/tests/check-secrets.sh" "$SEC" "${evidence[@]}" > "$out/secret-check.txt" 2>&1; then
    record 秘密 "ログ・捕捉への秘密の混入なし（$group）" 合格 "共有秘密・秘密鍵$([[ -e $SEC/derived.key ]] && echo "・導出した MSK/CAK/KEK/ICK/SAK" || true)の値を照合"
else
    record 秘密 "ログ・捕捉への秘密の混入なし（$group）" 不合格 "$(head -c 300 "$out/secret-check.txt" | tr '\n' ' ')"
fi
rm -rf -- "$SEC"  # この実行のためだけに作った試験用の秘密
echo "終了: $(date -Is) fail=$fails insufficient=$insufficient" > "$out/done"
log summary "group=$group fail=$fails insufficient=$insufficient; results: $results"
chown -R "$owner" "$out"
(( fails == 0 && insufficient == 0 ))
