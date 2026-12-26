# Cantonese

Orpheus 3.06's Cantonese (`10086`) was built on British English, and sounds like it. OpenOrpheus has made it again from published measurements of Hong Kong speakers, a step at a time, as it did Mandarin (`docs/mandarin.md`):

1. the sounds, the characters it reads, and its Latin text (done);
2. the tones, how they change beside each other, and questions (done);
3. readings by word (done);
4. numbers, dates, times, money, units and signs (done).

    python tools/cantonese.py write FOLDER

writes the readings and Cantonese's sounds into `languages/10086` and `data/Language/10086`, from the tables in the tool, in `tools/cantonese_words.py` and in `tools/cantonese_numbers.py`, and from UK English's rules and voices (`languages/00044`, `data/Language/00044`), and can be run again after a change to any of them. The folder has `Unihan_Readings.txt` and `Unihan_Variants.txt`, from Unicode's [Unihan.zip](https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip), the three files of rime-cantonese and the corpus that `tools/cantonese_words.py` names. Run `tools/langsrc.py check` after it. `python tools/cantonese.py tones` compares the tones with a speaker's curves.

No native speaker has checked any of it yet.

## What was wrong

- Its sounds were British English's or close to them.
- It read 8,510 of the 25,392 characters that Unihan gives a Cantonese reading in Unicode's first plane. The others were skipped without a sound: among them 嘅, 咗, 嚟, 冇, 喺, 哋, 啲, 嘢, 乜 and 嗰, some of the commonest of written Cantonese, and simplified characters.
- 行 was the same in 銀行 and 行路: a character had one reading.
- Digits were read in English in the middle of a sentence: 205個人 began "two hundred five", and 31/12/2026 was "thirty one twelve twenty twenty six".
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
| The readings | [rime-cantonese](https://github.com/rime/rime-cantonese), by the Cantonese Computational Linguistics Infrastructure Development Workgroup (CC BY 4.0), its files of characters and words of August 2026 and its counts of words | the words, each with its reading, and each character's |
| | Unicode's Unihan database, `kCantonese` and `kSimplifiedVariant` | the characters rime-cantonese has no reading of, and the simplified forms |
| How speakers read them | the [Hong Kong Cantonese Corpus](https://github.com/fcbond/hkcancor): Luke, K. K. and Wong, M. L. Y. (2015). "The Hong Kong Cantonese Corpus: design and uses", Journal of Chinese Linguistics (CC BY 4.0) | conversations and radio of 1997 and 1998, some 230,000 words, each with its reading as it was said: which reading a character with several has, the particles, and the measurements below, on a third of its files that the tool does not learn from |
| A word's lengths | Chow, I. (2008). "Quantitative analysis of preboundary lengthening in Cantonese", Speech Prosody 2008 | how much longer a word's last syllable is than the same one inside a word: seven speakers |

| Numbers, dates, units, money, the signs' names | Unicode's [CLDR](https://cldr.unicode.org) for Cantonese (`yue`) and for the Chinese of Hong Kong (`zh_Hant_HK`): its spell-out rules, date pattern, parts of the day, unit, currency and character names; the Hong Kong Cantonese Corpus for what its speakers say (below) | the rules of `stan.rules` and the names of typed signs |
| Money and telephone numbers | [the Education University of Hong Kong's Cantonese lessons](https://www.eduhk.hk/cle/resources/cep/cantonese-survival-package/unit5.html); [CantoneseClass101's lesson on the Hong Kong dollar](https://www.cantoneseclass101.com/lesson/survival-phrases-20-hong-kong-currency) | a telephone number's eight digits said one by one; an amount's 蚊 and 毫 ($78.39 is 七十八蚊三毫九) |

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

A question's last syllable that ends in p, t or k is over before its rise is, since the rise goes on through the closure.

## The words

The engine reads the longest word that starts at each character, from 106,739 that the tool makes of rime-cantonese's 100,565: with the forms people write beside the list's (裡 and 裏, 俾 and 畀) and the simplified ones; without its phrases that end in a particle (返工啊), those of four characters or more that their parts already read alike, those of three that its counts do not have, and those that take the first part of the next word (你去邊 in 你去邊度), by the corpus's own words. Where the corpus's speakers agree on another reading of a word (six times or more, three quarters of them the same), it is theirs.

A character that no word takes has the reading the speakers give it most when it stands alone, or the one its neighbours give it (嗰邊 bin1, 邊度 bin1, 裏邊 bin6), and rime-cantonese's or Unihan's where the corpus does not have it. The corpus writes a few words as nobody does now (喇 for 啦, 來 for 嚟, 哩 for 呢), so for nineteen characters its readings are not used. 哩 there is 呢 where it means this, and its speakers say ni1 in 973 of 975: 呢 is ni1 before a measure word or a number (呢本書, 呢3個), and ne1, the particle, elsewhere.

Through the engine, on the corpus's files kept for it (55,285 syllables, without those nineteen characters):

| | Read as the speaker did |
|---|---|
| A character at a time, with Unihan's first reading, as after step 2 | 85.3% |
| The words | 98.7% |

95.8% of the words read end where one of the corpus's does.

The commonest of what is left: 到, whose two tones (dou3, to, and dou2, managed to) depend on the sentence; 成, seng4 or sing4; 上, soeng6 or soeng5; and speakers' own habits (啱 as ngaam1).

A word's syllables are joined, without the blank that words have between them, so that the engine's rules make those inside a word shorter. English's rules also weaken a word's first syllables and lengthen the vowels of a content word: with them a word's last syllable was 18% longer than those inside it, where Chow's speakers' is 9% longer, or 16% before a pause (1.5 and 2.7 hundredths of a sentence of six syllables). Cantonese's syllables therefore have a mark of their own, `)`, that no rule of UK English's writes, and `stpr.rules` gives them all one stress. Against the same syllables all said as words of one, a word's last is now 3% longer than those inside, and a word of one syllable 10%.

### A question's particle

呀 has two readings at a question's end: aa3 after a word that asks (你去邊度呀?), and aa4 when a statement is asked (你去呀?). 㗎 has gaa3 and gaa4 in the same way, 嘅 ge3 and ge2, 咋 zaa3 and zaa4. The word that asks can be any number of characters before, and the rules have no class for that, but one that goes back over a run of characters to the last: `stan.rules` puts two silent marks before a word that asks, the first of them no letter, where the run stops, and `sttp.rules` looks for them there. Besides the words of the last section it knows a verb or adjective asked with its opposite (去唔去, 貴唔貴), 有冇, 係咪, 未 and 定, and it tells 邊, 點 and 定 that ask from those in words (嗰邊, 三點, 一定).

On the corpus's 1,124 questions that end in 啊 (aa3) or 呀 (aa4), all written with 呀, 93.1% are read as their speakers said them; always aa3 would be right in 73.8%. Most of the others have no word that asks and could be either.

These marks change the particle only. A question like 你去唔去? without a particle still rises on its last syllable, as the yes-no questions of Chen and Mok's nineteen speakers do.

## Numbers, dates and signs

The rules for anomalies (`stan.rules`, made by `tools/cantonese_numbers.py`, on Mandarin's where the two agree) write numbers in characters, which are then read by words as any text is. Digits are Cantonese everywhere, beside English words too (Windows 11 is Windows 十一), but for English's own ordinals to 99 (21st; 121st is 第一百二十一). Some 28,000 rules, by the number of digits after each one:

| Written | Read |
|---------|------|
| 1,234,567 | 一百二十三萬四千五百六十七 |
| 2個, 12個; 200, 2萬; 2月, 第2座, 第20個 | 兩個, 十二個; 二百, 二萬; 二月, 第二座, 第二十個 |
| 3.14, 50%, 3/4, 2½, -5℃ | 三點一四, 百分之五十, 四分之三, 二又二分之一, 攝氏負五度 |
| 2026年12月24日, 24/12/2026, 2026-12-24 | 二零二六年十二月二十四日 |
| 10:30, 2:05, 7:30pm, 9am | 十點三十分, 兩點零五分, 夜晚七點三十分, 朝早九點 |
| $78.39, $0.50, $2,000 | 七十八蚊三毫九, 五毫子, 二千蚊 |
| HK$150, US$15.50, ¥3.5億 | 一百五十港元, 十五點五零美元, 三點五億元 |
| 2345 6789, 23456789, 電話:999 | digit by digit |
| 5km, 60km/h, 500 sq ft, 5G | 五公里, 每小時六十公里, 五百平方呎, 五G |
| 18-22℃, 2-3個, 5-3=2, 3:2 | 攝氏十八至二十二度, 兩至三個, 五減三等於二, 三比二 |

Where there was a choice:

- $ is 蚊, with 毫 for ten cents. The corpus's speakers say 蚊 70 times after a number and 元 never. HK$, US$ and the others have their names from CLDR, 港元 and 美元.
- 200 and 2,000 are 二百 and 二千, as the corpus's speakers say them (16 and 18 times, 兩百 and 兩千 never) and CLDR writes them. 兩 stands before a measure word or a unit.
- 25 is 二十五 and 10:30 is 十點三十分, as they are read aloud from a page. In conversation the corpus's speakers often shorten them (before another digit they say 廿 72 times and 二十 7 times; for the half hour, 點半 17 times and 三十分 never).
- A date written with lines or dots is day, month, year, Hong Kong's order in CLDR, unless it starts with the year. 12/25/2026, which can only be American, is read as three numbers.
- A range is 至. The corpus has 至 four times between numbers and 到 once.
- Zero inside a number is said wherever a place is skipped, 一億零一萬, as in Mandarin. CLDR's Cantonese rules leave it out after 億 when a 萬 follows, where its Chinese ones have it.

Numbers go up to sixteen digits. Longer ones are read digit by digit, as are eight digits without commas that start as Hong Kong's telephone numbers do, 2 to 9 (unless they end in four zeros or have a $), and eleven that start as the mainland's mobile numbers do. A typed digit or sign, which these rules do not see, is read by its name.

22,901 numbers of one to twelve digits, with commas and without, are read as they should be (19,784 of the 23,020 tried are written the same by CLDR's rules and by the ordinary one, the rest being the zero above; the other 119 were mobile numbers), and 178 dates, times, amounts and the rest as expected, alone and inside a sentence, with both voices and at both widths. So are 18,396 texts with a number after 第, 約, 有, 共 or # and before 個, 次, 頁, 樓, 人 or nothing. On 6,000 lines of random digits and signs no number was left unsaid.

The unit's letters after a number are read by name (5G, 128GB): the blank that the engine puts between the two scripts (below) is put again after the numbers are written out. Mandarin has the same change.

## Latin text

People write them without a space around them (我用Windows電腦). The rules look for a word's ends, so there they read Windows as "windoss" and without its stress. Now the engine puts a blank between a Chinese character and a Latin letter (`oo_rules_part_scripts`, `src/text/rules.c`), and they are read as they are alone. Mandarin has the same change.

Words in Latin letters are British English's, by its rules and voices as they are today: the whole of `languages/00044`, its phonemes and its first and second voices' sounds, whose timing tables John and Andy share. So Cantonese gets whatever is improved in UK English when the tool is run again.

The original's Chinese voices have no melody for them: the table of the pitch's moves by a word's stress (`TSTR`, `docs/formats.md`) is empty, and the distance between their low and high levels (`TPIT`) is shorter: 480 cents in a statement, at the voice's own intonation setting, where UK English's is 800. They now have UK English's table and distance, divided by what the voice's own intonation setting (80) multiplies them by. "Good morning, my name is John, and I live in a small house near the river." goes from 89 to 103 Hz in the original's, from 80 to 119 now, and from 80 to 120 in UK English, and a question rises at its end. Mandarin has the same change.

## What it does not do yet

- The longest word is not always the right one, and a character whose reading depends on the sentence has one (到, 成 and 上, above).
- A long sentence without a comma has no breaks.
- A number's meaning is not always in its form: 3-1 is 三至一 in a score too, and 12/25 is two numbers, whether a date or a fraction.
