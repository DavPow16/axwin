# Compile the upstream iwlwifi core + PCIe transport + MVM device configs
# into a static library. Object list mirrors upstream's Makefile with
# CONFIG_IWLMVM=y and ACPI/EFI/debugfs/tracing off.
include ../kdriver.mk
include ../lkpi.mk

SRC := $(TOPDIR)/upstream/iwlwifi
OUT := $(BUILDDIR)/iwlwifi

include objs.mk
OBJS := $(IWL_OBJS)

OBJS := $(addprefix $(OUT)/,$(OBJS))

CFLAGS := $(LKPI_CFLAGS) -I$(SRC) -DKBUILD_MODNAME='"iwlwifi"'

all: $(OUT)/libiwlwifi.a

$(OUT)/libiwlwifi.a: $(OBJS)
	rm -f $@
	$(KAR) rcs $@ $^

$(OUT)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	$(call lkpi_cc,-I$(SRC) -DKBUILD_MODNAME='"iwlwifi"')

-include $(shell find $(OUT) -name "*.d" 2>/dev/null)

clean:
	rm -rf $(OUT)

.PHONY: all clean
