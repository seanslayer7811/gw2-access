"""Direct call targets shared by the functions of two source files (both reference the file path).
Usage: python commoncalls.py <path substring A> <path substring B>"""
import sys, os, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gwdis_lib as G

pe = G.pe


def funcs_of(sub):
    out = set()
    for m in re.finditer(rb"[A-Za-z]:\\Perforce\\[\x20-\x7e]+?\.(?:cpp|h)", pe.data):
        if sub.encode() not in m.group():
            continue
        for a, imm in pe.xrefs(pe.va(m.start())):
            f = G.func_of(a)
            if f:
                out.add(f)
    return out


def calls(fs):
    c = collections.Counter()
    for f in fs:
        for ad, mn, op, note in G.instructions(f[0], f[1]):
            if mn == "call" and op.startswith("0x"):
                c[int(op, 16)] += 1
    return c


a, b = calls(funcs_of(sys.argv[1])), calls(funcs_of(sys.argv[2]))
common = [(t, a[t], b[t]) for t in a if t in b]
common.sort(key=lambda x: -(x[1] + x[2]))
for t, x, y in common[:60]:
    print(f"{t:#x}  {x:3} {y:3}{G.note_for(t)}")
