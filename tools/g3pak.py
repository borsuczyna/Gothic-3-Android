#!/usr/bin/env python3
"""Gothic 3 (Genome) .pak reader / extractor.

Format (G3V0), reverse-engineered from Strings.pak:
  Header (48 B):
    u32 version (0)  | char[4] "G3V0" | u32 revision | u32 encryption
    u32 compression  | u32 reserved
    u64 offsetFiles  | u64 offsetRoot  | u64 volumeSize
  Entry (file or folder), starting at offsetRoot with the root folder:
    u64 timeCreated, timeAccessed, timeModified (Windows FILETIME)
    u64 size (0)
    u32 attributes (0x10 = directory)
    folder: str name (relative path, e.g. "Editor/"),
            u32 folderCount, folders..., u32 fileCount, files...
    file:   u64 offset, u64 sizeStored, u64 sizeRaw,
            u32 encryption, u32 compression (0 = none, 2 = zlib),
            str name (relative path), str sourcePath (original build path)
  str = u32 length (without NUL), then bytes + NUL (nothing if length 0)
"""
import struct, sys, zlib, os, datetime, re, mmap

DIR = 0x10


class Reader:
    def __init__(self, data, pos=0):
        self.d, self.p = data, pos

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]; self.p += 4; return v

    def u64(self):
        v = struct.unpack_from("<Q", self.d, self.p)[0]; self.p += 8; return v

    def str(self):
        n = self.u32()
        if n == 0:
            return ""
        s = self.d[self.p:self.p + n].decode("cp1252", "replace"); self.p += n + 1
        return s


def filetime(ft):
    if not ft:
        return None
    return datetime.datetime(1601, 1, 1) + datetime.timedelta(microseconds=ft // 10)


def read_entry(r, parent, out):
    times = (r.u64(), r.u64(), r.u64())
    r.u64()  # size, unused
    attr = r.u32()
    if attr & DIR:
        r.str()
        for _ in range(r.u32()):  # subfolders
            read_entry(r, parent, out)
        for _ in range(r.u32()):  # files
            read_entry(r, parent, out)
    else:
        off, stored, raw = r.u64(), r.u64(), r.u64()
        enc, comp = r.u32(), r.u32()
        name, path = r.str(), r.str()
        out.append(dict(name=name, offset=off,
                        stored=stored, raw=raw, enc=enc, comp=comp,
                        modified=filetime(times[2]), attr=attr))


def open_pak(path):
    with open(path, "rb") as f:  # memory-mapped: large archives are not loaded at once
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    ver, magic, rev, enc, comp, _res, off_files, off_root, vol = \
        struct.unpack_from("<I4sIIIIQQQ", data, 0)
    if magic != b"G3V0":
        raise ValueError(f"not a G3 pak (magic {magic!r})")
    files = []
    read_entry(Reader(data, off_root), "", files)
    return data, files


def extract(data, e):
    blob = bytes(data[e["offset"]:e["offset"] + e["stored"]])
    if e["enc"]:
        raise NotImplementedError("encrypted entry")
    if e["comp"] == 2:
        blob = zlib.decompress(blob)
    elif e["comp"] != 0:
        raise NotImplementedError(f"compression {e['comp']}")
    assert len(blob) == e["raw"], (e["name"], len(blob), e["raw"])
    return blob


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: g3pak.py file.pak [outdir] [regex filter]")
    data, files = open_pak(sys.argv[1])
    if len(sys.argv) > 3:
        rx = re.compile(sys.argv[3], re.I)
        files = [e for e in files if rx.search(e["name"])]
    for e in files:
        c = {0: "raw", 2: "zlib"}.get(e["comp"], e["comp"])
        print(f"{e['raw']:>10}  {e['stored']:>9}  {c:<4}  {e['modified']:%Y-%m-%d}  {e['name']}")
    if len(sys.argv) > 2:
        for e in files:
            dst = os.path.join(sys.argv[2], e["name"])
            os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
            open(dst, "wb").write(extract(data, e))
        print(f"extracted {len(files)} files to {sys.argv[2]}")


if __name__ == "__main__":
    main()
