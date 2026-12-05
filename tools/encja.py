#!/usr/bin/env python3
"""Finds where entities of the given names stand in the world (works in Termux on the phone).

  python encja.py NAME ENTITY [ENTITY...] [--files REGEX] [--data FOLDER]

Searches the GENOMFLE files of the archives (by default *.lrentdat, *.node, *.wrldatasc) whose table of strings
holds one of the names (case ignored) and writes to Download/encja_NAME.txt: the file, the name of the entity, its
position (x y z, cm) and the direction it faces (yaw, radians, as atan2 of the x and z of its forward axis).
Only names and numbers: no game data in it.

Example:
  python encja.py start PC_Hero Ardea_Spawn_Point
"""
import math
import os
import re
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import g3pak
from probki import find_data, STORAGE


def strings(d):
    # GENOMFLE, u16, u32 offset of the table: DEADBEEF, u8, u32 count, count x (u16 length, chars)
    if len(d) < 14 or d[:8] != b"GENOMFLE":
        return None, 0
    off = struct.unpack_from("<I", d, 10)[0]
    if off + 9 > len(d) or struct.unpack_from("<I", d, off)[0] != 0xDEADBEEF:
        return None, 0
    n = struct.unpack_from("<I", d, off + 5)[0]
    p, out = off + 9, []
    for _ in range(n):
        if p + 2 > len(d):
            break
        ln = struct.unpack_from("<H", d, p)[0]
        out.append(d[p + 2:p + 2 + ln].decode("latin-1"))
        p += 2 + ln
    return out, off


def is_matrix(v):
    if abs(v[3]) > 1e-5 or abs(v[7]) > 1e-5 or abs(v[11]) > 1e-5 or abs(v[15] - 1) > 1e-3:
        return False
    if any(not math.isfinite(x) for x in v):
        return False
    for r in range(3):
        ln = math.sqrt(v[r * 4] ** 2 + v[r * 4 + 1] ** 2 + v[r * 4 + 2] ** 2)
        if ln < 1e-3 or ln > 1000:
            return False
    return abs(v[12]) < 1e6 and abs(v[13]) < 1e6 and abs(v[14]) < 1e6


def entities(d, end, ids):
    # an entity: two matrices one after the other (the second: where it stands), the index of its name right before
    out = []
    p = 14
    while p + 128 <= end:
        a = struct.unpack_from("<16f", d, p)
        if is_matrix(a):
            b = struct.unpack_from("<16f", d, p + 64)
            if is_matrix(b):
                x = struct.unpack_from("<H", d, p - 2)[0] if p >= 2 else 0xFFFF
                if x in ids:
                    out.append((ids[x], b))
                p += 128
                continue
        p += 1
    return out


def main():
    args = sys.argv[1:]
    data_dir = None
    files_re = re.compile(r"\.(lrentdat|node|wrldatasc)$", re.I)
    if "--data" in args:
        i = args.index("--data"); data_dir = args[i + 1]; del args[i:i + 2]
    if "--files" in args:
        i = args.index("--files"); files_re = re.compile(args[i + 1], re.I); del args[i:i + 2]
    if len(args) < 2:
        sys.exit(__doc__)
    name, wanted = args[0], [a.lower() for a in args[1:]]
    data_dir = find_data(data_dir)
    archives = sorted(f for f in os.listdir(data_dir) if re.search(r"\.(pak|p\d\d)$", f, re.I))
    archives.sort(key=lambda f: (os.path.splitext(f)[0].lower(), not f.lower().endswith(".pak"), f.lower()))
    needles = [w.encode("latin-1") for w in wanted]
    lines = []
    for a in archives:
        try:
            pak, files = g3pak.open_pak(os.path.join(data_dir, a))
        except Exception as e:
            print(f"  {a}: skipped ({e})")
            continue
        for e in files:
            if not files_re.search(e["name"]):
                continue
            try:
                d = g3pak.extract(pak, e)
            except Exception:
                continue
            low = d.lower()
            if not any(n in low for n in needles):
                continue
            S, end = strings(d)
            if S is None:
                continue
            ids = {i: s for i, s in enumerate(S) if s.lower() in wanted}
            if not ids:
                continue
            found = entities(d, end, ids)
            if not found:
                lines.append(f"{e['name']}: {', '.join(sorted(set(ids.values())))} in its strings, no entity of that name")
            for nm, m in found:
                yaw = math.atan2(m[8], m[10])
                lines.append(f"{e['name']}: {nm} at {m[12]:.0f} {m[13]:.0f} {m[14]:.0f} yaw {yaw:.3f}")
            print("  " + e["name"])
    out_dir = STORAGE + "/Download" if os.path.isdir(STORAGE + "/Download") else "."
    out = os.path.join(out_dir, f"encja_{name}.txt")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n" if lines else "nothing found\n")
    print(f"{len(lines)} lines -> {out}")


if __name__ == "__main__":
    main()
