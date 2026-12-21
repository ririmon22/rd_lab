#!/bin/sh
# Linux Switch（構成 B）の観測。rd-switch が作る nft テーブル（netdev rd_lab、bridge rd_lab）の
# 転送を許したポート（forward_ports）とポート別カウンタを読み、試験の前後の差分を出す。
# rd-switch 自体は何も変えない（読み取りだけ）。root で実行する。
#
#   switch-observe.sh show              転送を許したポートと全カウンタ
#   switch-observe.sh snap FILE         カウンタを FILE に保存し、転送を許したポートを表示
#   switch-observe.sh diff FILE         FILE からの増分を、ポート・向き・種別ごとに表示
#
# カウンタ名: in_<a|b>_<eapol|mka|macsec|plain>（物理アクセス NIC に入ったフレーム。plain は
# 入口で捨てた数）、in_<a|b>_data・out_<a|b>_data（MACsec 仮想 NIC から入った復号済み
# フレーム、仮想 NIC へ転送したフレーム）。判定の考え方は docs/testing/test-specification.md。
set -eu
command -v nft >/dev/null || { echo "nft command not found (apt install nftables)" >&2; exit 1; }
nft list table bridge rd_lab >/dev/null 2>&1 ||
	{ echo "table bridge rd_lab not found (is rd-switch running? run as root)" >&2; exit 1; }

counters() {
	{ nft list counters table netdev rd_lab; nft list counters table bridge rd_lab; } |
	awk '/counter [io][nu]t*_/ { name = $2 } /packets/ { print name, $2 }'
}
forward() {
	# 空の集合では nft が elements 行を出さない。そのときも 1 行で終える。
	e=$(nft list set bridge rd_lab forward_ports | tr -d '\n\t' |
	    grep -o 'elements = {[^}]*}' | sed 's/ expires [0-9a-z]*//g') || true
	[ -n "$e" ] || e='elements = { }'
	printf '%s forward_ports: %s\n' "$(date -Is)" "$e"
}

case ${1:-show} in
show)
	forward; counters ;;
snap)
	[ $# -eq 2 ] || { echo "usage: $0 snap FILE" >&2; exit 2; }
	counters > "$2"; forward ;;
diff)
	[ $# -eq 2 ] || { echo "usage: $0 diff FILE" >&2; exit 2; }
	forward
	counters | awk -v base="$2" '
		BEGIN { while ((getline l < base) > 0) { split(l, f, " "); b[f[1]] = f[2] } }
		{ d[$1] = $2 - b[$1] }
		END {
			printf "%-8s %-6s %8s %8s\n", "port", "class", "in", "out"
			n = split("eapol mka macsec plain data", cls, " ")
			for (p = 1; p <= 2; p++) {
				port = (p == 1) ? "a" : "b"
				for (i = 1; i <= n; i++)
					printf "%-8s %-6s %8d %8s\n", port, cls[i],
					    d["in_" port "_" cls[i]],
					    (cls[i] == "data") ? d["out_" port "_data"] : "-"
			}
		}' ;;
*)
	echo "usage: $0 show|snap FILE|diff FILE" >&2; exit 2 ;;
esac
