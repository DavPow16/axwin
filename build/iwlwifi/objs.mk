# iwlwifi objects built for Windows (and for the host tests).
# Mirrors upstream's Makefile with CONFIG_IWLMVM=y. CONFIG_IWLDVM=y only
# for the old cards' device tables (cfg/1000-6000); the dvm/ op mode
# itself is not built. No ACPI/EFI/debugfs/tracing.
IWL_OBJS := iwl-drv.o iwl-debug.o iwl-nvm-utils.o iwl-utils.o \
        iwl-phy-db.o iwl-nvm-parse.o iwl-dbg-tlv.o iwl-trans.o \
        pcie/drv.o pcie/rx.o pcie/tx.o pcie/trans.o \
        pcie/ctxt-info.o pcie/ctxt-info-v2.o pcie/trans-gen2.o \
        pcie/tx-gen2.o pcie/utils.o \
        cfg/1000.o cfg/2000.o cfg/5000.o cfg/6000.o \
        cfg/7000.o cfg/8000.o cfg/9000.o cfg/22000.o cfg/ax210.o \
        cfg/bz.o cfg/sc.o cfg/rf-jf.o cfg/rf-hr.o cfg/rf-gf.o \
        fw/img.o fw/notif-wait.o fw/rs.o fw/dbg.o fw/dbg-old.o \
        fw/pnvm.o fw/dump.o fw/regulatory.o fw/paging.o fw/smem.o fw/init.o

