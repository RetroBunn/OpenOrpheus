"""Swedish's two word accents: the records its voices' syllables take their
contours from (TTON; src/synth/accents.h, docs/languages.md).

    python tools/swedish.py write     into data/Language/00046's voices
    python tools/swedish.py show

The rules in languages/00046 say which accent a word has. The numbers are from
Fant and Kruckenberg's studies of read Swedish: [1] "Notes on Stress and Word
Accent in Swedish", STL-QPSR 35 (2-3), 1994, pp. 125-144; [2] with Gustafson
and Liljencrants, "A New Approach to Intonation Analysis and Synthesis of
Swedish", Speech Prosody 2002; [3] "Intonation Analysis and Synthesis with
Reference to Swedish", TAL 2004. The accents are Bruce's (1977) for Stockholm.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v2voices as V  # noqa: E402

FOLDER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'data', 'Language', '00046')
VOICES = ('synth.vcx', 'synth2.vcx', 'anders.vcx', 'andersCompact.vcx')
MARK = 0x7A03

# Each: points of (thousandths from the vowel's start to the last voiced sound's end,
# cents from the middle of the voice's range, which falls through the utterance
# by itself). The last syllable of an utterance ends at its tune's pitch.
#
# A word in a sentence (A): the averages of five readers' two sentences ([3],
# figure 4): accent 2 falls 6.7 semitones in its stressed syllable, from as far
# above the weak syllables as it ends below them ([2]), and rises 3.2 to its
# second peak; accent 1 rises 2 ([1]).
A = {
    'weak': [(1000, 0)],
    'one': [(0, -150), (1000, 50)],
    'two': [(0, 150), (300, 370), (1000, -300)],
    'between': [(1000, -250)],
    'peak': [(0, -300), (500, 20), (1000, 0)],
    'after': [(1000, -50)],
}
# The utterance's last word, which has the sentence's accent: "Anna" ([3],
# figure 5), 122, 162, 92, 123 and 80 Hz, a fall of 9.8 semitones and a rise of
# 5; accent 1's peak is the same one, right after its low ([2], figure 2).
LAST = {
    'weak': [(1000, 0)],
    'one': [(0, -200), (550, 250), (1000, 150)],
    'two': [(0, 200), (300, 550), (1000, -400)],
    'between': [(1000, -350)],
    'peak': [(0, -400), (450, 100), (1000, -250)],
    'after': [(1000, -400)],
}
# A word marked 1, mostly the small words: 0.6 of a content word's movement (a
# choice: the size grows with the word's prominence in [1] and [2], but these
# marks are Orpheus's own).
ONE = {k: [(at, round(0.6 * c)) for at, c in v] for k, v in A.items()}

PLACES = ('weak', 'one', 'two', 'between', 'peak', 'after')  # enum in accents.h


def record(points):
    assert 1 <= len(points) <= 5 and points[-1][0] == 1000
    at = [p[0] for p in points] + [0] * (5 - len(points))
    cents = [p[1] for p in points] + [0] * (5 - len(points))
    return struct.pack('<22h', MARK, len(points), *at, *cents, *[0] * 10)


def tton():
    out = struct.pack('<22h', MARK, *[0] * 21)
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
