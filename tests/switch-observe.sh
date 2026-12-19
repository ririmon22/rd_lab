#!/bin/sh
# Linux Switch（構成 B）の観測。rd-switch が作る nft テーブル bridge rd_lab の
# 認可状態（auth_ports）とポート別カウンタを読み、試験の前後の差分を出す。
# rd-switch 自体は何も変えない（読み取りだけ）。root で実行する。
#
#   switch-observe.sh show              認可状態と全カウンタ
#   switch-observe.sh snap FILE         カウンタを FILE に保存し、認可状態を表示
#   switch-observe.sh diff FILE         FILE からの増分を、ポート・向き・種別ごとに表示
#
# カウンタ名: in_<a|b>_<種別>（そのアクセス NIC に Switch へ入ったフレーム）、
# out_<a|b>_<種別>（そのアクセス NIC から転送したフレーム）。種別は eapol、
# mka、macsec、plain。判定の考え方は docs/testing/test-specification.md を参照。
set -eu
command -v nft >/dev/null || { echo "nft command not found (apt install nftables)" >&2; exit 1; }
nft list table bridge rd_lab >/dev/null 2>&1 ||
	{ echo "table bridge rd_lab not found (is rd-switch running? run as root)" >&2; exit 1; }

counters() {
	nft list counters table bridge rd_lab |
	awk '/counter [io][nu]t*_/ { name = $2 } /packets/ { print name, $2 }'
}
auth() {
	# 空の集合では nft が elements 行を出さない。そのときも 1 行で終える。
	e=$(nft list set bridge rd_lab auth_ports | tr -d '\n\t' |
	    grep -o 'elements = {[^}]*}' | sed 's/ expires [0-9a-z]*//g') || true
	[ -n "$e" ] || e='elements = { }'
	printf '%s auth_ports: %s\n' "$(date -Is)" "$e"
}

case ${1:-show} in
show)
	auth; counters ;;
snap)
	[ $# -eq 2 ] || { echo "usage: $0 snap FILE" >&2; exit 2; }
	counters > "$2"; auth ;;
diff)
	[ $# -eq 2 ] || { echo "usage: $0 diff FILE" >&2; exit 2; }
	auth
	counters | awk -v base="$2" '
		BEGIN { while ((getline l < base) > 0) { split(l, f, " "); b[f[1]] = f[2] } }
		{ d[$1] = $2 - b[$1] }
		END {
			printf "%-8s %-6s %8s %8s\n", "port", "class", "in", "out"
			n = split("eapol mka macsec plain", cls, " ")
			for (p = 1; p <= 2; p++) {
				port = (p == 1) ? "a" : "b"
				for (i = 1; i <= n; i++)
					printf "%-8s %-6s %8d %8d\n", port, cls[i],
					    d["in_" port "_" cls[i]], d["out_" port "_" cls[i]]
			}
		}' ;;
*)
	echo "usage: $0 show|snap FILE|diff FILE" >&2; exit 2 ;;
esac
