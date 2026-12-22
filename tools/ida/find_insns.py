"""List instructions whose disassembly matches a regex, with their function.

Headless usage (run against a copy; IDA writes its database next to the input):
    idat.exe -A -S"find_insns.py out.txt REGEX [REGEX ...]" copy\\A3s.dll

Example: find_insns.py out.txt "^f(n)?init" "\\+1C0h\\]"
"""
import re, idautils, idc, ida_auto, ida_funcs

ida_auto.auto_wait()
out_path, *pats = idc.ARGV[1:]
regs = [re.compile(p, re.I) for p in pats]
with open(out_path, 'w', encoding='utf-8') as out:
    for fea in idautils.Functions():
        f = ida_funcs.get_func(fea)
        lib = ' [lib]' if f.flags & ida_funcs.FUNC_LIB else ''
        for h in idautils.FuncItems(fea):
            text = idc.GetDisasm(h)
            for r in regs:
                if r.search(text):
                    out.write(f"{h:#x}  {idc.get_func_name(fea)}{lib}:  {text}\n")
                    break
idc.qexit(0)
