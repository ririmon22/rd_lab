#!/bin/bash
# QEMU 4 台（sw、a、b、r）と、T07 ST-05 用の a2 のディスクと cloud-init の種を作る。
#   mkguests.sh CLOUD_IMAGE
# CLOUD_IMAGE は Ubuntu 24.04 の cloud image（noble-server-cloudimg-amd64.img）。
# 公開の SHA256SUMS と照合してから渡す。ゲストには配布物の DEPENDS.txt にある実行時の
# パッケージと tcpdump・nftables・chrony だけを入れ、コンパイラは入れない。
set -euo pipefail
IMG=${1:?usage: mkguests.sh CLOUD_IMAGE}
G=${RD_VM_DIR:-$HOME/.local/share/rd-lab-vm/guests}
mkdir -p "$G" && cd "$G"
cp "$IMG" base.img
[ -f id_ed25519 ] || ssh-keygen -q -t ed25519 -N '' -C rd-lab-guests -f id_ed25519
for g in sw a b r a2; do
cat > user-$g.yaml <<YAML
#cloud-config
hostname: rd-$g
users:
  - name: ubuntu
    sudo: ALL=(ALL) NOPASSWD:ALL
    shell: /bin/bash
    ssh_authorized_keys:
      - $(cat id_ed25519.pub)
package_update: true
packages: [tcpdump, nftables, python3, libnl-3-200, libnl-genl-3-200, libnl-route-3-200, libssl3t64, libtalloc2, libcrypt1, libnftables1, libgmp10, libjansson4, libmnl0, libnftnl11, libxtables12, chrony]
write_files:
  - path: /etc/sysctl.d/90-rdlab.conf
    content: |
      net.ipv6.conf.default.disable_ipv6=1
      net.ipv6.conf.all.disable_ipv6=1
runcmd:
  - [sysctl, --system]
  - [sh, -c, 'modprobe macsec || apt-get -y install linux-modules-extra-\$(uname -r); modprobe macsec; echo macsec=\$? > /var/tmp/rdlab-ready']
YAML
# 今回の試験で使った種と同じ内容（ゲスト内の名前は ens3 だった。管理 NIC は DHCP で取得できた）。
printf 'version: 2\nethernets:\n  mgmt:\n    match: {name: enp0s3}\n    dhcp4: true\n' > net-$g.yaml
printf 'instance-id: rd-%s\nlocal-hostname: rd-%s\n' $g $g > meta-$g.yaml
cloud-localds -N net-$g.yaml seed-$g.img user-$g.yaml meta-$g.yaml
qemu-img create -q -f qcow2 -F qcow2 -b base.img disk-$g.qcow2 8G
done
# 管理 NIC の転送ポート: sw 22241、a（a2 も）22242、b 22243、r 22244
for x in sw:22241 a:22242 b:22243 r:22244; do n=${x%%:*} p=${x##*:}
  printf '#!/bin/sh\nexec ssh -F /dev/null -i %s/id_ed25519 -o IdentitiesOnly=yes -o BatchMode=yes -o UserKnownHostsFile=%s/known_hosts -o StrictHostKeyChecking=accept-new -o ConnectTimeout=5 -o LogLevel=ERROR -p %s ubuntu@127.0.0.1 "$@"\n' "$G" "$G" $p > ssh-$n
  chmod +x ssh-$n
done
echo "guests prepared in $G"
