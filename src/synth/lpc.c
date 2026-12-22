/* The parametric decoder (encodings 3 and 4, which no voice file has):
 * line spectral frequencies turned into a predictor, an excitation of noise
 * and pulses or of the frame before, an all-pole filter, a de-emphasis.
 * Every floating-point step follows the original's x87 code: values kept
 * in registers are x87_t, values stored are doubles. */
#include "synth/lpc.h"

#include <string.h>

#include "common/coverage.h"
#include "common/crtrand.h"
#include "common/intops.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"
#include "synth/synth.h"

static x87_t ld(double v) { return x87_from_f64(v); }

/* operator new's size for n elements: all ones when it overflows */
static uint32_t array_size(uint32_t n, size_t elem)
{
    const uint64_t bytes = (uint64_t)n * (uint64_t)elem;
    return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes;
}

static int16_t rd16s(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }

/* A3s.dll 0x2340CAE0 */
void oo_lpc_dequant(const uint8_t *src, double *out, double *prev, int32_t n, int32_t mode)
{
    int32_t i;
    OO_COVER("lpc_dequant");
    if (mode == 1) {
        const x87_t c = ld(5080.0);
        OO_COVER("lpc_dequant/steps");
        for (i = 0; i < n; ++i) {
            const x87_t v = x87_div(x87_add(x87_from_i32((int8_t)src[i]), x87_mul(ld(prev[i]), c)), c);
            out[i] = x87_to_f64(v);
            prev[i] = x87_to_f64(v);
        }
    } else if (mode == 0) {
        const x87_t c = ld(65534.0);
        for (i = 0; i < n; ++i) out[i] = x87_to_f64(x87_div(x87_from_i32(rd16s(src + 2 * i)), c));
    }
}

/* A3s.dll 0x2340CCA0: each frequency at least 0.001 above the one before;
 * then, from the top, the frequencies above the limit scaled down so the
 * last is 0.499, the limit for each the one above it less 0.001, kept in
 * the FPU unrounded. */
void oo_lpc_space(double *x, int32_t n)
{
    const x87_t d = ld(0.001);
    x87_t m = d, lim, r;
    int32_t i;

    OO_COVER("lpc_space");
    for (i = 0; i < n; ++i) {
        if (x87_cmp(m, ld(x[i])) == 1) x[i] = x87_to_f64(m);
        m = x87_add(ld(x[i]), d);
    }
    if (n <= 0) return; /* the original divides by x[-1] here, for nothing */
    lim = ld(0.499);
    r = x87_div(lim, ld(x[n - 1]));
    for (i = n - 1; i >= 0; --i) {
        x87_t v;
        if (x87_cmp(lim, ld(x[i])) != -1) break; /* not below it, or unordered */
        v = x87_mul(r, ld(x[i]));
        x[i] = x87_to_f64(v);
        lim = x87_sub(v, d);
    }
}

/* A3s.dll 0x2340CE00 */
void oo_lpc_cos(const double *x, double *out, int32_t n)
{
    int32_t i;
    OO_COVER("lpc_cos");
    for (i = 0; i < n; ++i) out[i] = oo_crt_cos(x87_to_f64(x87_mul(ld(x[i]), ld(6.28319))));
}

/* A3s.dll 0x2340CE40: a[0] and a[1] always, then up to a[n / 2]. */
void oo_lpc_poly(const double *x, double *a, int32_t n)
{
    const int32_t half = n / 2;
    const x87_t two = ld(2.0), m2 = ld(-2.0);
    int32_t j, i;

    OO_COVER("lpc_poly");
    a[0] = 1.0;
    a[1] = x87_to_f64(x87_mul(ld(x[0]), m2));
    for (j = 1; j < half; ++j) {
        const x87_t t = x87_mul(ld(x[2 * j]), m2);
        a[j + 1] = x87_to_f64(x87_add(x87_mul(ld(a[j]), t), x87_mul(ld(a[j - 1]), two)));
        for (i = j; i >= 2; --i) a[i] = x87_to_f64(x87_add(x87_add(x87_mul(t, ld(a[i - 1])), ld(a[i])), ld(a[i - 2])));
        a[1] = x87_to_f64(x87_add(t, ld(a[1])));
    }
}

/* A3s.dll 0x2340CF50: line spectral frequencies to the predictor's n + 1
 * coefficients, from the sum and difference polynomials. */
void oo_lpc_from_lsf(double *lsf, double *a, int32_t n)
{
    const int32_t half = n / 2;
    const x87_t h = ld(0.5);
    double *c, *p, *q;
    int32_t k;

    OO_COVER("lpc_from_lsf");
    oo_lpc_space(lsf, n);
    c = (double *)oo_plat_new(array_size((uint32_t)n, 8));
    oo_lpc_cos(lsf, c, n);
    p = (double *)oo_plat_new(array_size((uint32_t)(half + 1), 8));
    q = (double *)oo_plat_new(array_size((uint32_t)(half + 1), 8));
    if (half > 0) {
        oo_lpc_poly(c, p, n);
        oo_lpc_poly(c + 1, q, n);
    } else {
        /* Below order 2 the original's 0x2340CE40 also reads c[0] and c[1]
         * and writes p[1] and q[1], past these blocks; nothing reads them. */
        OO_COVER("lpc_from_lsf/low_order");
        p[0] = 1.0;
        q[0] = 1.0;
    }
    for (k = half; k > 0; --k) {
        p[k] = x87_to_f64(x87_add(ld(p[k - 1]), ld(p[k])));
        q[k] = x87_to_f64(x87_sub(ld(q[k]), ld(q[k - 1])));
    }
    a[0] = 1.0;
    for (k = 1; k <= half; ++k) {
        a[k] = x87_to_f64(x87_mul(x87_add(ld(q[k]), ld(p[k])), h));
        a[n + 1 - k] = x87_to_f64(x87_mul(x87_sub(ld(p[k]), ld(q[k])), h));
    }
    oo_plat_free(c);
    oo_plat_free(p);
    oo_plat_free(q);
}

/* A3s.dll 0x2340C6C0 */
void oo_lpc_set_coefs(oo_dec_aux *f, const double *b, const double *c)
{
    int32_t i;
    OO_COVER("lpc_set_coefs");
    for (i = 0; i < oo_add32(f->n, 1); ++i) {
        ((double *)f->b)[i] = b[i];
        ((double *)f->c)[i] = c[i];
    }
}

/* A3s.dll 0x2340C720: per sample, v = in * x less the poles' sum over the
 * state, out = v plus the zeros' sum; v enters the state. */
void oo_lpc_filter(oo_dec_aux *f, const double *in, double *out, int32_t count)
{
    int32_t k, i;
    OO_COVER("lpc_filter");
    for (k = 0; k < count; ++k) {
        double *const s = (double *)f->a;
        const double *const b = (const double *)f->b, *const c = (const double *)f->c;
        const int32_t taps = oo_add32(f->n, 1);
        x87_t v = x87_mul(ld(in[k]), ld(f->x)), w;
        for (i = 1; i < taps; ++i) v = x87_sub(v, x87_mul(ld(s[i]), ld(b[i])));
        w = v;
        for (i = 1; i < taps; ++i) w = x87_add(w, x87_mul(ld(s[i]), ld(c[i])));
        out[k] = x87_to_f64(w);
        s[0] = x87_to_f64(v);
        for (i = f->n; i > 0; --i) s[i] = s[i - 1];
    }
}

/* The end of 0x23421FA0 and 0x234220D0: the ring's values weighted, over
 * its length, kept in the entry. */
static double entry_average(oo_dec_entry *e)
{
    x87_t sum = x87_zero();
    int32_t j;
    if (e->count > 0) {
        for (j = 0; j < e->count; ++j) sum = x87_add(sum, x87_mul(ld(e->b[j]), ld(e->a[j])));
        sum = x87_div(sum, x87_from_i32(e->count));
    }
    e->d = x87_to_f64(sum);
    return e->d;
}

/* A3s.dll 0x23421FA0 */
double oo_lpc_entry_push(oo_dec_entry *e, const double *src, int16_t n)
{
    int32_t k;
    OO_COVER("lpc_entry_push");
    for (k = 0; k < n; ++k) {
        e->b[e->w0A] = src[k];
        e->w0A = (int16_t)((e->w0A + 1) % e->count);
    }
    return entry_average(e);
}

/* A3s.dll 0x234220D0 */
double oo_lpc_entry_repeat(oo_dec_entry *e, int16_t n)
{
    int16_t prev = e->w0A ? (int16_t)(e->w0A - 1) : (int16_t)(e->count - 1);
    int32_t k;
    OO_COVER("lpc_entry_repeat");
    for (k = 0; k < n; ++k) {
        e->b[e->w0A] = e->b[prev];
        e->w0A = (int16_t)((e->w0A + 1) % e->count);
        prev = (int16_t)((prev + 1) % e->count);
    }
    return entry_average(e);
}

/* A3s.dll 0x23422260 */
double oo_lpc_entry_middle(const oo_dec_entry *e)
{
    int16_t idx = (int16_t)(e->w0A - (e->count + 1) / 2);
    OO_COVER("lpc_entry_middle");
    if (idx < 0) idx = (int16_t)(idx + (uint16_t)e->count);
    return e->b[idx];
}

/* A3s.dll 0x23422290: y kept in the FPU, clipped and truncated into each
 * sample; *state keeps the last y. */
uint8_t oo_lpc_deemphasis(int16_t *x, int32_t n, double a, double *state)
{
    const x87_t lo = ld(-32768.0), hi = ld(32767.0), c = ld(a);
    x87_t y = ld(*state);
    int32_t i;
    OO_COVER("lpc_deemphasis");
    for (i = 0; i < n; ++i) {
        x87_t v;
        y = x87_add(x87_mul(y, c), x87_from_i32(x[i]));
        if (x87_cmp(y, lo) != 1) v = lo; /* at most lo, or unordered */
        else if (x87_cmp(y, hi) != -1) v = hi;
        else v = y;
        x[i] = (int16_t)oo_crt_ftol2(v);
    }
    *state = x87_to_f64(y);
    return 1;
}

/* A3s.dll 0x234166D0: noise, then pulses at their positions. */
static void excite_noise(oo_dec_store *st, int16_t *buf, double *level, const uint8_t *gain,
                         const uint8_t *pulses, const uint8_t *positions, const uint8_t *noise, int32_t n)
{
    const double g = x87_to_f64(x87_div(x87_from_i32(rd16s(noise)), ld(26737.872)));
    const int16_t m = (int16_t)(n >= 255 ? 255 : n);
    const x87_t hi = ld(32767.0);
    x87_t t, v;
    int16_t amp;
    int32_t i;

    OO_COVER("lpc_excite_noise");
    for (i = 0; i < m; ++i) buf[i] = (int16_t)oo_crt_ftol2(x87_mul(x87_from_i32(oo_crt_rand() - 0x3FFF), ld(g)));
    t = x87_mul(x87_from_i32(oo_div_round(oo_imul32(5460, gain[0]), 255)), ld(6.0));
    if (x87_cmp(x87_one(), t) != -1) v = x87_one(); /* at most 1, or unordered */
    else if (x87_cmp(t, hi) != -1) v = hi;
    else v = t;
    amp = (int16_t)oo_crt_ftol2(v);
    *level = x87_to_f64(x87_div(x87_from_i32(amp), hi));
    for (i = 0; i < st->w20C; ++i) {
        const int32_t p = positions[i];
        if (p != 255 && p < n)
            buf[p] = (int16_t)(buf[p] + oo_div_round(oo_imul32(rd16s(pulses + 2 * i), amp), 32767));
    }
}

/* A3s.dll 0x23416880: the frame before, scaled, then pulses; the store
 * keeps the frame, and the level, which carries the one before. */
static void excite_scale(oo_dec_store *st, int16_t *buf, double *level, const int8_t *scale, const uint8_t *gain,
                         const int8_t *pulses, const uint8_t *positions, int32_t n)
{
    const int16_t m = (int16_t)(n >= 255 ? 255 : n);
    int16_t *const frame = (int16_t *)(void *)st->unk000;
    const x87_t sc = x87_div(x87_from_i32(oo_div_round(oo_imul32(scale[0], 128), 127)), ld(100.0));
    int16_t amp, t;
    double a2, p2;
    int32_t i;

    OO_COVER("lpc_excite_scale");
    for (i = 0; i < m; ++i) buf[i] = (int16_t)oo_crt_ftol2(x87_mul(x87_from_i32(frame[i]), sc));
    t = (int16_t)oo_crt_ftol2(x87_mul(x87_from_i32(oo_div_round(oo_imul32(gain[0], 2048), 255)), ld(6.0)));
    amp = (int16_t)(t <= 1 ? 1 : t >= 0x7FFF ? 0x7FFF : t);
    for (i = 0; i < st->w20C; ++i) {
        const int32_t p = positions[i];
        if (p != 255 && p < n) buf[p] = (int16_t)(buf[p] + oo_div_round(oo_imul32(amp, pulses[i]), 127));
    }
    for (i = 0; i < m; ++i) frame[i] = buf[i];
    /* for a negative n (a unit's length never is) the original clears from
     * frame[n], before the frame */
    for (i = m < 0 ? 0 : m; i < 256; ++i) frame[i] = 0;
    a2 = oo_crt_pow(x87_to_f64(x87_mul(sc, ld(st->d200))), 2.0);
    p2 = oo_crt_pow(x87_to_f64(x87_div(x87_from_i32(amp), ld(32767.0))), 2.0);
    *level = x87_to_f64(oo_crt_sqrt(x87_add(ld(p2), ld(a2))));
    st->d200 = *level;
}

/* A3s.dll 0x23416C00 */
uint8_t oo_lpc_excite(oo_dec_store *st, int16_t *buf, double *level, const uint8_t *scale, const uint8_t *gain,
                      const uint8_t *pulses8, const uint8_t *pulses16, const uint8_t *positions,
                      const uint8_t *noise, int32_t n)
{
    OO_COVER("lpc_excite");
    switch (st->f208) {
    case 0:
    case 1:
        excite_noise(st, buf, level, gain, pulses16, positions, noise, n);
        return 1;
    case 2:
    case 3:
        excite_scale(st, buf, level, (const int8_t *)scale, gain, (const int8_t *)pulses8, positions, n);
        return 1;
    default:
        OO_COVER("lpc_excite/unknown");
        return 0;
    }
}

/* A3s.dll 0x2340D200 */
void oo_lpc_synth(oo_dec_aux *f, double *lsf, int32_t order, int32_t mix, double gain, const int16_t *frame,
                  int16_t *out, uint8_t reset, int32_t count, int32_t rate)
{
    double *x = (double *)oo_plat_new(array_size((uint32_t)count, 8)), *coefs, *zeros;
    const x87_t lo = ld(-32768.0), hi = ld(32767.0);
    int32_t i;

    OO_COVER("lpc_synth");
    memset(x, 0, (size_t)(uint32_t)oo_imul32(count, 8));
    if (frame) {
        OO_COVER("lpc_synth/frame");
        for (i = 0; i < (count >= 256 ? 256 : count); ++i) x[i] = (double)frame[i];
        gain = 1.0;
    } else {
        /* a pulse (a ramp whose mean is 0) and noise, mixed in power */
        const double step = x87_to_f64(x87_div(ld(2.0), x87_from_i32(count)));
        const double spread = x87_to_f64(
            x87_div(ld(2.0), x87_mul(oo_crt_sqrt(x87_div(x87_from_i32(rate), ld(100.0))), ld(0.288))));
        double *const ramp = (double *)oo_plat_new(array_size((uint32_t)count, 8));
        double *const rnd = (double *)oo_plat_new(array_size((uint32_t)count, 8));
        const x87_t r = x87_div(x87_from_i32(mix), ld(100.0));
        x87_t c, u, g;
        double cd;

        OO_COVER("lpc_synth/noise");
        memset(ramp, 0, (size_t)(uint32_t)oo_imul32(count, 8));
        memset(rnd, 0, (size_t)(uint32_t)oo_imul32(count, 8));
        /* with no samples the original writes ramp[0] all the same, past its block */
        if (count > 0) ramp[0] = x87_to_f64(x87_sub(ld(2.0), ld(step)));
        if (count > 1) {
            ramp[1] = x87_to_f64(x87_chs(ld(step)));
            for (i = 2; i < count; ++i) ramp[i] = ramp[1];
        }
        for (i = 0; i < count; ++i)
            rnd[i] = x87_to_f64(
                x87_mul(x87_sub(x87_mul(x87_from_i32(oo_crt_rand()), ld(3.0517578125e-05)), ld(0.5)), ld(spread)));
        if (x87_cmp(x87_zero(), r) == -1 && x87_cmp(r, x87_one()) == -1) c = r;
        else if (x87_cmp(x87_zero(), r) == -1) c = x87_one();
        else c = x87_zero();
        cd = x87_to_f64(c);
        u = x87_sub(x87_one(), x87_mul(c, c));
        if (x87_cmp(u, x87_zero()) != 1) u = x87_zero();
        else if (x87_cmp(u, x87_one()) != -1) u = x87_one();
        g = oo_crt_sqrt(u);
        for (i = 0; i < count; ++i) x[i] = x87_to_f64(x87_add(x87_mul(ld(rnd[i]), g), x87_mul(ld(ramp[i]), ld(cd))));
        oo_plat_free(ramp);
        if (rnd) oo_plat_free(rnd);
    }
    coefs = (double *)oo_plat_new(array_size((uint32_t)oo_add32(order, 1), 8));
    zeros = (double *)oo_plat_new(array_size((uint32_t)oo_add32(order, 1), 8));
    for (i = 0; i < oo_add32(order, 1); ++i) zeros[i] = 0.0;
    oo_lpc_from_lsf(lsf, coefs, order);
    oo_lpc_set_coefs(f, coefs, zeros);
    oo_dec_aux_set_x(f, gain);
    if (reset) oo_dec_aux_zero(f);
    oo_lpc_filter(f, x, x, count);
    for (i = 0; i < count; ++i) {
        const x87_t v = ld(x[i]);
        if (x87_cmp(lo, v) != -1) out[i] = (int16_t)oo_crt_ftol2(lo); /* not above lo, or unordered */
        else if (x87_cmp(v, hi) != -1) out[i] = (int16_t)oo_crt_ftol2(hi);
        else out[i] = (int16_t)oo_crt_ftol2(v);
    }
    if (x) oo_plat_free(x);
    if (coefs) oo_plat_free(coefs);
    if (zeros) oo_plat_free(zeros);
}

/* The parametric encodings' part of the unit decoder, A3s.dll 0x23408CE0.
 * A frame of n samples is the frequencies (count1 16-bit values), then
 * the pulses (fAD2 of fAD4 bytes), their positions (fAD2 bytes), a scale,
 * a gain and a noise level. */
void oo_lpc_decode(oo_decoder *d, const uint8_t *src, int16_t *dst, int32_t n, int32_t n2, int16_t mix,
                   uint8_t synth, uint8_t excite, double smooth)
{
    uint8_t excited = 0;
    int32_t i;

    OO_COVER("lpc_decode");
    if (src) {
        /* 0x23408BC0: the frame's fields */
        const uint8_t *const freqs = src;
        const uint8_t *const pulses = src + oo_imul32(d->count1, 2);
        const uint8_t *const positions = pulses + oo_imul32(d->fAD2, d->fAD4);
        const uint8_t *const scale = positions + d->fAD2;
        oo_lpc_dequant(freqs, d->memAD8, d->memADC, d->count1, 0);
        if (excite) {
            OO_COVER("lpc_decode/excite");
            memset(d->table2[d->wAEE], 0, 0x200);
            oo_lpc_excite(&d->store, (int16_t *)d->table2[d->wAEE], &d->dAF8, scale, scale + 1, pulses, pulses,
                          positions, scale + 2, n);
            excited = 1;
        }
    }
    if (d->count2 > 0) { /* the excitation ring turns, a frame not excited copying the one before */
        if (!excited) {
            const int16_t prev = (int16_t)(d->wAEE ? d->wAEE - 1 : d->count2 - 1);
            memcpy(d->table2[d->wAEE], d->table2[prev], 0x200);
        }
        d->wAEE = (int16_t)((d->wAEE + 1) % d->count2);
        d->wAEC = (int16_t)((d->wAEC + 1) % d->count2);
    }
    if (!src) {
        OO_COVER("lpc_decode/repeat");
        for (i = 0; i < d->count1; ++i) d->memB00[i] = oo_lpc_entry_repeat(d->table1[i], 1);
    } else if (synth) {
        /* each frequency: the new value weighted by smooth, the one three
         * frames back by the rest */
        const double rest = x87_to_f64(x87_sub(x87_one(), ld(smooth)));
        OO_COVER("lpc_decode/smooth");
        for (i = 0; i < d->count1; ++i) {
            const double v = x87_to_f64(x87_mul(ld(oo_lpc_entry_push(d->table1[i], &d->memAD8[i], 1)), ld(smooth)));
            d->memB00[i] = x87_to_f64(x87_add(x87_mul(ld(oo_lpc_entry_middle(d->table1[i])), ld(rest)), ld(v)));
        }
    } else {
        return;
    }
    d->frame = d->table2[d->wAEC];
    oo_lpc_synth(&d->aux, d->memB00, d->count1, mix, d->dAF8, (const int16_t *)d->frame, dst, 0, n2, d->f004);
    oo_lpc_deemphasis(dst, n2, d->d008, &d->d010);
}
