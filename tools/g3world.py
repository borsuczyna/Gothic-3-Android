#!/usr/bin/env python3
"""Assemble a part of the Gothic 3 world into one glTF binary (.glb) for preview.

Usage:
  python g3world.py --meshes DIR [--materials DIR] [--images DIR] --out geldern.glb  FOLDER_OR_NODE ...

  FOLDER_OR_NODE: .node files, wildcards or folders (all .node files inside are used)

  --meshes     _compiledMesh.pak and/or folders with extracted .xcmsh files
  --materials  _compiledMaterial.pak and/or folders with .xshmat (optional, for textures)
  --images     _compiledImage.pak and/or folders with .ximg (optional, needs Pillow)
  Archives are read directly, nothing has to be extracted.
  --area       optional XZ filter in game units: minX,minZ,maxX,maxZ

The .glb opens in Blender (File > Import > glTF 2.0) or any glTF viewer.
Units are converted to metres and coordinates to glTF's right-handed system.
"""
import argparse, io, json, os, struct, sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import genomfle, g3node, xcmsh, ximg, g3pak

SCALE = 0.01  # Gothic 3 units are centimetres


class Source:
    """Resources from extracted folders and/or .pak archives, looked up by file name."""

    def __init__(self, paths, exts):
        self.idx = {}
        for root in paths or []:
            if os.path.isfile(root):  # .pak or patch archive (.p00, .p01, ...); later ones override
                data, files = g3pak.open_pak(root)
                for e in files:
                    base, ext = os.path.splitext(os.path.basename(e['name']))
                    if ext.lower() in exts:
                        self.idx[base.lower()] = (data, e)
            elif os.path.isdir(root):
                for dp, _, fs in os.walk(root):
                    for f in fs:
                        base, ext = os.path.splitext(f)
                        if ext.lower() in exts:
                            self.idx[base.lower()] = os.path.join(dp, f)
            else:
                print(f'warning: {root} not found')

    def __len__(self):
        return len(self.idx)

    def __contains__(self, key):
        return key in self.idx

    def get(self, key):
        v = self.idx.get(key)
        if v is None:
            return None
        if isinstance(v, tuple):
            return g3pak.extract(*v)
        return open(v, 'rb').read()


def material_info(path):
    """Return (diffuse texture name without extension, alpha cutoff or None) of a .xshmat."""
    d = path
    try:
        end, S = genomfle.strings(d)
    except Exception:
        return material_diffuse(path), None
    blend, mask = 0, 0
    p = 14
    while p < end - 6:
        r = genomfle.try_props(d, S, p, end)
        if not r:
            p += 1; continue
        props, p = r
        for n, t, raw in props:
            if n == 'BlendMode' and len(raw) == 6:
                blend = struct.unpack_from('<I', raw, 2)[0]
            elif n == 'MaskReference' and len(raw) == 1:
                mask = raw[0]
    cutoff = mask / 255 if mask else (0.5 if blend not in (0,) else None)
    return material_diffuse(path), cutoff


def material_diffuse(path):
    """Return the diffuse texture name (without extension) of a .xshmat."""
    d = path
    try:
        end, S = genomfle.strings(d)
    except Exception:
        # other serialization variant: fall back to texture names found in the raw bytes
        import re
        names = [m.decode('cp1252') for m in re.findall(rb'[\w\-]+\.(?:tga|dds)', d)]
        for n in names:
            if 'diffuse' in n.lower():
                return os.path.splitext(n)[0]
        for n in names:
            if not any(k in n.lower() for k in ('normal', 'specular', 'cubemap', '_nm', '_spec')):
                return os.path.splitext(n)[0]
        return None
    images, p = [], 14
    while p < end - 6:
        r = genomfle.try_props(d, S, p, end)
        if not r:
            p += 1; continue
        props, p = r
        for n, t, raw in props:
            if n == 'ImageFilePath' and len(raw) == 2:
                images.append(S[struct.unpack('<H', raw)[0]])
    for im in images:
        if 'diffuse' in im.lower():
            return os.path.splitext(im)[0]
    for im in images:
        low = im.lower()
        if not any(k in low for k in ('normal', 'specular', 'cubemap', '_nm', '_spec')):
            return os.path.splitext(im)[0]
    return None


def texture_png(path):
    try:
        from PIL import Image
    except ImportError:
        return None
    img = ximg.read_ximg(path)
    im = Image.open(io.BytesIO(ximg.dds_bytes(img))).convert('RGBA')
    if max(im.size) > 1024:
        im.thumbnail((1024, 1024))
    out = io.BytesIO(); im.save(out, 'PNG')
    return out.getvalue()


def transform(m, x, y, z, w):
    # row vector * row-major matrix (translation in the last row)
    return (x * m[0] + y * m[4] + z * m[8] + w * m[12],
            x * m[1] + y * m[5] + z * m[9] + w * m[13],
            x * m[2] + y * m[6] + z * m[10] + w * m[14])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('nodes', nargs='+')
    ap.add_argument('--meshes', nargs='+', required=True, help='folders or .pak files')
    ap.add_argument('--materials', nargs='+', help='folders or .pak files')
    ap.add_argument('--images', nargs='+', help='folders or .pak files')
    ap.add_argument('--area')
    ap.add_argument('-o', '--out', default='world.glb')
    a = ap.parse_args()

    meshes = Source(a.meshes, {'.xcmsh'})
    mats = Source(a.materials, {'.xshmat'})
    imgs = Source(a.images, {'.ximg'})
    print(f'indexed {len(meshes)} meshes, {len(mats)} materials, {len(imgs)} images')
    area = [float(v) for v in a.area.split(',')] if a.area else None

    # accept folders (searched recursively) and wildcards, which Windows shells do not expand
    import glob
    files = []
    for arg in a.nodes:
        if os.path.isdir(arg):
            for dp, _, fs in os.walk(arg):
                files += sorted(os.path.join(dp, f) for f in fs if f.lower().endswith('.node'))
        else:
            found = sorted(glob.glob(arg, recursive=True))
            if not found:
                print(f'warning: {arg} not found, skipped')
            files += found

    placed = []
    for f in files:
        objs = g3node.objects(f)
        print(f'{os.path.basename(f)}: {len(objs)} objects')
        placed += objs

    sel = [(n, m) for n, m in placed
           if not area or (area[0] <= m[12] <= area[2] and area[1] <= m[14] <= area[3])]
    # move the area to the origin so it is easy to find in Blender
    cx = sum(m[12] for _, m in sel) / max(1, len(sel))
    ys = sorted(m[13] for _, m in sel); cy = ys[len(ys) // 2] if ys else 0
    cz = sum(m[14] for _, m in sel) / max(1, len(sel))
    print(f'origin shifted by ({cx:.0f}, {cy:.0f}, {cz:.0f}) game units')

    cache, missing, failed = {}, defaultdict(int), {}
    batches = defaultdict(lambda: ([], [], [], []))  # material -> pos, nrm, uv, idx
    used = 0
    for name, m in sel:
        key = os.path.splitext(name)[0].lower()
        if key not in cache:
            path = meshes.get(key)
            if path is None:
                cache[key] = None; missing[name] += 0
            else:
                try:
                    cache[key] = xcmsh.read_mesh(path)
                except Exception as e:  # unknown variant: report and skip
                    cache[key] = None; failed[name] = str(e)
        subs = cache[key]
        if subs is None:
            if key not in failed and name not in failed:
                missing[name] += 1
            continue
        used += 1
        for s in subs:
            st = s['streams']
            if 0 not in st or 1 not in st:
                continue
            P, N, U, I = batches[os.path.splitext(s['material'])[0].lower()]
            base = len(P) // 3
            for x, y, z in xcmsh.unpack(st[1], '3f'):
                px, py, pz = transform(m, x, y, z, 1)
                P += ((px - cx) * SCALE, (py - cy) * SCALE, -(pz - cz) * SCALE)
            if 3 in st:
                for x, y, z in xcmsh.unpack(st[3], '3f'):
                    nx, ny, nz = transform(m, x, y, z, 0)
                    l = (nx * nx + ny * ny + nz * nz) ** 0.5 or 1
                    N += (nx / l, ny / l, -nz / l)
            else:
                N += (0.0, 1.0, 0.0) * (len(st[1]) // 12)
            if 12 in st:
                for u, v in xcmsh.unpack(st[12], '2f'):
                    U += (u, v)
            else:
                U += (0.0, 0.0) * (len(st[1]) // 12)
            idx = [i[0] for i in xcmsh.unpack(st[0], 'I')]
            for t in range(0, len(idx) - 2, 3):  # flip winding (Z mirrored)
                I += (base + idx[t], base + idx[t + 2], base + idx[t + 1])

    # ---- write glTF binary ----
    gl = {'asset': {'version': '2.0', 'generator': 'Gothic-3-Android g3world.py'},
          'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0, 'name': 'world'}],
          'meshes': [{'primitives': []}], 'buffers': [], 'bufferViews': [], 'accessors': [],
          'materials': [], 'textures': [], 'images': [], 'samplers': [{'wrapS': 10497, 'wrapT': 10497}]}
    blob = bytearray()

    def view(data, target=None):
        while len(blob) % 4:
            blob.append(0)
        gl['bufferViews'].append(dict(buffer=0, byteOffset=len(blob), byteLength=len(data),
                                      **({'target': target} if target else {})))
        blob.extend(data)
        return len(gl['bufferViews']) - 1

    def accessor(vals, comp, typ, n, target, minmax=False):
        fmt = {5126: 'f', 5125: 'I'}[comp]
        v = view(struct.pack(f'<{len(vals)}{fmt}', *vals), target)
        acc = dict(bufferView=v, componentType=comp, count=n, type=typ)
        if minmax:
            k = {'VEC3': 3}[typ]
            acc['min'] = [min(vals[i::k]) for i in range(k)]
            acc['max'] = [max(vals[i::k]) for i in range(k)]
        gl['accessors'].append(acc)
        return len(gl['accessors']) - 1

    tex_count = 0
    for mat, (P, N, U, I) in batches.items():
        if not I:
            continue
        nv = len(P) // 3
        prim = {'attributes': {
            'POSITION': accessor(P, 5126, 'VEC3', nv, 34962, True),
            'NORMAL': accessor(N, 5126, 'VEC3', nv, 34962),
            'TEXCOORD_0': accessor(U, 5126, 'VEC2', nv, 34962)},
            'indices': accessor(I, 5125, 'SCALAR', len(I), 34963),
            'material': len(gl['materials'])}
        material = {'name': mat, 'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 0.9,
                                                          'baseColorFactor': [0.7, 0.7, 0.7, 1]}}
        png, cutoff = None, None
        if mat in mats and imgs:
            try:
                tex, cutoff = material_info(mats.get(mat))
                if tex and tex.lower() in imgs:
                    png = texture_png(imgs.get(tex.lower()))
            except Exception as e:
                print(f'  texture for {mat}: {e}')
        if png:
            gl['images'].append({'bufferView': view(png), 'mimeType': 'image/png'})
            gl['textures'].append({'source': len(gl['images']) - 1, 'sampler': 0})
            material['pbrMetallicRoughness'] = {'baseColorTexture': {'index': len(gl['textures']) - 1},
                                                'metallicFactor': 0.0, 'roughnessFactor': 0.9}
            if cutoff is not None:  # alpha-tested material (foliage, fences, ...)
                material['alphaMode'] = 'MASK'
                material['alphaCutoff'] = cutoff
            tex_count += 1
        gl['materials'].append(material)
        gl['meshes'][0]['primitives'].append(prim)

    for k in ('textures', 'images'):
        if not gl[k]:
            del gl[k]
    if 'textures' not in gl:
        del gl['samplers']
    while len(blob) % 4:
        blob.append(0)
    gl['buffers'].append({'byteLength': len(blob)})
    js = json.dumps(gl, separators=(',', ':')).encode()
    js += b' ' * (-len(js) % 4)
    with open(a.out, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob)))
        f.write(struct.pack('<II', len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack('<II', len(blob), 0x004E4942)); f.write(blob)

    print(f'placed {used} objects, {len(batches)} materials, {tex_count} textured -> {a.out}')
    if missing:
        print(f'{len(missing)} meshes not found (not .xcmsh or not extracted), e.g.:',
              ', '.join(list(missing)[:8]))
    if failed:
        print(f'{len(failed)} meshes failed to parse, e.g.:')
        for n, e in list(failed.items())[:8]:
            print(f'  {n}: {e}')


if __name__ == '__main__':
    main()
