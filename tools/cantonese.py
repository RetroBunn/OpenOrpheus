"""Cantonese (10086): its sounds and its characters' readings, written into
languages/10086 and data/Language/10086 from the tables here
(docs/cantonese.md).

    python tools/cantonese.py write FOLDER

Orpheus's Cantonese took its sounds from British English's, and had an old,
shorter copy of its rules for words in Latin letters, with every word stressed
alike and no melody. Here the English part is UK English's (languages/00044,
its first and second voices) as it is today, whole, and Cantonese has sounds of
its own from measurements of Hong Kong speakers: no English word uses one of
these phonemes, and no character one of English's.

FOLDER has Unihan_Readings.txt, from Unicode's Unihan.zip
(https://www.unicode.org/Public/UCD/latest/ucd/): the characters' readings
(kCantonese, in Jyutping).

A syllable is an initial, perhaps w, a nucleus with its tone and perhaps an
ending: gwong2 is g w o2 ng. The engine takes a syllable's tone from the low
four bits of its first phoneme flagged 0x800, so each nucleus is a phoneme for
each tone, of the same sound.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import langsrc  # noqa: E402
import mandarin as M  # noqa: E402
import v2voices as V  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CODE, ENGLISH, MODELS = '10086', '00044', '00086'
LANG = os.path.join(ROOT, 'languages', CODE)
DATA = os.path.join(ROOT, 'data', 'Language')
# each voice, UK English's of the same tables, and Mandarin's, whose stops,
# nasals and glides are the models of the ones here
VOICES = [('Synth.vcx', 'synth.vcx', 'Synth.vcx'), ('synth2.vcx', 'synth2.vcx', 'synth2.vcx')]

# ---- the phonemes ----
INITIALS = ['b', 'p', 'm', 'f', 'd', 't', 'n', 'l', 'g', 'k', 'ng', 'h', 'gw', 'kw', 'w', 'z', 'c', 's', 'j']
CONSONANTS = [
    ('YB', 0x0400, 'baa'), ('YP', 0x0400, 'paa'), ('YM', 0x0120, 'maa'), ('YF', 0x0200, 'faa'), ('YD', 0x0400, 'daa'),
    ('YT', 0x0400, 'taa'), ('YN', 0x0120, 'naa'), ('YL', 0x00A0, 'laa'), ('YG', 0x0400, 'gaa'), ('YK', 0x0400, 'kaa'),
    ('YNG', 0x0120, 'ngaa'), ('YH', 0x0200, 'haa'), ('YW', 0x00A0, 'waa'), ('YZ', 0x0200, 'zaa'), ('YC', 0x0200, 'caa'),
    ('YS', 0x0200, 'saa'), ('YJ', 0x00A0, 'jaa'),
    ('YMM', 0x0120, 'saam'), ('YNN', 0x0120, 'saan'), ('YGG', 0x0120, 'saang'),  # the endings; p, t and k have no release
    ('YPP', 0x0400, 'saap'), ('YTT', 0x0400, 'saat'), ('YKK', 0x0400, 'saak'),
]
# a long vowel is a nucleus alone and another, shorter, before an ending
NUCLEI = ['aa', 'aa-', 'aai', 'aau', 'a-', 'ai', 'au', 'e', 'e-', 'ei', 'eu', 'i', 'i-', 'iu', 'ik', 'o', 'o-', 'oi',
          'ou', 'u', 'u-', 'ui', 'uk', 'oe', 'oe-', 'eoi', 'eo-', 'yu', 'yu-', 'm', 'ng']
TONES = range(1, 8)  # the six, and 7, the first of a syllable that ends in p, t or k (TTON's records)
CON = {n: chr(0x0400 + k) for k, (n, _, _) in enumerate(CONSONANTS)}


def nucleus(name, t):
    return chr(0x0100 + 16 * NUCLEI.index(name) + t)


OURS = {ord(CON[n]): f for n, f, _ in CONSONANTS}
OURS.update({ord(nucleus(n, t)): 0x0820 + t for n in NUCLEI for t in TONES})
NAMES = [('Y' + n.upper().replace('-', 'Q') + str(t), nucleus(n, t), '%s, tone %d' % (n, t)) for n in NUCLEI for t in TONES] + \
    [(n, CON[n], ex) for n, _, ex in CONSONANTS]

# ---- the sounds ----
# F1, F2, F3 at the vowel's middle: fifty men of Hong Kong (Zee 2003, Tables 1
# and 2). ik and uk are the short vowels of sik and suk (and sing, sung), a-
# that of sat; eo-, which the tables leave out, has oe's.
ZEE = {'i': (265, 2369, 3327), 'yu': (298, 2026, 2400), 'e': (534, 2104, 2810), 'oe': (526, 1453, 2471),
       'aa': (805, 1241, 2818), 'o': (537, 844, 2873), 'u': (329, 698, 2711),
       'ik': (529, 2100, 2701), 'uk': (533, 881, 2818), 'a': (799, 1336, 2782)}
# The diphthongs' two ends: ten men (Zee 1999), F1 and F2 read from Figures 1a
# to 1e (the seven vowels, read there the same way, are within 45 Hz of the
# table above); F3 the nearest vowel's, but for the ends the text gives. Then
# the lengths of the first end, the move and the second (Figure 3a, a man).
DIPHTHONGS = {
    'aai': ((896, 1305, 2818), (408, 2250, 3213), (147, 141, 61)), 'aau': ((896, 1305, 2818), (420, 847, 2711), (147, 152, 40)),
    'ai': ((861, 1378, 2782), (366, 2360, 3213), (29, 150, 115)), 'au': ((814, 1217, 2782), (384, 785, 2711), (53, 117, 96)),
    'iu': ((375, 2276, 3327), (357, 894, 2711), (153, 105, 74)), 'ui': ((359, 736, 2711), (346, 2180, 2724), (150, 130, 87)),
    'ei': ((626, 2073, 2810), (364, 2360, 3213), (50, 137, 113)), 'ou': ((598, 956, 2873), (365, 761, 2711), (50, 99, 158)),
    'eu': ((615, 1897, 2810), (430, 858, 2711), (133, 172, 40)), 'oi': ((622, 949, 2873), (392, 2106, 2663), (136, 144, 54)),
    'eoi': ((636, 1111, 2471), (366, 1987, 2466), (30, 118, 121)),
}
# The lengths in ms, of the syllables said fast, which are as long as running
# speech's (Zee 2002, Tables 2a to 6a: a speaker of Hong Kong; the means over
# the initials): aa 166, aat 138, at 111, aan 127 and a move of 50 to an n of
# 54, an 76, 40 and 118, aai 243, ai 231. The other vowels have a's lengths of
# the same kind.
LONG, HALF, SHORT = 166, 138, 111
BEFORE_NASAL = {True: (152, 79), False: (96, 138)}  # the vowel and the nasal, half the move with each: long, short
LONG_DIPHTHONG, SHORT_DIPHTHONG = 243, 231
FALLS = {'ei', 'ou', 'ai', 'au', 'eoi'}  # the diphthongs whose first end is the short one
FRICATIVE_MS = {'YS': 103, 'YF': 95, 'YH': 80}
RELEASE_MS = {'YB': 6, 'YD': 6, 'YG': 14, 'YP': 40, 'YT': 45, 'YK': 50, 'YZ': 32, 'YC': 55}
CLOSURE_MS = {'YB': 21, 'YP': 20, 'YD': 18, 'YT': 16, 'YG': 19, 'YK': 18, 'YZ': 15, 'YC': 13}  # Mandarin's, chosen by ear
STOP_ENDING_MS = 50
# s is between English's and Mandarin's (Zheng, University College London,
# Table 2-4: 8041 Hz against 7321 and 8594); f is Mandarin's (7035 and 7140).
HISS = {'YS': (1700, 2600, (34, 30, 46, 32, 42, 53)), 'YF': M.FRICATIVES['XF']}


def build(name, english, model):
    path = os.path.join(DATA, CODE, name)
    header, chunks = V.read_voice(path)
    uk = dict(V.read_voice(os.path.join(DATA, ENGLISH, english))[1])
    l1, l2, rest = V.spkr_lists(uk['SPKR'])
    count = (len(rest) - 1) // M.REC
    records = [list(rest[1 + M.REC * k:1 + M.REC * (k + 1)]) for k in range(count)]
    v = M.Voice(os.path.join(DATA, MODELS, model), V.language_codes(MODELS))
    units = {}

    def put(symbols, parts):
        made = []
        for rec, ms, least in parts:
            records.append(rec)
            made.append([len(records) - 1, round(ms), round(least)])
        for s in symbols:
            units[ord(s)] = [list(u) for u in made]

    def hiss(key, rec, less=0):
        keep, M.FRICATIVES['_'] = M.FRICATIVES.get('_'), HISS[key]
        v.hiss('_', rec, less)
        del M.FRICATIVES['_']
        return rec

    for n in NUCLEI:
        said = [nucleus(n, t) for t in TONES]
        if n in DIPHTHONGS:
            a, b, (t1, t2, t3) = DIPHTHONGS[n]
            k = (SHORT_DIPHTHONG if n in FALLS else LONG_DIPHTHONG) / (t1 + t2 + t3)
            half, first, second = round(t2 * k / 2), (t1 + t2 / 2) * k, (t3 + t2 / 2) * k
            put(said, [(v.vowel(a, 40, half), first, first * 0.45), (v.vowel(b, half, 40), second, second * 0.45)])
        elif n in ('m', 'ng'):
            put(said, [(v.model('M' if n == 'm' else 'n'), LONG, LONG * 0.5)])
        else:
            key = {'a-': 'a', 'eo-': 'oe'}.get(n, n.rstrip('-'))
            ms = SHORT if n in ('a-', 'eo-', 'ik', 'uk') else HALF if n.endswith('-') else LONG
            put(said, [(v.vowel(ZEE[key]), ms, ms * 0.45)])
    for n, like, ms in (('YM', 'M', 75), ('YN', 'N', 75), ('YL', 'L', 70), ('YNG', 'n', 75), ('YMM', 'M', 90), ('YNN', 'N', 90), ('YGG', 'n', 90)):
        put([CON[n]], [(v.model(like), ms, ms * 0.6)])
    for n, sound, like in (('YW', 'u', 'W'), ('YJ', 'i', 'Y')):
        r = v.model(like)
        for t, x in zip((M.F1, M.F2, M.F3), v.formants(ZEE[sound])):
            r[M.TARGET + t], r[M.BASE + t], r[M.PCT + t] = x, x // 2, 50
        r[M.TARGET + M.VOICE] = 90
        put([CON[n]], [(r, 50, 30)])
    put([CON['YS']], [(hiss('YS', v.model('S')), FRICATIVE_MS['YS'], FRICATIVE_MS['YS'] * 0.7)])
    put([CON['YF']], [(hiss('YF', v.model('F')), FRICATIVE_MS['YF'], FRICATIVE_MS['YF'] * 0.7)])
    put([CON['YH']], [(v.model('H'), FRICATIVE_MS['YH'], FRICATIVE_MS['YH'] * 0.6)])
    for n, sym in (('YB', 'b'), ('YD', 'd'), ('YG', 'g')):
        put([CON[n]], [(v.model(sym, 0), CLOSURE_MS[n], CLOSURE_MS[n] * 0.7), (v.model(sym, 1), max(RELEASE_MS[n], 8), 8)])
    for n, sym in (('YP', 'P'), ('YT', 'T'), ('YK', 'K')):
        breath = RELEASE_MS[n] - 15
        put([CON[n]], [(v.model(sym, 0), CLOSURE_MS[n], CLOSURE_MS[n] * 0.7), (v.model(sym, 1), 15, 15), (v.onset(v.model(sym, 2)), breath, breath * 0.6)])
    for n in ('YZ', 'YC'):
        ms = RELEASE_MS[n] - 8
        parts = [(v.model('T', 0), CLOSURE_MS[n], CLOSURE_MS[n] * 0.7), (hiss('YS', v.model('T', 1), 4), 8, 8)]
        rub = hiss('YS', v.model('S'))
        parts += [(rub, ms, ms * 0.7)] if n == 'YZ' else [(rub, ms / 2, ms * 0.35), (v.onset(hiss('YS', v.model('T', 2), 14)), ms / 2, ms * 0.3)]
        put([CON[n]], parts)
    for n, sym in (('YPP', 'P'), ('YTT', 'T'), ('YKK', 'K')):
        put([CON[n]], [(v.model(sym, 0), STOP_ENDING_MS, STOP_ENDING_MS * 0.7)])
    # UK English's units as they are, then these, whose codes are above them all
    new1, new2 = list(l1), [list(e) for e in l2]
    for c in sorted(OURS):
        new1.append(len(new2))
        new2 += units[c]
    words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + [rest[0]] + [x for r in records for x in r] + \
        list(rest[1 + M.REC * count:])
    made = {'SPKR': struct.pack('<%dh' % len(words), *words)}
    made.update(M.latin_melody(chunks, english))
    with open(path, 'wb') as f:
        f.write(V.write_voice(header, [(t, made.get(t, c)) for t, c in chunks]))
    print('%s: %d phonemes of Cantonese\'s beside UK English\'s %d' % (name, len(OURS), len(l1)))


# ---- Jyutping ----
def split(said):
    """A syllable in Jyutping: its initial, its final and its tone."""
    plain, tone = said[:-1], int(said[-1])
    if plain in ('m', 'ng'):
        return '', plain, tone
    if plain in ('hm', 'hng'):
        return 'h', plain[1:], tone
    start = next((s for s in sorted(INITIALS, key=len, reverse=True) if plain.startswith(s)), '')
    return start, plain[len(start):], tone


def syllable(said):
    start, final, tone = split(said)
    ending = '' if final in NUCLEI and final not in ('ik', 'uk') else next((e for e in ('ng', 'm', 'n', 'p', 't', 'k') if final.endswith(e)), '')
    vowel = final[:len(final) - len(ending)]
    if ending:
        vowel = {('i', 'ng'): 'ik', ('i', 'k'): 'ik', ('u', 'ng'): 'uk', ('u', 'k'): 'uk'}.get((vowel, ending), vowel + '-')
    elif vowel == 'a':
        vowel = 'aa'
    if vowel == 'eo':
        vowel = 'oe'
    if vowel not in NUCLEI:
        raise ValueError(said)
    if ending in ('p', 't', 'k') and tone == 1:
        tone = 7
    first = {'gw': ['YG', 'YW'], 'kw': ['YK', 'YW'], '': []}.get(start, ['Y' + start.upper()])
    last = {'': '', 'm': 'YMM', 'n': 'YNN', 'ng': 'YGG', 'p': 'YPP', 't': 'YTT', 'k': 'YKK'}[ending]
    return '+' + ''.join(CON[c] for c in first) + nucleus(vowel, tone) + (CON[last] if last else '')


def readings(path):
    out = {}
    with open(path, encoding='utf-8') as f:
        for ln in f:
            part = ln.rstrip('\n').split('\t')
            if len(part) == 3 and part[1] == 'kCantonese':
                out[int(part[0][2:], 16)] = part[2].split()[0]
    return out


def write_language(read):
    mine = langsrc.read_source(LANG)
    lang = langsrc.read_source(os.path.join(ROOT, 'languages', ENGLISH))
    for k in ('name', 'code', 'engine', 'version'):
        lang[k] = mine[k]
    kind, entries, tail = lang['chars']['DFTX']
    have = {e[0] for e in entries}
    entries = entries + [e for e in mine['chars']['DFTX'][1] if e[0] not in have]
    have = {e[0] for e in entries}
    # the comma at full width is a comma, not the 、 of a list, whose name it had
    entries = [(c, 0x002C, f) if c == 0xFF0C else (c, to, f) for c, to, f in entries]
    entries += [(c, c, 0x0080) for c in read if c not in have]
    lang['chars']['DFTX'] = (kind, sorted(entries), tail)
    kind, entries, tail = lang['chars']['DFPH']
    lang['chars']['DFPH'] = (kind, sorted(entries + [(c, c, f) for c, f in OURS.items()]), tail)
    value, groups = lang['tables']['STTP']
    for k, rules in groups:
        if k == (ord('_'),):
            at = next((i for i, r in enumerate(rules) if ''.join(chr(c) for c in r[1]).startswith('_Y')), len(rules))
            rules[at:at] = [M.rule('[_%s] = "%s"' % (n, s), k) for n, s, _ in sorted(NAMES, key=lambda x: -len(x[0]))]
    groups = groups + [((c,), [M.rule('[%s] = " %s"' % (chr(c), syllable(read[c])), (c,))]) for c in sorted(read)]
    # the full stop, and the comma of a list
    groups += [((ord(c),), [M.rule('[%s] = "%s"' % (c, to), (ord(c),))]) for c, to in (('。', '.'), ('、', ','))]
    lang['tables']['STTP'] = (value, groups)
    # a syllable's mark between an ending and a vowel, which English's rules take out
    value, groups = lang['tables']['STSY']
    for k, rules in groups:
        if k in ((ord('+'),), (ord('-'),)):
            rules[:0] = [M.rule('%s[%s] = "%s"' % (CON[e], chr(k[0]), chr(k[0])), k) for e in ('YMM', 'YNN', 'YGG', 'YPP', 'YTT', 'YKK')]
    langsrc.write_source(lang, LANG)
    print('%d characters read' % len(read))


def write(folder):
    read, odd = {}, []
    for c, said in readings(os.path.join(folder, 'Unihan_Readings.txt')).items():
        if not (0x3400 <= c < 0xA000 or c == 0x3007):
            continue
        try:
            syllable(said)
            read[c] = said
        except (ValueError, KeyError):
            odd.append(chr(c) + ' ' + said)
    print('not syllables of Cantonese\'s, left out: %s' % (', '.join(odd) or 'none'))
    write_language(read)
    for names in VOICES:
        build(*names)
    if V.language_codes(CODE) != sorted(set(V.language_codes(ENGLISH)) | set(OURS)):
        raise SystemExit('the voices\' phoneme table is not the language\'s')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'write':
        write(sys.argv[2])
    else:
        raise SystemExit(__doc__)
