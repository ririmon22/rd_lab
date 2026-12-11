# Prints the source files of the upstream radiusd target, minus radiusd.c
# (its main), straight from FreeRADIUS's own src/main/radiusd.mk.
OPENSSL_LIBS := -lssl
include $(FR)/src/main/radiusd.mk
rd-print:
	@echo $(filter-out radiusd.c,$(SOURCES))
