#!/bin/bash
# T13 接続時間の計測（端末 A の初回接続を N 回）。LABEL=att（本ブランチ）または base（baseline-v0.2.3）。
#   使い方: E=<証跡> LABEL=att N=20 tests/qemu4/t13.sh
# 各試行: A を切断してポートが閉じたのを確かめ、端末 A で probe-connect.py を起動してから接続操作を
# 行う。B は接続したまま（A の MKA の対向）。記録するもの:
#   - 端末 A の probe（単調時計）: EAPOL-Start 送信 → EAP-Success 受信 → 最初の MKPDU → 最初の
#     MACsec 送受信 → MACsec 経由の最初の Echo 応答（最初の双方向通信）
#   - 端末 A の rd-supplicant の計測事象（att のみ、試行 ID 付き。ダミー証拠生成時間を含む）
#   - RADIUS の attest-timing 行（att のみ、同じ試行 ID。証明書認証、nonce 送信→証拠受信、検証、判定→最終）
#   - Switch の「ポート認可 認可（開）」の EAPOL-Start 受信からの経過（Switch の単調時計）
# 経過時間はすべて同じノードの単調時計の差。ノードをまたぐ対応付けは試行 ID と実時刻で行う。
# ダミーの時間は実 TPM の処理時間ではない。
source "$(dirname "$0")/lib.sh"
LABEL=${LABEL:?att or base} N=${N:-20}
OUT="$E/T13-$LABEL.jsonl"; : > "$OUT"
log "=== T13 開始 LABEL=$LABEL N=$N"
on a 'cat > /var/tmp/probe-connect.py' < "$Q/probe-connect.py"
r_start || exit 1; sw_start || exit 1
sup_start a || exit 1; sup_start b || exit 1
connect b; wait_for 5 port_open $PB
connect a; wait_for 60 both_sa || { log "sa-ready にならない"; exit 1; }
for i in $(seq 1 "$N"); do
  disconnect a; wait_for 10 port_closed $PA || { log "試行 $i: ポートA が閉じない"; continue; }
  sleep 3
  dn=$(decisions | wc -l); sn=$(on sw 'wc -l < /var/tmp/switch.console'); an=$(lines a)
  on a "sudo rm -f /var/tmp/probe.json /var/tmp/probe.err; sudo setsid sh -c 'python3 -I /var/tmp/probe-connect.py ens4 $IPB 60 /var/tmp/probe.json 2>/var/tmp/probe.err >/dev/null' </dev/null >/dev/null 2>&1 &"
  wait_for 5 on a 'grep -q "probe ready" /var/tmp/probe.err' || { log "試行 $i: probe が起動しない"; continue; }
  menu a 1 >/dev/null
  wait_for 70 on a 'test -s /var/tmp/probe.json' || { log "試行 $i: probe の結果なし"; continue; }
  wait_for 30 seen_since a "$an" 'SA成立\|送受信SA有効\|sa-ready' >/dev/null
  probe=$(on a 'cat /var/tmp/probe.json')
  sup=$(since a "$an" | grep '段階=計測' | tail -1 | sed 's/^.*理由=//')
  rad=$(decisions | tail -n +$((dn + 1)) | grep -E '^[0-9-]+ [0-9:]+ attest-timing .*calling=52-54-00-A0-00-01' | tail -1 | sed 's/^.*理由=//')
  swo=$(on sw "tail -n +$((sn + 1)) /var/tmp/switch.console" | grep 'ens4/' | grep '結果=認可（開）' | tail -1 | sed -n 's/.*EAPOL-Start 受信から \(-\?[0-9.]*\) ms.*/\1/p')
  python3 -I - "$i" "$LABEL" "$probe" "$sup" "$rad" "${swo:-}" >> "$OUT" <<'EOF'
import json, sys
i, label, probe, sup, rad, swo = sys.argv[1:7]
print(json.dumps({"trial": int(i), "label": label, "probe": json.loads(probe), "sup": sup, "radius": rad,
                  "switch_start_to_open_ms": float(swo) if swo else None}, ensure_ascii=False))
EOF
  log "試行 $i/$N: $(python3 -I -c 'import json,sys; p=json.loads(sys.argv[1]); print(p["result"], "start→echo=%.1f ms" % ((p["echo"]["mono_us"]-p["start"]["mono_us"])/1000) if "echo" in p and "start" in p else "")' "$probe") switch=${swo:-?}ms"
done
collect "T13-$LABEL"
python3 -I "$Q/t13-summary.py" "$OUT" > "$E/T13-$LABEL-summary.md"
log "=== T13 終了 LABEL=$LABEL"
