"""Shared disassembly helpers for Gw2-64.exe (used by filefuncs.py)."""
import bisect, re, os
import numpy as np
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from pe import PE

EXE = os.environ.get("GW2_EXE", r"C:\Program Files (x86)\Steam\steamapps\common\Guild Wars 2\Gw2-64.exe")
pe = PE(EXE)
md = Cs(CS_ARCH_X86, CS_MODE_64)

pd = pe.dirs[3]
po = pe.off(pd[0])
_funcs = np.frombuffer(pe.data[po:po + pd[1] - pd[1] % 12], dtype=np.uint32).reshape(-1, 3)
_funcs = _funcs[np.argsort(_funcs[:, 0])]
_starts = _funcs[:, 0]


def func_of(va):
    rva = va - pe.base
    i = bisect.bisect_right(_starts, rva) - 1
    if i < 0:
        return None
    b, e, _ = _funcs[i]
    return (pe.base + int(b), pe.base + int(e)) if b <= rva < e else None


def note_for(target):
    try:
        o = pe.off(target - pe.base)
    except ValueError:
        return ""
    m = re.match(rb"[\x20-\x7e]{4,}", pe.data[o:o + 100])
    return f' "{m.group().decode()}"' if m else ""


def instructions(start, end):
    o = pe.off(start - pe.base)
    for ins in md.disasm(pe.data[o:o + (end - start)], start):
        note = ""
        m = re.search(r"\[rip ([+-]) (0x[0-9a-f]+)\]", ins.op_str)
        if m:
            t = ins.address + ins.size + int(m.group(2), 16) * (1 if m.group(1) == "+" else -1)
            note = f"  ; {t:#x}{note_for(t)}"
        yield ins.address, ins.mnemonic, ins.op_str, note
