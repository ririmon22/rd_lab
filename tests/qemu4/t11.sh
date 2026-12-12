#!/bin/bash
# T11 接続中の SAK 世代交代（MKA による SAK の更新）と、対照の再接続による MKA の再確立。
# 契機: wpa_supplicant 2.12 の KaY の PN 枯渇（鍵サーバーは、送信 SA の次の PN（カーネルから読む）が
# pn_exhaustion = 0xC0000000 を超えると新しい SAK を作って配る）。通常の通信で到達するには約 32 億フレームが
# 要るので、試験では鍵サーバー（端末 A）のカーネルの送信 SA の次の PN を `ip macsec set ... tx sa <AN> pn`
# で 0xC0000100 に進める。ソフトウェア（rd-supplicant、wpa_supplicant、カーネル）は変えない。
# 観測: 両端の `ip macsec show` の 0.2 秒ごとの記録（AN、PN、鍵識別子 KI、状態）、両端の OSS ログと事象ログ、
# 連続 ping（A→B と B→A、0.05 秒間隔）、Switch の出力側の捕捉（ケーブル上の AN）、受信統計（SA ごと）。
source "$(dirname "$0")/lib.sh"
PNX=3221225728          # 0xC0000100
DUR=${DUR:-40}          # 記録の長さ（秒）。変更は記録開始の 8 秒後
trace_start() { # guest IF  0.2 秒ごとに時刻と ip macsec show を記録する
  printf '%s\n' '#!/bin/sh' 'i=0; while [ $i -lt $2 ]; do echo "@ $(date -u +%T.%N)"; ip macsec show "$1"; sleep 0.2; i=$((i + 1)); done' | on "$1" 'cat > /var/tmp/sa-trace.sh'
  on "$1" "sudo pkill -f 'sa-trace.s[h]'; sudo rm -f /var/tmp/t11-sa-trace.txt"   # pkill と起動は別の ssh で（自分のコマンド行に一致させない）
  on "$1" "setsid sh /var/tmp/sa-trace.sh $2 $((DUR * 5)) > /var/tmp/t11-sa-trace.txt 2>&1 </dev/null &"; }
flow_start() { on "$1" "sudo rm -f /var/tmp/flow.txt; sudo setsid sh -c 'ping -D -n -i 0.05 -c $(( (DUR - 4) * 20 )) -W 1 -I $2 $3 > /var/tmp/flow.txt 2>&1' </dev/null >/dev/null 2>&1 &"; }
ifidx() { on "$1" "cat /sys/class/net/$2/ifindex 2>/dev/null || echo なし"; }
wpalog() { on "$1" "sudo sh -c 'cat \$(ls -t /var/log/rd_lab/supplicant-*-wpa-*.log | head -1)'" | awk -F': ' '{t=$1; sub(/^[0-9]+\./, "", t); cmd="date -u -d @" int($1) " +%T"; cmd | getline h; close(cmd); print h "." substr(t,1,3) " " substr($0, index($0, ": ") + 2)}'; }
evs() { on "$1" "grep -h '事象' /var/tmp/console.log" | sed 's/^> //' | awk -v s="$2" 'substr($1, 12, 8) >= s' | sed 's/^[0-9-]*T\([0-9:]*\.[0-9]\{3\}\)[0-9]* /\1 /'; }
phase() { # id label [action-func]  記録・連続通信の間に action を行う
  local id=$1 label=$2 act=$3 t0
  local MSA MSB; MSA=$(macsec_if a) MSB=$(macsec_if b)
  mstat a $id-pre-a-ms; mstat b $id-pre-b-ms; ia0=$(ifidx a $MSA) ib0=$(ifidx b $MSB); dn0=$(decisions | grep -c .)
  cap_start sw $PB out $id-sw-out-b; cap_start sw $PA out $id-sw-out-a
  trace_start a $MSA; trace_start b $MSB; sleep 0.5
  flow_start a $MSA $IPB; flow_start b $MSB $IPA
  t0=$(date -u +%T); T0=$t0; log "$id 記録開始 $t0"; sleep 8
  TACT=$(date -u +%T.%3N); $act; log "$id $label $TACT"
  sleep $(( DUR - 8 )); sleep 2
  cap_stop sw $id-sw-out-b; cap_stop sw $id-sw-out-a
  for g in a b; do on $g 'cat /var/tmp/t11-sa-trace.txt' > "$E/$id-$g-sa-trace.txt"; on $g 'cat /var/tmp/flow.txt' > "$E/$id-$g-flow.txt"; done
  MSA2=$(macsec_if a) MSB2=$(macsec_if b)
  mstat a $id-post-a-ms; mstat b $id-post-b-ms; ia1=$(ifidx a $MSA2) ib1=$(ifidx b $MSB2); dn1=$(decisions | grep -c .)
  for g in a b; do python3 -I "$MF" trace "$E/$id-$g-sa-trace.txt" > "$E/$id-$g-sa-changes.txt"; python3 -I "$MF" pingstat "$E/$id-$g-flow.txt" > "$E/$id-$g-flow-stat.txt"; done
  python3 -I "$MF" an "$E/$id-sw-out-b.pcap" $MAC_A > "$E/$id-wire-a2b.txt"; python3 -I "$MF" an "$E/$id-sw-out-a.pcap" $MAC_B > "$E/$id-wire-b2a.txt"
  wpalog a > "$E/$id-a-oss.log"; wpalog b > "$E/$id-b-oss.log"
  { echo "# $id 時刻（UTC）の対応。$label=$TACT"; for g in a b; do local gu=${g^^}
      awk -v s="$t0" -v g="$gu" '$1 >= s {print $1, "[" g " OSS]", substr($0, index($0, " ") + 1)}' "$E/$id-$g-oss.log"
      evs $g "$t0" | awk -v g="$gu" '{print $1, "[" g " 事象]", substr($0, index($0, " ") + 1)}'
      awk -v g="$gu" '{print $1, "[" g " SA]", substr($0, index($0, " ") + 1)}' "$E/$id-$g-sa-changes.txt"; done
    awk '{t=$3; sub(/^最初=/, "", t); print t, "[A→B 回線上]", $0}' "$E/$id-wire-a2b.txt"
    awk '{t=$3; sub(/^最初=/, "", t); print t, "[B→A 回線上]", $0}' "$E/$id-wire-b2a.txt"
  } | sort > "$E/$id-timeline.txt"
}
pnset() { local an; an=$(on a "ip macsec show $(macsec_if a)" | sed -n 's/.*TXSC: .* on SA \([0-3]\).*/\1/p'); echo "$an" > "$E/T11-old-an.txt"
  on a "sudo ip macsec set $(macsec_if a) tx sa $an pn $PNX on" && on a "ip macsec show $(macsec_if a)" > "$E/T11-after-pnset-a.txt"; }
reconnect_b() { menu b 4 >/dev/null; }
txan() { sed -n 's/.*TXSC: .* on SA \([0-3]\).*/\1/p' "$E/$1.txt"; }
sa_line() { awk -v sec="$2" -v an="$3" '$1 ~ /^(TXSC|RXSC):/ {s=substr($1,1,2)} s == sec && $1 == an ":" && /PN/ {gsub(",",""); print "PN=" $3 " state=" $5 " KI=" substr($7,1,8) "…" substr($7,25,8)}' "$E/$1.txt"; }
rxok() { tr ' ' '\n' < "$E/$1.kv" | sed -n "s/^rxsa$2.InPktsOK=//p"; }

log "=== T11 開始"
lab_ready || { collect T11; exit 1; }
on a "ip macsec show $(macsec_if a)" | grep -q 'TXSC' || exit 1
role=$(status a | grep -o 'key_server=[a-z]*'); roleb=$(status b | grep -o 'key_server=[a-z]*')
row T11 "使用している実装と契機" 記録 "$(on a 'cat /opt/rd-supplicant/VERSION'): 組み込み wpa_supplicant 2.12（KaY: src/pae/ieee802_1x_kay.c）。カーネル $(on a 'uname -r') の macsec（offload なし）、iproute2 $(on a 'ip -V' | grep -o 'iproute2-[0-9.]*')。SAK の更新契機は (1) PN 枯渇（送信・受信の最小 PN が 0xC0000000 を超える）、(2) 鍵サーバーの再選出・参加者の変化、(3) ieee802_1x_kay_new_sak()（2.12 では呼び出し元がない）。採用: (1)。鍵サーバーの送信 SA の次の PN を ip macsec で 0xC0000100 に進めて到達を早める（試験用の操作。ソフトウェアの変更なし）。鍵サーバー: A $role、B $roleb" "t11.sh の冒頭、OSS のソース"

# ---- T11 接続中の世代交代
phase T11 "PN を 0xC0000100 に設定" pnset
oan=$(cat "$E/T11-old-an.txt"); nan_a=$(txan T11-post-a-ms); nan_b=$(txan T11-post-b-ms); oan_b=$(txan T11-pre-b-ms)
ka0=$(sa_line T11-pre-a-ms TX "$oan"); ka1=$(sa_line T11-post-a-ms TX "$nan_a"); kb0=$(sa_line T11-pre-b-ms TX "$oan_b"); kb1=$(sa_line T11-post-b-ms TX "$nan_b")
rb1=$(sa_line T11-post-b-ms RX "$nan_a"); ra1=$(sa_line T11-post-a-ms RX "$nan_b")
okb=$(rxok T11-post-b-ms "$nan_a"); oka=$(rxok T11-post-a-ms "$nan_b")
oldleft=$(( $(grep -c "^ *$oan: PN" "$E/T11-post-a-ms.txt") + $(grep -c "^ *$oan_b: PN" "$E/T11-post-b-ms.txt") ))
exh=$(grep -c 'OLPN exhaustion\|LLPN exhaustion\|Peer LPN exhaustion' "$E/T11-a-oss.log")
kinew_a=$(sed 's/.*KI=\([^ ]*\).*/\1/' <<<"$ka1"); kiold_a=$(sed 's/.*KI=\([^ ]*\).*/\1/' <<<"$ka0")
[ "${kinew_a%%…*}" = "${kiold_a%%…*}" ] && mi="MI の先頭 4 バイトは同じ（${kinew_a%%…*}。同じ鍵サーバーの参加者による更新）" || mi="MI が変わった（${kiold_a%%…*} → ${kinew_a%%…*}）"
nsw=$(grep -c 'TX使用中' "$E/T11-a-sa-changes.txt")
wa=$(paste -sd'；' "$E/T11-wire-a2b.txt"); wb=$(paste -sd'；' "$E/T11-wire-b2a.txt")
fa=$(cat "$E/T11-a-flow-stat.txt"); fb=$(cat "$E/T11-b-flow-stat.txt")
eap=$(evs a "$T0" | grep -c '段階=EAP\|段階=接続\|段階=切断'); eapb=$(evs b "$T0" | grep -c '段階=EAP\|段階=接続\|段階=切断')
row T11 "契機の発生" "$([ "$exh" -ge 1 ] && echo 確認済み || echo 観測不足)" "A の送信 SA（AN$oan）の次の PN を $PNX（0xC0000100）に設定（$TACT UTC）。A の OSS ログ: $(grep 'exhaustion\|Life time' "$E/T11-a-oss.log" | paste -sd'／')" "T11-a-oss.log, T11-after-pnset-a.txt"
row T11 "新 SA への切り替え" "$([ "$nan_a" != "$oan" ] && [ "$nan_b" != "$oan_b" ] && [ -n "$kinew_a" ] && [ "$kinew_a" != "$kiold_a" ] && [ "${okb:-0}" -gt 0 ] && [ "${oka:-0}" -gt 0 ] && [ -n "$rb1" ] && [ -n "$ra1" ] && echo 合格 || echo 観測不足)" "A の送信: AN$oan（$ka0）→ AN$nan_a（$ka1）。B の送信: AN$oan_b（$kb0）→ AN$nan_b（$kb1）。新 SA の受信: B の RX AN$nan_a（$rb1）InPktsOK=$okb、A の RX AN$nan_b（$ra1）InPktsOK=$oka。KN ${kiold_a##*…} → ${kinew_a##*…}、$mi。回線上 A→B: $wa。B→A: $wb" "T11-{pre,post}-{a,b}-ms.txt, T11-{a,b}-sa-changes.txt, T11-wire-*.txt"
row T11 "旧 SA の退役" "$([ "$oldleft" = 0 ] && echo 合格 || echo 観測不足)" "記録の終わりに旧 AN（A の AN$oan、B の AN$oan_b）の SA は両端とも残っていない（残り $oldleft）。両端の SA の変化: A: $(paste -sd'／' "$E/T11-a-sa-changes.txt" | sed 's/ TX使用中=/ TX=/g')　B: $(paste -sd'／' "$E/T11-b-sa-changes.txt" | sed 's/ TX使用中=/ TX=/g')" "T11-{a,b}-sa-changes.txt, T11-post-*-ms.txt"
row T11 "通信への影響" "$(grep -q ' 欠落=0 ' <<<"$fa" && grep -q ' 欠落=0 ' <<<"$fb" && echo 合格 || echo 記録)" "連続 ping（0.05 秒間隔、変更の 8 秒前から）A→B: $fa。B→A: $fb" "T11-{a,b}-flow.txt, T11-{a,b}-flow-stat.txt"
row T11 "再接続・再認証との区別" "$([ "$eap" = 0 ] && [ "$eapb" = 0 ] && [ "$ia0" = "$ia1" ] && [ "$ib0" = "$ib1" ] && [ "$dn0" = "$dn1" ] && echo 確認済み || echo 観測不足)" "記録の間の EAP・接続・切断の事象 A/B=$eap/$eapb、RADIUS の判定行 $dn0 → $dn1、MACsec IF の ifindex A $ia0 → $ia1、B $ib0 → $ib1（作り直されていない）" "T11-timeline.txt"

# ---- 対照: B の再接続（EAP-TLS の再認証と MKA の再確立）
phase T11R "B で 4) 再接続" reconnect_b
wait_for 60 both_sa
rpre=$(paste -sd'／' "$E/T11R-b-sa-changes.txt" | sed 's/ TX使用中=/ TX=/g' | cut -c1-900)
eapR=$(grep -c '\[B 事象\].*段階=EAP-TLS.*結果=成功' "$E/T11R-timeline.txt")
row T11R "対照（再接続による MKA の再確立）" 記録 "B の 4) 再接続（$TACT）: B の EAP-TLS 成功の事象 $eapR 件、RADIUS の判定行 $dn0 → $dn1、B の MACsec IF の ifindex $ib0 → $ib1、A $ia0 → $ia1。B の SA の変化: $rpre。連続 ping A→B: $(cat "$E/T11R-a-flow-stat.txt")。B→A: $(cat "$E/T11R-b-flow-stat.txt")" "T11R-timeline.txt, T11R-*"
lab_unneigh; collect T11
log "=== T11 終了"
