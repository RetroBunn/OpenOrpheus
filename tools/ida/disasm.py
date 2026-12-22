"""Print the disassembly of functions (with their callees, optionally).

Headless usage (run against a copy; IDA writes its database next to the input):
    idat.exe -A -S"disasm.py out.txt [--depth N] [--lib] ADDR_OR_NAME ..." copy\\A3s.dll

--depth N also prints the functions they call, N levels deep. Library
functions (FLIRT-recognised CRT code) are followed only with --lib. Output is
working material only: do not commit it.
"""
import idautils, idc, ida_auto, ida_funcs, ida_name, idaapi

ida_auto.auto_wait()
args = idc.ARGV[1:]
out_path = args.pop(0)
depth, follow_lib = 0, False
if '--depth' in args:
    i = args.index('--depth'); depth = int(args[i + 1]); del args[i:i + 2]
if '--lib' in args:
    args.remove('--lib'); follow_lib = True


def resolve(tok):
    try:
        return int(tok, 16)
    except ValueError:
        ea = ida_name.get_name_ea(idaapi.BADADDR, tok)
        if ea == idaapi.BADADDR:
            raise SystemExit(f"unknown name {tok}")
        return ea


with open(out_path, 'w', encoding='utf-8') as out:
    queue, seen = [(resolve(a), 0) for a in args], set()
    while queue:
        ea, d = queue.pop(0)
        f = ida_funcs.get_func(ea)
        if not f or f.start_ea in seen:
            continue
        seen.add(f.start_ea)
        lib = ' [lib]' if f.flags & ida_funcs.FUNC_LIB else ''
        out.write(f"; ===== {idc.get_func_name(f.start_ea)} @ {f.start_ea:#x}{lib} (depth {d}) =====\n")
        for h in idautils.FuncItems(f.start_ea):
            out.write(f"{h:#x}  {idc.GetDisasm(h)}\n")
            if d < depth:
                for x in idautils.CodeRefsFrom(h, False):
                    g = ida_funcs.get_func(x)
                    if g and g.start_ea == x and (follow_lib or not (g.flags & ida_funcs.FUNC_LIB)):
                        queue.append((x, d + 1))
        out.write("\n")
idc.qexit(0)
