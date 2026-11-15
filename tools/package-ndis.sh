#!/bin/sh
# Build the XP driver package: axwin.sys, INF, README, regulatory.db and
# the firmware of every supported card, picked from a linux-firmware tree.
#
# usage: tools/package-ndis.sh <linux-firmware iwlwifi dir> <fw version> <out.zip>
#   e.g. tools/package-ndis.sh .../usr/lib/firmware/intel/iwlwifi 20261110 axwin-ndis-xp-x86.zip
set -e
top=$(cd "$(dirname "$0")/.." && pwd)
fwsrc=$1 fwver=$2 zip=$(realpath -m "$3")
stage=$(mktemp -d)
pkg=$stage/axwin
mkdir -p "$pkg"

python3 "$top/tools/select-firmware.py" "$fwsrc" "$pkg"
cp "$top/out/ndis/axwin.sys" "$top/kernel/ndis/axwin.inf" "$pkg/"
cp "$top/lkpi/test/fw/regulatory.db" "$pkg/"
cp "$top/kernel/ndis/LICENCE.iwlwifi_firmware" "$pkg/"
hash=$(git -C "$top" rev-parse --short HEAD)
sed "s/@HASH@/$hash/; s/@FWVER@/$fwver/" "$top/kernel/ndis/README.txt.in" > "$pkg/README.txt"

# every file the INF installs must be in the package, and nothing unused
inf_files=$(sed -n '/^\[SourceDisksFiles\]/,/^\[/p' "$pkg/axwin.inf" | sed -n 's/^\([^;[ ][^ =]*\) *= *1.*/\1/p' | sort)
for f in $inf_files; do
	[ -f "$pkg/$f" ] || { echo "missing: $f"; exit 1; }
done
for f in $(cd "$pkg" && ls iwlwifi-*); do
	echo "$inf_files" | grep -qx "$f" || { echo "not in the INF: $f"; exit 1; }
done

for f in README.txt axwin.inf LICENCE.iwlwifi_firmware; do	# CRLF for Notepad
	sed -i 's/\r$//; s/$/\r/' "$pkg/$f"
done
rm -f "$zip"
(cd "$stage" && zip -qr9 "$zip" axwin)
rm -rf "$stage"
echo "$zip: $(stat -c %s "$zip") bytes, build $hash"
