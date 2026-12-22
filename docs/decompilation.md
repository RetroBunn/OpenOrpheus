# How the decompilation works

The engine is decompiled into portable C11 (`src/`). It must produce the same
samples as the original on any CPU and compiler. This file describes the method; the
progress table is in `functions.md`.

## Rules for decompiled code

- **No platform code in `src/`.** No Windows headers, no inline assembly, no
  compiler-specific types. Windows-only glue lives in `hybrid/` and the harness.
- **Mark each function with its original**, for example `/* A3s.dll 0x2340B820 */`.
- **Keep structure layouts identical to the original objects**, with explicit padding fields,
  while the hybrid build shares objects with original code. Check the offsets in
  `hybrid/hybrid.c`.
- **Partial objects are fine.** A big object such as the channel (`src/engine/channel.h`) names only
  the fields decompiled code uses. The rest is `unkXXXX` padding at the original offsets, and it gets
  filled in over time. Objects it points to are declared the same way, with their known fields
  only. Portable code only uses field names, so the layout may differ on 64-bit builds.
- **Calls into code not decompiled yet went through `src/engine/pending.h`.** Those functions were
  named by address (`oo_sub_23412E00`), and the hybrid implemented them by calling the original; each
  moved to a proper header under a real name once decompiled, and none is left. The file now holds only
  the original's data (globals, constant tables, texts), which a standalone engine must define in C.
- **Operating-system calls go through `src/platform.h`.** That covers timers, debug output, files, the
  registry's installer record and the internal audio device's library. It's implemented by
  `hybrid/hybrid.c` (calling what the original calls) and `platform/null.c` (no device).
  Client callbacks use `OO_STDCALL` from `src/common/abi.h`, which is `__stdcall` on 32-bit Windows only.
- **Integer semantics:** use `src/common/intops.h` for the original's `sar` on negative numbers
  (`oo_sar32`) and for 32-bit multiplication and addition that can overflow (`oo_imul32`, `oo_add32`).
  In C these are implementation-defined or undefined. Division by constants uses C `/`, which
  truncates toward zero like the original's `idiv` and multiply-by-magic sequences. Watch for
  unsigned comparisons (`ja`/`jb`) on signed values, such as the volume test in `oo_channel_emit`.

## Floating point: the x87 model

The original uses the x87 FPU. On x87 the result depends on the precision
setting (24, 53 or 64 bits), and on which values stay in 80-bit registers
and which get rounded to double in memory. Plain C `double` arithmetic matches neither, so
decompiled floating-point code uses `x87_t` from `src/fp/x87.h`:

- A value the original keeps **in an x87 register** is an `x87_t`. A value it **loads from or stores to memory**
  goes through `x87_from_f64` / `x87_to_f64`, or the `f32` and `i16`/`i32` forms for
  `fld dword`, `fistp` and so on.
- Each instruction becomes one call (`x87_add`, `x87_mul`, `x87_div`, `x87_sqrt`, …). Keep
  the original's grouping: `(a*b)+c` and `a*(b+c)` round differently. Keep the operand
  order for `sub` and `div`, and watch the reversed forms (`fsubr`, `fdivr`, `fdivrp`).
- `finit` becomes `x87_finit()`, which sets 64-bit precision. Every thread starts at 53 bits,
  the Windows default. The original runs `finit` in seven places, so after the first
  output block the engine thread computes at 64-bit precision. All seven are the
  biquad's hand-written loops (`src/audio/biquad.c`), each ending one with `finit`; they are
  all decompiled, and `orig_compare` checks them at every precision.
- Comparisons follow the original's flag tests: `x87_cmp` returns -1, 0, 1, or 2 for
  unordered. Map `test ah, 41h` / `44h` and `jp` / `jnp` patterns carefully.

`tests/unit/x87_hw_test.c` checks the model against the real FPU (MSVC x86). The run of
2026-12-06 compared 95 million random operations at all three precisions, plus every
load and store conversion, with no differences. It also checks `x87_ieee_add`, `x87_ieee_sub` and `x87_ieee_mul`
against SSE2's `addsd`, `subsd` and `mulsd`, results in the denormal range included. `tests/unit/x87_vectors.c` prints a hash that
every build must reproduce. MSVC x86 and GCC x64 at `-O2` give the same hash.

## C runtime maths

The original links the Visual C++ 2005 runtime statically. On SSE2 CPUs its `exp`
and `cos` run Intel's SSE2 routines (`__exp_pentium4`, `__cos_pentium4`). These are plain
IEEE double arithmetic, so `src/fp/crtmath.c` ports them **exactly** to C doubles, one
operation per instruction. The tables are generated from the DLL as bit patterns, in
`crtmath_tables.inc`.

- `tests/unit/crt_compare.c` loads the original and compares the ports bit for bit. The run of
  2026-12-06 covered 13 million arguments (the engine's ranges, the boundaries between code paths,
  random bit patterns, tiny values and integers) with no differences.
- `pow` (`__pow_pentium4`) is a transcription, one statement per instruction, with each XMM
  register as two 64-bit lanes and its own special paths (negative x with integer y, denormals,
  zeros, infinities, NaNs, overflow, underflow). Where the original calls the runtime's error
  support, the port returns the value that support returns: for `pow(NaN, 0)` that is the NaN,
  not the 1 the routine hands over.
- The ports are exact everywhere except cos(|x| above about 90112, inf or NaN) and exp results that
  overflow or underflow. There the original takes its x87 or error-handler paths: the port
  returns the host `cos()` or the value it computed. Even there, every tested value matched,
  but it isn't guaranteed. The engine never uses those ranges.
- **IEEE double arithmetic done in software.** The original used SSE2 doubles here, not x87, so
  every addition, subtraction and multiplication goes through `x87_ieee_add`, `x87_ieee_sub` and
  `x87_ieee_mul` (`src/fp/x87.c`): IEEE double results, rounded once, whatever the compiler and
  the x87 state. Plain C `double` arithmetic is not safe. GCC's GNU modes fuse a product with a
  following add into an FMA, across statements, whatever `STDC FP_CONTRACT` says. And MSVC x86
  uses the x87 for some double operations even with `/arch:SSE2`, such as a function's last
  operation, whose result returns in ST(0). Its results then depend on the precision control:
  64 bits on the engine thread after the first `finit`, where a product could round twice. At
  24 bits a whole run of `exp()` was wrong. `orig_compare` now checks `exp`, `cos` and `sqrt`
  against the original at all three precisions.
- `sqrt` (`__CIsqrt`) is the x87 `fsqrt` at the current precision. But when the control word is
  not the default 0x27F (53 bits, as on a new thread), the runtime's exit path sees the inexact
  flag and passes the result through its error handling, which turns it into a double. At 64
  bits, after a `finit`, the result is rounded twice: `oo_crt_sqrt`. Two earlier functions (the
  filter response and the design's ratio) used `x87_sqrt` directly and only matched at 53 bits.
- The original uses the literals `3.14159` and `6.28318`, not exact pi. Keep them.
- In the hybrid build, `OO_HYBRID_ORIG_CRT=1` switches back to the original's own routines,
  to bisect a mismatch.

## The hybrid build: checking functions one at a time

`oo_hybrid.dll` (from `hybrid/hybrid.c` plus `src/`) is loaded next to the original. It
overwrites the entry of each decompiled function with a jump to the C version, so all of
the original's callers use the C code. The corpus then checks the result:

```
python tools/corpus.py run --dll orig/A3s.dll --hybrid build/x86/Release/oo_hybrid.dll --out tests/output/hybrid
python tools/corpus.py compare tests/reference.tsv tests/output/hybrid
```

- Most internal functions are `__thiscall`, with the object in `ecx`. The adapters are `__fastcall`
  with an unused `edx` argument, which gives the same stack layout and cleanup.
- A function that returns a `bool` leaves its answer in `al`, but the rest of `eax` holds whatever was
  there, and a caller may pass all of `eax` on. The adapter then returns the same `eax` (see
  `hy_units_join_long`, which `orig_compare` checks).
- A function that returns a floating-point value in `ST(0)` and whose original callers use it at full
  precision needs a naked stub that loads the exact 80-bit result (see
  `hy_biquad_response`).
- `OO_HYBRID_DISABLE=name,...` skips patches, to bisect a mismatch.
  `OO_HYBRID_SELFTEST=name` perturbs that function's output on purpose (`biquad_run`,
  `channel_emit`). That run must **not** match, which proves the patched code is in the signal
  path. Make sure the perturbation can't cancel out: the two tone stages are exact identities at
  default settings, so a bit flip in each would undo itself.
- The harness prints how often each patched entry was called (`hybrid calls: ...`). Calls
  between C functions bypass the patched entries, so they don't count there: `oo_channel_deliver`
  calls `oo_channel_flush` directly. Coverage marks count those too (next section).
  A function that is never reached isn't verified by a match; record that in `functions.md`.
- New corpus cases: add them to `corpus.toml`, record them from the original with
  `corpus.py run --only <glob> --out tests/golden --merge`, re-run them once to confirm they reproduce,
  then copy `tests/golden/manifest.tsv` to `tests/reference.tsv`.
- The installer checks the DLL timestamp and the first bytes of each function, and refuses to
  patch any other binary. When those bytes hold an address (`mov eax, [global]`, or a class's
  method table), the patch table gives it and where it starts, and the check moves it with the
  image in case Windows loaded the DLL elsewhere.

## Coverage marks: what really ran

Every decompiled function starts with `OO_COVER("name")` (`src/common/coverage.h`), and so does
each branch worth knowing about (`OO_COVER("resample/flush")`). The hybrid build defines
`OO_COVERAGE` and counts the marks; everywhere else the macro is empty. The harness prints the
counts as `cover.name=N`, and `corpus.py run --hybrid` adds them up over all cases into
`hybrid_calls.tsv` (total, and how many cases reached each). It finds every mark in `src/` and
lists the ones no case reached:

```
coverage marks no case reached (18): channel_more_pending, decim_long, ...
```

A patched entry with 0 calls only means that original code no longer calls it. A mark with
0 means that the corpus never ran that code at all.

The hybrid has room for 1024 different marks. If a run ever passes more, the harness prints
`cover_lost=N` and `corpus.py` warns, because the marks reached last would be missing from the
counts. (The table used to hold 128, and a destructor's mark went missing in three cases before
anyone noticed.)

## Classes with virtual methods

The text half's objects are C++ objects: their first word is their class's method table, and the
original calls their virtual methods through it. While part of the text half is still the
original's, a C object must keep the original's table there, or the original's calls through it
would go astray. So the C code treats that word as a tag: `oo_global_vtable(class)` gives each
class's (the original's address in the hybrid build), and a virtual method is a C function that
compares the object's word with the tags and calls that class's C function (`oo_symbol_reset`).
The original's own methods are patched to the same C functions, so calls through the tables from
original code land in C too. A portable build gives the tags its own five addresses.

## Exceptions in the API

Some exports guard part of their work with `__try`/`__except` and return an error when anything
in it raises an exception (`TTSTTP` returns 5 after giving back its strings). Portable C cannot
catch them, so that part becomes a function of its own, run through `oo_plat_guarded`
(`src/platform.h`), and the caller does what the original's handler did when it reports one. The
hybrid runs it inside `__try`; a platform without such exceptions just calls it. The exports are
patched at their entry points like any other function, and the `TTS_` wrappers call them there.

Three exports also check for a debugger (copy protection). Those checks stay the original's: they
go through `oo_plat_debugger_seen` and `oo_plat_refuse_debugger`, which the hybrid and `orig_compare`
point at the original's routines and a portable build leaves empty.

## Comparing with the original directly

Code the corpus can't reach is compared with the original's own code by `orig_compare`
(`tests/unit/orig_compare.c`):

```
build\x86\Release\orig_compare.exe orig\A3s.dll [rounds [test]]
```

A third argument runs one test by its name (`voice_lookup`, `destructors` and so on); the
coverage marks are then not checked. With `OC_ALL` set in the environment it prints every mismatch
instead of the first 20, which tells planted bugs apart.

It loads `A3s.dll` (as `crt_compare` does: only the C runtime inside it starts), builds two
identical sets of objects with the original's own constructors and set-up, and then calls the
original function on one and the C function on the other with the same random inputs. It compares
the return values, everything written (whole buffers, so stray writes show), and the object state
afterwards. Built with `OO_COVERAGE`, it fails unless every mark of the code under test was
reached. Behaviour that depends on memory outside the objects (an out-of-bounds access in the
original) cannot be compared: the test steers clear of it and says how often.

Random inputs must keep to the engine's own ranges wherever the original uses a value as a table
index. The formant synthesiser's band mixes, for example, index its bandwidth rules (0-48 with the
engine's settings). Out of range, both sides read memory outside the object, which differs between
the two copies, and in `x87_vectors` between the x86 and x64 layouts. The symptom is a rare
mismatch that a replay of the same input does not reproduce. The flag tests deserve a look too:
the disassembly listing and Hex-Rays hide the operand size, so check the bytes (`80 7C 24 ..` is
a byte compare). In `x87_vectors`, draw random values one statement at a time: C leaves the order
of function arguments, and of the two sides of a `+`, to the compiler. Feed a function only what
its callers give it: the symbol matcher walks backwards from a string's last character to a 0 the
callers put before it, and a test that started it at the first character read memory before the
array, which differed between the x86 and x64 builds. Inputs the original cannot
take either must be left out there too, as `orig_compare` does: `oo_freq_unwarp` divides by zero for
2765. Adding a section to `x87_vectors` shifts the random numbers of every section after it, which
is how that one turned up in the formant vectors.

Objects a test builds must look like the engine's own. A cached `.exc` file read into memory has no
copy when the file is empty; the lookup test first gave such an entry a 4-byte block, and the
language parser then read its 124-byte header past the end, which crashed one run in two.

The rule tests met three more of these. Skimming looks the class tests' letter up in the DFGR table
and, for a letter not in it, reads the entry after the table's end: in the engine that is the next
bytes of the mapped file, in a test the heap after the node, so the test's table has one entry more
than it counts. The skim level, parameter 3, indexes a table of nine limits; the test's random
parameter limits let it reach 315 until the test gave it the engine's range, 0 to 8. And a generated
rule whose first word was 0xE7FF reads as the end of its list, so the test handed `apply` no rule at
all, which the engine never does, and the original crashed. A mismatch that comes and goes when
other calls are added in between points to such a read. `OC_SEED=hex OC_KIND=name` replays one round
of the rule tests, printing both sides' objects before and after, and the address of a crash (and
of the API tests, printing both results). The API tests then needed the channel's own parameters
within their limits as well: `TTSTTP` copies them into its stages, and a random skim level read past
the table again, so that the two sides now and then came out differently.

A test can pass for the wrong reason, so plant a bug in the C and check that the test fails. The
growable buffer's first test never failed with its size worked out at the wrong precision: every
case where 24-bit rounding mattered asked for so much memory that the allocation failed on both
sides, which cleared the size and hid the difference. It now has cases built to land just above a
whole number of steps, and the original's `malloc` and `realloc` are replaced during the test by an
allocator that fails only above a fixed size, so that whether a big request succeeds no longer
depends on what the other side already holds.

Constructors are compared the other way round: while one runs, the original's `operator new`,
`malloc` and `realloc` hand out blocks from the test's own heap, filled with the same byte on both
sides, and `free` is recorded. Both sides then get the same blocks in the same order, and everything
built is compared as in the destructor test, pointers into the middle of a block included. A pointer
is only looked up where the two sides differ, and random data is the same on both, so random data
cannot pass for a pointer. Each block has 16 bytes of slack past its end, as the runtime's heap
does: `TTSGetCharSet` writes one character more than it asked for, which the engine's heap
absorbs and an exact allocation did not (it corrupted the test's heap).

Closing a channel is compared on whole channels from the destructor test's builder, placed in the
original's channel table, with both kinds of hooks at once: `free` and the file and lock calls
recorded as for destructors, and the recording allocator, because unloading the sound effects
reserves new buffers that destroying the channel then frees. A fake `Sleep` plays the engine thread,
clearing the channel's mute and release flags after a set number of waits. The builder's effects
were not enough there: `TTSClose` unloads them without looking, so each channel gets complete ones,
as an open channel has.

Some of the original's code must never run in a test: the engine's start (`0x23406940`) starts the
engine thread, and the configuration program's launcher (`0x23424B90`) runs `Oconfig.exe`, which
writes the real settings. For `TTSVersion`, `TTSGetLangs`, `TTSConfig` and `TTSDialog`, and for the
SDK's wrappers around them, `orig_compare` puts a jump to a fake at the start of each such function
(and of the debugger check, to reach its path), and the C side's `src/platform.h` functions call the
same fakes directly, never the original's. Each fake records that it ran and what it was given, and
gives the round's answer.

`TTSOpen`'s test fakes the internal device's loading (`0x23401390`) the same way, since it would
load the audio DLL. Its rounds always have a voice list: the engine's start fails without one, and
when the new channel is destroyed, it releases its voices from the list without looking, so with
no list the original reads before address 0.

`TTSPTS` ends in the channel's pump, which needs functions that are still the original's. Its
synthesis is checked by the corpus's `pts` cases. `orig_compare` reaches only its refusals, with a
voice list in which every voice it can find is in use and has no language data; there the pump is
the original's. `x87_vectors` has a pump that only counts, so that `src/engine/pump.c` is not
linked into it.

A logarithm the engine takes only of constants is a constant: the positions' levels take
`log10(16384)` and `log10(200)` from the runtime, so `src/fp/crtmath.c` gives those two doubles
(`oo_crt_log10_const`) rather than a port of `log10`, and `crt_compare` checks them against the
original's `__CIlog10`, all 80 bits of its result. The arithmetic around them still goes through the
x87 model, at the thread's precision.

Where the original indexes past the end of one array into the next, the C keeps them one array:
a position's two lists of up to ten parts (+0x2C and +0x54) are `part[20]`, because the halving
reads `part_b[-1]`, which is `part_a[9]`. The one read past both (with ten parts, the pointer after
them) is written out (`part_at` in `src/synth/synth.c`).

`TTSGetUnits` and `TTSGetPros` give data, not sound, so the harness writes it into each case's
`.ttp.txt`, whose hash is in the manifest. Their records hold a heap pointer (+0x7C), which differs
from run to run, so the harness leaves it out. `TTSGetUnits` gives no count, and past its records
the buffer holds whatever the heap had, so the harness stops at the closing boundary record.

Both leave utterances in the unit queue, which the engine thread starts speaking as soon as the
channel's lock is free. A call made meanwhile races with it: the first version of the harness,
which called `TTSGetPros` and then `TTSGetUnits` straight away, crashed the original once in a full
run. So `TTSGetUnits` goes first, on the idle channel the capture leaves; then the harness waits
until the engine is saying nothing before `TTSGetPros`, and again before closing. Idle can't be
told from the talking status alone: after `TTSGetPros` the original can report talking for good, so
two seconds without any audio also count. After a stalled capture the engine is still in the text,
and neither is called. The reference was captured twice from the original with this output,
identically, and its sound and marks were unchanged from before.

`TTSGetPros` itself crashed too, at random: in 55 cases an utterance has more positions than
phonemes are left, and the original goes on past the last phoneme. The symbols past it were never
set, so whatever the heap held decides how far it goes. It writes past both arrays, and sometimes
it reads off the end of its block. The decompiled code did the same reads and crashed the hybrid in
two different cases on two runs; the original crashed once. This is the original's bug, and crashes
may be fixed (the rules in `CLAUDE.md`): OpenOrpheus stops at the last phoneme. Every value
`TTSGetPros` gives is written before then, so none changes, and the corpus matches the original's
reference. The original can still crash on those cases when the reference is captured again; run it
again if it does.

The hooks catch every thread's calls into the original, not only the test's. Once in a full run, a
round of `oo_params_set`, which allocates nothing, recorded an event on one side, and a replay of
the round matched. The likely cause is another thread of the process: one that ends while the hooks
are on goes through the original's `free`, whose runtime frees the thread's data. So only the
test's own thread is recorded now. Calls from others are counted, not recorded, and the count is
printed when there are any (none in the runs since).

Code that reads files is compared on a file system in memory: the original's imports
(`FindFirstFileW`, `CreateFileW`, `CreateFileMappingW`, `MapViewOfFile` and so on) are patched for
the test, the C side's `src/platform.h` functions call the same fakes the way `hybrid.c` calls
Windows, every call is recorded on both sides, and the flags the original passes are checked against
the ones `hybrid.c` uses. The sound effects' set-up is compared that way, with folders of broken,
missing and unreadable files. So is choosing and loading a voice: the original's voice list, file
caches, language table and folders are set from the test's seed for each round on each side and
put back at the end, `GetFileSize` is faked as well, and every path asked for is recorded as a
hash, so a wrong path shows even when no such file exists. The voice and language files are made
by the test, like the real ones and broken in each of the ways the parsers check.

Destructors are compared differently, because what they do is free memory. While one runs, the
original's `free` (the runtime's, `0x2342C9DD`) is patched to record its argument instead, and so
are the system calls it imports (`CloseHandle`, `UnmapViewOfFile`, the critical sections); the C
side records the same through `src/platform.h`. A seeded builder makes the same random object tree
twice, each with its own memory, and the same random voice data in the original's globals. The
records must then match in order, with addresses turned into node numbers, and so must every node
that was not freed and the globals. Nothing is really freed until the comparison is over. Planting
a wrong order of two frees, or a field left uncleared, makes it fail, as it should.

Code that mostly calls other code, such as the engine thread, is compared with what it calls faked
on both sides: the original's callees get a jump on their entry, and the C's get the same jump on the
C functions' entries (`self_hook` in `orig_compare`). That works only for C functions in another file
than their caller's, since one in the same file may be inlined; a callee in the same file runs for
real on both sides, with what it calls faked in turn. The C side's platform functions call the
Windows functions through A3s.dll's own import slots, so one fake there serves both sides. The
original's thread runs on the test's own thread; its `ExitThread` is faked to jump back.

## Workflow for a new function

1. Read the disassembly (`tools/ida/disasm.py`) as well as Hex-Rays (`tools/ida/decompile.py`).
   Hex-Rays loses x87 register lifetimes and sometimes calling conventions. It types a 16-bit
   comparison by its operands, not its jump: `cmp [ecx], dx; jle` is signed even where it shows
   `_WORD` operands. And a product it shows cast to `__int16` may be a full 32-bit `imul` whose low
   word is only stored later (`0x23412610` has both).
2. Write the C in `src/`, mirroring the instruction sequence for floating point. Mark the
   function, and branches the corpus might miss, with `OO_COVER`.
3. Add an adapter and a patch entry in `hybrid/hybrid.c`.
4. Check the original's callers for register assumptions:
   `idat.exe -A -S"tools/ida/reg_assumptions.py out.txt ADDR[:ret] ..." <copy>`. The original was
   built with whole-program optimisation, so a caller may expect `eax`/`ecx`/`edx` to be unchanged
   after a call. A C replacement doesn't guarantee that. If the caller becomes C at the same time,
   that's fine; otherwise the adapter must keep the register (see `hy_channel_queue_events`).
   The callee's own register arguments come from Hex-Rays on that function alone, not from its
   call sites (`0x23407030` looked like `__stdcall` from its callers but takes the channel in `ecx`).
5. Run the corpus with `--hybrid` and check the call counts and the coverage marks. For what
   the corpus can't reach, add a section to `orig_compare`. Then add the function to
   `functions.md`.
