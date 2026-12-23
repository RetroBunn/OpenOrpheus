"""Write src/engine/data.c: the original's constant data, which a standalone
engine needs without A3s.dll, extracted from orig/A3s.dll (Orpheus 3.06).

    python tools/extract_data.py orig/A3s.dll src/engine/data.c

The default source and the tracks' defaults, the unit parameters a unit
starts from, the unit search's block around the blank segment with the
product's defaults after it, and the prompts' and languages' English texts.
orig_compare's `data` test checks the result against the original's memory.
"""
import struct
import sys

IMAGE_BASE = 0x23400000


def load(path):
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    opt = struct.unpack_from("<H", d, pe + 20)[0]
    secs = []
    for k in range(nsec):
        o = pe + 24 + opt + 40 * k
        vsize, va, rawsize, raw = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, vsize, raw, rawsize))
    return d, secs


def reader(d, secs):
    def at(va, n):
        rva = va - IMAGE_BASE
        for sva, vsize, raw, rawsize in secs:
            if sva <= rva < sva + max(vsize, rawsize):
                o = rva - sva
                return d[raw + o: raw + o + n] if o + n <= rawsize else d[raw + o: raw + rawsize] + bytes(o + n - rawsize)
        raise ValueError(hex(va))
    return at


def wstr(at, va):
    out = []
    while True:
        c = struct.unpack("<H", at(va + 2 * len(out), 2))[0]
        if c == 0:
            return out
        out.append(c)


def words(vals, per=12):
    lines = []
    for i in range(0, len(vals), per):
        lines.append("    " + ", ".join(str(v) for v in vals[i:i + per]) + ",")
    return "\n".join(lines)


def text_comment(cs):
    s = "".join(chr(c) if 32 <= c < 127 and c not in (0x2A, 0x2F) else "?" for c in cs)
    return s


def main():
    d, secs = load(sys.argv[1])
    at = reader(d, secs)
    h16 = lambda va, n: list(struct.unpack("<%dh" % n, at(va, 2 * n)))
    u16 = lambda va, n: list(struct.unpack("<%dH" % n, at(va, 2 * n)))
    i32 = lambda va: struct.unpack("<i", at(va, 4))[0]
    u8 = lambda va, n: list(at(va, n))
    out = []
    w = out.append
    w("/* The original's constant data (Orpheus 3.06, A3s.dll), for an engine that")
    w(" * runs without it. Written by tools/extract_data.py; orig_compare's `data`")
    w(" * test checks it against the original's memory. Do not edit by hand. */")
    w('#include "engine/data.h"')
    w("")
    w("#include <stddef.h>")
    w("")
    # the tracks' defaults
    w("/* A3s.dll 0x23451338: the formant tracks' default unit record */")
    w("const oo_track_rec oo_data_track_defaults = {")
    v = h16(0x23451338, 66)
    w("    %d," % v[0])
    for k in range(5):
        w("    {%s}," % ", ".join(str(x) for x in v[1 + 13 * k: 14 + 13 * k]))
    w("};")
    w("")
    # the default source
    src = struct.unpack("<4hI", at(0x23451A30, 12))
    pulse_va = src[4]
    w("/* A3s.dll 0x%08X: the default source's pulse; 0x23451A30, the source */" % pulse_va)
    w("static const int16_t pulse[%d] = {" % src[0])
    w(words(h16(pulse_va, src[0])))
    w("};")
    w("const oo_source oo_data_default_source = {%d, %d, %d, %d, pulse};" % src[:4])
    w("")
    w("/* A3s.dll 0x23451A3C: the default source's 18 steps */")
    w("const int16_t oo_data_default_shape[18] = {")
    w(words(h16(0x23451A3C, 18)))
    w("};")
    w("")
    w("/* A3s.dll 0x23451AD0: the 15 unit parameters before a unit's */")
    w("const int16_t oo_data_default_params[15] = {")
    w(words(h16(0x23451AD0, 15), 15))
    w("};")
    w("")
    # the search's block and the product's defaults
    b = 0x23451DF4
    w("/* A3s.dll 0x23451DF4 to 0x234523BB, one block: the unit search steps off the")
    w(" * blank segment onto the 56 bytes either side of it, into the product's")
    w(" * defaults. */")
    w("const oo_data_block oo_data_search_block = {")
    w("    {%s}," % ", ".join(str(x) for x in u16(b, 12)))
    w("    {%s}," % ", ".join(str(x) for x in u8(b + 0x18, 8)))
    u = at(b + 0x20, 36)
    uv = struct.unpack("<h15hHH", u)
    w("    {%d, {%s}, %d, %d}," % (uv[0], ", ".join(str(x) for x in uv[1:16]), uv[16], uv[17]))
    sg = at(b + 0x44, 56)
    code = struct.unpack_from("<H", sg, 0)[0]
    unk02 = list(sg[2:4])
    params = list(struct.unpack_from("<12H", sg, 4))
    w1c, dur = struct.unpack_from("<HH", sg, 0x1C)
    unk20 = list(sg[0x20:0x2C])
    unit, link, cnt = struct.unpack_from("<iih", sg, 0x2C)
    unk36 = list(sg[0x36:0x38])
    w("    {%d, {%s}, {%s}, %d, %d, {%s}, %d, %d, %d, {%s}}," % (
        code, ", ".join(map(str, unk02)), ", ".join(map(str, params)), w1c, dur, ", ".join(map(str, unk20)), unit,
        link, cnt, ", ".join(map(str, unk36))))
    p = b + 0x7C
    def warr(va, n):
        vals = u16(va, n)
        while len(vals) > 1 and vals[-1] == 0:  # C fills the rest with zeros
            vals.pop()
        return "{" + ", ".join(str(x) for x in vals) + "}"
    w("    {")
    w("        %s, /* %s */" % (warr(p, 128), text_comment([c for c in u16(p, 128) if c][:40])))
    w("        %s," % warr(p + 0x100, 16))
    w("        %s," % warr(p + 0x120, 10))
    w("        %s," % warr(p + 0x134, 260))
    w("        %d, %d, %d, %d," % tuple(struct.unpack("<4i", at(p + 0x33C, 16))))
    w("        %s," % warr(p + 0x34C, 128))
    w("        %s," % warr(p + 0x44C, 128))
    w("    },")
    w("};")
    w("")
    # the prompts' texts
    names = {}
    def name_of(va, kind, k):
        if not va:
            return "NULL"
        key = (va,)
        if key not in names:
            cs = wstr(at, va)
            n = "s%d" % len(names)
            names[key] = (n, cs)
        return names[key][0]
    rows = []
    for t, base in enumerate((0x23450050, 0x23450550)):
        for k in range(160):
            kva, tva = struct.unpack("<II", at(base + 8 * k, 8))
            rows.append((name_of(kva, "k", k), name_of(tva, "t", k)))
    w("/* The texts the prompts' table points at (A3s.dll's .rdata) */")
    for (va,), (n, cs) in sorted(names.items(), key=lambda e: int(e[1][0][1:])):
        w("static const uint16_t %s[%d] = {%s}; /* %s */" % (n, len(cs) + 1, ", ".join(str(c) for c in cs + [0]),
                                                            text_comment(cs)))
    w("")
    w("/* A3s.dll 0x23450050: the 160 messages, then the 160 languages' names (0x23450550) */")
    w("const oo_prompt oo_data_prompts[320] = {")
    for kn, tn in rows:
        w("    {%s, %s}," % (kn, tn))
    w("};")
    w("")
    w("/* A3s.dll 0x234523BC: the volume each tick passes to a channel, percent */")
    w("const int32_t oo_data_tick_volume = %d;" % i32(0x234523BC))
    open(sys.argv[2], "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
