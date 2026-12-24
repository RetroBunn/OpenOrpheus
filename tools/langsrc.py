"""A language's rule file (.tts) as editable source, and the source built back
into the rule file, in the format of Orpheus 3.06's rule compiler.

    python tools/langsrc.py build languages/00001 out/00001.tts
    python tools/langsrc.py check [languages]
    python tools/langsrc.py install data languages build/x86/Release
    python tools/langsrc.py extract SOME.tts languages/NNNNN

`languages/` is the languages' source: OpenOrpheus has no other copy of their
rules. `check` builds each language, writes what it built out as source again
and compares that with the source, and builds it once more and compares the
bytes, so that nothing the notation says is lost either way. `install` puts the
engine's data beside it (the build runs it for OpenOrpheus.dll): the files of
`data` (the voices and phoneme maps), each language's rule file built from
`languages`, and Orpheus 1's other voices (v1voices.py). `extract` turns a rule
file into source. The notation is in docs/languages.md: rules in the letter-to-
sound notation of Elovitz et al. (1976), which the original's rule compiler
took (the class codes are 0xE700 plus its characters), as `left[target]right =
"replacement"`, a class in braces.
"""
import os
import struct
import sys
import tempfile
import unicodedata

# The rule tables in the directory's order, then the character tables and
# the class tables. The file holds the character tables first, then the class
# tables, then the rule tables, STBN and STAC before STPR. OPGR is OPAN.
ST_TAGS = ['STAN', 'STGR', 'STTP', 'STSY', 'STPP', 'STPR', 'STBN', 'STAC']
DF_TAGS = ['DFTX', 'DFPH', 'DFPR', 'DFGR']
OP_TAGS = ['OPAN', 'OPGR', 'OPTX', 'OPPP', 'OPBN', 'OPAC', 'OPPR']
DIRECTORY = ST_TAGS + DF_TAGS + OP_TAGS
FILE_ORDER = DF_TAGS + ['OPAN', 'OPTX', 'OPPP', 'OPBN', 'OPAC', 'OPPR'] + ['STAN', 'STGR', 'STTP', 'STSY', 'STPP',
                                                                          'STBN', 'STAC', 'STPR']
# which class table each rule table uses, and the rule table whose source
# defines it
CLASSES_OF = {'STAN': 'OPAN', 'STGR': 'OPAN', 'STTP': 'OPTX', 'STSY': 'OPPP', 'STPP': 'OPPP', 'STPR': 'OPPR',
              'STBN': 'OPBN', 'STAC': 'OPAC'}
OWNER = {'OPAN': 'STAN', 'OPTX': 'STTP', 'OPPP': 'STPP', 'OPPR': 'STPR', 'OPBN': 'STBN', 'OPAC': 'STAC'}
DF_NAMES = {'DFTX': 'text', 'DFPH': 'phonemes', 'DFPR': 'prosody', 'DFGR': 'grammar'}
# what each table does, from the stages that run it (src/text/queue.c)
ST_NAMES = {
    'STAN': 'anomalies: numbers, abbreviations and symbols written out, while parameter 16 (Anomalies) is on',
    'STGR': 'grammar: each word\'s grammatical class',
    'STTP': 'text to phonemes',
    'STSY': 'phonemes: the syllables',
    'STPP': 'phonemes: their final forms',
    'STPR': 'prosody: each word\'s stress',
    'STBN': 'grammar: the phrases\' boundaries between the word classes',
    'STAC': 'grammar: the word classes the text stages take back',
}
END = 0xE7FF
MARK = 0xE800


class SourceError(Exception):
    pass


# ---- reading a .tts ----

def u16(d, o):
    return struct.unpack_from('<H', d, o)[0]


def u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def wstr(d, a, b):
    s = d[a:b].decode('utf-16le')
    return s[:s.index('\0')] if '\0' in s else s


def read_index(d, o, square):
    n = u32(d, o)
    keys = [u16(d, o + 4 + 2 * i) for i in range(n)]
    w = (o + 4 + 2 * n + 3) & ~3
    words = [u32(d, w + 4 * i) for i in range(n * n if square else n)]
    return keys, words


def read_rules(d, o):
    """A list of rules up to its 0xE7FF: (left, target after the key, right, replacement)."""
    rules = []
    while u16(d, o) != END:
        left = []
        while u16(d, o) < MARK:
            left.append(u16(d, o))
            o += 2
        n1 = u16(d, o) - MARK
        o += 2
        target = [u16(d, o + 2 * i) for i in range(n1)]
        o += 2 * n1
        right = []
        while u16(d, o) < MARK:
            right.append(u16(d, o))
            o += 2
        n2 = u16(d, o) - MARK
        o += 2
        repl = [u16(d, o + 2 * i) for i in range(n2)]
        o += 2 * n2
        rules.append((left[::-1], target, right, repl))
    return rules


def read_tts(d):
    if wstr(d, 4, 0x24) != 'Orpheus':
        raise SourceError('not a language file')
    lang = {
        'name': wstr(d, 0x34, 0x74),
        'code': wstr(d, 0x24, 0x34),
        'engine': struct.unpack_from('<H', d, 0x74)[0],
        'version': (struct.unpack_from('<H', d, 0x76)[0], u32(d, 0x78)),
    }
    n = u32(d, 0x7C)
    dirs = {}
    order = []
    for i in range(n):
        tag, off, size = struct.unpack_from('<4sII', d, 0x80 + 12 * i)
        dirs[tag.decode('latin-1')] = (off, size)
        order.append(tag.decode('latin-1'))
    if order != DIRECTORY:
        raise SourceError('the chunks are not the ones this tool knows: %s' % ' '.join(order))
    lang['chars'] = {}
    for tag in DF_TAGS:
        off, size = dirs[tag]
        kind, count = struct.unpack_from('<II', d, off)
        entries = [struct.unpack_from('<HHH', d, off + 8 + 6 * i) for i in range(count)]
        end = off + 8 + 6 * count
        aligned = (end + 3) & ~3
        if d[end:aligned] != bytes(aligned - end):
            raise SourceError('%s: padding is not zeros' % tag)
        lang['chars'][tag] = (kind, entries, d[aligned:off + size])
    lang['classes'] = {}
    by_offset = {}
    for tag in OP_TAGS:
        off, size = dirs[tag]
        if tag == 'OPGR':
            if (off, size) != dirs['OPAN']:
                raise SourceError('OPGR is not OPAN')
            continue
        by_offset[off] = tag
        n0 = u32(d, off)
        keys = [u16(d, off + 4 + 2 * i) for i in range(n0)]
        w = (off + 4 + 2 * n0 + 3) & ~3
        after = w + 4 * n0
        classes = []
        for i, k in enumerate(keys):
            q = after + u32(d, w + 4 * i)
            if u16(d, q) != 0:
                raise SourceError('%s: a class does not start with 0' % tag)
            q += 2
            strings = []
            while True:
                s = []
                while u16(d, q):
                    s.append(u16(d, q))
                    q += 2
                q += 2
                if not s:
                    break
                strings.append(s)
            classes.append((k, strings))
        lang['classes'][tag] = classes
    lang['tables'] = {}
    for tag in ST_TAGS:
        off, size = dirs[tag]
        value, o0, o1, o2, o3, o4 = struct.unpack_from('<6I', d, off)
        if by_offset.get(o0) != CLASSES_OF[tag]:
            raise SourceError('%s does not use %s\'s classes' % (tag, CLASSES_OF[tag]))
        groups = []
        for oi, ob, square in ((o1, o3, False), (o2, o4, True)):
            if not oi:
                continue
            keys, words = read_index(d, oi, square)
            n1 = len(keys)
            for i, w in enumerate(words):
                if w == 0xFFFFFFFF:
                    continue
                key = (keys[i // n1], keys[i % n1]) if square else (keys[i],)
                groups.append((w, square, key, read_rules(d, ob + w)))
        # the lists in the file's order: the pairs' (which are tried first), then the single symbols'
        groups.sort(key=lambda g: (not g[1], g[0]))
        lang['tables'][tag] = (value, [(g[2], g[3]) for g in groups])
    return lang


# ---- writing a .tts ----

class Out:
    def __init__(self):
        self.b = bytearray()

    def pos(self):
        return len(self.b)

    def w16(self, *v):
        for x in v:
            self.b += struct.pack('<H', x)

    def w32(self, *v):
        for x in v:
            self.b += struct.pack('<I', x)

    def align(self):
        while len(self.b) % 4:
            self.b.append(0)

    def put32(self, at, v):
        struct.pack_into('<I', self.b, at, v)


def write_index(out, keys, words):
    out.w32(len(keys))
    out.w16(*keys)
    out.align()
    out.w32(*words)


def write_rules(out, rules):
    for left, target, right, repl in rules:
        out.w16(*left[::-1])
        out.w16(MARK + len(target), *target)
        out.w16(*right)
        out.w16(MARK + len(repl), *repl)
    out.w16(END)


def write_tts(lang):
    out = Out()
    out.b += bytes(0x80 + 12 * len(DIRECTORY))
    where = {}
    for tag in FILE_ORDER:
        start = out.pos()
        if tag in DF_TAGS:
            kind, entries, tail = lang['chars'][tag]
            out.w32(kind, len(entries))
            for e in entries:
                out.w16(*e)
            out.align()
            out.b += tail
        elif tag.startswith('OP'):
            classes = lang['classes'][tag]
            out.w32(len(classes))
            out.w16(*[k for k, s in classes])
            out.align()
            words_at = out.pos()
            out.w32(*([0] * len(classes)))
            after = out.pos()
            for i, (k, strings) in enumerate(classes):
                out.put32(words_at + 4 * i, out.pos() - after)
                out.w16(0)
                for s in strings:
                    out.w16(*s, 0)
                out.w16(0)
            out.align()
        else:
            value, groups = lang['tables'][tag]
            singles = [(k, r) for k, r in groups if len(k) == 1]
            pairs = [(k, r) for k, r in groups if len(k) == 2]
            record = out.pos()
            out.w32(value, where[CLASSES_OF[tag]][0], 0, 0, 0, 0)
            # the single symbols' index: keys sorted, each list's offset
            keys1 = sorted(k[0] for k, r in singles)
            if len(set(keys1)) != len(keys1):
                raise SourceError('%s: a symbol has two groups' % tag)
            out.put32(record + 8, out.pos())
            words1_at = out.pos() + 4 + ((2 * len(keys1) + 3) & ~3)
            write_index(out, keys1, [0] * len(keys1))
            keys2 = sorted(set(s for k, r in pairs for s in k))
            words2_at = None
            if pairs:
                out.put32(record + 12, out.pos())
                words2_at = out.pos() + 4 + ((2 * len(keys2) + 3) & ~3)
                write_index(out, keys2, [0xFFFFFFFF] * (len(keys2) ** 2))
            # the lists, the single symbols' then the pairs', each in the source's order
            base = out.pos()
            out.put32(record + 16, base)
            for (k,), rules in singles:
                out.put32(words1_at + 4 * keys1.index(k), out.pos() - base)
                write_rules(out, rules)
            if pairs:
                base = out.pos()
                out.put32(record + 20, base)
                seen = set()
                for k, rules in pairs:
                    if k in seen:
                        raise SourceError('%s: a pair has two groups' % tag)
                    seen.add(k)
                    i = keys2.index(k[1]) + keys2.index(k[0]) * len(keys2)
                    out.put32(words2_at + 4 * i, out.pos() - base)
                    write_rules(out, rules)
            out.align()
        where[tag] = (start, out.pos() - start)
    where['OPGR'] = where['OPAN']
    # STPP's size runs to STPR, over STBN and STAC, which the file holds between them
    where['STPP'] = (where['STPP'][0], where['STPR'][0] - where['STPP'][0])
    b = out.b
    struct.pack_into('<I', b, 0, len(b))

    def put_wstr(at, size, s):
        raw = s.encode('utf-16le')
        if len(raw) >= size:
            raise SourceError('%r is too long' % s)
        b[at:at + size] = raw + bytes(size - len(raw))

    put_wstr(4, 0x20, 'Orpheus')
    put_wstr(0x24, 0x10, lang['code'])
    put_wstr(0x34, 0x40, lang['name'])
    struct.pack_into('<HHII', b, 0x74, lang['engine'], *lang['version'], len(DIRECTORY))
    for i, tag in enumerate(DIRECTORY):
        struct.pack_into('<4sII', b, 0x80 + 12 * i, tag.encode('latin-1'), *where[tag])
    return bytes(b)


# ---- the source's notation ----

RULE_SPECIAL = set('[]{}=\\"#')


def plain(c):
    """A character that may stand for itself in the source."""
    if c == ' ':
        return False
    cat = unicodedata.category(c)
    return not (cat[0] in 'CZM')


def lit(w, quoted=False):
    c = chr(w)
    if quoted:
        if c == ' ':
            return ' '
        if c in '"\\':
            return '\\' + c
    else:
        if c == ' ':
            return '\\s'
        if c in RULE_SPECIAL:
            return '\\' + c
    if 0xD800 <= w < 0xE000 or not plain(c):
        return '\\u%04X' % w
    return c


def sym(w):
    """A symbol of a rule's context or target: a class (0xE700 to 0xE7FF) in braces."""
    if 0xE700 <= w < 0xE800:
        low = w & 0xFF
        if 0x20 <= low < 0x7F:
            return '{%s}' % chr(low)
        return '{\\x%02X}' % low
    return lit(w)


def char_token(w):
    c = chr(w)
    if 0x21 <= w < 0x7F and c != '#':
        return c
    if w >= 0x80 and not (0xD800 <= w < 0xE000) and plain(c):
        return c
    return 'U+%04X' % w


def parse_char_token(t):
    if len(t) == 1:
        return ord(t)
    if t.startswith('U+') and len(t) == 6:
        return int(t[2:], 16)
    raise SourceError('not a character: %r' % t)


class Reader:
    """Reads the notation's symbols from a line."""

    def __init__(self, text, where):
        self.s = text
        self.i = 0
        self.where = where

    def fail(self, msg):
        raise SourceError('%s: %s' % (self.where, msg))

    def peek(self):
        return self.s[self.i] if self.i < len(self.s) else ''

    def escape(self):
        """After a backslash."""
        c = self.peek()
        self.i += 1
        if c == 's':
            return 0x20
        if c == 'u':
            h = self.s[self.i:self.i + 4]
            if len(h) != 4:
                self.fail('\\u needs four hex digits')
            self.i += 4
            return int(h, 16)
        if c == 'x':
            h = self.s[self.i:self.i + 2]
            self.i += 2
            return int(h, 16)
        if not c:
            self.fail('a backslash ends the line')
        return ord(c)

    def symbols(self, stops):
        """Symbols up to one of `stops` (left there): literals and {classes}; spaces are skipped."""
        out = []
        while True:
            c = self.peek()
            if not c:
                return out
            if c in stops:
                return out
            self.i += 1
            if c in ' \t':
                continue
            if c == '\\':
                out.append(self.escape())
            elif c == '{':
                d = self.peek()
                self.i += 1
                if d == '\\':
                    low = self.escape()
                else:
                    low = ord(d)
                if self.peek() != '}':
                    self.fail('a class is one character in braces')
                self.i += 1
                if low > 0xFF:
                    self.fail('a class\'s character is below 256')
                out.append(0xE700 + low)
            elif c in '[]}=':
                self.fail('unexpected %r' % c)
            else:
                out.append(ord(c))

    def quoted(self):
        while self.peek() in (' ', '\t'):
            self.i += 1
        if self.peek() != '"':
            self.fail('the replacement is in double quotes')
        self.i += 1
        out = []
        while True:
            c = self.peek()
            if not c:
                self.fail('the replacement\'s quote is not closed')
            self.i += 1
            if c == '"':
                break
            out.append(self.escape() if c == '\\' else ord(c))
        rest = self.s[self.i:].strip()
        if rest:
            self.fail('text after the replacement: %r' % rest)
        return out


def format_rule(key, rule):
    left, target, right, repl = rule
    return '%s[%s%s]%s = "%s"' % (''.join(sym(w) for w in left), ''.join(lit(k) for k in key),
                                  ''.join(sym(w) for w in target), ''.join(sym(w) for w in right),
                                  ''.join(lit(w, True) for w in repl))


def parse_rule(line, key, where):
    r = Reader(line, where)
    left = r.symbols('[')
    if r.peek() != '[':
        r.fail('a rule\'s target is in square brackets')
    r.i += 1
    target = r.symbols(']')
    if r.peek() != ']':
        r.fail('the target\'s bracket is not closed')
    r.i += 1
    right = r.symbols('=')
    if r.peek() != '=':
        r.fail('a rule has "=" and its replacement')
    r.i += 1
    repl = r.quoted()
    if tuple(target[:len(key)]) != key:
        r.fail('the target does not start with its group\'s %s' % ''.join(lit(k) for k in key))
    target = target[len(key):]
    for w in left + right:
        if w >= MARK:
            r.fail('a context holds U+%04X, which ends it' % w)
    if len(target) > 0x17FF or len(repl) > 0x17FF:
        r.fail('too long')
    return (left, target, right, repl)


def format_class(key, strings):
    return 'class %s = %s' % (sym(key), ' '.join(''.join(lit(w) for w in s) for s in strings))


def parse_class(line, where):
    r = Reader(line[len('class'):], where)
    key = r.symbols('=')
    if len(key) != 1 or not 0xE700 <= key[0] < 0xE800 or r.peek() != '=':
        r.fail('a class is defined as: class {c} = STRING STRING ...')
    strings = []
    for word in line[line.index('=', len('class')) + 1:].split():
        rr = Reader(word, where)
        s = []
        while rr.peek():
            c = rr.peek()
            rr.i += 1
            s.append(rr.escape() if c == '\\' else ord(c))
        if 0 in s:
            r.fail('a class\'s string holds U+0000')
        strings.append(s)
    return key[0], strings


def write_source(lang, folder):
    os.makedirs(folder, exist_ok=True)

    def emit(name, lines):
        with open(os.path.join(folder, name), 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(lines) + '\n')

    emit('language.txt', [
        '# %s (%s): its rule file, %s.tts, as source; tools/langsrc.py builds it (docs/languages.md).' % (
            lang['name'], lang['code'], lang['code']),
        'name %s' % lang['name'],
        'code %s' % lang['code'],
        '# the engine that reads it: 3, or the engine refuses the file',
        'engine %d' % lang['engine'],
        'version %d.%02d' % lang['version'],
    ])
    lines = ['# %s: the character tables, a character a line: the character, what it maps to, its class flags.'
             % lang['name']]
    for tag in DF_TAGS:
        kind, entries, tail = lang['chars'][tag]
        lines += ['', 'table %s %s %d' % (tag, DF_NAMES[tag], kind)]
        for c, m, f in entries:
            lines.append('%s %s %04X' % (char_token(c), char_token(m), f))
        if tail:
            lines.append('tail %s' % tail.hex())
    emit('chars.txt', lines)
    for tag in ST_TAGS:
        value, groups = lang['tables'][tag]
        op = CLASSES_OF[tag]
        lines = ['# %s: %s, rule table %s. The notation is in docs/languages.md.' % (lang['name'], ST_NAMES[tag], tag),
                 'table %s' % tag,
                 'value %08X' % value,
                 'classes %s' % op]
        if OWNER[op] == tag:
            for key, strings in lang['classes'][op]:
                lines.append(format_class(key, strings))
        else:
            lines.append('# (defined in %s.rules)' % OWNER[op].lower())
        for key, rules in groups:
            lines += ['', '[%s]' % ''.join(lit(k) for k in key)]
            lines += [format_rule(key, rule) for rule in rules]
        emit('%s.rules' % tag.lower(), lines)


def read_source(folder):
    def lines_of(name):
        path = os.path.join(folder, name)
        with open(path, encoding='utf-8') as f:
            for n, line in enumerate(f, 1):
                line = line.rstrip('\n')
                if line.strip() and not line.lstrip().startswith('#'):
                    yield '%s:%d' % (path, n), line

    lang = {}
    for where, line in lines_of('language.txt'):
        word, _, rest = line.partition(' ')
        if word == 'name':
            lang['name'] = rest
        elif word == 'code':
            lang['code'] = rest.strip()
        elif word == 'engine':
            lang['engine'] = int(rest)
        elif word == 'version':
            a, b = rest.split('.')
            if len(b) != 2:
                raise SourceError('%s: a version has two digits after its point' % where)
            lang['version'] = (int(a), int(b))
        else:
            raise SourceError('%s: unknown %r' % (where, word))
    lang['chars'] = {}
    cur = None
    for where, line in lines_of('chars.txt'):
        t = line.split()
        if t[0] == 'table':
            cur = t[1]
            if cur not in DF_TAGS:
                raise SourceError('%s: unknown table %s' % (where, cur))
            lang['chars'][cur] = (int(t[3]), [], b'')
        elif t[0] == 'tail':
            kind, entries, _ = lang['chars'][cur]
            lang['chars'][cur] = (kind, entries, bytes.fromhex(t[1]))
        else:
            if len(t) != 3:
                raise SourceError('%s: a character, what it maps to and its flags' % where)
            lang['chars'][cur][1].append((parse_char_token(t[0]), parse_char_token(t[1]), int(t[2], 16)))
    lang['classes'] = {}
    lang['tables'] = {}
    for tag in ST_TAGS:
        value = None
        groups = []
        key = None
        for where, line in lines_of('%s.rules' % tag.lower()):
            s = line.strip()
            if s.startswith('table '):
                if s.split()[1] != tag:
                    raise SourceError('%s: this file is %s\'s' % (where, tag))
            elif s.startswith('value '):
                value = int(s.split()[1], 16)
            elif s.startswith('classes '):
                if s.split()[1] != CLASSES_OF[tag]:
                    raise SourceError('%s: %s uses %s\'s classes' % (where, tag, CLASSES_OF[tag]))
            elif s.startswith('class ') or s.startswith('class{'):
                op = CLASSES_OF[tag]
                if OWNER[op] != tag:
                    raise SourceError('%s: %s\'s classes are defined in %s.rules' % (where, op, OWNER[op].lower()))
                lang['classes'].setdefault(op, []).append(parse_class(s, where))
            elif s.startswith('[') and '=' not in s.replace('\\=', ''):
                r = Reader(s[1:], where)
                k = r.symbols(']')
                if r.peek() != ']' or r.s[r.i + 1:].strip() or not 1 <= len(k) <= 2:
                    raise SourceError('%s: a group is one or two symbols in square brackets' % where)
                if any(0xE700 <= w < 0xE800 for w in k):
                    raise SourceError('%s: a group\'s symbols are not classes' % where)
                key = tuple(k)
                groups.append((key, []))
            else:
                if key is None:
                    raise SourceError('%s: a rule before any group' % where)
                groups[-1][1].append(parse_rule(s, key, where))
        if value is None:
            raise SourceError('%s.rules: no value' % tag.lower())
        lang['tables'][tag] = (value, groups)
    for op in OWNER:
        lang['classes'].setdefault(op, [])
    return lang


# ---- the commands ----

def source_files(folder):
    """A language's source files and their text, line endings as LF."""
    out = {}
    for name in sorted(os.listdir(folder)):
        if name == 'language.txt' or name == 'chars.txt' or name.endswith('.rules'):
            with open(os.path.join(folder, name), encoding='utf-8') as f:
                out[name] = f.read()
    return out


def first_difference(a, b):
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            return i
    return min(len(a), len(b))


def check(languages):
    """Each language built, written out as source again and built once more:
    the source it gives must be the source, the bytes the same."""
    codes = sorted(c for c in os.listdir(languages) if os.path.isfile(os.path.join(languages, c, 'language.txt')))
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        for code in codes:
            folder = os.path.join(languages, code)
            try:
                built = write_tts(read_source(folder))
            except SourceError as e:
                print('%s does not build: %s' % (code, e))
                bad += 1
                continue
            again = os.path.join(tmp, code)
            write_source(read_tts(built), again)
            rebuilt = write_tts(read_source(again))
            mine, theirs = source_files(folder), source_files(again)
            problems = []
            for name in sorted(set(mine) | set(theirs)):
                if mine.get(name) != theirs.get(name):
                    a, b = (mine.get(name) or '').splitlines(), (theirs.get(name) or '').splitlines()
                    n = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
                    problems.append('%s written out again differs at line %d' % (name, n + 1))
            if rebuilt != built:
                problems.append('built again, differs at 0x%X' % first_difference(rebuilt, built))
            bad += bool(problems)
            print('%s %s (%d bytes)' % (code, '; '.join(problems) or 'consistent', len(built)))
    print('%d languages, %d consistent, %d not' % (len(codes), len(codes) - bad, bad))
    return bad == 0


def update(path, data):
    """A file written unless it holds these bytes already: 1 when written."""
    try:
        with open(path, 'rb') as f:
            if f.read() == data:
                return 0
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)
    return 1


def install(data, languages, out):
    """The engine's data in `out`: the files of `data`, each language's rule file
    built from its source in `languages`, and Orpheus 1's other voices made from
    each language's two formant voices (v1voices.py)."""
    import v1voices  # here: it reads voices with v2voices.py, which imports this file
    sources = set()
    if os.path.isdir(languages):
        sources = {c for c in os.listdir(languages) if os.path.isfile(os.path.join(languages, c, 'language.txt'))}
    written = 0
    names = {}
    for root, dirs, files in os.walk(data):
        rel = os.path.relpath(root, data)
        parts = [] if rel == '.' else rel.split(os.sep)
        for name in files:
            if len(parts) == 2 and parts[0].lower() == 'language' and name.lower() == parts[1].lower() + '.tts':
                names[parts[1]] = (parts[0], name)  # a rule file there gives its name's case
                if parts[1] in sources:
                    continue
            with open(os.path.join(root, name), 'rb') as f:
                written += update(os.path.join(out, *parts, name), f.read())
    for code in sorted(sources):
        folder, name = names.get(code, ('Language', code + '.tts'))
        written += update(os.path.join(out, folder, code, name), write_tts(read_source(os.path.join(languages, code))))
    for code in sorted(v1voices.NAMES):
        folder = os.path.join(data, 'Language', code)
        if os.path.isdir(folder):
            for name, voice in v1voices.make(folder, code):
                written += update(os.path.join(out, 'Language', code, name), voice)
    print('%d languages built from their source, %d files written to %s' % (len(sources), written, out))


def main(argv):
    if len(argv) >= 3 and argv[0] == 'extract':
        write_source(read_tts(open(argv[1], 'rb').read()), argv[2])
        return 0
    if len(argv) >= 3 and argv[0] == 'build':
        data = write_tts(read_source(argv[1]))
        os.makedirs(os.path.dirname(os.path.abspath(argv[2])), exist_ok=True)
        with open(argv[2], 'wb') as f:
            f.write(data)
        return 0
    if len(argv) >= 4 and argv[0] == 'install':
        install(argv[1], argv[2], argv[3])
        return 0
    if argv and argv[0] == 'check':
        return 0 if check(argv[1] if len(argv) > 1 else 'languages') else 1
    print(__doc__)
    return 2


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except SourceError as e:
        print('error: %s' % e, file=sys.stderr)
        sys.exit(1)
