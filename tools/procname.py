"""Names interface class handlers by the source files their code refers to.

Builds (once, cached in research/leaindex.npz) an index of every `lea reg, [rip+x]` in .text,
then for a handler offset reports the Perforce source paths referenced by:
  1. the handler function itself,
  2. functions that take the handler's address (its creators),
  3. functions those call directly (one level), when 1 and 2 found nothing.

Usage: python procname.py <exe> <hex rva> [<hex rva> ...]
       python procname.py <exe> --file research/procs.txt   (one hex rva per line)"""
import os, re, sys, bisect
import numpy as np
from pe import PE

exe = sys.argv[1]
pe = PE(exe)
name, tva, tvsz, traw, trsz = pe.sec(".text")
here = os.path.dirname(os.path.abspath(__file__))
cache = os.path.join(here, "..", "research", "leaindex.npz")

text = np.frombuffer(pe.data[traw:traw + trsz], dtype=np.uint8)


def build_index():
    n = len(text) - 7
    rex = text[:n]
    op = text[1:n + 1]
    modrm = text[2:n + 2]
    # lea r64, [rip+disp32]: REX.W (48/4C) 8D modrm(00 reg 101)
    m = ((rex == 0x48) | (rex == 0x4C)) & (op == 0x8D) & ((modrm & 0xC7) == 0x05)
    pos = np.nonzero(m)[0].astype(np.int64)
    d = (text[pos + 3].astype(np.int64) | (text[pos + 4].astype(np.int64) << 8) |
         (text[pos + 5].astype(np.int64) << 16) | (text[pos + 6].astype(np.int64) << 24))
    d = np.where(d >= 2**31, d - 2**32, d)
    src = pos + tva          # rva of instruction
    dst = src + 7 + d        # rva of target
    # direct calls: E8 rel32
    cm = np.nonzero(text[:len(text) - 5] == 0xE8)[0].astype(np.int64)
    r = (text[cm + 1].astype(np.int64) | (text[cm + 2].astype(np.int64) << 8) |
         (text[cm + 3].astype(np.int64) << 16) | (text[cm + 4].astype(np.int64) << 24))
    r = np.where(r >= 2**31, r - 2**32, r)
    csrc = cm + tva
    cdst = csrc + 5 + r
    keep = (cdst >= tva) & (cdst < tva + tvsz)
    np.savez_compressed(cache, src=src, dst=dst, csrc=csrc[keep], cdst=cdst[keep])


if not os.path.exists(cache):
    os.makedirs(os.path.dirname(cache), exist_ok=True)
    build_index()
ix = np.load(cache)
src, dst, csrc, cdst = ix["src"], ix["dst"], ix["csrc"], ix["cdst"]
order = np.argsort(src)
src_sorted, dst_by_src = src[order], dst[order]
corder = np.argsort(csrc)
csrc_sorted, cdst_by_src = csrc[corder], cdst[corder]

pd = pe.dirs[3]
po = pe.off(pd[0])
funcs = np.frombuffer(pe.data[po:po + pd[1] - pd[1] % 12], dtype=np.uint32).reshape(-1, 3)
funcs = funcs[np.argsort(funcs[:, 0])]
starts = funcs[:, 0]


def func_range(rva):
    i = bisect.bisect_right(starts, rva) - 1
    if i < 0:
        return None
    b, e, _ = funcs[i]
    return (int(b), int(e)) if b <= rva < e else None


path_re = re.compile(rb"Perforce\\[^\\]+\\[^\\]+\\v2\\Code\\([\x20-\x7e]+?\.(?:cpp|h))")


def string_at(rva):
    try:
        o = pe.off(rva)
    except ValueError:
        return None
    chunk = pe.data[o:o + 200]
    m = re.match(rb"[\x20-\x7e]{4,}", chunk)
    return m.group().decode() if m else None


def strings_in(b, e):
    lo, hi = np.searchsorted(src_sorted, b), np.searchsorted(src_sorted, e)
    out = []
    for t in dst_by_src[lo:hi]:
        s = string_at(int(t))
        if s:
            out.append(s)
    return out


def calls_in(b, e):
    lo, hi = np.searchsorted(csrc_sorted, b), np.searchsorted(csrc_sorted, e)
    return [int(t) for t in cdst_by_src[lo:hi]]


def paths(strs):
    out = []
    for s in strs:
        m = path_re.search(s.encode())
        if m:
            p = m.group(1).decode().split("\\")
            out.append("\\".join(p[-2:]))
    return out


def describe(rva):
    found = []
    f = func_range(rva)
    if f:
        found += paths(strings_in(*f))
    creators = [int(s) for s in src[dst == rva]]
    for c in creators:
        fr = func_range(c)
        if fr:
            found += paths(strings_in(*fr))
    if not found:
        for c in creators[:6]:
            fr = func_range(c)
            if not fr:
                continue
            for t in calls_in(*fr)[:40]:
                ft = func_range(t)
                if ft:
                    found += paths(strings_in(*ft))
    uniq = []
    for p in found:
        if p not in uniq:
            uniq.append(p)
    return uniq, len(creators)


args = sys.argv[2:]
if args and args[0] == "--file":
    args = [l.strip() for l in open(args[1]) if l.strip()]
for a in args:
    rva = int(a.lstrip("+"), 16)
    u, nc = describe(rva)
    print(f"+{rva:x}  creators {nc}  " + (", ".join(u[:4]) if u else "?"))
