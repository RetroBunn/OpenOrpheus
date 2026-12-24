# Cantonese

Orpheus 3.06's Cantonese (`10086`) was built on British English, and sounds like it. OpenOrpheus is making it again from published measurements of Hong Kong speakers, a step at a time, as it did Mandarin (`docs/mandarin.md`):

1. the sounds, the characters it reads, and its Latin text (done);
2. the tones, how they change beside each other, and questions (done);
3. readings by word;
4. numbers, dates, times, money and signs.

    python tools/cantonese.py write FOLDER

writes the readings and Cantonese's sounds into `languages/10086` and `data/Language/10086`, from the tables in the tool and from UK English's rules and voices (`languages/00044`, `data/Language/00044`), and can be run again after a change to any of them. The folder has `Unihan_Readings.txt`, from Unicode's [Unihan.zip](https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip). Run `tools/langsrc.py check` after it. `python tools/cantonese.py tones` compares the tones with a speaker's curves.

No native speaker has checked any of it yet.

## What was wrong

- Its sounds were British English's or close to them.
- It read 8,510 of the 25,392 characters that Unihan gives a Cantonese reading in Unicode's first plane. The others were skipped without a sound: among them 嘅, 咗, 嚟, 冇, 喺, 哋, 啲, 嘢, 乜 and 嗰, some of the commonest of written Cantonese, and simplified characters.
- 行 was the same in 銀行 and 行路, and still is: a character has one reading until the third step.
- The comma at full width had the name of the list's comma (、) in place of a pause.
- The tones were nearly flat. The fifth and the sixth were the same, and the second, third and fourth differed by a few hertz at their ends.
- Words in Latin letters were read by an old, shorter copy of British English's rules, which stressed every word alike ("my" and "is" as strongly as "name" and "John"), and with almost no melody.

## The sources

| What | Source | Used for |
|------|--------|----------|
| The vowels | Zee, E. (2003). "Frequency analysis of the vowels in Cantonese from 50 male and 50 female speakers", 15th International Congress of Phonetic Sciences, pp. 1117-1120, Tables 1 and 2 | F1, F2 and F3 of the seven long vowels and of the short vowels of 識, 叔 and 失: fifty men |
| The diphthongs | Zee, E. (1999). "An acoustical analysis of the diphthongs in Cantonese", 14th International Congress of Phonetic Sciences, pp. 1101-1105, Figures 1a to 1e and 3a | both ends of the eleven diphthongs, ten men, and how long each part lasts, one man. The figures were read by their axes: the seven vowels drawn in them, read the same way, are within 45 Hz of the table of fifty men |
| The lengths | Zee, E. (2002). "The effect of speech rate on the temporal organization of syllable production in Cantonese", Speech Prosody 2002, Tables 2a to 6a | the vowels, long and short, before a stop and before a nasal, the nasals after them, and the releases of d, t, z, c and s: one speaker, the syllables said fast, which are as long as running speech's |
| s and f | Zheng, a thesis of University College London ([10138197](https://discovery.ucl.ac.uk/10138197/)), Table 2-4 | where their noise is: Cantonese's s has its centre at 8041 Hz, between English's (7321) and Mandarin's (8594); f is as Mandarin's (7035 and 7140) |
| The tones | Li, Y. J., Lee, T. and Qian, Y. (2004). "F0 analysis and modeling for Cantonese text-to-speech", Speech Prosody 2004, Figures 5, 6 and 8 and Tables 1 and 2 | the six tones in running speech, each wherever it stands, first in a phrase and beside others: a woman, 1,200 sentences of newspapers, 79,528 syllables |
| The tones said alone | Lee, W.-S. (2007). "Tone production by the speakers of different age-and-gender groups", Interspeech 2007, Figures 1 and 2 | the second, fourth and fifth of a syllable alone: two men |
| Questions | Xu, B. R. and Mok, P. (2011). "Final rising and global raising in Cantonese intonation", 17th International Congress of Phonetic Sciences, pp. 2173-2176, Figure 1; Chen, S. and Mok, P. P. K. (2015). "Question intonation in Hong Kong English: interaction between Cantonese and English", 18th International Congress of Phonetic Sciences | how the last syllable of a question rises, and that nothing before it does (six speakers and nineteen); that questions with a word that asks need not (Chow 2006, as Chen and Mok report it) |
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

## The tones

Each tone is a target, which the voice moves towards through the whole syllable from wherever the syllable before left it, as Mandarin's (`docs/mandarin.md`, `src/synth/tones.c`). The targets are the ones that best fit the curves of Li, Lee and Qian all together: each tone's mean, a phrase's first tones, and five pairs.

| Tone | Slope, cents a syllable | Height at the start, cents | Rate, a syllable |
|------|------------------------|----------------------------|------------------|
| 1 (詩) | 0 | 372 | 11.9 |
| 2 (史) | 1678 | -1532 | 6.5 |
| 3 (試) | 0 | -85 | 7.4 |
| 4 (時) | 0 | -580 | 8.2 |
| 5 (市) | 876 | -1053 | 6.1 |
| 6 (事) | 0 | -282 | 7.5 |

The heights are from the phrase's own line; the mean of the speaker's syllables is 77 cents under it, and is the voice's own pitch. As the engine makes them the tones are 38 cents from hers (the square root of the mean square). The third's rate is held at the sixth's: the best is slower and no nearer, and after a fourth tone the third did not come out of the sixth. Her figures give five points of a syllable's voiced part, which is taken as its last 85%.

A syllable said alone has the second, fourth and fifth tones of the two men, whose second goes up to the first's height, where in running speech it does not pass the third's by much. The three are the voice's records 7 to 9, chosen by the last rules of `stpp.rules` when no syllable is before it or after it in its phrase.

John, each tone alone, Hz: 1, 128; 2, down to 92 and up to 122; 3, 100; 4, down to 76; 5, down to 89 and up to 98; 6, 89. The original's were 115 falling to 106; 101 to 103; 100; 101 to 95; and 88 to 93 for both the fifth and the sixth.

The fall over a phrase is the voices' as it was: over 18 syllables 446 cents, where the speaker's first phrases fall 409.

## Questions

A Cantonese question with a statement's words is one until its last syllable, which starts as its own tone and then goes up, whatever it is, to about the first tone's height: 21% of the way at three fifths of the syllable, 75% at four and all of it at the end, the means of tones 2 to 6 in Xu and Mok's Figure 1. The first tone has nowhere to go, and theirs ends no higher than in a statement. The engine does it (`oo_tone_raise_last`, `src/synth/tones.c`) from a record in the voice's `TTON` (`docs/formats.md`): 佢係香港人. ends at 72 Hz and 佢係香港人? at 108.

A question with a word that asks (邊度, 乜嘢, 點解, 幾多 and others) or that ends in a particle (呀, 嗎, 咩, 呢 and others) keeps its tones to the end. The rules that know them are in `stgr.rules`. The first is not settled: some of Chen and Mok's nineteen speakers raised the end of the same question with 邊度 in one reading and not in another.

What this step leaves: a question's last syllable that ends in p, t or k is over before its rise is, since the rise goes on through the closure; 嗎 has the first tone, Unihan's first reading, until the third step.

## Latin text

Words in Latin letters are British English's, by its rules and voices as they are today: the whole of `languages/00044`, its phonemes and its first and second voices' sounds, whose timing tables John and Andy share. So Cantonese gets whatever is improved in UK English when the tool is run again.

The original's Chinese voices have no melody for them: the table of the pitch's moves by a word's stress (`TSTR`, `docs/formats.md`) is empty, and the distance between their low and high levels (`TPIT`) is shorter: 480 cents in a statement, at the voice's own intonation setting, where UK English's is 800. They now have UK English's table and distance, divided by what the voice's own intonation setting (80) multiplies them by. "Good morning, my name is John, and I live in a small house near the river." goes from 89 to 103 Hz in the original's, from 80 to 119 now, and from 80 to 120 in UK English, and a question rises at its end. Mandarin has the same change.
