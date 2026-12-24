# Cantonese

Orpheus 3.06's Cantonese (`10086`) was built on British English, and sounds like it. OpenOrpheus is making it again from published measurements of Hong Kong speakers, a step at a time, as it did Mandarin (`docs/mandarin.md`):

1. the sounds, the characters it reads, and its Latin text (done);
2. the tones, and how they change beside each other;
3. readings by word;
4. numbers, dates, times, money and signs.

    python tools/cantonese.py write FOLDER

writes the readings and Cantonese's sounds into `languages/10086` and `data/Language/10086`, from the tables in the tool and from UK English's rules and voices (`languages/00044`, `data/Language/00044`), and can be run again after a change to any of them. The folder has `Unihan_Readings.txt`, from Unicode's [Unihan.zip](https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip). Run `tools/langsrc.py check` after it.

No native speaker has checked any of it yet.

## What was wrong

- Its sounds were British English's or close to them.
- It read 8,510 of the 25,392 characters that Unihan gives a Cantonese reading in Unicode's first plane. The others were skipped without a sound: among them 嘅, 咗, 嚟, 冇, 喺, 哋, 啲, 嘢, 乜 and 嗰, some of the commonest of written Cantonese, and simplified characters.
- 行 was the same in 銀行 and 行路, and still is: a character has one reading until the third step.
- The comma at full width had the name of the list's comma (、) in place of a pause.
- Words in Latin letters were read by an old, shorter copy of British English's rules, which stressed every word alike ("my" and "is" as strongly as "name" and "John"), and with almost no melody.

## The sources

| What | Source | Used for |
|------|--------|----------|
| The vowels | Zee, E. (2003). "Frequency analysis of the vowels in Cantonese from 50 male and 50 female speakers", 15th International Congress of Phonetic Sciences, pp. 1117-1120, Tables 1 and 2 | F1, F2 and F3 of the seven long vowels and of the short vowels of 識, 叔 and 失: fifty men |
| The diphthongs | Zee, E. (1999). "An acoustical analysis of the diphthongs in Cantonese", 14th International Congress of Phonetic Sciences, pp. 1101-1105, Figures 1a to 1e and 3a | both ends of the eleven diphthongs, ten men, and how long each part lasts, one man. The figures were read by their axes: the seven vowels drawn in them, read the same way, are within 45 Hz of the table of fifty men |
| The lengths | Zee, E. (2002). "The effect of speech rate on the temporal organization of syllable production in Cantonese", Speech Prosody 2002, Tables 2a to 6a | the vowels, long and short, before a stop and before a nasal, the nasals after them, and the releases of d, t, z, c and s: one speaker, the syllables said fast, which are as long as running speech's |
| s and f | Zheng, a thesis of University College London ([10138197](https://discovery.ucl.ac.uk/10138197/)), Table 2-4 | where their noise is: Cantonese's s has its centre at 8041 Hz, between English's (7321) and Mandarin's (8594); f is as Mandarin's (7035 and 7140) |
| The readings | Unicode's Unihan database, `kCantonese` | each character's reading |

What has no source: the quality of the long vowels before an ending, which Zee's figures show somewhat nearer the middle (they have the open vowels' here); the vowel of 信 and 出, which the tables leave out (that of 靴 here); how long a p, t or k at a syllable's end is held (50 ms); the releases of b, g, p and k; the closures of the stops, which are Mandarin's, chosen by ear; m, n, ng, l, w, j and h.

## The sounds

A syllable is an initial, perhaps w, a nucleus with its tone, and perhaps an ending: 廣, gwong2, is g, w, o2, ng. Each is a phoneme of Cantonese's own: 23 consonants and 31 nuclei, each nucleus once for each tone. A long vowel is one nucleus by itself and another, shorter, before an ending. p, t and k at a syllable's end are a closure with no release, as speakers have them. No English word uses these phonemes and no character uses English's.

John, saying each vowel in a syllable of its own, against what the tables ask (Hz):

| Vowel | Asked: F1, F2, F3 | The voice |
|-------|-------------------|-----------|
| i (衣) | 265, 2369, 3327 | 245, 2373, 3322 |
| yu (於) | 298, 2026, 2400 | 284, 2003, 2361 |
| e (遮) | 534, 2104, 2810 | 524, 2087, 2816 |
| oe (靴) | 526, 1453, 2471 | 520, 1447, 2454 |
| aa (鴉) | 805, 1241, 2818 | 787, 1181, 2821 |
| o (柯) | 537, 844, 2873 | 504, 833, 2879 |
| u (夫) | 329, 698, 2711 | 398, 716, 2666 |
| i of 識 | 529, 2100, 2701 | 518, 2082, 2701 |
| u of 叔 | 533, 881, 2818 | 508, 885, 2801 |
| a of 失 | 799, 1336, 2782 | 789, 1292, 2785 |

The diphthongs' ends are within 75 Hz of theirs, but for the start of iu (腰), which its j draws nearer to i.

Between two syllables there is a silence only where the first ends in p, t or k, or the second starts with a closure.

## Latin text

Words in Latin letters are British English's, by its rules and voices as they are today: the whole of `languages/00044`, its phonemes and its first and second voices' sounds, whose timing tables John and Andy share. So Cantonese gets whatever is improved in UK English when the tool is run again.

The original's Chinese voices have no melody for them: the table of the pitch's moves by a word's stress (`TSTR`, `docs/formats.md`) is empty, and the distance between their low and high levels (`TPIT`) is shorter: 480 cents in a statement, at the voice's own intonation setting, where UK English's is 800. They now have UK English's table and distance, divided by what the voice's own intonation setting (80) multiplies them by. "Good morning, my name is John, and I live in a small house near the river." goes from 89 to 103 Hz in the original's, from 80 to 119 now, and from 80 to 120 in UK English, and a question rises at its end. Mandarin has the same change.

Until the second step the characters have the original's tones, on the wider distance.
