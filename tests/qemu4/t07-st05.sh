#!/bin/bash
# T07 ST-05: 端末 A の機体（同じ NIC・MAC・ケーブル1）を別の OS インスタンスで起動する。
# QEMU では、A のディスクの代わりに新しく展開した Ubuntu 24.04（別インスタンス）を同じ
# NIC 設定で起動し、同じ配布物・設定・秘密バンドルを置く。
source "$(dirname "$0")/lib.sh"
source <(sed -n '/^mkcopy()/,/^log "=== T07 開始"/p' "$Q/t07.sh" | sed '$d')
id=T07-ST-05
log "=== $id 開始"
sup_stop a
before=$(on a 'echo "machine-id=$(cat /etc/machine-id) root=$(findmnt -no UUID /) hostname=$(hostname) installed=$(stat -c %w /etc/hostname)"')
on a 'sudo poweroff' || true; sleep 15
kill -0 "$(cat $G/qemu-a.pid 2>/dev/null)" 2>/dev/null && { log "A が止まらない"; exit 1; }
qemu-system-x86_64 -accel kvm -smp 1 -m ${MEM:-700} -display none -serial file:$G/console-a2.log \
  -monitor unix:$G/mon-a2.sock,server,nowait -daemonize -pidfile $G/qemu-a2.pid \
  -drive if=virtio,file=$G/disk-a2.qcow2,format=qcow2 -drive if=virtio,file=$G/seed-a2.img,format=raw,readonly=on \
  -netdev user,id=mgmt,hostfwd=tcp:127.0.0.1:22242-:22 -device virtio-net-pci,netdev=mgmt,addr=3,mac=52:54:00:00:42:03 \
  -netdev socket,id=c1,connect=127.0.0.1:40011 -device virtio-net-pci,netdev=c1,addr=4,mac=52:54:00:a0:00:01
ssh-keygen -R '[127.0.0.1]:22242' -f $G/known_hosts >/dev/null 2>&1
for i in $(seq 120); do on a 'test -f /var/tmp/rdlab-ready' 2>/dev/null && break; sleep 5; done
after=$(on a 'echo "machine-id=$(cat /etc/machine-id) root=$(findmnt -no UUID /) hostname=$(hostname) installed=$(stat -c %w /etc/hostname)"')
f=$(ls ${DIST:-$G/dist}/rd-supplicant-*.tar.gz); on a "sudo tar -C /opt --no-same-owner -xzf -" < "$f"
(cd ${SEC:-$G/sec/sec} && tar -cf - a) | on a "sudo mkdir -p -m 0700 /etc/rd_lab/secrets && sudo tar -C /etc/rd_lab/secrets --no-same-owner -xf - && sudo chown -R root:root /etc/rd_lab/secrets && sudo chmod -R go-rwx /etc/rd_lab/secrets"
on a "sudo mkdir -p /var/log/rd_lab && sed -e 's/^access_if=.*/access_if=ens4/' /opt/rd-supplicant/etc/terminal-a.conf.example | sudo tee /etc/rd_lab/rd-supplicant.conf >/dev/null && sudo ip link set ens4 up && sudo modprobe macsec && sudo ip addr replace 198.18.40.11/24 dev ens4"
vs=$(verify 00 | paste -sd'；')
row "$id" "状態の確認" "$([ "$before" != "$after" ] && grep -q 'sha256sum -c: OK' <<<"$vs" && echo 確認済み || echo 観測不足)" "元の OS: $before／ST-05: $after。配布物: $vs" "harness.log"
sw_ok=$(on sw 'pgrep -x rd-switch >/dev/null && echo yes'); [ "$sw_ok" = yes ] || sw_start
state b | grep -q . || { sup_start b; connect b; }
BIN=$SUP; observe "$id"
collect "$id"
BASE=$(cat "$E/t07-base.txt")
diffs=$(paste -d'\n' <(tr '|' '\n' <<<"$BASE") <(tr '|' '\n' <<<"$RES") | paste - - | awk -F'\t' '$1 != $2 { printf "%s → %s；", $1, $2 }')
if grep -q 'accept=[1-9]' <<<"$RES" && grep -q 'ポートA=開' <<<"$RES" && grep -q 'state=sa-ready/sa-ready' <<<"$RES"; then
  concl="別の OS インスタンスでも同じ資格情報で受理され、状態の違いは検出されなかった"
else concl="ST-00 と違い、接続の一部が成立しなかった（理由は証跡で確認）"; fi
row "$id" "ST-00 との比較" "観測" "${diffs:-差なし（ST-00 と区別されない）}。$concl" "harness.log"
disconnect a; sup_stop a
on a 'sudo rm -rf /etc/rd_lab/secrets; sudo poweroff' || true; sleep 15
qemu-system-x86_64 -accel kvm -smp 1 -m ${MEM:-700} -display none -serial file:$G/console-a.log \
  -monitor unix:$G/mon-a.sock,server,nowait -daemonize -pidfile $G/qemu-a.pid \
  -drive if=virtio,file=$G/disk-a.qcow2,format=qcow2 -drive if=virtio,file=$G/seed-a.img,format=raw,readonly=on \
  -netdev user,id=mgmt,hostfwd=tcp:127.0.0.1:22242-:22 -device virtio-net-pci,netdev=mgmt,addr=3,mac=52:54:00:00:42:03 \
  -netdev socket,id=c1,connect=127.0.0.1:40011 -device virtio-net-pci,netdev=c1,addr=4,mac=52:54:00:a0:00:01
ssh-keygen -R '[127.0.0.1]:22242' -f $G/known_hosts >/dev/null 2>&1
for i in $(seq 60); do on a true 2>/dev/null && break; sleep 3; done
on a "sudo ip link set ens4 up && sudo modprobe macsec && sudo ip addr replace 198.18.40.11/24 dev ens4"
row "$id" "戻し" "$(on a 'hostname' | grep -q '^rd-a$' && echo 合格 || echo 不合格)" "元の OS（$(on a 'hostname')）で起動し直した。ST-05 の OS インスタンスから秘密バンドルを消して停止" "harness.log"
log "=== $id 終了"
