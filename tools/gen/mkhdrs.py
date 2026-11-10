#!/usr/bin/env python3
"""Write small shim headers from a here-doc style spec on stdin.
Format: lines '=== path' start a file; following lines are its body.
Each body is wrapped in an include guard derived from the path."""
import os, re, sys
root = sys.argv[1]
cur, buf, files = None, [], []
for line in sys.stdin.read().split('\n'):
    if line.startswith('=== '):
        if cur: files.append((cur, buf))
        cur, buf = line[4:].strip(), []
    else:
        buf.append(line)
if cur: files.append((cur, buf))
for path, body in files:
    g = 'LKPI_' + re.sub(r'\W', '_', path).upper()
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    text = '\n'.join(body).strip('\n')
    with open(full, 'w') as f:
        f.write(f'/* SPDX-License-Identifier: GPL-2.0-only */\n#ifndef {g}\n#define {g}\n\n{text}\n\n#endif\n')
    print(path)
