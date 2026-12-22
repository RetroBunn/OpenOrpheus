"""Orpheus 2's second formant voices (synth2.vcx), which Meridian One left out
of Orpheus 3, made into voices of OpenOrpheus's: each from its language's
first formant voice as OpenOrpheus has it (data/Language/NNNNN/synth.vcx),
with what made the second voice its own in Orpheus 2.

    python tools/v2voices.py check orig_v2/Language
    python tools/v2voices.py make orig_v2/Language data/Language

In Orpheus 2 a language's two formant voices differ only in their header (the
name, pitch and the rest), their speaker data (SPKR: the formant targets of
each unit) and, for Mandarin and Cantonese, their glottal pulse (PULS), and for
US English their pitch table (TPIT); every other chunk is the same. Orpheus 3
changed the first voices' format (WANL, NANL, ANLY, UHDR, LCND) and the
languages' phoneme tables (DFPH: "(" and ")" in place of "{" and "}" in every
language, and a few phonemes fewer in US English and Malay), which SPKR's first
list is indexed by. So a second voice is made of its language's first voice's
chunks, but for those the second voice had of its own in Orpheus 2; its SPKR
put in the order of the language's phoneme table now, each phoneme keeping its
units. `check` makes Orpheus 2's first voices the same way and compares them
with the first voices of data/: where Meridian One only converted them, they
must come out the same.

Each gets the uid LLLL2000 (LLLL its language's number), where Orpheus 2 gave
LLLL0201 (and to the Mandarin and Cantonese ones uids that name no language,
0x00088C49 and 0x01A60FA9: the engine takes a voice's language from its uid).
The voice list is sorted by uid after the languages' default voices, so with
these every voice of Orpheus 3.06 keeps its place, the number programs choose
it by (parameter 7), and each second voice comes after them (the user's
choice).
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import langsrc  # noqa: E402
import vcx  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find(folder, name):
    for f in os.listdir(folder):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    return None


# ---- a voice file's one unit ----

def read_voice(path):
    """A voice file: its 0x80-byte header and its unit's chunks, in order."""
    d = open(path, 'rb').read()
    count, = struct.unpack_from('<I', d, 0x7C)
    if count != 1:
        raise SystemExit(f'{path}: {count} units')
    unit, = struct.unpack_from('<I', d, 0x80)
    n, = struct.unpack_from('<I', d, unit)
    chunks = []
    for i in range(n):
        tag = d[unit + 4 + 12 * i:unit + 8 + 12 * i].decode('latin-1')
        off, size = struct.unpack_from('<II', d, unit + 8 + 12 * i)
        chunks.append((tag, d[unit + off:unit + off + size]))
    return d[:0x80], chunks


def write_voice(header, chunks):
    """A voice file of one unit: the header, the unit's offset (0x84), its
    directory, and the chunks each 4-byte aligned, as Orpheus 3's files are."""
    unit = 0x84
    body = bytearray()
    directory = bytearray()
    at = 4 + 12 * len(chunks)
    for tag, data in chunks:
        directory += struct.pack('<4sII', tag.encode('latin-1'), at, len(data))
        body += data
        at += len(data)
        while at % 4:
            body.append(0)
            at += 1
    out = bytearray(header) + struct.pack('<I', unit) + struct.pack('<I', len(chunks)) + directory + body
    struct.pack_into('<I', out, 0, len(out))
    return bytes(out)


# ---- SPKR in another phoneme order ----

def spkr_lists(b):
    w = list(struct.unpack_from('<%dh' % (len(b) // 2), b))
    i = 0
    n1 = w[i]
    l1 = w[i + 1:i + 1 + n1]
    i += 1 + n1
    n2 = w[i]
    l2 = [w[i + 1 + 3 * k:i + 4 + 3 * k] for k in range(n2)]
    i += 1 + 3 * n2
    return l1, l2, w[i:]


def phoneme_units(l1, n2):
    """Each phoneme's units (by its place), as the engine reads them
    (src/synth/utterance.c): from its entry to the next phoneme's that has
    one, the count of units after the last."""
    out = []
    for ph, first in enumerate(l1):
        if first == -1:
            out.append([])
            continue
        k = ph + 1
        while k < len(l1) and l1[k] == -1:
            k += 1
        last = (l1[k] if k < len(l1) else n2) - 1
        out.append(list(range(first, last + 1)))
    return out


def spkr_reorder(b, old_codes, new_codes):
    """SPKR with its first two lists in the order of another phoneme table,
    each phoneme keeping its units; a phoneme the old table lacks has none."""
    l1, l2, rest = spkr_lists(b)
    if len(l1) != len(old_codes):
        raise SystemExit('SPKR does not have an entry for each phoneme')
    units = phoneme_units(l1, len(l2))
    new1, new2 = [], []
    for c in new_codes:
        u = units[old_codes.index(c)] if c in old_codes else []
        new1.append(len(new2) if u else -1)
        new2 += [l2[k] for k in u]
    words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + rest
    return struct.pack('<%dh' % len(words), *words)


def dfph_codes(tts_path):
    """A rule file's phoneme table (DFPH), its characters in order."""
    d = open(tts_path, 'rb').read()
    n, = struct.unpack_from('<I', d, 0x7C)
    for i in range(n):
        tag, off, size = struct.unpack_from('<4sII', d, 0x80 + 12 * i)
        if tag == b'DFPH':
            count, = struct.unpack_from('<I', d, off + 4)
            return [struct.unpack_from('<H', d, off + 8 + 6 * k)[0] for k in range(count)]
    raise SystemExit(f'{tts_path}: no DFPH')


def language_codes(code):
    """The phoneme table of OpenOrpheus's language (languages/)."""
    return [e[0] for e in langsrc.read_source(os.path.join(ROOT, 'languages', code))['chars']['DFPH'][1]]


# ---- a voice made ----

def make(v2_first, v2_second, first, old_codes, new_codes, uid=None):
    """The second voice: the first voice's chunks, but the second's own where
    they differ in Orpheus 2; SPKR reordered, the header's checksum made."""
    _, a = read_voice(v2_first)
    _, b = read_voice(v2_second)
    header, c = read_voice(first)
    a, b = dict(a), dict(b)
    out = []
    for tag, data in c:
        if tag == 'CSUM':
            out.append((tag, data))  # made below
        elif tag == 'VOHI':
            h = bytearray(b[tag])
            if uid is not None:
                struct.pack_into('<I', h, 0x124, uid)
            out.append((tag, bytes(h)))
        elif tag in b and b[tag] != a.get(tag):
            data = b[tag]
            if tag == 'SPKR':
                data = spkr_reorder(data, old_codes, new_codes)
            out.append((tag, data))
        else:
            out.append((tag, data))
    h = dict(out)['VOHI']
    out = [(t, struct.pack('<I', vcx.checksum(h)) if t == 'CSUM' else d) for t, d in out]
    return write_voice(header, out)


def languages(v2):
    for code in sorted(os.listdir(v2)):
        folder = os.path.join(v2, code)
        if os.path.isdir(folder) and find(folder, 'synth2.vcx'):
            yield code, folder


def cmd_check(v2):
    """Orpheus 2's first voices made as the second ones are, compared with
    OpenOrpheus's first voices; and OpenOrpheus's first voices written back
    by write_voice, which must give the same bytes."""
    bad = 0
    for code, folder in languages(v2):
        first = find(os.path.join(ROOT, 'data', 'Language', code), 'synth.vcx')
        header, c = read_voice(first)
        same_layout = write_voice(header, c) == open(first, 'rb').read()
        old, new = dfph_codes(find(folder, code + '.tts')), language_codes(code)
        _, a = read_voice(find(folder, 'synth.vcx'))
        spkr = spkr_reorder(dict(a)['SPKR'], old, new)
        verdict = 'SPKR converted as Orpheus 3 has it' if spkr == dict(c)['SPKR'] else 'SPKR retuned in Orpheus 3'
        bad += not same_layout
        print(f'{code}: layout {"kept" if same_layout else "CHANGED"}; {verdict}')
    print('layouts: %s' % ('all kept' if not bad else f'{bad} changed'))
    return bad == 0


def second_uid(code):
    """A second voice's uid: its language's number, then 0x2000."""
    return int(code) << 16 | 0x2000


def cmd_make(v2, out):
    for code, folder in languages(v2):
        first = find(os.path.join(ROOT, 'data', 'Language', code), 'synth.vcx')
        old, new = dfph_codes(find(folder, code + '.tts')), language_codes(code)
        data = make(find(folder, 'synth.vcx'), find(folder, 'synth2.vcx'), first, old, new, second_uid(code))
        path = os.path.join(out, code, 'synth2.vcx')
        with open(path, 'wb') as f:
            f.write(data)
        vcx.show(path)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'check':
        sys.exit(0 if cmd_check(sys.argv[2]) else 1)
    if len(sys.argv) == 4 and sys.argv[1] == 'make':
        cmd_make(sys.argv[2], sys.argv[3])
        sys.exit(0)
    raise SystemExit(__doc__)
