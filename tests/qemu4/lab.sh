#!/bin/bash
# rd_lab 構成 B の QEMU 4 台（Linux Switch / 端末 A / 端末 B / RADIUS）。
# 試験リンクは QEMU の socket netdev（点対点の L2。ケーブル1〜3 に相当）。
# 管理 NIC（ゲスト内では ens3）は各ゲスト専用の user ネットワーク（ゲスト間は届かない）。
G=${RD_VM_DIR:-$HOME/.local/share/rd-lab-vm/guests}
Q=$(cd "$(dirname "$0")" && pwd)
MEM=${MEM:-700}
start() { # name sshport [netdev...]
  local g=$1 port=$2; shift 2
  qemu-system-x86_64 -accel kvm -smp 1 -m $MEM -display none -serial file:$G/console-$g.log \
    -monitor unix:$G/mon-$g.sock,server,nowait -daemonize -pidfile $G/qemu-$g.pid \
    -drive if=virtio,file=$G/disk-$g.qcow2,format=qcow2 -drive if=virtio,file=$G/seed-$g.img,format=raw,readonly=on \
    -netdev user,id=mgmt,hostfwd=tcp:127.0.0.1:$port-:22 -device virtio-net-pci,netdev=mgmt,addr=3,mac=52:54:00:00:${port: -2}:03 "$@"
}
case $1 in
up)
  start sw 22241 \
    -netdev socket,id=c1,listen=127.0.0.1:40011 -device virtio-net-pci,netdev=c1,addr=4,mac=52:54:00:5e:00:01 \
    -netdev socket,id=c2,listen=127.0.0.1:40012 -device virtio-net-pci,netdev=c2,addr=5,mac=52:54:00:5e:00:02 \
    -netdev socket,id=c3,listen=127.0.0.1:40013 -device virtio-net-pci,netdev=c3,addr=6,mac=52:54:00:5e:00:03
  sleep 1
  start a 22242 -netdev socket,id=c1,connect=127.0.0.1:40011 -device virtio-net-pci,netdev=c1,addr=4,mac=52:54:00:a0:00:01
  start b 22243 -netdev socket,id=c2,connect=127.0.0.1:40012 -device virtio-net-pci,netdev=c2,addr=4,mac=52:54:00:b0:00:01
  start r 22244 -netdev socket,id=c3,connect=127.0.0.1:40013 -device virtio-net-pci,netdev=c3,addr=4,mac=52:54:00:c0:00:01
  ;;
down)
  for g in a b r sw; do [ -f $G/qemu-$g.pid ] && kill $(cat $G/qemu-$g.pid) 2>/dev/null; done ;;
mon) # mon GUEST 'set_link c3 off'
  python3 -I $Q/mon.py $G/mon-$2.sock "$3" ;;
esac
