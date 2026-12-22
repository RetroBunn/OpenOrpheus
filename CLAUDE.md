# OpenOrpheus: working notes

The project is a decompilation of Orpheus TTS 3.06 (`orig/A3s.dll`) into **portable C11** (`src/`).
The rebuilt engine must produce the same audio as the original, sample for sample, on any CPU
and compiler. Once the synthesiser is fully decompiled, improvements are welcome, as long as
the exact mode stays available: `oo_plat_exact_synthesis` (`src/platform.h`) says which, exact in the
hybrid and the test tools, improved in `OpenOrpheus.dll` unless its setting `ExactSynthesis` is not 0
(`docs/standalone.md`): a formant voice's buzz at some pitches and its blurred vowels above 200 Hz (`src/synth/fsynth.c`,
`source_chunks`), its cut peaks and roughness at high pitches (`oo_fs_limit` and `oo_fs_block`, the same file),
its muffled voice when the voicing setting is below 100 (`added_breath`, the same file),
the silence at pitches below 64 Hz (`src/engine/output.c`, `oo_channel_emit`), the clicks where a natural
voice joins two recordings (`src/synth/smooth.c`) and the pauses at punctuation, which did not follow the speed
(`src/synth/utterance.c`, `phrase_pause_at_speed`). Like OpenTV and OpenEVV, the finished engine runs without the
original DLLs: it needs neither `A3s.dll` nor `DNA.dll`, and it has no activation. The hybrid and
the test tools keep running the originals in `orig/`, to compare against. The repo carries
OpenOrpheus's own data, which came from Orpheus 3.06's (`data/NOTICE`), so that OpenOrpheus needs no
install: the voices and phoneme maps in `data/`, and each language's rules as source in
`languages/NNNNN/` (`docs/languages.md`), from which the build makes the `.tts` files. Nothing relies on
comparing them with 3.06's data any more (the user's decision): they are OpenOrpheus's, changed in
place. The exact mode is the engine's: the languages' rules and the voices' defaults are improved with
no original mode for them (the user's decision), as Meridian One improved its languages from version 2
and meant to improve Croatian in version 4; the prosody stays the original's (but for Castilian's
intonation, the user's choice, and Italian's durations, both now Latin American Spanish's). The improvements so far:
Anders's and Carol's default pitch back to Orpheus 2's (`tools/vcx.py`), Orpheus 2's second formant
voices back in every language (`synth2.vcx`, made by `tools/v2voices.py` from `orig_v2/`, which is never
committed), the five natural voices' recordings at Orpheus 2's 22050 Hz inside Orpheus 3's units
(`oo_v2audio`, also from `orig_v2/`), the compact voices Orpheus 4.01 was to bring (hidden Markov models of
each natural voice's sounds and timing, `tools/hmm`, block mode 9, kept in `data/`), Orpheus 1's seven other voices in every
language (Mark to Simon, made by the build from each language's two formant voices with
`tools/v1voices.py`; `orpheus 1/` is never committed), and Croatian made Croatian where it was
English (its rules' o, dž, syllabic r and ije; its voices' vowels and unaspirated stops), and both
Spanishes stressed by their spelling, with their syllables right and alike but for seseo and yeísmo,
and Italian made again (stress, double consonants, open and closed e and o, its voices' sounds and lengths),
and Greek's own part made again (the written accents, glides, sounds, questions, numbers), its English part kept as it was,
and the curly quotes U+2018 and U+2019 read as the straight one in every language (`chars.txt`),
and German's rules for letters made again (stress, vowel lengths, the weak e, compounds) with its voices' vowels and r,
and Dutch's made again (stress, vowel lengths, the weak e, double letters, numbers, prices, dates) with its voices' vowels, h and g,
and Finnish's long vowels and diphthongs one syllable each, its lesser stresses, prices and signs, and its u, y, ö and ä,
and Polish's soft glide no syllable, its voicing, the conditional's stress, numbers and money with the noun agreeing, its e and y, and ą and ę ending in a nasal w,
and Hungarian's letters in context (j after t, d, n and l, voicing, long sounds), its numbers as one word, signs and prices,
and Swedish's stress (loans, prefixes, compounds, common verbs), its common words, numbers, signs and prices, its voices' sounds kept, and its two word accents
(`src/synth/accents.c`, records in the voices' `TTON` made by `tools/swedish.py`, the rules' `)`),
and Norwegian made again (letter rules learnt from the National Library's dictionary, whose order matters: `docs/languages.md`; numbers, signs),
its vowels and its own two accents measured from Oslo speakers (`tools/norwegian.py`, a second list of places in `accents.c`),
and Czech's voicing, words without a vowel, soft ď, ť and ň, prepositions as one word with the next, numbers and signs, its vowels, ch and h,
and Danish's r after a vowel, its vowels in context and common words, and its numbers (it had none), signs and prices,
and Brazilian Portuguese made again whole (í and ú, the stress, open and closed e and o, its sounds, signs and numbers),
and Romanian's ș and ț with a comma below, which were read as spaces,
and European Portuguese made again (the stress, weak vowels, open and closed e and o, its sounds, silent letters, prices, times),
and French's letter rules made again (the links between words, the weak e, numbers, prices, times) with its voices' vowels, r and glides,
and both Englishes' main stress, word lists, titles and numbers (their voices and sounds kept, the user's choice for US English),
and prices at a text's start in both Englishes ($15 was "one five dollars"),
and Hindi, a language of OpenOrpheus's own (`00091`, which Orpheus 3.03 had and later versions dropped, with Raaj
and Priya, on US English), made
from research by `tools/hindi.py` (`docs/hindi.md`: its sources, rules, voices and numbers),
and Mandarin made again from research by `tools/mandarin.py`, a step at a time (the user's wish): its sounds, its
tones, its words, its questions and its numbers, its English kept British (`docs/mandarin.md`);
`docs/languages.md`. README.md's "What's better than the original" lists every improvement and fix for
users: add each new one there. See
README.md for the background and the voice list. The method is in `docs/decompilation.md` and progress
is in `docs/functions.md`.

## Rules

- **Exact output.** Check every decompiled stage against the original DLL with exact
  comparison, not by listening or with a tolerance. If one sample differs, that is a bug.
- **Portable C in `src/`.** No platform headers, no inline assembly, no compiler-specific types.
  Windows-only glue goes in `hybrid/`. Tooling such as the harness may be C++. There is a native
  x64 build too (`cmake --preset x64`), for 64-bit programs such as NVDA, so nothing may assume 32-bit
  pointers: size allocations and element sizes of structs and pointer arrays by their C types, not by
  the original's byte counts (the x86 sizes stay the same; `SIZE` checks in `hybrid/hybrid.c` hold
  them). The portable check builds and runs x64; the corpus runs through the x64 DLL (`docs/nvda.md`).
- **Floating point goes through the x87 model** (`src/fp/x87.h`), never plain `double` arithmetic.
  Mirror the original's instruction sequence: keep register values as `x87_t` and
  memory values as double/float, keep the grouping and operand order, and put `x87_finit()`
  where the original has `finit`. The rules are in `docs/decompilation.md`.
  The one exception is `src/fp/crtmath.c` (the runtime's SSE2 exp/cos). It computes IEEE doubles in
  software (`x87_ieee_add`/`sub`/`mul`), because compilers fuse products into FMAs and MSVC x86 uses
  the x87 for some double operations even with `/arch:SSE2`.
- **Decompile it as it is.** Keep the original's bugs and quirks, including the unfinished
  "synthesis from analysis" path and the low-pitch stall (the exact mode's; `OpenOrpheus.dll` speaks).
  Don't fix behaviour that changes output but as an improvement with the exact mode kept.
  The exception is a crash: anything that makes the engine crash (a text, a parameter, any edge case
  a screen reader might hit, like Eloquence's crash words) can be fixed. First show that the
  original crashes too, so it is not a decompilation error. Every input that doesn't crash must keep
  the original's output exactly. Say what the original does at the fix, in the code and in
  `docs/functions.md`. The user has also had one fix made that changes no sample, only what the API
  reports: a channel muted mid-synthesis stops talking (`oo_channel_reset`). Others like it only
  when the user says so.
- **Mark every decompiled function** with its original address, for example `/* A3s.dll 0x2340B820 */`.
  ImageBase is 0x23400000. Its first statement is a coverage mark, `OO_COVER("name")`
  (`src/common/coverage.h`); branches the corpus might miss get one too.
- **Every change in both widths.** Any change, a language added or improved included, is built and checked for
  32-bit and 64-bit, without exception (the user's rule): both release builds, the same `Language` folder in
  `build/x86/Release` and `build/x64/Release`, and the change tried through both `OpenOrpheus.dll`s. The SAPI
  installer ships the x86 build's voices, the NVDA add-on the x64 build's.
- **Verify every function in the hybrid build** with the full corpus, and check from the call
  counts and coverage marks (`hybrid_calls.tsv`) that it really ran. Compare what the corpus can't
  reach with `orig_compare`. Then record it in `docs/functions.md`.
- **Never commit original files.** That means `orig/`, `orig_v2/`, `orpheus 1/`, IDA databases and audio generated from the original.
  The one exception, decided by the user, is `data/` (and `languages/`): OpenOrpheus's language data
  and voices, which came from Orpheus 3.06's and which OpenOrpheus changes in place.
  `.gitignore` covers them.
- **Capture reference audio the reproducible way.** Use `orpheus_harness` with the fixed
  open time (the default), one process per utterance, every parameter set explicitly,
  and voices chosen by `uid`. The reasons are in `docs/determinism.md`.
- **Never run the original against the real Orpheus settings folder.** The engine rewrites
  `%APPDATA%\Orpheus` every time it starts, and the folder's contents change the output. The harness
  isolates the settings by default; don't pass `--user-settings`.

## Tooling

- Build: `cmake --preset x64` then `cmake --build --preset x64-release` makes the native 64-bit engine
  (`OpenOrpheus.dll` with its data, `OpenOConfig.exe` and `OpenOExn.dll`, the harness, `oo_extract`, `x87_vectors`),
  whose DLL the NVDA add-on carries beside the 32-bit one, for NVDA 2019.3 and later (the user's wish; Python 3.7 until
  2024.1; `platform/nvda`, `python platform/nvda/build_addon.py` after both builds, `docs/nvda.md`), with the 32-bit
  configuration program in NVDA's Tools menu (`globalPlugins/openorpheus.py`).
  `cmake --preset x86` then `cmake --build --preset x86-release` (MSVC x86) makes everything. Its targets are
  `oo_core` (portable engine library), `oo_hybrid.dll`, `OpenOrpheus.dll` (the standalone engine:
  `platform/windows`, `docs/standalone.md`), `OpenOConfig.exe` (its configuration program,
  `platform/windows/openoconfig`), `OpenOExn.dll` (its exceptions editor, `platform/windows/openoexn`), `orpheus_harness`, `x87_hw_test`,
  `crt_compare` (`crt_compare.exe orig\A3s.dll`), `orig_compare` (`orig_compare.exe orig\A3s.dll [rounds [test]]`:
  decompiled functions side by side with the original's, on random inputs), `x87_vectors`,
  `oo_extract` (`oo_extract voice.vcx out.wav`: a natural voice's recordings as a WAV; write it under
  `tests/output/`, never commit it) and `oo_v2audio` (`oo_v2audio voice.vcx orpheus2-voice.vcx out.vcx`:
  a natural voice at 16000 Hz given Orpheus 2's 22050 Hz recordings of it, `docs/languages.md`;
  `--check voice.vcx` tests its G.722 encoder against the engine's decoder).
- The compact voices (`tools/hmm`, `docs/languages.md`): `python tools/hmm/voices.py collect|make|calibrate NAME|all
  WORK` holds the five's settings (each one's level share and gain, which `calibrate` measures against its natural
  voice through the engine) and runs the two below. `python tools/hmm/voice.py NATURAL.vcx CHARS.txt FORMANT.vcx
  OUT.vcx --timing TSV` makes one from its natural voice (WORLD and SPTK through pyworld and pysptk, numpy, scipy;
  about two minutes; `--reuse` keeps its work folder's models when only the export changes, `--sharpen` 0.5 and
  `--cap` 1.5 the user's choice), into `data/Language/NNNNN/<voice>Compact.vcx`, which is committed (the build does
  not make them). TSV is the natural voice's timing, `python tools/hmm/timing.py collect HARNESS DLL UID SENTENCES
  OUT.tsv`: the voice speaks `tools/hmm/sentences.txt` (Swedish: `sentences_sv.txt`) clause by clause at several
  speeds through the harness's `--ttp`, about half an hour a voice, 14 at a time; it resumes where it stopped.
  Collect from a copy of the DLL and harness, or the build cannot link them meanwhile. `tools/hmm/tables.py` writes
  `src/synth/hmmtab.c`.
- SAPI 5 voices (`platform/sapi`, `docs/sapi.md`): `OpenOrpheusSAPI5.dll` at both widths, a COM server on Panthera
  Speech's adapter (MIT, `platform/sapi/NOTICE`), beside `OpenOrpheus.dll`, which it loads by full path. Its names
  must never be Meridian One's (their SAPI 5 server's class ids, files and `M1C_` tokens are listed in docs/sapi.md):
  the user's rule, so that both can be installed. Vendor RetroBunn, names "OpenOrpheus Brad (US English)",
  tokens `OpenOrpheus_<uid>`. `sapi_test.exe <folder of the DLLs> <scratch folder>` tests it at either width
  without installing anything (the engine kept from the user's settings, registration below a test key, Windows'
  own SAPI through a class registered in the process only). The installer is `platform/sapi/installer.iss`, for
  Inno Setup 7 (`C:\Program Files\Inno Setup 7\ISCC.exe`), into `build/sapi`; running it registers voices for the
  whole machine, so it is the user's to run. Its page of languages (per language, the user's choice, as in OpenTV's
  installer) decides which are registered (`Languages` in `HKLM\SOFTWARE\OpenOrpheus`); every language's files are
  installed, because the engine drops a missing language's voices from the user's saved list, which the NVDA add-on
  shares. A new language needs its line in `installer.iss`, or the installer does not build. Everything is built
  with the C runtime linked in.
- Portable check: `bash tools/portable_check.sh`. It compiles every `src/` file with GCC x64 under strict warnings,
  builds `x87_vectors` with two flag sets (including `-O3 -march=native -ffp-contract=fast`), and compares the
  hashes with the MSVC build (x87 model, exp/cos, integer helpers, resampler, fades, G.722). With `orig/`
  present it also compares both builds of `oo_extract` on Brad. Run it after every change to `src/`.
- `build/x86/tools/harness/Release/orpheus_harness.exe --dll orig\A3s.dll --list` lists
  languages, voices and parameters. `--voice-uid UID --text ... --out x.wav [--hybrid oo_hybrid.dll]`
  captures the exact PCM; `--ttp` also writes `TTSTTP`'s, `TTSGetPros`'s and `TTSGetUnits`'s
  results, and `--pts` speaks through `TTSTTP` and `TTSPTS` instead of `TTSSpeak`. `--text-file in.txt --out
  out.tsv --ttp-lines` speaks nothing and writes each line's phonemes and prosody (20,000 words in half a
  second; with `--ttp` durations too): for checking a language's rules against a word list. `--play` speaks
  aloud through the internal audio device instead (audio method 0) and prints the talking state and
  index marks as they come, `--stop-after MS` with a `TTSMute`. `--reg NAME=VALUE` gives
  `OpenOrpheus.dll`'s settings key (`HKCU\Software\OpenOrpheus`) a value, in a registry hive of the
  run's own; otherwise the harness makes that key read as missing. `orig/DNA.dll` is the original's activation library.
- Corpus: `python tools/corpus.py run --dll orig/A3s.dll [--hybrid build/x86/Release/oo_hybrid.dll] --out <dir>`
  (for the 64-bit DLL add `--harness` with the absolute path of `build/x64/tools/harness/Release/orpheus_harness.exe`),
  then `python tools/corpus.py compare tests/reference.tsv <dir>`. 320 cases take about 2 to 3 minutes.
  With `--hybrid` the run also writes `hybrid_calls.tsv` and lists the coverage marks no case reached.
  `--reg ExactSynthesis=1` runs `OpenOrpheus.dll` with the original's synthesis (any `--reg NAME=VALUE`
  goes to the harness for every case); without it, its improvements.
- IDA scripts in `tools/ida/`:
  - `disasm.py`: disassembly, with `--depth` and `--lib`. Use it for anything x87.
  - `decompile.py`: Hex-Rays output.
  - `find_insns.py`: regex search over the disassembly.
  - `fp_census.py`: counts x87 and SSE instructions.
  - `reg_assumptions.py`: finds callers that expect a callee to leave `eax`/`ecx`/`edx` unchanged.
    Run it on every function before patching it (`docs/decompilation.md`).

  Write their output to a scratch folder, never into the repo.
- IDA Pro 9.3: `C:\Program Files\IDA Professional 9.3\`. Run headless as
  `idat.exe -A -S"script.py args" <copy-of-dll>`. Run it on a copy outside `orig/`, because
  IDA writes its database next to the input. The user also works in IDA interactively.
- `tools/peinfo.py` dumps the PE headers, exports and imports. `tools/chunks.py` dumps the
  directory of `.vcx` and `.tts` files.
- `tools/vcn.py` lists the engine's voice lists (`.vcn`) and sets a voice's column in one, such as its
  synthesis method (`VCMT`). Only on lists the harness wrote in a settings folder of its own.
- `tools/extract_data.py orig/A3s.dll src/engine/data.c` writes the original's constant data (the
  default source and tracks, the unit search's block with the product's defaults, the prompts' English
  texts) as C, for the standalone engine (`OpenOrpheus.dll`, which needs no A3s.dll); `orig_compare`'s
  `data` test checks it against the original's memory.
- `tools/langsrc.py`: a language's rule file as source and back (`extract`, `build`); `check` builds
  each language, writes it out as source again and builds that, and finds both the same (run it after
  any change to `languages/` or the tool); `install` is the build's step (target `OpenOrpheusData`) that
  puts `data/` beside OpenOrpheus.dll with each `.tts` built from `languages/`, and Orpheus 1's other voices
  (`tools/v1voices.py`: a table of settings on each language's two formant voices; ids `LLLL4001` to `LLLL4008`).
  `tools/vcx.py show|set FILE pitch 110` reads and changes a voice file's header, keeping its checksum.
  `tools/phonemes.py` changes a language's phonemes in its table and its formant voices' speaker data:
  `add CODE SYMBOL FLAGS LIKE` (a new phoneme sounding as LIKE: Croatian's syllabic r, `@`), `units CODE
  SYMBOL N` (only its first N units: a stop without aspiration), `formants CODE VOICE SYMBOL F1 F2 [UNIT]` (a
  vowel's targets in one voice, or a diphthong's second unit's), `track CODE SYMBOL TRACK VALUE` (one track's target in all a phoneme's
  units: the jota unvoiced, track 12), `glide CODE SYMBOL UNIT LIKE` (one of a phoneme's units with a record of its
  own, added after the others: LIKE's, with the band levels and voicing of the phoneme's first unit; Polish's ą and ę
  ending in a nasal w), `join CODE SYMBOL LIKE...` (the units of several phonemes: Czech's ť), `own CODE SYMBOL` (records of its
  own, no longer shared) and `length CODE SYMBOL UNIT LENGTH SHORTEST`. The notation (Elovitz's letter-to-sound rules,
  `left[target]right = "replacement"`, classes in braces) is in `docs/languages.md`.
- `tools/hindi.py write` writes Hindi's parts of `languages/00091` (Devanagari, the schwa rules, syllables,
  stress, function words, numbers; the rest of the folder is US English's, the user's choice) and makes its voices
  in `data/Language/00091` from US English's Synthetic Dave, with Hindi's melody, from the tables in it,
  each number with its source (`docs/hindi.md`); run `tools/langsrc.py check` after it. `tools/vcx.py set` also
  sets a voice's name, uid, language, flags and date, for a voice made from another's.
- `tools/mandarin.py write FOLDER` writes Mandarin's readings by word and by character (`languages/00086`; with
  `tools/mandarin_words.py`, from CC-CEDICT, Unihan and two more files in FOLDER, which the repo does not carry: the
  words make `sttp.rules` CC BY-SA 4.0, the user's choice; its numbers, dates, money and signs from
  `tools/mandarin_numbers.py`, after CLDR), its sounds and its tones (`data/Language/00086`) with their
  changes beside each other (`stpp.rules`), from the tables in it, each with its source (`docs/mandarin.md`);
  English's phonemes there are left as they are. `tools/mandarin.py tones` compares the tones with the speakers' curves.
  The tones' records are OpenOrpheus's own kind (`src/synth/tones.c`), which no voice of the original's has. Run `tools/langsrc.py
  check` after it.
- `tools/extract_dialogs.py oconfig orig/oconfig.exe platform/windows/openoconfig/dialogs.rc` writes the
  original configuration program's dialogs as resource source for `OpenOConfig.exe` (`orpexn
  orig/OrpExn.dll platform/windows/openoexn/dialogs.rc` the exceptions editor's, with its menu and keys;
  `prompts orig/OrpExn.dll platform/windows/openoexn/prompts.c` its English texts); `--check oconfig
  orig/oconfig.exe build/x86/Release/OpenOConfig.exe` (or `--check orpexn orig/OrpExn.dll
  build/x86/Release/OpenOExn.dll`) compares the built program's resources with the original's, byte
  for byte, but for OpenOConfig's Audio and Advanced pages, OpenOrpheus's own (`pages.rc`), which it names.

## Known structure

- About 1,189 functions, of which IDA matches 445 to library code (the VC8 C runtime is built in).
- There are two export families, `TTSxxx` and the `TTS_xxx` wrappers. `TTSTTP` (text to phonemes)
  and `TTSPTS` (phonemes to speech) let the two halves be tested separately.
  The API, the callback and the parameter numbers are in `docs/api.md`.
- The CRT's `qsort` and `wcstoul` are ported from the original's own code (`src/common/crt.c`): the
  order `qsort` leaves equal elements in and what `wcstoul` reads (other scripts' digits, spaces) are
  the original's, not the host's.
- The CRT's `exp`, `cos` and `pow` take the SSE2 "pentium4" path (`ceil` is exact either way), while `sqrt`
  uses the x87 `fsqrt` and
  rounds its result to double unless the control word is the default (`oo_crt_sqrt`,
  `docs/decompilation.md`). Check floating-point code at all three precisions: the engine thread
  runs at 64 bits after its first `finit`.
- The biquad filter class (`src/audio/biquad.c`) is used throughout synthesis, not only for tone.
- The resampler (`src/audio/resample.c`, with its set-up and ten 25-tap prototype filters) converts by the
  nearest L/M with factors up to 11: pauses and
  sound effects from 11025 Hz as 2/1, and 3.06's natural voices from 16000 Hz as 11/8, so they come
  out at 22000 Hz rather than 22050 Hz. OpenOrpheus's natural voices are 22050 Hz (Orpheus 2's
  recordings), which at the default rate it copies unchanged.
- A block of units is one pitch period. Before each block, `src/synth/prosody.c` chooses the unit,
  blends the parameters of two units, computes the pitch (intonation contour within the speaker's
  range, parameters 1 and 17, 32 to 640 Hz) and the level. The synthesiser's cursor is
  `&positions[pos]` (records at +0x12E04).
- Block mode 8 (`src/synth/formant.c`, the formant voices) also makes one pitch period per block. Its
  15 parameter words come from 13 tracks (attack, hold, release; `oo_tracks` at synth +0x00) and the
  pitch; the voice settings adjust them and the formant synthesiser (`src/synth/fsynth.c`, the
  object at channel +0x3C, decompiled from constructor to destructor) turns them into samples, in chunks of 10 samples, from a glottal pulse (the voice's source
  entries), a noise table and eight bands.
- An utterance's preparation is decompiled (`src/synth/synth.c`, `src/synth/prosody.c`): taking
  the next utterance's symbols from the unit queue into the synthesiser's slots, the pitch's
  sentence state from its last symbol, each position's segments from the voice's LUNT rules
  (`src/synth/lunt.c`, the text half's rule format read over positions), two positions to a phoneme
  for the voices with flag 0x100, the positions' levels, and the start of its synthesis
  (`src/synth/cursor.c`: the cursor, each position's timing and the stretch of units its seek goes
  through). The step from unit to unit and position to position after each block is there too, with
  the formant voices' tracks it plans (`src/synth/formant.c`, from the units' SPKR records), and each
  word's units' durations by rule and its intonation contour (`src/synth/words.c`, from TDUR, TSTR,
  TTON and TPIT; `docs/formats.md`), read from the slots a word at a time with their events (the
  queued parameter changes, pauses and sounds, voice changes, index marks, balance) and made into
  positions with their pitch (`src/synth/utterance.c`, `oo_synth_build_positions`), and the natural
  voices' unit selection (`src/synth/select.c`, `oo_synth_select_units`): a search over the candidate
  segments each position's rule names, which keeps its paths in a tree, one for the whole engine, so
  not safe for two channels at once. The search reads the bytes around the original's blank segment
  (0x23451E38), so its constants are one block of the original's `.data` (`oo_global_no_params` and
  the rest in `src/engine/pending.h`). The runtime's `log10` is only ever taken of 16384 and 200: two
  constants (`oo_crt_log10_const`).
- Block mode 1 (`src/synth/units.c`) works out which units cover a block, takes them from a cache of
  decoded units or decodes them (G.722, `src/audio/g722.c`; a unit is one pitch period, stored with a
  17-byte lead-in, see `docs/formats.md`), resamples them with the flush mode,
  and joins blocks with fades, linear or from a 200-point Hamming window (0.54 + 0.46 cos, scaled to
  15170, built at start-up by `oo_window_build`), and an overlap-add (`src/audio/fade.c`).
  The formant voices' original generator uses the same fades and overlap-add.
- Closing a channel (`oo_channel_destroy`, `src/engine/lifecycle.c`) is decompiled with every
  destructor it reaches: the text classes (`src/text/symbols.c`), the sound effects, the resampler,
  the synthesiser and its decoder (`src/synth/synth.c`), the formant synthesiser, the growable
  buffer and list (`src/common/buffer.c`), and the release of a voice and its files
  (`src/engine/voicedata.c`). The engine keeps three caches of 68 files (voice files, the
  languages' .tts files and the user's .exc lexicons), mapped into memory, and a voice list.
  Choosing a voice and loading it and its files is decompiled too (`oo_voice_lookup`,
  `src/engine/voicedata.c`), with the readers of voice files and language files
  (`src/engine/voicefile.c`, the voice header and the language data), and the list of installed
  languages the engine thread makes (`oo_language_list_build`), and the voice list it makes at start-up
  and lets go at shut-down (`oo_voice_list_build`, `oo_voice_list_end`): the voices found in the language
  folders (`oo_voice_list_scan`), the users' list (`UserVoices.vcn`, where custom voices live) kept to
  them, both lists written back to the settings folder (`docs/formats.md`). So are the engine's settings
  at start-up (`src/engine/settings.c`): its folders, and the settings record (output rate, sound
  effects' volume, audio device) checked against the devices the original's audio libraries list. The
  original never sets its settings key's name, so it reads `HKEY_CURRENT_USER` itself and keeps its
  defaults (`docs/determinism.md`). OpenOrpheus's own registry keys, settings folders and window names
  must differ from those of Meridian-One's and Dolphin's Orpheus: `src/` never names them, the platform
  layer does (the hybrid keeps the original's).
- Opening a channel (`oo_channel_init`, `src/engine/lifecycle.c`, from `TTSOpen`) is decompiled: the
  parameters, the sound effects, the unit queue, the synthesiser, the formant synthesiser, the effects'
  resampler and buffers, the wave format and the channel's lock, then its set-up, with the text
  objects: the input (a TEXTS object) and two queues of 13 stages (`src/text/symbols.c`).
- The text half is built on five C++ classes: ISYMBOL and the four built on it, TEXTS, GRAMMAR,
  PHONEME and PROSODY (`src/text/symbols.h`). Each object holds an array of 20-byte symbols
  (`oo_sym`) and runs one of the language's rule tables. Their virtual methods go through the
  object's first word, the original's method table: the C code keeps it and dispatches on it
  (`oo_global_vtable`, `docs/decompilation.md`). The constructors, all the virtual methods
  (`src/text/classes.c`: the class tests that move a cursor over the symbols, room, copying from
  the stage before, characters to symbols through the class's character table) and the rule
  interpreter (`src/text/rules.c`: a table's three indexes, rules split at markers of 0xE800 + n and
  matched with the class tests, the stages between the queue's objects; the format is in
  `docs/formats.md`) are decompiled, with the queue's pump (`src/text/queue.c`: once a tick, the
  input's next clause through the 13 stages and the phonemes to the unit queue) and the text API
  (`src/engine/api.c`: `TTSSpeak`, `TTSAppendInContext`, `TTSSpeakAppend` and `TTSTTP`, with the
  text input in `src/text/input.c`). `api.c` also has 16 smaller exports (`TTSMute`,
  `TTSReadStatus`, the parameter, format, method and status functions, `TTSGetVoices`,
  `TTSGetCharSet`), `TTSStartUp`, `TTSOpen`, `TTSClose`, `TTSCloseDown`, `TTSPTS`, `TTSGetUnits`,
  `TTSGetPros`, `TTSVersion`, `TTSGetLangs`, `TTSConfig`, `TTSDialog`, and all the SDK's `TTS_`
  wrappers (`oo_sdk_...`): every export is decompiled. Their `__try`/`__except` goes
  through `oo_plat_guarded`, their debugger checks through `oo_plat_debugger_seen` and
  `oo_plat_refuse_debugger`, and the configuration program through `oo_plat_config_...`
  (`src/platform.h`). The engine thread and its start are decompiled (`src/engine/engine.c`): the
  start launches the thread, waits for it to read its settings and makes the voice list; the thread
  waits on its events and messages and ticks the channels every 25 ms (5 while one talks). Its windows,
  events and message queue go through `src/platform.h`, and so do the original's licence checks, as
  hooks only the hybrid fills: the licensing system is not modelled, and OpenOrpheus runs as the
  activated original (state 3). The hybrid runs the original configuration program, `Oconfig.exe`;
  OpenOrpheus's port of it is `OpenOConfig.exe` (`platform/windows/openoconfig`, from oconfig.exe,
  ImageBase 0x23100000), with its window's class and title `OpenOConfig`, not `OCONFIG`, so that it
  never clashes with a commercial release installed beside it: its dialogs are the original's
  (`tools/extract_dialogs.py`), its five pages (About, Audio, Languages, Advanced, Voices) and Edit
  Voice are ported, the Audio and Advanced pages made OpenOrpheus's own (`pages.rc`); no Activation page. Its exceptions editor, `OrpExn.dll` (ImageBase 0x23800000), is
  `OpenOExn.dll` (`platform/windows/openoexn`): its dialogs, menu and keys the original's, its previews
  on the engine's own audio device (the user's choice), the `.exc` it writes read by the original
  engine and OpenOrpheus alike (`docs/formats.md`). Like the original,
  which carries its own copy of the engine's voice-list code, it compiles `src/engine/voicedata.c`
  over a state of its own (`openoconfig/state.c`), with the plain Win32 hooks it shares with the
  engine (`platform/windows/win32.c`). The engine's messages (its prompts, `src/engine/prompts.c`) come from
  `orpNNNNN.ini` in its folder, the number from the user's locale (a country's telephone code, 44 by
  default), and the file is made from the original's English texts when it is missing; the texts stay
  the original's data (`oo_global_prompts`). The install description (`TTSGetInstallDesc`'s record,
  `src/engine/install.c`) is set up and given its product's details in C, inside the original's licence
  check in the hybrid; OpenOrpheus's own platforms fill it as an activated copy's
  (`oo_install_desc_activated`), reading no installer's registry key.
- The list (`oo_list`, `src/common/buffer.c`) is a queue of fixed-size elements in blocks: the
  unit queue and the text objects use it.
- The synthesiser's constructor (`oo_synth_init`, `src/synth/synth.c`) is decompiled with what it
  builds: 504 slots, the pitch table, 500 contours, the unit decoder (a G.722 encoder's and decoder's
  states), the tracks, a list, two helpers, the resampler, three short histories, and 504 staged
  positions beside the 1004 current ones. Its voice comes from the voice list (`oo_voice_lookup`).
- Sound effects (`src/engine/sfx.c`): effect 0 is a silence (pauses play it), effect 1 a beep the
  engine makes with five resonators, then `beep01.wav` up to the first missing `beepNN.wav` in the
  engine's `SFX` folder (an install has 30), mapped into memory through `src/platform.h`. Screen
  readers use them, SuperNova and SAM for instance to mark capital letters with a sound chosen in
  their control panel, a holdover from that era; the SAPI version hardly uses them. OpenOrpheus
  carries none of the WAVs, so it has the silence and the beep (parameter 13's range is 0 to 0).
- No original function is called from C any more: `src/engine/pending.h` holds only the original's data
  (its globals, constant tables and texts), which the hybrid takes from the original's memory. For the
  standalone engine (`OpenOrpheus.dll`) the state is one `oo_engine_state` (`src/engine/state.c`: built
  as the original's runtime builds its globals when the engine is loaded, let go of as it is unloaded)
  behind the same accessors (`src/engine/globals.c`, not part of `oo_core`), and the constants are
  `src/engine/data.c`.
- Blocks are produced in one of nine modes (`src/engine/block.h`), chosen from the voice's synthesis
  method and recording encoding. The corpus covers mode 1 (natural voices), mode 8 (formant voices),
  mode 0 (the sound-effect path, which pauses also go through) and modes 5 to 7, synthesis from
  analysis (`src/synth/analysis.c`): only a voice list asks for it (a voice's method 1), so the
  corpus's `analysis` group starts from a settings folder of its own made with `tools/vcn.py`.
  Modes 2 to 4 (the parametric encodings 3 and 4, which no voice has: `src/synth/parametric.c`, with
  their decoder in `src/synth/lpc.c`) are only compared. OpenOrpheus adds mode 9, its own: the compact
  voices (`src/synth/compact.c`, the models and the utterance's preparation in `src/synth/hmm.c`, the vocoder in
  `src/synth/hmmvoc.c`; recording encoding 7, which the original refuses; integers only): the formant voices' empty
  unit tables, so their positions go by time (no `oo_units_choose`), each half the time the models' timing tree
  gives it, set as the utterance starts (`oo_compact_new_utterance`, after `oo_synth_levels` in the pump and
  `run_utterance`), the tracks by MLPG, each block one pitch period at the engine's pitch and level. Speech units
  are their one method (their flags 0x110; `oo_synth_set_voice` gives a compact voice method 0 whatever its list
  says). Nothing the original can load reaches it, so the exact mode is untouched.
- The channel object (0x3830 bytes) is defined in `src/engine/channel.h`: partially, with the named
  fields at the original offsets, checked by `hybrid/hybrid.c`. Anything that touches the operating
  system goes through `src/platform.h`, implemented in `hybrid/` and `platform/null.c`: including the
  clock that seeds `rand()` (the hybrid keeps the original's `time()`, which the harness fixes),
  `operator new`, `malloc`, `realloc` and `free` (the hybrid uses the original's heap), files,
  the channel's lock (a semaphore), the voice data's lock, and the internal audio device's library.
  The engine's side of that device is C (`src/engine/device.c`): it loads the settings' output type's
  library (the original's `OrpABF.dll` for Wave Out, the default, or `OrpDSF.dll` for DirectSound,
  falling back to Wave Out's), checks it is version 2, and opens it at the settings' rate (the rate
  the engine delivers at, which the control panel sets; the voices' own rates stay internal). The
  built-in wave-out mixer is vestigial: nothing ever gives it an owner, so it answers 19 to every
  channel. `OpenOrpheus.dll`'s device is `platform/windows/audio.c`, one for both output types, on
  WASAPI, doing what `OrpABF.dll` 3.06 does (its ring, balance, index marks and status;
  `docs/standalone.md`). Its drivers' lists (`platform/windows/devicelist.c`) give the default device
  first, as "Default output device", then the active output devices by their Windows names; it plays
  on the one the settings name (`HKCU\Software\OpenOrpheus`). A `Sample Rate` of 44100 is OpenOrpheus's own (the user's
  choice; 22050 stays the default): the engine synthesises at 22050 Hz and each output buffer is doubled as it is
  delivered (`src/engine/doubled.c`, `src/audio/upsample.c`, integers only; `oo_engine_rate`, `oo_output_factor`), the
  channel's buffers being the original's; with `ExactSynthesis` it plays as 22050. OpenOConfig's Audio and Advanced pages
  are OpenOrpheus's own (`platform/windows/openoconfig/pages.rc`, the user's choice): Audio holds the output
  device and the sample rate, WASAPI being the one output method (no list of them, nor the original's Wave
  Out and DirectSound), and Advanced the speech options. Its rates are the original's four and 44100 Hz.
- The original's activation goes through `DNA.dll`, which is in `orig/`. The standalone engine has none.
- The SDK help is `orig/OrpheusSDK.chm`. It documents the `TTS_` API, but not the numeric constants.
- Data formats are in `docs/formats.md`.
