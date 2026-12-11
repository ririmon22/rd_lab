#!/bin/sh
# 役割の配布物を仕上げる。各役割の Makefile が、実行ファイル・テンプレート・
# 設定例（と RADIUS では同梱ライブラリ）を STAGE に置いてから呼ぶ。
#
#   mkdist.sh STAGE NAME VERSION ARCH RUNTIME_TXT FORBIDDEN_PATH...
#
# 1. ELF の RPATH/RUNPATH が $ORIGIN 相対だけであることを確かめる。
# 2. 同梱していない共有ライブラリを ldd で解決し、dpkg で OS のパッケージ名に
#    対応付けて DEPENDS.txt を作る（RUNTIME_TXT の内容を前に付ける）。解決でき
#    ないライブラリがあれば失敗する。
# 3. ビルド機のパス（FORBIDDEN_PATH）が ELF の動的セクションや設定ファイルに
#    残っていないことを確かめる。
# 4. VERSION、MANIFEST.sha256 を書き、NAME-VERSION-ARCH.tar.gz にまとめる
#    （所有者は 0:0、group/other の書き込み権なし、時刻は固定）。
set -eu

stage=$1 name=$2 version=$3 arch=$4 runtime=$5
shift 5
fail() { echo "mkdist: $name: $*" >&2; exit 1; }
[ -d "$stage" ] || fail "no stage directory $stage"

elfs=$(find "$stage" -type f -exec sh -c \
	'head -c 4 "$1" | grep -q "ELF" && echo "$1"' _ {} \; | sort)
[ -n "$elfs" ] || fail "no ELF files"

# 1. RPATH/RUNPATH
for f in $elfs; do
	readelf -d "$f" | sed -n 's/.*(R\(UN\)\{0,1\}PATH).*\[\(.*\)\]/\2/p' |
	tr ':' '\n' | while read -r p; do
		case $p in
		'$ORIGIN' | '$ORIGIN/'*) ;;
		*) fail "${f#"$stage"/}: RPATH/RUNPATH '$p' is not \$ORIGIN-relative" ;;
		esac
	done
done

# 2. 実行時依存
deps=$(mktemp)
trap 'rm -f "$deps" "$deps.raw"' EXIT
# パイプの末尾を sort にすると途中の失敗が消えるので、いったんファイルに書く。
for f in $elfs; do
	ldd "$f" | while read -r so arrow path _; do
		[ "$arrow" = "=>" ] || continue
		[ "$path" != "not" ] || fail "${f#"$stage"/}: $so not found"
		case $path in "$stage"/*) continue ;; esac
		real=$(readlink -f "$path")
		pkg=""
		for cand in "$path" "$real" "/usr$path" "/usr$real"; do
			pkg=$(dpkg-query -S "$cand" 2>/dev/null | head -1 | cut -d: -f1) || true
			[ -z "$pkg" ] || break
		done
		[ -n "$pkg" ] || fail "${f#"$stage"/}: no package owns $path"
		ver=$(dpkg-query -W -f '${Version}' "$pkg" 2>/dev/null || echo "?")
		printf '%s %s %s\n' "$pkg" "$ver" "$so"
	done
done > "$deps.raw"
sort -u "$deps.raw" > "$deps"

{
	echo "# $name $version ($arch)"
	echo
	cat "$runtime"
	echo
	echo "## OS のパッケージ（ビルド機で ldd と dpkg から求めたもの）"
	echo
	echo "| パッケージ | ビルド機の版 | 使う共有ライブラリ |"
	echo "| --- | --- | --- |"
	awk '{ libs[$1] = (libs[$1] ? libs[$1] ", " : "") $3; ver[$1] = $2 }
	     END { for (p in libs) printf "| %s | %s | %s |\n", p, ver[p], libs[p] }' \
		"$deps" | sort
	echo
	printf 'apt install:'
	cut -d' ' -f1 "$deps" | sort -u | grep -v '^libc6$' | tr '\n' ' ' | sed 's/^/ /;s/ $//'
	echo
} > "$stage/DEPENDS.txt"

# 3. ビルド機のパスが残っていないこと
for bad in "$@"; do
	for f in $elfs; do
		if readelf -d "$f" | grep -qF "$bad"; then
			fail "${f#"$stage"/}: dynamic section refers to $bad"
		fi
	done
	if grep -rlF "$bad" "$stage" --exclude-dir=bin --exclude-dir=lib \
		--exclude=DEPENDS.txt >/dev/null 2>&1; then
		fail "text file refers to $bad: $(grep -rlF "$bad" "$stage" \
			--exclude-dir=bin --exclude-dir=lib --exclude=DEPENDS.txt | head -1)"
	fi
done

# 4. 版、目録、tar
echo "$name $version $arch" > "$stage/VERSION"
(cd "$stage" && find . -type f ! -name MANIFEST.sha256 | sed 's|^\./||' |
	LC_ALL=C sort | xargs sha256sum > MANIFEST.sha256)
out=$(dirname "$stage")/$name-$version-$arch.tar.gz
tar -C "$(dirname "$stage")" --owner=0 --group=0 --numeric-owner --mode=go-w \
	--mtime=@0 --sort=name -czf "$out" "$(basename "$stage")"
echo "mkdist: $out"
