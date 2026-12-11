# rd-supplicant: wpa_supplicant 2.12 objects (built by its own Makefile, out
# of tree, with supplicant/wpa_supplicant.config) linked with our main.
# The upstream main is replaced the supported way (CONFIG_MAIN=main_none) and
# left out of the link; our code is compiled with the same CFLAGS, so all
# wpa_supplicant structures have the layout of the linked objects.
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
