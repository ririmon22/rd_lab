# 3 役割の Makefile が include する共通部分: 出力先と、固定版 OSS の取得・照合・展開。
ROOT := $(abspath $(CURDIR)/../..)
COMMON := $(ROOT)/src/common
BUILD := $(ROOT)/build
OSS := $(BUILD)/oss
# OSS のリリース tar を置くディレクトリ。make clean では消えない。
OSS_SOURCES ?= $(ROOT)/oss-src

# 採用版。取得した tar も、手で置いた tar も、展開する前に SHA-256 で照合する。
URL_wpa_supplicant-2.12 := https://w1.fi/releases/wpa_supplicant-2.12.tar.gz
SHA256_wpa_supplicant-2.12 := 08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6
URL_hostapd-2.12 := https://w1.fi/releases/hostapd-2.12.tar.gz
SHA256_hostapd-2.12 := f43502561c28ba47ab77e18e1a973d07361c68cc8b14178e619bd5796b70eabd
URL_freeradius-server-3.2.11 := https://github.com/FreeRADIUS/freeradius-server/releases/download/release_3_2_11/freeradius-server-3.2.11.tar.gz
SHA256_freeradius-server-3.2.11 := 6cc6be535ca33ad13080b7d4114b75f810a946f11ae0788f54557a271066b114

$(OSS)/%/.extracted:
	mkdir -p $(OSS) $(OSS_SOURCES)
	test -f $(OSS_SOURCES)/$*.tar.gz || \
		curl -fsSL --remove-on-error -o $(OSS_SOURCES)/$*.tar.gz $(URL_$*)
	echo "$(SHA256_$*)  $(OSS_SOURCES)/$*.tar.gz" | sha256sum -c -
	rm -rf $(OSS)/$*
	tar -xzf $(OSS_SOURCES)/$*.tar.gz -C $(OSS)
	touch $@

# 上流の Makefile に付けて `rd-print-<変数名>` を make すると、上流が計算した変数を表示する。
# 出力をファイルに取るので、余計な行が混ざらないよう MAKEFLAGS は空にして呼ぶ。
PRINT_VARIABLE := -s --no-print-directory --eval='rd-print-%: ; @:$$(info $$($$*))'
