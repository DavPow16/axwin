#!/bin/sh
# Copy the pinned Linux wireless sources into upstream/ unchanged.
#   scripts/import-upstream.sh /path/to/linux
# Upstream files are never edited in place; Windows-specific behaviour
# lives in lkpi/ (the Linux API shim) instead.
set -eu
SRC=${1:?usage: $0 /path/to/linux-tree}
TOP=$(cd "$(dirname "$0")/.." && pwd)
DST=$TOP/upstream

rm -rf "$DST/iwlwifi" "$DST/include" "$DST/net" "$DST/lib" "$DST/hwsim"
rm -rf "$DST/include"
mkdir -p "$DST/include/linux" "$DST/include/net" "$DST/include/uapi/linux" \
         "$DST/include/vdso"

cp -r "$SRC/drivers/net/wireless/intel/iwlwifi" "$DST/iwlwifi"
# CSME link (MEI) is Linux-only; keep just its header, which has
# no-op stubs when CONFIG_IWLMEI is off.
find "$DST/iwlwifi/mei" -type f ! -name iwl-mei.h -delete

# The 802.11 stack: cfg80211 and mac80211 (tests and certs left out).
mkdir -p "$DST/net"
cp -r "$SRC/net/wireless" "$SRC/net/mac80211" "$DST/net/"
rm -rf "$DST/net/wireless/tests" "$DST/net/wireless/certs" "$DST/net/mac80211/tests"

# mac80211_hwsim: software radios for host tests of the whole stack.
mkdir -p "$DST/hwsim"
cp "$SRC"/drivers/net/wireless/virtual/mac80211_hwsim* "$DST/hwsim/"

# Library code the stack needs, compiled as-is.
mkdir -p "$DST/lib"
for f in nlattr rhashtable rbtree; do
	cp "$SRC/lib/$f.c" "$DST/lib/"
done
# Crypto library (generic C paths only; no *_ARCH config is set).
mkdir -p "$DST/lib/crypto" "$DST/include/crypto"
for f in aes.c fips-aes.h gf128hash.c arc4.c utils.c memneq.c; do
	cp "$SRC/lib/crypto/$f" "$DST/lib/crypto/"
done
for h in aes aes-cbc-macs aes-cbc aes-ccm aes-ctr aes-ecb aes-gcm aes-xts \
         gf128hash gf128mul b128ops ghash gcm utils arc4; do
	cp "$SRC/include/crypto/$h.h" "$DST/include/crypto/"
done

# Pure 802.11 definitions, used as-is.
cp "$SRC"/include/linux/ieee80211*.h            "$DST/include/linux/"
cp "$SRC/include/net/cfg80211.h"                "$DST/include/net/"
cp "$SRC/include/net/mac80211.h"                "$DST/include/net/"
cp "$SRC/include/net/regulatory.h"              "$DST/include/net/"
cp "$SRC/include/net/ieee80211_radiotap.h"      "$DST/include/net/"
for h in codel codel_impl fq fq_impl genetlink netlink; do   # queueing, netlink
	cp "$SRC/include/net/$h.h" "$DST/include/net/"
done
cp "$SRC/include/uapi/linux/nl80211.h"          "$DST/include/uapi/linux/"
cp "$SRC/include/uapi/linux/nl80211-vnd-intel.h" "$DST/include/uapi/linux/"

# Generic kernel headers that are pure macros/inlines with no OS coupling.
# Anything that touches scheduling, memory, I/O or locking is written
# from scratch in lkpi/include instead (and takes priority there).
for h in align args array_size average bitfield bitfield-fix-width bitmap \
         bitmap-str bits bsearch build_bug circ_buf cleanup \
         compiler_attributes const container_of crc32 err etherdevice find \
         hex if_ether kstrtox limits list log2 math minmax overflow poison \
         sizes sort sprintf stdarg stringify typecheck units util_macros \
         uuid wordpart errno pci_ids string_choices nospec ctype llist \
         list_nulls jhash kref rhashtable rhashtable-types rbtree \
         rbtree_types rbtree_augmented netlink; do
	cp "$SRC/include/linux/$h.h" "$DST/include/linux/"
done
for h in const bits limits if_ether kernel sysinfo pci_regs rfkill \
         netlink genetlink if_arp socket; do
	cp "$SRC/include/uapi/linux/$h.h" "$DST/include/uapi/linux/"
done
for h in align bits const limits unaligned; do
	cp "$SRC/include/vdso/$h.h" "$DST/include/vdso/"
done
mkdir -p "$DST/include/uapi/asm-generic"
for h in errno-base errno; do
	cp "$SRC/include/uapi/asm-generic/$h.h" "$DST/include/uapi/asm-generic/"
done

ver=$(awk '/^VERSION/{v=$3}/^PATCHLEVEL/{p=$3}/^SUBLEVEL/{s=$3}/^EXTRAVERSION/{e=$3}END{print v"."p"."s e}' "$SRC/Makefile")
rev=$(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo unknown)
printf 'linux %s\ncommit %s\n' "$ver" "$rev" > "$DST/VERSION"
echo "imported linux $ver ($rev)"
