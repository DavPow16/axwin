# The shim runtime: Linux-side library + NT primitive layer.
include ../kdriver.mk
include ../lkpi.mk

OUT := $(TOPDIR)/out/lkpi
LSRC := $(TOPDIR)/lkpi/src/linux
OSRC := $(TOPDIR)/lkpi/src/os

LOBJS := $(addprefix $(OUT)/linux/,string.o vsprintf.o mem.o sync.o time.o \
         workqueue.o irq.o net.o rcu.o dma.o pci.o firmware.o skbuff.o \
         scatterlist.o init.o cfg80211-early.o)
OOBJS := $(OUT)/os/os.o

all: $(OUT)/liblkpi.a $(OUT)/liblkpi_os.a

$(OUT)/liblkpi.a: $(LOBJS)
	rm -f $@
	$(KAR) rcs $@ $^

$(OUT)/liblkpi_os.a: $(OOBJS)
	rm -f $@
	$(KAR) rcs $@ $^

# string.c provides memcpy & co. itself: keep GCC from turning their
# bodies back into calls to themselves.
$(OUT)/linux/string.o: CFLAGS_EXTRA := -fno-builtin -fno-tree-loop-distribute-patterns

$(OUT)/linux/%.o: $(LSRC)/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(LKPI_CFLAGS) $(CFLAGS_EXTRA) -I$(LSRC) -DKBUILD_MODNAME='"lkpi"' -MMD -MP -c -o $@ $<

$(OUT)/os/%.o: $(OSRC)/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(KCFLAGS) -I$(TOPDIR)/lkpi/include -MMD -MP -c -o $@ $<

-include $(shell find $(OUT) -name "*.d" 2>/dev/null)

clean:
	rm -rf $(OUT)

.PHONY: all clean
