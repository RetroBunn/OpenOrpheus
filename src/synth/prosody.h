/*
 * prosody.h - what each block of units needs before its samples are
 * fetched: which unit plays (and which two are blended), the unit's
 * parameters, the pitch, and the level. Decompiled from A3s.dll 3.06.
 *
 * Block modes 1, 2/3 and 5/6 call the first three before every block.
 */
#ifndef OO_SYNTH_PROSODY_H
#define OO_SYNTH_PROSODY_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Move to the next unit of the current position by unit_state; returns
 * unit_index. (0x2340C370) */
int32_t oo_units_choose(oo_synth *s);

/* The block's unit parameters, blended from units a and b, then the pitch
 * (unit_params[OO_UP_PITCH], Hz) and its period (period_us: 10000 at the
 * 32 Hz floor). Returns the period, or at the floor the pitch, as the
 * original leaves them. (0x2340E290) */
int32_t oo_units_params(oo_synth *s);

/* The level for the block: the position's level, moved towards the
 * neighbouring position's in proportion to the time. Returns the level,
 * or exactly at the position's start the position index, as the original
 * leaves eax. (0x2340E490) */
int32_t oo_units_level(oo_synth *s);

/* The pitch's ranges and its sentence state cleared, as each utterance
 * starts (the ratios stay). (0x23410FE0) */
void oo_pitch_reset(oo_pitch *p);

/* What one phrase leaves to the next. OpenOrpheus's own, when the synthesis is
 * not exact (oo_plat_exact_synthesis); in the exact mode these do nothing but
 * oo_pitch_next, which resets the state as the original does. */
typedef struct oo_pitch_memory {
    int32_t question, ending, tune, prev_ending;
} oo_pitch_memory;
void oo_pitch_next(oo_pitch *p);     /* before an utterance's symbols are taken */
void oo_pitch_text_end(oo_pitch *p); /* after the last utterance of a text (OO_SYM_TEXT_END) */
void oo_pitch_forget(oo_pitch *p);   /* speech stopped */
oo_pitch_memory oo_pitch_remember(const oo_pitch *p);
void oo_pitch_recall(oo_pitch *p, const oo_pitch_memory *m);

/* The question kind from the utterance's last symbol, while there is none
 * yet: 2 when the text marked it (marked), else 1 for '?', 0 for '.' or
 * '!'. Returns it. (0x23411040) */
int32_t oo_pitch_question(oo_pitch *p, uint8_t marked, const oo_sym *last);

/* The ending, and the tune, from the utterance's last symbol; a full stop,
 * '!' or '?' ends the question kind. Returns the ending. (0x234110A0) */
int32_t oo_pitch_ending(oo_pitch *p, const oo_sym *last);

/* The tune's pitch: the info pointed at the voice's TPIT record for it
 * (tunes + p->tune), the levels half its range above and below, and the
 * level the utterance starts at (by how it ends, unless the one before
 * ended with 3 or 5: low) given to the first word's contour. (0x234112C0) */
void oo_pitch_tune(oo_pitch *p, const oo_pitch_info *tunes, oo_synth_part *w);

/* The pitch over an utterance of `total` ms: how fast it falls (by the
 * tune's fall over a long one, or for a short one in proportion to its
 * length and 1500 ms), the middle, and the high and low levels around it;
 * halved after an utterance that ended with 3 or 5. (0x23411380) */
void oo_pitch_range(oo_pitch *p, int32_t total);

/* Pitch in Hz, 32 to 640: the contour at t_ms, kept within the speaker's
 * range around a declining middle, in cents scaled by parameter 17, times
 * parameter 1 (the base pitch). (0x23412200) */
int32_t oo_pitch_at(oo_pitch *p, int32_t t_ms, const oo_contour *c, int32_t time_left, int32_t f61AA8,
                    const int32_t *params);

/* a * b / 16384, halving operands larger than 16384 first; when that runs
 * out of bits, +-2^28. (0x23421C40) */
int32_t oo_mul_q14(int32_t a, int32_t b);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_PROSODY_H */
