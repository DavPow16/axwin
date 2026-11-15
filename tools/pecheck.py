#!/usr/bin/env python3
"""
pecheck.py - verify (and finalize) a kernel driver image (x86 or x64) for
an old Windows target.

  pecheck.py [--target 0x501] [--fix-checksum] driver.sys

Checks:
  * i386 or AMD64 machine, NATIVE subsystem, no TLS, no CRT-style imports
  * OS/subsystem version fields <= target (so the loader accepts it)
  * every import comes from an allowed kernel module and is exported by
    that module on the target Windows version

Export lists come from ReactOS .spec files in tools/winapi/. ReactOS
tracks the Windows Server 2003 SP1 (NT 5.2) kernel ABI and tags newer
exports with -version=; a handful of 5.2-only exports may still slip
through untagged, so real-hardware testing on XP remains the final word.

SPDX-License-Identifier: GPL-2.0-only
"""
import argparse
import os
import re
import sys

import pefile

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC_DIR = os.path.join(HERE, "winapi")

# import DLL name (lowercase) -> spec file
MODULES = {
    "ntoskrnl.exe": "ntoskrnl.spec",
    "hal.dll": "hal.spec",
    "ndis.sys": "ndis.spec",
}

SPEC_LINE = re.compile(r"^\s*@\s+(\w+)\s+(.*)$")


def version_ok(spec, target):
    """spec is e.g. '0x600+', '0x0502', '0x400-0x502'."""
    if spec.endswith("+"):
        return target >= int(spec[:-1], 16)
    if "-" in spec:
        lo, hi = spec.split("-", 1)
        return int(lo, 16) <= target <= int(hi, 16)
    return target == int(spec, 16)


def load_exports(spec_file, target, arch):
    exports = set()
    with open(spec_file, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.split("#", 1)[0]
            m = SPEC_LINE.match(line)
            if not m:
                continue
            rest = m.group(2).split()
            flags = []
            while rest and rest[0].startswith("-"):
                flags.append(rest.pop(0))
            if not rest:
                continue
            name = rest[0].split("(", 1)[0]
            keep = True
            for fl in flags:
                key, _, val = fl.partition("=")
                if key == "-arch":
                    archs = val.split(",")
                    want = {"i386", "win32"} if arch == "x86" else {"x86_64", "amd64", "win64"}
                    if not (want & set(archs)):
                        keep = False
                elif key == "-version":
                    if not version_ok(val, target):
                        keep = False
                elif key == "-private":
                    keep = False
            if keep:
                exports.add(name)
    return exports


def checksum_fix(path):
    pe = pefile.PE(path)
    pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
    data = pe.write()
    pe.close()
    with open(path, "wb") as f:
        f.write(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--target", default="0x501",
                    help="minimum Windows version (0x501 = XP)")
    ap.add_argument("--fix-checksum", action="store_true")
    args = ap.parse_args()
    target = int(args.target, 16)

    errors = []
    pe = pefile.PE(args.image)
    fh, oh = pe.FILE_HEADER, pe.OPTIONAL_HEADER

    arch = {0x14C: "x86", 0x8664: "x64"}.get(fh.Machine)
    if not arch:
        errors.append(f"machine 0x{fh.Machine:x} is neither i386 nor AMD64")
        arch = "x86"
    if oh.Subsystem != 1:
        errors.append(f"subsystem {oh.Subsystem} is not NATIVE (1)")
    for what, maj, mn in (
        ("OS", oh.MajorOperatingSystemVersion, oh.MinorOperatingSystemVersion),
        ("subsystem", oh.MajorSubsystemVersion, oh.MinorSubsystemVersion),
    ):
        if (maj << 8 | mn) > target:
            errors.append(f"{what} version {maj}.{mn} is newer than target")
    if hasattr(pe, "DIRECTORY_ENTRY_TLS"):
        errors.append("image has a TLS directory (not allowed in drivers)")

    cache = {}
    n_imports = 0
    for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
        dll = entry.dll.decode().lower()
        if dll not in MODULES:
            errors.append(f"import from disallowed module {dll}")
            continue
        if dll not in cache:
            cache[dll] = load_exports(os.path.join(SPEC_DIR, MODULES[dll]),
                                      target, arch)
        for imp in entry.imports:
            n_imports += 1
            if imp.name is None:
                errors.append(f"{dll}: import by ordinal {imp.ordinal}")
                continue
            name = imp.name.decode()
            if name not in cache[dll]:
                errors.append(f"{dll}!{name} is not exported on "
                              f"target 0x{target:x}")
    pe.close()

    if args.fix_checksum and not errors:
        checksum_fix(args.image)

    name = os.path.basename(args.image)
    if errors:
        for e in errors:
            print(f"{name}: error: {e}", file=sys.stderr)
        return 1
    print(f"{name}: OK ({n_imports} imports, target 0x{target:x}"
          f"{', checksum set' if args.fix_checksum else ''})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
