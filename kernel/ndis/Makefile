# axwin.sys: NDIS 5.1 wireless miniport = iwlwifi + iwlmvm + mac80211 +
# cfg80211 + lkpi, with the station logic in wlan.c.
include ../../build/kdriver.mk
include ../../build/lkpi.mk

OUT  := $(TOPDIR)/out/ndis
W    := $(TOPDIR)/out/wireless
# whole archives: these subsystems are reached only through initcalls
STACK := $(W)/libiwlmvm.a $(W)/libmac80211.a $(W)/libcfg80211.a $(W)/liblinuxlib.a \
         $(TOPDIR)/out/iwlwifi/libiwlwifi.a
LIBS  := $(TOPDIR)/out/lkpi/liblkpi.a $(TOPDIR)/out/lkpi/liblkpi_os.a

all: $(OUT)/axwin.sys

$(OUT)/miniport.o: miniport.c
	@mkdir -p $(OUT)
	$(KCC) $(KCFLAGS) -I$(TOPDIR)/lkpi/include -I. -MMD -MP -c -o $@ $<

$(OUT)/wlan.o: wlan.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -I. -DKBUILD_MODNAME='"axw"' -DLKPI_MODULE_LEVEL=o -MMD -MP -c -o $@ $<

$(OUT)/iwlwifi-intx.o: $(TOPDIR)/lkpi/glue/iwlwifi-intx.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -I$(TOPDIR)/upstream/iwlwifi -DKBUILD_MODNAME='"iwlwifi"' -MMD -MP -c -o $@ $<

OBJS := $(OUT)/miniport.o $(OUT)/iwlwifi-intx.o $(OUT)/wlan.o

libs:
	$(MAKE) -C $(TOPDIR)/build/iwlwifi
	$(MAKE) -C $(TOPDIR)/build/wireless
	$(MAKE) -C $(TOPDIR)/build/lkpi

$(OUT)/axwin.sys: $(OBJS) libs
	$(KCC) $(KCFLAGS) $(KLDFLAGS) -o $@ $(OBJS) \
		-Wl,--whole-archive $(STACK) -Wl,--no-whole-archive \
		-Wl,--start-group $(LIBS) -Wl,--end-group \
		-Wl,-Map,$(OUT)/axwin.map -lndis $(KLIBS)
	$(PECHECK) --target $(WINVER) --fix-checksum $@

-include $(wildcard $(OUT)/*.d)

clean:
	rm -rf $(OUT)

.PHONY: all clean libs
