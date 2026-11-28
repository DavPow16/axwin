include build/kdriver.mk

all:
	$(KCC) $(KCFLAGS) -I lkpi/include -fsyntax-only lkpi/src/abi-check.c
	@# NT object storage must be sized with LKPI_OS_*_SIZE: KTIMER/KDPC/KEVENT
	@# differ between x86 and x64, and a literal count only fits one of them
	@if grep -rnE '\b(u8|u16|u32|u64|char|long|unsigned long)\b[[:space:]]+[a-z_]*(ktimer|kdpc|kevent|kmutex|ksem)[a-z_]*[[:space:]]*(__aligned\([0-9]+\))?[[:space:]]*\[[[:space:]]*[0-9]' lkpi/include lkpi/src kernel --include=*.h --include=*.c; then \
		echo "abi-check: size NT object storage with LKPI_OS_*_SIZE (lkpi/os.h), not a literal"; exit 1; fi
	@echo "abi-check: NT object sizes fit the storage reserved in lkpi headers"
