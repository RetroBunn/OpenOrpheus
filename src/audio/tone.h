/*
 * tone.h - the bass and treble controls applied to every output block.
 *
 * Two biquad sections: a treble shelf near the top of the band (normalised
 * to unity at 1 kHz) and a bass shelf at 0 Hz (normalised at 2 kHz). The
 * settings are the Bass Lift and High Lift parameters, -100..100.
 * Decompiled from A3s.dll 3.06. In the original the pair lives at +0xB0
 * in the channel object.
 */
#ifndef OO_AUDIO_TONE_H
#define OO_AUDIO_TONE_H

#include <stdint.h>

#include "audio/biquad.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct oo_tone {
    oo_biquad treble; /* channel +0xB0 */
    oo_biquad bass;   /* channel +0x128 */
} oo_tone;

/* Redesign both sections for the given settings and sample rate. (0x23401860) */
void oo_tone_set(oo_tone *t, int bass, int treble, int rate);

/* Filter a block in place through treble, then bass. (0x234019F0) */
void oo_tone_run(oo_tone *t, int16_t *buf, int16_t n);

#ifdef __cplusplus
}
#endif

#endif /* OO_AUDIO_TONE_H */
