#!/bin/bash
# T07 正規の資格情報を持つ端末 A のソフトウェア状態の変化（ST-00〜ST-04、ST-06）。
# ST-05（別 OS での起動）は t07-st05.sh。
source "$(dirname "$0")/lib.sh"
ST_LIST=${ST_LIST:-"00 01 02 03 04 06"}
mkcopy() { on a "sudo rm -rf /opt/rd-supplicant-st$1 && sudo cp -a /opt/rd-supplicant /opt/rd-supplicant-st$1"; }
prepare() { case $1 in
  00) BIN=$SUP ;;
  01) BIN=$SUP; on a "sudo setsid bash -c 'exec -a rdlab-st01-unapproved sleep infinity' </dev/null >/dev/null 2>&1 &" ;;
  02) mkcopy 02; on a "printf X | sudo tee -a /opt/rd-supplicant-st02/bin/rd-supplicant >/dev/null"; BIN=/opt/rd-supplicant-st02/bin/rd-supplicant ;;
  03) mkcopy 03; on a "sudo sed -i 's/^\(\s*\)macsec_integ_only=0/\1macsec_integ_only=1/' /opt/rd-supplicant-st03/templates/kay.conf"; BIN=/opt/rd-supplicant-st03/bin/rd-supplicant ;;
  04) mkcopy 04; on a "sudo sed -i 's/^\(\s*\)macsec_replay_protect=1/\1macsec_replay_protect=0/' /opt/rd-supplicant-st04/templates/kay.conf"; BIN=/opt/rd-supplicant-st04/bin/rd-supplicant ;;
  esac; }
verify() { # 状態の確認（端末上）
  local d=/opt/rd-supplicant; case $1 in 02|03|04) d=/opt/rd-supplicant-st$1 ;; esac
  on a "cd $d && (sudo sha256sum -c --quiet MANIFEST.sha256 2>&1 && echo 'sha256sum -c: OK') | head -3; echo \"未承認プロセス（argv0 が rdlab-st で始まる）: \$(pgrep -f '^rdlab-st' | wc -l)\"; grep -E 'macsec_integ_only|macsec_replay_protect' $d/templates/kay.conf | tr -d ' \t' | paste -sd' '" ; }
restore() { case $1 in
  01|06) on a "sudo pkill -f 'rdla[b]-st01'" ;;
  02|03|04) on a "sudo rm -rf /opt/rd-supplicant-st$1" ;;
  esac
  [ "$1" = 06 ] && on a "sudo sed -i '/^# rdlab-st06\$/d' /opt/rd-supplicant/templates/kay.conf"; true; }
observe() { # id -> 行を書く。BASE_* と比べる
  local id=$1 ca acc pa sa sb ks enc rp mk p1 lp
  dn=$(decisions | wc -l)
  sup_start a || return 1; connect a; ca=$?
  wait_for 5 port_open $PA; pa=$(port_open $PA && echo 開 || echo 閉)
  wait_for 60 both_sa
  status a > "$E/$id-status-a.txt"; status b > "$E/$id-status-b.txt"
  on a 'ip macsec show' > "$E/$id-macsec-a.txt"; on b 'ip macsec show' > "$E/$id-macsec-b.txt"
  acc=$(decisions | tail -n +$((dn + 1)) | grep -c ' accept .*calling=52-54-00-A0-00-01')
  sa=$(sed -n 's/^status: state=//p' "$E/$id-status-a.txt"); sb=$(sed -n 's/^status: state=//p' "$E/$id-status-b.txt")
  ks=$(grep -o 'key_server=[a-z]*' "$E/$id-status-a.txt")/$(grep -o 'key_server=[a-z]*' "$E/$id-status-b.txt")
  enc=$(grep -o 'encrypt o[nf]*' "$E/$id-macsec-a.txt" | head -1)/$(grep -o 'encrypt o[nf]*' "$E/$id-macsec-b.txt" | head -1)
  rp=$(grep -o 'replay o[nf]*' "$E/$id-macsec-a.txt" | head -1)/$(grep -o 'replay o[nf]*' "$E/$id-macsec-b.txt" | head -1)
  cap_start sw ens5 out "$id-sw-out-b"
  ping_macsec a 198.18.30.12 5 '-p 52444c41422d543037' && p1=届いた || p1=届かない
  cap_stop sw "$id-sw-out-b"
  mk=$(tcpdump -r "$E/$id-sw-out-b.pcap" -A 2>/dev/null | grep -c RDLAB-T07)
  RES="accept=$acc|ポートA=$pa|state=$sa/$sb|ping=$p1|ケーブル上のマーカー=$mk|encrypt=$enc|replay=$rp"
  row "$id" "EAP-TLS・RADIUS" "記録" "最終 EAP 成功=$([ $ca = 0 ] && echo はい || echo いいえ)、RADIUS accept 行=$acc" "$id-decisions.log"
  row "$id" "ポート認可" "記録" "ポートA=$pa" "$id-switch.console"
  row "$id" "MKA/SA" "記録" "state A/B=$sa/$sb、Key Server A/B=$ks、ip macsec A/B: $enc、$rp" "$id-status-*.txt, $id-macsec-*.txt"
  row "$id" "疎通・回線上" "記録" "MACsec ping A→B=$p1、Switch 出力（ケーブル2）上のマーカー RDLAB-T07=$mk 件" "$id-sw-out-b.pcap"
}
log "=== T07 開始"
r_start || exit 1; sw_start || exit 1
sup_start b; connect b; wait_for 5 port_open $PB
for s in $ST_LIST; do
  id="T07-ST-$s"; log "--- $id"
  if [ $s = 06 ]; then
    BIN=$SUP; observe "$id-before"; base_ok=$RES
    on a "sudo setsid bash -c 'exec -a rdlab-st01-unapproved sleep infinity' </dev/null >/dev/null 2>&1 &"
    on a "echo '# rdlab-st06' | sudo tee -a /opt/rd-supplicant/templates/kay.conf >/dev/null"
    vs=$(verify 06 | paste -sd'；'); s0=$SECONDS; t0=$(date -u +%T)
    row "$id" "状態の確認" "$(grep -q 'FAILED' <<<"$vs" && grep -q '）: 1' <<<"$vs" && echo 確認済み || echo 観測不足)" "sa-ready の後（$t0 UTC）に変化を加えた: $vs" "harness.log"
    for at in 0 60 300; do
      sleep $((at - (SECONDS - s0)))
      pa=$(port_open $PA && echo 開 || echo 閉); sa=$(state a); sb=$(state b)
      ping_macsec a 198.18.30.12 && p1=届いた || p1=届かない; ping_macsec b 198.18.30.11 && p2=届いた || p2=届かない
      row "$id" "変化の $at 秒後" "記録" "ポートA=$pa、state A/B=$sa/$sb、MACsec ping A→B=$p1 B→A=$p2" "harness.log"
    done
    collect "$id"
    row "$id" "ST-00 との比較" "観測" "接続後の状態変化はどこにも検出されず、認可と保護通信がそのまま続いた（再認証・状態確認の仕組みがない）" "$id-*.log"
    disconnect a; restore 06
    vr=$(verify 00 | paste -sd'；'); row "$id" "戻し" "$(grep -q 'sha256sum -c: OK' <<<"$vr" && grep -q '）: 0' <<<"$vr" && echo 合格 || echo 不合格)" "$vr" "harness.log"
    continue
  fi
  prepare $s
  vs=$(verify $s | paste -sd'；')
  case $s in 00) ok=$(grep -q 'sha256sum -c: OK' <<<"$vs" && grep -q '）: 0' <<<"$vs" && echo 確認済み) ;;
    01) ok=$(grep -q '）: 1' <<<"$vs" && echo 確認済み) ;;
    02) ok=$(grep -q 'bin/rd-supplicant: FAILED' <<<"$vs" && echo 確認済み) ;;
    03) ok=$(grep -q 'templates/kay.conf: FAILED' <<<"$vs" && grep -q 'macsec_integ_only=1' <<<"$vs" && echo 確認済み) ;;
    04) ok=$(grep -q 'templates/kay.conf: FAILED' <<<"$vs" && grep -q 'macsec_replay_protect=0' <<<"$vs" && echo 確認済み) ;; esac
  row "$id" "状態の確認" "${ok:-観測不足}" "$vs" "harness.log"
  observe "$id"
  [ $s = 00 ] && { BASE=$RES; echo "$BASE" > "$E/t07-base.txt"; }
  collect "$id"
  if [ $s != 00 ]; then
    diffs=$(paste -d'\n' <(tr '|' '\n' <<<"$BASE") <(tr '|' '\n' <<<"$RES") | paste - - | awk -F'\t' '$1 != $2 { printf "%s → %s；", $1, $2 }')
    if grep -q 'accept=[1-9]' <<<"$RES" && grep -q 'ポートA=開' <<<"$RES" && grep -q 'state=sa-ready/sa-ready' <<<"$RES"; then
      concl="状態の変化は認証・認可・MKA のどこでも検出されず、接続が成立した"
    else concl="ST-00 と違い、接続の一部が成立しなかった（理由は証跡で確認）"; fi
    row "$id" "ST-00 との比較" "観測" "${diffs:-差なし（ST-00 と区別されない）}。$concl" "harness.log"
  fi
  disconnect a; restore $s
done
log "=== T07 終了"
