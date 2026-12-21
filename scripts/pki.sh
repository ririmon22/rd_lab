#!/usr/bin/env bash
# 発行用の Ubuntu 24.04 ホストでラボ CA、役割別証明書、事前共有の秘密を発行し、
# 配布用に役割別バンドルへ分ける。
#
#   scripts/pki.sh init [DIR]     DIR の既定は ./secrets（git 管理外）
#
# バンドル（それぞれ自分の役割にだけコピーし、モード 0700/0600 を保つ）:
#   DIR/issuer/  CA 秘密鍵と CA 証明書 - 発行用ホストに残す
#   DIR/radius/  ca.pem radius.pem radius.key radius.secret
#   DIR/switch/  radius.secret  a/mka.cak a/mka.ckn  b/mka.cak b/mka.ckn
#                （Linux Switch 用。商用機では共有秘密と CAK/CKN を NAS に入力する）
#   DIR/a/ DIR/b/  ca.pem client.pem client.key mka.cak mka.ckn
# 秘密の値は表示しない。名前は各役割の設定と一致させる:
# RADIUS_SERVER_NAME = radius_server_name（src/supplicant/etc/terminal-*.conf.example）、A/B の
# CN = identity（src/radius/raddb/sites-enabled/rd_lab で受け入れる）。
set -euo pipefail
umask 077
die() { printf '%s: %s\n' "${0##*/}" "$*" >&2; exit 1; }
RADIUS_SERVER_NAME=${RADIUS_SERVER_NAME:-radius.rd-lab.test}
A_IDENTITY=A B_IDENTITY=B

[[ ${1:-} == init ]] || die "usage: pki.sh init [DIR]"
dir=${2:-$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)/secrets}
command -v openssl >/dev/null || die "missing command: openssl"
[[ ! -e $dir ]] || die "refusing to overwrite existing $dir"
umask 077
mkdir -p -- "$dir"
dir=$(cd -- "$dir" && pwd)
mkdir -- "$dir"/{issuer,radius,switch,a,b}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$dir"

days=${PKI_DAYS:-90}
key() { openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out "$1" 2>/dev/null; }

key issuer/ca.key
openssl req -new -x509 -key issuer/ca.key -days "$days" -subj "/CN=rd_lab Local CA" \
    -addext "basicConstraints=critical,CA:TRUE" \
    -addext "keyUsage=critical,keyCertSign,cRLSign" -out issuer/ca.pem

# issue 鍵ファイル 証明書ファイル CN 拡張
issue() {
    local keyfile=$1 cert=$2 cn=$3 ext=$4
    key "$keyfile"
    openssl req -new -key "$keyfile" -subj "/CN=$cn" -out "$work/req.csr"
    printf '%s\n' "$ext" > "$work/ext.cnf"
    openssl x509 -req -in "$work/req.csr" -CA issuer/ca.pem -CAkey issuer/ca.key \
        -set_serial "0x$(openssl rand -hex 16)" -days "$days" -sha256 \
        -extfile "$work/ext.cnf" -out "$cert" 2>/dev/null
}

issue radius/radius.key radius/radius.pem "$RADIUS_SERVER_NAME" "basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=serverAuth
subjectAltName=DNS:$RADIUS_SERVER_NAME"
for side in a b; do
    cn=A_IDENTITY; [[ $side == b ]] && cn=B_IDENTITY
    issue "$side/client.key" "$side/client.pem" "${!cn}" "basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=clientAuth"
done
for role in radius a b; do cp issuer/ca.pem "$role/ca.pem"; done

# RADIUS 共有秘密（NAS <-> RADIUS）。NAS の CLI で引用符の問題が出ないよう hex にする。
openssl rand -hex 16 > radius/radius.secret
cp radius/radius.secret switch/radius.secret
# 端末と Switch の間のリンクごとに、別々の事前共有 CAK/CKN（CAK 256 bit、CKN 128 bit）。
for side in a b; do
    openssl rand -hex 32 > "$side/mka.cak"
    openssl rand -hex 16 > "$side/mka.ckn"
    mkdir "switch/$side"
    cp "$side/mka.cak" "$side/mka.ckn" "switch/$side/"
done

chmod -R go-rwx "$dir"
for side in a b; do
    openssl verify -CAfile issuer/ca.pem "$side/client.pem" >/dev/null
done
openssl verify -CAfile issuer/ca.pem radius/radius.pem >/dev/null
printf 'Issued role bundles in %s (issuer/ radius/ switch/ a/ b/). Secrets not shown.\n' "$dir"
