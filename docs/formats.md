# Data file formats

Everything here was worked out from the files in `orig/Language/`. Fields marked **?** are guesses or unknown. `tools/chunks.py` prints the header and directory of any `.vcx` or `.tts` file.

All integers are little-endian. Strings are UTF-16LE, NUL-padded.

## Common header (`.vcx` and `.tts`)

| Offset | Type        | Meaning                                                        |
|-------:|-------------|----------------------------------------------------------------|
| 0x00   | u32         | Total file size in bytes                                       |
| 0x04   | wchar[16]   | Format name: `OrpheusUnit` (`.vcx`) or `Orpheus` (`.tts`)      |
| 0x24   | wchar[8]    | Language code, e.g. `00001`                                    |
| 0x34   | wchar[32]   | Description: `udb` in every `.vcx`, language name in `.tts`    |
| 0x74   | u16         | The engine's major version, 3: a file with another is refused  |
| 0x76   | u16         | The file's own version, its major part: 3 in every original file |
| 0x78   | u32         | Its minor part: 1 in every `.vcx`; in a `.tts` 3 for the Englishes, 2 for the others. The configuration program shows a language's as 3.03 or 3.02; OpenOrpheus's improved languages are 4.00 |
| 0x7C   | u32         | Count: units (`.vcx`) or chunks (`.tts`), see below            |

A directory entry is 12 bytes: `char tag[4]`, `u32 offset`, `u32 size`.

## `.vcx`: voice unit database

`count` at 0x7C is the number of units, which is 1 in every file seen. A table of `u32` unit offsets starts at 0x80. Every file has one entry, 0x84.

A unit begins with `u32 chunkCount` (22 in every file seen), followed by that many directory entries. **Chunk offsets are relative to the unit start**, not the file start.

The chunk order is the same in every voice:

| Tag  | Formant `Synth.vcx` | Natural voice (Brad) | Notes                                   |
|------|---------------------|----------------------|-----------------------------------------|
| VOHI | 0x128               | 0x128                | Voice header. Starts with the voice name in UTF-16: `Brad`, `Synthetic Dave`, `Klaus`… |
| WPHO | 0x18                | 0x18                 |                                         |
| WPRO | 0x10                | 0x10                 |                                         |
| WANL | 0x24                | 0x24                 |                                         |
| NPHO | 0x18                | 0x18                 |                                         |
| NPRO | 0x10                | 0x10                 |                                         |
| NANL | 0x24                | 0x24                 |                                         |
| CSUM | 0x4                 | 0x4                  | Checksum of `VOHI`, see below           |
| STVA | 0x38                | 0x38                 |                                         |
| STVP | 0x38                | 0xEC                 |                                         |
| LUNT | 0x2C                | 0x5C70               | Rules choosing each position's segments, see below |
| LCND | 0xC                 | 0x233DC              | 32-bit words: from a LUNT rule's value to an UHDR entry, see below |
| UHDR | 0x8                 | 0x3D728              | Groups of segments: a count and the first, see below |
| FSPC | 0x38                | 0x109318             | Segments (56 bytes each)                |
| ANLY | 0x24                | 0x3363E4             | Analysis data: a formant analysis of each unit (below). Large only in natural voices, for synthesis from analysis |
| TPIT | 0x20                | 0x20                 | The tunes' pitch, see below             |
| TSTR | 0xDC                | 0xDC                 | The words' contours by stress, see below |
| TTON | 0x2C                | 0x2C                 | The words' contours by tone, see below  |
| TDUR | 0x38                | 0x38                 | The duration rules' percentages, see below |
| PULS | 0x13C               | 0x13C                | The formant synthesiser's glottal pulses, see below |
| SPKR | 0x29EA              | 0x29EA               | Speaker parameters **?**                |
| PCMW | 0xDC                | 0x88A638             | PCM waveform data for the diphones      |

In the files seen, the last chunk ends 0x84 bytes before the end of the file. What those trailing bytes hold is unknown.

### Reading a voice

The loader (`0x234238F0`, `src/engine/voicefile.c`) reads a unit into a 0x30C-byte voice object. It refuses a unit with no chunks or more than 200, one without every tag from `VOHI` to `PCMW` in the table above (`PCMW` always counts as there), and, when it checks the checksum (it always does when loading a voice), one without `CSUM`. Then it reads the chunks in directory order and refuses the unit when `VOHI` is shorter than 0x128 bytes, when `FSPC`, `ANLY` or `UHDR` is not a whole number of 56-, 36- or 8-byte entries, when the encoding is not 1 to 6 when `PCMW` comes (OpenOrpheus also takes 7, a compact voice's), or when the checksum does not match. Chunks it does not know are skipped.

- `CSUM`: 0x4AB578E3 plus 0x33333 × (byte XOR 0x55) for each of the voice object's first 0x128 bytes as they are when `CSUM` comes, which is `VOHI`'s copy, as `VOHI` comes first.
- `WPHO`, `WPRO`, `WANL` (11, 7 and 18 words), then `NPHO`, `NPRO`, `NANL`: three sets of scales, per mille, which start at 1000. A `W` word, at most 6400, scales by itself / 100, and the `W` words are added up; an `N` word scales by itself / 1000. Each step rounds half away from zero. The natural voices' unit search weighs its costs with them (below), and divides by the sum of the `W` words.
- `PULS`: a 16-bit count, then 12 bytes for each pulse: four 16-bit words (the length, two values and where the pulse is cut) and the offset of the samples from the start of `PULS`. A first word of 0 takes a default (0, 10000, 100, 0, at the start of `PULS`). The voice object has room for 8.
- `WPAU`: OpenOrpheus's own, in no voice of the original's (which skips a tag it does not know): a 32-bit word, the voice's own pause after each word in ms, for when the program asks for none (parameter 5). One voice has it, Orpheus 1's Mike (`docs/languages.md`). It is kept in padding of the voice object, at +0x14E.
- `SPKR`: three lists one after the other, each a 16-bit count and its words (the second has three words for each). The second has an entry for each unit the formant voice's tracks know, whose first word picks the unit's record in the third: 132 bytes, a rank, then 13 words each of a target, a base, a percent, and two durations in ms. Where two units meet, the one with the higher rank decides each track's value at the boundary (its base plus its percent of the other's target) and how long the move takes: its first duration on its own side, its second on its neighbour's (`src/synth/formant.c`). The engine's default record (at 0x23451338) stands in for a missing unit.
- `STVA`, `STVP`, `LUNT`: index records, read like the `.tts` file's (below), their offsets counted from the chunk itself.

The voice files are in each language's folder, `<engine>\Language\00001\`; the voice list made at start-up keeps their names from there (`00001\Brad.vcx`) and the unit of each voice.

### `VOHI`: voice header (0x128 bytes)

The loader (`0x234238F0`) copies it whole to the start of the voice object.

| Offset | Type      | Meaning |
|-------:|-----------|---------|
| 0x000  | wchar[]   | Voice name |
| 0x100  | u16       | Build or revision number **?** (Brad 3, Alan 10) |
| 0x102  | u16 ×3    | Date: day, month, year (Brad 25/3/2009, Anders 16/10/2008) |
| 0x108  | u16       | Gender (0 neutral, 1 female, 2 male) |
| 0x10A  | u16       | Age class (4 = adult) |
| 0x10C  | u16       | **Sample rate of `PCMW`**: 16000 for 3.06's natural voices (22050 for Orpheus 2's, and for OpenOrpheus's, `docs/languages.md`), 11025 for formant voices |
| 0x10E  | u16       | **`PCMW` encoding**, see below |
| 0x110  | u32       | Flags (natural voices 0x170 or 0x1170, masked to 0x1070 for the API). 0x10: the voice speaks from recorded units (block mode 1); 0x2: each block of units is filtered (no factory voice) |
| 0x114  | u32       | Default pitch, Hz (Brad 113, Lucy 188, Alan 130, Carol 190, Anders 105) |
| 0x118  | u32       | Default intonation **?** (50) |
| 0x11C  | u32       | 100 **?** |
| 0x124  | u32       | Voice uid (language code in the high word) |

### `PCMW`: recorded speech

The decoder is `0x23408CE0`, which dispatches on the encoding at `VOHI+0x10E`:

- **1**: raw 16-bit PCM.
- **2**: ITU-T G.722 at 64 kbit/s: 16 kHz speech in two sub-bands, one byte for every two samples (six bits for the low band, two for the high band). Every natural voice uses it, at its own rate (Orpheus 2's and OpenOrpheus's at 22050 Hz, where the bands split at 5512 Hz). The tables set up in `0x23409E80` are the standard's; the decoder is `0x2340A660` (`src/audio/g722.c`). Its output filter shifts by 10 where the standard's shifts by 11, so it doubles: an encoder for it halves its input (shifts by 15 where the standard shifts by 14), as `tools/v2audio/v2audio.c` does. The encoder and decoder together delay by 22 samples. The data is stored unit by unit. A unit is one pitch period (`ANLY` below gives its length), and each is preceded by 17 bytes: the 34 samples before it, there to let the decoder settle. The engine resets the decoder, decodes those 34 samples and the unit, and drops the 34. So the size of `PCMW` is exactly the sum over all units of `17 + (length + 1) / 2`, and the data of unit `u` starts at `17 × u` plus the bytes of the units before it (`0x2340E890`). A plain G.722 decode of the whole chunk therefore stutters: every unit's lead-in repeats what came before. Brad has 93,553 units of 157 samples on average, 15.3 minutes of speech: recordings of words, sentences and paragraphs, in running order. `oo_extract` (`tools/extract/extract.c`) decodes them to a WAV file.
- **3, 4**: parametric, a linear predictor and its excitation (`src/synth/lpc.c`). No voice file has them, and the synthesiser never sets its decoder up for them (`0x23409260` would take the predictor's order, the number of pulses and the excitation's method). A unit's frame is, in order: the order's line spectral frequencies, 16-bit each, over 65534 (fractions of the rate); the pulses, two bytes each for encoding 3 and one for encoding 4 (methods 0 and 1 read them as 16-bit values, methods 2 and 3 as signed bytes); their positions, a byte each (255: none); a signed scale; a gain; and a 16-bit noise level. Methods 0 and 1 excite the filter with noise and the pulses, methods 2 and 3 with the frame before, scaled, and the pulses. The decoder keeps a ring of three excitations and smooths each frequency over seven frames (a weighted average, mixed with the value from three frames back). The frequencies are spaced at least 0.001 apart and below 0.499, turned into the predictor through its sum and difference polynomials, and the filter's output goes through a de-emphasis (0.96).
- **5, 6**: silence.
- **7** (OpenOrpheus's own; the original refuses the file): a compact voice's hidden Markov models ("HMM", 1): its decision trees (each half-phoneme's three states' mel-cepstra and aperiodicities with their deltas, the states' durations, each segment's level, and each half's time), their questions and the phonemes' class flags they ask about, in 16-bit words. Block mode 9 speaks them (`src/synth/compact.c`); the layout is in `src/synth/hmm.h`, and `docs/languages.md` has how they are made. A compact voice's `LUNT`, `LCND`, `UHDR`, `FSPC` and `ANLY` are a formant voice's: one blank segment and one unit, as it has no recordings.

`UHDR` entries are 8 bytes (from the loader's size checks).

### `LUNT`, `LCND`, `UHDR`, `FSPC`: each position's segments

As an utterance starts, `LUNT`'s rules choose the recorded segments for its positions (`src/synth/lunt.c`). They have the format of the `.tts` file's rules (below), read over the positions instead of symbols: each position's phoneme is its literal, and the class codes test its class flags (0xE720 a run flagged 0xC000, 0xE723 one flagged 0x800, 0xE724 0x850, 0xE721 0x780 without 0x40, 0xE73C also 0x20, 0xE73A any run flagged 0x780 up to one with 0x40, 0xE72E 0x400, 0xE75E 0x50; a code whose low byte is a digit tests that digit against the low four bits of a position flagged 0x850). The index of two keys (a position's phoneme and the next one's) is tried first, a target two longer; then that of one. A rule's value `v` (its replacement, one word) and the positions it covers come out. Then `e = LCND[v]`; if `LCND[e]` is 0 the position takes the defaults, else `LCND[e + 1]` is an `UHDR` entry: a 16-bit count and, at +4, the first of that many `FSPC` segments, whose bytes +4 to +0x1B each position in turn takes at +0x88 (its join parameters and kind). The next position is the one after those the rule covered.

### The unit search: which candidate each position takes

Then the natural voices choose among a rule's candidates (`src/synth/select.c`): every entry `LCND[e + 1]` to `LCND[e + LCND[e]]` is one, an `UHDR` entry as above. The search keeps paths in a tree, one node per step, and at each step tries every candidate after every path's end, keeping the 20 cheapest new ends; every 10 steps, and after a position of kind 1, 2 or 10 from the third step on, only the 10 cheapest go on. A candidate costs:

- against the positions it covers, segment by segment: the position's seven words from +0x06 against the segment's from +0x1C, weighted by the `PRO` scales;
- against the two positions before it and the two after it (stopping at a boundary, 0xE7FF): the position's eleven words from +0x88 against the parameters (+4) of the two segments before its first and the two after its last, weighted by the `PHO` scales, the nearer counted 66 times and the further 33;
- for its join with a path's end: the 16 words of the last units of that end's candidate's first segment against those of the segment before this candidate's first, a quarter as many as the shorter of the two has (at least one), weighted by the `ANL` scales (signed), averaged. The total is halved when the candidate's first segment is the one after the end's candidate's last.

Each weighted sum is divided by the sum of the `W` words, rounded. A segment with no units (a space, unit -1) stops the walk to the segments around a candidate: the blank segment takes its place. At the end, the cheapest path's segments go into the positions, from +0xA0: the segment, its first unit (+0x2C), its first sample (+0x30: the lengths of all the units before it, at the voice's rate, -1 without units; where the engine finds the unit's data in `PCMW`), the costs, its unit count (+0x34) and its duration (+0x1E).

### `TPIT`, `TSTR`, `TTON`, `TDUR`: prosody tables

As an utterance starts, each word's units get durations by rule and the word an intonation contour from these tables (`src/synth/words.c`, `src/synth/prosody.c`). All are 16-bit words:

- `TPIT`: four records of 8 bytes, one for each tune (how an utterance ends): how far the pitch falls over an utterance longer than 5 s, how far per 1500 ms of a shorter one, the range between the low and high levels, and the point of the last word of a phrase, all in cents (Brad's start -500, -500, 1000, -500).
- `TSTR`: five records of 44 bytes, by the word's stress mark (none, `1`, `2`, `3`, `A`): a flag to stretch the units to the contour, a limit in percent, the level the contour starts at (0 low, 1 middle, 2 high; -1 to keep the previous word's), a word, then for each starting level a count of points (up to five) and five rates in cents a millisecond: each point moves the pitch to the next level up or down at that rate, or for 0 stays, taking an equal share of the word.
- `TTON`: records like `TSTR`'s, chosen instead by the low four bits of the word's first phoneme flagged 0x800 when they are not 0. The voices have one. OpenOrpheus has a second kind of record, of the same size, for its Mandarin (`docs/mandarin.md`), which starts with 0x7A01, where the original's flag is 0 or 1: the pitch and the speed an utterance starting with it starts at, a word, then three lists of five: at each fifth of the word, the tone's own part in cents, and how many thousandths are left of the pitch and of the speed the word started with. In the place of its first record, which no word uses, is how far a question is above a statement, at each tenth of the utterance, starting with 0x7A02 (`src/synth/tones.h`). A third kind is Swedish's two word accents: when the first record starts with 0x7A03, 18 more like it follow, for how strong the word is (marked `1`, marked `A`, the utterance's last) and the syllable's place in its accent (weak, accent 1's or 2's main stress, between that and the second peak, the peak, after). Each has 0x7A03, a count of points, up to five times in thousandths from the vowel's start to the last voiced sound's end, and five pitches in cents (`src/synth/accents.h`). With a count of 1 in the first record they are Norwegian's, 24, with eight places for its accents. A fourth is Cantonese's question, in the place of the first record too: 0x7A04, the pitch its last syllable ends at, in cents, and how far it is on its way there at each fifth of the syllable, in percent (`src/synth/tones.h`, `docs/cantonese.md`).
- `TDUR`: 28 percentages, of which entries 2 to 25 scale a unit's duration by its word's stress and place and the classes of the phonemes around it. A unit's duration is its minimum plus that percentage of what its inherent duration has over its minimum (both from `SPKR`'s second list).

They are shared between the natural and the formant voices of a language, which also share the pitch calculation (`oo_pitch_at`):

- `TPIT`: one table for Brad, Lucy, Anders and the US, Swedish and German formant voices; another for Alan, Carol and the UK formant voice.
- `TDUR`: one per language (US, UK, and Swedish shared with German).
- `TTON`: the same in every voice.
- `TSTR`: two groups, and Carol on her own.

### `ANLY`: the unit table

One 36-byte record per unit (loaded at voice `+0x1A0`):

| Offset | Type | Meaning |
|-------:|------|---------|
| 0x02   | i16 × 15 | The unit's parameters. The engine blends them between neighbouring units and replaces word 13 with the pitch. The defaults it uses without a unit begin 250, 500, 800, 1500: probably the analysis's formant frequencies **?** |
| 0x20   | u16  | Position of the unit in its segment, in samples: the sum of the lengths before it. 0 starts a new segment |
| 0x22   | u16  | Length in samples at the voice's rate. Brad's run from 16 to 382, all even |

A segment is a run of units, a fraction of a second long (Brad has 18,626, half of them under 42 ms). Decoded in file order (`oo_extract`), the segments play as continuous recordings with no pauses: the silences were left out when the database was built.

The rest of the record is not worked out yet.

## `.tts`: language rules

`count` at 0x7C is the number of chunks (19). The directory starts at 0x80 and **offsets are absolute**. The chunk data is not stored in directory order: the `DF**` and `OP**` chunks come first in the file and the `ST**` chunks after them. `OPAN` and `OPGR` point at the same bytes.

Tags: `STAN STGR STTP STSY STPP STPR STBN STAC DFTX DFPH DFPR DFGR OPAN OPGR OPTX OPPP OPBN OPAC OPPR`.

The loader (`0x23425660`) wants the format name `Orpheus`, version 3, a chunk count of 1 to 200 and every one of the tags above. It leaves out any chunk that does not fit in the file (by the size in the header), and reads only the `ST` chunks and four `DF` chunks. The `OP` chunks are the rule tables' class tables, which the `ST` chunks' first offsets lead to: `OPAN` is `STAN`'s and `STGR`'s, `OPTX` `STTP`'s, `OPPP` `STSY`'s and `STPP`'s, and `OPPR`, `OPBN` and `OPAC` their tables'.

`tools/langsrc.py` turns a `.tts` into text and builds it back byte for byte (`docs/languages.md`; the source of every language is in `languages/`). What it takes from the files:

- The chunks are in the file in this order: `DFTX DFPH DFPR DFGR OPAN OPTX OPPP OPBN OPAC OPPR STAN STGR STTP STSY STPP STBN STAC STPR`, each from where the one before ends, padded to 4 bytes with zeros. `OPGR` has `OPAN`'s offset and size. Each size is the chunk's own, but `STPP`'s runs to `STPR`, over `STBN` and `STAC`.
- A `DF` chunk is its kind (0 to 3), a count and the 6-byte entries, padded to 4; `DFGR` is followed by the word 0xFFFF (counted in its size).
- An `OP` chunk is a count, the class codes, padding to 4, an offset for each class from the end of the offsets, then each class's strings in the same order: a 0, the strings each ended by a 0, and a 0; then padding to 4.
- An `ST` chunk is its record of six words, the first index, the second when there is one, the first index's lists of rules, then the second's, padded to 4. An index is its count, its keys, padding to 4 and its offsets. The first index's keys are sorted and each has a list; the second's keys are the symbols its pairs use, sorted. The lists are in no particular order (mostly in their keys' order), each starting where the one before ends.

- `ST..`: a rule table (`oo_rule_table`, `src/text/rules.c` runs it): an index record of six 32-bit words, the first a value and the other five offsets from the start of the file (0 for none). Each of the first three offsets leads to an index: a count n, n sorted 16-bit keys padded to a whole number of words, then 32-bit byte offsets. In the first index the keys are class codes (0xE700 to 0xE7FF) and the offsets lead into what follows the index, to a class's strings: a 0, strings each ended by a 0, an empty one last. In the second the keys are characters and the offsets (0xFFFFFFFF for none) lead into the fourth offset's data, to the list of rules for one symbol; in the third there are n × n offsets, the one for keys k1 then k2 at k2 + k1 × n, into the fifth offset's data, to the rules for two symbols. A list of rules ends with 0xE7FF. A rule is, in 16-bit words: its left context stored backwards, 0xE800 + n1, n1 more symbols of its target (after the one or two that found it), its right context, 0xE800 + n2, and the n2 characters that replace the target. In the contexts and the target a word from 0xE700 to 0xE7FF is a class test (the text class's own, or the first index's strings), and any other word a symbol's code. The value's high 16 bits are 1 where skimming applies (parameters 3 and 19). The voice's `STVA` and `STVP` chunks hold rule tables of the same form.
- `DFTX`, `DFPH`, `DFPR`, `DFGR`: character tables, a 16-bit word, a count at +4 and 6-byte entries from +8 (`DFTX` below).

The `.tts` file is `<engine>\Language\00001\00001.tts`. The language's exception dictionary is the user's: `%APPDATA%\Orpheus\Lexicon\00001.exc` (`%APPDATA%\OpenOrpheus` for OpenOrpheus), which the exceptions editor writes (`OrpExn.dll`'s 0x23804C00; `platform/windows/openoexn/rules.c`). The engine reads it into memory rather than mapping it. The harness's settings have none. In it:

- the common header, 0x7C bytes: the file's length at 0, `OrpheusExns` at +4, the language's number (`00001`) at +0x24, `exn` at +0x34, the words 3 and 6 at +0x74 and +0x76;
- 8 bytes of zeros, then at 0x84 the index's offset, 0, the rules' offset and 0, each from the start of the file;
- the index: a count, then the rules' first characters, sorted, one word each, then (4-byte aligned) for each first character the offset of its rules from the rules' start;
- the rules, a first character's together, in the index's order, ending with 0xE7FF. A rule is the target after its first character, then the replacement, each a word 0xE800 + its length and its characters. 0xE720 before the target's word makes the rule hold only at a word's beginning, 0xE720 before the replacement's only at its end, both the whole word. The editor writes a first character's whole-word rules first, then those at the end, at the beginning and anywhere, each kind in its list's order backwards;
- zeros to a multiple of 4 bytes.

### `DFTX`: character table

This is the language's character set, the table `TTSGetCharSet` filters (`TTSGetCharSet` reads entry +0 and +4 with a stride of 3 WORDs):

| Offset | Type  | Meaning |
|-------:|-------|---------|
| 0      | u32   | 0 in every file seen **?** |
| 4      | u32   | number of entries |
| 8      | entries | 6 bytes each: `u16 char`, `u16 mapped char` **?**, `u16 class flags` |

OpenOrpheus's Mandarin and Cantonese have a flag of its own on every Chinese character, 0x400, which no table of the original's uses: the engine puts a blank between one and a Latin letter beside it (`oo_rules_part_scripts`, `src/text/rules.c`).

The class flags seen so far: `0x0100` for digits, `0x8200` for phrase-ending punctuation (CR, `!`), `0x0200` for space and tab, and `0x00C0`/`0x008C`/… for letters. The table sizes range from 173 entries (US English) to about 20,500 (Chinese, which accepts Chinese characters directly). Characters not in the table are read as spaces. Orpheus 3.06's Brazilian Portuguese table (00055) had no `í`, `ú`, `Í` or `Ú`, although its European Portuguese one (00351) had them; OpenOrpheus's has. `tools/corpus.py check-chars` uses this table.

## `.vcn`: the voice lists

The engine keeps two lists of voices in its settings folder: `InstalledVoices.vcn`, the voices it found in the language folders, and `UserVoices.vcn`, the users' own. Each has an older `.ini` of the same format, read when the `.vcn` will not open and deleted when the `.vcn` is written (`src/engine/voicedata.c`, `oo_voice_list_read` and `oo_voice_list_write`). All numbers are 32-bit, little-endian:

- a count of chunks, 1 to 200;
- a directory of that many entries of 12 bytes: a tag, the chunk's offset from the start of the file and its size. A chunk that does not fit in the file is skipped;
- the chunks. `UNMV` is the number of voices and `UVIX` a word of the list's own. Every other chunk is one column: a value for each voice in turn, 4 bytes each, or a string of a fixed width.

The engine writes the 21 chunks below in this order, from offset 256, and reads a file only when every one of them is there. It lists `VCDP` twice, so every file has that column twice.

| Tag    | Each voice's    | Entry field (`oo_voice_entry`)                            |
|--------|-----------------|-----------------------------------------------------------|
| `UNMV` | (4 bytes, once) | the number of voices                                      |
| `UVIX` | (4 bytes, once) | the list's word at +0x08                                  |
| `VUID` | 4 bytes         | +0x000, its key: unit index and language                  |
| `VLDD` | 4 bytes         | +0x008, its voice file in the cache                       |
| `VSWT` | 4 bytes         | +0x00C                                                    |
| `VBIX` | 4 bytes         | +0x010, its unit in the voice file                        |
| `VFIL` | 42 characters   | +0x014, the voice file, after the languages' folder       |
| `VNAM` | 32 characters   | +0x068, its name                                          |
| `VBNM` | 32 characters   | +0x0A8                                                    |
| `VCSF` | 4 bytes         | +0x0E8, the flags                                         |
| `VCAH`, `VCAT` | 4 bytes | +0x0EC, +0x0F0                                          |
| `VCDP`, `VCIN`, `VCGE`, `VCAG`, `VCHZ`, `VCVC`, `VCPL` | 4 bytes | +0x0F4 to +0x10C, the voice's settings (`oo_shape`) |
| `VCMT` | 4 bytes         | +0x110, its synthesis method: 0 its recorded units, 1 synthesis from analysis, 2 by rule (from the voice's flags 0x10 and 0x20 when it is found) |

Strings are copied to their terminator, however long, in both directions; the writer leaves the rest of a string's slot as its allocator gave it. After a read every entry's users, header and language data are cleared.

At start-up the engine builds both lists (`oo_voice_list_build`). It looks in each installed language's folder (`00001\` and so on) for `*.vcx` files. From a file whose header is `OrpheusUnit` version 3 it takes the voices in turn, at most 8, and stops at the first that belongs to another language. In the formant-only edition it also stops at the first voice flagged 0x10 or 0x20. A voice's `VFIL` is the language's folder and the file's name, `00001\v0.vcx` for instance. If what it found differs from `InstalledVoices.vcn`, it writes the new list there and brings the users' list into line:
- a user's voice is dropped when no installed voice has the same `VBNM` and language;
- an installed voice the users' list lacks is added;
- a voice the users' list has takes the installed one's `VCSF`, `VCAH`, `VCAT` and `VFIL`, and keeps its own other columns.

An empty or missing `UserVoices.vcn` starts as a copy of the installed voices. Both lists are sorted, with the voices flagged 0x1000 first, then by key, and the users' list is written back at every start.

A voice made by a user has a key whose unit index is 0x8000 or more, the next one being `UVIX`. The original's configuration program gives every voice such a key, the installed ones too, whenever a voice is made or edited. OpenOrpheus's keeps every key (`oc_voices_copy`), and `OpenOrpheus.dll` gives an installed voice its own key back in a list where it was lost (`restore_keys`; the hybrid leaves it, as the original does): programs keep a voice by its key, and the NVDA add-on finds the same voice in another language by it.

## `.phm`: phoneme map

This is a CRLF text file with one phoneme per line: `name,code,example`, for example `_AE,a,BAG`. `code` is one byte, and it can be a non-ASCII Latin-1 character (for example `_BX` → 0xA6). The first three lines are the stress marks `+`, `*` and `-`. Not every language has a `.phm`. OpenOrpheus's for Mandarin starts with UTF-8's mark and is in UTF-8, as its codes are above one byte (`docs/mandarin.md`); OpenOExn reads both kinds.
