#!/bin/sh
# Switch の認可集合（auth_ports）を一定間隔で読み、変わったときだけ時刻付きで出す。
# 「試験の間、ポートが一度も開かなかった」ことの証拠に使う。rd-sw の中で root で動かす。
#
#   auth-watch.sh SECONDS [INTERVAL]     INTERVAL の既定は 0.2 秒
#
# 出力: 時刻（UTC） [ポート名 ...]。最後に、観測回数と、開いていたポートの一覧を出す。
set -eu
seconds=${1:?usage: auth-watch.sh SECONDS [INTERVAL]}
interval=${2:-0.2}
end=$(($(date +%s) + seconds))
previous=none count=0 ever=""
while [ "$(date +%s)" -lt "$end" ]; do
	# テーブルがない（rd-switch が一度も起動していない）ときは「読めない」と出す。
	if set_text=$(nft list set bridge rd_lab auth_ports 2>/dev/null); then
		current="[$(printf '%s' "$set_text" | grep -o '"[^"]*"' | tr -d '"' | sort | paste -sd' ' -)]"
	else
		current="読めない"
	fi
	if [ "$current" != "$previous" ]; then
		echo "$(date -u +%H:%M:%S.%3N) $current"
		previous=$current
	fi
	ever="$ever $(printf '%s' "$current" | tr -d '[]')"
	count=$((count + 1))
	sleep "$interval"
done
echo "観測 $count 回。一度でも開いたポート: $(printf '%s\n' $ever | sort -u | paste -sd' ' - | sed 's/^$/なし/')"
