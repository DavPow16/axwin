# Top-level build. Requires: i686-w64-mingw32 GCC/binutils, python3 + pefile;
# for "make check" also a 32-bit host gcc (gcc-multilib).
#   make            build the drivers (out/hello, out/bringup)
#   make check      + ABI check + host unit tests + host probe test
#   make clean

all: hello bringup

hello:
	$(MAKE) -C kernel/hello

bringup:
	$(MAKE) -C kernel/bringup

# FW_DIR: folder with iwlwifi-ty-a0-gf-a0-89.ucode for the host probe test
check: all
	$(MAKE) -s -f build/abi-check.mk
	$(MAKE) -C lkpi/test run

clean:
	rm -rf out

.PHONY: all hello bringup check clean
