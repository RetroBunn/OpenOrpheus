"""List the header and chunk directory of Orpheus data files (.vcx, .tts).

Usage: python tools/chunks.py orig/Language/00001/Brad.vcx [more files...]

See docs/formats.md for the layout this parses.
"""
import struct, sys


def wstr(d, a, b):
    return d[a:b].decode('utf-16le').split('\0', 1)[0]


def read_dir(d, base, count):
    """Read `count` 12-byte (tag, offset, size) directory entries starting at `base`."""
    out = []
    for i in range(count):
        tag = d[base + i * 12: base + i * 12 + 4].decode('ascii')
        off, size = struct.unpack_from('<II', d, base + i * 12 + 4)
        out.append((tag, off, size))
    return out


def dump(path):
    d = open(path, 'rb').read()
    total, = struct.unpack_from('<I', d, 0)
    fmt, lang, desc = wstr(d, 0x04, 0x24), wstr(d, 0x24, 0x34), wstr(d, 0x34, 0x74)
    engine, major, minor, count = struct.unpack_from('<HHII', d, 0x74)
    print(f"{path}: size field {total:#x} (file {len(d):#x}), format '{fmt}', "
          f"lang '{lang}', desc '{desc}', engine {engine}, version {major}.{minor:02d}, count={count}")
    if fmt == 'OrpheusUnit':
        # count = number of units; u32 unit offsets follow; each unit has its own directory
        for u in range(count):
            ubase, = struct.unpack_from('<I', d, 0x80 + u * 4)
            n, = struct.unpack_from('<I', d, ubase)
            print(f"  unit {u} @ {ubase:#x}: {n} chunks (offsets relative to unit)")
            for tag, off, size in read_dir(d, ubase + 4, n):
                print(f"    {tag}  @ {ubase + off:#010x}  size {size:#010x}")
    else:
        # count = number of chunks; directory at 0x80, offsets absolute
        for tag, off, size in read_dir(d, 0x80, count):
            print(f"  {tag}  @ {off:#010x}  size {size:#010x}")


for p in sys.argv[1:]:
    dump(p)
