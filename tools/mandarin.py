"""Mandarin (00086): its sounds, its tones and its characters' readings, written
into languages/00086 and data/Language/00086 from the tables here
(docs/mandarin.md).

    python tools/mandarin.py write FOLDER
    python tools/mandarin.py tones

`tones` writes nothing: it compares the tones made here with the curves they
come from.

Orpheus's Mandarin took its sounds from British English's: x was sh, j zh and
q ch, and the vowels of zi and zhi were that of ji. This gives it sounds of
its own, from measurements of native speakers, and leaves its English (words
in Latin letters), which is British English's, as it is: no English word uses
one of these phonemes, and no character one of English's.

`write` puts in Mandarin's parts and leaves the rest, so it can be run again
after a table here changes. FOLDER has Unihan_Readings.txt, from Unicode's
Unihan.zip (https://www.unicode.org/Public/UCD/latest/ucd/): the characters'
readings (kMandarin); and the words' sources, which tools/mandarin_words.py
lists.

- chars.txt: the characters Unihan reads that were missing (DFTX), and
  Mandarin's phonemes in place of the old Chinese vowels (DFPH);
- sttp.rules: the words' readings, each character's, and the phonemes' names;
- stsy.rules, stpp.rules: the old Chinese vowels' rules taken out; in
  stpp.rules, the tones' changes beside each other; in stsy.rules, what keeps
  a word's syllables apart;
- 00086.phm: the phonemes' names, for the exceptions editor;
- the voices (Dave, Synth.vcx; James, synth2.vcx): their English phonemes as
  they are, Mandarin's made from the tables below.

A syllable is an initial, perhaps a glide, a nucleus with its tone and perhaps
n or ng: zhuang1 is zh w ang1 ng. The engine takes a syllable's tone from the
low four bits of its first phoneme flagged 0x800, so each nucleus is a phoneme
for each tone (FORMS), of the same sound. (A tone's mark of its own, with no
sound, would not do: the engine holds a blank of 40 ms for a phoneme without
units.) The readings use five, the light tone and the four; stpp.rules changes
them to the others by what is beside them.
"""
import collections
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import langsrc  # noqa: E402
import mandarin_numbers  # noqa: E402
import mandarin_words as W  # noqa: E402
import v2voices as V  # noqa: E402
import vcx  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CODE = '00086'
LANG = os.path.join(ROOT, 'languages', CODE)
DATA = os.path.join(ROOT, 'data', 'Language', CODE)
VOICES = ['Synth.vcx', 'synth2.vcx']

# a SPKR record (docs/formats.md): a rank, then 13 tracks each of a target, a
# base, a percent and two durations. The tracks: the nasal's frequency, F1 to
# F3, the levels of eight bands (the voice's lowest, F1, F2, F3 and the fixed
# ones at 3510, 4345, 5420 and 6980 Hz), the voicing.
REC = 66
TARGET, BASE, PCT, OWN, OTHER = 1, 14, 27, 40, 53
F1, F2, F3 = 1, 2, 3
L4, L5, L6, L7, L8, L9, L10, L11, VOICE = range(4, 13)

# ---- the phonemes ----
# Their codes are above the English ones', which fill Latin-1: a nucleus's
# sixteen from 0x0100 (its form is the last four bits), the others from 0x0270.
# name, flags (as English's: stops 0400, fricatives 0200, nasals 0120,
# approximants 00A0, vowels 0820 and the tone), an example
CONSONANTS = [
    ('XB', 0x0400, 'ba'), ('XP', 0x0400, 'pa'), ('XM', 0x0120, 'ma'), ('XF', 0x0200, 'fa'), ('XD', 0x0400, 'da'),
    ('XT', 0x0400, 'ta'), ('XN', 0x0120, 'na'), ('XL', 0x00A0, 'la'), ('XG', 0x0400, 'ge'), ('XK', 0x0400, 'ke'),
    ('XH', 0x0200, 'he'), ('XJ', 0x0200, 'ji'), ('XQ', 0x0200, 'qi'), ('XX', 0x0200, 'xi'), ('XZH', 0x0200, 'zhi'),
    ('XCH', 0x0200, 'chi'), ('XSH', 0x0200, 'shi'), ('XR', 0x00A0, 'ri'), ('XZ', 0x0200, 'zi'), ('XC', 0x0200, 'ci'),
    ('XS', 0x0200, 'si'),
    ('XY', 0x00A0, 'ya'), ('XW', 0x00A0, 'wa'), ('XV', 0x00A0, 'yuan'),  # the glides
    ('XNN', 0x0120, 'an'), ('XNG', 0x0120, 'ang'),                       # the endings
    ('XRR', 0x00A0, "war (the r ending)"),
]
NUCLEI = [('XA', 'a'), ('XAI', 'ai'), ('XAO', 'ao'), ('XAN', 'an'), ('XANG', 'ang'), ('XE', 'e'), ('XEI', 'ei'),
          ('XEN', 'en'), ('XENG', 'eng'), ('XER', 'er'), ('XUO', 'duo'), ('XOU', 'ou'), ('XONG', 'dong'),
          ('XI', 'yi'), ('XIN', 'yin'), ('XIE', 'ye'), ('XIAN', 'yan'), ('XZI', 'zi'), ('XZHI', 'zhi'), ('XU', 'wu'),
          ('XYU', 'yu'), ('XYUE', 'yue'), ('XYUAN', 'yuan')]
# The forms of the tones: the engine's tone numbers (TTON's records)
LIGHT, LIGHT_AFTER_3, END_3, END_4, SECOND_BEFORE_3, THIRD_BEFORE_3, FIRST_BEFORE_3 = range(5, 12)
BU, YI = 12, 13  # bu's and yi's, whose tone is the next syllable's to say; no record: the rules leave none
FORMS = range(1, 12)
PHONEMES = [(n, chr(0x0270 + k), f, ex) for k, (n, f, ex) in enumerate(CONSONANTS)] + \
    [(n + (str(t) if t < 5 else ''), chr(0x0100 + 16 * k + t), 0x0820 + t,
      '%s %s' % (ex, 'tone %d' % t if t < 5 else 'light'))
     for k, (n, ex) in enumerate(NUCLEI) for t in (LIGHT, 1, 2, 3, 4)]
# those only the rules make, with no name in the .phm
INNER = [('%s/%d' % (n, t), chr(0x0100 + 16 * k + t), 0x0820 + t, '') for k, (n, _) in enumerate(NUCLEI)
         for t in list(FORMS[LIGHT:]) + [BU] * (n == 'XU') + [YI] * (n == 'XI')]
ALL = PHONEMES + INNER
PH = {name: sym for name, sym, *_ in ALL}
OURS = {ord(sym): flags for _, sym, flags, _ in ALL}
OUR_CODES = set(range(0x0100, 0x0300))  # what an earlier run of this may have put in


def form(nucleus, t):
    """A nucleus's phoneme for a form of the tones."""
    return chr(0x0100 + 16 * next(k for k, (n, _) in enumerate(NUCLEI) if n == nucleus) + t)


# the old Chinese vowels, which no English word uses (a e u U and the toned)
OLD = '\u00d2\u00d3\u00d4\u00d6\u00d9\u00da\u00db\u00dc\u00e0\u00e1\u00e2\u00e4\u00e8\u00e9\u00ea\u00eb' \
      '\u00ec\u00ed\u00ee\u00ef\u00f2\u00f3\u00f4\u00f6\u00f9\u00fa\u00fb\u00fcaeuU'

# ---- the sounds ----
# The vowels: F1, F2, F3 of ten men of Beijing (Zee and Lee 2001, Tables 1
# and 3), the middle of the vowel. zi's and zhi's are their syllabic
# approximants; er goes from the first to the second.
ZEE = {
    'i': (300, 2443, 3385), 'yu': (310, 2031, 2419), 'e': (441, 1059, 2861), 'u': (345, 661, 2783),
    'a': (957, 1328, 2813), 'er1': (654, 1220, 2258), 'er2': (428, 1435, 1811),
    'zi': (397, 1296, 2923), 'zhi': (411, 1632, 1962),
    'in': (281, 2390, 3512), 'ong': (441, 730, 2880), 'en': (596, 1464, 2894), 'eng': (552, 1104, 2927),
    'an': (842, 1355, 2795), 'ang': (808, 1183, 2875),
}
# The diphthongs and glides, which Zee and Lee leave out: F1, F2 of the steady
# states of four men (Svantesson 1984, Tables 1, 3 and 5), carried to Zee and
# Lee's men by the straight line that best fits the eight vowels both measured.
SVANTESSON = {'i': (259, 2192), 'yu': (292, 2040), 'u': (330, 761), 'a': (849, 1334), 'e': (428, 1244),
              'er2': (469, 1402), 'zi': (389, 1232), 'zhi': (446, 1715)}
DIPHTHONGS = {
    # first steady state, second, their F3s (the vowels' they are nearest),
    # and the lengths of the first, the move between them and the second
    'ai': ((752, 1722), (382, 2108), 'a', 'i', (49, 94, 38)),
    'ei': ((460, 1705), (330, 2160), 'en', 'i', (22, 87, 55)),
    'ao': ((682, 1092), (438, 810), 'a', 'u', (91, 40, 62)),
    'ou': ((470, 1072), (342, 862), 'e', 'u', (39, 26, 104)),
    'uo': ((395, 755), (540, 1082), 'u', 'e', (110, 24, 44)),
    'ie': ((268, 2222), (552, 1935), 2945, 2635, (81, 21, 41)),
    'yue': ((320, 1987), (527, 1725), 2307, 2545, (56, 21, 73)),
}
# a's in ian and yuan (Table 5), and the glides' starts: the means of i- in
# ia, iu, iao, ian, iang; of u- in ua, uan, uang, uai, ui; of yuan and iong
SINGLE = {'ian': ((675, 1752), 'a'), 'yuan': ((602, 1575), 'a'),
          'y': ((397, 2153), 'i'), 'w': ((432, 1100), 'u'), 'v': ((324, 1985), 'yu')}

# The lengths in ms: a man of Beijing's in 424 sentences, freed of their
# context (Shih and Sproat 1996, Tables 3 to 6): the vowels, the fricatives,
# the burst and breath of a stop or an affricate.
VOWEL_MS = {'uo': 196, 'zhi': 109, 'en': 113, 'eng': 113, 'zi': 116, 'i': 120, 'yu': 121, 'u': 121, 'e': 128,
            'er': 134, 'ei': 135, 'ou': 138, 'ai': 147, 'an': 149, 'ang': 149, 'ao': 155, 'a': 160,
            'ian': 128, 'yuan': 128, 'in': 110, 'ong': 110, 'ie': 152, 'yue': 144}
# uo, ie and yue there are a glide and a vowel; here one phoneme, of
# Svantesson's lengths as 160 (a) is to his 171. i, yu and u before n and ng,
# which are shorter (his Table 2), and n and ng: what an's rhyme, 1.4 times a's
# in his Tables 1 and 2, leaves after its vowel.
CODA_MS = 85
FRICATIVE_MS = {'XH': 98, 'XF': 100, 'XSH': 113, 'XX': 119, 'XS': 122}
RELEASE_MS = {'XB': 11, 'XD': 13, 'XG': 21, 'XZH': 29, 'XZ': 43, 'XJ': 46, 'XP': 80, 'XT': 80, 'XK': 86,
              'XCH': 95, 'XC': 99, 'XQ': 113}
# The closures, from the same (Table 6). The user chose them by ear over the
# 42 ms that single syllables said with care have (Li and Gu 2015, Table 2).
CLOSURE_MS = {'XB': 21, 'XP': 20, 'XD': 18, 'XT': 16, 'XG': 19, 'XK': 18, 'XZ': 15, 'XC': 13, 'XZH': 17, 'XCH': 13,
              'XJ': 16, 'XQ': 15}
GLIDE_MS = {'y': 48, 'w': 60, 'v': 52}
# Where F2 starts after an affricate before a (Li and Gu 2015, Table 5, 4 men
# and 4 women): 1571 after z, 1860 after zh, 2159 after j. British English's
# alveolars start the voice's at 800 + half the vowel's, 1464 for a; the others
# are as much above it as there: retroflexes go half way to the vowel, palatals
# a quarter.
RETROFLEX = {F2: (1186, 50), F3: (981, 50)}
PALATAL = {F1: (150, 37), F2: (1820, 25), F3: (2500, 25)}

# The fricatives: F2, F3 (none for h: the vowel's beside it) and the levels of
# the bands F2, F3, 3510, 4345, 5420 and 6980 Hz, found by a search so that the
# voice's spectrum, measured as Svantesson (1983) measured four men's, has
# their centre of gravity and spread (critical bands) and their loudness
# against each other (dB; his Table 1, each man's readings averaged):
#        theirs              the voice's
#   s    20.9  2.1  +1.6     20.8  2.1  +1.1
#   x    20.1  1.9  +4.7     20.2  1.9  +5.0
#   sh   17.3  2.4  +5.8     17.3  2.4  +5.3
#   h    16.3  3.1  +0.9     16.3  3.1  +1.5
#   f    18.3  3.5  -8.0     18.5  3.6  -8.2
FRICATIVES = {
    'XS': (1700, 2600, (34, 30, 46, 30, 36, 56)),
    'XX': (2100, 3200, (34, 48, 56, 50, 48, 58)),
    'XSH': (1800, 2300, (39, 54, 50, 54, 50, 38)),
    'XH': (None, None, (48, 40, 50, 50, 40, 32)),
    'XF': (1350, 2550, (31, 25, 42, 18, 16, 44)),
}
H_LOW = (21, 0)  # h's two lowest bands
# Where a fricative meets its neighbour, its bands have this much of their own
# level (English's have half, which leaves a dip of 10 ms at the join); and how
# far under its level a vowel starts after a breath, dB
JOIN, ONSET_DROP = 80, 6


# ---- the tones ----
# Each tone is a target the voice moves towards through the whole syllable,
# from wherever the syllable before left it (Xu and Wang 2001; the formula is
# Prom-on, Xu and Thipakorn's, 2009). A target is a line: its slope in cents a
# syllable, its height in cents from the speakers' mean pitch, and the rate of
# the approach, a syllable. Those of the four tones are the ones that best fit
# the curves of Xu 1997 (PAIRS): eight men of Beijing, each pair of tones on
# mama in four sentences; the mean, 121.7 Hz, is the voice's pitch. Before a
# third tone, the first and the second are higher. A third before a third is
# said as a second, a little lower than a true one.
MEAN = 121.7
TARGETS = {
    1: (0, 322, 9.1), 2: (894, -761, 6.6), 3: (0, -648, 6.0), 4: (-1002, 941, 9.7),
    FIRST_BEFORE_3: (0, 322 + 45, 9.1), SECOND_BEFORE_3: (894, -761 + 104, 6.6), THIRD_BEFORE_3: (1032, -859, 7.2),
    # the light tone: the middle, approached slowly (Chen and Xu 2006): the
    # best fit of their Figure 5, three light syllables after each tone
    LIGHT: (0, -387, 2.1), LIGHT_AFTER_3: (0, -387, 2.1),
}
# After a third tone the voice bounces up (Prom-on, Liu and Xu 2012, who add a
# push to the start of the syllable after it): the push, cents a syllable
# squared, and the rate it dies at, from the same figure
BOUNCE = (3142, 1.3)
# At a phrase's end the third rises again and the fourth falls to the bottom:
# the curves of the two said alone (Xu 1997, Figure 2: Hz, each 10% of the
# syllable), approached at the tone's own rate for a syllable of their length
# (349 and 214 ms, against 191 in the pairs)
ALONE = {1: (128.3, 127.6, 128.1, 128.9, 129.9, 130.9, 131.0, 130.9, 130.8, 129.6, 128.1),
         2: (109.0, 107.6, 106.2, 106.1, 108.0, 111.9, 117.0, 123.5, 130.1, 136.0, 136.6),
         3: (104.2, 101.0, 95.3, 91.7, 88.3, 86.4, 88.8, 95.7, 103.5, 110.3, 110.1),
         4: (138.9, 139.6, 142.2, 143.3, 142.0, 137.1, 130.9, 117.5, 107.2, 99.1, 90.6)}
ENDS = {END_3: (3, 349 / 191), END_4: (4, 214 / 191)}
# Where an utterance starts: the pitch (cents) and speed (cents a syllable) of
# the tones said alone; the first tone's as far under its target as theirs
# is under the level it has there (36 cents), so that it is level here too
STARTS_AT = {1: (286, 0), 2: (-191, -220), 3: (-268, -540), 4: (229, 90), LIGHT: (0, 0)}
# How far a question with the words of a statement is above it, in semitones
# less one, at x of the sentence (Liu and Xu 2005, Figure 4, the sentences with
# no word stressed: e^(0.316 + 0.558 t^2), t to 1.62 s); and how much of it a
# question with a word that asks has (their Table 3: the last word 2.1
# semitones above the statement's, where the other's is 3.3)
QUESTION = [100 * (math.exp(0.316 + 0.558 * (1.62 * k / 10) ** 2) - 1) for k in range(11)]
ASKED = 63
LIKE = {FIRST_BEFORE_3: 1, SECOND_BEFORE_3: 2, THIRD_BEFORE_3: 2, END_3: 3, END_4: 4, LIGHT_AFTER_3: LIGHT}
# Their lengths against the first tone's: a vowel's share of a syllable said
# alone (Xu 1997: 247, 349 and 214 ms with some 28 of the m)
END_LENGTH = {END_3: (349 - 28) / (247 - 28), END_4: (214 - 28) / (247 - 28)}
# Xu 1997, Figure 3: the mean curves of the sixteen pairs (Hz), at 0, 50 and
# 100% of the first m, each quarter of its a, and the same of the second
# syllable; an m is a third of its syllable (0.343)
PAIRS = {
    '11': (128.5, 131.6, 135.6, 139.3, 140.7, 142.1, 142.0, 142.8, 144.0, 143.6, 142.2, 142.3, 138.9),
    '12': (128.9, 132.5, 137.5, 142.2, 145.1, 147.0, 144.7, 137.2, 127.1, 112.5, 112.7, 120.6, 129.1),
    '13': (131.4, 135.8, 140.9, 146.6, 149.7, 152.0, 149.5, 140.2, 124.6, 101.6, 91.3, 81.7, 75.2),
    '14': (131.8, 135.1, 140.5, 143.9, 145.7, 147.5, 147.9, 150.6, 153.5, 151.2, 141.0, 122.8, 106.1),
    '21': (123.7, 120.4, 117.4, 113.4, 115.8, 123.2, 129.6, 135.6, 138.6, 140.2, 142.3, 142.3, 139.1),
    '22': (121.5, 120.1, 117.5, 114.9, 119.4, 128.7, 135.3, 133.6, 127.7, 117.8, 119.8, 123.6, 128.3),
    '23': (124.5, 121.2, 118.2, 115.5, 120.6, 132.9, 140.5, 140.5, 130.1, 103.7, 91.1, 81.6, 76.9),
    '24': (122.1, 119.2, 116.1, 111.4, 112.7, 120.0, 128.0, 140.7, 147.0, 147.5, 138.1, 121.7, 106.2),
    '31': (123.9, 118.8, 112.2, 100.8, 94.3, 90.8, 91.4, 98.8, 112.3, 123.9, 132.3, 134.9, 132.8),
    '32': (120.6, 117.0, 110.8, 99.2, 93.3, 90.2, 88.9, 91.2, 93.3, 95.7, 101.9, 115.3, 125.8),
    '33': (120.9, 117.7, 114.4, 110.7, 115.1, 126.6, 135.3, 135.1, 125.6, 103.6, 91.3, 80.9, 75.3),
    '34': (121.9, 117.1, 110.9, 99.4, 94.5, 92.0, 92.4, 102.4, 118.8, 133.7, 134.9, 122.0, 106.4),
    '41': (130.8, 135.4, 139.5, 139.5, 133.2, 124.0, 117.6, 119.3, 125.5, 131.9, 135.6, 136.4, 132.5),
    '42': (130.9, 136.7, 141.7, 142.7, 136.4, 124.9, 113.7, 107.8, 104.8, 101.9, 105.3, 115.3, 125.7),
    '43': (134.8, 140.7, 146.8, 149.6, 143.2, 129.5, 114.7, 105.6, 100.0, 89.4, 82.6, 78.7, 75.7),
    '44': (131.5, 136.7, 140.7, 142.3, 137.1, 129.3, 125.4, 129.4, 136.2, 138.1, 131.2, 117.7, 107.0),
}


def approach(t, rate):
    """What is left at t (syllables) of the pitch and of the speed a syllable
    starts with."""
    e = math.exp(-rate * t)
    return (1 + rate * t + (rate * t) ** 2 / 2) * e, (t + rate * t * t) * e


def cents(hz):
    return 1200 * math.log2(hz / MEAN)


def tone_record(t, wider=1.0):
    """A form's record in TTON (src/synth/tones.h): at each fifth of the
    syllable the target's part, and thousandths of the pitch and of the speed
    it starts with. `wider` is how far the voice's intonation setting widens
    what it says: the tones are to be the speakers' at the voice's own."""
    target, pitch, moving = [], [], []
    for k in range(1, 6):
        x = k / 5
        if t in ENDS:
            tone, longer = ENDS[t]
            p, v = approach(x, TARGETS[tone][2] * longer)
            curve = [cents(h) for h in ALONE[tone]]
            at = curve[2 * k] - p * curve[0] - v * (curve[1] - curve[0]) * 10
        else:
            slope, height, rate = TARGETS[t]
            p, v = approach(x, rate)
            at = slope * x + height - p * height - v * slope
            if t == LIGHT_AFTER_3:
                at += BOUNCE[0] * x * x / 2 * math.exp(-BOUNCE[1] * x)
        target.append(round(at / wider))
        pitch.append(round(1000 * p))
        moving.append(round(1000 * v))
    start = [round(x / wider) for x in STARTS_AT[LIKE.get(t, t)]]
    return [0x7A01, *start, 0] + target + pitch + moving + [0, 0, 0]


def say(forms, start=None):
    """The pitch of syllables of these forms at each fifth (cents), as the
    engine makes it (oo_tone_contour)."""
    at, speed = start or STARTS_AT[LIKE.get(forms[0], forms[0])]
    out = [at]
    for t in forms:
        r = tone_record(t)
        points = [r[4 + k] + round((at * r[9 + k] + speed * r[14 + k]) / 1000) for k in range(5)]
        out += points
        at, speed = points[4], (points[4] - points[3]) * 5
    return out


def compare_tones():
    total = []
    where = [x * 0.343 / 2 for x in range(3)] + [0.343 + x * 0.657 / 4 for x in range(1, 5)]
    where += [1 + x for x in where[1:]]
    for pair, hz in PAIRS.items():
        a, b = int(pair[0]), int(pair[1])
        first = {1: FIRST_BEFORE_3, 2: SECOND_BEFORE_3, 3: THIRD_BEFORE_3}.get(a, a) if b == 3 else a
        real = []
        for k in range(11):
            j = next(i for i in range(1, 13) if where[i] >= k / 5 - 1e-9)
            share = (k / 5 - where[j - 1]) / (where[j] - where[j - 1])
            real.append(cents(hz[j - 1]) + share * (cents(hz[j]) - cents(hz[j - 1])))
        ours = say([first, b], (real[0], (real[1] - real[0]) * 5))
        off = [o - r for o, r in zip(ours, real)]
        total += off
        print('%s-%s  the men %s\n     ours    %s\n     off by %.0f cents' % (
            pair[0], pair[1], ' '.join('%5d' % r for r in real), ' '.join('%5d' % o for o in ours),
            math.sqrt(sum(x * x for x in off) / 11)))
    print('all pairs: off by %.0f cents (the mean square\'s root)' % math.sqrt(sum(x * x for x in total) / len(total)))


def line(pairs):
    """The straight line that best fits the pairs (least squares)."""
    n = len(pairs)
    mx, my = sum(x for x, _ in pairs) / n, sum(y for _, y in pairs) / n
    b = sum((x - mx) * (y - my) for x, y in pairs) / sum((x - mx) ** 2 for x, _ in pairs)
    return lambda x: round(my + b * (x - mx))


TO_F1 = line([(SVANTESSON[v][0], ZEE[v][0]) for v in SVANTESSON])
TO_F2 = line([(SVANTESSON[v][1], ZEE[v][1]) for v in SVANTESSON])


def carried(f, f3):
    return TO_F1(f[0]), TO_F2(f[1]), ZEE[f3][2] if isinstance(f3, str) else f3


# ---- pinyin ----

MARKS = {}
for _base, _row in (('a', 'āáǎà'), ('e', 'ēéěè'), ('i', 'īíǐì'), ('o', 'ōóǒò'), ('u', 'ūúǔù'), ('ü', 'ǖǘǚǜ')):
    for _t, _c in enumerate(_row, 1):
        MARKS[_c] = (_base, _t)
MARKS.update({'ń': ('n', 2), 'ň': ('n', 3), 'ǹ': ('n', 4), 'ḿ': ('m', 2)})
STARTS = ['zh', 'ch', 'sh', 'b', 'p', 'm', 'f', 'd', 't', 'n', 'l', 'g', 'k', 'h', 'j', 'q', 'x', 'r', 'z', 'c', 's']
FINALS = {
    # each final: its glide, its nucleus, its ending
    'a': ('', 'XA', ''), 'ai': ('', 'XAI', ''), 'ao': ('', 'XAO', ''), 'an': ('', 'XAN', 'XNN'),
    'ang': ('', 'XANG', 'XNG'), 'e': ('', 'XE', ''), 'ei': ('', 'XEI', ''), 'en': ('', 'XEN', 'XNN'),
    'eng': ('', 'XENG', 'XNG'), 'er': ('', 'XER', ''), 'o': ('', 'XUO', ''), 'ou': ('', 'XOU', ''),
    'ong': ('', 'XONG', 'XNG'), 'ê': ('', 'XIE', ''),
    'i': ('', 'XI', ''), 'ia': ('XY', 'XA', ''), 'ie': ('', 'XIE', ''), 'iao': ('XY', 'XAO', ''),
    'iu': ('XY', 'XOU', ''), 'ian': ('XY', 'XIAN', 'XNN'), 'in': ('', 'XIN', 'XNN'), 'iang': ('XY', 'XANG', 'XNG'),
    'ing': ('', 'XIN', 'XNG'), 'iong': ('XV', 'XONG', 'XNG'), 'io': ('XY', 'XUO', ''), 'iai': ('XY', 'XAI', ''),
    'u': ('', 'XU', ''), 'ua': ('XW', 'XA', ''), 'uo': ('', 'XUO', ''), 'uai': ('XW', 'XAI', ''),
    'ui': ('XW', 'XEI', ''), 'uan': ('XW', 'XAN', 'XNN'), 'un': ('XW', 'XEN', 'XNN'), 'uang': ('XW', 'XANG', 'XNG'),
    'ueng': ('XW', 'XENG', 'XNG'),
    'ü': ('', 'XYU', ''), 'üe': ('', 'XYUE', ''), 'üan': ('XV', 'XYUAN', 'XNN'), 'ün': ('', 'XYU', 'XNN'),
}
WHOLE = {'yi': 'i', 'ya': 'ia', 'ye': 'ie', 'yao': 'iao', 'you': 'iu', 'yan': 'ian', 'yin': 'in', 'yang': 'iang',
         'ying': 'ing', 'yong': 'iong', 'yo': 'io', 'yai': 'iai', 'wu': 'u', 'wa': 'ua', 'wo': 'uo', 'wai': 'uai',
         'wei': 'ui', 'wan': 'uan', 'wen': 'un', 'wang': 'uang', 'weng': 'ueng',
         'yu': 'ü', 'yue': 'üe', 'yuan': 'üan', 'yun': 'ün'}
# the grunts without a vowel (嗯, 呣, 哼): the nearest syllables
GRUNTS = {'n': 'en', 'ng': 'en', 'm': 'mu', 'hm': 'hen', 'hng': 'heng'}


def split(pinyin):
    """A syllable in pinyin with its tone's mark: its initial, its final (as
    FINALS has it) and its tone (0 without a mark)."""
    tone, plain = 0, ''
    for c in pinyin:
        base, t = MARKS.get(c, (c, 0))
        plain += base
        tone = tone or t
    if plain in WHOLE:
        return '', WHOLE[plain], tone
    if plain in GRUNTS:
        return split(GRUNTS[plain])[:2] + (tone,)
    start = next((s for s in STARTS if plain.startswith(s) and plain != s), '')
    final = plain[len(start):]
    if start in ('j', 'q', 'x') and final[0] == 'u':
        final = 'ü' + final[1:]
    return start, final, tone


# A syllable with an r ending (儿): its final loses its i, n or ng and gets an r
# (Lee and Zee 2003, p. 111); these get another glide or nucleus with it, the
# others keep their own
R_FINALS = {
    'ai': ('', 'XA'), 'an': ('', 'XA'), 'uai': ('XW', 'XA'), 'uan': ('XW', 'XA'), 'ei': ('', 'XEN'), 'ui': ('XW', 'XEN'),
    'i': ('XY', 'XEN'), 'in': ('XY', 'XEN'), 'ing': ('XY', 'XEN'), 'ü': ('XV', 'XEN'), 'ün': ('XV', 'XEN'),
}


def syllable(pinyin, form_of=None, r_ending=False):
    """A syllable's phonemes after its mark: + stressed, - light. form_of: the
    form its nucleus has, in place of its tone's."""
    start, final, tone = split(pinyin)
    if final not in FINALS:
        for k in range(len(pinyin) - 1, 1, -1):
            if split(pinyin[:k])[1] in FINALS and split(pinyin[k:])[1] in FINALS:
                return syllable(pinyin[:k]) + ' ' + syllable(pinyin[k:])  # a character that has two (瓲, a ton: túnwǎ)
    glide, nucleus, ending = FINALS[final]
    if final == 'i' and start in ('z', 'c', 's'):
        nucleus = 'XZI'
    elif final == 'i' and start in ('zh', 'ch', 'sh', 'r'):
        nucleus = 'XZHI'
    if r_ending and final != 'er':
        if nucleus in ('XZI', 'XZHI'):
            nucleus = 'XEN'
        elif final in R_FINALS:
            glide, nucleus = R_FINALS[final]
        ending = 'XRR'
    out = [('X' + start.upper())] if start else []
    out += [glide] if glide else []
    said = ''.join(PH[p] for p in out) + form(nucleus, form_of or tone or LIGHT) + (PH[ending] if ending else '')
    return ('+' if tone else '-') + said


def phonemes(pinyin):
    """A syllable as a word of its own."""
    return ' ' + syllable(pinyin)


def word(chars, said):
    """A word's phonemes: its syllables without a blank between them. bu's and
    yi's tones are left for the next syllable to say (tone_rules), but for yi in
    numbers, in names that end in it and at a word's end."""
    out = []
    for k, (c, p) in enumerate(zip(chars, said)):
        if p == 'r' and c == '儿' or p == 'r' and c == '兒':
            if out:
                continue
            p = 'ér'
        form_of = None
        if c == '不' and p == 'bù':
            form_of = BU
        elif c == '一' and p == 'yī' and k + 1 < len(chars) and chars[k + 1] not in ONE_BEFORE and \
                not (k and chars[k - 1] in ONE_AFTER):
            form_of = YI
        out.append(syllable(p, form_of, k + 1 < len(said) and said[k + 1] == 'r'))
    return ' ' + ''.join(out)


# ---- the rules ----

# The old accented Latin letters, which Orpheus reads as a vowel with a tone
LETTERS = {'a': 'XA', 'e': 'XE', 'i': 'XI', 'o': 'XUO', 'u': 'XU'}
ACCENTS = {'a': '\u00e4\u00e1\u00e2\u00e0', 'e': '\u00eb\u00e9\u00ea\u00e8', 'i': '\u00ef\u00ed\u00ee\u00ec',
           'o': '\u00f6\u00f3\u00f4\u00f2', 'u': '\u00fc\u00fa\u00fb\u00f9'}

# ling, and three old characters for units, which Unihan does not read: ten
# grams, a hundred grams, a gallon
UNITS = {'〇': 'líng', '兙': 'shíkè', '兡': 'bǎikè', '嗧': 'jiālún'}


# yi keeps its first tone after these (the first, the tenth and one, Monday,
# only, one of, to unify, single, the same, every one, the first days) and
# before these (the other digits, the months, hao: numbers said figure by
# figure, dates and names)
ONE_AFTER = '第十周期拜唯之统单同逐专初〇零二三四五六七八九'
ONE_BEFORE = '〇零一二三四五六七八九月号'


# the words that ask what, who, which, how, how many, why and when
ASKING = ['什么', '什麼', '甚麼', '谁', '誰', '哪', '怎', '为何', '為何', '如何', '多少', '几', '幾', '多久', '多大', '多远', '多遠',
          '多长', '多長', '多高', '干吗', '干嘛', '幹嘛']


def readings(path):
    """Each character's first reading (kMandarin: the mainland's)."""
    out = {}
    with open(path, encoding='utf-8') as f:
        for ln in f:
            if ln.startswith('U+'):
                code, field, value = ln.rstrip('\n').split('\t', 2)
                if field == 'kMandarin':
                    out[int(code[2:], 16)] = value.split()[0]
    return out


def is_character(key):
    return len(key) == 1 and (0x3400 <= key[0] < 0xA000 or key[0] == 0x3007)


def rule(text, key):
    return langsrc.parse_rule(text, key, 'tools/mandarin.py')


# what starts a word (+, - or, in English, *), after one to three blanks (a
# quote's sign is one more); a comma or a stop before it is no blank. The
# blanks are in the rules, not in the class: in a class's string a space is
# any symbol but a letter.
MARK = 'class {&} = + - *'
# A character's flags: a letter, and one the engine parts from a Latin word
# beside it (oo_rules_part_scripts, src/text/rules.c)
CHARACTER = 0x0480
N = mandarin_numbers.Numbers()
GAPS = (r'\s', r'\s\s', r'\s\s\s')


def tone_rules():
    """How a tone changes by the syllable after it (or, the light tone, before
    it): {3} is a vowel of the third tone, {:} the consonants between. A word's
    own syllables have no blank between them."""
    def before(tone, to):
        return [('[%%s]{:}%s+{:}%s' % (g, tone), to) for g in ('',) + GAPS]

    def inside(to):  # before another syllable of the phrase
        return [('[%%s]{:}%s{&}' % g, to) for g in ('',) + GAPS]

    # a third before a word that starts with two keeps its tone, as the first
    # of the two changes (买水果: mǎi shuí guǒ)
    # ({3} looks at the vowel, {#} goes past it)
    two = [('[%%s]{:}%s+{:}{3}{#}{:}+{:}{3}' % g, 3) for g in GAPS]
    # a run of words of one syllable goes by twos, the last three together when
    # they are odd: the second of two keeps its tone when two or more follow
    # (我也很想你: wó yě hén xiáng nǐ), but not before one that keeps its own
    # (我想买水果: wó xiáng mǎi shuí guǒ)
    one, more = '{#}{3}{:}\\s+{:}', '{:}\\s+{:}{3}{#}{:}\\s+{:}{3}'
    runs = [(one * k + '[%s]' + (more if k % 2 else '{:}\\s+{:}{3}'), 3 if k % 2 else THIRD_BEFORE_3)
            for k in range(6, 0, -1)]
    runs.insert(0, ('[%s]' + more + '{#}{:}+{:}{3}', THIRD_BEFORE_3))
    groups = []
    for n, _ in NUCLEI:
        by_form = {
            1: before('{3}', FIRST_BEFORE_3),
            2: before('{3}', SECOND_BEFORE_3),
            3: two + runs + before('{3}', THIRD_BEFORE_3) + inside(3) + [('[%s]', END_3)],
            4: inside(4) + [('[%s]', END_4)],
            LIGHT: [('{3}{:}%s-{:}[%%s]' % g, LIGHT_AFTER_3) for g in ('',) + GAPS],
        }
        if n == 'XU':    # bu: the second tone before a fourth
            by_form[BU] = before('{4}', 2) + inside(4) + [('[%s]', END_4)]
        elif n == 'XI':  # yi: the second before a fourth (and bu), the fourth before the others, the first alone
            by_form[YI] = before('{4}', 2) + before(form('XU', BU), 2) + \
                [r for t in (1, 2, 3) for r in before('{%d}' % t, 4)] + [('[%s]', 1)]
        for t, rules in by_form.items():
            c = form(n, t)
            groups.append(((ord(c),), [rule('%s = "%s"' % (r % c, form(n, to)), (ord(c),)) for r, to in rules]))
    return groups


# English's digits, which its rules say one by one in an ordinal past the 99th
ENGLISH_DIGITS = [' ZJRO', ' WµN', ' TØ', ' Þ3E', ' Fo|', ' FIV', ' SigS', ' S5V7', ' Ad', ' NIN']


def spoken(text, words, usual):
    """A text of characters as phonemes, by its words."""
    return ''.join(word(text[a:a + n], words[text[a:a + n]]) if n > 1 else phonemes(usual[text[a]])
                   for a, n in W.segment(text, words))


def sign_entries(entries, N):
    """The character table's entries for the signs and the letters and digits
    at full width that it lacks: as the same ones at half width, or as a blank
    that STTP's rules read."""
    have = {e[0]: e for e in entries}
    more = set(N.NAMES) | set(N.PAUSES) | set(N.RANGE) | {c for u, _ in N.UNITS for c in u} | \
        {s for s, _ in N.BETWEEN} | {c for s, _ in N.MONEY for c in s} | {'−', '‰'}
    out = [(ord(c), ord(c), 0x0001) for c in sorted(more - set(N.FULL)) if ord(c) not in have]
    have.update({e[0]: e for e in out})
    return out + [(ord(c),) + tuple(have[ord(like)][1:]) for c, like in N.FULL.items()
                  if ord(c) not in have and ord(like) in have]


def sign_groups(groups, N, say, english):
    """STTP's groups for the digits, typed or left by STAN, after English's
    ordinals (21ST), and for the signs: their names alone, and in a text a
    comma's pause for a dash or dots and nothing for the others, but for those
    that are read (≈, ℃). say: a text's phonemes; english: the digits' names."""
    have = dict(groups)
    for d in range(10):
        k = (ord(str(d)),)
        ordinals = [r for r in have.get(k, []) if any(chr(c).isalpha() for c in r[1] + r[2] if c < 0x100)]
        ordinals = [r for r in ordinals if len(r[2]) < 3 or r[0]]  # not those added below, by an earlier run
        ordinals += [rule('[%d]%s%s{ } = "%s"' % (d, '{?}' * n, x, english[d]), k)
                     for n in (3, 2, 1, 0) for x in ('ST', 'ND', 'RD', 'TH')]
        have[k] = ordinals + [rule('[%d] = "%s"' % (d, say('零一二三四五六七八九'[d])), k)]
    for c, name in N.NAMES.items():
        k = (ord(c),)
        old = [r for r in have.get(k, []) if 0xE72F not in r[0]]
        if not old:
            if c in N.PAUSES:
                old = [rule('%s[%s] = ""' % (c, c), k), rule('[%s] = ","' % c, k)]
            else:
                old = [rule('[%s] = "%s"' % (c, say(name) if c in N.READ else ' '), k)]
        have[k] = [rule('{/}[%s] = "%s "' % (N.esc(c), say(name)), k)] + old
    return list(have.items())


def write_language(read, words, cut, usual, beside):
    lang = langsrc.read_source(LANG)
    ours = OURS
    gone = ({ord(c) for c in OLD} | OUR_CODES) - set(ours)
    # the characters
    kind, entries, tail = lang['chars']['DFTX']
    chars = {c: p for c, p in read.items() if 0x4E00 <= c <= 0x9FFF or c == 0x3007}
    chars.update({ord(c): p for c, p in UNITS.items()})
    entries = [e for e in entries if e[0] not in chars] + [(c, c, CHARACTER) for c in chars]
    # the comma at full width is a comma, not the 、 of a list, whose name it had
    entries = [(c, 0x002C, f) if c == 0xFF0C else (c, to, f) for c, to, f in entries]
    entries = sorted(entries + sign_entries(entries, N))
    lang['chars']['DFTX'] = (kind, entries, tail)
    kind, entries, tail = lang['chars']['DFPH']
    entries = [e for e in entries if e[0] not in gone and e[0] not in ours] + [(c, c, f) for c, f in ours.items()]
    lang['chars']['DFPH'] = (kind, sorted(entries), tail)
    # their readings
    value, groups = lang['tables']['STTP']
    unread = [chr(k[0]) for k, _ in groups if is_character(k) and k[0] not in chars]
    groups = [g for g in groups if not is_character(g[0])]
    for k, rules in groups:
        if k == (ord('_'),):
            names = {n for n, *_ in PHONEMES} | {''.join(chr(c) for c in r[1]) for r in rules
                                                 if len(r[3]) == 1 and r[3][0] in gone | set(ours)}
            rules[:] = [r for r in rules if ''.join(chr(c) for c in r[1]).lstrip('_') not in
                        {n.lstrip('_') for n in names}]
            add = [rule('[_%s] = "%s"' % (n, s), k) for n, s, *_ in sorted(PHONEMES, key=lambda p: -len(p[0]))]
            at = next(i for i, r in enumerate(rules) if ''.join(chr(c) for c in r[1]).lstrip('_') == 'X')
            rules[at:at] = add
        elif len(k) == 1:
            for letter, accents in ACCENTS.items():
                for tone, c in enumerate(accents, 1):
                    if k[0] in (ord(c), ord(c.upper())):
                        said = PH[LETTERS[letter] + str(tone)]
                        rules[:] = [rule('{/}[%s] = " %s "' % (chr(k[0]), said), k),
                                    rule('[%s] = "%s"' % (chr(k[0]), said), k)]
    starting = collections.defaultdict(list)
    for w, said in words.items():
        starting[w[0]].append((w, word(w, said)))
    for w, parts in cut.items():
        starting[w[0]].append((w, ''.join(word(x, said) for x, said in parts)))
    for c in sorted(chars):
        k, ch = (c,), chr(c)
        # the longest word first, then what its neighbours say, then the character alone
        rules = [rule('[%s] = "%s"' % (w, said), k) for w, said in sorted(starting.pop(ch, []), key=lambda x: (-len(x[0]), x[0]))]
        said = phonemes(usual.get(ch, chars[c]))
        if ch == '了':  # 受不了
            rules.append(rule('不[了] = "%s"' % phonemes('liǎo'), k))
        for (before, after, near), p in beside.get(ch, ()):
            rules.append(rule('%s[%s]%s = "%s"' % (near[:before], ch, near[before:], phonemes(p)), k))
        if ch in '不一':  # their tone is the next syllable's to say (tone_rules)
            mark = said.replace(PH['XU4'], form('XU', BU)).replace(PH['XI1'], form('XI', YI))
            if ch == '一':  # but not in a number, an ordinal or a name that ends in it
                rules += [rule('%s[一] = "%s"' % (x, said), k) for x in ONE_AFTER]
                rules += [rule('[一]%s = "%s"' % (x, said), k) for x in ONE_BEFORE]
            said = mark
        groups.append((k, rules + [rule('[%s] = "%s"' % (ch, said), k)]))
    if starting:
        raise SystemExit('words that start with characters not read: %s' % ' '.join(sorted(starting)))
    lang['tables']['STTP'] = (value, sign_groups(groups, N, lambda text: spoken(text, words, usual), ENGLISH_DIGITS))
    # the numbers, the dates, the units
    value, groups = lang['tables']['STAN']
    ours_too = N.groups()
    groups = [g for g in groups if g[0] == (ord('I'),)]
    for c, rules in ours_too.items():
        groups.append(((ord(c),), [rule(r, (ord(c),)) for r in rules]))
    lang['tables']['STAN'] = (value, groups)
    # the old vowels' rules
    for t in ('STSY', 'STPP'):
        value, groups = lang['tables'][t]
        groups = [(k, [r for r in rules if not (set(r[0]) | set(r[1]) | set(r[2]) | set(r[3])) & (gone | set(ours))])
                  for k, rules in groups if not set(k) & (gone | set(ours))]
        lang['tables'][t] = (value, [g for g in groups if g[1]])
    # a syllable's + or - between an ending and a vowel (平安), which English's rules take out
    value, groups = lang['tables']['STSY']
    for k, rules in groups:
        if k in ((ord('+'),), (ord('-'),)):
            rules[:0] = [rule('%s[%s] = "%s"' % (PH[e], chr(k[0]), chr(k[0])), k) for e in ('XNN', 'XNG', 'XRR')]
    # the tones beside each other
    value, groups = lang['tables']['STPP']
    lang['tables']['STPP'] = (value, groups + tone_rules())
    mark = langsrc.parse_class(MARK, 'tools/mandarin.py')
    lang['classes']['OPPP'] = [c for c in lang['classes']['OPPP'] if c[0] != mark[0]] + [mark]
    # English's rules lengthen the vowels of a phrase's last content word, and
    # take a whole clause of characters for one word: not for the mark (+) a
    # character's syllable has, which one English word had too
    value, groups = lang['tables']['STPR']
    lang['tables']['STPR'] = (value, [g for g in groups if g[0] != (ord('1'),)])
    value, groups = lang['tables']['STTP']
    for k, rules in groups:
        if k == (ord('P'),):
            rules[:] = [rule('[POSTPON]{#} = "-POS*PON"', k) if langsrc.format_rule(k, r).startswith('[POSTPON]') else r
                        for r in rules]
    # the words that ask: a clause with one is a question of their kind (QUESTION)
    value, groups = lang['tables']['STGR']
    groups = [g for g in groups if not is_character(g[0])]
    for c in sorted({w[0] for w in ASKING}):
        groups.append(((ord(c),), [rule('[%s] = "q"' % w, (ord(c),)) for w in sorted(ASKING, key=lambda w: (-len(w), w)) if w[0] == c]))
    lang['tables']['STGR'] = (value, groups)
    langsrc.write_source(lang, LANG)
    print('%d characters read; not in Unihan: %s' % (len(chars), ''.join(unread) or 'none'))
    # the phoneme map
    phm = os.path.join(DATA, CODE + '.phm')
    with open(phm, 'rb') as f:
        data = f.read()
    text = data.decode('utf-8-sig' if data.startswith(b'\xef\xbb\xbf') else 'cp1252')
    lines = text.replace('\r\n', '\n').strip('\n').split('\n')
    lines = [ln for ln in lines if ln.split(',')[0][1:] not in PH and not (
        len(ln.split(',')[1]) == 1 and ln.split(',')[1] and ord(ln.split(',')[1]) in gone | set(ours))]
    lines += ['_%s,%s,%s' % (n, s, ex) for n, s, _, ex in PHONEMES]
    with open(phm, 'w', encoding='utf-8-sig', newline='\r\n') as f:  # the codes are above cp1252's
        f.write('\n'.join(lines) + '\n')


# ---- the voices ----

def bark(f):
    return 26.81 * f / (1960 + f) - 0.53


class Voice:
    """A voice's English units, and Mandarin's made from them."""

    def __init__(self, path, codes):
        self.path = path
        self.header, self.chunks = V.read_voice(path)
        l1, l2, rest = V.spkr_lists(dict(self.chunks)['SPKR'])
        if len(l1) != len(codes):
            raise SystemExit('%s: not a voice of the language\'s phoneme table' % path)
        units = V.phoneme_units(l1, len(l2))
        ours = OUR_CODES | {ord(c) for c in OLD}
        count = (len(rest) - 1) // REC
        recs = [list(rest[1 + REC * k:1 + REC * (k + 1)]) for k in range(count)]
        self.head, self.after = rest[0], rest[1 + REC * count:]
        self.records, self.units, moved = [], {}, {}
        for i, c in enumerate(codes):
            if c in ours:
                continue
            us = [list(l2[k]) for k in units[i]]
            for u in us:
                if u[0] not in moved:
                    moved[u[0]] = len(self.records)
                    self.records.append(recs[u[0]])
                u[0] = moved[u[0]]
            self.units[c] = us
        # the voice's own vowels, whose levels its new ones take
        self.vowels = [self.records[u[0]] for c in 'EieæQovhxrµAIlwyOJ' for u in self.units.get(ord(c), [])]
        self.scale = self.ratio()

    def ratio(self):
        """How far this voice's formants are from Dave's: James's English
        vowels were Dave's, each formant raised by a ratio of its own."""
        e, o = self.records[self.units[ord('E')][0][0]], self.records[self.units[ord('h')][0][0]]
        return [((e[TARGET + t] / a) * (o[TARGET + t] / b)) ** 0.5
                for t, a, b in ((F1, 300, 725), (F2, 2500, 950), (F3, 3300, 3000))]

    def model(self, symbol, unit=0):
        return list(self.records[self.units[ord(symbol)][unit][0]])

    def put(self, name, units, forms=tuple(FORMS) + (BU, YI)):
        """A phoneme's units, a nucleus's for each of its tones (or of `forms`):
        each a record, its length and its least."""
        out = []
        for rec, ms, least in units:
            self.records.append(rec)
            out.append([len(self.records) - 1, round(ms), round(least)])
        if name in dict(NUCLEI):
            for t in forms:
                if ord(form(name, t)) in OURS:
                    x = END_LENGTH.get(t, 1)
                    self.units[ord(form(name, t))] = [[r, round(ms * x), round(least * x)] for r, ms, least in out]
        else:
            self.units[ord(PH[name])] = out

    def formants(self, f):
        return [round(x * s) for x, s in zip(f, self.scale)]

    def levels(self, f):
        """A vowel's levels: those of the voice's own vowels, the nearer (in
        Bark) the more."""
        total, sums = 0, [0.0] * 4
        for r in self.vowels:
            d = math.sqrt(sum((bark(a) - bark(b)) ** 2 for a, b in zip(f, r[TARGET + F1:TARGET + F3 + 1])))
            w = 1 / (d * d + 0.05)
            total += w
            for k in range(4):
                sums[k] += w * r[TARGET + L5 + k]
        return [round(x / total) for x in sums]

    def vowel(self, f, into=40, out=40, voice=100):
        r = self.model('h')
        f = self.formants(f)
        for t, x in zip((F1, F2, F3), f):
            r[TARGET + t], r[BASE + t], r[PCT + t] = x, x // 2, 50
        for t, x in zip((L5, L6, L7, L8), self.levels(f)):
            r[TARGET + t], r[BASE + t], r[PCT + t] = x, x // 2, 50
        r[TARGET + L4], r[BASE + L4] = 47, 23
        r[TARGET + VOICE] = voice
        for t in range(F1, L8 + 1):
            r[OWN + t], r[OTHER + t] = into, out
        return r

    def locus(self, rec, places):
        for t, (base, pct) in places.items():
            rec[BASE + t], rec[PCT + t] = round(base * self.scale[t - 1]), pct
        return rec

    def hiss(self, name, rec, least=0):
        """A fricative's formants and levels in a record."""
        f2, f3, levels = FRICATIVES[name]
        if f2:
            rec[TARGET + F2], rec[TARGET + F3] = round(f2 * self.scale[1]), round(f3 * self.scale[2])
        for t, x in zip((L6, L7, L8, L9, L10, L11), levels):
            rec[TARGET + t] = max(x - least, 0)
            rec[BASE + t], rec[PCT + t] = rec[TARGET + t] * JOIN // 100, 100 - JOIN
        return rec

    def onset(self, rec):
        """The breath before a vowel: the vowel comes in at once, a little
        under its level, where English's t starts its first formant from
        nothing and leaves a dip."""
        for t in (L4, L5, L6, L7, L8):
            rec[BASE + t], rec[PCT + t], rec[OTHER + t] = -ONSET_DROP, 100, 15
        return rec


def latin_melody(chunks, english):
    """The melody of words in Latin letters: UK English's contours by stress,
    where the original's Chinese voices have none, and the range between its low
    and high levels, in the voice's own intonation. Its tunes' falls stay the
    voice's, since a phrase of characters has them too. english: UK English's
    voice of the same tables."""
    have, theirs = dict(chunks), dict(V.read_voice(os.path.join(ROOT, 'data', 'Language', '00044', english))[1])
    wider = struct.unpack_from('<I', have['VOHI'], vcx.FIELDS['intonation'][0])[0] / 50  # 50 is as written (oo_pitch_at)
    tunes, uk = list(struct.unpack('<16h', have['TPIT'])), struct.unpack('<16h', theirs['TPIT'])
    for k in (2, 6, 10, 14):
        tunes[k] = round(uk[k] / wider)
    return {'TSTR': theirs['TSTR'], 'TPIT': struct.pack('<16h', *tunes)}


def build(path, codes, table):
    v = Voice(path, codes)
    # the vowels
    for name, sound in (('XA', 'a'), ('XAN', 'an'), ('XANG', 'ang'), ('XE', 'e'), ('XEN', 'en'), ('XENG', 'eng'),
                        ('XONG', 'ong'), ('XI', 'i'), ('XIN', 'in'), ('XZI', 'zi'), ('XZHI', 'zhi'), ('XU', 'u'),
                        ('XYU', 'yu')):
        ms = VOWEL_MS[sound]
        v.put(name, [(v.vowel(ZEE[sound]), ms, ms * 0.45)])
    # a light e (的, 了, 个) is the middle vowel, en's (Lee and Zee 2003, the passage)
    v.put('XE', [(v.vowel(ZEE['en']), VOWEL_MS['e'], VOWEL_MS['e'] * 0.45)], (LIGHT, LIGHT_AFTER_3))
    # the r ending: er's second part
    v.put('XRR', [(v.vowel(ZEE['er2'], 35, 40), 70, 42)])
    for name, sound in (('XIAN', 'ian'), ('XYUAN', 'yuan')):
        ms = VOWEL_MS[sound]
        v.put(name, [(v.vowel(carried(*SINGLE[sound])), ms, ms * 0.45)])
    v.put('XER', [(v.vowel(ZEE['er1'], 40, 35), 54, 24), (v.vowel(ZEE['er2'], 35, 40), 80, 36)])
    for name, sound in (('XAI', 'ai'), ('XEI', 'ei'), ('XAO', 'ao'), ('XOU', 'ou'), ('XUO', 'uo'), ('XIE', 'ie'),
                        ('XYUE', 'yue')):
        a, b, fa, fb, (t1, t2, t3) = DIPHTHONGS[sound]
        k = VOWEL_MS[sound] / (t1 + t2 + t3)
        half = max(round(t2 * k / 2), 10)
        first, second = (t1 + t2 / 2) * k, (t3 + t2 / 2) * k
        v.put(name, [(v.vowel(carried(a, fa), 40, half), first, first * 0.45),
                     (v.vowel(carried(b, fb), half, 40), second, second * 0.45)])
    # the glides, from y and w
    for name, sound, like in (('XY', 'y', 'Y'), ('XW', 'w', 'W'), ('XV', 'v', 'Y')):
        r, f = v.model(like), v.formants(carried(*SINGLE[sound]))
        for t, x in zip((F1, F2, F3), f):
            r[TARGET + t], r[BASE + t], r[PCT + t] = x, x // 2, 50
        r[TARGET + VOICE] = 90
        v.put(name, [(r, GLIDE_MS[sound], GLIDE_MS[sound] * 0.6)])
    # n, ng, m, n, l as English's
    for name, like, ms in (('XNN', 'N', CODA_MS), ('XNG', 'n', CODA_MS), ('XM', 'M', 80), ('XN', 'N', 75), ('XL', 'L', 75)):
        v.put(name, [(v.model(like), ms, ms * 0.6)])
    # r: zhi's formants, voiced, a little noise
    r = v.model('R')
    for t, x in zip((F1, F2, F3), v.formants(ZEE['zhi'])):
        r[TARGET + t], r[BASE + t], r[PCT + t] = x, x // 2, 50
    r[TARGET + L8], r[TARGET + VOICE] = 30, 80
    v.put('XR', [(r, 80, 48)])
    # the fricatives
    place = {'XS': {}, 'XZ': {}, 'XC': {}, 'XSH': RETROFLEX, 'XZH': RETROFLEX, 'XCH': RETROFLEX,
             'XX': PALATAL, 'XJ': PALATAL, 'XQ': PALATAL}
    like = {'XS': 'S', 'XX': 's', 'XSH': 's', 'XH': 'H', 'XF': 'F'}
    for name, ms in FRICATIVE_MS.items():
        rec = v.locus(v.hiss(name, v.model(like[name])), place.get(name, {}))
        if name == 'XH':
            rec[TARGET + L4], rec[TARGET + L5] = H_LOW
        v.put(name, [(rec, ms, ms * 0.7)])
    # the stops: a closure, a burst and, for p, t and k, a breath
    for name, sym in (('XB', 'b'), ('XD', 'd'), ('XG', 'g')):
        ms = RELEASE_MS[name]
        v.put(name, [(v.model(sym, 0), CLOSURE_MS[name], CLOSURE_MS[name] * 0.7), (v.model(sym, 1), ms, ms)])
    for name, sym in (('XP', 'P'), ('XT', 'T'), ('XK', 'K')):
        ms = RELEASE_MS[name] - 20
        v.put(name, [(v.model(sym, 0), CLOSURE_MS[name], CLOSURE_MS[name] * 0.7), (v.model(sym, 1), 20, 20), (v.onset(v.model(sym, 2)), ms, ms * 0.6)])
    # the affricates: a closure, a burst, their fricative and, for c, ch and q,
    # a breath (half of what follows the burst: no measurement divides it)
    for name, hiss in (('XZ', 'XS'), ('XC', 'XS'), ('XZH', 'XSH'), ('XCH', 'XSH'), ('XJ', 'XX'), ('XQ', 'XX')):
        breathy = name in ('XC', 'XCH', 'XQ')
        shut = v.locus(v.model('T', 0), place[name])
        burst = v.locus(v.hiss(hiss, v.model('T', 1), 4), place[name])
        rub = v.locus(v.hiss(hiss, v.model(like[hiss])), place[name])
        ms = RELEASE_MS[name] - 10
        units = [(shut, CLOSURE_MS[name], CLOSURE_MS[name] * 0.7), (burst, 10, 10)]
        if breathy:
            breath = v.onset(v.locus(v.hiss(hiss, v.model('T', 2), 14), place[name]))
            units += [(rub, ms / 2, ms * 0.35), (breath, ms / 2, ms * 0.3)]
        else:
            units += [(rub, ms, ms * 0.7)]
        v.put(name, units)
    # the table's order, as the engine reads it
    new1, new2 = [], []
    for c in table:
        us = v.units[c]
        new1.append(len(new2) if us else -1)
        new2 += us
    words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + [v.head] + \
        [x for r in v.records for x in r] + v.after
    spkr = struct.pack('<%dh' % len(words), *words)
    # the tones: each form's record, after the questions' in the place of 0's
    intonation, = struct.unpack_from('<I', dict(v.chunks)['VOHI'], vcx.FIELDS['intonation'][0])
    wider = intonation / 50  # 50 is as written (oo_pitch_at)
    question = struct.pack('<22h', 0x7A02, *[round(x / wider) for x in QUESTION], ASKED, *[0] * 9)
    flat = struct.pack('<22h', 0, 0, -1, 0, *[0] * 18)  # as the original's voices without tones have
    tton = question + b''.join(struct.pack('<22h', *tone_record(t, wider)) if t in FORMS else flat for t in range(1, 16))
    made = {'SPKR': spkr, 'TTON': tton}
    made.update(latin_melody(v.chunks, os.path.basename(path).lower()))
    with open(path, 'wb') as f:
        f.write(V.write_voice(v.header, [(t, made.get(t, c)) for t, c in v.chunks]))
    print('%s: %d Mandarin phonemes made, formants %s of Dave\'s' % (
        os.path.basename(path), len(ALL), ' '.join('%.2f' % x for x in v.scale)))


def write(folder):
    read = readings(os.path.join(folder, 'Unihan_Readings.txt'))
    words, cut, usual, beside = W.load(folder, {chr(c): p for c, p in read.items()}, lambda a, b: split(a) == split(b))
    # every reading, before anything is written
    for c in read:
        if 0x4E00 <= c <= 0x9FFF:
            phonemes(read[c])
    for w in list(words):
        if any(split(p)[1] not in FINALS for p in words[w] if p != 'r'):
            print('not a syllable of Mandarin\'s, left out: %s %s' % (w, ' '.join(words.pop(w))))
    before = V.language_codes(CODE)
    table = sorted((set(before) - {ord(c) for c in OLD} - OUR_CODES) | set(OURS))
    for name in VOICES:
        build(os.path.join(DATA, name), before, table)
    write_language(read, words, cut, usual, beside)
    print('%d words, %d stretches cut again, %d readings by what is beside them' % (
        len(words), len(cut), sum(map(len, beside.values()))))
    if V.language_codes(CODE) != table:
        raise SystemExit('the voices\' phoneme table is not the language\'s')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'write':
        write(sys.argv[2])
    elif sys.argv[1:] == ['tones']:
        compare_tones()
    else:
        raise SystemExit(__doc__)
