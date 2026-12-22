"""Show and change a voice file's header (its VOHI chunk, docs/formats.md),
keeping its checksum (CSUM) right, as the engine checks it.

    python tools/vcx.py show data/Language/00046/anders.vcx
    python tools/vcx.py set data/Language/00046/anders.vcx pitch 110 [FIELD VALUE ...]

The fields `set` takes are the header's numbers: pitch (the default pitch
base, Hz), intonation (the default prosody scale), gender (0 neutral, 1
female, 2 male), age, flags (0x1000: the language's default voice) and
revision; made (its date, DD/MM/YYYY); and for a voice made from another's, name (the
voice's name), uid (its number: its language's in the high word, which the
engine takes the voice's language from) and language (the five digits of
the file's header, its folder's number):

    python tools/vcx.py set data/Language/00091/synth.vcx name Raaj uid 0x005B0200 language 00091
"""
import struct
import sys

# field: (offset in the header, struct format)
FIELDS = {
    'gender': (0x108, '<H'),
    'age': (0x10A, '<H'),
    'pitch': (0x114, '<I'),
    'flags': (0x110, '<I'),
    'revision': (0x100, '<H'),
    'intonation': (0x118, '<I'),
}
HEADER_SIZE = 0x128


def checksum(header):
    """The engine's checksum of a voice header (A3s.dll 0x234223D0)."""
    s = 0x4AB578E3
    for b in header:
        s = (s + 0x33333 * (b ^ 0x55)) & 0xFFFFFFFF
    return s


def chunks(d):
    """The first unit's chunks: {tag: absolute offset}."""
    unit, = struct.unpack_from('<I', d, 0x80)
    n, = struct.unpack_from('<I', d, unit)
    out = {}
    for i in range(n):
        tag = bytes(d[unit + 4 + 12 * i:unit + 8 + 12 * i]).decode('latin-1')
        off, = struct.unpack_from('<I', d, unit + 8 + 12 * i)
        out.setdefault(tag, unit + off)
    return out


def header_at(d, path):
    if bytes(d[4:26]).decode('utf-16le', 'replace') != 'OrpheusUnit':
        raise SystemExit(f'{path}: not a voice file')
    c = chunks(d)
    if 'VOHI' not in c or 'CSUM' not in c:
        raise SystemExit(f'{path}: no voice header or checksum')
    return c['VOHI'], c['CSUM']


def show(path):
    d = open(path, 'rb').read()
    h, c = header_at(d, path)
    name = d[h:h + 0x100].decode('utf-16le', 'replace').split('\0')[0]
    rev, day, month, year, gender, age, rate, encoding = struct.unpack_from('<8H', d, h + 0x100)
    flags, pitch, intonation = struct.unpack_from('<3I', d, h + 0x110)
    uid, = struct.unpack_from('<I', d, h + 0x124)
    ok = struct.unpack_from('<I', d, c)[0] == checksum(d[h:h + HEADER_SIZE])
    print(f'{name}: uid {uid:#010x}, made {day}/{month}/{year} (revision {rev}), gender {gender}, age {age}, '
          f'{rate} Hz, encoding {encoding}, flags {flags:#x}, pitch {pitch}, intonation {intonation}, '
          f'checksum {"right" if ok else "WRONG"}')


def set_fields(path, pairs):
    d = bytearray(open(path, 'rb').read())
    h, c = header_at(d, path)
    if struct.unpack_from('<I', d, c)[0] != checksum(d[h:h + HEADER_SIZE]):
        raise SystemExit(f'{path}: its checksum is wrong already')
    for k in range(0, len(pairs), 2):
        field, text = pairs[k], pairs[k + 1]
        if field == 'name':
            if not 0 < len(text) < 0x80:
                raise SystemExit('a name is 1 to 127 characters')
            d[h:h + 0x100] = text.encode('utf-16le').ljust(0x100, b'\0')
            continue
        if field == 'uid':
            struct.pack_into('<I', d, h + 0x124, int(text, 0))
            continue
        if field == 'made':
            day, month, year = (int(x) for x in text.split('/'))
            struct.pack_into('<3H', d, h + 0x102, day, month, year)
            continue
        if field == 'language':
            if len(text) != 5 or not text.isdigit():
                raise SystemExit('a language is five digits, as its folder is named')
            d[0x24:0x24 + 12] = (text + '\0').encode('utf-16le')
            continue
        value = int(text, 0)
        if field not in FIELDS:
            raise SystemExit(f'unknown field {field}: {", ".join(FIELDS)}, name, uid, language, made')
        off, fmt = FIELDS[field]
        struct.pack_into(fmt, d, h + off, value)
    struct.pack_into('<I', d, c, checksum(d[h:h + HEADER_SIZE]))
    open(path, 'wb').write(d)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'show':
        for p in sys.argv[2:]:
            show(p)
    elif len(sys.argv) >= 5 and sys.argv[1] == 'set' and len(sys.argv) % 2 == 1:
        set_fields(sys.argv[2], sys.argv[3:])
        show(sys.argv[2])
    else:
        raise SystemExit(__doc__)
