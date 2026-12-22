"""A language's phonemes, in its phoneme table (languages/NNNNN/chars.txt,
DFPH) and in its formant voices' speaker data (data/Language/NNNNN, SPKR):

    python tools/phonemes.py add CODE SYMBOL FLAGS LIKE
    python tools/phonemes.py units CODE SYMBOL N
    python tools/phonemes.py formants CODE VOICE SYMBOL F1 F2 [UNIT]
    python tools/phonemes.py track CODE SYMBOL TRACK VALUE
    python tools/phonemes.py glide CODE SYMBOL UNIT LIKE
    python tools/phonemes.py join CODE SYMBOL LIKE [LIKE...]
    python tools/phonemes.py own CODE SYMBOL
    python tools/phonemes.py length CODE SYMBOL UNIT LENGTH SHORTEST

add: a new phoneme, SYMBOL, with class flags FLAGS in hex as chars.txt writes
them (0820: a voiced vowel), which each voice sounds as it sounds LIKE.
units: each voice sounds SYMBOL with only the first N of its units (taking
the aspiration off a stop, its third unit).
formants: in the one voice file VOICE, the targets of SYMBOL's first unit (or
its UNIT-th, from 0: a diphthong's second) for F1 and F2 (in Hz; its record,
which other phonemes may share, as it says).
track: in each of the language's formant voices, the target of track TRACK
in all of SYMBOL's units (0 nasal, 1 to 3 F1 to F3, 4 to 11 the noise bands,
12 voicing; a record another phoneme shares is changed for it too, as it says).
glide: in each of the language's formant voices, SYMBOL's UNIT-th unit (from
0) gets a record of its own, added at the end of the records: LIKE's first
unit's (its rank, formants and timing), with the band levels and voicing of
SYMBOL's first unit (tracks 4 to 12: their targets, bases and percents). A
nasal vowel then ends in a nasal glide: Polish's ą and ę, [ɔw̃] and [ɛw̃], with
LIKE its ł, where the original voices ended them in their n's record.
join: each voice sounds SYMBOL with the units of each LIKE one after another
(Czech's palatal stops: its t's closure and burst and a palatal glide).
own: each of SYMBOL's units gets a copy of its record of its own, added at the
end, so that changing it leaves the phonemes it shared it with as they are
(Czech's long i and u, whose places are not the short ones').
length: SYMBOL's UNIT-th unit's length and its shortest, in the voices' units
(the first two numbers of its entry).

A voice's speaker data is indexed by each phoneme's place in the table, so its
first two lists are written again in the table's order (tools/v2voices.py).
Natural voices are left alone: their units come from LUNT's rules, not from
SPKR. Run tools/langsrc.py check afterwards.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v2voices as V  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def code_of(symbol):
    return int(symbol[2:], 16) if symbol.startswith('U+') else ord(symbol)


def add_to_table(path, symbol, flags):
    """chars.txt with the symbol in DFPH, in its place by code."""
    lines = open(path, encoding='utf-8').read().split('\n')
    start = lines.index(next(ln for ln in lines if ln.startswith('table DFPH')))
    end = start + 1
    while end < len(lines) and lines[end].strip() and not lines[end].startswith('table '):
        end += 1
    entries = lines[start + 1:end]
    if any(e.split()[0] == symbol for e in entries if e.split()):
        raise SystemExit(f'{symbol} is already a phoneme')
    at = next((k for k, e in enumerate(entries) if code_of(e.split()[0]) > code_of(symbol)), len(entries))
    entries.insert(at, f'{symbol} {symbol} {flags}')
    with open(path, 'w', encoding='utf-8', newline='') as f:
        f.write('\n'.join(lines[:start + 1] + entries + lines[end:]))


def spkr_with(b, old_codes, new_codes, like=None, keep=None):
    """SPKR in the new table's order: the new phoneme (the one code old_codes
    lacks) with copies of like's units; keep = (code, n), that phoneme with
    only its first n units."""
    l1, l2, rest = V.spkr_lists(b)
    if len(l1) != len(old_codes):
        raise SystemExit('SPKR does not have an entry for each phoneme')
    units = V.phoneme_units(l1, len(l2))
    new1, new2 = [], []
    for c in new_codes:
        source = c if c in old_codes else like
        u = units[old_codes.index(source)]
        if keep and c == keep[0]:
            u = u[:keep[1]]
        new1.append(len(new2) if u else -1)
        new2 += [l2[k] for k in u]
    words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + rest
    return struct.pack('<%dh' % len(words), *words)


def formant_voices(folder):
    """The formant voices in a language's folder: (name, path, header, chunks)."""
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith('.vcx'):
            continue
        path = os.path.join(folder, name)
        header, chunks = V.read_voice(path)
        vohi = dict(chunks).get('VOHI', b'')
        if 'SPKR' not in dict(chunks) or len(vohi) < 0x114 or struct.unpack_from('<I', vohi, 0x110)[0] & 0x10:
            print(f'{name}: not a formant voice (it speaks from recordings), left alone')
            continue
        yield name, path, header, chunks


def write_spkr(path, header, chunks, spkr):
    with open(path, 'wb') as f:
        f.write(V.write_voice(header, [(t, spkr(b) if t == 'SPKR' else b) for t, b in chunks]))


def main(argv):
    if len(argv) == 5 and argv[0] == 'add':
        code, symbol, flags, like = argv[1:]
        folder = os.path.join(ROOT, 'data', 'Language', code)
        old_codes = V.language_codes(code)
        if code_of(like) not in old_codes:
            raise SystemExit(f'{like} is not a phoneme of {code}')
        if code_of(symbol) not in old_codes:
            add_to_table(os.path.join(ROOT, 'languages', code, 'chars.txt'), symbol, flags)
        new_codes = V.language_codes(code)
        if code_of(symbol) in old_codes:  # already in the table: the voices only
            old_codes = [c for c in old_codes if c != code_of(symbol)]
        for name, path, header, chunks in formant_voices(folder):
            write_spkr(path, header, chunks, lambda b: spkr_with(b, old_codes, new_codes, code_of(like)))
            print(f'{name}: {symbol} sounds as {like}')
        return 0
    if len(argv) == 4 and argv[0] == 'units':
        code, symbol, n = argv[1], argv[2], int(argv[3])
        folder = os.path.join(ROOT, 'data', 'Language', code)
        codes = V.language_codes(code)
        if code_of(symbol) not in codes:
            raise SystemExit(f'{symbol} is not a phoneme of {code}')
        for name, path, header, chunks in formant_voices(folder):
            write_spkr(path, header, chunks, lambda b: spkr_with(b, codes, codes, keep=(code_of(symbol), n)))
            print(f'{name}: {symbol} with its first {n} units')
        return 0
    if len(argv) in (6, 7) and argv[0] == 'formants':
        code, voice, symbol, f1, f2 = argv[1], argv[2], argv[3], int(argv[4]), int(argv[5])
        unit = int(argv[6]) if len(argv) == 7 else 0
        path = V.find(os.path.join(ROOT, 'data', 'Language', code), voice)
        codes = V.language_codes(code)
        header, chunks = V.read_voice(path)
        b = dict(chunks)['SPKR']
        l1, l2, rest = V.spkr_lists(b)
        units = V.phoneme_units(l1, len(l2))
        rec = l2[units[codes.index(code_of(symbol))][unit]][0]
        sharing = [chr(codes[k]) for k, u in enumerate(units) if any(l2[x][0] == rec for x in u)]
        # the records follow the second list after one word; a record is a rank and 13 words x 5
        words = list(struct.unpack_from('<%dh' % (len(b) // 2), b))
        at = 1 + len(l1) + 1 + 3 * len(l2) + 1 + 66 * rec
        was = words[at + 2], words[at + 3]
        words[at + 2], words[at + 3] = f1, f2
        spkr = struct.pack('<%dh' % len(words), *words)
        with open(path, 'wb') as f:
            f.write(V.write_voice(header, [(t, spkr if t == 'SPKR' else c) for t, c in chunks]))
        print(f'{voice}: {symbol} (record {rec}, sounding {"".join(sharing)}): F1/F2 {was[0]}/{was[1]} -> {f1}/{f2}')
        return 0
    if len(argv) == 5 and argv[0] == 'track':
        code, symbol, track, value = argv[1], argv[2], int(argv[3]), int(argv[4])
        if not 0 <= track <= 12:
            raise SystemExit('a track is 0 to 12')
        folder = os.path.join(ROOT, 'data', 'Language', code)
        codes = V.language_codes(code)
        if code_of(symbol) not in codes:
            raise SystemExit(f'{symbol} is not a phoneme of {code}')
        for name, path, header, chunks in formant_voices(folder):
            b = dict(chunks)['SPKR']
            l1, l2, rest = V.spkr_lists(b)
            units = V.phoneme_units(l1, len(l2))
            recs = sorted({l2[x][0] for x in units[codes.index(code_of(symbol))]})
            words = list(struct.unpack_from('<%dh' % (len(b) // 2), b))
            for rec in recs:
                sharing = [chr(codes[k]) for k, u in enumerate(units) if any(l2[x][0] == rec for x in u)]
                at = 1 + len(l1) + 1 + 3 * len(l2) + 1 + 66 * rec + 1 + track
                was, words[at] = words[at], value
                print(f'{name}: {symbol} (record {rec}, sounding {"".join(sharing)}): track {track} {was} -> {value}')
            spkr = struct.pack('<%dh' % len(words), *words)
            with open(path, 'wb') as f:
                f.write(V.write_voice(header, [(t, spkr if t == 'SPKR' else c) for t, c in chunks]))
        return 0
    if len(argv) == 5 and argv[0] == 'glide':
        code, symbol, unit, like = argv[1], argv[2], int(argv[3]), argv[4]
        folder = os.path.join(ROOT, 'data', 'Language', code)
        codes = V.language_codes(code)
        for s in (symbol, like):
            if code_of(s) not in codes:
                raise SystemExit(f'{s} is not a phoneme of {code}')
        for name, path, header, chunks in formant_voices(folder):
            b = dict(chunks)['SPKR']
            l1, l2, rest = V.spkr_lists(b)
            units = V.phoneme_units(l1, len(l2))
            mine = units[codes.index(code_of(symbol))]
            if not 1 <= unit < len(mine):
                raise SystemExit(f'{name}: {symbol} has {len(mine)} units, so no unit {unit} after its first')
            words = list(struct.unpack_from('<%dh' % (len(b) // 2), b))
            # the records follow the second list after one word; a record is a rank and 13 words x 5
            at = 1 + len(l1) + 1 + 3 * len(l2) + 1
            def record(r):
                return words[at + 66 * r:at + 66 * (r + 1)]
            new = record(l2[units[codes.index(code_of(like))][0]][0])
            levels = record(l2[mine[0]][0])
            for row in range(3):  # target, base, percent
                for t in range(4, 13):
                    new[1 + 13 * row + t] = levels[1 + 13 * row + t]
            was = l2[mine[unit]][0]
            if record(was) == new:
                print(f'{name}: {symbol}\'s unit {unit} has that record already (record {was})')
                continue
            count = (len(words) - at) // 66
            words[1 + len(l1) + 1 + 3 * mine[unit]] = count
            words += new
            spkr = struct.pack('<%dh' % len(words), *words)
            with open(path, 'wb') as f:
                f.write(V.write_voice(header, [(t, spkr if t == 'SPKR' else c) for t, c in chunks]))
            print(f'{name}: {symbol}\'s unit {unit}: record {was} -> {count}, {like}\'s with {symbol}\'s band levels')
        return 0
    if (len(argv) >= 4 and argv[0] == 'join') or (len(argv) == 3 and argv[0] == 'own') or \
            (len(argv) == 6 and argv[0] == 'length'):
        code, symbol = argv[1], argv[2]
        folder = os.path.join(ROOT, 'data', 'Language', code)
        codes = V.language_codes(code)
        for s in [symbol] + (argv[3:] if argv[0] == 'join' else []):
            if code_of(s) not in codes:
                raise SystemExit(f'{s} is not a phoneme of {code}')
        for name, path, header, chunks in formant_voices(folder):
            b = dict(chunks)['SPKR']
            l1, l2, rest = V.spkr_lists(b)
            units = V.phoneme_units(l1, len(l2))
            entries = [[list(l2[k]) for k in u] for u in units]
            mine = codes.index(code_of(symbol))
            if argv[0] == 'join':
                entries[mine] = [list(e) for s in argv[3:] for e in entries[codes.index(code_of(s))]]
            elif argv[0] == 'length':
                entries[mine][int(argv[3])][1:3] = [int(argv[4]), int(argv[5])]
            else:
                # the records follow one word, 66 words each; a record used twice in SYMBOL stays one
                given = {}
                for e in entries[mine]:
                    if e[0] not in given:
                        given[e[0]] = (len(rest) - 1) // 66
                        rest = rest + rest[1 + 66 * e[0]:1 + 66 * (e[0] + 1)]
                    e[0] = given[e[0]]
            new1, new2 = [], []
            for u in entries:
                new1.append(len(new2) if u else -1)
                new2 += u
            words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + rest
            write_spkr(path, header, chunks, lambda _: struct.pack('<%dh' % len(words), *words))
            print(f'{name}: {symbol} {argv[0]}: {entries[mine]}')
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
