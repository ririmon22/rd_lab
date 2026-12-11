# rd_lab build. Each role builds on its own:
#   make OSS_SOURCES=<dir> supplicant   -> build/bin/rd-supplicant (A and B)
#   make OSS_SOURCES=<dir> switch       -> build/bin/rd-switch (Linux Switch, preliminary)
#   make OSS_SOURCES=<dir> radius       -> build/bin/rd-radius (+ build/freeradius)
#   make OSS_SOURCES=<dir> all
# OSS_SOURCES holds the pinned release tarballs (checked by SHA-256):
#   wpa_supplicant-2.12.tar.gz hostapd-2.12.1.tar.gz freeradius-server-3.2.11.tar.gz
BUILD ?= $(CURDIR)/build
export BUILD OSS_SOURCES

.PHONY: all supplicant switch radius clean
all: supplicant switch radius

supplicant switch radius:
	$(MAKE) -f $@/build.mk

clean:
	rm -rf $(BUILD)
