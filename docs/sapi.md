# OpenOrpheus as SAPI 5 voices

`platform/sapi` makes OpenOrpheus's voices SAPI 5 voices, for any program that speaks through SAPI: screen
readers without a driver of their own, book readers, audio games, Windows' Speech control panel. It is a COM
in-process server, `OpenOrpheusSAPI5.dll`, built 32-bit and 64-bit (Meridian One's was 32-bit only), and an
installer for both. Every installed voice is a SAPI voice, the second voices, the compact voices, Orpheus 1's voices and custom
voices made in OpenOConfig with them.

| | |
|---|---|
| `platform/sapi/oosapi.cpp` | the server: the engine class, the Settings button, the factory, the exports |
| `platform/sapi/orpheus.cpp` | OpenOrpheus.dll, loaded beside the server, and a channel of it |
| `platform/sapi/register.cpp` | what `DllRegisterServer` and `DllUnregisterServer` write and take out |
| `platform/sapi/oosapi.h` | the class ids and the names written |
| `platform/sapi/installer.iss` | the installer, for Inno Setup 7 |
| `platform/sapi/test/sapi_test.cpp` | the test, at both widths |
| `platform/sapi/NOTICE` | Panthera Speech's notice |

## Panthera Speech's interface

The server is built on the SAPI 5 adapter of Panthera Speech by Tamas Geczy
([panthera-speech](https://github.com/tgeczy/panthera-speech), `sapi/panthera_sapi.cpp`, MIT; its notice is in
`platform/sapi/NOTICE` and is installed beside the server). What it takes from it: the fragments SAPI hands an
engine regrouped into runs, one per state of the application's markup (rate, pitch, volume, spelling), so that
plain text is one utterance; bookmarks answered where they fall, and even when there is nothing to say, since an
index that never arrives is an utterance a client gives up on; JAWS's bookmark between every word, whose text is
a name and not words to say, with a space put back at the seam; silences; skips by sentence; a block SAPI takes
only part of offered again; the volume markup as a share of the application's volume; 50 ms of silence at the
end, which programs that stop the device as `Speak` returns cut instead of the last word; no exception let out of
a COM method; one voice speaking at a time in a process; a voice that cannot speak refused when it is chosen.
Panthera's adapter talks to Apple's engine in a process of its own, over a pipe, because that engine is 32-bit
only; this one calls OpenOrpheus.dll, at the width of the program that loads it.

## Its names, and Meridian One's

Meridian One's Orpheus has a SAPI 5 server of its own, and a user may install it beside OpenOrpheus. Nothing of
OpenOrpheus's has a name of Meridian One's, so neither overwrites the other:

| | Meridian One's (3.06) | OpenOrpheus's |
|---|---|---|
| The server | `OrpPlusSapi5.dll` (with `OMSSapi5.dll`, the engine) | `OpenOrpheusSAPI5.dll` (with `OpenOrpheus.dll`) |
| Folder | `Program Files (x86)\Meridian One\OrpheusPlus306` | `Program Files\OpenOrpheus` |
| Engine class | `{188B369E-8F98-4F46-AF8F-55A00662CA77}`, `TtsEng.OrpheusTTSPlusEngine` | `{948735F2-E9A7-4844-B2B2-4BB7FA50C65F}`, no ProgID |
| Settings class | `{AC4CD798-F883-4F66-B6A5-62BD92FB701C}`, `TTSEngUI.OrpheusTTSPlusEngineUI` | `{E4D07890-738F-4F39-8599-F546137A8697}` |
| Voices' tokens | `M1C_US_Brad` and the like, 32-bit programs only | `OpenOrpheus_00011000` (the voice's uid), 32-bit and 64-bit |
| Voices' names | `Orpheus Brad (US English)` | `OpenOrpheus Brad (US English)` |
| Vendor | `Meridian One Speech` | `RetroBunn` |
| Settings | `HKEY_CURRENT_USER\Software\Meridian One\OrpheusPlus\306` | the engine's own, `HKEY_CURRENT_USER\Software\OpenOrpheus`; the languages installed, the same key below `HKEY_LOCAL_MACHINE` |

A token's attributes are as SAPI filters on them: `Name` the voice's name, `Language` its LANGID and the primary
language's after it (`409;9`, as Meridian One's give theirs; `C0A;40A;A` for Castilian, `580A;80A;A` for Latin
American Spanish), `Gender` Female for the voices the engine marks female and Male for the others, `Age` Adult,
`Vendor` RetroBunn. The token's own value `OpenOrpheusVoice` names the voice by its uid, which does not change
when the voices' order does, nor when voices are made or edited in OpenOConfig (`docs/formats.md`, `.vcn`).

## Where it is installed

```
Program Files\OpenOrpheus\
    OpenOrpheus.dll            the 32-bit engine
    OpenOrpheusSAPI5.dll       the 32-bit server
    OpenOConfig.exe, OpenOExn.dll
    Language\                  the voices, once
    LICENSE.txt, NOTICE-OpenOrpheus.txt, NOTICE, NOTICE-SAPI.txt
    x64\
        OpenOrpheus.dll        the 64-bit engine
        OpenOrpheusSAPI5.dll   the 64-bit server
```

The 64-bit engine finds no `Language` folder beside itself and reads the one in the folder above
(`oo_plat_engine_folder`, `platform/windows/windows.c`), so the voices, about 100 MB, are there once. A COM server
is loaded by its full path and its folder is not searched for what it needs, so the server loads OpenOrpheus.dll
from its own folder by its full path. Both are built with the C runtime linked in (`CMAKE_MSVC_RUNTIME_LIBRARY`):
they load in any program on any machine, which may not have Microsoft's redistributable.

The engine makes its prompts' file (`orp00044.ini`, `docs/standalone.md`) in its folder when it finds none; in
Program Files only a program running as administrator can, and otherwise the engine keeps the English texts it
would have written, as it reads them with those as the defaults. Uninstalling takes out any it made.

## Building and installing

Both release builds (`cmake --build --preset x86-release` and `x64-release`) make `OpenOrpheusSAPI5.dll` and
`sapi_test.exe`. Then, with Inno Setup 7:

```
"C:\Program Files\Inno Setup 7\ISCC.exe" platform\sapi\installer.iss
```

writes `build\sapi\OpenOrpheus-SAPI5-Setup.exe`. On 64-bit Windows it installs both servers, on 32-bit Windows
the 32-bit one. Each is registered by the `regsvr32` of its own width (the `regserver` flag), and its
`DllRegisterServer` writes, in the registry view of that width, its two classes and a token for every voice the
engine has. A SAPI voice is not shared between the two widths: a 32-bit program loads only a 32-bit voice and
reads only its view, and the same for 64-bit, which is why both are installed. Registering first takes out every
token whose CLSID is this server's, so a voice no longer there leaves nothing behind, and only those: Meridian
One's tokens and every other vendor's stay. Uninstalling unregisters both servers first, which takes out their
tokens and classes.

### The languages

After the folder, the installer asks which languages to install, a box for each of the 26, all checked to begin
with; a choice above them checks them all or none, to check only a few. A language is chosen whole, with all of
its voices, custom ones too. It is the page OpenTV's installer has, which Aksel Cristoffersen added there.

Every language's files are installed whichever are chosen: what the choice decides is which voices Windows has.
The engine drops from the user's saved voices those of a language its folder does not have
(`oo_voice_list_build`), and the NVDA add-on's engine reads and writes the same list, so leaving files out could
lose voices the user changed or made. OpenOConfig and the add-on have every language as before.

The installer writes the codes of those checked, `00001 00091` say, to `Languages` under
`HKEY_LOCAL_MACHINE\SOFTWARE\OpenOrpheus`, in the 64-bit view, before it registers the servers, and
`DllRegisterServer` at either width gives tokens to the voices of those languages only (`chosen_languages`,
`platform/sapi/register.cpp`). With no such value, as after a bare `regsvr32`, every language is registered.
Running the installer again shows the last choice, and another takes its place: a language cleared loses its
tokens, one checked gets them. Installing over an older copy does not ask for the folder again (Inno Setup's way),
so the languages come first then. Without the pages, `/COMPONENTS=hindi_00091,us_english_00001` chooses them (the
language's name and code), `/TYPE=all` all of them; none at all is refused.

The languages' list is in `installer.iss`, and building the installer stops when the build has a language the list
has not, or the list one the build has not.

### After installing

A custom voice made in OpenOConfig after installing has no token until the servers are registered again, by
running the installer again or `regsvr32` on each server as administrator.

The Settings button of a voice in Windows' Speech control panel opens OpenOConfig (`ISpTokenUI`, the class
above), which sets the engine's voices and settings for SAPI and the NVDA add-on alike. The Start menu has it as
"OpenOrpheus settings".

## Speaking

SAPI creates the engine object from a voice's token and gives it the token; the object opens a channel of the
engine with audio to a callback (`TTSOpen`, method 1) and finds the voice by its uid. A voice whose uid the
engine does not have is refused there.

`Speak` regroups the fragments into runs (above). For each run it gives the engine the text, and at the text's
start every parameter, since the engine keeps those it is not given: the language and voice (parameters 12 and
7), the pitch, the voice's own prosody scale, the speed, volume 100 and spelling. Index marks (parameter 14) mark
the places events belong to: each bookmark, each word and sentence when the program asked for their events, and
the run's end. The callback queues the engine's blocks on the engine's thread, and refuses one while more than a
second is waiting, which the engine offers again a tick later; `Speak` takes them on SAPI's thread, sends each
mark's events to SAPI before the audio they belong to, at the byte they fall on, and writes the audio. A run is
done when its end mark has come, the engine no longer talks and the queue is empty.

- **Rate** is SAPI's rate (the program's plus the markup's), -10 to +10, as the NVDA driver's slider: a quarter
  of the engine's normal speed at -10, ten times it at +10.
- **Pitch markup** moves the voice's pitch by five steps of the NVDA driver's pitch setting a step, so the ends
  are about three times the voice's own either way; with none, the voice's own pitch to the Hz.
- **Volume** is the program's volume times the markup's, applied to the samples.
- **Spelled** text (`<spell>`) is spelled by the engine (parameter 2, characters).
- **Silence** (`<silence>`) is written as silence.
- **Abort** mutes the channel at once. **Skip** by sentences mutes it and speaks again from the sentence asked
  for, answering with the number skipped; past the end, it ends.
- **Words and sentences** (`SPEI_WORD_BOUNDARY`, `SPEI_SENTENCE_BOUNDARY`) come at the sample their word or
  sentence starts, with its place and length in the program's text, for programs that show where speech is.

The marks change no sample: the audio is the engine's own for the same text and parameters, which the test
checks.

Two things about the engine's marks, found here: it takes a space and the letter after it for one place and
keeps one mark there, so a bookmark on the space between two of JAWS's words goes to the next word, where it
shares the word's mark; and its noise comes from `rand()` on its own thread, which carries on from utterance to
utterance (as the original's runtime has it, per thread), so the same text spoken twice in one process is not the
same samples twice, and the test compares utterances each made in a process of its own, as the harness does.

What it does not do:

- `SPVA_Pronounce` carries SAPI's phone ids, which are not the engine's phonemes: the fragment's text is read.
- `SPF_NLP_SPEAK_PUNC` (speak punctuation) is not passed on.
- SAPI's lexicons are not consulted. The engine's own exceptions are, edited in OpenOConfig's exceptions editor.
- Inflection is the voice's own prosody scale; SAPI has no setting for it.
- The output rate is the engine's, set in OpenOConfig (22050 Hz by default).

## The test

```
build\x64\Release\sapi_test.exe build\x64\Release <scratch folder>
build\x86\Release\sapi_test.exe build\x86\Release <scratch folder>
```

It needs no administrator and installs nothing. The engine the server loads is kept from the user's settings, as
the harness keeps it: in the test's process its import of `SHGetFolderPathW` gives the scratch folder for
`%APPDATA%`, its settings key reads as missing and its clock is fixed. The test drives the server three ways:

1. Through its own `DllGetClassObject`, with a site of the test's own: the exports, a voice refused and one
   taken, the output format, the audio against the engine's own for the same text and parameters, JAWS's pattern
   (four bookmarks in order, each between its words, and the words as if there were none), bookmarks with nothing
   to say, words and sentences (and that their marks change no sample), a silence, spelling, the program's rate
   and volume, pitch and volume markup, a busy device that takes part of each block, abort and the next utterance,
   skips, and natural, compact and formant voices of several languages.
2. `DllRegisterServer` and `DllUnregisterServer` below a key of the test's own under `HKEY_CURRENT_USER` (the
   environment variable `OPENORPHEUS_SAPI_TEST_ROOT`), which SAPI never reads: a token for every voice (244), a
   stale token of OpenOrpheus's taken out and one of Meridian One's left, the names, vendor, language and gender,
   the class with the server's path, only the voices of the languages chosen, another choice in place of the last,
   one with no voices refused and every voice again without a choice, and after unregistering, OpenOrpheus's tokens and classes gone and Meridian
   One's still there.
3. Windows' own SAPI runtime (`SpVoice`), with the class registered in the test's process only
   (`CoRegisterClassObject`) and a token below the test's key: XML with a bookmark and a rate, spoken to a WAV
   file, and again to the default audio device at volume 0, since SAPI hands a program its events only when it
   speaks to a device: the bookmark and the six words come.

The installed layout is checked by running each width's test from it: the 64-bit server from `x64`, reading the
voices from the folder above.
