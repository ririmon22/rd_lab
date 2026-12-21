#!/usr/bin/env bash
# 端末の TPM 2.0 に EK と AK を作り、RADIUS に登録する公開情報を書き出す。
#
#   scripts/attest-enroll.sh <端末名> <client.pem> <出力先> [PCR の番号,...]
#
# 端末の上で、正しい状態で起動した直後に実行する。このときの PCR の値が期待値になる。
#   端末名        証明書の CN（A または B）
#   client.pem    その端末のクライアント証明書（AK と結び付ける）
#   出力先        新しく作るディレクトリ。<端末名>.ak.pub、<端末名>.ek.pub、registry.conf
#   PCR の番号    昇順、最大 8 個。既定 0,2,4,7（ファームウェア、拡張 ROM、ブートローダー、
#                 セキュアブート）
#
# 環境変数:
#   TPM2TOOLS_TCTI   TPM の接続先（rd-supplicant の tpm_tcti と同じ値。例 device:/dev/tpmrm0）
#   EK_HANDLE、AK_HANDLE   永続ハンドル（既定 0x81010001、0x81010002）。使用中なら中止する
#
# 出力先のファイルをすべて RADIUS の attest_registry のディレクトリに置き、2 台目以降は
# registry.conf の行を追記する。秘密は含まない（EK と AK の秘密鍵は TPM の外に出ない）。
# EK が本物の TPM のものかは、この手順では確かめない。端末を手元で管理できる場所で行うこと。
set -euo pipefail
umask 022
die() { printf '%s: %s\n' "${0##*/}" "$*" >&2; exit 1; }
[[ $# -ge 3 && $# -le 4 ]] || die "usage: attest-enroll.sh NAME CLIENT_CERT OUT_DIR [PCR,...]"
name=$1 cert=$2 out=$3 pcrs=${4:-0,2,4,7}
ek=${EK_HANDLE:-0x81010001} ak=${AK_HANDLE:-0x81010002}
[[ $name =~ ^[A-Za-z0-9._-]+$ ]] || die "invalid name: $name"
[[ $pcrs =~ ^[0-9]+(,[0-9]+){0,7}$ ]] || die "invalid PCR list: $pcrs"
for c in openssl tpm2_createek tpm2_createak tpm2_evictcontrol tpm2_readpublic tpm2_pcrread; do
    command -v "$c" >/dev/null || die "missing command: $c (tpm2-tools)"
done
fingerprint=$(openssl x509 -in "$cert" -outform DER | sha256sum | cut -d' ' -f1)
subject=$(openssl x509 -in "$cert" -noout -subject -nameopt multiline | sed -n 's/^ *commonName *= //p')
[[ $subject == "$name" ]] || die "certificate CN is '$subject', not '$name'"
[[ ! -e $out ]] || die "refusing to overwrite existing $out"
used=$(tpm2_getcap handles-persistent) || die "cannot access the TPM (check TPM2TOOLS_TCTI)"
for h in "$ek" "$ak"; do
    ! grep -qi -- "$h" <<< "$used" || die "handle $h is in use (set EK_HANDLE / AK_HANDLE)"
done

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
flush() { tpm2_flushcontext -t; tpm2_flushcontext -s; tpm2_flushcontext -l; }
{
    # EK は TCG の標準の雛形（ECC P-256）、AK は EK の下の制限付き署名鍵。
    tpm2_createek -c "$ek" -G ecc
    flush
    tpm2_createak -C "$ek" -c "$work/ak.ctx" -G ecc -g sha256 -s ecdsa
    flush
    tpm2_evictcontrol -C o -c "$work/ak.ctx" "$ak"
    flush
} > "$work/tpm.log" 2>&1 || { cat "$work/tpm.log" >&2; die "cannot create the keys"; }

mkdir -p -- "$out"
tpm2_readpublic -c "$ek" -f tss -o "$out/$name.ek.pub" >/dev/null
tpm2_readpublic -c "$ak" -f tss -o "$out/$name.ak.pub" >/dev/null
tpm2_pcrread "sha256:$pcrs" -o "$work/pcrs.bin" >/dev/null
mapfile -t values < <(od -An -v -tx1 -w32 "$work/pcrs.bin" | tr -d ' ')
IFS=, read -ra numbers <<< "$pcrs"
[[ ${#values[@]} -eq ${#numbers[@]} ]] || die "cannot read the SHA-256 PCRs $pcrs"
list=''
for i in "${!numbers[@]}"; do list+="${list:+,}${numbers[i]}=${values[i]}"; done
{
    echo "# <端末名> <証明書の SHA-256> <AK> <EK> <PCR>=<期待値>,..."
    echo "$name $fingerprint $name.ak.pub $name.ek.pub $list"
} > "$out/registry.conf"
printf 'Enrolled %s (PCR %s) in %s: copy its files next to the RADIUS attest_registry\n' "$name" "$pcrs" "$out"
