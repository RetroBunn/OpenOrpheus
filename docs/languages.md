# The languages' source

Each language's rules are in `languages/NNNNN/` as text, which `tools/langsrc.py` builds into the language's rule file, `NNNNN.tts`, in the format of Orpheus 3.06's rule compiler. This is OpenOrpheus's only copy of the rules: they were written out from Orpheus 3.06's files, nothing of them lost, and are changed and built from here.

    python tools/langsrc.py build languages/00001 out/00001.tts
    python tools/langsrc.py check
    python tools/langsrc.py extract SOME.tts languages/NNNNN

`check` builds each language, writes what it built out as source again and compares that with the source, and builds that once more and compares the bytes: what the notation says survives both ways. It takes a few seconds; run it after changing a language or the tool.

The languages are improved here, in place: there is no mode that keeps a language's original rules once it is changed, as Meridian One improved its languages from version 2 and meant to improve Croatian in version 4. The engine stays the original's, its prosody included.

The build does this for OpenOrpheus.dll (the target `OpenOrpheusData`, which runs `langsrc.py install data languages <the DLL's folder>`): it copies `data/` (the voices and phoneme maps) beside the DLL and builds each language's rule file from `languages/`, whenever a file in either folder changes. So a rule changed here is in the engine after the next build. The engine itself is checked against the original through the hybrid, which runs on the original's files in `orig/`.

## The files

- `language.txt`: the language's name and number, the engine that reads it (3: the engine refuses a file with any other) and the language's own version, which the configuration program's Languages page shows. The 22 languages improved here are 4.00, the number Meridian One meant to give its next Croatian; Romanian, Malay, Lithuanian and Welsh, whose rules are the original's but for small corrections, keep its 3.02.
- `chars.txt`: the four character tables (`DFTX` for the text, `DFPH` for phonemes, `DFPR` for prosody, `DFGR` for grammar). Each line is a character, the character it is read as, and its class flags in hex, which the classes below test. A character that is not printable is written `U+XXXX`, and so is `#`. A `tail` line keeps bytes that follow a table. A character the table lacks is read as a space: so was the curly apostrophe in every language (don’t as "don T", l’homme as "L homme"), until U+2018 and U+2019 were given the straight one's line.
- Eight rule tables, one a file. The engine runs them in this order on each clause (`src/text/queue.c`):

| File | What it does |
|------|--------------|
| (the user's exceptions, `.exc`) | before everything else, on the text |
| `stgr.rules` | grammar: each word's grammatical class |
| `stbn.rules` | grammar: the phrases' boundaries between the word classes |
| `stac.rules` | grammar: the word classes the text stages take back |
| `stan.rules` | anomalies: numbers, abbreviations and symbols written out, while parameter 16 (Anomalies) is on |
| (the voice's `STVA`) | the voice's own text rules |
| `sttp.rules` | text to phonemes |
| `stsy.rules` | phonemes: the syllables |
| `stpp.rules` | phonemes: their final forms |
| `stpr.rules` | prosody: each word's stress |
| (the voice's `STVP`) | the voice's own phoneme rules |

The tables' names are the original's (`ST` and two letters: `AN` anomalies, `GR` grammar, `TP` text to phonemes, `SY` syllables, `PP`, `PR` prosody, `BN`, `AC`); what each does is read from the stages that run it.

## The rules

A rule is written in the letter-to-sound notation of Elovitz and others (1976), which the original's compiler took:

    left[target]right = "replacement"

When the target is found with the left context before it and the right context after it, the target is replaced by the replacement. For example, from US English's text to phonemes:

    {#}{:}[ING]{ } = "2n"
    { }[ABACK]{ } = "xBak"

The first says ING at the end of a word, after one or more vowels and any number of consonants, is read `2n`; the second says the whole word ABACK is `xBak`. The replacement is in the symbols of the next stage: here the phoneme codes of the language's `.phm` (`2` is `_I`, `n` is `_NG`, `x` is `_A`, `a` is `_AE`, `k` is `_KK`).

- A class is one character in braces, `{#}`. `{ }`, with a space, is the boundary of a word. A class's character is the original's: the engine stores it as 0xE700 plus the character.
- Any other character stands for itself, except these, which are written with a backslash: `\[`, `\]`, `\{`, `\}`, `\=`, `\\`, `\"`, `\#`. A space is `\s` outside the quotes. A character that is not printable is `\uXXXX`.
- Spaces outside the quotes are ignored, so `{ } [ABACK] { }` is the same rule.
- Lines that start with `#` are comments.

### Groups and order

The rules are in groups, each under its heading: `[A]` for the rules whose target starts with A, `[AB]` for those whose target starts with AB. A rule's target starts with its group's symbols. For each symbol of the text the engine first tries the group of that symbol and the next one, then the group of the symbol alone, each from its first rule to its last, and the first rule that matches is used; a symbol no rule takes is passed on unchanged. So the order of a group's rules matters, and a rule in a two-symbol group is tried before every rule of the one-symbol group. Which group a rule is in is part of the source, as the original's compiler had it. The two-symbol groups come first in a file.

A new group can be added anywhere in its file. A table's groups need not be in order: the compiler sorts the index and keeps the lists in the order of the file.

### Classes

Each class is a test the engine makes on the symbols, which depends on the table's stage (`src/text/ classes.c`). The test reads the class flags of the stage's character table (`chars.txt`). If the test fails, the class's strings are tried, those in the table's `class` lines:

    class {%} = ABILITIES ABILITY ABLE ABLY AL ATION EABLE ED EMENT EN ER ES E IER ING

A class matches if the text at that point is one of its strings (the first that matches, in order). In the left context the strings are matched backwards. A string with a space writes it `\s`. Two tables share their class definitions: `stgr.rules` uses those in `stan.rules`, and `stsy.rules` those in `stpp.rules`.

The engine's own tests, with what the flags mean in US English's tables (other languages set their flags in their own `chars.txt`):

Text (`stan.rules`, `sttp.rules` and the exceptions):

| Class | Matches |
|-------|---------|
| `{ }` | one blank (flag 0x200, space, or 0x001, other signs): a word's boundary |
| `{!}` | one consonant (0x04) |
| `{#}` | one or more vowels (0x40) |
| `{$}` | one digit, failing on 0 (0x100) |
| `{*}` | any number of digits, or none |
| `{+}` | one front vowel, E, I or Y (0x20) |
| `{.}` | one voiced consonant (0x08) |
| `{/}` | whether the next symbol is spelled, by its kind and parameter 2 (Spelling) |
| `{:}` | any number of consonants, or none |
| `{<}` | three digits |
| `{?}` | one digit |
| `{^}` | the digits of a run but its last, or none |
| `{~}` | the letters of a run but its last, or none (0x80) |
| any other | the letter the symbol came from is that letter, case ignored |

Grammar (`stgr.rules`, `stbn.rules`, `stac.rules`): `{ }` the end of a word (a space, a clause's end or the end of the text), `{#}` not the end of a word, `{:}` any number of symbols with flag 0x02.

Phonemes (`stsy.rules`, `stpp.rules`): `{ }` one or more pauses and phrase ends (0xC000), `{!}` one symbol with a flag of 0x780 and not 0x40, `{#}` one or more with 0x800 (vowels), `{$}` one or more with 0x850 (vowels and stress marks), `{.}` one with 0x400, `{:}` a run with 0x780 that stops at 0x40, `{<}` one with 0x780 and 0x20 but not 0x40, `{^}` one with 0x50, a digit `{1}` a stress mark of that digit, and any other the letter the symbol came from.

Prosody (`stpr.rules`): `{ }` one or more symbols without flags, `{#}` one symbol whose flags are 2, and any other the letter the symbol came from.

## The voices' settings

The voices are OpenOrpheus's files in `data/Language/NNNNN` (`.vcx`), and their defaults are changed there, in each file's header (its `VOHI` chunk, `docs/formats.md`), with `tools/vcx.py`, which keeps the header's checksum (`CSUM`) right, as the engine checks it:

    python tools/vcx.py show data/Language/00046/anders.vcx
    python tools/vcx.py set data/Language/00046/anders.vcx pitch 110

A voice's settings are also kept in the users' voice list (`UserVoices.vcn` in the settings folder), which the engine saves at each start. When a voice's defaults change, a voice whose saved settings are still the old defaults takes the new ones; one the user changed keeps its own (`oo_voice_list_build`, `docs/functions.md`).

What has been changed so far, each restoring Orpheus 2's value, which Meridian One changed for 3.06:

| Voice | Setting | Orpheus 2 | Orpheus 3.06 | OpenOrpheus |
|-------|---------|-----------|--------------|-------------|
| Anders (Swedish) | pitch | 110 Hz | 105 Hz | 110 Hz |
| Carol (UK English) | pitch | 210 Hz | 190 Hz | 210 Hz |

## Orpheus 2's second voices

Orpheus 2 had a second formant voice in each language (`synth2.vcx`: Synthetic Andy, Pierre, Isabel, Marija, Katka and the rest, `README.md`), which Orpheus 3 left out. OpenOrpheus has them back, made by `tools/v2voices.py` from Orpheus 2's files (which the repo does not carry) into `data/`:

    python tools/v2voices.py check orig_v2/Language
    python tools/v2voices.py make orig_v2/Language data/Language

In Orpheus 2 a language's two formant voices differ only in their header, their speaker data (`SPKR`, the formant targets of each unit), for Mandarin and Cantonese their glottal pulse (`PULS`) and for US English their pitch table (`TPIT`). Orpheus 3 changed the formant voices' format (`WANL`, `NANL`, `ANLY`, `UHDR`, `LCND`) and the languages' phoneme tables, which `SPKR`'s first list is indexed by: `(` and `)` in place of `{` and `}` in every language, and a few phonemes fewer in US English and Malay. So each second voice is its language's first formant voice as OpenOrpheus has it, with the chunks the second voice had of its own in Orpheus 2, its `SPKR` put in the order of the phoneme table now, each phoneme keeping its units. `check` makes Orpheus 2's first voices the same way: in 21 languages the result is the first voice of Orpheus 3, byte for byte, which is how Meridian One converted them; in the other four (US and UK English, Greek and Finnish) Meridian One also retuned the first voice's speaker data, and those second voices keep Orpheus 2's.

Each keeps its Orpheus 2 header (name, pitch, gender and the rest) but its id: `LLLL2000` (`LLLL` its language's number), where Orpheus 2 gave `LLLL0201` (and to Mandarin's and Cantonese's ids that named no language; the engine takes a voice's language from its id). The voice list is sorted by id after the languages' default voices, so with these every voice of 3.06 keeps its place, the number a program chooses it by (parameter 7), and each second voice comes last in its language (the user's choice).

One thing changes for programs that switch the language in the middle of a text without naming the voice: the engine keeps the voice's number and takes that voice of the new language, or its last one. A language's second voice is now there to be taken: US English's Brad (voice 1), switched to French, gets Pierre, where 3.06 gave Jean, French's only voice.

## Orpheus 1's other voices

Orpheus 1 had nine voices in each of its languages. The copy these come from (1.06, of 2000, with language files up to 2002) has eleven: US and UK English, Dutch, French, Spanish and Latin American Spanish, Italian, Swedish, Norwegian, German and Finnish. It names the voices in Greek, Croatian, Czech and Polish too, without those languages' files, so it may have had more. OpenOrpheus has the seven in those four as well (the user's choice), with the names given there (Greek's in Greek, the others' in English): what could not be checked is that those languages' speakers were these, but the second of the two voices differs from the first there as in the eleven. The other eleven languages, which Orpheus 1 did not have, have them too (the user's choice), named in each language's own forms of the English names where it has them, and else with names of the language that start as they do (`README.md`); Mandarin and Cantonese have the English ones, as their own voices do. There the pitch carries the tones, which the intonation setting scales, so the seven keep the language's own intonation: Mark's 25 would halve every tone. Their second voices have only the first of the two glottal pulses, so those of the seven with the second pulse take the first voice's pair. A voice there was a speaker of the language's file with settings of its own, and the nine share two speakers, the same two that Orpheus 2 made its two formant voices from, every record of them (`tools/v1voices.py check`). The other seven voices went with Orpheus 2. OpenOrpheus has them back, as they differ from the two in settings alone:

| Voice | Speaker | Pitch | Intonation | Voicing | Pulse |
|-------|---------|-------|------------|---------|-------|
| Mark | the first voice's | 70 Hz | 25 | 80 | first |
| Tom | the first voice's | 100 Hz | 50 | 70 | second |
| Phil | the second voice's | 87 Hz | 35 | 10 | first |
| Ben | the first voice's | 60 Hz | 84 | 30 | second |
| Jim | the second voice's | 150 Hz | 55 | 50 | second |
| Mike | the second voice's | 254 Hz | 32 | 60 | first |
| Simon | the first voice's | 210 Hz | 40 | 90 | second |

The settings are those of Orpheus 1's driver for Dolphin's screen readers, which is also where Dave's and Andy's are (they stay as OpenOrpheus has them, the user's choice), and the names are those of its prompts in each language (`README.md`), but for Swedish's Anders, which is Anton here, as Swedish has a natural voice Anders. Mike also stopped for 60 ms after each word, the only one that did, and it is a characteristic of his voice, so he does here too (the user's choice): his file has a chunk of OpenOrpheus's own, `WPAU` (`docs/formats.md`). The pause follows the speed, as those at punctuation do (21 ms at speed 400), and a program's own word pause (parameter 5) takes its place. Two of the settings have no place here: how long the glottal pulse lasts, which Orpheus 3 fixes at half a period, and each voice's own speed, phrase pause, volume and balance, which are the program's to set.

They are not files in `data/`: the build's data step (`tools/langsrc.py install`, and the NVDA add-on's) makes them with `tools/v1voices.py` from the language's two formant voices, so a change to those reaches all nine. Orpheus 1's sounds are not in them, only its settings: their sounds are the two voices' as OpenOrpheus has improved them. Their ids are `LLLL4001` to `LLLL4008` (the voice's number in Orpheus 1; 3 is Andy's), after every other voice, so those keep the numbers a program chooses them by. A program that changes the language in a text without naming the voice may now get one of them, as with the second voices above.

Orpheus 1's files have a third speaker in every language, and UK English a fourth, that no voice of it used and that have no name. They are left out, the user's choice.

## Orpheus 2's recordings of the natural voices

Orpheus 2 recorded its natural voices, Brad and Lucy (US English), Alan and Carol (UK English) and Anders (Swedish), at 22050 Hz. Orpheus 3 brought the same recordings down to 16000 Hz and cut them into units again, more smoothly. OpenOrpheus's natural voices keep Orpheus 3's units (their segments, lengths in time, rules, analysis and settings) with Orpheus 2's audio in them, made by `oo_v2audio` (`tools/v2audio/v2audio.c`, a build target) from each voice at 16000 Hz and its Orpheus 2 file:

    build\x86\Release\oo_v2audio.exe voice-at-16000.vcx orig_v2\Language\00001\Lucy.vcx out.vcx

It takes a voice at 16000 Hz only, so the voices were made from `data/` as it was before (git history), with Anders's and Carol's pitch already set. Both voices' recordings are decoded whole; each keeps its units in recording order, so the two differ by an offset that changes only where a segment was cut differently. Each segment is found in Orpheus 2's recording by cross-correlation (at 16000 Hz, through a low-pass filter), near the offset of the segment before it or near the segment Orpheus 2 has with the same phoneme in the same place. A hiss, which G.722 keeps poorly, correlates weakly even in the right place, and takes the offset of the segments on either side when they agree. Each unit's boundaries are moved to 22050 Hz and its audio encoded again with G.722, with the 34 samples before it. A segment found nowhere keeps its own audio, brought up to 22050 Hz:

| Voice | Segments placed in Orpheus 2's recording | Kept at 16000 Hz |
|-------|-----------------------------------------|------------------|
| Brad | 18,471 | 155 |
| Lucy | 19,502 | 48 |
| Alan | 19,627 | 189 |
| Carol | 17,338 | 178 |
| Anders | 19,559 | 38 |

Each unit's length and start (`ANLY` +0x22 and +0x20), each segment's first sample (`FSPC` +0x30) and the rate (`VOHI` +0x10C) follow, and the checksum. The voices speak as long as before, give or take a pitch period, and the engine, which reads a voice's rate from its header, needs no change: at the default output rate (22050 Hz) it now copies their units unchanged, where it brought 3.06's up by 11/8. Each file grows by about 2.7 MB (to 16.6 to 18.8 MB), 13.7 MB in all. The x86 and x64 builds of the tool make the same files, byte for byte.

## The compact voices

Meridian One meant to bring a new kind of voice in Orpheus 4.01, which never came out. Its newsletter: "These new voices retain the speaker identity and naturalness of the concatenative voices like Brad, but offer the potential for better intelligibility at higher talking rates. The voices use the methods of the 'formant' analysis and synthesis used for synthetic voices, but unlike those synthetic voices, the analysis is applied separately to each fragment of speech making up a voice database. This allows the special manipulations of the voice that give intelligibility at fast-talking to be applied, but retains most of the speaker's natural characteristics." On the Orpheus Users list they were called compact voices (not Meridian One's name). OpenOrpheus has one for each natural voice: Brad Compact, Lucy Compact, Alan Compact, Carol Compact and Anders Compact, each last in its language (ids `LLLL3000` and `LLLL3001`, as the natural voices' `LLLL1000` and `LLLL1001`), so no voice moves.

3.06 left two unfinished ways towards them, kept as they are for the exact mode: synthesis from analysis (block modes 5 to 7), which drives the formant synthesiser from each unit's `ANLY` record, and the parametric encodings 3 and 4 (modes 2 to 4). Neither will do: fitted to each unit's recording, the formant synthesiser's eight bands still miss its spectrum by over 6 dB on average (Orpheus 2's analysis of the 22050 Hz recordings, 7.5 dB; 3.06's own, of the 16000 Hz ones, has nothing in the top three bands), which sounds warbling and underwater; and the parametric path's decoder smears each frame over seven, takes a wrong unit's length and plays three blocks late.

So a compact voice is a statistical parametric voice: hidden Markov models of its natural voice's sounds, as HTS-style synthesis makes them, not its recordings (OpenOrpheus first made them as each unit's linear-prediction frame, 7 to 10 MB a voice; the user chose models, which Meridian One's wording suggests). Its one method is speech units, its own synthesis (its header's flags keep 0x10 and drop synthesis from analysis and by rule, 0x20 and 0x40, which the natural voice has), so the configuration program's Edit Voice offers no other (the user's choice); and the engine plays a compact voice by its own synthesis whatever method a voice list gives it (`oo_synth_set_voice`), as a list saved before may ask for another. `tools/hmm/voice.py` makes each one from its natural voice in `data/`, and the files are kept there (`data/Language/NNNNN/<voice>Compact.vcx`: the training needs numpy, scipy, pyworld and pysptk, which the build does not):

- the recordings in file order (`oo_extract`), and every 5 ms their spectral envelope as a 35-coefficient mel-cepstrum (WORLD's CheapTrick, SPTK's `sp2mc`, warping 0.455) and its aperiodicity in five bands (WORLD's D4C), at the pitch the voiced units themselves give (a voiced unit, `ANLY` word 12 above 1, is one period);
- the labels from the voice's own segments, which are half-phonemes in recorded order (two to a phoneme, a space between words; Brad's begin with the alphabet), so no aligner is needed;
- three states to a half-phoneme, each a Gaussian over the mel-cepstrum with its deltas and accelerations and one over the aperiodicity and voicing with theirs, tied by decision trees that split first by the phoneme and its half, so that every phoneme has its own states however rare it is (Brad's 16 segments of the diphthong in "voice" were tied to the vowels around them, and it came out as their average), then by the MDL criterion over its two neighbours each side, their class flags (`chars.txt`'s `DFPH`) and the word boundaries, the states found again by Viterbi alignment, three passes; a tree of each state's frames, and one of each segment's loudest unit and where it falls (`ANLY` word 0), which give the positions their levels;
- the natural voice's timing (`tools/hmm/timing.py`), below.

With every phoneme's own states, words with the diphthong of "voice" ("boy", "point") come as close to the natural voices' spectra as other words do, where they were up to a quarter further off.

The models are in `PCMW` (recording encoding 7, `src/synth/hmm.h`), and the voice's `LUNT`, `LCND`, `UHDR`, `FSPC` and `ANLY` are a formant voice's, one blank segment and one unit: a compact voice has no unit database, so it is about half a megabyte where its natural voice is 17 to 19 MB. Its positions go by time, as a formant voice's do.

A natural voice does not speak a phoneme for its duration by rule: its unit search chooses a recording, and the position ends when the recording's units do, or the rule's share of the time, so its timing follows its recordings (Brad speaks 20 sentences in 67.6 s that the rule times at 54.6 s; position by position, about the recording's duration to the power 0.4 times the rule's to 0.3, and still a third off). A compact voice learns it from its natural voice's own speech: `timing.py collect` has the natural voice speak sentences from public-domain books, clause by clause at speeds from 70 to 500, through the harness (`TTSGetUnits` leaves each position's share of the rule's time, `ratio_num`, which does not change with the speed, and the time it was spoken, `ratio_den`); a tree gives each half of a phoneme its time over the phoneme's duration by rule at its speed, from the models' questions and the word's stress, that duration and the speed (each leaf the log of its halves' mean ratio, so the times add up to the natural voice's). For Brad, on clauses it was not trained on, each half comes within a factor of 1.17 of his and the totals within 0.2% at every speed (Anders, from fewer clauses of Swedish, within 1.21). The voices learn at the speeds 70, 100, 150, 200, 250, 350 and 500. The English voices learn from 2000 sentences of Pride and Prejudice, Alice's Adventures in Wonderland, The Adventures of Sherlock Holmes, The Adventures of Tom Sawyer and A Tale of Two Cities (`tools/hmm/sentences.txt`), Anders from Hemsöborna and Röda rummet (Strindberg), Förvillelser (Söderberg) and Bannlyst (Lagerlöf) (`tools/hmm/sentences_sv.txt`), all from Project Gutenberg.

Block mode 9 speaks them (`src/synth/compact.c`, `src/synth/hmm.c`, `src/synth/hmmvoc.c`), in integers only, so that both widths and every compiler give the same samples (`tests/unit/x87_vectors.c`):

- as an utterance starts, each half's position takes the time the timing tree gives it (ending half a period, at its target pitch, early: a position going by time ends with the first period past its time, where the natural voice's times have that in them), its states share its frames (5 ms each) by their duration models, the tracks come from the states' Gaussians by maximum-likelihood parameter generation over each run of positions between pauses, and each position's level from its level model, which the engine ramps between as for a natural voice;
- faster than normal, a half's frames are its time at the normal speed's, gone through in its own: made over its fewer frames, the tracks (whose deltas are the normal speed's) could not reach each sound's targets, and it mumbled (Brad at speed 250 kept 82% of his spectral contrast at the normal speed; now 99%);
- each run's mel-cepstral tracks (but c0) are widened about their mean half way towards the natural voice's spread over 1.5 s, at most 1.5 times (the user's choice of three): the models' tracks come smoother than speech (Brad's had 0.45 of his natural voice's contrast; now 0.66);
- each block is one pitch period at the engine's pitch (`oo_pitch_at`, as a formant voice takes it) and level: its frame's minimum-phase response, as WORLD's synthesis makes it (the mel-cepstrum warped back, one-sided, through a 512-point FFT and its exponential), to the period's pulse and noise, mixed by the aperiodicity, overlap-added with the periods before; the response is scaled as each period starts, so the earlier periods' ringing goes on at its own level.

The scale is a share, in dB, of what a natural voice does to a recorded period (the level over its peak within the period, at most 2.5 times), and a gain of the voice's own. A response's peak is lower for its energy than speech's where it holds more noise, so the whole of the natural voices' scaling turned the breathy voices' noise up (Lucy's voiced sounds came out 9 to 10 dB brighter above 4 kHz than her natural voice's), and none of it left the others 3 to 6 dB darker. `tools/hmm/voices.py calibrate` measures each voice against its natural voice through the engine, over eight sentences the timing does not take, for the share at which its voiced sounds' 4 to 11 kHz match the natural voice's (against 1 to 2 kHz) and the gain at which it is as loud; Anders's recordings are quieter than the levels his voice gives them. `voices.py` holds each voice's settings and makes it (`make`, and `collect` for its timing):

| Voice | Share | Gain |
|-------|-------|------|
| Brad | 0.64 | +0.7 dB |
| Lucy | 0 | +0.6 dB |
| Alan | 0.47 | +0.7 dB |
| Carol | 0.11 | +1.2 dB |
| Anders | 0 | +5.6 dB |

The prosody is the engine's: in Brad's six test sentences the compact voice's pitch is within a semitone of the natural voice's in 98% of the positions, its levels correlate 0.89 with his and its phonemes' times 0.96.

| Voice | Natural | Compact |
|-------|---------|---------|
| Brad | 16.6 MB | 0.54 MB |
| Lucy | 18.7 MB | 0.38 MB |
| Alan | 17.3 MB | 0.41 MB |
| Carol | 18.8 MB | 0.36 MB |
| Anders | 16.9 MB | 0.53 MB |

Over the three test sentences each English voice spoke, the compact voices' phonemes take the natural voices' times (the median half's ratio 1.00; correlation 0.94 to 0.97) and their sentences come within 4% of the natural voices' lengths. The 32-bit and 64-bit engines speak them identically.

## Croatian

Croatian (`00038`) was said by a native speaker to sound like an English speaker reading Croatian. Its formant voices, Stjepan and Marija, are its own: every phoneme but one has its own targets, its five vowels are single targets, not glides, and its h is a strong velar noise. But its rule file came from the English one, phoneme set and many English words included, and chose English sounds for Croatian in five places; and the voices kept English's aspiration, and two of their vowels sat where American English has them. All of it is now changed:

| | Was | Now |
|-|-----|-----|
| o (kako, dobro, bio, šesto) | `Q`, an open o, at a word's end and in the hundreds and the symbols read out, as English reduces | `o` everywhere; the English words keep `Q` |
| dž (džep), đ in anđeo | `Gz`, g and ž | `j`, the "j" of "judge" |
| the syllabic r (prst, vrt, trg, krv, Hrvatske) | `RR` in some words, `R` in most: no vowel, so no stress | `@`, the r as a syllable of its own |
| ije inside a word (lijepo, snijeg, vrijeme) | `iYe`, two syllables stressed on the i | `Yee`, je with a long e |
| h (hvala) | already Croatian's | unchanged |
| p, t, k | aspirated: after the burst, 20 to 30 ms of breath (a third unit) | unaspirated, as Croatian's are |
| the vowels (F1/F2 in Hz) | Stjepan a 700/1050 (as American "ah"), u 300/1000 (as American "oo"), o 500/750, e 500/1950, i 275/2450; Marija a 750/1200, u 325/1100, o 550/850, e 550/2200, i 300/2800 | Croatian's measured places: Stjepan a 720/1300, u 330/780, o 480/890, e 470/1890, i 290/2240; Marija a 850/1500, u 380/880, o 560/1000, e 540/2250, i 340/2700 |

The voices were changed with `tools/phonemes.py`: `units 00038 P 2` (and T and K) keeps a stop's closure and burst; `formants 00038 Synth.vcx a 720 1300` and so on set a vowel's targets (the record of `i` is also English's `E`, `u`'s also `U`, `o`'s also the start of `q`). Not being a native speaker's work, the vowels' places are the textbook's; a Croatian ear may tune them further.

`@` is a phoneme of Croatian's own, added with `tools/phonemes.py add 00038 @ 0820 R`: in the phoneme table as a vowel (flag 0x0820), so a syllable holds it and takes the stress, and in both voices with the r's own sound (a tap, a vowel of 10 ms, a tap), so it is the r rolled and as long as a vowel. The text rules write it for the doubled r and for an r between consonants or before one at a word's start; the phoneme rules (`stpp.rules`) also turn an r between consonants into it, where a letter pair's rule took the r first (trg, smrt), but not an r before j (vrijeme). Adding it changed nothing else in the voices: before their vowels and stops were changed, a sentence none of the rules touched came out the same, sample for sample.

ije inside a word is the long reflex of jat in most Croatian words, said as one syllable; at a word's end (nije, pije, Marije, prije) it is usually i and je, and so it stays, and so does it in the verb forms pijem, bijem, šijem, krijem, brijem and grijem (with -mo, -š and -te). A word outside these, where ije is i and je inside a word, would want an entry of its own.

## Spanish

Castilian (`00034`) and Latin American Spanish (`00052`) stressed a word on its first syllable unless its grammar class (from `stgr.rules`, which lists only function words) said otherwise, with a second stress two syllables on: ciudad as CIU-dad, trabaja as TRA-ba-ja, canción as CAN-ción. A written accent was read as its plain vowel. Their syllables were wrong in places too, and the two differed in their phonemes and syllables where the two Spanishes do not. All of it is now changed, in both:

| | Was | Now |
|-|-----|-----|
| the stress | the first syllable, a second stress two on; written accents not read | the written accent; without one, the syllable before the last after a final vowel, n or s, the last otherwise; -mente keeps its word's stress and men's |
| unstressed words | me, te, se, le, les, lo, nos, os, mi, mis, tu, tus, su, sus, que, y, o, u, e, ni, si stressed; pero, porque, para and the like stressed on their first syllable | unstressed, as Spanish says them (the articles and the short prepositions already were) |
| ue, ua, uo, güe, güi, eu | two syllables (bu-e-no, a-gu-a, pin-gu-i-no) | one (bue-no, a-gua, pin-güi-no, Eu-ro-pa) |
| í, ú next to a vowel | í a glide: día one syllable | a vowel of its own (dí-a, pa-ís) |
| a consonant before a glide, r or l | for all but the stops, the end of the syllable before (a-bu-e-la, com-yo; with Castilian's b and d below, liv-ro, pad-re) | the start of its syllable (a-bue-la, co-mió, li-bro, pa-dre) |
| the trill and the jota inside a word | no syllable mark before them, as they have no flags (gue-rra as one syllable) | their syllables marked |
| numbers | nueve, quince, cincuenta, quinientos with a vowel for a glide or a glide for a vowel | as said |
| Castilian's b, d, v | b and d stops everywhere, v soft after a pause | the stop after a pause, m or n (d also after l), the softer sound elsewhere, as Latin American Spanish had it |
| the jota (trabajar, mujer, gente) | voiced in all four voices (voicing 40, Andrés's Latin American 33), as English's h between vowels | voiceless, as Spanish's is: voicing 0, its noise as it was (`tools/phonemes.py track 00034 H 12 0`, and 00052) |
| the vowels (David's F1/F2 in Hz) | a 750/1500, e 500/1950, i 325/2200, o 500/750 (near American "aw"), u 300/700; the diphthongs' a and e starts 700/1050 and 575/1900 | the places research measures, between careful and connected speech (Quilis and Esgueva 1983; Chládková, Escudero and Boersma 2011, Madrid and Lima): a 660/1300, e 450/1910, i 295/2260, o 480/945, u 330/735, the diphthongs' starts as a and e, their glides 280/2300 and 330/750; Andrés's the same scaled by his own ratio to David (F1 x1.09 and F2 x1.14 in Castilian, x1.12 and x1.18 in Latin American) |
| r, tap and trill | a sonorant with the strength of an l and US English's low third formant (F2 1150, F3 1600): an approximant, the English r's kind of sound; the single r three units (contact, vowel, contact), the trill an 80 ms stretch of it and more, heard as an English r repeated when slowed | taps, as Spanish's are: the contact a short voiced alveolar closure (a copy of the voice's own d closure: F1 200, F2 1800, F3 2700, only a voice bar), 20 ms; the single r a 10 ms opening, one contact and a 15 ms opening (the short vocoid a Spanish tap has after a consonant and before a consonant or a pause, without which trabaja's, Roberto's and comer's r were lost), the trill (rhR, RhR) three contacts with 20 ms openings between (h is now opening, contact, opening) |
| Latin American Spanish's ll, ñ | l and n with the vowel i after them: a syllable too many (ca-ba-lli-o, ma-ñi-a-na); tres, seis, siete, cuarenta and millón the same | ll as y (yeísmo), ñ as Castilian's |
| Latin American Spanish's names of letters | v "ebe" and w "doble ebe", which are no names of theirs; read one character at a time, ñ only its sound, y "i" like the letter i, and á, é, í, ó, ú and ü like the plain vowels | uve, doble u, eñe, i griega, a acentuada and so on, u diéresis: a native speaker's choice among the names the RAE's Diccionario panhispánico de dudas gives for v (uve, ve corta, ve chica, ve baja) and w (doble u, doble ve, uve doble) |
| both Spanishes' ñ alone in a text, Castilian's ü by its name | only its sound; diéresis stressed on its second syllable | eñe; diéresis stressed on its first |

What still differs between them is what the two Spanishes differ in: seseo (c and z as s) and ll (as y in Latin American Spanish). Their voices' intonation differed too, and Castilian's two now have Latin American Spanish's tables, which a native speaker preferred of the two: `TPIT` (a statement's pitch range 300 cents, where Castilian had 400; a question's falls 300, for 400; before a comma or a line's end falls of 100 and 120, for 150 and 200, in a range of 300, for 250) and `TSTR` (a content word, stress mark `A`, is not stretched to its pitch contour, as Castilian's was). Andrés's timbre still differs between the two: he came from a voice of Orpheus 2's own for each.

How the stress is made, across four stages:

- `sttp.rules`: an accented vowel writes `+` before itself, and the function words above `-` before each of their vowels. Every other syllable is left for the syllable stage's `*`.
- `stsy.rules`: the syllable marks, `+`, `-` or `*`, at each syllable's start, as before; `-` now moves there inside a word as `+` did.
- `stpp.rules`: a word without a written accent has its default stress marked `)` on the syllable before the last when its last syllable ends in a vowel, n or s (class `{%}`), and on the last otherwise, a final `-y` diphthong included (class `{&}`: hoy, estoy, Uruguay). The trill and the jota have no class flags, so their onsets are a class of their own (`{~}`). Latin American Spanish's final z sounds as s; its text rule leaves a `)` after it, which says "a consonant ending" to these rules and which they then take away.
- `stpr.rules`: the prosody stage sees `)` as `3`. A `3` with a written accent's `1` before it in the word is unstressed, otherwise the stress (`A` after the content classes, as `1` was); the other syllables of a word that has its stress are unstressed. A word of one syllable is still stressed or not by its grammar class.

A word's stress is checked by its spelling: Spanish's rules for it are regular, so a script counts the syllable nuclei (diphthongs and hiatus by the spelling) and finds the stressed one, and both languages put it there in 220 of 221 test words (the one left, cuando, is unstressed on purpose).

## Italian

Italian (`00039`) was said not to have the rhythm or the pronunciation of Italian, and checking it bore that out. Of the words in running text, 22% were stressed on the wrong syllable and one in six had a syllable too many or too few; double consonants were as short as single ones, or lost; and the stressed vowel of each phrase's main word was stretched to 300% of its length, where every other language has 140%. Its rules and both its voices are now made again:

| | Was | Now |
|-|-----|-----|
| the stress | guessed from the number of syllables, with some 900 words listed: CIT-tà, undici as un-DI-ci, ventitré as ven-TI-tre; solo, era, mio, sei with none | the written accent; else the syllable before the last; else as the ending or the word says (below) |
| unstressed words | che, e, si, mi, ti, ma and the like stressed | unstressed, with the articles and the short prepositions |
| ng before e and i (buongiorno, mangiare, angelo) | the n of "sing", and the g lost: buon-iorno, man-ia | n and the g of "gente" |
| gli (figlio, gli) | a hard g, an l and a y | a sound of its own, the palatal l |
| gn (ogni, gnomo) | n and y | a sound of its own, the palatal n |
| z | always ts | ts or dz, as each word has it (zero, mezzo, organizzare: dz) |
| double consonants | dd, gg, ss lost (fredo); cc, ll, mm, nn two consonants in a row, cc with two bursts; pp, tt, bb a third longer than single ones, whose t had a pause before it | each a long consonant of its own, about twice the single one, which ends the syllable of a stressed vowel and shortens it |
| ie, uo, ia, io (dieci, buono, Bianchi) | often two syllables: di-i-ci, bu-o-no | one |
| e and o | one e and one o: è like é, ò like ó | open or closed: -mento, -ezza, -etto, -one, -ore, -oso closed, -enza, -ello, -endo, -oria, -otto open, and so on, with the words that differ |
| the vowels (Davide's F1/F2 in Hz) | a 700/1500, e 425/1950, i 325/2250, o 475/1150, u 350/1100, the last two near American English's | the averages measured for men by Cosi, Ferrero and Vagges (1995): i 291/2251, é 394/2082, è 540/1950, a 742/1420, ò 552/949, ó 447/856, u 325/789; Andrea's the same scaled by his own ratio to Davide (F1 x1.08, F2 x1.14) |
| p, t, k | a breath after each, as in English | none, as Italian has |
| r | a sonorant with the third formant of an English r | taps, as Spanish's: one for r, two at a word's start and after n, l and s, four for rr |
| l | F2 1250, a dark l | F2 1550, a clear one |
| k and g before o and u | the closure and burst of those before i | their own, low |
| numbers | 11 to 16 and those in -tré stressed wrong; dieci as di-i-ci; diciotto, ventisette and others with a t or s too few | right, duecento and duemila as one word each; 3,14 says virgola |
| the stressed vowel of a phrase's main word | stretched to 300% (`TDUR`), and words up to 2 or 2.8 times to fit their pitch (`TSTR`) | 140% and not stretched, as in the other languages: the tables are Latin American Spanish's (`TPIT` already was) |
| computer, file, password and some 130 other foreign words | read as Italian | as Italians say them |

The lengths come from what was measured for Italian by Esposito and Di Benedetto (1999) and Di Benedetto and De Nardis (2020), in words said alone: a single p, t or k is closed 91 ms and a double one 182; m and n last 91 and 212, l and r 61 and 174, f, s and v 135 and 233; and the vowel before a double consonant is a quarter to two fifths shorter. A stressed vowel is long in an open syllable before the last (casa, sera) and short elsewhere: before a double consonant or two consonants, in the last syllable, and in a word stressed earlier (D'Imperio and Rosenthall 1999). At the normal speed Davide's vowels are about 165, 125 and 85 ms (long, short and unstressed), and a syllable takes as long as before and as Spanish's, about 200 ms.

How the stress is made:

- `sttp.rules` writes `+` before the stressed vowel and leaves the others alone (`-` before each vowel of an unstressed word). A vowel's last rules stress it when one syllable follows (class `{%}`, the ways a word ends), or when one of the endings of class `{&}` does: -ico, -ido, -imo, -olo, -ulo, -ono, -ano, -ero, -ere and others, whose own vowel is unstressed. The rules before those are words and longer endings.
- A word is one rule, from its stressed vowel to the vowel before its ending, whatever the ending (`{@}`: any one vowel): `{ }T[AVO]L{@}{ } = "+aVo"` is tavolo and tavoli, `{ }AM[I]C{@}{ } = "+i"` amico and amica (with `CH{@}` beside it for amiche). `E` and `O` in the replacement are open, `e` and `o` closed. So a word said wrongly needs one rule, at the top of its vowel's group.
- `stsy.rules` places the syllables. A long consonant closes a stressed syllable (`+Faf-o`, fatto) and opens any other (`-a+fEN-To`, attento).
- `stpp.rules`: where two vowels have a `+`, the last one has the stress (an ending's rule gives way to the word's); a stressed vowel before one more syllable is the long one (`A` for `a`, `2` `3` `I` `4` `5` `U` for `e` `E` `i` `o` `O` `u`); k and g before a back vowel are their own (`q`, `9`, `g`).
- `stpr.rules` is Latin American Spanish's.

The phonemes' names for the exceptions editor are all new but mean what they did (`_TT` is still tt), with the new sounds added (`_GL`, `_DZ`, `_DDZ`, `_LL`, `_EL` and the like), so every word the editor suggests can be read back.

The rules were checked against the pronunciations in Wiktionary, for the words it has among the 50,000 commonest of film subtitles (20,100 words; neither list is kept here). Of the 3,538 among the 5,000 commonest, 5 have the stress elsewhere, and of all of them 0.8%, or 0.1% of running text, most of them foreign words; open and closed e and o agree in 99% of running text.

What it does not do: a consonant is not doubled after a word that asks for it (a casa as "accasa"), which central Italy says and the north does not; s between vowels is voiced (casa, rosa), as most say it now, but for compounds (ventisette, proseguire); and of two words written alike it takes the commoner (ancora is "still", principi is "princes").

## Greek

Greek (`00030`) ignored the accents its spelling writes: every word was stressed on its first syllable, so 51% of the words with an accent in running text had the stress in the wrong place. Its Greek rules are made again, and both its voices have Greek's sounds:

| | Was | Now |
|-|-----|-----|
| the stress | always the first syllable: KAL-imera | where the accent is written; without one (capitals, plain typing) as below |
| unstressed words | ο, η, το, και, να, μου stressed like any other, and ή ("or") read as the letter's name | unstressed |
| i before a vowel (παιδιά, γιατί, μια) | always a syllable: pe-di-a | no syllable where Greek has none: pe-dya; a syllable in κύριος, διάλογος, μακριά and the like |
| γ | a hard g but before e and i: gala | the soft g of γάλα |
| γγ, γκ (άγγελος) | the n of "sing" and no g, or g alone | n and g inside a word, g at its start |
| μπ, ντ inside a word | μπ as m and p | m and b, n and d |
| τζ | English's j | dz |
| κ, γκ, χ, λ and ν before e, i or a glide | as before a, so χέρι had the χ of χαρά | sounds of their own, further forward: και, χέρι, παλιά, εννιά |
| σ before a voiced consonant (κόσμος) | s | z |
| double consonants (Άννα) | two | one, as Greek says them |
| π, τ, κ | a breath after each, as in English | none |
| ρ | like an English r, and no syllable counted it | a tap |
| χ | partly voiced, most in the second voice | voiceless |
| the vowels (Dave's F1/F2 in Hz) | a 750/1500, e 575/1900, i 275/2450, o 600/900, u 300/1000 | near the averages measured for men by Fourakis, Botinis and Katsaiti (1999): a 740/1380, e 490/1780, i 330/2150, o 500/1010, u 350/900; the second voice's the same scaled (F1 x1.1, F2 x1.13) |
| a question | flat: `;`, Greek's question mark, was a semicolon | a question's intonation, but after two words in Latin letters, where it is still a semicolon |
| numbers | stressed on their first syllable | stressed right, with τρεις and τέσσερις χιλιάδες; 1.250 and 25.3.2026 read as numbers; 1ος, 2η, 21ος as ordinals |
| π.χ., κ.λπ., κτλ., δηλ., κ. | spelled | read out |
| σ' αγαπώ, γι' αυτό | the letter's name, or a syllable of its own | one with the next word, with either apostrophe |

English text in the Greek voice is read by rules of its own, UK English's made shorter, which are as they were: its phonemes, stress and sound are the same as before, but for the curly apostrophe (don’t), now read as the straight one.

How the stress is made:

- `sttp.rules` writes `+` before an accented vowel, and a word without an accent is marked by `stpp.rules` on the syllable before its last. Before that, two classes of endings move it: `{_}`, the endings with the stress on the vowel before them (-ση, -μα, -ουμε), written `)` there, and a list of those stressed on their last (-ικός, -ισμός). An accent written in the word always wins. Some 270 everyday words and a computer's (ΑΡΧΕΙΟ, ΕΠΙΛΟΓΕΣ) are listed as well.
- The i that is no syllable follows from the letters around it (class `{(}`, the endings after it), and from a list of words and stems where the spelling does not tell.
- `stsy.rules` has Greek's syllables before English's, told apart by Greek's own vowels (`1` to `5`); `stpr.rules` takes Latin American Spanish's rules for the syllables around the stress.

The new sounds have names for the exceptions editor that no English word begins with (`_KJ` the k of και, `_GG` the g of γάλα, `_HJ` the h of χέρι, `_NJ`, `_LJ`, `_TZ`, `_DZ`), so every word the editor suggests can be read back.

The rules were checked against the written accents of the 50,000 commonest words of film subtitles and the pronunciations in Wiktionary (neither list is kept here). Of the accented words 0.2% are now stressed elsewhere; of the 6,261 words Wiktionary has, 97.9% agree in every sound and syllable. With the accents taken off, 92% of running text is still stressed right.

What it does not do: n does not change a following word's first consonant (τον πατέρα as "tombatera"), which is common but not needed; and where Greeks differ (διαδοχή, άγιος) it takes one way.

## Dutch

Dutch (`00031`) read most words right, but stressed nearly every word on its first syllable (politie, misschien, universiteit, hallo), said double letters twice and put a silence of 40 ms between the two l's of willen, alles and hallo, gave short words a weak e (ken, best, Hendrick), kept b and d voiced at a word's end, and read its numbers as separate words with a full "en" ("een en twintig"). Its rules for letters, final forms and stress are made again, its numbers put right, and its voices' vowels, h and g moved:

| | Was | Now |
|-|-----|-----|
| the stress | the first syllable, or a prefix's | the first syllable after a weak prefix (be-, ge-, ver-, ont-, her-, te- in terug and the like); the stressed endings' (-teit, -ij, -eer and -eren, -ie after g, r, m, p, -iek, -ief, -aal, -eel, -eur, -air, -ist, -ent, -ant, -ect, -age, -ier, -ijn, -oon, -oor, -uur, -uut, -oot, -ool, -eet, -eem, -eau); the syllable before -tie, -lie, -nie, -sie, -cie and -isch; the stem in adjectives in -ig and -elijk from separable verbs (aanwezig, aantrekkelijk, onschuldig); a compound's first part (onder-, over-, achter-, binnen-, boven-, samen-, tegen- lead); some 150 words written whole (alleen, misschien, vandaag, alsjeblieft, meneer) and er, daar, hier and waar with a preposition (eruit, daarom) |
| the weak e | in endings and prefixes, but also in short words: ken, best, bel, Hendrick | in -e, -en, -er, -el, -em, -es, -ens, -end, -enis, -erd, -eld, -elijk, the -er- of native verbs (anderen, luisteren), and an open syllable after the first; not in a prefixed stem (bekend, verteld) |
| the vowels' length | short in many open syllables (water, reden, vergeten) | long before one consonant and a vowel, and before a consonant with l or r (probleem, adres), short before two |
| double letters | said twice (zeggen, nummer, sorry), and ll with a silence between | once |
| b, d and g at a word's end and before voiceless consonants | voiced (dood, altijd) | p, t and ch; z and v after a voiceless consonant s and f (dankzij, ontvangen) |
| the catch before a vowel | before a word's first vowel, and before l at a word's start and between vowels | before a word's first vowel only |
| s between vowels | s | z in words like president and positie, s after ei and the prefixes be-, ge-, te- |
| ng across a prefix, sh and th in compounds | ng (ongeveer), sj (wijsheid), t (luchthaven) | ng plus g, s plus h, t plus h |
| numbers | a word for each part, "en" with its full e, vijf as "vee-if"; "een honderd", "honderd en een" | one word below a thousand (eenentwintig, tweeëntwintig), honderd and duizend without een, 1100 to 1999 as elfhonderd to negentienhonderd |
| ordinals, dates, times | 1e as "een e", 25-12-2024 as three numbers, 12:30 as two | eerste, tweede, eenentwintigste; vijfentwintig december tweeduizend vierentwintig; twaalf uur dertig |
| prices, decimals, percentages | €15 as "vijftien", 1,5 and 1.000 read sign by sign, 10% as "tien" | vijftien euro, vijftien euro vijftig, een komma vijf, duizend, tien procent; the euro and the pound, which its character table lacked |
| the vowels (Jan's F1/F2 in Hz) | oe 400/1000, a 775/1100, o 600/850, e 625/1800, i 425/2000, u 475/1550, ee from 475/1950, oo from 525/1100, eu from 475/1600 | the averages of 50 Dutch men, Pols, Tromp and Plomp (1973), from the data Praat carries: oe 339/810, aa 795/1301, oo 487/911, a 679/1051, eu 443/1497, ie 294/2208, uu 305/1730, ee 407/2017, u 438/1498, e 583/1725, o 523/866, i 388/2003, the long ee, oo and eu with a little glide; Hendrick's at his own distance above Jan's, vowel by vowel |
| h | mostly voice (voicing 29, noise only in the low bands) | breath, as English's, with a little voice (10) |
| g | half voiced (56) | voiceless as ch, as in the Netherlands |

How the rules are made: a builder writes the letters' rules, general ones and then the words and parts the general ones cannot know, in each group's order; the numbers' are the original's with their words joined and put right, and the anomalies stage writes prices, percentages, decimal commas, thousands' points, dates, times and the minus out in words. The stress's final forms are German's (`00049`), with one change: of two parts marked +, the first leads, as a Dutch compound's first part does, where German's last one does. h and the catch count as consonants in the phonemes' table, as in German's, so that those rules see a marked part after them. A word's phonemes for its prefixes and parts are written out in the rules, never taken from a dictionary.

The rules were checked against the pronunciations Wiktionary has for the 50,000 commonest words of film subtitles (neither list is kept here):

| | Was | Now |
|-|-----|-----|
| wholly right, of the 20,000 commonest (8,901 in Wiktionary) | 59.4% | 72.5% |
| of the 50,000 (15,801 in Wiktionary) | 53.8% | 66% |
| of running text | 91.9% | 97.9% |

What is left is mostly names, English words, rare compounds whose second part has a stressed ending, and words Wiktionary itself spells two ways.

## Finnish

Finnish (`00358`) is written as it is said, and its rules for letters were right: of the 4,492 words Wiktionary has among the 20,000 commonest of film subtitles, 98.1% agree in every sound (99.6% of running text). What was wrong came after them:

| | Was | Now |
|-|-----|-----|
| long vowels and diphthongs | a syllable for each vowel: ki-i-tos, Su-o-mi, sa-u-na, with a lesser stress on the second half | one syllable (`stsy.rules`: a vowel after its twin, or after the first half of ai, ei, oi, ui, yi, äi, öi, au, eu, iu, ou, ey, iy, äy, öy, ie, uo or yö, starts none; a third vowel does, maa-il-ma) |
| the lesser stresses | every second syllable from the third, the last one too: mi-nu-A, o-li-SI | none on a word's last syllable (`stpr.rules`); in agreement with Wiktionary's marks for 84.9% of words, where 29% were |
| prices | €15 as "viisitoista", € 15,50 as "viisitoista pilkku viisi nolla"; the euro not in its character table | viisitoista euroa, viisitoista euroa viisikymmentä senttiä, yksi euro; dollaria, puntaa |
| percentages, the minus, thousands | 10% as "kymmenen", -5 as "viisi", 1.000 as "yksi nolla nolla nolla" | kymmenen prosenttia, miinus viisi, tuhat (1.000 and 1 000) |
| the vowels (Dave's F1/F2 in Hz) | u 450/900, y 275/2000, ö 425/1750, ä 750/1700 | u 320/530, y 310/1760, ö 470/1590, ä 725/1625: at the distances from i, in Bark, that Wiik (1965) and Iivonen and Laukkanen (1993) measured, as Kuronen and Kautonen give them; a, e, i and o were within them. Andy's at his own distance above Dave's |

No published table of Finnish men's average formants could be read here, so the four vowels are placed by the distances between Finnish vowels, which those studies find matter more to listeners than the frequencies themselves, from each voice's own i. One speaker's vowels measured at Aalto University agree (u 280/490, ä 651/1739).

## Polish

Polish (`00048`) was checked against Wiktionary's pronunciations of the 12,631 words it has among the 20,000 commonest of film subtitles. Running text was 80.5% right in every sound and stress, and 97.7% is now; words wholly right went from 64.8% to 98.8%, and words with their stress right from 76.5% to 99.6%. Most of what is left is English (weekend, show) and prefixes the spelling does not show (od-zyskać).

| | Was | Now |
|-|-----|-----|
| the soft consonants' glide | ś, ć, ź, dź and ń, and an i before a vowel, are followed by a short glide with j's targets (`y`), flagged as a vowel: each made a syllable of its own (dzień two syllables, dziewięć four), so the stress fell on the wrong one in a quarter of words | the glide is a consonant, flagged as j is (`chars.txt`), and joins the consonant before it in a syllable (`stsy.rules`); an i between a consonant and a vowel is the glide (pięć, więc); ń has it only at a word's end (mieszkańców) |
| ch and h | no class flags, so they made no syllable's edge (ob-cho-dzi read as obcho-dzi) | a consonant, as f and s are |
| voicing | rz and w voiced after p, t, k and ś (przez, trzy, świat, krwi); d, z and g devoiced before w (dwa as "twa", zwykle, gwiazda); nothing voiced before b, d, g and ż (jakby, także, prośba, liczba); final dz as cz (powiedz) | as Polish has them: sz and f after a voiceless consonant, the voiced consonant kept before w, k, t, s, ś, cz, ć and p voiced before a voiced one, dz as c before t, k and c and at a word's end, z before a final d or g voiceless (mózg) |
| nasal vowels | a final ę nasal; ę and ą before ci and dzi with an n | a final ę a plain e (się, proszę), as Polish says it; before ci and dzi as before ć and dź |
| au, eu, -ii | two syllables each (a-u-to, E-u-ro-pa, hi-sto-ri-i) | one: aw, ew (auto, Europa, restauracja), but after na-, za-, pra-, nie- and prze- (nauka, zaufanie) and in -eum and -eusz (muzeum, Mateusz); the first i of -ii the glide (historii) |
| the conditional's stress | on the syllable before the last, as every word's (chcia-ła-BYM, mo-gli-BYŚ-my) | where the verb has it without its -by, -bym, -byś, -byśmy or -byście (CHCIA-ła-bym, MO-gli-byś-my, po-WIE-dział-bym), and without the past's -śmy and -ście (BY-li-śmy, zro-BI-li-śmy); also żebyśmy, abyśmy, gdybyśmy, jakbyśmy. `sttp.rules` writes `+` before the stressed vowel, and `stpr.rules` leaves a word's other syllables unstressed, as Spanish's does |
| numbers and signs (`stan.rules`, which was empty) | 1,5 as "jeden, pięć", 1.000 and 1 000 000 digit by digit, 10% as "dziesięć", -5 as "pięć", 15 zł as "zet eł", € and £ not in the character table | jeden przecinek pięć, tysiąc, milion, dziesięć procent, minus pięć; money with the noun agreeing with the number, as Polish grammar has it: 1 złoty, 2 to 4 złote (but 12 to 14), 5 złotych, 2,50 zł as "dwa złote pięćdziesiąt groszy", the same for gr, PLN, $, € and £ with the sign before or after; tys., mln, mld, km, km/h, kg, cm, mm, m, min and godz. after a number, in the genitive singular after a fraction (1,5 km: kilometra); np., itd., itp., tzn., tj., m.in., inż., prof., ul., al., dr, nr and mgr. The number words have d in dwa, dwanaście, dwadzieścia and dwieście, sz in trzy, trzynaście and trzydzieści |
| the vowels (Dave's F1/F2 in Hz) | e 575/1900, y 400/2000 | e 575/1600, y 400/1600: Polish e and y share their F2, about 1600 Hz in men (Nowak 2006, table 6.1.1: e 1601 and 1620, y 1559 and about 1630 for its two men, in read and spontaneous speech); 1900 and 2000 are English values, an e too far front and a y near English's i of bit. Andy's in the same proportion (675/1895, 475/1920) |
| ą and ę | ending in n's own unit: są near "son" | ending in a nasal w, [ɔw̃] and [ɛw̃]: a unit of their own (`tools/phonemes.py glide`), ł's formants and timing with the nasal vowel's band levels and voicing |

Polish's other vowels stay as they were: Nowak's means are of connected speech, which draws every vowel toward the middle, and no table of Polish men's vowels in careful speech could be read here. The n that the rules write before k and g in ę and ą (ręka) is ń's phoneme, whose F2 is 2100 Hz; it is left so, and an n before k and g (bank) stays n.

## Hungarian

Hungarian's (`00036`) rules for letters had no context at all: each letter or digraph was one sound wherever it stood. Its stress on the first syllable was right, and so were its long stops: `stpp.rules` writes the first of a doubled b, d, g, k, p or t as a closure of its own (¦ § ¨ © ª «). Of the 10,942 words Wiktionary has among the 20,000 commonest of film subtitles, 87.0% were right in every sound and 98.8% are now; of running text 93.5% and now 99.8%.

| | Was | Now |
|-|-----|-----|
| j after t, d, n, l, gy, ty, ny and ly | as written: tudja, mondja, menj, teljesen with a j | one long sound with it, as Hungarian says it: tuggya, látytya, meny, tejjesen, eljön as ejjön; short after another consonant (mondja: monygya, tartja) |
| voicing | none (azt, biztos, fogsz, meghalt, életben as written) | a consonant takes the voicing of the one after it, which v and the sonorants do not change: aszt, bisztos, fokszt, mekhalt, életben with d |
| n before b, p, gy and ty | n | m before b and p (különben, azonban), ny before gy and ty (hangya, ponty) |
| long sounds | annyi, mennyi, hattyú, eggyel half long; t and d before s, sz, c and cs (tetszik, segíts, utcán, maradsz) two sounds | a doubled digraph one long sound; t and d before them a closure and the affricate, one long cc or cs; z and sz before -ság and -ség a long s (igazság, egészség); a doubled consonant short before another (állt, jobbra, otthon); ll before j a long j (állj), l before r a long r (balra) |
| egy | its gy short everywhere | long in egy, egyik, egyet, egyetlen, együtt, egyes, egyáltalán, egyértelmű, mindegy, mintegy and the numbers ending in it (tizenegy), as Wiktionary has them; short in egyetem, egyedül, egyébként, megy and hegy. A long gy or ty has a closure before it, as a long d or t (`stpp.rules`) |
| the word s (and) | spelled, "es" | said |
| numbers | each digit's part a word of its own, each stressed: huszon egy, száz egy, négyszázötven ezer, tizenkettő ezer | one word within each group of three digits, ezer, millió and milliárd with the number before them, and a word's break after them, as Hungarian writes kétezer-huszonhárom; két before a word (két forint, huszonkét euró), but before és, vagy, meg, is and the articles; a number's ending after a hyphen joined to it (2023-ban, 10-kor) |
| signs (`stan.rules`, which held one rule) | 1,5 as "egy, öt", 10% as "tíz", -5 as "öt", 15 Ft spelled, $5 and 5 € without their sign, 1.000 and 1 500 digit by digit | egy egész öt tized (század, ezred), tíz százalék, mínusz öt, tizenöt forint (Ft, Ft., HUF), öt dollár, öt euró, két euró ötven cent, font; ezer, ezerötszáz; km, km/h, kg, cm, mm, m and db after a number; pl., stb., kb., ill., ún. and dr. The euro and the pound are in the character table |

The vowels are left as they were: Hungarian's short i, ü and u are near-close, [ɪ ʏ ʊ], slightly lower and more central than their long pairs, its e near-open and its a [ɒ] (Wikipedia's "Hungarian phonology"), which the voices have; no table of Hungarian men's formants could be read here. An ordinal's point (a 3. fejezet, harmadik) is read as a number: a point and a space end what the rules see, so it cannot be told from a sentence's end.

## Danish

Danish's (`00045`) rules gave most letters one sound, with a long vowel only in an open first syllable and a few words of their own, and it had no rules for numbers: every number was read digit by digit (22 "to to", 2023 "to nul to tre"). Wiktionary has pronunciations for 3,927 of the 20,000 commonest words of film subtitles, narrow and phonemic ones mixed, so they are compared in broad classes (b and p, d and t, g and k as one; Danish tells them apart by aspiration, which the two kinds of transcription write differently). 46.0% of words and 57.7% of running text were right in them; 62.6% and 94.2% are now. Most of what is left is Danish's irregular words (sagde, blev, selvfølgelig) and loans stressed on a later syllable (billetten).

| | Was | Now |
|-|-----|-----|
| r after a vowel | the consonant r; -er as long å | none after a, å and o, which it colours (har, var, når, hvor); after the others the vocalic r [ɐ], a phoneme the voices had (550/1400 Hz) that no rule wrote (her, der, før, mor, stor); -er, -re and -rer the same (kommer, være, kører) |
| e | a schwa at a word's end and before its last consonant, in words of one syllable too (se, men, med, en, ser) | a schwa after another vowel of its word (kommende, huset, tage); in a first syllable long at its end (se), [e] before a final d (ved, ned), [ɛ] before other consonants and after r (men, hvem, dette, gerne, tre) |
| o, i, u | as written | o in a closed syllable [ɔ] (om, som, kom, godt, komme), long before d (god, mod), [ɔw] in -og (tog), [oɐ] in -or, -ort, -ord (stor, stort, ord); i [e] before ng, nk, kk, a final k, nd, gt, pp, mm, nn, lt, lk and st (ikke, ting, fik, finde, rigtig), where the data has it, and not before ll, a final l or s (lille, vil, vis); u [ɔ] before nd and ng (under, ung), but hund |
| g | after e and i a diphthong everywhere | silent after i and u before e (lige, sige, bruge), after a before e (tage), a j after a final a (dag); egg no diphthong (begge) |
| the prefixes be-, ge-, for- | unstressed in every word beginning so (begge, gerne, bedre) | only before a consonant and a vowel (betale, begynde, fortælle, fordi, forstå) |
| words | | about forty of their own: og, også, af, at, en, et, dig, sig, noget, nogen, nogle, havde, sagde, til, hvis, lidt, hvor, hvordan, igen, morgen, måske, deres, gjorde, selv, ihjel, farvel and others; th is t; dd after a vowel the soft d |
| numbers (`sttp.rules`, made by the builder) | digit by digit | the units before the tens (enogtyve, femoghalvtreds), the tens counted in twenties (halvtreds, tres, halvfjerds, firs, halvfems), og after the hundreds and before the last group's tens (hundrede og fem, to tusind og treogtyve), tusind, million or millioner, milliard or milliarder; 1100 to 1999 by their hundreds (nitten hundrede og nioghalvfems, femten hundrede) |
| signs (`stan.rules`, which held one rule) | none | thousands' points and spaces, komma, procent, minus, times (12:30, tolv tredive), kr., DKK, €, $ and £ with øre or cent (to kroner og halvtreds øre), km, kg, cm, m and min. after a number; kl., ca., f.eks., dvs., osv., bl.a., mht., nr., pga., evt., inkl., hhv. and d. The euro and the pound are in the character table |

The voices are left as they are: their sounds are Danish's in what could be checked (the vocalic r above), and no measurements were found to set them by. An ordinal's point (den 3. maj, tredje) is read as a number, as in Hungarian.

## Swedish

Swedish's (`00046`) rules gave most letters their right sounds, but stressed nearly every word on its first syllable (polisen, musik, information), and many common verbs on their last (kommer, göra, vara, hade, skulle). The letter rules are kept, and the stress is marked in them. Wiktionary has pronunciations for 2,470 of the 20,000 commonest words of film subtitles, and marks the stress in 1,388 of those with more than one syllable. The rules were tuned on the same words:

| | Was | Now |
|-|-----|-----|
| the right sounds, of words | 85.5% | 89.7% |
| the right sounds, of running text | 95.5% | 99.2% |
| the right stress, of words | 73.2% | 95.5% |

| | Was | Now |
|-|-----|-----|
| stress | the first syllable, or a verb's last | the first syllable but after för- and be-; a loan's own (hotell, problem, familj), its stressed ending (-tion, -era, -itet, -ist, -ent, -ell, -ik, -eri, -ur, -ör and the like), or the vowel before -isk, -iker and -ium; igen, ihop, idag, tillbaka, tillsammans, tyvärr and others; a compound's first part leads (tågstation, skrivmaskin), as in Dutch |
| words | mig, dig and sig as written, de as "de", dem as "dem" | mej, dej, sej, dom; säga as säja, det without its t, ledsen without its d |
| -igt | with its g (viktigt) | without |
| rst (första, största, förstå) | the t of "tand" | the t of "fort", as after any r |
| b and g before t (snabbt, sagt) | voiced | p and k |
| numbers | a word for each part (tjugo ett), 1.000 and 10 000 digit by digit | one word up to 99, its units stressed (tjugoETT), etthundra, tvåhundra; thousands' points and spaces; 1100 to 1999 by their hundreds; a leading zero read |
| signs (`stan.rules`, which held one rule) | %, €, $, ° and the minus silent, kr spelled | procent, euro, dollar, pund, grader, minus; kr, kr., SEK and :- as krona or kronor, with öre; 3,14 with komma; 10:30; 2026-12-22 and 22/12 as den tjugoandra december; 3:e and 1:a; 1/2, 1/4 and 3/4 as fractions; units; kl., t.ex., bl.a., osv., dvs., m.m., nr and others. €, § and ° are in the character table |

l and h count as consonants in the phonemes' table, as in Dutch's, so that the syllables and the stress see them; the stress's final forms are Dutch's (`00031`).

The voices are left as they are. Tomas's long vowels are near the averages of Swedish men in Fant's Speech Sounds and Features (1973; the numbers from the R package phonTools): i 250/2186 Hz against 255/2190, o 275/620 against 290/595, a 650/950 against 600/925. Ö is the furthest, 450/1550 against 380/1730. No table of the short vowels was found. An ordinal's point is not read, but Swedish writes 22:a.

### The two word accents

Swedish has two melodies for a word: accent 1 (handen, the hand: low in the stressed syllable, then up) and accent 2 (timmen, the hour: high, down within the stressed syllable, and a second peak after it). The original gave a syllable its pitch from its stress alone, the same in both. The accents here are Stockholm's.

The rules choose the accent (`sttp.rules` and `stpp.rules`). A word stressed on a later syllable has accent 1 (polisen, betala); one stressed on its first has accent 2, compounds too, unless the letter rules put a `)` after it, which means accent 1. They do for -en, -et, -er and -el after one syllable (dagen, huset, kommer, fågel) but for lists of nouns in -e, adjectives and plurals (pojken, öppen, bilder), and for listed comparatives, weekdays, loans and names. In the phonemes that come out, a `)` before the syllable after the main stress is accent 2's second peak, and in a compound the last `(` has it.

Of the words of more than one syllable Wiktionary marks for accent among the 30,000 commonest of film subtitles, 785 of the 806 with accent 2 have it here, and all 27 with accent 1. (It marks few words for accent 1: most it leaves without one. The lists were tuned on the same words.) Words spelled alike cannot be told apart: anden is the spirit, tomten the gnome, both accent 2.

The curves are made by `src/synth/accents.c` from records in the voices' `TTON` (`docs/formats.md`), which `tools/swedish.py` writes, from measurements of read Swedish by Fant and Kruckenberg:

| | In a sentence | Its last word |
|-|---------------|---------------|
| accent 2's fall, semitones | 6.7 (the mean of ten words, five readers, two sentences: 2004, figure 4) | 9.5 (their "Anna", 9.8: 2004, figure 5) |
| its rise to the second peak | 3.2 (the same) | 5 (the same) |
| accent 1's rise | 2 (1994) | 4.5, to near accent 2's second peak (2002, figure 2) |

Words marked `1`, mostly the small ones, have 0.6 of a sentence word's movement: a choice, not a measurement. The curve goes from the start of the vowel to the end of the syllable's last voiced sound, and an utterance ends at its tune's pitch, as before.

## Norwegian

Norwegian (`00047`) had about a thousand lines of letter rules, no numbers above the simplest forms and one rule for signs, and stressed most loans on their first syllable (politiet, musikk, stasjonen). Its letter rules are made again from the National Library of Norway's pronunciation dictionary (the NST lexicon, 784,000 entries, public domain): the letters of each word were matched to its sounds, and for each letter a tree of the letters around it was learnt from all the words, common ones having more weight. A rule is one letter, the letters around it that decide, and its sound, with the stress and the accent on the vowel: `+` accent 1, `)` accent 2, `(` a lesser stress. In a group the commonest branches come first, and a branch of any size ends with its own default, so that the engine stops there; the order matters. New words can be added by hand at the top of a letter's group, after its `{/}` rules.

The 20,000 commonest words of film subtitles that the dictionary has, against it (the rules were learnt from them too):

| | Was | Now |
|-|-----|-----|
| the right sounds, of words | 31.0% | 99.8% |
| the right sounds, of running text | 69.6% | 100.0% |
| the right stress, of the 17,344 with more than one syllable | 69.6% | 99.9% |
| the right accent, of the same | not told apart | 99.8% |

Most of what is left is abbreviations, which are spelled. For words the rules have not seen, a twenty-fifth of the dictionary was kept out of a trial: of the 1,567 common ones among them, 81% had the right sounds, and 62% the right sounds, stress and accent. The first column's count is strict: a short vowel for a long one is a wrong word.

| | Was | Now |
|-|-----|-----|
| r before t, d and n (første, barn) | a tap and the consonant | the retroflex consonants, sounds of their own (`2`, `3`, `m`); rl as l, whose places were the same in the speakers measured |
| short o in bukk, hvor | the o of "topp" | a sound of its own, `C` |
| numbers | enogtyve, tyve; 10 000 as "ti null null null" | tjueen, tjue and the rest of the new way of counting, one word up to 99, "og" before the last two digits; thousands' points and spaces; after i, år, siden or a month 1999 as nittennittini |
| signs | %, ° and the minus silent, kr spelled | prosent, grader, minus; kr, NOK, € , $ and £ on either side, with øre; ,- as kroner; komma; 14:30 and 14.30; 22.12.2026, 22/12 and 2026-12-22 as tjueandre desember; fractions; units; kl., f.eks., bl.a., osv., dvs. and others. €, §, ° and − are in the character table |
| small words (jeg, han, kan, på and others) | most stressed | without stress |

An ordinal before a space (22. desember) is read as a number, as in Czech: the engine ends the clause there.

The vowels were measured in the ten men of group 12 (the Oslo area) in NB Tale, the National Library's speech database (module 1, read sentences, public domain), whose transcribers marked each sound's limits: Praat's formants in the middle of each stressed vowel, the median of each speaker and the mean of the speakers. Knut has these, to the nearest 5 Hz, and Andreas the same in proportion to his old ones:

| Vowel | Knut was | Now | | Vowel | Knut was | Now |
|-------|----------|-----|-|-------|----------|-----|
| long a | 650/950 | 600/1050 | | short a | 800/1250 | 580/1025 |
| long e | 625/2000 | 490/1740 | | short e | 625/2000 | 500/1655 |
| weak e | 550/1400 | 425/1555 | | long i | 250/2050 | 320/2075 |
| short i | 300/2050 | 345/2025 | | long o (bok) | 275/700 | 350/795 |
| short o (bukk) | 600/900 | 395/905 | | long u | 300/1500 | 330/1540 |
| short u | 300/1500 | 360/1535 | | long å | 550/900 | 450/935 |
| short å (topp) | 600/900 | 465/975 | | long y | 225/2000 | 300/2090 |
| short y | 250/1900 | 340/1970 | | long ø | 425/1750 | 445/1465 |
| short ø | 425/1750 | 465/1390 | | long æ | 650/1600 | 690/1400 |
| short æ | 750/1700 | 645/1400 | | ei | 650/1600 to 400/2200 | 635/1490 to 410/1930 |
| øy | 425/1750 to 400/2200 | 480/1560 to 360/1870 | | au | 425/1750 to 300/1000 | 635/1420 to 400/1525 |

The retroflex sounds are the plain ones with F3 (and F2 in t and d) lower, by about what the same men have.

### Its two word accents

Norwegian has two melodies too (bønder, farmers, accent 1; bønner, beans, accent 2), but not Swedish's. In the Oslo area's, accent 1 is low in the stressed syllable, accent 2 high and falling to that low, and in both the pitch stays low and rises on the word's last syllable. Compounds can have either. `src/synth/accents.c` has these places as a second list, chosen by record 0 of the voice's `TTON`, and a lesser stress in a word with accent 1 is marked 4 in the prosody (`stpr.rules`), as a `(` or a `)` after the stress means accent 2.

`tools/norwegian.py` writes the records, whose numbers are medians from all 20 speakers of the same group, as their transcribers marked the accents, in semitones from a line fitted to each sentence:

| | In a sentence | Its last word |
|-|---------------|---------------|
| accent 1's stressed syllable | 0.1 down to -2.0 | -0.1 down to -2.1 |
| accent 2's | 2.3 down to -1.4 | 1.9 down to -2.1 |
| between, accent 1 and accent 2 | -1.0 and -2.2 | -0.7 and -1.8 |
| the last syllable, accent 1 and accent 2 | up to 1.2 and 0.8 | to the tune's end |

## Czech

Czech's (`00042`) rules voiced p, t, k and s before r and l (Praha as "braha", tramvaj as "dramvaj"), spelled every word without a vowel (vlk, prst, zmrzl), and gave ď, ť and ň a glide that counted as a vowel, only where they are written so (děti, tělo and nic had none). Wiktionary has pronunciations for 9,041 of the 20,000 commonest words of film subtitles: 60.9% of them had the right sounds, 98.9% have now (75.7% and 96.7% of running text; most of that rest is v, s, z and k alone, whose names are read). Stress is not in that count, and the rules were tuned on the same words.

| | Was | Now |
|-|-----|-----|
| voicing | by the next letter's voice, the sonorants' too | a group takes its last obstruent's (kdo, prosba, léčba, vstup, leckdy), v and the sonorants voicing nothing, a word's end voiceless, or voiced before a word that starts so; ř voiceless beside a voiceless consonant and at the end (tři, lékař) |
| r and l without a vowel | the word spelled, or the consonant | a syllable of their own (vlk, prst, čtvrtek, Petr, jablko); about a hundred words without a vowel are listed, as other such words are abbreviations; sedm and osm as sedum and osum |
| ď, ť, ň | d, t and n with a glide, a syllable more; plain before i, í and ě | phonemes of their own (`g`, `f`, `m`), before i, í and ě too (děti, nic, město as mňesto), but not in words from abroad (politika, diktát, studium), by their endings and stems |
| ou, au, eu, and aj, ej, oj, uj | ou in two at all but a word's end | one syllable, but across a prefix (používat, naučit, neurčitý); before a vowel a vowel and j |
| i before a vowel | nothing between | a j (historie, biologie) |
| groups | letter by letter | dětský, matce and otcem with c, většina and mladší with č, double consonants once |
| prepositions | words of their own, v and z between silences | one word with the next, whose stress they take (v Praze, do lesa, bez tebe), as Czech has it |
| stress | secondary stress on a word's last syllable | the first syllable, a lighter one on the third or later but never on the last; se, si, je, jsem, mi, to and the like without |
| numbers | a pause after each, dva tisíc, dvě stě as "dvjestje"; 3,14 as two numbers | tisíce, miliony and miliardy agreeing; decimals with celá, celé or celých |
| signs (`stan.rules`, which held one rule) | none | Kč, CZK, €, $ and £ with haléřů, centů or pencí, the noun agreeing (1 koruna, 2 koruny, 5 korun, 1,5 procenta) and jedna and dvě with it; %, °C, units, 14:30, 8:00, 22.12.2026 as dvacátého druhého prosince, the years 1100 to 1999 as devatenáct set after a date, rok or roce; minus, abbreviations. €, £, § and ° are in the character table |
| ch and h | ch half voiced, h without voice | ch voiceless, h voiced |
| the vowels (Honza's F1/F2 in Hz) | a 725/1050, e 575/1900, o 500/750, i and í 400/2300, u and ú 350/950 | Skarnitzl and Volín's reference values for men (2012, table 3): a 670/1250, e 570/1550, o 470/1040, i 410/1940, í 280/2260, u 360/940, ú 300/770; Katka's in the same proportion to hers. The long ones 1.7 times the short, í 1.3 and ú 1.6 (their table 2) |

The palatal stops' places (F2 2000 to 2100 Hz) are between the voices' t and their j, not a measurement. `ch` before a voiced consonant and sh (shoda, na shledanou) are as in Bohemia. An ordinal's point before a space (22. prosince, 2. třída) is read as a number, as in Hungarian: the engine ends the clause there. The rules of voicing, stress and prepositions are those of Wikipedia's "Czech phonology"; the numbers' forms CLDR's.

## German

German (`00049`) had more rules than most languages and sounds of its own, but of the 38,300 words checked (below) it said only 44% wholly right, or 78% of running text. Its rules for letters are made again, and its voices' vowels moved; the rules for numbers and signs are the old ones, with the corrections listed:

| | Was | Now |
|-|-----|-----|
| the stress | the first syllable but for some prefixes: MU-sik, ZU-rück, MI-nute, UNI-versität | where the word has it: Musik, zurück, Minute, Universität, dafür, Information, studieren |
| words like Gesellschaft, Verbindung, natürlich | no main stress at all, when three syllables or more without a weak e followed an unstressed prefix | on the first syllable after the prefix |
| the length of vowels | short before two consonants, long before one: Mond, Buch, suchen, werden short; Bus, modern long, but for some listed words | by the word and its parts |
| the weak e | the e of "bed" in many endings and joints (Himmel, Wissenschaft), a long e in be- | weak, in be-, ge- and endings, inside compounds too |
| unstressed i, o, u and the like (Minute, Moment, Musik) | long | short but still i, o, u: sounds of their own |
| er at a word's end (besser, Vater) | a weak e and an English r | one vowel, [ɐ], as German has |
| r after a vowel (mir, Wort) | an English r, with noise | the same vowel, as a glide |
| ll, ff and ss (wollen, treffen) | twice the consonant | once |
| n before k (danken, Bank) | n | the ng of "sing" |
| v (Universität, Klavier, privat, Video) | f | v where the word has it |
| s, st, sp, b, d, g where parts meet (Abendessen, Hausaufgabe, Landarzt) | as inside a word unless listed: Aben-dessen | as at a word's start and end |
| -ung at a word's end | with a k after it | without |
| the vowels (Klaus's F1/F2 in Hz) | long a 800/1100, i 250/2400, u 275/750, short i 375/2150, ü 250/2050 and so on | the averages Sendlmeier and Seebode (2006) measured for 69 men: long a 737/1275, short a 694/1372, long e 348/2126, short e 489/1817, long i 263/2171, short i 369/1902, long o 383/841, short o 537/1074, long u 310/854, short u 391/1010, long ü 302/1722, short ü 373/1543, long ö 371/1501, short ö 474/1477, weak e 517/1447; Andreas's the same scaled (F1 x1.08, F2 x1.14) |
| l | F2 1400 | F2 1600, a clear one |
| numbers | a word for each part: ein und zwanzig; tausend and zwei hundert apart; 25.3.2026 as 25 and 32,026 | one word up to 99 and one for each hundred and thousand; dates right; vierzehn and vierzig with a short i |
| numbers from 10.000 to 99.999 written with a point | most as a time: 16.882 as "sechzehntausend siebenhundert achtundachtzig Uhr zwei" | as the number |
| dates in November and December (12.11.2024), and with a two-digit year (5.12.24) | with "Uhr" | without |
| prices with the sign first | where one begins the text, a digit at a time: €15 as "eins fünf Euro", €100 as "einhundert null null Euro" | as the number, with "ein" for 1; €15 Millionen as "fünfzehn Millionen Euro" |
| prices with the sign last, or first with a space | 15€ as "eins fünfy-ro", 5 $ without its Dollar, 15,50 € as "fünfzehn Komma fünf null Euro", € 15 as "Euro fünfzehn" | fünfzehn Euro, fünf Dollar, fünfzehn Euro fünfzig |
| bzw., z.B., Nr., Dr., evtl. and the like | spelled | read out |
| STRASSE, daß, muß | short a; long a, long u | as Straße, dass, muss |
| some 400 English words and names common in German text | as if German | as Germans say them |

How the rules are made:

- The word parts come first in each letter's group, the longest first. A part is the letters round one vowel (or consonant) and what it is: `T[U]CH = "U"` is the long u of Tuch and Handtuch. With `+` it has the stress, and the vowels before it in the part are short: `N[A]TÜR = "a"`, `NAT[Ü]R = "+J"`.
- Then the endings that carry the stress (-ion, -ieren, -ität, -ist, -ent, -ell, -iv, -isch after a foreign stem), the prefixes (class `{&}` those with the stress, `{_}` those without), and the general rules: a vowel is long before one consonant, short before two.
- `stpp.rules` settles the stress: of two `+` the last counts; without one, the first syllable that is not a prefix or weak has it, and every second syllable after it a lesser one. Which words a sentence stresses is still the original's, from its grammar rules.
- The short i, o, u, ü, ö and the [ɐ] are the phonemes `1` to `6`. German had no map of its phonemes' names (`.phm`) for the exceptions editor, though its rules knew the names; it has one now.

The rules were checked against the German Wiktionary's pronunciations for the words it has among the 50,000 commonest of film subtitles (38,300 words; neither list is kept here):

| | Was | Now |
|-|-----|-----|
| wholly right, of the 2,000 commonest words | 71% | 99% |
| of the 10,000 commonest | 58% | 95% |
| of the 50,000 commonest | 44% | 83% |
| of running text | 78% | 98% |
| the stress elsewhere, of running text | 6.6% | 0.7% |

What is left is mostly names and English words, and rare compounds. Of two words written alike it takes the commoner (sucht is "seeks", not the addiction; modern is the adjective).

## Brazilian Portuguese

Brazilian Portuguese (`00055`) was the least finished of the languages checked so far: of the 19,600 words compared with a dictionary's Brazilian pronunciations (below) it said 17% wholly right, or 51% of running text. Its rules and both its voices' sounds are made again:

| | Was | Now |
|-|-----|-----|
| í and ú | not in the character table, so read as spaces: pa-s for país, fam-lia, m-sica, dif-cil | letters |
| the stress | often the first syllable: VO-cê, FA-lar, TAM-bém | where the spelling puts it: the accent, else the last syllable but one, or the last for words in -r, -l, -z, -i, -u, -im, -um and the like |
| e and o | e open nearly everywhere (medo, pelo) and o mostly closed (ela's e right, nossa's o not); a pretonic o often as u | closed, or open where Brazilians say them so (ela, hora, gosta, nossa, melhor, olhos but olho): by what follows, with the words that differ |
| e at a word's end | a full i | a short weak one: gente as GEN-tchi |
| nasal vowels (bem, sim, também, cama) | oral in many places (senhor, gente, cama), with a full n or m | nasal, with a short n or m before a stop; em and ens end in a nasal i |
| nh and lh | n and y, l and y | sounds of their own |
| r | an English r; rr a partly voiced breath; none at the end of falar before a consonant | a tap (caro), a breath where Brazil has one (carro, rua, porta); at a word's end a light breath, and a tap before a vowel (falar alto) |
| s at a syllable's end | sh before p, t and k (gosta), s or z elsewhere | s, or z before a vowel or a voiced consonant (os amigos, mesmo) |
| x | sh, with few exceptions | sh, s (próximo), z (exame) or ks (táxi) as the word has it |
| qu, gu before e and i | always k and g | kw and gw in tranquilo, frequente, cinquenta, linguiça and the like |
| história, família, vídeo | a syllable too many | a glide |
| the vowels (João's F1/F2 in Hz) | a 700/1050, é 575/1900, ê 400/2000, i 275/2450, ó 600/900, ô 500/750, u 300/1000 | the averages Escudero, Boersma, Rauber and Bion (2009) measured for men of São Paulo: a 683/1329, é 518/1831, ê 357/2028, i 285/2198, ó 532/927, ô 372/804, u 310/761; Isabel has their women's |
| the signs | named in Spanish (punto, paréntesis, subrayar) | in Portuguese |
| letters by name | partly English or Spanish | á, bê, cê, agá, jota, erre, xis |
| numbers | 7 as "set", 9 as "nov", 900 as "nov entos" | right, with e where it belongs: mil novecentos e noventa e nove, dois mil e vinte e seis; 1º and 2ª; R$ 10,50 |
| Sr., Dra., nº | spelled, or read as if words | read out |
| nearly 200 English words and names common in Brazilian text | as if Portuguese | as Brazilians say them |
| Isabel's loudest vowels | clipped | not |

The pronunciation is the one dictionaries give as Brazil's in general: s and not the sh of Rio at a syllable's end, t and d before i as tch and dj, r at a syllable's end as a breath.

How the rules are made:

- `sttp.rules` writes `+` before a vowel with an accent and `)` before the one the spelling stresses without it (class `{%}`: the endings that leave the stress on the syllable before them). `stpp.rules` lets a `+` win, and then the last `)`.
- An open or closed e or o is told by the consonants and the ending after it (`[O]RA{ }` open, `[O]R{ }` closed), after the words that differ. The same holds in front of -mente, without the stress (certamente).
- m and n after a vowel belong to it when a consonant or the word's end follows; `6`, `9` and `n` are the short nasals before a stop.
- `stsy.rules` is made for these marks: a group that can begin a word begins the syllable.

The sounds added (`_NY` nh, `_LY` lh, `_IY` and `_UY` the ends of pai and mau) have names for the exceptions editor, whose list now has an example for each sound; the old names still work.

The rules were checked against the Brazilian pronunciations in Wiktionary for the words it has among the 50,000 commonest of Brazilian film subtitles (19,600 words; neither list is kept here):

| | Was | Now |
|-|-----|-----|
| wholly right, of the 2,000 commonest words | 31% | 99% |
| of the 10,000 commonest | 24% | 98% |
| of the 50,000 commonest | 17% | 95% |
| of running text | 51% | 99% |

What it does not do: a verb and a noun written alike have one sound (o gosto and eu gosto, o jogo and eu jogo); de- and des- keep their e, which many say as i; and the vowels of a word's first syllables stay as spelled (menino, not minino).

## European Portuguese

European Portuguese (`00351`) had a stress rule that fitted few words, and cut many in two. Of the 18,000 words compared with a dictionary's pronunciations for Portugal (below) it said 23% wholly right, or 56% of running text. Its letter rules, its abbreviations and numbers, and both its voices' sounds are made again:

| | Was | Now |
|-|-----|-----|
| the stress | often the wrong syllable: ES-tá, histo-RI-a, fami-LI-a, FA-vor | where the spelling puts it: the accent, else the last syllable but one, or the last for words in -r, -l, -z, -i, -u, -im, -um and the like |
| words such as carro, verdade, falar, casa | cut in two: ca rro, verda de, fala r, ca sa | whole |
| a, e, o without the stress | weak, also where Portugal says them full (padeiro, soldado, você); the e often an i (direção) | weak, as Portugal says them (a as the a of cama, e nearly nothing, o as u), and full where the word or an l that closes the syllable keeps them so |
| e and o with the stress | open in todos, mesa, vez, cabeça, novo and computador, closed in quer, mulher and pele | open or closed by what follows, with the words that differ: novo but nova, olho but olhos |
| i, e, o, a before one m or n (minha, temos, nome, cama) | nasal | not nasal; a closed as in cama, and falamos not falámos |
| não, bem, mãe, põem | with a full m at the end | a nasal vowel and glide |
| e before lh, ch, j and x, and ei | é or ei | âi, as in Lisbon: espelho, vejo, primeiro |
| nh and lh | n and y, l and y | sounds of their own |
| r | one r of the tongue's tip, rolled for rr | a tap (caro, porta), and the r of the back of the tongue for rr and at a word's start |
| l | clear | dark, at a syllable's start too, as it is measured in Portugal |
| z at a word's end before a vowel (feliz ano, luz azul) | sh | z, as the s of os amigos |
| the e of que and de before a vowel | said | left out: que ele, de Abril |
| the letters in words that nobody says (acção, óptimo, director) | said in many: ak-tu-al, di-rek-to | silent, with the vowel before them open; words spelled the new way sound the same. Those that are said stay: facto, contacto |
| the vowels (João's F1/F2 in Hz) | a 700/1050, é 575/1900, ê 400/2200, i 275/2450, ó 600/900, ô 500/750, u 300/1000 | the averages Escudero, Boersma, Rauber and Bion (2009) measured for men of Lisbon: a 661/1365, é 455/1836, ê 355/1987, i 284/2161, ó 491/934, ô 363/843, u 303/814; Isabel has their women's |
| the weak vowels | a 550/1400, the weak e 400/2000 | a 454/1524 and e 343/1390, read by eye off the charts of Albuquerque and others (2019) |
| letters by name | B, C, P, T and others as bi, si, pi, ti; G as ji | bê, cê, pê, tê, guê |
| numbers | 7 as "set", 9 as "nov", 1999 as "um mil nov entos", 1.234 as "um. duzentos..." | right, with e where it belongs, and mil milhões |
| 10,50 €, €15, $15, £2,50 | the number alone | dez euros e cinquenta cêntimos, quinze euros |
| 15h30, 21h, 2:05, 25/12/2024 | the numbers alone, or with agá | quinze horas e trinta, vinte e uma horas, 25 de dezembro de 2024 |
| 2 horas, 21 páginas, 200 pessoas | dois, vinte e um, duzentos | duas, vinte e uma, duzentas |
| 50%, 25 ºC, 5 km, 10 GB | the unit not read, or spelled | read out |
| Sr., Dr.ª, Eng.º, Av., n.º, pág., p. ex., S. João, séc. XIX, 3.ª feira | spelled, or read as if words | read out: século dezanove, terça-feira |
| some 600 names, foreign and computer words (Facebook, download, Wi-Fi, John) | as if Portuguese | as people say them in Portugal |
| Isabel's loudest vowels | clipped | not |

The pronunciation is the one dictionaries give as Portugal's, which is Lisbon's.

How the rules are made is Brazilian Portuguese's way (`+` for an accent, `)` for the stress the spelling gives, open and closed e and o by what follows, short nasals before a stop), with these differences:

- A vowel before the stress is its weak sound unless a rule says otherwise, so the words that keep a full one are listed (`[A]` in pa-deiro, `[E]` in es-que-cer), and -mente keeps the vowel its adjective has (rapidamente).
- `stpp.rules` joins words: `[s]{ }{&}{#} = "Z"` is os amigos, `{!}[7]{ }{&}{#} = ""` is que ele.
- `stan.rules` has a list of common feminine nouns (class `{%}`), before which 1, 2 and the round hundreds are feminine: duas horas, vinte e uma páginas, duzentas pessoas. It writes a price's unit after the number's last digit when the sign comes first. Nine digits in groups of three are read as a telephone number is, group by group: 912 345 678.

The sounds added (`_AS` the a of cama, `_NY` nh, `_LY` lh, `_IY` and `_UY` the ends of pai and mau) have names for the exceptions editor, whose list now has an example for each sound; the old names still work. The third formants of the weak vowels, the nasal vowels and the lengths have no source: they were chosen for these voices. The dark l follows Rodrigues and others' measurements (2019).

The rules were checked against the pronunciations for Portugal in Wiktionary for the words it has among the 50,000 commonest of European Portuguese film subtitles (18,000 words; neither list is kept here). The weak e, which people say or leave out, counts as right either way. The numbers were checked against 2,274 of the same numbers in words: 29 differ, by an e after milhões that may be said or not.

| | Was | Now |
|-|-----|-----|
| wholly right, of the 2,000 commonest words | 38% | 99% |
| of the 10,000 commonest | 29% | 98% |
| of the 50,000 commonest | 23% | 94% |
| of running text | 56% | 99% |

What it does not do: a verb and a noun written alike have one sound (o gosto and eu gosto, o jogo and eu jogo); a number before a feminine noun that is not in the list is masculine; and no speaker of Portugal's Portuguese has checked it.

## Romanian and English

Small corrections, the rest of their rules being the original's:

- **Romanian** (`00040`) had only ş and ţ with a cedilla, as Windows's older character set has them. With the comma below that Romanian uses today, ș and ț were read as spaces: și as "i", București as "Bucure ti". Both forms now read alike.
- **English** (`00001`, `00044`) read a price that began the text, as one by itself in a list or a table does, without joining its digits: $15 as "one five dollars", $10 as "one dollars", and in UK English $100 as "one hundred zero dollars". The rules delete the sign before the amount, and the engine kept the mark of the text's start, which the sign carried, for the next symbol a rule wrote: the amount's last digit. A rule's target cannot go over such a mark, so `[15]` did not match. Now the rules write the amount's first digit too (`$[1] = "1"`), and the mark stays there. Prices with the sign last and no space (15$, 15€) are read as prices too.

## French

French (`00033`) was the best of the languages checked: 93% of running text was right already, word by word. What was wrong was mostly between the words, and in the sounds. Its letter rules are made again, with the syllables' and the anomalies', and both its voices' vowels, r and glides:

| | Was | Now |
|-|-----|-----|
| double letters (elle, homme, bonne) | l, m, n and f held double: el-le | once |
| a last consonant before a vowel (the liaison) | said after any word: le temps-z-est, la maison-n-est, le temps-z-aussi | after the words that link in French: les, un, mon, nous, ils, dans, très, petit, est and the like |
| h that stops it (les haricots, les héros), and onze, oui, yaourt | linked all the same: les-z-haricots, un-n-oui | not linked; les héroïnes is |
| the u before a vowel (huit, nuit, lui, aujourd'hui) | with the u's of "ou", and a syllable to itself: nu-it | the glide it is, in one syllable |
| eu in peur, sœur, jeune and in deux, peu | one sound | two |
| weak e between two single consonants (samedi, rapidement) | said | not said: samdi, as dictionaries have it; said before a consonant after two others (notre maison) |
| crier, oublier, client | one syllable too few | right |
| film, sexe, soleil, joue, ruine, insulte, devrait, reste | fi(l), segz, solè-i, j-u, rwin, in-sulte, dè-vrait, re-ste | right |
| œ and æ | read as spaces until shortly before this | cœur, œil, et cætera |
| r | a tap of the tongue's tip, as in Spanish | the back of the tongue's: voiced between vowels and before a voiced consonant (Paris, pour moi), a breath beside p, t, k, f, s and ch, in the next word too (pour toi), and at the end before a pause (bonjour) |
| ng (parking) | as gn | a sound of its own |
| the vowels (Jean's F1/F2 in Hz) | i 275/2300, é 350/2200, è 500/2000, a 750/1300, o 500/1000, ô 375/900, ou 300/700, u 275/1750, eu 425/1750 | i 308/2064, é 365/1961, è 530/1718, a 684/1256, o 531/998, ô 383/793, ou 315/764, u 300/1750, eu 381/1417 and 517/1391; Pierre's the same, 10 to 16% higher, as his were |
| numbers | 81 with a t (quatre-vingt-t-un), 22 without one; six cents, dix mille and 6 livres with their s | right; and six amis, neuf heures, quatre-vingts ans, une heure |
| 1 500, 12 345 678 | un, cinq cents | mille cinq cents |
| 15 €, 15,50 €, 20 %, 5 km, 25 °C, 5 Go | without the sign, the unit by its letters | quinze euros, quinze euros cinquante, vingt pour cent, cinq kilomètres |
| 15h30, 15:30, 14/07/2024, 1er, 2e, XXe siècle, Louis XIV | un cinq ach trente, un-er, deux-e, ksks-e | said as people say them |
| M., MM., Dr, St, av. J.-C., c.-à-d., n° | by their letters or as if words | read out |
| English words common in French text | as French | as the French say them |

How often each word links is from J. Mallet's thesis on the PFC recordings (2008: 28,519 places in conversation where a link can be). Those that link there most of the time do here (les 98%, ils 99%, très 97%, dans 95%, tout 83%), and est (44%), bien (43%) and sont (19%), as a careful reader does; not pas (1%), mais (under 1%), après (never) or avait (3%).

The places of i, a and ou are the averages for men that Calliope gives (Tubach, 1989). The other seven were set to go with them and have no printed source of their own: they were compared with the averages for men in running speech (Gendrot and Adda-Decker, 2004), where vowels are nearer the middle, and for women reading (Georgeton and others, 2012). The nasal vowels were chosen by hand, towards how Parisians have them now: an close to on, in close to an.

How the rules are made:

- A consonant that only links is written `|Z`, `|T`, `|N`, `|P`, `|R` or `|G` after the word, and a word that stops the link begins with `|`. `stsy.rules` says the consonant when a space and a vowel follow, and else drops the mark, so that no link crosses a comma.
- `{_}` is two consonants that begin a syllable (bl, cr...): after them i and u before a vowel keep a syllable (crier, cruel), and a last e is said before a consonant (quatre jours).
- The words that do not follow their spelling come first in each group. Before a vowel or a mute h the same words are there after an apostrophe (c'est, l'homme).
- `stpp.rules` chooses between the two r's last, when the words are joined: `R` is voiced, `d` the breath.
- `stan.rules` writes out the signs and units after a number, takes the spaces out of 12 345, and makes times and dates words.

The sounds added (`_OE` the eu of peur, `_NK` the ng of parking, `_RR` the r that is a breath) have names for the exceptions editor, whose list now has an example for each sound; the old names still work.

The rules were checked against Lexique 3.83's pronunciations, and Wiktionary's where the two differ, for the 50,000 commonest words of Lexique's film subtitles (neither is kept here). What French leaves free counts as right in both columns: a weak e that may be said or not, é or è and the two o's before the last syllable, and é or è in -rai.

| | Was | Now |
|-|-----|-----|
| right, of the 2,000 commonest words | 89.1% | 99.9% |
| of the 10,000 commonest | 86.7% | 99.5% |
| of the 50,000 commonest | 83.9% | 98.2% |
| of running text | 93.3% | 99.9% |

The links between words are not in these numbers. What it does not do: tell apart words written alike by their sense but in a few settled places (les fils, "sons", and les fils, "threads"; plus and plus), or link a plural noun to its adjective (langues étrangères), which readers may or may not.

## US English

US English (`00001`) is Orpheus's own language and its rules are nearly a dictionary (over 20,000 of them). Its sounds and voices are as they were, by the user's choice; the rules are the original's with these added at the top of their groups.

| | Was | Now |
|-|-----|-----|
| the main stress of words with two strong syllables | on the first, whatever the word: UNderstand, UNIversity, AFternoon, POSsibility, HOtel | where the word's ending puts it (-tion, -ic, -ical, -ity, -ive, -cian), else on the last strong syllable when the word has four syllables or more, else as the word says |
| words that begin with a weak syllable (detective, expensive, experience, apologize) | no main stress at all in many: the rule for them in `stpr.rules` has SU where Su was meant | on the first strong syllable |
| un- before a strong syllable (unclear, unaware, unreal) | UNclear | unCLEAR |
| princess, resources, chili, yogurt, depot, dynasty, booth, belle, beard, gimme, hurry, pasta, drama, taco | princess stressed at its end, chili as chai-lee, yogurt with a short o, booth with the th of this, belle as bell-le, gimme as gim, pasta with the a of cat | right |
| closed, used, proposed, organised and the like | a t at the end | d (used to and supposed to keep the t) |
| record, suspect, graduate, attribute, resume, lead, close | one way for noun and verb, or the rarer one: the lead singer as the metal | each by its grammar class and its neighbours; Close by itself is the verb, as on a button |
| invalid | always the noun's | the adjective's |
| names and new words: iPhone, emoji, JSON, GitHub, COVID, Maria, Antonio | by the letters | as people say them |
| Mr., Mrs., Dr., Prof., Jr., St., Ave., Apt., vs., Feb. and others | spelled: em ar Smith, ess tee Louis | read out; St. is Saint at the start and after a word like in, at or of, else Street |
| 100th, 125th | one zero zeroth | one hundredth, one hundred twenty-fifth |
| 1980s, '90s | one nine eight zero ess | nineteen eighties, nineties |
| 1/2 cup, 2 1/2 | one two | one half, two and a half; not in a date |
| 5 km, 16 GB, 72°F, 50%, 60 mph | the unit by its letters, % and ° not read | five kilometers, sixteen gigabytes, seventy-two degrees Fahrenheit |
| 555-1234, 800-555-0199 | five hundred fifty-five, one thousand two hundred... | digit by digit |
| Henry VIII, Chapter IV, World War II | by the letters | the eighth, four, two |
| AT&T, C++, C#, hmm | at tee, see, see, aitch em em | A T and T, C plus plus, C sharp, hmm |
| name@example.com | the signs not read | at, dot |

How the rules are made:

- In `sttp.rules` a word of the list is said whole (`{ }[HOTEL]{ } = "HO+Te1"`), `+` before the syllable with the main stress. A word is there with its plural and its 's, or as the beginning of others (`{ }[UNDERSTAND]`).
- `stpp.rules` puts the `+` where an ending decides it, reading the sounds: `[*]{:}{#}{:}{&}sxN{ }` is the syllable before -tion. A weak vowel before -ic does not take it (arabic, politics). A word in -ing, -ed or -er with its third syllable strong keeps the first (babysitting, firefighter), but for those in the list (entertaining).
- `stpr.rules` gives the main stress by the pattern of strong and weak syllables where nothing else did: `[SuSuu]` is university. Which words of a sentence are stressed, and the intonation, are the original's.
- `stan.rules` takes the point of an abbreviation away with it, so that no pause follows. A point and a space end what the rules see at a time, so an abbreviation is chosen by what comes before it, never by what follows. "No." stays the word.

The rules were checked against the CMU Pronouncing Dictionary for the 39,700 of the 50,000 commonest words of film subtitles that it has (neither is kept here). The word list was written by hand. The numbers were checked against the same numbers in words: 2,340 forms, all alike but for "million", "foot" and "and", which a sentence says in two ways.

| | Was | Now |
|-|-----|-----|
| main stress wrong or missing, of words with two syllables or more | 13.8% | 5.8% |
| the same in running text | 7.2% | 1.7% |
| as the dictionary has it, of the 2,000 commonest words | 95.5% | 97.9% |
| of the 10,000 commonest | 90.8% | 96.3% |
| of all 39,700 | 79.1% | 86.3% |
| of running text | 94.3% | 95.7% |

Much of what is left is names, foreign words, and words with two accepted ways (tomorrow, sorry, overlook); 3% of running text is the bare 's of it's, which the dictionary spells as a letter.

## UK English

UK English (`00044`) has its own rules for letters and its own sounds, and these were right more often than US English's: but its prosody and anomalies were US English's word for word, with the same faults. Its sounds and voices are as they were. What US English's section says is done here in the British way, and besides:

| | Was | Now |
|-|-----|-----|
| the main stress | as US English's, and in -ation too: INformation, EDucation | where the British have it, which is not always where Americans do (laboratory, moustache, donate) |
| -ised, -ysed, closed, bathed | a t at the end: organizt, realizt | d |
| mouths, booths, breathes | s | z |
| forget, forgive, forbid, forbidden | for- as in four | the weak vowel |
| explosive, abusive, persuasive, evasive | z | s |
| version, diversion, excursion | zh | sh |
| 101, 350 | "one hundred AND one", the and stressed, the one weak | "one hundred and ONE" |
| 125th | one two fifth | one hundred and twenty-fifth |
| 020 7946 0958, 07700 900123, 0800 1111 | seven thousand nine hundred and forty-six | digit by digit |
| 5 km, 10 cm | the unit by its letters | five kilometres, ten centimetres |
| Southampton, Armagh, Alnwick and some other places | stressed at its start; Armagh with a g and Alnwick with its l and w | as they are said there |

The word list is US English's where the British say the same, in British sounds, and its own where they do not. A word that ends in r keeps the mark of the r that links to a vowel (`|`: better off).

The rules were checked against CUVPlus, the Oxford Text Archive's word list with Oxford's pronunciations, and Britfone (neither is kept here), for the 31,500 of the 50,000 commonest words of film subtitles that they have, and the numbers as US English's were.

| | Was | Now |
|-|-----|-----|
| main stress wrong or missing, of words with two syllables or more | 13.0% | 2.5% |
| the same in running text | 6.8% | 0.5% |
| as the dictionaries have it, of the 2,000 commonest words | 96.7% | 99.0% |
| of the 10,000 commonest | 93.3% | 97.8% |
| of all 31,500 | 86.9% | 94.0% |
| of running text | 97.6% | 98.9% |

## Mandarin

Mandarin (`00086`) was made again from measurements of native speakers and published sources: its sounds, which were British English's; its tones, which were nearly flat, and how they change beside each other; its reading, by 85,000 words where it read each character by itself; its questions; and its numbers, dates, money and signs, which were in English. `tools/mandarin.py` writes it, with `tools/mandarin_words.py` and `tools/mandarin_numbers.py`. Its English is British English's, as it was but for its melody, which is UK English's. `docs/mandarin.md` has its sources, what was measured and what it still gets wrong. No native speaker has checked it yet.

## Cantonese

Cantonese (`10086`) was made again the same way, from measurements of Hong Kong speakers: its sounds, the characters it reads, its tones, its questions, its words and its numbers. `tools/cantonese.py` writes it, with `tools/cantonese_words.py` and `tools/cantonese_numbers.py`. Its English is UK English's, whole. `docs/cantonese.md` has its sources, what was measured and what is left.

## Hindi

Hindi (`00091`) is OpenOrpheus's own language, which Orpheus 3.06 never had. Its Devanagari rules and its voices, Raaj and Priya, are written by `tools/hindi.py` from published research; its rules for words in Latin letters are US English's. `docs/hindi.md` has its sources, rules, voices, melody and numbers.

## Each file's first lines

A rule table's file starts with `table` (its tag), `value` (a word of its index: its high half is 1 where skimming applies, parameters 3 and 19) and `classes` (the class table it uses, the original's `OP` chunk). The layout of the `.tts` itself is in `docs/formats.md`.
