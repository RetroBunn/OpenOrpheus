/*
 * cursor.h - the synthesiser's cursor: the start of an utterance's
 * synthesis, and the step from unit to unit and from position to position,
 * with each position's timing and the stretch of its units that a seek goes
 * through. Decompiled from A3s.dll 3.06.
 *
 * A position's units are its parts: part[k] the unit, part[10 + k] its
 * duration in ms. The formant voices' tracks follow them, a unit at a time
 * (src/synth/formant.c); the natural voices' recorded units are chosen from
 * the seek set up here (src/synth/prosody.c).
 */
#ifndef OO_SYNTH_CURSOR_H
#define OO_SYNTH_CURSOR_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Set up the synthesis of the utterance just prepared: the cursor on its
 * first position (positions[2]) with its timing and seek, the tracks on
 * its first two units, the units' resampler for the voice's rate, and the
 * filters' and histories' state cleared. (0x2340FA30) */
void oo_synth_start(oo_synth *s);

/* After a block: once the current unit's time is up, on to the next unit,
 * and after a position's last unit to the next position. At the end of the
 * utterance the cursor goes one past its last position (state61B2C 1),
 * then the utterance ends (2). The tracks are planned for the current unit
 * every time. 1 when the cursor has moved to another position.
 * (0x2340FCA0) */
uint8_t oo_synth_step(oo_synth *s);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_CURSOR_H */
