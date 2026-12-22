/*
 * hmmvoc.c - a compact voice's vocoder: one period's response (see hmm.h).
 * OpenOrpheus's own; integers only.
 *
 * As WORLD's synthesis does, but at the engine's periods: the frame's
 * mel-cepstrum, warped back to a linear cepstrum (SPTK's freqt), folded
 * one-sided and through an FFT, is the log of a minimum-phase response H
 * (SPTK's power spectrum is exp(2 c0 + 2 sum c_n cos n w), so the
 * amplitude's log is c0 + sum c_n cos n w). Its exponential, relative to its
 * largest bin, with that bin's size apart, keeps the dynamic range. A voiced
 * period's excitation is its pulse, sqrt(1 - a) sqrt(n) at each frequency
 * (a the aperiodicity, an amplitude, from the bands' dB taken between their
 * middles), with sqrt(a) of n samples of noise; an unvoiced period's is the
 * noise alone. The response is H times that, back through the FFT.
 */
#include "synth/hmm.h"

#include <string.h>

#include "common/coverage.h"

#define N OO_HMM_FFT
#define HALF (N / 2)

static int64_t shift_round(int64_t x, int n)
{
    const int64_t half = (int64_t)1 << (n - 1);
    return x >= 0 ? (x + half) >> n : -((-x + half) >> n);
}

static int64_t clamp64(int64_t x, int64_t lo, int64_t hi) { return x < lo ? lo : x > hi ? hi : x; }

/* the integer square root of x (at least 0), rounded down */
static uint32_t isqrt64(uint64_t x)
{
    uint64_t r = 0, bit = (uint64_t)1 << 62;
    while (bit > x) bit >>= 2;
    while (bit) {
        if (x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* cos(2 pi turns / 2^32), Q30, from the table with the turn's rest between entries */
static int32_t cos_turns(uint32_t turns)
{
    const uint32_t i = turns >> 20, fr = (turns >> 4) & 0xFFFF;
    const int64_t a = oo_hmm_cos[i], b = oo_hmm_cos[i + 1];
    return (int32_t)(a + shift_round((b - a) * (int64_t)fr, 16));
}

uint32_t oo_hmm_exp2(int32_t y, int32_t *exponent)
{
    int32_t ip = y >= 0 ? y >> 16 : -((-y + 65535) >> 16);
    const uint32_t fr = (uint32_t)(y - ip * 65536), i = fr >> 8, w = fr & 255;
    const uint32_t a = oo_hmm_exp2_table[i], b = oo_hmm_exp2_table[i + 1];
    *exponent = ip;
    return a + (uint32_t)(((uint64_t)(b - a) * w + 128) >> 8);
}

int32_t oo_hmm_log2(uint32_t x)
{
    int32_t e = 0, lo = 0, hi = 256;
    uint32_t m = x;
    if (x == 0) return -(32 << 16);
    /* the mantissa in [2^30, 2^31): x = m 2^e, so log2(x / 65536) = e + 14 + log2(m / 2^30) */
    while (m < 0x40000000u) m <<= 1, --e;
    while (m >= 0x80000000u) m >>= 1, ++e;
    /* the table's entry below m, and the way to the next */
    while (hi - lo > 1) {
        const int32_t mid = (lo + hi) / 2;
        if (oo_hmm_exp2_table[mid] <= m) lo = mid;
        else hi = mid;
    }
    {
        const uint32_t a = oo_hmm_exp2_table[lo], b = oo_hmm_exp2_table[lo + 1];
        const int32_t frac = (int32_t)(((uint64_t)(m - a) * 256 + (b - a) / 2) / (b - a)); /* 256ths of a step */
        return (e + 14) * 65536 + lo * 256 + frac;
    }
}

/* The FFT of N points in place: forward e^(-j...), inverse e^(+j...) with
 * each stage halved (so 1/N in all). Q30 twiddles, every eighth cosine. */
static void fft(int32_t *re, int32_t *im, int inverse)
{
    int32_t i, j, len;

    for (i = 1, j = 0; i < N; ++i) { /* bit reversal */
        int32_t bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            int32_t t = re[i];
            re[i] = re[j], re[j] = t;
            t = im[i];
            im[i] = im[j], im[j] = t;
        }
    }
    for (len = 2; len <= N; len <<= 1) {
        const int32_t half = len >> 1, step = (N / len) * 8;
        for (i = 0; i < N; i += len)
            for (j = 0; j < half; ++j) {
                const int32_t idx = j * step;
                const int64_t c = oo_hmm_cos[idx], s = oo_hmm_cos[idx >= 1024 ? idx - 1024 : 1024 - idx];
                const int64_t br = re[i + j + half], bi = im[i + j + half];
                int64_t tr, ti, ar = re[i + j], ai = im[i + j];
                if (inverse) {
                    tr = shift_round(br * c - bi * s, 30);
                    ti = shift_round(bi * c + br * s, 30);
                } else {
                    tr = shift_round(br * c + bi * s, 30);
                    ti = shift_round(bi * c - br * s, 30);
                }
                if (inverse) {
                    re[i + j] = (int32_t)shift_round(ar + tr, 1);
                    im[i + j] = (int32_t)shift_round(ai + ti, 1);
                    re[i + j + half] = (int32_t)shift_round(ar - tr, 1);
                    im[i + j + half] = (int32_t)shift_round(ai - ti, 1);
                } else {
                    re[i + j] = (int32_t)(ar + tr);
                    im[i + j] = (int32_t)(ai + ti);
                    re[i + j + half] = (int32_t)(ar - tr);
                    im[i + j + half] = (int32_t)(ai - ti);
                }
            }
    }
}

/* SPTK's freqt: the cepstrum c1[0..m1] warped by a (Q15) into c2[0..m2]; Q24 */
static void freqt(const int32_t *c1, int32_t m1, int32_t *c2, int32_t m2, int32_t a)
{
    int32_t cc[HALF + 1];
    const int64_t b = ((int64_t)1 << 30) - (int64_t)a * a;
    int32_t i, j;

    for (j = 0; j <= m2; ++j) c2[j] = 0;
    for (i = m1; i >= 0; --i) {
        cc[0] = (int32_t)clamp64(c1[i] + shift_round((int64_t)a * c2[0], 15), -((int64_t)1 << 30), (int64_t)1 << 30);
        cc[1] = (int32_t)clamp64(shift_round(b * c2[0], 30) + shift_round((int64_t)a * c2[1], 15), -((int64_t)1 << 30),
                                 (int64_t)1 << 30);
        for (j = 2; j <= m2; ++j)
            cc[j] = (int32_t)clamp64(c2[j - 1] + shift_round((int64_t)a * ((int64_t)c2[j] - cc[j - 1]), 15),
                                     -((int64_t)1 << 30), (int64_t)1 << 30);
        memcpy(c2, cc, sizeof cc[0] * (size_t)(m2 + 1));
    }
}

/* the aperiodicity at frequency k rate / N: the bands' dB (Q8) between
 * their middles, -60 to 0 dB, as an amplitude and its root (Q15) */
static void aperiodicity(const oo_hmm_model *m, const int32_t *band_db, int32_t k, int32_t rate, int32_t *a,
                         int32_t *root)
{
    const int64_t f = (int64_t)k * rate; /* the frequency, times N */
    int64_t db;
    int32_t b, i, fr;
    const int32_t last = m->bands - 1;

    if (f <= (int64_t)(m->band_hz[0] | m->band_hz[1] << 8) * N) {
        db = band_db[0];
    } else if (f >= (int64_t)(m->band_hz[2 * last] | m->band_hz[2 * last + 1] << 8) * N) {
        db = band_db[last];
    } else {
        int64_t lo = 0, hi = 0;
        for (b = 0; b < last; ++b) {
            lo = (int64_t)(m->band_hz[2 * b] | m->band_hz[2 * b + 1] << 8) * N;
            hi = (int64_t)(m->band_hz[2 * b + 2] | m->band_hz[2 * b + 3] << 8) * N;
            if (f < hi) break;
        }
        db = band_db[b] + (hi > lo ? ((int64_t)band_db[b + 1] - band_db[b]) * (f - lo) / (hi - lo) : 0);
    }
    db = clamp64(db, -60 * 256, 0);
    /* tenths of a dB below 0, Q8 */
    {
        const int32_t t = (int32_t)(-db * 10);
        i = t >> 8;
        fr = t & 255;
    }
    if (i >= 600) {
        *a = oo_hmm_db_amp[600];
        *root = oo_hmm_db_root[600];
    } else {
        *a = oo_hmm_db_amp[i] + (int32_t)shift_round((int64_t)(oo_hmm_db_amp[i + 1] - oo_hmm_db_amp[i]) * fr, 8);
        *root = oo_hmm_db_root[i] + (int32_t)shift_round((int64_t)(oo_hmm_db_root[i + 1] - oo_hmm_db_root[i]) * fr, 8);
    }
}

void oo_hmm_response(const oo_hmm_model *m, const int32_t *mc, const int32_t *band_db, int voiced, int32_t n,
                     int32_t rate, uint32_t *seed, int32_t *out)
{
    static const int32_t none[OO_HMM_MAX_BANDS] = {0};
    int32_t hr[N], hi[N], nr[N], ni[N], c[HALF + 1];
    int32_t k, re_max, e, i;
    int64_t sum = 0;
    uint32_t mant;

    OO_COVER("hmm_response");
    if (!band_db) band_db = none;
    /* the response's log: the cepstrum, one-sided */
    freqt(mc, m->dm - 1, c, HALF, -m->alpha);
    for (k = 0; k < N; ++k) {
        hr[k] = k <= HALF ? (int32_t)shift_round(c[k], 8) : 0; /* Q16 */
        hi[k] = 0;
    }
    fft(hr, hi, 0);
    re_max = hr[0];
    for (k = 1; k <= HALF; ++k)
        if (hr[k] > re_max) re_max = hr[k];
    /* the noise: n samples, near Gaussian, of unit variance (Q12), its mean
     * taken out; the first N of them */
    for (i = 0; i < n; ++i) {
        int32_t u = 0, j;
        for (j = 0; j < 4; ++j) {
            *seed = *seed * 1103515245u + 12345u;
            u += (int32_t)((*seed >> 16) & 0x7FFF);
        }
        u = (int32_t)shift_round((int64_t)(u - 65534) * 14189, 16);
        if (i < N) nr[i] = u;
        sum += u;
    }
    {
        const int32_t mean = (int32_t)(n > 0 ? (sum >= 0 ? (sum + n / 2) / n : -((-sum + n / 2) / n)) : 0);
        for (i = 0; i < N; ++i) {
            nr[i] = i < n ? nr[i] - mean : 0;
            ni[i] = 0;
        }
    }
    fft(nr, ni, 0);
    /* each frequency: H (relative to its largest, Q30) times the excitation (Q12) */
    {
        const int32_t root_n = (int32_t)isqrt64((uint64_t)n << 16); /* sqrt(n), Q8 */
        for (k = 0; k <= HALF; ++k) {
            const int32_t y = (int32_t)shift_round((int64_t)(hr[k] - re_max) * OO_HMM_LOG2E_Q16, 16);
            int32_t ex;
            uint32_t a30 = oo_hmm_exp2(y, &ex);
            int64_t A, cs, sn, Hr, Hi, Er, Ei;
            /* the phase, in turns (Q32): radians (Q16) times 2^32 / (2 pi) */
            const uint32_t turns = (uint32_t)shift_round((int64_t)hi[k] * 683565276, 16);
            A = -ex >= 32 ? 0 : (int64_t)(a30 >> -ex);
            cs = cos_turns(turns);
            sn = cos_turns(turns - 0x40000000u); /* sin = cos(x - pi/2) */
            Hr = shift_round(A * cs, 30);
            Hi = shift_round(A * sn, 30);
            if (voiced) {
                int32_t ap, root;
                aperiodicity(m, band_db, k, rate, &ap, &root);
                {
                    const int64_t wp = isqrt64((uint64_t)(32768 - ap) << 15); /* sqrt(1 - a), Q15 */
                    Er = shift_round(wp * root_n, 11) + shift_round((int64_t)root * nr[k], 15);
                    Ei = shift_round((int64_t)root * ni[k], 15);
                }
            } else {
                Er = nr[k];
                Ei = ni[k];
            }
            hr[k] = (int32_t)clamp64(shift_round(Hr * Er - Hi * Ei, 30), -((int64_t)1 << 30), (int64_t)1 << 30);
            hi[k] = (int32_t)clamp64(shift_round(Hr * Ei + Hi * Er, 30), -((int64_t)1 << 30), (int64_t)1 << 30);
        }
    }
    hi[0] = 0;
    hi[HALF] = 0;
    for (k = 1; k < HALF; ++k) {
        hr[N - k] = hr[k];
        hi[N - k] = -hi[k];
    }
    fft(hr, hi, 1);
    /* in samples: times the largest bin's size, e^re_max, over the noise's 4096 */
    mant = oo_hmm_exp2((int32_t)clamp64(shift_round((int64_t)re_max * OO_HMM_LOG2E_Q16, 16), -((int64_t)1 << 30), (int64_t)1 << 30),
                    &e);
    for (i = 0; i < N; ++i) {
        const int64_t t = (int64_t)hr[i] * mant;
        const int32_t sh = 42 - e;
        int64_t v;
        if (sh >= 63) v = 0;
        else if (sh > 0) v = shift_round(t, sh);
        else v = clamp64(t, -((int64_t)1 << 40), (int64_t)1 << 40) * ((int64_t)1 << (-sh > 20 ? 20 : -sh));
        out[i] = (int32_t)clamp64(v, -((int64_t)1 << 30), (int64_t)1 << 30);
    }
}
