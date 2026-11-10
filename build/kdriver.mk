# Shared settings for 32-bit Windows kernel drivers built with mingw-w64.
# Include from a Makefile, then use $(KCC), $(KCFLAGS), $(KLDFLAGS).

CROSS    ?= i686-w64-mingw32-
KCC      := $(CROSS)gcc
KAR      := $(CROSS)ar
PYTHON   ?= python3
TOPDIR   := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
PECHECK  := $(PYTHON) $(TOPDIR)/tools/pecheck.py

# Lowest Windows version we must load on (0x501 = XP).
WINVER   ?= 0x501

# mingw-w64 headers (ddk/ holds ntddk.h, ndis.h, ...)
MINGW_INC ?= /usr/i686-w64-mingw32/include

# Kernel-safe code generation:
#  - no SSE/x87 in kernel code (XP does not save FPU state for us)
#  - no stack probes (kernel stacks are fully committed; avoids __chkstk)
#  - no unwind tables, stack protector or PLT tricks
KCFLAGS  := -std=gnu11 -O2 -march=i686 -mgeneral-regs-only \
            -mno-stack-arg-probe -fno-stack-protector \
            -fno-asynchronous-unwind-tables -fno-unwind-tables \
            -fno-strict-aliasing -fno-common -fno-delete-null-pointer-checks \
            -fno-builtin-printf \
            -D_X86_=1 -Di386=1 -DSTD_CALL -D_WIN32_WINNT=$(WINVER) \
            -DNTDDI_VERSION=$(WINVER)0000 -DWINVER=$(WINVER) \
            -include $(TOPDIR)/build/ddk-fixups.h -isystem $(MINGW_INC)/ddk \
            -Wall -Wno-unknown-pragmas

KLDFLAGS := -nostdlib -nostartfiles \
            -Wl,--subsystem,native:5.01 \
            -Wl,--major-os-version,5 -Wl,--minor-os-version,1 \
            -Wl,--image-base,0x10000 \
            -Wl,--file-alignment,0x200 -Wl,--section-alignment,0x1000 \
            -Wl,--entry,_DriverEntry@8 \
            -Wl,--disable-auto-import -Wl,--no-insert-timestamp \
            -Wl,--dynamicbase -Wl,--nxcompat

# libgcc supplies the 64-bit division helpers (__udivdi3 etc.); pecheck
# rejects the image if it drags in anything user-mode.
KLIBS    := -lntoskrnl -lhal -lgcc
