/*
 * v2audio.c - a natural voice given Orpheus 2's recordings of it, at 22050 Hz.
 *
 *   v2audio voice.vcx orpheus2-voice.vcx out.vcx
 *   v2audio --check voice.vcx
 *
 * Orpheus 2 recorded its natural voices (Brad, Lucy, Alan, Carol, Anders) at
 * 22050 Hz. Orpheus 3 brought the same recordings down to 16000 Hz and cut
 * them into units again, more smoothly. This keeps everything of the 16000 Hz
 * voice (its segments, units, rules, analysis and settings) and gives each
 * unit the same moment of Orpheus 2's recording instead:
 *
 * - Both voices' recordings are decoded whole. Each keeps its units in
 *   recording order, so the two streams differ by an offset that changes
 *   only where a segment was cut differently.
 * - Each segment is found in Orpheus 2's stream (brought to 16000 Hz to
 *   compare) by cross-correlation: near the offset of the segment found
 *   before it, or near the segment Orpheus 2 has with the same phoneme in
 *   the same place. One that correlates weakly (a hiss, which G.722 keeps
 *   poorly) takes the offset of the segments on either side when they agree.
 * - Each unit's boundaries are moved to 22050 Hz and its audio encoded with
 *   G.722, the engine's codec, with the 34 samples before it that the
 *   engine's decoder settles on (docs/formats.md).
 * - A segment found nowhere keeps its own audio, brought up to 22050 Hz.
 *
 * Then the units' lengths and starts (ANLY +0x22, +0x20), the segments' first
 * samples (FSPC +0x30) and the rate (VOHI +0x10C) are set, and the checksum
 * is made again. --check encodes the voice's own audio and decodes it with
 * the engine's decoder, to check the encoder.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/g722.h"

#define LEAD 34     /* samples the decoder decodes before each unit and drops */
#define DELAY 22    /* G.722's delay, encoder and decoder together */
#define FAST 0.85   /* a correlation good enough to stop looking */
#define GOOD 0.6    /* a segment found */
#define HISS 0.2    /* a segment between two that agree, found */

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static void *alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}

/* ---- a G.722 encoder (ITU-T G.722 at 64 kbit/s) for the engine's decoder
 * (src/audio/g722.c). The decoder's output filter shifts by 10 where the
 * standard's shifts by 11, so its gain is 2: this encoder's input filter
 * shifts by 15 where the standard's shifts by 14. Its byte has the high
 * band's two bits low and the low band's six above them, as the decoder
 * reads it. */

typedef struct band {
    int32_t s, sp, sz, r[3], a[2], p[3], d[7], b[7], bp[7], sg[3], sgd[7];
    int32_t nb, det;
} band;

typedef struct encoder {
    int32_t x[24];
    band lo, hi;
} encoder;

static int32_t sat16(int32_t x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }

/* the decoder's predictor step (band_step in src/audio/g722.c) */
static void band_step(band *b, int32_t d)
{
    int32_t sg0, sg1, sg2, a1, a2, lo, hi, wd, i, v;

    b->d[0] = d;
    b->r[0] = sat16(d + b->s);
    b->p[0] = d + b->sz;
    sg0 = b->p[0] >> 15;
    sg1 = b->p[1] >> 15;
    sg2 = b->p[2] >> 15;
    v = sat16(b->a[0] * 4);
    if (sg0 == sg1) v = -v;
    if (v > 32767) v = 32767;
    a2 = ((127 * b->a[1]) >> 7) + (v >> 7) + (sg2 != sg0 ? -128 : 128);
    if (a2 <= -12288)
        a2 = -12288;
    else if (a2 >= 12288)
        a2 = 12288;
    b->a[1] = a2;
    a1 = ((255 * b->a[0]) >> 8) + (sg1 != sg0 ? -192 : 192);
    hi = 15360 - a2;
    lo = a2 - 15360;
    if ((a1 <= lo ? lo : a1) >= hi)
        a1 = hi;
    else if (a1 <= lo)
        a1 = lo;
    b->a[0] = a1;
    b->sg[0] = d >> 15;
    wd = d != 0 ? 128 : 0;
    for (i = 1; i <= 6; ++i) {
        b->sgd[i] = b->d[i] >> 15;
        b->bp[i] = (b->sgd[i] == b->sg[0] ? wd : -wd) + ((255 * b->b[i]) >> 8);
    }
    for (i = 6; i >= 1; --i) b->d[i] = b->d[i - 1];
    for (i = 1; i <= 6; ++i) b->b[i] = b->bp[i];
    b->p[2] = b->p[1];
    b->r[2] = b->r[1];
    b->p[1] = b->p[0];
    b->r[1] = b->r[0];
    b->sp = sat16(((b->r[1] * b->a[0]) >> 14) + ((b->r[2] * b->a[1]) >> 14));
    v = 0;
    for (i = 1; i <= 6; ++i) v += (b->d[i] * b->b[i]) >> 14;
    b->sz = sat16(v);
    b->s = sat16(b->sp + b->sz);
}

static const int32_t q6[32] = {0,    35,   72,   110,  150,  190,  233,  276,  323,  370,  422,
                               473,  530,  587,  650,  714,  786,  858,  940,  1023, 1121, 1219,
                               1339, 1458, 1612, 1765, 1980, 2195, 2557, 2919, 0,    0};
static const int32_t iln[32] = {0,  63, 62, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19,
                                18, 17, 16, 15, 14, 13, 12, 11, 10, 9,  8,  7,  6,  5,  4,  0};
static const int32_t ilp[32] = {0,  61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47,
                                46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 0};
static const int32_t qm4[16] = {0,     -20456, -12896, -8968, -6288, -4240, -2584, -1200,
                                20456, 12896,  8968,   6288,  4240,  2584,  1200,  0};
static const int32_t qm2[4] = {-7408, -1616, 7408, 1616};
static const int32_t wl[8] = {-60, -30, 58, 172, 334, 538, 1198, 3042};
static const int32_t rl42[16] = {0, 7, 6, 5, 4, 3, 2, 1, 7, 6, 5, 4, 3, 2, 1, 0};
static const int32_t ilb[32] = {2048, 2093, 2139, 2186, 2233, 2282, 2332, 2383, 2435, 2489, 2543,
                                2599, 2656, 2714, 2774, 2834, 2896, 2960, 3025, 3091, 3158, 3228,
                                3298, 3371, 3444, 3520, 3597, 3676, 3756, 3838, 3922, 4008};
static const int32_t wh[3] = {0, -214, 798};
static const int32_t rh2[4] = {2, 1, 2, 1};
static const int32_t qmf[12] = {3, -11, 12, 32, -210, 951, 3876, -805, 362, -156, 53, -11};

static void enc_reset(encoder *e)
{
    memset(e, 0, sizeof *e);
    e->lo.det = 32;
    e->hi.det = 8;
}

static int32_t scale(int32_t nb, int32_t base)
{
    const int32_t wd1 = ilb[(nb >> 6) & 31], wd2 = base - (nb >> 11);
    return (wd2 < 0 ? wd1 << -wd2 : wd1 >> wd2) << 2;
}

/* two samples to one byte */
static uint8_t enc_pair(encoder *e, int16_t s0, int16_t s1)
{
    int32_t i, sumodd = 0, sumeven = 0, xlow, xhigh, el, eh, wd, wd1, ilow, ihigh, nb;

    for (i = 0; i < 22; ++i) e->x[i] = e->x[i + 2];
    e->x[22] = s0;
    e->x[23] = s1;
    for (i = 0; i < 12; ++i) {
        sumodd += e->x[2 * i] * qmf[i];
        sumeven += e->x[2 * i + 1] * qmf[11 - i];
    }
    xlow = (sumeven + sumodd) >> 15;
    xhigh = (sumeven - sumodd) >> 15;

    /* the low band: six bits */
    el = sat16(xlow - e->lo.s);
    wd = el >= 0 ? el : -(el + 1);
    for (i = 1; i < 30; ++i) {
        wd1 = (q6[i] * e->lo.det) >> 12;
        if (wd < wd1) break;
    }
    ilow = el < 0 ? iln[i] : ilp[i];
    nb = ((e->lo.nb * 127) >> 7) + wl[rl42[ilow >> 2]];
    e->lo.nb = nb < 0 ? 0 : nb > 18432 ? 18432 : nb;
    wd1 = (e->lo.det * qm4[ilow >> 2]) >> 15;
    e->lo.det = scale(e->lo.nb, 8);
    band_step(&e->lo, wd1);

    /* the high band: two bits */
    eh = sat16(xhigh - e->hi.s);
    wd = eh >= 0 ? eh : -(eh + 1);
    wd1 = (564 * e->hi.det) >> 12;
    ihigh = eh < 0 ? (wd >= wd1 ? 0 : 1) : (wd >= wd1 ? 2 : 3);
    nb = ((e->hi.nb * 127) >> 7) + wh[rh2[ihigh]];
    e->hi.nb = nb < 0 ? 0 : nb > 22528 ? 22528 : nb;
    wd1 = (e->hi.det * qm2[ihigh]) >> 15;
    e->hi.det = scale(e->hi.nb, 10);
    band_step(&e->hi, wd1);
    return (uint8_t)(ilow << 2 | ihigh);
}

/* ---- a low-pass resampler: a Kaiser-windowed sinc, its taps tabled at
 * PHASES fractions of a sample and interpolated between them */

#define TAPS 32 /* on each side */
#define PHASES 512

typedef struct lowpass {
    double h[PHASES + 1][2 * TAPS];
} lowpass;

static double bessel_i0(double x)
{
    double sum = 1, term = 1;
    int k;
    for (k = 1; k < 40; ++k) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

/* cutoff: in cycles per input sample */
static void lowpass_init(lowpass *f, double cutoff)
{
    const double pi = 3.14159265358979323846, beta = 8;
    int ph, k;
    for (ph = 0; ph <= PHASES; ++ph) {
        const double frac = (double)ph / PHASES;
        double sum = 0;
        for (k = 0; k < 2 * TAPS; ++k) {
            const double x = (k - (TAPS - 1)) - frac, r = x / TAPS;
            const double sinc = x == 0 ? 2 * cutoff : sin(2 * pi * cutoff * x) / (pi * x);
            const double w = fabs(r) >= 1 ? 0 : bessel_i0(beta * sqrt(1 - r * r)) / bessel_i0(beta);
            f->h[ph][k] = sinc * w;
            sum += f->h[ph][k];
        }
        for (k = 0; k < 2 * TAPS; ++k) f->h[ph][k] /= sum;
    }
}

/* x (n samples, zeros beyond) at the position num / den */
static int16_t lowpass_at(const lowpass *f, const int16_t *x, int64_t n, int64_t num, int64_t den)
{
    const int64_t i = num >= 0 ? num / den : -((-num + den - 1) / den);
    const double frac = (double)(num - i * den) / (double)den * PHASES;
    const int ph = (int)frac;
    const double t = frac - ph;
    double sum = 0;
    int k;
    for (k = 0; k < 2 * TAPS; ++k) {
        const int64_t j = i - (TAPS - 1) + k;
        if (j >= 0 && j < n) sum += x[j] * (f->h[ph][k] * (1 - t) + f->h[ph + 1][k] * t);
    }
    sum = floor(sum + 0.5);
    return (int16_t)(sum < -32768 ? -32768 : sum > 32767 ? 32767 : sum);
}

/* ---- voice files ---- */

typedef struct voice {
    const char *path;
    uint8_t *d;
    uint32_t size, base, chunks;
    uint32_t rate, encoding, recsize, units, segs;
    const uint8_t *vohi, *anly, *fspc, *pcmw;
    uint32_t pcmw_size;
    int16_t *audio;   /* the recordings, decoded whole */
    uint32_t samples;
    uint32_t *start;  /* each unit's first sample in it, and the end */
} voice;

static const uint8_t *chunk(const voice *v, const char *tag, uint32_t *len)
{
    uint32_t i;
    for (i = 0; i < v->chunks; ++i) {
        const uint8_t *e = v->d + v->base + 4 + 12 * i;
        if (!memcmp(e, tag, 4)) {
            const uint32_t off = rd32(e + 4), n = rd32(e + 8);
            if ((uint64_t)v->base + off + n > v->size) return NULL;
            if (len) *len = n;
            return v->d + v->base + off;
        }
    }
    return NULL;
}

static int fail(const voice *v, const char *why)
{
    fprintf(stderr, "%s: %s\n", v->path, why);
    return 0;
}

static uint32_t unit_len(const voice *v, uint32_t u) { return rd16(v->anly + v->recsize * u + 0x22); }
static int32_t seg_unit(const voice *v, uint32_t s) { return (int32_t)rd32(v->fspc + 56 * s + 0x2C); }
static int32_t seg_count(const voice *v, uint32_t s) { return (int16_t)rd16(v->fspc + 56 * s + 0x34); }
static uint16_t seg_code(const voice *v, uint32_t s) { return rd16(v->fspc + 56 * s); }
static uint16_t seg_ms(const voice *v, uint32_t s) { return rd16(v->fspc + 56 * s + 0x1E); }
static int seg_has_units(const voice *v, uint32_t s) { return seg_unit(v, s) >= 0 && seg_count(v, s) > 0; }

static int load(voice *v, const char *path)
{
    FILE *f = fopen(path, "rb");
    long size;
    uint32_t len, u, off = 0;
    static oo_g722 g;
    static int16_t buf[0x10000 + LEAD + 2];

    memset(v, 0, sizeof *v);
    v->path = path;
    if (!f) return fail(v, "cannot open");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0x88) {
        fclose(f);
        return fail(v, "not a voice file");
    }
    v->size = (uint32_t)size;
    v->d = (uint8_t *)alloc(v->size);
    if (fread(v->d, 1, v->size, f) != v->size) {
        fclose(f);
        return fail(v, "cannot read");
    }
    fclose(f);
    if (memcmp(v->d + 4, "O\0r\0p\0h\0e\0u\0s\0U\0n\0i\0t\0", 22) || rd32(v->d + 0x7C) != 1)
        return fail(v, "not a voice file of one unit");
    v->base = rd32(v->d + 0x80);
    if (v->base + 4 > v->size) return fail(v, "bad unit offset");
    v->chunks = rd32(v->d + v->base);
    if (v->base + 4 + 12 * (uint64_t)v->chunks > v->size) return fail(v, "bad directory");
    v->recsize = rd16(v->d + 0x74) >= 3 ? 36 : 40;
    v->vohi = chunk(v, "VOHI", &len);
    if (!v->vohi || len < 0x128) return fail(v, "no VOHI");
    v->rate = rd16(v->vohi + 0x10C);
    v->encoding = rd16(v->vohi + 0x10E);
    v->anly = chunk(v, "ANLY", &len);
    if (!v->anly || len % v->recsize) return fail(v, "no ANLY");
    v->units = len / v->recsize;
    v->fspc = chunk(v, "FSPC", &len);
    if (!v->fspc || len % 56) return fail(v, "no FSPC");
    v->segs = len / 56;
    v->pcmw = chunk(v, "PCMW", &v->pcmw_size);
    if (!v->pcmw || v->encoding != 2) return fail(v, "not a natural voice (G.722 recordings)");

    /* the recordings: each unit decoded with the 34 samples before it */
    v->start = (uint32_t *)alloc(4 * ((size_t)v->units + 1));
    for (u = 0; u < v->units; ++u) {
        v->start[u] = v->samples;
        v->samples += unit_len(v, u);
    }
    v->start[v->units] = v->samples;
    v->audio = (int16_t *)alloc(2 * (size_t)v->samples + 2);
    for (u = 0; u < v->units; ++u) {
        const uint32_t n = unit_len(v, u), m = (n + 1) / 2 * 2 + LEAD;
        if (off + m / 2 > v->pcmw_size) return fail(v, "PCMW is short");
        oo_g722_reset(&g);
        oo_g722_decode(&g, v->pcmw + off, buf, (int32_t)m);
        memcpy(v->audio + v->start[u], buf + LEAD, 2 * (size_t)n);
        off += m / 2;
    }
    return 1;
}

/* ---- correlation ---- */

/* x against y, n samples each */
static double corr(const int16_t *x, const int16_t *y, int32_t n)
{
    int64_t xy = 0, xx = 0, yy = 0;
    int32_t i;
    for (i = 0; i < n; ++i) {
        xy += (int32_t)x[i] * y[i];
        xx += (int32_t)x[i] * x[i];
        yy += (int32_t)y[i] * y[i];
    }
    if (xx == 0 || yy == 0) return 0;
    return (double)xy / sqrt((double)xx * (double)yy);
}

/* the best offset d within center +- radius (in steps of step, then about the
 * best one by one) of x[at..at+n) in y; -2 when none fits */
static double search(const int16_t *x, int32_t at, int32_t n, const int16_t *y, int32_t ny, int32_t center,
                     int32_t radius, int32_t step, int32_t *d_out)
{
    double best = -2;
    int32_t d, bd = 0, pass, lo = center - radius, hi = center + radius;
    for (pass = 0; pass < 2; ++pass) {
        for (d = lo; d <= hi; d += step) {
            double c;
            if (at + d < 0 || at + d + n > ny) continue;
            c = corr(x + at, y + at + d, n);
            if (c > best) best = c, bd = d;
        }
        if (step == 1 || best < -1) break;
        lo = bd - step + 1, hi = bd + step - 1, step = 1;
    }
    *d_out = bd;
    return best;
}

/* ---- the conversion ---- */

enum { NONE, FOUND, BETWEEN, NEIGHBOUR };

static int check_encoder(const char *path)
{
    voice v;
    static oo_g722 g;
    int32_t n, k, lag;
    uint8_t *bytes;
    int16_t *dec;
    encoder e;
    if (!load(&v, path)) return 1;
    n = (int32_t)(v.samples < 400000 ? v.samples : 400000) & ~1;
    bytes = (uint8_t *)alloc((size_t)n / 2);
    dec = (int16_t *)alloc(2 * (size_t)n);
    enc_reset(&e);
    for (k = 0; k < n; k += 2) bytes[k / 2] = enc_pair(&e, v.audio[k], v.audio[k + 1]);
    oo_g722_reset(&g);
    oo_g722_decode(&g, bytes, dec, n);
    for (lag = DELAY - 1; lag <= DELAY + 1; ++lag) {
        double sig = 0, err = 0, sd = 0;
        for (k = 64; k < n; ++k) {
            const double s = v.audio[k - lag], d = dec[k];
            sig += s * s, sd += s * d, err += (d - s) * (d - s);
        }
        printf("delay %d: gain %.3f, signal to noise %.1f dB\n", lag, sd / sig, 10 * log10(sig / err));
    }
    return 0;
}

int main(int argc, char **argv)
{
    voice v3, v2;
    static lowpass down, up;
    int16_t *r2;          /* Orpheus 2's recordings at 16000 Hz */
    uint32_t n_r2, i, j, u, k, count[4] = {0}, units_kept = 0;
    int32_t *map, *offset, *prev_found, *next_found;
    uint8_t *how;
    double *score;
    uint32_t *pos, *seg_of;  /* each unit's first sample at 22050 Hz, in its source; its segment */
    uint8_t *anly, *fspc, *pcm, *out;
    size_t pcm_len = 0, pcm_room;
    FILE *f;

    if (argc == 3 && !strcmp(argv[1], "--check")) return check_encoder(argv[2]);
    if (argc != 4) {
        fprintf(stderr, "usage: v2audio voice.vcx orpheus2-voice.vcx out.vcx\n"
                        "       v2audio --check voice.vcx\n");
        return 2;
    }
    if (!load(&v3, argv[1]) || !load(&v2, argv[2])) return 1;
    if (v3.rate != 16000 || v3.recsize != 36) return fail(&v3, "not an Orpheus 3 voice at 16000 Hz"), 1;
    if (v2.rate != 22050) return fail(&v2, "not recorded at 22050 Hz"), 1;
    if (memcmp(v3.d + 0x24, v2.d + 0x24, 0x10)) return fail(&v2, "another language's voice"), 1;

    /* every unit in one segment, in order, each segment's units from 0 */
    seg_of = (uint32_t *)alloc(4 * (size_t)v3.units);
    for (u = 0; u < v3.units; ++u) seg_of[u] = UINT32_MAX;
    for (i = 0, u = 0; i < v3.segs; ++i) {
        if (!seg_has_units(&v3, i)) continue;
        if ((uint32_t)seg_unit(&v3, i) != u || u + (uint32_t)seg_count(&v3, i) > v3.units)
            return fail(&v3, "segments do not take the units in order"), 1;
        if (rd32(v3.fspc + 56 * i + 0x30) != v3.start[u]) return fail(&v3, "a segment's first sample is not its unit's"), 1;
        for (k = 0; k < (uint32_t)seg_count(&v3, i); ++k, ++u) {
            seg_of[u] = i;
            if (rd16(v3.anly + 36 * u + 0x20) != v3.start[u] - v3.start[seg_unit(&v3, i)])
                return fail(&v3, "a unit's start is not its place in its segment"), 1;
            if (unit_len(&v3, u) & 1) return fail(&v3, "a unit of odd length"), 1;
        }
    }
    if (u != v3.units) return fail(&v3, "units in no segment"), 1;
    printf("%s: %u segments, %u units, %.1f minutes at %u Hz\n", argv[1], v3.segs, v3.units, v3.samples / 16000.0 / 60,
           v3.rate);
    printf("%s: %u segments, %u units, %.1f minutes at %u Hz\n", argv[2], v2.segs, v2.units, v2.samples / 22050.0 / 60,
           v2.rate);

    /* Orpheus 2's recordings at 16000 Hz: position k is 22050 Hz's k * 441 / 320 */
    lowpass_init(&down, 7400.0 / 22050);
    lowpass_init(&up, 7800.0 / 16000);
    n_r2 = (uint32_t)((uint64_t)v2.samples * 320 / 441);
    r2 = (int16_t *)alloc(2 * (size_t)n_r2 + 2);
    for (k = 0; k < n_r2; ++k) r2[k] = lowpass_at(&down, v2.audio, v2.samples, (int64_t)k * 441, 320);

    /* the segments paired by phoneme and duration, in order */
    map = (int32_t *)alloc(4 * (size_t)v3.segs);
    for (i = 0, j = 0; i < v3.segs; ++i) {
        int32_t found = -1;
        for (k = 0; k < 8 && found < 0; ++k) {
            const uint32_t jj = j + k;
            if (jj < v2.segs && seg_code(&v3, i) == seg_code(&v2, jj) && seg_has_units(&v2, jj)) {
                const double a = seg_ms(&v3, i), b = seg_ms(&v2, jj);
                if (fabs(a - b) <= 0.25 * (a > b ? a : b) + 3) found = (int32_t)jj;
            }
        }
        map[i] = found;
        if (found >= 0) j = (uint32_t)found + 1;
    }

    /* each segment's offset into r2: near the last one found, or near its pair */
    offset = (int32_t *)alloc(4 * (size_t)v3.segs);
    score = (double *)alloc(sizeof(double) * v3.segs);
    how = (uint8_t *)alloc(v3.segs);
    {
        int32_t last = 0, have_last = 0;
        for (i = 0; i < v3.segs; ++i) {
            const int32_t at = (int32_t)v3.start[seg_unit(&v3, i)];
            int32_t n, d = 0, d2;
            double c = -2, c2;
            if (!seg_has_units(&v3, i)) continue;
            n = (int32_t)(v3.start[seg_unit(&v3, i) + seg_count(&v3, i)] - (uint32_t)at);
            if (have_last) c = search(v3.audio, at, n, r2, (int32_t)n_r2, last, 6, 1, &d);
            if (c < FAST && map[i] >= 0) {
                const int32_t guess = (int32_t)((int64_t)v2.start[seg_unit(&v2, (uint32_t)map[i])] * 320 / 441) - at;
                c2 = search(v3.audio, at, n, r2, (int32_t)n_r2, guess, 320, 2, &d2);
                if (c2 > c) c = c2, d = d2;
            }
            offset[i] = d;
            score[i] = c;
            if (c >= GOOD) {
                how[i] = FOUND;
                last = d, have_last = 1;
            }
        }
    }

    /* the rest: the offset of the segments found on either side */
    prev_found = (int32_t *)alloc(4 * (size_t)v3.segs);
    next_found = (int32_t *)alloc(4 * (size_t)v3.segs);
    for (i = 0, k = UINT32_MAX; i < v3.segs; ++i) {
        prev_found[i] = (int32_t)k;
        if (how[i] == FOUND) k = i;
    }
    for (i = v3.segs, k = UINT32_MAX; i-- > 0;) {
        next_found[i] = (int32_t)k;
        if (how[i] == FOUND) k = i;
    }
    for (i = 0; i < v3.segs; ++i) {
        const int32_t at = (int32_t)v3.start[seg_unit(&v3, i)], p = prev_found[i], q = next_found[i];
        int32_t n, d, best_d = 0;
        double c, best = -2;
        if (!seg_has_units(&v3, i) || how[i] == FOUND) continue;
        n = (int32_t)(v3.start[seg_unit(&v3, i) + seg_count(&v3, i)] - (uint32_t)at);
        if (p >= 0) {
            c = search(v3.audio, at, n, r2, (int32_t)n_r2, offset[p], 3, 1, &d);
            if (c > best) best = c, best_d = d;
        }
        if (q >= 0) {
            c = search(v3.audio, at, n, r2, (int32_t)n_r2, offset[q], 3, 1, &d);
            if (c > best) best = c, best_d = d;
        }
        if (p >= 0 && q >= 0 && abs(offset[p] - offset[q]) <= 3 && best >= HISS)
            how[i] = BETWEEN;
        else if (best >= GOOD)
            how[i] = NEIGHBOUR;
        if (how[i] != NONE) offset[i] = best_d, score[i] = best;
    }

    /* each unit's boundaries at 22050 Hz: in Orpheus 2's recordings, or in
     * the voice's own brought up to 22050 Hz; each length even */
    pos = (uint32_t *)alloc(4 * ((size_t)v3.units + 1));
    anly = (uint8_t *)alloc(36 * (size_t)v3.units);
    memcpy(anly, v3.anly, 36 * (size_t)v3.units);
    for (i = 0; i < v3.segs; ++i) {
        const uint32_t first = (uint32_t)seg_unit(&v3, i), n = (uint32_t)seg_count(&v3, i);
        int64_t p0, prev = 0;
        if (!seg_has_units(&v3, i)) continue;
        if (how[i] != NONE) {
            const int64_t a = (int64_t)v3.start[first] + offset[i], b = (int64_t)v3.start[first + n] + offset[i];
            if (a < 0 || (b * 441 + 160) / 320 + DELAY > v2.samples) how[i] = NONE;
        }
        ++count[how[i]];
        if (how[i] == NONE) units_kept += n;
        p0 = ((int64_t)v3.start[first] + (how[i] != NONE ? offset[i] : 0)) * 441 + 160;
        p0 /= 320;
        for (k = 0; k <= n; ++k) {
            const int64_t q = (((int64_t)v3.start[first + k] + (how[i] != NONE ? offset[i] : 0)) * 441 + 160) / 320;
            int64_t rel = (q - p0 + 1) / 2 * 2;
            if (k > 0 && rel < prev + 2) rel = prev + 2;
            if (rel - prev > 0xFFFF || (k < n && rel > 0xFFFF))
                return fail(&v3, "a segment too long for ANLY's 16-bit starts at 22050 Hz"), 1;
            prev = rel;
            if (k < n) {
                pos[first + k] = (uint32_t)(p0 + rel);
                wr16(anly + 36 * (first + k) + 0x20, (uint32_t)rel);
            } else {
                for (j = 0; j < n; ++j) {
                    const uint32_t end = j + 1 < n ? pos[first + j + 1] : (uint32_t)(p0 + rel);
                    wr16(anly + 36 * (first + j) + 0x22, end - pos[first + j]);
                }
            }
        }
    }

    /* the units encoded: the 34 samples before each start 12 before it, as
     * the codec's delay is 22 */
    pcm_room = (size_t)v3.units * LEAD / 2 + (size_t)v2.samples + 4096;
    pcm = (uint8_t *)alloc(pcm_room);
    for (u = 0; u < v3.units; ++u) {
        const uint32_t s = seg_of[u], len = rd16(anly + 36 * u + 0x22);
        const int64_t from = (int64_t)pos[u] - (LEAD - DELAY), to = (int64_t)pos[u] + len + DELAY;
        encoder e;
        int64_t t;
        if (pcm_len + (size_t)(to - from) / 2 + 16 > pcm_room) {
            pcm_room = pcm_room * 2;
            pcm = (uint8_t *)realloc(pcm, pcm_room);
            if (!pcm) return fprintf(stderr, "out of memory\n"), 1;
        }
        enc_reset(&e);
        for (t = from; t < to; t += 2) {
            int16_t x[2];
            int m;
            for (m = 0; m < 2; ++m) {
                const int64_t tt = t + m;
                if (how[s] != NONE)
                    x[m] = tt >= 0 && tt < (int64_t)v2.samples ? v2.audio[tt] : 0;
                else
                    x[m] = lowpass_at(&up, v3.audio, v3.samples, tt * 320, 441);
            }
            pcm[pcm_len++] = enc_pair(&e, x[0], x[1]);
        }
    }

    /* each segment's first sample, counted again */
    fspc = (uint8_t *)alloc(56 * (size_t)v3.segs);
    memcpy(fspc, v3.fspc, 56 * (size_t)v3.segs);
    {
        uint64_t total = 0;
        for (u = 0, i = 0; u < v3.units; ++u) {
            if (rd16(anly + 36 * u + 0x20) == 0) wr32(fspc + 56 * seg_of[u] + 0x30, (uint32_t)total);
            total += rd16(anly + 36 * u + 0x22);
        }
        printf("segments with units: %u found (%u by their neighbours, %u of them between two that agree), %u not "
               "found, which keep their own audio (%u units)\n",
               count[FOUND] + count[BETWEEN] + count[NEIGHBOUR], count[BETWEEN] + count[NEIGHBOUR], count[BETWEEN],
               count[NONE], units_kept);
        printf("recordings: %.1f minutes at 22050 Hz\n", total / 22050.0 / 60);
    }
    if (getenv("V2AUDIO_LOG")) {
        FILE *log = fopen(getenv("V2AUDIO_LOG"), "w");
        if (log) {
            for (i = 0; i < v3.segs; ++i)
                if (seg_has_units(&v3, i))
                    fprintf(log, "%u\t%u\t%d\t%d\t%.3f\t%d\n", i, seg_code(&v3, i), how[i], offset[i], score[i], map[i]);
            fclose(log);
        }
    }

    /* the file: the voice's chunks in their order, with ANLY, FSPC and PCMW
     * new, laid out as Orpheus 3's files are (each 4-byte aligned) */
    {
        uint32_t size = v3.base + 4 + 12 * v3.chunks, at = 4 + 12 * v3.chunks, sum = 0x4AB578E3u;
        uint8_t *vohi = NULL, *csum = NULL;
        for (i = 0; i < v3.chunks; ++i) {
            const uint8_t *e = v3.d + v3.base + 4 + 12 * i;
            const uint32_t n = !memcmp(e, "PCMW", 4) ? (uint32_t)pcm_len : rd32(e + 8);
            size += (n + 3) & ~3u;
        }
        out = (uint8_t *)alloc(size);
        memcpy(out, v3.d, v3.base);
        wr32(out, size);
        wr32(out + v3.base, v3.chunks);
        for (i = 0; i < v3.chunks; ++i) {
            const uint8_t *e = v3.d + v3.base + 4 + 12 * i;
            const uint8_t *src = v3.d + v3.base + rd32(e + 4);
            uint32_t n = rd32(e + 8);
            if (!memcmp(e, "PCMW", 4)) src = pcm, n = (uint32_t)pcm_len;
            if (!memcmp(e, "ANLY", 4)) src = anly;
            if (!memcmp(e, "FSPC", 4)) src = fspc;
            memcpy(out + v3.base + 4 + 12 * i, e, 4);
            wr32(out + v3.base + 4 + 12 * i + 4, at);
            wr32(out + v3.base + 4 + 12 * i + 8, n);
            memcpy(out + v3.base + at, src, n);
            if (!memcmp(e, "VOHI", 4)) vohi = out + v3.base + at;
            if (!memcmp(e, "CSUM", 4)) csum = out + v3.base + at;
            at += (n + 3) & ~3u;
        }
        if (!vohi || !csum) return fail(&v3, "no CSUM"), 1;
        wr16(vohi + 0x10C, 22050);
        for (i = 0; i < 0x128; ++i) sum += 0x33333u * (uint32_t)(vohi[i] ^ 0x55);
        wr32(csum, sum);
        f = fopen(argv[3], "wb");
        if (!f || fwrite(out, 1, size, f) != size) {
            fprintf(stderr, "%s: cannot write\n", argv[3]);
            return 1;
        }
        fclose(f);
        printf("wrote %s: %.1f MB\n", argv[3], size / 1e6);
    }
    return 0;
}
