#!/usr/bin/env bash
# 名前空間専用。製品のコードや認可規則は変更しない。PASS 判定は人が行う。
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/env.sh"
umask 022
die() { echo "ERROR: $*" >&2; exit 1; }
run() { printf '+ '; printf '%q ' "$@"; echo; "$@"; }
[[ $EUID == 0 ]] || die "sudo bash scripts/lab.sh ... または sudo -s で実行"
[[ -d $T ]] || die "export.sh で scripts を配備してください"
[[ $LAB =~ ^/[a-zA-Z0-9_./-]+$ ]] || die "英数字・_・-・. の作業パスを使用してください（既存補助ツールの制約）"
OWNER=/run/rd-lab-manual-owner
SOCKET=rd-lab-manual
tm() { tmux -L "$SOCKET" "$@"; }
names=(rd-a rd-b rd-sw rd-r)
exists() { ip netns list | awk '{print $1}' | grep -Fxq "$1"; }
owned() { [[ -f $OWNER/path && $(cat "$OWNER/path") == "$LAB" ]]; }
guard() { owned || die "この作業DIRの名前空間ではありません。setup を実施してください"; }
fix_owner() {
    if [[ -n ${SUDO_UID:-} && -n ${SUDO_GID:-} ]]; then
        chown -R "$SUDO_UID:$SUDO_GID" "$@"
    fi
}
role_info() {
    case "$1" in
        radius) NSROLE=rd-r; BIN=$LAB/rd-radius/bin/rd-radius; CFG=$CONF/radius.conf ;;
        switch) NSROLE=rd-sw; BIN=$LAB/rd-switch/bin/rd-switch; CFG=$CONF/switch.conf ;;
        A|a) NSROLE=rd-a; BIN=$LAB/rd-supplicant/bin/rd-supplicant; CFG=$CONF/terminal-a.conf ;;
        B|b) NSROLE=rd-b; BIN=$LAB/rd-supplicant/bin/rd-supplicant; CFG=$CONF/terminal-b.conf ;;
        *) die "role: radius / switch / A / B" ;;
    esac
    ROLE=$1; [[ $ROLE != a && $ROLE != b ]] || ROLE=${ROLE^^}
}
role_pids() {
    local pid
    for pid in $(ip netns pids "$NSROLE"); do
        [[ $(cat "/proc/$pid/comm" 2>/dev/null || :) == "${BIN##*/}" ]] && echo "$pid"
    done
    return 0
}
pane() { printf 'lab:%s.0' "$ROLE"; }
setup() {
    local r n
    for r in radius switch supplicant; do
        [[ -x $LAB/rd-$r/bin/rd-$r ]] || die "配置不足: rd-$r/bin/rd-$r"
    done
    for n in ip nft tcpdump tmux python3 openssl modprobe ping; do command -v "$n" >/dev/null || die "不足: $n"; done
    if [[ -e $OWNER ]] && ! owned; then die "別の試験環境が使用中"; fi
    if ! owned; then
        for n in "${names[@]}" rd-plain; do exists "$n" && die "他の環境の名前空間が存在: $n"; done
    fi
    mkdir -p "$CONF" "$LOG" "$RUN" "$EV"
    if [[ ! -e $CONF/secrets ]]; then run bash "$RD/scripts/pki.sh" init "$CONF/secrets"; fi
    if [[ ! -e $CONF/variants ]]; then run bash "$T/mkvariants.sh" "$CONF/secrets" "$CONF/variants"; fi
    # 設定変更を保持。初回だけ設定例から作る。
    for r in radius switch terminal-a terminal-b; do
        local dir=$r; [[ $r != terminal-* ]] || dir=supplicant
        if [[ ! -e $CONF/$r.conf ]]; then
            run cp "$LAB/rd-$dir/etc/$r.conf.example" "$CONF/$r.conf"
            sed -i -e "s|/etc/rd_lab/secrets|$CONF/secrets|g" -e "s|/var/log/rd_lab|$LOG|g" -e "s|/run/rd_lab|$RUN|g" "$CONF/$r.conf"
            case $r in
                radius) sed -i 's/^listen_if=.*/listen_if=ctl-r/' "$CONF/$r.conf" ;;
                switch) sed -i -e 's/^port_a=.*/port_a=lan-a/' -e 's/^port_b=.*/port_b=lan-b/' -e 's/^radius_if=.*/radius_if=ctl-sw/' "$CONF/$r.conf" ;;
                terminal-*) sed -i 's/^access_if=.*/access_if=access0/' "$CONF/$r.conf" ;;
            esac
        fi
    done
    fix_owner "$LOG" "$EV"
    # config の秘密・変種の権限は変更しない。設定ファイルのみ操作ユーザーに戻す。
    if [[ -n ${SUDO_UID:-} ]]; then chown "$SUDO_UID:$SUDO_GID" "$CONF" "$CONF"/*.conf "$RUN"; fi
    if owned; then
        for n in "${names[@]}"; do exists "$n" || die "環境が不完全。lab.sh stop の後に再実行"; done
        echo "既に構築済み"; return
    fi
    for n in "${names[@]}" rd-plain; do exists "$n" && die "他の環境の名前空間が存在: $n"; done
    mkdir "$OWNER" || die "別の試験環境が使用中"
    printf '%s\n' "$LAB" > "$OWNER/path"
    # 途中で失敗した場合も、このDIRの stop で片付け可能。
    run modprobe macsec
    for n in "${names[@]}"; do run ip netns add "$n"; run ip -n "$n" link set lo up; done
    run ip link add access0 netns rd-a address "$A_MAC" type veth peer name lan-a netns rd-sw
    run ip link add access0 netns rd-b address "$B_MAC" type veth peer name lan-b netns rd-sw
    run ip link add ctl-sw netns rd-sw type veth peer name ctl-r netns rd-r
    for n in 'rd-a access0' 'rd-b access0' 'rd-sw lan-a' 'rd-sw lan-b' 'rd-sw ctl-sw' 'rd-r ctl-r'; do
        read -r ns ifc <<< "$n"; run ip -n "$ns" link set "$ifc" up
    done
    run ip -n rd-sw addr add 192.0.2.2/24 dev ctl-sw
    run ip -n rd-r addr add 192.0.2.1/24 dev ctl-r
    run ip -n rd-a addr add "$A_PLAIN/24" dev access0
    run ip -n rd-b addr add "$B_PLAIN/24" dev access0
    run ip netns exec rd-sw ping -c 1 -W 2 192.0.2.1
}
dashboard() {
    if ! tm has-session -t lab 2>/dev/null; then
        run tm new-session -d -s lab -n radius -c "$LAB" bash
        for r in switch A B; do run tm new-window -d -t lab -n "$r" -c "$LAB" bash; done
        tm set-window-option -g allow-rename off
        tm set-window-option -g automatic-rename off
    fi
}
start_role() {
    role_info "$1"; shift
    [[ -z $(role_pids) ]] || die "$ROLE は起動済み"
    dashboard
    local command=() line needle i
    command=(ip netns exec "$NSROLE")
    [[ $ROLE != radius ]] || command+=(env FR_LIBRARY_PATH=/nonexistent)
    # 環境変数により cycle.py 等の観測先も作業DIRに一致する。
    command+=("$BIN" "$CFG" "$@")
    printf -v line '%q ' "${command[@]}"
    printf '+ %s\n' "$line"
    tm send-keys -t "$(pane)" C-u
    tm send-keys -t "$(pane)" -l "clear; $line"
    tm send-keys -t "$(pane)" Enter
    case $ROLE in radius) needle='Ready to process requests';; switch) needle='ready: embedded hostapd';; *) needle='state=disconnected';; esac
    for ((i=0;i<100;i++)); do
        if [[ -n $(role_pids) ]] && tm capture-pane -pt "$(pane)" | grep -Fq "$needle"; then
            echo "$ROLE: $needle"; return
        fi
        sleep .2
    done
    tm capture-pane -pt "$(pane)" >&2
    die "$ROLE の起動を確認できない。logs または attach で確認"
}
signal_role() {
    local sig=$1 p; shift; role_info "$1"
    case $sig in TERM|INT|KILL|STOP|CONT) ;; *) die "不正な signal";; esac
    for p in $(role_pids); do run kill "-$sig" "$p"; done
}
menu() {
    role_info "$1"
    [[ $ROLE == A || $ROLE == B ]] || die "端末のみ"
    [[ -n $(role_pids) ]] || die "$ROLE が起動していない"
    [[ $2 =~ ^[0-4]$ ]] || die "メニュー: 0〜4"
    # cycle.py 等が独自起動した端末には送らない。pane の子プロセスかを確認。
    local shellpid p parent ok=0
    shellpid=$(tm display-message -pt "$(pane)" '#{pane_pid}')
    for p in $(role_pids); do
        parent=$(ps -o ppid= -p "$p" | tr -d ' ')
        [[ $parent != "$shellpid" ]] || ok=1
    done
    ((ok)) || die "tmux管理外の端末。手動で操作してください"
    run tm send-keys -t "$(pane)" "$2" Enter
}
begin() {
    [[ $1 =~ ^TC-(FUN|SEC|REL|PRF)-[0-9]{3}(-[a-zA-Z0-9_-]+)?$ ]] || die "試験IDを指定"
    mkdir -p "$EV/$1"
    if [[ ! -e $EV/$1/start.txt ]]; then date -u +%FT%TZ > "$EV/$1/start.txt"; fi
    fix_owner "$EV/$1"
    echo "$EV/$1"
}
collect() {
    local e=$EV/$1 f
    [[ $1 =~ ^TC-(FUN|SEC|REL|PRF)-[0-9]{3}(-[a-zA-Z0-9_-]+)?$ && -d $e ]] || die "begin で証跡DIRを作ってください"
    # 最新ファイルだけでなく現時点のログ一式を保存。再試行は別ID。
    mkdir -p "$e/role-logs"
    for f in "$LOG"/*.log "$RUN/radius/decisions.log"; do [[ ! -f $f ]] || cp -p "$f" "$e/role-logs/"; done
    { cat "$RD/source-commit.txt"; for f in "$LAB"/rd-{radius,switch,supplicant}/VERSION; do [[ ! -f $f ]] || cat "$f"; done; uname -r; ip -V; } > "$e/versions.txt"
    sha256sum "$LAB"/rd-{radius,switch,supplicant}/bin/rd-* > "$e/binaries.sha256"
    date -u +%FT%TZ > "$e/end.txt"
    bash "$RD/tests/check-secrets.sh" "$CONF/secrets" "$e"
    fix_owner "$e" "$LOG"
}
status() {
    local n
    for n in A B; do
        role_info "$n"
        if [[ -n $(role_pids) ]]; then menu "$n" 2 || :; sleep .4; tm capture-pane -pt "$(pane)" | tail -15; else echo "$n: stopped"; fi
    done
    for n in rd-a rd-b rd-sw; do
        echo "===== $n ====="
        run ip -n "$n" -br link
        run ip netns exec "$n" ip -s macsec show
    done
    run ip netns exec rd-sw nft list set bridge rd_lab forward_ports || :
    run ip netns exec rd-sw bash "$OBS" show || :
}
stop() {
    guard
    local n pid
    # 停止中のプロセスも終了できるようにする。名前空間内だけに限定する。
    for n in A B; do role_info "$n"; if exists "$NSROLE"; then menu "$n" 3 || :; fi; done
    sleep 1
    for n in "${names[@]}" rd-plain; do
        if exists "$n"; then
            for pid in $(ip netns pids "$n"); do kill -CONT "$pid" 2>/dev/null || :; kill -TERM "$pid" 2>/dev/null || :; done
        fi
    done
    sleep 2
    tm kill-session -t lab 2>/dev/null || :
    for n in "${names[@]}" rd-plain; do
        if exists "$n"; then
            for pid in $(ip netns pids "$n"); do kill -KILL "$pid" 2>/dev/null || :; done
            run ip netns del "$n"
        fi
    done
    rm -f "$OWNER/path"; rmdir "$OWNER"
    fix_owner "$LOG" "$EV"
    echo "停止完了。config / logs / evidence は保持"
}
cmd=${1:-help}; shift || :
case $cmd in
    help) echo 'setup | start [ROLE [KEY=VALUE...]] | attach | connect A/B/both | disconnect A/B/both | reconnect A/B | menu A/B 0..4 | signal ROLE TERM/INT/KILL/STOP/CONT | status | logs [ROLE] | begin TC-ID | collect TC-ID | stop | reset' ;;
    setup) setup ;;
    begin) begin "${1:?TC-ID}" ;;
    collect) collect "${1:?TC-ID}" ;;
    *) guard
       case $cmd in
           start) if (($#)); then start_role "$@"; else for r in radius switch B A; do start_role "$r"; done; fi ;;
           attach) exec tmux -L "$SOCKET" attach -t lab ;;
           connect|disconnect|reconnect) case $cmd in connect) num=1;; disconnect) num=3;; reconnect) num=4;; esac
               if [[ ${1:-} == both ]]; then menu B "$num"; menu A "$num"; else menu "${1:?A/B}" "$num"; fi ;;
           menu) menu "${1:?A/B}" "${2:?番号}" ;;
           signal) signal_role "${2:?signal}" "${1:?role}" ;;
           status) status ;;
           logs) if [[ $# == 0 ]]; then ls -lt "$LOG"; else role_info "$1"; tm capture-pane -pt "$(pane)" -S -200; fi ;;
           stop) stop ;;
           reset) stop; setup; for r in radius switch B A; do start_role "$r"; done ;;
           *) die "unknown: $cmd";;
       esac ;;
esac
