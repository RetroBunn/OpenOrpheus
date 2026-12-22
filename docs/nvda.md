# OpenOrpheus for NVDA

`platform/nvda` is an NVDA add-on that makes OpenOrpheus one of NVDA's synthesizers. It runs in
NVDA 2019.3 and later (its manifest names 2027.1 as the last tested). The engine runs in NVDA's own process, and NVDA is
a 64-bit program from 2026.1 and was a 32-bit one before, so the add-on carries both `OpenOrpheus.dll`s and
the driver loads the one of NVDA's width. The add-on's API is NVDA's as its source gives it.

## Building it

    cmake --preset x86
    cmake --build --preset x86-release
    cmake --preset x64
    cmake --build --preset x64-release
    python platform/nvda/build_addon.py

This writes `build/nvda/openOrpheus-<version>.nvda-addon`: the manifest, the driver
(`synthDrivers/openorpheus`), and beside it the 32-bit `OpenOrpheus.dll` and the engine's data (`data/`,
with the five compact voices, and each language's rule file built from `languages/`, as beside the built engine), the 32-bit configuration program and exceptions editor (`OpenOConfig.exe`, `OpenOExn.dll`), with
OpenOrpheus's licence and notice (`LICENSE.txt`, `NOTICE-OpenOrpheus.txt`) beside the data's `NOTICE`, and the
Tools menu's item (`globalPlugins/openorpheus.py`). It is about 67 MB, the voices most of it.
The 64-bit `OpenOrpheus.dll` is alone in `x64` below them, and reads the voices in the folder above, as the SAPI 5
voices' installer lays them out (`docs/sapi.md`): one copy of the voices, and a configuration program that every Windows
runs.

## The first voice

With no voice saved, the driver starts with NVDA's language: its default voice, or its first where none is marked as
the default. On English Windows of any country NVDA's language is plain "en", which the driver reads as Windows's own language
(`_englishDialect`): US English starts with Synthetic Dave, UK English with Carol. Windows in another language and NVDA in
English is US English. Text marked as plain "en" is read the same way.

## Older NVDAs

What differs in them, from NVDA's source at each release, and what the driver does:

- Until 2024.1 NVDA ran on Python 3.7, so the annotations are left unevaluated (`from __future__ import annotations`).
- Until 2025.1 the output device was in the speech settings, as a name, and a player could play through waveOut, a
  chunk at a time: it is asked to gather small chunks (`buffered`), as NVDA's own eSpeak driver asked it (`_makePlayer`).
- Until 2022.1 the symbol levels were constants of `characterProcessing` (`_lowestSymbolLevel`).
- Until 2023.1 `loadSettings` read every setting from the configuration, also one that is not saved, as the language box
  is not. The first start worked and every later one failed with a `KeyError`; and once the settings ring had been
  used on the box, the language it left there could replace the saved voice. The driver puts the saved voice's language
  there first (`loadSettings`).

This was checked outside NVDA, on 32-bit Python 3.7 with 2019.3's own player, speech commands, synthesizer class,
settings ring and voice panel, not in a running 2019.3. The add-on was tried in NVDA 2023.3.4 on Windows 7,
the last to run there, and works.

## The 64-bit engine

The `x64` preset builds what needs no original: the engine (`oo_core`), `OpenOrpheus.dll` with its data,
`OpenOConfig.exe` and `OpenOExn.dll`, the harness, `oo_extract` and `x87_vectors`. The hybrid, `orig_compare`, `crt_compare` and `x87_hw_test`
load or reproduce the 32-bit original and are built by the `x86` preset only. The 64-bit engine gives
the same audio as the 32-bit one: the corpus runs through both, each with its own harness,

    python tools/corpus.py run --dll build/x86/Release/OpenOrpheus.dll --out <dir32>
    python tools/corpus.py run --dll build/x64/Release/OpenOrpheus.dll
        --harness C:/.../build/x64/tools/harness/Release/orpheus_harness.exe --out <dir64>
    python tools/corpus.py compare <dir32>/manifest.tsv <dir64>

(the harness's path absolute), and all 320 cases are identical. The API is the original's, with its records naturally aligned:
`TTSDescParams`'s descriptions are 24 bytes (the name's pointer after 4 bytes of padding), and
`TTSGetUnits`'s positions 216 (their heap pointer at +0x80, the rest from +0x88); the others hold no
pointer and keep their sizes.

The engine in the add-on makes OpenOrpheus's improvements to the synthesis (no buzz and no distortion at high pitches in the formant voices, clear breathy voices,
speech at the lowest pitches, smooth joins in the natural voices), as `OpenOrpheus.dll` does unless its settings ask for the original's exactly
(`docs/standalone.md`, "Its improvements to the synthesis").

## Configure OpenOrpheus, in the Tools menu

The add-on puts "Configure OpenOrpheus..." in NVDA's Tools menu (`globalPlugins/openorpheus.py`, as NVDA's own Remote
Access adds its menu there: an item of `gui.mainFrame.sysTrayIcon.toolsMenu`, bound on the tray icon, taken away when the
plugin ends; none on NVDA's secure screens). It runs `OpenOConfig.exe` beside the driver, on its Voices page, to make
voices and change them (`docs/standalone.md`); a second choice while it is open brings it forward. The program is the
32-bit build, whichever NVDA is; there is a 64-bit build of the same code too, with its dialogs checked byte for byte against the original's in both
widths; the exceptions editor reads the engine's parameter descriptions by their size, 16 bytes in the 32-bit engine and
24 in the 64-bit one (the original reads them 16 apart).

The program keeps the voices and settings where the engine reads them when it starts (the voice lists in
`%APPDATA%\OpenOrpheus\PlusSettings`, the settings in `HKCU\Software\OpenOrpheus`), so once it is closed, if
OpenOrpheus is NVDA's synthesizer, the plugin loads it again (`synthDriverHandler.setSynth`, which saves its settings
first): the driver's engine shuts down and starts again, and what was made or changed is there. The program's exit code
does not say whether anything was saved, so this is done whenever it closes. The plugin starts the program itself, not
through the engine's `TTSDialog`, which holds the engine's lock until the program closes and so would keep NVDA from
speaking while it is open.

## The driver

`synthDrivers/openorpheus/__init__.py` is the driver and `_orpheus.py` its binding to the DLL (ctypes).

- The engine runs on its own thread and gives its audio to a callback (audio method 1), a block at a
  time. The callback only queues the block, so the engine's thread never waits on the audio device; a
  feeder thread plays the blocks through NVDA's own player (`nvwave.WavePlayer`), on the output device
  NVDA's settings name. When the queue holds two seconds of audio, the callback refuses the next block,
  which the engine keeps and offers again a tick later.
- The feeder hands the player everything queued at once, split only at index marks and pauses: the
  player's C code then keeps its device (a 400 ms buffer, topped up when it is half empty) supplied
  while the feeder waits outside Python's lock. Fed a block at a time (one tick's, about 60 ms), the
  feeder had to win Python's lock back every 60 ms, and when NVDA's own work held it for longer than
  the buffer lasted, the speech broke up.
- NVDA's player cuts the silence at the start of speech (its `trimLeadingSilence` setting), so the
  first syllable could reach it as a sliver of a few milliseconds, played out before the engine's next
  block came a tick later: a break in the first syllable of nearly every item read, with the formant
  voices (whose synthesis is the slowest). At the start of speech the feeder holds the audio back until
  50 ms of it lie past the silence NVDA would trim (samples within 32767 / 1024 of zero, as in
  `silenceDetect.h`), or the speech ends.
- Each `speak` is one `TTSAppend` and `TTSSpeakAppend`: the text, with the settings as parameter
  changes at its start (the voice, speed, pitch, prosody scale, volume) and NVDA's commands as changes
  at their places: `PitchCommand`, `RateCommand` and `VolumeCommand` as parameters 1, 0 and 8,
  `CharacterModeCommand` as spelling (parameter 2: 3, letters and digits one at a time), and
  `LangChangeCommand` as the default voice of the installed language that fits, if any.
- Index marks (parameter 14) carry NVDA's `IndexCommand`s, `BreakCommand`s and the end of each
  sequence. The engine keeps only the last change of a parameter at any one place in the text, so two
  indexes at the same place would lose one: the driver sends one mark of its own at each such place, a
  number above NVDA's indexes (which run from 1 to 9999), and keeps what it stands for. When its mark
  comes, in the order the sequence gave them, the feeder reports NVDA's indexes as the audio before them
  ends, plays a pause's silence, or notes the sequence's end.
- A sequence is over when its end mark has come and the engine no longer reports talking
  (`TTSReadStatus`): the engine stops talking only in the tick that hands over its last block. The
  feeder then waits for the player to finish and reports `synthDoneSpeaking`.
- `cancel` stops the player and mutes the engine (`TTSMute`); blocks queued before, or given while the
  engine mutes, are dropped.

The settings are NVDA's: language, voice, rate, pitch, inflection and volume.

The language box lists the installed languages by NVDA's names for them, in NVDA's language (the engine's own
names for Putonghua and Cantonese, which Windows names only as they are written). The voice box has the voices
of that language. Choosing a language keeps the voice: it goes to the same one there, which is the one with the same
second half of its id (Synthetic Andy in English is Synthetic Andy in Greek and Pierre in French, Mike is Miguel in Spanish, Brad
in US English is Alan in UK English and Anders in Swedish), and to the language's default where it has none (Brad in
Greek). The voice the user chose is remembered through that, so that going back, or on to a language that has it, gives
it again. NVDA loads its symbols for a language (the names of punctuation and emoji) the first time it speaks in it, which
takes about 0.15 s before the first word, and keeps them; the driver has it load those of the three languages on each side of
the current one in the ring ahead of time, on a thread of its own (`_SymbolLoader`), so that going through the languages does
not stop at each new one. Text that changes language by itself, with NVDA's automatic language switching, is read by the same voice too. It is a setting of the driver's own (`orpheuslanguage`), as NVDA's own `language` is bound to the
set of codes a synthesizer speaks, and it is not saved, as the voice tells it. NVDA fills the voice box only when it
makes it, so the driver fills it again in an open dialog (the voice panel is inside the dialog's speech panel,
`voicePanel`, not one of the dialog's own), which saves the voice or not as it is closed; from the settings ring it saves the voice at once, as
NVDA does after a change of voice. The voices have their names only,
as the language box says the language (the user's choice). NVDA names a voice's speech dictionary after its name,
so voices of one name in several languages, such as Simon, share one. A setting of the driver's own under NVDA's label, with NVDA's
names, is how [ElevenLabsTTS-NVDA](https://github.com/Sightless-Soundworks/ElevenLabsTTS-NVDA) does its box,
which this one follows.

Rate is the engine's whole range (parameter 0): 0 is 10, a tenth of its normal speed, and 100 is 1000, ten
times it, in even ratios, 4.7% a step, so that 50 is its normal speed (100). A rate below 50 saved when 0 was a
quarter of the normal speed is moved, once, to where it sounds the same (`rateScale` in the driver's section of
NVDA's configuration says it is done). Pitch is the engine's whole range (parameter 1): 0 is 50 Hz and 100 is 500 Hz, in even ratios, 2.3%
a step. Choosing another voice moves it to that voice's own pitch base (30 for a voice of 100 Hz, 62 for
Carol's 210), and at that place the engine gets the voice's own pitch to the Hz; NVDA's dialog and
settings ring then show it. A pitch saved in NVDA's configuration is kept when NVDA starts, when the dialog is
cancelled and when a configuration profile is switched. With the engine's setting `ExactSynthesis` on
(`docs/standalone.md`) a pitch below 11 is silent, as in the original, which stays talking without a sound
below about 64 Hz.

NVDA's pitch commands, which its capital pitch change makes, move the pitch two thirds as many steps as they
say: NVDA's default, 30, is 1.6 times the pitch, where 30 steps would be an octave. The voice of another
language (`LangChangeCommand`) speaks as far from its own pitch as the user's voice is from its own.

The driver's first pitch setting had each voice's own pitch at 50, from 60% of it at 0 to twice it at 100. A
pitch saved by it is converted, once, to where it sounds the same: `initSettings` does it when the driver's
section in NVDA's configuration has no `pitchScale`, and writes that. Only the configuration in use when the
driver starts is converted, not other profiles with a pitch of their own.

Inflection is the engine's whole range (parameter 17, the prosody scale): 0 is level speech, 100 the most the engine
gives. Choosing another voice moves it to that voice's own, as it does the pitch, and NVDA then shows it. One saved when
50 stood for each voice's own is moved, once, to where it sounds the same (`inflectionScale`). The voice of another
language is as far from its own inflection as the user's voice is, and level where the user's is 0.
