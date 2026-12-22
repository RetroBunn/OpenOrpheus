/*
 * upsample.h - a stream at twice its rate. OpenOrpheus's own, for its 44100 Hz
 * output (src/engine/output.c), which the engine makes at 22050 Hz and doubles.
 */
#ifndef OO_AUDIO_UPSAMPLE_H
#define OO_AUDIO_UPSAMPLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OO_UP2_HALF = 16 }; /* the filter's coefficients, one side of each midpoint */

/* The samples the next ones are made from: the stream comes out OO_UP2_HALF
 * samples (of its own rate) late. */
typedef struct oo_up2 {
    int16_t hist[2 * OO_UP2_HALF];
} oo_up2;

void oo_up2_reset(oo_up2 *u);

/* n samples in, 2n out: each sample as it was, then the midpoint to the next
 * one through a half-band filter (flat to 8 kHz at 44100 Hz, its images 80 dB
 * down above 13 kHz). Integers only, so the same on every compiler. */
void oo_up2_run(oo_up2 *u, const int16_t *in, int32_t n, int16_t *out);

#ifdef __cplusplus
}
#endif

#endif
