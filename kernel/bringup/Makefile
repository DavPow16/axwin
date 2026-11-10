# axbringup.sys: WDM bring-up driver = iwlwifi + lkpi + alive test op mode.
include ../../build/kdriver.mk
include ../../build/lkpi.mk

OUT   := $(TOPDIR)/out/bringup
LIBS  := $(TOPDIR)/out/iwlwifi/libiwlwifi.a $(TOPDIR)/out/lkpi/liblkpi.a \
         $(TOPDIR)/out/lkpi/liblkpi_os.a

all: $(OUT)/axbringup.sys

$(OUT)/bringup.o: bringup.c
	@mkdir -p $(OUT)
	$(KCC) $(KCFLAGS) -I$(TOPDIR)/lkpi/include -MMD -MP -c -o $@ $<

$(OUT)/alive.o: alive.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -I$(TOPDIR)/upstream/iwlwifi -DKBUILD_MODNAME='"axalive"' -MMD -MP -c -o $@ $<

libs:
	$(MAKE) -C $(TOPDIR)/build/iwlwifi
	$(MAKE) -C $(TOPDIR)/build/lkpi

$(OUT)/iwlwifi-intx.o: $(TOPDIR)/lkpi/glue/iwlwifi-intx.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -I$(TOPDIR)/upstream/iwlwifi -DKBUILD_MODNAME='"iwlwifi"' -MMD -MP -c -o $@ $<

# the two cfg80211 helpers iwlwifi calls, for a build without cfg80211
$(OUT)/cfg80211-early.o: cfg80211-early.c
	@mkdir -p $(OUT)
	$(KCC) $(LKPI_CFLAGS) -DKBUILD_MODNAME='"cfg80211"' -MMD -MP -c -o $@ $<

GLUE := $(OUT)/iwlwifi-intx.o $(OUT)/cfg80211-early.o

$(OUT)/axbringup.sys: $(OUT)/bringup.o $(OUT)/alive.o $(GLUE) libs
	$(KCC) $(KCFLAGS) $(KLDFLAGS) -o $@ $(OUT)/bringup.o $(OUT)/alive.o $(GLUE) \
		-Wl,--start-group $(LIBS) -Wl,--end-group \
		-Wl,-Map,$(OUT)/axbringup.map $(KLIBS)
	$(PECHECK) --target $(WINVER) --fix-checksum $@

-include $(wildcard $(OUT)/*.d)

clean:
	rm -rf $(OUT)

.PHONY: all clean libs
