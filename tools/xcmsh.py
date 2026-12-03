#!/usr/bin/env python3
"""Gothic 3 compiled mesh (.xcmsh / eCResourceMeshComplex_PS) -> Wavefront OBJ.

Layout (reverse-engineered from G3_Weapon_1H_Sword_Broad_01.xcmsh):
  u16 1, u8 1, u16 1, u8 1, str className ("eCResourceMeshComplex_PS")
  u16 1, u8 0, u16 classVer, u16 classVer, u32 dataSize
  u16 0x1E, u32 propCount, props (str name, str type, u16 0x1E, u32 size, data)
  u16 classVer2, u16 0x1E, u32 size, u32 ?, u32 subMeshCount
  per submesh:
    u16 ?, u32 ?, bCBox (6 floats), u32 size, str materialName (.xshmat)
    u32 streamCount, streams:
      u32 type, u16 1, u8 1, u32 count, count * elemSize bytes
      type 0  = indices  (u32, triangle list)
      type 1  = position (float3)
      type 3  = normal   (float3)
      type 4  = ?        (4 bytes, packed)
      type 5  = color    (D3DCOLOR, 4 bytes)
      type 12 = uv0      (float2)
      type 64 = tangent  (float3)
  str = u16 length + chars (no NUL)
"""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ELEM = {0: 4, 1: 12, 2: 12, 3: 12, 4: 4, 5: 4, 6: 4, 11: 8, 12: 8, 13: 8, 14: 8, 15: 8, 64: 12, 65: 12, 73: 8}


class R:
    def __init__(s, d, p=0): s.d, s.p = d, p
    def u(s, f):
        v = struct.unpack_from('<' + f, s.d, s.p); s.p += struct.calcsize('<' + f)
        return v if len(v) > 1 else v[0]
    table = None  # GENOMFLE-wrapped files store strings as u16 indices into a table

    def str(s):
        if s.table is not None:
            return s.table[s.u('H')]
        n = s.u('H'); v = s.d[s.p:s.p + n].decode('cp1252'); s.p += n; return v


def is_stream_header(d, q):
    if q + 11 > len(d):
        return False
    t, v, b, n = struct.unpack_from('<IHBI', d, q)
    return v == 1 and b == 1 and t < 256 and 0 < n < 10_000_000


def guess_elem(d, p, n):
    """Element size of an unknown stream: the one after which the next stream header starts."""
    for es in (4, 8, 12, 16, 2, 1, 24, 32, 6, 20, 28, 36, 48, 64):
        if is_stream_header(d, p + n * es):
            return es
    return None


def read_mesh(path):
    r = R(path if isinstance(path, (bytes, bytearray)) else open(path, 'rb').read())
    if r.d[:8] == b'GENOMFLE':
        import genomfle
        r.table = genomfle.strings(r.d)[1]
        r.p = 14
    r.u('HBHB'); cls = r.str()
    assert cls == 'eCResourceMeshComplex_PS', cls
    _v, _b, ver_a, ver_b, _size = r.u('HBHHI')
    if ver_a == 1:  # object-style header: name + GUID + u32
        r.str(); r.p += 16 + 4
    r.u('H')
    props = {}
    for _ in range(r.u('I')):
        name, typ = r.str(), r.str(); r.u('H'); size = r.u('I')
        props[name] = r.d[r.p:r.p + size]; r.p += size
    r.u('HHII')
    submeshes = []
    count = r.u('I')
    for i in range(count):
        if i > 0:
            # each submesh is followed by extra data (not decoded yet); find the next
            # submesh header: u16 version (4/5), u32 466, bbox, u32 size, material
            import re
            m = re.compile(rb'[\x04\x05]\x00\xd2\x01\x00\x00').search(r.d, r.p)
            if not m:
                break
            r.p = m.start()
        r.u('HI'); bbox = r.u('6f'); r.u('I'); mat = r.str()
        streams = {}
        for _ in range(r.u('I')):
            t, _v, _b, n = r.u('IHBI')
            es = ELEM.get(t) or guess_elem(r.d, r.p, n)
            if es is None:
                raise ValueError(f'unknown stream type {t} @0x{r.p:x}')
            streams[t] = r.d[r.p:r.p + n * es]; r.p += n * es
        submeshes.append(dict(material=mat, bbox=bbox, streams=streams))
    return submeshes


def unpack(blob, fmt):
    sz = struct.calcsize('<' + fmt)
    return [struct.unpack_from('<' + fmt, blob, i) for i in range(0, len(blob), sz)]


def to_obj(subs, out):
    lines, base = [], 0
    for i, s in enumerate(subs):
        st = s['streams']
        pos = unpack(st[1], '3f'); idx = [i[0] for i in unpack(st[0], 'I')]
        nrm = unpack(st[3], '3f') if 3 in st else None
        uv = unpack(st[12], '2f') if 12 in st else None
        lines.append(f'o submesh{i}\nusemtl {s["material"]}')
        lines += [f'v {x} {y} {z}' for x, y, z in pos]
        if uv: lines += [f'vt {u} {1 - v}' for u, v in uv]
        if nrm: lines += [f'vn {x} {y} {z}' for x, y, z in nrm]
        for t in range(0, len(idx), 3):
            a, b, c = (base + k + 1 for k in idx[t:t + 3])
            lines.append('f ' + ' '.join(f'{k}/{k}/{k}' for k in (a, b, c)))
        base += len(pos)
    open(out, 'w').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    subs = read_mesh(sys.argv[1])
    for s in subs:
        st = s['streams']
        print(s['material'], {t: len(b) // ELEM[t] for t, b in st.items()})
    if len(sys.argv) > 2:
        to_obj(subs, sys.argv[2]); print('wrote', sys.argv[2])
