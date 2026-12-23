/* The compact voices (block mode 9). OpenOrpheus's own, not the original's. */
#ifndef OO_SYNTH_COMPACT_H
#define OO_SYNTH_COMPACT_H

#include <stdint.h>

#include "engine/channel.h"
#include "synth/hmm.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One block of a compact voice: one pitch period at the engine's pitch and
 * level, its frame's response to the period's pulse and noise overlap-added,
 * resampled to the output rate (src/synth/compact.c). first: the first block
 * after silence. */
void oo_compact_block(oo_synth *s, int16_t *block, int32_t *count, uint8_t first);

/* An utterance starts: a compact voice makes its tracks again, as its first
 * block comes (any voice: it only marks them out of date). */
void oo_compact_new_utterance(oo_synth *s);

/* A compact voice stops: its last periods' ringing, down to 0, into out (at the
 * output rate; src/synth/ending.h). Returns its samples. */
int32_t oo_compact_ending(oo_synth *s, int16_t *out);

/* Lets go of a compact voice's tracks (the synthesiser's destructor). */
void oo_compact_free(oo_synth *s);

#ifdef __cplusplus
}
#endif

#endif
