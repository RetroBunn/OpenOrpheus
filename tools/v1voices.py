"""Orpheus 1's other voices, made from the two formant voices each language has
(docs/languages.md). The build runs it (langsrc.py install), so that they
always have the two voices' sounds as they are now.

    python tools/v1voices.py list
    python tools/v1voices.py make data OUT [CODE ...]
    python tools/v1voices.py check "orpheus 1/ORPHEUS" orig_v2/Language

Orpheus 1 (1998 to 2002) had nine voices in each language. Each was a
speaker of the language's file with settings of the voice's own: the first and
the fourth, Dave and Andy in English, are Orpheus 2's two formant voices, on
their two speakers; the others were the same two speakers with another pitch,
intonation, voicing and glottal pulse, and went with Orpheus 2. The settings are
those of its driver for Dolphin's screen readers (Dolosam.dll), the names those
of its prompts in each language (Dso00044.ini and the rest). Dave and Andy
themselves stay as OpenOrpheus has them (the user's choice).

Greek, Croatian, Czech and Polish have them too (the user's choice): the copy of
Orpheus 1 at hand has its prompts for them, with the voices' names, but not their
language files, so their speakers could not be checked. Their two voices differ
as the others' do. So does every other language of OpenOrpheus's, which Orpheus 1
did not have (the user's choice again), under names chosen here.

`check` compares the speakers of an Orpheus 1 installation with Orpheus 2's
voices, record by record; the repo carries neither.

Mike also stopped for 60 ms after each word, the only one of them that did, and
does so here (the user's choice: it is a characteristic of his voice): a chunk
of OpenOrpheus's own in his file, WPAU (docs/formats.md).

Two of its settings have no place here: the pulse's length, which Orpheus 3
keeps at half a period (Dave's was 48%), and each voice's own speed, phrase
pause, volume and balance, which are the program's to set now.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v2voices as V  # noqa: E402
import vcx  # noqa: E402

# the voice's number in Orpheus 1, its file here: speaker (0 Dave's, 1 Andy's),
# pitch (Hz), intonation (50 as the speaker's own), voicing (percent), pulse
VOICES = {
    1: ('mark', 0, 70, 25, 80, 0),
    2: ('tom', 0, 100, 50, 70, 1),
    4: ('phil', 1, 87, 35, 10, 0),
    5: ('ben', 0, 60, 84, 30, 1),
    6: ('jim', 1, 150, 55, 50, 1),
    7: ('mike', 1, 254, 32, 60, 0),
    8: ('simon', 0, 210, 40, 90, 1),
}
WORD_PAUSE = {7: 60}    # ms after each word
ENGLISH = ['Mark', 'Tom', 'Phil', 'Ben', 'Jim', 'Mike', 'Simon']
SPANISH = ['Marcos', 'Tomás', 'Lisandro', 'Benito', 'Ricardo', 'Miguel', 'Simón']
# Each language's names for them, in that order (two misspelt there: Jaques,
# Maruis; Castilian Spanish's as Latin American's, as its two voices' are).
# Where a language's two are Synthetic Dave and Andy, these are too. Swedish's
# Anders is Anton here, as Swedish has a natural voice Anders (the user's choice).
NAMES = {
    '00001': ['Synthetic ' + n for n in ENGLISH],
    '00030': ['Γιάννης', 'Γιώργος', 'Παύλος', 'Παναγιώτης', 'Θοδωρής', 'Νεκτάριος', 'Ηλίας'],
    '00031': ['Maurits', 'Tom', 'Philip', 'Ben', 'Jim', 'Mike', 'Simon'],
    '00033': ['Marc', 'Paul', 'Valérie', 'Jacques', 'Henri', 'Michel', 'Pascal'],
    '00034': SPANISH,
    '00038': ENGLISH,
    '00039': ['Marco', 'Tommaso', 'Filippo', 'Carlo', 'Giovanni', 'Michele', 'Simone'],
    '00042': ENGLISH,
    '00044': ['Synthetic ' + n for n in ENGLISH],
    '00046': ['Klas', 'Anton', 'Janne', 'Kurt', 'Bengt', 'Sven', 'Björn'],
    '00047': ['Fredrik', 'Tommy', 'Petter', 'Bent', 'Jan', 'Marius', 'Sverre'],
    '00048': ENGLISH,
    '00049': ['Peter', 'Thomas', 'Max', 'Benno', 'Reiner', 'Michael', 'Siegfried'],
    '00052': SPANISH,
    '00358': ENGLISH,
    # Orpheus 1 had no names for these (the user's choice: each language's own): its
    # forms of the English names where it has them, else names of the language that
    # start as they do; in Mandarin and Cantonese the English ones, as their own
    # voices have (Dave and James, John and Andy)
    '00036': ['Márton', 'Tamás', 'Fülöp', 'Bence', 'Jakab', 'Mihály', 'Simon'],
    '00040': ['Marcu', 'Toma', 'Filip', 'Beniamin', 'Iacob', 'Mihai', 'Simion'],
    '00045': ['Markus', 'Troels', 'Philip', 'Bent', 'Jakob', 'Mikkel', 'Simon'],
    '00055': ['Marcos', 'Tomás', 'Felipe', 'Bento', 'Jaime', 'Miguel', 'Simão'],
    '00060': ['Mazlan', 'Taufik', 'Faizal', 'Badrul', 'Jamal', 'Mikail', 'Syafiq'],
    '00086': ENGLISH,
    '00091': ['Manoj', 'Tarun', 'Pankaj', 'Bharat', 'Jatin', 'Mohit', 'Sameer'],
    '00351': ['Marcos', 'Tomás', 'Filipe', 'Bento', 'Jaime', 'Miguel', 'Simão'],
    '00370': ['Morkus', 'Tomas', 'Pilypas', 'Benas', 'Jokūbas', 'Mykolas', 'Simonas'],
    '10044': ['Marc', 'Tomos', 'Phylip', 'Bryn', 'Iago', 'Mihangel', 'Seimon'],
    '10086': ENGLISH,
}
# Where the pitch carries the tones, which the intonation setting scales, the voices
# keep the language's own intonation: Mark's 25 would halve every tone
TONES = {'00086', '10086'}
UID = 0x4000            # LLLL4001 and on: after every voice there was, which keep their places
SPEAKERS = [(0x0200, 0x0000), (0x2000, 0x0201)]    # the two formant voices' own (Finnish's first is 0; Orpheus 2's second)


def header(chunks):
    return dict(chunks)['VOHI']


def models(folder):
    """A language's two formant voices: each one's file header and chunks."""
    found = [None, None]
    for name in sorted(os.listdir(folder)):
        if name.lower().endswith('.vcx'):
            file_header, chunks = V.read_voice(os.path.join(folder, name))
            uid, = struct.unpack_from('<I', header(chunks), 0x124)
            for k, uids in enumerate(SPEAKERS):
                if uid & 0xFFFF in uids:
                    found[k] = file_header, chunks
    if None in found:
        raise SystemExit('%s: not the two formant voices' % folder)
    return found


def other_pulse_first(puls, other):
    """The glottal pulses with the second in the first's place, which a voice speaks with.
    Mandarin's and Cantonese's second voices have only the first: the first voice's
    two then, which every other language's voices have."""
    count, = struct.unpack_from('<H', puls)
    if count < 2:
        puls = other
        count, = struct.unpack_from('<H', puls)
        if count < 2:
            raise SystemExit('neither voice has two glottal pulses')
    return puls[:4] + puls[16:28] + puls[4:16] + puls[28:]


def make(folder, code):
    """A language's voices: (file name, its bytes)."""
    both = models(folder)
    for (number, (file, speaker, pitch, intonation, voicing, pulse)), name in zip(VOICES.items(), NAMES[code]):
        file_header, chunks = both[speaker]
        h = bytearray(header(chunks))
        own, = struct.unpack_from('<I', h, 0x118)
        flags, = struct.unpack_from('<I', h, 0x110)
        h[:0x100] = name.encode('utf-16le').ljust(0x100, b'\0')
        if code in TONES:
            intonation = 50
        struct.pack_into('<4I', h, 0x110, flags & ~0x1000, pitch, intonation * own // 50, voicing)
        struct.pack_into('<I', h, 0x124, int(code) << 16 | UID + number)
        out = []
        for tag, data in chunks:
            if tag == 'VOHI':
                data = bytes(h)
            elif tag == 'CSUM':
                data = struct.pack('<I', vcx.checksum(bytes(h))) + data[4:]
            elif tag == 'PULS' and pulse:
                data = other_pulse_first(data, dict(both[1 - speaker][1])['PULS'])
            out.append((tag, data))
        if number in WORD_PAUSE:
            out.append(('WPAU', struct.pack('<I', WORD_PAUSE[number])))
        yield file + '.vcx', V.write_voice(file_header, out)


def speakers(path):
    """The different speakers of an Orpheus 1 language file, in order: each its records."""
    with open(path, 'rb') as f:
        d = f.read()
    at = d.index(0, 18) + 7     # after "Orpheus", the code, the name and three words: the parts' offsets
    tables = sorted(set(struct.unpack_from('<8I', d, at + 48)))
    size = tables[1] - tables[0]
    return [[d[t + 2 + k:t + 2 + k + 132] for k in range(0, size - 2, 132)] for t in tables]


def check(orpheus1, orpheus2):
    folder = os.path.join(orpheus1, 'LANGUAGE')
    for name in sorted(os.listdir(folder)):
        code = name[:5]
        theirs = speakers(os.path.join(folder, name))
        for k, (_, chunks) in enumerate(models(os.path.join(orpheus2, code))):
            *_, rest = V.spkr_lists(dict(chunks)['SPKR'])
            n = (len(rest) - 1) // 66
            ours = {struct.pack('<66h', *rest[1 + 66 * i:67 + 66 * i]) for i in range(n)}
            print('%s speaker %d: %d of its %d records are in Orpheus 2\'s voice' % (
                code, k, sum(r in ours for r in theirs[k]), len(theirs[k])))


def main(argv):
    if argv[1:] == ['list']:
        for code, names in NAMES.items():
            print(code, ', '.join(names))
    elif len(argv) >= 4 and argv[1] == 'make':
        for code in argv[4:] or NAMES:
            for file, data in make(os.path.join(argv[2], 'Language', code), code):
                folder = os.path.join(argv[3], 'Language', code)
                os.makedirs(folder, exist_ok=True)
                with open(os.path.join(folder, file), 'wb') as f:
                    f.write(data)
    elif len(argv) == 4 and argv[1] == 'check':
        check(argv[2], argv[3])
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main(sys.argv)
