#!/bin/bash
# 配布物（DIST）と秘密バンドル（SEC）を各ゲストに置き、設定を作る。
set -euo pipefail
DIST=$1 SEC=$2
G=${RD_VM_DIR:-$HOME/.local/share/rd-lab-vm/guests}
on() { local g=$1; shift; "$G/ssh-$g" "$@"; }
push_pkg() { # guest pkg
  local f; f=$(ls "$DIST"/$2-*.tar.gz)
  on $1 "sudo rm -rf /opt/$2 && sudo tar -C /opt --no-same-owner -xzf -" < "$f"
  on $1 "cd /opt/$2 && sha256sum -c --quiet MANIFEST.sha256 && echo \"$1 $2 \$(cat VERSION) manifest=OK\""
}
push_sec() { # guest role
  (cd "$SEC" && tar -cf - "$2") | on $1 "sudo mkdir -p -m 0700 /etc/rd_lab/secrets && sudo rm -rf /etc/rd_lab/secrets/$2 && sudo tar -C /etc/rd_lab/secrets --no-same-owner -xf - && sudo chown -R root:root /etc/rd_lab/secrets && sudo chmod -R go-rwx /etc/rd_lab/secrets"
}
for t in a b; do
  push_pkg $t rd-supplicant; push_sec $t $t
  on $t "sudo mkdir -p /var/log/rd_lab && sed -e 's/^access_if=.*/access_if=ens4/' /opt/rd-supplicant/etc/terminal-$t.conf.example | sudo tee /etc/rd_lab/rd-supplicant.conf >/dev/null && sudo ip link set ens4 up && sudo modprobe macsec"
done
on a 'sudo ip addr replace 198.18.40.11/24 dev ens4'
on b 'sudo ip addr replace 198.18.40.12/24 dev ens4'
push_pkg sw rd-switch; push_sec sw switch
on sw "sed -e 's/^port_a=.*/port_a=ens4/' -e 's/^port_b=.*/port_b=ens5/' -e 's/^radius_if=.*/radius_if=ens6/' /opt/rd-switch/etc/switch.conf.example | sudo tee /etc/rd_lab/rd-switch.conf >/dev/null && sudo ip link set ens6 up && sudo ip addr replace 192.0.2.2/24 dev ens6"
push_pkg r rd-radius; push_sec r radius
on r "sed -e 's/^listen_if=.*/listen_if=ens4/' /opt/rd-radius/etc/radius.conf.example | sudo tee /etc/rd_lab/rd-radius.conf >/dev/null && sudo ip link set ens4 up && sudo ip addr replace 192.0.2.1/24 dev ens4"
