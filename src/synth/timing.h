/*
 * timing.h - the synthesiser's time accounting.
 * Decompiled from A3s.dll 3.06.
 */
#ifndef OO_SYNTH_TIMING_H
#define OO_SYNTH_TIMING_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Account for n more samples: advance the three sample counters, convert
 * them to microseconds, and count down the duration counter at the
 * cursor's time ratio. Called after every synthesised block. (0x2340DE40) */
void oo_synth_advance(oo_synth *s, int32_t n);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_TIMING_H */
