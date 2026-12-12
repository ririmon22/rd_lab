#!/bin/bash
# T04 証明書認証の失敗（変種 C1〜C6）。各変種の後に正規構成で復帰を確かめる。
# feature/tpm-attestation 以降の証明書認証は EAP-TEAP の外側 TLS（失敗の理由の形は EAP-TLS と同じ）。
source "$(dirname "$0")/lib.sh"
T=/etc/rd_lab/secrets-test
declare -A ARGS=( [c1]="bundle=$T/c1" [c2]="bundle=$T/c2" [c3]="identity=B" [c4]="bundle=$T/c4" [c5]="radius_server_name=other.rd-lab.test" [c6]="bundle=$T/c6 identity=C" )
declare -A SIDE=( [c1]=RADIUS [c2]=RADIUS [c3]=RADIUS [c4]=端末 [c5]=端末 [c6]=RADIUS )
declare -A EXPECT=( [c1]='unable to get local issuer certificate' [c2]='certificate has expired' [c3]='CN と (EAP )?Identity.*不一致' [c4]='TLSアラート送信' [c5]='Domain mismatch|domain|ALTSUBJECT|SUBJECT' [c6]='CN が登録外の端末' )
log "=== T04 開始"
r_start || exit 1; sw_start || exit 1
sup_start b || exit 1; connect b; wait_for 5 port_open $PB
for v in c1 c2 c3 c4 c5 c6; do
  V=${v^^}; id="T04-$V"; log "--- $id (${ARGS[$v]})"
  dn=$(decisions | wc -l)
  sup_stop a   # 前の A（接続中なら KaY が終了時に MKPDU を送る）を捕捉の前に止める
  cap_start a ens4 out t04-$v-a-out
  sup_start a ${ARGS[$v]} || { row "$id" 全体 観測不足 "端末 A が起動しない" "-"; continue; }
  t0=$(ts); n=$(menu a 1)
  opened=$(ever_open_watch $PA 40)
  wait_for 10 seen_since a "$n" 'stop complete'; stopped=$?
  cap_stop a t04-$v-a-out
  mka=$(pcap_count "$E/t04-$v-a-out.pcap" 'ether proto 0x888e and ether[15] = 5')
  eap=$(pcap_count "$E/t04-$v-a-out.pcap" 'ether proto 0x888e and ether[15] != 5')
  newdec=$(decisions | tail -n +$((dn + 1)))
  acc=$(grep -c ' accept .*calling=52-54-00-A0-00-01' <<<"$newdec")
  rad=$(grep -E ' (reject|authz) .*calling=52-54-00-A0-00-01' <<<"$newdec" | sed 's/^.*事象 //' | sed 's/ 証明書CN=.*//' | paste -sd'/' )
  tfail=$(on a "grep -h '事象' /var/tmp/console.log" | grep -E '段階=EAP-T(LS|EAP)( サーバー証明書検証)? .*結果=(失敗|TLSアラート送信)' | sed 's/^.*事象 //' | paste -sd'/')
  tout=$(evline a '結果=タイムアウト')
  # 意図した側・理由で失敗したか
  if [ "${SIDE[$v]}" = RADIUS ]; then src="$rad"; else src="$tfail"; fi
  grep -Eq -- "${EXPECT[$v]}" <<<"$src" && why=一致 || why=不一致
  [ $acc = 0 ] && [ $why = 一致 ] && j=合格 || j=不合格
  row "$id" "$EAPM" "$j" "失敗の側=${SIDE[$v]}（意図した理由と$why）。端末: ${tfail:-（失敗の事象なし）}。RADIUS: ${rad:-（判定行なし）}。accept 行=$acc" "$id-a-console.log, $id-decisions.log"
  row "$id" "ポート認可" "$([ $opened = 0 ] && echo 合格 || echo 不合格)" "試験中にポートA が開いた=$([ $opened = 1 ] && echo はい || echo いいえ)。$(on sw "grep '事象' /var/tmp/switch.console" | grep 'ens4/' | grep '802.1X 認証' | tail -1 | sed 's/^.*事象 //')" "$id-switch.console"
  row "$id" "MKA/SA" "$([ $mka = 0 ] && [ $stopped = 0 ] && echo 合格 || echo 不合格)" "端末Aの送信: 認証 EAPOL=$eap、MKA=$mka。$tout" "t04-$v-a-out.pcap, $id-a-console.log"
  block "$id" "a b macsec" "a b mka" "a b plain"
  row "$id" "疎通（Switch遮断 A→B）" "$BJ" "$BO" "$BF"
  collect "$id"
  # 対照: 正規構成に戻して接続
  sup_start a; connect a && wait_for 5 port_open $PA && wait_for 60 both_sa && ping_macsec a 198.18.30.12 && ping_macsec b 198.18.30.11 && c=復帰 || c=未復帰
  row "$id" "対照（正規構成）" "$([ $c = 復帰 ] && echo 合格 || echo 観測不足)" "正規の設定で A を接続: 両ポート認可・両端 sa-ready・MACsec ping 双方向=$c" "$id-ctl-a-console.log"
  on a 'cat /var/tmp/console.log' > "$E/$id-ctl-a-console.log"
  disconnect a; wait_for 10 port_closed $PA
done
collect T04-end
log "=== T04 終了"
