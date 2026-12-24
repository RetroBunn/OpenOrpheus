/*
 * tones.h - the contours of a tone language's words, from targets.
 * OpenOrpheus's own, not in the original.
 *
 * The original's tones (a TTON record, oo_word_contour) step between three
 * levels within the tune's range, which the language's English words share:
 * too narrow for a tone language, and each step ends where it is told,
 * whatever came before it. A record that starts with OO_TONE_TARGETS, which
 * no voice of the original's has, is read here instead: the voice moves
 * towards the tone's target from wherever, and however fast, the word before
 * left it, as speakers do (Xu and Wang 2001; Prom-on, Xu and Thipakorn 2009).
 * Nothing the original can load reaches it, so the exact mode is untouched.
 *
 * The model's answer is linear in the pitch and the speed a word starts
 * with, so a record holds it worked out at five points, each a fifth of the
 * word: the targets' part, and how much is left there of the pitch and of the
 * speed at the start. tools/mandarin.py makes the records (docs/mandarin.md).
 *
 * Integer arithmetic only.
 */
#ifndef OO_SYNTH_TONES_H
#define OO_SYNTH_TONES_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OO_TONE_TARGETS 0x7A01 /* a record's first word: 0 or 1 (stretch) in the original's */

/* A record of targets, the size of the original's (22 words). Pitches are in
 * cents from the middle of the voice's range, speeds in cents a word. */
typedef struct oo_tone_targets {
    int16_t mark;       /* OO_TONE_TARGETS */
    int16_t start;      /* the pitch an utterance that begins with this tone starts at */
    int16_t speed;      /* and its speed there */
    int16_t unused;
    int16_t target[5];  /* at each point, the target's part */
    int16_t pitch[5];   /* thousandths of the starting pitch left there */
    int16_t moving[5];  /* thousandths of the starting speed */
    int16_t unused2[3];
} oo_tone_targets;

#define OO_TONE_QUESTION 0x7A02 /* the first word of the record below */

/* How far a question is above a statement, in the place of a TTON's record 0
 * (a word without a tone takes its contour from TSTR, so nothing else reads
 * it): cents at each tenth of the utterance, its start first. */
typedef struct oo_tone_question {
    int16_t mark;      /* OO_TONE_QUESTION */
    int16_t raise[11];
    int16_t asked;     /* percent of that when the text marks the question: what, who, how */
    int16_t unused[9];
} oo_tone_question;

/* Raise the contours of an utterance's words that have targets, `percent` of
 * the record's: n contours, in order, with their final durations. */
void oo_tone_raise(oo_contour *c, int32_t n, const oo_tone_question *q, int32_t percent);

#define OO_TONE_LAST 0x7A04 /* the first word of the record below (0x7A03 is synth/accents.h's) */

/* The question of a language that raises its last syllable alone, in the same
 * place (Cantonese: docs/cantonese.md): the pitch it ends at, whatever its
 * tone, and how far it is on its way there from the tone's own at each fifth
 * of the word. A question with a word that asks has the tone's own. */
typedef struct oo_tone_last {
    int16_t mark;     /* OO_TONE_LAST */
    int16_t high;     /* cents from the middle of the voice's range */
    int16_t share[5]; /* percent */
    int16_t unused[15];
} oo_tone_last;

/* Take the last of an utterance's words to the record's pitch, if it has a
 * tone: n contours, in order, the pauses' among them. */
void oo_tone_raise_last(oo_contour *c, int32_t n, const oo_tone_last *q);

/* The word's contour from its tone's record, when its units have their final
 * durations (after oo_word_at_speed, at which point it must have no points):
 * five points, a fifth of the word each, so that the tones keep their shapes
 * at any speed. `prev` is the word before, or NULL at an utterance's start. */
void oo_tone_contour(oo_synth_part *w, const oo_synth_part *prev, const oo_tone_targets *rec);

#ifdef __cplusplus
}
#endif

#endif
