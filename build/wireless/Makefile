# cfg80211 + mac80211 + iwlmvm + library code, from upstream/ unchanged.
include ../kdriver.mk
include ../lkpi.mk

UP  := $(TOPDIR)/upstream
OUT := $(TOPDIR)/out/wireless

# net/wireless without wext, debugfs, OF and tracing
CFG80211_OBJS := core sysfs radiotap util reg scan nl80211 mlme ibss sme \
                 chan ethtool mesh ap ocb michael-mic pmsr
# net/mac80211 without LEDs, debugfs, mesh, PM, tracing, minstrel
MAC80211_OBJS := main status driver-ops sta_info wep aead_api wpa scan \
                 offchannel ht agg-tx agg-rx vht he s1g ibss iface link rate \
                 tkip aes_cmac aes_gmac fils_aead cfg ethtool rx spectmgmt tx \
                 key util parse wme chan ap mlme tdls ocb airtime eht uhr nan \
                 wbrf
# iwlwifi/mvm without debugfs, LEDs, D3 and MEI
MVM_OBJS := fw mac80211 nvm ops phy-ctxt mac-ctxt utils rx rxmq tx binding \
            quota sta sf scan time-event rs rs-fw power coex tt offloading \
            tdls ftm-responder ftm-initiator rfi mld-key mld-mac link \
            mld-sta mld-mac80211 ptp time-sync
LIB_OBJS := nlattr rhashtable rbtree crypto/aes crypto/gf128hash crypto/arc4 \
            crypto/utils crypto/memneq

CFG80211 := $(addprefix $(OUT)/cfg80211/,$(addsuffix .o,$(CFG80211_OBJS)))
MAC80211 := $(addprefix $(OUT)/mac80211/,$(addsuffix .o,$(MAC80211_OBJS)))
MVM      := $(addprefix $(OUT)/mvm/,$(addsuffix .o,$(MVM_OBJS)))
LIB      := $(addprefix $(OUT)/lib/,$(addsuffix .o,$(LIB_OBJS)))

all: $(OUT)/libcfg80211.a $(OUT)/libmac80211.a $(OUT)/libiwlmvm.a $(OUT)/liblinuxlib.a

$(OUT)/libcfg80211.a: $(CFG80211)
$(OUT)/libmac80211.a: $(MAC80211)
$(OUT)/libiwlmvm.a: $(MVM)
$(OUT)/liblinuxlib.a: $(LIB)
$(OUT)/%.a:
	rm -f $@
	$(KAR) rcs $@ $^

$(OUT)/cfg80211/%.o: $(UP)/net/wireless/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(LKPI_CFLAGS) -I$(UP)/net/wireless -DKBUILD_MODNAME='"cfg80211"' -DLKPI_MODULE_LEVEL=e -MMD -MP -c -o $@ $<

$(OUT)/mac80211/%.o: $(UP)/net/mac80211/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(LKPI_CFLAGS) -I$(UP)/net/mac80211 -DKBUILD_MODNAME='"mac80211"' -DLKPI_MODULE_LEVEL=f -MMD -MP -c -o $@ $<

$(OUT)/mvm/%.o: $(UP)/iwlwifi/mvm/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(LKPI_CFLAGS) -I$(UP)/iwlwifi -DKBUILD_MODNAME='"iwlmvm"' -DLKPI_MODULE_LEVEL=n -MMD -MP -c -o $@ $<

$(OUT)/lib/%.o: $(UP)/lib/%.c
	@mkdir -p $(dir $@)
	$(KCC) $(LKPI_CFLAGS) -DKBUILD_MODNAME='"lib"' -DLKPI_MODULE_LEVEL=d -MMD -MP -c -o $@ $<

-include $(shell find $(OUT) -name "*.d" 2>/dev/null)

clean:
	rm -rf $(OUT)

.PHONY: all clean
