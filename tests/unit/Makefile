# src/common の rd_common.c と rd_eap_session.c の単体試験（ホストで実行する。root 権限は不要）。
#
#   make -C tests/unit             試験する
#   make -C tests/unit SANITIZE=1  ASan と UBSan を有効にする（切り替えるときは先に clean）
COMMON := ../../src/common
OUT := ../../build/unit
CFLAGS := -O1 -g -std=gnu11 -Wall -Wextra -Wpedantic -I$(COMMON)

ifeq ($(SANITIZE),1)
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
endif

.PHONY: run clean
run: $(OUT)/test_rd_common $(OUT)/test_rd_eap_session
	$(OUT)/test_rd_common
	$(OUT)/test_rd_eap_session

$(OUT)/test_%: test_%.c $(COMMON)/%.c $(COMMON)/%.h
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lpthread

clean:
	rm -rf $(OUT)
