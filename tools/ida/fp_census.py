"""Count x87 vs SSE instructions in non-library functions.

Used to confirm that A3s.dll does its floating-point maths on x87 (it does:
~1800 x87 instructions, no SSE arithmetic; IDA's 'movsd' hits are the string
instruction, not the SSE one).

Headless usage (run against a copy, IDA writes its database next to the input):
    idat.exe -A -S"fp_census.py out.txt" copy\\A3s.dll
"""
import idautils, idc, ida_funcs, ida_auto, collections
ida_auto.auto_wait()
x87 = collections.Counter(); sse = collections.Counter()
fx87 = set(); fsse = set(); nfunc = 0; nlib = 0
SSE = ('movss','movsd','addss','addsd','subss','subsd','mulss','mulsd','divss','divsd','sqrtss','sqrtsd','cvtsi2sd','cvtsi2ss','cvttsd2si','cvttss2si','cvtsd2si','cvtss2sd','cvtsd2ss','comisd','comiss','ucomisd','ucomiss','movapd','movaps','movupd','xorps','xorpd','andpd','andps','unpcklpd','cvtdq2pd','movq','movdqa')
for fea in idautils.Functions():
    f = ida_funcs.get_func(fea); nfunc += 1
    if f.flags & ida_funcs.FUNC_LIB: nlib += 1; continue
    for h in idautils.FuncItems(fea):
        m = idc.print_insn_mnem(h)
        if m.startswith('f') and m not in ('fwait',):
            x87[m] += 1; fx87.add(fea)
        elif m in SSE:
            sse[m] += 1; fsse.add(fea)
out = open(idc.ARGV[1], 'w')
out.write(f"functions={nfunc} lib={nlib}\n")
out.write(f"x87 insns={sum(x87.values())} in {len(fx87)} funcs: {x87.most_common(15)}\n")
out.write(f"sse insns={sum(sse.values())} in {len(fsse)} funcs: {sse.most_common(15)}\n")
out.write("sse funcs: " + ", ".join(f"{e:#x}:{idc.get_func_name(e)}" for e in sorted(fsse)) + "\n")
out.close()
idc.qexit(0)
