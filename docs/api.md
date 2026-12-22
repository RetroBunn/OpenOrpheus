# Engine API

Sources: the Orpheus SDK help (`orig/OrpheusSDK.chm`, not committed), which documents
the single-channel `TTS_xxx` API, and the disassembly of `A3s.dll` 3.06. Where the SDK
and the code disagree, the code wins. `tools/harness/orpheus_api.h` has the
declarations.

## Two export families

- `TTSxxx`: the multi-channel API. Every call takes a channel handle first (up to
  32 channels), except `TTSStartUp`, `TTSCloseDown`, `TTSVersion` and `TTSGetLangs`.
- `TTS_xxx`: the SDK's documented single-channel API. These are thin wrappers that
  pass channel 0, for example `TTS_Speak(...)` calls `TTSSpeak(0, ...)`. `TTS_Init` and `TTS_Open`
  are the same function, which calls `TTSOpen(&h, AUDMETHOD_INTERNAL, NULL)`. All of them are in
  `src/engine/api.c` (`oo_sdk_...`). A few do more:
  - `TTS_Mute` ignores its argument and mutes channel 0.
  - `TTS_GetVoices` gives the SDK's 144-byte records, made from the engine's 148-byte ones without
    their prosody scale (`oo_sdk_voice_info`). It reads those from channel 0's own array, not
    through the pointer `TTSGetVoices` gave, so for the language -1 (which makes no new array) it
    copies whatever an earlier call left, or reads through NULL. Its copy is never freed.
    `TTS_GetVoicesEx` gives the engine's records as they are.
  - `TTS_SetAudioMethod(method, fn)` takes the SDK's 4-argument callback, keeps it in one global for
    every channel, and gives channel 0 a function that calls it without the channel argument and
    returns 16 when none is set.

`TTSOpen(&chan, method, fn)` with `method == 0` uses channel 0 and loads the internal
audio DLL. Any other method takes the first free channel from 1 to 31.

## Text and parameters

- Text is UTF-16, given with a length, and need not be NUL-terminated.
- `TTSPARAM` is `{TextIndex, PhonIndex, ParamIndex, PValue}` (16 bytes). Positions must
  be in ascending order.
- Parameter numbers follow the order of the SDK table. The code confirms them: 7 and 12 select
  the voice, 14 is an index mark, and `TTSInjectParams` accepts exactly 0, 1 and 8–11.

| #  | Name (from TTSDescParams)  | Range        | Notes |
|---:|----------------------------|--------------|-------|
| 0  | Speed (wpm)                | 10–1000      | The SDK says 10–700 |
| 1  | Pitch Base (Hz)            | 50–500       | Reset to the voice's default pitch on a voice change |
| 2  | Spelling                   | 0–31         | |
| 3  | Skim Reading Level         | 0–8          | |
| 4  | Pause (ms)                 | 0–100        | Inserts a pause |
| 5  | Word Pause (ms)            | 0–1000       | |
| 6  | Phrase Pause (ms)          | 0–2000       | 250 by default; half at a comma. In the original the same at every speed; in OpenOrpheus its length at speed 100 (`docs/standalone.md`) |
| 7  | Voice                      | 0–63         | Index within the current language |
| 8  | Volume (%)                 | 0–100        | |
| 9  | Balance (%)                | -100–100     | |
| 10 | Bass Lift (%)              | -100–100     | Post-filter, see `sub_23401860` |
| 11 | High Lift (%)              | -100–100     | Post-filter |
| 12 | Language ID                | 0–(n-1)      | **Index** into the `TTSGetLangs` list, not the language code |
| 13 | Sound Effect Index         | 0–(n-2)      | n effects: the silence and the built-in beep come first. Screen readers such as SuperNova and SAM play them, for instance to mark capital letters, with the sound chosen in their control panel; the SAPI version hardly uses them |
| 14 | Index Value                |              | Index mark; reported in the callback as an `AUCTL` |
| 15 | Exceptions                 | 0–1          | User pronunciation exceptions |
| 16 | Anomalies                  | 0–1          | |
| 17 | Prosody Scale              | 0–100        | Not in the SDK. The voice's own value when a channel opens |
| 18 | Interpolation Speed (wpm)  | 10–1000      | Not in the SDK; 100 by default |
| 19 | Override Skim Level        | -1–1         | Not in the SDK |

The descriptions are the engine's table at `0x234511C8`: a kind (1 a range, 0 a list whose length
the channel sets when it opens, 2 an index mark), the smallest and largest value, and the name.
The defaults are at `0x23451128` (`src/engine/params.c`).

The engine **remembers parameters between sessions** (in the registry). Anything a
caller does not set comes from the last session.

## Languages and voices

- `TTSGetLangs` returns 140-byte records: `IDNum`, `Name[64]`, then four WORDs. The SDK lists three.
- `TTSGetVoices(chan, langCode, ...)` returns 148-byte records. The public `TTS_GetVoices`
  converts these to the SDK's 144-byte `TTSVOICEINFO` by dropping the DWORD at offset 132.
- `uid` = language code in the high word, voice number in the low word. The factory voices have
  `LLLL0200` (formant) and `LLLL1000`/`LLLL1001` (natural).
- Voice indices depend on the voice set, so identify voices by `uid`.

## Audio

- The format is fixed at 16-bit mono PCM, 22050 Hz on this installation (the sample rate is a global).
  `TTSSetWaveFormat` changes nothing (see below).
- The rate is the registry value `SampleRate`, default 22050. Its entry in the engine's settings table
  is at `0x23451828` (six DWORDs per entry: name, type, address of the global, 0, address of the
  default, 0); the table gives no range. The neighbouring entries are `SpeechOnOff`, `SFXVolume`
  (default 40, the percentage applied to sound effects), `SynThreshold` (default 100) and `MuteType`.
  Every channel is opened at this rate. The resampler converts pauses and sound effects (11025 Hz)
  and the natural voices (16000 Hz in 3.06, 22050 Hz in OpenOrpheus's data, `docs/languages.md`) to
  it, by the nearest L/M with factors up to 11 (`src/audio/resample.h`), or copies them when the rates
  are the same; the formant voices don't go through it.
- Audio methods: 0 internal (through the audio DLL), 1 callback, 2 external (the default for a new channel; it never
  delivers audio), 128 (undocumented: buffers are dropped).
- Callback: `DWORD WINAPI fn(DWORD chan, short *pcm, DWORD n, AUCTL *ctl, DWORD nctl)`.
  The SDK's 4-argument `CLIENTAUDIOFN` is the same without `chan`. It is called on the
  engine's thread. **Returning 0 means the buffer was consumed.** Any other value makes the engine
  keep the buffer and retry. The SDK says to return the number of samples written, which the code
  does not match.
- `AUCTL` is `{pos, type, value}`, where `pos` is the sample offset within the buffer. Types seen:
  2 is an index mark, with the `TTS_MARK` value; 1 is volume, sent at the start of speech with
  value `0x00640064`, which looks like two 16-bit percentages (100 and 100). Index marks do not change the audio.
- **Low pitch stalls.** Below a voice-dependent pitch base (63 Hz for the US formant voice and
  64 Hz for Brad), the engine stays "talking" and never produces audio, while the CPU stays idle.
  The documented minimum is 50. See `tests/README.md`. `OpenOrpheus.dll` speaks at all of them, unless
  it is set to the original's synthesis (`docs/standalone.md`).

## Text to phonemes

`TTSTTP(chan, nParams, params, nText, text, &gram, &phon, &pros)` runs synchronously on the
caller's thread. It returns three NUL-terminated strings owned by the engine, in the SDK's order
(grammar, phonemes, prosody). The symbols are in the SDK's Appendix B. Example for "The quick brown
fox": phonemes `-dx +KWik -BRwN (FQkS`. For Mandarin 3.06 gives pinyin of a kind, with tone marks;
OpenOrpheus gives its own phonemes' symbols (`00086.phm`, `docs/mandarin.md`).
`src/engine/api.c` has it. It runs the text through the channel's second queue (+0x4C), clause by
clause, and the strings are the last three stages' symbols. The parameters are only read, never
written back (the SDK says `PhonIndex` is), and they are applied to the channel's own values too,
so they outlast the call. An exception inside the clause loop is caught: the strings are given back
and it returns 5.

## Phonemes to speech

`TTSPTS(chan, nParams, params, nPhon, phon, nPros, pros)` speaks phonemes and prosody marks as
`TTSTTP` gives them (`src/engine/api.c`):

- It returns 4 for no such channel, 5 for parameters without their array, and 0 at once when there
  are no phonemes or no prosody. It returns 15 when it cannot have the channel's lock in 50 ms.
- It looks up the synthesiser's language and voice (parameters 12 and 7, as they stand before this
  call's parameters) and returns 8 when that voice has no language data. The lookup takes a user of
  the voice that is never given back.
- The phonemes become symbols through that language's `DFPH` table and the prosody through its
  `DFPR` table; a character the table lacks stays itself, with no flags. The prosody then marks the
  phonemes' stress, as in the text half.
- Each parameter marks the phoneme at its `PhonIndex` (the last phoneme when the index is past the
  end): it adds the parameter's mask to the symbol's flags and counts it. The synthesiser's
  parameters are reloaded from the channel's, and these parameters are queued in it.
- The phonemes go to the unit queue, and one pump synthesises the first block of audio on the
  caller's thread; the engine thread makes the rest. It returns 0.

The corpus speaks some cases this way (`mode = "pts"`, the harness's `--pts`): `TTSTTP`'s phonemes
and prosody for the text, with each parameter's position taken as its phoneme position.

## Units and prosody

`TTSGetUnits(chan, nParams, params, nPhon, phon, nPros, pros, &units)` and
`TTSGetPros(chan, nParams, params, nPhon, phon, nPros, pros, &durn, &pitch)` start as `TTSPTS`
does, with the same refusals, and put the phonemes in the unit queue the same way. Then, under the
channel's lock, they synthesise utterances from the queue to their end and throw the sound away, for
what they leave in the synthesiser's positions (204-byte records, `oo_position`). They return 5,
with the phonemes left queued, when their output buffers cannot be had.

- `TTSGetUnits` takes the first utterance only and leaves the rest queued, where the engine thread
  will speak them. It gives a pointer to that utterance's positions, its count + 4 of them, in the
  channel's buffer +0x94: the SDK's `TGT_FEATURESPEC` array. It gives no count; the records start and
  end with a boundary whose code (+0x02) is 0xE7FF. With no utterance it leaves the pointer as it was.
  Each record holds a heap pointer at +0x7C.
- `TTSGetPros` gives two arrays as long as the phonemes, in the channel's buffers +0x8C and +0x90:
  each phoneme's duration in milliseconds (the position's +0x18) and its target pitch in Hz (+0x16),
  as the SDK says. It goes through the utterances and, from each one's third position on, gives each
  phoneme a position, or 0s. A phoneme of class 0x1000 or 0x2000 (its symbol's flags & 0xF000) or
  with no flags gets 0s. One of class 0x4000 or 0x8000 takes a position only when that position's
  code is a space. Any other takes one, and the next one's duration too when the voice's flags have
  0x100. Phonemes that no utterance reaches get 0s. When an utterance has more positions than
  phonemes are left, the original goes on past the last phoneme: it reads symbols that nothing set,
  which decide how far it goes, writes past both arrays, and can crash (it did in the corpus).
  OpenOrpheus stops at the last phoneme; every value is written before then, so none changes. Afterwards the channel can report talking
  for good (`TTSReadStatus`), with nothing left to say, until it is muted or closed: the
  utterances it ran never went through the pump's end.

The harness writes what both give, for `TTSTTP`'s phonemes and prosody, into every case's
`.ttp.txt` (after the audio has been captured), so the corpus checks them. `TTSGetUnits` goes first,
on the channel the capture left idle; its records are written up to the closing boundary, without
+0x7C. The harness then waits while the engine thread speaks what it left queued, so that
`TTSGetPros` also starts from an idle channel, and waits again before closing. After a stalled
capture neither is called.

## Text into a channel

`TTSSpeak(chan, nParams, params, nText, text)` mutes the channel, then calls
`TTSAppendInContext(chan, nParams, params, nText, text, 0, nText)` and `TTSSpeakAppend(chan)`.

- `TTSAppendInContext(chan, nParams, params, nText, text, context, end)` puts the text into the
  channel's input object, a symbol per character, each parameter change on the symbol at its
  `TextIndex` (changes past the text wait for the next text). For text before `context` and from
  `end` on it adds changes of parameter 19 (Override Skim Level) to -1 and back to 0, so that text
  is context, not read. The changes also go to the main queue's four TEXTS stages and to the
  synthesiser, and to the channel's parameters. The first index mark within the text becomes
  `TTSReadStatus`'s queued mark when none is queued and the channel is not talking.
- `TTSSpeakAppend(chan)` ends the input with a newline, copies it into the main queue's first stage
  and wakes the engine thread (message 0x8028 and its event).

All of them wait at most 50 ms for the channel's lock (else 15) and return 4 for no such channel,
5 for a missing array or an exception caught, and 6 when there is no memory or room.

## Other channel functions

These are in `src/engine/api.c` too. Most take the channel's lock as above and guard their work
(an exception gives 5).

- `TTSMute(chan)` sets the channel's mute flag, posts message 0x801E to the engine thread, sets
  its event, and waits up to 100 × 5 ms for the engine thread to clear the flag. It returns 0 either
  way. In the original, a channel muted while it is still synthesising an utterance goes on
  reporting talking (`TTSReadStatus`) until its next utterance ends: the reset leaves the
  synthesiser's state short of "utterance over" (2, which `oo_synth_has_work` tests), and only the
  end of an utterance sets it. It does this with its own audio device and through the hybrid; muted
  after the whole utterance has been synthesised (the device still playing it), the channel stops
  talking. OpenOrpheus's reset ends the utterance, so a muted channel stops talking either way; no
  sample changes.
- `TTSAppend` is `TTSAppendInContext` with no context.
- `TTSGetParams(chan, values)` copies the channel's 20 values. `TTSDescParams(chan, &n, &descs)`
  gives the address of the channel's descriptions and n = 18: the last two parameters (18 and 19)
  are not described.
- `TTSGetParamValue(chan, k, value, &out)` gives the value the channel would keep: for 12 the
  language's id at that index (0 when there is none), for 14 the value as it is, otherwise the
  value within the parameter's limits. 7 for k of 20 and up.
- `TTSInjectParams(chan, n, params)` applies changes of parameters 0, 1 and 8 to 11 at once, to the
  channel and the synthesiser, and returns 7 when none of them was there (0 for n = 0). It sets
  the engine thread's event even when it could not take the lock.
- `TTSGetWaveFormat` copies the format; `TTSSetWaveFormat` changes nothing: it returns 0 when the
  format given is PCM and its last field (`cbSize`) matches the channel's, else 9.
- `TTSGetAudioMethod`, `TTSSetAudioMethod` (`oo_channel_set_method`), `TTSGetVoiceDataPtr` (the
  synthesiser's voice header) and `TTSSetStatus(chan, {flag, mark})` (the audio device's status,
  9 for the internal device).
- `TTSReadStatus(chan, {talking, mark})` gives 1 and the queued index mark when one is queued,
  else whether the channel is talking and its last mark.
- `TTSGetVoices(chan, lang, &n, &infos)`: for -1 only n, the number of voices of every language.
- `TTSGetCharSet(chan, &n, &chars, which)` gives the characters of the DFTX table whose flags have
  the bits `which` (1 to 15) picks: 0x80, 0x200, 0x1 and 0x100 for its four bits; n counts the
  final 0. It reads the table of the voice taken most recently, and takes that voice again, so
  every call adds a user that is never given back. It reads one entry past the table and, when
  every character is taken, writes one past what it allocated.

`TTSStartUp()` starts the engine (see below) under the engine's lock and returns the start's result.
`TTSOpen(&chan, method, callback)` starts it too, then opens a channel:

- It returns 18 when 32 channels are open, when it sees a debugger, or when speech is switched off
  (the first of the engine's settings, "Speech On/Off"). It returns 16 (DEMO_EXPIRED) when the
  install description's byte +0x11 says the evaluation has ended. In these last two cases it stops
  the engine again.
- Method 0, the internal audio device, takes channel 0. It returns 1 (OPEN) when channel 0 is open,
  and otherwise loads the device's DLL first (`OrpABF.dll`, or `OrpDSF.dll` when the settings' output
  type is 1), returning 2 when it cannot. Other methods take the first free channel from 1 to 31, or
  return 18 when none is free. So a callback channel is never channel 0.
- It makes the channel (0x3830 bytes) and gives it its method. If that fails (9 for a callback
  method without a callback, or the device's error) it destroys the channel and returns the error.
  Otherwise it puts the channel in the table, raises the count of open channels and the table's
  high-water mark, marks the channel as handed over (+0x50), gives its number, unlocks it and mutes
  it, and returns 0.

`TTSClose(chan)` mutes the channel, asks the engine thread to let it go (message 0x8014) and waits
up to 10 × 10 ms for it to clear the channel's +0x50. For channel 0 it unloads the internal audio
device. Under the engine's lock it unloads the channel's sound effects, destroys and frees the
channel, lowers the count of open channels and, when this was the highest, the table's high-water
mark (never below 1: channel 0 is not looked at). When no channel is left open it stops the engine
thread: it kills its timer, posts 0x800A, sets its event and waits up to 5 s for the thread. It
returns 0, or 4 for no such channel. `TTSCloseDown` closes channels 0 to 31 (32 stays open) and
returns the stop's result: 1 while channels are still open, else 0.

`TTSReadStatus`, `TTSDescParams` and `TTSGetInstallDesc` check for a debugger: if one is attached
the process ends, and `TTSReadStatus` returns 18 when it sees one (also through a SoftICE device
or breakpoints planted in its own checks). The C keeps these checks behind `src/platform.h`: the
hybrid calls the original's, a portable build has none.

## Version, languages and the configuration program

`TTSVersion(info)` and `TTSGetLangs(count, langs)` first start the engine (`0x23406940`, still the
original's). The first call starts the engine thread and waits up to 500 × 10 ms for it to come up,
then as long again for the start-up to finish. It returns 18 when the thread does not start, 14
(INVALID_INST) when the install description's +0x08 is 1, and 8 when no language or voice list
could be made, stopping the thread again in each case.

- `TTSVersion` gives 3.06 (`OpenOrpheus.dll` gives its own version, 1.00) and flags: 1 for an evaluation copy (the install description's byte +0x0E,
  which also makes the engine thread name its window "Orpheus TTS Evaluation"), 2 from its byte
  +0x10, and 4 when the engine's folder has no `Orpheus.dll`. With NULL it gives nothing. Then it
  stops the engine again, which does nothing while a channel is open. When it sees a debugger it
  returns 18 and leaves the engine running; an exception while it writes also returns 18, after the
  stop.
- `TTSGetLangs` gives the number of languages and a pointer to the engine's own array of 140-byte
  records, and leaves the engine running. An exception returns 5.

`TTSConfig()` and `TTSDialog(a, b, pages, c, d)` run the configuration program, `Oconfig.exe` from
the engine's folder, and wait for it to end, dispatching the calling thread's messages meanwhile.
`TTSConfig` opens its About page. `TTSDialog` opens the page `pages` asks for: the first of 0x20000
(`-audio`), 0x40000 (`-language`), 0x80000 (`-advances`), 0x100000 (`-voice`) and 0x200000
(`-activate`), else `-about`. Both return 1 when the program's exit code is not 0, else 0.

- When a window of class and title `OCONFIG` is open, they bring it forward instead and return 0.
  When Windows refuses `SetForegroundWindow`, they register a hot key and press it with `SendInput`
  first.
- When the calling process is `Oconfig.exe` itself, they do nothing.
- `TTSDialog` returns 18 when it sees a debugger, and reads none of its other arguments.

OpenOrpheus's own configuration program will be `OpenOConfig.exe`, a port of the original's dialogs,
and its window's class and title will be `OpenOConfig`. The different names keep it from clashing
with a commercial release's `Oconfig.exe` installed beside it: neither engine raises the other's
window or runs the other's program. The C functions reach the program through `src/platform.h`, and
the hybrid still runs the original's.

## The install description

`TTSGetInstallDesc(&desc)` gives a pointer to the engine's own record (`src/engine/install.h`, 0x76C
bytes on x86), which the engine thread fills as it starts: the engine's module (+0x00); the mode
(+0x04: 1, or 2 for the pen-drive edition, which keeps its settings elsewhere); the licence's state
(+0x08: 3 activated; 1 invalid, 2 evaluation, 4 temporary, 5 timed out, 6 the evaluation over); six
flags (+0x0C: the settings store is read; +0x0E: an evaluation copy; +0x10: a beta; +0x11: the
evaluation has ended); the engine's folder (+0x12); and the product (+0x220): its name, code, version,
location, the prompts' language number and the activation language, build and beta numbers, user and
company. The product comes from what Meridian One's installer recorded in the registry when it
recorded this engine's folder (or the folder above it); otherwise from the engine's defaults ("Orpheus
TTS ", "ORP", "3.06", build 116, user "User", company "Merdian One Speech", as the original spells it),
with the user's locale's language number and the engine's folder. OpenOrpheus has no licence and reads
no installer's key: its record is the activated original's with the defaults.

## Threads

`TTSStartUp` starts the engine thread (`StartAddress`, 0x234064F0). It runs a message
loop and does the synthesis: `sub_23406280` calls `sub_23401F60`, which calls `sub_23407730`.
`TTSSpeak` only queues the text and posts a message to that thread. `TTSPTS`, `TTSGetPros`
and `TTSGetUnits` run synthesis on the caller's thread instead.

## Error codes

These follow the SDK table order: 0 SUCCESS, 1 OPEN, 2 NO_AUDIO, 3 NO_TIMER, 4 CLOSED,
5 EXCEPT, 6 MEMORY, 7 PARNUM, 8 NO_LANG, 9 ARGUMENT, 10–13 INVALID_TEXT/GRAM/PHON/PROS,
14 INVALID_INST, 15 FAIL (also returned when the channel lock times out after 50 ms), 16 DEMO_EXPIRED.
17 is undocumented. 18 is returned when the activation check fails or the engine thread does not
start, and by `TTSReadStatus`, `TTSVersion` and `TTSDialog` when they see a debugger.
