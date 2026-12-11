# rd-switch: hostapd 2.12.1 のオブジェクト（上流の Makefile で
# switch/hostapd.config を使い、ソースツリー外にビルドする）を、hostapd/main.o
# を除いて自前の main とリンクする。自前のコードも hostapd のオブジェクトと
# 同じ CFLAGS でコンパイルする。
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

HAPD_NAME := hostapd-2.12.1
HAPD := $(OSS)/$(HAPD_NAME)/hostapd
HAPD_CONFIG := $(ROOT)/switch/hostapd.config
HAPD_OBJ := $(BUILD)/obj/hostapd
OBJ := $(BUILD)/obj/switch
VARS := $(BUILD)/obj/switch-vars.mk
HAPD_MAKE = $(MAKE) --no-print-directory -C $(HAPD) CONFIG_FILE=$(HAPD_CONFIG) \
	BUILDDIR=$(HAPD_OBJ)
NFT_CFLAGS = $(shell pkg-config --cflags libnftables)
NFT_LIBS = $(shell pkg-config --libs libnftables)

all: $(BIN)/rd-switch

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

$(OBJ)/rd_switch.o: $(ROOT)/switch/rd_switch.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -I$(HAPD) -I$(ROOT)/common $(NFT_CFLAGS) -c -o $@ $<

$(OBJ)/rd_common.o: $(ROOT)/common/rd_common.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	$(CC) $(HAPD_CFLAGS) -c -o $@ $<

$(BIN)/rd-switch: $(OBJ)/rd_switch.o $(OBJ)/rd_common.o $(HAPD_OBJ)/.built
	mkdir -p $(BIN)
	$(CC) $(HAPD_LDFLAGS) -o $@ $(OBJ)/rd_switch.o $(OBJ)/rd_common.o \
		$(HAPD_LIB_OBJS) $(HAPD_LIBS) $(NFT_LIBS) -lpthread
