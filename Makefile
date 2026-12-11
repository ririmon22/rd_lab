# rd_lab のビルド。役割ごとに単独でビルドできる:
#   make OSS_SOURCES=<dir> supplicant   -> build/bin/rd-supplicant（A と B 共通）
#   make OSS_SOURCES=<dir> switch       -> build/bin/rd-switch（Linux Switch、予備確認用）
#   make OSS_SOURCES=<dir> radius       -> build/bin/rd-radius（と build/freeradius）
#   make OSS_SOURCES=<dir> all
# OSS_SOURCES には固定版のリリース tar を置く（SHA-256 で照合する）:
#   wpa_supplicant-2.12.tar.gz hostapd-2.12.1.tar.gz freeradius-server-3.2.11.tar.gz
BUILD ?= $(CURDIR)/build
export BUILD OSS_SOURCES

.PHONY: all supplicant switch radius clean
all: supplicant switch radius

supplicant switch radius:
	$(MAKE) -f $@/build.mk

clean:
	rm -rf $(BUILD)
