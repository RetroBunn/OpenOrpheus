/*
 * accents.h - Swedish's and Norwegian's two word accents. OpenOrpheus's own,
 * not in the original.
 *
 * The original gave a syllable its contour from its stress mark alone, so
 * that Swedish's accents 1 and 2 (anden the duck, anden the spirit) sounded
 * the same. In a voice whose TTON starts with OO_ACCENTS, which none of the
 * original's does, each syllable takes its contour from the record of its
 * place in the word's accent instead, timed from the start of its vowel, as
 * the accents are (Bruce 1977; Fant and Kruckenberg 2002, 2004). Nothing the
 * original can load reaches it, so the exact mode is untouched.
 *
 * The rules say which accent a word has by the marks after its main stress:
 * a ')' (3 in the prosody), which nothing else in Swedish uses, is a weak
 * syllable with accent 2's second peak, and a '(' (2) with no ')' the last
 * part of a compound, which has the peak there. A word with neither has
 * accent 1. tools/swedish.py makes the records (docs/languages.md).
 *
 * East Norwegian has them otherwise: accent 1 is a low, accent 2 a high and a
 * fall to that low, and in both the pitch then stays low and rises on the
 * word's last syllable, as measured from speakers of the Oslo area (NB Tale).
 * Record 0 of such a voice has a count of 1, and its places are the second
 * list below. Its compounds can have either accent: a lesser stress marked 4
 * is a '(' that leaves the word accent 1. tools/norwegian.py makes them.
 *
 * Integer arithmetic only.
 */
#ifndef OO_SYNTH_ACCENTS_H
#define OO_SYNTH_ACCENTS_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OO_ACCENTS 0x7A03 /* the first word of TTON's record 0, and of each record below */

/* A syllable's place in its word's accent. */
enum {
    OO_ACCENT_WEAK,    /* weak, before the main stress or in a word without one */
    OO_ACCENT_ONE,     /* the main stress of accent 1: a low, then a rise */
    OO_ACCENT_TWO,     /* of accent 2: a high, then a fall */
    OO_ACCENT_BETWEEN, /* between accent 2's fall and its peak */
    OO_ACCENT_PEAK,    /* accent 2's second peak */
    OO_ACCENT_AFTER,   /* after the accent */
    OO_ACCENT_PLACES
};

/* And in an East Norwegian voice's. */
enum {
    OO_ACCENT_EAST_WEAK,    /* before the main stress, or in a word without one */
    OO_ACCENT_EAST_ONE,     /* accent 1's main stress, with syllables after it: the low */
    OO_ACCENT_EAST_TWO,     /* accent 2's: a high, then a fall */
    OO_ACCENT_EAST_LOW_ONE, /* between accent 1's main stress and the word's last syllable */
    OO_ACCENT_EAST_LOW_TWO, /* and accent 2's */
    OO_ACCENT_EAST_END_ONE, /* the last syllable, accent 1: the rise */
    OO_ACCENT_EAST_END_TWO, /* and accent 2 */
    OO_ACCENT_EAST_ALONE,   /* a main stress on the last syllable, which has the whole of accent 1 */
    OO_ACCENT_EAST_PLACES
};

/* How strong the word is: marked 1, marked A, or the utterance's last word,
 * which has the sentence's accent. */
#define OO_ACCENT_STRENGTHS 3

/* A record, the size of the original's (22 words): TTON's record
 * 1 + strength * places + place. */
typedef struct oo_accent_rec {
    int16_t mark;     /* OO_ACCENTS */
    int16_t count;    /* its points, 1 to 5; in record 0, 1 for East Norwegian's places */
    int16_t at[5];    /* where: thousandths from the vowel's start to the last voiced sound's end, the last 1000 */
    int16_t cents[5]; /* and their pitch, from the middle of the voice's range */
    int16_t unused[10];
} oo_accent_rec;

/* The record of the syllable that starts at slots[at], or NULL when the voice
 * has none. `last` says whether its word is the utterance's last. The slot
 * before a word, and the one after, have a flag of 0xC000. */
const oo_accent_rec *oo_accent_choose(const uint8_t *tton, const oo_synth_slot *slots, int32_t at, int last);

/* The syllable's contour from its record, when its units have their final
 * durations (after oo_word_at_speed, at which point it must have no points).
 * `prev` is the syllable before, or NULL at an utterance's start; `final` the
 * pitch the tune ends at, for an utterance's last syllable, or NULL. */
void oo_accent_contour(oo_synth_part *w, const oo_synth_part *prev, const oo_accent_rec *rec, const int16_t *final);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_ACCENTS_H */
