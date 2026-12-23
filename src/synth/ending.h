/*
 * ending.h - how speech ends, when the synthesis is not exact
 * (oo_plat_exact_synthesis). OpenOrpheus's own.
 *
 * The original stops a voice from one sample to the next when a pause, a sound
 * effect or the utterance's end follows: a click after nearly everything it says.
 * A natural voice's block keeps back its last part to join it to the next block,
 * and with no next block that part is lost. A formant voice's last block rings on
 * for 20 ms, but its sound still stands far from 0 there, and the original goes to
 * 0 in one step; and where the last period comes out a little longer than the
 * pitch says, the original has passed the end before it makes that block at all.
 *
 * Here what a voice still has to sound is taken as it stops, brought down to 0,
 * and added to the samples that follow. The pause after it is as long as before
 * and the index marks stay in their places; only where the utterance ends before
 * the sound does is it longer, by what is left (some milliseconds).
 */
#ifndef OO_SYNTH_ENDING_H
#define OO_SYNTH_ENDING_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* An utterance starts: nothing left to sound. */
void oo_ending_start(oo_synth *s);

/* Speech in block mode `mode` has just stopped: take what it has left. */
void oo_ending_take(oo_synth *s, void *unit_synth, int32_t mode);

/* Add what is left to a block of n samples. */
void oo_ending_add(oo_synth *s, int16_t *block, int32_t n);

/* The utterance is over: the next part of what is left as a block of its own.
 * Returns its samples, 0 when nothing is left. */
int32_t oo_ending_rest(oo_synth *s, int16_t *block);

/* Bring n samples down to 0, slowly at both ends. */
void oo_ending_fade(int16_t *x, int32_t n);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_ENDING_H */
