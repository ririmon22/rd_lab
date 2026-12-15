# rd-supplicant（端末 A/B 共通）: wpa_supplicant 2.12 のオブジェクト（上流の
# Makefile で wpa_supplicant.config を使い、ソースツリー外にビルドする）を
# main.c とリンクし、配布物 $(DIST)/rd-supplicant-<版>-<arch>.tar.gz を作る。
# 上流の main は上流が用意した方法（CONFIG_MAIN=main_none）で置き換え、リンク
# から外す。自前のコードも同じ CFLAGS でコンパイルするので、wpa_supplicant の
# 構造体レイアウトはリンクするオブジェクトと一致する。
#   make -C src/supplicant OSS_SOURCES=<dir> [BUILD=<絶対パス>]
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

HERE := $(SRC)/supplicant
WPA_NAME := wpa_supplicant-2.12
WPA := $(OSS)/$(WPA_NAME)/wpa_supplicant
WPA_CONFIG := $(HERE)/wpa_supplicant.config
WPA_OBJ := $(BUILD)/obj/wpa
OBJ := $(BUILD)/obj/supplicant
VARS := $(BUILD)/obj/supplicant-vars.mk
STAGE := $(DIST)/rd-supplicant
WPA_MAKE = $(MAKE) --no-print-directory -C $(WPA) CONFIG_FILE=$(WPA_CONFIG) \
	BUILDDIR=$(WPA_OBJ) CONFIG_MAIN=main_none LIBNL_INC=/usr/include/libnl3

.PHONY: all dist clean
all: dist

$(VARS): $(OSS)/$(WPA_NAME)/.extracted $(WPA_CONFIG) $(PRINT_MK)
	mkdir -p $(dir $@)
	for v in OBJS CFLAGS LDFLAGS LIBS EXTRALIBS; do \
	  printf 'WPA_%s := ' $$v; $(WPA_MAKE) -s -f Makefile -f $(PRINT_MK) rd-print-$$v || exit 1; \
	done > $@.tmp
	mv $@.tmp $@

-include $(VARS)
WPA_LIB_OBJS = $(filter-out %/main_none.o,$(WPA_OBJS))

$(WPA_OBJ)/.built: $(VARS)
	$(WPA_MAKE) $(WPA_LIB_OBJS)
	touch $@

$(OBJ)/main.o: $(HERE)/main.c $(HERE)/attest_peer.h $(HERE)/attest_evidence.h $(COMMON)/rd_attest_proto.h $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -I$(WPA) -I$(COMMON) -c -o $@ $<

$(OBJ)/rd_common.o: $(COMMON)/rd_common.c $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -c -o $@ $<

# TEAP の内側 EAP 方式 RDATTEST と、ダミーの証拠生成処理（差し替え口は
# attest_evidence.h）。wpa_supplicant と同じ CFLAGS でコンパイルする。
$(OBJ)/attest_peer.o: $(HERE)/attest_peer.c $(HERE)/attest_peer.h $(HERE)/attest_evidence.h $(COMMON)/rd_attest_proto.h $(COMMON)/rd_attest_tlv.h $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -I$(WPA) -I$(COMMON) -c -o $@ $<

$(OBJ)/evidence_dummy.o: $(HERE)/evidence_dummy.c $(HERE)/attest_evidence.h $(COMMON)/rd_attest_proto.h $(COMMON)/rd_attest_tlv.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -I$(COMMON) -c -o $@ $<

# RDATTEST の TLV の符号化と探索（内側方式と証拠生成処理が使う。OSS に依存しない）。
$(OBJ)/rd_attest_tlv.o: $(COMMON)/rd_attest_tlv.c $(COMMON)/rd_attest_tlv.h $(COMMON)/rd_attest_proto.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -I$(COMMON) -c -o $@ $<

RD_OBJS = $(OBJ)/main.o $(OBJ)/rd_common.o $(OBJ)/attest_peer.o $(OBJ)/evidence_dummy.o \
	$(OBJ)/rd_attest_tlv.o

$(STAGE)/bin/rd-supplicant: $(RD_OBJS) $(WPA_OBJ)/.built
	mkdir -p $(dir $@)
	$(CC) $(WPA_LDFLAGS) -o $@ $(RD_OBJS) \
		$(WPA_LIB_OBJS) $(WPA_LIBS) $(WPA_EXTRALIBS) -lpthread

# 配布物: bin/、templates/（OSS に渡す設定の雛形）、etc/（機体ごとの設定例）、
# tools/（実機試験で Switch 入力を作る試験フレーム送信。python3 で動く）。
dist: $(STAGE)/bin/rd-supplicant
	rm -rf $(STAGE)/templates $(STAGE)/etc $(STAGE)/tools
	install -d -m 0755 $(STAGE)/templates $(STAGE)/etc $(STAGE)/tools
	install -m 0755 $(ROOT)/tests/send-frames.py $(STAGE)/tools/
	install -m 0644 $(HERE)/templates/auth.conf $(HERE)/templates/kay.conf $(STAGE)/templates/
	install -m 0644 $(HERE)/etc/terminal-a.conf.example $(HERE)/etc/terminal-b.conf.example $(STAGE)/etc/
	sh $(MKDIST) $(STAGE) rd-supplicant $(VERSION) $(ARCH) $(HERE)/runtime.md $(BUILD) $(ROOT)

clean:
	rm -rf $(OBJ) $(WPA_OBJ) $(VARS) $(STAGE) $(DIST)/rd-supplicant-*.tar.gz
