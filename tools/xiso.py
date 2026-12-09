"""Minimal XDVDFS (Xbox ISO) lister/extractor.

usage: xiso.py list <iso>
       xiso.py extract <iso> <outdir> [glob ...]   (no globs = everything)
"""
import fnmatch
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# XGD1 game partition offsets (redump-style full images) plus 0 for plain xiso
BASES = (0, 0x18300000, 0xFD90000, 0x2080000)


def find_base(f):
    for base in BASES:
        f.seek(base + 32 * SECTOR)
        if f.read(20) == MAGIC:
            return base
    raise SystemExit("not an XDVDFS image")


def walk(f, base, dir_sector, dir_size, prefix=""):
    if dir_size == 0:
        return
    f.seek(base + dir_sector * SECTOR)
    table = f.read(dir_size)
    stack = [0]
    seen = set()
    while stack:
        off = stack.pop()
        if off in seen or off + 14 > len(table):
            continue
        seen.add(off)
        left, right, sector, size, attr, nlen = struct.unpack_from("<HHIIBB", table, off)
        if left == 0xFFFF:
            continue
        name = table[off + 14:off + 14 + nlen].decode("latin-1")
        if left:
            stack.append(left * 4)
        if right:
            stack.append(right * 4)
        path = prefix + name
        if attr & 0x10:
            yield path + "/", sector, size, True
            yield from walk(f, base, sector, size, path + "/")
        else:
            yield path, sector, size, False


def entries(f):
    base = find_base(f)
    f.seek(base + 32 * SECTOR + 20)
    root_sector, root_size = struct.unpack("<II", f.read(8))
    return base, sorted(walk(f, base, root_sector, root_size), key=lambda e: e[0].lower())


def main():
    cmd, iso = sys.argv[1], sys.argv[2]
    with open(iso, "rb") as f:
        base, ents = entries(f)
        if cmd == "list":
            total = 0
            for path, _sector, size, is_dir in ents:
                if not is_dir:
                    total += size
                    print(f"{size:>12}  {path}")
            print(f"{total:>12}  TOTAL ({sum(1 for e in ents if not e[3])} files)")
            return
        out = sys.argv[3]
        globs = sys.argv[4:]
        for path, sector, size, is_dir in ents:
            if globs and not any(fnmatch.fnmatch(path.lower(), g.lower()) for g in globs):
                continue
            dest = os.path.join(out, path.replace("/", os.sep))
            if is_dir:
                os.makedirs(dest, exist_ok=True)
                continue
            os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
            f.seek(base + sector * SECTOR)
            with open(dest, "wb") as o:
                left = size
                while left:
                    chunk = f.read(min(left, 1 << 22))
                    if not chunk:
                        raise SystemExit(f"short read in {path}")
                    o.write(chunk)
                    left -= len(chunk)
            print(f"extracted {path} ({size})")


if __name__ == "__main__":
    main()
