#!/usr/bin/env python3
"""Extract placed objects (mesh + world transform) from Gothic 3 sector .node files.

A .node file is a GENOMFLE-serialized entity tree. Each entity record contains
(among other things) its local and world matrix as two consecutive 4x4 float
matrices (row-major, translation in the last row, [3],[7],[11] = 0, [15] = 1),
followed by bounding volumes and its property sets (same encoding as .tple).
The static mesh is in the eCVisualMeshStatic_PS property set (ResourceFileName).

This tool locates entities by their matrix pair and assigns each one the first
mesh property set that follows it, before the next entity.

Output: one line per object: mesh;m00..m33 (world matrix, 16 floats)
"""
import struct, sys, math
sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
import genomfle

MESH_PROPS = ('eCVisualMeshStatic_PS', 'eCVisualMeshDynamic_PS')


def is_matrix(v):
    if abs(v[3]) > 1e-5 or abs(v[7]) > 1e-5 or abs(v[11]) > 1e-5 or abs(v[15] - 1.0) > 1e-3:
        return False
    if not all(math.isfinite(x) for x in v):
        return False
    rows = (v[0:3], v[4:7], v[8:11])
    scales = [math.sqrt(sum(c * c for c in r)) for r in rows]
    if min(scales) < 1e-3 or max(scales) > 1000:
        return False
    return max(abs(x) for x in v[12:15]) < 1e6


def find_entities(d, end):
    out, p = [], 14
    while p + 128 <= end:
        a = struct.unpack_from('<16f', d, p)
        if is_matrix(a):
            b = struct.unpack_from('<16f', d, p + 64)
            if is_matrix(b):
                out.append((p, b))      # world matrix
                p += 128
                continue
        p += 1
    return out


def find_meshes(d, S, end):
    res, p = [], 14
    while p < end - 6:
        r = genomfle.try_props(d, S, p, end)
        if not r:
            p += 1; continue
        props, q = r
        names = {n: raw for n, t, raw in props}
        if 'ResourceFileName' in names and 'StaticLightingType' in names:
            res.append((p, S[struct.unpack('<H', names['ResourceFileName'])[0]]))
        p = q
    return res


def objects(path):
    d = open(path, 'rb').read()
    end, S = genomfle.strings(d)
    ents = find_entities(d, end)
    meshes = find_meshes(d, S, end)
    out, mi = [], 0
    for i, (p, m) in enumerate(ents):
        nxt = ents[i + 1][0] if i + 1 < len(ents) else end
        while mi < len(meshes) and meshes[mi][0] < p:
            mi += 1
        if mi < len(meshes) and meshes[mi][0] < nxt:
            out.append((meshes[mi][1], m))
    return out


if __name__ == '__main__':
    for f in sys.argv[1:]:
        for mesh, m in objects(f):
            print(mesh + ';' + ';'.join(f'{x:.4f}' for x in m))
