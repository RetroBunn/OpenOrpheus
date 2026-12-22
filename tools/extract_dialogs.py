"""The dialogs (and menus and accelerators) of Orpheus 3.06's configuration
program and exceptions editor, as resource source for OpenOConfig.exe and
OpenOExn.dll, and a check that the built programs carry them unchanged.

    python tools/extract_dialogs.py oconfig orig/oconfig.exe platform/windows/openoconfig/dialogs.rc
    python tools/extract_dialogs.py orpexn orig/OrpExn.dll platform/windows/openoexn/dialogs.rc
    python tools/extract_dialogs.py --check oconfig orig/oconfig.exe build/x86/Release/OpenOConfig.exe
    python tools/extract_dialogs.py --check orpexn orig/OrpExn.dll build/x86/Release/OpenOExn.dll
    python tools/extract_dialogs.py prompts orig/OrpExn.dll platform/windows/openoexn/prompts.c

The templates are written with their styles as numbers, so that the resource
compiler gives back the same bytes; --check compares every resource the .rc
holds with the original's, byte for byte. From Oconfig.exe the Activation
page (139) and the demonstration's end (ENDINGDEMO) are left out: OpenOrpheus
has no activation. Its Audio and Advanced pages (3114, 3115) are OpenOrpheus's
own, in platform/windows/openoconfig/pages.rc (the user's choice): they are
left out of dialogs.rc, and --check names them without comparing them. The
texts start with "z" or "x": the programs set them from their prompts at run
time.
"""
import struct
import sys

import pefile

PROGRAMS = {
    'oconfig': dict(title="Oconfig.exe 3.06", dialogs=[3112, 3113, 3114, 3115, 3116, 3124], menus=[], accelerators=[],
                    names={3112: 'the About page', 3113: 'the Languages page', 3114: 'the Audio page',
                           3115: 'the Advanced page', 3116: 'the Voices page', 3124: 'Edit Voice'},
                    own={3114: 'pages.rc', 3115: 'pages.rc'}),
    'orpexn': dict(title="OrpExn.dll 3.06", dialogs=['MAINBOX', 'EDIT', 'PHON', 'FIND', 'LANG', 'OPTS', 'ABOUTBOX'],
                   menus=['MAINMENU'], accelerators=['PROGRAMACCELERATORS'],
                   names={'MAINBOX': 'the exceptions editor', 'EDIT': 'the Rule Editor', 'PHON': 'the phonemes',
                          'FIND': 'Find Rule', 'LANG': 'the language', 'OPTS': 'the options', 'ABOUTBOX': 'About',
                          'MAINMENU': 'the menu', 'PROGRAMACCELERATORS': 'the keys'}),
}
CLASSES = {0x80: 'Button', 0x81: 'Edit', 0x82: 'Static', 0x83: 'ListBox', 0x84: 'ScrollBar', 0x85: 'ComboBox'}
WS_VISIBLE = 0x10000000


def resources(path, kind):
    """Each resource of a kind (5 dialogs, 4 menus, 9 accelerators), by id or name."""
    pe = pefile.PE(path)
    out = {}
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if t.id != kind:
            continue
        for r in t.directory.entries:
            leaf = r.directory.entries[0]
            out[str(r.name) if r.name is not None else r.id] = pe.get_data(leaf.data.struct.OffsetToData,
                                                                           leaf.data.struct.Size)
    return out


def sz_or_ord(b, o):
    w = struct.unpack_from('<H', b, o)[0]
    if w == 0:
        return '', o + 2
    if w == 0xFFFF:
        return struct.unpack_from('<H', b, o + 2)[0], o + 4
    e = o
    while struct.unpack_from('<H', b, e)[0]:
        e += 2
    return b[o:e].decode('utf-16-le'), e + 2


def parse(b):
    ex = struct.unpack_from('<HH', b, 0) == (1, 0xFFFF)
    if ex:
        help_id, exstyle, style, n, x, y, cx, cy = struct.unpack_from('<IIIHhhhh', b, 4)
        o = 26
    else:
        style, exstyle, n, x, y, cx, cy = struct.unpack_from('<IIHhhhh', b, 0)
        help_id, o = 0, 18
    menu, o = sz_or_ord(b, o)
    cls, o = sz_or_ord(b, o)
    title, o = sz_or_ord(b, o)
    if menu or cls:
        raise SystemExit('a menu or class this tool does not write')
    if ex:
        pt, weight, italic, charset = struct.unpack_from('<HHBB', b, o)
        o += 6
    else:
        pt, weight, italic, charset = struct.unpack_from('<H', b, o)[0], None, None, None
        o += 2
    face, o = sz_or_ord(b, o)
    d = dict(ex=ex, help=help_id, exstyle=exstyle, style=style, rect=(x, y, cx, cy), title=title,
             font=(pt, face, weight, italic, charset), items=[])
    for _ in range(n):
        o = (o + 3) & ~3
        if ex:
            ihelp, iex, ist, ix, iy, icx, icy, iid = struct.unpack_from('<IIIhhhhI', b, o)
            o += 24
        else:
            ist, iex, ix, iy, icx, icy, iid = struct.unpack_from('<IIhhhhH', b, o)
            ihelp = 0
            o += 18
        icls, o = sz_or_ord(b, o)
        ititle, o = sz_or_ord(b, o)
        extra = struct.unpack_from('<H', b, o)[0]
        o += 2 + extra
        if extra:
            raise SystemExit('creation data this tool does not write')
        d['items'].append(dict(help=ihelp, exstyle=iex, style=ist, rect=(ix, iy, icx, icy), id=iid,
                               cls=CLASSES.get(icls, icls), title=ititle))
    return d


def quote(s):
    return '"' + s.replace('"', '""').replace('\t', '\\t') + '"'


def rc(k, d, names):
    x, y, cx, cy = d['rect']
    pt, face, weight, italic, charset = d['font']
    lines = [f'/* {names[k]} */',
             f'{k} {"DIALOGEX" if d["ex"] else "DIALOG"} {x}, {y}, {cx}, {cy}' + (f', {d["help"]:#x}' if d['help'] else ''),
             f'STYLE {d["style"]:#010x}',
             f'EXSTYLE {d["exstyle"]:#x}',
             f'CAPTION {quote(d["title"])}',
             f'FONT {pt}, {quote(face)}, {weight}, {italic}, {charset:#x}' if d['ex'] else f'FONT {pt}, {quote(face)}',
             'BEGIN']
    for it in d['items']:
        x, y, cx, cy = it['rect']
        style = f'{it["style"]:#010x}'
        if not it['style'] & WS_VISIBLE:
            style += ' | NOT WS_VISIBLE'  # the resource compiler adds it otherwise
        iid = it['id'] if it['id'] < 0x8000 else it['id'] - 0x10000
        if isinstance(it['title'], int):  # an icon by its number
            lines.append(f'    ICON {it["title"]}, {iid}, {x}, {y}, {cx}, {cy}, {style}, {it["exstyle"]:#x}')
            continue
        line = (f'    CONTROL {quote(it["title"])}, {iid}, {quote(it["cls"])}, {style}, {x}, {y}, {cx}, {cy}, '
                f'{it["exstyle"]:#x}')
        if it['help']:
            line += f', {it["help"]:#x}'
        lines.append(line)
    lines.append('END')
    return '\n'.join(lines) + '\n'


def menu_rc(k, b, names):
    """A plain menu template: popups and items; a separator is an item with no id and no text."""
    if struct.unpack_from('<HH', b, 0) != (0, 0):
        raise SystemExit('a menu template this tool does not write')

    def text(o):
        e = o
        while struct.unpack_from('<H', b, e)[0]:
            e += 2
        return b[o:e].decode('utf-16-le'), e + 2

    def items(o):
        out = []
        while True:
            flags = struct.unpack_from('<H', b, o)[0]
            o += 2
            if flags & ~0x90:
                raise SystemExit('menu item flags this tool does not write')
            if flags & 0x10:
                t, o = text(o)
                children, o = items(o)
                out.append((t, children))
            else:
                mid = struct.unpack_from('<H', b, o)[0]
                t, o = text(o + 2)
                out.append((t, mid))
            if flags & 0x80:
                return out, o

    def lines(level, depth):
        ind = '    ' * depth
        out = [ind[:-4] + 'BEGIN'] if depth > 1 else ['BEGIN']
        for t, x in level:
            if isinstance(x, list):
                out.append(f'{ind}POPUP {quote(t)}')
                out += lines(x, depth + 1)
            else:
                out.append(f'{ind}MENUITEM SEPARATOR' if not x and not t else f'{ind}MENUITEM {quote(t)}, {x}')
        out.append(ind[:-4] + 'END' if depth > 1 else 'END')
        return out

    top, _ = items(4)
    return '\n'.join([f'/* {names[k]} */', f'{k} MENU'] + lines(top, 1)) + '\n'


def accelerators_rc(k, b, names):
    lines = [f'/* {names[k]} */', f'{k} ACCELERATORS', 'BEGIN']
    for o in range(0, len(b), 8):
        flags, key, cmd = struct.unpack_from('<HHH', b, o)
        opts = (['VIRTKEY'] if flags & 1 else ['ASCII']) + (['NOINVERT'] if flags & 2 else []) + \
               (['SHIFT'] if flags & 4 else []) + (['CONTROL'] if flags & 8 else []) + (['ALT'] if flags & 16 else [])
        lines.append(f'    {key:#x}, {cmd}, {", ".join(opts)}')
    lines.append('END')
    return '\n'.join(lines) + '\n'


KINDS = (('dialogs', 5), ('menus', 4), ('accelerators', 9))


def write(program, orig, out):
    p = PROGRAMS[program]
    with open(out, 'w', encoding='utf-8', newline='\n') as fp:
        fp.write(f'/* {p["title"]}\'s dialogs, menus and keys, unchanged: written by tools/extract_dialogs.py from\n'
                 ' * the original, which --check compares with the built program. Their texts are placeholders\n'
                 ' * ("z..." or "x..."): the program sets them from its prompts.'
                 + ('\n * The ' + ' and '.join(p['names'][k] for k in p['own']).replace('the ', '') +
                    ' are OpenOrpheus\'s own, in ' + ', '.join(sorted(set(p['own'].values()))) + '.'
                    if p.get('own') else '') + ' */\n'
                 '#include <winres.h>\n\n')
        for key, kind in KINDS:
            have = resources(orig, kind)
            for k in p[key]:
                if k in p.get('own', {}):
                    continue
                if kind == 5:
                    fp.write(rc(k, parse(have[k]), p['names']) + '\n')
                elif kind == 4:
                    fp.write(menu_rc(k, have[k], p['names']) + '\n')
                else:
                    fp.write(accelerators_rc(k, have[k], p['names']) + '\n')
    print(f'wrote {out}: ' + ', '.join(f'{len([k for k in p[key] if k not in p.get("own", {})])} {key}'
                                       for key, _ in KINDS))


def check(program, orig, built):
    p = PROGRAMS[program]
    bad = 0
    for key, kind in KINDS:
        a, b = resources(orig, kind), resources(built, kind)
        for k in p[key]:
            if k in p.get('own', {}):
                print(f'{key[:-1]} {k} ({p["names"][k]}) is OpenOrpheus\'s own ({p["own"][k]}), not compared')
                continue
            if b.get(k) != a[k]:
                print(f'{key[:-1]} {k} ({p["names"][k]}) differs')
                bad += 1
        extra = sorted(set(map(str, b)) - set(map(str, p[key])))
        if extra:
            print(f'{key} the original does not have: {extra}')
            bad += 1
    print(('OK: every other dialog, menu and key is the original\'s, byte for byte' if p.get('own') else
           'OK: every dialog, menu and key is the original\'s, byte for byte') if not bad else f'FAILED: {bad}')
    return 1 if bad else 0


def prompts(orig, out):
    """OrpExn.dll's English texts (its prompts' table, 0x2381A9D0: 100 pairs of key
    and text, then the languages' names, 98 pairs, to 0x2381B000) as C."""
    pe = pefile.PE(orig)
    base = pe.OPTIONAL_HEADER.ImageBase
    d = lambda va: struct.unpack('<I', pe.get_data(va - base, 4))[0]

    def ws(va):
        if not va:
            return None
        b = pe.get_data(va - base, 1024)
        e = 0
        while b[e:e + 2] != b'\0\0':
            e += 2
        return b[:e].decode('utf-16-le')

    def lit(t):
        if t is None:
            return 'NULL'
        return 'L"' + ''.join(c if 0x20 <= ord(c) < 0x7F and c not in '"\\' else f'\\x{ord(c):04x}' for c in t) + '"'

    def table(name, at, n):
        rows = [f'    {{{lit(ws(d(at + 8 * k)))}, {lit(ws(d(at + 8 * k + 4)))}}},' for k in range(n)]
        return f'const ox_prompt {name}[{n}] = {{\n' + '\n'.join(rows) + '\n};\n'

    with open(out, 'w', encoding='utf-8', newline='\n') as fp:
        fp.write('/* OrpExn.dll 3.06\'s English texts: its prompts (0x2381A9D0) and the languages\' names\n'
                 ' * (0x2381ACF0), each key with its text, which starts with "x" as the original\'s do. Written\n'
                 ' * by tools/extract_dialogs.py from the original. */\n#include "openoexn.h"\n\n')
        fp.write(table('ox_default_prompts', 0x2381A9D0, 100) + '\n' + table('ox_default_languages', 0x2381ACF0, 98))
    print(f'wrote {out}')


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'prompts':
        prompts(sys.argv[2], sys.argv[3])
        sys.exit(0)
    if len(sys.argv) == 5 and sys.argv[1] == '--check':
        sys.exit(check(sys.argv[2], sys.argv[3], sys.argv[4]))
    if len(sys.argv) != 4 or sys.argv[1] not in PROGRAMS:
        print(__doc__)
        sys.exit(1)
    write(sys.argv[1], sys.argv[2], sys.argv[3])
