#!/usr/bin/env python3
"""Heuristic dump of Genome GENOMFLE files (.tple etc.).

GENOMFLE layout:
  char[8] "GENOMFLE", u16 version, u32 stringTableOffset, body...
  string table: u32 0xDEADBEEF, u8 version, u32 count, count x (u16 len, cp1252 chars)
Property block (inside body):
  u16 version (0x1E), u32 propertyCount, then per property:
  u16 nameIdx, u16 typeIdx, u16 version (0x1E), u32 size, size bytes
This tool scans the body for property blocks and decodes common types.
"""
import struct, sys


def strings(d):
    off = struct.unpack_from('<I', d, 10)[0]
    magic, ver, n = struct.unpack_from('<IBI', d, off)
    assert magic == 0xDEADBEEF
    p, S = off + 9, []
    for _ in range(n):
        l = struct.unpack_from('<H', d, p)[0]
        S.append(d[p + 2:p + 2 + l].decode('cp1252', 'replace')); p += 2 + l
    return off, S


def value(d, S, t, raw):
    try:
        if t == 'float' and len(raw) == 4: return struct.unpack('<f', raw)[0]
        if t in ('long', 'int', 'unsigned long', 'unsigned int') and len(raw) == 4:
            return struct.unpack('<i', raw)[0]
        if t in ('bool', 'char') and len(raw) == 1: return raw[0]
        if (t == 'bCString' or t.endswith('ResourceString')) and len(raw) == 2: return S[struct.unpack('<H', raw)[0]]
        if t == 'short' and len(raw) == 2: return struct.unpack('<h', raw)[0]
        if t == 'bCVector' and len(raw) == 12: return tuple(round(x, 3) for x in struct.unpack('<3f', raw))
        if t.startswith('bTPropertyContainer<enum') and len(raw) == 6:
            return struct.unpack_from('<I', raw, 2)[0]
        if t == 'bCGuid' and len(raw) == 20: return raw[:16].hex()
    except (IndexError, struct.error):
        pass
    return raw[:24].hex(' ') + (' …' if len(raw) > 24 else '')


def try_props(d, S, p, end):
    """Try to read a property block at p; return (props, newpos) or None."""
    try:
        ver, cnt = struct.unpack_from('<HI', d, p)
        if ver != 0x1E or not 0 < cnt < 500: return None
        q, out = p + 6, []
        for _ in range(cnt):
            nm, tp, v, sz = struct.unpack_from('<HHHI', d, q)
            if nm >= len(S) or tp >= len(S) or v != 0x1E or q + 10 + sz > end: return None
            out.append((S[nm], S[tp], d[q + 10:q + 10 + sz])); q += 10 + sz
        return out, q
    except struct.error:
        return None


def dump(path):
    d = open(path, 'rb').read()
    end, S = strings(d)
    print(f'# {path}  ({len(S)} strings)')
    p = 14
    while p < end - 6:
        r = try_props(d, S, p, end)
        if not r:
            p += 1; continue
        props, q = r
        # class name is usually referenced a few bytes before the block
        cls = next((S[i] for i in (struct.unpack_from('<H', d, p - k)[0] for k in range(4, 30, 1))
                    if i < len(S) and (S[i].endswith('_PS') or S[i][:2] in ('gC', 'eC'))), '?')
        print(f'[{cls}] @0x{p:x}')
        for nm, tp, raw in props:
            print(f'  {nm:<24} {tp:<40} = {value(d, S, tp, raw)}')
        p = q


if __name__ == '__main__':
    for f in sys.argv[1:]: dump(f)
