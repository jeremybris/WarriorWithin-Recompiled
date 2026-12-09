"""Print an XBE's header, sections, library versions and kernel imports."""
import hashlib
import struct
import sys

ENTRY_RETAIL, ENTRY_DEBUG = 0xA8FC57AB, 0x94859D4B
THUNK_RETAIL, THUNK_DEBUG = 0x5B6D40B6, 0xEFB1F152


def main():
    data = open(sys.argv[1], "rb").read()
    assert data[:4] == b"XBEH", "not an XBE"
    u32 = lambda off: struct.unpack_from("<I", data, off)[0]
    base = u32(0x104)

    def sec_for(va):
        for s in sections:
            if s["va"] <= va < s["va"] + s["vsize"]:
                return s
        return None

    def at(va):
        """file offset for a virtual address (header or section)"""
        if va - base < u32(0x108):
            return va - base
        s = sec_for(va)
        return s["raw"] + (va - s["va"])

    nsec, sec_ptr = u32(0x11C), u32(0x120) - base
    sections = []
    for i in range(nsec):
        flags, va, vsize, raw, rsize, name_va = struct.unpack_from("<6I", data, sec_ptr + i * 0x38)
        n = name_va - base
        name = data[n:data.index(b"\0", n)].decode("latin-1")
        sections.append(dict(name=name, flags=flags, va=va, vsize=vsize, raw=raw, rsize=rsize))

    entry = u32(0x128) ^ ENTRY_RETAIL
    thunk = u32(0x158) ^ THUNK_RETAIL
    kind = "retail"
    if not sec_for(entry):
        entry, thunk, kind = u32(0x128) ^ ENTRY_DEBUG, u32(0x158) ^ THUNK_DEBUG, "debug"

    cert = u32(0x118) - base
    title_id = u32(cert + 8)
    title = data[cert + 0xC:cert + 0xC + 80].decode("utf-16-le").rstrip("\0")
    region, = struct.unpack_from("<I", data, cert + 0xA0)

    print(f"sha256      {hashlib.sha256(data).hexdigest()}")
    print(f"title       {title!r}  id {title_id:08X}  region {region:#x}  ({kind})")
    print(f"base        {base:#x}  image size {u32(0x10C):#x}")
    print(f"entry       {entry:#x}  kernel thunk {thunk:#x}")
    print(f"tls dir     {u32(0x154):#x}")
    print("\nsections:")
    for s in sections:
        f = s["flags"]
        tags = "".join(c for c, b in (("W", 1), ("P", 2), ("X", 4), ("I", 8)) if f & b)
        print(f"  {s['name']:<10} va {s['va']:08X} vsize {s['vsize']:8X} raw {s['raw']:8X} rsize {s['rsize']:8X} {tags}")

    nlib, lib_ptr = u32(0x160), u32(0x164) - base
    print("\nlibraries:")
    for i in range(nlib):
        name, major, minor, build, flags = struct.unpack_from("<8sHHHH", data, lib_ptr + i * 16)
        print(f"  {name.rstrip(b'\0').decode():<10} {major}.{minor}.{build}  qfe {flags & 0x1FFF}  approved {(flags >> 13) & 3}  debug {flags >> 15}")

    off = at(thunk)
    ords = []
    while True:
        v = u32(off)
        if v == 0:
            break
        ords.append(v & 0x7FFFFFFF)
        off += 4
    print(f"\nkernel imports ({len(ords)}): {' '.join(str(o) for o in sorted(ords))}")


if __name__ == "__main__":
    main()
