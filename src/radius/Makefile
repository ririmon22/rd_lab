# rd-radius。出力は build/rd-radius/。
#
# FreeRADIUS 3.2.11 を上流の configure/make でビルドし、build/freeradius にインストールする。
# main.c を、上流 radiusd のオブジェクト（radiusd.o を除く）と libfreeradius-* にリンクする。
# rlm_* モジュールは実行時に dlopen() するので、radiusd と同じくシンボルを公開する。
include ../common/oss.mk

FR := $(OSS)/freeradius-server-3.2.11
FR_PREFIX := $(BUILD)/freeradius
OBJ := $(BUILD)/obj/radius
VARS := $(OBJ)/vars.mk
OUT := $(BUILD)/rd-radius
# 実行に使うライブラリと、raddb/ が読み込む上流のモジュール（eap、eap の teap、linelog）。
FR_LIBRARIES := libfreeradius-server.so libfreeradius-radius.so libfreeradius-eap.so \
	rlm_eap.so rlm_eap_teap.so rlm_linelog.so

.PHONY: all clean
all: $(OUT)/bin/rd-radius

# 上流の make install は並列に実行できない（-j1 を付ける）。
$(FR_PREFIX)/.installed: $(FR)/.extracted
	cd $(FR) && ./configure --prefix=$(FR_PREFIX) --without-rlm_sql \
		--without-pcre > $(BUILD)/freeradius-configure.log 2>&1
	$(MAKE) -C $(FR) > $(BUILD)/freeradius-make.log 2>&1
	$(MAKE) -j1 -C $(FR) install > $(BUILD)/freeradius-install.log 2>&1
	touch $@

# 上流の Makefile が計算したフラグと、radiusd のソースの一覧。
$(VARS): $(FR_PREFIX)/.installed
	mkdir -p $(OBJ)
	{ printf 'FR_CFLAGS := '; \
	  MAKEFLAGS= $(MAKE) -C $(FR) $(PRINT_VARIABLE) rd-print-CFLAGS | sed 's/-DIS_MODULE=1//'; \
	  printf 'FR_LIBS := '; MAKEFLAGS= $(MAKE) -C $(FR) $(PRINT_VARIABLE) rd-print-LIBS; \
	  printf 'FR_SOURCES := '; MAKEFLAGS= $(MAKE) -f $(FR)/src/main/radiusd.mk OPENSSL_LIBS=-lssl \
	    $(PRINT_VARIABLE) rd-print-SOURCES; \
	} > $@.tmp
	mv $@.tmp $@

ifneq ($(MAKECMDGOALS),clean)
-include $(VARS)
endif
FR_OBJS = $(patsubst %.c,$(FR)/build/objs/src/main/%.o,$(filter-out radiusd.c,$(FR_SOURCES)))

# FreeRADIUS の CFLAGS はソースツリーからの相対パスを使う。
$(OBJ)/main.o: main.c $(COMMON)/rd_common.h $(VARS)
	cd $(FR) && $(CC) $(FR_CFLAGS) -I$(COMMON) -c -o $@ $(abspath $<)

$(OBJ)/rd_common.o: $(COMMON)/rd_common.c $(COMMON)/rd_common.h $(VARS)
	cd $(FR) && $(CC) $(FR_CFLAGS) -c -o $@ $<

# rd_lab のモジュール。TEAP のトンネルを読むので、rlm_eap の内部ヘッダを使う。
MODULE_OBJS := $(addprefix $(OBJ)/module/,rlm_rd_teap.o teap_tunnel.o \
	attest_verifier.o attest_registry.o tpm_crypto.o rd_attest_message.o rd_attest_keys.o)

$(OBJ)/module/%.o: %.c $(wildcard *.h $(COMMON)/*.h) $(VARS)
	mkdir -p $(OBJ)/module
	cd $(FR) && $(CC) $(FR_CFLAGS) -fPIC -I$(COMMON) -Isrc/modules/rlm_eap \
		-Isrc/modules/rlm_eap/libeap -c -o $@ $(abspath $<)

$(OBJ)/module/%.o: $(COMMON)/%.c $(wildcard $(COMMON)/*.h) $(VARS)
	mkdir -p $(OBJ)/module
	cd $(FR) && $(CC) $(FR_CFLAGS) -fPIC -c -o $@ $<

$(OBJ)/rlm_rd_teap.so: $(MODULE_OBJS)
	$(CC) -shared -o $@ $^ -L$(FR_PREFIX)/lib -lfreeradius-server -lfreeradius-radius -lfreeradius-eap \
		-ltss2-mu -lssl -lcrypto

$(OBJ)/rd-radius: $(OBJ)/main.o $(OBJ)/rd_common.o
	$(CC) -o $@ $^ $(FR_OBJS) \
		-L$(FR_PREFIX)/lib -Wl,-rpath,'$$ORIGIN/../lib' -Wl,-export-dynamic \
		-lfreeradius-server -lfreeradius-radius -lfreeradius-eap \
		$(FR_LIBS) -lcrypt

# 上流はライブラリの RUNPATH に build/freeradius の絶対パスを入れる。出力ディレクトリを別の
# 場所へコピーしても動くように、patchelf で $ORIGIN（同じディレクトリ）に直す。
$(OUT)/bin/rd-radius: $(OBJ)/rd-radius $(OBJ)/rlm_rd_teap.so $(wildcard etc/*) $(shell find raddb -type f)
	rm -rf $(OUT)/lib $(OUT)/share $(OUT)/raddb
	install -d -m 0755 $(BUILD) $(OUT) $(OUT)/bin $(OUT)/lib $(OUT)/share $(OUT)/etc
	install -m 0644 $(addprefix $(FR_PREFIX)/lib/,$(FR_LIBRARIES)) $(OBJ)/rlm_rd_teap.so $(OUT)/lib/
	patchelf --set-rpath '$$ORIGIN' $(OUT)/lib/*.so
	cp -R $(FR_PREFIX)/share/freeradius $(OUT)/share/
	cp -R raddb $(OUT)/raddb
	chmod -R u=rwX,go=rX $(OUT)/share $(OUT)/raddb
	install -m 0644 etc/* $(OUT)/etc/
	install -m 0755 $< $@

clean:
	rm -rf $(OBJ) $(FR_PREFIX) $(FR) $(OUT)
