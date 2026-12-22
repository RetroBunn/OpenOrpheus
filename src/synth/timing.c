/*
 * timing.c - the synthesiser's time accounting. See timing.h.
 * Decompiled from A3s.dll 3.06. Integer only; the rounding and wrapping
 * follow the original's instruction sequences (src/common/intops.h).
 */
#include "synth/timing.h"

#include "common/coverage.h"
#include "common/intops.h"

/* A3s.dll 0x2340DE40 */
void oo_synth_advance(oo_synth *s, int32_t n)
{
    OO_COVER("synth_advance");
    /* tenths of a microsecond per sample, rounded: (10^7 + rate/2) / rate */
    int32_t per_sample = s->rate ? oo_add32(oo_half_abs(s->rate), 10000000) / s->rate : 0;
    uint16_t num, den;
    int32_t t, left;

    s->time_b_prev = s->time_b;
    s->samples_c = oo_add32(s->samples_c, n);
    s->samples_b = oo_add32(s->samples_b, n);
    s->samples_a = oo_add32(s->samples_a, n);
    s->time_c = oo_div_round(oo_imul32(s->samples_c, per_sample), 10);
    s->time_b = oo_div_round(oo_imul32(s->samples_b, per_sample), 10);
    s->time_a = oo_div_round(oo_imul32(s->samples_a, per_sample), 10);

    /* the duration counter runs at the cursor's ratio, in units of 1/10000 */
    num = s->cursor->ratio_num;
    den = s->cursor->ratio_den;
    if (num <= 1) num = 1;
    if (den <= 1) den = 1;
    t = oo_imul32(oo_imul32(num, per_sample), n) / den;
    left = oo_div_round(oo_sub32(oo_imul32(s->f61AB0, 10000), t), 10000);
    s->f61AB0 = left < 1 ? 1 : left;
}
