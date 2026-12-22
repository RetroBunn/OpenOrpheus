/*
 * biquad.c - the engine's general second-order filter. See biquad.h.
 *
 * Decompiled from A3s.dll 3.06. The x87 operations follow the original
 * instruction sequences one for one (operand order, which values stay in
 * registers and which go through double), because that decides rounding.
 */
#include "audio/biquad.h"

#include "common/coverage.h"
#include "fp/crtmath.h"

/* The original uses these literals, not exact pi (A3s.dll 0x234444F8, 0x23444510). */
#define ORIG_PI 3.14159
#define ORIG_2PI 6.28318

/* A3s.dll 0x2340BB80 */
oo_biquad *oo_biquad_init(oo_biquad *f, int pole_order, int pole_freq, int pole_bw, int zero_order,
                          int zero_freq, int zero_bw, int rate)
{
    OO_COVER("biquad_init");
    f->w2 = 0.0;
    f->w1 = 0.0;
    oo_biquad_design(f, pole_order, pole_freq, pole_bw, zero_order, zero_freq, zero_bw, rate);
    return f;
}

/* r = exp(2 * bw * pi / rate): the pole or zero radius for a bandwidth. */
static double radius(x87_t bw, x87_t rate)
{
    x87_t t = x87_add(bw, bw);
    t = x87_mul(t, x87_from_f64(ORIG_PI));
    t = x87_div(t, rate);
    return oo_crt_exp(x87_to_f64(t)); /* __CIexp: argument rounded to double */
}

/* cos(2 * pi * freq / rate) */
static x87_t cos_of(double freq, double rate)
{
    x87_t t = x87_mul(x87_from_f64(freq), x87_from_f64(ORIG_2PI));
    t = x87_div(t, x87_from_f64(rate));
    return x87_from_f64(oo_crt_cos(x87_to_f64(t)));
}

/* A3s.dll 0x2340B820 */
void oo_biquad_design(oo_biquad *f, int pole_order, int pole_freq, int pole_bw, int zero_order,
                      int zero_freq, int zero_bw, int rate)
{
    OO_COVER("biquad_design");
    int nyquist = rate >> 1;
    int pf = pole_freq < nyquist ? pole_freq : nyquist;
    int zf = zero_freq < nyquist ? zero_freq : nyquist;
    double rate_d = (double)rate;
    double r_d;
    x87_t r, c;

    f->b1 = 0.0;
    f->b2 = 0.0;
    f->a2 = 0.0;
    f->a1 = 0.0;
    f->pole_order = 0;
    f->zero_order = 0;
    f->gain = 1.0;
    f->gain_copy = 1.0;
    f->rate = rate;
    f->pole_freq = (double)pole_freq;
    f->pole_bw = (double)pole_bw;
    f->zero_freq = (double)zero_freq;
    f->zero_bw = (double)zero_bw;

    /* poles */
    r_d = radius(x87_from_i32(pole_bw), x87_from_i32(rate));
    switch (pole_order) {
    case 1:
        f->pole_order = 1;
        f->a1 = pf == nyquist ? -r_d : r_d;
        f->a2 = 0.0;
        break;
    case 2:
        f->pole_order = 2;
        c = cos_of(f->pole_freq, rate_d);
        r = x87_from_f64(r_d);
        f->a1 = x87_to_f64(x87_mul(c, x87_add(r, r)));
        f->a2 = x87_to_f64(x87_chs(x87_mul(r, r)));
        break;
    default:
        break;
    }

    /* zeros */
    r_d = radius(x87_from_f64(f->zero_bw), x87_from_f64(rate_d));
    switch (zero_order) {
    case 1:
        f->zero_order = 1;
        f->b1 = zf == nyquist ? r_d : -r_d;
        f->b2 = 0.0;
        break;
    case 2:
        f->zero_order = 2;
        c = cos_of(f->zero_freq, rate_d);
        r = x87_from_f64(r_d);
        f->b1 = x87_to_f64(x87_mul(c, x87_mul(x87_from_f64(-2.0), r)));
        f->b2 = x87_to_f64(x87_mul(r, r));
        break;
    default:
        break;
    }
}

/* A3s.dll 0x2340B980 */
x87_t oo_biquad_response(const oo_biquad *f, int freq)
{
    OO_COVER("biquad_response");
    const x87_t one = x87_one(), two = x87_from_f64(2.0);
    x87_t w, cw, c2w, a1, a2, b1, b2, den, num, t;
    double w_d;

    w = x87_mul(x87_from_i32(freq), x87_from_f64(ORIG_2PI));
    w = x87_div(w, x87_from_i32(f->rate));
    w_d = x87_to_f64(w);
    cw = x87_from_f64(oo_crt_cos(w_d));
    t = x87_from_f64(w_d);
    c2w = x87_from_f64(oo_crt_cos(x87_to_f64(x87_add(t, t))));

    /* |1 - a1 z^-1 - a2 z^-2|^2 = 1 + a1^2 + a2^2 + 2 (a1 a2 - a1) cos w - 2 a2 cos 2w */
    a1 = x87_from_f64(f->a1);
    a2 = x87_from_f64(f->a2);
    den = x87_add(x87_mul(a2, a2), x87_add(x87_mul(a1, a1), one));
    t = x87_sub(x87_mul(a1, a2), a1);
    t = x87_mul(t, two);
    den = x87_add(x87_mul(t, cw), den);
    den = x87_sub(den, x87_mul(x87_mul(a2, two), c2w));
    if (x87_cmp(x87_zero(), den) == 0) return one;

    /* |1 + b1 z^-1 + b2 z^-2|^2 = 1 + b1^2 + b2^2 + 2 (b1 b2 + b1) cos w + 2 b2 cos 2w */
    b1 = x87_from_f64(f->b1);
    b2 = x87_from_f64(f->b2);
    num = x87_add(x87_mul(b2, b2), x87_add(one, x87_mul(b1, b1)));
    t = x87_add(x87_mul(b1, b2), b1);
    t = x87_mul(t, two);
    num = x87_add(x87_mul(cw, t), num);
    num = x87_add(x87_mul(c2w, x87_mul(two, b2)), num);

    t = x87_div(num, den);
    if (x87_cmp(x87_zero(), t) == 1) t = x87_chs(t); /* fabs, the original's way */
    return oo_crt_sqrt(t);                            /* __CIsqrt */
}

/* A3s.dll 0x2340BA90 */
void oo_biquad_normalize(oo_biquad *f, int freq)
{
    OO_COVER("biquad_normalize");
    x87_t v = oo_biquad_response(f, freq);
    if (x87_cmp(x87_zero(), v) == 0)
        f->gain = 1.0;
    else
        f->gain = x87_to_f64(x87_div(x87_one(), v));
    f->gain_copy = f->gain;
}

/* A3s.dll 0x23401500 */
void oo_biquad_run(oo_biquad *f, const int16_t *in, int16_t *out, int n)
{
    OO_COVER("biquad_run");
    const x87_t clip_hi = x87_from_f64(32767.0), clip_lo = x87_from_f64(-32768.0);
    /* coefficients and state stay in x87 registers for the whole block */
    const x87_t b1 = x87_from_f64(f->b1), a2 = x87_from_f64(f->a2), a1 = x87_from_f64(f->a1);
    const x87_t gain = x87_from_f64(f->gain);
    x87_t w2 = x87_from_f64(f->w2), w1 = x87_from_f64(f->w1);
    uint32_t left = (uint32_t)n; /* the original counts down without a sign check */

    for (; left; --left, ++in, ++out) {
        x87_t x = x87_from_i32(*in);
        x87_t w = x87_add(x87_mul(x, gain), x87_mul(a1, w1));
        x87_t y;
        int c;
        w = x87_add(w, x87_mul(a2, w2));
        y = x87_add(x87_mul(w2, x87_from_f64(f->b2)), w);
        y = x87_add(x87_mul(b1, w1), y);
        c = x87_cmp(y, clip_hi);
        if (c == 0 || c == 1) {
            *out = 32767;
        } else {
            c = x87_cmp(y, clip_lo);
            *out = (c == -1 || c == 2) ? (int16_t)-32768 : x87_to_i16(y);
        }
        w2 = w1;
        w1 = w;
    }
    f->w1 = x87_to_f64(w1);
    f->w2 = x87_to_f64(w2);
    x87_finit();
}

/*
 * The original's hand-written loops on doubles (A3s.dll 0x2341AE50 and its
 * family). Coefficients and state stay in x87 registers for the whole
 * block; each output is rounded to double when it is stored, and the loop
 * ends with `finit`. The variants differ only in the output: with or
 * without the b2 term, stored or added to what is there.
 */
static void run_doubles(oo_biquad *f, const double *in, double *out, int32_t n, int with_b2, int add)
{
    const x87_t b1 = x87_from_f64(f->b1), a2 = x87_from_f64(f->a2), a1 = x87_from_f64(f->a1);
    const x87_t gain = x87_from_f64(f->gain);
    x87_t w2 = x87_from_f64(f->w2), w1 = x87_from_f64(f->w1);
    uint32_t left = (uint32_t)n; /* counted down without a sign check */

    for (; left; --left, ++in, ++out) {
        x87_t v = x87_add(x87_add(x87_mul(x87_from_f64(*in), gain), x87_mul(a1, w1)), x87_mul(a2, w2));
        x87_t y;
        if (with_b2)
            y = x87_add(x87_mul(b1, w1), x87_add(x87_mul(w2, x87_from_f64(f->b2)), v));
        else
            y = x87_add(x87_mul(b1, w1), v);
        if (add) y = x87_add(y, x87_from_f64(*out));
        *out = x87_to_f64(y);
        w2 = w1;
        w1 = v;
    }
    f->w1 = x87_to_f64(w1);
    f->w2 = x87_to_f64(w2);
    x87_finit();
}

/* A3s.dll 0x2341AE50 */
void oo_biquad_run_d(oo_biquad *f, const double *in, double *out, int32_t n)
{
    OO_COVER("biquad_run_d");
    run_doubles(f, in, out, n, 1, 0);
}

/* A3s.dll 0x2341B000 */
void oo_biquad_run_d_noB2(oo_biquad *f, const double *in, double *out, int32_t n)
{
    OO_COVER("biquad_run_d_noB2");
    run_doubles(f, in, out, n, 0, 0);
}

/* A3s.dll 0x2341AF80 */
void oo_biquad_add_d(oo_biquad *f, const double *in, double *out, int32_t n)
{
    OO_COVER("biquad_add_d");
    run_doubles(f, in, out, n, 1, 1);
}

/* A3s.dll 0x23408130 */
void oo_biquad_add_d_noB2(oo_biquad *f, const double *in, double *out, int32_t n)
{
    OO_COVER("biquad_add_d_noB2");
    run_doubles(f, in, out, n, 0, 1);
}

/* A3s.dll 0x2341ADF0: the first-order form, one pole and one zero. */
void oo_biquad_run_first(oo_biquad *f, const double *in, double *out, int32_t n)
{
    const x87_t b1 = x87_from_f64(f->b1), a1 = x87_from_f64(f->a1), gain = x87_from_f64(f->gain);
    x87_t w1 = x87_from_f64(f->w1);
    uint32_t left = (uint32_t)n;

    OO_COVER("biquad_run_first");
    for (; left; --left, ++in, ++out) {
        x87_t v = x87_add(x87_mul(x87_from_f64(*in), gain), x87_mul(a1, w1));
        *out = x87_to_f64(x87_add(x87_mul(b1, w1), v));
        w1 = v;
    }
    f->w1 = x87_to_f64(w1);
    x87_finit();
}

/* A3s.dll 0x2341AEC0: doubles in, 16-bit samples out, clipped as
 * oo_biquad_run clips. */
void oo_biquad_run_d16(oo_biquad *f, const double *in, int16_t *out, int32_t n)
{
    const x87_t clip_hi = x87_from_f64(32767.0), clip_lo = x87_from_f64(-32768.0);
    const x87_t b1 = x87_from_f64(f->b1), a2 = x87_from_f64(f->a2), a1 = x87_from_f64(f->a1);
    const x87_t gain = x87_from_f64(f->gain);
    x87_t w2 = x87_from_f64(f->w2), w1 = x87_from_f64(f->w1);
    uint32_t left = (uint32_t)n;

    OO_COVER("biquad_run_d16");
    for (; left; --left, ++in, ++out) {
        x87_t v = x87_add(x87_add(x87_mul(x87_from_f64(*in), gain), x87_mul(a1, w1)), x87_mul(a2, w2));
        x87_t y = x87_add(x87_mul(b1, w1), x87_add(x87_mul(w2, x87_from_f64(f->b2)), v));
        int c = x87_cmp(y, clip_hi);
        if (c == 0 || c == 1) {
            *out = 32767;
        } else {
            c = x87_cmp(y, clip_lo);
            *out = (c == -1 || c == 2) ? (int16_t)-32768 : x87_to_i16(y);
        }
        w2 = w1;
        w1 = v;
    }
    f->w1 = x87_to_f64(w1);
    f->w2 = x87_to_f64(w2);
    x87_finit();
}

/* OpenOrpheus's own: oo_biquad_run_d16 without the clipping */
void oo_biquad_run_d32(oo_biquad *f, const double *in, int32_t *out, int32_t n)
{
    const x87_t b1 = x87_from_f64(f->b1), a2 = x87_from_f64(f->a2), a1 = x87_from_f64(f->a1);
    const x87_t gain = x87_from_f64(f->gain), b2 = x87_from_f64(f->b2);
    x87_t w2 = x87_from_f64(f->w2), w1 = x87_from_f64(f->w1);
    int32_t i;

    OO_COVER("biquad_run_d32");
    for (i = 0; i < n; ++i) {
        const x87_t v = x87_add(x87_add(x87_mul(x87_from_f64(in[i]), gain), x87_mul(a1, w1)), x87_mul(a2, w2));
        out[i] = x87_to_i32(x87_add(x87_mul(b1, w1), x87_add(x87_mul(w2, b2), v)));
        w2 = w1;
        w1 = v;
    }
    f->w1 = x87_to_f64(w1);
    f->w2 = x87_to_f64(w2);
    x87_finit();
}

/* A3s.dll 0x2340BB40: the state for a steady input x, x / |1 + b2 + b1|,
 * or 0 when that sum is 0. */
void oo_biquad_preset(oo_biquad *f, double x)
{
    x87_t s = x87_add(x87_add(x87_from_f64(f->b2), x87_one()), x87_from_f64(f->b1)), v;

    OO_COVER("biquad_preset");
    if (x87_cmp(x87_zero(), s) == 0) { /* fucomp; test ah, 44h; jnp: equal */
        OO_COVER("biquad_preset/zero");
        v = x87_zero();
    } else {
        v = x87_div(x87_from_f64(x), x87_abs(s));
    }
    f->w2 = x87_to_f64(v);
    f->w1 = x87_to_f64(v);
}

/* A3s.dll 0x2340BA50 */
void oo_biquad_set_gain_at(oo_biquad *f, double target, int freq)
{
    x87_t v;

    OO_COVER("biquad_set_gain_at");
    v = oo_biquad_response(f, freq);
    if (x87_cmp(x87_zero(), v) == 0) {
        OO_COVER("biquad_set_gain_at/zero");
        f->gain = 1.0;
    } else {
        f->gain = x87_to_f64(x87_div(x87_from_f64(target), v));
    }
    f->gain_copy = f->gain;
}

/* A3s.dll 0x2340BAD0 */
void oo_biquad_unity_dc(oo_biquad *f)
{
    x87_t d, q;

    OO_COVER("biquad_unity_dc");
    f->gain_copy = 1.0;
    /* A3s.dll 0x2340B610 */
    d = x87_sub(x87_sub(x87_one(), x87_from_f64(f->a1)), x87_from_f64(f->a2));
    if (x87_cmp(x87_zero(), d) == 0) {
        OO_COVER("biquad_unity_dc/zero");
        f->gain = 0.0;
        return;
    }
    q = x87_div(x87_add(x87_add(x87_one(), x87_from_f64(f->b2)), x87_from_f64(f->b1)), d);
    if (x87_cmp(q, x87_zero()) == -1) q = x87_chs(q);
    if (x87_cmp(x87_zero(), q) == 0) {
        OO_COVER("biquad_unity_dc/zero");
        f->gain = 0.0;
        return;
    }
    f->gain = x87_to_f64(x87_div(x87_from_f64(f->gain_copy), q));
}
