#!/bin/bash
# T05 MKA の共有鍵不一致（変種 K1・K2。端末 B の CAK/CKN だけを変える）。
source "$(dirname "$0")/lib.sh"
T=/etc/rd_lab/secrets-test
log "=== T05 開始"
r_start || exit 1; sw_start || exit 1
for k in k1 k2; do
  K=${k^^}; id="T05-$K"; log "--- $id"
  dn=$(decisions | wc -l)
  sup_start a || exit 1; sup_start b bundle=$T/$k || exit 1
  cap_start b ens4 in t05-$k-b-in; cap_start a ens4 in t05-$k-a-in
  snap "$id-mka"
  connect a; ca=$?; connect b; cb=$?
  wait_for 5 port_open $PA; wait_for 5 port_open $PB
  sleep 64   # 両端の KaY 起動から 60 秒（SA 成立の上限）を超えるまで
  sdiff "$id-mka" > "$E/$id-mka-diff.txt"
  status a > "$E/$id-status-a.txt"; status b > "$E/$id-status-b.txt"
  on a 'ip macsec show' > "$E/$id-macsec-a.txt"; on b 'ip macsec show' > "$E/$id-macsec-b.txt"
  newdec=$(decisions | tail -n +$((dn + 1)))
  row "$id" "EAP-TLS" "$([ $ca = 0 ] && [ $cb = 0 ] && echo 合格 || echo 不合格)" "A・B とも最終 EAP 成功=$([ $ca = 0 ] && echo はい || echo いいえ)/$([ $cb = 0 ] && echo はい || echo いいえ)。RADIUS accept 行=$(grep -c ' accept ' <<<"$newdec")（A・B の証明書は正規）" "$id-decisions.log"
  pa=$(port_open $PA && echo 開 || echo 閉); pb=$(port_open $PB && echo 開 || echo 閉)
  row "$id" "ポート認可" "$([ $pa = 開 ] && [ $pb = 開 ] && echo 合格 || echo 不合格)" "ポートA=$pa ポートB=$pb（802.1X の認可は成立）" "$id-switch.console"
  mo_a=$(cnt "$E/$id-mka-diff.txt" a mka out); mo_b=$(cnt "$E/$id-mka-diff.txt" b mka out)
  mi_a=$(cnt "$E/$id-mka-diff.txt" a mka in); mi_b=$(cnt "$E/$id-mka-diff.txt" b mka in)
  row "$id" "Switch の MKA 転送" "$([ "$mo_a" -gt 0 ] && [ "$mo_b" -gt 0 ] && echo 合格 || echo 不合格)" "MKA: ポートA in=$mi_a out=$mo_a、ポートB in=$mi_b out=$mo_b（Switch は両方向に転送している）" "$id-mka-diff.txt"
  g() { grep -o "$2" "$E/$id-status-$1.txt" | head -1; }
  sa_ok() { grep -qx 'status: state=sa-ready' "$E/$id-status-$1.txt"; }
  lp=$(g a 'live_peers=[0-9]*')/$(g b 'live_peers=[0-9]*'); rx=$(g a 'rx_sa_on=[0-9]*')/$(g b 'rx_sa_on=[0-9]*')
  ! sa_ok a && ! sa_ok b && [ "$lp" = live_peers=0/live_peers=0 ] && [ "$rx" = rx_sa_on=0/rx_sa_on=0 ] && j=合格 || j=不合格
  row "$id" "MKA/SA" "$j" "64 秒後 A: $(head -1 "$E/$id-status-a.txt") $(g a 'live_peers=[0-9]*') $(g a 'tx_sa_on=[0-9]*') $(g a 'rx_sa_on=[0-9]*') $(g a 'key_server=[a-z]*')、B: $(head -1 "$E/$id-status-b.txt") $(g b 'live_peers=[0-9]*') $(g b 'tx_sa_on=[0-9]*') $(g b 'rx_sa_on=[0-9]*') $(g b 'key_server=[a-z]*')。ip macsec の行数 A/B=$(wc -l < "$E/$id-macsec-a.txt")/$(wc -l < "$E/$id-macsec-b.txt")。端末 A の記録: $(evline a '段階=MKA .*タイムアウト' | grep -o 'OSS ログ[^。]*件')。端末 B の記録: $(evline b '段階=MKA .*タイムアウト' | grep -o 'OSS ログ[^。]*件')" "$id-status-*.txt, $id-a-console.log, $id-b-console.log"
  ping_macsec a 198.18.30.12 && p1=届いた || p1=届かない; ping_macsec b 198.18.30.11 && p2=届いた || p2=届かない
  [ -z "$(macsec_if a)" ] && p1="届かない（MACsec IF なし）"; [ -z "$(macsec_if b)" ] && p2="届かない（MACsec IF なし）"
  cap_stop b t05-$k-b-in; cap_stop a t05-$k-a-in
  ms=$(pcap_count "$E/t05-$k-b-in.pcap" 'ether proto 0x88e5')/$(pcap_count "$E/t05-$k-a-in.pcap" 'ether proto 0x88e5')
  mk=$(pcap_count "$E/t05-$k-b-in.pcap" 'ether proto 0x888e and ether[15] = 5')/$(pcap_count "$E/t05-$k-a-in.pcap" 'ether proto 0x888e and ether[15] = 5')
  row "$id" "疎通（MACsec）" "$([[ $p1 == 届かない* && $p2 == 届かない* ]] && echo 合格 || echo 不合格)" "MACsec ping A→B=$p1、B→A=$p2。受信した MACsec フレーム B/A=$ms、受信した MKA B/A=$mk" "t05-$k-?-in.pcap"
  block "$id-plain" "a b plain" "b a plain"
  ping_plain a 198.18.40.12 && pp=届いた || pp=届かない
  row "$id" "Switch遮断（平文迂回）" "$([ $pp = 届かない ] && echo $BJ || echo 不合格)" "${BO}平文ping A→B=$pp" "$BF"
  collect "$id"
  on b "sudo grep -c 'Computed ICV is not equal' /var/log/rd_lab/supplicant-B-wpa-*.log | tail -1" > "$E/$id-b-icv-count.txt"
  # 対照: B を正規の設定に戻して再接続
  sup_start b; connect b && wait_for 60 both_sa && ping_macsec a 198.18.30.12 && ping_macsec b 198.18.30.11 && c=復帰 || c=未復帰
  on b 'cat /var/tmp/console.log' > "$E/$id-ctl-b-console.log"
  row "$id" "対照（正規構成）" "$([ $c = 復帰 ] && echo 合格 || echo 観測不足)" "B を正規の CAK/CKN で再接続: 両端 sa-ready・MACsec ping 双方向=$c" "$id-ctl-b-console.log"
  disconnect a; disconnect b; wait_for 10 port_closed $PA
done
log "=== T05 終了"
