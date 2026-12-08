"""Maps the context collection: finds every small getter `call ContextCollection; mov rax,[rax+X]; ret`
and names each X by the source folders of the functions that call the getter.
Usage: python ctxmap.py [filter substring]"""
import sys, os, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import gwdis_lib as G

pe = G.pe
GETTER = 0x1409b2690
name, va, vsz, raw, rsz = pe.sec(".text")
text = pe.data[raw:raw + rsz]
arr = np.frombuffer(text, dtype=np.uint8)
n = len(arr) - 5
rel = (arr[1:n + 1].astype(np.int64) | (arr[2:n + 2].astype(np.int64) << 8) |
       (arr[3:n + 3].astype(np.int64) << 16) | (arr[4:n + 4].astype(np.int64) << 24))
rel = np.where(rel >= 2**31, rel - 2**32, rel)
pos = np.arange(n, dtype=np.int64)
calls = np.nonzero((arr[:n] == 0xE8) & (pe.base + va + pos + 5 + rel == GETTER))[0]

getters = {}
for p in calls:
    p = int(p)
    tail = text[p + 5:p + 5 + 16]
    m = re.match(rb"\x48\x8b\x80(....)\x48\x83\xc4\x28\xc3", tail, re.S)
    if m and text[p - 4:p] == b"\x48\x83\xec\x28":
        off = int.from_bytes(m.group(1), "little")
        getters[pe.base + va + p - 4] = off

path_re = re.compile(rb"Code\\Gw2\\(?:Game|Engine|Services)\\([^\\]+)")


def folders_of(fn):
    f = G.func_of(fn)
    out = []
    if not f:
        return out
    for ad, mn, op, note in G.instructions(f[0], f[1]):
        mm = re.search(r'"(.*Perforce.*)"', note)
        if mm:
            m2 = path_re.search(mm.group(1).encode())
            if m2:
                out.append(m2.group(1).decode())
    return out


flt = sys.argv[1] if len(sys.argv) > 1 else ""
for g, off in sorted(getters.items(), key=lambda kv: kv[1]):
    # callers of the getter
    hits = np.nonzero((arr[:n] == 0xE8) & (pe.base + va + pos + 5 + rel == g))[0]
    c = collections.Counter()
    for h in hits[:60]:
        for fo in folders_of(pe.base + va + int(h)):
            c[fo] += 1
    desc = ", ".join(f"{k}({v})" for k, v in c.most_common(4))
    if flt.lower() in desc.lower():
        print(f"+{off:#05x}  getter {g:#x}  callers {len(hits):4}  {desc}")
