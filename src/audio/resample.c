/*
 * resample.c - the sample-rate converter. See resample.h.
 * Decompiled from A3s.dll 3.06. Integer arithmetic only.
 */
#include "audio/resample.h"

#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "platform.h"

/*
 * State the original keeps in globals, shared by every resampler. The
 * phase of the L/M path cancels out of the sample selection (see
 * resample_ratio), so only the two decimator phases change the output.
 */
static int32_t g_phase_short;          /* A3s.dll 0x2346EA18 */
static int32_t g_phase_ratio;          /* A3s.dll 0x2346EA1C */
static int32_t g_phase_long;           /* A3s.dll 0x2346EA20 */
static int16_t g_ratio_buf[100 * 11 * 11]; /* A3s.dll 0x2346EA28: one chunk of the L/M path, L and M <= 11 */
/* A3s.dll 0x234748B0: the input with its 12 flush zeros. The original has
 * room for 13614 samples before the next global and does not check n. */
static int16_t g_flush_buf[13614];

/* The original's saturation to 16 bits. */
static int16_t sat16(int32_t x)
{
    if (x <= -32768) return -32768;
    if (x >= 32767) return 32767;
    return (int16_t)x;
}

/* One FIR output: sum of (x * c) >> 15, in 32 bits. */
static int32_t fir(const int32_t *x, const int32_t *c, int32_t taps)
{
    int32_t acc = 0, i;
    for (i = 0; i < taps; ++i) acc = oo_add32(acc, oo_sar32(oo_imul32(x[i], c[i]), 15));
    return acc;
}

/*
 * The factors the resampler has filters for (A3s.dll 0x23451100), and for
 * each one half of its symmetric 25-tap prototype filter, Q14, the centre
 * tap first (0x23450ED0: ten tables of 13 in a row, which 0x234510D8 points
 * into). Kept in one array, as in the original: a filter of more than 25
 * taps reads on into the next table, and past the last one the original
 * reads its table of pointers. The engine's filters have 25 taps.
 */
static const int32_t g_factors[10] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const int32_t g_protos[10 * 13] = {
    14941, 10439, 1635, -3137, -1553, 1494, 1426, -683, -1256, 182, 1057, 152, -836, /* 2 */
    10197, 8754, 5146, 1116, -1588, -2163, -1060, 477, 1286, 973, 1, -794, -857,     /* 3 */
    6983, 6416, 4879, 2809, 764, -755, -1466, -1372, -726, 85, 698, 895, 667,        /* 4 */
    6345, 6012, 5076, 3711, 2162, 694, -463, -1167, -1377, -1159, -659, -64, 450,    /* 5 */
    5401, 5204, 4636, 3774, 2726, 1621, 591, -255, -841, -1134, -1145, -928, -561,   /* 6 */
    4297, 4181, 3844, 3320, 2657, 1917, 1167, 470, -118, -559, -830, -931, -878,     /* 7 */
    3462, 3391, 3181, 2849, 2419, 1922, 1393, 867, 379, -41, -374, -603, -726,       /* 8 */
    2904, 2856, 2717, 2493, 2198, 1849, 1465, 1069, 679, 318, 0, -258, -452,         /* 9 */
    2531, 2497, 2398, 2238, 2025, 1768, 1480, 1174, 862, 559, 277, 26, -184,         /* 10 */
    2274, 2249, 2175, 2055, 1894, 1698, 1474, 1231, 978, 724, 478, 249, 42,          /* 11 */
};

/* The table of `factor`, or 10 when there is none. (The original also
 * checks the table's pointer, which is never NULL.) */
static int32_t factor_index(int32_t factor)
{
    int32_t i;
    for (i = 0; i < 10; ++i)
        if (g_factors[i] == factor) break;
    return i;
}

/* operator new's size for an array: all ones when it overflows. The
 * original's elements, pointers among them, are 4 bytes. */
static uint32_t array_size(int32_t n, size_t elem)
{
    const uint64_t bytes = (uint64_t)(uint32_t)n * (uint64_t)elem;
    return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes;
}

/* The constructors make the filter length odd. */
static int32_t odd_taps(int32_t taps) { return taps % 2 == 0 ? taps + 1 : taps; }

/* A3s.dll 0x23415AF0 */
oo_interpolator *oo_interp_init(oo_interpolator *itp, int32_t taps)
{
    OO_COVER("interp_init");
    itp->taps = odd_taps(taps);
    itp->up = 1;
    itp->factor = 1;
    itp->phase_taps = 0;
    itp->coef = NULL;
    itp->hist = NULL;
    itp->outs = NULL;
    return itp;
}

/* A3s.dll 0x23415690 */
static void decim_alloc(oo_decimator *dec, int32_t taps)
{
    dec->taps = odd_taps(taps);
    if (dec->taps <= 0) {
        OO_COVER("decim_init/none");
        dec->coef = NULL;
        dec->hist = NULL;
        dec->taps = 0;
        return;
    }
    dec->coef = (int32_t *)oo_plat_new(array_size(dec->taps, sizeof(int32_t)));
    dec->hist = (int32_t *)oo_plat_new(array_size(dec->taps, sizeof(int32_t)));
}

/* A3s.dll 0x23415770 */
oo_decimator *oo_decim_init(oo_decimator *dec, int32_t taps)
{
    int32_t i;

    OO_COVER("decim_init");
    decim_alloc(dec, taps);
    dec->down = 1;
    dec->factor = 1;
    if (dec->hist)
        for (i = 0; i < dec->taps; ++i) dec->hist[i] = 0;
    return dec;
}

/* A3s.dll 0x23415D60 */
void oo_resample_factors(int32_t rate_in, int32_t rate_out, int32_t *up, int32_t *down)
{
    int32_t big, small, best = rate_out, q, i, j;
    uint8_t upward;

    OO_COVER("resample_factors");
    if (rate_out == rate_in) {
        *down = 1;
        *up = 1;
        return;
    }
    if (rate_out > rate_in) {
        upward = 1;
        small = rate_in;
        big = rate_out;
    } else {
        upward = 0;
        small = rate_out;
        big = rate_in;
    }
    q = big / small;
    if (big % small != 0) {
        OO_COVER("resample_factors/search");
        for (i = 1; i < 10; ++i) {
            const int32_t l = g_factors[i], prod = oo_imul32(l, small);
            int32_t err = oo_abs32(oo_sub32(big, prod));
            if (err < best) {
                best = err;
                *up = (int16_t)l;
                *down = 1;
            }
            for (j = 0; j < i; ++j) {
                const int32_t m = g_factors[j];
                err = oo_abs32(oo_sub32(big, prod / m));
                if (err < best) {
                    best = err;
                    *up = (int16_t)l;
                    *down = (int16_t)m;
                }
            }
        }
        q = *up / *down;
        if (*up % *down != 0) goto order;
    }
    *up = q;
    *down = 1;
order:
    if (!upward) { /* the factors were found for big / small: swap them */
        const int32_t t = *up;
        *up = *down;
        *down = (int16_t)t;
    }
}

/* A3s.dll 0x23415B30 */
void oo_interp_alloc(oo_interpolator *itp, int32_t up)
{
    int32_t p;

    OO_COVER("interp_alloc");
    itp->phase_taps = oo_add32(itp->taps, up) / up;
    itp->up = up;
    itp->coef = (int32_t **)oo_plat_new(array_size(up, sizeof(int32_t *)));
    itp->hist = (int32_t **)oo_plat_new(array_size(itp->up, sizeof(int32_t *)));
    itp->outs = (int32_t *)oo_plat_new(array_size(itp->up, sizeof(int32_t)));
    for (p = 0; p < itp->up; ++p) {
        itp->coef[p] = (int32_t *)oo_plat_new(array_size(itp->phase_taps, sizeof(int32_t)));
        itp->hist[p] = (int32_t *)oo_plat_new(array_size(itp->phase_taps, sizeof(int32_t)));
    }
}

/* A3s.dll 0x23415D10 */
void oo_interp_identity(oo_interpolator *itp)
{
    int32_t p, k;

    OO_COVER("interp_identity");
    if (!itp->coef) return;
    for (p = 0; p < itp->up; ++p) {
        itp->coef[p][0] = 0x4000;
        for (k = 1; k < itp->phase_taps; ++k) itp->coef[p][k] = 0;
    }
}

/* A3s.dll 0x23415FD0. Tap n of the prototype, centred on `half`, goes to
 * phase n % up, position n / up. */
void oo_interp_design(oo_interpolator *itp, int32_t factor)
{
    const int32_t half = oo_sar32(oo_sub32(itp->taps, 1), 1);
    int32_t i, k, p, n = 0;

    OO_COVER("interp_design");
    itp->factor = factor;
    i = factor_index(factor);
    if (i == 10) {
        OO_COVER("interp_design/other");
        oo_interp_identity(itp);
        return;
    }
    for (k = 0; k < itp->phase_taps; ++k) {
        for (p = 0; p < itp->up; ++p, ++n) {
            const int32_t a = oo_abs32(oo_sub32(half, n));
            itp->coef[p][k] = a > half ? 0 : g_protos[13 * i + a];
        }
    }
}

/* A3s.dll 0x23415730. With no array, the original writes through NULL. */
static void decim_identity(oo_decimator *dec)
{
    int32_t i;
    if (dec->coef)
        for (i = 0; i < dec->taps; ++i) dec->coef[i] = 0;
    dec->coef[0] = 0x4000;
}

/* A3s.dll 0x23415EB0 */
void oo_decim_design(oo_decimator *dec, int32_t down, int32_t factor)
{
    const int32_t half = oo_sar32(oo_sub32(dec->taps, 1), 1);
    int32_t i, n;

    OO_COVER("decim_design");
    dec->down = down;
    dec->factor = factor;
    i = factor_index(factor);
    if (i == 10) {
        OO_COVER("decim_design/other");
        dec->down = 1;
        decim_identity(dec);
        return;
    }
    for (n = 0; n < dec->taps; ++n) dec->coef[n] = g_protos[13 * i + oo_abs32(oo_sub32(half, n))];
}

/* A3s.dll 0x234162E0 */
void oo_resample_setup(oo_decimator *dec, oo_interpolator *itp, int32_t rate_in, int32_t rate_out)
{
    /* The original does not initialise these: they stay as they were on
     * its stack when no factor pair does better than rate_out, which the
     * engine's rates never meet. */
    int32_t up = 1, down = 1, larger;

    OO_COVER("resample_setup");
    oo_resample_factors(rate_in, rate_out, &up, &down);
    larger = up > down ? up : down;
    oo_interp_free(itp);
    oo_interp_alloc(itp, up);
    oo_interp_clear(itp);
    oo_interp_identity(itp);
    oo_interp_design(itp, larger);
    oo_decim_design(dec, down, down);
}

/* A3s.dll 0x23415CA0 */
void oo_interp_clear(oo_interpolator *itp)
{
    int32_t k, i;
    OO_COVER("interp_clear");
    if (itp->hist) {
        for (k = 0; k < itp->up; ++k)
            for (i = 0; i < itp->phase_taps; ++i) itp->hist[k][i] = 0;
    }
    if (itp->outs) {
        for (k = 0; k < itp->up; ++k) itp->outs[k] = 0;
    }
}

/* A3s.dll 0x23415700 */
void oo_decim_clear(oo_decimator *dec)
{
    int32_t i;
    OO_COVER("decim_clear");
    if (dec->hist) {
        for (i = 0; i < dec->taps; ++i) dec->hist[i] = 0;
    }
}

/* A3s.dll 0x23416090 */
int32_t oo_interp_run(oo_interpolator *itp, const int16_t *src, int16_t *dst, int32_t n, int32_t up,
                      int32_t factor, uint8_t sum_phases)
{
    int32_t s, k, i;

    if (up != itp->up || factor != itp->factor) {
        OO_COVER("interp_run/redesign");
        oo_interp_free(itp);
        oo_interp_alloc(itp, up);
        oo_interp_clear(itp);
        oo_interp_identity(itp);
        oo_interp_design(itp, factor);
    }
    if (itp->up == 1) {
        OO_COVER("interp_run/copy");
        memcpy(dst, src, (size_t)n * 2u);
        return n;
    }
    if (sum_phases) {
        /* Phases j > k still hold their output for the previous input
         * sample, so each output also sums those. */
        OO_COVER("interp_run/sum");
        for (s = 0; s < n; ++s, ++src) {
            for (k = 0; k < itp->up; ++k) {
                int32_t *h = itp->hist[k], sum = 0, j;
                for (i = itp->phase_taps - 1; i > 0; --i) h[i] = h[i - 1];
                h[0] = *src;
                itp->outs[k] = fir(itp->coef[k], h, itp->phase_taps);
                for (j = 0; j < itp->up; ++j) sum = oo_add32(sum, itp->outs[j]);
                *dst++ = sat16(sum);
            }
        }
    } else {
        /* the textbook polyphase interpolator; no caller uses it */
        OO_COVER("interp_run/plain");
        for (s = 0; s < n; ++s, ++src) {
            for (k = 0; k < itp->up; ++k) {
                int32_t *h = itp->hist[k];
                for (i = itp->phase_taps - 1; i > 0; --i) h[i] = h[i - 1];
                h[0] = *src;
            }
            for (k = 0; k < itp->up; ++k)
                *dst++ = sat16(oo_imul32(itp->up, fir(itp->hist[k], itp->coef[k], itp->phase_taps)));
        }
    }
    return oo_imul32(itp->up, n);
}

/* A3s.dll 0x234158E0: add n samples to the history, newest first. */
static void decim_push(oo_decimator *dec, const int16_t *src, int32_t n)
{
    OO_COVER("decim_push");
    int32_t k, j;
    if (n == 0) return;
    if (n < dec->taps) {
        k = dec->taps - 1;
        for (j = dec->taps - n - 1; j >= 0; --j, --k) dec->hist[k] = dec->hist[j];
        for (; k >= 0; --k) dec->hist[k] = *src++;
    } else {
        src += n - dec->taps;
        for (k = dec->taps - 1; k >= 0; --k) dec->hist[k] = *src++;
    }
}

/* A3s.dll 0x234157F0: a block of at most 2 * taps samples, one sample at a
 * time through the history. Its phase is separate from decim_long's. */
static int32_t decim_short(oo_decimator *dec, const int16_t *src, int16_t *dst, int32_t n)
{
    int32_t i = g_phase_short, end = oo_add32(n, g_phase_short), out = 0, k;

    OO_COVER("decim_short");
    for (; i < end; ++i) {
        for (k = dec->taps - 1; k > 0; --k) dec->hist[k] = dec->hist[k - 1];
        dec->hist[0] = *src++;
        if (i % dec->down == 0) {
            *dst++ = sat16(fir(dec->hist, dec->coef, dec->taps));
            out++;
        }
    }
    g_phase_short = end % dec->down;
    return out;
}

/*
 * A3s.dll 0x23415970: a longer block. Outputs whose filter reaches back
 * before the block go through the history; the rest read the block.
 *
 * Bug kept: the phase is shared by every decimator. If one with a larger M
 * has left it above this one's M, the first step comes out negative, and
 * the original reads hist[taps], writes hist[-1] and steps back before the
 * block. Nothing decimates on its own at this installation's 22050 Hz
 * output (every rate converted is lower), and tests/unit/orig_compare.c
 * stays clear of it.
 */
static int32_t decim_long(oo_decimator *dec, const int16_t *src, int16_t *dst, int32_t n)
{
    int32_t pos = 0, out = 0, k;
    int32_t step = oo_sub32(dec->down, g_phase_long) % dec->down + 1;

    OO_COVER("decim_long");
    while (pos < dec->taps + dec->down) {
        decim_push(dec, src + pos, step);
        pos += step;
        step = dec->down;
        *dst++ = sat16(fir(dec->hist, dec->coef, dec->taps));
        out++;
    }
    while (dec->down + pos - 1 < n) {
        const int16_t *p = src + (dec->down + pos - 1); /* newest sample of this output */
        int32_t acc = 0;
        for (k = 0; k < dec->taps; ++k) acc = oo_add32(acc, oo_sar32(oo_imul32(p[-k], dec->coef[k]), 15));
        *dst++ = sat16(acc);
        out++;
        pos += dec->down;
    }
    g_phase_long = oo_add32(g_phase_long, n) % dec->down;
    for (k = 0; k < dec->taps; ++k) dec->hist[k] = src[n - 1 - k];
    return out;
}

/* A3s.dll 0x23415F30 */
int32_t oo_decim_run(oo_decimator *dec, const int16_t *src, int16_t *dst, int32_t n, int32_t down, int32_t factor)
{
    if (down != dec->down || factor != dec->factor) {
        OO_COVER("decim_run/redesign");
        oo_decim_design(dec, down, factor);
    }
    if (dec->down == 1) {
        OO_COVER("decim_run/copy");
        memcpy(dst, src, (size_t)n * 2u);
        return n;
    }
    if (n > oo_add32(dec->taps, dec->taps)) return decim_long(dec, src, dst, n);
    return decim_short(dec, src, dst, n);
}

/*
 * A3s.dll 0x23416350: by L/M, in chunks of 100 M input samples:
 * interpolate by L, then keep every M-th sample. The selection always
 * starts at the chunk's first sample: the phase is added to both ends of
 * the loop and cancels out. (The decimator's own filter is not used.)
 */
static int32_t resample_ratio(oo_decimator *dec, oo_interpolator *itp, const int16_t *src, int16_t *dst,
                              int32_t n)
{
    int32_t up = itp->up, factor = dec->down > up ? dec->down : up;
    int32_t chunk = oo_imul32(dec->down, 100), pos = 0, out = 0;

    OO_COVER("resample_ratio");
    if (n <= 0) return 0;
    do {
        int32_t got, p, end, i = 0, kept = 0;
        if (chunk >= n - pos) chunk = n - pos;
        got = oo_interp_run(itp, src + pos, g_ratio_buf, chunk, up, factor, 1);
        p = g_phase_ratio;
        end = oo_add32(got, p);
        for (; p < end; p = oo_add32(p, dec->down), i += dec->down, ++kept) dst[out + kept] = g_ratio_buf[i];
        g_phase_ratio = end % dec->down;
        out += kept;
        pos += chunk;
    } while (pos < n);
    return out;
}

/* A3s.dll 0x23416430 */
int32_t oo_resample(oo_decimator *dec, oo_interpolator *itp, const int16_t *src, int16_t *dst, int32_t n,
                    uint8_t flush)
{
    int32_t up = itp->up, down = dec->down, pad = 0, total, skip, i;

    if (up == 1 && down == 1) {
        OO_COVER("resample/copy");
        memcpy(dst, src, (size_t)n * 2u);
        return n;
    }
    if (flush) {
        OO_COVER("resample/flush");
        oo_interp_clear(itp);
        if (dec->hist) {
            for (i = 0; i < dec->taps; ++i) dec->hist[i] = 0;
        }
        pad = 12;
        for (i = 0; i < n; ++i) g_flush_buf[i] = src[i];
        if (n < oo_add32(n, 12)) memset(&g_flush_buf[n], 0, 12 * sizeof g_flush_buf[0]);
        src = g_flush_buf;
    }
    if (up == 1) {
        OO_COVER("resample/decimate");
        total = oo_decim_run(dec, src, dst, oo_add32(n, pad), down, down);
        skip = down ? oo_div_round(pad, down) : 0;
    } else if (down == 1) {
        OO_COVER("resample/interpolate");
        oo_interp_run(itp, src, dst, oo_add32(n, pad), up, up, 1);
        total = oo_add32(oo_imul32(up, n), pad);
        skip = pad;
    } else {
        resample_ratio(dec, itp, src, dst, oo_add32(n, pad));
        if (down != 0) {
            total = oo_div_round(oo_add32(oo_imul32(up, n), pad), down);
            skip = oo_div_round(pad, down);
        } else {
            total = 0;
            skip = 0;
        }
    }
    if (flush) {
        /* drop the outputs that only hold the filter's delay */
        int32_t j = 0;
        for (; skip < total; ++skip, ++j) dst[j] = dst[skip];
        total = j;
    }
    return total;
}

/* A3s.dll 0x23415C00 */
void oo_interp_free(oo_interpolator *itp)
{
    int32_t i;

    OO_COVER("interp_free");
    if (itp->hist) {
        for (i = 0; i < itp->up; ++i)
            if (itp->hist[i]) oo_plat_free(itp->hist[i]);
        if (itp->hist) oo_plat_free(itp->hist);
        itp->hist = NULL;
    }
    if (itp->coef) {
        for (i = 0; i < itp->up; ++i)
            if (itp->coef[i]) oo_plat_free(itp->coef[i]);
        if (itp->coef) oo_plat_free(itp->coef);
        itp->coef = NULL;
    }
    if (itp->outs) {
        oo_plat_free(itp->outs);
        itp->outs = NULL;
    }
    itp->phase_taps = 0;
}

/* A3s.dll 0x23415FB0 */
void oo_interp_destroy(oo_interpolator *itp)
{
    OO_COVER("interp_destroy");
    oo_interp_free(itp);
    itp->up = 1;
    itp->factor = 1;
    itp->taps = 0;
}

/* A3s.dll 0x234157B0 */
void oo_decim_destroy(oo_decimator *dec)
{
    OO_COVER("decim_destroy");
    if (dec->coef) oo_plat_free(dec->coef);
    if (dec->hist) oo_plat_free(dec->hist);
    dec->coef = NULL;
    dec->hist = NULL;
    dec->taps = 0;
}
