/*
 * fade.c - fades, cross-fade and overlap-add. See fade.h.
 * Decompiled from A3s.dll 3.06. Integer arithmetic only, apart from the
 * window, which is built through the x87 model.
 */
#include "audio/fade.h"

#include <stddef.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"

/* A3s.dll 0x23417880 */
const int16_t *oo_window_build(int32_t size)
{
    oo_window *g = oo_global_window();
    int32_t half, i;
    double half_d;

    OO_COVER("window_build");
    g->refs = oo_add32(g->refs, 1);
    if (g->refs > 1) return g->w;
    if (size <= 0) {
        OO_COVER("window_build/empty");
        return NULL;
    }
    half = oo_sar32(size, 1);
    /* 4 bytes a point; all ones when that overflows */
    g->w = (int16_t *)oo_plat_new(size >= 0x40000000 ? 0xFFFFFFFFu : (uint32_t)size * 4u);
    if (!g->w) return NULL;
    half_d = x87_to_f64(x87_from_i32(half));
    for (i = 0; i < size; ++i) {
        const x87_t a = x87_div(x87_mul(x87_from_i32(oo_sub32(i, half)), x87_from_f64(3.14159)), x87_from_f64(half_d));
        const x87_t c = x87_from_f64(oo_crt_cos(x87_to_f64(a)));
        g->w[i] = (int16_t)oo_crt_ftol2(
            x87_mul(x87_add(x87_mul(c, x87_from_f64(0.46)), x87_from_f64(0.54)), x87_from_f64(15170.0)));
    }
    return g->w;
}

/* A3s.dll 0x23417940 */
void oo_window_release(void)
{
    oo_window *g = oo_global_window();
    OO_COVER("window_release");
    g->refs = oo_sub32(g->refs, 1);
    if (g->refs > 0 || !g->w) return;
    OO_COVER("window_release/free");
    oo_plat_free(g->w);
    g->w = NULL;
}

/* The original's saturation to 16 bits. */
static int16_t sat16(int32_t x)
{
    if (x <= -32768) return -32768;
    if (x >= 32767) return 32767;
    return (int16_t)x;
}

/* x times a Q14 gain. */
static int16_t q14(int32_t x, int32_t gain) { return sat16(oo_sar32(oo_imul32(x, gain), 14)); }

/* A3s.dll 0x23421DE0 */
int32_t oo_peak(const int16_t *x, int32_t n)
{
    int32_t lo, hi, i;
    OO_COVER("peak");
    if (n < 0) return 0;
    lo = hi = x[0];
    for (i = 0; i < n; ++i) {
        if (lo >= x[i]) lo = x[i];
        if (hi <= x[i]) hi = x[i];
    }
    lo = lo < 0 ? -lo : lo;
    hi = hi < 0 ? -hi : hi;
    return lo > hi ? lo : hi;
}

/* Gain step for a linear fade over `len` samples. */
static int32_t fade_step(int32_t len)
{
    int32_t d;
    if (len == 0) return 0;
    d = oo_add32(len, 1);
    return d ? oo_add32(oo_half_abs(d), 0x4000) / d : 0;
}

/* A3s.dll 0x23417780 */
void oo_fade_linear(int16_t *x, int32_t n, int32_t in, int32_t out)
{
    int32_t step = fade_step(in), gain = 0, i;
    OO_COVER("fade_linear");
    for (i = 0; i < in; ++i) {
        gain = oo_add32(gain, step);
        x[i] = q14(x[i], gain);
    }
    step = fade_step(out);
    gain = 0x4000;
    for (i = oo_sub32(n, out); i < n; ++i) {
        gain = oo_sub32(gain, step);
        x[i] = q14(x[i], gain);
    }
}

/* A3s.dll 0x23417A70 */
void oo_fade_window(int16_t *x, int32_t n, int32_t rise, int32_t fall, int32_t lead, int32_t gap, int32_t size)
{
    const int16_t *w;
    int16_t *p = x;
    int32_t i, start, end;

    OO_COVER("fade_window");
    if (!oo_global_window()->w) oo_window_build(size);
    if (lead > n) lead = oo_sar32(n, 1);
    if (rise > lead) rise = lead;
    if (oo_add32(gap, lead) > n) {
        OO_COVER("fade_window/no_gap");
        gap = 0;
        fall = oo_sub32(n, lead);
    }
    if (oo_add32(oo_add32(fall, lead), gap) > n) fall = oo_sub32(oo_sub32(n, lead), gap);
    w = oo_global_window()->w;

    for (i = oo_sub32(lead, rise); i > 0; --i, ++p) *p = q14(*p, w[0]);
    if (rise > 0) { /* the rising half, up to point size / 2 - 1 */
        int32_t half = size / 2, d = oo_add32(rise, rise), acc = 0;
        for (i = 0; i < rise; ++i, ++p) {
            int32_t k = d ? oo_div_round(acc, d) : 0;
            if (k >= half) k = half - 1;
            *p = q14(w[k], *p);
            acc = oo_add32(acc, size);
        }
    }
    /* the gap is left as it is; the original starts again from x here */
    start = oo_add32(gap, lead);
    end = oo_add32(oo_add32(fall, lead), gap);
    p = x + start;
    if (start < end) { /* the falling half, from point 100 */
        int32_t d = oo_add32(fall, fall), acc = 0;
        for (i = start; i < end; ++i, ++p) {
            int32_t k = oo_add32(d ? oo_div_round(acc, d) : 0, 100);
            if (k >= size) k = size - 1;
            acc = oo_add32(acc, size);
            *p = q14(w[k], *p);
        }
        start = end;
    }
    for (i = start; i < n; ++i, ++p) *p = q14(*p, w[199]);
}

/* A3s.dll 0x23417CD0 */
void oo_crossfade(uint8_t head_linear, uint8_t tail_linear, int16_t *x, int32_t n, int32_t head, int32_t fade,
                  int32_t prev, int32_t skip, int32_t size)
{
    OO_COVER("crossfade");
    if (head_linear)
        oo_fade_linear(x + (prev - head), head, head, 0);
    else
        oo_fade_window(x, prev, head, 0, prev, 0, size);
    if (tail_linear)
        oo_fade_linear(x + (prev + skip), fade, 0, fade);
    else
        oo_fade_window(x + (prev + skip), oo_sub32(oo_sub32(n, prev), skip), 0, fade, 0, 0, size);
}

/* A3s.dll 0x23417970 */
void oo_overlap_add(int16_t *x, int16_t *saved, int32_t n, int32_t prev, int32_t keep)
{
    int32_t i, from = oo_sub32(n, keep);
    OO_COVER("overlap_add");
    for (i = 0; i < prev; ++i) x[i] = sat16(x[i] + saved[i]);
    for (i = from; i < n; ++i) saved[i - from] = x[i];
}

/* A3s.dll 0x234179F0 */
int32_t oo_overlap_shift(int16_t *x, int16_t *saved, int32_t n, int32_t prev, int32_t keep)
{
    const int32_t total = oo_add32(n, prev);
    int32_t i;

    OO_COVER("overlap_shift");
    for (i = n - 1; i >= 0; --i) x[oo_add32(prev, i)] = x[i];
    for (i = 0; i < prev; ++i) x[i] = saved[i];
    for (i = oo_sub32(total, keep); i < total; ++i) *saved++ = x[i];
    return i;
}
