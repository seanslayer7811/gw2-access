"""PE helpers for Gw2-64.exe: sections, imports, va/offset mapping, rip-relative xrefs.
Usage: python pe.py imports <exe>
       python pe.py xref <exe> <hex va> [max]     code that references va (lea/mov rip-relative)
       python pe.py str <exe> <text>               va of an exact ASCII string (null terminated)"""
import re, struct, sys


class PE:
    def __init__(self, path):
        self.data = d = open(path, "rb").read()
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        optsz = struct.unpack_from("<H", d, pe + 20)[0]
        opt = pe + 24
        self.base = struct.unpack_from("<Q", d, opt + 24)[0]
        self.dirs = [struct.unpack_from("<II", d, opt + 112 + i * 8) for i in range(16)]
        self.secs = []
        for i in range(nsec):
            o = opt + optsz + i * 40
            name = d[o:o + 8].rstrip(b"\0").decode()
            vsz, va, rsz, raw = struct.unpack_from("<IIII", d, o + 8)
            self.secs.append((name, va, vsz, raw, rsz))

    def sec(self, name):
        return next(s for s in self.secs if s[0] == name)

    def off(self, rva):
        for name, va, vsz, raw, rsz in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return raw + rva - va
        raise ValueError(hex(rva))

    def va(self, off):
        for name, va, vsz, raw, rsz in self.secs:
            if raw <= off < raw + rsz:
                return self.base + va + off - raw
        return 0

    def cstr(self, rva):
        o = self.off(rva)
        return self.data[o:self.data.index(b"\0", o)].decode()

    def imports(self):
        rva, size = self.dirs[1]
        o = self.off(rva)
        out = {}
        while True:
            ilt, _, _, name, iat = struct.unpack_from("<IIIII", self.data, o)
            if not name:
                break
            dll = self.cstr(name)
            funcs = []
            t = self.off(ilt or iat)
            while True:
                v = struct.unpack_from("<Q", self.data, t)[0]
                if not v:
                    break
                funcs.append(f"#{v & 0xffff}" if v >> 63 else self.cstr((v & 0x7fffffff) + 2))
                t += 8
            out[dll] = funcs
            o += 20
        return out

    def xrefs(self, target):
        """Rip-relative references from .text: any instruction whose disp32 lands on target.
        Finds candidate disp32 values, then checks a few instruction lengths after them."""
        name, va, vsz, raw, rsz = self.sec(".text")
        d = self.data
        hits = []
        text = d[raw:raw + rsz]
        # for each possible position p of a disp32, the instruction ends at p+4+imm (imm 0,1,4)
        for imm in (0, 1, 4):
            # target = base + va + (p - 0) + 4 + imm + disp  (p relative to text start)
            # => disp = target - (base + va + p + 4 + imm)
            pass
        tb = target - self.base - va
        for m in re.finditer(rb"[\x48\x4c\x44\x40-\x4f]?[\x8b\x8d\x89\x3b\x39\x83\x80\xc7\xff\x0f\x10\x11\x28\xb6\xb7\xbe\xbf\x2e\x2f\x63\xc6\x81\x85\x87\x13\x5b]", text):
            pass
        # straightforward scan: every offset p where int32 at p == tb - (p + 4 + imm)
        import numpy as np
        arr = np.frombuffer(text[: len(text) - len(text) % 1], dtype=np.uint8)
        n = len(arr) - 4
        disp = (arr[0:n].astype(np.int64) | (arr[1:n + 1].astype(np.int64) << 8) |
                (arr[2:n + 2].astype(np.int64) << 16) | (arr[3:n + 3].astype(np.int64) << 24))
        disp = np.where(disp >= 2**31, disp - 2**32, disp)
        pos = np.arange(n, dtype=np.int64)
        for imm in (0, 1, 4):
            for p in np.nonzero(disp == tb - (pos + 4 + imm))[0]:
                hits.append((self.base + va + int(p), imm))
        return sorted(set(hits))


if __name__ == "__main__":
    cmd, path = sys.argv[1], sys.argv[2]
    pe = PE(path)
    if cmd == "imports":
        for dll, funcs in pe.imports().items():
            print(dll, len(funcs), ", ".join(funcs[:12]))
    elif cmd == "xref":
        t = int(sys.argv[3], 16)
        for a, imm in pe.xrefs(t)[: int(sys.argv[4]) if len(sys.argv) > 4 else 50]:
            print(f"{a:#x} (disp, imm {imm})")
    elif cmd == "str":
        s = sys.argv[3].encode() + b"\0"
        for m in re.finditer(re.escape(s), pe.data):
            if m.start() == 0 or pe.data[m.start() - 1] == 0:
                print(hex(pe.va(m.start())))
