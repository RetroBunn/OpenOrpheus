/*
 * fsynth.c - the formant synthesiser. See fsynth.h.
 * Decompiled from A3s.dll 3.06; floating point through the x87 model.
 */
#include "synth/fsynth.h"

#include <stddef.h>
#include <string.h>

#include "audio/fade.h"
#include "common/coverage.h"
#include "common/crtrand.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"
#include "synth/ending.h"

/* 2^-14: the scale of the synthesiser's fixed-point gains. */
#define Q14 6.103515625e-05

/* A3s.dll 0x23422310 */
int32_t oo_freq_warp(int32_t f)
{
    int32_t v = oo_sub32(oo_imul32(f, 2681) / oo_add32(f, 1960), 53);

    OO_COVER("freq_warp");
    if (v < 200) v = oo_imul32(v, 85) / 100 + 30;
    if (v > 2010) v = oo_add32(v, oo_imul32(oo_sub32(v, 2010), 22) / 100);
    return v;
}

/* A3s.dll 0x23422370 */
int32_t oo_freq_unwarp(int32_t f)
{
    OO_COVER("freq_unwarp");
    if (f < 200) f = oo_imul32(oo_sub32(f, 30), 100) / 85;
    if (f > 2010) f = oo_imul32(oo_add32(f, 442), 100) / 122;
    return oo_imul32(oo_add32(f, 53), 1960) / oo_sub32(2628, f);
}

/* A3s.dll 0x23421E30 */
int32_t oo_argmin_abs(const int16_t *x, int32_t n)
{
    int16_t best = (int16_t)(x[0] < 0 ? -x[0] : x[0]);
    int32_t i, at = 0;

    OO_COVER("argmin_abs");
    if (n < 0) return 0;
    for (i = 0; i < n; ++i) {
        int16_t a = (int16_t)(x[i] < 0 ? -x[i] : x[i]); /* |-32768| stays -32768 */
        if (a < best) {
            best = a;
            at = i;
        }
    }
    return at;
}

/* ---- the level correction (0x2341E540) ---- */

/* The level each band gains from the formants and the pitch, in the
 * original's data (A3s.dll 0x23451AF0 to 0x23451CD0, read only). */
static const double level_f1_pitch[64] = { /* 0x23451BD0: [F1 band][pitch band] */
    15.0, 20.0, 22.6, 24.1, 21.5, 23.3, 24.4, 23.0,
};
static const double level_b2_voiced[11] = {0.2, 9.9, 13.3, 16.5, 19.3, 21.2, 23.0, 25.1, 27.1, 29.0, 30.4};
static const double level_b2_unvoiced[11] = {-8.4, -2.0, -3.2, 5.7, 9.2, 10.9, 14.2, 15.3, 17.4, 20.8, 16.1};
static const double level_b3_voiced = 11.0, level_b3_unvoiced = 1.8;
static const double level_b4_voiced = 10.3, level_b4_unvoiced = 1.6;
static const double level_rest_voiced = 12.3, level_rest_unvoiced = 10.6;

/* round(x / d) as a 16-bit value, then limited to 0..top */
static int32_t level_band(int32_t x, int32_t d, int32_t top)
{
    int16_t q = (int16_t)oo_div_round(x, d);
    if (q <= 0) return 0;
    if (q >= top) return top;
    return q;
}

/* p - t through x87 and __ftol2_sse, as a 16-bit value limited to 0..63 */
static int16_t level_sub(int16_t p, double t)
{
    int16_t v = (int16_t)oo_crt_ftol2(x87_sub(x87_from_i32(p), x87_from_f64(t)));
    if (v <= 0) return 0;
    if (v >= 63) return 63;
    return v;
}

/* A3s.dll 0x2341E540 */
void oo_level_correct(int16_t *p, uint8_t warped)
{
    int32_t f = p[1], pitch = p[13], fb, pb, gb, k;

    OO_COVER("level_correct");
    if (!warped) {
        OO_COVER("level_correct/unwarp");
        (void)oo_freq_unwarp(p[0]); /* the original discards this one */
        f = oo_freq_unwarp(f);
    }
    fb = level_band(oo_sub32(f, 200), 100, 7);
    pb = level_band(oo_sub32(pitch, 50), 50, 7);
    gb = level_band(oo_sub32(f, 200), 150, 10);
    p[4] = level_sub(p[4], level_f1_pitch[fb * 8 + pb]);
    if (p[12] >= 10) {
        p[5] = level_sub(p[5], level_b2_voiced[gb]);
        p[6] = level_sub(p[6], level_b3_voiced);
        p[7] = level_sub(p[7], level_b4_voiced);
        for (k = 8; k <= 11; ++k) p[k] = level_sub(p[k], level_rest_voiced);
    } else {
        OO_COVER("level_correct/unvoiced");
        p[5] = level_sub(p[5], level_b2_unvoiced[gb]);
        p[6] = level_sub(p[6], level_b3_unvoiced);
        p[7] = level_sub(p[7], level_b4_unvoiced);
        for (k = 8; k <= 11; ++k) p[k] = level_sub(p[k], level_rest_unvoiced);
    }
}

/* A3s.dll 0x2341B230 */
void oo_fs_set_params(oo_fsynth *s, const oo_source *source, const int16_t *params, uint8_t warp, uint8_t flags)
{
    int16_t *p = s->params;
    const oo_source *src;
    int32_t f4, lo, hi, start;

    OO_COVER("fs_set_params");
    memcpy(p, params, sizeof s->params);
    if (flags) oo_level_correct(p, warp);
    if (warp) {
        p[0] = (int16_t)oo_freq_warp(p[0]);
        p[1] = (int16_t)oo_freq_warp(p[1]);
        p[2] = (int16_t)oo_freq_warp(p[2]);
        p[3] = (int16_t)oo_freq_warp(p[3]);
    }
    /* a high F4 takes level off bands 4 and 5 */
    f4 = p[3];
    lo = oo_freq_warp(3050);
    hi = oo_freq_warp(3770);
    if (f4 >= oo_add32(lo, 15)) {
        int32_t v = oo_sub32(p[8], oo_imul32(oo_sub32(f4, lo) / 15, 3));
        OO_COVER("fs_set_params/high_f4");
        p[8] = (int16_t)(v < 0 ? 0 : v);
        if (f4 >= oo_add32(hi, 15)) {
            v = oo_sub32(p[9], oo_imul32(oo_sub32(f4, hi) / 15, 3));
            p[9] = (int16_t)(v < 0 ? 0 : v);
        }
    }
    s->source = source ? source : oo_global_default_source();
    src = s->source;
    s->pulse_len = src->len;
    s->source_1 = src->w1 > 1000 ? src->w1 : 1000;
    s->f6A9C0 = 50;
    s->f6A9C4 = 50;
    s->source_2 = oo_imul32(src->w2, 100) / 50;
    s->pulse = src->pulse;
    start = (src->end > 5 ? src->end : src->len) - 5;
    s->pulse_end = oo_add32(oo_argmin_abs(src->pulse + start, 5), start);
}

/* A3s.dll 0x2341B410 */
void oo_fs_changes(oo_fsynth *s, uint8_t all, uint8_t all_pitch, uint8_t *formants_changed)
{
    const int16_t *p = s->params, *prev = s->prev_params;
    const oo_fsettings *st = s->settings;
    int32_t k, d, e, v;

    OO_COVER("fs_changes");
    for (k = 0; k < 12; ++k) {
        int32_t diff = p[k] - prev[k];
        s->changed[k] = (int16_t)(!(s->mode != 0 && !all && (diff < 0 ? -diff : diff) <= s->threshold[k]));
    }
    {
        int32_t diff = p[13] - prev[13];
        s->changed[13] = (int16_t)(!(s->mode != 0 && all_pitch == 0 && (diff < 0 ? -diff : diff) <= s->threshold[13]));
    }
    *formants_changed = (uint8_t)(s->changed[1] || s->changed[2] || s->changed[3]);
    s->was_unvoiced = s->unvoiced;
    s->unvoiced = (uint8_t)(p[12] <= 1);
    s->full_voice = (uint8_t)(p[12] >= 63);
    s->burst = 0;
    if (s->unvoiced) {
        /* two levels rising from almost nothing: the release of a stop */
        int32_t rises = 0;
        if (s->changed[4] && p[4] > prev[4] && prev[4] < 5) rises = 1;
        for (k = 5; k <= 7; ++k)
            if (s->changed[k] && p[k] > prev[k] && prev[k] < 5) rises++;
        if (rises >= 2) {
            OO_COVER("fs_changes/burst");
            s->burst = 1;
        }
    }
    d = oo_sub32(oo_sub32(p[4], st->w[43]), p[5]);
    if (d < 0) d = 0;
    e = oo_sub32(p[1], st->w[44]);
    if (e < 0) e = 0;
    v = oo_imul32(oo_imul32(e, d), 100) / st->w[45];
    s->voicing = v > 100 ? 100 : v;
    memcpy(s->prev_params, s->params, sizeof s->prev_params);
    for (k = 4; k <= 11; ++k) {
        int32_t l = s->params[k] <= 0 ? 0 : s->params[k];
        if (l >= 63) l = 63;
        s->params[k] = (int16_t)s->amp[l];
    }
}

/* A3s.dll 0x2341B880 */
void oo_fs_smooth_one(oo_fsynth *s, int32_t k, int32_t scale)
{
    double *t = s->track[k];
    oo_biquad *f = &s->bq[32 + k];
    x87_t v = x87_from_i32(s->params[k]);
    int32_t i;

    OO_COVER("fs_smooth_one");
    if (s->changed[k]) {
        /* a jump: start the filter at the new value */
        OO_COVER("fs_smooth_one/changed");
        for (i = 0; i < s->chunk_count; ++i) t[i] = x87_to_f64(v);
        oo_biquad_preset(f, x87_to_f64(x87_mul(v, x87_from_i32(scale))));
        return;
    }
    if (s->chunk_count > 0) {
        v = x87_mul(v, x87_from_i32(scale));
        for (i = 0; i < s->chunk_count; ++i) t[i] = x87_to_f64(v);
    }
    oo_biquad_run_d(f, t, t, (int16_t)s->chunk_count);
    if (s->chunk_count > 0) {
        x87_t sc = x87_from_i32(scale);
        for (i = 0; i < s->chunk_count; ++i) t[i] = x87_to_f64(x87_div(x87_from_f64(t[i]), sc));
    }
}

/* A3s.dll 0x2341D400 */
void oo_fs_smooth(oo_fsynth *s)
{
    int32_t k;

    OO_COVER("fs_smooth");
    oo_fs_smooth_one(s, 0, 16);
    oo_fs_smooth_one(s, 1, 16);
    oo_fs_smooth_one(s, 2, 8);
    oo_fs_smooth_one(s, 3, 4);
    for (k = 4; k <= 11; ++k) oo_fs_smooth_one(s, k, 1);
}

/* A3s.dll 0x2341C8B0 */
void oo_fs_clear_filters(oo_fsynth *s)
{
    int32_t k;

    OO_COVER("fs_clear_filters");
    for (k = 4; k <= 10; ++k) s->bq[k].w1 = s->bq[k].w2 = 0.0;
    for (k = 0; k < oo_imul32(s->high_count, 5); ++k) s->bq[11 + k].w1 = s->bq[11 + k].w2 = 0.0;
    s->bq[31].w1 = s->bq[31].w2 = 0.0;
}

/* A3s.dll 0x2341B9F0 */
void oo_fs_noise(oo_fsynth *s, double *out, int32_t n)
{
    int32_t i = 0;

    OO_COVER("fs_noise");
    if (s->burst) {
        int32_t k;
        OO_COVER("fs_noise/burst");
        for (k = 0; k < s->burst_len; ++k) out[k] = 0.0;
        out[s->burst_pos] = (double)s->burst_value;
        i = s->burst_len;
        s->burst = 0;
    }
    for (; i < n; ++i) {
        int32_t q = oo_imul32(oo_crt_rand(), 8192) / 32767;
        if (q <= 0) q = 0;
        if (q >= OO_FS_NOISE - 1) q = OO_FS_NOISE - 1;
        out[i] = s->noise_table[q];
    }
}

/* A band's share of noise, mixr, counts as an open glottis too, which widens the
 * band's formant: here by up to 32 (w[5]) where the pulse's own shape goes to 16.
 * In a breathy voice (a low voicing setting) the voice that is left then goes
 * through formants that are nearly flat: F1 at 460 Hz wide and not 60, and the
 * voice sounds muffled. Orpheus 1 counted the noise as 2 at most, and its breathy
 * voices are clear: at a voicing of 30 the voice in "ah" has 9 dB more at F1. So
 * when the synthesis is not exact, the breath that the voice's setting adds to a
 * sound counts as Orpheus 1's did, and the sound's own (an s, an h) as before: a
 * voice at 100 is as it was. Through the narrower formants that breath would come
 * out 7.5 dB louder than Orpheus 1's, so its power is brought down by as much. */
enum { BREATH_OPENING = 2, BREATH_POWER = 178 /* of 1000 */ };

static int32_t square_root(int32_t x)
{
    int32_t root = 0, bit;
    for (bit = 1 << 14; bit > 0; bit >>= 1)
        if ((root + bit) * (root + bit) <= x) root += bit;
    return root;
}

/* Band b's opening from its noise, and the noise's gain in *mixr. */
static int32_t added_breath(const oo_fsynth *s, int32_t b, int32_t level, int32_t *mixr)
{
    int32_t own = oo_add32(oo_add32(s->params[12], s->breath_added), s->settings->w[7 + b]), opening;

    OO_COVER("fs_band_mix/added");
    if (own <= 0) own = 0;
    if (own >= 31) own = 31;
    own = s->mix[31 - own];
    opening = (level * own + BREATH_OPENING * (*mixr - own)) / 16384;
    *mixr = square_root(own * own + (*mixr * *mixr - own * own) / 1000 * BREATH_POWER);
    return opening;
}

/* A3s.dll 0x2341BA90 */
void oo_fs_band_mix(oo_fsynth *s, int32_t b, const double *voiced, const double *noise)
{
    const oo_fsettings *st = s->settings;
    const int32_t level = st->w[5];
    double *out = s->band[b];
    int32_t *vals = s->chunk_vals[b + 2];
    int32_t m = oo_add32(s->params[12], st->w[7 + b]), mixv, mixr, base, rest, j;
    x87_t q14;

    OO_COVER("fs_band_mix");
    if (m <= 0) m = 0;
    if (m >= 31) m = 31;
    mixv = s->mix[m];
    mixr = s->mix[31 - m];
    if (s->chunk_count <= 0) return;
    q14 = x87_from_f64(Q14);
    base = oo_imul32(level, mixr) / 16384;
    if (!s->exact && s->breath_added > 0) base = added_breath(s, b, level, &mixr);
    rest = oo_sar32(oo_imul32(oo_sub32(0x4000, mixv), level), 14);
    for (j = 0; j < s->chunk_count; ++j) {
        int32_t v0 = s->chunk_vals[0][j], a, d, h, g, k;
        vals[j] = oo_add32(oo_imul32(v0, mixv) / 16384, base);
        a = (int16_t)oo_sar32(oo_imul32(v0, mixv), 14) + (int16_t)rest;
        d = level;
        while (a > 0x8000) {
            a = oo_sar32(a, 1);
            d = oo_sar32(d, 1);
        }
        if (d == 0) d = 1;
        h = (a > 0 && d > 0) ? oo_sar32(d, 1) : -oo_sar32(d, 1);
        g = (int16_t)oo_sar32(oo_imul32(oo_add32(oo_imul32(a, 16384), h) / d, mixr), 14);
        if (s->chunk_len[j] > 0) {
            x87_t gn = x87_from_i32(g), gv = x87_from_i32(mixv);
            for (k = 0; k < s->chunk_len[j]; ++k, ++voiced, ++noise, ++out)
                *out = x87_to_f64(x87_mul(
                    x87_add(x87_mul(x87_from_f64(*noise), gn), x87_mul(x87_from_f64(*voiced), gv)), q14));
        }
    }
}

/* A3s.dll 0x2341BC60 */
void oo_fs_band_level(oo_fsynth *s, int32_t b, double *buf)
{
    const double *t = s->track[4 + b];
    int32_t j, k;
    x87_t q14;

    OO_COVER("fs_band_level");
    if (s->chunk_count <= 0) return;
    q14 = x87_from_f64(Q14);
    for (j = 0; j < s->chunk_count; ++j)
        for (k = 0; k < s->chunk_len[j]; ++k, ++buf)
            *buf = x87_to_f64(x87_mul(x87_mul(x87_from_f64(t[j]), x87_from_f64(*buf)), q14));
}

/* A3s.dll 0x2341B950 */
void oo_fs_pulse_reset(oo_fsynth *s, double num, double den)
{
    const x87_t r4 = x87_from_i32(oo_imul32(s->settings->w[0], 4));
    const int32_t at = s->pulse_end, len = s->pulse_len;

    OO_COVER("fs_pulse_reset");
    s->pulse_acc = 0.0;
    s->pulse_acc_prev = 0.0;
    s->carry = 0.0;
    s->pulse_pos = at;
    s->shape_pos = len ? oo_div_round(oo_imul32(at, 18), len) : 0;
    s->phase = x87_to_f64(x87_div(
        x87_mul(x87_div(x87_mul(r4, x87_from_i32(at)), x87_from_i32(len)), x87_from_f64(num)), x87_from_f64(den)));
}

/* A3s.dll 0x2341D490 */
uint8_t oo_fs_pulse(oo_fsynth *s, double *out, double pitch, double speed, int32_t *count)
{
    const x87_t r4 = x87_from_i32(oo_imul32(s->settings->w[0], 4));
    const x87_t step = x87_div(r4, x87_from_i32(s->pulse_len)); /* rate x 4 / pulse length */
    const x87_t a4 = x87_from_f64(pitch), a5 = x87_from_f64(speed), zero = x87_zero();
    int32_t i = 0;
    uint8_t done = 0;

    OO_COVER("fs_pulse");
    while (i < *count) {
        s->pulse_acc_prev = s->pulse_acc;
        s->pulse_acc = x87_to_f64(x87_add(a5, x87_from_f64(s->pulse_acc)));
        s->phase = x87_to_f64(x87_add(x87_from_f64(s->phase), a4));
        *out = s->carry;
        s->carry = x87_to_f64(zero);
        if (x87_cmp(r4, x87_from_f64(s->phase)) == -1) { /* a period is over */
            if (s->pulse_pos < s->pulse_len) {
                OO_COVER("fs_pulse/overrun");
                s->phase = x87_to_f64(zero);
            } else {
                s->pulse_pos = 0;
                s->shape_pos = 0;
                s->phase = x87_to_f64(x87_sub(x87_from_f64(s->phase), r4));
            }
        }
        while (x87_cmp(step, x87_from_f64(s->pulse_acc)) == -1 && !done) {
            x87_t v, d1, t;
            if (s->pulse_pos < s->pulse_len) {
                v = x87_from_i32(s->pulse[s->pulse_pos]);
                s->pulse_pos++;
                if (s->pulse_pos == s->pulse_end) done = 1;
            } else {
                v = zero; /* between pulses */
            }
            /* the sample is shared between this output sample and the next */
            d1 = x87_sub(step, x87_from_f64(s->pulse_acc_prev));
            t = x87_div(x87_mul(x87_sub(x87_from_f64(s->pulse_acc), step), v), a5);
            *out = x87_to_f64(x87_add(t, x87_from_f64(*out)));
            s->carry = x87_to_f64(x87_add(x87_div(x87_mul(v, d1), a5), x87_from_f64(s->carry)));
            s->pulse_acc = x87_to_f64(x87_sub(x87_from_f64(s->pulse_acc), step));
            s->pulse_acc_prev = x87_to_f64(x87_sub(x87_from_f64(s->pulse_acc_prev), step));
        }
        s->shape_pos = oo_add32(oo_imul32(s->pulse_pos, 17), oo_sar32(s->pulse_len, 1)) / s->pulse_len;
        if (s->shape_pos >= 18) s->shape_pos = 17;
        ++out;
        ++i;
        if (done) break;
    }
    *count = i;
    return done;
}

/* The pitch track (13) at chunk j, indexed as the original does: past its
 * end the index runs on into the next track. */
static double *pitch_track(oo_fsynth *s, int32_t j)
{
    return (double *)((char *)s + offsetof(oo_fsynth, track) +
                      ((size_t)13 * OO_FS_CHUNKS + (size_t)j) * sizeof(double));
}

/* A3s.dll 0x2341D680 */
int32_t oo_fs_pulse_chunks(oo_fsynth *s, double *out, int32_t *vals)
{
    int32_t j = s->chunk_count, total = 0;
    int32_t *len = &s->chunk_len[j];
    uint8_t done;

    OO_COVER("fs_pulse_chunks");
    do {
        double *t = pitch_track(s, j);
        x87_t p = x87_from_i32(s->params[13]), v;
        int32_t count = 40;
        double speed;
        if (!s->changed[13]) { /* smooth the pitch */
            *t = x87_to_f64(x87_mul(p, x87_from_f64(16.0)));
            oo_biquad_run_d(&s->bq[45], t, t, 1);
            p = x87_mul(x87_from_f64(*t), x87_from_f64(0.0625));
        }
        *t = x87_to_f64(p);
        v = x87_from_f64(*pitch_track(s, j > OO_FS_CHUNKS ? OO_FS_CHUNKS : j));
        speed = x87_to_f64(x87_div(x87_mul(x87_from_f64(100.0), v), x87_from_i32(s->f6A9C4)));
        done = oo_fs_pulse(s, out, x87_to_f64(v), speed, &count);
        *vals = s->shape_pos < 18 ? s->shape[s->shape_pos] : 0;
        ++j;
        total = oo_add32(total, count);
        ++vals;
        *len++ = count;
        out += count;
    } while (!done);
    s->chunk_count = j;
    return total;
}

/* ---- OpenOrpheus's own, when the synthesis is not exact ----
 *
 * The original cuts a block (a pitch period) into chunks of 10 samples from its
 * start, and takes the place in the pulse at each chunk's end, which sets the
 * chunk's bandwidths and so its gain. The pulse's closing spike, which excites
 * the formants, is the block's last sample: the gain it meets depends on how many
 * samples the last chunk has. Where a period is not a whole number of samples its
 * length alternates (91 and 92 at 22050 Hz for 240 Hz), and one period in a few
 * comes out louder than the rest: a roughness at a fraction of the pitch, the
 * worse the higher the pitch, when a period has only a few chunks. Here the
 * chunks are cut from the block's end, the last one of 8 samples (which leaves
 * the voices' tone as it was), and each chunk's place in the pulse is worked out
 * from its distance to the spike and the pitch, so that it is the same in every
 * period. The first chunk takes what is left, 10 to 19 samples, in the part of
 * the period where the pulse has not begun. */
enum { CHUNK = 10, LAST_CHUNK = 8 };

/* n samples as chunks from the end: their lengths into len[], never more of
 * them than the original's; returns how many. */
static int32_t chunks_from_end(int32_t n, int32_t *len)
{
    int32_t rest = n - LAST_CHUNK, count, i;

    if (n <= 0) return 0;
    if (n <= CHUNK) {
        len[0] = n;
        return 1;
    }
    count = rest >= CHUNK ? rest / CHUNK : 1;
    len[0] = rest - CHUNK * (count - 1);
    for (i = 1; i < count; ++i) len[i] = CHUNK;
    len[count] = LAST_CHUNK;
    return count + 1;
}

/* The pulse's shape `before` samples before its cut, at pitch16 / 16 Hz,
 * between two of its 18 steps as need be; 0 before the pulse begins. */
static int32_t shape_before_cut(const oo_fsynth *s, int32_t before, int32_t pitch16)
{
    /* the steps in 1/256: the pulse goes by in half a period */
    const int64_t back = (int64_t)before * pitch16 * (2 * 17 * 256 / 16) / s->settings->w[0];
    const int64_t at = (int64_t)s->pulse_end * (17 * 256) / s->pulse_len - back;
    int32_t step, part;

    if (at < 0) return 0;
    step = (int32_t)(at / 256);
    part = (int32_t)(at % 256);
    if (step >= 17) return s->shape[17];
    return (s->shape[step] * (256 - part) + s->shape[step + 1] * part) / 256;
}

/* The pulse's shape at a chunk widens the formants' bandwidths there (the
 * glottis is open) and raises the noise (oo_fs_band_mix). The pulse ends with
 * the spike that sets the formants ringing, and the open glottis of the next
 * pulse damps that ringing half a period later: at 100 Hz after 5 ms, at 400 Hz
 * after 1.25 ms, too soon for the formants to show. A high voice's vowels lose
 * their formants' peaks: in Synthetic Dave's "ah" at 400 Hz a harmonic between
 * F1 and F2 is 12 dB over the vowel's shape at 100 Hz, and with no damping 0 dB.
 * So when the synthesis is not exact the shape counts less and less from 200 Hz,
 * and from 220 Hz not at all: the formants keep the closed glottis's bandwidths,
 * and every voice at its speaking pitch is as it was. */
enum { OPEN_DAMPING_FULL = 200 * 16, OPEN_DAMPING_NONE = 220 * 16 };

/* The n samples of a block's source as chunks from chunk `first` on, with
 * their shapes into vals[]; returns the last one's index. */
static int32_t source_chunks(oo_fsynth *s, int32_t first, int32_t n, int32_t *vals)
{
    /* the pulse's speed is the pitch that its last chunk was read at */
    const x87_t pitch = x87_from_f64(*pitch_track(s, s->chunk_count - 1));
    const int32_t pitch16 = oo_crt_ftol2(x87_mul(pitch, x87_from_f64(16.0)));
    const int32_t count = chunks_from_end(n, &s->chunk_len[first]);
    int32_t i, before = n;

    OO_COVER("fs_source/chunks_from_end");
    for (i = 0; i < count; ++i) {
        int32_t v;
        before -= s->chunk_len[first + i];
        v = shape_before_cut(s, before, pitch16 > 0 ? pitch16 : 0);
        if (pitch16 >= OPEN_DAMPING_NONE) {
            OO_COVER("fs_source/closed");
            v = 0;
        } else if (pitch16 > OPEN_DAMPING_FULL) {
            OO_COVER("fs_source/closing");
            v = v * (OPEN_DAMPING_NONE - pitch16) / (OPEN_DAMPING_NONE - OPEN_DAMPING_FULL);
        }
        vals[i] = v;
    }
    return first + count - 1;
}

/* A3s.dll 0x2341D7C0 */
int32_t oo_fs_source(oo_fsynth *s, double *out, int32_t *vals)
{
    const int32_t first = s->chunk_count;
    int32_t total, p, n = 0, k = first, whole = 0;

    OO_COVER("fs_source");
    total = oo_fs_pulse_chunks(s, s->pulses, vals);
    oo_biquad_run_d(&s->bq[1], s->pulses, s->pulses, total);
    oo_biquad_run_d(&s->bq[2], s->pulses, s->pulses, total);
    oo_biquad_run_d(&s->bq[3], s->pulses, s->pulses, total);
    /* every fourth sample, carrying the phase over to the next block */
    p = s->decim_phase;
    if (p < total) {
        uint32_t m = ((uint32_t)(total - p - 1) >> 2) + 1, i;
        for (i = 0; i < m; ++i) out[n++] = (double)oo_crt_ftol2(x87_from_f64(s->pulses[p + 4 * (int32_t)i]));
        p = oo_add32(p, (int32_t)(m * 4));
    }
    s->decim_phase = p - total;
    memset(s->pulses, 0, sizeof s->pulses);
    if (!s->exact && n > 0) {
        k = source_chunks(s, first, n, vals);
    } else {
        if (n > 10) {
            int32_t c;
            for (c = 10; c < n; c += 10) {
                s->chunk_len[k++] = 10;
                whole += 10;
            }
        }
        s->chunk_len[k] = n - whole;
    }
    s->chunk_count = k + 1;
    if (s->mode == 2) { /* the last block rings on for 20 ms */
        int32_t extra = oo_imul32(s->settings->w[0], 20) / 1000;
        OO_COVER("fs_source/last");
        n = oo_add32(n, extra);
        s->chunk_len[k] = oo_add32(s->chunk_len[k], extra);
    }
    if (s->changed[13])
        oo_biquad_preset(&s->bq[45], x87_to_f64(x87_mul(x87_from_i32(s->params[13]), x87_from_f64(16.0))));
    return n;
}

/* ---- the band networks (0x2341BCC0, 0x2341C2C0) ---- */

/* The bandwidth rule table, flat, as the original indexes it. */
static int32_t bw_rule(const oo_fsynth *s, int32_t at)
{
    return *(const int32_t *)((const char *)s + offsetof(oo_fsynth, bw_table) + (size_t)at * sizeof(int32_t));
}

/* Each chunk's pitch class, 0-4, from the smoothed pitch. */
static void pitch_classes(oo_fsynth *s)
{
    int32_t j;
    for (j = 0; j < s->chunk_count; ++j) {
        int32_t c = oo_add32(oo_sub32(oo_crt_ftol2(x87_from_f64(s->track[13][j])), 101) / 33, 1);
        if (c <= 0) c = 0;
        if (c >= 4) c = 4;
        s->pitch_class[j] = c;
    }
}

/* The resonator of band b for chunk j: its frequency from the track, its
 * bandwidth from the rules, the pitch class, the band's mix and the
 * voicing (vb). With `norm`, also the gain that passes DC at gain_copy. */
static void resonator(oo_fsynth *s, oo_biquad *f, const double *track, int32_t b, int32_t j, int32_t vb, int norm)
{
    const oo_res_tables *tab = oo_global_res_tables();
    const int32_t fcount = tab->cos_count, bcount = tab->bw_count;
    int32_t freq = oo_crt_ftol2(x87_from_f64(track[j]));
    int32_t bw = oo_sar32(
        oo_add32(oo_add32(bw_rule(s, oo_add32(oo_imul32(oo_add32(s->pitch_class[j], oo_imul32(b, 5)), 49),
                                              s->chunk_vals[2 + b][j])),
                          vb),
                 4),
        3);
    x87_t a2, d, q;

    if (bw >= bcount) bw = bcount - 1;
    if (bw < 0) bw = 0;
    if (freq >= fcount) freq = fcount - 1;
    if (freq < 0) freq = 0;
    f->a1 = x87_to_f64(x87_mul(x87_from_f64(tab->cos[freq]), x87_from_f64(tab->r[bw])));
    a2 = x87_from_f64(tab->a2[bw]);
    f->a2 = x87_to_f64(a2);
    if (!norm) return;
    d = x87_sub(x87_sub(x87_one(), x87_from_f64(f->a1)), a2);
    if (x87_cmp(x87_zero(), d) == 0) {
        OO_COVER("resonator/no_gain");
        f->gain = 0.0;
        return;
    }
    q = x87_div(x87_add(x87_add(x87_one(), x87_from_f64(f->b2)), x87_from_f64(f->b1)), d);
    if (x87_cmp(q, x87_zero()) == -1) q = x87_chs(q);
    if (x87_cmp(x87_zero(), q) == 0) {
        OO_COVER("resonator/no_gain");
        f->gain = 0.0;
        return;
    }
    f->gain = x87_to_f64(x87_div(x87_from_f64(f->gain_copy), q));
}

/* F1 from band 0 less band 1, added to out[]; then the formants above F4. */
static void f1_and_high(oo_fsynth *s, int32_t top)
{
    const int32_t vb = oo_imul32(s->settings->w[30], s->voicing) / 100;
    const double *in = s->band[0];
    double *out = s->out;
    int32_t j, k, g;

    for (k = 0; k < s->n; ++k)
        s->band[0][k] = x87_to_f64(x87_sub(x87_from_f64(s->band[0][k]), x87_from_f64(s->band[1][k])));
    for (j = 0; j < s->chunk_count; ++j) {
        resonator(s, &s->bq[6], s->track[0], 0, j, vb, 1);
        oo_biquad_add_d_noB2(&s->bq[6], in, out, (int16_t)s->chunk_len[j]);
        in += s->chunk_len[j];
        out += s->chunk_len[j];
    }
    for (g = top != 4; g < s->high_count; ++g) {
        oo_biquad *f = &s->bq[11 + 5 * g];
        OO_COVER("fs_bands/high");
        oo_biquad_run_d(&f[0], s->band[4 + g], s->work, (int16_t)s->n);
        for (k = 1; k <= 3; ++k) oo_biquad_run_d(&f[k], s->work, s->work, (int16_t)s->n);
        oo_biquad_add_d(&f[4], s->work, s->out, (int16_t)s->n);
    }
}

/* A3s.dll 0x2341BCC0 */
void oo_fs_cascade(oo_fsynth *s)
{
    const int32_t top = s->high_count != 0 ? 4 : 5;
    uint8_t active = 0; /* a band before this one was heard */
    int32_t b, j, k;

    OO_COVER("fs_cascade");
    for (k = 0; k < s->n; ++k) {
        s->work[k] = 0.0;
        s->out[k] = 0.0;
    }
    pitch_classes(s);
    for (b = 1; b < top; ++b) {
        oo_biquad *f = &s->bq[6 + b];
        const int32_t vb = oo_imul32(s->settings->w[30 + b], s->voicing) / 100;
        const double *in, *track;
        double *out;
        if (b > 1 && active) {
            /* the formants so far, mixed with noise, are this band's input */
            OO_COVER("fs_cascade/chain");
            for (k = 0; k < s->n; ++k) s->out[k] = s->noise[k];
            oo_fs_band_level(s, b, s->out);
            oo_fs_band_mix(s, b, s->work, s->out);
        }
        in = s->band[b];
        if (s->params[4 + b] <= s->amp[2]) continue; /* silent */
        if (b > 1) {
            f->gain_copy = f->gain = active ? 1.0 : s->f6AA08;
        }
        track = b == 4 ? s->track_extra : s->track[b];
        out = s->work;
        for (j = 0; j < s->chunk_count; ++j) {
            resonator(s, f, track, b, j, vb, b == 1 || active);
            oo_biquad_run_d_noB2(f, in, out, (int16_t)s->chunk_len[j]);
            if (b == 1)
                oo_biquad_run_d_noB2(&s->bq[4], out, out, (int16_t)s->chunk_len[j]);
            else if (!active)
                oo_biquad_run_first(&s->bq[5], out, out, (int16_t)s->chunk_len[j]);
            in += s->chunk_len[j];
            out += s->chunk_len[j];
        }
        active = 1;
    }
    for (k = 0; k < s->n; ++k) s->out[k] = s->work[k];
    f1_and_high(s, top);
}

/* A3s.dll 0x2341C2C0 */
void oo_fs_parallel(oo_fsynth *s)
{
    const int32_t top = s->high_count != 0 ? 4 : 5;
    int32_t b, j, k;

    OO_COVER("fs_parallel");
    for (k = 0; k < s->n; ++k) s->out[k] = 0.0;
    pitch_classes(s);
    for (b = 2; b < top; ++b) {
        oo_biquad *f = &s->bq[6 + b];
        const int32_t vb = oo_imul32(s->settings->w[30 + b], s->voicing) / 100;
        const double *in = s->band[b], *track = b == 4 ? s->track_extra : s->track[b];
        double *out = s->out;
        for (j = 0; j < s->chunk_count; ++j) {
            resonator(s, f, track, b, j, vb, 0);
            oo_biquad_add_d_noB2(f, in, out, (int16_t)s->chunk_len[j]);
            in += s->chunk_len[j];
            out += s->chunk_len[j];
        }
    }
    {
        /* F2 through its resonator and the extra filter */
        const int32_t vb = oo_imul32(s->settings->w[31], s->voicing) / 100;
        const double *in = s->band[1];
        double *work = s->work, *out = s->out;
        for (j = 0; j < s->chunk_count; ++j) {
            resonator(s, &s->bq[7], s->track[1], 1, j, vb, 1);
            oo_biquad_run_d_noB2(&s->bq[7], in, work, (int16_t)s->chunk_len[j]);
            oo_biquad_add_d_noB2(&s->bq[4], work, out, (int16_t)s->chunk_len[j]);
            in += s->chunk_len[j];
            work += s->chunk_len[j];
            out += s->chunk_len[j];
        }
    }
    f1_and_high(s, top);
}

/* The louder a voice and the higher its pitch, the further its samples go past
 * what 16 bits hold (by 30% for some at twice their own pitch), and the original
 * cuts them flat: a distortion. Here each block's peak, known before its samples
 * are made, gives the gain that keeps it whole. The gain comes down over the `kept`
 * samples of the last block that have not gone out yet (s->overlap), or with none
 * of them by the first sample that needs it; it stays while the voice is as loud,
 * and goes back up slowly, all the way in a second, so that a steady vowel has one
 * gain. A voice that is never too loud is left as it is. */
static int32_t scaled(int32_t v, int32_t num, int32_t den)
{
    const int64_t x = (int64_t)v * num;
    const int32_t y = (int32_t)((x + (x < 0 ? -(den / 2) : den / 2)) / den);
    return y > 32767 ? 32767 : y < -32768 ? -32768 : y;
}

void oo_fs_limit(oo_fsynth *s, int16_t *out, int32_t n, int32_t kept, int32_t rate)
{
    const int64_t most = (int64_t)OO_FS_LIMIT * OO_FS_FULL;
    const int32_t from = s->limit_gain;
    int32_t peak = 0, over = n, target = OO_FS_FULL, to = from, ramp = n, i;

    OO_COVER("fs_limit");
    for (i = 0; i < n; ++i) {
        int32_t v = s->wide[i];
        if (v > 1 << 30) v = 1 << 30;
        if (v < -(1 << 30)) v = -(1 << 30);
        s->wide[i] = v;
        if (v < 0) v = -v;
        if (v > peak) peak = v;
        if (over == n && (int64_t)v * from > most) over = i;
    }
    if (peak > OO_FS_LIMIT) target = (int32_t)(most / peak);
    if (target < 1) target = 1; /* the next block divides by it */
    if (over < n) {
        OO_COVER("fs_limit/down");
        to = target;
        ramp = over;
        if (kept > 0) {
            OO_COVER("fs_limit/down/ahead");
            for (i = 0; i < kept; ++i)
                s->overlap[i] = (int16_t)scaled(
                    s->overlap[i], from + (int32_t)((int64_t)(to - from) * (i + 1) / kept), from);
            ramp = 0;
        }
    } else if (target > from + from / 32 || target == OO_FS_FULL) {
        to = oo_add32(from, oo_imul32(n, OO_FS_FULL / 4) / (rate / 4));
        if (to > target) to = target;
    }
    for (i = 0; i < n; ++i) {
        const int32_t gain = i < ramp ? from + (int32_t)((int64_t)(to - from) * i / ramp) : to;
        out[i] = (int16_t)scaled(s->wide[i], gain, OO_FS_FULL);
    }
    s->limit_gain = to;
}

/* A3s.dll 0x2341D940 */
int32_t oo_fs_block(oo_fsynth *s, const int16_t *params, const oo_source *source, uint8_t *first, uint8_t *last,
                    uint8_t cascade, uint8_t join, uint8_t all, uint8_t all_pitch, uint8_t flags, int16_t *block)
{
    uint8_t reset = 0; /* cross-fade with the previous block */
    int32_t chunks, kept, made, i, at, b;

    OO_COVER("fs_block");
    s->mode = 1;
    if (*first) {
        s->mode = 0;
        *first = 0;
    } else if (*last) {
        s->mode = 2;
        *last = 0;
    }
    oo_fs_set_params(s, source, params, 1, flags);
    oo_fs_changes(s, all, all_pitch, &reset);
    /* The original's formant voices ask for the join at every block: the filters
     * are cleared and the block starts again from half a period before, faded into
     * the last one. A high voice's formants ring on for several periods, and
     * cutting that off in each is a roughness, above 4.5 kHz most of all (at 400 Hz
     * 11 dB under the harmonics there, against 32 at 100 Hz). When the synthesis is
     * not exact the filters carry on, as the original's do without the join, and
     * start again only where the formants jump. */
    reset = (uint8_t)(reset || (join && s->exact));
    /* The original also works out the pitch period here (the rate over the
     * pitch, limited to 32-640 Hz) and passes it down to 0x2341D680, which
     * does not use it. */
    chunks = !s->exact ? chunks_from_end(s->overlap_len, s->chunk_len)
                       : s->overlap_len ? (s->overlap_len - 1) / 10 + 1 : 0;
    memset(s->voice, 0, sizeof s->voice);
    memset(s->chunk_vals[0], 0, sizeof s->chunk_vals[0]);
    if (reset) {
        /* start from the source kept from the last block, filters cleared */
        OO_COVER("fs_block/reset");
        for (i = 0; i < s->overlap_len; ++i) s->voice[i] = s->tail[i];
        if (chunks > 0) memcpy(s->chunk_vals[0], s->tail_chunks, (size_t)chunks * sizeof(int32_t));
        s->chunk_count = s->exact ? 0 : chunks; /* when not exact, its chunks are in place */
        if (s->exact && s->overlap_len > 0) {
            int32_t whole = 0;
            if (s->overlap_len > 10) {
                int32_t c = 10;
                do {
                    s->chunk_len[s->chunk_count++] = 10;
                    c += 10;
                    whole += 10;
                } while (c < s->overlap_len);
            }
            s->chunk_len[s->chunk_count++] = s->overlap_len - whole;
        }
        s->bq[0].w2 = 0.0;
        s->bq[0].w1 = 0.0;
        kept = 0;
        oo_fs_clear_filters(s);
    } else {
        kept = s->overlap_len;
        s->overlap_len = 0;
        chunks = 0;
        s->chunk_count = 0;
    }
    made = oo_fs_source(s, &s->voice[s->overlap_len], &s->chunk_vals[0][chunks]);
    s->n = oo_add32(s->overlap_len, made);
    if (s->mode == 2) {
        s->next_overlap = 0;
    } else {
        int32_t v = oo_imul32(made, 50) / 100;
        if (v <= 0) v = 0;
        if (v >= OO_FS_TAIL) v = OO_FS_TAIL;
        s->next_overlap = v;
    }
    /* keep the last half of the source for the next block */
    if (s->exact) {
        chunks = s->next_overlap ? (s->next_overlap - 1) / 10 + 1 : 0;
    } else {
        int32_t len[OO_FS_CHUNKS];
        chunks = chunks_from_end(s->next_overlap, len);
    }
    memset(s->tail, 0, sizeof s->tail);
    memset(s->tail_chunks, 0, sizeof s->tail_chunks);
    for (i = s->next_overlap - 1, at = s->n - 1; i >= 0; --i, --at) s->tail[i] = s->voice[at];
    for (i = chunks - 1, at = s->chunk_count - 1; i >= 0; --i, --at) s->tail_chunks[i] = s->chunk_vals[0][at];

    oo_biquad_run_first(&s->bq[0], s->voice, s->voice, (int16_t)s->n);
    oo_fs_smooth(s);
    oo_fs_noise(s, s->noise, s->n);
    for (b = 0; b < OO_FS_BANDS; ++b) {
        oo_fs_band_mix(s, b, s->voice, s->noise);
        oo_fs_band_level(s, b, s->band[b]);
    }
    if (reset) oo_fs_clear_filters(s);
    if (cascade) {
        OO_COVER("fs_block/cascade");
        for (b = 0; b < 5; ++b) s->bq[6 + b].gain_copy = s->bq[6 + b].gain = s->band_gain[b];
        oo_fs_cascade(s);
    } else {
        oo_fs_parallel(s);
    }
    if (s->exact) {
        oo_biquad_run_d16(&s->bq[31], s->out, block, s->n);
    } else {
        if (s->mode == 0) s->limit_gain = OO_FS_FULL;
        oo_biquad_run_d32(&s->bq[31], s->out, s->wide, s->n);
        oo_fs_limit(s, block, s->n, kept, s->settings->w[0]);
    }
    if (reset) {
        oo_fade_linear(block, s->n, s->overlap_len, 0);
        oo_fade_linear(s->overlap, s->overlap_len, 0, s->overlap_len);
        oo_overlap_add(block, s->overlap, s->n, s->overlap_len, s->next_overlap);
        s->n = oo_sub32(s->n, s->next_overlap);
    } else {
        (void)oo_overlap_shift(block, s->overlap, s->n, kept, s->next_overlap);
        s->n = oo_add32(s->n, oo_sub32(kept, s->next_overlap));
    }
    s->overlap_len = s->next_overlap;
    /* The original's last block ends far from 0, some 20 ms after the last pulse:
     * the source's slowest filter takes longer to come back to it. A click, so when
     * the synthesis is not exact the ringing is brought down to 0. */
    if (s->mode == 2 && !s->exact) {
        const int32_t extra = oo_imul32(s->settings->w[0], 20) / 1000;
        OO_COVER("fs_block/last_faded");
        if (extra <= s->n) oo_ending_fade(block + s->n - extra, extra);
    }
    return s->n;
}

/* ---- the reset (0x2341E400) and the filter design (0x2341E3A0) ---- */

/* A3s.dll 0x2340BAE0: sqrt(|(b1 b1 + b1 a1 - a2) / (-a2 - a1 a1 / 4)|), or
 * 0 when the numerator is not positive or the denominator is 0. */
static x87_t biquad_ratio(const oo_biquad *f)
{
    const x87_t zero = x87_zero(), b1 = x87_from_f64(f->b1), a1 = x87_from_f64(f->a1);
    x87_t t, u, q;

    OO_COVER("biquad_ratio");
    t = x87_sub(x87_add(x87_mul(b1, b1), x87_mul(b1, a1)), x87_from_f64(f->a2));
    if (x87_cmp(t, zero) != 1) return zero;
    u = x87_sub(x87_chs(x87_from_f64(f->a2)), x87_mul(x87_mul(a1, a1), x87_from_f64(0.25)));
    if (x87_cmp(zero, u) == 0) return zero;
    q = x87_div(t, u);
    if (x87_cmp(q, zero) == -1) q = x87_chs(q);
    return oo_crt_sqrt(q); /* jmp __CIsqrt */
}

/* (1 + b2 + b1) / (1 - a1 - a2), made positive, as a double; 0 when the
 * denominator is 0. */
static double dc_ratio(const oo_biquad *f)
{
    x87_t d = x87_sub(x87_sub(x87_one(), x87_from_f64(f->a1)), x87_from_f64(f->a2)), q;
    if (x87_cmp(x87_zero(), d) == 0) return 0.0;
    q = x87_div(x87_add(x87_add(x87_one(), x87_from_f64(f->b2)), x87_from_f64(f->b1)), d);
    if (x87_cmp(q, x87_zero()) == -1) q = x87_chs(q);
    return x87_to_f64(q);
}

/* A3s.dll 0x2341CD30: the gains of the five band filters. */
static void band_gains(oo_fsynth *s, uint8_t cascade)
{
    const int32_t rate = s->settings->w[0];
    const int32_t at = rate > 10000 ? 5000 : rate / 2 - 100;
    oo_biquad a, b;
    double r7, qa, qb, g;
    x87_t inv;

    OO_COVER("band_gains");
    oo_biquad_init(&a, 2, 500, oo_sub32(0, oo_sar32(s->settings->w[16], 1)), 0, 0, 0, rate);
    oo_biquad_init(&b, 0, 0, 0, 1, 0, -640, rate);
    r7 = x87_to_f64(biquad_ratio(&s->bq[7]));
    qa = dc_ratio(&a);
    qb = dc_ratio(&b);
    g = x87_to_f64(x87_mul(x87_div(x87_from_f64(qb), oo_biquad_response(&b, at)),
                           x87_div(x87_from_f64(qa), x87_from_f64(r7))));
    inv = x87_div(x87_one(), oo_biquad_response(&s->bq[5], at));
    s->f6AA08 = x87_to_f64(inv);
    s->band_gain[0] = -g;
    s->band_gain[1] = g;
    if (cascade) {
        s->band_gain[2] = 1.0;
        s->band_gain[3] = 1.0;
        s->band_gain[4] = 1.0;
    } else {
        s->band_gain[2] = x87_to_f64(x87_chs(inv));
        s->band_gain[4] = x87_to_f64(x87_chs(inv));
        s->band_gain[3] = x87_to_f64(inv);
    }
}

/* A3s.dll 0x2341CEE0 */
static void copy_band_gains(oo_fsynth *s)
{
    int32_t k;
    for (k = 0; k < 5; ++k) s->bq[6 + k].gain_copy = s->bq[6 + k].gain = s->band_gain[k];
}

/* A3s.dll 0x2341DE60: the band resonators at their resting frequencies. */
static void design_bands(oo_fsynth *s, uint8_t cascade)
{
    const int32_t rate = s->settings->w[0], z = cascade ? 0 : 1;

    OO_COVER("design_bands");
    oo_biquad_design(&s->bq[6], 2, 250, oo_sar32(oo_sub32(0, s->settings->w[15]), 1), 0, 0, 0, rate);
    oo_biquad_design(&s->bq[7], 2, 500, oo_sar32(oo_sub32(0, s->settings->w[16]), 1), 1, 0, -640, rate);
    oo_biquad_design(&s->bq[8], 2, 1500, oo_sar32(oo_sub32(0, s->settings->w[17]), 1), z, 0, 0, rate);
    oo_biquad_design(&s->bq[9], 2, 2500, oo_sar32(oo_sub32(0, s->settings->w[18]), 1), z, 0, 0, rate);
    oo_biquad_design(&s->bq[10], 2, 3500, oo_sar32(oo_sub32(0, s->settings->w[19]), 1), z, 0, 0, rate);
    oo_biquad_design(&s->bq[4], 1, 0, -270, 1, 0, 270, rate);
    oo_biquad_unity_dc(&s->bq[4]);
    oo_biquad_design(&s->bq[5], 0, 0, 0, 1, 0, 0, rate);
    band_gains(s, cascade);
    copy_band_gains(s);
}

/* A3s.dll 0x2341C950: the formants above F4, the source filters and the
 * output filter. */
static void design_high_and_source(oo_fsynth *s)
{
    static const double top[4] = {-1.0, 1.0, -1.0, 1.0};
    const int32_t rate = s->settings->w[0];
    double acc[4];
    int32_t g, k;

    OO_COVER("design_high_and_source");
    for (g = 0; g < s->high_count; ++g) {
        oo_biquad *f = &s->bq[11 + 5 * g];
        const int32_t bw = oo_sub32(0, s->high_bw[g]);
        oo_biquad_design(&f[0], 2, s->high_lo[g], bw, 1, 0, 0, rate);
        oo_biquad_design(&f[1], 2, s->high_f[g], bw, 2, s->high_f[g], oo_sub32(0, s->high_bw2[g]), rate);
        oo_biquad_design(&f[2], 2, s->high_hi[g], bw, 1, 0, 0, rate);
        oo_biquad_design(&f[3], 0, 0, 0, 1, oo_sar32(rate, 1), 0, rate);
        oo_biquad_design(&f[4], 0, 0, 0, 1, oo_sar32(rate, 1), 0, rate);
    }
    /* each formant's middle filter scaled to +-1 at its frequency */
    for (g = 0; g < s->high_count; ++g) {
        x87_t p = x87_one();
        acc[g] = 1.0;
        for (k = 0; k < 5; ++k) {
            p = x87_mul(oo_biquad_response(&s->bq[11 + 5 * g + k], s->high_f[g]), x87_from_f64(acc[g]));
            acc[g] = x87_to_f64(p);
        }
        s->bq[13 + 5 * g].gain_copy = s->bq[13 + 5 * g].gain = x87_to_f64(x87_div(x87_from_f64(top[g]), p));
    }
    {
        /* and their first filter to the F5 band's level at 3500 Hz */
        const x87_t m =
            x87_abs(x87_mul(oo_biquad_response(&s->bq[10], 3500), x87_from_f64(s->bq[10].gain_copy)));
        for (k = 0; k < oo_imul32(s->high_count, 5); k += 5) {
            oo_biquad *f = &s->bq[11 + k];
            f->gain_copy = f->gain = x87_to_f64(x87_mul(x87_from_f64(f->gain_copy), m));
        }
    }
    oo_biquad_design(&s->bq[0], 1, 0, -8, 1, 0, -640, rate);
    oo_biquad_normalize(&s->bq[0], 2000);
    /* the source filters, designed for 40000 Hz whatever the rate */
    oo_biquad_design(&s->bq[1], 2, 1547, -1544, 2, 16820, 0, 40000);
    oo_biquad_design(&s->bq[2], 2, 3702, -816, 2, 7657, 0, 40000);
    oo_biquad_design(&s->bq[3], 2, 4543, -222, 2, 6134, 0, 40000);
    oo_biquad_set_gain_at(&s->bq[1], 3.9, 2000);
    oo_biquad_normalize(&s->bq[2], 2000);
    oo_biquad_normalize(&s->bq[3], 2000);
    oo_biquad_design(&s->bq[31], 1, 0, -640, 0, 0, 0, rate);
    oo_biquad_set_gain_at(&s->bq[31], 1.0, 2000);
}

/* A3s.dll 0x2341CC70: the parameter smoothing, at the chunk rate. */
static void design_smoothing(oo_fsynth *s)
{
    const int32_t crate = s->settings->w[1];
    const int32_t bw = oo_imul32(crate, -47) / 5000, bw_pitch = oo_imul32(crate, -14) / 2000;
    int32_t k;

    OO_COVER("design_smoothing");
    for (k = 0; k < 12; ++k) {
        oo_biquad_design(&s->bq[32 + k], 2, 0, bw, 0, 0, 0, crate);
        oo_biquad_unity_dc(&s->bq[32 + k]);
        s->bq[32 + k].w2 = 0.0;
        s->bq[32 + k].w1 = 0.0;
    }
    oo_biquad_design(&s->bq[45], 2, 0, bw_pitch, 0, 0, 0, crate);
    oo_biquad_unity_dc(&s->bq[45]);
    s->bq[45].w2 = 0.0;
    s->bq[45].w1 = 0.0;
}

/* A3s.dll 0x2341E3A0 */
void oo_fs_design(oo_fsynth *s, uint8_t cascade)
{
    int32_t k;

    OO_COVER("fs_design");
    design_bands(s, cascade);
    design_high_and_source(s);
    design_smoothing(s);
    s->bq[0].w2 = 0.0;
    s->bq[0].w1 = 0.0;
    oo_fs_clear_filters(s);
    for (k = 1; k <= 3; ++k) {
        s->bq[k].w2 = 0.0;
        s->bq[k].w1 = 0.0;
    }
}

/* A3s.dll 0x2341E400 */
void oo_fs_reset(oo_fsynth *s, uint8_t cascade)
{
    int32_t k, b;

    OO_COVER("fs_reset");
    oo_fs_design(s, cascade);
    for (k = 0; k < OO_FS_MAX; ++k) {
        s->noise[k] = 0.0;
        s->voice[k] = 0.0;
        s->work[k] = 0.0;
        s->out[k] = 0.0;
    }
    for (b = 0; b < OO_FS_BANDS; ++b)
        for (k = 0; k < s->n; ++k) s->band[b][k] = 0.0;
    for (k = 0; k < OO_FS_TAIL; ++k) {
        s->overlap[k] = 0;
        s->tail[k] = 0.0;
    }
    memset(s->tail_chunks, 0, sizeof s->tail_chunks);
    memcpy(s->params, oo_global_default_params(), sizeof s->params);
    memcpy(s->prev_params, oo_global_default_params(), sizeof s->prev_params);
    oo_fs_pulse_reset(s, 100.0, (double)(10000 / s->f6A9C0));
    s->voicing = 0;
    s->was_unvoiced = 1;
    s->unvoiced = 1;
    s->full_voice = 0;
    s->next_overlap = 0;
    s->overlap_len = 0;
    s->f6A9B0 = 0;
}

/* ---- the constructor (0x2341DFE0) ---- */

/* operator new's size for n doubles: all ones when it overflows */
static uint32_t doubles_size(int32_t n)
{
    const uint64_t bytes = (uint64_t)(uint32_t)n * 8u;
    return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes;
}

/* A3s.dll 0x2340B660 */
void oo_fs_tables(int32_t rate)
{
    oo_res_tables *t = oo_global_res_tables();
    const x87_t r87 = x87_from_i32(rate);
    const double rate_d = x87_to_f64(r87);
    const double w = x87_to_f64(x87_div(x87_from_f64(6.28319), r87)); /* the original's 2 pi */
    int32_t i;

    OO_COVER("fs_tables");
    t->refs = oo_add32(t->refs, 1);
    if (t->refs > 1) return;
    OO_COVER("fs_tables/build");
    t->cos_count = oo_freq_warp(oo_sar32(rate, 1));
    t->cos = (double *)oo_plat_new(doubles_size(t->cos_count));
    for (i = 0; i < t->cos_count; ++i) {
        x87_t c = x87_from_f64(
            oo_crt_cos(x87_to_f64(x87_mul(x87_from_i32(oo_freq_unwarp(i)), x87_from_f64(w)))));
        t->cos[i] = x87_to_f64(x87_add(c, c));
    }
    t->bw_count = 100;
    t->r = (double *)oo_plat_new(doubles_size(t->bw_count));
    t->a2 = (double *)oo_plat_new(doubles_size(t->bw_count));
    for (i = 0; i < t->bw_count; ++i) {
        const x87_t b = x87_from_i32(oo_imul32(i, 8));
        const double b_d = x87_to_f64(b);
        t->r[i] = oo_crt_exp(
            x87_to_f64(x87_chs(x87_div(x87_mul(b, x87_from_f64(3.14159)), x87_from_f64(rate_d)))));
        t->a2[i] = -oo_crt_exp(x87_to_f64(
            x87_chs(x87_div(x87_mul(x87_from_f64(b_d), x87_from_f64(6.28319)), x87_from_f64(rate_d)))));
    }
}

/* A3s.dll 0x2340B7B0 */
void oo_fs_release_tables(void)
{
    oo_res_tables *t = oo_global_res_tables();

    OO_COVER("fs_release_tables");
    if (t->refs > 0) t->refs -= 1;
    if (t->refs != 0) return;
    OO_COVER("fs_release_tables/free");
    if (t->cos) oo_plat_free(t->cos);
    if (t->r) oo_plat_free(t->r);
    if (t->a2) oo_plat_free(t->a2);
    t->cos = NULL;
    t->r = NULL;
    t->a2 = NULL;
    t->cos_count = 0;
    t->bw_count = 0;
}

/* A3s.dll 0x2341CF40. The original then runs its filter arrays' destructors,
 * which do nothing. */
void oo_fs_destruct(oo_fsynth *s)
{
    OO_COVER("fs_destruct");
    if (s->settings) oo_plat_free(s->settings);
    s->settings = NULL;
    oo_fs_release_tables();
}

/* A3s.dll 0x2341B070 */
void oo_fs_settings_init(oo_fsettings *st, int32_t rate)
{
    /* words 7-34, from the original's data at 0x23451A60 (read only) */
    static const int32_t rules[28] = {
        0,   -16, -25, -42, -50, -67, -80, -93, /* 7-14: each band's voicing offset */
        180, 60,  70,  90,  200,                /* 15-19: bandwidths at rest */
        0,   200, 100, 100, 100,                /* 20-24: per pitch class, x 1/16 */
        0,   200, 300, 300, 300,                /* 25-29: per class step, x 1/64 */
        0,   120, 70,  90,  0,                  /* 30-34: each band's voicing bandwidth */
    };
    int32_t k;

    OO_COVER("fs_settings_init");
    st->w[2] = 100;
    st->w[3] = 5;
    st->w[4] = 90;
    st->w[5] = 32;
    st->w[6] = 528;
    st->w[46] = 140;
    st->w[0] = rate;
    st->w[1] = rate / 10;
    for (k = 0; k < 28; ++k) st->w[7 + k] = rules[k];
    for (k = 35; k <= 39; ++k) st->w[k] = 0; /* from globals at 0x2347D734 that nothing writes */
    st->w[40] = 12;
    st->w[41] = 250;
    st->w[42] = 50;
    st->w[43] = 4;
    st->w[44] = 450;
    st->w[45] = 4700;
}

/* A3s.dll 0x2341D010 */
void oo_fs_init(oo_fsynth *s, int32_t rate)
{
    oo_fsettings *st;
    x87_t v, acc;
    double v_d, acc_d, step_d;
    int32_t k, i, j, m, row;

    OO_COVER("fs_init");
    oo_fs_tables(rate);
    oo_fs_settings_init(s->settings, rate);
    st = s->settings;

    /* levels: 1 dB steps from +6 dB down, through pow() */
    v = x87_from_f64(600.0);
    v_d = x87_to_f64(v);
    for (k = 63; k >= 0; --k) {
        const double p = oo_crt_pow(10.0, x87_to_f64(x87_div(v, x87_from_f64(2000.0))));
        s->amp[k] = oo_crt_ftol2(x87_mul(x87_from_f64(p), x87_from_f64(16384.0)));
        v = x87_sub(x87_from_f64(v_d), x87_from_f64(100.0));
        v_d = x87_to_f64(v);
    }
    s->amp[1] = 0;
    s->amp[0] = 0;

    /* voiced/noise mixes: square roots of equal steps */
    acc = x87_zero();
    acc_d = 0.0;
    step_d = (double)st->w[6];
    for (k = 0; k < 32; ++k) {
        const x87_t root = oo_crt_sqrt(x87_mul(acc, x87_from_f64(Q14)));
        s->mix[k] = oo_crt_ftol2(x87_mul(root, x87_from_f64(16384.0)));
        acc = x87_add(x87_from_f64(step_d), x87_from_f64(acc_d));
        acc_d = x87_to_f64(acc);
    }
    s->mix[31] = 0x4000;

    for (k = 0; k <= 3; ++k) s->threshold[k] = (int16_t)st->w[41];
    for (k = 4; k <= 11; ++k) s->threshold[k] = (int16_t)st->w[40];
    s->threshold[13] = (int16_t)st->w[42];
    s->threshold[12] = 50;
    s->threshold[14] = 100;

    /* bandwidth rules: 25 rows (band x pitch class) of 49 mixes */
    row = 0;
    for (i = 0; i < 5; ++i) {
        const x87_t a = x87_from_i32(st->w[15 + i]), c = x87_mul(x87_from_i32(st->w[25 + i]), x87_from_f64(0.015625));
        x87_t b = x87_mul(x87_from_i32(st->w[20 + i]), x87_from_f64(0.0625));
        for (m = 0; m < 5; ++m, ++row) {
            for (j = 0; j <= 48; ++j) s->bw_table[row][j] = oo_crt_ftol2(x87_add(x87_mul(x87_from_i32(j), b), a));
            b = x87_add(b, c);
        }
    }

    /* the noise: its gain, the burst, and a table from rand() */
    s->f6A990 = 1017;
    s->f6A994 = 4821;
    s->f6A998 = 0x4000;
    s->noise_gain = oo_crt_ftol2(
        x87_mul(oo_crt_sqrt(x87_div(x87_from_i32(st->w[46]), x87_from_i32(st->w[0]))), x87_from_f64(16384.0)));
    s->burst_len = oo_imul32(st->w[3], st->w[0]) / 1000;
    s->burst_value = oo_crt_ftol2(x87_mul(oo_crt_sqrt(x87_from_i32(s->burst_len)), x87_from_i32(s->noise_gain)));
    s->burst_pos = oo_imul32(st->w[4], s->burst_len) / 100;
    s->decim_phase = 0;
    memset(s->noise_table, 0, sizeof s->noise_table);
    for (k = 0; k < 12; ++k)
        for (i = 0; i < OO_FS_NOISE; ++i) {
            const int32_t n = oo_imul32(oo_sub32(oo_crt_rand(), 0x3FFF), s->noise_gain) / 32768;
            s->noise_table[i] = x87_to_f64(x87_add(x87_from_i32(n), x87_from_f64(s->noise_table[i])));
        }

    s->source = oo_global_default_source();
    s->pulse = oo_global_default_source()->pulse;
    s->shape = oo_global_default_shape();
    oo_fs_set_params(s, oo_global_default_source(), oo_global_default_params(), 1, 0);
    oo_fs_pulse_reset(s, 100.0, (double)(10000 / s->f6A9C0));
    s->f6A9B0 = 0;
}

/* A3s.dll 0x2341DFE0. The original also builds 46 filters here, but each
 * call acts on a temporary on its stack (the class's default constructor
 * does the same), so the object's filters are left as they were. */
oo_fsynth *oo_fs_construct(oo_fsynth *s, int32_t rate)
{
    static const int32_t high_f[4] = {3510, 4345, 5420, 6980}, high_bw[4] = {120, 160, 200, 320};
    oo_fsettings *st;
    x87_t root;
    int32_t k, half;

    OO_COVER("fs_construct");
    s->exact = oo_plat_exact_synthesis(); /* OpenOrpheus's own (oo_fsynth's end) */
    s->limit_gain = OO_FS_FULL;
    s->breath_added = 0;
    if (rate < 8000) rate = 8000;
    st = (oo_fsettings *)oo_plat_new((uint32_t)sizeof(oo_fsettings));
    if (st) oo_fs_settings_init(st, rate);
    s->settings = st;
    for (k = 0; k < 4; ++k) {
        s->high_f[k] = high_f[k];
        s->high_bw[k] = high_bw[k];
    }
    root = oo_crt_sqrt(x87_from_f64(1.6666));
    for (k = 0; k < 4; ++k) {
        const int32_t f = s->high_f[k], bw = s->high_bw[k];
        s->high_lo[k] = oo_sub32(f, oo_add32(bw, bw));
        s->high_hi[k] = oo_add32(oo_add32(bw, bw), f);
        s->high_bw2[k] = oo_crt_ftol2(x87_add(x87_mul(x87_from_i32(bw), root), x87_from_f64(0.5)));
    }
    /* the formants above F4 that fit below half the rate */
    s->high_count = 0;
    half = oo_sar32(rate, 1);
    for (k = 0; k < 4; ++k)
        if (half > oo_add32(s->high_hi[k], s->high_bw[k])) s->high_count = k + 1;
    s->chunk_count = OO_FS_CHUNKS;
    s->n = 2750;
    for (k = 0; k < s->chunk_count; ++k) s->track_extra[k] = (double)oo_freq_warp(3500);
    oo_crt_srand((uint32_t)oo_plat_time());
    memset(s->noise_table, 0, sizeof s->noise_table);
    memset(s->params, 0, sizeof s->params);
    memset(s->threshold, 0, sizeof s->threshold);
    memset(s->changed, 0, sizeof s->changed);
    s->f6A998 = 0;
    s->f6A994 = 0;
    s->f6A990 = 0;
    s->noise_gain = 0;
    s->burst = 0;
    s->burst_len = 0;
    s->burst_value = 0;
    s->burst_pos = 0;
    s->decim_phase = 0;
    oo_fs_init(s, rate);
    return s;
}
