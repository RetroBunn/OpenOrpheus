"""Dump PE32 headers, Rich header, exports and imports. No dependencies.

Usage: python tools/peinfo.py orig/A3s.dll
"""
import struct, sys, datetime

data = open(sys.argv[1], 'rb').read()
u16 = lambda o: struct.unpack_from('<H', data, o)[0]
u32 = lambda o: struct.unpack_from('<I', data, o)[0]

pe = u32(0x3c)
assert data[pe:pe+4] == b'PE\0\0'
coff = pe + 4
nsec = u16(coff + 2)
ts = u32(coff + 4)
optsz = u16(coff + 16)
chars = u16(coff + 18)
opt = coff + 20
print(f"Timestamp: {ts:#x} = {datetime.datetime.utcfromtimestamp(ts)} UTC")
print(f"Characteristics: {chars:#x}")
magic = u16(opt)
print(f"Linker: {data[opt+2]}.{data[opt+3]}")
entry = u32(opt + 16)
imagebase = u32(opt + 28)
print(f"ImageBase: {imagebase:#x}  Entry RVA: {entry:#x}")
print(f"OS ver: {u16(opt+40)}.{u16(opt+42)}  Subsys ver: {u16(opt+48)}.{u16(opt+50)}")
ndd = u32(opt + 92)
dd = [(u32(opt + 96 + i*8), u32(opt + 100 + i*8)) for i in range(ndd)]

secs = []
so = opt + optsz
print("\nSections:")
for i in range(nsec):
    o = so + i*40
    name = data[o:o+8].rstrip(b'\0').decode()
    vsz, va, rsz, rptr = u32(o+8), u32(o+12), u32(o+16), u32(o+20)
    secs.append((name, va, vsz, rptr, rsz))
    print(f"  {name:8} VA={va:#08x} VSize={vsz:#08x} Raw={rptr:#08x} RawSize={rsz:#08x} chars={u32(o+36):#x}")

def rva2off(rva):
    for n, va, vsz, rp, rs in secs:
        if va <= rva < va + max(vsz, rs):
            return rva - va + rp
    return None

def cstr(off):
    e = data.index(b'\0', off)
    return data[off:e].decode('latin1')

# Rich header
rich = data.find(b'Rich', 0, pe)
if rich > 0:
    key = u32(rich + 4)
    dans = None
    for o in range(0x80, rich, 4):
        if u32(o) ^ key == 0x536e6144:
            dans = o; break
    print("\nRich header (prodid, build, count):")
    o = dans + 16
    while o < rich:
        a = u32(o) ^ key; c = u32(o+4) ^ key
        print(f"  prodid={a>>16:#06x} build={a & 0xffff:5d} count={c}")
        o += 8

# Exports
erva, esz = dd[0]
if erva:
    eo = rva2off(erva)
    name = cstr(rva2off(u32(eo + 12)))
    base = u32(eo + 16); nfn = u32(eo + 20); nnames = u32(eo + 24)
    aof = rva2off(u32(eo + 28)); aon = rva2off(u32(eo + 32)); aoo = rva2off(u32(eo + 36))
    print(f"\nExports of {name}: {nfn} functions, {nnames} names")
    for i in range(nnames):
        n = cstr(rva2off(u32(aon + i*4)))
        ordi = u16(aoo + i*2)
        print(f"  ord {ordi+base:3d}  RVA {u32(aof + ordi*4):#08x}  {n}")

# Imports
irva, isz = dd[1]
if irva:
    io = rva2off(irva)
    print("\nImports:")
    while True:
        oft, _, _, nm, ft = struct.unpack_from('<5I', data, io)
        if nm == 0: break
        dll = cstr(rva2off(nm))
        thunk = rva2off(oft or ft)
        names = []
        while True:
            t = u32(thunk)
            if t == 0: break
            if t & 0x80000000:
                names.append(f"#{t & 0xffff}")
            else:
                names.append(cstr(rva2off(t) + 2))
            thunk += 4
        print(f"  {dll} ({len(names)}): " + ", ".join(names))
        io += 20

# Strings summary
import re
strs = re.findall(rb'[\x20-\x7e]{6,}', data)
print(f"\n{len(strs)} ASCII strings (>=6 chars)")
wstrs = re.findall(rb'(?:[\x20-\x7e]\x00){5,}', data)
print(f"{len(wstrs)} UTF-16 strings (>=5 chars)")
