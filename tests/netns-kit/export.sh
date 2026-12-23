#!/usr/bin/env bash
# ビルド済みの3役割とは別に、試験用スクリプトだけを配備する（一般ユーザー）。
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
dest=${1:?使い方: bash tests/netns-kit/export.sh WORKDIR/scripts}
[[ ! -e $dest ]] || { echo "既存のフォルダは上書きしない: $dest" >&2; exit 1; }
mkdir -p "$dest/helpers/"{scripts,tests/netns}
for f in "$repo"/tests/netns-kit/*.sh; do install -m 0755 "$f" "$dest/"; done
for f in "$repo"/tests/netns/*.{sh,py}; do
    [[ -f $f ]] && install -m 0755 "$f" "$dest/helpers/tests/netns/"
done
for f in send-frames.py switch-observe.sh check-secrets.sh; do
    install -m 0755 "$repo/tests/$f" "$dest/helpers/tests/"
done
install -m 0755 "$repo/scripts/pki.sh" "$dest/helpers/scripts/"
# 予行時の絶対パスを portable 環境に対応させた版を同梱する。
git -C "$repo" rev-parse HEAD > "$dest/helpers/source-commit.txt"
echo "スクリプト配置: $dest"
