include build/kdriver.mk

all:
	$(KCC) $(KCFLAGS) -I lkpi/include -fsyntax-only lkpi/src/abi-check.c
	@echo "abi-check: NT object sizes fit the storage reserved in lkpi headers"
