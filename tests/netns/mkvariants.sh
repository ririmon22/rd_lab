#!/usr/bin/env bash
# 正規の秘密バンドルから、試験用の証明書と鍵の変種を作る。秘密の値は表示しない。
#
#   mkvariants.sh SECRETS_DIR OUT_DIR         c1 c2 c4 c6 c7 c8 k1 k2 を作る（OUT_DIR は新規）
#   mkvariants.sh SECRETS_DIR OUT_DIR c9      c9 だけを作る（既存の OUT_DIR に足す。作り直しも可）
#
#   c1 別の CA が発行した A の証明書      c2 期限切れ（CN=A）        c4 端末の ca.pem だけ別の CA
#   c6 登録外の CN（C）                   c7 有効期間が 1 日後から   c8 期限切れの RADIUS 証明書
#   c9 有効期間の終わりが作成から 5 分後   k1 端末 B の CAK だけ Switch と違う   k2 端末 B の CKN だけ Switch と違う
#
# Ubuntu 24.04 の OpenSSL 3.0 には x509 -not_before がないので、日付の指定に openssl ca を使う。
set -euo pipefail
umask 077
sec=$(cd -- "${1:?SECRETS_DIR}" && pwd)
out=${2:?OUT_DIR}
only=${3:-all}
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
[[ $only == c9 || ! -e $out ]] || { echo "exists: $out" >&2; exit 1; }
mkdir -p -- "$out"
out=$(cd -- "$out" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/new"; : > "$work/index.txt"
cat > "$work/ca.cnf" <<CNF
[ca]
default_ca = rd
[rd]
database = $work/index.txt
new_certs_dir = $work/new
certificate = $sec/issuer/ca.pem
private_key = $sec/issuer/ca.key
default_md = sha256
policy = any
unique_subject = no
rand_serial = yes
[any]
commonName = supplied
[client]
basicConstraints = critical,CA:FALSE
keyUsage = critical,digitalSignature
extendedKeyUsage = clientAuth
[server]
basicConstraints = critical,CA:FALSE
keyUsage = critical,digitalSignature
extendedKeyUsage = serverAuth
subjectAltName = DNS:radius.rd-lab.test
CNF
stamp() { date -u -d "$1" +%Y%m%d%H%M%SZ; }
# issue 変種 ファイル名 CN 拡張 開始 終了
issue() {
    local dir=$out/$1 name=$2 cn=$3 ext=$4 from to
    from=$(stamp "$5") to=$(stamp "$6")
    mkdir -p "$dir"
    openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out "$dir/$name.key" 2>/dev/null
    openssl req -new -key "$dir/$name.key" -subj "/CN=$cn" -out "$work/req.csr"
    openssl ca -batch -notext -config "$work/ca.cnf" -extensions "$ext" -in "$work/req.csr" \
        -out "$dir/$name.pem" -startdate "$from" -enddate "$to" 2>/dev/null
    cp "$sec/issuer/ca.pem" "$dir/ca.pem"
}
# 端末 A の変種は、証明書以外（CAK/CKN）を正規のままにする。拒否の原因を 1 つに絞るため。
with_mka() { cp -p "$sec/a/mka.cak" "$sec/a/mka.ckn" "$out/$1/"; }

if [[ $only == c9 ]]; then
    issue c9 client A client '1 minute ago' '5 minutes'; with_mka c9
    openssl x509 -noout -dates -in "$out/c9/client.pem"
    exit
fi
"$root/scripts/pki.sh" init "$work/other" > /dev/null
mkdir "$out/c1" "$out/c4"
cp "$work"/other/a/client.{pem,key} "$sec/a/ca.pem" "$out/c1/"; with_mka c1
cp "$sec"/a/client.{pem,key} "$work/other/a/ca.pem" "$out/c4/"; with_mka c4
issue c2 client A client '60 days ago' '30 days ago'; with_mka c2
issue c6 client C client '1 minute ago' '30 days'; with_mka c6
issue c7 client A client '1 day' '30 days'; with_mka c7
issue c8 radius radius.rd-lab.test server '60 days ago' '30 days ago'
cp -p "$sec/radius/radius.secret" "$out/c8/"
cp -pr "$sec/b" "$out/k1"; openssl rand -hex 32 > "$out/k1/mka.cak"
cp -pr "$sec/b" "$out/k2"; openssl rand -hex 16 > "$out/k2/mka.ckn"
chmod -R go-rwx "$out"
ls "$out"
