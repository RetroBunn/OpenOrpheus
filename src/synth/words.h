/*
 * words.h - the words on their way into positions: their units' durations
 * by rule, at the speech rate, and their intonation contours. Decompiled
 * from A3s.dll 3.06.
 *
 * A word is an oo_synth_part (src/engine/channel.h): its phonemes, the
 * units they become (the voice's SPKR gives each phoneme its units, and
 * each unit an inherent and a minimum duration), and a contour of up to
 * five points from the voice's TSTR or TTON record for its stress or tone.
 */
#ifndef OO_SYNTH_WORDS_H
#define OO_SYNTH_WORDS_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A unit's duration in ms by the duration rules: its minimum, plus a
 * percentage of what its inherent duration (unit[1]) has over its minimum
 * (unit[2]). The percentage starts at 100 and is scaled by the TDUR table
 * `pct` (entries 2 to 25) for the word's stress and place (f08, f04) and
 * the classes of the phoneme at `slot` and those around it, skipping a
 * neighbour flagged 0x1000; an unstressed word takes 90% of the inherent
 * duration and 40% of the minimum. *lengthen carries a phrase's end from one
 * unit to the next; count is the utterance's phonemes so far. (0x234114C0,
 * __cdecl) */
int32_t oo_unit_duration(int32_t stress, int32_t f08, int32_t f04, uint8_t *lengthen, const oo_synth_slot *slot,
                         int32_t count, const int16_t *unit, const int16_t *pct);

/* Fit the word's contour to its duration: when the points take `total` ms
 * of it, the rest comes first (time0); when they take more, the units are
 * stretched by `total` over the duration (at most `limit` percent) if
 * `stretch` is set, and the points scaled to what the duration is then.
 * (0x23410E50) */
void oo_word_fit(oo_synth_part *w, int32_t total, int32_t stretch, int32_t limit);

/* The word's contour from its record (TSTR for its stress, TTON for a
 * tone: a stretch flag, a limit, its kind, then for each starting level a
 * count of points and their rates in cents a millisecond, each to the next
 * level up or down), with the pitch's levels. The last word of a phrase
 * without a tone takes a single point from the tune instead (tunes: the
 * voice's TPIT). (0x23411D10) */
void oo_word_contour(oo_synth_part *w, const oo_pitch_info *tunes, const oo_pitch *pt, const int16_t *rec);

/* The word's units at the speech rate (oo_ms_at_speed; at 100 or below,
 * not the phonemes flagged exactly 0x200), and its contour to the new
 * duration: stretched with it when it grew, else fitted to it.
 * (0x23412010) */
void oo_word_at_speed(oo_synth_part *w, int32_t speed);

/* The next word after `prev`: cleared, its contour starting where the
 * previous one ended, its place taken over. (0x23410E00) */
void oo_word_follow(oo_synth_part *w, const oo_synth_part *prev);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_WORDS_H */
