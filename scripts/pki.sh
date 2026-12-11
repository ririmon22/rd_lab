#!/usr/bin/env bash
# Issue the lab CA, role certificates and pre-shared secrets on the Ubuntu 24.04
# issuing host, then split them into per-role bundles for distribution.
#
#   scripts/pki.sh init [DIR]     DIR defaults to ./secrets (git-ignored)
#
# Bundles (copy each only to its own role, keep mode 0700/0600):
#   DIR/issuer/  CA key and CA certificate - stays on the issuing host
#   DIR/radius/  ca.pem radius.pem radius.key radius.secret
#   DIR/switch/  radius.secret            (Linux Switch; commercial: enter it on the NAS)
#   DIR/a/ DIR/b/  ca.pem client.pem client.key mka.cak mka.ckn
# Secret values are never printed. Names must match the role configs:
# RADIUS_SERVER_NAME = radius_server_name (config/supplicant-*.conf) and the
# A/B CNs = identity, accepted by config/radius/sites-enabled/rd_lab.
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

# issue KEYFILE CERTFILE CN EXTENSIONS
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

# RADIUS shared secret (NAS <-> RADIUS). Hex avoids quoting issues on NAS CLIs.
openssl rand -hex 16 > radius/radius.secret
cp radius/radius.secret switch/radius.secret
# One pre-shared CAK/CKN pair for the fixed A/B pair (256-bit CAK, 128-bit CKN).
openssl rand -hex 32 > a/mka.cak
openssl rand -hex 16 > a/mka.ckn
cp a/mka.cak b/mka.cak
cp a/mka.ckn b/mka.ckn

chmod -R go-rwx "$dir"
for side in a b; do
    openssl verify -CAfile issuer/ca.pem "$side/client.pem" >/dev/null
done
openssl verify -CAfile issuer/ca.pem radius/radius.pem >/dev/null
printf 'Issued role bundles in %s (issuer/ radius/ switch/ a/ b/). Secrets not shown.\n' "$dir"
