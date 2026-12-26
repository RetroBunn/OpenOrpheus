# Mandarin

Orpheus 3.06's Chinese Putonghua (`00086`) reads characters, but it was built on British English, and sounds like it. OpenOrpheus has made it again from published measurements of native speakers, a step at a time:

1. the sounds (done);
2. the tones, and how they change beside each other (done);
3. readings by word, light syllables, rhythm and questions (done);
4. numbers, dates, times, money, units and signs (done).

Words in Latin letters are read as they were, by British English's rules and with its sounds (the user's choice), but for their melody, which was nearly flat and is now UK English's (`docs/cantonese.md`, "Latin text"). It changes no sample of a text in characters.

    python tools/mandarin.py write FOLDER

writes the readings and Mandarin's sounds and tones into `languages/00086` and `data/Language/00086`, from the tables in the tool, in `tools/mandarin_words.py` and in `tools/mandarin_numbers.py`, and can be run again after a change to them (`tones` in place of `write` and its folder compares the tones with the curves they come from, and writes nothing). The folder has what the readings come from, which the repo does not carry:

- `Unihan_Readings.txt`, in Unicode's [Unihan.zip](https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip);
- `cedict_ts.u8`, [CC-CEDICT](https://www.mdbg.net/chinese/dictionary?page=cc-cedict);
- `dict.txt`, [jieba](https://github.com/fxsj/jieba)'s counts of words, in its package;
- `train.sent` and `train.lb`, [g2pM](https://github.com/kakaobrain/g2pM)'s sentences, in its `data` folder.

Run `tools/langsrc.py check` after it. The words make `languages/00086/sttp.rules` a work from CC-CEDICT, under its licence, CC BY-SA 4.0 (the user's choice; `languages/NOTICE`).

No native speaker has checked any of it yet.

## What was wrong with the sounds

51 of the 111 phonemes were British English's outright, and Mandarin has sounds English does not:

- x was sh, j was zh and q was ch, so that 西 and 诗, 鸡 and 知, 七 and 吃 were the same syllable.
- zi, ci, si, zhi, chi, shi and ri had the vowel of ji, as in English "bee".
- Each vowel was one English or near-English vowel wherever it stood: the a of an, ang and ian was the a of ba.
- s was as low as 4,070 Hz, where native speakers' is at 4,200 to 7,300, and most above 5,700; h was nearly a vowel.

## The sources

One source for each kind of number. Where a second one fills what the first leaves out, its values are carried to the first's speakers by what both measured.

| What | Source | Used for |
|------|--------|----------|
| The vowels | Zee, E. and Lee, W.-S. (2001). "An acoustical analysis of the vowels in Beijing Mandarin", Eurospeech 2001, pp. 643-646, Tables 1 and 3 | F1, F2 and F3 of a, e, i, u, ü, er, the vowels of zi and zhi, and the vowels before n and ng: ten men of Beijing |
| The diphthongs | Svantesson, J.-O. (1984). "Vowels and diphthongs in Standard Chinese", Working Papers 27, Lund University, Tables 1 to 5 | both ends of ai, ei, ao, ou, uo, ie and üe and how long each part lasts; the a of ian and yuan; the glides: four men. Carried to Zee and Lee's men by the line that best fits the eight vowels both measured |
| The fricatives and affricates | Svantesson, J.-O. (1983). "Acoustic analysis of Chinese fricatives and affricates", Working Papers 25, Lund University, pp. 195-211, Table 1 | centre of gravity, spread and loudness of s, x, sh, h and f; a check on z, c, zh, ch, j and q: four men |
| The lengths | Shih, C. and Sproat, R. (1996). "Issues in text-to-speech conversion for Mandarin", Computational Linguistics and Chinese Language Processing 1(1), pp. 37-86, Tables 3 to 6 | the vowels, the fricatives, the closure, burst and breath of each stop and affricate: a man of Beijing, 424 sentences |
| Where F2 starts after an affricate | Li, S. and Gu, W. (2015). "Acoustic analysis of Mandarin affricates", Interspeech 2015, Table 5 | retroflexes and palatals against alveolars: four men and four women |
| The stops, checked | Chao, K.-Y. and Chen, L.-M. (2008). "A cross-linguistic study of voice onset time in stop consonant productions", Computational Linguistics and Chinese Language Processing 13(2), pp. 215-232, Table 3 | 14, 16 and 27 ms for b, d and g, 82, 81 and 92 for p, t and k, against Shih and Sproat's 11, 13, 21, 80, 80 and 86 |
| The readings | Unicode's Unihan database, `kMandarin` (the mainland's) | each character's reading |
| The tones | Xu, Y. (1997). "Contextual tonal variations in Mandarin", Journal of Phonetics 25, pp. 61-83, Figures 2 and 3 | the curves of the four tones, alone and in all sixteen pairs: eight men of Beijing, 48 utterances a curve, read from the figures to about 1 Hz |
| How a tone is reached | Xu, Y. and Wang, Q. E. (2001). "Pitch targets and their realization: evidence from Mandarin Chinese", Speech Communication 33, pp. 319-337; Prom-on, S., Xu, Y. and Thipakorn, B. (2009). "Modeling tone and intonation in Mandarin and English as a process of target approximation", Journal of the Acoustical Society of America 125(1), pp. 405-424 | the model, and its formula |
| The light tone | Chen, Y. and Xu, Y. (2006). "Production of weak elements in speech: evidence from F0 patterns of neutral tone in Standard Chinese", Phonetica 63, pp. 47-75, Figure 5; Prom-on, S., Liu, F. and Xu, Y. (2012). "Post-low bouncing in Mandarin Chinese", Journal of the Acoustical Society of America 132(1), pp. 421-432 | its target and how slowly it is reached: three light syllables after each tone; the bounce after a third tone |
| The changes of tone | Shih and Sproat (1996), above | a third before a third, first inside words and then between them; 不 before a fourth, 一 |
| The words | CC-CEDICT, of 19 December 2026 | 85,453 words, their readings and light syllables |
| A character outside a word | the CPP sentences of g2pM: Park, K. and Lee, S. (2020). "g2pM: a neural grapheme-to-phoneme conversion package for Mandarin Chinese based on a new open benchmark dataset", Interspeech 2020 | the reading it has most, and 731 readings by its neighbours |
| The r ending, the light e | Lee, W.-S. and Zee, E. (2003). "Standard Chinese (Beijing)", Journal of the International Phonetic Association 33(1), pp. 109-112 | what 儿 does to the syllable before it; 的, 了 and 个 with the middle vowel |
| Numbers, dates, units, money, the signs' names | Unicode's [CLDR](https://cldr.unicode.org) for Chinese: its spell-out rules, date pattern, unit, currency and character names; the punctuation marks' names are the national standard's, GB/T 15834 | 两 for 2 before 百, 千, 万 and 亿, the zeros, years digit by digit |
| Questions | Liu, F. and Xu, Y. (2005). "Parallel encoding of focus and interrogative meaning in Mandarin intonation", Phonetica 62, pp. 70-87, Figure 4 and Table 3 | how far a question is above a statement: eight speakers, 3,040 sentences |

What has no source: how an aspirated affricate's release divides between its friction and its breath (half each), the lengths of m, n, l and r and of n and ng after a vowel (what a rhyme in an, 1.4 times as long as a in Svantesson's tables, leaves after its vowel), and each vowel's loudness at its formants, which is the voice's own: that of its English vowels, the nearest the most.

## The sounds

A syllable is an initial, perhaps a glide, a nucleus with its tone, and perhaps n or ng: 装, zhuāng, is zh, w, ang1, ng. Each is a phoneme of Mandarin's own (`00086.phm` lists them, `_XZH`, `_XANG1` and so on): 27 consonants, glides and endings, and 23 nuclei, each once for each tone, with the same sound (but for the light e of 的, 了 and 个, which is the middle vowel), and the r ending of 玩儿, which takes the place of a final's i, n or ng. No English word uses them and no character uses English's, so English said alone sounds as it did, sample for sample; beside Chinese, its pitch goes on from the tone before it.

The engine takes a syllable's tone from the number in the flags of its first vowel, so the tone has to be in the vowel's own phoneme. (A first version had a mark for the tone, a phoneme without a sound, after the vowel. The engine holds a blank of 40 ms for a phoneme without units, which was heard as a pause before every n, ng and next syllable.) The phonemes' codes are above one byte, since English's fill it; the `.phm` is in UTF-8, with its mark at the start, for the exceptions editor, OpenOExn, which reads both kinds.

The voices, Dave and James, keep their names, pitches and voice quality. Their formants are the same (they differ in their glottal pulse), so both have the tables' values.

## Measured

Dave, saying each sound in a syllable of its own, against what the tables ask (Hz):

| Vowel | Asked: F1, F2, F3 | The voice |
|-------|-------------------|-----------|
| a | 957, 1328, 2813 | 930, 1231, 2839 |
| i | 300, 2443, 3385 | 254, 2439, 3380 |
| ü | 310, 2031, 2419 | 302, 2011, 2385 |
| u | 345, 661, 2783 | 418, 678, 2816 |
| e | 441, 1059, 2861 | 419, 1068, 2862 |
| zi's | 397, 1296, 2923 | 370, 1302, 2931 |
| zhi's | 411, 1632, 1962 | 384, 1633, 1942 |

The diphthongs' ends are within 100 Hz of theirs. The consonants' centres of gravity, in critical bands as Svantesson measured them:

| | s | x | sh | h | f | z | c | j | q | zh | ch |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Native speakers | 20.9 | 20.1 | 17.3 | 16.3 | 18.3 | 21.1 | 21.0 | 20.6 | 20.2 | 16.2 | 17.4 |
| The voice | 20.8 | 20.3 | 17.4 | 16.4 | 18.5 | 21.3 | 20.7 | 20.8 | 20.1 | 17.6 | 17.2 |
| Orpheus 3.06's | 17.7 | 16.6 | 16.6 | 7.5 | 14.9 | | | | | | |

Against the vowel after them the consonants are 9 to 22 dB down, in the order Li and Gu found the affricates in (z the quietest, q the loudest), and some 4 to 6 dB quieter than theirs.

The joins: none of the 413 syllables, between two others, has a silence of 8 ms or more. The closures of the stops and affricates, 13 to 21 ms, are shorter than that once the vowel before has died away. In single syllables said with care they are longer (some 42 ms by Li and Gu's Table 2); of the two, the user chose these by ear. A vowel and a fricative meet with a dip of some 7 dB under the fricative, less than the same voice's English has.

Speech is faster, as the vowels are no longer stretched: 32 syllables that took 15.7 seconds take 9.2.

## The tones

Orpheus's tones stepped between three levels inside the range its English words have, some 500 cents (a semitone is 100), where a speaker's cover some 1200: Dave's first tone went from 115 to 106 Hz, his fourth from 115 to 99, his second from 100 to 103, and his third stayed at 100. Nothing changed beside anything else.

Now each tone is a target, which the voice moves towards through the whole syllable from wherever the syllable before left it, and as fast as it was then moving. That gives what speakers do without a rule for it: a first tone after a third climbs to its level, a second after a first falls before it rises, a rise's peak comes in the next syllable. The targets are the ones that best fit Xu's sixteen pairs, all together:

| Tone | Slope, cents a syllable | Height at the start, cents from the mean | Rate, a syllable |
|------|------------------------|------------------------------------------|------------------|
| 1 | 0 | 322 | 9.1 |
| 1 before a 3 | 0 | 367 | 9.1 |
| 2 | 894 | -761 | 6.6 |
| 2 before a 3 | 894 | -657 | 6.6 |
| 3 | 0 | -648 | 6.0 |
| 3 before a 3 | 1032 | -859 | 7.2 |
| 4 | -1002 | 941 | 9.7 |
| light | 0 | -387 | 2.1 |

A target is seldom reached: the voice follows a rise or a fall some way behind. The men's mean, 121.7 Hz, is the voice's own pitch (Dave's 100 Hz, James's 135), and their range the voice's at its own intonation setting (80), which widens or narrows the tones with the rest. They keep their shapes at any speed.

At a phrase's end (or alone) the third tone has its whole shape, down and up again, and is 1.5 times as long; the fourth falls to the bottom, and is a little shorter: these two are the curves of Xu's Figure 2.

The engine (`src/synth/tones.c`, OpenOrpheus's own) makes each syllable's curve of five points from a record in the voice's `TTON` (`docs/formats.md`), which holds the model worked out for each tone.

What changes beside what is in `stpp.rules`, made by the tool, across spaces but not across a comma or a stop:

- A third before a third is said as a second: 你好 is ní hǎo. Inside a word it always is; a word of one syllable before one of two that changes keeps its own (买水果, mǎi shuíguǒ), and a row of words of one syllable goes by twos, as speakers group them, the last three together when they are odd: 我也很想你 is wó yě hén xiáng nǐ.
- 不 is bú before a fourth tone: 不是, 不看.
- 一 is yí before a fourth, yì before the others (一个, 一天, 一年, 一起), and yī alone, after 第, 十, 周, 期 and a few more, and beside other digits: 第一天, 星期一, 一二三.
- The light tone after a third goes up, after the others down.

Against the men's curves, the sixteen pairs as the tool makes them are off by 80 cents (the square root of the mean square), with no allowance for a word's place in its sentence; with one, 46. Dave's pitch as the engine makes it, at the start and at each fifth of a syllable said alone, and the men's, in cents from the mean:

| Tone | The men | Dave |
|------|---------|------|
| 1 | 91, 89, 113, 127, 125, 89 | 286, 295, 312, 319, 321, 322 |
| 2 | -191, -236, -207, -68, 116, 200 | -191, -234, -229, -149, -15, 144 |
| 3 | -269, -423, -555, -546, -280, -173 | -268, -423, -556, -545, -280, -173 |
| 4 | 229, 270, 267, 126, -220, -511 | 229, 270, 267, 126, -220, -511 |

The first tone alone is as high as in a sentence, where the men's is lower alone.

A light syllable is 60 to 68% as long as a full one (61% in Chen and Xu's Table 1).

## The words

Each character was a word of its own, with one reading: 银行 was yínxíng, 长大 chángdà, and 妈妈 two full syllables. Now the engine reads the longest word that starts at each character, from 85,453 of CC-CEDICT's, simplified and traditional: those jieba has counted five times or more, without the longer ones that their parts already read alike. Where the longest word is the wrong one (吃水 in 吃水果), 890 stretches found in g2pM's sentences are cut as the counts say. A character that no word takes has the reading it has most in those sentences, or the one its neighbours give it.

A word's syllables are joined, without the blank that words have between them. The engine's rules for length then make the syllables before a word's last shorter than the last, as 118 to 134 ms in Xu's pairs, and a word of one syllable a little longer. Its rules for English's stress lengthened the vowels of a sentence's last clause 1.4 times: no more for characters.

The light syllables are CC-CEDICT's. The tool adds verbs said twice (看看, 想一想), 是不是 and its like, 地 after adverbs, 得 and 过 after verbs, and 个 after a number. Where the dictionary has a light reading and a full one, the light one is taken (东西, a thing, not east and west), but for some twenty words.

Measured on g2pM's test sentences, which the tool does not learn from and which are chosen for characters that have several readings (7,277 of them, without digits or Latin letters), through the engine:

| | Right |
|---|---|
| A character at a time, with Unihan's reading, as after step 1 | 81.5% (measured on its dev sentences) |
| The words | 97.2%, and 0.7% light in the dictionary where the sentences have a tone |

g2pM's own neural network has 97.3%, by its paper.

A word in Latin letters beside a character, without a space, is read as it is alone: the engine puts a blank between the two (`docs/cantonese.md`, "Latin text"), and again once numbers are written out, so that the letters of 5G and 128GB are read by name.

## Questions

A question with a statement's words rises over it, a third of a semitone at its start and five at its end (Liu and Xu's formula, e^(0.316 + 0.558 t²) - 1 semitones over a sentence of 1.62 seconds, here over any length). One with a word that asks (什么, 谁, 哪, 怎么, 几 and others) rises 63% as far. The engine adds it to the tones (`oo_tone_raise`, `src/synth/tones.c`) from a record in `TTON`.

## Numbers, dates and signs

Digits were read in English, and most Chinese punctuation was not known. Now the rules for anomalies (`stan.rules`, made by `tools/mandarin_numbers.py`) write numbers in characters, which are then read by words as any text is, with the changes of tone: 1个 is yí ge. Digits are Chinese everywhere, beside English words too (Windows 11 is Windows shíyī), but for English's own ordinals (21st). Some 14,000 rules, by the number of digits after each one:

| Written | Read |
|---------|------|
| 1,234,567 | 一百二十三万四千五百六十七 |
| 2个, 200, 2万; 2月, 22, 第2个 | 两个, 两百, 两万; 二月, 二十二, 第二个 |
| 3.14, 50%, 3/4, -5℃ | 三点一四, 百分之五十, 四分之三, 负五摄氏度 |
| 2026年12月19日, 2026-12-19, 2026/12/19 | 二零二六年十二月十九日 |
| 10:30, 2:05, 22:45:08 | 十点三十分, 两点零五分, 二十二点四十五分零八秒 |
| ¥3.50, $3.50, ¥3.5亿 | 三元五角, 三点五零美元, 三点五亿元 |
| 13812345678, 010-12345678, 007 | digit by digit, a telephone number's 1 as yāo |
| 5km, 60km/h, 100m², 128G | 五公里, 六十公里每小时, 一百平方米, 一百二十八G |
| 3-5天, 5-3=2, 3:2 | 三到五天, 五减三等于二, 三比二 |

Numbers go up to sixteen digits; longer ones, and those of three digits or more after a Latin letter (A380), are read digit by digit. A typed digit or sign, which these rules do not see, is read by its name. Quotation marks, title marks and the dot in a name are not said, brackets and dashes are a comma's pause, and letters, digits and signs at full width are read as the ordinary ones.

21,481 numbers of one to fifteen digits, with commas and without, are read as CLDR's rules write them (but for 一亿零一十万, where CLDR has 零十万: both are said), and 96 dates, times, amounts and the rest as expected.

## The characters

Orpheus's table gave each character's sounds, not its pinyin, so x and sh could not be told apart in it. Each character now has Unihan's `kMandarin` reading, 20,924 of them and 〇, with three old characters for units that Unihan does not read kept from Orpheus's (兙, 兡 and 嗧). Some 550 of them had none before. A character with several readings has the usual one when no word takes it.

## What it does not do yet

- The longest word is not always the right one: 研究生命 is still 研究生|命. A name is read as the words it looks like.
- A long sentence without a comma has no breaks.
- A number's meaning is not always in its form: 3-1 is 三到一 in a score too, 12/25 is two numbers, whether a date or a fraction, and 500g is 五百克 but 512G five hundred and twelve G.
