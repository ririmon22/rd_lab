#!/bin/bash
# ビルド機: 正規の PKI と、試験仕様書の変種 C1〜C6・K1・K2 を作る。値は表示しない。
set -euo pipefail
umask 077
# ビルド機のソースツリー（~/rd_lab）で、~/sec（正規）と ~/sec-test（変種）を作る。
cd ~/rd_lab
rm -rf ~/sec ~/sec-other ~/sec-test
scripts/pki.sh init ~/sec >/dev/null
scripts/pki.sh init ~/sec-other >/dev/null
T=~/sec-test; mkdir -p $T
mk() { mkdir -p $T/$1; }
# C1: 別 CA の端末証明書、ca.pem は正規
mk c1; cp ~/sec-other/a/client.pem ~/sec-other/a/client.key $T/c1/; cp ~/sec/a/ca.pem $T/c1/
# C4: 端末の ca.pem だけ別 CA
mk c4; cp ~/sec/a/client.pem ~/sec/a/client.key $T/c4/; cp ~/sec-other/a/ca.pem $T/c4/
# C2（期限切れ CN=A）、C6（CN=C）: 正規 CA で openssl ca（OpenSSL 3.0）
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir $W/new; : > $W/index.txt
cat > $W/ca.cnf <<CNF
[ca]
default_ca = rd
[rd]
dir = $W
database = $W/index.txt
new_certs_dir = $W/new
certificate = $HOME/sec/issuer/ca.pem
private_key = $HOME/sec/issuer/ca.key
default_md = sha256
policy = any
unique_subject = no
copy_extensions = none
rand_serial = yes
[any]
commonName = supplied
[ext]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=clientAuth
CNF
issue() { # dir CN [ca の日付オプション…]
  local d=$T/$1 cn=$2; shift 2; mk $(basename $d)
  openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out $d/client.key 2>/dev/null
  openssl req -new -key $d/client.key -subj "/CN=$cn" -out $W/req.csr
  openssl ca -batch -notext -config $W/ca.cnf -extensions ext -in $W/req.csr -out $d/client.pem "$@" 2>/dev/null
  cp ~/sec/a/ca.pem $d/
}
issue c2 A -startdate 20260101000000Z -enddate 20260201000000Z
issue c6 C -days 30
# K1: B の CAK だけ別、K2: B の CKN だけ別
for k in k1 k2; do mk $k; cp -p ~/sec/b/* $T/$k/; done
openssl rand -hex 32 > $T/k1/mka.cak
openssl rand -hex 16 > $T/k2/mka.ckn
chmod -R go-rwx $T
# 事前の確認（値は出さない）
v() { openssl verify -CAfile "$1" "$2" >/dev/null 2>&1 && echo 成功 || echo "失敗($(openssl verify -CAfile "$1" "$2" 2>&1 | grep -o 'error [0-9]* at [0-9]* depth lookup: [^\n]*' | head -1))"; }
echo "C1 正規CAで検証: $(v ~/sec/issuer/ca.pem $T/c1/client.pem); $(openssl x509 -noout -subject -issuer -in $T/c1/client.pem | tr '\n' ' ')"
echo "C2 正規CAで検証: $(v ~/sec/issuer/ca.pem $T/c2/client.pem); $(openssl x509 -noout -subject -dates -in $T/c2/client.pem | tr '\n' ' ')"
echo "C3 正規の A の証明書: $(openssl x509 -noout -subject -in ~/sec/a/client.pem)"
echo "C4 別CAで RADIUS 証明書を検証: $(v $T/c4/ca.pem ~/sec/radius/radius.pem)"
echo "C5 RADIUS 証明書の SAN: $(openssl x509 -noout -ext subjectAltName -in ~/sec/radius/radius.pem | tail -1 | tr -d ' ')"
echo "C6 正規CAで検証: $(v ~/sec/issuer/ca.pem $T/c6/client.pem); $(openssl x509 -noout -subject -in $T/c6/client.pem)"
c() { cmp -s "$1" "$2" && echo 一致 || echo 不一致; }
echo "K1 CAK(A と): $(c ~/sec/a/mka.cak $T/k1/mka.cak) CKN(A と): $(c ~/sec/a/mka.ckn $T/k1/mka.ckn)"
echo "K2 CAK(A と): $(c ~/sec/a/mka.cak $T/k2/mka.cak) CKN(A と): $(c ~/sec/a/mka.ckn $T/k2/mka.ckn)"
echo "正規 B の CAK/CKN(A と): $(c ~/sec/a/mka.cak ~/sec/b/mka.cak)/$(c ~/sec/a/mka.ckn ~/sec/b/mka.ckn)"
