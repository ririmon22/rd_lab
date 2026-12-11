# 上流 radiusd ターゲットのソースファイルから radiusd.c（main）を除いたものを、
# FreeRADIUS 自身の src/main/radiusd.mk から直接読み出して表示する。
OPENSSL_LIBS := -lssl
include $(FR)/src/main/radiusd.mk
rd-print:
	@echo $(filter-out radiusd.c,$(SOURCES))
