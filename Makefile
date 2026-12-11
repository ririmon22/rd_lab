# rd_lab のビルド（Ubuntu 24.04 のビルド機）。役割ごとに src/<役割>/Makefile
# があり、単独でビルドできる。この Makefile はそれらを呼ぶだけ:
#   make -C src/supplicant OSS_SOURCES=<dir>  -> build/dist/rd-supplicant-*.tar.gz（端末 A/B 共通）
#   make -C src/switch     OSS_SOURCES=<dir>  -> build/dist/rd-switch-*.tar.gz（Linux Switch）
#   make -C src/radius     OSS_SOURCES=<dir>  -> build/dist/rd-radius-*.tar.gz
#   make OSS_SOURCES=<dir> all                -> 上の3つ
# OSS_SOURCES には固定版のリリース tar を置く（SHA-256 で照合する）:
#   wpa_supplicant-2.12.tar.gz hostapd-2.12.1.tar.gz freeradius-server-3.2.11.tar.gz
BUILD ?= $(CURDIR)/build
override BUILD := $(abspath $(BUILD))
export BUILD OSS_SOURCES

.PHONY: all supplicant switch radius clean
all: supplicant switch radius

supplicant switch radius:
	$(MAKE) -C src/$@

clean:
	rm -rf $(BUILD)
