#!/usr/bin/env python3
"""
Pick the firmware files this driver can load from a linux-firmware tree and
copy them (decompressed) to an output directory.

iwlwifi asks for "<prefix>-<API>.ucode" from the highest API it supports
down to the lowest, so for every prefix the newest file inside that range
is enough. Ranges below are this tree's (upstream/iwlwifi/cfg/*.c, with
iwl-drv.c's intersection of MAC and RF ranges); only families of the MVM
op mode, the one the driver includes (DVM's 1000-6000 series and the
MLD-only BZ/SC/DR chips would not run).

usage: select-firmware.py <linux-firmware dir> <out dir>
"""
import os, re, shutil, subprocess, sys

RANGES = [  # (prefix regex, api min, api max)
    (r'7260|3160|7265', 17, 17),              # cfg/7000.c
    (r'7265D|3168', 22, 29),
    (r'8000C|8265', 22, 36),                  # cfg/8000.c
    (r'9000-pu-b0-jf-b0|9260-th-b0-jf-b0', 30, 46),   # cfg/9000.c
    (r'cc-a0|Qu[Z]?-[abc]0-(hr|jf)-b0', 77, 77),       # cfg/22000.c, rf-jf.c
    (r'so-a0-jf-b0', 77, 77),                 # AX210 MAC + JF: the RF's range
    (r'(so|ty|ma)-[ab]0-(gf|gf4|hr)-[ab]0', 89, 89),   # cfg/ax210.c
]

def main(src, out):
    files = {}
    for root, _, names in os.walk(src):
        for n in names:
            m = re.match(r'iwlwifi-(.+?)(?:-(\d+)\.ucode|\.(pnvm))(\.zst|\.xz)?$', n)
            if m and not os.path.islink(os.path.join(root, n)):
                files.setdefault(m.group(1), []).append((m.group(2), m.group(3), os.path.join(root, n)))
    os.makedirs(out, exist_ok=True)
    picked = []
    for prefix, entries in sorted(files.items()):
        rng = next(((lo, hi) for rx, lo, hi in RANGES if re.fullmatch(rx, prefix)), None)
        if not rng:
            continue
        ucodes = [(int(a), p) for a, _, p in entries if a and rng[0] <= int(a) <= rng[1]]
        if not ucodes:
            print(f'  {prefix}: nothing in API {rng[0]}-{rng[1]} (have {sorted(int(a) for a,_,_ in entries if a)})')
            continue
        api, path = max(ucodes)
        picked.append((f'iwlwifi-{prefix}-{api}.ucode', path))
        picked += [(f'iwlwifi-{prefix}.pnvm', p) for a, pn, p in entries if pn]
    for name, path in picked:
        dst = os.path.join(out, name)
        if path.endswith('.zst'):
            subprocess.run(['zstd', '-qdf', path, '-o', dst], check=True)
        elif path.endswith('.xz'):
            subprocess.run(f'xz -dc "{path}" > "{dst}"', shell=True, check=True)
        else:
            shutil.copyfile(path, dst)
        print(f'  {name:40s} {os.path.getsize(dst):9d}')
    print(f'{len(picked)} files, {sum(os.path.getsize(os.path.join(out, n)) for n, _ in picked)} bytes')

if __name__ == '__main__':
    main(*sys.argv[1:3])
