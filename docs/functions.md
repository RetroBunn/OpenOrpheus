# Decompiled functions

"Verified" means the full corpus matches `tests/reference.tsv` with the function patched into the original (`--hybrid`), and the original really calls it there. Call counts are for one US English sentence on Synthetic Dave. Since the pump is in C, the functions it calls run from C too, so their patched entries show few or no calls: they are verified through `oo_channel_tick`.

"Compared" means the corpus doesn't reach the function (or part of it), and `orig_compare` runs it side by side with the original's code on random inputs instead, with identical results (`docs/decompilation.md`). From the sound-effect source on, the counts are over the whole corpus (`hybrid_calls.tsv`, which also counts calls from C through the coverage marks).

No original function is called from the C any more; `src/engine/pending.h` holds only the original's data.

What is not decompiled, on purpose. Of A3s.dll's 1,189 functions, IDA matches 445 to the VC8 C runtime; of the other 744, six are thunks and 641 are decompiled (their addresses are in `src/`), and the four below the line are too. The rest:

- 61 functions (13 KB) of the licensing, which OpenOrpheus does not model (it runs as the activated original): the reader of the installer's record in the registry, `DNA.dll`'s loading and calls, the evaluation's timers and its "Timed Out" and "Evaluation Expired" states, the licence's state hidden in the registry and its hash (0x23428F90), and the checks for a debugger (SoftICE, `IsDebuggerPresent`). Their place in the engine is a platform hook each, which only the hybrid fills.
- 32 pieces of the runtime IDA did not match (its exception classes' destructors, pointer encoding, `strtold`, its error messages), and the runtime's loader of `unicows.dll` (0x23405D60), the Unicode layer for Windows 98.
- Covered under other names: 0x23419100 and 0x23419160 (`one_with` in `src/text/classes.c`) and 0x23406A40 (the `swprintf` behind `oo_channel_flush`'s debug message, written inline).

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|------:|
| 0x23401500 | `oo_biquad_run`        | src/audio/biquad.c | verified | 992 via `oo_tone_run`. The original's own synthesis callers were not reached in that sentence |
| 0x2340B820 | `oo_biquad_design`     | src/audio/biquad.c | verified | 414 from the original, plus every tone update |
| 0x2340BB80 | `oo_biquad_init`       | src/audio/biquad.c | verified | 73 |
| 0x2340BA90 | `oo_biquad_normalize`  | src/audio/biquad.c | verified | 31 from the original, plus every tone update |
| 0x2340B980 | `oo_biquad_response`   | src/audio/biquad.c | verified | 230 from the original (80-bit return). Ends in the runtime's `sqrt` (`oo_crt_sqrt`); with `x87_sqrt` it matched only at 53 bits. `orig_compare` checks it at every precision |
| 0x23401860 | `oo_tone_set`          | src/audio/tone.c   | verified | 497 (every output block) |
| 0x234019F0 | `oo_tone_run`          | src/audio/tone.c   | verified | 496 (every output block) |
| 0x23406AA0 | `oo_channel_emit`      | src/engine/output.c | verified | 584 (every block); proven in the signal path with `OO_HYBRID_SELFTEST=channel_emit`. Its refusals, volumes and marks also compared (`orig_compare`, `emit`). **OpenOrpheus improves** it outside the exact mode: an empty buffer takes a block longer than the limit, which the original refuses for ever at low pitches (`docs/standalone.md`) |
| 0x23406E20 | `oo_channel_flush`     | src/engine/output.c | verified (callback method) | Every callback comes through it, called from `oo_channel_deliver`. Methods 0 (device) and 128 aren't exercised. OpenOrpheus's own: at a rate of 44100 Hz the callback's and the device's buffers are doubled (`flush_doubled`, `src/engine/doubled.c`), which no corpus case reaches |
| 0x23407170 | `oo_channel_deliver`   | src/engine/output.c | partly verified | 204. Only the direct path runs: the wave-out mixer has no owner in 3.06 (`oo_mixer_query`), so its path never does |
| 0x23406DF0 | `oo_channel_more_pending` | src/engine/output.c | not exercised | Only used on the mixer path, which never runs |
| 0x23401F60 | `oo_channel_tick`      | src/engine/pump.c  | verified | 112 from the original's scheduler; proven in the signal path with `OO_HYBRID_SELFTEST=channel_tick` |
| 0x23407730 | `oo_channel_pump`      | src/engine/pump.c  | verified | Every tick, from `oo_channel_tick`. The mute paths aren't exercised (no TTSMute during speech) OpenOrpheus calls `oo_compact_new_utterance` after the levels (a compact voice prepares its utterance there, `src/synth/hmm.c`; for any other voice it only marks the tracks out of date). |
| 0x23401630 | `oo_channel_update_status` | src/engine/pump.c | verified (callback method) | Every tick. Device status (method 0) isn't exercised |
| 0x234015C0 | `oo_channel_clear_block` | src/engine/pump.c | verified | At every utterance start |
| 0x23407460 | `oo_channel_synth_block` | src/engine/block.c | partly verified | Every block, through `oo_channel_tick`. Modes 0 (sound-effect path: phrase pauses are played through it, 52 blocks at the default 250 ms, none at 0 ms), 1 (natural voices) and 8 (formant voices) run in the corpus; modes 5 to 7 (synthesis from analysis) in the `analysis` group; modes 2 to 4 (parametric units) have no voice, their generators are only compared. OpenOrpheus adds mode 9, the compact voices (`src/synth/compact.c`, its own code), which no original voice reaches When the synthesis is not exact, what is left of the last sound goes into the pause after it (`src/synth/ending.c`, OpenOrpheus's own), and a sound effect the engine does not have is silent, where the original plays the last block again |
| 0x23407340 | `oo_channel_after_block` | src/engine/block.c | partly verified | Same modes as above. OpenOrpheus's mode 9 steps as mode 8 does, once its pitch period is all handed out |
| 0x23407030 | `oo_channel_select_mode` | src/engine/block.c | partly verified | Methods 0 (encoding 2) and 2, and the sound-effect switch. Encodings 1, 3, 4 and method 1 aren't exercised. OpenOrpheus adds encoding 7 (a compact voice, which the original refuses to load) to method 0's choice, as mode 9 |
| 0x23406F70 | `oo_channel_queue_events` | src/engine/block.c | verified | Index marks and balance events. The original's write past `pending_marks` with 3 queued events is reproduced but not exercised |
| 0x2340DE40 | `oo_synth_advance`     | src/synth/timing.c | verified | After every block in modes 1-8 |
| 0x23417690 | `oo_sfx_next`          | src/engine/sfx.c   | verified | 18756 calls in 282 cases: pauses are queued as sound effects. Effects longer than one block only compared (no corpus text plays one of the `SFX` files) |
| 0x23417610 | `sfx_pop` (static)     | src/engine/sfx.c   | verified | Through `oo_sfx_next` |
| 0x23417670 | `oo_sfx_clear`         | src/engine/sfx.c   | verified | Every case, from the original's reset and from the pump |
| 0x23408310 | `oo_effects_init`      | src/engine/sfx.c   | verified | The constructor of the object behind `channel->sfx`, when a channel opens: every case. Its filters' constructor (`0x23401B60`) builds a filter on its own stack and is left out |
| 0x234174B0 | `sfx_init` (static)    | src/engine/sfx.c   | verified | The source's constructor |
| 0x234089C0 | `oo_effects_setup`     | src/engine/sfx.c   | verified | Every case: the silence, the beep and the 30 files of `orig/SFX`. `orig_compare`: folders in memory with broken and missing files, at every precision |
| 0x234088C0 | `add_silence` (static) | src/engine/sfx.c   | verified | Effect 0: 110 samples |
| 0x23408650 | `build_beep` (static)  | src/engine/sfx.c   | verified | Effect 1: an impulse through five resonators, limited to -32768..32768, so that 32768 wraps to -32768 |
| 0x23408260 | `effects_add` (static) | src/engine/sfx.c   | verified | |
| 0x23408910 | `load_wav` (static)    | src/engine/sfx.c   | verified | 30 files in every case. A file that is not a WAV keeps its view mapped |
| 0x234085C0 | `wav_samples` (static) | src/engine/sfx.c   | verified | Mono 16-bit PCM at 11025 Hz. Takes the file's end as twice the RIFF size |
| 0x234081A0 | `oo_effects_unload`    | src/engine/sfx.c   | verified | From `TTSClose`: every case, closing the 30 files |
| 0x23416430 | `oo_resample`          | src/audio/resample.c | verified | Natural voices: 91097 calls from the original in 143 cases (flush, L/M 11/8). Sound effects from C in 282 cases (2/1). The copy and decimation paths only compared. Self-test `resample` |
| 0x23416350 | `resample_ratio` (static) | src/audio/resample.c | verified | The L/M path, natural voices |
| 0x23416090 | `oo_interp_run`        | src/audio/resample.c | verified | The summing path in 283 cases. The plain path (no caller uses it), the copy and the re-design only compared |
| 0x23415CA0 | `oo_interp_clear`      | src/audio/resample.c | verified | Every case, from the set-up for each utterance. Its adapter keeps `ecx`, which the original's set-up relied on |
| 0x23415700 | `oo_decim_clear`       | src/audio/resample.c | verified | Every case, from the original's reset |
| 0x23415F30 | `oo_decim_run`         | src/audio/resample.c | compared | Nothing decimates on its own at a 22050 Hz output |
| 0x234157F0 | `decim_short` (static) | src/audio/resample.c | compared | |
| 0x23415970 | `decim_long` (static)  | src/audio/resample.c | compared | A negative first step (the shared phase above M) reads and writes outside the history: reproduced, but cannot be compared |
| 0x234158E0 | `decim_push` (static)  | src/audio/resample.c | compared | |
| 0x234162E0 | `oo_resample_setup`    | src/audio/resample.c | verified | 1368 times in every case: when a channel opens, and from the original's set-up for each utterance (`0x2340FA30`) |
| 0x23415D60 | `oo_resample_factors`  | src/audio/resample.c | verified | The search in 148 cases (the natural voices, 16000 Hz). When no factor pair beats the starting error, the result comes from the caller's values, which for the set-up are uninitialised: only compared |
| 0x23415AF0 | `oo_interp_init`       | src/audio/resample.c | verified | The constructor: twice in every case |
| 0x23415770 | `oo_decim_init`        | src/audio/resample.c | verified | The constructor. No taps only compared |
| 0x23415690 | `decim_alloc` (static) | src/audio/resample.c | verified | |
| 0x23415B30 | `oo_interp_alloc`      | src/audio/resample.c | verified | |
| 0x23415D10 | `oo_interp_identity`   | src/audio/resample.c | verified | |
| 0x23415FD0 | `oo_interp_design`     | src/audio/resample.c | verified | Ten 25-tap prototype filters, one per factor 2-11 (`0x23450ED0`); another factor only compared |
| 0x23415EB0 | `oo_decim_design`      | src/audio/resample.c | verified | |
| 0x23415730 | `decim_identity` (static) | src/audio/resample.c | verified | Writes through NULL when the decimator has no array, as the original does |
| 0x2340F5D0 | `oo_units_block`       | src/synth/units.c  | verified | Block mode 1: 94461 blocks in 148 cases (the natural voices). Not exercised: the unit filter (voice flag 0x2) and the hand-off for voices without units (flag 0x10 clear); no factory voice has either. OpenOrpheus's own joins, when the synthesis is not exact, are `smooth_block` beside it (`docs/standalone.md`) |
| 0x2340F350 | `oo_units_start`       | src/synth/units.c  | verified | Every case, from the block dispatcher and the pump |
| 0x2340EFB0 | `oo_units_fetch`       | src/synth/units.c  | verified | 94461 blocks in 148 cases. Padding before the first unit in 85, repeating the last unit in 80. The return after an empty first unit is not exercised |
| 0x2340E910 | `oo_units_span`        | src/synth/units.c  | verified | 143 cases; an empty first unit only compared |
| 0x2340EB20 | `decode_units` (static) | src/synth/units.c | verified | 90429 units decoded and 153284 taken from the cache, in 143 cases |
| 0x2340B510 | `cache_find` (static)  | src/synth/units.c  | verified | The decoded-unit cache (synth +0x11730) |
| 0x2340B4A0 | `cache_add` (static)   | src/synth/units.c  | verified | |
| 0x2340E830 | `unit_start` (static)  | src/synth/units.c  | verified | |
| 0x2340E890 | `oo_units_data_offset` | src/synth/units.c  | verified | 143 cases. The clamp to the data size only compared. The parametric generator calls it too |
| 0x2340E730 | `units_bytes` (static) | src/synth/units.c  | verified | PCM and ADPCM; other encodings only compared |
| 0x23421D00 | `shift_samples` (static) | src/synth/units.c | verified | 85 cases |
| 0x2341AE50 | `oo_biquad_run_d`      | src/audio/biquad.c | verified | The biquad on doubles, from the formant core's filters: 3.8 million calls in 144 cases. Hand-written in the original: the state stays in x87 registers; ends with `finit` |
| 0x2341B000 | `oo_biquad_run_d_noB2` | src/audio/biquad.c | verified | Without the b2 term: 2.4 million calls |
| 0x2341AF80 | `oo_biquad_add_d`      | src/audio/biquad.c | verified | Adding to the output: 289036 calls |
| 0x23408130 | `oo_biquad_add_d_noB2` | src/audio/biquad.c | verified | 9.7 million calls in all 289 cases (the natural voices' side calls it too) |
| 0x2341ADF0 | `oo_biquad_run_first`  | src/audio/biquad.c | verified | The first-order form: once per formant block |
| 0x2341AEC0 | `oo_biquad_run_d16`    | src/audio/biquad.c | verified | Doubles to 16-bit samples, clipped: the formant core's output, once per block. When the synthesis is not exact, `oo_biquad_run_d32` and the limiter `oo_fs_limit` do it, so that a loud block is not clipped |
| 0x2340BB40 | `oo_biquad_preset`     | src/audio/biquad.c | verified | 40138 calls. A zero 1 + b2 + b1 only compared |
| 0x2340BA50 | `oo_biquad_set_gain_at` | src/audio/biquad.c | verified | Every case (6501 calls, 1445 from original code). A response of 0 only compared |
| 0x2340BAD0 | `oo_biquad_unity_dc`   | src/audio/biquad.c | verified | With its tail `0x2340B610`: 35392 calls, from C |
| 0x2340F8C0 | `oo_formant_block`     | src/synth/formant.c | verified | Block mode 8 (the formant voices): 72259 blocks in 144 cases. The return at the end of an utterance only compared |
| 0x2340EC70 | `oo_formant_params`    | src/synth/formant.c | verified | Same blocks |
| 0x23412A80 | `tracks_update` (static) | src/synth/formant.c | verified | Track states other than 1 to 3 only compared |
| 0x23412540 | `track_state` (static) | src/synth/formant.c | verified | Hold to release in 139 cases |
| 0x234219C0 | `oo_ramp`              | src/synth/formant.c | verified | Both curves; the linear form (no caller uses it) only compared |
| 0x2340E080 | `oo_formant_synth`     | src/synth/formant.c | verified | Every formant block, from C. Calls the formant synthesiser (`oo_fs_block`), and tells it how much of the voice the voicing setting took (`breath_added`, which the exact synthesis does not look at). Modes 2 to 7 call it too |
| 0x2340DFC0 | `apply_shape` (static) | src/synth/formant.c | verified | Every formant block |
| 0x2341D940 | `oo_fs_block`          | src/synth/fsynth.c | verified | The formant synthesiser's entry: 72259 blocks in 144 cases, all from C, all cross-faded (mode 8 always asks for it). The delayed join and the cascade only compared: 23093 whole blocks against the original's, on objects its own constructor and reset built. When the synthesis is not exact, the join mode 8 asks for is not made (`docs/standalone.md`) Its last block ends far from 0; when the synthesis is not exact its last 20 ms are brought down to 0 (`src/synth/ending.c`) |
| 0x234179F0 | `oo_overlap_shift`     | src/audio/fade.c   | verified | The delayed join; no corpus case uses it, so only compared |
| 0x2341DFE0 | `oo_fs_construct`      | src/synth/fsynth.c | verified | The formant synthesiser's constructor, when a channel opens: every case. Its 46 filter constructions act on temporaries and are left out. `orig_compare`: 302 objects at random rates and every precision, with the tables, the settings and the noise table |
| 0x2341D010 | `oo_fs_init`           | src/synth/fsynth.c | verified | Levels through `pow`, mixes, thresholds, bandwidth rules, the noise table from `rand()` and the default source |
| 0x2341B070 | `oo_fs_settings_init`  | src/synth/fsynth.c | verified | Five of its words come from globals nothing writes: 0 |
| 0x2340B660 | `oo_fs_tables`         | src/synth/fsynth.c | verified | The shared resonator tables (global block `0x2346E994`), built by the first user |
| 0x2340B7B0 | `oo_fs_release_tables` | src/synth/fsynth.c | verified | Frees them with the last user, also when the count was already 0. Every case, from the destructor. `orig_compare`: random counts and arrays |
| 0x2341CF40 | `oo_fs_destruct`       | src/synth/fsynth.c | verified | When a channel closes: every case, from the original's channel destructor (`0x23401CE0`). Its filter arrays' destructors do nothing and are left out |
| 0x2341E400 | `oo_fs_reset`          | src/synth/fsynth.c | verified | Before each utterance and when a voice is set up: 2528 calls in 289 cases, 1449 from original code. `orig_compare`: 33000 calls at random rates and every precision |
| 0x2341E3A0 | `oo_fs_design`         | src/synth/fsynth.c | verified | Every filter of the synthesiser, for the output rate |
| 0x2341DE60 | `design_bands` (static) | src/synth/fsynth.c | verified | |
| 0x2341CD30 | `band_gains` (static)  | src/synth/fsynth.c | verified | Builds two filters of its own on the stack |
| 0x2341CEE0 | `copy_band_gains` (static) | src/synth/fsynth.c | verified | |
| 0x2341C950 | `design_high_and_source` (static) | src/synth/fsynth.c | verified | The source filters are designed for 40000 Hz whatever the rate |
| 0x2341CC70 | `design_smoothing` (static) | src/synth/fsynth.c | verified | |
| 0x2340BAE0 | `biquad_ratio` (static) | src/synth/fsynth.c | verified | Ends with `jmp __CIsqrt` |
| 0x2341B230 | `oo_fs_set_params`     | src/synth/fsynth.c | verified | The formant synthesiser (the object at channel +0x3C, 0x785E8 bytes): the block's parameters and source. 72548 calls; a high F4 in 30 cases |
| 0x2341E540 | `oo_level_correct`     | src/synth/fsynth.c | verified | Only with flags, which mode 8 never passes: compared at every precision. The original discards one of its two `oo_freq_unwarp` calls |
| 0x23422310 | `oo_freq_warp`         | src/synth/fsynth.c | verified | Every case (the voices' set-up calls it too) |
| 0x23422370 | `oo_freq_unwarp`       | src/synth/fsynth.c | verified | Every case, from original code. Divides by zero for 2765 Hz, as the original does |
| 0x23421E30 | `oo_argmin_abs`        | src/synth/fsynth.c | verified | Where the glottal pulse is cut |
| 0x2341B410 | `oo_fs_changes`        | src/synth/fsynth.c | verified | 72259 blocks; the burst at the release of a stop in 140 cases |
| 0x2341D400 | `oo_fs_smooth`         | src/synth/fsynth.c | verified | Same blocks |
| 0x2341B880 | `oo_fs_smooth_one`     | src/synth/fsynth.c | verified | 867108 calls, from C |
| 0x2341C8B0 | `oo_fs_clear_filters`  | src/synth/fsynth.c | verified | Every case |
| 0x2341B9F0 | `oo_fs_noise`          | src/synth/fsynth.c | verified | Calls `rand()`, which the hybrid takes from the original |
| 0x2341BA90 | `oo_fs_band_mix`       | src/synth/fsynth.c | verified | 578072 calls. When the synthesis is not exact, the breath that a voice's voicing setting adds hardly widens the formants (`added_breath`, `docs/standalone.md`), which keeps a breathy voice clear |
| 0x2341BC60 | `oo_fs_band_level`     | src/synth/fsynth.c | verified | Same calls |
| 0x2341D7C0 | `oo_fs_source`         | src/synth/fsynth.c | verified | The glottal source: 72259 blocks. Made at four times the rate, filtered three times and taken every fourth sample; the last block of an utterance gets 20 ms more (141 cases). When the synthesis is not exact (OpenOrpheus.dll's default, `docs/standalone.md`), its chunks are cut from the block's end and not its start (`source_chunks`), which took away a buzz at some pitches, and above 200 Hz the pulse damps the formants less and from 220 Hz not at all, which keeps a high voice's vowels clear |
| 0x2341D680 | `oo_fs_pulse_chunks`   | src/synth/fsynth.c | verified | Same blocks, from C. Reads the pitch track one past its end, as the original does |
| 0x2341D490 | `oo_fs_pulse`          | src/synth/fsynth.c | verified | 1.6 million calls, from C. A period that ends while the pulse still plays only compared |
| 0x2341B950 | `oo_fs_pulse_reset`    | src/synth/fsynth.c | verified | Every case, from original code (the start of each utterance) |
| 0x2341C2C0 | `oo_fs_parallel`       | src/synth/fsynth.c | verified | The bands in parallel: every formant block (72259). Reads the resonator tables the original builds at start-up (`0x2340B660`) |
| 0x2341BCC0 | `oo_fs_cascade`        | src/synth/fsynth.c | verified | The bands in cascade, when the core's flag (synth `+0x61AB5`) is set: no corpus case, so only compared (3000 calls at every precision, the noise chain in 2030) |
| 0x2340C370 | `oo_units_choose`      | src/synth/prosody.c | verified | 148 cases. States 5 and above 6 only compared |
| 0x2340C080 | `units_seek` (static)  | src/synth/prosody.c | verified | 145 cases, with the blend between two units in 143 |
| 0x2340E290 | `oo_units_params`      | src/synth/prosody.c | verified | 148 cases. The 32 Hz floor only compared |
| 0x2340E490 | `oo_units_level`       | src/synth/prosody.c | verified | 148 cases, both directions and the exact start |
| 0x23412200 | `oo_pitch_at`          | src/synth/prosody.c | verified | 287 cases: the formant voices' original code calls it too. The 32 Hz floor and the 640 Hz ceiling only compared |
| 0x23411A60 | `contour_at` (static)  | src/synth/prosody.c | verified | |
| 0x23411210 | `pitch_ratio` (static) | src/synth/prosody.c | verified | Whole octaves in 4 cases |
| 0x23421C40 | `oo_mul_q14`           | src/synth/prosody.c | verified | 148 cases, also from the original's `0x2340BBC0`; running out of bits in 1 |
| 0x23422410 | `unit_params_of` (static) | src/synth/prosody.c | verified | |
| 0x23421D70 | `blend_params` (static) | src/synth/prosody.c | verified | |
| 0x23421CD0 | `copy_params` (static) | src/synth/prosody.c | verified | |
| 0x23408CE0 | `oo_unit_decode`       | src/synth/units.c  | verified | G.722: 90429 units in 143 cases. PCM and silence only compared. The parametric encodings 3 and 4 go to `oo_lpc_decode` (below), only compared. The hybrid patches the whole function; the parametric block modes call it |
| 0x23409E80 | `oo_g722_reset`        | src/audio/g722.c   | verified | Every unit, and from the original's decoder constructor in every case |
| 0x2340A660 | `oo_g722_decode`       | src/audio/g722.c   | verified | 90429 units in 143 cases; random states and data compared |
| 0x2340EF10 | `oo_units_join_long`   | src/synth/units.c  | verified | 148 cases, and from the original's `0x2340EFB0` in 85. Its rule (`0x2346EA14`) is never set, so rules 2, 3 and others are only compared |
| 0x2340F300 | `portion` (static)     | src/synth/units.c  | verified | |
| 0x2340E690 | `oo_units_gain`        | src/synth/units.c  | verified | 148 cases; a silent block only compared. The generators of modes 2 to 7 call it too |
| 0x23421DE0 | `oo_peak`              | src/audio/fade.c   | verified | Through the gain |
| 0x23417CD0 | `oo_crossfade`         | src/audio/fade.c   | verified | Through mode 1 |
| 0x23417780 | `oo_fade_linear`       | src/audio/fade.c   | verified | Mode 1, and from the formant voices' original generator (`0x2341D940`) in 144 cases |
| 0x23417A70 | `oo_fade_window`       | src/audio/fade.c   | verified | Mode 1. A gap that does not fit only compared. Reads the window (`0x2347D704`) |
| 0x23417880 | `oo_window_build`      | src/audio/fade.c   | verified | The fades' Hamming window, from the original's start-up (`0x23406940`): twice in every case. Takes a reference; builds on the first. `orig_compare`: random sizes and counts at every precision; a size of 0 or less only compared |
| 0x23417940 | `oo_window_release`    | src/audio/fade.c   | verified | From the engine thread's exit: twice in every case, freeing on the second |
| 0x23417970 | `oo_overlap_add`       | src/audio/fade.c   | verified | Mode 1 from C, and the formant voices from the original: every case |

Closing a channel: the channel's destructor and every destructor it reaches. They only free memory, close handles and clear fields, so `orig_compare` checks them on random object trees with the original's `free` and system calls recorded instead of done (`docs/decompilation.md`): the same frees and calls in the same order, and the same memory left behind. "Every case" counts the coverage marks, from C and from the original.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23401CE0 | `oo_channel_destroy`   | src/engine/lifecycle.c | verified | From `TTSClose` and `TTSOpen`'s failure path: every case |
| 0x2340D600 | `oo_channel_aux_destroy` | src/engine/lifecycle.c | verified | The object at channel +0x24 |
| 0x23425220 | `oo_voice_entry_release_locked` | src/engine/voicedata.c | verified | Under the voice data's lock: every case, also from the original's voice switching (`0x23427CC0`) in 202 |
| 0x234232D0 | `oo_voice_entry_release` | src/engine/voicedata.c | verified | 18912 times in every case, mostly from the original's voice list |
| 0x23426EF0 | `oo_cached_file_release` | src/engine/voicedata.c | verified | Every case. Freeing a file read into memory (the .exc files) only compared |
| 0x234254F0 | `close_file` (static)  | src/engine/voicedata.c | verified | The end of `0x23426EF0` |
| 0x23425440 | `oo_cached_file_find`  | src/engine/voicedata.c | verified | Also from the original's loader (`0x234279A0`) |
| 0x234254A0 | `oo_file_unmap`        | src/engine/voicedata.c | verified | 38281 times, mostly from the original's file opening |
| 0x234195C0 | `oo_symbol_destroy`    | src/text/symbols.c | verified | ISYMBOL's destructor, run by those of TEXTS (`0x23419850`), GRAMMAR (`0x2341A0C0`), PHONEME (`0x2341A250`) and PROSODY (`0x2341A4D0`), which are patched to it. Their change of class is left out: the object is freed right after |
| 0x2341F460 | `oo_text_queue_destroy` | src/text/symbols.c | verified | Twice in every case |
| 0x234084C0 | `oo_effects_destroy`   | src/engine/sfx.c   | verified | Clears two fields next to the buffers it frees, not the buffer pointers |
| 0x23417710 | `oo_sfx_destroy`       | src/engine/sfx.c   | verified | |
| 0x23414DA0 | `oo_synth_destroy`     | src/synth/synth.c  | verified | OpenOrpheus also lets go of a compact voice's tracks (`oo_compact_free`). |
| 0x23412B70 | `oo_synth_clear_positions` | src/synth/synth.c | verified | Also when an utterance ends, and from `TTSGetUnits`, `TTSGetPros` and `0x234016F0` |
| 0x23411CA0 | `oo_synth_part_destroy` | src/synth/synth.c | verified | |
| 0x2340B410 | `oo_unit_cache_destroy` | src/synth/synth.c | verified | Also from the original's synthesiser set-up (`0x23413310`) |
| 0x234095A0 | `oo_decoder_destroy`   | src/synth/synth.c  | verified | |
| 0x234090F0 | `oo_decoder_free`      | src/synth/synth.c  | verified | Also from the original's decoder (`0x23409260`). Its second table only compared |
| 0x2340C630 | `oo_dec_aux_destroy`   | src/synth/synth.c  | verified | Also reached through the jump at `0x2340C9D0` |
| 0x23416AD0 | `oo_dec_store_destroy` | src/synth/synth.c  | verified | |
| 0x23421F30 | `oo_dec_entry_destroy` | src/synth/synth.c  | compared | The parametric decoder's entries; no shipped voice has them |
| 0x234224C0 | `oo_list_destroy`      | src/common/buffer.c | verified | |
| 0x23421400 | `oo_buffer_init`       | src/common/buffer.c | verified | The growable buffer's constructor: 28303 times in every case, from 32 places in the original |
| 0x23421430 | `oo_buffer_reserve`    | src/common/buffer.c | verified | 662031 times in every case, from 86 places (`TTSTTP` among them). ceil(need / step) goes through the x87 at the current precision: at 24 bits a quotient just above a whole number loses its fraction and the buffer gets one step too few. `orig_compare`: 30099 calls at every precision, with an allocator that only fails on size |
| 0x23422490 | `oo_buffer_release`    | src/common/buffer.c | verified | 35 callers in the original, `TTSGetUnits` and `TTSGetPros` among them: 35528 times |
| 0x23415FB0 | `oo_interp_destroy`    | src/audio/resample.c | verified | |
| 0x23415C00 | `oo_interp_free`       | src/audio/resample.c | verified | Also when the resampler is set up |
| 0x234157B0 | `oo_decim_destroy`     | src/audio/resample.c | verified | |

Opening a channel: the constructors and set-up. `orig_compare` runs them with the original's `operator new`, `malloc`, `realloc` and `free` replaced by a recording allocator that hands both sides the same blocks in the same order, and compares everything built, pointers included (`docs/decompilation.md`).

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x234147D0 | `oo_synth_init`        | src/synth/synth.c  | verified | The synthesiser's constructor, when a channel opens: every case. Two filters it builds on its own stack are left out OpenOrpheus also clears its compact voice state (`s->compact`, past the end of the original's object). |
| 0x23417DD0 | `oo_synth_slot_init`   | src/synth/synth.c  | verified | 504 records at synth +0x14; `TTSPTS` makes an array of them too |
| 0x234121A0 | `pitch_init` (static)  | src/synth/synth.c  | verified | |
| 0x234111B0 | `pitch_table` (static) | src/synth/synth.c  | verified | 100 * 2^(c/1200) by 1200 products on the x87, from `exp(log(2) / 1200)`; the runtime's `log(2.0)` is a constant, checked by `crt_compare` |
| 0x23408C10 | `decoder_init` (static) | src/synth/synth.c | verified | With 0x2340A640 and 0x2340A650, which only call the two states' set-up, 0x23416610 and 0x2340C610 |
| 0x23409610 | `oo_g722_enc_init`     | src/audio/g722.c   | verified | A G.722 encoder's state (281 words: quantiser decision levels, index and scale factor tables), at decoder +0x18 |
| 0x23409260 | `oo_decoder_setup`     | src/synth/synth.c  | verified | Encodings 1 and 2, as the synthesiser sets it up. The parametric encodings 3 and 4, which no voice file has and the synthesiser never sets up, only in `orig_compare` (`decsetup`): the decoder's filters, its spread values, its table of seven-tap entries and a ring of three frames. A second parametric set-up keeps the store's buffer from the first and clears as much of it as its own size says, past its end when that is larger, as the original does |
| 0x2340C8F0, 0x2340C9E0 | `dec_aux_init_n`, `dec_aux_setup` (static) | src/synth/synth.c | verified | Through `oo_decoder_setup`, in `orig_compare`. For order 0 the set-up leaves the filter part without its arrays, so a parametric decode then writes through a null pointer, in the original as in the C; the synthesiser never sets the decoder up for these encodings |
| 0x2340C690, 0x2340C710 | `oo_dec_aux_zero`, `oo_dec_aux_set_x` | src/synth/synth.c | verified | Through `oo_decoder_setup` and `oo_lpc_synth`, in `orig_compare` |
| 0x2340CAA0 | `dec_spread` (static)  | src/synth/synth.c  | verified | n values over (0, 0.499), summed in the FPU and stored as doubles; vectors at each precision |
| 0x23416650, 0x23416B20 | `dec_store_clear`, `dec_store_setup` (static) | src/synth/synth.c | verified | Through `oo_decoder_setup`, in `orig_compare` |
| 0x23421E90, 0x23421F70 | `dec_entry_init`, `dec_entry_fill` (static) | src/synth/synth.c | verified | Through `oo_decoder_setup`, in `orig_compare` |
| 0x23408CE0 (cases 3, 4), 0x23408BC0 | `oo_lpc_decode` | src/synth/lpc.c | compared | The parametric encodings, which no voice file has. `orig_compare` (`lpc_decode`): 1550 rounds of one to eight frames in a row (7163 frames) through a decoder each side sets up with its own `0x23409260`, at each precision, every allocation recorded. A frame is the frequencies, the pulses, their positions, a scale, a gain and a noise level (`0x23408BC0` gives their places); the excitation ring turns; the frequencies are smoothed over seven frames; then the synthesis and the de-emphasis |
| 0x2340D200 | `oo_lpc_synth`         | src/synth/lpc.c    | compared | `lpc_synth`: 3100 rounds. The decode always passes a frame; the other excitation, a ramp and noise mixed by a percentage, with the noise's spread from the output rate (the last argument), only here. With no samples the original writes the ramp's first value past its block; the C leaves that out (nothing reads it) |
| 0x23416C00, 0x234166D0, 0x23416880 | `oo_lpc_excite`, `excite_noise`, `excite_scale` (static) | src/synth/lpc.c | compared | `lpc_excite`: 3100 rounds, all four methods and an unknown one; also through the decode. For a negative length (a unit's never is) the original's `0x23416880` clears from before the store's frame; the C starts at the frame |
| 0x2340CF50 | `oo_lpc_from_lsf`      | src/synth/lpc.c    | compared | `lpc` (12200 rounds over eleven parts) and through the synthesis. Below order 2 the original's polynomial writes one value past each of two 8-byte blocks and reads past a third; the C leaves those out (nothing reads them), so the allocations stay the same |
| 0x2340CAE0, 0x2340CCA0, 0x2340CE00, 0x2340CE40 | `oo_lpc_dequant`, `oo_lpc_space`, `oo_lpc_cos`, `oo_lpc_poly` | src/synth/lpc.c | compared | `lpc`, at each precision. The spacing's limits are kept unrounded in the FPU, as the original keeps them |
| 0x2340C6C0, 0x2340C720 | `oo_lpc_set_coefs`, `oo_lpc_filter` | src/synth/lpc.c | compared | `lpc`, the filter in place and not |
| 0x23421FA0, 0x234220D0, 0x23422260 | `oo_lpc_entry_push`, `oo_lpc_entry_repeat`, `oo_lpc_entry_middle` | src/synth/lpc.c | compared | `lpc`: the seven-frame rings and their weighted average, which the entry keeps in its first eight bytes |
| 0x23422290 | `oo_lpc_deemphasis`    | src/synth/lpc.c    | compared | `lpc` |
| 0x2340B570 | `cache_init` (static)  | src/synth/synth.c  | verified | 10 entries of 22344 bytes for a natural voice |
| 0x2340B470 | `cache_reset` (static) | src/synth/synth.c  | verified | |
| 0x23412400 | `oo_tracks_init`       | src/synth/formant.c | verified | Every case, and for each utterance from `oo_synth_start`. 0x23412A70 only calls it |
| 0x234215A0 | `oo_list_init`         | src/common/buffer.c | verified | Every case; the unit queue and the text objects use it too |
| 0x23421680 | `oo_list_reset`        | src/common/buffer.c | verified | Shrinking only compared |
| 0x2340D610 | `oo_params_defaults`   | src/engine/params.c | verified | |
| 0x2340D640 | `oo_params_copy`       | src/engine/params.c | verified | 9 callers in the original |
| 0x2340D6F0 | `oo_params_set`        | src/engine/params.c | verified | One parameter within its limits (the language only when within them, the index mark as it is): 45210 times, 12330 from the original (`0x2340D7D0`, `0x23413230`) |
| 0x2340D850 | `oo_params_apply_list` | src/engine/params.c | verified | The changes queued in a text object's list, one or all: 32880 times |
| 0x23411B60 | `part_init` (static)   | src/synth/synth.c  | verified | |
| 0x23410D40 | `oo_synth_part_reset`  | src/synth/synth.c  | verified | Also from the original's start of an utterance (`0x23415050`) |
| 0x23412C30 | `oo_synth_reset`       | src/synth/synth.c  | verified | Its adapter keeps `ecx`: `0x23412E00` calls `0x23412D50` right after it |
| 0x23412D50 | `oo_synth_reset_positions` | src/synth/synth.c | verified | Also from `TTSGetUnits` and `TTSGetPros` |
| 0x23413310 | `oo_synth_set_voice`   | src/synth/synth.c  | verified | The voice for the language and voice parameters, through `oo_voice_lookup`. `orig_compare` also gives it a voice list in memory. OpenOrpheus's own: a compact voice (encoding 7, which the original refuses) takes speech units, method 0, whatever its list says |
| 0x23401F90 | `oo_channel_init`      | src/engine/lifecycle.c | verified | The channel's constructor, from `TTSOpen`: every case. `orig_compare`: whole channels, with a voice list and an SFX folder in memory, the clock fixed, at every precision |
| 0x2340D8E0 | `oo_channel_aux_init`  | src/engine/lifecycle.c | verified | The parameters' names, descriptions and defaults |
| 0x2340D670 | `param_descs` (static) | src/engine/lifecycle.c | verified | The descriptions table (`0x234511C8`), names through `wcsncpy` |
| 0x23401B90 | `oo_channel_setup`     | src/engine/lifecycle.c | verified | |
| 0x23406A60 | `oo_channel_clear_output` | src/engine/lifecycle.c | verified | Also from the original (`0x234016F0`). OpenOrpheus's own 44100 Hz output's doubling begins again with it |
| 0x23412BB0 | `oo_synth_reload_params` | src/synth/synth.c | verified | 5 callers, `TTSPTS` and `TTSGetUnits` among them |
| 0x23401AA0 | `oo_channel_set_method` | src/engine/lifecycle.c | verified | From `TTSOpen` and `TTSSetAudioMethod`. The internal device (method 0) only compared (`oo_device_open`, `oo_device_close`) |
| 0x23401B50 | `oo_channel_unlock`    | src/engine/lifecycle.c | verified | Releases the channel's lock: 41 callers |
| 0x23419480 | `oo_symbol_init`       | src/text/symbols.c | verified | ISYMBOL's constructor: 27 text objects for each channel (the input, and 13 stages in each of two queues), 7803 in the corpus |
| 0x23419720 | `oo_texts_init`        | src/text/symbols.c | verified | TEXTS: the channel's input and four stages of each queue |
| 0x23419FC0 | `oo_grammar_init`      | src/text/symbols.c | verified | GRAMMAR: three stages of each queue |
| 0x2341A150 | `oo_phoneme_init`      | src/text/symbols.c | verified | PHONEME: four stages of each queue |
| 0x2341A3E0 | `oo_prosody_init`      | src/text/symbols.c | verified | PROSODY (0x58 bytes, the others 0x60): two stages of each queue |
| 0x23417E00 | `oo_symbol_select_voice` | src/text/symbols.c | verified | The text side's voice, chosen by the channel's first TEXTS object (the input); the others find it chosen |
| 0x2341F0E0 | `oo_text_queue_init`   | src/text/symbols.c | verified | Twice in every case (channel +0x34 and +0x4C) |
| 0x2341EBD0 | `oo_text_queue_reset`  | src/text/symbols.c | verified | Also from `TTSTTP` and the original's text input (`0x2341ECA0`, `0x2341F080`): 4010 times |
| 0x23417E90 | `oo_symbol_refresh`    | src/text/symbols.c | verified | Also from `TTSSpeakAppend` and `0x234016F0`: 52742 times |
| 0x23417F60 | `oo_isymbol_reset`     | src/text/symbols.c | verified | Virtual method 2 of ISYMBOL and PROSODY. The four resets run from the original through the method tables, and from C through `oo_symbol_reset` |
| 0x234183A0 | `oo_texts_reset`       | src/text/symbols.c | verified | TEXTS's method 2 |
| 0x23418850 | `oo_grammar_reset`     | src/text/symbols.c | verified | GRAMMAR's method 2 |
| 0x23418A90 | `oo_phoneme_reset`     | src/text/symbols.c | verified | PHONEME's method 2 |
| 0x23421AB0 | `oo_sym_boundary`      | src/text/symbols.c | verified | The 0xE7FF symbol that starts an array; also from the synthesiser (`0x23412E00`) and the text stages: 21110 times |
| 0x23421AE0 | `oo_sym_blank`         | src/text/symbols.c | verified | A space with a template's flags: 10536 times |

Choosing and loading a voice: the voice list's lookup, the three file caches, and reading voice files and language files. Every case loads its voice; the original's start-up also reads the header of every voice of every language through them. `orig_compare` runs the parsers on synthetic files, broken in the ways they check, and the lookup with the original's voice list, caches and folders, a file system in memory and the recording allocator (`docs/decompilation.md`). Making the voice list at start-up is decompiled too: the scan of the language folders' voice files, the merge of the users' list with the voices found, and the list's own functions. `orig_compare` runs the functions on random lists (`vlist`), and the scan, the build and the end (`vbuild`) over the voice files in memory, building twice so that the second build reads what the first wrote, with the languages or the voice changed between them. The list of installed languages the engine thread makes before it is decompiled, with the C runtime's `qsort` and `wcstoul` it uses (`src/common/crt.c`, ported from the original's own code, so that equal elements end up in the original's order and folder names read as they do there). `orig_compare` (`languages`) runs it on a languages' folder in memory: folders whose names read oddly (spaces, signs, letters, other scripts' digits, too long), headers broken in the ways the check looks for, reads that fail, descriptions without a terminator. The runtime's functions are compared directly (`crt`), with comparisons that tie and every kind of character `wcstoul` knows.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23427E90 | `oo_voice_lookup`      | src/engine/voicedata.c | verified | From `oo_synth_set_voice`, `TTSPTS`, `TTSGetUnits`, `TTSGetPros` and the text side (`0x23417E00`): 871 times |
| 0x234244B0 | `oo_voice_list_find`   | src/engine/voicedata.c | verified | Also from the original (`0x234184D0`) |
| 0x23427CC0 | `oo_voice_select`      | src/engine/voicedata.c | verified | Also from the text side (`0x23419A60`, `0x23427E10`): 1457 times. A full cache and an entry out of range only compared |
| 0x23425250 | `list_age` (static)    | src/engine/voicedata.c | verified | |
| 0x23427B00 | `oo_voice_entry_load`  | src/engine/voicedata.c | verified | 497 loads. The original reads the unit's offset from a copy of the file's first 160 bytes |
| 0x234252F0 | `oo_cached_file_find_path` | src/engine/voicedata.c | verified | |
| 0x234253E0 | `oo_cached_file_free`  | src/engine/voicedata.c | verified | |
| 0x23426E10 | `oo_cached_file_open`  | src/engine/voicedata.c | verified | Also from the original's start-up: 18831 times. Reading a file into memory (the .exc files) only compared: the harness's settings have no lexicons |
| 0x23426D90 | `oo_file_map`          | src/engine/voicedata.c | verified | A mapping or view that fails only compared |
| 0x234279A0 | `oo_language_file_open` | src/engine/voicedata.c | verified | A full cache only compared |
| 0x234250E0 | `language_file_path` (static) | src/engine/voicedata.c | verified | `wsprintfW`'s `%5.5d` ported; other numbers, negative ones among them, only compared |
| 0x234269C0 | `oo_language_list_build` | src/engine/voicedata.c | verified | From the original's engine thread: twice in every case, the 25 languages of 3.06 each time. No check on its 100 records: more languages overrun the list, as in the original |
| 0x23423070 | `oo_language_list_release` | src/engine/voicedata.c | verified | From the original's voice list's end: twice in every case |
| 0x23425280 | `read_head` (static)   | src/engine/voicedata.c | verified | When the read fails the original leaves the file open, and so does this |
| 0x23425020 | `pattern_exists` (static) | src/engine/voicedata.c | verified | The original's path has room for 260 characters; this one for 520 |
| 0x23423100 | `language_add` (static) | src/engine/voicedata.c | verified | A description with no terminator runs on into the version, the word at +0x78 and the folder's attributes, as on the original's stack |
| 0x234237B0, 0x234230E0 | `language_sort`, `language_compare` (static) | src/engine/voicedata.c | verified | By id, unsigned |
| 0x2342D570 | `oo_crt_qsort`         | src/common/crt.c   | compared | The runtime's (VC8); the original keeps its own. With `_shortsort` 0x2342D4E0 and `_swap` 0x2342D4B0 |
| 0x2342DA0E | `oo_crt_wcstoul`       | src/common/crt.c   | compared | Through `wcstoxl` 0x2342D817 and `__wchartodigit` 0x234365AC; its space test above 255 is the system's (`oo_plat_is_space`). The runtime's `errno` is not kept |
| 0x23427610 | `oo_voice_list_build`  | src/engine/voicedata.c | verified | From the original's engine start: twice in every case, the second finding the lists the first wrote. Makes the voice data's lock (`oo_plat_lock_new`). **OpenOrpheus adds** `follow_new_defaults` where what is installed changed: a voice of the users' list whose settings are still the defaults the last start saved takes the new ones (OpenOrpheus's voice files change some defaults, `docs/languages.md`), where the original keeps every voice's settings; a voice the user changed keeps its own. With the original's voice files the defaults never change and it changes nothing: `orig_compare` (`vbuild`) stays identical, the branch run in 24 of 400 rounds. It also adds `restore_keys`, only in `OpenOrpheus.dll` and OpenOConfig (`oo_plat_keeps_voice_keys`): an installed voice's key given back to it in a list the original's configuration program numbered anew (`docs/formats.md`) |
| 0x23427A70 | `oo_voice_list_end`    | src/engine/voicedata.c | verified | From the original's engine thread at shut-down: twice in every case. Deletes the lock |
| 0x23426F70 | `oo_voice_list_scan`   | src/engine/voicedata.c | verified | Every voice of every language: 30 each time. Its edition check (`0x234249C0`, an Orpheus.dll beside the engine) goes through `oo_plat_all_voices`; the standalone engine has none. The check's result is kept where `TTSVersion` reads it for its flag 4 (0x23483DB0) and read back from there; until 2026-12-10 the C kept it in a local only, so the hybrid's `TTSVersion` had lost that flag. Every installed voice file holds one voice. The original copies a file's first 160 bytes, room for 8 voices' offsets, and would take a ninth's from past that copy, from whatever its stack holds there; the C stops at 8 |
| 0x23424160 | `oo_voice_list_init`   | src/engine/voicedata.c | verified | |
| 0x23424630 | `oo_voice_list_clear`  | src/engine/voicedata.c | verified | |
| 0x23424880 | `oo_voice_list_release` | src/engine/voicedata.c | verified | |
| 0x23424190 | `oo_voice_list_append` | src/engine/voicedata.c | verified | New keys from the list's counter (0x8000 up): only in `orig_compare` |
| 0x23424260 | `oo_voice_list_copy_objects` | src/engine/voicedata.c | verified | |
| 0x234243A0 | `oo_voice_list_release_entry` | src/engine/voicedata.c | verified | |
| 0x234243D0 | `oo_voice_list_same`   | src/engine/voicedata.c | verified | |
| 0x234245B0 | `oo_voice_list_find_name` | src/engine/voicedata.c | verified | By the second name (+0xA8) and language |
| 0x23424700 | `oo_voice_list_remove` | src/engine/voicedata.c | verified | In the corpus no voice is ever removed: `orig_compare` |
| 0x234247D0 | `oo_voice_list_copy`   | src/engine/voicedata.c | verified | |
| 0x23424840 | `oo_voice_list_sort`   | src/engine/voicedata.c | verified | The runtime's `qsort` (`oo_crt_qsort`), with `entry_compare` 0x23424460: voices flagged 0x1000 first, then by key |
| 0x23426CF0 | `oo_cached_files_release_all` | src/engine/voicedata.c | verified | |
| 0x23423840, 0x234234B0, 0x23423190 | `oo_voice_entry_copy` (for OpenOConfig too), `entry_same`, `settings_same` (static) | src/engine/voicedata.c | verified | |
| 0x234231F0, 0x234233B0, 0x234237D0 | `oo_voice_entry_template` (for OpenOConfig too), `entry_from_header`, `entry_template_end` (static) | src/engine/voicedata.c | verified | The original's template is on its stack: past a file name's terminator its bytes are the stack's (never written to a file) |
| 0x23422E90, 0x23422F60 | `header_free_extra`, `header_copy` (static) | src/engine/voicedata.c | verified | |
| 0x23425980 | `oo_voice_list_read`   | src/engine/voicedata.c | verified | From the original's voice list (`0x23427610`): 4 times in every case, half of them finding the `.vcn` an earlier start wrote. Leaves the file open when it is empty, and keeps its copy when the file is refused, as the original does. `orig_compare` (`vcn`) reads files with chunks shuffled, missing or outside, and the `.ini`s |
| 0x234261D0 | `oo_voice_list_write`  | src/engine/voicedata.c | verified | 3 times in every case |
| 0x23424E30 | `k_vcn_chunks` (a table) | src/engine/voicedata.c | verified | The chunks the files have, `VCDP` twice as in the original. The original fills it in at `0x23483E38` before each read and write; nothing else reads it |
| 0x23425940 | `vcn_has_chunks` (static) | src/engine/voicedata.c | verified | |
| 0x23424F70 | `oo_language_folders_init` | src/engine/voicedata.c | verified | Also from the original (`0x234269C0`, `0x23426F70`, `0x23427610`): once in every case |
| 0x234235A0 | `oo_voice_header_init` | src/engine/voicefile.c | verified | Also from the original's start-up and `0x23424260` |
| 0x23422D60 | `oo_voice_header_defaults` | src/engine/voicefile.c | verified | Through `oo_voice_header_init`, which clears it at once. `orig_compare` checks the dates over 1970 to 3000 |
| 0x23422EC0 | `oo_voice_header_reset` | src/engine/voicefile.c | verified | Also from the original's start-up: 18415 times |
| 0x234238F0 | `oo_voice_header_parse` | src/engine/voicefile.c | verified | Every voice of every language at start-up, and each voice loaded: 17837 times. Broken files (sizes, encodings, missing chunks, checksums) and the default source only compared. **Crash fix:** the original reads the pulse records 4 bytes into `PULS`, after two bytes of padding that every voice file has but Swedish Anders' (`00046/anders.vcx`). Read 2 bytes late, his one record puts the pulse about 41 MB past `PULS`, outside the file, and the original crashes (at A3s.dll 0x23421E3B, in `oo_argmin_abs`) as soon as the formant synthesiser plays it: with Anders in synthesis from analysis. When a pulse would start outside the unit's data, OpenOrpheus reads the records 2 bytes in, as that file has them, if every pulse then fits in `PULS`, and otherwise takes such a source as the default one; every other file reads as in the original. Anders then stalls in synthesis from analysis, as Brad does in the original. The vectors cover it; `orig_compare` cannot, since the original only reads the pulse when it plays it. OpenOrpheus also takes recording encoding 7, a compact voice's frames (`src/synth/vocoder.h`), which the original refuses |
| 0x23422FD0 | `oo_chunks_have`       | src/engine/voicefile.c | verified | |
| 0x234235C0 | `oo_rule_table_setup`  | src/engine/voicefile.c | verified | 62457 times |
| 0x234223D0 | `oo_checksum`          | src/engine/voicefile.c | verified | The CSUM chunk: every voice file |
| 0x23425660 | `oo_language_data_parse` | src/engine/voicefile.c | verified | Without an .exc file in every case. The .exc file's table, a missing .tts file and chunks outside the file only compared |
| 0x234255B0 | `language_data_reset` (static) | src/engine/voicefile.c | verified | |
| 0x23425550 | `oo_file_header_check` | src/engine/voicefile.c | verified | Also from the original (`0x234269C0`): 15444 times |
| 0x23423020 | `char_table_read` (static) | src/engine/voicefile.c | verified | Its test for a first word of 0xFFFF never holds |

The engine's settings at start-up: the folders it keeps its settings and the users' lexicons in, and the settings record (the output sample rate, the sound effects' volume, the audio device), from its defaults, the settings store and the devices the original's audio libraries list. Every case runs them twice, on the real registry and the real `OrpABF.dll` and `OrpDSF.dll`. `orig_compare` (`settings`) runs them with a fake registry, libraries, device lists, folders and message boxes, so that each value can be missing, too big for its room, out of range or refused. Their Windows calls go through `src/platform.h`: the settings store, the engine's and the user's folders, the audio drivers, the system's version and the messages. The hybrid keeps the original's registry key and folders; OpenOrpheus's own platform will have its own, distinct from those of a commercial Orpheus installed beside it.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23417440 | `oo_settings_load`     | src/engine/settings.c | verified | From the engine thread's start: 608 times, twice in every case. The settings key's name is never set (A3s.dll 0x2347D6EC stays NULL), so it reads `HKEY_CURRENT_USER` itself and finds nothing; the first value never fits the room it starts with, 2 bytes (`docs/determinism.md`) |
| 0x23416C90 | `oo_settings_folders`  | src/engine/settings.c | verified | From the engine thread's start: 608 times. Mode 2 (the pen-drive edition: the settings beside the engine) only in `orig_compare` |
| 0x234171F0 | `check_devices` (static) | src/engine/settings.c | verified | The devices through `oo_plat_audio_driver_open`, `_list` and `_close`. The messages for an old DirectX and for a rate the device cannot play, only in `orig_compare` |
| 0x23417100 | `settings_valid` (static) | src/engine/settings.c | verified | Asking for DirectSound when its library does not work: only in `orig_compare`. OpenOrpheus takes 44100 Hz too, which the original refuses; `check_devices` plays it as 22050 where the synthesis is to be the original's |
| 0x23416EE0 | `settings_read` (static) | src/engine/settings.c | verified | |
| 0x23417090, 0x23417040 | `device_find`, `default_devices` (static) | src/engine/settings.c | verified | |
| 0x23424970, 0x234248A0, 0x234248C0, 0x234248F0 | (platform) | hybrid/hybrid.c | original | The module's folder, `GetVersionExW`, loading and freeing a library: Windows calls, behind `oo_plat_engine_folder`, `oo_plat_os_platform` and `oo_plat_audio_driver_*`. The hybrid calls the original's |

The engine's start and its thread. The start launches the thread, waits for it to read its settings, then makes the voice list. The thread reads the settings and the installed languages, then waits on its two events and its messages, ticking the open channels every 25 milliseconds (5 while one is talking), resetting a channel `TTSMute` silenced and letting go of one `TTSClose` closes. Its windows, events and message queue are the platform's (`src/platform.h`), and so is the original's licence, checked when the thread starts and watched from then on, through hooks only the hybrid fills: the licensing system is not modelled, and OpenOrpheus runs as the activated original does (its state 3). Every case runs the start, the thread and the tick in C. `orig_compare` (`engine`) runs the original's thread on the test thread beside the C's, with every Windows call and everything it calls faked on both sides: scripted waits and messages, events that cannot be made, a debugger seen, a failed wait. It runs the start with threads that never get ready, licences that refuse it, and no languages or voices; the tick over random channel tables; and the reset with its callees faked.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23406940 | `oo_engine_start`      | src/engine/engine.c | verified | From `TTSStartUp`, `TTSOpen`, `TTSVersion` and `TTSGetLangs`: 1216 times. A thread that never gets ready, a licence that refuses (14) and no voices (8) only in `orig_compare`. Keeps the original's quirks: a thread that never gets ready keeps its handle, so every later start fails with 18; after a refusal the thread goes on |
| 0x234064F0 | `oo_engine_thread`     | src/engine/engine.c | verified | The engine thread: 608 times, twice in every case. A tick a message asks for (0x8028) goes over the channels as they were at the last wait, as in the original. Events that cannot be made (it returns 1001 where the original calls `ExitThread`), a debugger seen and a failed wait only in `orig_compare` |
| 0x23406280 | `oo_engine_tick`       | src/engine/engine.c | verified | 86623 times. The volume it passes (A3s.dll 0x234523BC) is 100; only the original's licence code changes it |
| 0x23406300, 0x234063D0 | `thread_end` (static), the thread's exit | src/engine/engine.c | verified | 608 times |
| 0x234016F0 | `oo_channel_reset`     | src/engine/lifecycle.c | verified | After `TTSMute`, from the thread: 897 times. **Fixed** (the user's decision): it also ends the synthesiser's utterance (state 2). The original leaves the state as it was, so a channel muted while it is still synthesising goes on reporting talking until its next utterance ends (shown with the original's own device and through the hybrid). The state is read only while blocks are made, and each utterance's start sets it first, so no sample changes. `engine` (part 3) gives the original's side the same state. When the synthesis is not exact it also resets the pitch's state (`oo_pitch_forget`), as 3.03's does |
| 0x23406470, 0x23422560 | (platform) | hybrid/hybrid.c | original | The window class's registration, and the original's licence's check of whether to watch (always 0) |

Synthesis from analysis: block modes 5 and 6, and the hand-over to a sound effect, mode 7. The natural voices' units are not played: each unit's analysis (its 15 formant parameters, blended as for mode 1) drives the formant synthesiser one pitch period at a time. The parameters, the position and the level go through the synthesiser's histories, rings of three, so a block is made from what was chosen three blocks before. The original never finished this path. Only a voice list can ask for it, by giving a voice the method 1, so the corpus's `analysis` group starts each case from a settings folder of its own whose users' list does that for Lucy and Brad (`tools/vcn.py`). Lucy speaks three of its four texts; Brad stalls with no audio, and so does Lucy's question, as in the original. `orig_compare` (`analysis`) runs both functions with what they call faked on both sides and the real histories: missing or empty histories, a pitch of 0 or below it, the voice's filter, gains that clip.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23410870 | `oo_analysis_block`    | src/synth/analysis.c | verified | Modes 5 and 6, in the `analysis` group: 15394 times. The filter (a voice's flag 2) only in `orig_compare` |
| 0x23410AE0 | `oo_analysis_handover` | src/synth/analysis.c | verified | Mode 7: 162 times |
| 0x2340FF40 | `oo_parametric_block`  | src/synth/parametric.c | compared | Modes 2 and 3, for the parametric encodings no voice file has. `orig_compare` (`parametric`, 1550 rounds of one to five blocks, at each precision), with what it calls faked and recorded on both sides as for synthesis from analysis, and the decoder, the data offsets and the resampler too. The unit's length comes from the default unit (0x23451E14) exactly when the position has units, the other way round from the test before the decode, as the original has it. The new frame's share in the frequencies' smoothing is 1/3, 2/3, 1, 1, 2/3 and 1/3 for a position's units 0 to 5, then 0 |
| 0x234104F0 | `oo_parametric_handover` | src/synth/parametric.c | compared | Mode 4: the same without the step to the next unit, every frame the decoder's frame before |
| 0x23401390, 0x234012D0 | `oo_device_load`, `library_load` (static) | src/engine/device.c | compared | From `TTSOpen` for channel 0 with audio method 0, which the corpus doesn't use (it takes the callback). `orig_compare` (`device`: 3100 rounds of random operations on a fake library in A3s.dll's imports, with random settings). The library of the settings' output type (1 DirectSound, anything else Wave Out); DirectSound's falls back to Wave Out's, and the setting to 0. The system's error is kept only when no library loads. When the library itself cannot be loaded, the functions of the one before are kept, as in the original |
| 0x23401210 | `oo_plat_device_library_bind` | hybrid/hybrid.c | compared | The five functions, in the original's order, into its globals; none unless all. A platform service |
| 0x234014B0, 0x23401430, 0x23401460, 0x23401400 | `oo_device_unload`, `oo_device_open`, `oo_device_close`, `oo_device_reset` | src/engine/device.c | compared | `device`. Closing and resetting write no samples and one mark of type 4 carrying the settings' muting type |
| 0x234026B0, 0x23402780 | `oo_mixer_query`, `oo_mixer_stop` | src/engine/device.c | verified | 19 for every channel: the mixer's owner (0x23450020) is -1 in the image and nothing sets it, and its wave-out handle is never opened, so the reset and close of its buffers (0x234026E0, 0x23402720) never run. 134051 queries (every delivery) and 945 stops (the engine thread's end) in the 320 cases, from C |
| 0x23422A40 | `oo_prompts_load`      | src/engine/prompts.c | verified | From the original's licence check (0x23422AC0), as the engine thread starts: 640 in the 320 cases (each engine start). The language number's prompts file, or the default's (44, `orp00044.ini`) when it has none. `orig_compare` (`prompts`) with fake profile functions in A3s.dll's imports |
| 0x23405B20 | `oo_prompts_read`      | src/engine/prompts.c | verified | 640. When the file is missing it is made: a UTF-16 byte-order mark, then every message and language name, each default without its first character (the marker). Each message is read with its text as the default, into one buffer of 16000 characters (0x23466800), until the characters read pass 15900: a message without a key takes whatever text comes next in the buffer. The budget is checked after each read, which can add 1023 characters, so a prompts file large enough would run past the buffer, over the engine's ready flag and its `hInstance`; no shipped file comes near it |
| 0x234227B0 | `oo_prompts_path`      | src/engine/prompts.c | verified | 640. `orpNNNNN.ini` in the engine's folder (`wsprintfW`'s `%05d`, the sign within the width); for 0 the global at 0x23480014, which nothing sets, so 44. A number of more than 8 characters (a nonsensical language number in an installer's record) overruns the original's 16-character name, and the runtime's stack check ends the process; the C takes the longer name |
| 0x234078C0, 0x23407970 | `oo_language_code`, `oo_user_language_code` | src/engine/prompts.c | verified | 640 each, through the product's defaults (0x23422870). A locale's entry in the engine's table of 143 (0x23450A58: the locale, its code page, which nothing reads, and its language number), else the first of its language, else 44; 0 counts as none |
| 0x23422840 | `oo_activation_language` | src/engine/prompts.c | compared | 33 gives 1, 49 gives 2, 39 gives 3, anything else 0. Not in the corpus: on an activated copy, only the licence's other branches ask for it |
| 0x23422570 | `oo_install_desc_init` | src/engine/install.c | verified | 1280 in the 320 cases: each engine start, and again as its thread ends. The record emptied for a module, its folder from the module's file (the engine's folder, ending in a backslash: `oo_global_folder`), and the licence's library let go (a platform hook) |
| 0x23422870, 0x23401000 | `oo_install_product`, `product_clear` (static) | src/engine/install.c | verified | 640: the installer's record names another folder, so each takes the defaults; the record's own folder only compared. The installer's record (a platform hook: Meridian One's key for the module's edition) when its location, cut to its folder and made short, is this engine's folder or the one above, compared as the runtime's `_wcsicmp` does; else the defaults (0x23451E70), the user's locale's language and the engine's folder. Fixed crash: the original cuts each path at its last backslash through a null pointer when there is none, which happens for an engine at a drive's root (`orig_compare` shows the original faulting); the C keeps the path |
| 0x23422AC0 (activated) | `oo_install_desc_activated` | src/engine/install.c | compared | Not the licence check: what it leaves on an activated copy (its states 2 and 6, through 0x23422760), for OpenOrpheus's own platforms. `orig_compare` (`install`) runs the original's check with the licence's own calls answering as an activated copy's and compares the record and the prompts |
| 0x2342D1B0 | `oo_crt_wcsicmp`       | src/common/crt.c   | verified | 1280 through the product's reads. The runtime's `_wcsicmp` in the C locale, which nothing in the original changes: A to Z folded, nothing else |
| 0x2340E070 | `oo_synth_has_work`    | src/synth/synth.c  | verified | 32434 in 305 cases (in the others the status's earlier tests always decide). 1 until the utterance's state is 2 (ended), from the channel's status every tick |
| 0x234403A0 to 0x234404B0 | `oo_engine_state_construct` | src/engine/state.c | compared | The runtime's static constructors as the engine is loaded, in their order: the two voice lists, the tree, the language list emptied, the three caches' 68 entries; and the .data's prompts. For the standalone engine (the hybrid's are the original's). `orig_compare` (`state`) builds one and compares it with the original's state as it was loaded |
| 0x23440570 to 0x234404E0 | `oo_engine_state_destruct` | src/engine/state.c | compared | The destructors the runtime registered, the last first, as the engine is unloaded: the caches' entries (each the last first), the language list, the install description's (the engine's timer killed and a pointer only the licence sets freed), the tree's (nothing), the two voice lists |
| 0x23405E20 (part) | `oo_engine_state_attach`, `oo_engine_state_detach` | src/engine/state.c | compared | `DllMain`'s engine lock, made unless it is there and deleted; its common controls, module and system version are the platform's |
| 0x23426F20, 0x23426F60 | `oo_cached_file_init`, `oo_cached_file_end` | src/engine/voicedata.c | compared | `state`: a cache entry empty (no file, no mapping, id -1), and one let go (its file unmapped) |
| 0x234203F0 | `oo_tree_construct`    | src/synth/select.c | compared | `state`: no buffers or arrays |
| 0x2340F930 | `oo_history_push_int`  | src/synth/synth.c  | verified | 31112 times; also from the parametric modes (`0x2340FF40`, `0x234104F0`) |
| 0x2340F990 | `oo_history_push_params` | src/synth/synth.c | verified | 15556 times |
| 0x2340F3F0, 0x2340F4A0, 0x2340F430 | `history_read_int`, `history_read_params`, `history_write_params` (static) | src/synth/synth.c | verified | Each read in a block of its own, freed at once, as the original does |

The text half: the list's queue operations, which the unit queue and the text objects use, and the rule interpreter's helpers. `orig_compare` runs random sequences of queue operations on lists it builds (with the recording allocator), and the helpers on random input.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x234218F0 | `oo_list_push`         | src/common/buffer.c | verified | 62216 times, from `TTSPTS`, `TTSGetUnits`, `TTSGetPros` and the text stages. A new item when the last fills only compared |
| 0x234217F0 | `oo_list_peek`         | src/common/buffer.c | verified | Also from the synthesiser (`0x23412E00`) |
| 0x23421850 | `oo_list_advance`      | src/common/buffer.c | verified | Freeing or reusing an emptied item only compared: no corpus case fills one |
| 0x234218D0 | `oo_list_get`          | src/common/buffer.c | verified | Peek, then advance; the original keeps `ecx` between the two |
| 0x234216F0 | `oo_list_grow`         | src/common/buffer.c | compared | |
| 0x23421750 | `oo_list_shift`        | src/common/buffer.c | compared | |
| 0x23421790 | `oo_list_remove`       | src/common/buffer.c | compared | |
| 0x23421570 | `oo_buffer_free`       | src/common/buffer.c | compared | Frees a buffer's data and keeps its sizes; from `TTSTTP` and `TTSGetPros` on their failure paths, and the text stages |
| 0x23420970 | `oo_rule_split`        | src/text/rules.c   | verified | A rule at its two markers (0xE800 + n): 3.6 million times |
| 0x23421960 | `oo_key_search`        | src/text/rules.c   | verified | The rule tables' 16-bit keys, by halving: 375907 times. Keys out of order only compared |
| 0x23421B70 | `oo_sym_match`         | src/text/rules.c   | verified | A string against symbols, forwards or backwards: 442870 times |
| 0x23417D60 | `oo_is_clause_end`     | src/text/rules.c   | verified | Every character compared |
| 0x23421A80 | `oo_wcs_last`          | src/text/rules.c   | verified | |
| 0x23421AA0 | `oo_wcs_after`         | src/text/rules.c   | verified | |
| 0x23424580 | `oo_voice_list_find_key` | src/engine/voicedata.c | verified | The voice list's entry by its first word, from the input's scan (`0x23419A60`) |

The text classes' virtual methods, which the rule interpreter calls through the method tables, and the class tests behind them. Each class test looks at the symbol under a cursor and moves the cursor past what it accepts. `orig_compare` builds text objects of every class (symbols between boundaries, a rule table whose first index gives classes, character tables, parameters) and calls the original through the object's own table.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23419BA0 | `oo_texts_match`       | src/text/classes.c | verified | Method 1, TEXTS's: 515617 times. Thirteen class codes from 0xE720 are its own tests (0xE72F looks at parameter 2, Spelling); a letter is compared on its low byte; then the rule table's classes |
| 0x2341A0D0 | `oo_grammar_match`     | src/text/classes.c | verified | GRAMMAR's: 92260 times |
| 0x2341A280 | `oo_phoneme_match`     | src/text/classes.c | verified | PHONEME's: 225318 times. The digits (stress) only compared |
| 0x2341A4E0 | `oo_prosody_match`     | src/text/classes.c | verified | PROSODY's: 118120 times |
| 0x2341A850 | `class_strings` (static) | src/text/classes.c | verified | A class's strings in the rule table's first index |
| 0x23419300 | `class_match` (static) | src/text/classes.c | verified | Both its direction tests compare the step's low 16 bits (`66 83 7C 24 18 01`; the listing hides the size) |
| 0x23418540 to 0x23419250 | 25 class tests (static) | src/text/classes.c | verified | TEXTS's (0x23418540 to 0x23418820), GRAMMAR's (0x234189B0 to 0x23418A40), PHONEME's (0x23419010 to 0x23419210), PROSODY's (0x23419250) |
| 0x2341A240 | `oo_symbol_at_flagless` | src/text/classes.c | compared | Method 0 |
| 0x2341A970 | `oo_texts_skim`        | src/text/classes.c | verified | Method 3, TEXTS's: skimming by parameters 3 and 19, a table of limits and a counter shared by all channels |
| 0x2341AA40 | `oo_isymbol_skim`      | src/text/classes.c | verified | The others': 841686 times |
| 0x234183C0 | `oo_texts_room`        | src/text/classes.c | verified | Method 4 of TEXTS and GRAMMAR. When the array cannot grow it starts again; only compared |
| 0x23418AB0 | `oo_phoneme_room`      | src/text/classes.c | verified | PHONEME's, the same: 164818 times |
| 0x23417F80 | `oo_isymbol_room`      | src/text/classes.c | verified | ISYMBOL's, PROSODY's |
| 0x23417F10 | `oo_isymbol_terminate` | src/text/classes.c | verified | Method 5: a space and a boundary, uncounted |
| 0x2341A730 | `oo_isymbol_add_chars` | src/text/classes.c | verified | Method 6: characters as symbols through the class's character table |
| 0x23419630 | `oo_isymbol_take`      | src/text/classes.c | verified | Method 7 of TEXTS and PROSODY: 130856 times. The original's quirk, kept: what a symbol deleted just before carried (parameter changes, index marks) is not added to this one but left for the next symbol that a rule writes, so an index mark placed inside a number before a digit that says nothing ("It is 1,200 today." with a mark at every character) comes one place late, and the text's last mark may not come at all |
| 0x23418970 | `oo_grammar_take`      | src/text/classes.c | verified | GRAMMAR's |
| 0x23418EA0 | `oo_phoneme_take`      | src/text/classes.c | verified | PHONEME's: from TEXTS it gathers flags and counts into newline and phrase-end symbols; the phrase end only compared |
| 0x234181A0 | `oo_symbol_copy`       | src/text/classes.c | verified | Also from the original (`0x2341EDB0`): 270482 times |
| 0x23419660 | `oo_sym_from_char`     | src/text/classes.c | verified | Also from the interpreter (`0x23419A60`, `0x2341A570`) |
| 0x23419290 | `oo_char_search`       | src/text/classes.c | verified | Also from the synthesiser (`0x23414390`) and `0x234193B0`: 1.5 million times |

The rule interpreter, the stages it runs and the queue's pump (`docs/formats.md` has the rules' format). Once a tick the pump takes the input's next clause through the 13 stages, each running one of the language's rule tables (or the voice's) into the next, and hands the last stage's phonemes to the unit queue. `orig_compare` builds rule tables with all three indexes (random rules with contexts and class codes), text objects of the classes each stage takes, parameters and queued parameter changes, and for the input's scan the voice list and its files.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x2341F5C0 | `oo_text_queue_pump`   | src/text/queue.c   | verified | Every tick: 37428 times, 834 with text waiting. Also from `TTSTTP` (417 times) |
| 0x23419A60 | `oo_text_scan_input`   | src/text/queue.c   | verified | The input's next clause, read again through the character table; a symbol that changes the voice selects it (586 times) |
| 0x2341EEC0 | `oo_text_pipeline`     | src/text/queue.c   | verified | The 13 stages and their rule tables: 834 times. After the first, and again once numbers are written out, OpenOrpheus's own `oo_rules_part_scripts` (`src/text/rules.c`) puts a blank between a Chinese character and a Latin letter beside it, by a flag no character table of the original's has (`docs/formats.md`) |
| 0x2341F080 | `oo_text_queue_output` | src/text/queue.c   | verified | The phonemes to the unit queue: 417 times. It takes as many as the last stage asked room for (+0x3C), not the count it wrote |
| 0x2341ABA0 | `oo_rules_run`         | src/text/rules.c   | verified | A stage's rule table over its symbols: 15516 times. Parameter 2 (Spelling), 15 and 16 choose the indexes |
| 0x2341AA50 | `oo_rules_try`         | src/text/rules.c   | verified | One rule at the cursor: 3.1 million times. It asks the skim before it resets the class tests' letter, so it sees the letter the last try left |
| 0x2341A570 | `oo_rules_apply`       | src/text/rules.c   | verified | A replacement: 53588 times, an empty one 1286 times |
| 0x2341A7D0 | `first2` (static)      | src/text/rules.c   | verified | The rules for two symbols (the third index): 355428 times |
| 0x2341A8A0 | `match_forward` (static) | src/text/rules.c | verified | 2.8 million times |
| 0x2341A910 | `match_back` (static)  | src/text/rules.c   | verified | The left context, backwards: 952534 times |
| 0x23418260 | `oo_rules_param_changes` | src/text/rules.c | verified | The parameter changes a symbol carries: 387702 times |
| 0x23418040 | `oo_rules_runs`        | src/text/rules.c   | verified | The runs of words: 1668 times |
| 0x23418310 | `oo_rules_stage`       | src/text/rules.c   | verified | 7506 times |
| 0x23418350 | `oo_rules_stage_input` | src/text/rules.c   | verified | The .exc file's stage: 834 times |
| 0x23419DE0 | `oo_rules_words`       | src/text/rules.c   | verified | GRAMMAR's words: 834 times; a word no rule takes gets a '-' (4692 times) |
| 0x23418870 | `oo_rules_word_classes` | src/text/rules.c  | verified | 834 times |
| 0x23418BC0 | `oo_rules_marks`       | src/text/rules.c   | verified | Punctuation to PROSODY's marks: 834 times |
| 0x2341A260 | `oo_rules_stress_from` | src/text/rules.c   | verified | 834 times |
| 0x23418D40 | `oo_rules_stress`      | src/text/rules.c   | verified | PROSODY's marks onto the phonemes: 834 times from the pipeline (10940 marks). From `TTSPTS`, `TTSGetUnits` and `TTSGetPros` only compared |

The text API (`docs/api.md`): the first exports in C, the text input under them, and the queue's helpers for them. The harness calls `TTSSpeak` and `TTSTTP` for every case, so the corpus runs them whole. `orig_compare` builds a channel of test objects in the original's channel table (its input, both queues sharing a random language, a synthesiser's queue of changes, `TTSTTP`'s buffers), fakes the lock, the clock and the engine thread's wake-up, and calls the exports themselves; another test calls the helpers on their own, with the voice list for the voice changes in text.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23404550 | `oo_tts_speak`         | src/engine/api.c   | verified | `TTSSpeak`: every case. Its `TTSMute` is still the original's |
| 0x23404120 | `oo_tts_append_in_context` | src/engine/api.c | verified | Every case, from `TTSSpeak`. Context before and after the text only compared; no memory or room not reached |
| 0x23404420 | `oo_tts_speak_append`  | src/engine/api.c   | verified | Every case. Wakes the engine thread through `oo_plat_wake_engine` |
| 0x23403930 | `oo_tts_ttp`           | src/engine/api.c   | verified | `TTSTTP`: every case. Its guarded loop goes through `oo_plat_guarded`; a failure there not reached |
| 0x23401B30 | `oo_channel_lock`      | src/engine/lifecycle.c | verified | 90073 times, 89206 from the original's other exports and the engine thread |
| 0x23419860 | `oo_texts_add_text`    | src/text/input.c   | verified | 578 times. Changes past the text (held for the next one) only compared |
| 0x23417ED0 | `oo_symbol_add_newline` | src/text/input.c  | verified | |
| 0x234182E0 | `oo_symbol_load_params` | src/text/input.c  | verified | 8092 times |
| 0x23418250 | `oo_symbol_queue_change` | src/text/input.c | verified | 32880 times |
| 0x23419450 | `oo_syms_to_text`      | src/text/input.c   | verified | |
| 0x2341ECA0 | `oo_text_queue_clear`  | src/text/queue.c   | verified | 2601 times, 1734 from the original's channel reset (`0x234016F0`) |
| 0x2341ECC0 | `oo_text_queue_input`  | src/text/queue.c   | verified | |
| 0x2341ED00 | `oo_text_queue_load_params` | src/text/queue.c | verified | Also from the original's channel reset |
| 0x2341ED30 | `oo_text_queue_changes` | src/text/queue.c  | verified | |
| 0x2341EDB0 | `oo_text_queue_append` | src/text/queue.c   | verified | When the synthesis is not exact, the newline it adds carries `OO_SYM_TEXT_END` (OpenOrpheus's own, `docs/standalone.md`) |
| 0x2341EE30 | `oo_text_queue_counts` | src/text/queue.c   | verified | |
| 0x2341EE60 | `oo_text_queue_strings` | src/text/queue.c  | verified | |
| 0x2340D7D0 | `oo_params_apply_array` | src/engine/params.c | verified | Also from `0x234017E0` |
| 0x2340D810 | `oo_param_mask`        | src/engine/params.c | verified | 8220 times; also from `TTSPTS`, `TTSGetUnits` and `TTSGetPros`, which use the low 16 bits too. Parameters of 20 to 99 read the descriptions after the table, which the C has; from 100 on it gives 0 where the original reads further |
| 0x234184D0 | `oo_voice_key_find`    | src/engine/voicedata.c | verified | 586 times, every one found |
| 0x234230B0 | `oo_language_index`    | src/engine/voicedata.c | verified | 291 times, also from `TTSGetVoices` |
| 0x23412BE0 | `oo_synth_queue_changes` | src/synth/synth.c | verified | Also from `TTSPTS`, `TTSGetUnits` and `TTSGetPros` |

The other channel exports (`docs/api.md`, "Other channel functions") and the channel's small methods under them. The harness calls `TTSReadStatus`, `TTSGetParams`, `TTSDescParams`, `TTSGetVoices` and `TTSGetWaveFormat`, and `TTSMute` runs under `TTSSpeak` and the original's `TTSClose`; the rest are compared on the test channel, with `TTSMute`'s waits answered by a fake engine thread. Their debugger checks are the original's (`oo_plat_debugger_seen`, `oo_plat_refuse_debugger`).

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23403800 | `oo_tts_mute`          | src/engine/api.c   | verified | 867 times: from `TTSSpeak` and `TTSClose` |
| 0x23403890 | `oo_tts_read_status`   | src/engine/api.c   | verified | 49626 times (the harness polls it) |
| 0x234033F0 | `oo_tts_get_params`    | src/engine/api.c   | verified | Every case |
| 0x234032E0 | `oo_tts_desc_params`   | src/engine/api.c   | verified | Every case. Describes 18 of the 20 |
| 0x23404CD0 | `oo_tts_get_voices`    | src/engine/api.c   | verified | 291 times |
| 0x23404720 | `oo_tts_get_wave_format` | src/engine/api.c | verified | Every case |
| 0x23405AA0 | `oo_tts_append`        | src/engine/api.c   | compared | |
| 0x23404820 | `oo_tts_set_wave_format` | src/engine/api.c | compared | Changes nothing: PCM and the same `cbSize`, or 9 |
| 0x23404A20 | `oo_tts_set_audio_method` | src/engine/api.c | compared | The lock around `oo_channel_set_method`, which the channel test compares with the device too |
| 0x23404920 | `oo_tts_get_audio_method` | src/engine/api.c | compared | |
| 0x23404620 | `oo_tts_get_voice_data_ptr` | src/engine/api.c | compared | |
| 0x23404B20 | `oo_tts_set_status`    | src/engine/api.c   | compared | |
| 0x23402FA0 | `oo_tts_get_install_desc` | src/engine/api.c | compared | |
| 0x234034F0 | `oo_tts_get_param_value` | src/engine/api.c | compared | |
| 0x234045A0 | `oo_tts_inject_params` | src/engine/api.c   | compared | |
| 0x234035D0 | `oo_tts_get_charset`   | src/engine/api.c   | compared | Reads one entry past the table, writes one character past its block when all are taken, and takes the voice again each time |
| 0x23401A90 | `oo_channel_get_method` | src/engine/lifecycle.c | compared | |
| 0x23401A20 | `oo_channel_get_format` | src/engine/lifecycle.c | verified | |
| 0x23401A60 | `oo_channel_check_format` | src/engine/lifecycle.c | compared | |
| 0x234015F0 | `oo_channel_set_status` | src/engine/lifecycle.c | compared | |
| 0x234017E0 | `oo_channel_inject`    | src/engine/lifecycle.c | compared | |
| 0x2340D780 | `oo_params_clamp`      | src/engine/params.c | compared | |
| 0x234027D0 | `oo_language_id`       | src/engine/voicedata.c | compared | |
| 0x23424530 | `oo_voice_list_recent` | src/engine/voicedata.c | compared | |
| 0x23427E10 | `oo_voice_take_recent` | src/engine/voicedata.c | compared | |
| 0x23405140 | `oo_tts_close`         | src/engine/api.c   | verified | Every case. `orig_compare` closes whole channels from the destructor test's builder, with the engine thread played by a fake `Sleep` |
| 0x23405AD0 | `oo_tts_close_down`    | src/engine/api.c   | verified | Every case. Closes channels 0 to 31 |
| 0x234063F0 | `oo_engine_stop`       | src/engine/api.c   | verified | 867 times, also from `TTSOpen`, `TTSVersion` and the engine's start (`0x23406940`); the thread's end waited for 578 times. Its timer (`0x23407980`) and the device's unloading (`0x234014B0`) stay the original's, behind `src/platform.h` |
| 0x23402FF0 | `oo_tts_version`       | src/engine/api.c   | verified | Every case (the harness asks once). The engine's start (`0x23406940`) is still the original's; `orig_compare` fakes it, and the debugger check, to reach every path |
| 0x23404C20 | `oo_tts_get_langs`     | src/engine/api.c   | verified | Every case |
| 0x23403140 | `oo_tts_config`        | src/engine/api.c   | compared | Never run against the original's program: `orig_compare` fakes the original's helpers, which stay behind `src/platform.h` (is this `Oconfig.exe` `0x23424DB0`, bring its window forward `0x23402570`, run it `0x23424B90`) |
| 0x234031C0 | `oo_tts_dialog`        | src/engine/api.c   | compared | The same way. Only its third argument is read |
| 0x23402F70 | `oo_tts_startup`       | src/engine/api.c   | verified | Every case |
| 0x23404F60 | `oo_tts_open`          | src/engine/api.c   | verified | Every case, a callback channel. `orig_compare` opens whole channels with the constructor test's voice list and SFX folder, the engine's start, the debugger check and the device's loading faked (`0x23401390` stays the original's, behind `src/platform.h`), and reaches every refusal, method 0 and the failure path that destroys the new channel |
| 0x23405270 | `oo_tts_pts`           | src/engine/api.c   | verified | The 15 `pts` cases (the harness's `--pts`), through the pump to the audio. `orig_compare` adds its refusals, the one for a language without data among them |
| 0x234193B0 | `oo_syms_from_chars`   | src/text/input.c   | verified | Twice in each `pts` case (phonemes, prosody); and from `TTSGetUnits` and `TTSGetPros`. `orig_compare` on random tables |
| 0x23403D00 | `construct_array` (static) | src/engine/api.c | verified | The runtime's vector constructor iterator, for `TTSPTS`'s symbols |
| 0x23403D40 | `oo_tts_get_units`     | src/engine/api.c   | verified | Every case (the harness's `--ttp`, after the capture): its records up to the closing boundary, without the heap pointer at +0x7C. `orig_compare` adds its refusals. Its out-of-memory path (5) is reached by neither Its utterances (`run_utterance`, which `TTSGetPros` shares) call `oo_compact_new_utterance` after the levels, as the pump does (OpenOrpheus's own). |
| 0x234054F0 | `oo_tts_get_pros`      | src/engine/api.c   | verified | Every case, the same way: each phoneme's duration and pitch. **A fix:** it stops at the last phoneme, where the original runs on into symbols nothing set and past its arrays, and can crash (55 cases go that far). Every value is written before then, so none changes. Its out-of-memory path (5) is reached by neither the corpus nor `orig_compare` |

The SDK's single-channel wrappers, `TTS_xxx` (`docs/api.md`). Nothing in the corpus calls them (the harness uses the `TTS` functions), so all are compared only, on the test channel as channel 0. The engine's start and the configuration program's helpers are faked as in the test of `TTSVersion` and the others; `TTS_Open` is compared with `TTSOpen`, and `TTS_PTS`, `TTS_GetUnits` and `TTS_GetPros` with `TTSPTS`'s refusals.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23407CB0 | `oo_sdk_open`          | src/engine/api.c   | compared | `TTS_Open` and `TTS_Init` |
| 0x23407CD0 to 0x234080C0 | 27 more `oo_sdk_` wrappers | src/engine/api.c | compared | One for each `TTS_` export: close, version, config, dialog, the parameters, the character set, mute (its argument unused), status, text to phonemes and back, the units and prosody, append, speak, inject, the voice data, wave format and audio method, languages and voices (`TTS_GetVoices` reads channel 0's own array; its language -1 left out, where the original reads through NULL) |
| 0x234080E0 | `oo_sdk_audio_callback` | src/engine/api.c  | compared | The channel's callback `TTS_SetAudioMethod` installs; 16 without the SDK's |
| 0x23408110 | `oo_sdk_set_audio_method` | src/engine/api.c | compared | |

An utterance's preparation: what the synthesiser does as an utterance starts, before its blocks are made (from the pump, and from `TTSGetUnits` and `TTSGetPros` on the caller's thread). Every case runs it on the engine thread at 64 bits, and the low-level exports run it on the harness's thread at 53. `orig_compare` adds unit queues that reach the symbol limits and a boundary in the queue, which no case has. The step from unit to unit after each block (`oo_synth_step`) is listed here too, with the formant voices' tracks it plans.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23412E00 | `oo_synth_next_utterance` | src/synth/synth.c | verified | 2802 times in every case: the next utterance's symbols from the unit queue into the slots |
| 0x23413B00 | `oo_synth_split_positions` | src/synth/synth.c | verified | 1471 times in 155 cases: the voices that speak a phoneme in two positions (flag 0x100), every way of sharing the duration |
| 0x2340DB80 | `oo_synth_levels`      | src/synth/synth.c  | verified | 2802 times in every case, through `0x2340DE30`, a jump to it. The positions' levels: `pow` and the runtime's `log10` of two constants (below) on the x87 |
| 0x23410FE0 | `oo_pitch_reset`       | src/synth/prosody.c | verified | Every case, at every utterance (from 0x23412E00), so the rules that read the ending of the utterance before (`prev_ending`) never apply: 3.06's bug, which 3.03 does not have. The exact mode keeps it; OpenOrpheus's own `oo_pitch_next` (beside it) resets nothing when the synthesis is not exact (`docs/standalone.md`) |
| 0x23411040 | `oo_pitch_question`    | src/synth/prosody.c | verified | Every case |
| 0x234110A0 | `oo_pitch_ending`      | src/synth/prosody.c | verified | Every case |
| 0x23421B20 | `oo_sym_newline`       | src/text/symbols.c | verified | 77 times in 35 cases |
| 0x23413920 | `oo_synth_choose_segments` | src/synth/lunt.c | verified | Every case: each position's segments from the voice's LUNT rules (`docs/formats.md`) |
| 0x23421010 | `oo_lunt_find`         | src/synth/lunt.c   | verified | Every case, also from `oo_synth_select_units`. The factory voices' rules use only phonemes and one key: `orig_compare` covers the two keys and every class test |
| 0x23420C20, 0x23420C70 | `first1`, `first2` (static) | src/synth/lunt.c | verified | The two indexes |
| 0x23420E50 | `try_rule` (static)    | src/synth/lunt.c   | verified | A rule's target, left and right contexts |
| 0x234209F0 | `rule_result` (static) | src/synth/lunt.c   | verified | |
| 0x23420CF0 | `test_class` (static)  | src/synth/lunt.c   | compared | The class codes; no factory voice's rule has one |
| 0x23420A20, 0x23420A80, 0x23420AB0, 0x23420AE0, 0x23420B10, 0x23420B40, 0x23420B70, 0x23420BB0, 0x23420BF0 | the class tests (static) | src/synth/lunt.c | compared | |
| 0x2340FA30 | `oo_synth_start`       | src/synth/cursor.c | verified | 2802 times in every case: the cursor on the utterance's first position, its timing and seek, the tracks on its first two units, the units' resampler, the filters' and histories' state |
| 0x2340FCA0 | `oo_synth_step`        | src/synth/cursor.c | verified | 458942 times in every case, from `oo_channel_after_block`: to the next unit, the next position, one past the last position and the end |
| 0x2340F500 | `position_timing` (static) | src/synth/cursor.c | verified | A position's join, duration and seek end; its parts shortened to the seek 3390 times, in 140 cases |
| 0x2340EDB0 | `position_join` (static) | src/synth/cursor.c | verified | The join from the units' (`OO_UP_JOIN`) |
| 0x2340DB10 | `scale_parts` (static) | src/synth/cursor.c | verified | |
| 0x2340BBC0 | `seek_setup` (static)  | src/synth/cursor.c | verified | 37573 times in 155 cases. Every natural voice has flag 0x100 (two positions to a phoneme), so the stretch up to the biggest rise in level, for the others, is only compared |
| 0x2340C2C0 | `seek_rate_setup` (static) | src/synth/cursor.c | verified | |
| 0x2340F380 | `history_fill` (static) | src/synth/cursor.c | verified | The original takes the 15 words by value |
| 0x234124E0 | `oo_tracks_shift`      | src/synth/formant.c | verified | 85578 times in every case |
| 0x234125D0 | `oo_tracks_shift_end`  | src/synth/formant.c | verified | 2610 times in 299 cases |
| 0x23412610 | `oo_tracks_plan`       | src/synth/formant.c | verified | 85386 times in every case: each track's start, target and final values and its attack, hold and release from the units' SPKR records |
| 0x23421A60 | `track_slope` (static) | src/synth/formant.c | verified | |
| 0x23421BD0 | `oo_ms_at_speed`       | src/synth/formant.c | verified | 1573111 times in 301 cases, also from `oo_word_at_speed`. Speed 0 only compared |
| 0x234114C0 | `oo_unit_duration`     | src/synth/words.c  | verified | 70260 times in 301 cases, from the original's `0x23414390`: a unit's duration by the duration rules (`TDUR`) |
| 0x23410E50 | `oo_word_fit`          | src/synth/words.c  | verified | 28158 times in 299 cases; the units stretched to the contour in 5 |
| 0x23411A20 | `level_step` (static)  | src/synth/words.c  | verified | |
| 0x23411D10 | `oo_word_contour`      | src/synth/words.c  | verified | 16727 times in 301 cases, from the original's `0x23414740`: a word's contour from `TSTR` or `TTON` |
| 0x23412010 | `oo_word_at_speed`     | src/synth/words.c  | verified | 16727 times in 301 cases |
| 0x23410E00 | `oo_word_follow`       | src/synth/words.c  | verified | 19529 times in every case |
| 0x234112C0 | `oo_pitch_tune`        | src/synth/prosody.c | verified | 2802 times in every case: the tune's `TPIT` record and the first word's level |
| 0x23411380 | `oo_pitch_range`       | src/synth/prosody.c | verified | 2802 times in every case. Halved after an utterance that ended with 3 or 5: only compared |
| 0x234142A0 | `oo_synth_slot_events` | src/synth/utterance.c | verified | 79383 times in every case (5604 from the original's `0x23415050`): a change of voice 914 times, index marks in 3 cases, balance in every case |
| 0x23413230 | `take_change` (static) | src/synth/utterance.c | verified | 12849 times in every case; a pause in 2. A sound queued by a change is only compared |
| 0x234131D0 | `next_word` (static)   | src/synth/utterance.c | verified | 36256 times in every case |
| 0x23413500 | `phrase_mark` (static) | src/synth/utterance.c | verified | 7083 times in 288 cases, a '\|' in 42 |
| 0x23413550 | `word_place` (static)  | src/synth/utterance.c | verified | 16727 times in 301 cases |
| 0x23414390 | `word_phonemes` (static) | src/synth/utterance.c | verified | 16727 times in 301 cases. When the slot after the next is a boundary, the cursors move on and the slots read stay, as in the original |
| 0x23413010 | `oo_synth_pause`       | src/synth/utterance.c | verified | 2914 times in 302 cases, 132 from the original's `0x23415050` |
| 0x23413160 | `oo_synth_pause_for_ending` | src/synth/utterance.c | verified | 2782 times in 302 cases |
| 0x23414F70 | `oo_synth_skip_slots`  | src/synth/utterance.c | verified | 19529 times in every case |
| 0x23414740 | `oo_synth_read_word`   | src/synth/utterance.c | verified | 16727 times in 301 cases; a word with a tone (`TTON`) in 4. A `TTON` record of OpenOrpheus's own kind, which no voice of the original's has, goes to `oo_tone_contour` (`src/synth/tones.c`) after the word's speed instead of to `oo_word_contour` before it (and a question's words, once all are read, to `oo_tone_raise` or, Cantonese's, `oo_tone_raise_last`), and Swedish's and Norwegian's accents, another kind, to `oo_accent_contour` (`src/synth/accents.c`) |
| 0x234175C0 | `oo_sfx_queue`         | src/engine/sfx.c   | verified | 57676 times in 302 cases: the silences of pauses |
| 0x23415050 | `oo_synth_build_positions` | src/synth/utterance.c | verified | 2802 times in every case, from the pump and from `TTSGetUnits` and `TTSGetPros`: an utterance's positions from its slots. Silences still queued at the utterance's end only compared. OpenOrpheus's own in its improved mode: the pause at a phrase's end follows the speed (`phrase_pause_at_speed`, `docs/standalone.md`). Also its own: a voice's word pause (`word_pause`), which only Orpheus 1's Mike has |
| 0x23413710 | `positions_pitch` (static) | src/synth/utterance.c | verified | 2802 times in every case: each position's pitch at its middle |
| 0x23412F80 | `end_positions` (static) | src/synth/utterance.c | verified | |
| 0x2340D820 | `copy_words` (static)  | src/synth/utterance.c | verified | `__cdecl`, not the `__usercall` Hex-Rays shows |

Unit selection for the natural voices (`0x2340E110`, `oo_synth_select_units` below) keeps its candidate paths in a tree: one object for the whole engine at `0x2347FA80` (`oo_global_tree`), so two channels must not prepare utterances at once. Its nodes and the links listing a node's children are in growable arrays with rings of free indices. The corpus never needs more than 1000 of either, so growing is only compared, by `orig_compare` (`tree`), which also keeps its random trees the way the engine does: never a node whose parent has been freed (the original crashes on one).

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x23420780 | `oo_tree_init`         | src/synth/select.c | verified | 2802 times in every case: once an utterance |
| 0x23420610 | `oo_tree_free`         | src/synth/select.c | verified | 2802 times in every case |
| 0x23421220 | `oo_tree_add_child`    | src/synth/select.c | verified | 1773350 times in every case |
| 0x23421150 | `oo_tree_link_after`   | src/synth/select.c | verified | 3642491 times in every case, 1871943 of them from the original |
| 0x234211C0 | `oo_tree_link_remove`  | src/synth/select.c | verified | 3327017 times in every case |
| 0x23421290 | `oo_tree_delete`       | src/synth/select.c | verified | 1457876 times in 155 cases. It frees a node's first child, that child's first child and so on down, and leaves the other children in the pool, as the original does |
| 0x23421390 | `oo_tree_prune`        | src/synth/select.c | verified | 186127 times in 155 cases |
| 0x23420690, 0x234206F0 | `link_take`, `node_take` (static) | src/synth/select.c | verified | |
| 0x23420410, 0x234204C0 | `link_release`, `node_release` (static) | src/synth/select.c | verified | |
| 0x23420460 | `node_reset` (static)  | src/synth/select.c | verified | |
| 0x234204F0, 0x23420580 | `links_grow`, `nodes_grow` (static) | src/synth/select.c | compared | Never more than 1000 in the corpus |

The search itself (`src/synth/select.c`), on that tree, and the unit selection that runs it as an utterance starts: from position 2 to the boundary, each position's rule (`oo_lunt_find`) names an `LCND` entry and the search takes a step, or one without a rule; every 10 steps, and after a position of kind 1, 2 or 10 from the third, it keeps the 10 cheapest ends; the cheapest path's segments go into the positions from position 1. Its constants around the blank segment are one block of the original's `.data`, 0x23451DF4 to 0x23451E8F (`src/engine/pending.h`): a candidate whose first or last segment has no units (a space, about one in twenty) steps off the blank segment onto the 56 bytes before or after it, in the corpus 1.4 million times each way, and the C does the same. `orig_compare` (`search`) runs whole searches on random voices shaped like the shipped ones and reaches the two branches the corpus does not: a path's cost overflowing, and a candidate going past the last position.

| Address    | C function             | File               | Status   | Calls |
|------------|------------------------|--------------------|----------|-------|
| 0x2340E110 | `oo_synth_select_units` | src/synth/select.c | verified | 2802 times in every case: 26982 steps with a rule, the last one clamped to the end every time. `__thiscall`; the pump, `TTSGetUnits` and `TTSGetPros` call it, all C. `orig_compare` (`select`) runs it on random rules and tables |
| 0x2341F740 | `oo_search_start`      | src/synth/select.c | verified | 2802 times in every case |
| 0x2341FDD0 | `oo_search_add`        | src/synth/select.c | verified | 26982 times in every case: 1.77 million new ends, 53 million skipped as dearer than a full list's |
| 0x2341FB10 | `oo_search_no_rule`    | src/synth/select.c | verified | 21785 times in 151 cases, 2894 more from `oo_search_add` (an entry with no candidates) |
| 0x2341FBF0 | `oo_search_keep`       | src/synth/select.c | verified | 15692 times in every case. It prunes an end that is not cheaper than the dearest kept so far even while there is room, and drops one pushed off a full list without pruning it, as the original does |
| 0x2341F8A0 | `oo_search_path`       | src/synth/select.c | verified | 2802 times in every case |
| 0x2341F970 | `oo_search_apply`      | src/synth/select.c | verified | 2802 times in every case |
| 0x2341FAE0 | `oo_search_free_list`  | src/synth/select.c | verified | 2802 times in every case, 51569 in all |
| 0x2341F7C0 | `oo_search_end`        | src/synth/select.c | verified | 2802 times in every case |
| 0x2341F7E0 | `add_end` (static)     | src/synth/select.c | verified | |
| 0x2341F620 | `prosody_cost` (static) | src/synth/select.c | verified | 4.2 million times. Its 5000 for words both 0xFFFF but different can never be added: the original tests for it anyway |
| 0x2341F6B0 | `phoneme_cost` (static) | src/synth/select.c | verified | 15.3 million times |
| 0x2340D950 | `unit_distance` (static) | src/synth/select.c | verified | 63.9 million times |

C runtime (statically linked VC8 runtime, verified by `tests/unit/crt_compare.c` and the corpus):

| Address    | C function    | File              | Status   | Notes |
|------------|---------------|-------------------|----------|-------|
| 0x2343288E | `oo_crt_exp`  | src/fp/crtmath.c  | verified | `__exp_pentium4`, used via `__CIexp` / `_exp` |
| 0x23432FDE | `oo_crt_cos`  | src/fp/crtmath.c  | verified | `__cos_pentium4`, used via `__CIcos` / `_cos` |
| 0x2342C8C0 | `oo_crt_ceil`  | src/fp/crtmath.c | verified | `ceil`: both of its paths are exact, so the port works on the bits. `crt_compare`: random bit patterns, ranges and specials |
| 0x2342C1B0 | `oo_crt_log10_const` | src/fp/crtmath.c | verified | `__CIlog10` at the only two values the engine takes it, 16384 and 200: two doubles, which `crt_compare` checks against the original's (all 80 bits of its result) |
| 0x2342BB40 | `oo_crt_ftol2` | src/fp/crtmath.c | verified | `__ftol2_sse`, the SSE2 path: what `(int)` of a floating-point value compiles to |
| 0x23433549 | `oo_crt_pow`   | src/fp/crtmath.c | verified | `__pow_pentium4`, every path, transcribed instruction by instruction (XMM registers as two lanes). `crt_compare`: 12 million cases and the special values pairwise. Used by the formant synthesiser's constructor, the positions' levels and one other function not decompiled yet (`0x23416880`) |
| 0x2342BDB0 | `oo_crt_sqrt`  | src/fp/crtmath.c | verified | `__CIsqrt`: `fsqrt`, then a double unless the control word is the default. `orig_compare` checks it at every precision, with `exp` and `cos` |
| 0x2342BE77 | `oo_crt_rand`  | src/common/crtrand.c | verified | `rand()`, state per thread. The hybrid build calls the original's, which other original code still shares; `orig_compare` checks the port |
| 0x2342BE6A | `oo_crt_srand` | src/common/crtrand.c | verified | `srand()` |

Also in place: `src/fp/x87.c`, the x87 model (checked against the hardware).

About 744 of the original's functions are not library code.
