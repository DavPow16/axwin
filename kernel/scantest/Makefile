# axscan.sys: WDM test driver = iwlwifi + iwlmvm + mac80211 + cfg80211 + lkpi,
# plus a test front end (scantest.c) until the NDIS miniport exists.
include ../../build/kdriver.mk
include ../../build/lkpi.mk

OUT  := $(TOPDIR)/out/scantest
W    := $(TOPDIR)/out/wireless
# whole archives: these subsystems are reached only through initcalls
STACK := $(W)/libiwlmvm.a $(W)/libmac80211.a $(W)/libcfg80211.a $(W)/liblinuxlib.a \
         $(TOPDIR)/out/iwlwifi/libiwlwifi.a
LIBS  := $(TOPDIR)/out/lkpi/liblkpi.a $(TOPDIR)/out/lkpi/liblkpi_os.a

all: $(OUT)/axscan.sys

$(OUT)/pnp.o: ../bringup/bringup.c
	@mkdir -p $(OUT)
	$(KCC) $(KCFLAGS) -I$(TOPDIR)/lkpi/include -MMD -MP -c -o $@ $<

$(OUT)/scantest.o: scantest.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -DKBUILD_MODNAME='"scantest"' -DLKPI_MODULE_LEVEL=o -MMD -MP -c -o $@ $<

$(OUT)/iwlwifi-intx.o: $(TOPDIR)/lkpi/glue/iwlwifi-intx.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -I$(TOPDIR)/upstream/iwlwifi -DKBUILD_MODNAME='"iwlwifi"' -MMD -MP -c -o $@ $<

OBJS := $(OUT)/pnp.o $(OUT)/iwlwifi-intx.o $(OUT)/scantest.o

libs:
	$(MAKE) -C $(TOPDIR)/build/iwlwifi
	$(MAKE) -C $(TOPDIR)/build/wireless
	$(MAKE) -C $(TOPDIR)/build/lkpi

$(OUT)/axscan.sys: $(OBJS) libs
	$(KCC) $(KCFLAGS) $(KLDFLAGS) -o $@ $(OBJS) \
		-Wl,--whole-archive $(STACK) -Wl,--no-whole-archive \
		-Wl,--start-group $(LIBS) -Wl,--end-group \
		-Wl,-Map,$(OUT)/axscan.map $(KLIBS)
	$(PECHECK) --target $(WINVER) --fix-checksum $@

-include $(wildcard $(OUT)/*.d)

clean:
	rm -rf $(OUT)

.PHONY: all clean libs
