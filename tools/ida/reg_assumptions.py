"""Find callers that assume a callee leaves eax / ecx / edx unchanged.

The original was built with whole-program optimisation, so the compiler knew
which registers each internal function leaves alone, and callers may rely on
it (for example, not reloading ecx after a call). A C replacement patched in
by the hybrid build follows the normal convention and may change eax, ecx and
edx. This script checks every call site of the given functions: after the
call returns, does any path read eax, ecx or edx before writing it?

Headless usage (run against a copy; IDA writes its database next to the input):
    idat.exe -A -S"reg_assumptions.py out.txt FUNC[:ret] ..." copy\\A3s.dll

FUNC is an address or name. Append ":ret" if the function returns a value in
eax (then eax is expected to change). Paths are followed through branches up
to 60 instructions; they stop at the next call, return or indirect jump.
Partial writes (al, cx...) count as writes. A direct call counts as reading
the callee's own register arguments (found the same way, from its entry).
"""
import re
import idautils, idc, ida_auto, ida_funcs, ida_ua, ida_name, idaapi

ida_auto.auto_wait()
args = idc.ARGV[1:]
out_path = args.pop(0)

REGS = {
    'eax': ('eax', 'ax', 'al', 'ah'),
    'ecx': ('ecx', 'cx', 'cl', 'ch'),
    'edx': ('edx', 'dx', 'dl', 'dh'),
}
CF_USE = [idaapi.CF_USE1, idaapi.CF_USE2, idaapi.CF_USE3, idaapi.CF_USE4]
CF_CHG = [idaapi.CF_CHG1, idaapi.CF_CHG2, idaapi.CF_CHG3, idaapi.CF_CHG4]


def which(name):
    name = name.lower()
    for r, names in REGS.items():
        if name in names:
            return r
    return None


def regs_in(text):
    found = set()
    for tok in re.findall(r'\b[a-z]{2,3}\b', text.lower()):
        r = which(tok)
        if r:
            found.add(r)
    return found


# IDA x86 register numbers: 0-7 = (e)ax, (e)cx, (e)dx, ...; 16-23 = al cl dl bl ah ch dh bh
REG_NUM = {0: 'eax', 1: 'ecx', 2: 'edx', 16: 'eax', 17: 'ecx', 18: 'edx', 20: 'eax', 21: 'ecx', 22: 'edx'}


def use_def(ea):
    insn = ida_ua.insn_t()
    if not ida_ua.decode_insn(insn, ea):
        return set(), set(), 'bad'
    mnem = idc.print_insn_mnem(ea).lower()
    feat = insn.get_canon_feature()
    uses, defs = set(), set()
    for i in range(4):
        op = insn.ops[i]
        if op.type == idaapi.o_void:
            break
        text = idc.print_operand(ea, i)
        if op.type == idaapi.o_reg:
            # by number, not text: implicit operands (one-operand imul's eax) print as ''
            r = REG_NUM.get(op.reg)
            if r:
                if feat & CF_USE[i]:
                    uses.add(r)
                if feat & CF_CHG[i]:
                    defs.add(r)
        elif op.type in (idaapi.o_phrase, idaapi.o_displ, idaapi.o_mem):
            uses |= regs_in(text)  # address registers are read
    # xor r, r / sub r, r define without a real read
    if mnem in ('xor', 'sub') and idc.print_operand(ea, 0) == idc.print_operand(ea, 1) and insn.ops[0].type == idaapi.o_reg:
        uses.discard(which(idc.print_operand(ea, 0)))
    # implicit operands
    if mnem in ('cdq', 'cwd'):
        uses.add('eax'); defs.add('edx')
    # one-operand mul/imul/div/idiv: IDA shows the implicit eax as an unprinted first operand
    if mnem in ('mul', 'imul', 'div', 'idiv') and (insn.ops[1].type == idaapi.o_void or idc.print_operand(ea, 0) == ''):
        uses.add('eax'); defs |= {'eax', 'edx'}
        if mnem in ('div', 'idiv'):
            uses.add('edx')
    if mnem.startswith(('rep', 'loop')) or 'rep' in idc.GetDisasm(ea).split()[0]:
        uses.add('ecx'); defs.add('ecx')
    if mnem.startswith(('stos', 'scas')):
        uses.add('eax')
    if mnem.startswith('lods'):
        defs.add('eax')
    if mnem in ('sahf',):
        uses.add('eax')
    if mnem in ('fnstsw', 'fstsw') and 'ax' in idc.print_operand(ea, 0):
        defs.add('eax')
    if mnem == 'xchg':
        pass  # both operands are CF_USE|CF_CHG
    return uses, defs, mnem


_live_in_cache = {}


def live_in(func_ea):
    """Registers among eax/ecx/edx that a function reads before writing them
    (its register arguments, e.g. ecx for __thiscall)."""
    if func_ea in _live_in_cache:
        return _live_in_cache[func_ea]
    _live_in_cache[func_ea] = set()  # break recursion
    regs = {r for r, _ in scan(func_ea, {'eax', 'ecx', 'edx'}, follow_calls=False)}
    _live_in_cache[func_ea] = regs
    return regs


def call_uses(ea):
    """Registers a call instruction passes implicitly (the callee's register arguments)."""
    if idc.get_operand_type(ea, 0) not in (idaapi.o_near, idaapi.o_far):
        return set()
    target = idc.get_operand_value(ea, 0)
    f = ida_funcs.get_func(target)
    if not f or f.start_ea != target or (f.flags & ida_funcs.FUNC_LIB):
        return set()
    return live_in(target)


def scan(start, live, follow_calls=True):
    """(register, address) pairs read before being written, from `start` on.
    With follow_calls=False (a callee's own entry), `push reg` is not a read:
    functions save registers that way (some even save edx)."""
    hits = []
    seen = set()
    stack = [(start, frozenset(live), 0)]
    while stack:
        ea, undefined, depth = stack.pop()
        if ea == idaapi.BADADDR or depth > 60 or (ea, undefined) in seen or not undefined:
            continue
        seen.add((ea, undefined))
        uses, defs, mnem = use_def(ea)
        if mnem == 'call' and follow_calls:
            uses = uses | call_uses(ea)
        if mnem == 'push' and not follow_calls:
            uses = set()
        for r in uses & undefined:
            hits.append((r, ea))
        undefined = undefined - defs - {r for r, _ in hits}
        if mnem in ('call', 'retn', 'ret', 'bad') or mnem.startswith('ret'):
            continue
        refs = [x for x in idautils.CodeRefsFrom(ea, True)]
        if mnem == 'jmp':
            if idc.get_operand_type(ea, 0) not in (idaapi.o_near, idaapi.o_far):
                continue  # indirect
        for x in refs:
            stack.append((x, undefined, depth + 1))
    return hits


def check_site(call_ea, live):
    """Return (register, read address) pairs read before being written after the call."""
    return scan(idc.next_head(call_ea, idaapi.BADADDR), live)


with open(out_path, 'w') as out:
    total = 0
    for a in args:
        returns = a.endswith(':ret')
        tok = a[:-4] if returns else a
        try:
            ea = int(tok, 16)
        except ValueError:
            ea = ida_name.get_name_ea(idaapi.BADADDR, tok)
        live = {'ecx', 'edx'} | (set() if returns else {'eax'})
        sites = [x for x in idautils.CodeRefsTo(ea, False) if idc.print_insn_mnem(x) == 'call']
        found = []
        for site in sites:
            for r, at in check_site(site, live):
                found.append((site, r, at))
        total += len(found)
        out.write(f"{idc.get_func_name(ea) or hex(ea)} ({ea:#x}), {len(sites)} call sites, "
                  f"expects changed: {'eax' if returns else 'nothing'}: "
                  f"{'OK' if not found else str(len(found)) + ' ASSUMPTIONS'}\n")
        for site, r, at in found:
            out.write(f"    call at {site:#x} in {idc.get_func_name(site)}: {r} read at {at:#x}: {idc.GetDisasm(at)}\n")
    out.write(f"total assumptions: {total}\n")
idc.qexit(0)
