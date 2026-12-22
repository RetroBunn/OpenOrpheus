"""Norwegian's two word accents: the records its voices' syllables take their
contours from (TTON; src/synth/accents.h, docs/languages.md).

    python tools/norwegian.py write     into data/Language/00047's voices
    python tools/norwegian.py show

The rules in languages/00047 say which accent a word has. The numbers are
medians measured from the 20 speakers of the Oslo area (group 12) in NB Tale,
the National Library of Norway's speech database (module 1, 400 read
sentences, public domain), whose transcribers marked each sound's limits and
each word's accent: the pitch in cents from a line fitted to each sentence,
from the start of a syllable's vowel to the end of its last voiced sound.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v2voices as V  # noqa: E402

FOLDER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'data', 'Language', '00047')
VOICES = ('synth.vcx', 'synth2.vcx')
MARK = 0x7A03
EAST = 1  # in record 0: the places below (src/synth/accents.h)

# Each: points of (thousandths of the way, cents from the middle of the voice's
# range, which falls through the utterance by itself).
#
# A word in a sentence (A). Words measured: 1002 with accent 1 and 1333 with
# accent 2 of two syllables or more, 855 of one.
A = {
    'weak': [(1000, 100)],
    'one': [(0, 10), (400, -110), (1000, -200)],
    'two': [(0, 230), (400, 145), (1000, -140)],
    'low one': [(1000, -100)],
    'low two': [(0, -190), (1000, -240)],
    'end one': [(0, 60), (400, 120), (1000, 110)],
    'end two': [(0, -30), (600, 80), (1000, 60)],
    'alone': [(0, 40), (200, 10), (800, 60), (1000, 50)],
}
# The utterance's last word: 145 with accent 1 and 163 with accent 2, 52 of one
# syllable. The last syllable of all ends at the tune's pitch.
LAST = {
    'weak': [(1000, 100)],
    'one': [(0, -10), (400, -120), (1000, -210)],
    'two': [(0, 190), (400, 90), (1000, -210)],
    'low one': [(1000, -70)],
    'low two': [(1000, -180)],
    'end one': [(0, 40), (400, 20), (1000, -60)],
    'end two': [(0, 0), (400, 40), (1000, -30)],
    'alone': [(0, -30), (400, -90), (1000, -160)],
}
# A word marked 1: any but its phrase's last, and moving as much. The small
# words, which have no stress, stand a little above the line.
ONE = dict(A, weak=[(1000, 50)])

PLACES = ('weak', 'one', 'two', 'low one', 'low two', 'end one', 'end two', 'alone')  # enum in accents.h


def record(points):
    assert 1 <= len(points) <= 5 and points[-1][0] == 1000
    at = [p[0] for p in points] + [0] * (5 - len(points))
    cents = [p[1] for p in points] + [0] * (5 - len(points))
    return struct.pack('<22h', MARK, len(points), *at, *cents, *[0] * 10)


def tton():
    out = struct.pack('<22h', MARK, EAST, *[0] * 20)
    for words in (ONE, A, LAST):
        for place in PLACES:
            out += record(words[place])
    return out


def main():
    if sys.argv[1:] == ['show']:
        for name, words in (('1', ONE), ('A', A), ('last', LAST)):
            for place in PLACES:
                print(name, place, words[place])
    elif sys.argv[1:] == ['write']:
        for name in VOICES:
            path = os.path.join(FOLDER, name)
            header, chunks = V.read_voice(path)
            data = V.write_voice(header, [(t, tton() if t == 'TTON' else d) for t, d in chunks])
            if data != open(path, 'rb').read():
                with open(path, 'wb') as f:
                    f.write(data)
                print('wrote', name)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
