# Shared settings for Windows kernel drivers built with mingw-w64.
# Include from a Makefile, then use $(KCC), $(KCFLAGS), $(KLDFLAGS).
#
# ARCH=x86 (default): 32-bit, XP and later. ARCH=x64: 64-bit, XP x64 /
# Server 2003 x64 and later; objects go to out-x64/.

ARCH     ?= x86
ifeq ($(ARCH),x64)
CROSS    ?= x86_64-w64-mingw32-
BUILDDIR  = $(TOPDIR)/out-x64
WINVER   ?= 0x502
else
CROSS    ?= i686-w64-mingw32-
BUILDDIR  = $(TOPDIR)/out
endif
KCC      := $(CROSS)gcc
KAR      := $(CROSS)ar
PYTHON   ?= python3
TOPDIR   := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
PECHECK  := $(PYTHON) $(TOPDIR)/tools/pecheck.py

# Lowest Windows version we must load on (0x501 = XP, 0x502 = XP x64).
WINVER   ?= 0x501

# mingw-w64 headers (ddk/ holds ntddk.h, ndis.h, ...)
MINGW_INC ?= /usr/$(CROSS:-=)/include

# Kernel-safe code generation:
#  - no SSE/x87 in kernel code (XP does not save FPU state for us)
#  - no stack probes (kernel stacks are fully committed; avoids __chkstk)
#  - no unwind tables, stack protector or PLT tricks
#  - x64: unwind tables stay (.pdata: Windows walks x64 stacks with them)
ifeq ($(ARCH),x64)
KARCH    := -march=x86-64 -mno-red-zone -D_AMD64_=1
else
KARCH    := -march=i686 -mno-stack-arg-probe \
            -fno-asynchronous-unwind-tables -fno-unwind-tables \
            -D_X86_=1 -Di386=1 -DSTD_CALL
endif
KCFLAGS  := -std=gnu11 -O2 $(KARCH) -mgeneral-regs-only \
            -fno-stack-protector \
            -fno-strict-aliasing -fno-common -fno-delete-null-pointer-checks \
            -fno-builtin-printf \
            -D_WIN32_WINNT=$(WINVER) \
            -DNTDDI_VERSION=$(WINVER)0000 -DWINVER=$(WINVER) \
            -include $(TOPDIR)/build/ddk-fixups.h -isystem $(MINGW_INC)/ddk \
            -Wall -Wno-unknown-pragmas

ifeq ($(ARCH),x64)
KLDARCH  := -Wl,--subsystem,native:5.02 \
            -Wl,--major-os-version,5 -Wl,--minor-os-version,2 \
            -Wl,--image-base,0x140000000 -Wl,--entry,DriverEntry
else
KLDARCH  := -Wl,--subsystem,native:5.01 \
            -Wl,--major-os-version,5 -Wl,--minor-os-version,1 \
            -Wl,--image-base,0x10000 -Wl,--entry,_DriverEntry@8
endif
KLDFLAGS := -nostdlib -nostartfiles $(KLDARCH) \
            -Wl,--file-alignment,0x200 -Wl,--section-alignment,0x1000 \
            -Wl,--disable-auto-import -Wl,--no-insert-timestamp \
            -Wl,--dynamicbase -Wl,--nxcompat

# libgcc supplies the 64-bit division helpers (__udivdi3 etc.); pecheck
# rejects the image if it drags in anything user-mode.
KLIBS    := -lntoskrnl -lhal -lgcc
