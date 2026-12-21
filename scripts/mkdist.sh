#!/bin/sh
# 配布用の tar.gz を作る。`make dist` が、3 役割のビルドの後に呼ぶ。
# 通常のビルドと試験には要らない。別の機体へ、版と中身を確かめられる形で渡すときに使う。
#
#   scripts/mkdist.sh     build/rd-<役割>/ から build/dist/rd-<役割>-<版>-<arch>.tar.gz を作る
#
# 役割ごとに次を行う:
# 1. ビルドの出力と試験用の道具（tools/）を build/dist/rd-<役割>/ に集める。
# 2. ELF の RUNPATH が $ORIGIN 相対だけで、ビルド機のパスが残っていないことを確かめる。
# 3. 使う共有ライブラリを ldd と dpkg で OS のパッケージに対応付け、DEPENDS.txt を作る
#    （前に src/<役割>/runtime.md を付ける）。解決できなければ失敗する。
# 4. VERSION、MANIFEST.sha256 を書き、tar.gz にまとめる（所有者は 0:0）。
set -eu
umask 022

root=$(cd "$(dirname "$0")/.." && pwd)
version=$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo unknown)
arch=$(dpkg --print-architecture)
dist=$root/build/dist
deps=$(mktemp)
trap 'rm -f "$deps"' EXIT

fail() { echo "mkdist: $name: $*" >&2; exit 1; }

check_elf() { # check_elf ELF: RUNPATH と動的セクションのパスを確かめる
	readelf -d "$1" | sed -n 's/.*(R\(UN\)\{0,1\}PATH).*\[\(.*\)\]/\2/p' | tr ':' '\n' |
	while read -r path; do
		case $path in
		'$ORIGIN' | '$ORIGIN/'*) ;;
		*) fail "$1: RUNPATH '$path' is not \$ORIGIN-relative" ;;
		esac
	done
	! readelf -d "$1" | grep -qF "$root" || fail "$1: dynamic section refers to $root"
}

list_packages() { # list_packages ELF: `パッケージ 版 ライブラリ` を 1 行ずつ出す
	ldd "$1" | while read -r so arrow path _; do
		[ "$arrow" = "=>" ] || continue
		[ "$path" != "not" ] || fail "$1: $so not found"
		case $path in "$stage"/*) continue ;; esac
		pkg=""
		for candidate in "$path" "/usr$path"; do
			pkg=$(dpkg-query -S "$candidate" 2>/dev/null | head -1 | cut -d: -f1) || true
			[ -z "$pkg" ] || break
		done
		[ -n "$pkg" ] || fail "$1: no package owns $path"
		echo "$pkg $(dpkg-query -W -f '${Version}' "$pkg") $so"
	done
}

for role in radius switch supplicant; do
	name=rd-$role
	stage=$dist/$name

	rm -rf "$stage" "$dist/$name"-*.tar.gz
	mkdir -p "$stage"
	for dir in bin lib share templates raddb etc; do
		[ ! -d "$root/build/$name/$dir" ] || cp -R "$root/build/$name/$dir" "$stage/"
	done
	case $role in
	switch) install -D -m 0755 "$root/tests/switch-observe.sh" "$stage/tools/switch-observe.sh" ;;
	supplicant)
		install -D -m 0755 "$root/tests/send-frames.py" "$stage/tools/send-frames.py"
		install -D -m 0755 "$root/scripts/attest-enroll.sh" "$stage/tools/attest-enroll.sh"
		;;
	esac

	: > "$deps"
	for elf in "$stage/bin/$name" "$stage"/lib/*.so; do
		[ -e "$elf" ] || continue
		check_elf "$elf"
		list_packages "$elf" >> "$deps"
	done
	bad=$(grep -rlF "$root" "$stage" --exclude-dir=bin --exclude-dir=lib || true)
	[ -z "$bad" ] || fail "text file refers to $root: $bad"

	{
		echo "# $name $version ($arch)"
		echo
		cat "$root/src/$role/runtime.md"
		echo
		echo "## OS のパッケージ（ビルド機で ldd と dpkg から求めたもの）"
		echo
		echo "| パッケージ | ビルド機の版 | 使う共有ライブラリ |"
		echo "| --- | --- | --- |"
		sort -u "$deps" | awk '{ libs[$1] = (libs[$1] ? libs[$1] ", " : "") $3; ver[$1] = $2 }
			END { for (p in libs) printf "| %s | %s | %s |\n", p, ver[p], libs[p] }' | sort
		echo
		echo "apt install: $(cut -d' ' -f1 "$deps" | sort -u | grep -v '^libc6$' | paste -sd' ')"
	} > "$stage/DEPENDS.txt"
	echo "$name $version $arch" > "$stage/VERSION"
	(cd "$stage" && find . -type f ! -name MANIFEST.sha256 -printf '%P\n' |
		LC_ALL=C sort | xargs sha256sum > MANIFEST.sha256)
	tar -C "$dist" --owner=0 --group=0 --numeric-owner --mtime=@0 --sort=name \
		-czf "$dist/$name-$version-$arch.tar.gz" "$name"
	echo "mkdist: $dist/$name-$version-$arch.tar.gz"
done
