#!/bin/bash
# 証跡ディレクトリ（$1）に、実際の秘密値（CAK・CKN・RADIUS 共有秘密・秘密鍵の本体）が
# 含まれていないかを確かめる。値は表示せず、件数だけを出す。
E=$1; S=${RD_VM_DIR:-$HOME/.local/share/rd-lab-vm/guests}/sec
pat=$(mktemp); trap 'rm -f "$pat"' EXIT
{ cat $S/sec/a/mka.cak $S/sec/a/mka.ckn $S/sec/radius/radius.secret $S/sec-test/k1/mka.cak $S/sec-test/k2/mka.ckn
  for k in $(find $S -name '*.key'); do grep -v '^-----' "$k" | tr -d '\n' | cut -c41-100; echo; done; } | grep -v '^$' | sort -u > "$pat"
n=$(wc -l < "$pat")
hits=$(grep -rlaF -f "$pat" "$E" 2>/dev/null | wc -l)
# tar 内のファイルも展開して確かめる
tarhits=0; for t in $(find "$E" -name '*.tar'); do tar -xOf "$t" 2>/dev/null | grep -qaF -f "$pat" && tarhits=$((tarhits + 1)); done
pem=$(grep -rlaE 'BEGIN [A-Z ]*PRIVATE KEY' "$E" 2>/dev/null | wc -l)
echo "秘密値の照合: パターン $n 件（CAK・CKN・RADIUS 共有秘密・秘密鍵本体の 41〜100 文字目）、一致したファイル $hits 件、tar 内 $tarhits 件、PEM 秘密鍵の見出し $pem 件"
