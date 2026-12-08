"""Functions that belong to a source file (they reference its path string), optionally only those
calling a given function. Prints the instructions just before each such call.
Usage: python filefuncs.py <exe> <path substring> [<hex call target>] [context lines]"""
import re, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE
import gwdis_lib as G

exe, sub = sys.argv[1], sys.argv[2].encode()
target = int(sys.argv[3], 16) if len(sys.argv) > 3 else None
ctx = int(sys.argv[4]) if len(sys.argv) > 4 else 12
pe = G.pe
seen = set()
for m in re.finditer(rb"[A-Za-z]:\\Perforce\\[\x20-\x7e]+?\.(?:cpp|h)", pe.data):
    if sub not in m.group():
        continue
    va = pe.va(m.start())
    for a, imm in pe.xrefs(va):
        f = G.func_of(a)
        if not f or f in seen:
            continue
        seen.add(f)
        ins = list(G.instructions(f[0], f[1]))
        if target is None:
            print(f"fn {f[0]:#x}-{f[1]:#x}")
            continue
        for i, (addr, mn, op, note) in enumerate(ins):
            if mn == "call" and op.startswith("0x") and int(op, 16) == target:
                print(f"== fn {f[0]:#x} call at {addr:#x}")
                for addr2, mn2, op2, note2 in ins[max(0, i - ctx):i + 1]:
                    print(f"   {addr2:#x}: {mn2:6} {op2}{note2}")
