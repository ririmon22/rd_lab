#!/usr/bin/env bash
# バンドル内の秘密の値がログ・証跡・git に現れたら失敗にする。
#
#   tests/check-secrets.sh SECRETS_DIR EVIDENCE_DIR...
#
# 照合する値: RADIUS 共有秘密、すべての秘密鍵（*.key）の base64 行すべて。
# 試験が導出した MSK・CAK などの値（derived.key、16 進）も *.key として照合する。
# 一致はファイル名だけで報告し、値は表示しない。
set -euo pipefail
secrets=${1:?secrets dir}; shift
(( $# )) || { echo "usage: check-secrets.sh SECRETS_DIR EVIDENCE_DIR..." >&2; exit 2; }
patterns=$(mktemp)
trap 'rm -f -- "$patterns"' EXIT
{
    find "$secrets" -type f -name radius.secret -exec cat {} +
    find "$secrets" -type f -name '*.key' -exec grep -hv -- '-----' {} +
} | awk 'length($0) >= 16' | sort -u > "$patterns"
[[ -s $patterns ]] || { echo "no secret values found under $secrets" >&2; exit 2; }

status=0
# -a: pcap などのバイナリも調べる。-l: ファイル名だけ。
if leaks=$(grep -rlaF -f "$patterns" -- "$@" 2>/dev/null); then
    printf 'SECRET FOUND in: %s\n' $leaks
    status=1
fi
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
if git -C "$root" rev-parse --git-dir >/dev/null 2>&1; then
    if git -C "$root" grep -qF -f "$patterns" $(git -C "$root" rev-list --all) -- 2>/dev/null; then
        echo "SECRET FOUND in git history"; status=1
    fi
    if [[ -n $(git -C "$root" ls-files -- secrets run logs) ]]; then
        echo "secrets/run/logs tracked by git"; status=1
    fi
fi
(( status )) || echo "secret check: no RADIUS secret, private key or derived key material found in $* or git"
exit "$status"
