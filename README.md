# OpenOrpheus

A decompilation of the Orpheus text-to-speech engine by Meridian-One (Meridian One Consulting Ltd.), version 3.06 (`A3s.dll`, internal name `ORPHEUSPLUS.dll`, build 3.06.116.01).

This Orpheus is the screen reader voice sold first by Dolphin and then by Meridian-One. It is unrelated to [Orpheus-TTS](https://github.com/canopyai/Orpheus-TTS), a newer speech synthesiser with the same name.

Orpheus is best known as the voice of Dolphin's screen readers and magnifiers, such as SuperNova, Hal and LunarPlus. Before it, Dolphin's speech came from hardware synthesisers such as the Apollo 2, a desktop unit on the serial port (its manual is from 1998). Orpheus was the software synthesiser that followed them, and from Orpheus 2 on it has both Microsoft SAPI 4 and SAPI 5 interfaces.

You can no longer buy Orpheus. Meridian One Consulting Ltd., which last sold it, was dissolved in October 2022. softWORKZ keeps the activation server running, so licences already sold can still be activated, but there is no legal way to get a new one.

This project rebuilds the engine in C from the shipped binary. In its exact mode, the rebuilt engine produces the same audio as the original, sample for sample, for the same text, voice and settings.

## What's better than the original

OpenOrpheus starts from an exact copy of Orpheus 3.06 and improves on it. These are the changes so far.

### Using it

- It needs no activation, and none of Orpheus's own files.
- There is a 64-bit engine as well as a 32-bit one. Orpheus 3.06 is 32-bit only.
- An add-on for NVDA 2019.3 and later makes it one of NVDA's synthesizers (`docs/nvda.md`), and puts its configuration program, where you make and change voices, in NVDA's Tools menu. The rate and pitch sliders reach the engine's whole ranges, from a tenth of the normal speed to ten times it and from 50 Hz to 500 Hz. The inflection slider has its whole range too, and moves to each voice's own setting when you choose the voice. You can go through the languages in the settings ring without waiting at each new one while NVDA loads its symbols.
- Its voices are SAPI 5 voices for both 32-bit and 64-bit programs, and the installer asks which languages you want (`docs/sapi.md`). Orpheus 3.06's SAPI 5 voices work only in 32-bit programs. You can install the two side by side, as they share no names, files or registry entries.
- It speaks on Linux too, on PCs and ARM computers, as a module of Speech Dispatcher, which Orca and other programs use for speech (`docs/linux.md`). Orpheus 3.06 is for Windows only. The voices, the languages and the sound are the same as on Windows. The releases do not have it yet, so for now you build it from its source.
- On Windows it plays on any output device, listed by its Windows name, and follows the default device when that changes.
- It can deliver its speech at 44100 Hz as well as the original's rates, for programs and devices that work at that rate. The default is still 22050 Hz, and the voices sound the same at either.
- It keeps the settings you make in its configuration program. The original engine looks for its settings in the wrong place, and always runs on its defaults.
- The configuration program's Audio page has only the output device and the sample rate, each in a labelled box, because it always plays through WASAPI. The original's page had lists of output methods and mute options that do nothing here, and its sample rate was four buttons among the speech options of the Advanced page. Screen readers read the pages by their names, where the original's came out as "zAbout", "zAudio" and so on.
- Making or changing a voice in the configuration program leaves every voice's number as it was. The original numbered them all again, so programs that remember a voice by its number lost it.
- The engine and the configuration program start faster the first time after installation. The antivirus checks each voice file then, so the engine opens several at a time, and it writes its file of messages once, where the original rewrote it for every message.
- When you stop it, it reports at once that it has stopped talking. The original goes on saying it is talking until the utterance would have ended.

### How it sounds

- It speaks at every pitch down to 50 Hz, the lowest the engine accepts. Below about 64 Hz the original says it is talking but makes no sound.
- The formant voices no longer buzz or turn rough at some pitches. You could hear this most at high pitches, and on "o" with the intonation turned off.
- Raising a formant voice's pitch no longer distorts it. The original cuts off the peaks of the louder voices, and cuts each pitch period's ringing short.
- The formant voices' vowels stay clear at high pitches. In the original they blur above 200 Hz, more the higher they go.
- Breathy formant voices stay clear. When the voicing is turned down, the original muffles what is left of the voice, which Orpheus 1 did not do.
- The natural voices join their recordings smoothly. The original went from one to the next within a single pitch period, which clicked.
- Speech no longer ends with a click. The original stops the sound dead before every pause, wherever the wave happens to be; now the last sound dies away.
- A sentence goes on after a comma, as it did in Orpheus 3.03: the voice starts the next phrase lower and carries on. 3.06 forgets how the last phrase ended, so every phrase starts over like a new sentence. "Where are you going, Tom?" also falls at the end again, where 3.06 rises as if it were a yes or no question.
- The pauses at commas, full stops and other punctuation follow the speed. In the original they are the same length at every speed, so fast speech kept stopping and slow speech ran its sentences together.

These nine changes can be turned off. With `ExactSynthesis` set, the engine makes the original's samples exactly (`docs/standalone.md`). The changes to the voices and languages below have no such setting; `docs/languages.md` describes them.

### Crashes fixed

- Asking for an utterance's durations and pitches (`TTSGetPros`) could crash, at random.
- Anders, the Swedish natural voice, crashed the engine when set to synthesis from analysis.
- The engine crashed in the root folder of a drive.

### Changes to the voices

- The natural voices (Brad, Lucy, Alan, Carol and Anders) have Orpheus 2's recordings, at 22050 Hz instead of 16000 Hz.
- Each natural voice also has a compact voice, the kind Orpheus 4.01 was to bring. It is about half a megabyte, where the natural voice is 17 to 19 MB. It is made of hidden Markov models of the voice's sounds, keeps its timing and intonation, and stays clear when it speaks fast. We made these ourselves, as Meridian-One's unfinished method could not be saved (see "Voices" below).
- Orpheus 2's second formant voice is back in every language (Synthetic Andy for both US and UK English, for example).
- Seven more of Orpheus 1's voices are back, in every language: Mark, Tom, Phil, Ben, Jim, Mike and Simon in English, with local names in most of the others. Some are deep, some high, and some close to a whisper. Mike pauses a little after each word, as he always did.
- Anders and Carol have the pitch they had in Orpheus 2.

### Changes to the languages

- Hindi is new, and is our own work from scratch, not Meridian-One's. Orpheus 3.06 does not have it. It has the voices Raaj and Priya, with sounds taken from measurements of Hindi speakers. It reads Devanagari, and knows which consonants keep their vowel and which drop it. It counts in lakhs and crores, reads money in rupees, dollars, euros and pounds, and reads typed digits and signs (`docs/hindi.md`).
- Mandarin used British English's sounds. It now has its own, from measurements of speakers from Beijing: x and sh, j and zh, q and ch are no longer the same, and zi and zhi have vowels of their own. Its four tones were nearly flat. They now have the range and shapes of those speakers' tones, and change beside each other: 你好 is ní hǎo, 不是 is bú shì, 一个 is yí ge. It used to read each character by itself, and now knows 85,000 words: 银行 is yínháng, 长大 is zhǎngdà, and 妈妈 and 东西 end in light syllables. A question rises, with or without 吗. Numbers, dates, times, money, units and the signs' names are read in Chinese instead of English (`docs/mandarin.md`).
- Cantonese was made again too. It has its own sounds now, from measurements of Hong Kong speakers, where it had British English's, and it reads three times as many characters: 嘅, 咗, 冇, 喺 and other everyday ones were skipped without a sound, and so were simplified characters. Its six tones, which were nearly flat (the fifth and the sixth were the same), now have the heights and shapes of a speaker's, and follow on from each other. A question rises on its last syllable, as in Hong Kong. It reads by words, so that 行 is one sound in 銀行 (a bank) and another in 行路 (to walk): on recorded conversations it reads 98.7% of the syllables as the speakers said them, where a character at a time gets 85.3%. The 呀 that ends a question has the tone the question asks for. Numbers, dates, times, money, telephone numbers, units and the signs' names, which were read in English, are read as people in Hong Kong say them: 2個 is 兩個, 24/12/2026 is a day, a month and a year, and $78.39 is 七十八蚊三毫九 (`docs/cantonese.md`).
- English words inside Mandarin and Cantonese text are no longer nearly monotone. They rise and fall as they do in UK English. Without a space around them, as people write them (我用Windows電腦), they were misread ("windoss") and lost their stress, and now they are read as they are alone.
- Croatian has its own vowels, its own p, t and k, its syllabic r, and its dž, đ and ije. It had English sounds before.
- Castilian and Latin American Spanish stress each word where its spelling says, divide it into the right syllables, and have Spanish vowels, a tapped r and a voiceless j. Their pronunciation now differs only where the two Spanishes do. Latin American Spanish calls v "uve" and w "doble u" where it said "ebe" and "doble ebe", and names ñ, y and the accented vowels when it reads one character at a time.
- Italian stresses its words and numbers where Italians do (one word in five was wrong), has real double consonants, open and closed e and o, its own gn, gl and z, and Italian vowels and r. It no longer drags the main word of each phrase.
- Greek stresses each word where its accent is written (it always stressed the first syllable), says παιδιά and γιατί in two syllables, has its own vowels, γ, χ and r, asks its questions as questions, and reads its numbers, dates and ordinals.
- German stresses its words where Germans do (natürlich, Musik, zurück) and has its long and short vowels in the right words, its weak e, its own vowels and r, and v where a word has it. It reads numbers as words, dates, common abbreviations, prices (€15, 15,99 €) and numbers such as 16.882, which it used to read as a time. In running text 98 words in 100 are right, up from 78.
- US English puts the main stress where Americans do: it said "UNderstand", "UNIversity", "HOtel", and gave "detective" none. It says princess, chili, yogurt, pasta, booth and many other words right, tells "record" the verb from the noun, and reads Mr., Dr., St., 100th, 1980s, 1/2, 5 km, 72°F, 50%, phone numbers and Henry VIII, which it spelled or misread.
- UK English puts the main stress where the British do: it said "INformation", "EDucation", "UNderstand". Words in -ised no longer end in a t (organised), forget and forgive have their weak vowel, and it reads the same titles, units and numbers as US English the British way, with "a hundred and one" and telephone numbers such as 020 7946 0958.
- US and UK English read a price by itself, such as $15 or £10, as that amount. It was "one five dollars" and "one pounds".
- French links words only where the French do (it said "le temps-z-est" and "les-z-haricots") and no longer holds double letters (elle, homme). It has its own r, the u of "huit" and the two sounds of eu, and drops the weak e of "samedi". It reads œ and æ, prices, times, dates, units and big numbers. Word by word, 99.9% of running text is right, up from 93.3%.
- Dutch stresses its words where the Dutch do (universiteit, politie, misschien, vandaag), says double letters once and no longer breaks "willen" and "alles" with a silence. It has its long and short vowels and its weak e in the right words, Dutch vowels, an h that is breath and a g like ch. It reads numbers as one word (eenentwintig, negentienhonderdvierentachtig), prices in euros, decimals, percentages, ordinals, dates and times. In running text 98 words in 100 are right, up from 92.
- Finnish says its long vowels and diphthongs as one syllable each (kiitos, Suomi, sauna were ki-i-tos, Su-o-mi, Sa-u-na) and no longer stresses a word's last syllable (minua, olisi). It has its own u, y, ö and ä, and reads prices in euroa and senttiä, percentages, the minus and thousands.
- Polish no longer makes a syllable of the glide after its soft consonants (dzień was two syllables, dziewięć four), which put the stress on the wrong syllable in a quarter of words. It voices and devoices its consonants as Polish does (przez, trzy, świat, dwa, jakby), keeps the verb's stress in the conditional (chciałabym, moglibyśmy), and reads prices with the noun agreeing (1 złoty, 2 złote, 5 złotych, groszy), decimals, percentages, the minus, thousands, units and abbreviations, none of which it read before. Its e and y are further back, as in Polish, and ą and ę end in a nasal w instead of an n. In running text 98 words in 100 are right, up from 80.
- Hungarian says j after t, d, n and l as Hungarians do (tudja, mondja, menj, teljesen), voices and devoices its consonants (azt, fogsz, különben), has its long sounds (annyi, tetszik, egyik, igazság), says the word s instead of spelling it, and reads numbers as one word as Hungarian writes them (huszonegy, négyszázötvenezer), with két before a noun. It reads decimals, percentages, the minus, thousands, forint, euro and dollar prices, units and abbreviations, none of which it read before. In running text 998 words in 1000 are right, up from 935.
- Swedish stresses its words where Swedes do (kommer, göra, tillbaka, polisen, information, universitetet), says mig, dig and de as mej, dej and dom, and reads large numbers, dates, times, prices, percentages, units and the minus. Its words have Swedish's two melodies (accents 1 and 2, as in handen and timmen), which the original did not tell apart.
- Norwegian says its words as Norwegians do: of the 20,000 commonest, 998 in 1000 have the right sounds, up from 310, and politiet, musikk and stasjonen are stressed where they should be. It has Norwegian's two melodies (bønder and bønner), measured in speakers from the Oslo area, as its vowels were. It reads large numbers, dates, times, prices, percentages, units and the minus.
- Czech speaks its words without a vowel (vlk, prst, zmrzl), which it used to spell. It says Praha with a p, softens děti, tělo and nic, gives ř, ch and h their sounds, and says a preposition and its word as one (v Praze). Its vowels come from measurements of Czech speakers, and it reads numbers, dates, times, prices and units with their endings.
- Danish says its r after a vowel as Danes do (har, hvor, her, kommer), keeps a full e in words of one syllable (se, men, med), has its o, i and u in closed syllables (kom, ikke, under), and says about forty common words that its spelling does not show (og, noget, havde, sagde, morgen). It used to read numbers digit by digit, and now counts in twenties as Danish does (enogtyve, halvtreds, nitten hundrede og nioghalvfems). It reads decimals, percentages, the minus, times, kroner and øre, units and abbreviations. In running text 94 words in 100 are right, up from 58.
- Romanian reads ș and ț with the comma below that Romanian uses today. They were read as spaces.
- Brazilian Portuguese reads í and ú, which it took for spaces (país, família, música), and stresses its words where Brazilians do. It has their open and closed e and o, nasal vowels, nh, lh and r, reads numbers and prices right, and names signs in Portuguese instead of Spanish. In running text 99 words in 100 are right, up from 51.
- European Portuguese stresses its words where the Portuguese do (it said ES-tá, fami-LI-a) and no longer cuts them in two (verda-de). It has their weak vowels, open and closed e and o, nasal vowels, nh, lh, r and dark l, and reads prices, times, dates, units and titles such as Sr. and Dr.ª. Words in the old spelling (acção, óptimo) are right too. In running text 99 words in 100 are right, up from 56.
- The curly apostrophe, which web pages and word processors write, is read as the straight one in every language. It used to be read as a space: don’t as "don T", l’homme as "L homme".
- Every language's pronunciation rules are text files that can be read and edited (`languages/`).

## Voices

Orpheus 3 has three synthesis methods:

| Method                  | What it is                                                           | Status in 3.06 |
|-------------------------|----------------------------------------------------------------------|----------------|
| Synthesis by rule       | Formant synthesis. One voice per language (`Synth.vcx`)              | Shipped        |
| Use speech units        | Natural voices built by diphone concatenation                        | Shipped        |
| Synthesis from analysis | Hybrid planned for Orpheus 4.01: the formant analysis applied to each fragment of a natural voice's recordings, to keep the speaker's identity while allowing the formant voices' manipulations for intelligibility at fast rates. No beta or sample was ever released | Unfinished. Can be applied to the natural voices in the control panel but does not sound good. The natural voices' files already carry the analysis of every unit (`ANLY`) |

Natural voices exist only for three languages:

| Language   | Folder  | Natural voices | Formant voice    |
|------------|---------|----------------|------------------|
| US English | `00001` | Brad, Lucy     | Synthetic Dave   |
| UK English | `00044` | Alan, Carol    | Synthetic Dave   |
| Swedish    | `00046` | Anders         | Tomas            |

Every other language has only its formant voice, Dave or that language's equivalent name (Klaus, Davide, Jean, …).

Orpheus 1 and 2, first sold by Dolphin, shipped more voices, and Orpheus 2 introduced the natural ones. On 14 August 2006, by Meridian One's newsletter, Dolphin transferred Orpheus to John Rye, who developed it further as Meridian One Speech (a trading name of Meridian One Consulting Ltd): new languages, better interface support, and downloads worldwide. The newsletter called Orpheus "renowned for the intelligibility of its synthetic voices at the fastest talking rates".

The first version under Meridian One was 2.08, whose beta test began on 28 November 2006, and which added Lithuanian. The last of Orpheus 2, 2.10, has Lithuanian too, and is the one Dolphin includes in SuperNova and its other talking products. Orpheus 3 removed the extra voices and rebuilt the natural ones in a new database format (unit database version 3.3, dated 2008 and 2009, speech recorded at 16000 Hz), which 2.10 cannot use.

Meridian One sold Orpheus 3 in two tiers. Orpheus TTS had only the formant voices, and Orpheus TTS Plus had the natural voices as well. The engine rebuilt here is the one from Orpheus TTS Plus, which is why its internal name is `ORPHEUSPLUS.dll`. Dolphin's Orpheus had no tiers. Its natural voices were separate downloads: you copied a voice's `.vcx` file into its language's folder, and Dolphin's SAM driver picked it up.

Orpheus 2 had recorded the natural voices at 22050 Hz. OpenOrpheus's natural voices keep Orpheus 3's units with Orpheus 2's recordings in them, at 22050 Hz (`docs/languages.md`).

OpenOrpheus also has the voices planned for Orpheus 4.01, which the Orpheus Users list called compact voices. Meridian One's newsletter said they would keep the natural voices' "speaker identity and naturalness" with "better intelligibility at higher talking rates", from an analysis of each fragment of a voice's recordings.

We first tried to finish what Meridian-One had started, using synthesis from analysis in the existing synthesiser, and the results were not good enough. Even fitted to each fragment of the recordings, the formant synthesiser stayed too far from the natural voice, and sounded warbling and underwater. We judged the unfinished method beyond saving.

So OpenOrpheus's compact voices are HMM-based, and are our own work. They are hidden Markov models of the natural voice's sounds, trained on its recordings, with the timing learnt from its speech (`docs/languages.md`). There is one for each natural voice: Brad Compact, Lucy Compact, Alan Compact, Carol Compact and Anders Compact.

OpenOrpheus puts Orpheus 2's second formant voices back, one in each language (`synth2.vcx`, converted to Orpheus 3's format, `docs/languages.md`):

| Language | Voice | Language | Voice |
|----------|-------|----------|-------|
| US English | Synthetic Andy | Swedish | Lasse |
| Greek | Synthetic Andy | Norwegian | Andreas |
| Dutch | Hendrick | Polish | Synthetic Andy |
| French | Pierre | German | Andreas |
| Spanish | Andrés | Latin American Spanish | Andrés |
| Hungarian | Marcus | Brazilian Portuguese | Isabel |
| Croatian | Marija | Malay | Anne |
| Italian | Andrea | Mandarin | James |
| Romanian | Andrei | Portuguese | Isabel |
| Czech | Katka | Finnish | Andy |
| UK English | Synthetic Andy | Lithuanian | Petras |
| Danish | Lasse | Welsh | Megan |
| | | Cantonese | Andy |

Orpheus 1 had nine voices in each of its languages. Two of them became Orpheus 2's formant voices, and the other seven were dropped. OpenOrpheus has them back in every language, made by the build from each language's two formant voices with Orpheus 1's settings, and its names where it had the language (`docs/languages.md`):

| Language | Voices |
|----------|--------|
| US and UK English | Synthetic Mark, Synthetic Tom, Synthetic Phil, Synthetic Ben, Synthetic Jim, Synthetic Mike, Synthetic Simon |
| Dutch | Maurits, Tom, Philip, Ben, Jim, Mike, Simon |
| French | Marc, Paul, Valérie, Jacques, Henri, Michel, Pascal |
| Spanish and Latin American Spanish | Marcos, Tomás, Lisandro, Benito, Ricardo, Miguel, Simón |
| Italian | Marco, Tommaso, Filippo, Carlo, Giovanni, Michele, Simone |
| Swedish | Klas, Anton, Janne, Kurt, Bengt, Sven, Björn |
| Norwegian | Fredrik, Tommy, Petter, Bent, Jan, Marius, Sverre |
| German | Peter, Thomas, Max, Benno, Reiner, Michael, Siegfried |
| Greek | Γιάννης, Γιώργος, Παύλος, Παναγιώτης, Θοδωρής, Νεκτάριος, Ηλίας |
| Finnish, Croatian, Czech, Polish, Mandarin and Cantonese | Mark, Tom, Phil, Ben, Jim, Mike, Simon |
| Hungarian | Márton, Tamás, Fülöp, Bence, Jakab, Mihály, Simon |
| Romanian | Marcu, Toma, Filip, Beniamin, Iacob, Mihai, Simion |
| Danish | Markus, Troels, Philip, Bent, Jakob, Mikkel, Simon |
| Portuguese | Marcos, Tomás, Filipe, Bento, Jaime, Miguel, Simão |
| Brazilian Portuguese | Marcos, Tomás, Felipe, Bento, Jaime, Miguel, Simão |
| Malay | Mazlan, Taufik, Faizal, Badrul, Jamal, Mikail, Syafiq |
| Hindi | Manoj, Tarun, Pankaj, Bharat, Jatin, Mohit, Sameer |
| Lithuanian | Morkus, Tomas, Pilypas, Benas, Jokūbas, Mykolas, Simonas |
| Welsh | Marc, Tomos, Phylip, Bryn, Iago, Mihangel, Seimon |

Orpheus 3.03 also had Hindi, with a voice called Raaj, as one of its languages; later versions removed it. 3.06 keeps only its name in its table of languages, under the code `00091`. OpenOrpheus has Hindi under that code, with Raaj and a second voice, Priya.

This Hindi is our own work from scratch. It is not the one Meridian-One made for 3.03, and nothing in it comes from that version: a copy of 3.03 only surfaced after ours was finished. We wrote its rules and made its voices from published research, starting from OpenOrpheus's US English, which also reads its English words (`docs/hindi.md`).

## You need

- Nothing of Orpheus's to use OpenOrpheus: `OpenOrpheus.dll` needs neither `A3s.dll` nor `DNA.dll`. Its voices and language data are in `data/` (see `data/NOTICE`), and each language's rules are in `languages/` as text (`docs/languages.md`). The build puts the voices beside the DLL and builds each language's rule file.
- Your own copy of Orpheus 3.06, if you want to test against the original. Put `A3s.dll` and its `Language/` folder in `orig/`. These files are never committed.
- Visual Studio 2026 Build Tools (MSVC) with the x86 toolset (and the x64 one for the 64-bit engine), and CMake 3.20 or newer.
- Inno Setup 7, for the SAPI 5 voices' installer.
- On Linux, a C compiler and CMake 3.25 or newer, and Speech Dispatcher 0.11 or newer to speak through. The tests against the original run on Windows only.
- Python 3, for the build (it builds the languages' rule files) and the tools in `tools/`.
- IDA Pro (optional), for the reverse-engineering work.

## Build

```
cmake --preset x86
cmake --build --preset x86-release
```

This makes everything in 32-bit, as the harness and `oo_hybrid.dll` work with the original's 32-bit DLL. It also makes `OpenOrpheus.dll`, the engine on its own (`docs/standalone.md`), with its language data beside it. The engine code in `src/` is portable C. It reproduces the original's x87 arithmetic in software, so a 64-bit or non-x86 build computes the same results.

The 64-bit engine, and the NVDA add-on, which carries both engines, after both builds (`docs/nvda.md`):

```
cmake --preset x64
cmake --build --preset x64-release
python platform/nvda/build_addon.py
```

The SAPI 5 voices' installer, after both builds (`docs/sapi.md`):

```
"C:\Program Files\Inno Setup 7\ISCC.exe" platform\sapi\installer.iss
```

On Linux, the engine as Speech Dispatcher's module and as a library, installed for you in `~/.local` (`docs/linux.md`):

```
cmake --preset linux
cmake --build --preset linux
cmake --install build/linux
```

`python platform/linux/build_package.py` makes an archive with an installer for other Linux computers, on Windows or Linux.

## Hearing it

`--play` speaks through the engine's own audio device, on the default output device, instead of capturing:

```
orpheus_harness --dll build\x86\Release\OpenOrpheus.dll --voice-uid 0x00011000 --text "Hello there." --play
```

It prints when the engine starts and stops talking and each index mark as it is played; `--stop-after MS` stops the speech with `TTSMute`.

## Layout

```
orig/                original A3s.dll + Language/ (not committed)
src/                 decompiled engine, portable C11
  fp/                x87 floating-point model, C runtime maths
  audio/             filters, tone controls
platform/
  windows/           OpenOrpheus.dll, its configuration program and exceptions editor
  nvda/              the NVDA add-on
  sapi/              the SAPI 5 voices and their installer
  linux/             the engine on Linux, its library and Speech Dispatcher's module
hybrid/              patches decompiled functions into the original, for testing (Windows x86)
include/openorpheus/ public API header
tools/
  harness/           loads a TTS DLL (original or rebuilt) and dumps PCM
  extract/           decodes a natural voice's recorded speech to a WAV file
  ida/               IDAPython scripts
  peinfo.py          PE header / export / import dump
  chunks.py          .vcx / .tts chunk directory dump
tests/
  corpus/corpus.toml the 320 reference cases
  reference.tsv      hashes of the original's output for each case
tools/corpus.py      runs the corpus against a DLL and compares results
docs/
  formats.md         data file formats (.vcx, .tts, .phm)
  api.md             engine API: exports, parameters, callback, audio
  determinism.md     how to get reproducible output from the original
  linux.md           OpenOrpheus on Linux: installing, using, how it is made
```

## Capturing reference audio

`orpheus_harness` loads a TTS DLL and records its exact output through the callback audio method, with no sound device involved:

```
orpheus_harness --dll orig\A3s.dll --list
orpheus_harness --dll orig\A3s.dll --lang 1 --voice 1 --text "Hello there." --out hello.wav
```

The original seeds its random numbers from the clock. The harness fixes the clock while the channel opens, so captures are repeatable. It also gives the engine a new, empty settings folder for every run, so the output always comes from the factory voice set. The engine rewrites its settings folder every time it starts, and this keeps it away from the real one. See `docs/determinism.md`.

## Extracting a voice's recordings

The natural voices store their speech as ITU-T G.722, one pitch period at a time (`docs/formats.md`). `oo_extract` decodes a voice file with the decompiled decoder, the way the engine does, and writes the voice talent's recordings as one WAV file, about 15 minutes a voice:

```
oo_extract orig\Language\00001\Brad.vcx Brad.wav [--segments Brad.segments.txt]
```

The result belongs to the original product: keep it to yourself (`*.wav` is git-ignored).

## Status

The engine is fully decompiled into portable C, except for the original's licensing, which OpenOrpheus leaves out. `docs/functions.md` lists every function and how it was checked, and `docs/decompilation.md` describes the method.

The reference corpus has 320 cases, which cover every language and parameter. With all the decompiled functions in place, its output matches the original's in every case. The hashes are in `tests/reference.tsv`; see `tests/README.md`. `tests/unit/orig_compare.c` compares the code the corpus can't reach with the original's own code, on random inputs.

The original does its arithmetic on the x87 floating-point unit. The C model of it is verified against the hardware and gives identical results on MSVC x86 and GCC x64, and the C runtime's `exp`, `cos` and `pow` are ported exactly.

## Licence

OpenOrpheus's own code and documents are under the MIT licence (`LICENSE`). Not everything in the repository is OpenOrpheus's own: the numbers and texts taken from the original, its language data and voices, Mandarin's dictionary words (CC BY-SA 4.0), Cantonese's (CC BY 4.0) and the SAPI 5 adapter it builds on are others' work, under their terms. `NOTICE` says which and whose, and `data/NOTICE`, `languages/NOTICE` and `platform/sapi/NOTICE` say more. The NVDA add-on, the SAPI 5 installer and the Linux archive carry the licence and these notices.
