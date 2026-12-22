# Hindi

Hindi (`00091`) is OpenOrpheus's own language. Meridian One had Hindi, with a voice called Raaj, as a language of
Orpheus 3.03, and removed it in later versions; the engine's own list of language names still has it (`L00091`),
but Orpheus 3.06 has no Hindi, and no installer of 3.03 has surfaced (those of 3.05 and 3.06 are archived).
Nothing of it is reconstructed from an Orpheus release: what is here is built from published research, named
below with what each source settles. Like Meridian One's, it is not built on UK English: it is on US English, whose
rules read the words in Latin letters (the user's choice).

It has two formant voices, Raaj and Priya, and its rules and voices are written by one tool:

    python tools/hindi.py write

which puts Hindi's parts into `languages/00091` (the Devanagari characters, the rules that read them, the
syllables, the stress, the words' classes, the numbers) and makes both voices in `data/Language/00091` from US
English's formant voice, Synthetic Dave, with Hindi's melody. Everything else in `languages/00091` is US English's,
as the Hindi voices' English is. The tables in the tool
hold every number taken from a source, each with its source beside it; change a table and write again.

## The sources

Each kind of number has one source, named before its numbers were read. A second source fills only what the first
does not give, and what crosses from one speaker's measurements to another voice is a ratio, never a value.

| What | Source | Used for |
|------|--------|----------|
| Reading the schwa | Choudhury, M. (2003). "Rule based grapheme to phoneme mapping for Hindi speech synthesis", IIT Kharagpur, sections 3 to 5 | which consonants say their inherent vowel; the anusvara and chandrabindu; syllables |
| The schwa, checked | McGregor's Oxford Hindi-English Dictionary, 34,968 words as transcribed by Arora, Gessler and Schneider (2020), "Supervised grapheme-to-phoneme conversion of orthographic schwas in Hindi and Punjabi", ACL; word frequencies from the same repository | a measure, and, where Wiktionary agrees, the exceptions' schwas; not kept here |
| The phonemes | Ohala, M. and Ohala, J. J. (1992). "Phonetic universals and Hindi segment duration", ICSLP 92, Table 1 | the inventory |
| Vowel lengths | the same, p. 831 | short vowels 75.3 ms, long 181.9, a ratio of 1:2.4 |
| The vowels | Yadav, R. "Acoustic space of Hindi vowels", Interdisciplinary Journal of Linguistics 3, University of Kashmir, p. 162 | F1 and F2 of the ten vowels: five men (Raaj) and five women (Priya) from Delhi |
| The consonants | Agrawal, S. S. and Stevens, K. N. (1992). "Towards synthesis of Hindi consonants using KLSYN88", ICSLP 92 | each place's formants at the vowel (Table II); l, r, v, y, m, n (Table III); breathy release (section IV) |
| The numbers | McGregor, R. S. (1987). Outline of Hindi Grammar, pp. 61-62, as Wikipedia's "Hindustani numerals" gives them | 0 to 99, and the places' names; above the crores, its table's "_ karōṛ" column (10⁹ sau karōṛ, 10¹⁰ ēk hazār karōṛ, 10¹² ēk lākh karōṛ, 10¹⁴ ēk karōṛ karōṛ) |
| Negative numbers | Unicode CLDR's Hindi spell-out rules (`common/rbnf/hi.xml`): `-x: ऋण >>` | ऋण before the number |
| ə beside h | Wikipedia's "Hindustani phonology" | ə said ɛ in /əɦə/, Delhi's standard |
| Stress | Kelkar (1968) and Mehrotra (1965), as the review "A systematic review of Hindi prosody" (arXiv 1705.03247) gives them | syllable weight decides it |
| Retroflex stops | Agrawal, S. S., Bansal, S. and Sinha, S. (2019). "Comparative acoustic-phonetic analysis of retroflex consonants of some Indian languages", ICA 2019, Table 2 (Hindi, fifty speakers) | F3 at the end of the vowel before them: 641 Hz above F2, in /aa/ |
| Exceptions | McGregor's dictionary (above) and Wiktionary's Hindi pronunciations, where they agree | the schwas of the words the rules read otherwise |
| Ordinals | McGregor (1987), as Wikipedia's "Hindustani grammar" gives them | pahlaa, duusraa, tiisraa, cauthaa, chaThaa; the others with -vaa |
| Clock time | Wiktionary: बजे ("o'clock", दो बजे), बजकर (बजना's conjunctive participle), सेकंड (the second of time) | 10:00 दस बजे, 10:30 दस बजकर तीस मिनट, 10:30:45 ... पैंतालीस सेकंड |
| Money | Wiktionary: रुपया and पैसा (nouns in -आ, रुपये and पैसे after any number but one); डॉलर, यूरो, पाउंड, सेंट (masculine, declined as `<M>`: the same after any number); पेनी and पेन्स as the translations of penny and pence. NVDA's Hindi symbol names (from CLDR) are the same | ₹, $, € and £ before a number, the hundredths after a point |
| Fractions | The Central Hindi Directorate's *Devanagari lipi tatha Hindi vartani ka manakikaran* (2024), 4.3 and 4.4; Wiktionary's सवा, साढ़े, पौने, पौन, डेढ़, ढाई, चौथाई, आधा, with their senses for the clock | ½ ¼ ¾ alone and after a whole number; the quarter hours |
| Dates and years | Unicode CLDR's Hindi date patterns (`common/main/hi.xml`: short d/M/yy, long d MMMM y) and month names; its spell-out rules (`common/rbnf/hi.xml`), whose `%spellout-numbering-year` is the plain number | 15/08/2024 पंद्रह अगस्त दो हज़ार चौबीस; years as numbers |
| Units | Unicode CLDR's Hindi units (`common/main/hi.xml`): their long names, and their short and narrow forms (कि॰ग्रा॰, सें॰मी॰, मिमी...); the SI's symbols, the same in every language (BIPM's SI Brochure) | a unit after a number |
| Signs | Unicode CLDR's Hindi annotations (`common/annotations/hi.xml`): = बराबर, + प्लस चिह्न, × गुणा का चिह्न, ÷ भाग चिह्न, ° डिग्री, & among whose words is और; Wiktionary's गुणा and भाग, the math's | the signs between numbers |
| Abbreviations | Wiktionary's Hindi abbreviations and initialisms with one expansion that is not a dictionary's label; English Wikipedia's "Indian rupee sign" for रु (banks replaced "(रु) in their Hindi documents"); the Central Hindi Directorate's *Devanagari lipi tatha Hindi vartani ka manakikaran* (2024), 3.16.2, for the abbreviation sign ॰ | the months, उ॰प्र॰, विवि, ज॰ने॰वि॰, किमी, डॉ, ई॰पू॰, रु |
| The signs' names | Wiktionary: हलंत, बिंदु, चंद्रबिंदु, नुक़्ता, विसर्ग, each as the name of its sign; NVDA's Hindi character descriptions use the same | a sign typed or read alone |
| The melody | Patil, Kentner, Gollrad, Kügler, Féry and Vasishth (2008). "Focus, word order and intonation in Hindi", Journal of South Asian Linguistics 1, pp. 55-72, after Moore (1965) and Harnsberger (1994) | each content word rises, the last falls; 420 cents (59 Hz at a 274 Hz peak, twenty women from Delhi) |

## Reading the spelling

Every consonant letter carries a vowel, the schwa, which a vowel sign replaces and a virama takes away. Whether a
bare consonant says it is the main problem of reading Hindi: कमल is kəməl, but कमला is kəmlaː. The rules are
Choudhury's (in `tools/hindi.py`, `consonant_rules`): before a conjunct and before an independent vowel the schwa is
said; ya after a high vowel says it; ya, ra, la and va after a virama say it; a word's first consonant says it and
its last does not; and otherwise, from left to right, a consonant after one that says its vowel drops its own, and
the one after that says it again. The engine's rules see the text, not what earlier rules made of it, so that last
step is written out: a consonant's left context is the run of bare consonants before it, and the run's length and
what stands before it decide.

To that, as Choudhury's own morphology section and McGregor's transcriptions show it needs:

- endings read as suffixes, the stem before them as a word: ना, ने, ता, ते, कर, पन, करण (समझना is səmədʒʱnaː, not
  səmdʒʱənaː); not नी and ती, which the dictionary shows end Persian nouns more often than verbs;
- no vowel after a final cluster with ra, or with va after ra: क्षेत्र, मित्र, पूर्व;
- an anusvara before a stop, after a short vowel or a schwa, is that stop's nasal, a consonant, as Choudhury reads
  it; after a long vowel it nasalises the vowel (बांधना).

Against McGregor's 34,968 words the schwas agree in 95.5% of them, and in 98.6% weighted by how often the words are
used. (Arora and others measured Wiktionary's Hindi rules at 94% on the same words.)

What is left is mostly where McGregor gives the formal pronunciation and Hindi as it is spoken differs: his final
clusters (शहर śahr, महल mahl, तहत taht), where speech, and Wiktionary's pronunciations, put a vowel, as the rules do;
and Sanskrit words he gives every schwa (उदाहरण udāharaṇ, वितरण vitaraṇ, कृपया kr̥payā), where Wiktionary drops one,
as the rules do. So a word is an exception only where both McGregor and Wiktionary differ from the rules, the same
way: of the 164 commonest words where McGregor differs only in the schwas, Wiktionary has 28, and seven agree with
him against the rules (पर्यावरण, मुसलमान, प्रगति, असमय, हवलदार, असहयोग, परगना); they are read as both give them.

Beside h, ə is said ɛ where the spelling has it on both sides of h, though the second may have been dropped:
बहन bɛɦɛn, कहना kɛɦnaː, यह jɛɦ; not कहानी, बाहर. The danda (।) ends a sentence, Devanagari's digits are digits, and
ज्ञ is said gya.

## The voices

Both voices are US English's Synthetic Dave with Hindi's 59 phonemes added: each a copy of the US phoneme nearest
it, then given Hindi's sound, so that changing a Hindi sound never changes the voices' English.

- The vowels: F1 and F2 as Yadav measured them, Raaj's the men's, Priya's the women's, each from a US vowel without
  an r (ā from the ɑ of POT: CAR's ends in American English's r, which made राज "raarj"). Long vowels keep the length
  of the US long vowel each starts from; short ones are 1/2.4 of the long ones. e and o are monophthongs.
- Nasal vowels: the vowel with its first formant's band 8 lower, so that the nasal band stands out, as in the nasal
  consonants.
- Stops: plain (the US stops without aspiration, as in "spill"), aspirated, voiced with voicing through the closure,
  and breathy: the voiced stop, then its aspirated stop's aspiration half voiced, as Agrawal and Stevens describe it.
  Each place's stops, affricates and nasals point at Agrawal and Stevens's formants, their base set so that the
  boundary with /a/ comes out there. Before a retroflex stop a vowel's F3 comes down toward its F2 (Agrawal, Bansal
  and Sinha 2019: in /aa/ 641 Hz above it, at the vowel's end), so the retroflex stops' closure has F3 at their F2,
  1800, and 641 (2441 for Raaj), and their release Agrawal and Stevens's 2700.
- l, r, v (ʋ), y, m and n have Agrawal and Stevens's formants; r is a short tap. h is half voiced (ɦ).
- Priya's other formants, her English ones and the consonants' (whose sources measured men), are Raaj's scaled:
  F1 and F2 by the medians of the women's to the men's in Yadav's ten vowels (1.099 and 1.131), F3, which Yadav does
  not measure, by the ratio of the engine's own second voices (1.077).
- Raaj's pitch is the formant voices' 100 Hz, Priya's 175 Hz, the other female formant voices'.

## Stress and melody

A syllable with a long vowel or closed by a consonant is heavy, and Hindi's stress, which is weak, goes by weight
(Kelkar, Mehrotra). Their rule, the heaviest syllable and the rightmost of equals but not the last, needs the whole
word, which the rules' contexts cannot hold: the first heavy syllable is stressed, or the first syllable when none
is heavy. They give the same on भारत, विशाल, हिंदी, अनेक and कमल.

Every account of Hindi intonation (Moore, Harnsberger, Patil and others) agrees that each content word but the last
rises, from low at its start to high at its right edge, and that the last falls. So:

- the function words (postpositions, the forms of "to be", conjunctions, particles: का, की, के, को, में, से, है...)
  are written unstressed and tagged as such, and carry the phrase's rise on to high and stay there;
- every other word rises from low to high, at a cent a millisecond;
- the last accented word falls, and a statement's last word falls to low; a phrase before a comma ends high; a
  question rises at its end (H%), but one that begins with a question word (कौन, कहाँ, कब, क्यों, कैसे, कितना,
  किस..., and क्या before a verb: क्या हुआ) falls as a statement does, as Moore heard them (Patil and others, note 1)
  and as the engine does with English's (the word's class, q). क्या before anything else asks a yes or no question
  (क्या आप आएँगे), which rises. The engine looks at a question's first word, so a question word later in it (आप कहाँ
  रहते हैं) leaves the question rising.

The voices' prosody tables (`TSTR`, `TPIT`, `docs/formats.md`) hold this. The engine narrows the range as an
utterance goes on, and a short word's rise does not reach its top, so the range is set to what gives Patil's rise:
950 cents makes Priya's rises over each phrase but the last of ten statements 415 cents on average (420 in Patil).
A question's last word goes as far as the US voice's questions, 800 cents over the middle from low, with a range of
its own.

## Numbers

Numbers are always read in Hindi, whatever text is around them. 0 to 99 are each a word of their own; above them a
number is read in India's groups from the right: the last two digits, the hundreds, then two digits each of
thousands (हज़ार), lakhs (लाख) and crores (करोड़). Above them the crores are counted as any number is: 140 crore is एक
सौ चालीस करोड़, 10,000 crore दस हज़ार करोड़, 1,00,000 crore एक लाख करोड़, 10¹⁴ एक करोड़ करोड़, up to sixteen digits.
1,23,456 is एक लाख तेईस हज़ार चार सौ छप्पन. Commas may be India's (1,23,456, up to fourteen digits) or the West's
(123,456, up to six digits). A decimal point is दशमलव and the digits after it are read one by one; % is प्रतिशत. A
minus before a number, after a space or at the start, is ऋण: -5 ऋण पाँच (the minus sign − too); 5-6 and COVID-19 keep
their hyphen as it was.

- Ordinals: 1ला, 2रा, 3रा, 4था and 6ठा (and their -ी and -े forms) are पहला, दूसरा, तीसरा, चौथा, छठा; any other
  number with -वाँ, -वीं, -वें is the number and the ending as one word (5वाँ पाँचवाँ, 21वीं इक्कीसवीं).
- Clock time: 10:00 is दस बजे, 10:20 दस बजकर बीस मिनट, 10:30:45 दस बजकर तीस मिनट पैंतालीस सेकंड, and the quarter
  hours as Hindi's standard gives them (4.4): 1:15 सवा बजे, 2:15 सवा दो बजे, 1:30 डेढ़ बजे, 2:30 ढाई बजे, 10:30 साढ़े दस
  बजे, 1:45 पौने दो बजे, 12:45 पौन बजे.
- Fractions (the standard, 4.3): ½ or 1/2 आधा, ¼ or 1/4 एक चौथाई, ¾ or 3/4 पौन, and after a whole number of 1 to 99
  (2½, 2 ½, 2 1/2) said with it: 1½ डेढ़, 2½ ढाई, 3½ साढ़े तीन, 1¼ सवा, 2¼ सवा दो, 1¾ पौने दो. 1/2 as a date's part
  (1/2/2024, 15/1/2) is read as its numbers.
- Money: ₹, $, € or £ before a number is its currency after it, ₹1 एक रुपया, ₹500 पाँच सौ रुपये, $5 पाँच डॉलर, €100 एक
  सौ यूरो, and two digits after a point are its hundredths: ₹10.50 दस रुपये पचास पैसे, ₹1.01 एक रुपया एक पैसा,
  $1,250.75 एक हज़ार दो सौ पचास डॉलर पचहत्तर सेंट, £2.50 दो पाउंड पचास पेन्स, £0.01 एक पेनी. Hundredths of 00 are not
  said (₹10.00 दस रुपये), nor is a whole of 0 before them ($0.99 निन्यानवे सेंट). Other than two digits after the
  point are decimals, the currency after them: $2.5 दो दशमलव पाँच डॉलर. The sign after a number (5$, 5 €) or
  alone, typed too, is its name. NVDA, at its default punctuation level, says ₹ itself before it reaches the engine,
  as भारतीय रुपया, from its Hindi symbols; $, € and £ it leaves to the engine.
- Years are read as the numbers they are, as CLDR's Hindi spell-out rules read them (their rules for years are the
  plain number's): 2024 दो हज़ार चौबीस, 1999 एक हज़ार नौ सौ निन्यानवे, though speakers also say उन्नीस सौ निन्यानवे.
- Dates: a day, month and year of two or four digits with slashes or hyphens, CLDR's short pattern d/M/yy, are read
  as its long one, d MMMM y, the month by its name: 15/08/2024 पंद्रह अगस्त दो हज़ार चौबीस, 26-1-1950 छब्बीस जनवरी एक
  हज़ार नौ सौ पचास. A date in another order (2024-08-15) or without its year (15/08) is read as its numbers.

A digit the number rules do not reach is said by its Hindi name too: typed, as a screen reader speaks a character
it is given with the spelling parameter (2) on, which leaves out the stage the numbers are read in; with parameter
16 (Anomalies) off, when 25 is दो पाँच, digit by digit; or before a letter, 4G चार जी. Devanagari's digits (५) are
read as the same digits. Ordinals written with English endings (1st, 2nd, 25th) are read in English, as US English
reads them.

## Abbreviations

An abbreviation is read as what it stands for, written with the abbreviation sign after each part (उ॰प्र॰), as
Hindi's standard has it, or with full stops (उ.प्र.), and some bare, as Wiktionary gives them: डॉ डॉक्टर, उप्र and उ॰प्र॰
उत्तर प्रदेश, विवि विश्वविद्यालय, ज॰ने॰वि॰ जवाहरलाल नेहरू विश्वविद्यालय, किमी and कि॰मी॰ किलोमीटर, ई॰पू॰ ईसा पूर्व, and the
months जन॰ जनवरी, फ़र॰ फ़रवरी, अग॰ अगस्त, जुल॰ जुलाई, सित॰ सितंबर, अक्टू॰ अक्टूबर, नव॰ नवंबर, दिस॰ दिसंबर. A month's with a
full stop is read so only beside a number (15 जन. 2024), as जन and नव are words too. रु before a number, with a full
stop, the sign or neither, is the rupee's sign: रु॰ 500 पाँच सौ रुपये, रु.1,250.50 एक हज़ार दो सौ पचास रुपये पचास पैसे.

A full stop followed by a space ends the clause, in every language (US English's "Dr. Smith" too): डॉ. शर्मा is
डॉक्टर with a pause before शर्मा, and रु. 500 is रुपये, then पाँच सौ. Written with the abbreviation sign, or without the
space, they are read as one.

## Units and signs

After a number, a unit is read by its Hindi name, CLDR's: the SI's symbols of more than one letter (5 km पाँच
किलोमीटर, 10 kg, 15 cm, 5 mm, 500 mg, 250 ml, 60 km/h किलोमीटर प्रति घंटा), the degrees (25°C पच्चीस डिग्री सेल्सियस, 98°F
डिग्री फ़ेरनहाइट, 30° तीस डिग्री), and CLDR's Hindi short forms (5 कि॰ग्रा॰, 10 सें॰मी॰, 500 ग्रा॰, 2 ली॰, 100 मी, 5 मि॰, 30
से॰, 1 घं॰ एक घंटा, 3 घं॰ तीन घंटे, 25°से॰). Those of more than one part (कि॰ग्रा॰, कि.ग्रा., किग्रा, मि॰ली॰, मि॰ ली॰) are
read anywhere, like the abbreviations; मिमी only after a number, as it is a name too; से and ली, CLDR's narrow
seconds and litres, are left as the words they are (from, took).

Between numbers, + is प्लस, × गुणा and ÷ भाग: 2 + 2 = 4 दो प्लस दो बराबर चार. = is बराबर anywhere, and & between spaces
और (राम & श्याम); R&D and AT&T stay as US English reads them.

## Signs on their own

A screen reader speaks each typed character alone. The vowel signs say their vowels (ा is आ); the signs that have no
sound of their own say their names: ् हलंत, ं बिंदु, ँ चंद्रबिंदु, ़ नुक़्ता, ः विसर्ग. In a word they are read as
before.

## What it does not do

- A question word after a question's first word leaves the question rising (above).
- A date in another order than CLDR's (2024-08-15), or without its year, is read as its numbers.
- Units of one letter (5 g, 5 m, 5 L) are read as their letters, as 5G and 5L are other things; @ and # as US
  English reads them; a minus between numbers (5 - 3) is not said.
- Other fractions (2/3, 5/8) are read as their two numbers; no source found gives बटा or the like.
- An hour after 12 is said as it is written (13:30 साढ़े तेरह बजे), not as the afternoon's.
- Abbreviations no source gives (प्रो., पृ., पं.) are read as they are written.
- Numbers of more than sixteen digits, or more than fourteen with India's commas, or more than six with the West's.
- Hindi written in Latin letters (Hinglish) is read as English, as it is spelled.
