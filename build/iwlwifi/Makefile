# Compile the upstream iwlwifi core + PCIe transport + MVM device configs
# into a static library. Object list mirrors upstream's Makefile with
# CONFIG_IWLMVM=y and ACPI/EFI/debugfs/tracing off.
include ../kdriver.mk
include ../lkpi.mk

SRC := $(TOPDIR)/upstream/iwlwifi
OUT := $(TOPDIR)/out/iwlwifi

OBJS := iwl-drv.o iwl-debug.o iwl-nvm-utils.o iwl-utils.o \
        iwl-phy-db.o iwl-nvm-parse.o iwl-dbg-tlv.o iwl-trans.o \
        pcie/drv.o pcie/rx.o pcie/tx.o pcie/trans.o \
        pcie/ctxt-info.o pcie/ctxt-info-v2.o pcie/trans-gen2.o \
        pcie/tx-gen2.o pcie/utils.o \
        cfg/7000.o cfg/8000.o cfg/9000.o cfg/22000.o cfg/ax210.o \
        cfg/bz.o cfg/sc.o cfg/rf-jf.o cfg/rf-hr.o cfg/rf-gf.o \
        fw/img.o fw/notif-wait.o fw/rs.o fw/dbg.o fw/dbg-old.o \
        fw/pnvm.o fw/dump.o fw/regulatory.o fw/paging.o fw/smem.o fw/init.o

OBJS := $(addprefix $(OUT)/,$(OBJS))

CFLAGS := $(LKPI_CFLAGS) -I$(SRC) -DKBUILD_MODNAME='"iwlwifi"'

all: $(OUT)/libiwlwifi.a

$(OUT)/libiwlwifi.a: $(OBJS)
	rm -f $@
	$(KAR) rcs $@ $^

$(OUT)/%.o: $(SRC)/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)

.PHONY: all clean
