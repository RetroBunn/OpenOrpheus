/* Block modes 2 to 4: speech from units in the parametric encodings 3 and 4. */
#ifndef OO_SYNTH_PARAMETRIC_H
#define OO_SYNTH_PARAMETRIC_H

#include <stdint.h>

#include "engine/channel.h"

/* One block from parametric units: the next unit chosen (its parameters
 * blended and its level found), then, three blocks later through the
 * histories, the frames of the units since the last decoded and the
 * block's own decoded (src/synth/lpc.c) and resampled; or, when the voice
 * or the position has no units for it, the formant synthesiser. Scaled to
 * the level. Modes 2 (repeated, as a warm-up) and 3. A3s.dll 0x2340FF40. */
void oo_parametric_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate);

/* Mode 4, the hand-over to a sound effect: no next unit, and every frame
 * the decoder's frame before. A3s.dll 0x234104F0. */
void oo_parametric_handover(oo_synth *s, int16_t *block, int32_t *count, int32_t rate);

#endif
