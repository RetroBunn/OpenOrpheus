/*
 * formant.h - block mode 8, synthesis by rule (the formant voices): the
 * parameters for each block. Decompiled from A3s.dll 3.06.
 *
 * Each block is one pitch period. Its 15 parameter words come from 13
 * tracks (attack, hold, release) and the pitch (src/synth/prosody.c); the
 * voice settings adjust them, and the formant synthesiser
 * (src/synth/fsynth.c) turns them into samples.
 */
#ifndef OO_SYNTH_FORMANT_H
#define OO_SYNTH_FORMANT_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The next block of a formant voice into block[]; *count set to its
 * samples, 0 once the utterance has ended. (0x2340F8C0) */
int32_t oo_formant_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count);

/* OpenOrpheus's own (src/synth/ending.h): a formant voice stops, and starts from
 * silence when it speaks again. What it has left to sound goes into out, when it
 * did not come to its last block. Returns its samples. */
int32_t oo_formant_ending(oo_synth *s, void *unit_synth, int16_t *out);

/* From v0 at t0 to v1 at t1, at time t: linear; or with `curved`, easing
 * out (2x - x^2), or with `late` too, easing in (x^2). (0x234219C0) */
int32_t oo_ramp(int32_t v0, int32_t v1, int32_t t0, int32_t t, int32_t t1, uint8_t curved, uint8_t late);

/* The block's parameters into unit_params, the pitch period and the
 * first and last block flags; 0 when the utterance has ended. (0x2340EC70) */
uint8_t oo_formant_params(oo_synth *s);

/* Synthesise one block from the parameters with the core, after applying
 * the voice settings to them; *count and the result are its samples.
 * Modes 1 to 7 call it too, for voices without units. (0x2340E080) */
int32_t oo_formant_synth(oo_synth *s, void *unit_synth, int16_t *params, uint32_t flags, int16_t *block,
                         int32_t *count);

/* Construct the tracks: no positions around them, attacks and releases
 * of 20 ms, values 250, 500, 1500 and 2500 Hz for the first four and 100
 * for the pitch word, every track attacking. Returns t. (0x23412400; the
 * constructor 0x23412A70 only calls it) */
oo_tracks *oo_tracks_init(oo_tracks *t);

/* Shift the tracks' units on by one: the next unit becomes the current one,
 * which becomes the one before, and `unit` (its record from the voice's
 * SPKR; none for -1) with its duration `end` (us) comes next. The original
 * takes &v->spkr_count0 instead of v. (0x234124E0) */
void oo_tracks_shift(oo_tracks *t, int32_t unit, const oo_voice_header *v, int32_t end);

/* The same with no unit coming next (and 20000 as its duration); 1, and
 * nothing done, when neither a current nor a next unit is left.
 * (0x234125D0) */
uint8_t oo_tracks_shift_end(oo_tracks *t);

/* Plan each track for the current unit: its start and final values from
 * the boundaries with the units around it (the unit with the higher rank
 * decides each), its target, and its attack, hold and release times at the
 * speech rate `speed` (parameter 0); a unit lasts at least one pitch
 * period. (0x23412610) */
void oo_tracks_plan(oo_tracks *t, int32_t period_us, int32_t speed);

/* A duration in ms at the speech rate: as it is at 100; below it, 100/speed
 * times as long (0 at speed 0); above it, ms * 8500 / (ms * (speed - 100) +
 * 8500), which shortens long durations more. (0x23421BD0) */
int32_t oo_ms_at_speed(int32_t ms, int32_t speed);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_FORMANT_H */
