# Reference corpus

`corpus/corpus.toml` defines 320 test cases. `reference.tsv` holds hashes of the original engine's output for every case. A rebuilt engine passes a case when every hash matches exactly.

## Running

Build the harness first (`cmake --preset x86`, then `cmake --build --preset x86-release`). Then:

```
python tools/corpus.py run --dll orig/A3s.dll --out tests/golden     # reference outputs (needs the original)
python tools/corpus.py run --dll path/to/ours.dll --out tests/output/ours
python tools/corpus.py compare tests/reference.tsv tests/output/ours  # hashes only
python tools/corpus.py compare tests/golden tests/output/ours         # also locates the first differing sample
```

`--only "lang.*"` (a glob on case ids, may repeat) runs a subset, and `--jobs N` sets how many run in parallel. With `--hybrid`, the run also adds up the hybrid's call counts and coverage marks into `hybrid_calls.tsv` and lists the marks no case reached (`docs/decompilation.md`). `python tools/corpus.py check-chars` checks every text against its language's character table, and `list` prints the expanded cases.

Each case runs in its own harness process. It uses the fixed open time, an empty settings folder, and every parameter set explicitly; `docs/determinism.md` explains why. For each case the run writes:

- `<id>.wav`: the PCM, 16-bit mono.
- `<id>.wav.txt`: status, format, the parameters applied, the parameters afterwards, and the index marks.
- `<id>.wav.ttp.txt`: the `TTSTTP` grammar, phoneme and prosody strings for the same text and parameters, so the text half of the engine can be checked on its own.
- `<id>.input.txt`: the text.

`tests/golden/` and `tests/output/` are git-ignored. Only the hashes are committed.

## On Linux

`cmake --preset linux` and `cmake --build --preset linux` make the harness for Linux too, with the same options and files, so the same `corpus.py` runs there with `--harness build/linux/orpheus_harness --dll build/linux/libopenorpheus.so`. Its output is compared with a run of `OpenOrpheus.dll` on Windows, folder against folder: every case must be identical.

`ctest --test-dir build/linux` runs the tests of Speech Dispatcher's module: `unit/speechd_test.c` (languages, voices and the reading of its messages) and `speechd_module.py`, which runs the module on its pipes as the server does.

## What `reference.tsv` compares

One row per case: `status` (`ok`, or `stalled`, see below), `rate`, `samples`, and SHA-256 of the PCM data, of the index-mark list, and of the `TTSTTP` output file.

The reference was produced with the engine's `Sample Rate` setting at 22050 Hz. A second full run with different parallelism (4 and 8 jobs) gave identical results for all 283 cases of the first version. Cases added later are recorded with `run --merge` and re-run once to confirm they reproduce (the 6 volume cases of 2026-12-07 did).

## Coverage

- `lang.*`: every installed language with its formant voice, plus the Swedish natural voice. Each language has a greeting sentence and a sentence with numbers and a time.
- `en-us.*`: 27 US English texts covering numbers, dates, times, currency, abbreviations, acronyms, punctuation, homographs, symbols, unknown characters, line breaks, single letters and words, and a long paragraph. Each is spoken by the formant voice and both natural voices.
- `en-gb.*`: 7 UK English texts on all three UK voices.
- `param.*`, `param-natural.*`, `param-extreme.*`: sweeps of speed, pitch, volume (including 0, 25, 50 and 100, which take their own paths in the output stage), balance, bass, treble, word and phrase pauses, prosody scale and exceptions.
- `spelling.*`, `skim.*`, `anomalies.*`: those modes.
- `inline.*`: parameters that change part-way through the text: index marks, speed, pitch, volume, tone, inserted pauses, word pause, spelling, a voice switch and a language switch.

## Known behaviour of the original

- **Low pitch stalls.** With the pitch base below a voice-dependent limit, the engine reports "talking" forever and produces no audio. The limit is 63 Hz for the US formant voice and 64 Hz for Brad. The CPU stays idle. The harness reports this as `stalled` (exit code 8) after 10 seconds without audio. Cases `param.s.pitch-{50,62,63,64}.*` pin down the limits. `OpenOrpheus.dll` speaks in all of them, and in the stalled `analysis.*` cases, unless it runs with `--reg ExactSynthesis=1` (`docs/standalone.md` says why the original stalls).
- **Missing characters in Brazilian Portuguese.** Its character table has no í or ú, so they are read as spaces. `lang.greeting.pt-br` ("Brasília") covers this.
- **Unknown characters** (☺, ♫ in `en-us.unknown`) are read as spaces, as the SDK says.
- **A busy channel.** `TTSReadStatus` waits only 50 ms for the channel's lock and returns `TTS_FAIL` when the engine thread holds it longer. That happens with the hybrid's formant voices on a slow machine (or one saving power), whose C synthesiser runs on the x87 model. The harness then polls again, until its timeout: the speech itself is not affected.

## Not covered yet

- Synthesis from analysis: no factory voice uses that method. Covering it needs a prepared voice table in the harness's settings folder.
- Output sample rates other than 22050 Hz. The rate comes from the registry, which the harness doesn't change. So only two conversions run: 11025 Hz to 22050 Hz (sound effects and pauses) and 16000 Hz to 22050 Hz (natural voices). `orig_compare` covers the resampler's other paths.
- Sound effects: the engine loads `orig/SFX/beep01.wav` to `beep30.wav` when a channel opens (as effects 2 to 31, after a silence and a built-in beep), but no corpus text plays one. Only pauses, which are queued as short silent effects, run through the sound-effect source. Effects longer than one output block are covered by `orig_compare`.
- `TTSAppend`, `TTSAppendInContext`, `TTSPTS`, `TTSGetPros`, `TTSGetUnits` and the internal audio method: the harness only uses `TTSSpeak` with the callback method, plus `TTSTTP`.
- In block mode 1, the unit filter (voice flag 0x2) and voices without units (flag 0x10 clear): no factory voice has them.
- Block modes 2 to 7: parametric speech units, synthesis from analysis, and the hand-overs to sound effects. No factory voice uses them. Covering them needs a prepared voice table (like synthesis from analysis above) or a parametric voice file.
- The built-in wave-out mixer path of the output stage (silence padding when speech stops, mixer stop on new speech). It only runs for the channel that owns the sound device, whose output goes to the sound card and can't be captured.
- Running several utterances in one process. Formant voices carry their random state over from one utterance to the next.
