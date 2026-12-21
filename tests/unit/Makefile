# src/common の rd_common.c・rd_eap_session.c と、アテステーションの判定（src/common の
# rd_attest_*.c、src/radius の attest_*.c・tpm_crypto.c）の単体試験。root 権限と TPM は不要。
#
#   make -C tests/unit             試験する
#   make -C tests/unit SANITIZE=1  ASan と UBSan を有効にする（切り替えるときは先に clean）
COMMON := ../../src/common
RADIUS := ../../src/radius
OUT := ../../build/unit
CFLAGS := -O1 -g -std=gnu11 -Wall -Wextra -Wpedantic -I$(COMMON)

ifeq ($(SANITIZE),1)
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
endif

.PHONY: run clean
run: $(OUT)/test_rd_common $(OUT)/test_rd_eap_session $(OUT)/test_rd_attest
	$(OUT)/test_rd_common
	$(OUT)/test_rd_eap_session
	$(OUT)/test_rd_attest

$(OUT)/test_%: test_%.c $(COMMON)/%.c $(COMMON)/%.h
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lpthread

ATTEST_SOURCES := $(addprefix $(COMMON)/,rd_attest_message.c rd_attest_keys.c) \
	$(addprefix $(RADIUS)/,attest_registry.c attest_verifier.c tpm_crypto.c)
$(OUT)/test_rd_attest: test_rd_attest.c $(ATTEST_SOURCES) $(ATTEST_SOURCES:.c=.h)
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -I$(RADIUS) -o $@ $(filter %.c,$^) -ltss2-mu -lcrypto

clean:
	rm -rf $(OUT)
