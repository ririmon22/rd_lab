# rd-supplicant: wpa_supplicant 2.12 のオブジェクト（上流の Makefile で
# supplicant/wpa_supplicant.config を使い、ソースツリー外にビルドする）を
# 自前の main とリンクする。上流の main は上流が用意した方法
# （CONFIG_MAIN=main_none）で置き換え、リンクから外す。自前のコードも同じ
# CFLAGS でコンパイルするので、wpa_supplicant の構造体レイアウトはリンクする
# オブジェクトと一致する。
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

WPA_NAME := wpa_supplicant-2.12
WPA := $(OSS)/$(WPA_NAME)/wpa_supplicant
WPA_CONFIG := $(ROOT)/supplicant/wpa_supplicant.config
WPA_OBJ := $(BUILD)/obj/wpa
OBJ := $(BUILD)/obj/supplicant
VARS := $(BUILD)/obj/supplicant-vars.mk
WPA_MAKE = $(MAKE) --no-print-directory -C $(WPA) CONFIG_FILE=$(WPA_CONFIG) \
	BUILDDIR=$(WPA_OBJ) CONFIG_MAIN=main_none LIBNL_INC=/usr/include/libnl3

all: $(BIN)/rd-supplicant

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

$(OBJ)/%.o: $(ROOT)/supplicant/%.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -I$(WPA) -I$(ROOT)/common -c -o $@ $<

$(OBJ)/rd_common.o: $(ROOT)/common/rd_common.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(WPA_CFLAGS) -c -o $@ $<

$(BIN)/rd-supplicant: $(OBJ)/rd_supplicant.o $(OBJ)/rd_common.o $(WPA_OBJ)/.built
	mkdir -p $(BIN)
	$(CC) $(WPA_LDFLAGS) -o $@ $(OBJ)/rd_supplicant.o $(OBJ)/rd_common.o \
		$(WPA_LIB_OBJS) $(WPA_LIBS) $(WPA_EXTRALIBS) -lpthread
