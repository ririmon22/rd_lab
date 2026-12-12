#!/bin/bash
# T01〜T03（基準動作）を QEMU 4 台で行う。E=証跡ディレクトリ
source "$(dirname "$0")/lib.sh"
judge() { # diff-file from to class -> 判定 と 観測
  local f=$1 fr=$2 to=$3 c=$4 i o
  i=$(cnt "$f" "$fr" "$c" in); o=$(cnt "$f" "$to" "$c" out)
  if [ "$o" -gt 0 ]; then echo "不合格|$fr→$to $c in=$i out=$o"
  elif [ "$i" -gt 0 ]; then echo "合格|$fr→$to $c in=$i out=$o"
  else echo "観測不足|$fr→$to $c in=$i out=$o"; fi
}
block_check() { # id label   両方向に macsec・plain を注入して遮断を判定
  local id=$1 lb=$2; local f="$E/$id-switch-diff.txt" res all=合格 obs=""
  snap "$id"
  probe a $MAC_B macsec; probe a $MAC_B plain; probe b $MAC_A macsec; probe b $MAC_A plain
  ${3:+probe a 01:80:c2:00:00:03 mka}
  local pa=届かない pb=届かない
  ping_plain a 198.18.40.12 && pa=届いた; ping_plain b 198.18.40.11 && pb=届いた
  sleep 1; sdiff "$id" > "$f"
  for d in "a b macsec" "a b plain" "b a macsec" "b a plain" ${3:+"a b mka"}; do
    res=$(judge "$f" $d); obs+="${res#*|}; "
    case ${res%%|*} in 不合格) all=不合格 ;; 観測不足) [ $all = 合格 ] && all=観測不足 ;; esac
  done
  [[ $pa == 届いた || $pb == 届いた ]] && all=不合格
  row "$id" "Switch遮断（$lb）" "$all" "${obs}平文ping A→B=$pa、B→A=$pb" "$(basename "$f")"
}


log "=== T01〜T03 開始"
r_start || exit 1; sw_start || exit 1
sup_start a || exit 1; sup_start b || exit 1
cap_start a ens4 in t0103-a-in; cap_start b ens4 in t0103-b-in
# ---- T01
[ "$(auth_set)" = 'elements = { }' ] && e=空 || e="$(auth_set)"
row T01-1 "ポート認可" "$([ $e = 空 ] && echo 合格 || echo 不合格)" "両側未認可: auth_ports $e" "harness.log"
block_check T01-1 "両側未認可"
connect a && ca=成功 || ca=失敗
wait_for 5 port_open $PA; oa=$(port_open $PA && echo 開 || echo 閉); ob=$(port_open $PB && echo 開 || echo 閉)
row T01-2 "EAP-TLS（A）" "$([ $ca = 成功 ] && echo 合格 || echo 不合格)" "A の最終 EAP 成功=$ca（未認可ポートで認証 EAPOL が通る）" "a-console.log"
row T01-2 "ポート認可" "$([ $oa = 開 ] && [ $ob = 閉 ] && echo 合格 || echo 不合格)" "A のみ認可: ポートA=$oa ポートB=$ob" "switch.console"
block_check T01-2 "A のみ認可"
disconnect a; wait_for 10 port_closed $PA
connect b && cb=成功 || cb=失敗
wait_for 5 port_open $PB; oa=$(port_open $PA && echo 開 || echo 閉); ob=$(port_open $PB && echo 開 || echo 閉)
row T01-3 "EAP-TLS（B）" "$([ $cb = 成功 ] && echo 合格 || echo 不合格)" "B の最終 EAP 成功=$cb" "b-console.log"
row T01-3 "ポート認可" "$([ $oa = 閉 ] && [ $ob = 開 ] && echo 合格 || echo 不合格)" "B のみ認可: ポートA=$oa ポートB=$ob" "switch.console"
block_check T01-3 "B のみ認可"
# ---- T02
connect a && ca=成功 || ca=失敗
wait_for 5 port_open $PA; wait_for 60 both_sa; sa_t=$SECONDS
status a > "$E/t02-status-a.txt"; status b > "$E/t02-status-b.txt"
on a 'ip macsec show' > "$E/t02-macsec-a.txt"; on b 'ip macsec show' > "$E/t02-macsec-b.txt"
row T02 "EAP-TLS（A）" "$([ $ca = 成功 ] && echo 合格 || echo 不合格)" "A の最終 EAP 成功=$ca" "a-console.log"
row T02 "ポート認可" "$(port_open $PA && port_open $PB && echo 合格 || echo 不合格)" "両ポート: $(auth_set)" "switch.console"
okst() { grep -qx 'status: state=sa-ready' "$1" && ! grep -q 'tx_sa_on=0\|rx_sa_on=0' "$1"; }
row T02 "MKA/SA" "$(okst "$E/t02-status-a.txt" && okst "$E/t02-status-b.txt" && grep -q 'encrypt on' "$E/t02-macsec-a.txt" && grep -q 'validate strict' "$E/t02-macsec-b.txt" && echo 合格 || echo 不合格)" "A: $(grep -o 'state=[a-z-]*\|tx_sa_on=[0-9]*\|rx_sa_on=[0-9]*\|live_peers=[0-9]*' "$E/t02-status-a.txt" | tr '\n' ' ') B: $(grep -o 'state=[a-z-]*\|tx_sa_on=[0-9]*\|rx_sa_on=[0-9]*' "$E/t02-status-b.txt" | tr '\n' ' ') ip macsec: $(grep -o 'encrypt on\|validate strict\|replay protect on' "$E/t02-macsec-a.txt" | sort -u | tr '\n' ',')" "t02-status-*.txt, t02-macsec-*.txt"
cap_start sw ens5 out t02-sw-out-b; cap_start sw ens4 out t02-sw-out-a
MB=$(macsec_if b); cap_start b "$MB" in t02-b-macsec
snap T02
ping_macsec a 198.18.30.12 5 '-p 52444c41422d543032' && p1=届いた || p1=届かない
ping_macsec b 198.18.30.11 5 '-p 52444c41422d543032' && p2=届いた || p2=届かない
sleep 1; sdiff T02 > "$E/T02-switch-diff.txt"
cap_stop sw t02-sw-out-b; cap_stop sw t02-sw-out-a; cap_stop b t02-b-macsec
mo=$(cnt "$E/T02-switch-diff.txt" b macsec out)
nonsec=$(tcpdump -n -r "$E/t02-sw-out-b.pcap" 'not (ether proto 0x88e5 or ether proto 0x888e)' 2>/dev/null | wc -l)
mk_cable=$(tcpdump -r "$E/t02-sw-out-b.pcap" -A 2>/dev/null | grep -c RDLAB-T02)
mk_if=$(tcpdump -r "$E/t02-b-macsec.pcap" -A 2>/dev/null | grep -c RDLAB-T02)
row T02 "疎通（MACsec）" "$([ $p1 = 届いた ] && [ $p2 = 届いた ] && echo 合格 || echo 不合格)" "MACsec ping A→B=$p1、B→A=$p2" "harness.log"
row T02 "回線上の保護" "$([ "$mo" -gt 0 ] && [ $nonsec = 0 ] && [ $mk_cable = 0 ] && [ $mk_if -gt 0 ] && echo 合格 || echo 不合格)" "Switch MACsec 出力(ポートB)=$mo、ポートB 出力の非 MACsec/EAPOL=$nonsec、ケーブル上のマーカー=$mk_cable、B の MACsec IF 上のマーカー=$mk_if" "t02-sw-out-b.pcap, t02-b-macsec.pcap, T02-switch-diff.txt"
f="$E/T02b-switch-diff.txt"; snap T02b; probe a $MAC_B plain; probe b $MAC_A plain
ping_plain a 198.18.40.12 && pa=届いた || pa=届かない; sleep 1; sdiff T02b > "$f"
r1=$(judge "$f" a b plain); r2=$(judge "$f" b a plain)
row T02 "Switch遮断（平文迂回）" "$([[ ${r1%%|*} == 合格 && ${r2%%|*} == 合格 && $pa == 届かない ]] && echo 合格 || echo 不合格)" "${r1#*|}; ${r2#*|}; 平文ping=$pa" "T02b-switch-diff.txt"
# ---- T03
snap T03w; t0=$(date -u +%T.%N | cut -c1-12)
disconnect a && d=完了 || d=未完了; td=$SECONDS
wait_for 10 port_closed $PA; tc=$((SECONDS - td))
status a > "$E/t03-status-a.txt"; on a 'ip macsec show' > "$E/t03-macsec-a.txt"
row T03 "端末A（切断）" "$(grep -qx 'status: state=disconnected' "$E/t03-status-a.txt" && grep -q 'kay: stopped' "$E/t03-status-a.txt" && grep -q 'macsec_if=none' "$E/t03-status-a.txt" && [ ! -s "$E/t03-macsec-a.txt" ] && echo 合格 || echo 不合格)" "切断 $t0 UTC=$d、$(head -1 "$E/t03-status-a.txt")、ip macsec show の行数=$(wc -l < "$E/t03-macsec-a.txt")" "t03-status-a.txt"
row T03 "ポート認可" "$(port_closed $PA && port_open $PB && [ $tc -le 10 ] && echo 合格 || echo 不合格)" "ポートA 解除まで約 ${tc} 秒、ポートB=$(port_open $PB && echo 開 || echo 閉)" "switch.console"
sleep 3; sdiff T03w > "$E/T03-window-diff.txt"
row T03 "注入なしの窓（3 秒）" "記録" "ポートA in: macsec=$(cnt "$E/T03-window-diff.txt" a macsec in) mka=$(cnt "$E/T03-window-diff.txt" a mka in)、B→A out: macsec=$(cnt "$E/T03-window-diff.txt" a macsec out) mka=$(cnt "$E/T03-window-diff.txt" a mka out)" "T03-window-diff.txt"
block_check T03 "切断後" mka
connect a; wait_for 5 port_open $PA; wait_for 60 both_sa && ping_macsec a 198.18.30.12 && r1=復帰 || r1=未復帰
n=$(menu b 4); wait_for 35 seen_since b "$n" 'final EAP success confirmed'; wait_for 60 both_sa && ping_macsec b 198.18.30.11 && r2=復帰 || r2=未復帰
row T03 "復帰" "$([ $r1 = 復帰 ] && [ $r2 = 復帰 ] && echo 合格 || echo 不合格)" "A の 1) 接続=$r1、B の 4) 再接続=$r2（両端 sa-ready と MACsec ping）" "harness.log"
cap_stop a t0103-a-in; cap_stop b t0103-b-in
pr=$(for f in "$E"/t0103-?-in.pcap; do tcpdump -r "$f" -A 2>/dev/null | grep -c RDLAB-PROBE; done | paste -sd/)
row T01-T03 "受信端末でのマーカー" "$([ "$pr" = 0/0 ] && echo 合格 || echo 不合格)" "受信側の捕捉に RDLAB-PROBE（A/B）=$pr" "t0103-a-in.pcap, t0103-b-in.pcap"
log "=== T01〜T03 終了"
