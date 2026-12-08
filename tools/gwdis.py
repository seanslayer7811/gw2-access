"""Disassembler for Gw2-64.exe with string annotations.
Usage: python dis.py <exe> fn <hex va>          whole function containing va (from .pdata)
       python dis.py <exe> at <hex va> [count]  count instructions from va
       python dis.py <exe> xs <text> [max]       functions referencing an exact string, with context
       python dis.py <exe> callers <hex va> [max] call/jmp sites targeting va"""
import bisect, re, struct, sys
import numpy as np
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from pe import PE

pe = PE(sys.argv[1])
md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = False

pd = pe.dirs[3]
po = pe.off(pd[0])
_funcs = np.frombuffer(pe.data[po:po + pd[1] - pd[1] % 12], dtype=np.uint32).reshape(-1, 3)
_order = np.argsort(_funcs[:, 0])
_funcs = _funcs[_order]
_starts = _funcs[:, 0]


def func_of(va):
    rva = va - pe.base
    i = bisect.bisect_right(_starts, rva) - 1
    if i < 0:
        return None
    b, e, _ = _funcs[i]
    # chained unwind info: walk back to the primary entry
    return (pe.base + int(b), pe.base + int(e)) if b <= rva < e else None


def rdata_note(target):
    try:
        o = pe.off(target - pe.base)
    except ValueError:
        return ""
    chunk = pe.data[o:o + 120]
    m = re.match(rb"[\x20-\x7e]{4,}", chunk)
    if m:
        return '"' + m.group().decode() + '"'
    m = re.match(rb"(?:[\x20-\x7e]\x00){4,}", chunk)
    if m:
        return 'L"' + m.group().decode("utf-16-le") + '"'
    return ""


def dis(start, end=None, count=None):
    o = pe.off(start - pe.base)
    size = (end - start) if end else 16 * (count or 40)
    n = 0
    for ins in md.disasm(pe.data[o:o + size], start):
        note = ""
        m = re.search(r"\[rip ([+-]) (0x[0-9a-f]+)\]", ins.op_str)
        if m:
            t = ins.address + ins.size + (int(m.group(2), 16) * (1 if m.group(1) == "+" else -1))
            note = f"  ; {t:#x} {rdata_note(t)}"
        elif ins.mnemonic in ("call", "jmp") and ins.op_str.startswith("0x"):
            t = int(ins.op_str, 16)
            f = func_of(t)
            note = f"  ; fn {f[0]:#x}" if f and f[0] != t else ""
        print(f"{ins.address:#x}: {ins.mnemonic:6} {ins.op_str}{note}")
        n += 1
        if count and n >= count:
            break


def callers(target, limit):
    name, va, vsz, raw, rsz = pe.sec(".text")
    arr = np.frombuffer(pe.data[raw:raw + rsz], dtype=np.uint8)
    n = len(arr) - 5
    rel = (arr[1:n + 1].astype(np.int64) | (arr[2:n + 2].astype(np.int64) << 8) |
           (arr[3:n + 3].astype(np.int64) << 16) | (arr[4:n + 4].astype(np.int64) << 24))
    rel = np.where(rel >= 2**31, rel - 2**32, rel)
    pos = np.arange(n, dtype=np.int64) + pe.base + va
    hit = np.nonzero(((arr[:n] == 0xE8) | (arr[:n] == 0xE9)) & (pos + 5 + rel == target))[0]
    for p in hit[:limit]:
        a = pe.base + va + int(p)
        f = func_of(a)
        print(f"{a:#x} in fn {f[0]:#x}" if f else f"{a:#x}")


if __name__ == "__main__":
    cmd = sys.argv[2]
    if cmd == "fn":
        f = func_of(int(sys.argv[3], 16))
        print(f"function {f[0]:#x}-{f[1]:#x}")
        dis(f[0], f[1])
    elif cmd == "at":
        dis(int(sys.argv[3], 16), count=int(sys.argv[4]) if len(sys.argv) > 4 else 40)
    elif cmd == "callers":
        callers(int(sys.argv[3], 16), int(sys.argv[4]) if len(sys.argv) > 4 else 50)
    elif cmd == "xs":
        s = sys.argv[3].encode() + b"\0"
        limit = int(sys.argv[4]) if len(sys.argv) > 4 else 10
        for m in re.finditer(re.escape(s), pe.data):
            if m.start() and pe.data[m.start() - 1] != 0:
                continue
            sva = pe.va(m.start())
            for a, imm in pe.xrefs(sva)[:limit]:
                f = func_of(a)
                print(f"string {sva:#x} used at {a:#x} in fn {f[0]:#x}-{f[1]:#x}" if f else f"{a:#x}")
