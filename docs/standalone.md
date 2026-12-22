# The standalone engine: OpenOrpheus.dll

`OpenOrpheus.dll` is the engine on its own: the original's API (the 31 `TTSxxx` functions and the
SDK's 30 `TTS_xxx` wrappers, `__stdcall`, with the original's names and ordinals), built from the
decompiled C, needing neither `A3s.dll` nor `DNA.dll`. It has no licence and no copy protection:
its install description says what an activated copy's does. It produces the original's audio,
sample for sample. It is OpenOrpheus 1.00: `TTSVersion` gives 1.00 (the original gives 3.06), and so
do its version resource and its install description's product version; the hybrid, which is compared
with the original, keeps 3.06.

## What it is made of

- `oo_core`: the portable engine (`src/`).
- `oo_standalone_state`: the engine's state (`src/engine/globals.c` over `src/engine/state.c`), built
  as the original's runtime builds its globals when it is loaded and let go of as it is unloaded,
  and the original's constants (`src/engine/data.c`, from `tools/extract_data.py`). The hybrid gives
  the same accessors the original's memory instead.
- `platform/windows`: `src/platform.h` on Windows (`windows.c`), the internal audio device
  (`audio.c`), `DllMain` (`dllmain.c`), the exports (`exports.c`, `exports.def`) and the version
  resource (`OpenOrpheus.rc`, company RetroBunn).

## Its names

So that it never meets a commercial Orpheus (Meridian One's or Dolphin's) installed beside it:

| | The original | OpenOrpheus |
|---|---|---|
| The engine | `A3s.dll` | `OpenOrpheus.dll` |
| Settings key | `HKEY_CURRENT_USER` (its key's name is never set) | `HKEY_CURRENT_USER\Software\OpenOrpheus` |
| Settings folder | `%APPDATA%\Orpheus` | `%APPDATA%\OpenOrpheus` |
| The engine's windows, class and title | `Orpheus TTS` | `OpenOrpheus` |
| Configuration program | `Oconfig.exe`, window `OCONFIG` | `OpenOConfig.exe`, window `OpenOConfig` |
| The installer's record | Meridian One's key under `HKEY_CURRENT_USER` | none: the product's defaults |

## Where it finds its data

As the original does, beside itself: `Language\NNNNN` (the voices and language files), `SFX` (the
sound effects' WAVs) and the prompts' files (`orpNNNNN.ini`; one is made from the English texts when
the user's language has none). With no `Language` folder beside itself and one in the folder above, it
takes the folder above (`oo_plat_engine_folder`, `platform/windows/windows.c`): the SAPI 5 voices' install
has the 64-bit engine in `x64` below the 32-bit one, both reading one copy of the voices (`docs/sapi.md`).
The original never looks there, and the hybrid keeps its folder. The repo carries OpenOrpheus's own data, which came from Orpheus 3.06's
(`data/NOTICE`), so nobody has to find an install to use it: the voices and phoneme maps in `data/`,
and each language's rules as source in `languages/` (`docs/languages.md`). The build puts them beside
the DLL (`tools/langsrc.py install`, the target `OpenOrpheusData`): the files of `data/`, and each
language's rule file built from `languages/`. It carries no sound effects' WAVs, which are of little
use: with no `SFX` folder the engine has the two it makes itself, a silence and a beep, as the original
does.

The first time anything opens a file an antivirus checks it, and the engine opens every language and voice file as
it starts (as `OpenOConfig.exe` does for its own lists): 2 to 3 seconds for some 270 files one after another, once
after each install or update. `oo_plat_languages_ahead` (`platform/windows/win32.c`) opens them first, eight at a
time, in about a third of a second; the engine then reads them in its own order as before. The prompts' file (`orpNNNNN.ini`), which the first start
after an install makes, took about 2 seconds more: the original writes it a message at a time, some 200 times the
whole file. It is now made in memory and written once, the same bytes (`oo_plat_profile_done`).

## Its engine thread's waits

The engine thread waits 5 ms between ticks while a channel talks, and 25 ms otherwise
(`src/engine/engine.c`), and a tick hands over at most one output buffer, 1379 samples (about 60 ms at
22050 Hz). On Windows a plain timeout lasts until the system clock's next tick, 15.6 ms unless some
program asked for a finer one, so a 5 ms wait took 15.6 ms. The formant voices' synthesis, all its
floating point through the software x87 model, takes about a third of real time on a current CPU, and
with that wait they made audio at less than twice real time: too near the edge for a screen reader's
player, which ran dry at the start of speech and whenever its host was busy. So `oo_plat_engine_wait`
(`windows.c`) ends its wait on a high-resolution waitable timer (Windows 10 1803 and later; before, the
plain timeout), which lasts what it is asked to; it reports the timer as the timeout the engine expects.
The formant voices then make audio at about two and a half times real time. Nothing heard changes: the
samples are the same, only sooner.

Windows 11 also runs the threads of a process that is in the background at "EcoQoS", on the efficiency
cores at a low clock, and a screen reader's process nearly always is: in NVDA the engine thread made
Synthetic Dave's audio no faster than real time, a block every 60 ms, and the speech broke up. So the
engine thread asks, as it starts, never to be throttled (`SetThreadInformation`, `ThreadPowerThrottling`,
execution speed controlled and off; Windows 10 1709 and later). With the process at EcoQoS, a formant
voice's blocks then come every 16 ms, about three and a half times real time, and the first 10 ms after
the text. Between utterances the thread only waits.

## Its improvements to the synthesis

Where OpenOrpheus improves on what Orpheus 3.06 does in a way that changes samples, the original's
synthesis stays available, exactly: `oo_plat_exact_synthesis` (`src/platform.h`) says which to make.
The hybrid and the test tools are exact; `OpenOrpheus.dll` improves, unless the value `ExactSynthesis`
in its settings key (`HKCU\Software\OpenOrpheus`) is not 0 (a 2-byte binary value, as the configuration
program writes its numbers, or a DWORD). The harness gives it with `--reg ExactSynthesis=1`, and the
corpus with the same (`tools/corpus.py run ... --reg ExactSynthesis=1`): run so, `OpenOrpheus.dll`'s
corpus is the same as before each improvement, sample for sample.

The improvements so far:

- A formant voice's buzz at some pitches (`src/synth/fsynth.c`, `source_chunks`). The formant
  synthesiser makes a block, a pitch period, in chunks of 10 samples cut from its start, each with a gain
  of its own, which follows the place in the glottal pulse at the chunk's end. The pulse's closing spike,
  which excites the formants, is the block's last sample, so its gain depends on how many samples the last
  chunk has. Where a period is not a whole number of samples its length alternates (at 22050 Hz, 110 and
  111 samples for 200 Hz, 91 and 92 for 240 Hz), and at some pitches one period in a few comes out louder
  than the rest: a buzz or a roughness at a fraction of the pitch, steady when the pitch is (inflection 0
  in NVDA), and the worse the higher the pitch, when a period has only eight or nine chunks. The
  improvement cuts the chunks from the block's end, the last of 8 samples, and works out each one's place
  in the pulse from its distance to the spike, so that every period gets the same gains. Measured on
  Dave's steady ee, oh and ah at 38 pitches from 100 to 396 Hz, the energy between the harmonics was 18 dB
  down at worst (21 to 27 dB at 100, 156, 220, 244 and 356 Hz) and is now 36 dB down at worst. The
  voices' tone at their own pitch stayed within 0.1 dB in every band. (The first improvement here only
  joined a last chunk of one sample to the one before it: it took the buzz away at 200 Hz, left some at
  others, and added some at 308 Hz.)
- The formant voices' distortion when they are loud and high (`src/synth/fsynth.c`, `oo_fs_limit`). A
  higher voice has more pulses a second and is louder, some 2 dB at twice its own pitch, and its samples go
  past what 16 bits hold: by 9% for the Spanish David at 200 Hz and by 31% for Andrés at 270 Hz. The
  original cuts them flat: in one sentence, 2108 samples of Andrés's at 300 Hz and 698 at 500 Hz, the
  highest pitch there is. The improvement gives each block the gain that its peak needs to stay below
  32000. The gain comes down before the loud block goes out (the engine holds back half a period), stays
  while the voice is as loud, and goes back up slowly. A voice whose samples stay below that is not
  touched.
- The formant voices' roughness at high pitches (`src/synth/fsynth.c`, `oo_fs_block`). The original's
  formant voices clear the synthesiser's filters at every block, start again from half a period before and
  fade the new block into the last. At 100 Hz a vowel has mostly rung out by then. At 500 Hz a period is
  2 ms and the formants ring on for several, so each block cuts them off: a roughness, most of all above
  4.5 kHz. The original's synthesiser can also let the filters carry on from block to block, which no
  voice of its asks for, and the improvement does that, starting again only where the formants jump.
  Measured on Dave's steady oh at 500 Hz, whose peaks were not cut, the energy between the harmonics was
  16 dB down from 4.5 to 6.5 kHz and 11 dB down above, and is now 31 and 28 dB down. (Andrés's ah, with its
  peaks cut too, goes from 14 and 6 dB to 34 and 30.) At the voices' own pitch their tone changes by 0.3 dB
  or less up to 2.5 kHz and by 0.8 dB or less above. The formant voices also take some 13% less time to make.
- The formant voices' blurred vowels at high pitches (`src/synth/fsynth.c`, `source_chunks`). The glottal
  pulse widens the formants' bandwidths while the glottis is open, and ends with the spike that sets them
  ringing. The next pulse's open glottis damps that ringing half a period later: at 100 Hz after 5 ms, at
  400 Hz after 1.25 ms, too soon for a formant to show as a peak. So the higher a voice goes, the more its
  vowels blur, which is plainest when it sings. The improvement leaves the pulse's damping as it is up to
  200 Hz, takes it away by 220 Hz, and from there keeps the closed glottis's bandwidths. Measured on
  Synthetic Dave's ah against its shape at 100 Hz, the harmonics from 600 Hz to 5 kHz were 1.6 dB off on
  average at 250 and 300 Hz, 2.5 at 400 and 2.9 at 500 (8 to 11 dB at worst), and are now 0.6 to 1.1 dB off
  (2 to 5 at worst). A voice is as it was wherever its pitch stays below 200 Hz.
- The muffled voice of the breathy formant voices (`src/synth/fsynth.c`, `added_breath`). A voice's voicing
  setting below 100 puts breath in the place of some of its voice, the higher bands' first. The original counts
  that breath as an open glottis, by up to 32 where the pulse itself goes to 16, and the glottis widens the
  formants: F1 from 60 to as much as 460 Hz. The voice that is left goes through formants that are nearly
  flat, and sounds muffled, the more the lower the voicing. Orpheus 1, whose synthesiser is otherwise much
  the same, counted the breath as 2, and its breathy voices are clear. The improvement counts as 2 the breath that the setting
  adds, and the breath that a sound has of its own (s, h) as before. Breath is louder through the narrower formants,
  so its power comes down by 7.5 dB, to Orpheus 1's. Measured against Orpheus 1's synthesiser on four steady
  vowels at 100 Hz: at a voicing of 30 the voice alone, without its breath, loses in "ah" 5.5 dB around F1 in
  Orpheus 1, 14.3 dB in Orpheus 3.06 and 4.4 dB now, and in "a" 4.3, 12.0 and 3.9 dB; the breath alone is
  within 1 dB of Orpheus 1's from 500 Hz to 4 kHz, in the middle of the vowels and settings tried. A voice at 100 is
  as it was, sample for sample.
- The silence at low pitches (`src/engine/output.c`, `oo_channel_emit`). An utterance's first block,
  half a pitch period, must fit in 172 samples, and the limit grows to 1379 only once a block has been
  taken. With a first pitch below 64 Hz (at 22050 Hz) it never fits: the original offers it again at
  every tick, stays talking and is never heard. That is a pitch base below 63 Hz for the US formant
  voice and 64 Hz for Brad, though the parameter goes down to 50. Synthesis from analysis can start
  with a longer block and did the same at ordinary pitches. The improvement takes into an empty
  buffer any block it can hold (2758 samples), so the whole range speaks. It changes nothing that
  spoke before: of the corpus's 320 cases, the 15 that stalled speak and the other 305 are identical.
- The clicks where a natural voice goes from one recording to another (`src/synth/smooth.c`, from
  `smooth_block` in `src/synth/units.c`), some eight times a second. The original goes from the one to
  the other within a pitch period, so two vowels a little apart change their timbre at once. They are no
  bursts (the speech has fewer than the recordings themselves) and no noise of the recordings' G.722,
  which is even over each unit. Where both sides are voiced (each unit's recording repeats the period
  before it), the last period before the join now goes on under the new recording for 35 ms, or three
  quarters of the position's time if that is less, fading out from block to block. And each block is moved
  up to half a millisecond, to where it is most like the one before with their units' starts together, as
  the recordings' pitch marks are not all in the same place in the period. More than that made the men's
  voices worse: it lines up another ripple of the first formant. The times and the pitch are the original's.
  How far the spectrum (24 mel bands, their mean taken out) moves from the period before a join
  to the period after it, against a step between two periods of one recording, in four sentences:

  | Voice | At a join, was | At a join, now | Within a recording |
  |-------|----------------|----------------|--------------------|
  | Brad | 5.0 dB | 3.5 dB | 3.8 dB |
  | Lucy | 5.2 dB | 3.1 dB | 3.4 dB |
  | Alan | 4.8 dB | 3.3 dB | 3.9 dB |
  | Carol | 4.6 dB | 2.9 dB | 3.3 dB |

  It costs no processor time that could be measured. Of the corpus's 320 cases the 152 in which a natural
  voice speaks from its recordings change, in their samples only, and the rest are identical. The compact voices have
  no recordings to join (`src/synth/compact.c`).
- The pauses at punctuation, which did not follow the speed (`src/synth/utterance.c`, `phrase_pause_at_speed`).
  The words' lengths go through the speed, but the original takes the pause at a phrase's end (parameter 6, 250 ms,
  half of it at a comma) as it is: 250 ms after a full stop at a quarter of the normal speed and at ten times it. The
  improvement gives the pause the share of its length that the speech around it takes. Seven voices of six languages
  (Brad, Dave and Alan in English, and Spanish, German, French and Hindi), each in a sentence without pauses, took
  on average these shares of its length at speed 100, and the pause takes these:

  | Speed | 25 | 50 | 75 | 125 | 150 | 200 | 300 | 400 | 600 | 1000 |
  |-------|----|----|----|-----|-----|-----|-----|-----|-----|------|
  | Speech | 3.30 | 1.77 | 1.26 | 0.83 | 0.72 | 0.58 | 0.43 | 0.37 | 0.28 | 0.19 |
  | The pause | 3.31 | 1.77 | 1.26 | 0.87 | 0.77 | 0.63 | 0.46 | 0.36 | 0.25 | 0.16 |

  Above 100 that is what the engine's own formula (`oo_ms_at_speed`) gives a sound of 50 ms; given the pause's 250 ms
  it would shorten it far more than the speech, since it takes most from the longest. Below 100, 23% of the pause stays
  and the rest goes as the speed. So a full stop is 90 ms at speed 400 and 442 at 50, and a comma half of that. Parameter 6 is the
  pause at speed 100. A pause asked for in the text (parameter 4, NVDA's break command, SAPI's `<silence>`) and the
  word pause (parameter 5, none unless a program sets it) stay the length they are given. A voice's own word pause, which
  only Orpheus 1's Mike has (`word_pause`, `docs/languages.md`), follows the speed; the exact synthesis does not make it.

## Its audio device

A channel opened with audio method 0 plays through the engine's own device. The original loads
`OrpABF.dll` (Wave Out) or `OrpDSF.dll` (DirectSound) for it; OpenOrpheus has one device for both
output types, `platform/windows/audio.c`, on a shared-mode WASAPI stream of the default output
device. It does what `OrpABF.dll` 3.06 does, so the engine sees the same device:

- 16-bit stereo at the engine's rate (WASAPI converts it to the device's), each side scaled by the
  balance marks (type 1: the left side's percentage in the high word, the right's in the low word);
- a ring of 0x2B110 bytes (two seconds at 22050 Hz), a write refused (18) unless it all fits,
  counting at most half the ring and no room below 0x5622 bytes, so the engine writes it again later;
- index marks (type 2) reported as the last mark once the device has played up to them, from the
  device's own clock;
- a mark of type 4 written without samples stops it, dropping what it has not played;
- its status: bit 0x10 of the first word while samples wait to be played (the engine's "hold", so a
  channel talks until its last sample is heard), the last mark played in the third.

What differs: with muting type 1 the original closes Wave Out after a stop and whenever it has played
everything, and opens it again for the next samples. A stopped WASAPI stream costs nothing, so this one
only stops, and is made again when the default output device has changed or gone. With no output device
at all, what is written is dropped as if played, so that speech still ends. `OrpABF.dll` plays on the
device named in Meridian One's registry key; this one plays on the default device.

`orpheus_harness --play` speaks through it and prints when the channel talks and each index mark, in
milliseconds after `TTSSpeak`. Through it and through the original's `OrpABF.dll` the same text starts
talking within a millisecond of each other, reports its marks within about 15 ms, and stops talking
within 5 ms, about 30 ms after its last sample.

## Its settings and devices

`OpenOrpheus.dll` reads its settings from `HKEY_CURRENT_USER\Software\OpenOrpheus`, with the
original's value names: `Sample Rate` (8000, 11025, 16000 or 22050, or OpenOrpheus's own 44100, below), `Sound Effects Volume`,
`Synthesis Threshold`, `Muting Type`, `Output Type` (0 Wave Out, 1 DirectSound), `DS Muting Type`,
`Wave Out Dev Name` and `DirectSound Dev Name`. The original reads them from `HKEY_CURRENT_USER`
itself, where they never are, so it always keeps its defaults (`docs/determinism.md`). The reader is
the original's: each value's room is the size the one before it gave, from 2 bytes, which fits the
2-byte binary values the configuration program writes (`OpenOConfig.exe` too).

At a `Sample Rate` of 44100 (OpenOrpheus's own, the user's choice; the default stays 22050) the engine synthesises at
22050 Hz, exactly as at that rate, and doubles each output buffer as it delivers it, to the callback or to its device
(`src/engine/doubled.c`, with `src/audio/upsample.c`: a 32-tap half-band filter in integers, flat to 8 kHz, its
images 80 dB down above 13 kHz, the stream 16 samples late); the events' places in the buffer double with it, and the
format the client is given (`TTSGetFormat`, the SAPI voices', the NVDA driver's) is 44100 Hz. Synthesised at 44100 Hz
the voices would have nothing more: the formant voices have nothing above 11 kHz (57 dB down), the natural voices
are 22050 Hz recordings and the compact voices are made from them; and a formant voice's block (its source runs to the end of a pulse, more than
a period, and carries half the last one) outgrows the channel's buffers at the lowest pitches, which its smoothing
takes to about 23 Hz in a voice at 50 Hz. A client that fetches the buffer itself (an external audio method) gets it
at 22050 Hz, and the positions `TTSGetUnits` gives are the engine's. Where the synthesis is to be the original's
(`ExactSynthesis`), 44100 is played as 22050, the other settings kept: the original's synthesis takes an utterance's
first block only up to 172 samples, half a period below 128 Hz at 44100 Hz, and never speaks.

At start-up the engine checks the settings against the devices each output type's driver lists
(`OrpABF.dll`'s and `OrpDSF.dll`'s `AudioEnum` in the original). OpenOrpheus's lists, in
`platform/windows/devicelist.c`, give the default device first, as "Default output device" (the
original's drivers give "Microsoft Sound Mapper" and "Primary Sound Driver"; the settings' default
device is this first name), then up to nine active output devices by their Windows names ("Speakers
(Realtek(R) Audio)"), each able to play 8000 and 16000 Hz, since WASAPI converts any rate.
So every rate the settings allow is kept, and DirectSound is always there. The audio device then
plays on the device the output type's name gives, or on the default device when that name is the
default's or no active device has it, as `OrpABF.dll` does.

## Its configuration program: OpenOConfig.exe

`OpenOConfig.exe` (`platform/windows/openoconfig`) is a port of Orpheus 3.06's `Oconfig.exe`, the
program `TTSConfig` and `TTSDialog` run, beside the engine. It is built at both widths: the SAPI 5
installer carries the 32-bit one, the NVDA add-on the 64-bit one, which NVDA's Tools menu runs
(`docs/nvda.md`). Its dialogs are the original's, byte for
byte (`tools/extract_dialogs.py` writes them and checks the built program), but for the Audio and
Advanced pages, which are OpenOrpheus's own (`platform/windows/openoconfig/pages.rc`, the user's choice:
the extractor leaves them out and its check names them without comparing them), and its texts are the
prompts it shares with the engine (`orpNNNNN.ini` beside them: the engine's file, the number from the
product's language, 44 when that file is missing). It starts its own copy of the engine, as the
original does, for the install description, the current language and the Test button. Like the
original, which carries its own copy of the engine's code for the installed languages and the voice
lists (oconfig.exe 0x23107D00 to 0x2310B4C0), it has that code itself: the engine's decompiled C
(`src/engine/voicedata.c` from `oo_core`, over a state of its own, `openoconfig/state.c`, and the plain
Win32 hooks it shares with the engine, `platform/windows/win32.c`). When the sheet ends with OK it
writes the users' voices (`UserVoices.vcn` in `%APPDATA%\OpenOrpheus\PlusSettings`) and the settings,
to `HKEY_CURRENT_USER\Software\OpenOrpheus` as 2-byte binary values (the names as strings), as the
original writes Meridian One's key.

Its pages, each function marked with the original's address. Each page's window is named as its tab, from the same
prompt: the original leaves its template's caption, a placeholder such as "zAudio", which screen readers read as the
page's name.

- About (General): OpenOrpheus's name, version and build, and what it is, in the original's layout;
  no registration, serial or copyright lines, which the original takes from its installer's record.
- Audio, OpenOrpheus's own: the output device, from the same list as the engine's
  (`platform/windows/devicelist.c`), the default device first, and the sample rate (8000, 11025, 16000
  or 22050 Hz, or OpenOrpheus's own 44100, above), each a box with its label before it. The output method is WASAPI, the one there is (the
  user's choice), so the page lists none. The original's page offers Wave Out and DirectSound, each with
  its muting types ("Fast Mute" and "Close On Mute", "Fast Mute" and "Zero Mute"), and has no rate;
  OpenOrpheus plays through WASAPI, whose stream only ever stops, so the muting types have no use (their
  values stay as they were), and the device is kept as Wave Out's ("Output Type" 0, "Wave Out Dev Name"),
  which the engine plays on. The page shows the settings again each time it comes up, since the
  Advanced page's Restore Settings may have changed them.
- Languages: the installed languages, by their names in the prompts, their versions and numbers, the
  engine's current one chosen. Its "Exceptions Editor" button runs the exceptions editor,
  `OpenOExn.dll` (below), for the language chosen.
- Advanced, OpenOrpheus's own: the speech options, the sound effects' volume, Speech On and Restore
  Settings. The original's page has the sample rate too, as four buttons (now on the Audio page), and a
  synthesis threshold's slider it hides and never sets.
- Voices: a language's voices, the chosen one's details (name, method and attributes), and New
  (the chosen voice copied as "Voice nnn"), Edit and Delete, on the page's copy of the users' list,
  which OK saves. Every voice keeps its number through this, where the original numbers them all anew. Delete takes only the users' own voices (the user's choice): the original takes any
  voice while its language has two or more, the installed ones included, and never puts one back (its
  Restore button is hidden and does nothing). An installed voice is one whose name and the name of the
  voice it is based on are both an installed voice's; Edit Voice keeps both for it (its name is read
  only and Based On off), so that it stays installed. Its method and attributes may still change. Edit Voice gives the voice's name, the installed voice it is based on, its method
  (speech units, synthesis from analysis or by rule, as the voice allows: a compact voice speech units only, the
  method shown even for a voice saved with another) and its attributes: pitch,
  intonation, gender, age, and for the formant methods head size, voicing and voicing pulse. Its Test
  button writes the list as edited, starts the engine again on it and speaks the test text in the
  voice; the saved list goes back when the dialog ends. The test text is Orpheus 2's, "Testing the
  edited voice." (the user's choice; 3.06 has "1, 2, 3, 4. 1234."), a prompt like the others
  (`edit_voice_testbox`, `src/engine/openorpheus.c`).

What differs from the original: OpenOrpheus's names (its window, key and folders); window titles and
message captions that name OpenOrpheus ("OpenOrpheus Configuration", "OpenOrpheus Error", which the
standalone engine's prompts give too, `src/engine/openorpheus.c`); no Activation page and no
evaluation or demonstration notices; no installer's record, which the original requires; no icon
(the original's is Orpheus's). As in the original, the switches (`-audio`, `-language` and the rest)
are read and then overruled, so the sheet always opens on About; `-install` makes the exit code 0.

## Its exceptions editor: OpenOExn.dll

`OpenOExn.dll` (`platform/windows/openoexn`) is a port of Orpheus 3.06's `OrpExn.dll` (ImageBase
0x23800000), which the configuration program's Languages page runs (and `OpenOConfig.exe` alone, when
its pages' mask asks for the editor only, for the product's language). It edits a language's
exceptions, `%APPDATA%\OpenOrpheus\Lexicon\NNNNN.exc` (`docs/formats.md`): rules that make the engine
say a word, or a part of one, as the user writes it, in letters or in the language's phonemes (its
`.phm`: names such as `_AE` with the engine's code for each and an example word). Its exports are the
original's: `TTS_ExnInit` and `TTS_ExnUninit` (one function, which does nothing) and
`TTS_ExnEdit(parent, title, prompts' number, language)`, which runs the editor until it is closed.
Its dialogs, menu and keys are the original's, byte for byte (`tools/extract_dialogs.py orpexn`), and
its texts are its prompts, in the `[exnedit]` section of the prompts' file the engine and
`OpenOConfig.exe` share; its English texts are the original's (`openoexn/prompts.c`, written by the
same tool).

The editor lists the rules (target, replacement, where in a word it applies: anywhere, at the
beginning, at the end, or the whole word) and has Insert, Edit, Delete (asking first, an option),
Save, Help and Exit; the menu adds Open (another language), Import and Export (a text file, a rule a
line: target, replacement and A, B, E or W at tabs, characters outside ASCII as `\xxxx`), Find, Find
Next and Options. The Rule Editor checks the target and replacement against the language's characters
(`TTSGetCharSet`) and refuses a second rule for the same target and type; its Phonemes dialog lists the
language's phonemes, adds one where the caret is, and its Default button gives the target's phonemes as
the engine says it (`TTSTTP`), each code by its phoneme's name. Options holds the previews' speed and
volume and whether moving in the lists speaks (`OrpTTS.ini`'s `[ExnEdit]` in the settings folder).

What differs from the original:

- The engine is `OpenOrpheus.dll` beside it (the original looks for `OrpheusPlus.dll`, then
  `Orpheus.dll`), and the folders are OpenOrpheus's.
- The previews play on the engine's own audio device (audio method 0), the user's choice, so they
  play on the output device the settings name. The original opens its channel on the callback method
  and plays what it gets through Wave Out itself, on the default device. That device is channel 0's:
  when the program the editor runs in has channel 0 open already, there are no previews, as the
  original has none when it cannot open its channel.
- No installer's record, which the original requires and reads for About's registration lines.
  About gives the editor's name, OpenOrpheus's version and "Part of OpenOrpheus; not affiliated with
  Meridian One or Dolphin" in place of the copyright.
- The prompts' file is the one the engine reads (its number's when there, else 44's), and a prompt it
  lacks is written to it: the engine makes the file without the editor's section, where the original's
  installer gave the whole file. The original shows the English text, "x" and all.
- Help (`orpNNNNN.chm` beside it, which OpenOrpheus does not carry) opens the file's whole path; the
  original formats it with `wsprintfA` and names only its first letter. The import and export file
  dialogs ask for no file title, where the original gives a one-character buffer said to hold 260.

## Testing it

The harness drives it as it drives the original. It fixes the time and moves the settings folder
through the DLL's imports of `GetSystemTimeAsFileTime` and `SHGetFolderPathW`, which the platform
layer calls for that reason. The build has already put the data beside the DLL. The corpus gives the
original's audio for the languages and voices OpenOrpheus has not changed (`docs/languages.md`):

    python tools/corpus.py run --dll build/x86/Release/OpenOrpheus.dll --out <dir>
    python tools/corpus.py compare tests/reference.tsv <dir>
