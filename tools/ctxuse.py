"""For source files matching a substring, shows which context-collection offsets their functions read
(call to the ContextCollection getter 0x1409b2690, then the next instruction).
Usage: python ctxuse.py <path substring> [<path substring> ...]"""
import sys, os, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gwdis_lib as G

pe = G.pe
GETTER = "0x1409b2690"
for sub in sys.argv[1:]:
    seen = set()
    offs = {}
    for m in re.finditer(rb"[A-Za-z]:\\Perforce\\[\x20-\x7e]+?\.(?:cpp|h)", pe.data):
        if sub.encode() not in m.group():
            continue
        for a, imm in pe.xrefs(pe.va(m.start())):
            f = G.func_of(a)
            if not f or f in seen:
                continue
            seen.add(f)
            ins = list(G.instructions(f[0], f[1]))
            for i, (ad, mn, op, note) in enumerate(ins):
                if mn == "call" and op == GETTER and i + 1 < len(ins):
                    mm = re.search(r"\[rax \+ (0x[0-9a-f]+)\]", ins[i + 1][2])
                    if mm:
                        offs.setdefault(mm.group(1), []).append(hex(f[0]))
    print(sub, {k: v[:3] for k, v in offs.items()})
