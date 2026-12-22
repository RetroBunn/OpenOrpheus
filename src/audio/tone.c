/* tone.c - bass and treble controls. See tone.h. Decompiled from A3s.dll 3.06. */
#include "audio/tone.h"

#include "common/coverage.h"
#include "common/intops.h"

static int clamp100(int v) { return v < -100 ? -100 : v > 100 ? 100 : v; }

/* A3s.dll 0x23401860. The original reads bass and treble from the voice
 * parameter block (+0x28 and +0x2C, parameters 10 and 11). */
void oo_tone_set(oo_tone *t, int bass, int treble, int rate)
{
    OO_COVER("tone_set");
    int32_t half = oo_sar32(rate, 1);
    int32_t lim = -half;
    int32_t mid, lo_span, hi_span;

    if (lim > -5000) lim = -5000;
    mid = oo_sar32(lim - 500, 1);
    treble = clamp100(treble);
    bass = clamp100(bass);
    lo_span = -500 - mid;
    hi_span = lim - mid;

    if (rate > 12000) {
        int32_t f = half * 80 / 100;
        oo_biquad_design(&t->treble, 2, f, mid + lo_span * treble / 100, 2, f, mid + hi_span * treble / 100, rate);
    } else {
        oo_biquad_design(&t->treble, 1, half, mid + lo_span * treble / 100, 1, half, mid + hi_span * treble / 100,
                         rate);
    }
    oo_biquad_normalize(&t->treble, 1000);

    oo_biquad_design(&t->bass, 1, 0, mid + lo_span * bass / 100, 1, 0, mid + hi_span * bass / 100, rate);
    oo_biquad_normalize(&t->bass, 2000);
}

/* A3s.dll 0x234019F0 */
void oo_tone_run(oo_tone *t, int16_t *buf, int16_t n)
{
    OO_COVER("tone_run");
    oo_biquad_run(&t->treble, buf, buf, n);
    oo_biquad_run(&t->bass, buf, buf, n);
}
