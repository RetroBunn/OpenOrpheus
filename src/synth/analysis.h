/* Synthesis from analysis: block modes 5 and 6, and the hand-over (mode 7). */
#ifndef OO_SYNTH_ANALYSIS_H
#define OO_SYNTH_ANALYSIS_H

#include <stdint.h>

#include "engine/channel.h"

/* One block of synthesis from analysis: the next unit chosen (its
 * parameters blended and its level found), then the formant synthesiser
 * run for one pitch period on the parameters three blocks back, filtered
 * when the voice asks, and scaled to the level. A3s.dll 0x23410870. */
void oo_analysis_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate);

/* The same without choosing a next unit: the hand-over to a sound effect
 * plays out what the histories hold. A3s.dll 0x23410AE0. */
void oo_analysis_handover(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate);

#endif
