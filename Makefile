# Top-level build. Requires: i686-w64-mingw32 GCC/binutils, python3 + pefile.
#   make            build everything that currently builds
#   make check      also run the ABI check
#   make clean

all: hello iwlwifi

hello:
	$(MAKE) -C kernel/hello

iwlwifi:
	$(MAKE) -C build/iwlwifi

check: all
	$(MAKE) -s -f build/abi-check.mk

clean:
	rm -rf out

.PHONY: all hello iwlwifi check clean
