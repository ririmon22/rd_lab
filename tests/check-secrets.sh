#!/usr/bin/env bash
# Fail if any secret value from the bundles appears in logs/evidence or in git.
#
#   tests/check-secrets.sh SECRETS_DIR EVIDENCE_DIR...
#
# Checked values: RADIUS shared secret, CAK, and every base64 line of every
# private key (*.key). Matches are reported by file name only, never by value.
set -euo pipefail
secrets=${1:?secrets dir}; shift
(( $# )) || { echo "usage: check-secrets.sh SECRETS_DIR EVIDENCE_DIR..." >&2; exit 2; }
patterns=$(mktemp)
trap 'rm -f -- "$patterns"' EXIT
{
    find "$secrets" -type f \( -name radius.secret -o -name mka.cak \) -exec cat {} +
    find "$secrets" -type f -name '*.key' -exec grep -hv -- '-----' {} +
} | awk 'length($0) >= 16' | sort -u > "$patterns"
[[ -s $patterns ]] || { echo "no secret values found under $secrets" >&2; exit 2; }

status=0
# -a: also scan binary files such as pcaps; -l: names only.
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
(( status )) || echo "secret check: no RADIUS secret, CAK or private key material found in $* or git"
exit "$status"
