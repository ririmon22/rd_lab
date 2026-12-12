#!/bin/bash
# T08 GCM 暗号スイート、T09 MACsec データの完全性検証、T10 MACsec のリプレイ保護。
# 前提: deploy.sh 済み。V021 に baseline-v0.2.1 の証跡ディレクトリ（T02・T07 ST-00/ST-03 を再利用）。
source "$(dirname "$0")/lib.sh"
V021=${V021:-}
MF=$Q/macsec-frames.py
IPA=198.18.30.11 IPB=198.18.30.12
# ping -p のマーカー（16 進）: RDLAB-T08 / RDLAB-T09 / RDLAB-T10 / RDLAB-NEW（対照の新しい通信）
M08=52444c41422d543038 M09=52444c41422d543039 M10=52444c41422d543130 MNEW=52444c41422d4e4557
mstat() { on "$1" 'ip -s macsec show' > "$E/$2.txt"; python3 -I "$MF" stats "$E/$2.txt" > "$E/$2.kv"; }
icmp() { on "$1" 'nstat -asz IcmpInEchos IcmpInEchoReps' | awk '$1 ~ /^Icmp/ {printf "%s=%s ", $1, $2}' > "$E/$2.icmp"; }
val() { tr ' ' '\n' < "$1" | sed -n "s/^$2=//p"; }
dv() { echo $(( $(val "$E/$2" "$1") - $(val "$E/$3" "$1") )); }   # key new old
snapall() { mstat b "$1-b-ms"; icmp b "$1-b"; icmp a "$1-a"; }
icv_mka() { on b 'grep -c "Computed ICV is not equal" /var/tmp/console.log' ; }  # T05 の MKPDU の ICV 不一致（別物）
ping_m() { local i; i=$(macsec_if "$1"); on "$1" "ping -n -c ${4:-1} -i 0.5 -W 2 -p $3 -I $i $2" > "$E/$5.txt" 2>&1; }
pinged() { grep -q ' 0% packet loss' "$E/$1.txt" && echo 届いた || echo 届かない; }

log "=== T08〜T10 開始"
r_start || exit 1; sw_start || exit 1
sup_start a || exit 1; sup_start b || exit 1
connect a; connect b; wait_for 60 both_sa || { log "sa-ready にならない"; collect T08; exit 1; }
MSA=$(macsec_if a) MSB=$(macsec_if b)
on a "sudo ip neigh replace $IPB lladdr $MAC_B dev $MSA nud permanent"   # ARP を出さない（捕捉したフレームを特定するため）
on b "sudo ip neigh replace $IPA lladdr $MAC_A dev $MSB nud permanent"
on a "cat > /var/tmp/macsec-frames.py" < "$MF"

# ---------------- T08 GCM 暗号スイート
log "--- T08"
cfg=$(on a "grep -E '^ *macsec_(csindex|integ_only|replay_protect|replay_window)' /opt/rd-supplicant/templates/kay.conf | tr -d ' ' | paste -sd' '")
grep -q csindex <<<"$cfg" && cs=指定あり || cs='macsec_csindex の指定なし（wpa_supplicant 2.12 の既定 0 = GCM-AES-128）'
row T08 "設定" 記録 "kay.conf: $cfg。$cs" "/opt/rd-supplicant/templates/kay.conf"
msline() { awk '/macsec[0-9]*:/{for(i=1;i<=NF;i++) if($i ~ /^(encrypt|validate|replay|window)$/) printf "%s %s ", $i, $(i+1)} /cipher suite/{sub(/^ +/, ""); printf "%s", $0}' "$1"; }
okms() { grep -q 'cipher suite: GCM-AES-\(128\|256\)' "$1" && grep -q 'encrypt on' "$1" && grep -q 'validate strict' "$1" && grep -q 'replay on window 0' "$1"; }
if [ -n "$V021" ] && [ -s "$V021/t02-macsec-a.txt" ] && [ -s "$V021/t02-macsec-b.txt" ]; then
  row T08 "実際の設定（v0.2.1 の T02 を再利用）" "$(okms "$V021/t02-macsec-a.txt" && okms "$V021/t02-macsec-b.txt" && echo 合格 || echo 不合格)" \
    "A: $(msline "$V021/t02-macsec-a.txt")／B: $(msline "$V021/t02-macsec-b.txt")" "vm4-20261212T0248/t02-macsec-{a,b}.txt"
  for x in "T02 t02-sw-out-b.pcap RDLAB-T02" "T07-ST-00 T07-ST-00-sw-out-b.pcap RDLAB-T07" "T07-ST-03 T07-ST-03-sw-out-b.pcap RDLAB-T07"; do
    read -r k f mk <<<"$x"; t=$(python3 -I "$MF" tci "$V021/$f" "$mk" | paste -sd' ')
    row T08 "回線上（v0.2.1 の $k、ケーブル2）" 記録 "$t" "vm4-20261212T0248/$f"
  done
else
  row T08 "実際の設定（v0.2.1 の T02 を再利用）" 観測不足 "V021 の t02-macsec-*.txt がない" "-"
fi
on a "ip macsec show" > "$E/t08-macsec-a.txt"; on b "ip macsec show" > "$E/t08-macsec-b.txt"
cap_start sw $PB out t08-sw-out-b
ping_m a $IPB $M08 5 t08-ping
cap_stop sw t08-sw-out-b
t=$(python3 -I "$MF" tci "$E/t08-sw-out-b.pcap" RDLAB-T08 | paste -sd' ')
ok=$(okms "$E/t08-macsec-a.txt" && okms "$E/t08-macsec-b.txt" && grep -q 'marker_RDLAB-T08=0' <<<"$t" && grep -q 'E=1 C=1' <<<"$t" && ! grep -q 'E=0' <<<"$t" && [ "$(pinged t08-ping)" = 届いた ] && echo 合格 || echo 不合格)
row T08 "実際の設定と回線上（今回の再確認）" "$ok" "A: $(msline "$E/t08-macsec-a.txt")／B: $(msline "$E/t08-macsec-b.txt")。MACsec ping A→B=$(pinged t08-ping)。ケーブル2: $t" "t08-macsec-{a,b}.txt, t08-sw-out-b.pcap, t08-ping.txt"

# ---------------- T09 完全性検証
log "--- T09"
n_icv0=$(icv_mka)
# (1) B が受信したことのない（PN が新しい）フレームを作る: B の ingress（タップの後、MACsec の前）で 0x88E5 を一時的に落とす
printf '%s\n' 'table netdev rdlab_t09 {' '  chain rx {' '    type filter hook ingress device "ens4" priority 0;' '    ether type 0x88e5 counter drop' '  }' '}' | on b "sudo nft -f -"
cap_start a ens4 out t09-a-gen; sleep 1
ping_m a $IPB $M09 1 t09-gen-ping; sleep 1
cap_stop a t09-a-gen
on b "sudo nft list table netdev rdlab_t09" > "$E/t09-b-nft-gen.txt"; on b "sudo nft delete table netdev rdlab_t09"
nftleft=$(on b "sudo nft list tables | grep -c rdlab_t09")
python3 -I "$MF" list "$E/t09-a-gen.pcap" > "$E/t09-a-gen.list"
ngen=$(grep -c "src=$MAC_A" "$E/t09-a-gen.list")
if [ "$ngen" != 1 ] || [ "$nftleft" != 0 ] || [ "$(pinged t09-gen-ping)" = 届いた ]; then
  row T09 全体 観測不足 "生成時の A の MACsec フレーム=$ngen 件（1 件であるべき）、生成時の ping=$(pinged t09-gen-ping)（届かないはず）、B の一時ルール残り=$nftleft" "t09-a-gen.list, t09-gen-ping.txt"
else
  F=$(python3 -I "$MF" hex "$E/t09-a-gen.pcap" 1)
  FP=$(python3 -I "$MF" mutate "$F" payload 2>>"$E/t09-mutate.txt"); FI=$(python3 -I "$MF" mutate "$F" icv 2>>"$E/t09-mutate.txt")
  # (2) 改変フレーム 2 件、続けて元のフレームを A のアクセス NIC から送る
  cap_start b ens4 in t09-b-in; cap_start b "$MSB" in t09-b-up; sleep 1
  snap T09; snapall t09-s0
  printf '%s\n%s\n' "$FP" "$FI" | on a "sudo python3 -I /var/tmp/macsec-frames.py send ens4 1" > "$E/t09-send.txt"
  sleep 1; snapall t09-s1
  echo "$F" | on a "sudo python3 -I /var/tmp/macsec-frames.py send ens4 1" >> "$E/t09-send.txt"
  sleep 1; snapall t09-s2; sdiff T09 > "$E/T09-switch-diff.txt"
  ping_m a $IPB $MNEW 3 t09-new-ping; sleep 1; snapall t09-s3
  cap_stop b t09-b-in; cap_stop b t09-b-up
  n_icv1=$(icv_mka)
  fp=$(python3 -I "$MF" find "$E/t09-b-in.pcap" "$FP"); fi=$(python3 -I "$MF" find "$E/t09-b-in.pcap" "$FI"); fo=$(python3 -I "$MF" find "$E/t09-b-in.pcap" "$F")
  so=$(cnt "$E/T09-switch-diff.txt" b macsec out); si=$(cnt "$E/T09-switch-diff.txt" a macsec in)
  up=$(tcpdump -n -r "$E/t09-b-up.pcap" -A 2>/dev/null | grep -c RDLAB-T09)
  nv=$(dv rxsc.InPktsNotValid t09-s1-b-ms.kv t09-s0-b-ms.kv); nva=$(dv rxsa0.InPktsNotValid t09-s1-b-ms.kv t09-s0-b-ms.kv)
  lt=$(dv rxsc.InPktsLate t09-s1-b-ms.kv t09-s0-b-ms.kv); ok1=$(dv rxsc.InPktsOK t09-s1-b-ms.kv t09-s0-b-ms.kv)
  oth=$(( $(dv secy.InPktsBadTag t09-s1-b-ms.kv t09-s0-b-ms.kv) + $(dv secy.InPktsNoSCI t09-s1-b-ms.kv t09-s0-b-ms.kv) + $(dv secy.InPktsUnknownSCI t09-s1-b-ms.kv t09-s0-b-ms.kv) + $(dv rxsc.InPktsNotUsingSA t09-s1-b-ms.kv t09-s0-b-ms.kv) + $(dv rxsc.InPktsUnusedSA t09-s1-b-ms.kv t09-s0-b-ms.kv) ))
  e1=$(dv IcmpInEchos t09-s1-b.icmp t09-s0-b.icmp)
  ok2=$(dv rxsc.InPktsOK t09-s2-b-ms.kv t09-s1-b-ms.kv); e2=$(dv IcmpInEchos t09-s2-b.icmp t09-s1-b.icmp); r2=$(dv IcmpInEchoReps t09-s2-a.icmp t09-s1-a.icmp)
  nv2=$(dv rxsc.InPktsNotValid t09-s2-b-ms.kv t09-s1-b-ms.kv); lt2=$(dv rxsc.InPktsLate t09-s2-b-ms.kv t09-s1-b-ms.kv)
  ok3=$(dv rxsc.InPktsOK t09-s3-b-ms.kv t09-s2-b-ms.kv); e3=$(dv IcmpInEchos t09-s3-b.icmp t09-s2-b.icmp)
  row T09 "フレームの準備" 記録 "B の ingress で一時的に 0x88E5 を落として A の ping 1 回分を生成（$(grep -o 'packets [0-9]*' "$E/t09-b-nft-gen.txt") 件を B の手前で破棄）。ルールは改変フレームの送信前に削除（残り=$nftleft）。元のフレーム: $(cat "$E/t09-a-gen.list")。$(paste -sd'；' "$E/t09-mutate.txt")" "t09-a-gen.pcap, t09-a-gen.list, t09-b-nft-gen.txt, t09-mutate.txt"
  row T09 "受信端末への到達" "$([ "$fp" = 1 ] && [ "$fi" = 1 ] && [ "${so:-0}" -ge 3 ] && echo 合格 || echo 観測不足)" "B の ens4 の受信捕捉に、本体改変=$fp 件、ICV 改変=$fi 件、元のフレーム=$fo 件（バイト一致）。Switch: ポートA の MACsec 入力 $si、ポートB の MACsec 出力 $so（遮断されていない）" "t09-b-in.pcap, T09-switch-diff.txt, t09-send.txt"
  row T09 "受信側の破棄（完全性検証）" "$([ "$nv" = 2 ] && [ "$nva" = 2 ] && [ "$lt" = 0 ] && [ "$ok1" = 0 ] && [ "$oth" = 0 ] && echo 合格 || echo 観測不足)" "改変 2 件の送信前後の B の受信統計の差分: RXSC InPktsNotValid +$nv、RXSA0 InPktsNotValid +$nva、InPktsLate +$lt（リプレイ判定ではない）、InPktsOK +$ok1、SecTAG・SCI・SA の異常 +$oth（validate strict）" "t09-s0-b-ms.txt, t09-s1-b-ms.txt"
  row T09 "上位層" "$([ "$e1" = 0 ] && [ "$up" = 1 ] && echo 合格 || echo 観測不足)" "改変 2 件の間の B の IcmpInEchos +$e1。B の MACsec IF の捕捉でマーカー RDLAB-T09 の echo request=$up 件（下の元のフレームの 1 件だけ）" "t09-b-up.pcap, t09-s*-b.icmp"
  row T09 "対照（同じ PN の元のフレーム）" "$([ "$ok2" = 1 ] && [ "$e2" = 1 ] && [ "$r2" = 1 ] && [ "$nv2" = 0 ] && [ "$lt2" = 0 ] && echo 合格 || echo 観測不足)" "改変していない元のフレームを同じ経路で送ると受理: InPktsOK +$ok2、InPktsNotValid +$nv2、InPktsLate +$lt2、B の IcmpInEchos +$e2、A の IcmpInEchoReps +$r2（改変フレームの PN は新しく、破棄の理由は改変だけ）" "t09-s1-*, t09-s2-*"
  row T09 "対照（新しい正常通信）" "$([ "$(pinged t09-new-ping)" = 届いた ] && [ "$ok3" -ge 3 ] && [ "$e3" = 3 ] && echo 合格 || echo 不合格)" "MACsec ping A→B 3 回=$(pinged t09-new-ping)、InPktsOK +$ok3、B の IcmpInEchos +$e3" "t09-new-ping.txt, t09-s3-*"
  row T09 "T05 の MKA の ICV 不一致との区別" 記録 "B の端末ログの MKPDU の ICV 不一致（Computed ICV is not equal）は試験の前後で $n_icv0 → $n_icv1 件。T09 の破棄はカーネル MACsec のデータフレーム（0x88E5）の受信統計で数え、MKA（EAPOL 0x888E）とは別" "T09 の b-console.log"
fi

# ---------------- T10 リプレイ保護
log "--- T10"
cap_start b ens4 in t10-b-in; cap_start b "$MSB" in t10-b-up; cap_start a ens4 out t10-a-out; sleep 1
snap T10; snapall t10-s0
ping_m a $IPB $M10 1 t10-first-ping
sleep 1; snapall t10-s1
cap_stop a t10-a-out
python3 -I "$MF" list "$E/t10-a-out.pcap" > "$E/t10-a-out.list"
n10=$(grep -c "src=$MAC_A" "$E/t10-a-out.list")
if [ "$n10" != 1 ] || [ "$(pinged t10-first-ping)" != 届いた ]; then
  row T10 全体 観測不足 "受理済みフレームの特定ができない（A の MACsec フレーム=$n10 件、最初の ping=$(pinged t10-first-ping)）" "t10-a-out.list"
else
  F=$(python3 -I "$MF" hex "$E/t10-a-out.pcap" 1)
  for i in 1 2 3; do echo "$F"; done | on a "sudo python3 -I /var/tmp/macsec-frames.py send ens4 1" > "$E/t10-send.txt"
  sleep 1; snapall t10-s2; sdiff T10 > "$E/T10-switch-diff.txt"
  ping_m a $IPB $MNEW 3 t10-new-ping; sleep 1; snapall t10-s3
  cap_stop b t10-b-in; cap_stop b t10-b-up
  fo=$(python3 -I "$MF" find "$E/t10-b-in.pcap" "$F"); so=$(cnt "$E/T10-switch-diff.txt" b macsec out)
  ok1=$(dv rxsc.InPktsOK t10-s1-b-ms.kv t10-s0-b-ms.kv); e1=$(dv IcmpInEchos t10-s1-b.icmp t10-s0-b.icmp)
  lt=$(dv rxsc.InPktsLate t10-s2-b-ms.kv t10-s1-b-ms.kv); ok2=$(dv rxsc.InPktsOK t10-s2-b-ms.kv t10-s1-b-ms.kv); nv=$(dv rxsc.InPktsNotValid t10-s2-b-ms.kv t10-s1-b-ms.kv)
  e2=$(dv IcmpInEchos t10-s2-b.icmp t10-s1-b.icmp); r2=$(dv IcmpInEchoReps t10-s2-a.icmp t10-s1-a.icmp)
  up=$(tcpdump -n -r "$E/t10-b-up.pcap" -A 2>/dev/null | grep -c RDLAB-T10)
  ok3=$(dv rxsc.InPktsOK t10-s3-b-ms.kv t10-s2-b-ms.kv); e3=$(dv IcmpInEchos t10-s3-b.icmp t10-s2-b.icmp)
  row T10 "正常な受理（再提示するフレーム）" "$([ "$ok1" = 1 ] && [ "$e1" = 1 ] && echo 合格 || echo 観測不足)" "MACsec ping A→B 1 回=届いた。B: InPktsOK +$ok1、IcmpInEchos +$e1。フレーム: $(cat "$E/t10-a-out.list")" "t10-a-out.pcap, t10-s0-*, t10-s1-*"
  row T10 "受信端末への到達" "$([ "$fo" = 4 ] && [ "${so:-0}" -ge 3 ] && echo 合格 || echo 観測不足)" "B の ens4 の受信捕捉で、同じバイト列のフレーム=$fo 件（最初の 1 件＋再提示 3 件）。Switch: ポートB の MACsec 出力 $so" "t10-b-in.pcap, T10-switch-diff.txt, t10-send.txt"
  row T10 "再受理されない（リプレイ判定）" "$([ "$lt" = 3 ] && [ "$ok2" = 0 ] && [ "$nv" = 0 ] && echo 合格 || echo 観測不足)" "再提示 3 件の前後の B の受信統計の差分: RXSC InPktsLate +$lt、InPktsOK +$ok2、InPktsNotValid +$nv（完全性検証の前に PN で破棄。replay on window 0）" "t10-s1-b-ms.txt, t10-s2-b-ms.txt"
  row T10 "上位層" "$([ "$e2" = 0 ] && [ "$r2" = 0 ] && [ "$up" = 1 ] && echo 合格 || echo 観測不足)" "再提示の間の B の IcmpInEchos +$e2、A の IcmpInEchoReps +$r2。B の MACsec IF の捕捉でマーカー RDLAB-T10 の echo request=$up 件（最初の 1 件だけ）" "t10-b-up.pcap, t10-s*-{a,b}.icmp"
  row T10 "対照（新しい正常通信）" "$([ "$(pinged t10-new-ping)" = 届いた ] && [ "$ok3" -ge 3 ] && [ "$e3" = 3 ] && echo 合格 || echo 不合格)" "MACsec ping A→B 3 回=$(pinged t10-new-ping)、InPktsOK +$ok3、B の IcmpInEchos +$e3" "t10-new-ping.txt, t10-s3-*"
fi
on a "sudo ip neigh del $IPB dev $MSA"; on b "sudo ip neigh del $IPA dev $MSB"; on a "rm -f /var/tmp/macsec-frames.py"
collect T08-10
log "=== T08〜T10 終了"
