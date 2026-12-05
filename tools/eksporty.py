#!/usr/bin/env python3
"""Lists what a DLL of the game tells about itself, without its code: the names of its exported functions
(C++ names, mangled by MSVC: classes, methods, enums of the game) and, with --strings, its texts.

    python eksporty.py Script.dll            -> Script.dll.eksporty.txt
    python eksporty.py Script.dll --strings  -> also Script.dll.napisy.txt
    python eksporty.py Script.dll --filter "(?i)fight|attack"

Only names and texts are written (no machine code). The files stay with you: do not commit them."""
import re
import struct
import sys


def exports(d):
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("not a PE file")
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    dd = opt + (96 if magic == 0x10B else 112)
    exp_rva = struct.unpack_from("<I", d, dd)[0]
    secs = []
    for i in range(nsec):
        s = opt + optsz + i * 40
        vsz, va, rsz, raw = struct.unpack_from("<IIII", d, s + 8)
        secs.append((va, max(vsz, rsz), raw))

    def off(rva):
        for va, sz, raw in secs:
            if va <= rva < va + sz:
                return rva - va + raw
        raise ValueError(hex(rva))

    if exp_rva == 0:
        return []
    e = off(exp_rva)
    nnames, faddr, naddr, oaddr = struct.unpack_from("<IIII", d, e + 24)[0], *struct.unpack_from("<III", d, e + 28)
    out = []
    for i in range(nnames):
        p = off(struct.unpack_from("<I", d, off(naddr) + 4 * i)[0])
        out.append(d[p:d.index(b"\0", p)].decode("latin-1"))
    return out


def strings(d, n=5):
    for m in re.finditer(rb"[\x20-\x7e]{%d,}" % n, d):
        yield m.group().decode("ascii")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return
    path = sys.argv[1]
    flt = None
    if "--filter" in sys.argv:
        flt = re.compile(sys.argv[sys.argv.index("--filter") + 1])
    d = open(path, "rb").read()
    names = [x for x in exports(d) if flt is None or flt.search(x)]
    with open(path + ".eksporty.txt", "w") as f:
        f.write("\n".join(names) + "\n")
    print(f"{len(names)} names -> {path}.eksporty.txt")
    if "--strings" in sys.argv:
        ss = [x for x in strings(d) if flt is None or flt.search(x)]
        with open(path + ".napisy.txt", "w") as f:
            f.write("\n".join(ss) + "\n")
        print(f"{len(ss)} texts -> {path}.napisy.txt")


if __name__ == "__main__":
    main()
