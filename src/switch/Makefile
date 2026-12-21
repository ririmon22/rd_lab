# rd-switch（Linux Switch）。出力は build/rd-switch/。
#
# hostapd 2.12 のオブジェクト（上流の Makefile と hostapd.config で、ソースツリーの外に作る）を、
# 上流の main.o を除いて main.c・macsec_link.c とリンクする。自前のコードも上流と同じ CFLAGS で
# コンパイルし、構造体の配置を一致させる。
include ../common/oss.mk

HAPD := $(OSS)/hostapd-2.12/hostapd
HAPD_OBJ := $(BUILD)/obj/hostapd
OBJ := $(BUILD)/obj/switch
VARS := $(OBJ)/vars.mk
OUT := $(BUILD)/rd-switch
HAPD_MAKE = $(MAKE) -C $(HAPD) CONFIG_FILE=$(CURDIR)/hostapd.config \
	BUILDDIR=$(HAPD_OBJ) LIBNL_INC=/usr/include/libnl3
NFT_CFLAGS = $(shell pkg-config --cflags libnftables)
NFT_LIBS = $(shell pkg-config --libs libnftables)

.PHONY: all clean
all: $(OUT)/bin/rd-switch

# 上流の Makefile が計算したオブジェクトの一覧とフラグ。
$(VARS): $(OSS)/hostapd-2.12/.extracted hostapd.config
	mkdir -p $(OBJ)
	for v in OBJS CFLAGS LDFLAGS LIBS; do \
	  printf 'HAPD_%s := ' $$v; MAKEFLAGS= $(HAPD_MAKE) $(PRINT_VARIABLE) rd-print-$$v || exit 1; \
	done > $@.tmp
	mv $@.tmp $@

ifneq ($(MAKECMDGOALS),clean)
-include $(VARS)
endif
HAPD_LIB_OBJS = $(filter-out %/hostapd/main.o,$(HAPD_OBJS))

$(HAPD_OBJ)/.built: $(VARS)
	+$(HAPD_MAKE) $(HAPD_LIB_OBJS)
	touch $@

RD_OBJS := $(addprefix $(OBJ)/,main.o macsec_link.o rd_common.o rd_eap_session.o \
	rd_mka_status.o rd_macsec_cipher.o)

$(OBJ)/%.o: %.c macsec_link.h $(wildcard $(COMMON)/*.h) $(VARS)
	$(CC) $(HAPD_CFLAGS) -I$(HAPD) -I$(COMMON) -I/usr/include/libnl3 $(NFT_CFLAGS) \
		-c -o $@ $(abspath $<)

$(OBJ)/%.o: $(COMMON)/%.c $(wildcard $(COMMON)/*.h) $(VARS)
	$(CC) $(HAPD_CFLAGS) -I/usr/include/libnl3 -c -o $@ $<

$(OBJ)/rd-switch: $(RD_OBJS) $(HAPD_OBJ)/.built
	$(CC) $(HAPD_LDFLAGS) -o $@ $(RD_OBJS) $(HAPD_LIB_OBJS) $(HAPD_LIBS) $(NFT_LIBS) -lpthread

$(OUT)/bin/rd-switch: $(OBJ)/rd-switch $(wildcard templates/* etc/*)
	install -d -m 0755 $(BUILD) $(OUT) $(OUT)/bin $(OUT)/templates $(OUT)/etc
	install -m 0644 templates/* $(OUT)/templates/
	install -m 0644 etc/* $(OUT)/etc/
	install -m 0755 $< $@

clean:
	rm -rf $(OBJ) $(HAPD_OBJ) $(OUT)
