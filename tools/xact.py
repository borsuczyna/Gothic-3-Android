#!/usr/bin/env python3
"""Gothic 3 actors (.xact: skeletons, bodies, heads of characters) - reader, work in progress.

  python xact.py file.xact      chunks, bones (name, parent, position)

Layout (reverse-engineered): GENOMFLE header, then an "FXA " block (EMotion FX actor): u8 major, u8 minor,
then chunks: u32 id, u32 size, u32 version, data.
  16  info: exporter, source file, date (u32 length + text)
  0   node (bone), version 3: float3 position, quaternion rotation (x,y,z,w), quaternion scale rotation,
      float3 scale, 3 floats, name, parent name (u32 length + text; parent empty for the root)
  3   mesh: u32 node, u32 original vertices, u32 vertices, u32 indices, u32 submeshes, u32 layers, ...
  4   skinning (bone weights of the vertices)
  6/7 materials (7: names of the textures)
"""
import struct, sys

def chunks(d):
    o = d.find(b'FXA ')
    p = o + 6
    while p + 12 <= len(d):
        cid, size, ver = struct.unpack_from('<III', d, p)
        if size > len(d) - p or cid > 100:
            break
        yield cid, ver, d[p + 12:p + 12 + size]
        p += 12 + size

def string(b, p):
    n = struct.unpack_from('<I', b, p)[0]
    return b[p + 4:p + 4 + n].decode('latin1'), p + 4 + n

def bones(d):
    out = []
    for cid, ver, b in chunks(d):
        if cid != 0 or ver != 3:
            continue
        f = struct.unpack_from('<17f', b, 0)
        name, p = string(b, 68)
        parent, p = string(b, p) if p + 4 <= len(b) else ('', p)
        out.append(dict(name=name, parent=parent, pos=f[0:3], rot=f[3:7], scale=f[11:14]))
    return out

if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    count = {}
    for cid, ver, b in chunks(d):
        count[(cid, ver)] = count.get((cid, ver), 0) + 1
    print('chunks:', ', '.join(f'{c}v{v} x{n}' for (c, v), n in sorted(count.items())))
    for i, bn in enumerate(bones(d)):
        print(f"{i:3} {bn['name']:<40} parent {bn['parent']:<40} pos {tuple(round(x, 2) for x in bn['pos'])}")
