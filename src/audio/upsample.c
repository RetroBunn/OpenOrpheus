/*
 * upsample.c - a stream at twice its rate. See upsample.h. OpenOrpheus's own.
 */
#include "audio/upsample.h"

#include <string.h>

/* The midpoint's coefficients, from the sample either side outwards: a sinc at
 * half-sample offsets under a Kaiser window (beta 8), in 1/32768, summing to
 * 16384 so that the two sides make 1. */
static const int32_t k_half[OO_UP2_HALF] = {20785, -6728, 3806, -2487, 1715, -1203, 844, -583,
                                            394,   -258,  161,  -96,   53,   -26,   11,  -4};

void oo_up2_reset(oo_up2 *u)
{
    memset(u->hist, 0, sizeof u->hist);
}

/* acc / 32768, rounded half away from zero, within 16 bits */
static int16_t scaled(int64_t acc)
{
    const int64_t q = acc >= 0 ? (acc + 16384) / 32768 : -((-acc + 16384) / 32768);
    return (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q);
}

void oo_up2_run(oo_up2 *u, const int16_t *in, int32_t n, int16_t *out)
{
    enum { K = OO_UP2_HALF };
    int32_t i, k;
    for (i = 0; i < n; ++i) {
        int64_t acc = 0;
        memmove(u->hist, u->hist + 1, (2 * K - 1) * sizeof u->hist[0]);
        u->hist[2 * K - 1] = in[i];
        /* hist[K - 1] is the sample whose midpoint to the next is made */
        for (k = 0; k < K; ++k)
            acc += (int64_t)k_half[k] * ((int32_t)u->hist[K - 1 - k] + (int32_t)u->hist[K + k]);
        out[2 * i] = u->hist[K - 1];
        out[2 * i + 1] = scaled(acc);
    }
}
