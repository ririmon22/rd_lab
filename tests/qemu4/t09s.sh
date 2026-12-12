#!/bin/bash
# T09 MACsec データの完全性検証（baseline-v0.2.3。改変点は Switch の中継点）。
# 端末 A は通常どおり MACsec で保護したフレームを送る。Switch の bridge の forward フック
# （ポート A = ens4 → ポート B = ens5。rd-switch の forward（priority 0）が受け入れた後、
# 出力の計数 obs_out（priority 100）の前の priority 50）に一時的な nftables のルールを置き、
# A→B の MACsec フレームの 1 バイトを書き換える。変種:
#   P = 暗号化された本体（フレームの先頭から 71 バイト目）、I = ICV の最後のバイト（129 バイト目）
# ping は既定の 56 バイト（MACsec フレーム 130 バイト、bridge での長さ 116）なので、位置は固定。
# 観測: Switch の入口（ens4 の受信）と改変点の後（ens5 の送信）、B のアクセス NIC（受信）、B の MACsec IF。
source "$(dirname "$0")/lib.sh"
SW_IN=ens4 SW_OUT=ens5
declare -A OFF=( [P]=71 [I]=129 ) WHAT=( [P]="暗号化された本体" [I]="ICV の最後のバイト" ) MK=( [P]=$M09P [I]=$M09I ) MKS=( [P]=RDLAB-T09P [I]=RDLAB-T09I )
mangle_on() { # offset(byte)
  local b=$(( $1 * 8 )) m="iifname \"$SW_IN\" oifname \"$SW_OUT\" ether saddr $MAC_A ether type 0x88e5 meta length 116"
  printf '%s\n' 'table bridge rdlab_t09s {' ' chain mangle_ab {' '  type filter hook forward priority 50; policy accept;' \
    "  $m @ll,$b,8 0x00 counter @ll,$b,8 set 0xff accept" "  $m counter @ll,$b,8 set 0x00" ' }' '}' | on sw "sudo nft -f -"
}
mangle_off() { on sw "sudo nft list table bridge rdlab_t09s" > "$E/$1-nft.txt" 2>&1; on sw "sudo nft delete table bridge rdlab_t09s"; on sw "sudo nft list tables | grep -c rdlab_t09s"; }
rxpn() { awk '/RXSC/{r=1} r && /^ +[0-3]: PN/ && /state on/ {gsub(",",""); sub(":","",$1); print "AN" $1 " の次の PN=" $3; exit}' "$E/$1.txt"; }

log "=== T09（Switch の中継点で改変）開始"
lab_ready || { collect T09S; exit 1; }
n_icv0=$(icv_mka)
for v in P I; do
  id="T09-$v" f=t09$v
  log "--- $id（${WHAT[$v]}、オフセット ${OFF[$v]}）"
  cap_start sw $SW_IN in $f-sw-in; cap_start sw $SW_OUT out $f-sw-out; cap_start b ens4 in $f-b-in; cap_start b "$MSB" in $f-b-up; sleep 1
  snap "$id"; snapall $f-s0
  mangle_on "${OFF[$v]}"
  ping_m a $IPB "${MK[$v]}" 1 $f-ping; sleep 1
  left=$(mangle_off $f)
  snapall $f-s1
  ping_m a $IPB "${MK[$v]}" 1 $f-ctl-ping; sleep 1     # 対照: 同じ経路・同じマーカー、ルールなし
  snapall $f-s2; sdiff "$id" > "$E/$id-switch-diff.txt"
  cap_stop sw $f-sw-in; cap_stop sw $f-sw-out; cap_stop b $f-b-in; cap_stop b $f-b-up
  for c in sw-in sw-out b-in; do python3 -I "$MF" list "$E/$f-$c.pcap" | grep "src=$MAC_A" > "$E/$f-$c.list"; done
  python3 -I "$MF" diff "$E/$f-sw-in.pcap" "$E/$f-sw-out.pcap" $MAC_A > "$E/$f-diff-sw.txt"
  python3 -I "$MF" diff "$E/$f-sw-out.pcap" "$E/$f-b-in.pcap" $MAC_A > "$E/$f-diff-b.txt"
  pn1=$(sed -n '1s/.* PN=\([0-9]*\) .*/\1/p' "$E/$f-sw-in.list"); pn2=$(sed -n '2s/.* PN=\([0-9]*\) .*/\1/p' "$E/$f-sw-in.list")
  nin=$(grep -c . "$E/$f-sw-in.list"); d1=$(grep "^PN=$pn1 " "$E/$f-diff-sw.txt"); b1=$(grep "^PN=$pn1 " "$E/$f-diff-b.txt")
  d2=$(grep "^PN=$pn2 " "$E/$f-diff-sw.txt"); b2=$(grep "^PN=$pn2 " "$E/$f-diff-b.txt")
  cnt1=$(grep -o 'counter packets [0-9]*' "$E/$f-nft.txt" | awk '{s+=$3} END {print s+0}')
  nv=$(dv rxsc.InPktsNotValid $f-s1-b-ms.kv $f-s0-b-ms.kv); lt=$(dv rxsc.InPktsLate $f-s1-b-ms.kv $f-s0-b-ms.kv); ok1=$(dv rxsc.InPktsOK $f-s1-b-ms.kv $f-s0-b-ms.kv)
  oth=$(( $(dv secy.InPktsBadTag $f-s1-b-ms.kv $f-s0-b-ms.kv) + $(dv secy.InPktsNoSCI $f-s1-b-ms.kv $f-s0-b-ms.kv) + $(dv secy.InPktsUnknownSCI $f-s1-b-ms.kv $f-s0-b-ms.kv) + $(dv rxsc.InPktsNotUsingSA $f-s1-b-ms.kv $f-s0-b-ms.kv) + $(dv rxsc.InPktsUnusedSA $f-s1-b-ms.kv $f-s0-b-ms.kv) ))
  e1=$(dv IcmpInEchos $f-s1-b.icmp $f-s0-b.icmp)
  ok2=$(dv rxsc.InPktsOK $f-s2-b-ms.kv $f-s1-b-ms.kv); nv2=$(dv rxsc.InPktsNotValid $f-s2-b-ms.kv $f-s1-b-ms.kv); e2=$(dv IcmpInEchos $f-s2-b.icmp $f-s1-b.icmp); r2=$(dv IcmpInEchoReps $f-s2-a.icmp $f-s1-a.icmp)
  up=$(tcpdump -n -r "$E/$f-b-up.pcap" -A 2>/dev/null | grep -c "${MKS[$v]}")
  so=$(cnt "$E/$id-switch-diff.txt" b macsec out); si=$(cnt "$E/$id-switch-diff.txt" a macsec in)
  row "$id" "改変点" 記録 "Switch の bridge の forward フック（$SW_IN → $SW_OUT、priority 50）で ${WHAT[$v]}（オフセット ${OFF[$v]}）を書き換え。ルールの計数 $cnt1 件、改変の後に削除（残り $left）。A の送信処理は変えていない" "$f-nft.txt"
  row "$id" "Switch 入口の正常フレーム → 改変点の後" "$([ "$nin" = 2 ] && grep -q "違うバイト=\[${OFF[$v]}\]" <<<"$d1" && [ -n "$pn1" ] && echo 合格 || echo 観測不足)" "Switch 入口（$SW_IN 受信）の A のフレーム $nin 件。改変したフレーム（PN=$pn1）: 入口と $SW_OUT 送信の比較 ${d1#PN=$pn1 }" "$f-sw-in.pcap, $f-sw-out.pcap, $f-diff-sw.txt"
  row "$id" "受信端末への到達" "$(grep -q '違うバイト=なし' <<<"$b1" && echo 合格 || echo 観測不足)" "$SW_OUT 送信と B の ens4 受信の比較（PN=$pn1）: ${b1#PN=$pn1 }（改変されたフレームがそのまま届いた）。Switch: ポートA の MACsec 入力 $si、ポートB の MACsec 出力 $so" "$f-b-in.pcap, $f-diff-b.txt, $id-switch-diff.txt"
  row "$id" "受信側の破棄（完全性検証）" "$([ "$nv" = 1 ] && [ "$lt" = 0 ] && [ "$ok1" = 0 ] && [ "$oth" = 0 ] && echo 合格 || echo 観測不足)" "改変フレームの前後の B: RXSC InPktsNotValid +$nv、InPktsLate +$lt、InPktsOK +$ok1、SecTAG・SCI・SA の異常 +$oth。改変前の B の RX SA: $(rxpn $f-s0-b-ms)、改変フレームの PN=$pn1（新しい PN で、リプレイ判定の対象ではない）" "$f-s0-b-ms.txt, $f-s1-b-ms.txt"
  row "$id" "上位層" "$([ "$e1" = 0 ] && [ "$up" = 1 ] && echo 合格 || echo 観測不足)" "改変フレームの間の B の IcmpInEchos +$e1、ping=$(pinged $f-ping)。B の MACsec IF の捕捉でマーカー ${MKS[$v]} の echo request=$up 件（対照の 1 件だけ）" "$f-b-up.pcap, $f-ping.txt"
  row "$id" "対照（同じ経路の正常フレーム）" "$([ "$ok2" = 1 ] && [ "$nv2" = 0 ] && [ "$e2" = 1 ] && [ "$r2" = 1 ] && grep -q '違うバイト=なし' <<<"$d2" && grep -q '違うバイト=なし' <<<"$b2" && echo 合格 || echo 不合格)" "ルールを消した後の同じ経路の ping（PN=$pn2）: 入口→改変点の後 ${d2#PN=$pn2 }、改変点の後→B ${b2#PN=$pn2 }。B: InPktsOK +$ok2、InPktsNotValid +$nv2、IcmpInEchos +$e2。A の IcmpInEchoReps +$r2" "$f-ctl-ping.txt, $f-s2-*"
done
n_icv1=$(icv_mka)
row T09 "T05 の MKA の ICV 不一致との区別" 記録 "B の端末ログの MKPDU の ICV 不一致は前後で $n_icv0 → $n_icv1 件。改変は MACsec データフレーム（0x88E5）だけに限り、MKA（EAPOL 0x888E）は書き換えていない" "T09S-b-console.log"
lab_unneigh; collect T09S
log "=== T09 終了"
