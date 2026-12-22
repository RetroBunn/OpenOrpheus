# Making the original's output reproducible

Comparing our build against the original sample for sample only works if the
original gives the same output every time. Out of the box it does not.

## Random numbers

The engine uses the C runtime's `rand()`. MSVC 2005's `rand()` keeps its state per thread,
using the LCG `x = x*214013 + 2531011` and returning `(x >> 16) & 0x7FFF`.

1. **Seeded from the clock when a channel opens.** `TTSOpen` builds a per-channel object.
   Its constructor (`sub_2341DFE0`) calls `srand(time(NULL))` on the caller's thread
   and then fills a table with `rand()` (`sub_2341D010`). The formant voices
   use this table, so their output depends on the second at which the channel was opened.
   The natural voices are not affected.
2. **During synthesis.** `rand()` is also called on the engine thread
   (`sub_2340D200`, `sub_234166D0` and `sub_2341B9F0`, all reached from `sub_23407460`).
   That thread's state starts at the CRT default (1) and carries over from one
   utterance to the next. A sequence of utterances in one process is therefore
   reproducible, but the second utterance does not match the first.

The harness redirects `A3s.dll`'s import of `GetSystemTimeAsFileTime` while
`TTSOpen` runs, so `time()` returns a fixed value (by default 2026-01-01 00:00:00 UTC, set with `--open-time`).
With that in place, 12 voice and language combinations were checked
(formant, natural and analysis-based voices) and gave the same output, sample for sample,
across separate processes.

**Rule for reference audio:** use one process per utterance (or a fixed, recorded
sequence), with the fixed open time. Our rebuild must reproduce the seeding, the per-thread state
and the order of every `rand()` call.

`src/common/crtrand.c` reproduces `rand()` and `srand()` with a per-thread state. In the hybrid
build they call the original's instead, because original code that calls `rand()` still runs on
the same threads and the state has to be shared.

## Floating point

- The engine's own code uses only x87; there is no SSE (`tools/ida/fp_census.py`).
- Seven functions execute `finit`: the output tone filter `sub_23401500`, `sub_23408130`,
  and `sub_2341ADF0`, `sub_2341AE50`, `sub_2341AEC0`, `sub_2341AF80` and `sub_2341B000`.
  `finit` sets the x87 control word to 0x037F, which is **64-bit (extended) precision**.
  New Windows threads start at 0x027F (53-bit), and that is also what the MSVC CRT assumes.
  So code on the engine thread computes at 53-bit precision until the first `finit`
  and at 64-bit precision after it. The rebuild has to execute `finit` at the same points
  and compile so that intermediate results are stored to memory in the same places.
- `sub_23421430` changes the control word temporarily with `fldcw`.
- The CRT's math functions (`exp`, `cos`, `pow`, `log`, `log10`, `floor`, `ceil`) are
  statically linked VC8 versions. Their results, including whether they take the SSE2 or x87 path,
  have to be matched.

## The settings folder

The engine keeps its voice tables (`*.vcn`) in `<CSIDL_APPDATA>\Orpheus\PlusSettings`
(or `\Settings` for the non-Plus edition), and exceptions in `<CSIDL_APPDATA>\Orpheus\Lexicon`
(`sub_23416C90`). It reads and rewrites the voice tables every time it starts (`sub_23427610`,
reached from `TTSStartUp`, `TTSOpen`, `TTSGetLangs` and `TTSVersion`), after scanning
`<dll folder>\Language\*\*.vcx`. The files contain uninitialised memory (structure padding),
so their bytes change on every save.

So that output never depends on what that folder holds, the harness points `CSIDL_APPDATA`,
and only that folder, at a new empty directory for every run. The engine then starts from its
factory voice set (uids `LLLL0200` for the formant voice and `LLLL1000`/`LLLL1001` for natural
voices) with no exceptions. `--user-settings` turns the redirection off. Don't use it for
reference captures.

One group starts from a settings folder of its own instead: `analysis` (synthesis from analysis),
which only a voice list can ask for. Before its cases `tools/corpus.py` has the original write its
lists into a folder of the run's own, gives Lucy and Brad the method 1 there (`tools/vcn.py`), and
starts each case from a fresh copy of that folder (`--settings-dir`), which the engine then rewrites.

## Other state that affects output

- **Saved parameters:** the engine starts from the parameters of its last session.
  Reference captures must set every parameter explicitly.
- **Registry settings:** at start-up the engine reads its settings (`Sample Rate`, the sound effects'
  volume, the audio device) from the real registry, but the key name it opens is never set (A3s.dll
  0x2347D6EC stays NULL), so it opens `HKEY_CURRENT_USER` itself and looks for the values there
  (`src/engine/settings.c`). They are not there, so the defaults apply: 22050 Hz, the sound effects
  at 40 percent, Wave Out. `HKCU\Software\Meridian One\OrpheusPlus\306\Settings`, which holds them,
  is never read by the engine. The record is then checked against the audio devices that
  `OrpABF.dll` and `OrpDSF.dll` list: a device that cannot play 8000 or 16000 Hz moves the rate up.
  `OpenOrpheus.dll` reads its own key, `HKCU\Software\OpenOrpheus`. The harness isolates it as it
  isolates the settings folder: the key reads as missing, or with `--reg NAME=VALUE` as one holding
  those values, in a registry hive of the run's own; the real key is never read. The settings reader
  is the original's: each value's room is the size the one before it gave, from 2 bytes. The
  configuration program writes 2-byte binary values, which it reads; a 4-byte value would not fit
  (`src/engine/settings.c`), so `--reg` writes numbers as the configuration program does.
- **Exceptions:** these are kept out by the settings redirection. Parameter 15 switches them on and off.
- **Voices:** identify them by `uid`. Indices depend on the voice set.
