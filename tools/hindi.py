"""Hindi (00091): its Devanagari rules and its sounds, written into
languages/00091 and data/Language/00091 from the tables here (docs/hindi.md).

    python tools/hindi.py write

Hindi is OpenOrpheus's own language, made from the research named in
docs/hindi.md; its English part (words in Latin letters) is US English's.
`write` puts in Hindi's parts and leaves the rest as it is, so it can be run
again after a table here changes:

- chars.txt: the Devanagari characters (DFTX) and Hindi's phonemes (DFPH);
- sttp.rules: a group for each Devanagari letter and sign, which reads it as
  phonemes and decides whether a consonant's inherent vowel (the schwa) is
  said, by Choudhury's rules (below), and the phonemes' names;
- stsy.rules: a group for each Hindi phoneme, which marks the syllables;
- 00091.phm: the phonemes' names, for the exceptions editor;
- stan.rules: Hindi's numbers, first in the digits' and signs' groups;
- the voices (Raaj, synth.vcx; Priya, synth2.vcx): each made again from US
  English's formant voice, Synthetic Dave, with Hindi's phonemes added, each
  the copies of the records of the US phoneme it starts from (PHONEMES), then
  given Hindi's sound from the tables below, so that a Hindi sound never
  changes the voices' English.

The schwa (Choudhury 2003, "Rule based grapheme to phoneme mapping for Hindi
speech synthesis", section 3.1, without its morphological analysis). Every
consonant letter has an inherent schwa, which a vowel sign replaces and a
virama takes away; whether a bare consonant's schwa is said follows from the
letters around it:

1. before a conjunct (a consonant with a virama) it is said;
2. a ya after a high vowel (i, ii, u, uu, vocalic r) says it;
3. a ya, ra, la or va after a virama says it;
4. before an independent vowel it is said;
5. a word's first consonant says it;
6. a word's last consonant does not (but for 3);
7. otherwise, from left to right, a consonant after one that says its vowel
   (or after a vowel) drops its own, and one after a consonant that dropped
   its vowel says it.

The engine matches a rule's left context against the text, not against what
earlier rules made of it, so 7 is written out: a consonant's left context is
the run of bare consonants before it and what stands before the run, and the
parity of the run decides. Runs of up to MAX_RUN consonants are written out.
"""
import os
import unicodedata
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import langsrc  # noqa: E402
import v2voices as V  # noqa: E402
import vcx  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CODE = '00091'
LANG = os.path.join(ROOT, 'languages', CODE)
DATA = os.path.join(ROOT, 'data', 'Language', CODE)
MAX_RUN = 6
# the voices are US English's formant voice with Hindi's phonemes added
MODEL_LANGUAGE = '00001'
MODEL_VOICE = os.path.join(ROOT, 'data', 'Language', MODEL_LANGUAGE, 'Synth.vcx')
# endings read as suffixes, the stem before them as a word (see consonant_rules)
# those whose first consonant also says its vowel, as a word's first does
OWN_SUFFIXES = ['करण']
SUFFIXES = ['ना', 'ने', 'ता', 'ते', 'कर', 'पन', 'करण']

# ---- the phonemes ----
# name, symbol, DFPH flags, the US English phoneme it starts from, an example
# (in the .phm, which is cp1252: transliterated). Vowels 0820; stops 0400 and
# voiced 0420; affricates and fricatives 0200, voiced 0220; nasals 0120;
# approximants 00A0, as US English's phonemes have them.
PHONEMES = [
    # vowels (Ohala 1999; Yadav: ten oral vowels)
    ('HAA', 'á', 0x0820, 'Q', 'kaam'),      # a: (US POT's: CAR's, h, ends in an r)
    ('HAI', 'è', 0x0820, 'e', 'hai'),       # E:
    ('HAU', 'ò', 0x0820, 'o', 'aur'),       # O:
    ('HAE', 'æ', 0x0820, 'a', 'baink'),     # ae, in loans
    ('HA', 'à', 0x0820, 'u', 'kal'),        # schwa
    ('HII', 'í', 0x0820, 'E', 'nadii'),     # i:
    ('HI', 'ì', 0x0820, 'i', 'din'),        # I
    ('HUU', 'ú', 0x0820, 'U', 'duur'),      # u:
    ('HU', 'ù', 0x0820, 'v', 'sukh'),       # U
    ('HE', 'é', 0x0820, 'A', 'mez'),        # e:
    ('HO', 'ó', 0x0820, 'O', 'log'),        # o:
    ('HEH', 'å', 0x0820, 'e', 'bahan'),     # the short E schwa becomes beside h (stsy)
    # nasal vowels
    ('HAAN', 'â', 0x0820, 'á', 'haan'),
    ('HAIN', 'ë', 0x0820, 'è', 'main'),
    ('HAUN', 'ö', 0x0820, 'ò', 'saunf'),
    ('HAN', 'ä', 0x0820, 'à', 'hansii'),
    ('HIIN', 'î', 0x0820, 'í', 'nahiin'),
    ('HIN', 'ï', 0x0820, 'ì', 'sinchaaii'),
    ('HUUN', 'û', 0x0820, 'ú', 'huun'),
    ('HUN', 'ü', 0x0820, 'ù', 'munh'),
    ('HEN', 'ê', 0x0820, 'é', 'mein'),
    ('HON', 'ô', 0x0820, 'ó', 'gon'),
    # stops: velar, palatal (affricates), retroflex, dental, labial
    ('HKH', 'Õ', 0x0400, 'K', 'khaanaa'),
    ('HK', 'Ã', 0x0400, 'k', 'kal'),
    ('HGH', 'Ê', 0x0420, 'G', 'ghar'),
    ('HG', 'Ç', 0x0420, 'G', 'gaanaa'),
    ('HCH', 'Ì', 0x0200, 'c', 'chaataa'),
    ('HC', 'ç', 0x0200, 'c', 'chaay'),
    ('HJH', 'Í', 0x0220, 'j', 'jhanDaa'),
    ('HJ', 'Î', 0x0220, 'j', 'jal'),
    ('HTTH', 'Ð', 0x0400, 'T', 'ThanDaa'),
    ('HTT', 'Þ', 0x0400, 'f', 'Tamaatar'),
    ('HDDH', 'Ù', 0x0420, 'D', 'Dhol'),
    ('HDD', 'Ý', 0x0420, 'D', 'Dar'),
    ('HTH', 'ð', 0x0400, 'T', 'thaalii'),
    ('HT', 'þ', 0x0400, 'f', 'tum'),
    ('HDH', 'ÿ', 0x0420, 'D', 'dhan'),
    ('HD', 'ý', 0x0420, 'D', 'din'),
    ('HPH', 'Ô', 0x0400, 'P', 'phal'),
    ('HP', 'õ', 0x0400, 'p', 'paanii'),
    ('HBH', 'ß', 0x0420, 'B', 'bhaaii'),
    ('HB', 'Â', 0x0420, 'B', 'bal'),
    # nasals
    ('HNG', 'Ä', 0x0120, 'n', 'rang'),
    ('HNY', 'Ñ', 0x0120, 'N', 'panchii'),
    ('HNN', 'Å', 0x0120, 'N', 'baaN'),
    ('HN', 'ñ', 0x0120, 'N', 'naam'),
    ('HM', 'Æ', 0x0120, 'M', 'maa'),
    # approximants, flaps, fricatives
    ('HY', 'È', 0x00A0, 'Y', 'yah'),
    ('HRRH', 'ø', 0x00A0, 'R', 'paRhnaa'),
    ('HRR', 'Ø', 0x00A0, 'R', 'laRkaa'),
    ('HR', 'Ò', 0x00A0, 'R', 'raam'),
    ('HL', 'Ë', 0x00A0, 'L', 'log'),
    ('HV', 'É', 0x00A0, 'W', 'vah'),
    ('HSH', 'Ö', 0x0200, 's', 'shaam'),
    ('HS', 'Ó', 0x0200, 'S', 'sab'),
    ('HZ', 'Ú', 0x0220, 'Z', 'zaraa'),
    ('HF', 'Û', 0x0200, 'F', 'film'),
    ('HX', 'Ü', 0x0200, 'H', 'xaas'),
    ('HH', 'Ï', 0x0200, 'H', 'haath'),
]
PH = {name: sym for name, sym, *_ in PHONEMES}
VOWELS = {'HAA', 'HAI', 'HAU', 'HAE', 'HA', 'HII', 'HI', 'HUU', 'HU', 'HE', 'HO', 'HEH',
          'HAAN', 'HAIN', 'HAUN', 'HAN', 'HIIN', 'HIN', 'HUUN', 'HUN', 'HEN', 'HON'}
NASAL = {'HAA': 'HAAN', 'HAI': 'HAIN', 'HAU': 'HAUN', 'HA': 'HAN', 'HII': 'HIIN', 'HI': 'HIN',
         'HUU': 'HUUN', 'HU': 'HUN', 'HE': 'HEN', 'HO': 'HON', 'HAE': 'HAIN'}
LONG = {'HAA', 'HAI', 'HAU', 'HII', 'HUU', 'HE', 'HO', 'HAE'}


# ---- the sounds (docs/hindi.md has each source and what it settles) ----
# Raaj's vowels: F1 and F2 in Hz, the means of five male speakers from Delhi
# (Yadav, "Acoustic space of Hindi vowels", IJL 3, p. 162). F3 and the bands'
# levels stay those of the US vowel each starts from. Hindi's ae (in loans)
# is not measured there and keeps its model's.
RAAJ_VOWELS = {
    'HII': (289, 2235), 'HI': (395, 1763), 'HE': (410, 2217), 'HAI': (586, 1784), 'HA': (639, 1481),
    'HAA': (816, 1179), 'HAU': (573, 1120), 'HO': (432, 928), 'HUU': (334, 862), 'HU': (389, 1163),
    'HEH': (586, 1784),
}
# Priya's vowels: the means of five female speakers of the same study (p. 162).
PRIYA_VOWELS = {
    'HII': (294, 2684), 'HI': (430, 2367), 'HE': (455, 2494), 'HAI': (768, 2056), 'HA': (737, 1683),
    'HAA': (881, 1309), 'HAU': (688, 1053), 'HO': (428, 913), 'HUU': (388, 1023), 'HU': (410, 1259),
    'HEH': (768, 2056),
}
# Her other formants, her English phonemes' and the consonants' (whose sources
# measured men), are Raaj's scaled: F1 and F2 by the medians of the women's to
# the men's in Yadav's ten vowels (1.099, 1.131); F3, which Yadav does not
# measure, by the engine's own second voices' (Orpheus 2's: 1.077).
PRIYA_SCALE = (1.099, 1.131, 1.077)
# The voices: file, name, uid (the language's number, then the voice's),
# gender (1 female, 2 male), pitch (Hz), flags (0x1000 the language's
# default voice; 0x40 as every formant voice), vowels, scale. Raaj is the first
# formant voice at the formant voices' 100 Hz; Priya the second, at the
# 175 Hz of the other female formant voices (Marija, Katka, Isabel, Anne,
# Megan), the user's choice.
VOICES = [
    ('synth.vcx', 'Raaj', 0x005B0200, 2, 100, 0x1040, None, None),
    ('synth2.vcx', 'Priya', 0x005B2000, 1, 175, 0x0040, PRIYA_VOWELS, PRIYA_SCALE),
]
MADE = '16/12/2026'
# The vowels' lengths (inherent and least, ms): the long ones those of the US
# long vowels they start from, e and o one unit as monophthongs; the short
# ones 1/2.4 of the long ones' mean, the ratio of Hindi's short and long
# vowels in Ohala and Ohala 1992 (75.3 and 181.9 ms).
VOWEL_LENGTHS = {'HE': (180, 60), 'HO': (180, 60), 'HAI': (190, 70),
                 'HA': (80, 35), 'HI': (80, 35), 'HU': (80, 35), 'HEH': (80, 35)}
# A nasal vowel: the first formant's band 8 lower (track 5), so that the nasal
# band (track 4) stands out over it, as in the nasal consonants.
NASAL_F1_DROP = 8
# The places' formants where /a/ begins, F1 F2 F3 in Hz (Agrawal and Stevens
# 1992, Table II): each stop, affricate and nasal of the place is pointed at
# them, its base set so that its boundary with Raaj's /a/ comes out there.
PLACES = {
    'bilabial': ((500, 1000, 2200), ['HP', 'HPH', 'HB', 'HBH', 'HM']),
    'dental': ((450, 1600, 2500), ['HT', 'HTH', 'HD', 'HDH', 'HN']),
    'retroflex': ((450, 1800, 2700), ['HTT', 'HTTH', 'HDD', 'HDDH', 'HNN', 'HRR', 'HRRH']),
    'palatal': ((400, 2100, 2800), ['HC', 'HCH', 'HJ', 'HJH', 'HNY']),
    'velar': ((550, 1500, 2400), ['HK', 'HKH', 'HG', 'HGH', 'HNG']),
}
# Before a retroflex stop the vowel's F3 comes down toward its F2: at the vowel's
# end, in /aa/, 641 Hz above it (Agrawal, Bansal and Sinha 2019, ICA, Table 2:
# Hindi, P_V, F3-F2), where Agrawal and Stevens's F2 into /a/ is 1800. So the
# retroflex stops' closure, which the vowel before them moves to, has F3 at
# F2 + 641; their release keeps Agrawal and Stevens's 2700.
RETROFLEX_STOPS = ['HTT', 'HTTH', 'HDD', 'HDDH']
RETROFLEX_VC_GAP = 641
# The sonorants' formants, F1 F2 F3 (Agrawal and Stevens 1992, Table III):
# their own targets. The tap r is short.
SONORANTS = {'HL': (350, 1500, 2500), 'HR': (700, 1500, 2500), 'HV': (400, 900, 2250),
             'HY': (300, 2400, 3100), 'HM': (250, 1000, 2500), 'HN': (250, 1500, 2600)}
TAP_LENGTH = (40, 20)
# A breathy stop: its voiced stop's units, then its aspirated stop's
# aspiration half voiced: voicing and aspiration noise together (Agrawal and
# Stevens 1992, IV (iv)), for longer than the voiceless aspiration (Table IV).
BREATHY = {'HBH': ('HB', 'HPH'), 'HDH': ('HD', 'HTH'), 'HDDH': ('HDD', 'HTTH'), 'HJH': ('HJ', 'HTH'),
           'HGH': ('HG', 'HKH'), 'HRRH': ('HRR', 'HTTH')}
BREATHY_VOICING, BREATHY_LENGTH = 50, (90, 30)
# Hindi's h is breathy voiced (Ohala 1999): half voiced.
H_VOICING = 50


def ph(*names):
    return ''.join(PH[n] for n in names)


SCHWA = ph('HA')

# ---- the letters ----
VIRAMA, NUKTA, ANUSVARA, CANDRABINDU, VISARGA = '्', '़', 'ं', 'ँ', 'ः'
ZWNJ, ZWJ = '\u200c', '\u200d'
# consonant letters (Ohala 1999): their phonemes
CONSONANTS = {
    'क': ('HK',), 'ख': ('HKH',), 'ग': ('HG',), 'घ': ('HGH',), 'ङ': ('HNG',),
    'च': ('HC',), 'छ': ('HCH',), 'ज': ('HJ',), 'झ': ('HJH',), 'ञ': ('HNY',),
    'ट': ('HTT',), 'ठ': ('HTTH',), 'ड': ('HDD',), 'ढ': ('HDDH',), 'ण': ('HNN',),
    'त': ('HT',), 'थ': ('HTH',), 'द': ('HD',), 'ध': ('HDH',), 'न': ('HN',),
    'प': ('HP',), 'फ': ('HPH',), 'ब': ('HB',), 'भ': ('HBH',), 'म': ('HM',),
    'य': ('HY',), 'र': ('HR',), 'ल': ('HL',), 'व': ('HV',),
    'श': ('HSH',), 'ष': ('HSH',), 'स': ('HS',), 'ह': ('HH',),
    'ळ': ('HL',),   # the Marathi la
    'ऩ': ('HN',), 'ऱ': ('HR',), 'ऴ': ('HL',),  # nukta forms of na, ra, la
}
# a consonant with a nukta, written with it or as one letter
NUKTA_FORMS = {
    'क': ('क़', ('HK',)),    # qa, said as ka
    'ख': ('ख़', ('HX',)),    # xa
    'ग': ('ग़', ('HG',)),    # gha (the fricative), said as ga
    'ज': ('ज़', ('HZ',)),    # za
    'ड': ('ड़', ('HRR',)),   # the flap
    'ढ': ('ढ़', ('HRRH',)),  # the breathy flap
    'फ': ('फ़', ('HF',)),    # fa
    'य': ('य़', ('HY',)),
}
# vowel signs and independent vowels: their vowel; the vocalic r is ri
SIGNS = {
    'ा': ('HAA',), 'ि': ('HI',), 'ी': ('HII',), 'ु': ('HU',), 'ू': ('HUU',),
    'ृ': ('HR', 'HI'), 'ॄ': ('HR', 'HII'), 'े': ('HE',), 'ै': ('HAI',),
    'ो': ('HO',), 'ौ': ('HAU',), 'ॅ': ('HAE',), 'ॉ': ('HAU',),
    'ॆ': ('HE',), 'ॊ': ('HO',), 'ॢ': ('HL', 'HI'), 'ॣ': ('HL', 'HII'),
}
INDEPENDENT = {
    'अ': ('HA',), 'आ': ('HAA',), 'इ': ('HI',), 'ई': ('HII',), 'उ': ('HU',),
    'ऊ': ('HUU',), 'ऋ': ('HR', 'HI'), 'ॠ': ('HR', 'HII'), 'ए': ('HE',),
    'ऐ': ('HAI',), 'ओ': ('HO',), 'औ': ('HAU',), 'ऍ': ('HAE',), 'ऑ': ('HAU',),
    'ऎ': ('HE',), 'ऒ': ('HO',), 'ऌ': ('HL', 'HI'), 'ॡ': ('HL', 'HII'),
}
YA, JA, NYA, RA, VA = 'य', 'ज', 'ञ', 'र', 'व'
SHORT_INDEPENDENT = ['अ', 'इ', 'उ', 'ऋ', 'ऍ', 'ऑ', 'ऎ', 'ऒ']
SHORT_SIGNS = ['ि', 'ु', 'ृ', 'ॅ', 'ॉ', 'ॆ', 'ॊ']
HIGH = ['ि', 'ी', 'ु', 'ू', 'ृ', 'इ', 'ई', 'उ', 'ऊ', 'ऋ']
KEEPS_AFTER_VIRAMA = ['य', 'र', 'ल', 'व']  # ya, ra, la, va
# the stops and nasals an anusvara takes the place of before them: its nasal
PLACE_NASAL = {}
for letters, nasal in (('कखगघ', 'HNG'), ('चछजझ', 'HNY'),
                       ('टठडढण', 'HNN'), ('तथदधन', 'HN'),
                       ('पफबभम', 'HM')):
    for c in letters:
        PLACE_NASAL[c] = nasal

# ---- the character table ----


def dftx_entries():
    """Devanagari's entries: (char, maps to, flags)."""
    out = []
    for c in range(0x0900, 0x0980):
        ch = chr(c)
        if c in (0x0964, 0x0965):
            out.append((c, ord('.'), 0x8200))       # danda, double danda: a full stop
        elif 0x0966 <= c <= 0x096F:
            out.append((c, ord('0') + c - 0x0966, 0x0100))  # the digits
        elif c == 0x0970:
            out.append((c, c, 0x0001))               # the abbreviation sign
        elif ch in CONSONANTS or 0x0958 <= c <= 0x095F or 0x0978 <= c <= 0x097F:
            out.append((c, c, 0x0084))
        elif ch in SIGNS or ch in INDEPENDENT or c in (0x0904, 0x093A, 0x093B, 0x094E, 0x094F,
                                                      0x0955, 0x0956, 0x0957, 0x0972, 0x0973, 0x0974,
                                                      0x0975, 0x0976, 0x0977, 0x0950):
            out.append((c, c, 0x00C0))
        else:
            out.append((c, c, 0x0080))              # the signs: virama, nukta, anusvara...
    out.append((0x20B9, 0x20B9, 0x0001))  # the rupee sign
    out.append((0x2212, ord('-'), 0x0001))  # the minus sign, as the hyphen-minus
    out.append((0x200C, 0x200C, 0x0080))
    out.append((0x200D, 0x200D, 0x0080))
    return out


# ---- the text to phonemes rules ----
# classes of OPTX, the text's, which are Hindi's own
C_SIGN, C_INDEP, C_BARE, C_HIGH, C_STOP, C_VOWEL, C_SHORT = '(', ')', '-', ';', '`', '|', '>'
NASAL_SIGNS = [ANUSVARA, CANDRABINDU, VISARGA]


def cls(k):
    return '{%s}' % k


def classes():
    bare = []
    for c in CONSONANTS:
        if c in NUKTA_FORMS:
            bare.append(c + NUKTA)
    bare += list(CONSONANTS) + [p for p, _ in NUKTA_FORMS.values()]
    return [
        (C_SIGN, list(SIGNS)),
        (C_INDEP, list(INDEPENDENT)),
        (C_BARE, bare),
        (C_HIGH, HIGH),
        (C_STOP, list(PLACE_NASAL)),
        (C_VOWEL, list(SIGNS) + list(INDEPENDENT) + NASAL_SIGNS),
        # what an anusvara before a stop follows when it is that stop's nasal:
        # a short vowel's sign, or a consonant (its schwa)
        (C_SHORT, SHORT_SIGNS + SHORT_INDEPENDENT + [NUKTA] + list(CONSONANTS) + [p for p, _ in NUKTA_FORMS.values()]),
    ]


def consonant_rules(unit, sound, ya=False, keeps=False):
    """The rules of a consonant (unit: its letters as a target, sound: its
    phonemes), as lines, in Choudhury's order: what is not a bare consonant
    (a vowel sign, a virama, a nasal sign after it), then 2, 3 and 4, which
    keep the vowel, before 5 and 6, then 7 (the conjunct) and 8 (the runs)."""
    t = '[%s]' % unit
    p, ps = sound, sound + SCHWA
    out = [
        '%s%s = "%s"' % (t, cls(C_SIGN), p),                  # a vowel sign: its own rule says it
        '%s%s = "%s"' % (t, VIRAMA, p),                       # a virama: no vowel
        '%s%s%s = "%s"' % (t, ANUSVARA, cls(C_STOP), ps),     # the anusvara before a stop is a nasal
        '%s%s = "%s"' % (t, ANUSVARA, sound + ph('HAN')),     # elsewhere it nasalises the vowel
        '%s%s = "%s"' % (t, CANDRABINDU, sound + ph('HAN')),
        '%s%s = "%s"' % (t, VISARGA, ps),
    ]
    if ya:  # 2
        out.append('%s%s = "%s"' % (cls(C_HIGH), t, ps))
    if unit == VA:  # but not a va after ra at a word's end: purv, garv (McGregor)
        out.append('%s%s%s{ } = "%s"' % (RA, VIRAMA, t, p))
    if unit == RA:  # nor a ra at a word's end: kshetr, mitr, patr, chaatr (McGregor)
        out.append('%s%s{ } = "%s"' % (VIRAMA, t, p))
    if keeps:  # 3: a ya, ra, la or va after a virama says its vowel, at a word's end too
        out.append('%s%s%s = "%s"' % (cls(C_BARE), VIRAMA, t, ps))
    out += [
        '%s%s = "%s"' % (t, cls(C_INDEP), ps),                # 4
        '{ }%s{ } = "%s"' % (t, ps),                          # 5 before 6: a word of one letter
        '%s{ } = "%s"' % (t, p),                              # 6
        '%s%s%s = "%s"' % (t, cls(C_BARE), VIRAMA, ps),       # 7: before a conjunct
        '%s%s{ } = "%s"' % (t, cls(C_BARE), ps),              # 7: before the last consonant, which 6 made silent
    ]
    # an ending that is a suffix of its own (SUFFIXES): the stem before it
    # goes as a word, 5 to 7, but after a conjunct, which goes on as without
    # it; and the suffix's first consonant, when it is bare, as a word's first
    for suffix in OWN_SUFFIXES:
        if suffix[0] == unit:
            out.append('[%s]%s{ } = "%s"' % (suffix[0], suffix[1:], ps))
    for suffix in SUFFIXES:
        out += [
            '{ }%s%s{ } = "%s"' % (t, suffix, ps),            # a stem of one consonant (5)
            '%s%s%s{ } = "%s"' % (VIRAMA, t, suffix, ps),     # after a conjunct, as without the suffix
            '%s%s{ } = "%s"' % (t, suffix, p),                # the stem's last (6)
            '%s%s%s{ } = "%s"' % (t, cls(C_BARE), suffix, ps),  # before the stem's last (7)
        ]
    # 8: n bare consonants before this one. After a ya that kept its vowel by
    # 2, a virama or a word's start (5), the next drops its vowel, the one after
    # keeps it...; after a vowel the next keeps it, the one after drops it.
    for n in range(1, MAX_RUN + 1):
        out.append('%s%s%s%s = "%s"' % (cls(C_HIGH), YA, cls(C_BARE) * (n - 1), t, ps if n % 2 == 0 else p))
    # an anusvara before a stop after a short vowel or a schwa is that stop's
    # nasal (Choudhury 2003, 5), a consonant: what follows goes as after a
    # virama. After a long vowel, or before anything else, it nasalises the
    # vowel, and what follows goes as after a vowel.
    if unit[0] in PLACE_NASAL:
        out.append('%s%s%s = "%s"' % (cls(C_SHORT), ANUSVARA, t, ps))
    for n in range(1, MAX_RUN + 1):
        out.append('%s%s%s%s%s = "%s"' % (cls(C_SHORT), ANUSVARA, cls(C_STOP), cls(C_BARE) * (n - 1), t,
                                          ps if n % 2 == 0 else p))
    for n in range(0, MAX_RUN + 1):
        run = cls(C_BARE) * n
        out.append('{ }%s%s = "%s"' % (run, t, ps if n % 2 == 0 else p))
        out.append('%s%s%s = "%s"' % (VIRAMA, run, t, ps if n % 2 == 0 else p))
        out.append('%s%s%s = "%s"' % (cls(C_VOWEL), run, t, p if n % 2 == 0 else ps))
    out.append('%s = "%s"' % (t, ps))
    return out


def vowel_rules(letter, sound, indep):
    """A vowel sign's or independent vowel's rules."""
    t = '[%s]' % letter
    names = list(sound)
    v = names[-1]
    oral = ph(*names)
    nasal = ph(*(names[:-1] + [NASAL[v]]))
    # before an anusvara and a stop: a short vowel stays oral (the anusvara
    # says the stop's nasal), a long one is nasalised (Choudhury 2003, 5)
    before_stop = nasal if v in LONG else oral
    return [
        '%s%s%s = "%s"' % (t, ANUSVARA, cls(C_STOP), before_stop),
        '%s%s = "%s"' % (t, ANUSVARA, nasal),
        '%s%s = "%s"' % (t, CANDRABINDU, nasal),
        '%s = "%s"' % (t, oral),
    ]


# The signs' names, for a sign that stands alone, as a screen reader sends a
# typed one (Wiktionary: halant, the virama; bindu, the anusvara; candrabindu;
# nuqta, its q said as k like the letter's; visarga). NVDA's Hindi character
# descriptions call them by the same names. The vowel signs say their vowels.
SIGN_NAMES = {
    VIRAMA: 'HH HA HL HA HN HT',
    ANUSVARA: 'HB HI HN HD HU',
    CANDRABINDU: 'HC HA HN HD HR HA HB HI HN HD HU',
    NUKTA: 'HN HU HK HT HAA',
    VISARGA: 'HV HI HS HA HR HG',
}


def lone(c):
    """The rule for the sign c standing alone, to go first in its group."""
    return '{ }[%s]{ } = " %s "' % (c, ph(*SIGN_NAMES[c].split()))


def sign_rules():
    """The anusvara, chandrabindu, visarga, virama, nukta and the rest."""
    groups = []
    long_letters = [c for c, s in list(SIGNS.items()) + list(INDEPENDENT.items()) if s[-1] in LONG]
    rules = [lone(ANUSVARA)]
    rules += ['%s[%s]%s = ""' % (c, ANUSVARA, cls(C_STOP)) for c in long_letters]
    rules += ['[%s]%s = "%s"' % (ANUSVARA, c, ph(PLACE_NASAL[c])) for c in PLACE_NASAL]
    rules.append('[%s] = ""' % ANUSVARA)
    groups.append((ANUSVARA, rules))
    groups.append((CANDRABINDU, [lone(CANDRABINDU), '[%s] = ""' % CANDRABINDU]))
    groups.append((VISARGA, [lone(VISARGA), '[%s] = "%s"' % (VISARGA, ph('HH'))]))
    groups.append((VIRAMA, [lone(VIRAMA), '[%s] = ""' % VIRAMA]))
    groups.append((NUKTA, [lone(NUKTA), '[%s] = ""' % NUKTA]))
    groups.append(('ऽ', ['[ऽ] = ""']))                 # avagraha
    groups.append(('ॐ', ['[ॐ] = "%s"' % ph('HO', 'HM')]))  # om
    groups.append((ZWNJ, ['[%s] = ""' % ZWNJ]))
    groups.append((ZWJ, ['[%s] = ""' % ZWJ]))
    for c in ('॑', '॒', '॓', '॔', 'ॱ'):
        groups.append((c, ['[%s] = ""' % c]))
    return groups


# Each digit's name, for a digit the anomalies' numbers do not reach: spelled
# (typed, or read a character at a time, when STAN does not run), with
# parameter 16 (Anomalies) off (a number digit by digit), or before a letter
# (4G). They are NUMBERS' 0 to 9 (chah with its h, which STSY says with the e
# it has beside h).
DIGITS = ['HSH HUU HN HY HA', 'HE HK', 'HD HO', 'HT HII HN', 'HC HAA HR', 'HP HAAN HC', 'HCH HA HH',
          'HS HAA HT', 'HAA HTTH', 'HN HAU']


def is_ordinal(rule):
    """Whether a rule of US English's for a digit reads an ordinal: its
    target or what follows it has a letter (ST, ND, RD, TH)."""
    return any(chr(c).isalpha() for c in rule[1] + rule[2] if c < 0x100)


def digit_groups():
    """STTP's rules for the digits, last in their groups, after the ordinals."""
    return {str(d): ['[%d] = " %s "' % (d, ph(*names.split()))] for d, names in enumerate(DIGITS)}


def sttp_groups():
    """Hindi's groups of STTP: (key, rule lines), each letter's function
    words first."""
    words = function_word_rules()
    return [(k, words.get(k, []) + lines) for k, lines in letter_groups()]


def letter_groups():
    groups = []
    for c, sound in CONSONANTS.items():
        s = ph(*sound)
        keeps = c in KEEPS_AFTER_VIRAMA
        if c in NUKTA_FORMS:
            pre, nsound = NUKTA_FORMS[c]
            groups.append((c + NUKTA, consonant_rules(c + NUKTA, ph(*nsound), ya=c == YA, keeps=keeps)))
            groups.append((pre, consonant_rules(pre, ph(*nsound), ya=c == YA, keeps=keeps)))
        if c == JA:  # jna is said gya: the ja a ga, the nya a ya
            groups.append((c, ['[%s]%s%s = "%s"' % (c, VIRAMA, NYA, ph('HG'))] + consonant_rules(c, s, keeps=keeps)))
            continue
        if c == NYA:
            y = ph('HY')
            gya = [JA + VIRAMA + ln for ln in consonant_rules(c, y)[:6]]
            gya += ['%s%s[%s] = "%s"' % (JA, VIRAMA, c, y + SCHWA)]
            groups.append((c, gya + consonant_rules(c, s, keeps=keeps)))
            continue
        groups.append((c, consonant_rules(c, s, ya=c == YA, keeps=keeps)))
    for c, sound in SIGNS.items():
        groups.append((c, vowel_rules(c, sound, False)))
    for c, sound in INDEPENDENT.items():
        groups.append((c, vowel_rules(c, sound, True)))
    groups += sign_rules()
    return groups


# ---- the numbers (STAN) ----
# 0 to 99 (McGregor 1987, Outline of Hindi Grammar, pp. 61-62, as Wikipedia's
# "Hindustani numerals" gives them in Latin letters; 6 as chah, written
# with its h), and the place names of the Indian grouping: a number is read
# in groups from the right, the last two digits, the hundreds, then two
# digits each of thousands, lakhs and crores: 1,23,45,678 is 1 crore,
# 23 lakh, 45 thousand, 6 hundred, 78, and a tenth digit hundreds of
# crores (1,40,00,00,000 is 140 crore).
NUMBERS = [
    'शून्य', 'एक', 'दो', 'तीन', 'चार',
    'पाँच', 'छह', 'सात', 'आठ', 'नौ',
    'दस', 'ग्यारह', 'बारह', 'तेरह',
    'चौदह', 'पंद्रह', 'सोलह',
    'सत्रह', 'अठारह', 'उन्नीस',
    'बीस', 'इक्कीस', 'बाईस', 'तेईस',
    'चौबीस', 'पच्चीस', 'छब्बीस',
    'सत्ताईस', 'अट्ठाईस',
    'उनतीस', 'तीस', 'इकत्तीस',
    'बत्तीस', 'तैंतीस', 'चौंतीस',
    'पैंतीस', 'छत्तीस', 'सैंतीस',
    'अड़तीस', 'उनतालीस', 'चालीस',
    'इकतालीस', 'बयालीस',
    'तैंतालीस', 'चवालीस',
    'पैंतालीस', 'छियालीस',
    'सैंतालीस', 'अड़तालीस',
    'उनचास', 'पचास', 'इक्यावन',
    'बावन', 'तिरपन', 'चौवन', 'पचपन',
    'छप्पन', 'सत्तावन', 'अट्ठावन',
    'उनसठ', 'साठ', 'इकसठ', 'बासठ',
    'तिरसठ', 'चौंसठ', 'पैंसठ',
    'छियासठ', 'सड़सठ', 'अड़सठ',
    'उनहत्तर', 'सत्तर', 'इकहत्तर',
    'बहत्तर', 'तिहत्तर', 'चौहत्तर',
    'पचहत्तर', 'छिहत्तर',
    'सतहत्तर', 'अठहत्तर',
    'उनासी', 'अस्सी', 'इक्यासी',
    'बयासी', 'तिरासी', 'चौरासी',
    'पचासी', 'छियासी', 'सत्तासी',
    'अट्ठासी', 'नवासी', 'नब्बे',
    'इक्यानवे', 'बानवे', 'तिरानवे',
    'चौरानवे', 'पचानवे', 'छियानवे',
    'सत्तानवे', 'अट्ठानवे',
    'निन्यानवे',
]
HUNDRED = 'सौ'
# Above the crores, the crores are counted as any number is, as Wikipedia's
# table of the large numbers (after McGregor) gives them in its "_ karoD"
# column: 10^9 sau karoD, 10^10 ek hazaar karoD, 10^12 ek laakh karoD, 10^14
# ek karoD karoD; so the places 10, 12 and 14 are thousands, lakhs and crores
# again, and 9 is hundreds, up to sixteen digits.
PLACE_WORDS = {3: 'हज़ार', 5: 'लाख', 7: 'करोड़', 10: 'हज़ार', 12: 'लाख', 14: 'करोड़'}
POINT, PERCENT = 'दशमलव', 'प्रतिशत'
# A negative number: rinn before it (CLDR's Hindi spell-out rules, "-x: rinn >>").
MINUS = 'ऋण'
# Seconds, after a time's minutes (Wiktionary: sekanD, the second of time):
# 10:30:45 is das bajkar tiis minaT paiMtaaliis sekanD.
SEKAND = 'सेकंड'
# Ordinals (Wikipedia's "Hindustani grammar", after McGregor 1987): the first
# four and the sixth are words of their own, written with the digit and the
# word's end (1ला, 2री, 3रे, 4था, 6ठा); the others are the number and -vaa
# (5वाँ, 21वीं), said as one word.
ORDINALS = {1: ('\u0932', '\u092a\u0939'), 2: ('\u0930', '\u0926\u0942\u0938'), 3: ('\u0930', '\u0924\u0940\u0938'),
            4: ('\u0925', '\u091a\u094c'), 6: ('\u0920', '\u091b')}
VAA = '\u0935'
# Clock time (Wiktionary: baje, "o'clock", and bajkar, bajnaa's conjunctive
# participle): 10:00 is das baje, 10:30 das bajkar tiis minat.
BAJE, BAJKAR, MINAT = '\u092c\u091c\u0947', '\u092c\u091c\u0915\u0930', '\u092e\u093f\u0928\u091f'
# Money: a currency's sign before a number, its name after it, and the
# hundredths after a point: Rs1 is ek rupayaa, Rs10.50 das rupaye pachaas
# paise, $5 paanch Daalar. The names (Wiktionary): rupayaa and paisaa, nouns
# in -aa, rupaye and paise after any number but one; Daalar, yuuro, paaunD
# and senT, masculine nouns in a consonant or o, the same after any number
# (hi-ndecl <M>); penii, a penny, and pens, pence. A sign alone, or after a
# number, is its name; each with the phonemes the rules give the name, for a
# typed sign, which STAN does not see.
RUPEE = '\u20b9'
CURRENCIES = [
    # sign, one, more, a hundredth, hundredths, the name's phonemes
    (RUPEE, 'रुपया', 'रुपये', 'पैसा', 'पैसे', 'HR HU HP HY HAA'),
    ('$', 'डॉलर', 'डॉलर', 'सेंट', 'सेंट', 'HDD HAU HL HA HR'),
    ('€', 'यूरो', 'यूरो', 'सेंट', 'सेंट', 'HY HUU HR HO'),
    ('£', 'पाउंड', 'पाउंड', 'पेनी', 'पेन्स', 'HP HAA HU HNN HDD'),
]


# The rupee's Hindi abbreviation, रु (English Wikipedia's "Indian rupee sign":
# banks replaced "(Rs) in their documents ... and (रु) in their Hindi
# documents"), with a full stop, the abbreviation sign or neither, and a
# space or none before the number: a class of STAN's (OPAN), after a blank,
# so that a word that ends in ru (guru 5) is not money.
C_RUPEE = '('
RUPEE_ABBREVIATIONS = ['रु. ', 'रु.', 'रु॰ ', 'रु॰', 'रु ', 'रु']
# each currency's forms before its number: its sign, and the rupee's abbreviation
MONEY = CURRENCIES + [('{ }{%s}' % C_RUPEE,) + CURRENCIES[0][1:]]


def money_lefts(sign):
    """What may stand between a currency's sign and its number's last group."""
    return [sign + '{*}' + ',{*}' * k for k in range(4)]


def tails(k):
    """The k digits after a target to a number's end, as right contexts:
    without commas, with India's (after the hundreds, then every two digits)
    and with the West's (every three)."""
    out = []
    for groups in (None, INDIAN, WESTERN):
        t = tail_of(k, groups)
        if t not in out:
            out.append(t)
    return out


INDIAN, WESTERN = (3, 5, 7, 9, 11, 13, 15), (3, 6, 9, 12, 15)


def tail_of(k, groups):
    """The k digits after a target, with commas where groups puts them."""
    t = ''
    for d in range(k, 0, -1):
        if groups and d in groups and d != k:
            t += ','
        t += '{?}'
    if groups and k in groups:
        t = ',' + t
    return t + '{ }'


def fixed_tail(k, digit):
    """India's tail of k digits, its first digit the one given."""
    t = tail_of(k, INDIAN)
    i = t.index('{?}')
    return t[:i] + str(digit) + t[i + 3:]


def split_pairs(a, b):
    """India's commas go in pairs from the hundreds, and above ten digits
    each pair holds two of the crores' own places: 12,34,56,78,90,123 is
    12 lakh 34 thousand ... crore, its pairs 1|2 3|4 5|6 ... The rules for a
    pair ab of those: 10,9 (a thousands' units, b hundreds) and 12,11 (a
    lakhs' units, b thousands' tens, said with the units digit c after the
    comma). Where a digit and a comma come before, a's place was said with
    them."""
    rules = []
    tail9 = tail_of(9, INDIAN)
    hundreds = NUMBERS[b] + ' ' + HUNDRED + ' ' if b else ''
    rules.append('{?},[%d%d]%s = "%s"' % (a, b, tail9, hundreds))
    rules.append('[%d%d]%s = "%s"' % (a, b, tail9, (NUMBERS[a] + ' ' + PLACE_WORDS[10] + ' ' if a else '') + hundreds))
    for c in range(10):
        n = 10 * b + c
        thousands = NUMBERS[n] + ' ' + PLACE_WORDS[10] + ' ' if n else ''
        rules.append('{?},[%d%d]%s = "%s"' % (a, b, fixed_tail(11, c), thousands))
        rules.append('[%d%d]%s = "%s"' % (a, b, fixed_tail(11, c),
                                           (NUMBERS[a] + ' ' + PLACE_WORDS[12] + ' ' if a else '') + thousands))
    return rules


# ---- fractions (STAN) ----
# The Central Hindi Directorate's standard (Devanagari lipi tatha Hindi vartani
# ka manakikaran, 2024), 4.3: ek chauthaaii 1/4, aadhaa 1/2, paun 3/4, savaa
# 1 1/4, DeDh 1 1/2, paune do 1 3/4, savaa do 2 1/4, Dhaaii 2 1/2, paune tiin
# 2 3/4, savaa tiin 3 1/4, saaRhe tiin 3 1/2; and 4.4, the clock: savaa
# 1:15, DeDh 1:30, paune do 1:45, savaa do 2:15, Dhaaii 2:30, paune tiin
# 2:45, saaRhe tiin 3:30, paun 12:45. Wiktionary gives the same words, the
# clock's among their senses. A whole number of 1 to 99 before the fraction
# (2½, 2 ½, 2 1/2) is said with it. Other fractions have no source and stay.
FRACTIONS = [
    # the character, the same with a slash, alone, and with a whole number n
    ('½', '1/2', 'आधा', lambda n: {1: 'डेढ़', 2: 'ढाई'}.get(n, 'साढ़े ' + NUMBERS[n])),
    ('¼', '1/4', 'एक चौथाई', lambda n: 'सवा' if n == 1 else 'सवा ' + NUMBERS[n]),
    ('¾', '3/4', 'पौन', lambda n: 'पौने ' + (NUMBERS[n + 1] if n < 99 else HUNDRED)),
]
CLOCK = [(15, FRACTIONS[1][3]), (30, FRACTIONS[0][3]),
         (45, lambda h: 'पौन' if h == 12 else 'पौने ' + NUMBERS[h + 1])]
# the hours said so: 1 to 23, with or without a leading 0
HOURS = [str(h) for h in range(1, 10)] + ['%02d' % h for h in range(1, 24)]


def whole_rules(text, n):
    """The rules for a whole number written text (n) before a fraction, or an
    hour before a quarter: said with it."""
    rules = []
    if n in range(1, 100):
        for ch, slash, _, said in FRACTIONS:
            # (a space between them, not any blank: 15/1/2 is a date's)
            for right in (ch + '{ }', '\\s' + ch + '{ }', '\\s' + slash + '{ }'):
                rules.append('{ }[%s]%s = " %s "' % (text, right, said(n)))
    if text in HOURS:
        h = int(text)
        rules.append('{ }[%s]:{?}{?}: = "%s "' % (text, NUMBERS[h]))  # with seconds: as it was
        for minutes, said in CLOCK:
            rules.append('{ }[%s]:%02d{ } = " %s %s "' % (text, minutes, said(h), BAJE))
    return rules


def fraction_rules():
    """The fractions' own rules: after a whole number nothing, alone their
    words; as a date's part (1/2/2024) as they were."""
    out = {}
    for ch, slash, alone, _ in FRACTIONS:
        after = ['{ }{?}', '{ }{?}{?}', '{ }{?}\\s', '{ }{?}{?}\\s']
        out[ch] = ['%s[%s] = ""' % (left, ch) for left in after] + ['[%s] = " %s "' % (ch, alone)]
        a, b = slash.split('/')
        plain = ' %s %s ' % (NUMBERS[int(a)], NUMBERS[int(b)])
        # (a date's day and month, 1/2/2024, are the dates' rules')
        out.setdefault(slash[0], []).extend(
            ['/[%s] = "%s"' % (slash, plain), '{ }[%s]/%s/ = " %s "' % (a, b, NUMBERS[int(a)])] +
            ['%s[%s]{ } = ""' % (left, slash) for left in after[2:]] +
            ['{ }[%s]{ } = " %s "' % (slash, alone)])
    for key, rules in date_rules().items():
        out[key] = rules + out.get(key, [])
    return out


# ---- dates (STAN) ----
# CLDR's Hindi date patterns: the short d/M/yy, the long d MMMM y, with its
# months' names (the same as Wiktionary's): 15/08/2024 is 15 agast 2024. The
# month between the day and a year of two or four digits, with slashes or
# hyphens, is its name; the day and the year are read as the numbers they are.
MONTHS = ['जनवरी', 'फ़रवरी', 'मार्च', 'अप्रैल', 'मई', 'जून', 'जुलाई', 'अगस्त', 'सितंबर', 'अक्टूबर', 'नवंबर', 'दिसंबर']


def date_rules():
    out = {}
    for sep in ('/', '-'):
        rules = []
        for m, name in enumerate(MONTHS, 1):
            for month in dict.fromkeys(['%d' % m, '%02d' % m]):
                for day in ('{ }{?}', '{ }{?}{?}'):
                    for year in ('{?}{?}{?}{?}{ }', '{?}{?}{ }'):
                        rules.append('%s[%s%s%s]%s = " %s "' % (day, sep, month, sep, year, name))
        out[sep] = sorted(rules, key=lambda r: -len(r.split('[')[1].split(']')[0]))
    return out


def clock_drops():
    """A quarter's minutes, said with the hour; a time with seconds as it was."""
    return ['{?}[:]{?}{?}:{?} = " %s "' % BAJKAR] + [
        '{ }%s[:%02d]{ } = ""' % (h, minutes) for h in HOURS for minutes, _ in CLOCK]


# ---- abbreviations (STAN) ----
# Wiktionary's Hindi abbreviations and initialisms whose expansion is one and
# not a dictionary's label: the months, Uttar Pradesh, university, JNU,
# kilometre, doctor and BC. Each is written with the abbreviation sign after
# each part (the Central Hindi Directorate's standard, 3.16.2, names it among
# Hindi's signs) or with full stops as text often does (the standard writes
# dO. and pro. itself), and some bare as Wiktionary gives them. A month's
# abbreviation with a full stop is a word too (jan, people; nav, new): it is
# read as the month only beside a number (15 jan. 2024).
ABBREVIATIONS = [
    # parts, expansion, the bare forms, whether a full stop needs a number beside it
    (['जन'], 'जनवरी', [], True), (['फ़र'], 'फ़रवरी', [], True), (['अग'], 'अगस्त', [], True),
    (['जुल'], 'जुलाई', [], True), (['सित'], 'सितंबर', [], True), (['अक्टू'], 'अक्टूबर', [], True),
    (['नव'], 'नवंबर', [], True), (['दिस'], 'दिसंबर', [], True),
    (['उ', 'प्र'], 'उत्तर प्रदेश', ['उप्र'], False),
    (['ज', 'ने', 'वि'], 'जवाहरलाल नेहरू विश्वविद्यालय', [], False),
    (['कि', 'मी'], 'किलोमीटर', ['किमी'], False),
    (['डॉ'], 'डॉक्टर', ['डॉ'], False),
    (['ई', 'पू'], 'ईसा पूर्व', [], False),
    (['विवि'], 'विश्वविद्यालय', ['विवि'], False),
    # CLDR's Hindi units, short (with the sign) and narrow (bare) forms
    (['कि', 'ग्रा'], 'किलोग्राम', ['किग्रा'], False),
    (['सें', 'मी'], 'सेंटीमीटर', [], False),
    (['मि', 'मी'], 'मिलीमीटर', [], False),  # bare, मिमी, only after a number (UNITS): it is a name too
    (['मि', 'ग्रा'], 'मिलीग्राम', ['मिग्रा'], False),
    (['मि', 'ली'], 'मिलीलीटर', ['मि॰ ली॰'], False),
]


# ---- units and symbols (STAN) ----
# After a number, a unit's name (CLDR's Hindi units, their long names): the
# SI's symbols in Latin letters, which are the same in every language (BIPM's
# SI Brochure), of more than one letter (5G and 5L are other things), and
# CLDR's own Hindi short and narrow forms of one part (but se and lii, which
# are words: from, took).
HOUR, HOURS_WORD = 'घंटा', 'घंटे'
UNITS = [
    ('KM/H', 'किलोमीटर प्रति घंटा'), ('KM', 'किलोमीटर'), ('CM', 'सेंटीमीटर'), ('MM', 'मिलीमीटर'),
    ('KG', 'किलोग्राम'), ('MG', 'मिलीग्राम'), ('ML', 'मिलीलीटर'),
    ('कि॰मी॰/घं॰', 'किलोमीटर प्रति घंटा'), ('किमी/घं', 'किलोमीटर प्रति घंटा'),
    ('ग्रा॰', 'ग्राम'), ('ग्रा', 'ग्राम'), ('ली॰', 'लीटर'), ('मी', 'मीटर'), ('मिमी', 'मिलीमीटर'),
    ('घं॰', None), ('घं', None), ('मि॰', 'मिनट'), ('मि', 'मिनट'), ('से॰', 'सेकंड'),
    # degrees (CLDR: the sign's name digrii; its Celsius and Fahrenheit)
    ('°C', 'डिग्री सेल्सियस'), ('°F', 'डिग्री फ़ेरनहाइट'), ('°से॰', 'डिग्री सेल्सियस'), ('°फ़ेरन', 'डिग्री फ़ेरनहाइट'),
    ('°', 'डिग्री'),
]
# Signs between numbers (CLDR's Hindi names, without "sign": plas, guNaa,
# bhaag; Wiktionary's guNaa and bhaag, the math's), = anywhere (CLDR:
# baraabar), & between spaces (CLDR's keywords: aur).
BETWEEN_NUMBERS = [('+', 'प्लस'), ('×', 'गुणा'), ('÷', 'भाग')]
EQUALS, AMPERSAND = 'बराबर', 'और'


def unit_rules():
    """STAN's rules for units after a number and the signs, by their first
    characters, the longest first."""
    out = {}
    for text, name in UNITS:
        for form in spellings(text):
            rules = []
            for left in ('{?}', '{?}\\s'):
                if name is None:  # an hour: ghanTaa after one, ghanTe after more
                    rules.append('{ }1%s[%s]{ } = " %s "' % (left[3:], form, HOUR))
                    rules.append('%s[%s]{ } = " %s "' % (left, form, HOURS_WORD))
                else:
                    rules.append('%s[%s]{ } = " %s "' % (left, form, name))
            if text == '°':  # the degree sign alone after a number: 30° ka koN
                rules = ['{?}[°] = " डिग्री "', '{?}\\s[°] = " डिग्री "']
            # a Latin symbol's group is its two letters', as US English's (KM, KG...)
            key = form[:2] if form[:2].isascii() and form[:2].isalpha() else form[0]
            out.setdefault(key, []).extend((len(form), r) for r in rules)
    for sign, word in BETWEEN_NUMBERS:
        rules = ['%s[%s]%s = " %s "' % (l, sign, r, word) for l in ('{?}', '{?}\\s') for r in ('{?}', '\\s{?}')]
        out.setdefault(sign, []).extend((0, r) for r in rules)
    out.setdefault('=', []).append((0, '[' + chr(92) + '=] = " %s "' % EQUALS))
    out.setdefault('&', []).append((0, '{ }[&]{ } = " %s "' % AMPERSAND))
    return out


def word_rules():
    """The abbreviations' and the units' rules together, by their groups,
    the longest targets first (मि॰ली॰ before मि॰)."""
    out = {}
    for part in (abbreviation_rules(), unit_rules()):
        for k, v in part.items():
            out.setdefault(k, []).extend(v)
    return {k: [r for _, r in sorted(v, key=lambda x: -x[0])] for k, v in out.items()}


def spellings(text):
    """A text with its nukta letters both ways: the letter and the nukta, and
    the one character Unicode also has for it (U+0958 to U+095F)."""
    split = unicodedata.normalize('NFD', text)
    joined = split
    for c, one in NUKTA_LETTERS.items():
        joined = joined.replace(c + NUKTA, one)
    return list(dict.fromkeys([split, joined]))


NUKTA_LETTERS = {'\u0915': '\u0958', '\u0916': '\u0959', '\u0917': '\u095a', '\u091c': '\u095b',
                 '\u0921': '\u095c', '\u0922': '\u095d', '\u092b': '\u095e', '\u092f': '\u095f'}


def abbreviation_rules():
    """STAN's rules for the abbreviations, by their first letters, each with
    its target's length."""
    out = {}
    for parts, expansion, bare, near_number in ABBREVIATIONS:
        said = ' %s ' % expansion
        for sign in ('॰', '.'):
            form = sign.join(parts) + sign
            for f in spellings(form):
                if sign == '.' and near_number:
                    lines = ['{?}{ }[%s]{ } = "%s"' % (f, said), '{ }[%s]{ }{?} = "%s"' % (f, said)]
                else:
                    lines = ['{ }[%s]{ } = "%s"' % (f, said)]
                out.setdefault(f[0], []).extend((len(f), ln) for ln in lines)
        for f in bare:
            for g in spellings(f):
                target = g.replace(' ', chr(92) + 's')  # a space in a target is written \s
                out.setdefault(g[0], []).append((len(g), '{ }[%s]{ } = "%s"' % (target, said)))
    return out


def number_groups():
    """STAN's rules for the digits: Hindi's groups (keyed by two digits) and
    the rules to put first in the groups of one digit and of the signs."""
    pairs, first = [], {}
    decimal = '{?}.{*}'
    for a in range(10):
        for b in range(10):
            key = '%d%d' % (a, b)
            n = 10 * a + b
            word = NUMBERS[n] + ' ' if n else ''
            # the hundredths, after an amount's point
            # (a digit before the point: रु.50 is 50 rupees, its full stop the abbreviation's)
            rules = ['%s{?}.[%s]{ } = "%s"' % (left, key, (word + (sub1 if n == 1 else subs) + ' ') if n else '')
                     for sign, _, _, sub1, subs, _ in MONEY for left in money_lefts(sign)]
            rules.append('%s[%s] = "%s %s "' % (decimal, key, NUMBERS[a], NUMBERS[b]))
            # seconds, after a time's minutes; minutes, after its colon
            rules.append('{?}:{?}{?}:[%s]{ } = "%s"' % (key, (word + SEKAND + ' ') if n else ''))
            rules.append('{?}:[%s]{ } = "%s"' % (key, (word + MINAT + ' ') if n else ''))
            # the last digits of an amount with other than two after its point,
            # read as decimals, and its currency after them: $2.5
            for sign, _, more, *_ in MONEY:
                rules += ['%s{?}.{*}[%s]{ } = "%s %s %s "' % (left, key, NUMBERS[a], NUMBERS[b], more)
                          for left in money_lefts(sign)]

            # the longest first: a comma is a word's end too, so that "23{ }"
            # would take the 23 of 23,456
            if n == 0:  # crores' place empty after hundreds of crores: 1,00,00,00,000
                rules += ['%s[%s]%s = "%s "' % (left, key, tail, PLACE_WORDS[7])
                          for left in ('{?}', '{?},') for tail in tails(7)]
            for k in (14, 12, 10, 7, 5, 3, 0):
                if k == 0:
                    # the last group: an amount's (before its hundredths, or its
                    # currency after it), an ordinal's (the number and -vaa, one word)
                    for sign, _, more, *_ in MONEY:
                        rules += ['%s[%s].{?} = "%s"' % (left, key, word) for left in money_lefts(sign)]
                        rules += ['%s[%s]{ } = "%s%s "' % (left, key, word, more) for left in money_lefts(sign)]
                    if n:
                        rules.append('[%s]%s = "%s"' % (key, VAA, NUMBERS[n]))
                said = '' if n == 0 else NUMBERS[n] + (' ' + PLACE_WORDS[k] if k else '') + ' '
                rules += ['[%s]%s = "%s"' % (key, tail, said) for tail in tails(k)]
            pairs.append((key, whole_rules(key, n) + split_pairs(a, b) + rules))
    for d in range(10):
        c = str(d)
        rules = ['%s{?}.{*}[%s]{ } = "%s %s "' % (left, c, NUMBERS[d], more)
                 for sign, _, more, *_ in MONEY for left in money_lefts(sign)]
        rules.append('%s[%s] = "%s "' % (decimal, c, NUMBERS[d]))
        if d in ORDINALS:
            rules.append('{ }[%s]%s = "%s"' % (c, ORDINALS[d][0], ORDINALS[d][1]))
        if d:
            rules.append('{ }[%s]%s = "%s"' % (c, VAA, NUMBERS[d]))
        for k in (14, 12, 10, 9, 7, 5, 3, 2):  # 9: hundreds of crores, as 140 crore is said
            said = '' if d == 0 else NUMBERS[d] + ' ' + (HUNDRED if k in (2, 9) else PLACE_WORDS[k]) + ' '
            rules += ['[%s]%s = "%s"' % (c, tail, said) for tail in tails(k)]
        # a tens digit of the crores' thousands or lakhs, alone before India's
        # comma (split_pairs): it says its pair, with the units digit after
        for k in (13, 11):
            for e in range(10):
                n = 10 * d + e
                said = '' if n == 0 else NUMBERS[n] + ' ' + PLACE_WORDS[k - 1] + ' '
                rules.append('[%s]%s = "%s"' % (c, fixed_tail(k, e), said))
        # an amount of one digit, after the places (a comma is a word's end
        # too); none before a point but 0.00 (0.50 is pachaas paise)
        for sign, one, more, *_ in MONEY:
            if d == 0:
                rules += ['%s[0].00{ } = "%s "' % (sign, NUMBERS[0]), '%s[0].{?}{?}{ } = ""' % sign]
            rules += ['%s[%s].{?} = "%s "' % (sign, c, NUMBERS[d]),
                      '%s[%s]{ } = "%s %s "' % (sign, c, NUMBERS[d], one if d == 1 else more)]
        rules += ['{ }[%s]{ } = "%s "' % (c, NUMBERS[d]), '[%s]{ } = "%s "' % (c, NUMBERS[d])]
        first[c] = whole_rules(c, d) + rules
    first['.'] = []
    for sign, one, more, *_ in MONEY:
        first['.'] += ['%s0[.]00{ } = " %s "' % (sign, more), '%s0[.]{?}{?}{ } = " "' % sign,
                       '%s1[.]{?}{?}{ } = " %s "' % (sign, one)]
        first['.'] += ['%s[.]{?}{?}{ } = " %s "' % (left, more) for left in money_lefts(sign)]
    first['.'] += [
        '{?}[.]{?} = " %s "' % POINT]
    # a time's colons: the hours' (baje on the hour, bajkar before its
    # minutes or seconds), and the minutes', which says nothing
    first[':'] = ['{?}:{?}{?}[:]{?}{?}{ } = ""', '{?}[:]00:00{ } = " %s "' % BAJE,
                  '{?}[:]00:{?}{?}{ } = " %s "' % BAJKAR] + clock_drops() + [
                  '{?}[:]00{ } = " %s "' % BAJE, '{?}[:]{?}{?}{ } = " %s "' % BAJKAR]
    # a minus before a number, after a blank (not 5-6, nor COVID-19)
    first['-'] = ['{ }[-]{?} = " %s "' % MINUS]
    # the rupee's abbreviation before a number, which says it
    # (a full stop and a space end the clause, as in every language: रु. 500's
    # number is the next clause's, and रु. at its clause's end is its name)
    first['र'] = ['{ }[%s]%s{?} = ""' % (form, sp) for form in ('रु.', 'रु॰', 'रु') for sp in ('', '{ }')]
    first['र'] += ['{ }[%s]{ } = " %s "' % (form, CURRENCIES[0][2]) for form in ('रु.', 'रु॰')]
    for key, rules in word_rules().items():
        first[key] = rules + first.get(key, [])
    for key, rules in fraction_rules().items():
        first[key] = rules + first.get(key, [])
    # a baje the text writes after a time, which says it already
    first[BAJE[0]] = ['{?}:{?}{?}{ }[%s]{ } = ""' % BAJE]
    for sign, one, more, *_ in CURRENCIES:
        # before a number, which says it; after one; alone
        first[sign] = ['[%s]{?} = ""' % sign, '{ }1[%s]{ } = " %s "' % (sign, one),
                       '{?}[%s] = " %s "' % (sign, more), '[%s] = " %s "' % (sign, one)]
    first[','] = ['{?}[,]{?}{?},{?} = ""', '{?}[,]{?}{?}{?}{ } = ""']
    first['%'] = ['{?}[%%] = " %s"' % PERCENT]
    return pairs, first


# ---- the words' classes (STGR) ----
# Hindi's closed classes, which take no rise of their own: the postpositions,
# the forms of "to be" and the auxiliaries, the conjunctions and the
# particles. Each other word is a content word, which rises from low to high
# (Patil et al. 2008: "each content word except the final one is associated
# with a rising contour"); these carry on the phrase's rise.
# Each with its syllables' phonemes: the text's rules write them with "-"
# before each syllable, so that no syllable of theirs is stressed.
FUNCTION_WORDS = [
    ('\u0915\u093e', [['HK', 'HAA']]), ('\u0915\u0940', [['HK', 'HII']]), ('\u0915\u0947', [['HK', 'HE']]),
    ('\u0915\u094b', [['HK', 'HO']]), ('\u092e\u0947\u0902', [['HM', 'HEN']]), ('\u0938\u0947', [['HS', 'HE']]),
    ('\u092a\u0930', [['HP', 'HA', 'HR']]), ('\u0924\u0915', [['HT', 'HA', 'HK']]), ('\u0928\u0947', [['HN', 'HE']]),
    ('\u0932\u093f\u090f', [['HL', 'HI'], ['HE']]),
    ('\u0939\u0948', [['HH', 'HAI']]), ('\u0939\u0948\u0902', [['HH', 'HAIN']]), ('\u0939\u0942\u0901', [['HH', 'HUUN']]),
    ('\u0939\u0942\u0902', [['HH', 'HUUN']]), ('\u0939\u094b', [['HH', 'HO']]), ('\u0925\u093e', [['HTH', 'HAA']]),
    ('\u0925\u0940', [['HTH', 'HII']]), ('\u0925\u0947', [['HTH', 'HE']]), ('\u0925\u0940\u0902', [['HTH', 'HIIN']]),
    ('\u0930\u0939\u093e', [['HR', 'HA'], ['HH', 'HAA']]), ('\u0930\u0939\u0940', [['HR', 'HA'], ['HH', 'HII']]),
    ('\u0930\u0939\u0947', [['HR', 'HA'], ['HH', 'HE']]),
    ('\u0914\u0930', [['HAU', 'HR']]), ('\u092f\u093e', [['HY', 'HAA']]), ('\u0915\u093f', [['HK', 'HI']]),
    ('\u092d\u0940', [['HBH', 'HII']]), ('\u0939\u0940', [['HH', 'HII']]), ('\u0924\u094b', [['HT', 'HO']]),
    ('\u0935\u093e\u0932\u093e', [['HV', 'HAA'], ['HL', 'HAA']]), ('\u0935\u093e\u0932\u0940', [['HV', 'HAA'], ['HL', 'HII']]),
    ('\u0935\u093e\u0932\u0947', [['HV', 'HAA'], ['HL', 'HE']]), ('\u090f\u0915', [['HE', 'HK']]),
]


# The words the rules read otherwise than two sources that agree: McGregor's
# dictionary (as Arora et al. 2020 transcribe it) and Wiktionary's Hindi
# pronunciation, both with the schwas below, looked for among the 30,000 words
# most used (Arora et al.'s counts) where the rules and McGregor differ only in
# the schwas. Where only McGregor differs, the rules stay: his final clusters
# (shahr, mahl, taht) are the formal pronunciation, which Wiktionary, as Hindi
# is spoken, breaks with a vowel, as the rules do. The sounds are the rules',
# the schwas the sources'.
EXCEPTIONS = [
    ('\u092a\u0930\u094d\u092f\u093e\u0935\u0930\u0923', 'HP HA HR HY HAA HV HA HR HA HNN'),  # paryaavaran
    ('\u092e\u0941\u0938\u0932\u092e\u093e\u0928', 'HM HU HS HA HL HM HAA HN'),               # musalmaan
    ('\u092a\u094d\u0930\u0917\u0924\u093f', 'HP HR HA HG HA HT HI'),                          # pragati
    ('\u0905\u0938\u092e\u092f', 'HA HS HA HM HA HY'),                                          # asamay
    ('\u0939\u0935\u0932\u0926\u093e\u0930', 'HH HA HV HA HL HD HAA HR'),                      # havaldaar
    ('\u0905\u0938\u0939\u092f\u094b\u0917', 'HA HS HA HH HY HO HG'),                          # asahyog
    ('\u092a\u0930\u0917\u0928\u093e', 'HP HA HR HG HA HN HAA'),                                # parganaa
]


def function_word_rules():
    """STTP's rules for the exceptions and the function words, by their first
    letters."""
    groups = {}
    for w, names in EXCEPTIONS:
        groups.setdefault(w[0], []).append('{ }[%s]{ } = "%s"' % (w, ph(*names.split())))
    for w, syllables in FUNCTION_WORDS:
        said = ''.join('-' + ph(*syl) for syl in syllables)
        groups.setdefault(w[0], []).append('{ }[%s]{ } = "%s"' % (w, said))
    return groups


# The question words: a question that begins with one ends as a statement
# does, falling, as the engine does with English's (class q); Moore (1965)
# heard Hindi's questions with a question word fall, where a question without
# one rises (Patil et al. 2008, note 1). Kyaa is "what" before a verb, and
# otherwise asks a yes or no question, which rises.
QUESTION_WORDS = (
    '\u0915\u094c\u0928 \u0915\u094c\u0928\u0938\u093e \u0915\u094c\u0928\u0938\u0940 \u0915\u094c\u0928\u0938\u0947 '
    '\u0915\u093f\u0938\u0928\u0947 \u0915\u093f\u0938\u0915\u094b \u0915\u093f\u0938\u0947 \u0915\u093f\u0938\u0915\u093e '
    '\u0915\u093f\u0938\u0915\u0940 \u0915\u093f\u0938\u0915\u0947 \u0915\u093f\u0938\u0938\u0947 \u0915\u093f\u0938 '
    '\u0915\u0939\u093e\u0901 \u0915\u0939\u093e\u0902 \u0915\u092c \u0915\u094d\u092f\u094b\u0902 \u0915\u0948\u0938\u0947 '
    '\u0915\u0948\u0938\u093e \u0915\u0948\u0938\u0940 \u0915\u093f\u0924\u0928\u093e \u0915\u093f\u0924\u0928\u0940 '
    '\u0915\u093f\u0924\u0928\u0947 \u0915\u093f\u0927\u0930'
).split()
KYAA = '\u0915\u094d\u092f\u093e'
KYAA_WHAT_BEFORE = (
    '\u0939\u0941\u0906 \u0939\u0948 \u0939\u0948\u0902 \u0939\u094b \u0925\u093e \u0925\u0940 \u0915\u0930 '
    '\u0915\u0930\u0924\u0947 \u0915\u0930\u0924\u093e \u0915\u0930\u0924\u0940 \u0915\u0930\u0928\u093e '
    '\u091a\u093e\u0939\u093f\u090f \u0915\u0939\u093e \u0915\u0939\u0924\u0947 \u092c\u093e\u0924'
).split()


def stgr_groups():
    groups = {}
    for w, _ in FUNCTION_WORDS:
        groups.setdefault(w[0], []).append('{ }[%s]{ } = "f"' % w)
    for w in QUESTION_WORDS:
        groups.setdefault(w[0], []).append('{ }[%s]{ } = "q"' % w)
    groups.setdefault(KYAA[0], []).extend('{ }[%s]{ }%s{ } = "q"' % (KYAA, v) for v in KYAA_WHAT_BEFORE)
    return list(groups.items())


# ---- the syllables ----


def stsy_groups():
    """Hindi's groups of STSY: a syllable starts before a vowel, with the
    consonant before it, or the last of two or three (Choudhury 2003, 4);
    a word's first consonants start it together."""
    groups = []
    vowel = '{%}'
    for name, sym, flags, *_ in PHONEMES:
        t = '[%s]' % sym
        if name in VOWELS:
            rules = []
            if name == 'HA':
                # beside h: ə is said ɛ where the spelling has it on both sides
                # of h, though the second may have been dropped (Delhi's
                # standard: bahan, kahnaa, yah), not where only one side has it
                # (kahaanii, baahar)
                e, h = PH['HEH'], PH['HH']
                for right in ('%s{!}' % h, '%s{ }' % h, h + sym):
                    rules += ['{ }%s%s = "*%s"' % (t, right, e), '%s%s = "%s"' % (t, right, e)]
                rules.append('%s%s%s = "%s"' % (sym, h, t, e))
            groups.append((sym, rules + ['{ }%s = "*%s"' % (t, sym), '%s%s = "*%s"' % (vowel, t, sym),
                                         '%s = "%s"' % (t, sym)]))
            continue
        groups.append((sym, [
            '{ }%s{:}%s = "*%s"' % (t, vowel, sym),             # a word's first consonants
            '{ }{!}%s = "%s"' % (t, sym),
            '{ }{!}{!}%s = "%s"' % (t, sym),
            '%s%s%s = "*%s"' % (vowel, t, vowel, sym),           # between vowels
            '%s%s{!} = "%s"' % (vowel, t, sym),                  # the first of two or three: the last syllable's
            '%s{!}%s{:}%s = "*%s"' % (vowel, t, vowel, sym),     # the second: the next one's
            '%s = "%s"' % (t, sym),
        ]))
    return groups


# ---- the stress (STPP) ----
# Hindi's stress is weak and goes by syllable weight: a syllable with a long
# vowel or closed by a consonant is heavy (Kelkar 1968, Mehrotra 1965, as
# the review of Hindi prosody, arXiv 1705.03247, gives them). Their rule, the
# heaviest, the rightmost of equals but not the last, needs the whole word,
# which a rule's context cannot hold; the word's first heavy syllable is
# stressed, its first when none is heavy, and they agree on the words it was
# tried on (bhaarat, vishaal, hindii, anek, kamal). The syllables are marked
# by STSY; here each Hindi syllable's mark becomes + or -.
C_LONG, C_SHORTV = '(', ')'


def stress_rules():
    light = '*{:}' + cls(C_SHORTV)
    rules = []
    for n in range(0, MAX_RUN):
        before = '{ }' + light * n
        rules += ['%s[*]{:}%s = "+"' % (before, cls(C_LONG)),
                  '%s[*]{:}%s{!} = "+"' % (before, cls(C_SHORTV))]
    for m in range(0, MAX_RUN):
        rules.append('{ }[*]{:}%s%s{ } = "+"' % (cls(C_SHORTV), light * m))
    rules.append('[*]{:}{%} = "-"')
    return rules


# ---- writing ----


def merged(groups, ours):
    """A table's groups with ours: the two-symbol groups first, as the
    compiler writes them (docs/languages.md), each kind in the file's order."""
    groups = [g for g in groups if not is_hindi_key(g[0])] + parse_groups(ours)
    return [g for g in groups if len(g[0]) == 2] + [g for g in groups if len(g[0]) != 2]


def parse_groups(groups):
    out = []
    for key, lines in groups:
        k = tuple(ord(c) for c in key)
        out.append((k, [langsrc.parse_rule(ln, k, 'tools/hindi.py') for ln in lines]))
    return out


def is_hindi_key(key):
    hindi = {ord(s) for s in PH.values()}
    return key[0] in hindi or 0x0900 <= key[0] < 0x0980 or key[0] in (0x200C, 0x200D)


def write():
    lang = langsrc.read_source(LANG)
    # US English's own source, for the groups Hindi's rules go into: built
    # from it each time, so that no rule of an earlier run stays behind
    us = langsrc.read_source(os.path.join(ROOT, 'languages', MODEL_LANGUAGE))
    # characters
    kind, entries, tail = lang['chars']['DFTX']
    keep = [e for e in entries if not (0x0900 <= e[0] < 0x0980 or e[0] in (0x200C, 0x200D, 0x20B9, 0x2212))]
    lang['chars']['DFTX'] = (kind, sorted(keep + dftx_entries()), tail)
    kind, entries, tail = lang['chars']['DFPH']
    hindi = {ord(s): f for _, s, f, *_ in PHONEMES}
    keep = [e for e in entries if e[0] not in hindi]
    lang['chars']['DFPH'] = (kind, sorted(keep + [(c, c, f) for c, f in hindi.items()]), tail)
    # the text's classes
    ops = lang['classes']['OPTX']
    ours = {ord(k) + 0xE700 for k, _ in classes()}
    ops[:] = [c for c in ops if c[0] not in ours] + [(0xE700 + ord(k), [[ord(ch) for ch in s] for s in strings])
                                                     for k, strings in classes()]
    pp = lang['classes']['OPPP']
    longs = LONG | {NASAL[n] for n in LONG if n in NASAL}
    ours_pp = {'%': [n for n, *_ in PHONEMES if n in VOWELS],
               C_LONG: [n for n, *_ in PHONEMES if n in VOWELS and n in longs],
               C_SHORTV: [n for n, *_ in PHONEMES if n in VOWELS and n not in longs]}
    pp[:] = [c for c in pp if chr(c[0] - 0xE700) not in ours_pp] + [
        (0xE700 + ord(k), [[ord(PH[n])] for n in names]) for k, names in ours_pp.items()]
    an = lang['classes']['OPAN']
    an[:] = [c for c in an if c[0] != 0xE700 + ord(C_RUPEE)] + [
        (0xE700 + ord(C_RUPEE), [[ord(ch) for ch in s] for s in RUPEE_ABBREVIATIONS])]
    # sttp
    value, groups = lang['tables']['STTP']
    groups = [g for g in groups if not is_hindi_key(g[0])]
    # the digits' groups: US English's ordinals (1st, 2nd, 25th), then the
    # digit's Hindi name, in place of US English's numbers
    us_sttp = dict(us['tables']['STTP'][1])
    for key, lines in digit_groups().items():
        k = (ord(key),)
        ours = [langsrc.parse_rule(ln, k, 'tools/hindi.py') for ln in lines]
        for i, (gk, rules) in enumerate(groups):
            if gk == k:
                groups[i] = (gk, [r for r in us_sttp[k] if is_ordinal(r)] + ours)
                break
    # a currency's sign, typed: its name, in place of US English's
    for sign, *_, names in CURRENCIES:
        k = (ord(sign),)
        ours = [langsrc.parse_rule('[%s] = " %s "' % (sign, ph(*names.split())), k, 'tools/hindi.py')]
        groups = [g for g in groups if g[0] != k] + [(k, ours)]
    names = [(k, r) for k, r in groups if k == (ord('_'),)]
    for k, rules in names:
        rules[:] = [r for r in rules if not (len(r[3]) == 1 and r[3][0] in {ord(s) for s in PH.values()})]
        add = [langsrc.parse_rule('[_%s] = "%s"' % (n, s), k, 'tools/hindi.py')
               for n, s, *_ in sorted(PHONEMES, key=lambda p: -len(p[0]))]
        at = next(i for i, r in enumerate(rules) if r[1] == [ord('H')] and not r[0] and not r[2])
        rules[at:at] = add
    lang['tables']['STTP'] = (value, merged(groups, sttp_groups()))
    value, groups = lang['tables']['STSY']
    lang['tables']['STSY'] = (value, merged(groups, stsy_groups()))
    # the stress: Hindi's rules first in the syllable mark's group
    value, groups = lang['tables']['STPP']
    k = (ord('*'),)
    ours = [langsrc.parse_rule(ln, k, 'tools/hindi.py') for ln in stress_rules()]
    for gk, rules in groups:
        if gk == k:
            rules[:] = ours + [r for r in rules if r not in ours and not any(
                c in (0xE700 + ord(C_LONG), 0xE700 + ord(C_SHORTV), 0xE700 + ord('%')) for c in r[0] + r[2])]
    value, groups = lang['tables']['STGR']
    lang['tables']['STGR'] = (value, merged(groups, stgr_groups()))
    # the numbers: Hindi's groups of two digits, and its rules first in the
    # groups of one digit and of the signs, which are US English's
    value, groups = lang['tables']['STAN']
    pairs, first = number_groups()
    groups = [g for g in groups if not (len(g[0]) == 2 and all(0x30 <= c <= 0x39 for c in g[0]))]
    us_stan = dict(us['tables']['STAN'][1])
    signs = {sign for sign, *_ in CURRENCIES}
    for key, lines in first.items():
        k = tuple(ord(c) for c in key)
        ours = [langsrc.parse_rule(ln, k, 'tools/hindi.py') for ln in lines]
        # US English's rules after Hindi's, but its currencies', which say English words
        base = [] if key in signs else us_stan.get(k, [])
        for i, (gk, rules) in enumerate(groups):
            if gk == k:
                groups[i] = (gk, ours + base)
                break
        else:
            groups.append((k, ours))
    pair_groups = parse_groups(pairs)
    lang['tables']['STAN'] = (value, [g for g in groups if len(g[0]) == 2] + pair_groups +
                              [g for g in groups if len(g[0]) != 2])
    langsrc.write_source(lang, LANG)
    # the phoneme map
    phm = os.path.join(DATA, CODE + '.phm')
    lines = open(phm, encoding='cp1252').read().replace('\r\n', '\n').strip('\n').split('\n')
    lines = [ln for ln in lines if ln.split(',')[0][1:] not in PH]
    lines += ['_%s,%s,%s' % (n, s, ex) for n, s, _, _, ex in PHONEMES]
    with open(phm, 'w', encoding='cp1252', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n')
    # the voices
    # the voices, each made again from US English's formant voice (Synthetic
    # Dave): its English phonemes as they are, Hindi's added
    codes = V.language_codes(CODE)
    for file, name, uid, gender, pitch, flags, vowels, scale in VOICES:
        path = os.path.join(DATA, file)
        with open(MODEL_VOICE, 'rb') as f, open(path, 'wb') as g:
            g.write(f.read())
        build_voice(path, codes, V.language_codes(MODEL_LANGUAGE), vowels or RAAJ_VOWELS, scale or (1, 1, 1))
        vcx.set_fields(path, ['name', name, 'uid', hex(uid), 'gender', str(gender), 'pitch', str(pitch),
                              'language', CODE, 'flags', hex(flags), 'revision', '1', 'made', MADE])


# The melody (TSTR, TPIT: docs/formats.md). Every account of Hindi
# intonation Patil et al. (2008) review agrees that each content word but the
# last rises, from low to high at its right edge, and the last falls; their
# twenty women from Delhi rose 59 Hz to a 274 Hz peak, 420 cents (pp. 61-62).
# A word's contour moves between three levels, half the range apart: a content
# word starts low and climbs to high at 1 cent a millisecond; a
# function word carries the phrase on up and stays high; the last accented
# word falls. TSTR's records: a flag to stretch the word to its contour, a
# limit, the starting level (-1 the last word's), a word, then for the low,
# middle and high levels a count of moves and their rates.
RISE = [0, 0, 0, 3, 2, 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
TSTR_HINDI = [
    [0, 0, -1, 3, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],    # none: a function word
    RISE, RISE, RISE,                                                       # 1, 2, 3: a content word
    [0, 0, -1, 3, 0, 0, 0, 0, 0, 0, 1, -1, 0, 0, 0, 0, 2, -1, -1, 0, 0, 0],  # A: the last, falling
]
# The tunes (TPIT), by how an utterance ends ('.', '?', '!', ','): the fall
# over it (the engine's own, from the US voice), the range between low and high,
# and where a phrase's last word goes. The range: the engine narrows it as an
# utterance goes on and a short word's rise does not reach its top, so it is
# set to what makes Patil's rise: 950 cents gives Priya a mean rise of 400 to
# 430 cents over each phrase but the last of ten statements (420 in Patil).
# A statement's last word falls to low, a phrase that goes on stays high; a
# question rises (H%, Patil after Harnsberger 1994), as far as the US voice's
# questions do from low, 800 cents over the middle, which in the engine is
# the question tune's range and its last word's value: 500 and 300.
RANGE = 950
TUNES = ((RANGE, -RANGE // 2), (500, 300), (RANGE, -RANGE // 2), (RANGE, RANGE // 2))

REC = 66        # words in a record: a rank, then 13 tracks' targets, bases, percents and two durations
TARGET, BASE, PCT = 1, 14, 27


def build_voice(path, codes, base_codes, vowels, scale=(1, 1, 1)):
    """A voice's SPKR, from a US English voice's (whose phoneme table is
    `base_codes`), in the order of Hindi's table `codes`: the US phonemes as
    they are, Hindi's made from them, each the copies of its model's units and
    records, changed as the tables above say."""
    header, chunks = V.read_voice(path)
    b = dict(chunks)['SPKR']
    l1, l2, rest = V.spkr_lists(b)
    hindi = {ord(s) for s in PH.values()}
    table = base_codes
    if len(l1) != len(table) or set(codes) - hindi != set(table):
        raise SystemExit('%s: not a voice of US English\'s phoneme table' % path)
    units = V.phoneme_units(l1, len(l2))
    by_code = {c: [list(l2[k]) for k in units[i]] for i, c in enumerate(table) if c not in hindi}
    count = (len(rest) - 1) // REC
    records = [list(rest[1 + REC * k:1 + REC * (k + 1)]) for k in range(count)]
    after = rest[1 + REC * count:]
    # the records the other phonemes use come first; Hindi's own after them
    used = max(u[0] for us in by_code.values() for u in us) + 1
    records = records[:used]
    for r in records:
        for t in (1, 2, 3):
            r[TARGET + t] = round(r[TARGET + t] * scale[t - 1])
            r[BASE + t] = round(r[BASE + t] * scale[t - 1])

    def copy(unit):
        records.append(list(records[unit[0]]))
        return [len(records) - 1, unit[1], unit[2]]

    sym = {n: ord(s) for n, s, *_ in PHONEMES}
    for name, s, _, like, _ in PHONEMES:
        by_code[ord(s)] = [copy(u) for u in by_code[ord(like)]]
    a = records[by_code[sym['HAA']][0][0]]
    for name, (f1, f2) in vowels.items():
        for code in (sym[name], sym[NASAL[name]] if name in NASAL else None):
            for u in by_code.get(code, []):
                records[u[0]][TARGET + 1], records[u[0]][TARGET + 2] = f1, f2
    for name, (inherent, least) in VOWEL_LENGTHS.items():
        for code in [sym[name]] + ([sym[NASAL[name]]] if name in NASAL else []):
            us = by_code[code][:1]
            us[0][1], us[0][2] = inherent, least
            by_code[code] = us
    for name in NASAL.values():
        for u in by_code[sym[name]]:
            records[u[0]][TARGET + 5] -= NASAL_F1_DROP
    for name, (model, aspirated) in BREATHY.items():
        last = by_code[sym[aspirated]][-1]
        us = [copy(u) for u in by_code[sym[model]]] + [copy(last)]
        records[us[-1][0]][TARGET + 12] = BREATHY_VOICING
        us[-1][1], us[-1][2] = BREATHY_LENGTH
        by_code[sym[name]] = us
    for formants, names in PLACES.values():
        for name in names:
            for n, u in enumerate(by_code[sym[name]]):
                r = records[u[0]]
                for track, value in zip((1, 2, 3), formants):
                    if track == 1:
                        continue  # the closure's and the burst's own F1 stay
                    if track == 3 and n == 0 and name in RETROFLEX_STOPS:
                        value = formants[1] + RETROFLEX_VC_GAP
                    value = round(value * scale[track - 1])
                    r[TARGET + track] = value
                    r[BASE + track] = value - r[PCT + track] * a[TARGET + track] // 100
    for name, formants in SONORANTS.items():
        for u in by_code[sym[name]]:
            for track, value in zip((1, 2, 3), formants):
                records[u[0]][TARGET + track] = round(value * scale[track - 1])
    for u in by_code[sym['HR']]:
        u[1], u[2] = TAP_LENGTH
    for u in by_code[sym['HH']]:
        records[u[0]][TARGET + 12] = H_VOICING
    pit = list(struct.unpack('<16h', dict(chunks)['TPIT']))
    for k in range(4):
        pit[4 * k + 2], pit[4 * k + 3] = TUNES[k]
    melody = {'TSTR': struct.pack('<110h', *[x for r in TSTR_HINDI for x in r]),
              'TPIT': struct.pack('<16h', *pit)}
    chunks = [(t, melody.get(t, c)) for t, c in chunks]
    new1, new2 = [], []
    for c in codes:
        us = by_code[c]
        new1.append(len(new2) if us else -1)
        new2 += us
    words = [len(new1)] + new1 + [len(new2)] + [x for e in new2 for x in e] + [rest[0]] + \
        [x for r in records for x in r] + after
    spkr = struct.pack('<%dh' % len(words), *words)
    with open(path, 'wb') as f:
        f.write(V.write_voice(header, [(t, spkr if t == 'SPKR' else c) for t, c in chunks]))
    print('%s: %d Hindi phonemes made' % (os.path.basename(path), len(PHONEMES)))


if __name__ == '__main__':
    if sys.argv[1:] == ['write']:
        write()
    else:
        raise SystemExit(__doc__)
