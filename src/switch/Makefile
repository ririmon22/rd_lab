# rd-switch（Linux Switch）: hostapd 2.12 のオブジェクト（上流の Makefile で
# hostapd.config を使い、ソースツリー外にビルドする）を、hostapd/main.o を除い
# て main.c とリンクし、配布物 $(DIST)/rd-switch-<版>-<arch>.tar.gz を作る。
# 自前のコードも hostapd のオブジェクトと同じ CFLAGS でコンパイルする。
#   make -C src/switch OSS_SOURCES=<dir> [BUILD=<絶対パス>]
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

HERE := $(SRC)/switch
HAPD_NAME := hostapd-2.12
HAPD := $(OSS)/$(HAPD_NAME)/hostapd
HAPD_CONFIG := $(HERE)/hostapd.config
HAPD_OBJ := $(BUILD)/obj/hostapd
OBJ := $(BUILD)/obj/switch
VARS := $(BUILD)/obj/switch-vars.mk
STAGE := $(DIST)/rd-switch
HAPD_MAKE = $(MAKE) --no-print-directory -C $(HAPD) CONFIG_FILE=$(HAPD_CONFIG) \
	BUILDDIR=$(HAPD_OBJ) LIBNL_INC=/usr/include/libnl3
NFT_CFLAGS = $(shell pkg-config --cflags libnftables)
NFT_LIBS = $(shell pkg-config --libs libnftables)

.PHONY: all dist clean
all: dist

$(VARS): $(OSS)/$(HAPD_NAME)/.extracted $(HAPD_CONFIG) $(PRINT_MK)
	mkdir -p $(dir $@)
	for v in OBJS CFLAGS LDFLAGS LIBS; do \
	  printf 'HAPD_%s := ' $$v; $(HAPD_MAKE) -s -f Makefile -f $(PRINT_MK) rd-print-$$v || exit 1; \
	done > $@.tmp
	mv $@.tmp $@

-include $(VARS)
HAPD_LIB_OBJS = $(filter-out %/hostapd/main.o,$(HAPD_OBJS))

$(HAPD_OBJ)/.built: $(VARS)
	$(HAPD_MAKE) $(HAPD_LIB_OBJS)
	touch $@

$(OBJ)/main.o: $(HERE)/main.c $(HERE)/macsec_link.h $(COMMON)/rd_common.h \
		$(COMMON)/rd_mka_status.h $(COMMON)/rd_eap_session.h \
		$(COMMON)/rd_macsec_cipher.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -I$(HAPD) -I$(COMMON) $(NFT_CFLAGS) -c -o $@ $<

$(OBJ)/rd_common.o: $(COMMON)/rd_common.c $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -c -o $@ $<

$(OBJ)/macsec_link.o: $(HERE)/macsec_link.c $(HERE)/macsec_link.h $(COMMON)/rd_common.h \
		$(COMMON)/rd_macsec_cipher.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -I$(COMMON) -I/usr/include/libnl3 -c -o $@ $<

$(OBJ)/rd_mka_status.o: $(COMMON)/rd_mka_status.c $(COMMON)/rd_mka_status.h \
		$(COMMON)/rd_macsec_cipher.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -c -o $@ $<

$(OBJ)/rd_eap_session.o: $(COMMON)/rd_eap_session.c $(COMMON)/rd_eap_session.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -c -o $@ $<

$(OBJ)/rd_macsec_cipher.o: $(COMMON)/rd_macsec_cipher.c $(COMMON)/rd_macsec_cipher.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -I/usr/include/libnl3 -c -o $@ $<

RD_OBJS = $(OBJ)/main.o $(OBJ)/macsec_link.o $(OBJ)/rd_common.o $(OBJ)/rd_mka_status.o \
	$(OBJ)/rd_eap_session.o $(OBJ)/rd_macsec_cipher.o

$(STAGE)/bin/rd-switch: $(RD_OBJS) $(HAPD_OBJ)/.built
	mkdir -p $(dir $@)
	$(CC) $(HAPD_LDFLAGS) -o $@ $(RD_OBJS) \
		$(HAPD_LIB_OBJS) $(HAPD_LIBS) $(NFT_LIBS) -lpthread

# 配布物: bin/、templates/（hostapd の設定と nft ルールの雛形）、etc/（設定例）、
# tools/（実機試験で認可状態とカウンタを読む観測スクリプト。nft コマンドを使う）。
dist: $(STAGE)/bin/rd-switch
	rm -rf $(STAGE)/templates $(STAGE)/etc $(STAGE)/tools
	install -d -m 0755 $(STAGE)/templates $(STAGE)/etc $(STAGE)/tools
	install -m 0755 $(ROOT)/tests/switch-observe.sh $(STAGE)/tools/
	install -m 0644 $(HERE)/templates/hostapd.conf $(HERE)/templates/kay.conf \
		$(HERE)/templates/port.nft $(STAGE)/templates/
	install -m 0644 $(HERE)/etc/switch.conf.example $(STAGE)/etc/
	sh $(MKDIST) $(STAGE) rd-switch $(VERSION) $(ARCH) $(HERE)/runtime.md $(BUILD) $(ROOT)

clean:
	rm -rf $(OBJ) $(HAPD_OBJ) $(VARS) $(STAGE) $(DIST)/rd-switch-*.tar.gz
