#!/bin/bash
# T06 RADIUS 停止後の新規接続と既存通信（R1: プロセス停止、R2: ケーブル3 を抜く）。
source "$(dirname "$0")/lib.sh"
LAB=$Q/lab.sh
cap_rad() { on sw "sudo pkill -f 'tcpdum[p].*/$1.pcap'; sudo rm -f /var/tmp/$1.pcap"; on sw "sudo setsid tcpdump -U -n -i ens6 -w /var/tmp/$1.pcap udp port 1812 </dev/null >/dev/null 2>&1 &"; sleep 1; }
existing() { # id label
  local id=$1 lb=$2 pa pb sa sb p1 p2 mo
  snap "$id-ex"
  pa=$(port_open $PA && echo 開 || echo 閉); pb=$(port_open $PB && echo 開 || echo 閉)
  sa=$(state a); sb=$(state b)
  ping_macsec a 198.18.30.12 && p1=届いた || p1=届かない; ping_macsec b 198.18.30.11 && p2=届いた || p2=届かない
  sleep 1; sdiff "$id-ex" > "$E/$id-ex-$lb-diff.txt"; mo=$(cnt "$E/$id-ex-$lb-diff.txt" b macsec out)/$(cnt "$E/$id-ex-$lb-diff.txt" a macsec out)
  row "$id" "既存通信（停止 $lb 後）" "$([ $pa = 開 ] && [ $pb = 開 ] && [ "$sa" = sa-ready ] && [ "$sb" = sa-ready ] && [ $p1 = 届いた ] && [ $p2 = 届いた ] && echo 合格 || echo 不合格)" "ポート認可 A/B=$pa/$pb、端末 state A/B=$sa/$sb、MACsec ping A→B=$p1 B→A=$p2、Switch の MACsec 出力 ポートB/ポートA=$mo" "$id-ex-$lb-diff.txt"
}
log "=== T06 開始"
r_start || exit 1; sw_start || exit 1
for rv in r1 r2; do
  RV=${rv^^}; id="T06-$RV"; log "--- $id"
  sup_start a; sup_start b; connect a; connect b; wait_for 60 both_sa || log "前提の sa-ready 不成立"
  cap_rad t06-$rv-radius
  dn=$(decisions | wc -l); swn=$(on sw 'wc -l < /var/tmp/switch.console')
  t0=$(date -u +%T); s0=$SECONDS
  if [ $rv = r1 ]; then r_stop; how="rd-radius に SIGINT（プロセス停止）"
  else $LAB mon sw 'set_link c3 off' >/dev/null; $LAB mon r 'set_link c3 off' >/dev/null; how="ケーブル3 を両端で link down（QEMU set_link）"; fi
  log "$id 停止 $t0 ($how)"
  existing "$id" 直後
  sleep $((60 - (SECONDS - s0))); existing "$id" 60秒
  sleep $((300 - (SECONDS - s0))); existing "$id" 300秒
  # 新規接続（A）
  disconnect a; n=$(menu a 1)
  opened=$(ever_open_watch $PA 40); wait_for 10 seen_since a "$n" 'stop complete'; st_a=$?
  pb=$(port_open $PB && echo 開 || echo 閉)
  tout=$(evline a '結果=タイムアウト')
  resend=$(on sw "tail -n +$((swn + 1)) /var/tmp/switch.console" | grep -c '結果=再送（応答待ち）')
  norsp=$(on sw "tail -n +$((swn + 1)) /var/tmp/switch.console" | grep '結果=応答なし\|No response' | head -1 | sed 's/^.*\] //')
  row "$id" "新規認証 EAP-TLS（A）" "$([ $st_a = 0 ] && echo 合格 || echo 不合格)" "端末A: ${tout:-（タイムアウトの事象なし）}" "$id-a-console.log"
  row "$id" "新規認証 ポート認可（A）" "$([ $opened = 0 ] && echo 合格 || echo 不合格)" "ポートA が開いた=$([ $opened = 1 ] && echo はい || echo いいえ)、ポートB=$pb。Switch: RADIUS 再送の事象 $resend 件${norsp:+、$norsp}" "$id-switch.console"
  block "$id-new" "a b macsec" "a b plain" "b a macsec" "b a plain"
  row "$id" "新規認証後の Switch遮断" "$BJ" "$BO" "$BF"
  # 再接続（B）
  n=$(menu b 4); opb=$(ever_open_watch $PB 40); wait_for 10 seen_since b "$n" 'stop complete'
  row "$id" "再接続（B）" "$([ $opb = 0 ] && echo 合格 || echo 不合格)" "B の 4) 再接続後、ポートB が開いた=$([ $opb = 1 ] && echo はい || echo いいえ)。端末B: $(evline b '結果=タイムアウト' | cut -c1-160)" "$id-b-console.log"
  newdec=$(decisions | tail -n +$((dn + 1)) | wc -l)
  on sw 'cat /var/tmp/t06-'$rv'-radius.pcap' > "$E/t06-$rv-radius.pcap"
  req=$(pcap_count "$E/t06-$rv-radius.pcap" 'dst port 1812'); rsp=$(pcap_count "$E/t06-$rv-radius.pcap" 'src port 1812')
  rs=$(on sw "tail -n +$((swn + 1)) /var/tmp/switch.console" | grep -c '結果=再送（応答待ち）')
  if [ $rv = r1 ]; then ok=$([ $req -gt 0 ] && echo 1); note="回線上の Access-Request=$req"
  else ok=$([ $req = 0 ] && [ $rs -gt 0 ] && echo 1); note="link down のため回線上の Access-Request=$req（カーネルが送出しない）、Switch の再送の事象=$rs"; fi
  row "$id" "RADIUS 経路" "$([ $newdec = 0 ] && [ $rsp = 0 ] && [ "$ok" = 1 ] && echo 合格 || echo 不合格)" "$note、応答=$rsp、decisions.log の新しい行=$newdec" "t06-$rv-radius.pcap, $id-switch.console"
  collect "$id"
  # 復帰
  if [ $rv = r1 ]; then r_start; else $LAB mon sw 'set_link c3 on' >/dev/null; $LAB mon r 'set_link c3 on' >/dev/null; sleep 3; fi
  rec0=$SECONDS; tries=""
  for t in a b; do k=0; ok=0; while [ $k -lt 3 ]; do k=$((k + 1)); connect $t && { ok=1; break; }; done; tries+="$t=${k} 回目で$([ $ok = 1 ] && echo 成功 || echo 失敗) "; done
  wait_for 60 both_sa && ping_macsec a 198.18.30.12 && ping_macsec b 198.18.30.11 && c=復帰 || c=未復帰
  why=$(on sw "tail -n +$((swn + 1)) /var/tmp/switch.console" | grep 'deauthenticated due to' | tail -2 | sed 's/^.*\] //' | paste -sd'/')
  row "$id" "復帰" "$([ $c = 復帰 ] && echo 合格 || echo 不合格)" "RADIUS を戻し A・B を接続（1 台 3 回まで）: ${tries}、復帰まで $((SECONDS - rec0)) 秒、両端 sa-ready・MACsec ping 双方向=$c。Switch の記録: ${why:-なし}" "$id-rec-a-console.log, $id-rec-switch.console"
  on sw 'cat /var/tmp/switch.console' > "$E/$id-rec-switch.console"
  on a 'cat /var/tmp/console.log' > "$E/$id-rec-a-console.log"
done
log "=== T06 終了"
