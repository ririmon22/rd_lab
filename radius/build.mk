# rd-radius: FreeRADIUS 3.2.11 を上流の configure/make でビルドし、
# $(BUILD)/freeradius にインストールする（ライブラリ、rlm_* モジュール、辞書）。
# 自前の main を、上流 radiusd ターゲットのオブジェクト（radiusd.o を除く）と
# libfreeradius-{server,radius,eap} にリンクする。dlopen() するモジュールのため、
# radiusd と同じくシンボルを公開してリンクする。
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

FR_NAME := freeradius-server-3.2.11
FR := $(OSS)/$(FR_NAME)
FR_PREFIX := $(BUILD)/freeradius
OBJ := $(BUILD)/obj/radius
VARS := $(BUILD)/obj/radius-vars.mk

all: $(BIN)/rd-radius

$(FR_PREFIX)/.installed: $(OSS)/$(FR_NAME)/.extracted
	cd $(FR) && ./configure --prefix=$(FR_PREFIX) --without-rlm_sql \
		--without-pcre > $(BUILD)/freeradius-configure.log 2>&1
	$(MAKE) -C $(FR) > $(BUILD)/freeradius-make.log 2>&1
	$(MAKE) -C $(FR) install > $(BUILD)/freeradius-install.log 2>&1
	touch $@

$(VARS): $(FR_PREFIX)/.installed $(PRINT_MK) $(ROOT)/radius/fr-sources.mk
	mkdir -p $(dir $@)
	{ printf 'FR_CFLAGS := '; \
	  $(MAKE) -s --no-print-directory -C $(FR) -f Makefile -f $(PRINT_MK) rd-print-CFLAGS | sed 's/-DIS_MODULE=1//'; \
	  printf 'FR_LIBS := '; \
	  $(MAKE) -s --no-print-directory -C $(FR) -f Makefile -f $(PRINT_MK) rd-print-LIBS; \
	  printf 'FR_SOURCES := '; \
	  $(MAKE) -s --no-print-directory -f $(ROOT)/radius/fr-sources.mk FR=$(FR) rd-print; \
	} > $@.tmp
	mv $@.tmp $@

-include $(VARS)
FR_OBJS = $(patsubst %.c,$(FR)/build/objs/src/main/%.o,$(FR_SOURCES))

# FreeRADIUS の CFLAGS はソースツリーからの相対パスを使う。
$(OBJ)/rd_radius.o: $(ROOT)/radius/rd_radius.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -I$(ROOT)/common -c -o $@ $<

$(OBJ)/rd_common.o: $(ROOT)/common/rd_common.c $(ROOT)/common/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -c -o $@ $<

$(BIN)/rd-radius: $(OBJ)/rd_radius.o $(OBJ)/rd_common.o $(VARS)
	mkdir -p $(BIN)
	$(CC) -o $@ $(OBJ)/rd_radius.o $(OBJ)/rd_common.o $(FR_OBJS) \
		-L$(FR_PREFIX)/lib -Wl,-rpath,$(FR_PREFIX)/lib -Wl,-export-dynamic \
		-lfreeradius-server -lfreeradius-radius -lfreeradius-eap \
		$(FR_LIBS) -lcrypt
