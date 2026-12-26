"""Cantonese (10086): its sounds and its words' readings, written into
languages/10086 and data/Language/10086 from the tables here
(docs/cantonese.md).

    python tools/cantonese.py write FOLDER
    python tools/cantonese.py tones

Orpheus's Cantonese took its sounds from British English's, and had an old,
shorter copy of its rules for words in Latin letters, with every word stressed
alike and no melody. Here the English part is UK English's (languages/00044,
its first and second voices) as it is today, whole, and Cantonese has sounds of
its own from measurements of Hong Kong speakers: no English word uses one of
these phonemes, and no character one of English's.

FOLDER has what tools/cantonese_words.py makes the readings from, in Jyutping.
`tones` compares the tones with a speaker's curves.

A syllable is an initial, perhaps w, a nucleus with its tone and perhaps an
ending: gwong2 is g w o2 ng. The engine takes a syllable's tone from the low
four bits of its first phoneme flagged 0x800, so each nucleus is a phoneme for
each tone, of the same sound.
"""
import collections
import functools
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cantonese_numbers  # noqa: E402
import cantonese_words as W  # noqa: E402
import langsrc  # noqa: E402
import mandarin as M  # noqa: E402
import v2voices as V  # noqa: E402
import vcx  # noqa: E402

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
# the six tones, and the second, fourth and fifth of a syllable said alone, the
# numbers of the voice's TTON's records (at most 15)
TONES = range(1, 10)
ALONE = {2: 7, 4: 8, 5: 9}
CON = {n: chr(0x0400 + k) for k, (n, _, _) in enumerate(CONSONANTS)}


# A syllable's mark of stress, one that no rule of UK English's writes
MARK = ')'

N = cantonese_numbers.Numbers()


def nucleus(name, t):
    return chr(0x0100 + 16 * NUCLEI.index(name) + t)


OURS = {ord(CON[n]): f for n, f, _ in CONSONANTS}
OURS.update({ord(nucleus(n, t)): 0x0820 + t for n in NUCLEI for t in TONES})
NAMES = [('Y' + n.upper().replace('-', 'Q') + str(t), nucleus(n, t), '%s, tone %s' % (n, {v: '%d alone' % k for k, v in ALONE.items()}.get(t, t))) for n in NUCLEI for t in TONES] + \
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

# ---- the tones ----
# Each is a target the voice moves towards through the whole syllable from
# wherever the one before left it, as Mandarin's (tools/mandarin.py): its rise
# in cents a syllable, its height at the syllable's start in cents, and the
# rate of the approach, a syllable. These are the ones that best fit, all
# together, the curves of Li, Lee and Qian 2004 (a woman of Hong Kong, 1,200
# sentences of newspapers): MEANS, each tone wherever it stands; FIRSTS, a
# phrase's first; PAIRS, two together. Each is five sections of the voiced
# part, taken as the last 85% of the syllable, as parts of the phrase's own
# line. The third tone's rate is kept from falling below the sixth's: alone the
# best is 4.2, no nearer (36.3 cents against 36.4), and after a fourth tone the
# third would not come out of the sixth. MIDDLE is how far under that line the mean of her speech is (cents),
# which is the voice's own pitch.
TARGETS = {1: (0, 372, 11.9), 2: (1678, -1532, 6.5), 3: (0, -85, 7.4), 4: (0, -580, 8.2), 5: (876, -1053, 6.1), 6: (0, -282, 7.5)}
STARTS = {1: 199, 2: -180, 3: 75, 4: -259, 5: -146, 6: -71}
MIDDLE, VOICED = -77, 0.15
OFTEN = {1: 0.253, 2: 0.126, 3: 0.161, 4: 0.171, 5: 0.064, 6: 0.226}  # their Table 1
MEANS = {1: (1.152, 1.219, 1.242, 1.242, 1.232), 2: (0.918, 0.857, 0.867, 0.948, 1.028), 3: (1.019, 0.990, 0.957, 0.939, 0.939),
         4: (0.910, 0.810, 0.738, 0.719, 0.728), 5: (0.929, 0.880, 0.848, 0.858, 0.900), 6: (0.957, 0.910, 0.868, 0.848, 0.848)}
FIRSTS = {1: (1.200, 1.180, 1.189, 1.189, 1.159), 2: (0.858, 0.818, 0.858, 0.928, 0.978), 3: (1.029, 0.978, 0.969, 0.958, 0.939),
          4: (0.827, 0.747, 0.717, 0.717, 0.717), 5: (0.888, 0.827, 0.827, 0.858, 0.877), 6: (0.939, 0.877, 0.868, 0.868, 0.858)}
PAIRS = {
    (4, 1): ((0.853, 0.762, 0.724, 0.718, 0.724), (0.943, 1.105, 1.174, 1.226, 1.233)),
    (1, 4): ((1.142, 1.213, 1.246, 1.253, 1.233), (1.085, 0.884, 0.756, 0.724, 0.724)),
    (4, 4): ((0.897, 0.808, 0.745, 0.719, 0.708), (0.737, 0.726, 0.708, 0.719, 0.737)),
    (4, 5): ((0.877, 0.790, 0.726, 0.708, 0.708), (0.739, 0.745, 0.745, 0.808, 0.885)),
    (5, 4): ((0.915, 0.858, 0.826, 0.832, 0.865), (0.882, 0.813, 0.737, 0.718, 0.718)),
}
# The tones a syllable alone changes: the mean of two men (Lee 2007, Figures 1
# and 2), at each tenth, in cents from the voice's pitch, where the men's level
# tones are nearest to those above. The second goes up to the first's height.
SAID_ALONE = {2: (4, -132, -181, -173, -154, -119, -15, 161, 371, 443, 451), 4: (15, -131, -202, -261, -311, -357, -400, -438, -475, -489, -497),
              5: (23, -147, -218, -221, -214, -180, -133, -77, -30, 13, 17)}
# A question with a statement's words: its last syllable goes from its own tone
# up to the first tone's height, this much of the way at each fifth (Xu and Mok
# 2011, Figure 1: six speakers, the means over tones 2 to 6; the first ends no
# higher than in a statement). The rest of the sentence is a statement's.
QUESTION = (0, 0, 21, 75, 100)
# One with a word that asks (Chow 2006, in Chen and Mok 2015) or with a particle
# at its end, whose own tone it is (Xu and Mok), is a statement's to the end.
ASKING = ['邊個', '邊度', '邊位', '邊處', '邊間', '邊啲', '邊隻', '邊種', '邊本', '邊日', '邊年', '邊條', '邊邊', '乜', '咩事', '做咩', '咩嘢', '點解', '點樣',
          '點算', '點做', '點先', '點可', '點會', '點知', '點去', '點搞', '點講', '點呀', '幾多', '幾時', '幾點', '幾耐', '幾錢', '幾歲', '幾個', '幾號', '幾遠', '幾大',
          '幾高', '幾長', '誰', '谁', '什麼', '什么', '甚麼', '怎', '為何', '为何', '如何', '多少', '何時', '何时', '何處', '哪']
# Other questions, for a particle's reading only: without a particle a yes-no
# question rises (Chen and Mok), but for the words above
CHOICES = ['有冇', '有無', '有没', '係咪', '定係', '還是', '還係', '得未', '好未', '咗未', '完未', '飯未', '過未', '咩', '未', '誰', '幾人']
# Verbs and adjectives asked with their opposite (攞唔攞), beside the common characters
OR_NOT = '犀攞搵揾適贊頻辛攰嬲掂鍾夠噏'
# 邊, 點 and 定 (which, how, or) ask by themselves, but not in the words they
# are part of: after the first list's characters (嗰邊, 三點, 一定) or before the
# second's (邊緣, 點鐘, 定期)
ASK_ALONE = {
    '邊': ('嗰呢左右旁入出上下前後裏裡外東南西北兩一身海河街路岸對隔側半單多周無花', '緣界境防疆幅框際爐沿陲關'),
    '點': ('0123456789一二三四五六七八九十兩幾半早差有多重優缺弱觀論地起終焦景站分特熱冰沸據盲賣要快慢晚零', '鐘心頭評擊名菜燈綴數半滴子播化睛'),
    '定': ('一決肯穩固指規設鎖預選鑑協約否斷擬特安制假訂認確必限堅鎮判評測搞釐注法未唔冇', '期時位義金購居律案價量性局製做必然奪落啲理論向型點格親罪')}
PARTICLES = '呀啊嗎吗咩呢㗎架嘎吖喎啩咋喇啦嘞囉咯噃嘛'


def tone_record(t, wider):
    """A tone's record in TTON (src/synth/tones.h), at the voice's own
    intonation setting."""
    alone = {v: k for k, v in ALONE.items()}.get(t)
    slope, height, rate = TARGETS[alone or t]
    height -= MIDDLE
    target, pitch, moving = [], [], []
    for k in range(1, 6):
        p, v = M.approach(k / 5, rate)
        if alone:
            curve = SAID_ALONE[alone]
            at = curve[2 * k] - p * curve[0] - v * (curve[1] - curve[0]) * 10
        else:
            at = slope * k / 5 + height - p * height - v * slope
        target.append(round(at / wider))
        pitch.append(round(1000 * p))
        moving.append(round(1000 * v))
    start, speed = (SAID_ALONE[alone][0], (SAID_ALONE[alone][1] - SAID_ALONE[alone][0]) * 10) if alone else (STARTS[t] - MIDDLE, 0)
    return [0x7A01, round(start / wider), round(speed / wider), 0] + target + pitch + moving + [0, 0, 0]


def say(tones, start=None):
    """The pitch and speed at the end of each syllable, and its pitch at each
    fifth from its start (cents), as the engine makes them (oo_tone_contour)."""
    r = tone_record(tones[0], 1)
    at, speed = start or (r[1], r[2])
    out = []
    for t in tones:
        r = tone_record(t, 1)
        points = [at] + [r[4 + k] + round((at * r[9 + k] + speed * r[14 + k]) / 1000) for k in range(5)]
        out.append(points)
        at, speed = points[5], (points[5] - points[4]) * 5
    return out, (at, speed)


def compare_tones():
    def sections(points):
        at = [5 * (VOICED + (1 - VOICED) * (k + 0.5) / 5) for k in range(5)]
        return [points[int(x)] + (x - int(x)) * (points[int(x) + 1] - points[int(x)]) for x in at]

    def show(what, ours, hers):
        hers = [1200 * math.log2(h) - MIDDLE for h in hers]
        off.extend(o - h for o, h in zip(ours, hers))
        print('%-14s hers %s\n%14s ours %s' % (what, ' '.join('%5d' % h for h in hers), '', ' '.join('%5d' % o for o in ours)))

    off, usual = [], (0, 0)
    for _ in range(12):  # what an average syllable leaves
        ends = [(OFTEN[t], say([t], usual)[1]) for t in OFTEN]
        usual = tuple(sum(w * e[k] for w, e in ends) for k in (0, 1))
    for t in MEANS:
        show('tone %d' % t, sections(say([t], usual)[0][0]), MEANS[t])
    for t in FIRSTS:
        show('first, %d' % t, sections(say([t])[0][0]), FIRSTS[t])
    for (a, b), (one, two) in PAIRS.items():
        said = say([a, b], usual)[0]
        show('%d before %d' % (a, b), sections(said[0]), one)
        show('%d after %d' % (b, a), sections(said[1]), two)
    print('off by %.0f cents (the mean square\'s root)' % math.sqrt(sum(x * x for x in off) / len(off)))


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
    # the tones: each one's record, after the questions' in the place of 0's
    wider = struct.unpack_from('<I', dict(chunks)['VOHI'], vcx.FIELDS['intonation'][0])[0] / 50  # 50 is as written (oo_pitch_at)
    question = struct.pack('<22h', 0x7A04, round((TARGETS[1][1] - MIDDLE) / wider), *QUESTION, *[0] * 15)
    tton = question + b''.join(struct.pack('<22h', *tone_record(t, wider)) for t in TONES)
    made = {'SPKR': struct.pack('<%dh' % len(words), *words), 'TTON': tton}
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
    first = {'gw': ['YG', 'YW'], 'kw': ['YK', 'YW'], '': []}.get(start, ['Y' + start.upper()])
    last = {'': '', 'm': 'YMM', 'n': 'YNN', 'ng': 'YGG', 'p': 'YPP', 't': 'YTT', 'k': 'YKK'}[ending]
    return MARK + ''.join(CON[c] for c in first) + nucleus(vowel, tone) + (CON[last] if last else '')


# A question's particle is read by the question (cantonese_words.ASKED): 呀 is
# aa4 after a statement, aa3 where a word asks, however far before. The rules
# have no class for any number of characters and then a word, but one for all of
# a run of them but the last: so STAN writes two marks before the words that
# ask, one that is no letter, where the run back from the particle stops, and
# one that is, the last of it. Both are silent.
ASKS = '\u2061\u2062'


def asking(simple, often):
    """STAN's rules that write the marks. often: the characters that may be
    asked with their opposite (去唔去), whichever verb or adjective they are."""
    def both(w):  # in simplified characters too
        return {w, ''.join(simple.get(c, c) for c in w)}

    rules = collections.defaultdict(set)
    for w in ASKING + CHOICES:
        if w[0] not in ASK_ALONE:
            for v in both(w):
                rules[v[0]].add('[%s]%s = "%s%s"' % (v[0], v[1:], ASKS, v[0]))
    for c in often:
        for n in '唔不':
            rules[c].add('[%s]%s%s = "%s%s"' % (c, n, c, ASKS, c))
    out = {c: sorted(v, key=lambda r: (-len(r), r)) for c, v in rules.items()}
    for w, (after, before) in ASK_ALONE.items():
        for c in both(w):
            out[c] = out.get(c, []) + ['%s[%s] = "%s"' % (x, c, c) for y in after for x in sorted(both(y))] + \
                ['[%s]%s = "%s"' % (c, x, c) for y in before for x in sorted(both(y))] + ['[%s] = "%s%s"' % (c, ASKS, c)]
    return out


def has_digits(r):
    """Whether a rule is for numbers: a digit, or one of the classes of digits, in it."""
    return any(chr(c).isdigit() or c - 0xE700 in map(ord, '?$*<^') for part in r[:3] for c in part)


def spoken(text, words, usual, near):
    """A name's phonemes, by words."""
    said = W.read(text, words, usual, near)
    return ' '.join(''.join(map(syllable, said[a:a + n])) for a, n in W.segment(text, words))


def write_language(read, words, usual, near, simple, often):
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
    entries = [e for e in entries if e[0] not in read] + [(c, c, M.CHARACTER) for c in read]
    entries = [e for e in entries if chr(e[0]) not in ASKS] + [(ord(ASKS[0]), ord(ASKS[0]), 0), (ord(ASKS[1]), ord(ASKS[1]), 0x0080)]
    lang['chars']['DFTX'] = (kind, sorted(entries + M.sign_entries(entries, N)), tail)
    kind, entries, tail = lang['chars']['DFPH']
    lang['chars']['DFPH'] = (kind, sorted(entries + [(c, c, f) for c, f in OURS.items()]), tail)
    value, groups = lang['tables']['STTP']
    for k, rules in groups:
        if k == (ord('_'),):
            at = next((i for i, r in enumerate(rules) if ''.join(chr(c) for c in r[1]).startswith('_Y')), len(rules))
            rules[at:at] = [M.rule('[_%s] = "%s"' % (n, s), k) for n, s, _ in sorted(NAMES, key=lambda x: -len(x[0]))]
    starting = collections.defaultdict(list)
    for w, said in words.items():
        starting[w[0]].append((w, said))
    for c in sorted(read):
        k, ch = (c,), chr(c)
        # the longest word first, then what a question says, then the neighbours, then the character alone
        rules = ['[%s] = " %s"' % (w, ''.join(map(syllable, said))) for w, said in sorted(starting.pop(ch, []), key=lambda x: (-len(x[0]), x[0]))]
        if ch in W.ASKED:
            rules += ['%s{~}[%s]\\? = " %s"' % (ASKS, ch, syllable(read[c])), '[%s]\\? = " %s"' % (ch, syllable(W.ASKED[ch]))]
        rules += ['%s[%s]%s = " %s"' % (x[:before], ch, x[before:], syllable(said)) for (before, after, x), said in near.get(ch, ())]
        groups.append((k, [M.rule(r, k) for r in rules + ['[%s] = " %s"' % (ch, syllable(read[c]))]]))
    if starting:
        raise SystemExit('words that start with characters not read: %s' % ' '.join(sorted(starting)))
    groups += [((ord(c),), [M.rule('[%s] = ""' % c, (ord(c),))]) for c in ASKS]
    # the full stop, and the comma of a list
    groups += [((ord(c),), [M.rule('[%s] = "%s"' % (c, to), (ord(c),))]) for c, to in (('。', '.'), ('、', ','))]
    # the digits and the signs, but for English's ordinals; a sign that English reads is Cantonese's to read
    english = [next(r[3] for r in dict(groups)[(ord(str(d)),)] if 0xE72F in r[0]) for d in range(10)]
    english = [''.join(map(chr, r)).strip() for r in english]
    groups = [(k, [r for r in rules if 0xE72F in r[0]] if k[0] in map(ord, N.READ + '$') and len(k) == 1 else rules) for k, rules in groups]
    lang['tables']['STTP'] = (value, M.sign_groups(groups, N, lambda text: spoken(text, words, usual, near), english))
    # the numbers, the dates, the units, in place of English's; and the marks before the words that ask
    value, groups = lang['tables']['STAN']
    ours = {(ord(c),): [M.rule(r, (ord(c),)) for r in rules] for c, rules in N.groups().items()}
    for c, rules in asking(simple, often).items():
        ours.setdefault((ord(c),), []).extend(M.rule(r, (ord(c),)) for r in rules)
    fractions = [(ord(c),) for c in '½¼¾']
    groups = [(k, rules) for k, rules in groups if not chr(k[0]).isdigit() and k not in fractions]
    groups = [(k, [r for r in rules if not has_digits(r)] + ours.pop(k, [])) for k, rules in groups]
    lang['tables']['STAN'] = (value, [g for g in groups if g[1]] + sorted(ours.items()))
    # a second, fourth or fifth tone alone: no syllable before it nor after
    value, groups = lang['tables']['STPP']
    for n in NUCLEI:
        for t, to in ALONE.items():
            c = nucleus(n, t)
            key = (ord(c),)
            rules = ['[%s]{:}%s{&} = "%s"' % (c, g, c) for g in ('',) + M.GAPS] + ['{#}{:}%s%s{:}[%s] = "%s"' % (g, m, c, c) for g in ('',) + M.GAPS for m in MARK + '+']
            groups.append((key, [M.rule(r, key) for r in rules + ['[%s] = "%s"' % (c, nucleus(n, to))]]))
    lang['tables']['STPP'] = (value, groups)
    # the syllables' stress: English's rules make a word's first syllables weaker
    # than its last, and lengthen the vowels of a content word
    value, groups = lang['tables']['STPR']
    lang['tables']['STPR'] = (value, groups + [((ord('3'),), [M.rule('[3] = "1"', (ord('3'),))])])
    # the questions that are a statement's to the end
    value, groups = lang['tables']['STGR']
    asks = sorted(set(ASKING) | {''.join(simple.get(c, c) for c in w) for w in ASKING}) + [p + '?' for p in PARTICLES]
    for c in sorted({w[0] for w in asks}):
        words = sorted((w for w in asks if w[0] == c), key=lambda w: (-len(w), w))
        groups.append(((ord(c),), [M.rule('[%s]%s = "q"' % (w.rstrip('?'), '?' if w.endswith('?') else ''), (ord(c),)) for w in words]))
    lang['tables']['STGR'] = (value, groups)
    langsrc.write_source(lang, LANG)
    print('%d characters read' % len(read))


@functools.lru_cache(None)
def can_say(said):
    try:
        return bool(syllable(said))
    except (ValueError, KeyError, IndexError):
        return False


def write(folder):
    words, usual, near = W.load(folder, can_say)
    odd = [c + ' ' + said for c, said in usual.items() if not can_say(said)]
    print('not syllables of Cantonese\'s, left out: %s' % (', '.join(odd) or 'none'))
    read = {ord(c): said for c, said in usual.items() if can_say(said) and (0x3400 <= ord(c) < 0xA000 or c == '〇')}
    W.measure(folder, words, usual, near)
    simple = W.simplified(folder)
    often = {v for c in W.often(folder) + list(OR_NOT) for v in (c, simple.get(c, c)) if ord(v) in read}
    write_language(read, words, usual, near, simple, often)
    print('%d words' % len(words))
    for names in VOICES:
        build(*names)
    if V.language_codes(CODE) != sorted(set(V.language_codes(ENGLISH)) | set(OURS)):
        raise SystemExit('the voices\' phoneme table is not the language\'s')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'write':
        write(sys.argv[2])
    elif sys.argv[1:] == ['tones']:
        compare_tones()
    else:
        raise SystemExit(__doc__)
