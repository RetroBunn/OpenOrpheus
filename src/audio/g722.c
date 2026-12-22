/*
 * g722.c - the G.722 decoder. See g722.h.
 * Decompiled from A3s.dll 3.06. Integer arithmetic only; every product,
 * sum and shift wraps as the original's 32-bit code does.
 */
#include "audio/g722.h"

#include <string.h>

#include "common/coverage.h"
#include "common/intops.h"

#define MUL(a, b) oo_imul32((a), (b))
#define ADD(a, b) oo_add32((a), (b))
#define SUB(a, b) oo_sub32((a), (b))
#define SAR(a, n) oo_sar32((a), (n))

/* The original's saturation to 16 bits. */
static int32_t sat16(int32_t x)
{
    if (x <= -32768) return -32768;
    if (x >= 32767) return 32767;
    return x;
}

/* A3s.dll 0x23409E80 */
oo_g722 *oo_g722_reset(oo_g722 *st)
{
    static const int32_t wl[8] = {-60, -30, 58, 172, 334, 538, 1198, 3042};
    static const int32_t rl42[16] = {0, 7, 6, 5, 4, 3, 2, 1, 7, 6, 5, 4, 3, 2, 1, 0};
    static const int32_t ilb[32] = {2048, 2093, 2139, 2186, 2233, 2282, 2332, 2383, 2435, 2489, 2543,
                                    2599, 2656, 2714, 2774, 2834, 2896, 2960, 3025, 3091, 3158, 3228,
                                    3298, 3371, 3444, 3520, 3597, 3676, 3756, 3838, 3922, 4008};
    static const int32_t wh[3] = {0, -214, 798};
    static const int32_t rh2[4] = {2, 1, 2, 1};
    static const int32_t qm6[64] = {
        -136,   -136,   -136,   -136,   -24808, -21904, -19008, -16704, -14984, -13512, -12280, -11192, -10232,
        -9360,  -8576,  -7856,  -7192,  -6576,  -6000,  -5456,  -4944,  -4464,  -4008,  -3576,  -3168,  -2776,
        -2400,  -2032,  -1688,  -1360,  -1040,  -728,   24808,  21904,  19008,  16704,  14984,  13512,  12280,
        11192,  10232,  9360,   8576,   7856,   7192,   6576,   6000,   5456,   4944,   4464,   4008,   3576,
        3168,   2776,   2400,   2032,   1688,   1360,   1040,   728,    432,    136,    -432,   -136};
    static const int32_t qm2[4] = {-7408, -1616, 7408, 1616};
    static const int32_t qm4[16] = {0,     -20456, -12896, -8968, -6288, -4240, -2584, -1200,
                                    20456, 12896,  8968,   6288,  4240,  2584,  1200,  0};

    OO_COVER("g722_reset");
    st->slow = 0;
    st->detlow = 32;
    st->shigh = 0;
    st->dethigh = 8;
    memset(st->xd, 0, sizeof st->xd);
    memset(st->xs, 0, sizeof st->xs);
    st->nbl = 0;
    memcpy(st->wl, wl, sizeof wl);
    memcpy(st->rl42, rl42, sizeof rl42);
    memcpy(st->ilb, ilb, sizeof ilb);
    st->nbh = 0;
    memcpy(st->wh, wh, sizeof wh);
    memcpy(st->rh2, rh2, sizeof rh2);
    memcpy(st->qm6, qm6, sizeof qm6);
    memcpy(st->qm2, qm2, sizeof qm2);
    memcpy(st->qm4, qm4, sizeof qm4);
    memset(&st->low, 0, sizeof st->low);
    memset(&st->high, 0, sizeof st->high);
    return st;
}

/* The quantiser scale from the log scale factor nb: ilb scaled by 2 to
 * the power (nb >> 11) - base, times 4. */
static int32_t scale(const oo_g722 *st, int32_t nb, int32_t base)
{
    int32_t wd1 = st->ilb[SAR(nb, 6) & 0x1F], wd2 = SAR(nb, 11);
    int32_t wd3 = base - wd2 >= 0 ? SAR(wd1, base - wd2) : (int32_t)((uint32_t)wd1 << (wd2 - base));
    return MUL(wd3, 4);
}

/* One sub-band's predictor step for the quantised difference d (the
 * standard's block 4), in the original's order of stores. */
static void band_step(oo_g722_band *b, int32_t d)
{
    int32_t sg0, sg1, sg2, a1, a2, lo, hi, wd, i, v;

    b->d[0] = d;
    b->r[0] = sat16(ADD(d, b->s));
    b->p[0] = ADD(d, b->sz);
    sg0 = SAR(b->p[0], 15);
    sg1 = SAR(b->p[1], 15);
    sg2 = SAR(b->p[2], 15);
    b->sg[1] = sg1;
    b->sg[2] = sg2;

    /* second pole coefficient */
    v = sat16(MUL(b->a[0], 4));
    if (sg0 == sg1) v = SUB(0, v);
    if (v > 32767) v = 32767;
    a2 = ADD(ADD(SAR(MUL(127, b->a[1]), 7), SAR(v, 7)), sg2 != sg0 ? -128 : 128);
    if (a2 <= -12288)
        a2 = -12288;
    else if (a2 >= 12288)
        a2 = 12288;
    b->a[1] = a2;

    /* first pole coefficient, kept within 15360 - a2 */
    a1 = ADD(SAR(MUL(255, b->a[0]), 8), sg1 != sg0 ? -192 : 192);
    hi = SUB(15360, a2);
    lo = SUB(a2, 15360);
    if ((a1 <= lo ? lo : a1) >= hi)
        a1 = hi;
    else if (a1 <= lo)
        a1 = lo;
    b->a[0] = a1;

    /* zero coefficients */
    b->sg[0] = SAR(d, 15);
    wd = d != 0 ? 128 : 0;
    for (i = 1; i <= 6; ++i) {
        b->sgd[i] = SAR(b->d[i], 15);
        b->bp[i] = ADD(b->sgd[i] == b->sg[0] ? wd : SUB(0, wd), SAR(MUL(255, b->b[i]), 8));
    }

    /* delay lines */
    for (i = 6; i >= 1; --i) b->d[i] = b->d[i - 1];
    for (i = 1; i <= 6; ++i) b->b[i] = b->bp[i];
    b->p[2] = b->p[1];
    b->r[2] = b->r[1];
    b->p[1] = b->p[0];
    b->r[1] = b->r[0];

    /* the new prediction */
    b->sp = sat16(ADD(SAR(MUL(b->r[1], b->a[0]), 14), SAR(MUL(b->r[2], b->a[1]), 14)));
    v = 0;
    for (i = 1; i <= 6; ++i) v = ADD(v, SAR(MUL(b->d[i], b->b[i]), 14));
    b->sz = sat16(v);
    b->s = sat16(ADD(b->sp, b->sz));
}

/* A3s.dll 0x2340A660 */
void oo_g722_decode(oo_g722 *st, const uint8_t *in, int16_t *out, int32_t n)
{
    int32_t done;

    OO_COVER("g722_decode");
    for (done = 0; done < n; done += 2, out += 2) {
        uint32_t code = *in++;
        int32_t ih = (int32_t)(code & 3), ilr = (int32_t)(code >> 2), il4 = ilr >> 2;
        int32_t det = st->detlow, rlow, dlowt, rhigh, dhigh, i, v;

        /* low band: 6-bit code for the output, its top 4 bits for the predictor */
        rlow = ADD(st->slow, SAR(MUL(det, st->qm6[ilr]), 15));
        if (rlow <= -16384)
            rlow = -16384;
        else if (rlow >= 16383)
            rlow = 16383;
        v = ADD(st->wl[st->rl42[il4]], SAR(MUL(127, st->nbl), 7));
        dlowt = SAR(MUL(det, st->qm4[il4]), 15);
        if (v <= 0)
            v = 0;
        else if (v >= 18432)
            v = 18432;
        st->nbl = v;
        st->detlow = scale(st, v, 8);
        band_step(&st->low, dlowt);
        st->slow = st->low.s;

        /* high band: 2-bit code */
        dhigh = SAR(MUL(st->dethigh, st->qm2[ih]), 15);
        rhigh = sat16(ADD(dhigh, st->shigh));
        v = ADD(SAR(MUL(127, st->nbh), 7), st->wh[st->rh2[ih]]);
        if (v <= 0)
            v = 0;
        else if (v >= 22528)
            v = 22528;
        st->nbh = v;
        st->dethigh = scale(st, v, 10);
        band_step(&st->high, dhigh);
        st->shigh = st->high.s;

        /* QMF synthesis: two output samples */
        for (i = 11; i >= 1; --i) {
            st->xd[i] = st->xd[i - 1];
            st->xs[i] = st->xs[i - 1];
        }
        st->xd[0] = SUB(rlow, rhigh);
        st->xs[0] = ADD(rlow, rhigh);
        {
            static const int32_t h[12] = {3, -11, 12, 32, -210, 951, 3876, -805, 362, -156, 53, -11};
            int32_t a = 0, b = 0;
            for (i = 0; i < 12; ++i) {
                a = ADD(a, MUL(h[i], st->xd[i]));
                b = ADD(b, MUL(h[11 - i], st->xs[i]));
            }
            out[0] = (int16_t)sat16(SAR(a, 10));
            out[1] = (int16_t)sat16(SAR(b, 10));
        }
    }
}

/* A3s.dll 0x23409610 */
void oo_g722_enc_init(oo_g722_enc *e)
{
    /* the low band's quantiser decision levels, and its index tables */
    static const int32_t q6[32] = {0,    35,   72,   110,  150,  190,  233,  276,  323,  370,  422,
                                   473,  530,  587,  650,  714,  786,  858,  940,  1023, 1121, 1219,
                                   1339, 1458, 1612, 1765, 1980, 2195, 2557, 2919, 0,    0};
    static const int32_t iln[32] = {0,  63, 62, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19,
                                    18, 17, 16, 15, 14, 13, 12, 11, 10, 9,  8,  7,  6,  5,  4,  0};
    static const int32_t ilp[32] = {0,  61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47,
                                    46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 0};
    /* the scale factors' inverse logarithm */
    static const int32_t ilb[32] = {2048, 2093, 2139, 2186, 2233, 2282, 2332, 2383, 2435, 2489, 2543,
                                    2599, 2656, 2714, 2774, 2834, 2896, 2960, 3025, 3091, 3158, 3228,
                                    3298, 3371, 3444, 3520, 3597, 3676, 3756, 3838, 3922, 4008};
    static const int32_t w125[14] = {-20456, -12896, -8968, -6288, -4240, -2584, -1200,
                                     20456,  12896,  8968,  6288,  4240,  2584,  1200};
    static const int32_t wl[8] = {-60, -30, 58, 172, 334, 538, 1198, 3042};
    static const int32_t w198[17] = {1, 0, 0, 3, 2, -7408, -1616, 7408, 1616, 0, 0, -214, 798, 2, 1, 2, 1};
    int i;

    OO_COVER("g722_enc_init");
    for (i = 0; i < 281; ++i) e->w[i] = 0;
    e->w[25] = 32;
    e->w[27] = 8;
    for (i = 0; i < 32; ++i) {
        e->w[28 + i] = q6[i];
        e->w[60 + i] = iln[i];
        e->w[92 + i] = ilp[i];
        e->w[165 + i] = ilb[i];
    }
    for (i = 0; i < 14; ++i) e->w[125 + i] = w125[i];
    for (i = 0; i < 8; ++i) e->w[141 + i] = wl[i];
    for (i = 0; i < 7; ++i) {
        e->w[150 + i] = 7 - i;
        e->w[157 + i] = 7 - i;
    }
    for (i = 0; i < 17; ++i) e->w[198 + i] = w198[i];
}
