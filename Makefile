# Top-level build. Requires: mingw-w64 GCC/binutils (i686, and x86_64 for
# 64-bit), python3 + pefile; "make check" also a 32-bit host gcc
# (gcc-multilib); "make package" also zstd and osslsigncode.
#   make / make ndis   out/ndis/axwin.sys (32-bit)
#   make ndis-x64      out-x64/ndis/axwin.sys (64-bit)
#   make check         ABI check + host tests (FW_DIR=<firmware for the probe tests>)
#   make package FWSRC=<linux-firmware>/intel/iwlwifi FWVER=<date>
#   make clean

all: ndis

ndis:
	$(MAKE) -C kernel/ndis

ndis-x64:
	$(MAKE) -C kernel/ndis ARCH=x64

scantest:
	$(MAKE) -C kernel/scantest

hello:
	$(MAKE) -C kernel/hello

bringup:
	$(MAKE) -C kernel/bringup

check:
	$(MAKE) -s -f build/abi-check.mk
	$(MAKE) -s -f build/abi-check.mk ARCH=x64
	$(MAKE) -C lkpi/test run

package: ndis ndis-x64
	tools/package-ndis.sh "$(FWSRC)" "$(FWVER)" axwin-ndis.zip

clean:
	rm -rf out out-x64

.PHONY: all ndis ndis-x64 scantest hello bringup check package clean
