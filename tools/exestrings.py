"""Lists PE sections and ASCII/UTF-16 strings in Gw2-64.exe that match a regex.
Usage: python exestrings.py <exe> <regex> [max]"""
import re, struct, sys

path, pattern = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 200
data = open(path, "rb").read()

pe = struct.unpack_from("<I", data, 0x3C)[0]
nsec = struct.unpack_from("<H", data, pe + 6)[0]
optsz = struct.unpack_from("<H", data, pe + 20)[0]
base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
secs = []
for i in range(nsec):
    o = pe + 24 + optsz + i * 40
    name = data[o:o + 8].rstrip(b"\0").decode()
    vsz, va, rsz, raw = struct.unpack_from("<IIII", data, o + 8)
    secs.append((name, va, vsz, raw, rsz))
print(f"image base {base:#x}")
for s in secs:
    print(f"  {s[0]:8} va {s[1]:#010x} vsize {s[2]:#x} raw {s[3]:#x} rsize {s[4]:#x}")


def va_of(off):
    for name, va, vsz, raw, rsz in secs:
        if raw <= off < raw + rsz:
            return base + va + off - raw
    return 0


rx = re.compile(pattern.encode(), re.I)
n = 0
for m in re.finditer(rb"[\x20-\x7e]{5,}", data):
    if rx.search(m.group()):
        print(f"A {va_of(m.start()):#x}  {m.group().decode()}")
        n += 1
        if n >= limit:
            break
n = 0
for m in re.finditer(rb"(?:[\x20-\x7e]\x00){5,}", data):
    s = m.group().decode("utf-16-le")
    if rx.search(s.encode()):
        print(f"W {va_of(m.start()):#x}  {s}")
        n += 1
        if n >= limit:
            break
