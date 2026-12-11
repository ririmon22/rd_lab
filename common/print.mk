# Appended to an upstream OSS Makefile (make -f Makefile -f print.mk) to read
# the variables it computed, e.g. rd-print-OBJS. Changes nothing upstream.
rd-print-%:
	@printf '%s\n' '$($*)'
