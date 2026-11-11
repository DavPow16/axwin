# Object lists shared by the driver build and the host tests.
# net/wireless without wext, debugfs, OF and tracing
CFG80211_OBJS := core sysfs radiotap util reg scan nl80211 mlme ibss sme \
                 chan ethtool mesh ap ocb michael-mic pmsr
# net/mac80211 without LEDs, debugfs, mesh, PM, tracing
MAC80211_OBJS := main status driver-ops sta_info wep aead_api wpa scan \
                 offchannel ht agg-tx agg-rx vht he s1g ibss iface link rate \
                 tkip aes_cmac aes_gmac fils_aead cfg ethtool rx spectmgmt tx \
                 key util parse wme chan ap mlme tdls ocb airtime eht uhr nan \
                 wbrf rc80211_minstrel_ht
# iwlwifi/mvm without debugfs, LEDs, D3 and MEI
MVM_OBJS := fw mac80211 nvm ops phy-ctxt mac-ctxt utils rx rxmq tx binding \
            quota sta sf scan time-event rs rs-fw power coex tt offloading \
            tdls ftm-responder ftm-initiator rfi mld-key mld-mac link \
            mld-sta mld-mac80211 ptp time-sync
LIB_OBJS := nlattr rhashtable rbtree crypto/aes crypto/gf128hash crypto/arc4 \
            crypto/utils crypto/memneq

