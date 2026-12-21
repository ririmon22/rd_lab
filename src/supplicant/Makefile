# rd-supplicant（端末 A/B 共通）。出力は build/rd-supplicant/。
#
# wpa_supplicant 2.12 のオブジェクト（上流の Makefile と wpa_supplicant.config で、ソースツリー
# の外に作る）を main.c とリンクする。上流の main は、上流が用意した CONFIG_MAIN=main_none で
# 外す。自前のコードも上流と同じ CFLAGS でコンパイルし、構造体の配置を一致させる。
include ../common/oss.mk

WPA := $(OSS)/wpa_supplicant-2.12/wpa_supplicant
WPA_OBJ := $(BUILD)/obj/wpa
OBJ := $(BUILD)/obj/supplicant
VARS := $(OBJ)/vars.mk
OUT := $(BUILD)/rd-supplicant
WPA_MAKE = $(MAKE) -C $(WPA) CONFIG_FILE=$(CURDIR)/wpa_supplicant.config \
	BUILDDIR=$(WPA_OBJ) CONFIG_MAIN=main_none LIBNL_INC=/usr/include/libnl3

.PHONY: all clean
all: $(OUT)/bin/rd-supplicant

# 上流の Makefile が計算したオブジェクトの一覧とフラグ。
$(VARS): $(OSS)/wpa_supplicant-2.12/.extracted wpa_supplicant.config
	mkdir -p $(OBJ)
	for v in OBJS CFLAGS LDFLAGS LIBS EXTRALIBS; do \
	  printf 'WPA_%s := ' $$v; MAKEFLAGS= $(WPA_MAKE) $(PRINT_VARIABLE) rd-print-$$v || exit 1; \
	done > $@.tmp
	mv $@.tmp $@

ifneq ($(MAKECMDGOALS),clean)
-include $(VARS)
endif
WPA_LIB_OBJS = $(filter-out %/main_none.o,$(WPA_OBJS))

$(WPA_OBJ)/.built: $(VARS)
	+$(WPA_MAKE) $(WPA_LIB_OBJS)
	touch $@

RD_OBJS := $(addprefix $(OBJ)/,main.o rd_common.o rd_eap_session.o rd_mka_status.o \
	rd_macsec_cipher.o attest_peer.o tpm_device.o rd_attest_message.o rd_attest_keys.o)

$(OBJ)/%.o: %.c $(wildcard *.h $(COMMON)/*.h) $(VARS)
	$(CC) $(WPA_CFLAGS) -I$(WPA) -I$(COMMON) -c -o $@ $(abspath $<)

$(OBJ)/%.o: $(COMMON)/%.c $(wildcard $(COMMON)/*.h) $(VARS)
	$(CC) $(WPA_CFLAGS) -I/usr/include/libnl3 -c -o $@ $<

# teap_layout_check.o はリンクしない（コンパイルできることが確認になる）。
$(OBJ)/rd-supplicant: $(RD_OBJS) $(OBJ)/teap_layout_check.o $(WPA_OBJ)/.built
	$(CC) $(WPA_LDFLAGS) -o $@ $(RD_OBJS) $(WPA_LIB_OBJS) $(WPA_LIBS) $(WPA_EXTRALIBS) \
		-ltss2-esys -ltss2-mu -ltss2-tctildr -lpthread

$(OUT)/bin/rd-supplicant: $(OBJ)/rd-supplicant $(wildcard templates/* etc/*)
	install -d -m 0755 $(BUILD) $(OUT) $(OUT)/bin $(OUT)/templates $(OUT)/etc
	install -m 0644 templates/* $(OUT)/templates/
	install -m 0644 etc/* $(OUT)/etc/
	install -m 0755 $< $@

clean:
	rm -rf $(OBJ) $(WPA_OBJ) $(OUT)
