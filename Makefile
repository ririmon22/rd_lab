# rd_lab のビルド（Ubuntu 24.04）。
#
#   make                  3 役割をビルドする。出力は build/rd-<役割>/ で、そのまま起動できる
#   make -C src/<役割>    1 役割だけビルドする（radius / switch / supplicant）
#   make dist             配布用の tar.gz を build/dist/ に作る（必要なときだけ）
#   make clean            build/ を消す
#
# 固定版の OSS の tar は oss-src/ に置く。なければ取得する（src/common/oss.mk）。
.PHONY: all radius switch supplicant dist clean
all: radius switch supplicant

radius switch supplicant:
	$(MAKE) -C src/$@

dist: all
	scripts/mkdist.sh

clean:
	rm -rf build
