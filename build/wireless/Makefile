# cfg80211 + mac80211 + iwlmvm + library code, from upstream/ unchanged.
include ../kdriver.mk
include ../lkpi.mk

UP  := $(TOPDIR)/upstream
OUT := $(BUILDDIR)/wireless

include $(TOPDIR)/build/wireless/objs.mk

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
	$(call lkpi_cc,-I$(UP)/net/wireless -DKBUILD_MODNAME='"cfg80211"' -DLKPI_MODULE_LEVEL=e)

$(OUT)/mac80211/%.o: $(UP)/net/mac80211/%.c
	@mkdir -p $(dir $@)
	$(call lkpi_cc,-I$(UP)/net/mac80211 -DKBUILD_MODNAME='"mac80211"' -DLKPI_MODULE_LEVEL=f)

$(OUT)/mvm/%.o: $(UP)/iwlwifi/mvm/%.c
	@mkdir -p $(dir $@)
	$(call lkpi_cc,-I$(UP)/iwlwifi -DKBUILD_MODNAME='"iwlmvm"' -DLKPI_MODULE_LEVEL=n)

$(OUT)/lib/%.o: $(UP)/lib/%.c
	@mkdir -p $(dir $@)
	$(call lkpi_cc,-DKBUILD_MODNAME='"lib"' -DLKPI_MODULE_LEVEL=d)

-include $(shell find $(OUT) -name "*.d" 2>/dev/null)

clean:
	rm -rf $(OUT)

.PHONY: all clean
