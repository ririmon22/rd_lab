# src/common/rd_common.c と rd_attest_tlv.c の単体試験（ホストで実行する。root 権限は不要）。
#
#   make -C tests/unit            現在の src/common を試験する
#   make -C tests/unit COMMON=<dir> LEGACY_NAMES=1
#                                 リファクタリング前の rd_common.{c,h}（旧名）を同じ
#                                 試験で確かめる（旧名を新名へ読み替えるマクロを付ける）
#   make -C tests/unit SANITIZE=1 ASan と UBSan を有効にする
COMMON ?= ../../src/common
BUILD ?= build
CC ?= cc
CFLAGS ?= -O1 -g -std=gnu11 -Wall -Wextra -Wpedantic
LDLIBS = -lpthread

ifeq ($(SANITIZE),1)
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif

# リファクタリング前の公開名 → 現在の公開名
ifeq ($(LEGACY_NAMES),1)
CPPFLAGS += -Drd_conf_load=rd_config_load -Drd_conf=rd_config_get \
	-Drd_conf_req=rd_config_get_required -Drd_conf_int=rd_config_get_int \
	-Drd_conf_path=rd_config_get_path -Drd_prefix=rd_install_prefix \
	-Drd_prefix_path=rd_install_path -Drd_route_source=rd_route_source_address \
	-Drd_if_has_addr=rd_interface_has_ipv4 -Drd_log_tee=rd_log_start_tee \
	-Drd_log_dual=rd_log_start_dual -Drd_log_path=rd_log_file_path \
	-Drd_now=rd_format_wall_time -Drd_stamp=rd_format_file_timestamp \
	-Drd_read_secret=rd_read_secret_file -Drd_wipe=rd_secure_wipe \
	-Drd_is_hex=rd_is_hex_string -Drd_var=rd_template_var \
	-Drd_render_file=rd_render_template_file -Drd_memfd=rd_create_memfd_file \
	-Drd_mkdir_private=rd_make_private_directories -Drd_mono_us=rd_monotonic_time_us
endif

all: run

$(BUILD)/test_rd_common: test_rd_common.c $(COMMON)/rd_common.c $(COMMON)/rd_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -I$(COMMON) $(CFLAGS) $(LDFLAGS) -o $@ test_rd_common.c \
		$(COMMON)/rd_common.c $(LDLIBS)

# rd_attest_tlv はこのブランチのリファクタリングで追加した（旧名の版はない）。
$(BUILD)/test_rd_attest_tlv: test_rd_attest_tlv.c $(COMMON)/rd_attest_tlv.c $(COMMON)/rd_attest_tlv.h \
		$(COMMON)/rd_attest_proto.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -I$(COMMON) $(CFLAGS) $(LDFLAGS) -o $@ test_rd_attest_tlv.c \
		$(COMMON)/rd_attest_tlv.c

run: $(BUILD)/test_rd_common $(BUILD)/test_rd_attest_tlv
	$(BUILD)/test_rd_common
	$(BUILD)/test_rd_attest_tlv

# リファクタリング前の rd_common（旧名）だけを試験する（rd_attest_tlv を持たない版用）。
run-common: $(BUILD)/test_rd_common
	$(BUILD)/test_rd_common

clean:
	rm -rf $(BUILD)

.PHONY: all run run-common clean
