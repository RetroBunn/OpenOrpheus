# OpenOrpheus on Linux

On Linux, OpenOrpheus speaks through Speech Dispatcher, the service that Orca and other programs use for speech. It is one of Speech Dispatcher's output modules, `sd_openorpheus`, with the whole engine inside it. There is also a library, `libopenorpheus.so`, for programs that want to use the engine themselves. Both have the same voices and languages as on Windows, and the same sound, sample for sample.

It needs Speech Dispatcher 0.11 or later, because it sends its sound through the server, which earlier versions do not offer to modules.

## Building and installing it

You need a C compiler, CMake 3.25 or later and Python 3. On Debian and Ubuntu they are the packages `build-essential`, `cmake` and `python3`. From the repository's folder:

```
cmake --preset linux
cmake --build --preset linux
cmake --install build/linux
```

This installs it for you only, in `~/.local`, and needs no administrator's password. Speech Dispatcher looks for a user's own modules in `~/.local/libexec/speech-dispatcher-modules`, and the voices go to `~/.local/share/openorpheus`.

To install it for everyone on the computer, give the folder the system's programs are in. The module then goes to the folder Speech Dispatcher was built with, which its package for developers names (`libspeechd-dev` on Debian and Ubuntu, with `pkg-config`), and `-DOO_SPEECHD_MODULES=FOLDER` gives another:

```
cmake --preset linux -DCMAKE_INSTALL_PREFIX=/usr
cmake --build --preset linux
sudo cmake --install build/linux
```

Speech Dispatcher finds the module the next time it starts, so log out and in again. It needs no configuration, unless your `speechd.conf` has `AddModule` lines: then only the modules listed there are used, and this one needs its line too:

```
AddModule "openorpheus" "sd_openorpheus" "openorpheus.conf"
```

There is no `openorpheus.conf`, and Speech Dispatcher does not mind.

## Using it

In Orca's preferences, choose `openorpheus` as the speech synthesizer, and then a language and a voice. To make it the synthesizer of every program that does not ask for one, copy `/etc/speech-dispatcher/speechd.conf` to `~/.config/speech-dispatcher/speechd.conf`, which then takes its place for you, and add the line `DefaultModule openorpheus`. To hear it from a terminal:

```
spd-say -o openorpheus "Hello there."
spd-say -o openorpheus -l es-MX "Hola, buenos días."
spd-say -o openorpheus -y Brad "This is Brad."
spd-say -o openorpheus -L
```

The last one lists its voices.

The rate and the pitch reach the engine's whole ranges in even steps. The rate goes from a tenth of the normal speed to ten times it, and the pitch from 50 Hz to 500 Hz, with each voice's own pitch in the middle. The pitch range goes from a level voice to the liveliest there is, with the voice's own setting in the middle.

A voice's name can be the same in several languages, so a program's choice is read together with its language. Changing only the language keeps the same voice, as in the NVDA add-on, or takes the language's default where it has no such voice. Choosing a voice by name gives that voice even if the program left another language set. Speech Dispatcher's general kinds of voice work too: `male1` is the language's default voice (or its first man, where the default is a woman), and the others are the nearest there is.

A language is matched by its country where OpenOrpheus has more than one form of it: `es-ES` is Castilian and every other Spanish is Latin American, `en-US`, `en-CA` and `en-PH` are US English and every other English is UK, `pt-BR` is Brazilian and every other Portuguese is European, and Chinese in Hong Kong and Macau is Cantonese. A language given without a country takes your system's, if that is its language. The voices for your system's language are listed under its country, `es-MX` on a Mexican system for instance, so that programs which look for that country find them. For a language OpenOrpheus does not have, it speaks your system's language, or US English.

Speech Dispatcher itself reads punctuation and symbols, by the level a program asks for. Capital letters can be announced with a word or with the engine's beep, whichever the program asks for.

## Settings

The voices, rate, pitch and the rest are the program's to set, in Orca's preferences for instance. A few of the engine's own settings can go in `~/.config/openorpheus/settings.conf`, a text file that does not exist until you make it. A line is a name, an equals sign and a value, and a line that starts with `#` is ignored. The names are the ones of `OpenOrpheus.dll`'s registry values (`docs/standalone.md`):

- `Sample Rate = 44100` delivers the sound at 44100 Hz. The default is 22050, and 8000, 11025 and 16000 work too.
- `Sound Effects Volume = 40` is the beep's volume, in percent.
- `ExactSynthesis = 1` speaks as the original engine does, without the improvements.

The engine reads the file as it starts, with Speech Dispatcher. It also keeps its lists of voices in this folder, in `PlusSettings`. The configuration program, `OpenOConfig.exe`, is a Windows program, and there is none on Linux yet.

## The library

`libopenorpheus.so` has the same functions as `OpenOrpheus.dll`, declared in `include/openorpheus/openorpheus.h` and described in `docs/api.md`. Link with `-lopenorpheus`. The differences are:

- There is no internal audio device. A channel is opened with the callback method (`TTSM_CALLBACK`), and `TTSOpen` with `TTSM_INTERNAL` returns `TTS_NO_AUDIO`.
- `TTSConfig` and `TTSDialog` do nothing, as there is no configuration program.
- Text is UTF-16 as on Windows, `uint16_t`, not Linux's `wchar_t`.

Both the library and the module look for the voices in these places, in this order: the folder the environment variable `OPENORPHEUS_DATA` names, the folder the library or the module is in, `share/openorpheus` in that folder and each folder above it, `openorpheus` in `$XDG_DATA_HOME` and `~/.local/share`, and `openorpheus` in the system's folders of data (`$XDG_DATA_DIRS`, `/usr/local/share` and `/usr/share`). So a build folder works as it is, and so does a copy of the installed folders anywhere.

## An archive for other computers

`platform/linux/build_package.py` makes `build/linux-package/OpenOrpheus-Linux.tar.gz`, with programs ready made for 64-bit PCs, 64-bit ARM computers and 32-bit PCs, the voices, and an installer, `install.sh`, for one user or for everyone (`--system`). It runs on Windows as well as on Linux, and needs only Python and Zig's C compiler (`pip install ziglang`), which builds for all of them, against glibc 2.28 (2018), so that older distributions can run the programs too.

## How it is made

- `platform/linux/linux.c` and `files.c` are `src/platform.h` on Linux: memory, clocks, locks and the engine's thread on POSIX threads, and files, folders and settings. The engine names files as the original does, in UTF-16 with backslashes and without regard to case, so names are converted and looked for in any case. Folders are listed in the order Windows lists them, by name, because the voices come out in that order.
- `platform/linux/exports.c` is the library's functions.
- `platform/linux/speechd/` is the module, our own code for Speech Dispatcher's protocol (a line a command on the standard input, replies, events and sound on the standard output). It uses none of Speech Dispatcher's code or libraries, so the same program works with 0.11 and later. `module.c` reads the commands, `voices.c` chooses the voice, `text.c` turns the server's SSML into the engine's text, parameters and index marks, and `speaker.c` has the engine speak.
- The engine hands over its sound on its own thread, a block at a time. The module's callback only puts the block in a queue. Another thread sends it on, cut at the index marks, with the events between. The queue holds about a second: when it is full the engine keeps its block and offers it again. The silence before a message's first sound is not sent, so speech starts sooner.
- A stop is answered at once, whatever is still queued. A pause comes at the next mark the server put after a sentence, and the server says the rest later.

## Checking it

- `tools/corpus.py` runs the 320 reference cases on Linux as on Windows, with `--harness build/linux/orpheus_harness --dll build/linux/libopenorpheus.so`. The harness is `tools/harness/linux_harness.c`, with `harness.cpp`'s options and files. All 320 are the same as `OpenOrpheus.dll`'s, with the improvements and with `--reg ExactSynthesis=1`, and with `OPENORPHEUS_DATA` naming a folder with the original's own language data they are the same as the original's (`tests/reference.tsv`). 32-bit and ARM builds give the same.
- `build/linux/speechd_test` checks which voice each language, name and kind of voice gives, and what messages become.
- `tests/speechd_module.py build/linux/sd_openorpheus` runs the module as the server does and checks its replies, events, sound, stops and pauses. `ctest --test-dir build/linux` runs both.
