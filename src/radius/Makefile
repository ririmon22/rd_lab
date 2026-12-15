# rd-radius: FreeRADIUS 3.2.11 を上流の configure/make でビルドし、
# $(BUILD)/freeradius にインストールする（ライブラリ、rlm_* モジュール、辞書）。
# main.c を、上流 radiusd ターゲットのオブジェクト（radiusd.o を除く）と
# libfreeradius-{server,radius,eap} にリンクする。dlopen() するモジュールのため、
# radiusd と同じくシンボルを公開してリンクする。
#
# 配布物 $(DIST)/rd-radius-<版>-<arch>.tar.gz は、展開先の絶対パスによらず動く:
#   bin/rd-radius           RUNPATH は $ORIGIN/../lib
#   lib/                    使う libfreeradius-*.so と rlm_*.so（RUNPATH は $ORIGIN）
#   share/freeradius/       辞書
#   raddb/、etc/            静的な raddb と設定例
# rd-radius は libdir と dictdir の既定値を、実行ファイルの位置から求める。
# RUNPATH の書き換えに patchelf を使う（ビルド機だけで必要）。
#   make -C src/radius OSS_SOURCES=<dir> [BUILD=<絶対パス>]
include $(dir $(lastword $(MAKEFILE_LIST)))../common/oss.mk

HERE := $(SRC)/radius
FR_NAME := freeradius-server-3.2.11
FR := $(OSS)/$(FR_NAME)
FR_PREFIX := $(BUILD)/freeradius
OBJ := $(BUILD)/obj/radius
VARS := $(BUILD)/obj/radius-vars.mk
STAGE := $(DIST)/rd-radius
PATCHELF ?= patchelf
# raddb/ が読み込むモジュール（mods-enabled の eap と linelog、eap の teap）。
# rlm_eap_tls は TEAP が使う EAP-TLS の共通処理（libfreeradius-eap）とは別物
# だが、eap { tls {} } は置かない（EAP-TLS だけで認証を終えさせない）。
FR_MODULES := rlm_eap rlm_eap_teap rlm_linelog

.PHONY: all dist clean
all: dist

$(FR_PREFIX)/.installed: $(OSS)/$(FR_NAME)/.extracted
	cd $(FR) && ./configure --prefix=$(FR_PREFIX) --without-rlm_sql \
		--without-pcre > $(BUILD)/freeradius-configure.log 2>&1
	$(MAKE) -C $(FR) > $(BUILD)/freeradius-make.log 2>&1
	$(MAKE) -C $(FR) install > $(BUILD)/freeradius-install.log 2>&1
	touch $@

$(VARS): $(FR_PREFIX)/.installed $(PRINT_MK) $(HERE)/fr-sources.mk
	mkdir -p $(dir $@)
	{ printf 'FR_CFLAGS := '; \
	  $(MAKE) -s --no-print-directory -C $(FR) -f Makefile -f $(PRINT_MK) rd-print-CFLAGS | sed 's/-DIS_MODULE=1//'; \
	  printf 'FR_LIBS := '; \
	  $(MAKE) -s --no-print-directory -C $(FR) -f Makefile -f $(PRINT_MK) rd-print-LIBS; \
	  printf 'FR_SOURCES := '; \
	  $(MAKE) -s --no-print-directory -f $(HERE)/fr-sources.mk FR=$(FR) rd-print; \
	} > $@.tmp
	mv $@.tmp $@

-include $(VARS)
FR_OBJS = $(patsubst %.c,$(FR)/build/objs/src/main/%.o,$(FR_SOURCES))

# FreeRADIUS の CFLAGS はソースツリーからの相対パスを使う。
$(OBJ)/main.o: $(HERE)/main.c $(HERE)/verifier.h $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -I$(COMMON) -c -o $@ $<

$(OBJ)/rd_common.o: $(COMMON)/rd_common.c $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -c -o $@ $<

# RDATTEST の TLV の符号化と探索（Verifier と rlm_rd_attest が使う。OSS に依存しない）。
$(OBJ)/rd_attest_tlv.o: $(COMMON)/rd_attest_tlv.c $(COMMON)/rd_attest_tlv.h $(COMMON)/rd_attest_proto.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -I$(COMMON) -c -o $@ $<

# Verifier（ダミーアテステーション）。実行ファイルに組み込む。
$(OBJ)/verifier.o: $(HERE)/verifier.c $(HERE)/verifier.h $(COMMON)/rd_attest_proto.h $(COMMON)/rd_attest_tlv.h $(COMMON)/rd_common.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -I$(COMMON) -c -o $@ $<

# FreeRADIUS のモジュール rlm_rd_attest（Verifier を接続処理につなぐ）。
# Verifier と rd_attest_tlv の関数は実行ファイルが公開するシンボルを使う。
$(OBJ)/rlm_rd_attest.so: $(HERE)/rlm_rd_attest.c $(HERE)/verifier.h $(COMMON)/rd_attest_proto.h $(COMMON)/rd_attest_tlv.h $(VARS)
	mkdir -p $(OBJ)
	cd $(FR) && $(CC) $(FR_CFLAGS) -fPIC -I$(COMMON) -c -o $(OBJ)/rlm_rd_attest.o $<
	$(CC) -shared -o $@ $(OBJ)/rlm_rd_attest.o -L$(FR_PREFIX)/lib \
		-lfreeradius-server -lfreeradius-radius

# ビルド時はインストール先のライブラリにリンクし、実行時は $ORIGIN/../lib
# （配布物の lib/）から読む。ビルド機の絶対パスは埋め込まない。
RD_OBJS = $(OBJ)/main.o $(OBJ)/rd_common.o $(OBJ)/verifier.o $(OBJ)/rd_attest_tlv.o

$(STAGE)/bin/rd-radius: $(RD_OBJS) $(VARS)
	mkdir -p $(dir $@)
	$(CC) -o $@ $(RD_OBJS) $(FR_OBJS) \
		-L$(FR_PREFIX)/lib -Wl,-rpath,'$$ORIGIN/../lib' -Wl,-export-dynamic \
		-lfreeradius-server -lfreeradius-radius -lfreeradius-eap \
		$(FR_LIBS) -lcrypt

# 同梱するライブラリ: FR_MODULES と、それらと rd-radius が NEEDED に持つ
# $(FR_PREFIX)/lib のライブラリ（推移的に）。
dist: $(STAGE)/bin/rd-radius $(OBJ)/rlm_rd_attest.so
	command -v $(PATCHELF) >/dev/null || { echo "install patchelf on the build host" >&2; exit 1; }
	rm -rf $(STAGE)/lib $(STAGE)/share $(STAGE)/raddb $(STAGE)/etc
	install -d -m 0755 $(STAGE)/lib $(STAGE)/share $(STAGE)/etc
	install -m 0644 $(OBJ)/rlm_rd_attest.so $(STAGE)/lib/; \
	todo="$(STAGE)/bin/rd-radius $(STAGE)/lib/rlm_rd_attest.so"; \
	for m in $(FR_MODULES); do \
	  install -m 0644 $(FR_PREFIX)/lib/$$m.so $(STAGE)/lib/ || exit 1; \
	  todo="$$todo $(STAGE)/lib/$$m.so"; \
	done; \
	while [ -n "$$todo" ]; do \
	  next=""; \
	  for f in $$todo; do \
	    for so in $$(readelf -d $$f | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do \
	      if [ -e $(FR_PREFIX)/lib/$$so ] && [ ! -e $(STAGE)/lib/$$so ]; then \
	        install -m 0644 $$(readlink -f $(FR_PREFIX)/lib/$$so) $(STAGE)/lib/$$so || exit 1; \
	        next="$$next $(STAGE)/lib/$$so"; \
	      fi; \
	    done; \
	  done; \
	  todo="$$next"; \
	done
	for f in $(STAGE)/lib/*.so; do $(PATCHELF) --set-rpath '$$ORIGIN' $$f || exit 1; done
	cp -R $(FR_PREFIX)/share/freeradius $(STAGE)/share/
	cp -R $(HERE)/raddb $(STAGE)/raddb
	find $(STAGE)/share $(STAGE)/raddb -type d -exec chmod 0755 {} + -o -type f -exec chmod 0644 {} +
	install -m 0644 $(HERE)/etc/radius.conf.example $(HERE)/etc/attest-registry.conf $(STAGE)/etc/
	sh $(MKDIST) $(STAGE) rd-radius $(VERSION) $(ARCH) $(HERE)/runtime.md $(BUILD) $(ROOT)

clean:
	rm -rf $(OBJ) $(VARS) $(STAGE) $(DIST)/rd-radius-*.tar.gz
