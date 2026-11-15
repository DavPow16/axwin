#!/usr/bin/env python3
"""
Make preprocessed Linux code LP64 for 64-bit Windows (LLP64).

Linux code assumes long is as wide as a pointer: it casts pointers to
unsigned long, builds masks with 1UL << n, and calls __builtin_ctzl on
unsigned long words. With mingw-w64 for x86-64, long stays 32 bits.
Run on the preprocessed translation unit (gcc -E) of Linux-side code
only, this widens:

  - the type keyword long, where it is not already part of long long or
    long double, to long long
  - integer constants with an L/l suffix (1UL, 0x10L, 5lu) to LL
  - __builtin_{clz,ctz,ffs,popcount,parity,clrsb}l and __builtin_labs to
    their long long forms

so the whole Linux side sees a 64-bit long, consistently. Strings,
character constants and line markers are left alone. Interfaces shared
with Windows-side code (lkpi/os.h, kernel/ndis/axw.h) must not use long.

usage: lp64.py in.i out.i
"""
import re
import sys

TOKEN = re.compile(r'''
    (?P<ws>[ \t\r\f\v]+|\n)
  | (?P<marker>^\#[^\n]*)                       # line markers / pragmas
  | (?P<str>(?:u8|[uUL])?"(?:\\.|[^"\\\n])*")
  | (?P<chr>(?:[uUL])?'(?:\\.|[^'\\\n])*')
  | (?P<num>\.?[0-9](?:[eEpP][+-]|[0-9A-Za-z_.])*)
  | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<other>.)
''', re.X | re.M | re.S)

BUILTINS = {f'__builtin_{b}l': f'__builtin_{b}ll'
            for b in ('clz', 'ctz', 'ffs', 'popcount', 'parity', 'clrsb')}
BUILTINS['__builtin_labs'] = '__builtin_llabs'

INT_SUFFIX = re.compile(r'^(0[xX][0-9A-Fa-f\']+|0[bB][01\']+|[0-9][0-9\']*)([uUlL]+)$')


def widen_number(tok):
    m = INT_SUFFIX.match(tok)
    if not m:
        return tok                      # float (1.0L stays long double) or no suffix
    digits, suf = m.groups()
    if 'll' in suf.lower():
        return tok
    return digits + re.sub('[lL]', 'LL', suf)


def dedupe_generic(toks):
    """_Generic lists name long and long long separately; once widened they
    are the same type twice, an error. Keep the first association."""
    out, i = [], 0
    while i < len(toks):
        kind, tok = toks[i]
        out.append(toks[i])
        i += 1
        if not (kind == 'id' and tok == '_Generic'):
            continue
        while i < len(toks) and toks[i][0] in ('ws', 'marker'):
            out.append(toks[i])
            i += 1
        if i >= len(toks) or toks[i][1] != '(':
            continue
        # split the parenthesised list at top-level commas
        depth, j, segs, cur = 0, i, [], []
        while j < len(toks):
            t = toks[j][1]
            if t in '([{':
                depth += 1
            elif t in ')]}':
                depth -= 1
            if depth == 0:
                cur.append(toks[j])
                break
            if depth == 1 and t == ',' :
                segs.append(cur)
                cur = []
            else:
                cur.append(toks[j])
            j += 1
        segs.append(cur)        # last one ends with ')'
        seen, keep = set(), [segs[0]]
        for seg in segs[1:]:
            sig = [t for k, t in seg if k not in ('ws', 'marker')]
            key = ' '.join(sig[:sig.index(':')]) if ':' in sig else None
            if key is not None and key in seen:
                if seg is segs[-1]:      # keep the closing parenthesis
                    keep.append([(k, t) for k, t in seg if t == ')'][-1:])
                continue
            seen.add(key)
            keep.append(seg)
        for n, seg in enumerate(keep):
            if n and seg and seg != keep[-1][-1:]:
                out.append(('other', ','))
            out.extend(seg)
        i = j + 1
    return out


def main(src, dst):
    text = open(src, encoding='latin-1').read()
    toks = [(m.lastgroup, m.group()) for m in TOKEN.finditer(text)]
    sig = [i for i, (k, _) in enumerate(toks) if k not in ('ws', 'marker')]
    pos = {i: n for n, i in enumerate(sig)}
    out = []
    for i, (kind, tok) in enumerate(toks):
        if kind == 'id':
            if tok == 'long':
                n = pos[i]
                prev = toks[sig[n - 1]][1] if n > 0 else ''
                nxt = toks[sig[n + 1]][1] if n + 1 < len(sig) else ''
                if prev != 'long' and nxt not in ('long', 'double'):
                    out += [('id', 'long'), ('ws', ' '), ('id', 'long')]
                    continue
            else:
                tok = BUILTINS.get(tok, tok)
        elif kind == 'num':
            tok = widen_number(tok)
        out.append((kind, tok))
    out = dedupe_generic(out)
    open(dst, 'w', encoding='latin-1').write(''.join(t for _, t in out))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
