# Host unit tests for the Linux-side shim runtime (32-bit Linux build).
#   make -C lkpi/test run
TOPDIR := $(abspath ../..)
OUT    := $(TOPDIR)/out/test
HCC    ?= gcc

LINUX_SRCS := $(wildcard $(TOPDIR)/lkpi/src/linux/*.c)
LINUX_OBJS := $(addprefix $(OUT)/,$(notdir $(LINUX_SRCS:.c=.o)))

# library code under lkpi: crypto (crypto API shim), nlattr (genetlink)
CRYPTO_OBJS := $(addprefix $(OUT)/lib/crypto/,aes.o gf128hash.o arc4.o utils.o memneq.o) \
               $(OUT)/lib/nlattr.o

# the whole stack (stackprobe): same lists as the driver
include $(TOPDIR)/build/wireless/objs.mk
STACK_HOST_OBJS := $(addprefix $(OUT)/cfg80211/,$(addsuffix .o,$(CFG80211_OBJS))) \
                   $(addprefix $(OUT)/mac80211/,$(addsuffix .o,$(MAC80211_OBJS))) \
                   $(addprefix $(OUT)/mvm/,$(addsuffix .o,$(MVM_OBJS))) \
                   $(addprefix $(OUT)/lib/,rhashtable.o rbtree.o) \
                   $(OUT)/scantest.o

include $(TOPDIR)/build/iwlwifi/objs.mk
# alive.o first, as in the driver link: initcall order must not depend on it
IWL_HOST_OBJS := $(OUT)/alive.o $(OUT)/iwlwifi-intx.o $(OUT)/cfg80211-early.o $(addprefix $(OUT)/iwlwifi/,$(IWL_OBJS))

# same dialect and headers as the driver build, host 32-bit ABI
LCFLAGS := -MMD -MP -m32 -std=gnu11 -fms-extensions -O1 -g -fno-omit-frame-pointer -mno-ms-bitfields -fno-strict-aliasing \
           -fno-common -ffreestanding -fno-pie \
           -include $(TOPDIR)/lkpi/include/lkpi/config.h -nostdinc \
           -isystem $(shell $(HCC) -m32 -print-file-name=include) \
           -I$(TOPDIR)/lkpi/include -I$(TOPDIR)/upstream/include \
           -I$(TOPDIR)/upstream/include/uapi -I$(TOPDIR)/lkpi/src/linux \
           -DKBUILD_MODNAME='"lkpitest"' -Wall -Wno-unknown-pragmas \
           -Wno-pointer-sign -Wno-address-of-packed-member \
           -Werror=implicit-function-declaration -fsanitize=undefined \
           -fno-sanitize=alignment,shift,nonnull-attribute -fno-sanitize-recover=all -fno-strict-overflow

all: $(OUT)/selftest $(OUT)/probe $(OUT)/stackprobe $(OUT)/hwsimtest $(OUT)/ndistest

$(OUT)/%.o: $(TOPDIR)/lkpi/src/linux/%.c
	@mkdir -p $(OUT)
	$(HCC) $(LCFLAGS) $(if $(filter string.c,$(notdir $<)),-fno-builtin -fno-sanitize=undefined) -c -o $@ $<

$(OUT)/lib/%.o: $(TOPDIR)/upstream/lib/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -DLKPI_MODULE_LEVEL=d -c -o $@ $<

$(OUT)/cfg80211/%.o: $(TOPDIR)/upstream/net/wireless/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -Wno-override-init -I$(TOPDIR)/upstream/net/wireless -DLKPI_MODULE_LEVEL=e -c -o $@ $<

$(OUT)/mac80211/%.o: $(TOPDIR)/upstream/net/mac80211/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -Wno-override-init -I$(TOPDIR)/upstream/net/mac80211 -DLKPI_MODULE_LEVEL=f -c -o $@ $<

$(OUT)/mvm/%.o: $(TOPDIR)/upstream/iwlwifi/mvm/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -Wno-override-init -I$(TOPDIR)/upstream/iwlwifi -DLKPI_MODULE_LEVEL=n -c -o $@ $<

$(OUT)/scantest.o: $(TOPDIR)/kernel/scantest/scantest.c
	$(HCC) $(LCFLAGS) -DLKPI_MODULE_LEVEL=o -c -o $@ $<

$(OUT)/selftest.o: selftest.c
	@mkdir -p $(OUT)
	$(HCC) $(LCFLAGS) -c -o $@ $<

$(OUT)/iwlwifi/%.o: $(TOPDIR)/upstream/iwlwifi/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -Wno-override-init -I$(TOPDIR)/upstream/iwlwifi -c -o $@ $<

$(OUT)/iwlwifi-intx.o: $(TOPDIR)/lkpi/glue/iwlwifi-intx.c
	$(HCC) $(LCFLAGS) -I$(TOPDIR)/upstream/iwlwifi -c -o $@ $<

$(OUT)/cfg80211-early.o: $(TOPDIR)/kernel/bringup/cfg80211-early.c
	$(HCC) $(LCFLAGS) -c -o $@ $<

$(OUT)/alive.o: $(TOPDIR)/kernel/bringup/alive.c
	$(HCC) $(LCFLAGS) -I$(TOPDIR)/upstream/iwlwifi -c -o $@ $<

$(OUT)/%_main.o: %_main.c
	@mkdir -p $(OUT)
	$(HCC) -m32 -O1 -g -MMD -MP -I$(TOPDIR)/lkpi/include -Wall -c -o $@ $<

$(OUT)/host_os.o: host_os.c
	@mkdir -p $(OUT)
	$(HCC) -m32 -O1 -g -MMD -MP -I$(TOPDIR)/lkpi/include -Wall -c -o $@ $<

$(OUT)/selftest: $(LINUX_OBJS) $(CRYPTO_OBJS) $(OUT)/selftest.o $(OUT)/selftest_main.o $(OUT)/host_os.o
	$(HCC) -m32 -no-pie -fsanitize=undefined -fno-sanitize-recover=all -o $@ $^ -pthread

$(OUT)/probe: $(LINUX_OBJS) $(CRYPTO_OBJS) $(IWL_HOST_OBJS) $(OUT)/probe_main.o $(OUT)/host_os.o
	$(HCC) -m32 -no-pie -fsanitize=undefined -fno-sanitize-recover=all -o $@ $^ -pthread

# the stack on mac80211_hwsim software radios: AP + scan, then full teardown
HWSIM_HOST_OBJS := $(addprefix $(OUT)/cfg80211/,$(addsuffix .o,$(CFG80211_OBJS))) \
                   $(addprefix $(OUT)/mac80211/,$(addsuffix .o,$(MAC80211_OBJS))) \
                   $(addprefix $(OUT)/lib/,rhashtable.o rbtree.o) \
                   $(OUT)/hwsim/mac80211_hwsim_main.o $(OUT)/hwsim/mac80211_hwsim_nan.o \
                   $(OUT)/hwsim_ap.o $(OUT)/scantest.o

$(OUT)/hwsim/%.o: $(TOPDIR)/upstream/hwsim/%.c
	@mkdir -p $(dir $@)
	$(HCC) $(LCFLAGS) -Wno-override-init -DLKPI_MODULE_LEVEL=n -c -o $@ $<

$(OUT)/hwsim_ap.o: hwsim_ap.c
	$(HCC) $(LCFLAGS) -DLKPI_MODULE_LEVEL=o -c -o $@ $<

$(OUT)/hwsimtest: $(LINUX_OBJS) $(CRYPTO_OBJS) $(HWSIM_HOST_OBJS) $(OUT)/hwsim_main.o $(OUT)/host_os.o
	$(HCC) -m32 -no-pie -fsanitize=undefined -fno-sanitize-recover=all -o $@ $^ -pthread

# the miniport's Linux side (kernel/ndis/wlan.c) against hwsim: scan,
# connect, data, CCMP/TKIP keys, disconnect
NDIS_HOST_OBJS := $(filter-out $(OUT)/scantest.o,$(HWSIM_HOST_OBJS)) $(OUT)/wlan.o

$(OUT)/wlan.o: $(TOPDIR)/kernel/ndis/wlan.c
	$(HCC) $(LCFLAGS) -I$(TOPDIR)/kernel/ndis -DLKPI_MODULE_LEVEL=o -c -o $@ $<

# regulatory.db (wireless-regdb) for the 5 GHz part
$(OUT)/ndistest_main.o: ndistest_main.c
	@mkdir -p $(OUT)
	$(HCC) -m32 -O1 -g -MMD -MP -I$(TOPDIR)/lkpi/include -Wall -DNDISTEST_FW_DIR='"$(CURDIR)/fw"' -c -o $@ $<

$(OUT)/ndistest: $(LINUX_OBJS) $(CRYPTO_OBJS) $(NDIS_HOST_OBJS) $(OUT)/ndistest_main.o $(OUT)/host_os.o
	$(HCC) -m32 -no-pie -fsanitize=undefined -fno-sanitize-recover=all -o $@ $^ -pthread

# the real op mode and wireless stack instead of the alive test
$(OUT)/stackprobe: $(LINUX_OBJS) $(CRYPTO_OBJS) $(STACK_HOST_OBJS) $(OUT)/iwlwifi-intx.o \
		$(addprefix $(OUT)/iwlwifi/,$(IWL_OBJS)) $(OUT)/probe_main.o $(OUT)/host_os.o
	$(HCC) -m32 -no-pie -fsanitize=undefined -fno-sanitize-recover=all -o $@ $^ -pthread

FW_DIR ?= $(TOPDIR)/../fw

run: $(OUT)/selftest $(OUT)/probe $(OUT)/stackprobe $(OUT)/hwsimtest $(OUT)/ndistest
	$(OUT)/selftest
	# whole stack on mac80211_hwsim: AP on wlan1, scan from wlan0, teardown
	$(OUT)/hwsimtest
	# miniport logic on hwsim: connect, data, keys
	$(OUT)/ndistest
	# full stack (iwlmvm, mac80211, cfg80211, nl80211, scantest) on the fake
	# AX210: genetlink self-check, then INIT firmware times out (no DMA)
	# ... then a card reset (recovery) and a standby cycle
	PROBE_CYCLE=1 LKPI_FW_DIR=$(FW_DIR) $(OUT)/stackprobe
	LKPI_FW_DIR=$(FW_DIR) $(OUT)/probe
	# 7260 (MVM, gen1 transport) and 6205 (DVM): firmware upload needs
	# real DMA, so these stop at "Failed to load firmware chunk".
	PROBE_DEV=08B1 PROBE_SUB=4070 PROBE_HWREV=144 PROBE_RFID=0 \
		LKPI_FW_DIR=$(FW_DIR) $(OUT)/probe
	# DVM: iwl_trans_op_mode_leave() clears conf.cmd_queue (4 on DVM)
	# before the TX queues are freed, so the 32 command buffers of
	# queue 4 are never freed on unbind. Upstream behaviour.
	PROBE_DEV=0082 PROBE_SUB=1301 PROBE_HWREV=100 PROBE_RFID=0 PROBE_MAX_LEAK=32 \
		LKPI_FW_DIR=$(FW_DIR) $(OUT)/probe

-include $(shell find $(OUT) -name "*.d" 2>/dev/null)

clean:
	rm -rf $(OUT)

.PHONY: all run clean
