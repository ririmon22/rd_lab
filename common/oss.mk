# Shared rules: verify and extract the pinned OSS release tarballs.
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
BUILD ?= $(ROOT)/build
OSS := $(BUILD)/oss
BIN := $(BUILD)/bin
PRINT_MK := $(ROOT)/common/print.mk
CC ?= gcc

# Adopted versions (same SHA-256 as the normal lab baseline).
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
