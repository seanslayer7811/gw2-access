"""Dumps the PF (pack file) struct definitions the game carries in Gw2-64.exe.
A struct is a table of 32-byte field entries { u16 type; u16 count; u32 pad; char* name;
entry* subtype; u64 size }, ended by an entry of type 0 whose name is the struct's own and whose
size is the struct's size.
Usage: python pfstructs.py <exe> <struct name regex>"""
import re, struct, sys

path, pattern = sys.argv[1], sys.argv[2]
data = open(path, "rb").read()
pe = struct.unpack_from("<I", data, 0x3C)[0]
nsec = struct.unpack_from("<H", data, pe + 6)[0]
optsz = struct.unpack_from("<H", data, pe + 20)[0]
base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
secs = []
for i in range(nsec):
    o = pe + 24 + optsz + i * 40
    vsz, va, rsz, raw = struct.unpack_from("<IIII", data, o + 8)
    secs.append((va, vsz, raw, rsz))


def off(va):
    r = va - base
    for v, vs, raw, rs in secs:
        if v <= r < v + rs:
            return raw + r - v
    return None


def va_of(o):
    for v, vs, raw, rs in secs:
        if raw <= o < raw + rs:
            return base + v + o - raw
    return None


def cstr(va):
    o = off(va) if va else None
    if o is None:
        return "?"
    e = data.find(b"\0", o, o + 200)
    return data[o:e].decode("latin-1")


def entry(o):
    t, cnt = struct.unpack_from("<HH", data, o)
    name, sub, size = struct.unpack_from("<QQQ", data, o + 8)
    return t, cnt, name, sub, size


def table_start(end_o):
    s = end_o
    while True:
        t, cnt, name, sub, size = entry(s - 32)
        if t == 0 or t > 0x40 or off(name) is None:
            return s
        s -= 32


def dump(start_va, indent=0, seen=None):
    seen = seen if seen is not None else set()
    o = off(start_va)
    if o is None:
        return
    if start_va in seen:
        e = o
        while entry(e)[0] != 0:
            e += 32
        print(" " * indent + f"(see {cstr(entry(e)[2])})")
        return
    seen.add(start_va)
    e = o
    while True:
        t, cnt, name, sub, size = entry(e)
        if t == 0:
            print(" " * indent + f"= {cstr(name)} size {size:#x}")
            return
        print(" " * indent + f"type {t:#x} x{cnt} {cstr(name)}" + (f" size {size:#x}" if size else ""))
        if sub:
            dump(sub, indent + 4, seen)
        e += 32


rd = [s for s in secs]
for m in re.finditer(rb"(?<=\0)[A-Za-z0-9_]{4,}(?=\0)", data):
    nm = m.group().decode()
    if not re.fullmatch(pattern, nm):
        continue
    sva = va_of(m.start())
    for x in re.finditer(re.escape(struct.pack("<Q", sva)), data):
        e = x.start() - 8
        if e % 8 or entry(e)[0] != 0:
            continue
        s = table_start(e)
        print(f"== {nm} (table at {va_of(s):#x})")
        dump(va_of(s))
