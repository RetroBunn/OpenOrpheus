/*
 * block.h - synthesising one block: the block generator modes and the
 * state machine that switches between them. Decompiled from A3s.dll 3.06.
 *
 * Modes (channel->mode):
 *   0  sound effect: samples from the effect source at 11025 Hz,
 *      volume applied, resampled to the output rate. Phrase pauses are
 *      played this way too (as silence)
 *   1  speech units, recorded PCM/ADPCM (natural voices)
 *   2  speech units, parametric (encodings 3 and 4): warm-up, then 3
 *   3  speech units, parametric
 *   4  hand-over from mode 3 to a sound effect (3 blocks)
 *   5  synthesis from analysis: warm-up, then 6
 *   6  synthesis from analysis
 *   7  hand-over from mode 6 to a sound effect (3 blocks)
 *   8  synthesis by rule (formant voices)
 *   9  speech units, a compact voice's vocoder frames (recording encoding 7:
 *      OpenOrpheus's own, src/synth/compact.c)
 */
#ifndef OO_ENGINE_BLOCK_H
#define OO_ENGINE_BLOCK_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Synthesise the next block into ch->block and set *count, in the current
 * mode; then run the post-step. (0x23407460) */
void oo_channel_synth_block(oo_channel *ch, oo_synth *s, int32_t *count);

/* After a block: move warm-ups and hand-overs on, and at a unit boundary
 * queue the events there and choose the next mode. (0x23407340) */
void oo_channel_after_block(oo_channel *ch, oo_synth *s);

/* Choose the mode for the voice's synthesis method and recording encoding,
 * or a sound effect if one is waiting. (0x23407030) */
void oo_channel_select_mode(oo_channel *ch, oo_synth *s);

/* Queue the index mark and the balance (as a left/right volume event) set
 * at the synthesiser's current position. (0x23406F70) */
void oo_channel_queue_events(oo_channel *ch, oo_synth *s);

#ifdef __cplusplus
}
#endif

#endif /* OO_ENGINE_BLOCK_H */
