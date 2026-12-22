"""Decompile functions with Hex-Rays and write the pseudocode to a file.

Headless usage (run against a copy; IDA writes its database next to the input):
    idat.exe -A -S"decompile.py out.c [--depth N] ADDR_OR_NAME ..." copy\\A3s.dll

With --depth N, also decompiles the functions they call, N levels deep
(library functions are skipped). Output is working material only: do not
commit it.
"""
import idautils, idc, ida_auto, ida_hexrays, ida_funcs, ida_name, ida_xref, idaapi

ida_auto.auto_wait()
args = idc.ARGV[1:]
out_path = args.pop(0)
depth = 0
if '--depth' in args:
    i = args.index('--depth')
    depth = int(args[i + 1])
    del args[i:i + 2]


def resolve(tok):
    try:
        return int(tok, 16)
    except ValueError:
        ea = ida_name.get_name_ea(idaapi.BADADDR, tok)
        if ea == idaapi.BADADDR:
            raise SystemExit(f"unknown name {tok}")
        return ea


def callees(ea):
    f = ida_funcs.get_func(ea)
    res = []
    for h in idautils.FuncItems(f.start_ea):
        for x in idautils.CodeRefsFrom(h, False):
            g = ida_funcs.get_func(x)
            if g and g.start_ea == x and not (g.flags & ida_funcs.FUNC_LIB):
                res.append(x)
    return res


out = open(out_path, 'w', encoding='utf-8')
if not ida_hexrays.init_hexrays_plugin():
    out.write("NO HEXRAYS\n")
    idc.qexit(1)

queue = [(resolve(a), 0) for a in args]
seen = set()
while queue:
    ea, d = queue.pop(0)
    f = ida_funcs.get_func(ea)
    if not f or f.start_ea in seen:
        continue
    ea = f.start_ea
    seen.add(ea)
    try:
        out.write(f"// ===== {idc.get_func_name(ea)} @ {ea:#x} (depth {d}) =====\n")
        out.write(str(ida_hexrays.decompile(ea)) + "\n\n")
    except Exception as e:
        out.write(f"// FAILED: {e}\n\n")
    if d < depth:
        queue.extend((c, d + 1) for c in callees(ea))
out.close()
idc.qexit(0)
