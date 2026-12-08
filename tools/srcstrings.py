"""Prints the check/assert strings stored after each source path matching a regex
(the compiler groups a file's strings together).
Usage: python srcstrings.py <exe> <path regex> [max strings per file]"""
import re, sys
from pe import PE

pe = PE(sys.argv[1])
rx = re.compile(sys.argv[2].encode(), re.I)
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 80
d = pe.data
for m in re.finditer(rb"[A-Za-z]:\\Perforce\\[\x20-\x7e]+?\.(?:cpp|h)", d):
    if not rx.search(m.group()):
        continue
    print("=====", m.group().decode().split("\\")[-1], hex(pe.va(m.start())))
    n = 0
    for s in re.finditer(rb"[\x20-\x7e]{4,}", d[m.end():m.end() + 0x1200]):
        t = s.group().decode()
        if "Perforce" in t:
            break
        print("   ", t)
        n += 1
        if n >= limit:
            break
