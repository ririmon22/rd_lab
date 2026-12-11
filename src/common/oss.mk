# 共通ルール: 固定版 OSS のリリース tar を照合して展開する。各役割の Makefile
# （src/<役割>/Makefile）が include する。BUILD は絶対パスで渡す。
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
SRC := $(ROOT)/src
COMMON := $(SRC)/common
BUILD ?= $(ROOT)/build
override BUILD := $(abspath $(BUILD))
OSS := $(BUILD)/oss
DIST := $(BUILD)/dist
PRINT_MK := $(COMMON)/print.mk
MKDIST := $(COMMON)/mkdist.sh
CC ?= gcc

# 配布物の名前に付ける版と CPU アーキテクチャ（Debian の名前）。
VERSION ?= $(shell git -C $(ROOT) describe --tags --always --dirty 2>/dev/null || echo unknown)
ARCH ?= $(shell dpkg --print-architecture 2>/dev/null || uname -m)

# 採用版（ノーマルラボの基準と同じ SHA-256）。
SHA256_wpa_supplicant-2.12 := 08e23937e16d0155e55cab2b51f51fbe10d80a1aa91c4e15442645059b737ef6
SHA256_hostapd-2.12.1 := 994bfae6b4277401eb34a605c8183505408ee85eda4d9648366a4300aa04931c
SHA256_freeradius-server-3.2.11 := 6cc6be535ca33ad13080b7d4114b75f810a946f11ae0788f54557a271066b114

$(OSS)/%/.extracted:
	@test -n "$(OSS_SOURCES)" || { echo "set OSS_SOURCES=<dir with $*.tar.gz>" >&2; exit 1; }
	echo "$(SHA256_$*)  $(OSS_SOURCES)/$*.tar.gz" | sha256sum -c -
	mkdir -p $(OSS)
	rm -rf $(OSS)/$*
	tar -xzf $(OSS_SOURCES)/$*.tar.gz -C $(OSS)
	touch $@
