#!/bin/bash
# T12 初回接続時のダミーアテステーション（EAP-TEAP のトンネル内、Verifier は rd-radius に組み込み）。
#   T12-1 正常: 証明書認証 → トンネル内で nonce と試験用計測値（ダミー）→ Verifier が OK → 最終
#         EAP-Success / Access-Accept → ポートが開く → MKA/SA → MACsec 通信。
#   T12-2 期待値不一致（端末の attest_measurement を登録外の値にする）
#   T12-3 nonce 不一致（attest_fault=bad_nonce: 端末が証拠に入れる nonce の 1 バイト目を反転）
#   T12-4 応答なし（attest_fault=no_response: nonce を受けた後、端末が EAPOL の送信をやめる）
#   NG の各ケースでは、証明書の認可（authz 行）が許可でも、最終成功が返らず、ポート A が閉じた
#   ままであることを確かめる。各ケースの後に正規の設定で接続し直して復帰を確かめる。
# 各ケースは Switch を起動し直して始める（hostapd の認証失敗後の待ち時間 quietPeriod を持ち越さない）。
# 判定はすべてダミー（TPM・Quote・PCR・IMA は使わない）。
source "$(dirname "$0")/lib.sh"
BAD=$(printf 'rd_lab dummy measurement terminal A tampered' | sha256sum | cut -d' ' -f1)
declare -A ARGS=( [2]="attest_measurement=$BAD" [3]="attest_fault=bad_nonce" [4]="attest_fault=no_response" )
declare -A NAME=( [1]=正常 [2]=期待値不一致 [3]=nonce不一致 [4]=応答なし )
declare -A EXPECT=( [1]='結果=OK 理由=nonce 一致、計測値が登録済みの期待値と一致' [2]='結果=NG 理由=期待値不一致' [3]='結果=NG 理由=nonce 不一致' [4]='結果=NG 理由=応答なし' )
CALL='calling=52-54-00-A0-00-01'
# 時計の差（参考）。ssh の往復の中点で推定するので誤差は往復の半分程度。ノード間の順序はこれでは決めない。
clocks() { local g; for g in sw a b r; do python3 -I - "$G/ssh-$g" "$g" <<'EOF'
import subprocess, sys, time
best = None
for _ in range(8):
    t1 = time.time(); o = subprocess.run([sys.argv[1], "date +%s.%N"], capture_output=True, text=True).stdout; t2 = time.time()
    if best is None or t2 - t1 < best[1]:
        best = (float(o) - (t1 + t2) / 2, t2 - t1)
print("%s offset_ms=%.1f rtt_ms=%.1f" % (sys.argv[2], best[0] * 1000, best[1] * 1000))
EOF
done; }
log "=== T12 開始"
clocks > "$E/T12-clocks.txt"
for c in 1 2 3 4; do
  id="T12-$c"; log "--- $id ${NAME[$c]} ${ARGS[$c]:-}"
  r_start || exit 1; sw_start || exit 1
  sup_start b || exit 1; connect b; wait_for 5 port_open $PB
  sup_start a ${ARGS[$c]:-} || { row "$id" 全体 観測不足 "端末 A が起動しない" "-"; continue; }
  port_closed $PA && pre=閉 || pre=開
  dn=$(decisions | wc -l)
  cap_start a ens4 out t12-$c-a-out; cap_start a ens4 in t12-$c-a-in
  n=$(menu a 1)
  if [ $c = 1 ]; then
    wait_for 35 seen_since a "$n" 'final EAP success confirmed'; ok=$?
    wait_for 5 port_open $PA; opened=$([ $? = 0 ] && echo 1 || echo 0)
    wait_for 60 both_sa && sa=sa-ready || sa="$(state a)"
    ping_macsec a $IPB && ping_macsec b $IPA && png=双方向成功 || png=失敗
  else
    opened=$(ever_open_watch $PA 40)
    wait_for 10 seen_since a "$n" 'stop complete'
    ok=1; sa="$(state a)"
    ping_macsec a $IPB 2 && png=届いた || png=届かない
  fi
  cap_stop a t12-$c-a-out; cap_stop a t12-$c-a-in
  newdec=$(decisions | tail -n +$((dn + 1)) | grep -- "$CALL")
  authz=$(grep -E '^[0-9-]+ [0-9:]+ authz ' <<<"$newdec" | tail -1 | sed 's/^.*事象 //; s/ 証明書CN=.*//')
  att=$(grep -E '^[0-9-]+ [0-9:]+ attest ' <<<"$newdec" | tail -1 | sed 's/^.*事象 //')
  acc=$(grep -Ec '^[0-9-]+ [0-9:]+ accept ' <<<"$newdec"); rej=$(grep -Ec '^[0-9-]+ [0-9:]+ reject ' <<<"$newdec")
  tim=$(grep -E '^[0-9-]+ [0-9:]+ attest-timing ' <<<"$newdec" | tail -1 | sed 's/^.*理由=//')
  succ=$(pcap_count "$E/t12-$c-a-in.pcap" 'ether proto 0x888e and ether[15] = 0 and ether[18] = 3')
  fail=$(pcap_count "$E/t12-$c-a-in.pcap" 'ether proto 0x888e and ether[15] = 0 and ether[18] = 4')
  mka=$(pcap_count "$E/t12-$c-a-out.pcap" 'ether proto 0x888e and ether[15] = 5')
  sev=$(on sw "grep '事象' /var/tmp/switch.console" | grep 'ens4/' | grep -E 'ポート認可|802.1X 認証' | sed 's/^.*事象 //' | paste -sd'/')
  aev=$(on a "grep -h '事象' /var/tmp/console.log" | grep -E 'アテステーション（ダミー）|段階=EAP-TEAP 対象' | sed 's/^.*事象 //; s/ 対象=[^ ]*//' | paste -sd'/')
  grep -q '結果=許可' <<<"$authz" && az=許可 || az=不許可
  grep -q -- "${EXPECT[$c]}" <<<"$att" && aj=一致 || aj=不一致
  if [ $c = 1 ]; then
    [ $az = 許可 ] && [ $aj = 一致 ] && [ $acc = 1 ] && [ $ok = 0 ] && [ $succ -ge 1 ] && j=合格 || j=不合格
    row "$id" "証明書認証とダミーアテステーション" "$j" "authz: ${authz:-なし}。attest: ${att:-なし}。accept 行=$acc、端末の EAP-Success 受信=$succ" "$id-decisions.log, t12-$c-a-in.pcap"
    [ "$pre" = 閉 ] && [ $opened = 1 ] && j=合格 || j=不合格
    row "$id" "ポート認可の順序" "$j" "接続前のポートA=$pre → 認可後=開。RADIUS の Accept は attest OK の後（${tim:-計測行なし}）。Switch: $sev" "$id-switch.console, $id-decisions.log"
    [ "$sa" = sa-ready ] && [ "$png" = 双方向成功 ] && j=合格 || j=不合格
    row "$id" "MKA/SA・MACsec 通信" "$j" "両端 $sa、MACsec ping A↔B=$png（事前共有 CAK/CKN）" "$id-a-console.log"
  else
    [ $az = 許可 ] && j=合格 || j=不合格
    row "$id" "証明書認証" "$j" "authz: ${authz:-なし}（証明書の認可は通る）" "$id-decisions.log"
    [ $aj = 一致 ] && [ $acc = 0 ] && [ $succ = 0 ] && j=合格 || j=不合格
    row "$id" "ダミーアテステーションと最終結果" "$j" "attest: ${att:-なし}。accept 行=$acc、reject 行=$rej、端末の EAP-Success 受信=$succ、EAP-Failure 受信=$fail" "$id-decisions.log, t12-$c-a-in.pcap"
    [ "$pre" = 閉 ] && [ $opened = 0 ] && [ $mka = 0 ] && [ "$png" = 届かない ] && j=合格 || j=不合格
    row "$id" "ポート・MKA・通信" "$j" "試験中にポートA が開いた=$([ $opened = 1 ] && echo はい || echo いいえ)、端末A の MKPDU 送信=$mka、MACsec ping=$png、端末の状態=$sa。Switch: ${sev:-（ポート A の事象なし）}" "$id-switch.console, t12-$c-a-out.pcap"
  fi
  row "$id" "端末の記録" "参考" "$aev" "$id-a-console.log"
  collect "$id"
  if [ $c != 1 ]; then
    # 対照: 正規の設定で接続し直す（Switch は認証失敗後の待ち時間があるので起動し直す）
    sw_start; sup_start b; connect b; sup_start a
    connect a && wait_for 5 port_open $PA && wait_for 60 both_sa && ping_macsec a $IPB && ping_macsec b $IPA && r=復帰 || r=未復帰
    row "$id" "対照（正規の設定）" "$([ $r = 復帰 ] && echo 合格 || echo 観測不足)" "正規の設定で A を接続: アテステーション OK・ポート認可・両端 sa-ready・MACsec ping 双方向=$r" "$id-ctl-a-console.log, $id-ctl-decisions.log"
    on a 'cat /var/tmp/console.log' > "$E/$id-ctl-a-console.log"; decisions > "$E/$id-ctl-decisions.log"
  fi
done
log "=== T12 終了"
