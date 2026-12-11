# 上流 OSS の Makefile に追加して（make -f Makefile -f print.mk）、上流が計算した
# 変数を読み出す。例: rd-print-OBJS。上流側は何も変更しない。
rd-print-%:
	@printf '%s\n' '$($*)'
