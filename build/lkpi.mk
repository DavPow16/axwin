# Compiler settings for Linux-side code (upstream iwlwifi/mac80211 and the
# lkpi shim's Linux-facing parts). Include after kdriver.mk.
#
# Linux code is compiled with GCC struct layout (-mno-ms-bitfields) and
# without any Windows or C library headers on the include path; the
# shim headers in lkpi/include stand in for the kernel's.

LKPI_INC := -nostdinc -isystem $(shell $(KCC) -print-file-name=include) \
            -I$(TOPDIR)/lkpi/include \
            -I$(TOPDIR)/upstream/include \
            -I$(TOPDIR)/upstream/include/uapi

LKPI_CFLAGS := -std=gnu11 -fms-extensions -O2 $(KARCH) -mgeneral-regs-only \
               -mno-ms-bitfields -fno-stack-protector \
               -fno-strict-aliasing -fno-common -fno-delete-null-pointer-checks \
               -fno-strict-overflow -fshort-wchar -ffreestanding \
               -include $(TOPDIR)/lkpi/include/lkpi/config.h \
               $(LKPI_INC) \
               -Wall -Wno-unknown-pragmas -Wno-pointer-sign \
               -Wno-address-of-packed-member -Wno-override-init \
               -Werror=implicit-function-declaration -Werror=incompatible-pointer-types

comma := ,

# Compile Linux-side code: $(call lkpi_cc,<extra flags>) as a recipe line.
# x64: preprocess, make the unit LP64 (tools/lp64.py: long is 64-bit, as
# Linux code expects; mingw's long is 32-bit), compile that.
ifeq ($(ARCH),x64)
LP64_DEFS := -U__SIZEOF_LONG__ -D__SIZEOF_LONG__=8 -U__LONG_MAX__ -D__LONG_MAX__=0x7fffffffffffffffL \
             -U__LONG_WIDTH__ -D__LONG_WIDTH__=64
define lkpi_cc
	$(KCC) $(LKPI_CFLAGS) $(LP64_DEFS) $(1) -MMD -MP -MT $@ -E -o $@.i $<
	$(PYTHON) $(TOPDIR)/tools/lp64.py $@.i $@.lp64.i
	$(KCC) $(LKPI_CFLAGS) -Wno-format $(1) -x cpp-output -c -o $@ $@.lp64.i
	rm -f $@.i $@.lp64.i
endef
else
define lkpi_cc
	$(KCC) $(LKPI_CFLAGS) $(1) -MMD -MP -c -o $@ $<
endef
endif
