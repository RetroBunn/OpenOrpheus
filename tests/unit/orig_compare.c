/*
 * orig_compare: run decompiled functions and the original's code side by
 * side on random inputs, and compare everything they return, write and
 * leave behind, bit for bit. This is for code the corpus cannot reach: the
 * corpus has one output rate, so most of the resampler never runs there.
 *
 * Loads A3s.dll as crt_compare does (the engine is not started; only the C
 * runtime inside it initialises) and calls its functions by address. The
 * objects are built by the original's own constructors and set-up, so both
 * sides allocate and free in the original's heap.
 *
 *   orig_compare path\to\A3s.dll [rounds per configuration, default 300]
 *
 * Built with OO_COVERAGE: the report ends with the coverage marks of the
 * code under test, and fails if any of them was not reached.
 * Windows x86, MSVC.
 */
#include <windows.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/biquad.h"
#include "audio/fade.h"
#include "audio/g722.h"
#include "audio/resample.h"
#include "common/buffer.h"
#include "common/crt.h"
#include "common/crtrand.h"
#include "common/intops.h"
#include "engine/api.h"
#include "engine/data.h"
#include "engine/device.h"
#include "engine/lifecycle.h"
#include "engine/params.h"
#include "engine/output.h"
#include "engine/pending.h"
#include "engine/prompts.h"
#include "engine/engine.h"
#include "engine/install.h"
#include "engine/pump.h"
#include "engine/settings.h"
#include "engine/state.h"
#include "engine/sfx.h"
#include "engine/voicedata.h"
#include "engine/voicefile.h"
#include "synth/analysis.h"
#include "synth/cursor.h"
#include "synth/formant.h"
#include "synth/fsynth.h"
#include "synth/lpc.h"
#include "synth/lunt.h"
#include "synth/parametric.h"
#include "synth/prosody.h"
#include "synth/synth.h"
#include "synth/select.h"
#include "synth/units.h"
#include "synth/utterance.h"
#include "synth/words.h"
#include "text/rules.h"
#include "text/symbols.h"
#include "fp/crtmath.h"
#include "fp/x87.h"

static uint8_t *g_base;
#define ORIG(va) ((void *)(g_base + ((uint32_t)(va) - 0x23400000u)))

static uint64_t state = 0x9E3779B97F4A7C15u;
static uint32_t rnd(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (uint32_t)(state >> 16);
}
static int32_t rnd_range(int32_t lo, int32_t hi) { return lo + (int32_t)(rnd() % (uint32_t)(hi - lo + 1)); }

/* ---- the original's functions (__thiscall as __fastcall, unused edx) ---- */

typedef int32_t(__cdecl *resample_fn)(oo_decimator *, oo_interpolator *, const int16_t *, int16_t *, int32_t,
                                      int32_t);
typedef int32_t(__fastcall *interp_run_fn)(oo_interpolator *, void *, const int16_t *, int16_t *, int32_t, int32_t,
                                           int32_t, int32_t);
typedef int32_t(__fastcall *decim_run_fn)(oo_decimator *, void *, const int16_t *, int16_t *, int32_t, int32_t,
                                          int32_t);
typedef void(__fastcall *this_fn)(void *, void *);
typedef void(__fastcall *this_i_fn)(void *, void *, int32_t);
typedef void(__fastcall *this_ii_fn)(void *, void *, int32_t, int32_t);
typedef void *(__fastcall *this_i_ret_fn)(void *, void *, int32_t);
typedef void(__cdecl *setup_fn)(oo_decimator *, oo_interpolator *, int32_t, int32_t);
typedef const int16_t *(__fastcall *sfx_next_fn)(oo_sfx_source *, void *, int32_t *, int32_t);

#define O_RESAMPLE ((resample_fn)ORIG(0x23416430))
#define O_INTERP_RUN ((interp_run_fn)ORIG(0x23416090))
#define O_DECIM_RUN ((decim_run_fn)ORIG(0x23415F30))
#define O_INTERP_CLEAR ((this_fn)ORIG(0x23415CA0))
#define O_DECIM_CLEAR ((this_fn)ORIG(0x23415700))
#define O_INTERP_NEW ((this_i_ret_fn)ORIG(0x23415AF0)) /* constructor: taps */
#define O_DECIM_NEW ((this_i_ret_fn)ORIG(0x23415770))  /* constructor: taps */
#define O_SETUP ((setup_fn)ORIG(0x234162E0))           /* rate in, rate out */
#define O_SFX_NEXT ((sfx_next_fn)ORIG(0x23417690))
#define O_SFX_CLEAR ((this_fn)ORIG(0x23417670))
#define O_RESERVE ((this_i_ret_fn)ORIG(0x23421430))

/* The original's resampler set-up steps, for building objects its way. */
#define O_INTERP_ALLOC ((this_i_fn)ORIG(0x23415B30))     /* up */
#define O_INTERP_IDENTITY ((this_fn)ORIG(0x23415D10))
#define O_INTERP_DESIGN ((this_i_fn)ORIG(0x23415FD0))    /* factor */
#define O_DECIM_DESIGN ((this_ii_fn)ORIG(0x23415EB0))    /* down, factor */
#define O_FACTORS ((factors_fn)ORIG(0x23415D60))         /* rate in, rate out, &up, &down */
typedef void(__cdecl *factors_fn)(int32_t, int32_t, int32_t *, int32_t *);


/* ---- coverage (src/common/coverage.h) ---- */

#define MAX_MARKS 1024
static struct {
    const char *name;
    long n;
} g_cover[MAX_MARKS];
static int g_cover_count;

void oo_coverage_hit(const char *name)
{
    int i;
    for (i = 0; i < g_cover_count; ++i)
        if (!strcmp(g_cover[i].name, name)) break;
    if (i == g_cover_count) {
        if (i == MAX_MARKS) {
            fprintf(stderr, "orig_compare: more than %d coverage marks\n", MAX_MARKS);
            exit(3);
        }
        g_cover[g_cover_count++].name = name;
    }
    g_cover[i].n++;
}

static long covered(const char *name)
{
    int i;
    for (i = 0; i < g_cover_count; ++i)
        if (!strcmp(g_cover[i].name, name)) return g_cover[i].n;
    return 0;
}

/* ---- checks ---- */

static long g_checks, g_bad;

static void fail(const char *what, const char *ctx)
{
    static int all = -1; /* OC_ALL set: print every mismatch, not the first 20 */
    if (all < 0) all = getenv("OC_ALL") != NULL;
    if (all || g_bad < 20) printf("MISMATCH %s (%s)\n", what, ctx);
    g_bad++;
}

static int same_interp(const oo_interpolator *a, const oo_interpolator *b)
{
    int32_t k;
    if (a->taps != b->taps || a->phase_taps != b->phase_taps || a->up != b->up || a->factor != b->factor) return 0;
    if (!a->coef != !b->coef || !a->hist != !b->hist || !a->outs != !b->outs) return 0;
    for (k = 0; k < a->up; ++k) {
        if (a->coef && memcmp(a->coef[k], b->coef[k], (size_t)a->phase_taps * 4)) return 0;
        if (a->hist && memcmp(a->hist[k], b->hist[k], (size_t)a->phase_taps * 4)) return 0;
        if (a->outs && a->outs[k] != b->outs[k]) return 0;
    }
    return 1;
}

static int same_decim(const oo_decimator *a, const oo_decimator *b)
{
    if (a->taps != b->taps || a->down != b->down || a->factor != b->factor) return 0;
    if (a->coef && memcmp(a->coef, b->coef, (size_t)a->taps * 4)) return 0;
    if (a->hist && memcmp(a->hist, b->hist, (size_t)a->taps * 4)) return 0;
    return 1;
}

/* ---- the resampler ---- */

#define MAX_N 4000
#define SRC_LEN (MAX_N + 64)
#define DST_LEN (12 * (MAX_N + 64))

typedef struct pair {
    oo_interpolator *itp;
    oo_decimator *dec;
} pair;

/* A pair built the way the engine builds one: constructors with 25 taps,
 * then either the full set-up from two rates, or the set-up's own steps
 * with chosen factors. */
static pair make_pair(int32_t taps, int32_t rate_in, int32_t rate_out, int32_t up, int32_t down)
{
    pair p;
    p.itp = (oo_interpolator *)calloc(1, sizeof *p.itp);
    p.dec = (oo_decimator *)calloc(1, sizeof *p.dec);
    O_INTERP_NEW(p.itp, NULL, taps);
    O_DECIM_NEW(p.dec, NULL, taps);
    if (rate_in) {
        O_SETUP(p.dec, p.itp, rate_in, rate_out);
    } else {
        ((this_fn)ORIG(0x23415C00))(p.itp, NULL); /* free the phase arrays */
        O_INTERP_ALLOC(p.itp, NULL, up);
        O_INTERP_CLEAR(p.itp, NULL);
        O_INTERP_IDENTITY(p.itp, NULL);
        O_INTERP_DESIGN(p.itp, NULL, up > down ? up : down);
        O_DECIM_DESIGN(p.dec, NULL, down, down);
    }
    return p;
}

/* The same random history (and with `coefs`, random coefficients) in both. */
static void randomise(pair a, pair b, int coefs)
{
    int32_t k, i;
    for (k = 0; k < a.itp->up; ++k) {
        for (i = 0; i < a.itp->phase_taps; ++i) {
            a.itp->hist[k][i] = b.itp->hist[k][i] = (int16_t)rnd();
            if (coefs) a.itp->coef[k][i] = b.itp->coef[k][i] = rnd_range(-40000, 40000);
        }
        a.itp->outs[k] = b.itp->outs[k] = rnd_range(-(1 << 20), 1 << 20);
    }
    for (i = 0; i < a.dec->taps; ++i) {
        a.dec->hist[i] = b.dec->hist[i] = (int16_t)rnd();
        if (coefs) a.dec->coef[i] = b.dec->coef[i] = rnd_range(-40000, 40000);
    }
}

static void fill_src(int16_t *src)
{
    int32_t i, kind = rnd_range(0, 3);
    for (i = 0; i < SRC_LEN; ++i) {
        switch (kind) {
        case 0: src[i] = (int16_t)rnd(); break;                              /* full range */
        case 1: src[i] = (int16_t)rnd_range(-300, 300); break;               /* quiet */
        case 2: src[i] = (rnd() & 1) ? 32767 : -32768; break;                /* extremes */
        default: src[i] = (int16_t)(i % 50 < 25 ? 20000 : -20000); break;    /* square */
        }
    }
}

static int32_t pick_n(int flush)
{
    int32_t n = (rnd() % 10 < 3) ? rnd_range(0, 60) : rnd_range(61, MAX_N);
    (void)flush;
    return n;
}

static int16_t g_src[SRC_LEN], g_dst_a[DST_LEN], g_dst_b[DST_LEN];
static long g_skipped;

/*
 * The long-block decimator starts with a step of ((M - phase) % M) + 1,
 * from a phase every decimator shares (A3s.dll 0x2346EA20). Once a
 * decimator with a larger M has left the phase above this one's M, the
 * step can be negative, and the original reads and writes just outside
 * the history and the block (see decim_long in resample.c). The C code
 * makes the same accesses, but the memory around each side's arrays
 * differs, so such a call cannot be compared and is skipped.
 */
static int negative_step(const oo_decimator *dec, int32_t n, int32_t down, int32_t factor)
{
    int32_t phase = *(const int32_t *)ORIG(0x2346EA20);
    if (down != dec->down || factor != dec->factor) /* re-designed first */
        down = factor >= 2 && factor <= 11 ? down : 1;
    if (down <= 1 || n <= dec->taps + dec->taps) return 0; /* a copy, or the short-block decimator */
    return (down - phase) % down + 1 < 0;
}

static void run_pair(const char *name, pair a, pair b, int rounds)
{
    int r;
    char ctx[160];
    for (r = 0; r < rounds; ++r) {
        int32_t n = pick_n(0), ra, rb, kind = (int32_t)(rnd() % 8);
        fill_src(g_src);
        memset(g_dst_a, 0x5A, sizeof g_dst_a);
        memset(g_dst_b, 0x5A, sizeof g_dst_b);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, n %d, kind %d", name, r, n, kind);
        if (kind == 6) { /* the interpolator on its own, any factors */
            int32_t up = rnd_range(1, 11), factor = (rnd() & 3) ? up : rnd_range(1, 12), sum = (int32_t)(rnd() & 1);
            if (rnd() & 1) { up = a.itp->up; factor = a.itp->factor; }
            ra = O_INTERP_RUN(a.itp, NULL, g_src, g_dst_a, n, up, factor, sum);
            rb = oo_interp_run(b.itp, g_src, g_dst_b, n, up, factor, (uint8_t)sum);
        } else if (kind == 7) { /* the decimator on its own, any factors */
            int32_t down = rnd_range(1, 11), factor = (rnd() & 3) ? down : rnd_range(1, 12);
            if (rnd() & 1) { down = a.dec->down; factor = a.dec->factor; }
            if (negative_step(a.dec, n, down, factor)) { g_skipped++; continue; }
            ra = O_DECIM_RUN(a.dec, NULL, g_src, g_dst_a, n, down, factor);
            rb = oo_decim_run(b.dec, g_src, g_dst_b, n, down, factor);
        } else {
            int32_t flush = kind < 3;
            if (kind == 5) { /* a stale factor: the next call re-designs the filter */
                int32_t f = rnd_range(1, 12);
                if (rnd() & 1) a.itp->factor = b.itp->factor = f;
                else a.dec->factor = b.dec->factor = f;
            }
            /* the L/M path keeps 100 M input samples times L in a buffer for 11 x 11 */
            if (a.itp->up > 11 || a.dec->down > 11) continue;
            if (a.itp->up == 1 && negative_step(a.dec, n + (flush ? 12 : 0), a.dec->down, a.dec->down)) {
                g_skipped++;
                continue;
            }
            ra = O_RESAMPLE(a.dec, a.itp, g_src, g_dst_a, n, flush);
            rb = oo_resample(b.dec, b.itp, g_src, g_dst_b, n, (uint8_t)flush);
        }
        g_checks++;
        if (ra != rb) fail("return value", ctx);
        if (memcmp(g_dst_a, g_dst_b, sizeof g_dst_a)) {
            int32_t at = 0, last = 0, count = 0, j;
            for (j = 0; j < DST_LEN; ++j)
                if (g_dst_a[j] != g_dst_b[j]) {
                    if (!count++) at = j;
                    last = j;
                }
            _snprintf_s(ctx + strlen(ctx), sizeof ctx - strlen(ctx), _TRUNCATE,
                        "; returned %d; %d samples differ in [%d, %d]: original %d, C %d; taps %d L %d M %d", ra,
                        count, at, last, g_dst_a[at], g_dst_b[at], a.dec->taps, a.itp->up, a.dec->down);
            fail("output", ctx);
        }
        if (!same_interp(a.itp, b.itp)) fail("interpolator state", ctx);
        if (!same_decim(a.dec, b.dec)) fail("decimator state", ctx);
        if (rnd() % 16 == 0) {
            O_INTERP_CLEAR(a.itp, NULL);
            oo_interp_clear(b.itp);
            O_DECIM_CLEAR(a.dec, NULL);
            oo_decim_clear(b.dec);
            if (!same_interp(a.itp, b.itp) || !same_decim(a.dec, b.dec)) fail("state after clear", ctx);
        }
    }
}

/* The constructors, the choice of factors and the set-up, side by side
 * with the original's. Filters of up to 25 taps: longer ones read past the
 * coefficient tables (see resample.c). When no factor pair beats the
 * starting error, the factors come out of what the caller had in them,
 * which for the set-up is its uninitialised stack; such rates are compared
 * only through the factor search. */
static void test_resampler_setup(int rounds)
{
    static const int32_t engine_rates[] = {6000, 8000, 11025, 16000, 22050, 32000, 44100, 48000};
    long checks = 0, skipped = 0, before = g_bad;
    char ctx[160];
    int r;

    for (r = 0; r < rounds * 4; ++r) {
        const int32_t taps = rnd() % 4 ? 25 : rnd_range(-3, 25);
        int32_t in, out, ua, da, ub, db;
        oo_interpolator ia, ib;
        oo_decimator dca, dcb;
        if (rnd() % 2) {
            in = engine_rates[rnd() % 8];
            out = engine_rates[rnd() % 8];
        } else {
            in = rnd_range(1000, 100000);
            out = rnd() % 2 ? engine_rates[rnd() % 8] : rnd_range(1000, 100000);
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "resampler set-up, taps %d, %d to %d Hz", taps, in, out);
        checks++;

        ua = ub = 5; /* when nothing does better, the result depends on these */
        da = db = 3;
        O_FACTORS(in, out, &ua, &da);
        oo_resample_factors(in, out, &ub, &db);
        if (ua != ub || da != db) fail("factors", ctx);
        {
            int32_t u2 = 7, d2 = 2;
            oo_resample_factors(in, out, &u2, &d2);
            if (u2 != ub || d2 != db) { /* nothing did better: the set-up would read its stack */
                skipped++;
                continue;
            }
        }

        memset(&ia, 0x5A, sizeof ia);
        memset(&ib, 0x5A, sizeof ib);
        memset(&dca, 0x5A, sizeof dca);
        memset(&dcb, 0x5A, sizeof dcb);
        if ((void *)O_INTERP_NEW(&ia, NULL, taps) != &ia || oo_interp_init(&ib, taps) != &ib) fail("returned", ctx);
        if ((void *)O_DECIM_NEW(&dca, NULL, taps) != &dca || oo_decim_init(&dcb, taps) != &dcb) fail("returned", ctx);
        if (memcmp(&ia, &ib, sizeof ia)) fail("interpolator after construction", ctx);
        if (dca.taps != dcb.taps || dca.down != dcb.down || dca.factor != dcb.factor || !dca.coef != !dcb.coef ||
            !dca.hist != !dcb.hist || (dca.hist && memcmp(dca.hist, dcb.hist, (size_t)dca.taps * 4)))
            fail("decimator after construction", ctx);
        if (dca.taps <= 0) continue;
        O_SETUP(&dca, &ia, in, out);
        oo_resample_setup(&dcb, &ib, in, out);
        if (!same_interp(&ia, &ib)) fail("interpolator after set-up", ctx);
        if (!same_decim(&dca, &dcb)) fail("decimator after set-up", ctx);
    }
    printf("resampler set-up: %ld compared (%ld set-ups skipped: no factors found), %ld mismatches\n", checks,
           skipped, g_bad - before);
}

static void test_resampler(int rounds)
{
    static const int32_t rates[][2] = {
        {11025, 22050}, {16000, 22050}, {22050, 22050}, {22050, 11025}, {22050, 16000}, {8000, 22050},
        {22050, 8000},  {11025, 44100}, {44100, 22050}, {16000, 8000},  {11025, 16000}, {16000, 11025},
        {6000, 22050},  {22050, 6000},  {48000, 22050}, {22050, 48000},
    };
    static const int32_t odd_taps[] = {1, 3, 5, 13, 24};
    char name[64];
    int i, up, down;
    long before = g_bad;

    for (i = 0; i < (int)(sizeof rates / sizeof rates[0]); ++i) {
        pair a = make_pair(25, rates[i][0], rates[i][1], 0, 0), b = make_pair(25, rates[i][0], rates[i][1], 0, 0);
        _snprintf_s(name, sizeof name, _TRUNCATE, "%d to %d Hz (L/M %d/%d)", rates[i][0], rates[i][1], a.itp->up,
                    a.dec->down);
        if (rnd() & 1) randomise(a, b, 0);
        run_pair(name, a, b, rounds);
    }
    for (up = 1; up <= 11; ++up) {
        for (down = 1; down <= 11; ++down) {
            pair a = make_pair(25, 0, 0, up, down), b = make_pair(25, 0, 0, up, down);
            _snprintf_s(name, sizeof name, _TRUNCATE, "L/M %d/%d", up, down);
            randomise(a, b, (up + down) % 3 == 0);
            run_pair(name, a, b, rounds / 4 + 1);
        }
    }
    for (i = 0; i < (int)(sizeof odd_taps / sizeof odd_taps[0]); ++i) {
        up = rnd_range(1, 11);
        down = rnd_range(1, 11);
        {
            pair a = make_pair(odd_taps[i], 0, 0, up, down), b = make_pair(odd_taps[i], 0, 0, up, down);
            _snprintf_s(name, sizeof name, _TRUNCATE, "%d taps, L/M %d/%d", odd_taps[i], up, down);
            randomise(a, b, 1);
            run_pair(name, a, b, rounds);
        }
    }
    printf("resampler: %ld calls compared, %ld mismatches (%ld calls skipped: negative first step)\n", g_checks,
           g_bad - before, g_skipped);
}

/* ---- the sound-effect source ---- */

static int same_sfx(const oo_sfx_source *a, const oo_sfx_source *b, const oo_buffer *ba, const oo_buffer *bb)
{
    if (a->count != b->count || a->pos != b->pos || ba->bytes != bb->bytes) return 0;
    if (a->count > 0 && memcmp(a->queue, b->queue, (size_t)a->count * 2)) return 0;
    return 1;
}

static void test_sfx(int rounds)
{
    long checks = 0, before = g_bad;
    int r;
    char ctx[96];

    for (r = 0; r < rounds; ++r) {
        int16_t *samples[6];
        int32_t lengths[6], e, effects = rnd_range(1, 6), queued = rnd_range(1, 8), i, step;
        oo_sfx_source a, b;
        oo_buffer ba = {NULL, 8, 2, 0}, bb = {NULL, 8, 2, 0};

        for (e = 0; e < effects; ++e) {
            lengths[e] = rnd() % 8 ? rnd_range(1, 6000) : rnd_range(1, 70000);
            samples[e] = (int16_t *)malloc((size_t)lengths[e] * 2);
            for (i = 0; i < lengths[e]; ++i) samples[e][i] = (int16_t)rnd();
        }
        memset(&a, 0, sizeof a);
        a.samples = (const int16_t **)samples;
        a.lengths = lengths;
        b = a;
        a.queue_buf = &ba;
        b.queue_buf = &bb;
        a.queue = (int16_t *)O_RESERVE(&ba, NULL, queued);
        b.queue = (int16_t *)O_RESERVE(&bb, NULL, queued);
        for (i = 0; i < queued; ++i) a.queue[i] = b.queue[i] = (int16_t)rnd_range(0, effects - 1);
        a.count = b.count = (int16_t)queued;
        a.pos = b.pos = rnd() % 4 ? 0 : rnd_range(0, lengths[a.queue[0]] - 1);

        for (step = 0; step < 4000; ++step) {
            int32_t max = rnd() % 10 ? rnd_range(1, 3000) : rnd_range(1, 70000), ga = -7, gb = -7;
            const int16_t *pa = O_SFX_NEXT(&a, NULL, &ga, max), *pb = oo_sfx_next(&b, &gb, max);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "sound effects, round %d, step %d, max %d", r, step, max);
            checks++;
            if (pa != pb) fail("returned samples", ctx);
            if (ga != gb) fail("sample count", ctx);
            if (!same_sfx(&a, &b, &ba, &bb)) fail("queue state", ctx);
            if (!pa) break;
        }
        if (rnd() & 1) {
            O_SFX_CLEAR(&a, NULL);
            oo_sfx_clear(&b);
            checks++;
            if (!same_sfx(&a, &b, &ba, &bb)) fail("queue state after clear", "sound effects");
        }
        for (e = 0; e < effects; ++e) free(samples[e]);
        /* the queues stay allocated in the original's heap: a few bytes per round */
    }
    printf("sound effects: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- mode 1: fades, overlap-add, join and gain ---- */

typedef int32_t(__cdecl *peak_fn)(const int16_t *, int32_t);
typedef void(__cdecl *fade_linear_fn)(int16_t *, int32_t, int32_t, int32_t);
typedef void(__cdecl *fade_window_fn)(int16_t *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
typedef void(__cdecl *crossfade_fn)(int32_t, int32_t, int16_t *, int32_t, int32_t, int32_t, int32_t, int32_t,
                                    int32_t);
typedef void(__cdecl *overlap_add_fn)(int16_t *, int16_t *, int32_t, int32_t, int32_t);
typedef uint32_t(__fastcall *join_fn)(oo_synth *, void *);
typedef int32_t(__fastcall *gain_fn)(oo_synth *, void *, int32_t, const int16_t *, int32_t, int32_t);

#define O_PEAK ((peak_fn)ORIG(0x23421DE0))
#define O_FADE_LINEAR ((fade_linear_fn)ORIG(0x23417780))
#define O_FADE_WINDOW ((fade_window_fn)ORIG(0x23417A70))
#define O_CROSSFADE ((crossfade_fn)ORIG(0x23417CD0))
#define O_OVERLAP_ADD ((overlap_add_fn)ORIG(0x23417970))
#define O_JOIN_LONG ((join_fn)ORIG(0x2340EF10))
#define O_GAIN ((gain_fn)ORIG(0x2340E690))

int32_t oo_global_join_rule(void) { return *(int32_t *)ORIG(0x2346EA14); }
struct oo_window *oo_global_window(void) { return (struct oo_window *)ORIG(0x2347D704); }

/* Called only by oo_units_block and oo_units_fetch, which this test does not run. */
static void not_here(const char *what)
{
    fprintf(stderr, "orig_compare: %s called\n", what);
    exit(3);
}
void oo_sub_2340C370(oo_synth *s) { (void)s; not_here("0x2340C370"); }
void oo_sub_2340E290(oo_synth *s) { (void)s; not_here("0x2340E290"); }
void oo_sub_2340E490(oo_synth *s) { (void)s; not_here("0x2340E490"); }
const oo_segment *oo_global_no_segment(void) { return (const oo_segment *)ORIG(0x23451E38); }
const uint16_t *oo_global_no_params(void) { return (const uint16_t *)ORIG(0x23451DF4); }
const uint8_t *oo_global_no_candidate(void) { return (const uint8_t *)ORIG(0x23451E0C); }
const int16_t *oo_global_default_params(void) { return (const int16_t *)ORIG(0x23451AD0); }
const oo_source *oo_global_default_source(void) { return (const oo_source *)ORIG(0x23451A30); }
struct oo_res_tables *oo_global_res_tables(void) { return (struct oo_res_tables *)ORIG(0x2346E994); }
struct oo_voice_entry *oo_global_voices(void) { return *(struct oo_voice_entry **)ORIG(0x2346E978); }
struct oo_cached_file *oo_global_voice_files(void) { return (struct oo_cached_file *)ORIG(0x23483EE8); }
struct oo_cached_file *oo_global_tts_files(void) { return (struct oo_cached_file *)ORIG(0x2348D078); }
struct oo_cached_file *oo_global_exc_files(void) { return (struct oo_cached_file *)ORIG(0x23496208); }
void *oo_global_data_lock(void) { return *(void **)ORIG(0x23483E34); }
const int16_t *oo_global_default_shape(void) { return (const int16_t *)ORIG(0x23451A3C); }
const uint16_t *oo_global_folder(void) { return (const uint16_t *)ORIG(0x2347FACA); }
struct oo_voice_list *oo_global_voice_list(void) { return (struct oo_voice_list *)ORIG(0x2346E758); }
const oo_track_rec *oo_global_track_defaults(void) { return (const oo_track_rec *)ORIG(0x23451338); }
struct oo_language_list *oo_global_language_list(void) { return (struct oo_language_list *)ORIG(0x234802E8); }
uint16_t *oo_global_settings_folder(void) { return (uint16_t *)ORIG(0x2347D4E0); }
struct oo_settings *oo_global_settings(void) { return (struct oo_settings *)ORIG(0x2347B338); }
struct oo_device_list *oo_global_devices(int32_t kind)
{
    return (struct oo_device_list *)ORIG(kind ? 0x2347BEA0 : 0x23479F08);
}
uint8_t *oo_global_direct_sound(void) { return (uint8_t *)ORIG(0x2347D6EA); }
uint8_t *oo_global_plays_8000(void) { return (uint8_t *)ORIG(0x2347D6EB); }
uint8_t *oo_global_plays_16000(void) { return (uint8_t *)ORIG(0x2347D6F0); }
uint8_t *oo_global_settings_loaded(void) { return (uint8_t *)ORIG(0x2347D6F3); }
oo_prompt *oo_global_prompts(void) { return (oo_prompt *)ORIG(0x23450050); }
uint16_t *oo_global_prompt_buffer(void) { return (uint16_t *)ORIG(0x23466800); }
int32_t oo_global_prompt_language(void) { return *(int32_t *)ORIG(0x23480014); }
volatile int32_t *oo_global_engine_ready(void) { return (volatile int32_t *)ORIG(0x2346E500); }
int32_t oo_global_install_status(void) { return *(volatile int32_t *)ORIG(0x2347FAC0); }
struct oo_settings *oo_global_settings_saved(void) { return (struct oo_settings *)ORIG(0x2347BA80); }
int32_t oo_global_tick_volume(void) { return *(volatile int32_t *)ORIG(0x234523BC); }
struct oo_voice_list *oo_global_installed_voices(void) { return (struct oo_voice_list *)ORIG(0x2346E530); }
void **oo_global_data_lock_slot(void) { return (void **)ORIG(0x23483E34); }
struct oo_tree *oo_global_tree(void) { return (struct oo_tree *)ORIG(0x2347FA80); }
const void *oo_global_vtable(int32_t cls)
{
    static const uint32_t va[5] = {0x23444DAC, 0x23444DD0, 0x23444DF4, 0x23444E18, 0x23444E3C};
    return ORIG(va[cls]);
}
int32_t oo_global_language_count(void) { return *(int32_t *)ORIG(0x234802E8); }
int32_t oo_global_language_id(int32_t language) { return *(int32_t *)ORIG(0x234802F0 + 140 * (uint32_t)language); }
uint16_t *oo_global_install_folder(void) { return (uint16_t *)ORIG(0x2347D2D0); }
uint16_t *oo_global_lexicon_folder(void) { return (uint16_t *)ORIG(0x2347B758); }
uint16_t *oo_global_tts_folder(void) { return (uint16_t *)ORIG(0x234839A0); }
uint16_t *oo_global_exc_folder(void) { return (uint16_t *)ORIG(0x23483BA8); }

/* The host services the code under test uses: the original's own. */
int64_t oo_plat_time(void) { return ((int64_t(__cdecl *)(int64_t *))ORIG(0x2342C4AA))(NULL); }
void *oo_plat_new(uint32_t size) { return ((void *(__cdecl *)(uint32_t))ORIG(0x2342ABE2))(size); }
void oo_plat_free(void *p) { ((void(__cdecl *)(void *))ORIG(0x2342AB7A))(p); }
void *oo_plat_malloc(uint32_t size) { return ((void *(__cdecl *)(uint32_t))ORIG(0x2342C7F9))(size); }
void *oo_plat_realloc(void *p, uint32_t size) { return ((void *(__cdecl *)(void *, uint32_t))ORIG(0x2342C516))(p, size); }
const oo_unit_record *oo_global_default_unit(void) { return (const oo_unit_record *)ORIG(0x23451E14); }

/* Buffers with room on both sides, so that writes outside the nominal
 * block land in compared memory too. */
#define MARGIN 4096
#define BLOCK 3000
static int16_t g_a[MARGIN + BLOCK + MARGIN], g_b[MARGIN + BLOCK + MARGIN];
static int16_t g_sa[MARGIN + 1400 + MARGIN], g_sb[MARGIN + 1400 + MARGIN];

static void fill_both(int16_t *a, int16_t *b, size_t n)
{
    size_t i;
    int kind = rnd_range(0, 3);
    for (i = 0; i < n; ++i) {
        int16_t v = kind == 0 ? (int16_t)rnd() : kind == 1 ? (int16_t)rnd_range(-300, 300)
                  : kind == 2 ? ((rnd() & 1) ? 32767 : -32768) : 0;
        if (kind == 3 && rnd() % 50 == 0) v = (int16_t)rnd();
        a[i] = b[i] = v;
    }
}

static void test_units(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[160];
    int r;
    oo_synth *sa = (oo_synth *)calloc(1, sizeof(oo_synth));
    oo_position cur;
    static const int32_t rules[] = {0, 1, 2, 3, 4, -1, 7};

    memset(&cur, 0, sizeof cur);
    sa->cursor = &cur;
    ((const int16_t *(__cdecl *)(int32_t))ORIG(0x23417880))(200); /* the window, as at start-up */

    for (r = 0; r < rounds * 20; ++r) {
        int16_t *a = g_a + MARGIN, *b = g_b + MARGIN;
        int32_t n = rnd() % 8 ? rnd_range(0, 1500) : rnd_range(-3, BLOCK), what = r % 7;
        fill_both(g_a, g_b, sizeof g_a / sizeof g_a[0]);
        checks++;
        if (what == 0) {
            int32_t pa = O_PEAK(a, n), pb = oo_peak(b, n);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "peak, n %d", n);
            if (pa != pb) fail("peak", ctx);
        } else if (what == 1) {
            int32_t in = rnd_range(-3, n + 3), out = rnd_range(-3, n + 3);
            if (n < 0) n = 0;
            O_FADE_LINEAR(a, n, in, out);
            oo_fade_linear(b, n, in, out);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fade_linear, n %d in %d out %d", n, in, out);
            if (memcmp(g_a, g_b, sizeof g_a)) fail("fade_linear", ctx);
        } else if (what == 2) {
            int32_t m = n < 0 ? 0 : n, rise = rnd_range(-5, m + 20), fall = rnd_range(0, m + 20);
            int32_t lead = rnd_range(-5, m + 40), gap = rnd_range(0, m + 20);
            int32_t size = (rnd() & 1) ? 200 : rnd_range(2, 200);
            O_FADE_WINDOW(a, m, rise, fall, lead, gap, size);
            oo_fade_window(b, m, rise, fall, lead, gap, size);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fade_window, n %d rise %d fall %d lead %d gap %d size %d", m,
                        rise, fall, lead, gap, size);
            if (memcmp(g_a, g_b, sizeof g_a)) fail("fade_window", ctx);
        } else if (what == 3) {
            int32_t m = n < 0 ? 0 : n, prev = rnd_range(0, m), head = rnd_range(0, prev + 5);
            int32_t skip = rnd_range(0, m - prev), fade = rnd_range(0, m - prev - skip + 5);
            int32_t hl = (int32_t)(rnd() & 1), tl = (int32_t)(rnd() & 1);
            O_CROSSFADE(hl, tl, a, m, head, fade, prev, skip, 200);
            oo_crossfade((uint8_t)hl, (uint8_t)tl, b, m, head, fade, prev, skip, 200);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "crossfade %d/%d, n %d head %d fade %d prev %d skip %d", hl, tl,
                        m, head, fade, prev, skip);
            if (memcmp(g_a, g_b, sizeof g_a)) fail("crossfade", ctx);
        } else if (what == 4) {
            int32_t m = n < 0 ? 0 : n, prev = rnd_range(-3, 1379), keep = rnd_range(-3, m < 1379 ? m : 1379);
            fill_both(g_sa, g_sb, sizeof g_sa / sizeof g_sa[0]);
            if (prev > m) prev = m;
            O_OVERLAP_ADD(a, g_sa + MARGIN, m, prev, keep);
            oo_overlap_add(b, g_sb + MARGIN, m, prev, keep);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "overlap_add, n %d prev %d keep %d", m, prev, keep);
            if (memcmp(g_a, g_b, sizeof g_a) || memcmp(g_sa, g_sb, sizeof g_sa)) fail("overlap_add", ctx);
        } else if (what == 5) {
            static const uint16_t joins[] = {0, 100, 50, 99, 101, 65535};
            static const int16_t pcts[] = {0, 95, 96, 50, -1, 1000, -32768};
            uint32_t ea;
            uint8_t c;
            *(int32_t *)ORIG(0x2346EA14) = rules[rnd() % 7];
            cur.join = rnd() & 1 ? joins[rnd() % 6] : (uint16_t)rnd();
            sa->unit_params[OO_UP_JOIN] = rnd() & 1 ? pcts[rnd() % 7] : (int16_t)rnd();
            ea = O_JOIN_LONG(sa, NULL);
            c = oo_units_join_long(sa);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "join_long, rule %d join %u pct %d", oo_global_join_rule(),
                        cur.join, sa->unit_params[OO_UP_JOIN]);
            /* the hybrid's adapter returns this whole eax (see hy_units_join_long) */
            if (ea != (((uint32_t)(uint16_t)sa->unit_params[OO_UP_JOIN] & 0xFF00u) | c)) fail("join_long", ctx);
            *(int32_t *)ORIG(0x2346EA14) = 0;
        } else {
            static const uint16_t kinds[] = {0, 1, 2, 3, 6, 7, 8, 5};
            int32_t pos = rnd_range(0, OO_SYNTH_POSITIONS - 1), level = rnd() % 4 ? rnd_range(0, 40000)
                                                                                 : (int32_t)rnd();
            int32_t ga, gb;
            sa->positions[pos].kind = rnd() & 1 ? kinds[rnd() % 8] : (uint16_t)rnd();
            ga = O_GAIN(sa, NULL, pos, a, level, n);
            gb = oo_units_gain(sa, pos, b, level, n);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "gain, pos %d kind %u level %d n %d", pos,
                        sa->positions[pos].kind, level, n);
            if (ga != gb) fail("gain", ctx);
        }
    }
    free(sa);
    printf("mode 1 helpers: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- mode 1: which units a block needs, and where their data is ---- */

typedef void(__fastcall *span_fn)(oo_synth *, void *, int32_t, int32_t, int32_t *, int32_t *, int32_t *, int32_t *,
                                  int32_t *);
typedef int32_t(__fastcall *offset_fn)(oo_synth *, void *, int32_t);
#define O_SPAN ((span_fn)ORIG(0x2340E910))
#define O_DATA_OFFSET ((offset_fn)ORIG(0x2340E890))

#define TEST_UNITS 2048
#define TEST_SEGMENTS 8

static void test_unit_span(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[200];
    int r;
    oo_synth *s = (oo_synth *)calloc(1, sizeof(oo_synth));
    oo_voice_header *v = (oo_voice_header *)calloc(1, sizeof(oo_voice_header));
    oo_unit_record *units = (oo_unit_record *)calloc(TEST_UNITS, sizeof(oo_unit_record));
    oo_segment *segs = (oo_segment *)calloc(TEST_SEGMENTS, sizeof(oo_segment));
    oo_position cur;

    memset(&cur, 0, sizeof cur);
    s->cursor = &cur;
    s->voice = v;
    v->units = units;
    v->segments = segs;
    v->segment_count = TEST_SEGMENTS;

    for (r = 0; r < rounds * 20; ++r) {
        int32_t i, oa[5], ob[5], back, need, rel, da, db;
        /* a fresh table now and then: units of 20 to 400 samples, a few empty */
        if (r % 50 == 0) {
            for (i = 0; i < TEST_UNITS; ++i) {
                units[i].length = (uint16_t)(rnd() % 40 ? rnd_range(20, 400) : 0);
                units[i].start = (uint16_t)rnd_range(0, 300);
            }
            for (i = 0; i < TEST_SEGMENTS; ++i) segs[i].link = rnd() & 1 ? -1 : rnd_range(0, 5);
        }
        v->encoding = (uint16_t)(rnd() % 6 ? rnd_range(1, 2) : rnd_range(0, 4));
        v->unit_header = rnd_range(0, 20);
        v->data_size = rnd() % 3 == 0 ? -1 : rnd_range(0, rnd() & 1 ? 2000 : 2000000);
        cur.segment = (uint32_t)rnd_range(0, TEST_SEGMENTS);
        cur.unit = rnd() % 20 ? rnd_range(64, TEST_UNITS - 128) : 0;
        cur.unit_count = rnd_range(0, 6);
        cur.first_sample = rnd_range(-100, 1000000);
        s->unit_index = cur.unit ? rnd_range(0, 5) : (rnd() & 1 ? 0 : rnd_range(0, 5));
        s->unit_pos = rnd_range(-50, 500);
        back = rnd_range(0, 400);
        need = rnd_range(1, 600);
        for (i = 0; i < 5; ++i) oa[i] = ob[i] = -7777; /* the empty case leaves `repeat` alone */

        O_SPAN(s, NULL, back, need, &oa[0], &oa[1], &oa[2], &oa[3], &oa[4]);
        oo_units_span(s, back, need, &ob[0], &ob[1], &ob[2], &ob[3], &ob[4]);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE,
                    "span: unit %d index %d count %d segment %u pos %d back %d need %d -> %d %d %d %d %d", cur.unit,
                    s->unit_index, cur.unit_count, cur.segment, s->unit_pos, back, need, oa[0], oa[1], oa[2], oa[3],
                    oa[4]);
        checks++;
        if (memcmp(oa, ob, sizeof oa)) fail("units_span", ctx);

        rel = cur.unit ? rnd_range(-8, 8) : rnd_range(0, 8);
        da = O_DATA_OFFSET(s, NULL, rel);
        db = oo_units_data_offset(s, rel);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "data offset: encoding %u unit %d rel %d size %d -> %d / %d",
                    v->encoding, cur.unit, rel, v->data_size, da, db);
        checks++;
        if (da != db) fail("units_data_offset", ctx);
    }
    free(segs);
    free(units);
    free(v);
    free(s);
    printf("unit spans and offsets: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the unit decoder and G.722 ---- */

typedef void *(__fastcall *g722_reset_fn)(oo_g722 *, void *);
typedef void(__fastcall *g722_decode_fn)(oo_g722 *, void *, const uint8_t *, int16_t *, int32_t);
typedef int32_t(__fastcall *unit_decode_fn)(void *, void *, int32_t, const uint8_t *, int16_t *, int32_t, int32_t,
                                            int32_t, int32_t, int32_t, double);
#define O_G722_RESET ((g722_reset_fn)ORIG(0x23409E80))
#define O_G722_DECODE ((g722_decode_fn)ORIG(0x2340A660))
#define O_UNIT_DECODE ((unit_decode_fn)ORIG(0x23408CE0))

#define DEC_SIZE 0xB08 /* the decoder object: synth +0x11738 up to +0x12240 */
#define DEC_N 3000

static void random_ints(int32_t *a, int32_t *b, int n, int wide)
{
    int i;
    for (i = 0; i < n; ++i) a[i] = b[i] = wide ? (int32_t)(rnd() ^ (rnd() << 16)) : rnd_range(-40000, 40000);
}

static void test_decoder(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[120];
    int r;
    static uint8_t in[DEC_N + 64];
    static int16_t oa[DEC_N + 128], ob[DEC_N + 128];
    uint8_t *da = (uint8_t *)calloc(1, DEC_SIZE), *db = (uint8_t *)calloc(1, DEC_SIZE);
    oo_g722 *sa = (oo_g722 *)(da + 0x47C), *sb = (oo_g722 *)(db + 0x47C);

    for (r = 0; r < rounds * 10; ++r) {
        int32_t n = rnd() % 6 ? rnd_range(0, DEC_N) : rnd_range(0, 40), i, what = r % 4;
        for (i = 0; i < (int32_t)sizeof in; ++i) in[i] = (uint8_t)(rnd() % 5 ? rnd() : (rnd() & 1 ? 0xFF : 0));
        memset(oa, 0x5A, sizeof oa);
        memset(ob, 0x5A, sizeof ob);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "decoder, round %d, kind %d, n %d", r, what, n);
        checks++;
        if (what == 0) { /* the reset, over whatever was there */
            random_ints((int32_t *)sa, (int32_t *)sb, 261, 1);
            if ((oo_g722 *)O_G722_RESET(sa, NULL) != sa || oo_g722_reset(sb) != sb) fail("g722 reset result", ctx);
        } else if (what == 1) { /* G.722 from the reset state, or from any predictor state */
            O_G722_RESET(sa, NULL);
            oo_g722_reset(sb);
            if (rnd() & 1) {
                int wide = (int)(rnd() & 1);
                random_ints(&sa->slow, &sb->slow, 4 + 12 + 12 + 1, wide); /* up to nbl */
                random_ints(&sa->nbh, &sb->nbh, 1, wide);
                random_ints((int32_t *)&sa->low, (int32_t *)&sb->low, 84, wide);
            }
            O_G722_DECODE(sa, NULL, in, oa, n);
            oo_g722_decode(sb, in, ob, n);
        } else { /* the dispatcher: PCM, G.722, silence, with and without data */
            static const int32_t encodings[] = {1, 2, 2, 2, 5, 6, 0, 7};
            int32_t enc = encodings[rnd() % 8];
            const uint8_t *src = rnd() % 5 ? in : NULL;
            if (enc == 1 && n > (int32_t)sizeof in / 2) n = (int32_t)sizeof in / 2;
            O_UNIT_DECODE(da, NULL, enc, src, oa, n, n, 100, 0, 0, 0.0);
            oo_unit_decode(db, enc, src, ob, n, n, 100, 0, 0, 0.0);
        }
        if (memcmp(oa, ob, sizeof oa)) fail("decoded samples", ctx);
        if (memcmp(da, db, DEC_SIZE)) fail("decoder state", ctx);
    }
    free(da);
    free(db);
    printf("unit decoder and G.722: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- mode 1: which unit, its parameters, pitch and level ---- */

typedef int32_t(__fastcall *synth_fn)(oo_synth *, void *);
typedef int32_t(__fastcall *pitch_fn)(oo_pitch *, void *, int32_t, const oo_contour *, int32_t, int32_t,
                                      const int32_t *);
typedef int32_t(__cdecl *mulq_fn)(int32_t, int32_t);
#define O_CHOOSE ((synth_fn)ORIG(0x2340C370))
#define O_PARAMS ((synth_fn)ORIG(0x2340E290))
#define O_LEVEL ((synth_fn)ORIG(0x2340E490))
#define O_PITCH ((pitch_fn)ORIG(0x23412200))
#define O_MULQ ((mulq_fn)ORIG(0x23421C40))

static int32_t wide(void) { return rnd() % 4 ? rnd_range(-100000, 100000) : (int32_t)(rnd() ^ (rnd() << 16)); }

static void random_contour(oo_contour *c)
{
    int k;
    memset(c, 0, sizeof *c);
    c->value0 = rnd_range(-3000, 3000);
    c->time0 = rnd_range(-500, 3000);
    c->no_clamp = (uint8_t)(rnd() % 4 == 0);
    c->count = rnd() % 8 ? rnd_range(0, 5) : rnd_range(-2, 0);
    for (k = 0; k < 5; ++k) {
        c->value[k] = rnd_range(-3000, 3000);
        c->dur[k] = rnd() % 8 ? rnd_range(1, 800) : rnd_range(-5, 0);
    }
}

static void random_pitch(oo_pitch *a, oo_pitch *b, const oo_pitch_info *info)
{
    int k;
    memset(a, 0, sizeof *a);
    a->info = info;
    for (k = 0; k < 1200; ++k) a->ratio[k] = rnd() % 50 ? 100 + k / 12 + rnd_range(0, 2) : wide();
    a->center = rnd_range(-2000, 2000);
    a->declination = rnd() % 4 ? rnd_range(-300, 300) : wide();
    a->high = wide(); /* outputs: anything before the call */
    a->mid = wide();
    *b = *a;
}

static void test_prosody(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, k;
    size_t size = sizeof(oo_synth);
    oo_synth *sa = (oo_synth *)calloc(1, size), *sb = (oo_synth *)calloc(1, size);
    oo_voice_header *v = (oo_voice_header *)calloc(1, sizeof(oo_voice_header));
    oo_unit_record *units = (oo_unit_record *)calloc(TEST_UNITS, sizeof(oo_unit_record));
    oo_position *cur = (oo_position *)calloc(1, sizeof(oo_position));
    oo_contour contour;
    oo_pitch_info info;
    int32_t params[64];
    oo_pitch pa, pb;

    v->units = units;
    memset(&info, 0, sizeof info);

    for (r = 0; r < rounds * 20; ++r) {
        int32_t what = r % 5, ra = 0, rb = 0;
        if (r % 40 == 0) { /* units: lengths, their parameters, starts running on within segments */
            uint16_t at = 0;
            for (k = 0; k < TEST_UNITS; ++k) {
                int j;
                units[k].length = (uint16_t)rnd_range(16, 400);
                units[k].start = rnd() % 6 ? at : 0;
                for (j = 0; j < 15; ++j) units[k].params[j] = (int16_t)(rnd() % 4 ? rnd_range(-100, 4000) : rnd());
                at = (uint16_t)(units[k].start + units[k].length);
            }
        }
        v->sample_rate = (uint16_t)(rnd() % 8 ? 16000 : rnd_range(0, 48000));
        memset(cur, 0, sizeof *cur);
        cur->unit = rnd() % 10 ? rnd_range(64, TEST_UNITS - 128) : -1;
        cur->unit_count = rnd_range(0, 8);
        cur->kind = (uint16_t)rnd_range(0, 8);
        cur->join = (uint16_t)(rnd() & 1 ? rnd_range(0, 100) : rnd());
        random_contour(&contour);
        info.range = (int16_t)rnd_range(-500, 2400);
        for (k = 0; k < 64; ++k) params[k] = rnd_range(-50, 300);
        params[1] = rnd() % 8 ? rnd_range(40, 400) : rnd_range(-50, 2000);
        params[17] = rnd() % 8 ? rnd_range(0, 150) : rnd_range(-400, 400);

        /* the same synth fields in both */
        memset(sa, 0, size);
        sa->voice = v;
        sa->cursor = cur;
        sa->contour = &contour;
        sa->params = params;
        random_pitch(&sa->pitch, &pa, &info);
        sa->unit_state = rnd() % 10 ? rnd_range(0, 6) : rnd_range(-2, 9);
        sa->unit_index = rnd_range(0, 8);
        sa->unit_a = rnd_range(0, 7);
        sa->unit_b = rnd() & 1 ? sa->unit_a : rnd_range(0, 8);
        sa->weight_a = (uint16_t)rnd_range(0, 100);
        sa->weight_b = (uint16_t)(100 - sa->weight_a);
        sa->unit_last = rnd_range(0, 8);
        sa->unit_stop1 = rnd_range(-2, 8);
        sa->unit_stop2 = rnd_range(-2, 8);
        sa->seek_start = rnd_range(0, 200000);
        sa->seek_until = rnd_range(0, 400000);
        sa->seek_end = rnd_range(0, 400000);
        sa->seek_t0 = rnd_range(-100000, 1000000);
        sa->seek_rate = rnd() % 4 ? rnd_range(0, 40000) : wide();
        sa->time_a = wide();
        sa->time_b = rnd() % 4 ? rnd_range(0, 2000000) : wide();
        sa->f61B40 = rnd() % 8 ? rnd_range(1, 2000000) : 0;
        sa->f61AB0 = rnd_range(1, 5000);
        sa->f61AA8 = rnd() % 8 ? rnd_range(1, 5000) : 0;
        sa->f61AAC = rnd_range(0, 1003);
        sa->no_units = (uint8_t)(rnd() % 6 == 0);
        sa->state61B2C = rnd() % 8 ? 0 : 2;
        sa->pos = rnd_range(0, OO_SYNTH_POSITIONS - 2);
        for (k = -1; k <= 1; ++k) {
            if (sa->pos + k < 0) continue;
            sa->positions[sa->pos + k].ratio_den = (uint16_t)rnd_range(0, 2000);
            sa->positions[sa->pos + k].level = rnd_range(-2000, 30000);
            sa->positions[sa->pos + k].start = rnd() % 5 ? rnd_range(0, 2000000) : sa->time_b;
        }
        memcpy(sb, sa, size);

        checks++;
        switch (what) {
        case 0:
            ra = O_CHOOSE(sa, NULL);
            rb = oo_units_choose(sb);
            break;
        case 1:
            ra = O_PARAMS(sa, NULL);
            rb = oo_units_params(sb);
            break;
        case 2:
            ra = O_LEVEL(sa, NULL);
            rb = oo_units_level(sb);
            break;
        case 3: {
            int32_t t = rnd_range(-1000, 6000), tl = sa->f61AB0, f = sa->f61AA8;
            ra = O_PITCH(&pa, NULL, t, &contour, tl, f, params);
            pb = sa->pitch; /* the same starting state */
            rb = oo_pitch_at(&pb, t, &contour, tl, f, params);
            pa = sa->pitch;
            break;
        }
        default: {
            int32_t x = wide(), y = wide();
            if (rnd() % 3 == 0) x = rnd() & 1 ? (int32_t)0x80000000 : 0;
            ra = O_MULQ(x, y);
            rb = oo_mul_q14(x, y);
            break;
        }
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "prosody, round %d, what %d, state %d, count %d -> %d / %d", r,
                    what, sb->unit_state, cur->unit_count, ra, rb);
        if (ra != rb) fail("prosody result", ctx);
        if (memcmp(sa, sb, size)) fail("prosody state", ctx);
    }
    /* pitch_at, every call on its own state: compare the pitch objects too */
    for (r = 0; r < rounds * 4; ++r) {
        int32_t t = rnd_range(-1000, 6000), tl = rnd_range(1, 5000), f = rnd() % 8 ? rnd_range(1, 5000) : 0, ra, rb;
        random_contour(&contour);
        info.range = (int16_t)rnd_range(-500, 2400);
        params[1] = rnd() % 4 ? rnd_range(40, 400) : rnd_range(-50, 4000);
        params[17] = rnd() % 4 ? rnd_range(0, 150) : rnd_range(-2000, 2000);
        random_pitch(&pa, &pb, &info);
        ra = O_PITCH(&pa, NULL, t, &contour, tl, f, params);
        rb = oo_pitch_at(&pb, t, &contour, tl, f, params);
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "pitch, t %d -> %d / %d", t, ra, rb);
        if (ra != rb || memcmp(&pa, &pb, sizeof pa)) fail("pitch", ctx);
    }
    free(cur);
    free(units);
    free(v);
    free(sa);
    free(sb);
    printf("unit choice, parameters, pitch, level: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- mode 8: the formant voices' parameters ---- */

typedef uint32_t(__fastcall *formant_params_fn)(oo_synth *, void *);
typedef int32_t(__cdecl *ramp_fn)(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
#define O_FORMANT_PARAMS ((formant_params_fn)ORIG(0x2340EC70))
#define O_RAMP ((ramp_fn)ORIG(0x234219C0))

static void random_tracks(oo_tracks *t)
{
    int k;
    memset(t, 0, sizeof *t);
    t->prev = rnd() & 1 ? -1 : rnd_range(0, 1000);
    t->next = rnd() & 1 ? -1 : rnd_range(0, 1000);
    t->end = rnd() % 8 ? rnd_range(0, 3000000) : wide();
    for (k = 0; k < 13; ++k) {
        t->after[k] = rnd() % 10 ? rnd_range(0, 2) : rnd_range(-1, 5);
        t->state[k] = rnd() % 10 ? rnd_range(1, 3) : rnd_range(-1, 5);
    }
    for (k = 0; k < 15; ++k) {
        t->attack_ms[k] = (int16_t)rnd_range(0, 400);
        t->release_ms[k] = (int16_t)rnd_range(0, 400);
        t->start[k] = (int16_t)(rnd() % 8 ? rnd_range(0, 5000) : rnd());
        t->target[k] = (int16_t)(rnd() % 8 ? rnd_range(0, 5000) : rnd());
        t->final[k] = (int16_t)(rnd() % 8 ? rnd_range(0, 5000) : rnd());
        t->out[k] = (int16_t)rnd();
    }
}

static void test_formant(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, k;
    size_t size = sizeof(oo_synth);
    oo_synth *sa = (oo_synth *)calloc(1, size), *sb = (oo_synth *)calloc(1, size);
    oo_tracks ta, tb;
    oo_contour contour;
    oo_pitch_info info;
    int32_t params[64];

    memset(&info, 0, sizeof info);
    for (r = 0; r < rounds * 10; ++r) {
        uint32_t ra;
        uint8_t rb;
        random_tracks(&ta);
        tb = ta;
        random_contour(&contour);
        info.range = (int16_t)rnd_range(-500, 2400);
        for (k = 0; k < 64; ++k) params[k] = rnd_range(-50, 300);
        params[1] = rnd_range(40, 400);
        memset(sa, 0, size);
        random_pitch(&sa->pitch, &sb->pitch, &info);
        sa->contour = &contour;
        sa->params = params;
        sa->state61B2C = rnd() % 8 ? 0 : 2;
        sa->time_c = rnd() % 6 ? rnd_range(0, 3000000) : 0;
        sa->time_a = wide();
        sa->f61AB0 = rnd_range(1, 5000);
        sa->f61AA8 = rnd_range(0, 5000);
        sa->end_time = rnd_range(0, 3000000);
        sa->period_us = wide();
        memcpy(sb, sa, size);
        sa->tracks = &ta;
        sb->tracks = &tb;

        ra = O_FORMANT_PARAMS(sa, NULL);
        rb = oo_formant_params(sb);
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "formant params, round %d, time %d", r, sa->time_c);
        if ((uint8_t)ra != rb) fail("formant params result", ctx);
        if (memcmp((uint8_t *)sa + 4, (uint8_t *)sb + 4, size - 4) || memcmp(&ta, &tb, sizeof ta))
            fail("formant params state", ctx);
    }
    for (r = 0; r < rounds * 30; ++r) {
        int32_t v0 = wide(), v1 = rnd() % 8 ? wide() : v0, t0 = rnd_range(-1000, 100000);
        int32_t t1 = rnd() % 8 ? t0 + rnd_range(-10, 100000) : t0, t = rnd() % 8 ? rnd_range(t0 - 10, t1 + 10) : t1;
        int32_t curved = (int32_t)(rnd() & 1), late = (int32_t)(rnd() & 1), ra, rb;
        if (rnd() % 8 == 0) t = t0;
        ra = O_RAMP(v0, v1, t0, t, t1, curved, late);
        rb = oo_ramp(v0, v1, t0, t, t1, (uint8_t)curved, (uint8_t)late);
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "ramp %d %d %d %d %d %d %d", v0, v1, t0, t, t1, curved, late);
        if (ra != rb) fail("ramp", ctx);
    }
    free(sa);
    free(sb);
    printf("formant parameters: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the biquad class on doubles: every precision control ---- */

typedef void(__fastcall *bq_run_fn)(oo_biquad *, void *, const double *, void *, int32_t);
typedef void(__fastcall *bq_preset_fn)(oo_biquad *, void *, double);

static double rnd_double(double lo, double hi) { return lo + (hi - lo) * ((double)(rnd() & 0xFFFFFF) / 16777216.0); }

static void random_biquad(oo_biquad *a, oo_biquad *b)
{
    memset(a, 0, sizeof *a);
    a->gain = rnd() % 8 ? rnd_double(0, 2) : rnd_double(-1e6, 1e6);
    a->a1 = rnd_double(-2, 2);
    a->a2 = rnd_double(-1, 1);
    a->b1 = rnd_double(-2, 2);
    a->b2 = rnd() % 8 ? rnd_double(-1, 1) : -1.0 - a->b1; /* sometimes 1 + b2 + b1 = 0 */
    a->w1 = rnd_double(-30000, 30000);
    a->w2 = rnd_double(-30000, 30000);
    *b = *a;
}

static void test_biquad_doubles(int rounds)
{
    static const struct {
        const char *name;
        uint32_t va;
        void (*port)(oo_biquad *, const double *, double *, int32_t);
    } runs[] = {
        {"run_d", 0x2341AE50, oo_biquad_run_d},           {"run_d_noB2", 0x2341B000, oo_biquad_run_d_noB2},
        {"add_d", 0x2341AF80, oo_biquad_add_d},           {"add_d_noB2", 0x23408130, oo_biquad_add_d_noB2},
        {"run_first", 0x2341ADF0, oo_biquad_run_first},
    };
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static double in[3000], oa[3000], ob[3000];
    static int16_t sa16[3000], sb16[3000];
    long checks = 0, before = g_bad;
    char ctx[120];
    int r, i;

    for (r = 0; r < rounds * 20; ++r) {
        oo_biquad fa, fb;
        int which = r % 7, p = (int)(rnd() % 3);
        int32_t n = rnd() % 8 ? rnd_range(0, 400) : rnd_range(0, 3000);
        double scale = rnd() % 4 ? 30000.0 : 1e9;
        random_biquad(&fa, &fb);
        for (i = 0; i < 3000; ++i) {
            in[i] = rnd_double(-scale, scale);
            oa[i] = ob[i] = rnd_double(-30000, 30000);
            sa16[i] = sb16[i] = (int16_t)rnd();
        }
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        if (which < 5) {
            ((bq_run_fn)ORIG(runs[which].va))(&fa, NULL, in, oa, n);
            runs[which].port(&fb, in, ob, n);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "biquad %s, n %d, precision %d", runs[which].name, n,
                        (int)model_pcs[p]);
        } else if (which == 5) {
            ((bq_run_fn)ORIG(0x2341AEC0))(&fa, NULL, in, sa16, n);
            oo_biquad_run_d16(&fb, in, sb16, n);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "biquad run_d16, n %d, precision %d", n, (int)model_pcs[p]);
        } else {
            double x = rnd_double(-scale, scale);
            ((bq_preset_fn)ORIG(0x2340BB40))(&fa, NULL, x);
            oo_biquad_preset(&fb, x);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "biquad preset, precision %d", (int)model_pcs[p]);
        }
        checks++;
        /* the runs end with finit: 64-bit precision on both sides (the preset leaves it) */
        if ((_control87(0, 0) & _MCW_PC) != (unsigned int)(which < 6 ? _PC_64 : pcs[p]) ||
            x87_get_pc() != (which < 6 ? X87_PC64 : model_pcs[p]))
            fail("precision control afterwards", ctx);
        if (memcmp(oa, ob, sizeof oa) || memcmp(sa16, sb16, sizeof sa16)) fail("biquad output", ctx);
        if (memcmp(&fa, &fb, sizeof fa)) fail("biquad state", ctx);
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("biquad on doubles: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser (src/synth/fsynth.c) ---- */

typedef int32_t(__cdecl *int_int_fn)(int32_t);
typedef int32_t(__cdecl *argmin_fn)(const int16_t *, int32_t);
typedef void(__stdcall *level_correct_fn)(int16_t *, uint32_t);
typedef void(__fastcall *fs_set_params_fn)(oo_fsynth *, void *, const oo_source *, const int16_t *, uint32_t, uint32_t);
typedef void(__fastcall *fs_changes_fn)(oo_fsynth *, void *, uint32_t, uint32_t, uint8_t *);
typedef void(__fastcall *fs_ii_fn)(oo_fsynth *, void *, int32_t, int32_t);
typedef void(__fastcall *fs_fn)(oo_fsynth *, void *);
typedef void(__fastcall *fs_noise_fn)(oo_fsynth *, void *, double *, int32_t);
typedef void(__fastcall *fs_mix_fn)(oo_fsynth *, void *, int32_t, const double *, const double *);
typedef void(__fastcall *fs_level_fn)(oo_fsynth *, void *, int32_t, double *);
typedef int(__cdecl *crt_rand_fn)(void);
typedef void(__cdecl *crt_srand_fn)(unsigned int);

static oo_fsynth g_fa, g_fb;
static oo_fsettings g_fset;
static oo_source g_fsrc;
static int16_t g_fpulse[400];

/* the divisors of oo_freq_warp / oo_freq_unwarp are not 0 */
static int warp_ok(int32_t f) { return f != -1960; }
static int unwarp_ok(int32_t f)
{
    if (f < 200) f = (f - 30) * 100 / 85;
    if (f > 2010) f = (f + 442) * 100 / 122;
    return f != 2628;
}

static int16_t rnd_param(int k)
{
    if (rnd() % 16 == 0) return (int16_t)rnd_range(-200, 9000);
    if (k <= 3) return (int16_t)rnd_range(150, 5000);
    if (k <= 12) return (int16_t)rnd_range(-3, 66);
    if (k == 13) return (int16_t)rnd_range(20, 700);
    return (int16_t)rnd_range(0, 20);
}

/* the parts of the object the functions under test read, at random */
static void random_fsynth(oo_fsynth *s)
{
    int32_t k, j, total = 0;
    s->exact = 1; /* the original's synthesis: OpenOrpheus's own field, past the original's object */
    s->settings = &g_fset;
    s->mode = rnd_range(0, 2);
    s->chunk_count = rnd() % 8 ? rnd_range(0, 40) : rnd_range(0, OO_FS_CHUNKS);
    for (j = 0; j < OO_FS_CHUNKS; ++j) {
        s->chunk_len[j] = rnd() % 8 ? 10 : rnd_range(0, 10);
        if (j < s->chunk_count) total += s->chunk_len[j];
        s->chunk_vals[0][j] = rnd() % 4 ? rnd_range(0, 16) : rnd_range(-40000, 40000);
    }
    s->n = total;
    for (k = 0; k < 15; ++k) {
        s->params[k] = rnd_param(k);
        s->prev_params[k] = rnd() % 4 ? s->params[k] + (int16_t)rnd_range(-6, 6) : rnd_param(k);
        s->threshold[k] = (int16_t)rnd_range(0, 8);
        s->changed[k] = (int16_t)(rnd() % 2);
    }
    for (k = 0; k < 64; ++k) s->amp[k] = rnd() % 16 ? rnd_range(0, 33000) : (int32_t)rnd();
    for (k = 0; k < 32; ++k) s->mix[k] = rnd() % 16 ? rnd_range(0, 0x4000) : (int32_t)rnd();
    for (k = 0; k < 46; ++k) {
        oo_biquad *f = &s->bq[k];
        f->gain = rnd_double(0, 2);
        f->a1 = rnd_double(-2, 2);
        f->a2 = rnd_double(-1, 1);
        f->b1 = rnd_double(-2, 2);
        f->b2 = rnd() % 8 ? rnd_double(-1, 1) : -1.0 - f->b1;
        f->w1 = rnd_double(-30000, 30000);
        f->w2 = rnd_double(-30000, 30000);
    }
    s->high_count = rnd_range(0, 7);
    s->burst = (uint8_t)(rnd() % 3 == 0);
    s->burst_len = rnd_range(0, 300);
    s->burst_pos = s->burst_len ? rnd_range(0, s->burst_len - 1) : 0;
    s->burst_value = (int32_t)rnd();
    s->unvoiced = (uint8_t)(rnd() % 2);
}

static void test_fsynth(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static double da[OO_FS_MAX], db[OO_FS_MAX];
    crt_rand_fn orig_rand = (crt_rand_fn)ORIG(0x2342BE77);
    crt_srand_fn orig_srand = (crt_srand_fn)ORIG(0x2342BE6A);
    long checks = 0, before = g_bad;
    char ctx[160];
    int32_t r, i, k;

    for (k = 0; k < 47; ++k) g_fset.w[k] = rnd_range(-100, 4000);
    for (k = 0; k < 400; ++k) g_fpulse[k] = (int16_t)rnd();
    for (k = 0; k < OO_FS_NOISE; ++k) g_fa.noise_table[k] = rnd_double(-20000, 20000);
    memcpy(g_fb.noise_table, g_fa.noise_table, sizeof g_fa.noise_table);

    /* the integer helpers, on their own */
    for (r = 0; r < rounds * 50; ++r) {
        int32_t f = rnd() % 4 ? rnd_range(-3000, 12000) : (int32_t)(int16_t)rnd();
        int16_t x[8];
        int32_t n = rnd_range(-2, 8);
        if (warp_ok(f) && ((int_int_fn)ORIG(0x23422310))(f) != oo_freq_warp(f)) fail("freq_warp", "");
        if (unwarp_ok(f) && ((int_int_fn)ORIG(0x23422370))(f) != oo_freq_unwarp(f)) fail("freq_unwarp", "");
        for (k = 0; k < 8; ++k) x[k] = (int16_t)(rnd() % 4 ? rnd_range(-50, 50) : (int32_t)rnd());
        if (((argmin_fn)ORIG(0x23421E30))(x, n) != oo_argmin_abs(x, n)) fail("argmin_abs", "");
        checks += 3;
    }

    for (r = 0; r < rounds * 6; ++r) {
        int which = r % 9, p = (int)(rnd() % 3);
        random_fsynth(&g_fa);
        memcpy(&g_fb, &g_fa, sizeof g_fa);
        for (i = 0; i < OO_FS_MAX; ++i) da[i] = db[i] = rnd_double(-30000, 30000);
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        switch (which) {
        case 0: { /* level correction */
            int16_t pa[15], pb[15];
            uint32_t warped = rnd() % 2;
            for (k = 0; k < 15; ++k) pa[k] = pb[k] = rnd_param(k);
            if (rnd() % 4 == 0) pa[12] = pb[12] = (int16_t)rnd_range(0, 20);
            if (!warped && (!unwarp_ok(pa[0]) || !unwarp_ok(pa[1]))) continue;
            ((level_correct_fn)ORIG(0x2341E540))(pa, warped);
            oo_level_correct(pb, (uint8_t)warped);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "level_correct, precision %d", (int)model_pcs[p]);
            if (memcmp(pa, pb, sizeof pa)) fail("level_correct", ctx);
            break;
        }
        case 1: { /* parameters and source */
            int16_t pr[15];
            uint32_t warp = rnd() % 4 ? 1 : 0;
            uint32_t flags = rnd() % 3 ? 0 : rnd_range(1, 255), high = rnd() & ~0xFFu;
            const oo_source *src = rnd() % 3 ? &g_fsrc : NULL;
            for (k = 0; k < 15; ++k) pr[k] = rnd_param(k);
            g_fsrc.len = (int16_t)rnd_range(6, 300);
            g_fsrc.w1 = (int16_t)rnd();
            g_fsrc.w2 = (int16_t)rnd();
            g_fsrc.end = (int16_t)rnd_range(-3, 300);
            g_fsrc.pulse = g_fpulse;
            if (flags && !warp && (!unwarp_ok(pr[0]) || !unwarp_ok(pr[1]))) continue;
            if (warp && (!warp_ok(pr[0]) || !warp_ok(pr[1]) || !warp_ok(pr[2]) || !warp_ok(pr[3]))) continue;
            ((fs_set_params_fn)ORIG(0x2341B230))(&g_fa, NULL, src, pr, warp | (rnd() & ~0xFFu), flags | high);
            oo_fs_set_params(&g_fb, src, pr, (uint8_t)warp, (uint8_t)flags);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_set_params, warp %u, flags %u, precision %d", warp, flags,
                        (int)model_pcs[p]);
            break;
        }
        case 2: { /* changes */
            uint8_t ca = 7, cb = 7;
            uint32_t all = rnd() % 4 ? 0 : 1;
            uint32_t all_pitch = rnd() % 4 ? 0 : rnd_range(1, 3);
            g_fset.w[45] = rnd() % 2 ? rnd_range(1, 4000) : rnd_range(-4000, -1);
            if (rnd() % 3 == 0) { /* unvoiced, levels rising from almost nothing */
                g_fa.params[12] = g_fb.params[12] = (int16_t)rnd_range(-1, 2);
                for (k = 4; k <= 7; ++k) {
                    g_fa.prev_params[k] = g_fb.prev_params[k] = (int16_t)rnd_range(-2, 7);
                    g_fa.params[k] = g_fb.params[k] = (int16_t)(g_fa.prev_params[k] + rnd_range(-2, 20));
                }
            }
            ((fs_changes_fn)ORIG(0x2341B410))(&g_fa, NULL, all | (rnd() & ~0xFFu), all_pitch | (rnd() & ~0xFFu), &ca);
            oo_fs_changes(&g_fb, (uint8_t)all, (uint8_t)all_pitch, &cb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_changes, mode %d", g_fa.mode);
            if (ca != cb) fail("fs_changes flag", ctx);
            break;
        }
        case 3: /* smoothing */
            ((fs_fn)ORIG(0x2341D400))(&g_fa, NULL);
            oo_fs_smooth(&g_fb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_smooth, chunks %d, precision %d", g_fa.chunk_count,
                        (int)model_pcs[p]);
            break;
        case 4: { /* one track */
            int32_t kk = rnd_range(0, 13), scale = rnd() % 4 ? rnd_range(1, 16) : (int32_t)rnd();
            if (scale == 0) scale = 1;
            ((fs_ii_fn)ORIG(0x2341B880))(&g_fa, NULL, kk, scale);
            oo_fs_smooth_one(&g_fb, kk, scale);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_smooth_one %d, scale %d, precision %d", kk, scale,
                        (int)model_pcs[p]);
            break;
        }
        case 5:
            ((fs_fn)ORIG(0x2341C8B0))(&g_fa, NULL);
            oo_fs_clear_filters(&g_fb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_clear_filters, high %d", g_fa.high_count);
            break;
        case 6: { /* noise: the same rand() seed on both sides */
            uint32_t seed = rnd();
            int32_t n = rnd() % 4 ? rnd_range(0, 400) : rnd_range(0, OO_FS_MAX);
            orig_srand(seed);
            ((fs_noise_fn)ORIG(0x2341B9F0))(&g_fa, NULL, da, n);
            oo_crt_srand(seed);
            oo_fs_noise(&g_fb, db, n);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_noise, n %d, burst %d", n, g_fa.burst);
            if (orig_rand() != oo_crt_rand()) fail("rand() calls", ctx);
            break;
        }
        case 7: { /* band mix */
            int32_t b = rnd_range(0, 7);
            g_fset.w[5] = rnd() % 4 ? rnd_range(0, 0x8000) : (int32_t)(rnd() ^ (rnd() << 16));
            for (i = 0; i < OO_FS_MAX; ++i) g_fa.voice[i] = g_fb.voice[i] = rnd_double(-30000, 30000);
            ((fs_mix_fn)ORIG(0x2341BA90))(&g_fa, NULL, b, g_fa.voice, da);
            oo_fs_band_mix(&g_fb, b, g_fb.voice, db);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_band_mix %d, chunks %d, precision %d", b, g_fa.chunk_count,
                        (int)model_pcs[p]);
            break;
        }
        default: { /* band level */
            int32_t b = rnd_range(0, 7);
            for (i = 0; i < g_fa.chunk_count; ++i) g_fa.track[4 + b][i] = g_fb.track[4 + b][i] = rnd_double(0, 40000);
            ((fs_level_fn)ORIG(0x2341BC60))(&g_fa, NULL, b, da);
            oo_fs_band_level(&g_fb, b, db);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_band_level %d, chunks %d, precision %d", b, g_fa.chunk_count,
                        (int)model_pcs[p]);
            break;
        }
        }
        checks++;
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (memcmp(da, db, sizeof da)) fail("output", ctx);
        if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("object", ctx);
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant synthesiser: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser's band networks ---- */

static void test_fsynth_bands(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    long checks = 0, before = g_bad;
    char ctx[160];
    int32_t r, j, k, b;

    /* the original's resonator tables, for 22050 Hz */
    if (!oo_global_res_tables()->cos) ((void(__cdecl *)(int32_t))ORIG(0x2340B660))(22050);
    for (r = 0; r < rounds; ++r) {
        int p = (int)(rnd() % 3), cascade = r % 2;
        random_fsynth(&g_fa);
        g_fa.n = 0;
        for (j = 0; j < g_fa.chunk_count; ++j) g_fa.n += g_fa.chunk_len[j];
        for (k = 0; k < 25 * 49; ++k) (&g_fa.bw_table[0][0])[k] = rnd() % 8 ? rnd_range(0, 900) : rnd_range(-200, 2000);
        for (b = 2; b < 10; ++b)
            for (j = 0; j < OO_FS_CHUNKS; ++j) g_fa.chunk_vals[b][j] = rnd_range(0, 48);
        for (k = 0; k < 4; ++k)
            for (j = 0; j < OO_FS_CHUNKS; ++j) g_fa.track[k][j] = rnd() % 16 ? rnd_double(0, 2600) : rnd_double(-500, 9000);
        for (j = 0; j < OO_FS_CHUNKS; ++j) {
            g_fa.track_extra[j] = 1900.0;
            g_fa.track[13][j] = rnd_double(30, 700);
            g_fa.track[4 + rnd_range(0, 7)][j] = rnd_double(0, 30000);
        }
        for (k = 0; k < OO_FS_BANDS; ++k)
            for (j = 0; j < g_fa.n; ++j) g_fa.band[k][j] = rnd_double(-30000, 30000);
        for (j = 0; j < g_fa.n; ++j) {
            g_fa.noise[j] = rnd_double(-30000, 30000);
            g_fa.work[j] = rnd_double(-30000, 30000);
            g_fa.out[j] = rnd_double(-30000, 30000);
        }
        for (k = 0; k < 46; ++k)
            if (rnd() % 8 == 0) { /* 1 + b2 + b1 = 0: no gain */
                g_fa.bq[k].b1 = 0.5;
                g_fa.bq[k].b2 = -1.5;
            }
        for (k = 0; k < 47; ++k) g_fset.w[k] = rnd_range(-100, 4000);
        /* the cascade mixes bands again, and their mix indexes the bandwidth
         * rules: keep it in range as the engine's settings do (0-48) */
        g_fset.w[5] = rnd_range(0, 32);
        for (k = 0; k < 32; ++k) g_fa.mix[k] = rnd_range(0, 0x4000);
        for (j = 0; j < OO_FS_CHUNKS; ++j) g_fa.chunk_vals[0][j] = rnd_range(0, 16);
        g_fa.f6AA08 = rnd_double(0, 2);
        g_fa.amp[2] = rnd() % 4 ? rnd_range(-5, 40) : rnd_range(0, 33000); /* most bands heard */
        g_fa.voicing = rnd_range(0, 100);
        g_fa.high_count = rnd_range(0, 4);
        memcpy(&g_fb, &g_fa, sizeof g_fa);
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        if (cascade) {
            ((fs_fn)ORIG(0x2341BCC0))(&g_fa, NULL);
            oo_fs_cascade(&g_fb);
        } else {
            ((fs_fn)ORIG(0x2341C2C0))(&g_fa, NULL);
            oo_fs_parallel(&g_fb);
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_%s, chunks %d, high %d, precision %d",
                    cascade ? "cascade" : "parallel", g_fa.chunk_count, g_fa.high_count, (int)model_pcs[p]);
        checks++;
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("object", ctx);
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant bands: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser, block by block ---- */

typedef int32_t(__fastcall *fs_block_fn)(oo_fsynth *, void *, const int16_t *, const oo_source *, uint8_t *, uint8_t *,
                                         uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, int16_t *);
typedef void *(__fastcall *fs_new_fn)(oo_fsynth *, void *, int32_t);
typedef void(__fastcall *fs_reset_fn)(oo_fsynth *, void *, uint32_t);
typedef int32_t(__cdecl *overlap_shift_fn)(int16_t *, int16_t *, int32_t, int32_t, int32_t);

static void test_fsynth_block(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static oo_fsynth fresh[2];
    static int16_t ba[8192], bb[8192], sa[1400], sb[1400];
    crt_srand_fn orig_srand = (crt_srand_fn)ORIG(0x2342BE6A);
    long checks = 0, blocks = 0, before = g_bad;
    char ctx[200];
    int32_t r, i, k;

    /* the overlap helper on its own */
    for (r = 0; r < rounds * 20; ++r) {
        int32_t n = rnd_range(0, 3000), prev = rnd() % 8 ? rnd_range(0, 1379) : rnd_range(-5, 1379);
        int32_t keep = rnd() % 8 ? rnd_range(0, 1379) : rnd_range(-5, 1379), ra, rb;
        for (i = 0; i < 8192; ++i) ba[i] = bb[i] = (int16_t)rnd();
        for (i = 0; i < 1400; ++i) sa[i] = sb[i] = (int16_t)rnd();
        if (prev > n + prev || keep > n + prev) continue;
        ra = ((overlap_shift_fn)ORIG(0x234179F0))(ba + 8, sa, n, prev, keep);
        rb = oo_overlap_shift(bb + 8, sb, n, prev, keep);
        checks++;
        if (ra != rb || memcmp(ba, bb, sizeof ba) || memcmp(sa, sb, sizeof sa)) fail("overlap_shift", "");
    }

    /* objects built and reset by the original's own code, for each kind
     * of network */
    for (k = 0; k < 2; ++k) {
        ((fs_new_fn)ORIG(0x2341DFE0))(&fresh[k], NULL, 22050);
        ((fs_reset_fn)ORIG(0x2341E400))(&fresh[k], NULL, (uint32_t)k);
        fresh[k].exact = 1; /* past the original's object, which its constructor does not touch */
    }
    for (r = 0; r < rounds / 2 + 1; ++r) {
        const int cascade = r % 2;
        uint8_t first_a = 1, first_b = 1;
        int32_t blk, count = rnd_range(1, 30);
        memcpy(&g_fa, &fresh[cascade], sizeof g_fa);
        memcpy(&g_fb, &fresh[cascade], sizeof g_fb);
        for (blk = 0; blk < count; ++blk) {
            int16_t params[15];
            const oo_source *src = NULL;
            uint8_t last_a = (uint8_t)(blk == count - 1 && rnd() % 2), last_b = last_a;
            uint32_t join = rnd() % 3 ? 1 : 0, all = rnd() % 8 == 0, all_pitch = rnd() % 8 == 0;
            uint32_t flags = rnd() % 8 == 0 ? rnd_range(1, 255) : 0, seed = rnd();
            int p = (int)(rnd() % 3);
            int32_t na, nb;
            params[0] = (int16_t)rnd_range(200, 900);
            params[1] = (int16_t)rnd_range(800, 2600);
            params[2] = (int16_t)rnd_range(1800, 3400);
            params[3] = (int16_t)rnd_range(2800, 4600);
            for (k = 4; k <= 11; ++k) params[k] = (int16_t)(rnd() % 6 ? rnd_range(20, 63) : rnd_range(0, 10));
            params[12] = (int16_t)(rnd() % 4 ? rnd_range(0, 63) : rnd_range(0, 2));
            params[13] = (int16_t)rnd_range(60, 400);
            params[14] = (int16_t)rnd_range(0, 3);
            if (blk && rnd() % 3) params[13] = (int16_t)(g_fb.prev_params[13] + rnd_range(-3, 3));
            if (flags && !unwarp_ok(params[1])) flags = 0;
            if (rnd() % 3 == 0) {
                g_fsrc.len = (int16_t)rnd_range(40, 300);
                g_fsrc.w1 = (int16_t)rnd_range(0, 20000);
                g_fsrc.w2 = 100;
                g_fsrc.end = (int16_t)rnd_range(0, g_fsrc.len);
                g_fsrc.pulse = g_fpulse;
                src = &g_fsrc;
            }
            for (i = 0; i < 8192; ++i) ba[i] = bb[i] = (int16_t)rnd();
            _control87(pcs[p], _MCW_PC);
            x87_set_pc(model_pcs[p]);
            orig_srand(seed);
            na = ((fs_block_fn)ORIG(0x2341D940))(&g_fa, NULL, params, src, &first_a, &last_a, (uint32_t)cascade, join,
                                                 all, all_pitch, flags, ba);
            oo_crt_srand(seed);
            nb = oo_fs_block(&g_fb, params, src, &first_b, &last_b, (uint8_t)cascade, (uint8_t)join, (uint8_t)all,
                             (uint8_t)all_pitch, (uint8_t)flags, bb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_block %d of %d, %s, join %u, mode %d, precision %d", blk,
                        count, cascade ? "cascade" : "parallel", join, g_fa.mode, (int)model_pcs[p]);
            blocks++;
            if (na != nb || first_a != first_b || last_a != last_b) fail("fs_block result", ctx);
            if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                                 : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                          : X87_PC64))
                fail("precision control afterwards", ctx);
            if (memcmp(ba, bb, sizeof ba)) fail("fs_block samples", ctx);
            if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("fs_block object", ctx);
        }
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant blocks: %ld overlap calls and %ld blocks compared, %ld mismatches\n", checks, blocks,
           g_bad - before);
}

/* ---- the biquad's design and response, at every precision ---- */

typedef void(__fastcall *bq_design_fn)(oo_biquad *, void *, int, int, int, int, int, int, int);
typedef void(__fastcall *bq_norm_fn)(oo_biquad *, void *, int);

/* The original's response, the 80-bit value it leaves in ST(0). */
static void orig_response_bits(const oo_biquad *f, int freq, uint8_t result[10])
{
    void *fn = ORIG(0x2340B980);
    __asm {
        mov ecx, f
        push freq
        call fn
        mov eax, result
        fstp tbyte ptr [eax]
    }
}

/* The original's __CIsqrt on an 80-bit value, its 80-bit result. */
static void orig_sqrt_bits(const uint8_t arg[10], uint8_t result[10])
{
    void *fn = ORIG(0x2342BDB0);
    __asm {
        mov eax, arg
        fld tbyte ptr [eax]
        call fn
        mov eax, result
        fstp tbyte ptr [eax]
    }
}

/* The runtime's exp, cos and sqrt at every precision control: the
 * original's SSE2 exp and cos ignore it, its sqrt rounds to double unless
 * the control word is the default. */
static void test_crt_precision(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    double(__cdecl * o_exp)(double) = (double(__cdecl *)(double))ORIG(0x2342BBF0);
    double(__cdecl * o_cos)(double) = (double(__cdecl *)(double))ORIG(0x2342BC80);
    long checks = 0, before = g_bad;
    char ctx[80];
    int32_t i;

    for (i = 0; i < rounds * 300; ++i) {
        const int p = (int)(rnd() % 3);
        const double x = rnd() % 4 ? rnd_double(-3, 3) : rnd_double(-700, 700);
        double ye, yc, ze, zc;
        uint8_t in[10], o[10], m[10];
        x87_t v;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        ye = o_exp(x);
        yc = o_cos(x);
        ze = oo_crt_exp(x);
        zc = oo_crt_cos(x);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "x %.17g, precision %d", x, (int)model_pcs[p]);
        if (memcmp(&ye, &ze, 8)) fail("exp", ctx);
        if (memcmp(&yc, &zc, 8)) fail("cos", ctx);
        {
            double(__cdecl * o_pow)(double, double) = (double(__cdecl *)(double, double))ORIG(0x2342BEE0);
            double px = rnd() % 2 ? 10.0 : rnd_double(-3, 3), py, yp, zp;
            py = px == 10.0 ? (double)rnd_range(-5700, 600) / 2000.0 : 2.0;
            yp = o_pow(px, py);
            zp = oo_crt_pow(px, py);
            if (memcmp(&yp, &zp, 8)) fail("pow", ctx);
            checks++;
        }
        /* sqrt of a value with 64 significant bits */
        v = x87_div(x87_from_f64(rnd_double(0.001, 1000)), x87_from_f64(rnd_double(1, 3)));
        x87_to_bits(v, in);
        orig_sqrt_bits(in, o);
        x87_to_bits(oo_crt_sqrt(v), m);
        if (memcmp(o, m, 10)) fail("sqrt", ctx);
        checks += 3;
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("runtime at every precision: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

static void test_biquad_design(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    long checks = 0, before = g_bad;
    char ctx[200];
    int32_t r;

    for (r = 0; r < rounds * 20; ++r) {
        oo_biquad fa, fb;
        const int p = (int)(rnd() % 3), which = r % 3;
        const int rate = rnd() % 4 ? rnd_range(8000, 48000) : 40000;
        const int po = rnd_range(0, 2), pf = rnd_range(0, rate), pbw = rnd_range(-2000, 1000);
        const int zo = rnd_range(0, 2), zf = rnd_range(0, rate), zbw = rnd_range(-2000, 1000);
        const int freq = rnd_range(0, rate / 2);
        memset(&fa, 0, sizeof fa);
        fa.w1 = rnd_double(-1, 1);
        fb = fa;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        ((bq_design_fn)ORIG(0x2340B820))(&fa, NULL, po, pf, pbw, zo, zf, zbw, rate);
        oo_biquad_design(&fb, po, pf, pbw, zo, zf, zbw, rate);
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "design (%d %d %d %d %d %d %d), precision %d", po, pf, pbw, zo, zf,
                    zbw, rate, (int)model_pcs[p]);
        checks++;
        if (memcmp(&fa, &fb, sizeof fa)) fail("biquad design", ctx);
        if (which == 1) {
            uint8_t ba[10], bb[10];
            orig_response_bits(&fa, freq, ba);
            x87_to_bits(oo_biquad_response(&fb, freq), bb);
            checks++;
            if (memcmp(ba, bb, 10)) fail("biquad response", ctx);
        } else if (which == 2) {
            ((bq_norm_fn)ORIG(0x2340BA90))(&fa, NULL, freq);
            oo_biquad_normalize(&fb, freq);
            checks++;
            if (memcmp(&fa, &fb, sizeof fa)) fail("biquad normalize", ctx);
        }
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("biquad design: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser's reset and filter design ---- */

typedef void(__fastcall *bq_gain_at_fn)(oo_biquad *, void *, double, int);

static void test_fsynth_reset(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static oo_fsynth fresh;
    oo_fsettings *set;
    long checks = 0, before = g_bad;
    char ctx[160];
    int32_t r, k;

    /* the biquad helpers on their own */
    for (r = 0; r < rounds * 10; ++r) {
        oo_biquad fa, fb;
        int p = (int)(rnd() % 3), which = r % 2;
        random_biquad(&fa, &fb);
        fa.rate = fb.rate = rnd() % 4 ? 22050 : rnd_range(8000, 48000);
        if (rnd() % 8 == 0) fa.a2 = fb.a2 = 1.0 - fa.a1; /* 1 - a1 - a2 = 0 */
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        if (which) {
            double target = rnd() % 4 ? rnd_double(-4, 4) : 1.0;
            int freq = rnd() % 8 ? rnd_range(0, 11025) : 0;
            if (rnd() % 6 == 0) { /* a zero at DC: no response at 0 Hz */
                fa.b1 = fb.b1 = 0.0;
                fa.b2 = fb.b2 = -1.0;
                freq = 0;
            }
            ((bq_gain_at_fn)ORIG(0x2340BA50))(&fa, NULL, target, freq);
            oo_biquad_set_gain_at(&fb, target, freq);
        } else {
            ((fs_fn)ORIG(0x2340BAD0))((oo_fsynth *)&fa, NULL);
            oo_biquad_unity_dc(&fb);
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "biquad %s, precision %d", which ? "set_gain_at" : "unity_dc",
                    (int)model_pcs[p]);
        checks++;
        if (memcmp(&fa, &fb, sizeof fa)) fail("biquad", ctx);
    }

    ((fs_new_fn)ORIG(0x2341DFE0))(&fresh, NULL, 22050);
    fresh.exact = 1; /* past the original's object */
    set = fresh.settings;
    for (r = 0; r < rounds; ++r) {
        static const int32_t rates[] = {8000, 11025, 16000, 22050, 32000, 44100, 48000};
        const uint32_t cascade = rnd() % 2 ? 1 + (rnd() & 0xFE) : (rnd() & 0xFFFFFF00u);
        const int full = r % 2, p = (int)(rnd() % 3);
        memcpy(&g_fa, &fresh, sizeof g_fa);
        set->w[0] = rnd() % 4 ? rates[rnd() % 7] : rnd_range(8000, 50000);
        set->w[1] = rnd() % 4 ? set->w[0] / 10 : rnd_range(500, 6000);
        for (k = 15; k <= 19; ++k) set->w[k] = rnd() % 8 ? rnd_range(40, 600) : rnd_range(-200, 2000);
        g_fa.high_count = rnd_range(0, 4);
        for (k = 0; k < 4; ++k) {
            g_fa.high_f[k] = rnd_range(3000, set->w[0] / 2);
            g_fa.high_bw[k] = rnd_range(50, 500);
            g_fa.high_bw2[k] = rnd_range(50, 700);
            g_fa.high_lo[k] = g_fa.high_f[k] - 2 * g_fa.high_bw[k];
            g_fa.high_hi[k] = g_fa.high_f[k] + 2 * g_fa.high_bw[k];
        }
        g_fa.f6A9C0 = rnd() % 4 ? 50 : rnd_range(1, 200);
        g_fa.n = rnd_range(0, OO_FS_MAX);
        memcpy(&g_fb, &g_fa, sizeof g_fa);
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        if (full) {
            ((fs_reset_fn)ORIG(0x2341E400))(&g_fa, NULL, cascade);
            oo_fs_reset(&g_fb, (uint8_t)cascade);
        } else {
            ((fs_reset_fn)ORIG(0x2341E3A0))(&g_fa, NULL, cascade);
            oo_fs_design(&g_fb, (uint8_t)cascade);
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_%s, rate %d, cascade %u, high %d, precision %d",
                    full ? "reset" : "design", set->w[0], cascade & 0xFF, g_fa.high_count, (int)model_pcs[p]);
        checks++;
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("object", ctx);
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant reset: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser's constructor ---- */

static int same_tables(const oo_res_tables *a, const oo_res_tables *b)
{
    if (a->cos_count != b->cos_count || a->bw_count != b->bw_count || a->refs != b->refs) return 0;
    if (memcmp(a->cos, b->cos, (size_t)a->cos_count * 8)) return 0;
    if (memcmp(a->r, b->r, (size_t)a->bw_count * 8) || memcmp(a->a2, b->a2, (size_t)a->bw_count * 8)) return 0;
    return 1;
}

static void test_fsynth_construct(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static const int32_t rates[] = {8000, 11025, 16000, 22050, 32000, 44100, 48000, 6000};
    oo_res_tables *t = oo_global_res_tables(), saved = *t, built;
    long checks = 0, skipped = 0, before = g_bad;
    char ctx[120];
    int32_t r, i;

    for (r = 0; r < rounds / 10 + 8; ++r) {
        const int p = (int)(rnd() % 3);
        const int32_t rate = r < 8 ? rates[r] : rnd() % 2 ? rates[rnd() % 8] : rnd_range(4000, 50000);
        oo_fsettings *sa, *sb;
        int64_t t0, t1;
        for (i = 0; i < (int32_t)(sizeof g_fa / 4); ++i) ((uint32_t *)&g_fa)[i] = rnd(); /* what the heap gave */
        memcpy(&g_fb, &g_fa, sizeof g_fa);
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        t0 = oo_plat_time();
        t->refs = 0; /* build the tables this time */
        ((fs_new_fn)ORIG(0x2341DFE0))(&g_fa, NULL, rate);
        built = *t;
        t->refs = 0;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        oo_fs_construct(&g_fb, rate);
        t1 = oo_plat_time();
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_construct, rate %d, precision %d", rate, (int)model_pcs[p]);
        if (t0 != t1) { /* the clock moved on between the two: different seeds */
            skipped++;
            *t = saved;
            continue;
        }
        checks++;
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (!same_tables(&built, t)) fail("resonator tables", ctx);
        sa = g_fa.settings;
        sb = g_fb.settings;
        if (!sa || !sb || memcmp(sa, sb, sizeof *sa)) fail("settings", ctx);
        g_fb.settings = sa;
        /* exact, and the rest from there on, is OpenOrpheus's own, past the original's object: here the original
         * synthesis */
        if (g_fb.exact != 1) fail("exact", ctx);
        if (memcmp(&g_fa, &g_fb, offsetof(oo_fsynth, exact))) fail("object", ctx);
        *t = saved;
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant constructor: %ld objects compared (%ld skipped: the clock moved), %ld mismatches\n", checks,
           skipped, g_bad - before);
}

/* ---- the formant synthesiser's glottal source ---- */

typedef void(__fastcall *fs_pulse_reset_fn)(oo_fsynth *, void *, double, double);
typedef uint32_t(__fastcall *fs_pulse_fn)(oo_fsynth *, void *, double *, int32_t, double, double, int32_t *);
typedef int32_t(__fastcall *fs_chunks_fn)(oo_fsynth *, void *, double *, int32_t *, int32_t);

static const int16_t g_fshape[18] = {1, 2, 3, 4, 5, 7, 9, 11, 12, 14, 15, 16, 14, 13, 10, 7, 3, 0};

/* a stable one-pole smoothing filter, so that the pitch stays positive */
static void smoothing_filter(oo_biquad *f, double start)
{
    double a = rnd_double(0, 0.95);
    memset(f, 0, sizeof *f);
    f->gain = 1.0 - a;
    f->a1 = a;
    f->w1 = f->w2 = start;
}

static void random_source(oo_fsynth *s)
{
    int32_t k;
    random_fsynth(s);
    g_fset.w[0] = rnd() % 4 ? 22050 : rnd_range(8000, 44100);
    s->pulse = g_fpulse;
    s->shape = g_fshape;
    s->pulse_len = rnd() % 8 ? rnd_range(20, 300) : rnd_range(1, 20);
    s->pulse_end = rnd_range(1, s->pulse_len);
    s->pulse_pos = rnd() % 4 ? rnd_range(0, s->pulse_len) : s->pulse_len + rnd_range(0, 5);
    s->phase = rnd_double(0, 4.4 * g_fset.w[0]);
    s->pulse_acc = rnd_double(0, 2000);
    s->pulse_acc_prev = s->pulse_acc - rnd_double(0, 1400);
    s->carry = rnd_double(-30000, 30000);
    s->decim_phase = rnd() % 8 ? rnd_range(0, 3) : rnd_range(-8, 40);
    s->f6A9C4 = rnd() % 4 ? 50 : rnd_range(20, 100);
    s->chunk_count = rnd_range(0, 100);
    s->params[13] = (int16_t)rnd_range(50, 700);
    smoothing_filter(&s->bq[45], s->params[13] * 16.0 * rnd_double(0.8, 1.2));
    for (k = 1; k <= 3; ++k) smoothing_filter(&s->bq[k], rnd_double(-1000, 1000));
    for (k = 0; k < OO_FS_CHUNKS; ++k) s->track[13][k] = rnd_double(50, 700);
}

static void test_fsynth_source(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static double pa[2 * 11026], pb[2 * 11026];
    static int32_t va[600], vb[600];
    long checks = 0, before = g_bad;
    char ctx[160];
    int32_t r, i;

    for (r = 0; r < rounds * 3; ++r) {
        int which = r % 4, p = (int)(rnd() % 3);
        int32_t ra = 0, rb = 0;
        random_source(&g_fa);
        memcpy(&g_fb, &g_fa, sizeof g_fa);
        for (i = 0; i < 2 * 11026; ++i) pa[i] = pb[i] = rnd_double(-30000, 30000);
        for (i = 0; i < 600; ++i) va[i] = vb[i] = (int32_t)rnd();
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        switch (which) {
        case 0: {
            double num = rnd() % 4 ? 100.0 : rnd_double(-200, 200), den = rnd() % 4 ? 200.0 : rnd_double(-400, 400);
            if (rnd() % 16 == 0) g_fa.pulse_len = g_fb.pulse_len = 0;
            ((fs_pulse_reset_fn)ORIG(0x2341B950))(&g_fa, NULL, num, den);
            oo_fs_pulse_reset(&g_fb, num, den);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_pulse_reset, len %d, precision %d", g_fa.pulse_len,
                        (int)model_pcs[p]);
            break;
        }
        case 1: {
            double pitch = rnd() % 8 ? rnd_double(40, 700) : rnd_double(-50, 3000);
            double speed = rnd() % 4 ? pitch * 2 : rnd_double(-100, 4000);
            int32_t ca = rnd() % 4 ? 40 : rnd_range(0, 400), cb = ca;
            if (rnd() % 8 == 0) g_fa.pulse_end = g_fb.pulse_end = g_fa.pulse_len + 3; /* never cut */
            ra = (int32_t)(((fs_pulse_fn)ORIG(0x2341D490))(&g_fa, NULL, pa, (int32_t)rnd(), pitch, speed, &ca) & 0xFF);
            rb = oo_fs_pulse(&g_fb, pb, pitch, speed, &cb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_pulse, count %d, precision %d", ca, (int)model_pcs[p]);
            if (ca != cb) fail("fs_pulse count", ctx);
            break;
        }
        case 2:
            g_fb.changed[13] = g_fa.changed[13] = (int16_t)(rnd() % 3 == 0);
            ra = ((fs_chunks_fn)ORIG(0x2341D680))(&g_fa, NULL, pa, va, (int32_t)rnd());
            rb = oo_fs_pulse_chunks(&g_fb, pb, vb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_pulse_chunks, from chunk %d, precision %d",
                        g_fb.chunk_count, (int)model_pcs[p]);
            break;
        default:
            g_fb.changed[13] = g_fa.changed[13] = (int16_t)(rnd() % 3 == 0);
            ra = ((fs_chunks_fn)ORIG(0x2341D7C0))(&g_fa, NULL, pa, va, (int32_t)rnd());
            rb = oo_fs_source(&g_fb, pb, vb);
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "fs_source, mode %d, precision %d", g_fa.mode,
                        (int)model_pcs[p]);
            break;
        }
        checks++;
        if (ra != rb) fail("result", ctx);
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (memcmp(pa, pb, sizeof pa) || memcmp(va, vb, sizeof va)) fail("output", ctx);
        if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("object", ctx);
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("formant source: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the fades' window ---- */

typedef const int16_t *(__cdecl *window_build_fn)(int32_t);
typedef void(__cdecl *void_fn)(void);

static void test_window(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static const int32_t sizes[] = {200, 1, 2, 3, 0, -1, 199, 4000};
    static int16_t held[4]; /* stands in for a window already built */
    oo_window *g = oo_global_window(), saved = *g, after;
    long checks = 0, before = g_bad;
    char ctx[120];
    int32_t r;

    for (r = 0; r < rounds / 4 + 16; ++r) { /* building */
        const int p = (int)(rnd() % 3);
        const int32_t size = r < 8 ? sizes[r] : rnd() % 2 ? rnd_range(1, 400) : rnd_range(-2, 5000);
        const int32_t refs = rnd() % 4 ? 0 : rnd_range(-2, 2);
        const int16_t *wa, *wb;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "window_build, size %d refs %d precision %d", size, refs,
                    (int)model_pcs[p]);
        g->w = refs > 0 ? held : NULL;
        g->refs = refs;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        wa = ((window_build_fn)ORIG(0x23417880))(size);
        after = *g;
        g->w = refs > 0 ? held : NULL;
        g->refs = refs;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        wb = oo_window_build(size);
        checks++;
        if (x87_get_pc() != ((_control87(0, 0) & _MCW_PC) == _PC_24   ? X87_PC24
                             : (_control87(0, 0) & _MCW_PC) == _PC_53 ? X87_PC53
                                                                      : X87_PC64))
            fail("precision control afterwards", ctx);
        if (after.refs != g->refs) fail("references", ctx);
        if ((wa == held) != (wb == held) || !wa != !wb) fail("result", ctx);
        if ((after.w == wa) != (g->w == wb) || !after.w != !g->w) fail("window pointer", ctx);
        if (wa && wb && wa != held && wb != held) {
            if (memcmp(wa, wb, (size_t)size * 2)) fail("window", ctx);
            oo_plat_free((void *)wa);
            oo_plat_free((void *)wb);
        }
    }
    for (r = 0; r < rounds / 4 + 16; ++r) { /* releasing */
        const int32_t refs = rnd_range(-2, 3);
        const int has = rnd() % 4 != 0;
        int kept;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "window_release, refs %d, %s", refs, has ? "built" : "not built");
        g->w = has ? (int16_t *)oo_plat_new(16) : NULL;
        g->refs = refs;
        ((void_fn)ORIG(0x23417940))();
        after = *g;
        if (after.w) oo_plat_free(after.w);
        g->w = has ? (int16_t *)oo_plat_new(16) : NULL;
        g->refs = refs;
        oo_window_release();
        checks++;
        kept = g->w != NULL;
        if (g->w) oo_plat_free(g->w);
        if (after.refs != g->refs || !after.w != !kept) fail("window_release", ctx);
    }
    *g = saved;
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("window: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the formant synthesiser's destructor ---- */

typedef void(__fastcall *fs_destruct_fn)(oo_fsynth *, void *);

/* random tables with some of their arrays, allocated as the original would */
static void random_res_tables(oo_res_tables *t, int32_t refs, int mask, int32_t cos_count, int32_t bw_count)
{
    t->cos = mask & 1 ? (double *)oo_plat_new(16) : NULL;
    t->a2 = mask & 2 ? (double *)oo_plat_new(16) : NULL;
    t->r = mask & 4 ? (double *)oo_plat_new(16) : NULL;
    t->cos_count = cos_count;
    t->bw_count = bw_count;
    t->refs = refs;
}

static void free_res_tables(oo_res_tables *t)
{
    if (t->cos) oo_plat_free(t->cos);
    if (t->a2) oo_plat_free(t->a2);
    if (t->r) oo_plat_free(t->r);
}

static void test_fsynth_destruct(int rounds)
{
    oo_res_tables *t = oo_global_res_tables(), saved = *t, after;
    long checks = 0, before = g_bad;
    char ctx[120];
    int32_t r;

    memcpy(&g_fb, &g_fa, sizeof g_fa);
    for (r = 0; r < rounds / 4 + 16; ++r) {
        const int32_t refs = rnd_range(-2, 3), cc = (int32_t)rnd(), bc = (int32_t)rnd();
        const int mask = (int)(rnd() % 8), whole = r % 2, has = rnd() % 4 != 0;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, refs %d, arrays %d, settings %d",
                    whole ? "fs_destruct" : "fs_release_tables", refs, mask, has);
        random_res_tables(t, refs, mask, cc, bc);
        g_fa.settings = has ? (oo_fsettings *)oo_plat_new(sizeof(oo_fsettings)) : NULL;
        if (whole)
            ((fs_destruct_fn)ORIG(0x2341CF40))(&g_fa, NULL);
        else
            ((void_fn)ORIG(0x2340B7B0))();
        after = *t;
        free_res_tables(t);
        random_res_tables(t, refs, mask, cc, bc);
        g_fb.settings = has ? (oo_fsettings *)oo_plat_new(sizeof(oo_fsettings)) : NULL;
        if (whole)
            oo_fs_destruct(&g_fb);
        else
            oo_fs_release_tables();
        checks++;
        if (after.refs != t->refs || after.cos_count != t->cos_count || after.bw_count != t->bw_count ||
            !after.cos != !t->cos || !after.a2 != !t->a2 || !after.r != !t->r)
            fail("resonator tables", ctx);
        free_res_tables(t);
        if (!g_fa.settings != !g_fb.settings) fail("settings", ctx);
        if (g_fa.settings) oo_plat_free(g_fa.settings);
        if (g_fb.settings) oo_plat_free(g_fb.settings);
        g_fa.settings = g_fb.settings = NULL;
        if (memcmp(&g_fa, &g_fb, sizeof g_fa)) fail("object", ctx);
    }
    *t = saved;
    printf("formant destructor: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the destructors: random object trees, frees recorded instead of done ---- */

/*
 * While a destructor runs, the original's free (the runtime's, at
 * 0x2342C9DD) and the system calls it imports are recorded instead of
 * done; the C side records the same through src/platform.h. Both sides
 * get the same random tree (one seed, each its own nodes) and the same
 * random voice data in the original's globals. Then the records must
 * match, with node addresses turned into node numbers, and so must every
 * node that was not freed and the globals.
 */

enum { EV_FREE = 1, EV_UNMAP, EV_CLOSE, EV_LOCK, EV_UNLOCK };
#define MAX_EVENTS 8192
#define MAX_NODES 8192
typedef struct event {
    int kind;
    uintptr_t value;
} event;
typedef struct tnode {
    uint8_t *p;
    size_t size;
} tnode;
static event g_ev[2][MAX_EVENTS];
static int g_nev[2];
static tnode g_tn[2][MAX_NODES];
static uintptr_t g_sorted[2][MAX_NODES]; /* node addresses, sorted, with their numbers */
static int g_sorted_idx[2][MAX_NODES];
static int g_ntn[2];
static int g_side; /* 0: the original's tree, 1: the C code's */
static uint32_t g_tseed;

/* The hooks catch every thread's calls into the original. Another thread
 * of this process (one the system starts or ends: the original's runtime
 * frees a thread's data when it ends) is not the code under test: its
 * calls are counted apart and not recorded. */
static DWORD g_test_thread;
static volatile LONG g_foreign_calls;
static int foreign_thread(void)
{
    if (GetCurrentThreadId() == g_test_thread) return 0;
    InterlockedIncrement(&g_foreign_calls);
    return 1;
}

static void record(int kind, const void *value)
{
    if (foreign_thread()) return;
    if (g_nev[g_side] < MAX_EVENTS) {
        g_ev[g_side][g_nev[g_side]].kind = kind;
        g_ev[g_side][g_nev[g_side]].value = (uintptr_t)value;
    }
    g_nev[g_side]++;
}
static void __cdecl rec_free(void *p) { record(EV_FREE, p); }
static BOOL WINAPI rec_unmap(LPCVOID p)
{
    record(EV_UNMAP, p);
    return TRUE;
}
static BOOL WINAPI rec_close(HANDLE h)
{
    record(EV_CLOSE, h);
    return TRUE;
}
static void WINAPI rec_lock(LPCRITICAL_SECTION cs) { record(EV_LOCK, cs); }
static void WINAPI rec_unlock(LPCRITICAL_SECTION cs) { record(EV_UNLOCK, cs); }

/* What the C code under test calls (src/platform.h): only this test does. */
void oo_plat_unmap(const void *view) { rec_unmap(view); }
void oo_plat_close(void *handle) { rec_close(handle); }
void oo_plat_lock(void *lock) { rec_lock((LPCRITICAL_SECTION)lock); }
void oo_plat_unlock(void *lock) { rec_unlock((LPCRITICAL_SECTION)lock); }

static void **iat_slot(const char *dll, const char *name)
{
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(g_base + ((const IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(g_base + dir->VirtualAddress);
    for (; d->Name; ++d) {
        const IMAGE_THUNK_DATA *names, *slots;
        if (_stricmp((const char *)(g_base + d->Name), dll)) continue;
        names = (const IMAGE_THUNK_DATA *)(g_base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        slots = (const IMAGE_THUNK_DATA *)(g_base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (!strcmp((const char *)((const IMAGE_IMPORT_BY_NAME *)(g_base + names->u1.AddressOfData))->Name, name))
                return (void **)&slots->u1.Function;
        }
    }
    fprintf(stderr, "orig_compare: no import %s\n", name);
    exit(2);
}

static void put_bytes(void *at, const void *src, size_t n)
{
    DWORD old;
    VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(at, src, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
}

static void hooks(int on)
{
    static const char *const names[4] = {"UnmapViewOfFile", "CloseHandle", "EnterCriticalSection",
                                         "LeaveCriticalSection"};
    static uint8_t saved[5];
    static void **slots[4];
    static void *saved_slots[4];
    void *const recs[4] = {(void *)rec_unmap, (void *)rec_close, (void *)rec_lock, (void *)rec_unlock};
    uint8_t *at = (uint8_t *)ORIG(0x2342C9DD); /* _free */
    int k;
    if (on) {
        uint8_t jmp[5];
        int32_t rel = (int32_t)((uint8_t *)rec_free - (at + 5));
        memcpy(saved, at, 5);
        jmp[0] = 0xE9;
        memcpy(jmp + 1, &rel, 4);
        put_bytes(at, jmp, 5);
        for (k = 0; k < 4; ++k) {
            if (!slots[k]) slots[k] = iat_slot("KERNEL32.dll", names[k]);
            saved_slots[k] = *slots[k];
            put_bytes(slots[k], &recs[k], sizeof(void *));
        }
    } else {
        put_bytes(at, saved, 5);
        for (k = 0; k < 4; ++k) put_bytes(slots[k], &saved_slots[k], sizeof(void *));
    }
}

/* The tree builder's random numbers (xorshift32; the same seed on both sides). */
static uint32_t trnd(void)
{
    g_tseed ^= g_tseed << 13;
    g_tseed ^= g_tseed >> 17;
    g_tseed ^= g_tseed << 5;
    return g_tseed;
}
static int one_in(uint32_t n) { return trnd() % n == 0; }

/* The size a block has in the original: the synthesiser and the formant
 * synthesiser go on past the original's objects with OpenOrpheus's own fields
 * (the compact voices' decoder, the synthesis's mode), which the original has
 * no bytes to compare with. */
static uint32_t size_in_original(size_t size)
{
    if (size == sizeof(oo_synth)) return (uint32_t)offsetof(oo_synth, compact);
    if (size == sizeof(oo_fsynth)) return (uint32_t)offsetof(oo_fsynth, exact);
    return (uint32_t)size;
}

/* A node of random bytes. */
static void *tnew(size_t size)
{
    uint8_t *p = (uint8_t *)malloc(size < 4 ? 4 : size);
    size_t i;
    if (!p || g_ntn[g_side] >= MAX_NODES) {
        fprintf(stderr, "orig_compare: too many nodes\n");
        exit(2);
    }
    for (i = 0; i + 4 <= size; i += 4) {
        uint32_t v = trnd();
        memcpy(p + i, &v, 4);
    }
    for (; i < size; ++i) p[i] = (uint8_t)trnd();
    g_tn[g_side][g_ntn[g_side]].p = p;
    g_tn[g_side][g_ntn[g_side]].size = size_in_original(size);
    memset(p + size_in_original(size), 0, size - size_in_original(size)); /* nothing in OpenOrpheus's own part */
    g_ntn[g_side]++;
    return p;
}
static void *tmaybe(size_t size) { return one_in(4) ? NULL : tnew(size); }
static void *traw(void) { return (void *)(uintptr_t)(trnd() | 1); } /* a value nobody follows */

static oo_buffer *tbuf(void)
{
    oo_buffer *b;
    if (one_in(4)) return NULL;
    b = (oo_buffer *)tnew(sizeof *b);
    b->data = tmaybe(8);
    return b;
}

static oo_history *thist(void)
{
    oo_history *h;
    if (one_in(4)) return NULL;
    h = (oo_history *)tnew(sizeof *h);
    h->data = tmaybe(12);
    h->p8 = traw();
    h->pC = traw();
    return h;
}

static oo_list *tlist(size_t size)
{
    oo_list *l;
    uint32_t i;
    if (one_in(4)) return NULL;
    l = (oo_list *)tnew(size);
    l->items_buf = tbuf();
    l->flags_buf = tbuf();
    l->count = trnd() % 5;
    l->items = l->count ? (void **)tnew(l->count * sizeof(void *)) : (void **)traw();
    for (i = 0; i < l->count; ++i) l->items[i] = tmaybe(8);
    return l;
}

static oo_symbol *tsymbol(size_t size)
{
    oo_symbol *s;
    if (one_in(4)) return NULL;
    s = (oo_symbol *)tnew(size);
    s->buf14 = tbuf();
    s->buf18 = tbuf();
    s->list = tlist(sizeof(oo_list));
    s->params = (int32_t *)tmaybe(8);
    return s;
}

static oo_text_queue *ttext_queue(void)
{
    oo_text_queue *q;
    int k;
    if (one_in(4)) return NULL;
    q = (oo_text_queue *)tnew(sizeof *q);
    for (k = 0; k < 13; ++k) q->stage[k] = tsymbol(sizeof(oo_symbol));
    return q;
}

static oo_effects *teffects(void)
{
    oo_effects *e;
    if (one_in(4)) return NULL;
    e = (oo_effects *)tnew(sizeof *e);
    e->source.samples_buf = tbuf();
    e->source.lengths_buf = tbuf();
    e->source.queue_buf = tbuf();
    e->files_buf = tbuf();
    e->maps_buf = tbuf();
    e->views_buf = tbuf();
    e->beep_buf = tbuf();
    e->silence_buf = tbuf();
    return e;
}

/* n pointers, each maybe to a node */
static void **tarray(int32_t n)
{
    void **a = (void **)tnew((size_t)(n > 0 ? n : 1) * sizeof(void *));
    int32_t i;
    for (i = 0; i < n; ++i) a[i] = tmaybe(8);
    return a;
}

static oo_interpolator *tinterp(void)
{
    oo_interpolator *itp;
    if (one_in(4)) return NULL;
    itp = (oo_interpolator *)tnew(sizeof *itp);
    itp->up = (int32_t)(trnd() % 6) - 1;
    itp->hist = one_in(4) ? NULL : (int32_t **)tarray(itp->up);
    itp->coef = one_in(4) ? NULL : (int32_t **)tarray(itp->up);
    itp->outs = (int32_t *)tmaybe(8);
    return itp;
}

static oo_decimator *tdecim(void)
{
    oo_decimator *dec;
    if (one_in(4)) return NULL;
    dec = (oo_decimator *)tnew(sizeof *dec);
    dec->coef = (int32_t *)tmaybe(8);
    dec->hist = (int32_t *)tmaybe(8);
    return dec;
}

static oo_unit_cache *tcache(void)
{
    oo_unit_cache *c;
    uint32_t i;
    if (one_in(4)) return NULL;
    c = (oo_unit_cache *)tnew(sizeof *c);
    c->count = trnd() % 5;
    if (one_in(4)) {
        c->entries = NULL;
    } else {
        c->entries = (oo_unit_cache_entry *)tnew((c->count ? c->count : 1) * sizeof *c->entries);
        for (i = 0; i < c->count; ++i) c->entries[i].data = tmaybe(8);
    }
    return c;
}

static oo_synth_part *tpart(void)
{
    oo_synth_part *p;
    if (one_in(4)) return NULL;
    p = (oo_synth_part *)tnew(sizeof *p);
    p->buf10 = tbuf();
    p->buf18 = tbuf();
    p->buf20 = tbuf();
    p->buf34 = tbuf();
    return p;
}

static oo_dec_aux *tdec_aux(oo_dec_aux *a)
{
    a->a = tmaybe(8);
    a->b = tmaybe(8);
    a->c = tmaybe(8);
    return a;
}

static void tdecoder(oo_decoder *d)
{
    int32_t i;
    d->count1 = (int16_t)((int32_t)(trnd() % 6) - 1);
    d->table1 = one_in(4) ? NULL : (oo_dec_entry **)tnew((size_t)(d->count1 > 0 ? d->count1 : 1) * sizeof(void *));
    for (i = 0; d->table1 && i < d->count1; ++i) {
        oo_dec_entry *e = NULL;
        if (!one_in(4)) {
            e = (oo_dec_entry *)tnew(sizeof *e);
            e->count = (int16_t)((int32_t)(trnd() % 4) - 1);
            e->a = tmaybe(8);
            e->b = tmaybe(8);
        }
        d->table1[i] = e;
    }
    d->count2 = (int16_t)((int32_t)(trnd() % 6) - 1);
    d->table2 = one_in(4) ? NULL : tarray(d->count2);
    d->memB00 = tmaybe(8);
    d->memAF0 = tmaybe(8);
    d->memAD8 = tmaybe(8);
    d->memADC = tmaybe(8);
    d->store.aux = one_in(4) ? NULL : tdec_aux((oo_dec_aux *)tnew(sizeof(oo_dec_aux)));
    d->store.mem218 = tmaybe(8);
    tdec_aux(&d->aux);
}

static oo_synth *tsynth(void)
{
    oo_synth *s;
    int k;
    if (one_in(4)) return NULL;
    s = (oo_synth *)tnew(sizeof *s);
    s->tracks = (oo_tracks *)tmaybe(8);
    for (k = 0; k < OO_SYNTH_POSITIONS; ++k) s->positions[k].mem7C = one_in(16) ? tnew(8) : NULL;
    s->changes = tlist(sizeof(oo_list));
    s->parts[0] = tpart();
    s->parts[1] = tpart();
    s->unit_decim = tdecim();
    s->unit_interp = tinterp();
    for (k = 0; k < 3; ++k) s->hist[k] = thist();
    s->cache = tcache();
    tdecoder(&s->decoder);
    return s;
}

static oo_fsynth *tfsynth(void)
{
    oo_fsynth *f;
    if (one_in(4)) return NULL;
    f = (oo_fsynth *)tnew(sizeof *f);
    f->settings = (oo_fsettings *)tmaybe(sizeof(oo_fsettings));
    return f;
}

static oo_file_view *tview(oo_file_view *v)
{
    v->file = one_in(4) ? OO_NO_HANDLE : one_in(3) ? NULL : traw();
    v->mapping = one_in(4) ? OO_NO_HANDLE : one_in(3) ? NULL : traw();
    v->data = one_in(4) ? NULL : (uint8_t *)traw();
    v->size = trnd();
    return v;
}

/* The voice data in the original's globals: a voice list of 4, the three
 * caches, the lock and the resonator tables. */
static void tglobals(void)
{
    oo_cached_file *const tables[3] = {oo_global_voice_files(), oo_global_tts_files(), oo_global_exc_files()};
    oo_voice_entry *v = (oo_voice_entry *)tnew(4 * sizeof *v);
    oo_res_tables *rt = oo_global_res_tables();
    int t, k;
    for (k = 0; k < 4; ++k) {
        v[k].users = (int32_t)(trnd() % 4) - 1;
        v[k].file = one_in(5) ? -1 : (int32_t)(trnd() % OO_CACHED_FILES);
        v[k].lang = (int16_t)(trnd() % 6);
        v[k].header = one_in(4) ? NULL : (oo_voice_header *)tnew(0x30C);
        if (v[k].header) v[k].header->extra = tmaybe(8);
        v[k].lang_data = tmaybe(8);
    }
    *(oo_voice_entry **)ORIG(0x2346E978) = v;
    *(void **)ORIG(0x23483E34) = one_in(3) ? NULL : traw();
    for (t = 0; t < 3; ++t) {
        for (k = 0; k < OO_CACHED_FILES; ++k) {
            oo_cached_file *f = &tables[t][k];
            f->path[0] = (uint16_t)trnd();
            f->users = trnd() % 3;
            f->id = (int32_t)(trnd() % 9) - 1;
            f->mapped = (uint8_t)(trnd() & 1);
            tview(&f->view);
            if (!f->mapped) f->view.data = (uint8_t *)tmaybe(8);
        }
    }
    rt->refs = (int32_t)(trnd() % 4) - 1;
    rt->cos = (double *)tmaybe(8);
    rt->a2 = (double *)tmaybe(8);
    rt->r = (double *)tmaybe(8);
    rt->cos_count = (int32_t)trnd();
    rt->bw_count = (int32_t)trnd();
}

static int cmp_uintptr(const void *a, const void *b)
{
    uintptr_t x = *(const uintptr_t *)a, y = *(const uintptr_t *)b;
    return x < y ? -1 : x > y;
}

static void sort_nodes(int side)
{
    static struct {
        uintptr_t p;
        int i;
    } tmp[MAX_NODES];
    int i;
    for (i = 0; i < g_ntn[side]; ++i) {
        tmp[i].p = (uintptr_t)g_tn[side][i].p;
        tmp[i].i = i;
    }
    qsort(tmp, (size_t)g_ntn[side], sizeof tmp[0], cmp_uintptr); /* p first: sorts by address */
    for (i = 0; i < g_ntn[side]; ++i) {
        g_sorted[side][i] = tmp[i].p;
        g_sorted_idx[side][i] = tmp[i].i;
    }
}

/* The node a value points to the start of, or -1. */
static int node_of(int side, uintptr_t v)
{
    int lo = 0, hi = g_ntn[side] - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_sorted[side][mid] == v) return g_sorted_idx[side][mid];
        if (g_sorted[side][mid] < v) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

/* The node a value points into, and how far, or -1. */
static int node_inside(int side, uintptr_t v, uintptr_t *offset)
{
    int lo = 0, hi = g_ntn[side] - 1, at = -1;
    while (lo <= hi) { /* the last node starting at or below v */
        int mid = (lo + hi) / 2;
        if (g_sorted[side][mid] <= v) {
            at = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    if (at < 0) return -1;
    *offset = v - g_sorted[side][at];
    if (*offset >= (g_tn[side][g_sorted_idx[side][at]].size ? g_tn[side][g_sorted_idx[side][at]].size : 1)) return -1;
    return g_sorted_idx[side][at];
}

/* Two values, one from each side: the same place in the same node, or the
 * same value. Only values that differ are looked up, and random data is
 * the same on both sides, so a random value never passes for a pointer. */
static int same_value(uintptr_t a, uintptr_t b)
{
    uintptr_t oa = 0, ob = 0;
    int na, nb;
    if (a == b) return 1;
    na = node_inside(0, a, &oa);
    nb = node_inside(1, b, &ob);
    return na >= 0 && na == nb && oa == ob;
}

static size_t g_diff_at; /* where same_memory found the first difference */
static uint32_t g_diff_a, g_diff_b;

static int same_memory(const uint8_t *a, const uint8_t *b, size_t size)
{
    size_t i;
    for (i = 0; i + 4 <= size; i += 4) {
        uint32_t x, y;
        memcpy(&x, a + i, 4);
        memcpy(&y, b + i, 4);
        if (x != y && !same_value(x, y)) {
            g_diff_at = i;
            g_diff_a = x;
            g_diff_b = y;
            return 0;
        }
    }
    g_diff_at = i;
    return memcmp(a + i, b + i, size - i) == 0;
}

enum {
    K_CHANNEL, K_SYNTH, K_DECODER_FREE, K_TEXT_QUEUE, K_TEXTS, K_GRAMMAR, K_PHONEME, K_PROSODY, K_EFFECTS,
    K_VOICE, K_VOICE_LOCKED, K_FILE_RELEASE, K_FILE_FIND, K_FILE_UNMAP, K_INTERP_FREE, K_LIST, K_BUFFER, K_KINDS
};
static const char *const k_names[K_KINDS] = {
    "channel_destroy", "synth_destroy", "decoder_free", "text_queue_destroy", "TEXTS destructor",
    "GRAMMAR destructor", "PHONEME destructor", "PROSODY destructor", "effects_destroy", "voice_entry_release",
    "voice_entry_release_locked", "cached_file_release", "cached_file_find", "file_unmap", "interp_free",
    "list_destroy", "buffer_release"};
static const uint32_t k_orig[K_KINDS] = {0x23401CE0, 0x23414DA0, 0x234090F0, 0x2341F460, 0x23419850, 0x2341A0C0,
                                         0x2341A250, 0x2341A4D0, 0x234084C0, 0x234232D0, 0x23425220, 0x23426EF0,
                                         0x23425440, 0x234254A0, 0x23415C00, 0x234224C0, 0x23422490};

/* Build the globals and the object a kind needs (never NULL). */
static void *tbuild(int kind, int32_t *id)
{
    oo_cached_file *const tables[3] = {oo_global_voice_files(), oo_global_tts_files(), oo_global_exc_files()};
    void *obj = NULL;
    tglobals();
    switch (kind) {
    case K_CHANNEL: {
        oo_channel *ch = (oo_channel *)tnew(sizeof *ch);
        int k;
        ch->text_voice = (int32_t)(trnd() % 4);
        ch->synth_voice = (int32_t)(trnd() % 4);
        ch->lock = one_in(3) ? NULL : traw();
        ch->charset = tmaybe(8);
        ch->voice_infos = tmaybe(8);
        ch->input = (oo_text_input *)tsymbol(sizeof(oo_text_input));
        ch->sfx18 = (oo_sfx_source *)teffects();
        ch->sfx = ch->sfx18;
        ch->fsynth = tfsynth();
        ch->synth = tsynth();
        ch->text = ttext_queue();
        ch->aux = (oo_channel_aux *)tmaybe(sizeof(oo_channel_aux));
        ch->units = (oo_unit_queue *)tlist(sizeof(oo_unit_queue));
        ch->sfx_interp = tinterp();
        ch->sfx_decim = tdecim();
        ch->sfx_mem = tbuf();
        ch->text2 = ttext_queue();
        for (k = 0; k < 6; ++k) ch->bufs[k] = tbuf();
        return ch;
    }
    case K_SYNTH: while (!(obj = tsynth())) {} break;
    case K_DECODER_FREE:
        obj = tnew(sizeof(oo_decoder));
        tdecoder((oo_decoder *)obj);
        break;
    case K_TEXT_QUEUE: while (!(obj = ttext_queue())) {} break;
    case K_TEXTS:
    case K_GRAMMAR:
    case K_PHONEME:
    case K_PROSODY: while (!(obj = tsymbol(sizeof(oo_text_input)))) {} break;
    case K_EFFECTS: while (!(obj = teffects())) {} break;
    case K_VOICE:
    case K_VOICE_LOCKED: obj = oo_global_voices() + trnd() % 4; break;
    case K_FILE_RELEASE: obj = tables[trnd() % 3] + trnd() % OO_CACHED_FILES; break;
    case K_FILE_FIND:
        obj = tables[trnd() % 3];
        *id = (int32_t)(trnd() % 11) - 2;
        break;
    case K_FILE_UNMAP: obj = tview((oo_file_view *)tnew(sizeof(oo_file_view))); break;
    case K_INTERP_FREE: while (!(obj = tinterp())) {} break;
    case K_LIST: while (!(obj = tlist(sizeof(oo_list)))) {} break;
    case K_BUFFER: while (!(obj = tbuf())) {} break;
    }
    return obj;
}

typedef void(__cdecl *cdecl_p_fn)(void *);
typedef int32_t(__cdecl *find_fn)(const void *, int32_t);

static int32_t run_orig(int kind, void *obj, int32_t id)
{
    if (kind == K_VOICE_LOCKED) ((cdecl_p_fn)ORIG(k_orig[kind]))(obj);
    else if (kind == K_FILE_FIND) return ((find_fn)ORIG(k_orig[kind]))(obj, id);
    else ((this_fn)ORIG(k_orig[kind]))(obj, NULL);
    return 0;
}

static int32_t run_c(int kind, void *obj, int32_t id)
{
    switch (kind) {
    case K_CHANNEL: oo_channel_destroy((oo_channel *)obj); break;
    case K_SYNTH: oo_synth_destroy((oo_synth *)obj); break;
    case K_DECODER_FREE: oo_decoder_free((oo_decoder *)obj); break;
    case K_TEXT_QUEUE: oo_text_queue_destroy((oo_text_queue *)obj); break;
    case K_TEXTS:
    case K_GRAMMAR:
    case K_PHONEME:
    case K_PROSODY: oo_symbol_destroy((oo_symbol *)obj); break;
    case K_EFFECTS: oo_effects_destroy((oo_effects *)obj); break;
    case K_VOICE: oo_voice_entry_release((oo_voice_entry *)obj); break;
    case K_VOICE_LOCKED: oo_voice_entry_release_locked((oo_voice_entry *)obj); break;
    case K_FILE_RELEASE: oo_cached_file_release((oo_cached_file *)obj); break;
    case K_FILE_FIND: return oo_cached_file_find((const oo_cached_file *)obj, id);
    case K_FILE_UNMAP: oo_file_unmap((oo_file_view *)obj); break;
    case K_INTERP_FREE: oo_interp_free((oo_interpolator *)obj); break;
    case K_LIST: oo_list_destroy((oo_list *)obj); break;
    case K_BUFFER: oo_buffer_release((oo_buffer *)obj); break;
    }
    return 0;
}

#define GLOBALS_SIZE (3 * OO_CACHED_FILES * sizeof(oo_cached_file) + sizeof(oo_res_tables) + 2 * sizeof(void *))

/* The globals the release writes, as one block. */
static void save_globals(uint8_t *out)
{
    const size_t t = OO_CACHED_FILES * sizeof(oo_cached_file);
    memcpy(out, oo_global_voice_files(), t);
    memcpy(out + t, oo_global_tts_files(), t);
    memcpy(out + 2 * t, oo_global_exc_files(), t);
    memcpy(out + 3 * t, oo_global_res_tables(), sizeof(oo_res_tables));
    memcpy(out + 3 * t + sizeof(oo_res_tables), ORIG(0x2346E978), sizeof(void *));
    memcpy(out + 3 * t + sizeof(oo_res_tables) + sizeof(void *), ORIG(0x23483E34), sizeof(void *));
}

static void load_globals(const uint8_t *in)
{
    const size_t t = OO_CACHED_FILES * sizeof(oo_cached_file);
    memcpy(oo_global_voice_files(), in, t);
    memcpy(oo_global_tts_files(), in + t, t);
    memcpy(oo_global_exc_files(), in + 2 * t, t);
    memcpy(oo_global_res_tables(), in + 3 * t, sizeof(oo_res_tables));
    memcpy(ORIG(0x2346E978), in + 3 * t + sizeof(oo_res_tables), sizeof(void *));
    memcpy(ORIG(0x23483E34), in + 3 * t + sizeof(oo_res_tables) + sizeof(void *), sizeof(void *));
}

static void test_destructors(int rounds)
{
    static uint8_t saved[GLOBALS_SIZE], after[2][GLOBALS_SIZE];
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r, side, i;

    save_globals(saved);
    for (kind = 0; kind < K_KINDS; ++kind) {
        const int n = kind <= K_SYNTH ? rounds / 10 + 20 : rounds / 4 + 20;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0}, id = 0;
            void *obj[2];
            uint32_t word0 = 0;
            for (side = 0; side < 2; ++side) {
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                obj[side] = tbuild(kind, &id);
                memcpy(&word0, obj[side], 4);
                hooks(1);
                ret[side] = side ? run_c(kind, obj[side], id) : run_orig(kind, obj[side], id);
                hooks(0);
                /* The original's TEXTS, GRAMMAR, PHONEME and PROSODY destructors
                 * set the object's class (its first word) before ISYMBOL's runs;
                 * their callers free it right after. */
                if (!side && kind >= K_TEXTS && kind <= K_PROSODY) memcpy(obj[side], &word0, 4);
                save_globals(after[side]);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", k_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of frees and calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i) {
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("frees and calls", ctx);
                        break;
                    }
                }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("trees", ctx); /* the builder went the same way on both sides */
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i]) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d", k_names[kind], r,
                                seed, i);
                    fail("what is left", ctx);
                    break;
                }
            }
            if (!same_memory(after[0], after[1], GLOBALS_SIZE)) fail("voice data", ctx);
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    load_globals(saved);
    printf("destructors: %ld trees compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the growable buffer ---- */

typedef oo_buffer *(__fastcall *buffer_init_fn)(oo_buffer *, void *, int32_t, int32_t);

/* While the buffer test runs, the original's malloc and realloc (which the
 * C side reaches through src/platform.h) are this allocator: requests up
 * to 256 MB succeed, bigger ones fail, whatever else is allocated. Only
 * the first 4 KB of a block are backed by memory; the test touches 64
 * bytes. With the real heap, whether a big request succeeds depends on
 * what the other side already holds. */
#define FAKE_LIMIT (256u << 20)
#define FAKE_BACKED 4096u
static void *__cdecl fake_malloc(uint32_t size)
{
    return size <= FAKE_LIMIT ? malloc(size == 0 ? 1 : size < FAKE_BACKED ? size : FAKE_BACKED) : NULL;
}
static void *__cdecl fake_realloc(void *p, uint32_t size)
{
    if (!size) { /* the runtime's realloc frees the block */
        free(p);
        return NULL;
    }
    return size <= FAKE_LIMIT ? realloc(p, size < FAKE_BACKED ? size : FAKE_BACKED) : NULL;
}

/* a jump on one of our own functions' entry, as jump_hook puts on the original's */
static void self_hook(void *fn, void *repl, uint8_t saved[5], int on)
{
    uint8_t *at = (uint8_t *)fn;
    if (on) {
        uint8_t jmp[5];
        int32_t rel = (int32_t)((uint8_t *)repl - (at + 5));
        memcpy(saved, at, 5);
        jmp[0] = 0xE9;
        memcpy(jmp + 1, &rel, 4);
        put_bytes(at, jmp, 5);
    } else {
        put_bytes(at, saved, 5);
    }
}
static void jump_hook(uint32_t va, void *fn, uint8_t saved[5], int on)
{
    uint8_t *at = (uint8_t *)ORIG(va);
    if (on) {
        uint8_t jmp[5];
        int32_t rel = (int32_t)((uint8_t *)fn - (at + 5));
        memcpy(saved, at, 5);
        jmp[0] = 0xE9;
        memcpy(jmp + 1, &rel, 4);
        put_bytes(at, jmp, 5);
    } else {
        put_bytes(at, saved, 5);
    }
}

/* The constructor, then reserve from random states at every precision:
 * the same sizes on both sides, the same failures, and the data kept.
 * Requests above 2^31 bytes come from counts that wrap around. A quarter of
 * the buffers get a quotient just above a whole number of steps (2^21 or
 * more), which 24-bit precision rounds down: one step too few. */
static void test_buffer(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    uint8_t saved_malloc[5], saved_realloc[5];
    long checks = 0, before = g_bad;
    char ctx[160];
    int r;

    jump_hook(0x2342C7F9, (void *)fake_malloc, saved_malloc, 1);
    jump_hook(0x2342C516, (void *)fake_realloc, saved_realloc, 1);
    for (r = 0; r < rounds * 4; ++r) {
        const int p = (int)(rnd() % 3);
        int32_t count = rnd() % 4 ? rnd_range(0, 4000) : (int32_t)rnd() << (rnd() % 16);
        const int edge = rnd() % 4 == 0;
        const int32_t elem = edge ? 1 : rnd() % 8 ? 1 << (rnd() % 4) : rnd_range(-3, 64);
        const int32_t step_n = edge ? rnd_range(8, 24) : rnd() % 8 ? rnd_range(1, 1100) : rnd_range(-2, 3);
        oo_buffer a, b;
        void *ra, *rb;
        int k, calls = 1 + (int)(rnd() % 4);

        if ((void *)((buffer_init_fn)ORIG(0x23421400))(&a, NULL, step_n, elem) != &a ||
            oo_buffer_init(&b, step_n, elem) != &b)
            fail("buffer_init result", "buffer_init");
        if (memcmp(&a, &b, sizeof a)) fail("buffer_init", "buffer_init");
        if (edge) count = rnd_range(1 << 21, 1 << 22) * step_n + rnd_range(1, 2);
        for (k = 0; k < calls; ++k) {
            uint32_t had = a.bytes < b.bytes ? a.bytes : b.bytes, i;
            if (k) count = edge ? rnd_range(1 << 21, 1 << 22) * step_n + rnd_range(1, 2)
                                : rnd() % 4 ? rnd_range(0, 8000) : (int32_t)rnd();
            if (had > 64) had = 64;
            if (!a.data || !b.data) had = 0;
            for (i = 0; i < had; ++i) ((uint8_t *)a.data)[i] = ((uint8_t *)b.data)[i] = (uint8_t)rnd();
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "buffer_reserve, step %u, elem %u, bytes %u, count %d, precision %d",
                        a.step, a.elem, a.bytes, count, (int)model_pcs[p]);
            _control87(pcs[p], _MCW_PC);
            x87_set_pc(model_pcs[p]);
            ra = O_RESERVE(&a, NULL, count);
            _control87(pcs[p], _MCW_PC);
            x87_set_pc(model_pcs[p]);
            rb = oo_buffer_reserve(&b, count);
            checks++;
            if (!ra != !rb || ra != a.data || rb != b.data) fail("returned", ctx);
            if (a.bytes != b.bytes || a.step != b.step || a.elem != b.elem || !a.data != !b.data) fail("state", ctx);
            if (had && a.data && b.data && memcmp(a.data, b.data, had < a.bytes ? had : a.bytes)) fail("data kept", ctx);
        }
        /* a block that realloc(p, 0) freed is still pointed to: leave those */
        if (a.data && a.bytes) free(a.data);
        if (b.data && b.bytes) free(b.data);
    }
    jump_hook(0x2342C7F9, NULL, saved_malloc, 0);
    jump_hook(0x2342C516, NULL, saved_realloc, 0);
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("buffer: %ld calls compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the sound effects: constructor, set-up and unload ---- */

/*
 * The set-up reads the SFX folder. Here the folder is in memory: the
 * original reaches it through its imports, patched for the test, and the C
 * side through src/platform.h, implemented below the way hybrid.c does it.
 * Every call on either side is recorded (record(), as in the destructor
 * test), and the flags the original passes are checked against the ones
 * hybrid.c uses.
 */
enum { EV_FIND = 10, EV_FIND_CLOSE, EV_OPEN, EV_MAP, EV_VIEW, EV_PATH, EV_SIZE, EV_FIND_NEXT, EV_READ };
enum { EV_CREATE = 50, EV_WRITE, EV_DELETE };
static int g_create_fail, g_write_short, g_fs_store; /* g_fs_store: written files are kept, from entry 6 */

typedef struct fake_file {
    wchar_t name[64];
    int dir;     /* a directory */
    int fail;    /* 1: open fails, 2: the mapping, 3: the view, 4: a read */
    uint32_t attributes; /* when not 0, what a search gives instead of the usual */
    uint8_t *data;
    uint32_t size;
} fake_file;
static fake_file g_fs[48];
static int g_nfs;
static long g_bad_flags;

#define FAKE_FIND(i) ((HANDLE)(uintptr_t)(0x5000u + 16u * (unsigned)(i)))
#define FAKE_SEARCH(k) ((HANDLE)(uintptr_t)(0x8000u + 16u * (unsigned)(k)))
#define FAKE_FILE(i) ((HANDLE)(uintptr_t)(0x6000u + 16u * (unsigned)(i)))
#define FAKE_MAP(i) ((HANDLE)(uintptr_t)(0x7000u + 16u * (unsigned)(i)))

static int fs_lookup(const wchar_t *path)
{
    int i;
    for (i = 0; i < g_nfs; ++i)
        if (!wcscmp(path, g_fs[i].name)) return i;
    return -1;
}

/* A pattern's wildcards, a little like the system's: '*' any run, '?' one
 * character or none at the end. */
static int fs_match(const wchar_t *pat, const wchar_t *s)
{
    if (!*pat) return !*s;
    if (*pat == '*') return fs_match(pat + 1, s) || (*s && fs_match(pat, s + 1));
    if (*pat == '?') return (*s && fs_match(pat + 1, s + 1)) || (!*s && fs_match(pat + 1, s));
    return *pat == *s && fs_match(pat + 1, s + 1);
}

/* Searches with wildcards: which pattern, and the entry they are at. */
static wchar_t g_search_pat[8][128];
static int g_search_at[8], g_nsearch;

static void fs_entry(int i, LPWIN32_FIND_DATAW fd)
{
    const wchar_t *slash = wcsrchr(g_fs[i].name, L'\\');
    fd->dwFileAttributes = g_fs[i].attributes   ? g_fs[i].attributes
                           : g_fs[i].dir ? FILE_ATTRIBUTE_DIRECTORY
                                         : FILE_ATTRIBUTE_NORMAL;
    wcscpy_s(fd->cFileName, 260, slash ? slash + 1 : g_fs[i].name);
}

static int fs_next_match(int k, int from)
{
    int i;
    for (i = from; i < g_nfs; ++i)
        if (fs_match(g_search_pat[k], g_fs[i].name)) return i;
    return -1;
}

static HANDLE WINAPI fake_FindFirstFileW(LPCWSTR path, LPWIN32_FIND_DATAW fd)
{
    int i;
    if (wcschr(path, L'*') || wcschr(path, L'?')) {
        const int k = g_nsearch++ % 8;
        wcscpy_s(g_search_pat[k], 128, path);
        i = fs_next_match(k, 0);
        record(EV_FIND, (void *)(intptr_t)i);
        if (i < 0) return INVALID_HANDLE_VALUE;
        g_search_at[k] = i;
        fs_entry(i, fd);
        return FAKE_SEARCH(k);
    }
    i = fs_lookup(path);
    record(EV_FIND, (void *)(intptr_t)i);
    if (i < 0) return INVALID_HANDLE_VALUE;
    fs_entry(i, fd);
    return FAKE_FIND(i);
}
static BOOL WINAPI fake_FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd)
{
    const int k = (int)(((uintptr_t)h - 0x8000u) / 16u);
    int i;
    if ((uintptr_t)h < 0x8000u || k >= 8) {
        record(EV_FIND_NEXT, (void *)(intptr_t)-2);
        return FALSE;
    }
    i = fs_next_match(k, g_search_at[k] + 1);
    record(EV_FIND_NEXT, (void *)(intptr_t)i);
    if (i < 0) return FALSE;
    g_search_at[k] = i;
    fs_entry(i, fd);
    return TRUE;
}
static BOOL WINAPI fake_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD got, LPOVERLAPPED ov)
{
    const int i = (int)(((uintptr_t)h - 0x6000u) / 16u);
    DWORD m;
    record(EV_READ, (void *)(uintptr_t)n);
    if (ov) g_bad_flags++;
    if (g_fs[i].fail == 4) {
        if (got) *got = 0;
        return FALSE;
    }
    m = n < g_fs[i].size ? n : g_fs[i].size;
    memcpy(buf, g_fs[i].data, m);
    if (got) *got = m;
    return TRUE;
}
static BOOL WINAPI fake_FindClose(HANDLE h)
{
    record(EV_FIND_CLOSE, h);
    return TRUE;
}
static HANDLE WINAPI fake_CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                      DWORD disposition, DWORD flags, HANDLE templ)
{
    const int i = fs_lookup(path);
    uint32_t h = 2166136261u;
    size_t k;
    for (k = 0; path[k]; ++k) h = (h ^ (uint32_t)path[k]) * 16777619u;
    record(EV_PATH, (void *)(uintptr_t)h); /* the path asked for, whether it is there or not */
    if (access == GENERIC_WRITE) { /* a file the engine writes: the hybrid's flags, or fails when asked */
        record(EV_CREATE, (void *)(intptr_t)g_create_fail);
        if (share || sa || disposition != CREATE_ALWAYS || flags != FILE_ATTRIBUTE_NORMAL || templ) g_bad_flags++;
        if (g_create_fail) return INVALID_HANDLE_VALUE;
        if (g_fs_store) {
            int w = fs_lookup(path);
            if (w < 6 && g_nfs < 48) {
                w = g_nfs++;
                memset(&g_fs[w], 0, sizeof g_fs[w]);
                wcsncpy_s(g_fs[w].name, 64, path, _TRUNCATE);
            }
            return (HANDLE)(uintptr_t)(0xA000u + 16u * (unsigned)w);
        }
        return (HANDLE)(uintptr_t)0xA000u;
    }
    record(EV_OPEN, (void *)(intptr_t)i);
    if (access != GENERIC_READ || share != FILE_SHARE_READ || sa || disposition != OPEN_EXISTING ||
        flags != FILE_ATTRIBUTE_NORMAL || templ)
        g_bad_flags++;
    if (i < 0 || g_fs[i].fail == 1) return INVALID_HANDLE_VALUE;
    return FAKE_FILE(i);
}
static HANDLE WINAPI fake_CreateFileMappingW(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD high,
                                             DWORD low, LPCWSTR name)
{
    const int i = (int)(((uintptr_t)file - 0x6000u) / 16u);
    record(EV_MAP, file);
    if (sa || protect != PAGE_READONLY || high || low || name) g_bad_flags++;
    return g_fs[i].fail == 2 ? NULL : FAKE_MAP(i);
}
static LPVOID WINAPI fake_MapViewOfFile(HANDLE map, DWORD access, DWORD high, DWORD low, SIZE_T bytes)
{
    const int i = (int)(((uintptr_t)map - 0x7000u) / 16u);
    record(EV_VIEW, map);
    if (access != FILE_MAP_READ || high || low || bytes) g_bad_flags++;
    return g_fs[i].fail == 3 ? NULL : g_fs[i].data;
}

/* What the C code under test calls (src/platform.h), as hybrid.c does it. */
void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = fake_FindFirstFileW((LPCWSTR)path, &fd);
    *is_dir = (uint8_t)(h != INVALID_HANDLE_VALUE && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    return h == INVALID_HANDLE_VALUE ? OO_NO_HANDLE : (void *)h;
}
void oo_plat_find_close(void *find) { fake_FindClose((HANDLE)find); }
void *oo_plat_open(const uint16_t *path)
{
    return fake_CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, NULL);
}
void *oo_plat_map(void *file) { return fake_CreateFileMappingW((HANDLE)file, NULL, PAGE_READONLY, 0, 0, NULL); }
void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    HANDLE h = fake_FindFirstFileW((LPCWSTR)pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return OO_NO_HANDLE;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return (void *)h;
}
uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    WIN32_FIND_DATAW fd;
    if (!fake_FindNextFileW((HANDLE)find, &fd)) return 0;
    *attributes = fd.dwFileAttributes;
    memcpy(name, fd.cFileName, sizeof fd.cFileName);
    return 1;
}
uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    DWORD read = 0;
    const BOOL ok = fake_ReadFile((HANDLE)file, buf, n, &read, NULL);
    *got = read;
    return (uint8_t)(ok != 0);
}
uint8_t oo_plat_is_space(uint16_t c)
{
    WORD type = 0;
    if (!GetStringTypeW(CT_CTYPE1, (LPCWCH)&c, 1, &type)) type = 0;
    return (uint8_t)((type & C1_SPACE) != 0);
}
const void *oo_plat_view(void *mapping) { return fake_MapViewOfFile((HANDLE)mapping, FILE_MAP_READ, 0, 0, 0); }

static void iat_hook(const char *dll, const char *name, void *fn, void **saved, int on)
{
    void **slot = iat_slot(dll, name);
    if (on) {
        *saved = *slot;
        put_bytes(slot, &fn, sizeof fn);
    } else {
        put_bytes(slot, saved, sizeof *saved);
    }
}

static void fs_hooks(int on)
{
    static const char *const names[9] = {"FindFirstFileW", "FindClose",       "CreateFileW", "CreateFileMappingW",
                                         "MapViewOfFile",  "UnmapViewOfFile", "CloseHandle", "FindNextFileW",
                                         "ReadFile"};
    void *const fns[9] = {(void *)fake_FindFirstFileW,     (void *)fake_FindClose,     (void *)fake_CreateFileW,
                          (void *)fake_CreateFileMappingW, (void *)fake_MapViewOfFile, (void *)rec_unmap,
                          (void *)rec_close,               (void *)fake_FindNextFileW, (void *)fake_ReadFile};
    static void *saved[9];
    int k;
    if (on) g_nsearch = 0;
    for (k = 0; k < 9; ++k) iat_hook("KERNEL32.dll", names[k], fns[k], &saved[k], on);
}

/* A WAV file in memory, maybe broken in one of the ways the parser checks,
 * with room past its end: the parser walks up to twice the RIFF size. */
static uint8_t *fake_wav(int how)
{
    const int32_t samples = rnd_range(1, 3000), extra = how == 8 ? 0 : (int32_t)(rnd() % 3) * 12;
    const uint32_t size = 12 + 24 + (uint32_t)extra + 8 + 2u * (uint32_t)samples;
    uint8_t *f = (uint8_t *)calloc(1, 3 * size + 64);
    uint8_t *p = f;
    uint32_t v;
    int32_t i;
#define PUT32(x) (v = (uint32_t)(x), memcpy(p, &v, 4), p += 4)
#define PUT16(x) (p[0] = (uint8_t)(x), p[1] = (uint8_t)((x) >> 8), p += 2)
    PUT32(how == 1 ? 0x46464953u : 0x46464952u); /* "RIFF" */
    PUT32(size - 8);
    PUT32(how == 2 ? 0x45564158u : 0x45564157u); /* "WAVE" */
    PUT32(how == 3 ? 0x20746D67u : 0x20746D66u); /* "fmt " */
    PUT32(16);
    PUT16(how == 4 ? 3 : 1);                       /* PCM */
    PUT16(how == 5 ? 2 : 1);                       /* mono */
    PUT32(how == 6 ? 22050 : 11025);
    PUT32(22050);
    PUT16(2);
    PUT16(16);
    for (i = 0; i < extra / 12; ++i) { /* other chunks first */
        PUT32(0x5453494Cu);            /* "LIST" */
        PUT32(4);
        PUT32(rnd());
    }
    PUT32(how == 7 ? 0x61746165u : 0x61746164u); /* "data" */
    PUT32(2u * (uint32_t)samples);
    for (i = 0; i < samples; ++i) PUT16(rnd());
#undef PUT32
#undef PUT16
    return f;
}

/* beep01.wav, beep02.wav, ... in T:\SFX\, the last one missing. */
static void fake_folder(void)
{
    int i;
    for (i = 0; i < g_nfs; ++i) free(g_fs[i].data);
    g_nfs = (int)(rnd() % 6);
    for (i = 0; i < g_nfs; ++i) {
        const uint32_t r = rnd() % 16;
        _snwprintf_s(g_fs[i].name, 64, _TRUNCATE, L"T:\\SFX\\beep%02d.wav", i + 1);
        g_fs[i].dir = r == 12;
        g_fs[i].attributes = 0;
        g_fs[i].fail = r == 13 ? 1 : r == 14 ? 2 : r == 15 ? 3 : 0;
        g_fs[i].data = fake_wav(r < 9 ? (int)r : 0);
    }
}

static int same_buffer(const oo_buffer *a, const oo_buffer *b)
{
    if (!a || !b) return !a && !b;
    return a->step == b->step && a->elem == b->elem && a->bytes == b->bytes && !a->data == !b->data;
}

/* Everything but the addresses of the memory each side allocated. */
static int same_effects(const oo_effects *a, const oo_effects *b, int contents)
{
    const oo_sfx_source *s = &a->source, *t = &b->source;
    int32_t k;
    if (s->effects != t->effects || s->count != t->count || s->pos != t->pos) return 0;
    if (!same_buffer(s->samples_buf, t->samples_buf) || !same_buffer(s->lengths_buf, t->lengths_buf) ||
        !same_buffer(s->queue_buf, t->queue_buf) || !same_buffer(a->files_buf, b->files_buf) ||
        !same_buffer(a->maps_buf, b->maps_buf) || !same_buffer(a->views_buf, b->views_buf) ||
        !same_buffer(a->beep_buf, b->beep_buf) || !same_buffer(a->silence_buf, b->silence_buf))
        return 0;
    if (memcmp(a->filters, b->filters, sizeof a->filters)) return 0;
    if (!contents) return 1;
    for (k = 0; k < s->effects; ++k) {
        if (a->files[k] != b->files[k] || a->maps[k] != b->maps[k] || a->views[k] != b->views[k]) return 0;
        if (s->lengths[k] != t->lengths[k]) return 0;
        if (k >= 2 && s->samples[k] != t->samples[k]) return 0; /* inside the files, which both share */
    }
    if (s->effects >= 1 && (s->samples[0] != a->silence || t->samples[0] != b->silence ||
                            memcmp(a->silence, b->silence, 110 * 2)))
        return 0;
    if (s->effects >= 2 && (s->samples[1] != a->beep || t->samples[1] != b->beep || memcmp(a->beep, b->beep, 2205 * 2)))
        return 0;
    return 1;
}

static int same_events(void)
{
    int i;
    if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) return 0;
    for (i = 0; i < g_nev[0]; ++i)
        if (g_ev[0][i].kind != g_ev[1][i].kind || g_ev[0][i].value != g_ev[1][i].value) return 0;
    return 1;
}

typedef oo_effects *(__fastcall *effects_init_fn)(oo_effects *, void *);
typedef int16_t(__fastcall *effects_setup_fn)(oo_effects *, void *);

static void test_effects(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    wchar_t *folder = (wchar_t *)ORIG(0x2347FACA), saved_folder[262];
    long checks = 0, before = g_bad;
    char ctx[160];
    int r;

    memcpy(saved_folder, folder, sizeof saved_folder);
    wcscpy_s(folder, 262, L"T:\\");
    for (r = 0; r < rounds / 10 + 20; ++r) {
        const int p = (int)(rnd() % 3);
        oo_effects *a = (oo_effects *)malloc(sizeof *a), *b = (oo_effects *)malloc(sizeof *b);
        int16_t na, nb;
        uint32_t i;
        for (i = 0; i < sizeof *a; ++i) ((uint8_t *)a)[i] = ((uint8_t *)b)[i] = (uint8_t)rnd();
        fake_folder();
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "effects, round %d, %d files, precision %d", r, g_nfs,
                    (int)model_pcs[p]);
        checks++;
        if ((void *)((effects_init_fn)ORIG(0x23408310))(a, NULL) != a || oo_effects_init(b) != b)
            fail("constructor's result", ctx);
        if (!same_effects(a, b, 0)) fail("after construction", ctx);

        g_nev[0] = g_nev[1] = 0;
        fs_hooks(1);
        g_side = 0;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        na = ((effects_setup_fn)ORIG(0x234089C0))(a, NULL);
        g_side = 1;
        _control87(pcs[p], _MCW_PC);
        x87_set_pc(model_pcs[p]);
        nb = oo_effects_setup(b);
        fs_hooks(0);
        if (na != nb) fail("set-up's result", ctx);
        if (!same_effects(a, b, 1)) fail("after the set-up", ctx);
        if (!same_events()) fail("files opened and closed by the set-up", ctx);

        g_nev[0] = g_nev[1] = 0;
        fs_hooks(1);
        g_side = 0;
        ((this_fn)ORIG(0x234081A0))(a, NULL);
        g_side = 1;
        oo_effects_unload(b);
        fs_hooks(0);
        if (!same_effects(a, b, 0)) fail("after unloading", ctx);
        if (!same_events()) fail("files closed by the unload", ctx);
        /* the objects and their buffers stay: the original's heap is not the point here */
    }
    if (g_bad_flags) fail("the original's file flags differ from hybrid.c's", "effects");
    memcpy(folder, saved_folder, sizeof saved_folder);
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("sound effects' set-up: %ld objects compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- constructors: allocations recorded, the same blocks on both sides ---- */

/*
 * While a constructor runs, the original's operator new, malloc and
 * realloc hand out blocks from this program's heap, filled with 0xCD on
 * both sides, and free is recorded instead of done. Each block becomes a
 * node of the side's tree, so what was built is compared as in the
 * destructor test: node for node, addresses turned into node numbers, and
 * the same allocations and frees in the same order.
 */
enum { EV_ALLOC = 20, EV_REALLOC };

static int node_linear(int side, const void *p)
{
    int i;
    for (i = 0; i < g_ntn[side]; ++i)
        if (g_tn[side][i].p == p) return i;
    return -1;
}

static void *alloc_block(uint32_t size, int kind)
{
    const uint32_t theirs = size_in_original(size);
    uint8_t *p;
    if (foreign_thread()) return malloc(size ? size : 1); /* not a node of either side */
    record(kind, (void *)(uintptr_t)theirs);
    if (size > (64u << 20) || g_ntn[g_side] >= MAX_NODES) return NULL;
    /* slack past the end, as the runtime's heap has: TTSGetCharSet writes a
     * character more than it asked for when every one is taken */
    p = (uint8_t *)malloc(size + 16);
    if (!p) return NULL;
    memset(p, 0xCD, size);
    g_tn[g_side][g_ntn[g_side]].p = p;
    g_tn[g_side][g_ntn[g_side]].size = theirs;
    g_ntn[g_side]++;
    return p;
}
static void *__cdecl rec_new(uint32_t size) { return alloc_block(size, EV_ALLOC); }
static void *__cdecl rec_realloc(void *p, uint32_t size)
{
    const int n = node_linear(g_side, p);
    uint8_t *q;
    if (!size) {
        rec_free(p);
        return NULL;
    }
    q = (uint8_t *)alloc_block(size, EV_REALLOC);
    if (q && n >= 0) {
        memcpy(q, p, size < g_tn[g_side][n].size ? size : g_tn[g_side][n].size);
        record(EV_FREE, p); /* the old block is gone, as the runtime's realloc leaves it */
    }
    return q;
}

static void alloc_hooks(int on)
{
    static uint8_t saved[4][5];
    jump_hook(0x2342ABE2, (void *)rec_new, saved[0], on);     /* operator new */
    jump_hook(0x2342C7F9, (void *)rec_new, saved[1], on);     /* malloc */
    jump_hook(0x2342C516, (void *)rec_realloc, saved[2], on); /* realloc */
    jump_hook(0x2342C9DD, (void *)rec_free, saved[3], on);    /* free */
}

/* A voice list and language table the original's lookup accepts without
 * loading a file: two voices of language 7, both in use. Random settings. */
static oo_voice_entry *g_fake_voices;
static void fake_voice_list(int on)
{
    static uint8_t saved_list[0x224], saved_langs[8 + 140];
    static void *saved_lock;
    uint8_t *list = (uint8_t *)ORIG(0x2346E758), *langs = (uint8_t *)ORIG(0x234802E8);
    int k;
    if (!on) {
        memcpy(list, saved_list, sizeof saved_list);
        memcpy(langs, saved_langs, sizeof saved_langs);
        *(void **)ORIG(0x23483E34) = saved_lock;
        return;
    }
    memcpy(saved_list, list, sizeof saved_list);
    memcpy(saved_langs, langs, sizeof saved_langs);
    saved_lock = *(void **)ORIG(0x23483E34);
    *(int32_t *)langs = 1;        /* languages */
    *(int32_t *)(langs + 8) = 7;  /* the first one's id */
    g_fake_voices = (oo_voice_entry *)tnew(2 * sizeof(oo_voice_entry));
    for (k = 0; k < 2; ++k) {
        oo_voice_entry *v = &g_fake_voices[k];
        oo_voice_header *h = (oo_voice_header *)tnew(0x30C);
        v->lang = 7;
        v->users = 2 + (int32_t)(trnd() % 3); /* never released to nothing */
        v->file = (int32_t)(trnd() % 68);
        v->header = h;
        v->lang_data = tnew(1024); /* the text side points 700 bytes into it */
        h->encoding = (uint16_t)(1 + trnd() % 3);
        h->sample_rate = (uint16_t)(trnd() % 2 ? 16000 : 22050);
    }
    *(int32_t *)(list + 4) = 2;
    *(oo_voice_entry **)(list + 0x220) = g_fake_voices;
    *(void **)ORIG(0x23483E34) = NULL; /* no lock */
}

enum {
    C_SYNTH_INIT, C_SYNTH_RESET, C_RESET_POSITIONS, C_SET_VOICE, C_LIST_INIT, C_LIST_RESET, C_TRACKS_INIT,
    C_PART_RESET, C_PARAMS, C_SLOT_INIT, C_G722_ENC, C_TEXTS_INIT, C_GRAMMAR_INIT, C_PHONEME_INIT, C_PROSODY_INIT,
    C_QUEUE_INIT, C_QUEUE_RESET, C_SYMBOL_REFRESH, C_SYMBOL_RESET, C_SELECT_VOICE, C_SYM_BOUNDARY, C_SYM_BLANK,
    C_LIST_OPS, C_BUFFER_FREE, C_KINDS
};
static const char *const c_names[C_KINDS] = {"synth_init", "synth_reset", "synth_reset_positions", "synth_set_voice",
                                              "list_init", "list_reset", "tracks_init", "synth_part_reset", "params",
                                              "synth_slot_init", "g722_enc_init", "texts_init", "grammar_init",
                                              "phoneme_init", "prosody_init", "text_queue_init", "text_queue_reset",
                                              "symbol_refresh", "symbol_reset", "symbol_select_voice",
                                              "sym_boundary", "sym_blank", "list_ops", "buffer_free"};

typedef oo_synth *(__fastcall *synth_init_fn)(oo_synth *, void *, oo_channel_aux *, int32_t *, oo_sfx_source *,
                                              int32_t);
typedef void(__fastcall *set_voice_fn)(oo_synth *, void *, int32_t, int32_t, uint32_t, uint32_t);
typedef oo_list *(__fastcall *list_init_fn)(oo_list *, void *, uint32_t, int32_t, int32_t);
typedef void(__stdcall *params_defaults_fn)(int32_t *);
typedef void(__fastcall *params_copy_fn)(oo_channel_aux *, void *, int32_t *);
typedef void *(__fastcall *ret_this_fn)(void *, void *);

typedef struct cargs {
    void *obj, *aux, *slot;
    int32_t a, b, c;
    void **places; /* the channel's text side: voice, language data, + 700, header */
} cargs;

/* The places where a channel keeps its text side's voice entry, language
 * data, language data + 700 and voice header: empty, or a voice's. */
static void **tplaces(void)
{
    void **p = (void **)tnew(4 * sizeof(void *));
    *(int32_t *)&p[0] = one_in(2) ? -1 : (int32_t)(trnd() % 2);
    p[1] = one_in(2) ? NULL : tnew(1024);
    p[2] = traw();
    p[3] = one_in(2) ? NULL : tnew(0x30C);
    return p;
}

static const int g_class_size[5] = {0x60, 0x60, 0x60, 0x60, 0x58};

/* A text object of a class at random, its arrays not allocated yet. */
static oo_symbol *tsym_object(int cls)
{
    oo_symbol *o = (oo_symbol *)tnew((size_t)g_class_size[cls]);
    o->vtable = oo_global_vtable(cls);
    o->buf14 = oo_buffer_init((oo_buffer *)tnew(sizeof(oo_buffer)), 256, 20);
    o->buf18 = oo_buffer_init((oo_buffer *)tnew(sizeof(oo_buffer)), 256, 8);
    return o;
}

/* The objects a kind works on, the same on both sides. */
static cargs cbuild(int kind)
{
    cargs g;
    memset(&g, 0, sizeof g);
    g.a = (int32_t)trnd();
    g.b = (int32_t)trnd();
    g.c = (int32_t)trnd();
    switch (kind) {
    case C_SYNTH_INIT:
        g.obj = tnew(sizeof(oo_synth));
        g.aux = tnew(sizeof(oo_channel_aux));
        ((oo_channel_aux *)g.aux)->params[12] = (int32_t)(trnd() % 2); /* language: 0 is the fake one */
        ((oo_channel_aux *)g.aux)->params[7] = (int32_t)(trnd() % 3);
        g.slot = tnew(4);
        *(int32_t *)g.slot = -1;
        g.c = trnd() % 2 ? 22050 : (int32_t)(8000 + trnd() % 40000);
        break;
    case C_SYNTH_RESET:
    case C_RESET_POSITIONS: g.obj = tnew(sizeof(oo_synth)); break;
    case C_SET_VOICE: {
        oo_synth *s;
        while (!(s = tsynth())) {}
        s->aux = (oo_channel_aux *)tnew(sizeof(oo_channel_aux));
        s->voice_slot = (int32_t *)tnew(4);
        *s->voice_slot = trnd() % 2 ? -1 : (int32_t)(trnd() % 2);
        s->rate = trnd() % 2 ? 22050 : (int32_t)(8000 + trnd() % 40000);
        g.obj = s;
        g.a = (int32_t)(trnd() % 2);
        g.b = (int32_t)(trnd() % 3);
        break;
    }
    case C_LIST_INIT:
        g.obj = tnew(sizeof(oo_list));
        g.a = (int32_t)(trnd() % 12);
        g.b = (int32_t)(trnd() % 120);
        g.c = (int32_t)(trnd() % 9);
        break;
    case C_LIST_RESET: {
        oo_list *l = (oo_list *)tnew(sizeof(oo_list));
        uint32_t i;
        l->items_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
        l->flags_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
        l->items_buf->data = NULL;
        l->items_buf->step = 4u * (1 + trnd() % 8);
        l->items_buf->elem = 4;
        l->items_buf->bytes = 0;
        l->flags_buf->data = NULL;
        l->flags_buf->step = 1 + trnd() % 8;
        l->flags_buf->elem = 1;
        l->flags_buf->bytes = 0;
        l->count = trnd() % 12;
        l->initial = trnd() % 12;
        l->items = (void **)tnew(sizeof(void *) * (l->count + 1));
        for (i = 0; i < l->count; ++i) l->items[i] = tmaybe(8);
        g.obj = l;
        break;
    }
    case C_TRACKS_INIT: g.obj = tnew(sizeof(oo_tracks)); break;
    case C_PART_RESET: {
        oo_synth_part *p = (oo_synth_part *)tnew(sizeof(oo_synth_part));
        p->buf10 = (oo_buffer *)tnew(sizeof(oo_buffer));
        p->buf18 = (oo_buffer *)tnew(sizeof(oo_buffer));
        p->buf20 = (oo_buffer *)tnew(sizeof(oo_buffer));
        p->buf34 = (oo_buffer *)tnew(sizeof(oo_buffer));
        oo_buffer_init(p->buf10, 20, 2);
        oo_buffer_init(p->buf18, 20, 2);
        oo_buffer_init(p->buf20, 20, 4);
        oo_buffer_init(p->buf34, 20, 16);
        g.obj = p;
        break;
    }
    case C_PARAMS:
        g.obj = tnew(20 * 4);
        g.aux = tnew(sizeof(oo_channel_aux));
        break;
    case C_SLOT_INIT: g.obj = tnew(sizeof(oo_synth_slot)); break;
    case C_G722_ENC: g.obj = tnew(sizeof(oo_g722_enc)); break;
    case C_TEXTS_INIT:
    case C_QUEUE_INIT:
        g.obj = tnew(kind == C_QUEUE_INIT ? sizeof(oo_text_queue) : 0x60);
        g.aux = one_in(4) ? NULL : tnew(sizeof(oo_channel_aux));
        if (g.aux) {
            ((oo_channel_aux *)g.aux)->params[12] = (int32_t)(trnd() % 2); /* language: 0 is the fake one */
            ((oo_channel_aux *)g.aux)->params[7] = (int32_t)(trnd() % 3);
        }
        g.places = tplaces();
        break;
    case C_GRAMMAR_INIT:
    case C_PHONEME_INIT:
    case C_PROSODY_INIT:
        g.obj = tnew(kind == C_PROSODY_INIT ? 0x58 : 0x60);
        g.places = tplaces();
        break;
    case C_QUEUE_RESET: {
        static const int cls[13] = {1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 3, 2, 4};
        oo_text_queue *q = (oo_text_queue *)tnew(sizeof(oo_text_queue));
        int k;
        for (k = 0; k < 13; ++k) q->stage[k] = tsym_object(cls[k]);
        g.obj = q;
        break;
    }
    case C_SYMBOL_REFRESH:
    case C_SYMBOL_RESET: {
        oo_symbol *o = tsym_object((int)(trnd() % 5));
        if (kind == C_SYMBOL_RESET || one_in(4)) {
            o->buf14->data = tnew(256 * 20);
            o->buf14->bytes = 256 * 20;
            o->syms = (oo_sym *)o->buf14->data;
        }
        g.obj = o;
        break;
    }
    case C_SELECT_VOICE: {
        oo_symbol *o = tsym_object(1);
        g.places = tplaces();
        o->voice = (int32_t *)&g.places[0];
        o->lang = &g.places[1];
        o->lang700 = &g.places[2];
        o->header = (oo_voice_header **)&g.places[3];
        g.obj = o;
        g.a = (int32_t)(trnd() % 3) - 1;
        g.b = (int32_t)(trnd() % 3);
        break;
    }
    case C_SYM_BOUNDARY: g.obj = tnew(20); break;
    case C_LIST_OPS: { /* a list as oo_list_init leaves it, its blocks nodes of the tree */
        oo_list *l = (oo_list *)tnew(sizeof(oo_list));
        uint32_t i;
        l->item_count = 1 + (int32_t)(trnd() % 5);
        l->item_size = 1 + (int32_t)(trnd() % 12);
        l->initial = 1 + trnd() % 4;
        l->count = l->initial;
        l->items_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
        l->flags_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
        l->items_buf->step = l->initial * 4;
        l->items_buf->elem = 4;
        l->items_buf->bytes = l->count * 4;
        l->items_buf->data = tnew(l->count * 4);
        l->flags_buf->step = l->initial;
        l->flags_buf->elem = 1;
        l->flags_buf->bytes = l->count;
        l->flags_buf->data = tnew(l->count);
        l->items = (void **)l->items_buf->data;
        l->flags = (uint8_t *)l->flags_buf->data;
        for (i = 0; i < l->count; ++i) {
            l->items[i] = tnew((size_t)(l->item_count * l->item_size));
            l->flags[i] = 0;
        }
        l->rd_item = l->wr_item = l->rd_pos = l->wr_pos = 0;
        l->busy = 0;
        g.obj = l;
        g.slot = tnew(4096); /* what was read */
        break;
    }
    case C_BUFFER_FREE: {
        oo_buffer *b = (oo_buffer *)tnew(sizeof(oo_buffer));
        b->data = tmaybe(8);
        g.obj = b;
        break;
    }
    case C_SYM_BLANK:
        g.obj = tnew(20);
        g.aux = tnew(8);
        break;
    }
    return g;
}

typedef void *(__fastcall *text_init_fn)(void *, void *, oo_channel_aux *, int32_t *, void **, void **,
                                         oo_voice_header **);
typedef void *(__fastcall *stage_init_fn)(void *, void *, int32_t *, void **, void **, oo_voice_header **);
typedef void(__fastcall *select_voice_fn)(void *, void *, int32_t, int32_t);
typedef void *(__cdecl *sym_fn)(void *);
typedef uint32_t(__fastcall *list_io_fn)(void *, void *, void *);
typedef uint32_t(__fastcall *list_step_fn)(void *, void *);

/* A random sequence of the list's queue operations, the same on both
 * sides: what is read goes to `out`, the results too. */
static void list_ops(oo_list *l, uint8_t *out, uint32_t seed, int side)
{
    uint8_t in[16];
    int k, j, at = 0;
    for (k = 0; k < 60 && at + 16 + 1 < 4096; ++k) {
        uint32_t op, r;
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        op = seed % 20;
        if (op < 9) { /* push */
            for (j = 0; j < 16; ++j) in[j] = (uint8_t)(seed >> (j % 4 * 8)) ^ (uint8_t)j;
            if (side) oo_list_push(l, in);
            else ((list_io_fn)ORIG(0x234218F0))(l, NULL, in);
            continue;
        }
        if (op < 14) r = side ? oo_list_get(l, out + at) : (uint8_t)((list_io_fn)ORIG(0x234218D0))(l, NULL, out + at);
        else if (op < 18) r = side ? oo_list_peek(l, out + at) : (uint8_t)((list_io_fn)ORIG(0x234217F0))(l, NULL, out + at);
        else r = side ? oo_list_advance(l) : (uint8_t)((list_step_fn)ORIG(0x23421850))(l, NULL);
        at += 16;
        out[at++] = (uint8_t)r;
    }
}
typedef void *(__cdecl *sym_blank_fn)(void *, const void *);

static void *crun(int kind, const cargs *g, int side)
{
    switch (kind) {
    case C_SYNTH_INIT:
        return side ? (void *)oo_synth_init((oo_synth *)g->obj, (oo_channel_aux *)g->aux, (int32_t *)g->slot,
                                            (oo_sfx_source *)(uintptr_t)(uint32_t)g->b, g->c)
                    : (void *)((synth_init_fn)ORIG(0x234147D0))((oo_synth *)g->obj, NULL, (oo_channel_aux *)g->aux,
                                                                 (int32_t *)g->slot,
                                                                 (oo_sfx_source *)(uintptr_t)(uint32_t)g->b, g->c);
    case C_SYNTH_RESET:
        return side ? (void *)(intptr_t)oo_synth_reset((oo_synth *)g->obj)
                    : (void *)(intptr_t)((int32_t(__fastcall *)(void *, void *))ORIG(0x23412C30))(g->obj, NULL);
    case C_RESET_POSITIONS:
        return side ? (void *)oo_synth_reset_positions((oo_synth *)g->obj) : ((ret_this_fn)ORIG(0x23412D50))(g->obj, NULL);
    case C_SET_VOICE: {
        /* the original is given whole words with random upper bytes and tests the low byte */
        const uint32_t pitch = (uint32_t)g->c & 0xFFFFFF01u, scale = ((uint32_t)g->c >> 8) & 0xFFFFFF01u;
        if (side)
            oo_synth_set_voice((oo_synth *)g->obj, g->a, g->b, (uint8_t)pitch, (uint8_t)scale);
        else
            ((set_voice_fn)ORIG(0x23413310))((oo_synth *)g->obj, NULL, g->a, g->b, pitch, scale);
        return NULL;
    }
    case C_LIST_INIT:
        return side ? (void *)oo_list_init((oo_list *)g->obj, (uint32_t)g->a, g->b, g->c)
                    : (void *)((list_init_fn)ORIG(0x234215A0))((oo_list *)g->obj, NULL, (uint32_t)g->a, g->b, g->c);
    case C_LIST_RESET:
        if (side) oo_list_reset((oo_list *)g->obj);
        else ((this_fn)ORIG(0x23421680))(g->obj, NULL);
        return NULL;
    case C_TRACKS_INIT:
        return side ? (void *)oo_tracks_init((oo_tracks *)g->obj) : ((ret_this_fn)ORIG(0x23412400))(g->obj, NULL);
    case C_PART_RESET:
        return side ? (void *)(intptr_t)oo_synth_part_reset((oo_synth_part *)g->obj)
                    : (void *)(intptr_t)((int32_t(__fastcall *)(void *, void *))ORIG(0x23410D40))(g->obj, NULL);
    case C_PARAMS:
        if (side) {
            oo_params_defaults((int32_t *)g->obj);
            oo_params_copy((oo_channel_aux *)g->aux, (int32_t *)g->obj + 0);
            oo_params_defaults((int32_t *)g->obj);
        } else {
            ((params_defaults_fn)ORIG(0x2340D610))((int32_t *)g->obj);
            ((params_copy_fn)ORIG(0x2340D640))((oo_channel_aux *)g->aux, NULL, (int32_t *)g->obj);
            ((params_defaults_fn)ORIG(0x2340D610))((int32_t *)g->obj);
        }
        return NULL;
    case C_SLOT_INIT:
        return side ? (void *)oo_synth_slot_init((oo_synth_slot *)g->obj) : ((ret_this_fn)ORIG(0x23417DD0))(g->obj, NULL);
    case C_G722_ENC:
        if (side) oo_g722_enc_init((oo_g722_enc *)g->obj);
        else ((ret_this_fn)ORIG(0x23409610))(g->obj, NULL);
        return NULL;
    case C_TEXTS_INIT:
    case C_QUEUE_INIT: {
        int32_t *voice = (int32_t *)&g->places[0];
        void **lang = &g->places[1], **lang700 = &g->places[2];
        oo_voice_header **header = (oo_voice_header **)&g->places[3];
        oo_channel_aux *aux = (oo_channel_aux *)g->aux;
        if (kind == C_TEXTS_INIT)
            return side ? (void *)oo_texts_init((oo_symbol *)g->obj, aux, voice, lang, lang700, header)
                        : ((text_init_fn)ORIG(0x23419720))(g->obj, NULL, aux, voice, lang, lang700, header);
        return side ? (void *)oo_text_queue_init((oo_text_queue *)g->obj, aux, voice, lang, lang700, header)
                    : ((text_init_fn)ORIG(0x2341F0E0))(g->obj, NULL, aux, voice, lang, lang700, header);
    }
    case C_GRAMMAR_INIT:
    case C_PHONEME_INIT:
    case C_PROSODY_INIT: {
        static const uint32_t va[3] = {0x23419FC0, 0x2341A150, 0x2341A3E0};
        int32_t *voice = (int32_t *)&g->places[0];
        void **lang = &g->places[1], **lang700 = &g->places[2];
        oo_voice_header **header = (oo_voice_header **)&g->places[3];
        oo_symbol *o = (oo_symbol *)g->obj;
        if (!side) return ((stage_init_fn)ORIG(va[kind - C_GRAMMAR_INIT]))(o, NULL, voice, lang, lang700, header);
        if (kind == C_GRAMMAR_INIT) return oo_grammar_init(o, voice, lang, lang700, header);
        if (kind == C_PHONEME_INIT) return oo_phoneme_init(o, voice, lang, lang700, header);
        return oo_prosody_init(o, voice, lang, lang700, header);
    }
    case C_QUEUE_RESET:
        if (side) oo_text_queue_reset((oo_text_queue *)g->obj);
        else ((this_fn)ORIG(0x2341EBD0))(g->obj, NULL);
        return NULL;
    case C_SYMBOL_REFRESH:
        if (side) oo_symbol_refresh((oo_symbol *)g->obj);
        else ((this_fn)ORIG(0x23417E90))(g->obj, NULL);
        return NULL;
    case C_SYMBOL_RESET: /* the original through its method table, as its callers do */
        if (side) oo_symbol_reset((oo_symbol *)g->obj);
        else ((this_fn)(*(void *const *const *)g->obj)[2])(g->obj, NULL);
        return NULL;
    case C_SELECT_VOICE:
        if (side) oo_symbol_select_voice((oo_symbol *)g->obj, g->a, g->b);
        else ((select_voice_fn)ORIG(0x23417E00))(g->obj, NULL, g->a, g->b);
        return NULL;
    case C_SYM_BOUNDARY:
        return side ? (void *)oo_sym_boundary((oo_sym *)g->obj) : ((sym_fn)ORIG(0x23421AB0))(g->obj);
    case C_LIST_OPS: list_ops((oo_list *)g->obj, (uint8_t *)g->slot, (uint32_t)g->a | 1, side); return NULL;
    case C_BUFFER_FREE:
        if (side) oo_buffer_free((oo_buffer *)g->obj);
        else ((this_fn)ORIG(0x23421570))(g->obj, NULL);
        return NULL;
    case C_SYM_BLANK:
        return side ? (void *)oo_sym_blank((oo_sym *)g->obj, (const uint16_t *)g->aux)
                    : ((sym_blank_fn)ORIG(0x23421AE0))(g->obj, g->aux);
    }
    return NULL;
}

static void test_constructors(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r, side, i;

    for (kind = 0; kind < C_KINDS; ++kind) {
        const int n = kind <= C_SET_VOICE || kind == C_QUEUE_INIT ? rounds / 20 + 10 : rounds / 4 + 20;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            const int p = (int)(rnd() % 3), voices = (int)(rnd() % 2);
            void *ret[2];
            int32_t slot_value[2] = {0, 0};
            for (side = 0; side < 2; ++side) {
                cargs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                if (voices) fake_voice_list(1);
                g = cbuild(kind);
                _control87(pcs[p], _MCW_PC);
                x87_set_pc(model_pcs[p]);
                alloc_hooks(1);
                ret[side] = crun(kind, &g, side);
                alloc_hooks(0);
                if (g.slot) slot_value[side] = *(int32_t *)g.slot;
                if (kind == C_SET_VOICE) slot_value[side] = *((oo_synth *)g.obj)->voice_slot;
                if (voices) fake_voice_list(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, voices %d, precision %d", c_names[kind],
                        r, seed, voices, (int)model_pcs[p]);
            if (!same_value((uintptr_t)ret[0], (uintptr_t)ret[1])) fail("result", ctx);
            if (slot_value[0] != slot_value[1]) fail("the voice's entry", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of allocations and frees", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("allocations and frees", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE,
                                "%s, round %d, seed %08x, voices %d, node %d of %u bytes, at +0x%X: %08X / %08X",
                                c_names[kind], r, seed, voices, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at,
                                g_diff_a, g_diff_b);
                    fail("what was built", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("constructors: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the text classes' methods ---- */

/* A character table of n sorted characters, its entries a node. */
static void tchar_table(oo_char_table *t)
{
    uint32_t n = 5 + trnd() % 30, i;
    uint8_t *e = (uint8_t *)tnew(6 * n);
    uint16_t c = (uint16_t)(trnd() % 8);
    for (i = 0; i < n; ++i) {
        uint16_t mapped = (uint16_t)(one_in(3) ? 32 : 'a' + trnd() % 3), flags = (uint16_t)trnd();
        c = (uint16_t)(c + 1 + trnd() % 12);
        if (i == n / 2) c = (uint16_t)(c < 32 ? 32 : c); /* most tables have the space */
        e[6 * i] = (uint8_t)c;
        e[6 * i + 1] = (uint8_t)(c >> 8);
        e[6 * i + 2] = (uint8_t)mapped;
        e[6 * i + 3] = (uint8_t)(mapped >> 8);
        e[6 * i + 4] = (uint8_t)flags;
        e[6 * i + 5] = (uint8_t)(flags >> 8);
    }
    t->f00 = (uint16_t)(trnd() % 3);
    t->count = one_in(10) ? 0 : n;
    t->entries = e;
}

/* A rule table whose first index gives classes: keys, offsets, and lists
 * of strings (a first word, strings ending in 0, an empty one last). */
static oo_rule_table *trules(void)
{
    static const uint16_t keys[6] = {0xE720, 0xE723, 0xE730, 'k', 'Q', 0xE75E};
    oo_rule_table *t = (oo_rule_table *)tnew(sizeof(oo_rule_table));
    const uint32_t n = 1 + trnd() % 6;
    uint16_t *data = (uint16_t *)tnew(2 * 200), *k = (uint16_t *)tnew(2 * n);
    uint32_t *w = (uint32_t *)tnew(4 * n), i, at = 0;
    for (i = 0; i < n; ++i) {
        uint32_t s, strings = trnd() % 4;
        k[i] = keys[(i + trnd()) % 6];
        w[i] = 2 * at;
        data[at++] = 0; /* what a string matched backwards stops at */
        for (s = 0; s < strings; ++s) {
            uint32_t len = 1 + trnd() % 3, j;
            for (j = 0; j < len; ++j) data[at++] = (uint16_t)(one_in(4) ? 32 : 'a' + trnd() % 3);
            data[at++] = 0;
        }
        data[at++] = 0;
    }
    while (at < 200) data[at++] = 0;
    t->f00 = (int32_t)(one_in(2) ? 0x10000u | (trnd() & 0xFFFF) : trnd());
    t->count0 = (int32_t)n;
    t->keys0 = (const uint8_t *)k;
    t->words0 = (const uint8_t *)w;
    t->after0 = (const uint8_t *)data;
    return t;
}

/* Symbols for the tests: two boundaries at each end, random ones between. */
#define TSYMS 48
static oo_sym *tsyms(void)
{
    static const uint16_t flag_set[16] = {0x01,  0x02,  0x04,  0x08,  0x20,  0x40,  0x80,   0x100,
                                          0x200, 0x400, 0x800, 0x850, 0x780, 0x2,   0x8000, 0xC000};
    oo_sym *s = (oo_sym *)tnew(TSYMS * sizeof(oo_sym));
    int i;
    for (i = 0; i < TSYMS; ++i) {
        if (i < 2 || i >= TSYMS - 2) {
            oo_sym_boundary(&s[i]);
            continue;
        }
        s[i].code2 = (uint16_t)(one_in(6) ? 32 : one_in(8) ? 10 : one_in(8) ? 0 : one_in(5) ? '0' + trnd() % 3
                                                                                           : 'a' + trnd() % 3);
        s[i].flags = one_in(5) ? 0 : (uint16_t)(flag_set[trnd() % 16] | (one_in(3) ? flag_set[trnd() % 16] : 0));
        if (one_in(6)) s[i].flags = (uint16_t)(0x850 | trnd() % 4);
    }
    return s;
}

/* A text object of a class, ready to run: symbols in a buffer of 256,
 * cursors inside, a rule table, the channel's places, parameters for
 * TEXTS, character tables. */
static oo_symbol *tclass_object(int cls, int full)
{
    oo_symbol *o = (oo_symbol *)tnew((size_t)g_class_size[cls]);
    oo_language_data *d = (oo_language_data *)tnew(sizeof(oo_language_data));
    void **places = tplaces();
    oo_sym *s = tsyms();
    int k;
    o->vtable = oo_global_vtable(cls);
    o->buf14 = (oo_buffer *)tnew(sizeof(oo_buffer));
    o->buf14->step = 256 * 20;
    o->buf14->elem = 20;
    o->buf14->bytes = full ? 256 * 20 : TSYMS * 20;
    o->buf14->data = full ? tnew(256 * 20) : s;
    if (full) memcpy(o->buf14->data, s, TSYMS * sizeof(oo_sym));
    o->buf18 = oo_buffer_init((oo_buffer *)tnew(sizeof(oo_buffer)), 256, 8);
    o->syms = (oo_sym *)o->buf14->data;
    o->cur = o->syms + 2 + trnd() % (TSYMS - 4);
    o->end = o->syms + 2 + trnd() % (TSYMS - 4);
    if (cls != OO_CLASS_PROSODY) {
        o->f58 = o->syms + trnd() % TSYMS;
        o->f5C = o->syms + trnd() % TSYMS;
    }
    o->reserved = (int32_t)(trnd() % 100);
    o->rules = trules();
    o->params = cls == OO_CLASS_TEXTS && !one_in(5) ? (int32_t *)tnew(20 * 4) : NULL;
    if (o->params) {
        o->params[2] = (int32_t)(trnd() % 32);
        o->params[3] = (int32_t)(trnd() % 9);
        o->params[19] = (int32_t)(trnd() % 3) - 1;
    }
    for (k = 0; k < 12; ++k) {
        if (k < 4) tchar_table(&d->chars[k]);
    }
    places[1] = d;
    places[2] = d->chars;
    o->lang = &places[1];
    o->lang700 = &places[2];
    o->kind = cls == OO_CLASS_TEXTS ? 0 : cls == OO_CLASS_PHONEME ? 1 : cls == OO_CLASS_PROSODY ? 2 : 3;
    o->letter = (uint16_t)(one_in(2) ? 'a' + trnd() % 3 : trnd());
    if (one_in(3) && d->chars[3].count) { /* a letter in DFGR, for skimming */
        const uint8_t *e = d->chars[3].entries + 6 * (trnd() % d->chars[3].count);
        o->letter = (uint16_t)(e[0] | e[1] << 8);
    }
    return o;
}

enum {
    T_MATCH, T_AT_FLAGLESS, T_SKIM, T_ROOM, T_TERMINATE, T_ADD_CHARS, T_TAKE, T_COPY, T_CHAR_SEARCH, T_FROM_CHAR, T_KINDS
};
static const char *const t_names[T_KINDS] = {"match", "at_flagless", "skim", "room", "terminate", "add_chars",
                                             "take", "copy", "char_search", "sym_from_char"};

typedef struct targs {
    oo_symbol *o, *from;
    oo_sym **cursor;
    uint32_t code;
    int32_t step, a, b, c;
    uint8_t *chars;
    oo_char_table *table;
} targs;

static targs tclass_build(int kind)
{
    static const uint16_t codes[20] = {0xE720, 0xE721, 0xE723, 0xE724, 0xE72A, 0xE72B, 0xE72E,
                                       0xE72F, 0xE73A, 0xE73C, 0xE73F, 0xE75E, 0xE77E, 0xE730,
                                       'k',    'Q',    'a',    'B',    '1',    0x0135};
    targs g;
    const int cls = 1 + (int)(trnd() % 4);
    memset(&g, 0, sizeof g);
    g.o = tclass_object(cls, kind == T_ROOM || kind == T_TAKE || kind == T_COPY || kind == T_ADD_CHARS ||
                                 kind == T_TERMINATE);
    g.cursor = (oo_sym **)tnew(sizeof(oo_sym *));
    *g.cursor = g.o->syms + 2 + trnd() % (TSYMS - 4);
    g.code = codes[trnd() % 20] | (one_in(4) ? trnd() & 0xFFFF0000u : 0);
    g.step = one_in(3) ? -1 : 1;
    if (one_in(6)) g.step = (int32_t)((uint32_t)g.step & 0xFFFF) | (int32_t)(trnd() & 0x7FFF0000u); /* high bits */
    g.a = (int32_t)(trnd() % 2);
    g.b = (int32_t)trnd();
    g.c = (int32_t)trnd();
    switch (kind) {
    case T_ROOM:
        g.a = (int32_t)(trnd() % 400);
        if (one_in(8)) { /* no memory yet and too much asked: the array starts again */
            g.a = 0x4000000;
            g.o->buf14->data = NULL;
            g.o->buf14->bytes = 0;
        }
        break;
    case T_ADD_CHARS: {
        int i;
        g.chars = (uint8_t *)tnew(16);
        for (i = 0; i < 16; ++i) g.chars[i] = (uint8_t)(one_in(6) ? 10 : one_in(3) ? 32 : trnd());
        g.a = (int32_t)(trnd() % 12) | (one_in(4) ? (int32_t)(trnd() & 0x7FFF0000u) : 0);
        g.o->end = g.o->syms + 2 + trnd() % 20;
        break;
    }
    case T_TERMINATE: g.o->end = g.o->syms + 2 + trnd() % 20; break;
    case T_TAKE:
    case T_COPY:
        g.from = tclass_object(1 + (int)(trnd() % 4), 1);
        g.from->kind = one_in(2) ? 0 : g.from->kind;
        g.from->cur = g.from->syms + 2 + trnd() % (TSYMS - 8);
        g.o->end = g.o->syms + 2 + trnd() % 20;
        g.o->acc_flags = (uint16_t)trnd();
        g.o->acc_count = (uint16_t)(one_in(2) ? 0 : trnd());
        g.a = 1 + (int32_t)(trnd() % 3);
        break;
    case T_CHAR_SEARCH:
    case T_FROM_CHAR: {
        oo_language_data *d = (oo_language_data *)*g.o->lang;
        g.table = &d->chars[trnd() % 4];
        g.code = one_in(3) && g.table->count ? (uint32_t)(g.table->entries[6 * (trnd() % g.table->count)] |
                                                          g.table->entries[6 * (trnd() % g.table->count) + 1] << 8)
                                             : one_in(4) ? 10 : trnd() % 300;
        break;
    }
    case T_SKIM: /* a letter of DFGR: the original reads past the table for another */
        if (((oo_language_data *)*g.o->lang)->chars[3].count) {
            const oo_char_table *t = &((oo_language_data *)*g.o->lang)->chars[3];
            const uint8_t *e = t->entries + 6 * (trnd() % t->count);
            g.o->letter = (uint16_t)(e[0] | e[1] << 8);
        }
        if (!one_in(4)) {
            g.o->vtable = oo_global_vtable(OO_CLASS_TEXTS);
            g.o->kind = 0;
        }
        break;
    default: break;
    }
    return g;
}

typedef int32_t(__fastcall *m_match_fn)(void *, void *, oo_sym **, uint32_t, int32_t);
typedef uint32_t(__fastcall *m_noarg_fn)(void *, void *);
typedef uint32_t(__fastcall *m_arg_fn)(void *, void *, int32_t);
typedef void(__fastcall *m_term_fn)(void *, void *, int32_t, int32_t);
typedef int32_t(__fastcall *m_add_fn)(void *, void *, const uint8_t *, uint32_t, int32_t, int32_t, int32_t, uint32_t);
typedef void(__fastcall *m_take_fn)(void *, void *, void *);
typedef void(__fastcall *m_copy_fn)(void *, void *, void *, int32_t);
typedef int32_t(__cdecl *char_search_fn)(uint32_t, const uint8_t *, uint32_t);
typedef void(__cdecl *from_char_fn)(void *, uint32_t, const void *);

/* The original's method through the object's own table. */
static void *method(const oo_symbol *o, int k) { return (*(void *const *const *)o)[k]; }

static uintptr_t tclass_run(int kind, const targs *g, int side)
{
    oo_symbol *o = g->o;
    switch (kind) {
    case T_MATCH:
        return (uint32_t)(side ? oo_symbol_match(o, g->cursor, g->code, g->step)
                               : ((m_match_fn)method(o, 1))(o, NULL, g->cursor, g->code, g->step));
    case T_AT_FLAGLESS:
        return side ? (uint32_t)oo_symbol_at_flagless(o) : (uint16_t)((m_noarg_fn)method(o, 0))(o, NULL);
    case T_SKIM:
        return side ? oo_symbol_skim(o, g->a) : (uint8_t)((m_arg_fn)method(o, 3))(o, NULL, g->a);
    case T_ROOM: return side ? oo_symbol_room(o, g->a) : (uint8_t)((m_arg_fn)method(o, 4))(o, NULL, g->a);
    case T_TERMINATE:
        if (side) oo_symbol_terminate(o, g->b, g->c);
        else ((m_term_fn)method(o, 5))(o, NULL, g->b, g->c);
        return 0;
    case T_ADD_CHARS:
        return side ? (uint16_t)oo_symbol_add_chars(o, g->chars, (uint32_t)g->b, g->c, g->b >> 8, g->c >> 8,
                                                    (uint32_t)g->a)
                    : (uint16_t)((m_add_fn)method(o, 6))(o, NULL, g->chars, (uint32_t)g->b, g->c, g->b >> 8,
                                                          g->c >> 8, (uint32_t)g->a);
    case T_TAKE:
        if (side) oo_symbol_take(o, g->from);
        else ((m_take_fn)method(o, 7))(o, NULL, g->from);
        return 0;
    case T_COPY:
        if (side) oo_symbol_copy(o, g->from, g->a);
        else ((m_copy_fn)ORIG(0x234181A0))(o, NULL, g->from, g->a);
        return 0;
    case T_CHAR_SEARCH:
        return (uint32_t)(side ? oo_char_search((uint16_t)g->code, g->table->entries, g->table->count)
                               : ((char_search_fn)ORIG(0x23419290))(g->code, g->table->entries, g->table->count));
    case T_FROM_CHAR:
        if (side) oo_sym_from_char(*g->cursor, (uint16_t)g->code, g->table);
        else ((from_char_fn)ORIG(0x23419660))(*g->cursor, g->code, g->table);
        return 0;
    }
    return 0;
}

static void test_text_classes(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    for (kind = 0; kind < T_KINDS; ++kind) {
        const int n = kind == T_MATCH ? rounds * 4 + 200 : rounds + 50;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            uintptr_t ret[2] = {0, 0};
            for (side = 0; side < 2; ++side) {
                targs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                g = tclass_build(kind);
                alloc_hooks(1);
                ret[side] = tclass_run(kind, &g, side);
                alloc_hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", t_names[kind], r, seed);
            if (!same_value(ret[0], ret[1])) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of allocations and frees", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("allocations and frees", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                t_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("text classes: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the rule interpreter's helpers ---- */

typedef int32_t(__cdecl *key_search_fn)(const uint16_t *, uint32_t, int32_t);
typedef int32_t(__cdecl *sym_match_fn)(const void *, const uint16_t *, int32_t);
typedef void *(__cdecl *rule_split_fn)(const uint16_t *, void *);
typedef uint32_t(__cdecl *clause_end_fn)(uint32_t);
typedef const uint16_t *(__cdecl *wcs_fn)(const uint16_t *);
typedef int32_t(__fastcall *find_key_fn)(const void *, void *, uint32_t);

static void test_text_helpers(int rounds)
{
    static uint16_t keys[64], str[80], rule[256];
    static oo_sym syms[96];
    long checks = 0, before = g_bad;
    char ctx[120];
    int r, i;

    for (i = 0; i < 65536; ++i) { /* every character */
        checks++;
        if ((uint8_t)((clause_end_fn)ORIG(0x23417D60))((uint32_t)i | (rnd() & 0xFFFF0000u)) !=
            oo_is_clause_end((uint16_t)i))
            fail("is_clause_end", "");
    }
    for (r = 0; r < rounds * 20 + 200; ++r) {
        /* the key search: sorted keys, sometimes with repeats or out of order */
        const int32_t n = rnd_range(-2, 64);
        const uint16_t spread = (uint16_t)(1 + rnd() % 2000);
        uint16_t key;
        int32_t ra, rb, step, start, len;
        oo_rule_parts pa, pb;
        const void *qa, *qb;
        keys[0] = (uint16_t)(rnd() % 100);
        for (i = 1; i < 64; ++i) keys[i] = (uint16_t)(keys[i - 1] + (rnd() % 4 == 0 ? 0 : rnd() % spread));
        if (rnd() % 10 == 0) keys[rnd() % 64] = (uint16_t)rnd();
        key = rnd() % 2 && n > 0 ? keys[rnd() % (uint32_t)n] : (uint16_t)(rnd() % 3 ? rnd() % (uint32_t)(spread * 40) : rnd());
        ra = ((key_search_fn)ORIG(0x23421960))(keys, (uint32_t)key | (rnd() & 0xFFFF0000u), n);
        rb = oo_key_search(keys, key, n);
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "round %d, n %d, key %u", r, n, key);
        if (ra != rb) fail("key_search", ctx);

        /* matching a string against symbols, forwards and backwards */
        for (i = 0; i < 96; ++i) {
            syms[i].code = (uint16_t)rnd();
            syms[i].code2 = (uint16_t)('a' + rnd() % 3);
            syms[i].flags = (uint16_t)rnd();
        }
        /* a string between two zeros, matched forwards from its first
         * character or backwards from its last, as the callers do */
        len = rnd_range(0, 12);
        str[0] = 0;
        for (i = 1; i <= len; ++i) str[i] = rnd() % 4 == 0 ? 32 : (uint16_t)('a' + rnd() % 3);
        str[len + 1] = 0;
        step = rnd() % 3 == 0 ? -1 : 1;
        start = step < 0 ? 40 : 30;
        if (rnd() % 3) /* make it match */
            for (i = 0; i < len; ++i) {
                oo_sym *sy = &syms[start + i * step];
                const uint16_t c = step < 0 ? str[len - i] : str[1 + i];
                if (c == 32) sy->flags = (uint16_t)(sy->flags & ~0x80);
                else sy->code2 = c;
            }
        {
            const uint16_t *from = step < 0 ? str + (len ? len : 0) : str + 1;
            ra = ((sym_match_fn)ORIG(0x23421B70))(&syms[start], from, step);
            rb = oo_sym_match(&syms[start], from, step);
        }
        checks++;
        if (ra != rb) fail("sym_match", ctx);

        /* splitting a rule at its markers */
        len = 0;
        if (rnd() % 8 == 0) rule[len++] = 0xE7FF;
        for (i = 0; i < 2; ++i) {
            int32_t m = rnd_range(0, 6), c = rnd_range(0, 8), k;
            for (k = 0; k < m; ++k) rule[len++] = (uint16_t)(rnd() % 0xE800);
            rule[len++] = (uint16_t)(0xE800 + c);
            for (k = 0; k < c; ++k) rule[len++] = (uint16_t)rnd();
        }
        rule[len++] = 0xE800;
        memset(&pa, 0xCD, sizeof pa);
        memset(&pb, 0xCD, sizeof pb);
        qa = ((rule_split_fn)ORIG(0x23420970))(rule, &pa);
        qb = oo_rule_split(rule, &pb);
        checks++;
        if ((qa == NULL) != (qb == NULL) || memcmp(&pa, &pb, sizeof pa) != 0) fail("rule_split", ctx);

        /* the string helpers */
        len = rnd_range(0, 20);
        for (i = 0; i < len; ++i) str[10 + i] = (uint16_t)(1 + rnd() % 0xFFFF);
        str[10 + len] = 0;
        checks++;
        if (((wcs_fn)ORIG(0x23421A80))(str + 10) != oo_wcs_last(str + 10) ||
            ((wcs_fn)ORIG(0x23421AA0))(str + 10) != oo_wcs_after(str + 10))
            fail("wcs_last/after", ctx);

        /* the voice list by an entry's first word */
        {
            oo_voice_entry e[6];
            oo_voice_list list;
            uint32_t want;
            memset(e, 0, sizeof e);
            for (i = 0; i < 6; ++i) {
                e[i].f000 = (uint16_t)(rnd() % 3);
                e[i].lang = (int16_t)(rnd() % 3);
            }
            list.count = rnd_range(-1, 6);
            list.entries = e;
            want = rnd() % 2 ? oo_voice_entry_key(&e[rnd() % 6]) : rnd();
            checks++;
            if (((find_key_fn)ORIG(0x23424580))(&list, NULL, want) != oo_voice_list_find_key(&list, want))
                fail("voice_list_find_key", ctx);
        }
    }
    printf("text helpers: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- opening a channel ---- */

/* The channel's lock and the clock, recorded and fixed for the test. */
enum { EV_SEM_NEW = 30, EV_SEM_RELEASE };
static HANDLE WINAPI fake_CreateSemaphoreW(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG max, LPCWSTR name)
{
    record(EV_SEM_NEW, (void *)(uintptr_t)(initial * 16 + max + (sa ? 256 : 0) + (name ? 512 : 0)));
    return (HANDLE)(uintptr_t)0x9000;
}
static BOOL WINAPI fake_ReleaseSemaphore(HANDLE h, LONG count, LPLONG previous)
{
    record(EV_SEM_RELEASE, (void *)((uintptr_t)h + (uintptr_t)count * 16 + (previous ? 256 : 0)));
    return TRUE;
}
void *oo_plat_semaphore_new(void) { return fake_CreateSemaphoreW(NULL, 0, 1, NULL); }
int32_t oo_plat_semaphore_release(void *semaphore) { return fake_ReleaseSemaphore((HANDLE)semaphore, 1, NULL); }
static int64_t __cdecl fixed_time64(int64_t *t)
{
    if (t) *t = 1700000000;
    return 1700000000;
}

static void channel_hooks(int on)
{
    static void *saved[2];
    static uint8_t saved_time[5];
    iat_hook("KERNEL32.dll", "CreateSemaphoreW", (void *)fake_CreateSemaphoreW, &saved[0], on);
    iat_hook("KERNEL32.dll", "ReleaseSemaphore", (void *)fake_ReleaseSemaphore, &saved[1], on);
    jump_hook(0x2342C4AA, (void *)fixed_time64, saved_time, on); /* _time64 */
    fs_hooks(on);
    alloc_hooks(on);
}

typedef oo_channel *(__fastcall *channel_init_fn)(oo_channel *, void *, int32_t, int32_t);
typedef int32_t(__fastcall *set_method_fn)(oo_channel *, void *, int32_t, oo_audio_fn);

static uint32_t OO_STDCALL some_callback(uint32_t channel, int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks)
{
    (void)channel;
    (void)pcm;
    (void)n;
    (void)marks;
    (void)nmarks;
    return 0;
}

enum { H_INIT, H_CLEAR_OUTPUT, H_RELOAD_PARAMS, H_SET_METHOD, H_UNLOCK, H_KINDS };
static const char *const h_names[H_KINDS] = {"channel_init", "channel_clear_output", "synth_reload_params",
                                             "channel_set_method", "channel_unlock"};

static void test_channel(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static const int32_t rates[4] = {22050, 11025, 16000, 44100};
    static uint8_t freed[MAX_NODES];
    wchar_t *folder = (wchar_t *)ORIG(0x2347FACA), saved_folder[262];
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r, side, i;

    memcpy(saved_folder, folder, sizeof saved_folder);
    wcscpy_s(folder, 262, L"T:\\");
    for (kind = 0; kind < H_KINDS; ++kind) {
        const int n = kind == H_INIT ? rounds / 50 + 6 : rounds / 4 + 20;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            const int p = (int)(rnd() % 3), voices = (int)(rnd() % 2);
            const int32_t rate = rates[rnd() % 4];
            int32_t method = 0, ret[2] = {0, 0};
            oo_audio_fn callback = NULL;
            if (kind == H_INIT || kind == H_SET_METHOD) fake_folder();
            for (side = 0; side < 2; ++side) {
                /* each side builds the formant synthesiser's shared tables; the
                 * blocks are freed after the round, so the global is put back */
                const oo_res_tables saved_res = *oo_global_res_tables();
                void *obj;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                oo_global_res_tables()->refs = 0;
                if (voices) fake_voice_list(1);
                switch (kind) {
                case H_INIT: obj = tnew(sizeof(oo_channel)); break;
                case H_CLEAR_OUTPUT: obj = tnew(sizeof(oo_channel)); break;
                case H_RELOAD_PARAMS: {
                    oo_synth *s = (oo_synth *)tnew(sizeof(oo_synth));
                    s->aux = (oo_channel_aux *)tnew(sizeof(oo_channel_aux));
                    s->changes = (oo_list *)tnew(sizeof(oo_list));
                    if (one_in(3)) {
                        s->changes = NULL;
                    } else {
                        s->changes->count = 0;
                        s->changes->initial = 4;
                    }
                    obj = s;
                    break;
                }
                case H_SET_METHOD: {
                    oo_channel *ch = (oo_channel *)tnew(sizeof(oo_channel));
                    ch->audio_method = (int32_t)(trnd() % 4) - 1;
                    ch->callback = one_in(2) ? some_callback : NULL;
                    method = (int32_t)(trnd() % 5) - 1;
                    callback = one_in(3) ? NULL : some_callback;
                    obj = ch;
                    break;
                }
                default: {
                    oo_channel *ch = (oo_channel *)tnew(sizeof(oo_channel));
                    ch->lock = traw();
                    obj = ch;
                    break;
                }
                }
                _control87(pcs[p], _MCW_PC);
                x87_set_pc(model_pcs[p]);
                channel_hooks(1);
                switch (kind) {
                case H_INIT:
                    ret[side] = side ? (int32_t)(intptr_t)oo_channel_init((oo_channel *)obj, 3, rate)
                                     : (int32_t)(intptr_t)((channel_init_fn)ORIG(0x23401F90))((oo_channel *)obj, NULL, 3,
                                                                                               rate);
                    ret[side] = ret[side] == (int32_t)(intptr_t)obj; /* returns the channel */
                    break;
                case H_CLEAR_OUTPUT:
                    ret[side] = side ? oo_channel_clear_output((oo_channel *)obj)
                                     : ((int32_t(__fastcall *)(void *, void *))ORIG(0x23406A60))(obj, NULL);
                    break;
                case H_RELOAD_PARAMS:
                    if (side) oo_synth_reload_params((oo_synth *)obj);
                    else ((this_fn)ORIG(0x23412BB0))(obj, NULL);
                    break;
                case H_SET_METHOD:
                    ret[side] = side ? oo_channel_set_method((oo_channel *)obj, method, callback)
                                     : ((set_method_fn)ORIG(0x23401AA0))((oo_channel *)obj, NULL, method, callback);
                    break;
                default:
                    if (side) oo_channel_unlock((oo_channel *)obj);
                    else ((this_fn)ORIG(0x23401B50))(obj, NULL);
                    break;
                }
                channel_hooks(0);
                if (voices) fake_voice_list(0);
                *oo_global_res_tables() = saved_res;
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, voices %d, rate %d, precision %d",
                        h_names[kind], r, seed, voices, rate, (int)model_pcs[p]);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of allocations, frees and calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        _snprintf_s(ctx + strlen(ctx), sizeof ctx - strlen(ctx), _TRUNCATE, ", event %d of kind %d", i,
                                    g_ev[0][i].kind);
                        fail("allocations, frees and calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE,
                                "%s, round %d, seed %08x, voices %d, node %d of %u bytes, at +0x%X: %08X / %08X",
                                h_names[kind], r, seed, voices, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at,
                                g_diff_a, g_diff_b);
                    fail("what was built", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    if (g_bad_flags) fail("the original's file flags differ from hybrid.c's", "channel");
    memcpy(folder, saved_folder, sizeof saved_folder);
    _control87(_PC_53, _MCW_PC);
    x87_set_pc(X87_PC53);
    printf("channel: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- voice files: the voice header and the language data ---- */

/* Synthetic files, shared by both sides: a voice file (its unit at 0x84),
 * a .tts file and an .exc file, built like the real ones and often broken
 * in one of the ways the parsers check. */
#define VF_SIZE 16384
static uint8_t g_vf[3][VF_SIZE];
static uint32_t g_vf_size[3];

static void vput16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void vput32(uint8_t *p, uint32_t v)
{
    vput16(p, v);
    vput16(p + 2, v >> 16);
}
static void vput_wide(uint8_t *p, const char *s)
{
    do vput16(p, (uint8_t)*s), p += 2;
    while (*s++);
}

/* An index record at f + at and its tables after it, the offsets from f + base. */
static uint32_t vput_rules(uint8_t *f, uint32_t at, uint32_t base)
{
    uint32_t end = at + 24, k, j;
    vput32(f + at, rnd());
    for (k = 0; k < 5; ++k) {
        const uint32_t n = rnd() % 6;
        if (rnd() % 4 == 0) {
            vput32(f + at + 4 + 4 * k, 0);
            continue;
        }
        vput32(f + at + 4 + 4 * k, end - base);
        vput32(f + end, n);
        end += 4;
        for (j = 0; j < (n + 1) / 2 + n + 2; ++j, end += 4) vput32(f + end, rnd());
    }
    return end;
}

static const char *const g_vtags[] = {"VOHI", "WPHO", "WPRO", "WANL", "NPHO", "NPRO", "NANL", "FSPC", "ANLY",
                                      "TPIT", "TSTR", "TTON", "TDUR", "PULS", "SPKR", "PCMW", "CSUM", "LCND",
                                      "UHDR", "STVA", "STVP", "LUNT", "ZZZZ"};
static const char *const g_ltags[] = {"STAN", "STGR", "STTP", "STSY", "STPP", "STPR", "STBN", "STAC", "DFTX",
                                      "DFPH", "DFPR", "DFGR", "OPAN", "OPGR", "OPTX", "OPPP", "OPBN", "OPAC",
                                      "OPPR", "ZZZZ"};

static void make_voice_file(void)
{
    static const uint8_t zeros[0x128];
    /* 8 for an encoding the engine does not know: 7 is OpenOrpheus's own (the
     * compact voices'), which only the original refuses */
    static const uint8_t k_encodings[8] = {0, 1, 2, 3, 4, 5, 6, 8};
    uint8_t *f = g_vf[0], *u = f + 0x84;
    const uint8_t *vohi = zeros;
    const int bad = rnd() % 4 == 0;
    uint32_t order[23], count = 22, k, end;
    memset(f, 0, VF_SIZE);
    vput_wide(f + 4, "OrpheusUnit");
    vput16(f + 0x74, 3);
    vput32(f + 0x7C, 1);
    vput32(f + 0x80, 0x84);
    for (k = 0; k < 23; ++k) order[k] = k;
    if (bad && rnd() % 3 == 0) order[rnd() % 16] = 22; /* a chunk missing */
    if (rnd() % 8 == 0) {                              /* VOHI after CSUM */
        order[0] = 16;
        order[16] = 0;
    }
    if (rnd() % 8 == 0) count = rnd() % 3 == 0 ? 0 : 200 + rnd() % 3;
    vput32(u, count);
    end = 4 + 12 * 23;
    for (k = 0; k < 23; ++k) {
        const uint32_t t = order[k];
        uint32_t size = 0, j;
        uint8_t *p = u + end;
        memcpy(u + 4 + 12 * k, g_vtags[t], 4);
        vput32(u + 8 + 12 * k, end);
        switch (t) {
        case 0:
            size = bad && rnd() % 4 == 0 ? 0x120 : 0x128;
            for (j = 0; j < 0x128; ++j) p[j] = (uint8_t)rnd();
            vohi = p;
            vput16(p + 0x10E, rnd() % 5 == 0 ? k_encodings[rnd() % 8] : 1 + rnd() % 2);
            break;
        case 1: case 2: case 3: case 4: case 5: case 6:
            size = 36;
            for (j = 0; j < 18; ++j) vput16(p + 2 * j, rnd() % 3 == 0 ? rnd() : rnd() % 7000);
            break;
        case 7: size = 0x38 * (rnd() % 4) + (bad && rnd() % 4 == 0); break;
        case 8: size = 0x24 * (rnd() % 4) + (bad && rnd() % 4 == 0); break;
        case 13: { /* up to 8 sources: the header has room for 8 */
            const uint32_t n = rnd() % 9;
            vput16(p, n);
            for (j = 0; j < n; ++j) {
                vput16(p + 4 + 12 * j, rnd() % 4 == 0 ? 0 : rnd());
                vput16(p + 6 + 12 * j, rnd());
                vput16(p + 8 + 12 * j, rnd());
                vput16(p + 10 + 12 * j, rnd());
                vput32(p + 12 + 12 * j, rnd() % 200);
            }
            size = 4 + 12 * n + 200;
            break;
        }
        case 14:
            vput16(p, rnd() % 5);
            vput16(p + 2 + 2 * (p[0] | p[1] << 8), rnd() % 5);
            size = 64;
            break;
        case 16: /* the checksum of VOHI's part of the header, as it is when CSUM comes */
            vput32(p, (uint32_t)oo_checksum(vohi, 0x128) + (uint32_t)(bad && rnd() % 3 == 0));
            size = 4;
            break;
        case 18: size = 8 * (rnd() % 4) + (bad && rnd() % 4 == 0); break;
        case 19: case 20: case 21: size = vput_rules(u, end, end) - end; break;
        default: size = rnd() % 64; break;
        }
        vput32(u + 12 + 12 * k, size);
        end += size + 4;
    }
    g_vf_size[0] = 0x84 + end;
    vput32(f, g_vf_size[0]);
}

static void make_language_files(void)
{
    uint8_t *f = g_vf[1], *e = g_vf[2];
    const uint32_t count = rnd() % 10 == 0 ? (rnd() % 3) * 150 : 20;
    uint32_t k, end = 0x80 + 12 * 20;
    memset(f, 0, VF_SIZE);
    memset(e, 0, VF_SIZE);
    vput_wide(f + 4, rnd() % 10 == 0 ? "Orpheux" : "Orpheus");
    vput16(f + 0x74, rnd() % 10 == 0 ? 2 : 3);
    vput32(f + 0x7C, count);
    for (k = 0; k < 20; ++k) {
        const uint32_t t = rnd() % 12 == 0 ? 19 : k == 19 ? rnd() % 12 : k;
        const uint32_t start = end;
        uint32_t j;
        memcpy(f + 0x80 + 12 * k, g_ltags[t], 4);
        if (t < 8) {
            end = vput_rules(f, end, 0);
        } else if (t < 12) {
            const uint32_t n = rnd() % 5;
            vput16(f + end, rnd() % 6 == 0 ? 0xFFFF : rnd());
            vput32(f + end + 4, n);
            end += 8 + 6 * n;
            for (j = start + 8; j < end; ++j) f[j] = (uint8_t)rnd();
        } else {
            end += rnd() % 16;
        }
        vput32(f + 0x84 + 12 * k, rnd() % 12 == 0 ? 20000 : start);
        vput32(f + 0x88 + 12 * k, end - start + (rnd() % 12 == 0 ? 30000 : 0));
        end += 4;
    }
    g_vf_size[1] = end;
    vput32(f, rnd() % 12 == 0 ? 0 : end);
    vput_wide(e + 4, rnd() % 6 == 0 ? "Orpheus" : "OrpheusExns");
    vput16(e + 0x74, 3);
    g_vf_size[2] = rnd() % 8 == 0 ? 0 : vput_rules(e, 0x7C, 0);
    vput32(e, g_vf_size[2]);
}

/* The clock the voice header's defaults read: _time64, fixed. */
static int64_t g_fixed_time = 1700000000;
static int64_t __cdecl var_time64(int64_t *t)
{
    if (t) *t = g_fixed_time;
    return g_fixed_time;
}

typedef uint32_t(__fastcall *vparse_fn)(oo_voice_header *, void *, const uint8_t *, uint32_t);
typedef oo_voice_header *(__fastcall *vheader_fn)(oo_voice_header *, void *);
typedef uint32_t(__cdecl *chunks_have_fn)(const uint8_t *, uint32_t, const uint32_t *);
typedef void(__cdecl *rules_fn)(const uint8_t *, oo_rule_table *, const uint8_t *);
typedef int32_t(__cdecl *checksum_fn)(const uint8_t *, uint32_t);
typedef uint32_t(__cdecl *language_parse_fn)(oo_language_data *, const uint8_t *, const uint8_t *);
typedef uint32_t(__cdecl *header_check_fn)(const oo_file_header *, const uint16_t *);

enum { VF_PARSE, VF_INIT, VF_DEFAULTS, VF_RESET, VF_CHECKSUM, VF_CHUNKS, VF_RULES, VF_LANGUAGE, VF_CHECK, VF_KINDS };
static const char *const vf_names[VF_KINDS] = {"voice_header_parse", "voice_header_init", "voice_header_defaults",
                                               "voice_header_reset", "checksum", "chunks_have", "rule_table_setup",
                                               "language_data_parse", "file_header_check"};

static void test_voice_files(int rounds)
{
    static const uint32_t tag_lists[4][20] = {
        {0x49484F56u, 0x4F485057u, 0x4F525057u, 0x4C4E4157u, 0x4F48504Eu, 0x4F52504Eu, 0x4C4E414Eu, 0x43505346u,
         0x594C4E41u, 0x54495054u, 0x52545354u, 0x4E4F5454u, 0x52554454u, 0x534C5550u, 0x524B5053u, 0x574D4350u},
        {0x4D555343u},
        {0x574D4350u},
        {0x4E415453u, 0x52475453u, 0x50545453u, 0x59535453u, 0x50505453u, 0x52505453u, 0x4E425453u, 0x43415453u,
         0x58544644u, 0x48504644u, 0x52504644u, 0x52474644u}};
    static const char *const formats[3] = {"Orpheus", "OrpheusExns", "OrpheusUnit"};
    static uint8_t saved_time[5];
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r;
    {
        int64_t t = 0; /* the runtime's gmtime makes its buffer once: not while a test records */
        ((void *(__cdecl *)(int64_t *))ORIG(0x2342D47D))(&t);
    }
    for (kind = 0; kind < VF_KINDS; ++kind) {
        const int n = kind == VF_PARSE || kind == VF_LANGUAGE ? rounds * 4 + 100 : rounds + 50;
        for (r = 0; r < n; ++r) {
            uint8_t a[0x400], b[0x400];
            uint32_t ra = 0, rb = 0, i;
            size_t size = 0;
            for (i = 0; i < sizeof a; ++i) a[i] = b[i] = (uint8_t)rnd();
            make_voice_file();
            make_language_files();
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d", vf_names[kind], r);
            switch (kind) {
            case VF_PARSE: {
                const uint32_t no_checksum = rnd() % 4 == 0;
                if (rnd() % 2) {
                    ((vheader_fn)ORIG(0x23422EC0))((oo_voice_header *)a, NULL);
                    memcpy(b, a, sizeof a);
                }
                ra = (uint8_t)((vparse_fn)ORIG(0x234238F0))((oo_voice_header *)a, NULL, g_vf[0] + 0x84, no_checksum);
                rb = oo_voice_header_parse((oo_voice_header *)b, g_vf[0] + 0x84, (uint8_t)no_checksum);
                size = 0x30C;
                break;
            }
            case VF_INIT:
            case VF_DEFAULTS:
            case VF_RESET: {
                static const uint32_t va[3] = {0x234235A0, 0x23422D60, 0x23422EC0};
                g_fixed_time = (int64_t)((((uint64_t)rnd() << 32) | rnd()) % 32535216000u); /* 1970 to 3000 */
                jump_hook(0x2342C4AA, (void *)var_time64, saved_time, 1);
                ra = (uint32_t)(((vheader_fn)ORIG(va[kind - VF_INIT]))((oo_voice_header *)a, NULL) == (void *)a);
                if (kind == VF_INIT) rb = oo_voice_header_init((oo_voice_header *)b) == (void *)b;
                else if (kind == VF_DEFAULTS) rb = oo_voice_header_defaults((oo_voice_header *)b) == (void *)b;
                else oo_voice_header_reset((oo_voice_header *)b), rb = 0, ra = 0;
                jump_hook(0x2342C4AA, (void *)var_time64, saved_time, 0);
                size = 0x30C;
                break;
            }
            case VF_CHECKSUM: {
                const uint32_t len = rnd() % 0x400;
                ra = (uint32_t)((checksum_fn)ORIG(0x234223D0))(a, len);
                rb = (uint32_t)oo_checksum(a, len);
                break;
            }
            case VF_CHUNKS: {
                const uint32_t which = rnd() % 4, count = rnd() % 30;
                const uint8_t *dir = which == 3 ? g_vf[1] + 0x80 : g_vf[0] + 0x88;
                ra = (uint8_t)((chunks_have_fn)ORIG(0x23422FD0))(dir, count, tag_lists[which]);
                rb = oo_chunks_have(dir, count, tag_lists[which]);
                break;
            }
            case VF_RULES: {
                /* an index record of the .tts file, or none */
                const uint8_t *entry = g_vf[1] + 0x80 + 12 * (rnd() % 20);
                const uint32_t off = (uint32_t)entry[4] | (uint32_t)entry[5] << 8 | (uint32_t)entry[6] << 16;
                const uint8_t *src = rnd() % 6 == 0 || entry[0] != 'S' || off >= 8000 ? NULL : g_vf[1] + off;
                const uint8_t *base = rnd() % 4 ? g_vf[1] : src;
                ((rules_fn)ORIG(0x234235C0))(src, (oo_rule_table *)a, base);
                oo_rule_table_setup(src, (oo_rule_table *)b, base);
                size = 0x40;
                break;
            }
            case VF_LANGUAGE: {
                const uint8_t *tts = rnd() % 10 ? g_vf[1] : NULL, *exc = rnd() % 5 ? g_vf[2] : NULL;
                ra = (uint8_t)((language_parse_fn)ORIG(0x23425660))((oo_language_data *)a, tts, exc);
                rb = oo_language_data_parse((oo_language_data *)b, tts, exc);
                size = 0x34C;
                break;
            }
            case VF_CHECK: {
                uint16_t format[16];
                const char *s = formats[rnd() % 3];
                const oo_file_header *h = rnd() % 8 == 0 ? NULL : (const oo_file_header *)g_vf[rnd() % 3];
                for (i = 0; (format[i] = (uint8_t)s[i]) != 0; ++i) {}
                ra = (uint8_t)((header_check_fn)ORIG(0x23425550))(h, format);
                rb = oo_file_header_check(h, format);
                break;
            }
            }
            checks++;
            if (ra != rb) fail("result", ctx);
            if (size && memcmp(a, b, size) != 0) {
                for (i = 0; i < size && a[i] == b[i]; ++i) {}
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, first difference at +0x%X", vf_names[kind], r,
                            (unsigned)i);
                fail("what was written", ctx);
            }
        }
    }
    printf("voice files: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- choosing and loading voices ---- */

/* The voice data's globals in the original, saved around the test: the
 * voice list, the language table, the caches, the lock and the folders. */
typedef struct voice_globals {
    uint8_t list[0x224];
    uint8_t langs[8 + 6 * 140];
    oo_cached_file caches[3][OO_CACHED_FILES];
    void *lock;
    uint16_t folders[4][260];
} voice_globals;
static const uint32_t g_folder_va[4] = {0x2347D2D0, 0x2347B758, 0x234839A0, 0x23483BA8};

static void voice_globals_save(voice_globals *g)
{
    int k;
    memcpy(g->list, ORIG(0x2346E758), sizeof g->list);
    memcpy(g->langs, ORIG(0x234802E8), sizeof g->langs);
    memcpy(g->caches[0], oo_global_voice_files(), sizeof g->caches[0]);
    memcpy(g->caches[1], oo_global_tts_files(), sizeof g->caches[1]);
    memcpy(g->caches[2], oo_global_exc_files(), sizeof g->caches[2]);
    g->lock = *(void **)ORIG(0x23483E34);
    for (k = 0; k < 4; ++k) memcpy(g->folders[k], ORIG(g_folder_va[k]), sizeof g->folders[k]);
}

static void voice_globals_load(const voice_globals *g)
{
    int k;
    memcpy(ORIG(0x2346E758), g->list, sizeof g->list);
    memcpy(ORIG(0x234802E8), g->langs, sizeof g->langs);
    memcpy(oo_global_voice_files(), g->caches[0], sizeof g->caches[0]);
    memcpy(oo_global_tts_files(), g->caches[1], sizeof g->caches[1]);
    memcpy(oo_global_exc_files(), g->caches[2], sizeof g->caches[2]);
    *(void **)ORIG(0x23483E34) = g->lock;
    for (k = 0; k < 4; ++k) memcpy(ORIG(g_folder_va[k]), g->folders[k], sizeof g->folders[k]);
}

static DWORD WINAPI fake_GetFileSize(HANDLE file, LPDWORD high)
{
    const int i = (int)(((uintptr_t)file - 0x6000u) / 16u);
    record(EV_SIZE, file);
    if (high) g_bad_flags++;
    return g_fs[i].fail == 5 ? 0xFFFFFFFFu : g_fs[i].size;
}
uint32_t oo_plat_file_size(void *file) { return fake_GetFileSize((HANDLE)file, NULL); }

static void voice_hooks(int on)
{
    static void *saved[3];
    static uint8_t saved_time[5];
    iat_hook("KERNEL32.dll", "EnterCriticalSection", (void *)rec_lock, &saved[0], on);
    iat_hook("KERNEL32.dll", "LeaveCriticalSection", (void *)rec_unlock, &saved[1], on);
    iat_hook("KERNEL32.dll", "GetFileSize", (void *)fake_GetFileSize, &saved[2], on);
    jump_hook(0x2342C4AA, (void *)var_time64, saved_time, on); /* _time64 */
    fs_hooks(on);
    alloc_hooks(on);
}

static void set_wide(uint16_t *dst, const char *s)
{
    while ((*dst++ = (uint8_t)*s++) != 0) {}
}

/* The files of languages 1 and 44: a voice file each, their .tts files and
 * the user's .exc files, in T:\Language\ and U:\. The voice files are
 * always there: the original reads through NULL when one is not. */
static void voice_file_system(void)
{
    static const char *const names[6] = {"T:\\Language\\00001\\v0.vcx", "T:\\Language\\00044\\v1.vcx",
                                         "T:\\Language\\00001\\00001.tts", "T:\\Language\\00044\\00044.tts",
                                         "U:\\00001.exc", "U:\\00044.exc"};
    int i;
    for (i = 0; i < g_nfs; ++i)
        if (g_fs[i].data < g_vf[0] || g_fs[i].data >= g_vf[0] + sizeof g_vf) free(g_fs[i].data);
    make_voice_file();
    make_language_files();
    g_nfs = 6;
    for (i = 0; i < 6; ++i) {
        _snwprintf_s(g_fs[i].name, 40, _TRUNCATE, L"%hs", names[i]);
        g_fs[i].dir = 0;
        g_fs[i].fail = i >= 2 && rnd() % 8 == 0 ? 1 + (int)(rnd() % 3) : 0;
        g_fs[i].data = g_vf[i / 2];
        g_fs[i].size = g_vf_size[i / 2];
    }
}

/* A cache entry holding one of the files. */
static void vcache_entry(oo_cached_file *f, int file, int32_t id, int copy)
{
    memset(f->path, 0, sizeof f->path);
    wcsncpy_s((wchar_t *)f->path, 260, g_fs[file].name, _TRUNCATE);
    f->users = 1 + trnd() % 3;
    f->id = id;
    f->mapped = (uint8_t)!copy;
    f->view.file = copy ? OO_NO_HANDLE : FAKE_FILE(file);
    f->view.mapping = copy ? OO_NO_HANDLE : FAKE_MAP(file);
    f->view.size = copy ? 0 : g_fs[file].size;
    if (copy) { /* as oo_cached_file_open leaves it: an empty file has no copy */
        f->view.data = g_fs[file].size ? (uint8_t *)tnew(g_fs[file].size) : NULL;
        if (f->view.data) memcpy(f->view.data, g_fs[file].data, g_fs[file].size);
    } else {
        f->view.data = g_fs[file].data;
    }
}

/* The globals for one round, from the tree builder's random numbers: the
 * language table, the voice list of six, the caches, the lock and the
 * folders. Voices in use hold their files. */
static oo_voice_list *vbuild(void)
{
    static const int16_t langs[4] = {1, 44, 7, -5};
    oo_voice_list *list = (oo_voice_list *)ORIG(0x2346E758);
    oo_cached_file *const tables[3] = {oo_global_voice_files(), oo_global_tts_files(), oo_global_exc_files()};
    oo_voice_entry *e = (oo_voice_entry *)tnew(6 * sizeof *e);
    uint8_t *lt = (uint8_t *)ORIG(0x234802E8);
    int32_t k, t, n;

    n = 1 + (int32_t)(trnd() % 6);
    *(int32_t *)lt = n;
    for (k = 0; k < 6; ++k) {
        static const int32_t ids[6] = {1, 44, 0, 7, -5, 1};
        *(int32_t *)(lt + 8 + 140 * k) = ids[(k + trnd() % 2) % 6];
    }
    for (t = 0; t < 3; ++t) {
        memset(tables[t], 0, OO_CACHED_FILES * sizeof(oo_cached_file));
        for (k = 0; k < OO_CACHED_FILES; ++k) {
            tables[t][k].id = one_in(2) ? -1 : 0;
            tables[t][k].view.file = tables[t][k].view.mapping = OO_NO_HANDLE;
        }
    }
    if (one_in(6)) { /* the voice files' cache full of others */
        for (k = 0; k < OO_CACHED_FILES; ++k) {
            vcache_entry(&tables[0][k], 0, 99, 0);
            tables[0][k].path[0] = 'Z';
        }
    }
    if (one_in(8)) { /* the .tts files' cache full of others */
        for (k = 0; k < OO_CACHED_FILES; ++k) vcache_entry(&tables[1][k], 2, 1000 + k, 0);
    }
    for (k = 0; k < 6; ++k) {
        oo_voice_entry *v = &e[k];
        const int16_t lang = langs[trnd() % 4];
        const int file = lang == 44 ? 1 : 0;
        v->lang = lang;
        v->index = 0;
        memset(v->name, 0, sizeof v->name);
        set_wide(v->name, file ? "00044\\v1.vcx" : "00001\\v0.vcx");
        v->users = 0;
        v->file = -1;
        v->idle = one_in(2) ? -1 : (int32_t)(trnd() % 5);
        v->header = NULL;
        v->lang_data = NULL;
        if (one_in(3)) { /* in use, with its files in the caches */
            const int32_t slot = (int32_t)(trnd() % OO_CACHED_FILES);
            int32_t s2;
            v->users = 1 + (int32_t)(trnd() % 3);
            v->file = slot;
            if (tables[0][slot].users == 0) vcache_entry(&tables[0][slot], file, lang, 0);
            s2 = (int32_t)(trnd() % OO_CACHED_FILES);
            if (tables[1][s2].users == 0 && oo_cached_file_find(tables[1], lang) < 0) {
                vcache_entry(&tables[1][s2], file ? 3 : 2, lang, 0);
                vcache_entry(&tables[2][s2], file ? 5 : 4, lang, 1);
            }
            v->header = (oo_voice_header *)tnew(0x30C);
            v->header->extra = one_in(2) ? NULL : tnew(8);
            v->lang_data = (oo_language_data *)tnew(0x34C);
        }
    }
    list->count = 6;
    list->entries = e;
    memset(list->folder, 0, sizeof list->folder);
    set_wide(list->folder, "T:\\Language\\");
    *(void **)ORIG(0x23483E34) = one_in(3) ? NULL : traw();
    set_wide((uint16_t *)ORIG(0x2347D2D0), "T:");
    set_wide((uint16_t *)ORIG(0x2347B758), "U:");
    set_wide((uint16_t *)ORIG(0x234839A0), one_in(3) ? "" : one_in(2) ? "Q:\\" : "T:\\Language\\");
    set_wide((uint16_t *)ORIG(0x23483BA8), one_in(3) ? "" : one_in(2) ? "Q:\\" : "U:\\");
    return list;
}

enum {
    L_LOOKUP, L_SELECT, L_FIND, L_LOAD, L_FILE_OPEN, L_LANGUAGE_FILE, L_FOLDERS, L_FIND_PATH, L_FREE, L_MAP, L_KINDS
};
static const char *const l_names[L_KINDS] = {"voice_lookup",       "voice_select",     "voice_list_find",
                                             "voice_entry_load",   "cached_file_open", "language_file_open",
                                             "language_folders_init", "cached_file_find_path", "cached_file_free",
                                             "file_map"};

typedef int32_t(__cdecl *lookup_fn)(int32_t, int32_t, int32_t, oo_voice_list *);
typedef int32_t(__fastcall *list_find_fn)(const oo_voice_list *, void *, int32_t, int32_t);
typedef int32_t(__cdecl *select_fn)(int32_t, int32_t, oo_voice_list *);
typedef void(__cdecl *load_fn)(oo_voice_entry *, const uint16_t *, int32_t);
typedef uint32_t(__fastcall *file_open_fn)(oo_cached_file *, void *, const uint16_t *, int32_t, uint32_t);
typedef const uint8_t *(__cdecl *language_file_fn)(int32_t, oo_cached_file *, const uint16_t *);
typedef int32_t(__cdecl *find_path_fn)(const oo_cached_file *, const uint16_t *, const uint16_t *);
typedef int32_t(__cdecl *free_slot_fn)(const oo_cached_file *);
typedef uint32_t(__fastcall *file_map_fn)(oo_file_view *, void *, const uint16_t *);

/* One call's arguments, drawn from the tree builder's numbers. */
typedef struct largs {
    int32_t a, b, c;
    int32_t table;
    uint16_t text[64];
    oo_file_view *view;
} largs;

static uintptr_t lrun(int kind, oo_voice_list *list, const largs *g, int side)
{
    oo_cached_file *const tables[3] = {oo_global_voice_files(), oo_global_tts_files(), oo_global_exc_files()};
    switch (kind) {
    case L_LOOKUP:
        return (uint32_t)(side ? oo_voice_lookup(g->a, g->b, g->c, list)
                               : ((lookup_fn)ORIG(0x23427E90))(g->a, g->b, g->c, list));
    case L_SELECT:
        return (uint32_t)(side ? oo_voice_select(g->c, g->a, list) : ((select_fn)ORIG(0x23427CC0))(g->c, g->a, list));
    case L_FIND:
        return (uint32_t)(side ? oo_voice_list_find(list, g->a, g->b)
                               : ((list_find_fn)ORIG(0x234244B0))(list, NULL, g->a, g->b));
    case L_LOAD:
        if (side) oo_voice_entry_load(&list->entries[g->a], list->folder, g->b);
        else ((load_fn)ORIG(0x23427B00))(&list->entries[g->a], list->folder, g->b);
        list->entries[g->a].users = 1; /* as its caller does: the entry is released again with the rest */
        return 0;
    case L_FILE_OPEN:
        return (uint8_t)(side ? oo_cached_file_open(&tables[g->table][g->a], g->text, g->b, (uint8_t)g->c)
                              : ((file_open_fn)ORIG(0x23426E10))(&tables[g->table][g->a], NULL, g->text, g->b,
                                                                 (uint32_t)g->c));
    case L_LANGUAGE_FILE:
        return (uintptr_t)(side ? oo_language_file_open(g->a, tables[g->table], g->text)
                                : ((language_file_fn)ORIG(0x234279A0))(g->a, tables[g->table], g->text));
    case L_FOLDERS:
        if (side) oo_language_folders_init();
        else ((void(__cdecl *)(void))ORIG(0x23424F70))();
        return 0;
    case L_FIND_PATH:
        return (uint32_t)(side ? oo_cached_file_find_path(tables[g->table], list->folder, g->text)
                               : ((find_path_fn)ORIG(0x234252F0))(tables[g->table], list->folder, g->text));
    case L_FREE:
        return (uint32_t)(side ? oo_cached_file_free(tables[g->table])
                               : ((free_slot_fn)ORIG(0x234253E0))(tables[g->table]));
    case L_MAP:
        return (uint8_t)(side ? oo_file_map(g->view, g->text) : ((file_map_fn)ORIG(0x23426D90))(g->view, NULL, g->text));
    }
    return 0;
}

static largs lbuild(int kind, const oo_voice_list *list)
{
    static const char *const paths[5] = {"T:\\Language\\00001\\v0.vcx", "T:\\Language\\00001\\00001.tts",
                                         "U:\\00044.exc", "T:\\Language\\00002\\nothing.vcx", ""};
    static const char *const exts[4] = {"tts", "exc", "vcx", "ex"};
    largs g;
    memset(&g, 0, sizeof g);
    g.a = (int32_t)(trnd() % 8) - 1;
    g.b = (int32_t)(trnd() % 5) - 1;
    g.c = one_in(3) ? -1 : (int32_t)(trnd() % 6);
    g.table = (int32_t)(trnd() % 3);
    switch (kind) {
    case L_LOAD: { /* a voice not in use, into its file's entry or a free one */
        const oo_cached_file *voices = oo_global_voice_files();
        int32_t k;
        oo_voice_entry *e = list->entries;
        g.a = (int32_t)(trnd() % 6);
        for (k = 0; k < 6 && e[g.a].users; ++k) g.a = (g.a + 1) % 6;
        if (e[g.a].users) { /* all in use: this one is not */
            e[g.a].users = 0;
            e[g.a].file = -1;
        }
        g.b = (int32_t)(trnd() % OO_CACHED_FILES);
        for (k = 0; k < OO_CACHED_FILES; ++k)
            if (voices[k].users == 0) g.b = k;
        break;
    }
    case L_FILE_OPEN:
        g.a = (int32_t)(trnd() % OO_CACHED_FILES);
        g.b = (int32_t)(trnd() % 50) - 2;
        g.c = (int32_t)(trnd() % 2);
        set_wide(g.text, paths[trnd() % 5]);
        break;
    case L_LANGUAGE_FILE:
        g.a = one_in(4) ? (int32_t)trnd() % 100000 : one_in(2) ? 1 : 44;
        set_wide(g.text, exts[trnd() % 4]);
        break;
    case L_FIND_PATH: set_wide(g.text, one_in(2) ? "00001\\v0.vcx" : "00044\\v1.vcx"); break;
    case L_MAP:
        g.view = tview((oo_file_view *)tnew(sizeof(oo_file_view)));
        set_wide(g.text, paths[trnd() % 5]);
        break;
    default: break;
    }
    return g;
}

#define VSNAP_SIZE (sizeof(((voice_globals *)0)->list) + sizeof(((voice_globals *)0)->caches) + 2 * 260 * 2)

/* What the code under test may change among the globals, as one block. */
static void vsnap(uint8_t *out)
{
    static voice_globals g;
    voice_globals_save(&g);
    memcpy(out, g.list, sizeof g.list);
    memcpy(out + sizeof g.list, g.caches, sizeof g.caches);
    memcpy(out + sizeof g.list + sizeof g.caches, g.folders[2], 2 * 260 * 2);
}

static void test_voice_lookup(int rounds)
{
    static voice_globals saved;
    static uint8_t after[2][VSNAP_SIZE];
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    voice_globals_save(&saved);
    {
        int64_t t = 0; /* the runtime's gmtime makes its buffer once: not while a test records */
        ((void *(__cdecl *)(int64_t *))ORIG(0x2342D47D))(&t);
    }
    for (kind = 0; kind < L_KINDS; ++kind) {
        const int n = kind <= L_LOAD ? rounds + 50 : rounds / 2 + 30;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            uintptr_t ret[2] = {0, 0};
            voice_file_system();
            g_fixed_time = 1700000000;
            for (side = 0; side < 2; ++side) {
                oo_voice_list *list;
                largs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                list = vbuild();
                g = lbuild(kind, list);
                voice_hooks(1);
                ret[side] = lrun(kind, list, &g, side);
                voice_hooks(0);
                vsnap(after[side]);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", l_names[kind], r, seed);
            if (!same_value(ret[0], ret[1])) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, call %d: kind %d/%d",
                                    l_names[kind], r, seed, i, g_ev[0][i].kind, g_ev[1][i].kind);
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE,
                                "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X: %08X / %08X", l_names[kind],
                                r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at, g_diff_a, g_diff_b);
                    fail("what was built", ctx);
                    break;
                }
            }
            if (!same_memory(after[0], after[1], VSNAP_SIZE)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, at +0x%X: %08X / %08X",
                            l_names[kind], r, seed, (unsigned)g_diff_at, g_diff_a, g_diff_b);
                fail("the voice data", ctx);
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    voice_globals_load(&saved);
    g_nfs = 0; /* the files are static */
    if (g_bad_flags) fail("the original's file flags differ from hybrid.c's", "voice lookup");
    printf("voice lookup: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the rule interpreter and the text stages ---- */

/* Compare what the two sides left: results, allocations and every node
 * not freed. */
static void tcompare(const char *name, int r, uint32_t seed, const uintptr_t ret[2])
{
    static uint8_t freed[MAX_NODES];
    char ctx[200];
    int i, side;
    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", name, r, seed);
    if (!same_value(ret[0], ret[1])) fail("result", ctx);
    if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
        fail("number of allocations and frees", ctx);
    } else {
        for (i = 0; i < g_nev[0]; ++i)
            if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                fail("allocations and frees", ctx);
                break;
            }
    }
    memset(freed, 0, sizeof freed);
    for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
        const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
        if (nd >= 0) freed[nd] = 1;
    }
    if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
    for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
        if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
        if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X: %08X / %08X",
                        name, r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at, g_diff_a, g_diff_b);
            fail("what was left", ctx);
            break;
        }
    }
    for (side = 0; side < 2; ++side)
        for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
}

/* The channel's parameter limits. */
static oo_channel_aux *tparams_aux(void)
{
    oo_channel_aux *a = (oo_channel_aux *)tnew(sizeof(oo_channel_aux));
    int k;
    for (k = 0; k < 20; ++k) {
        a->descs[k].min = (int32_t)(trnd() % 200) - 50;
        a->descs[k].max = a->descs[k].min + (int32_t)(trnd() % 500);
    }
    a->descs[3].min = 0; /* the skim level indexes a table of nine */
    a->descs[3].max = 8;
    for (k = 0; k < 20; ++k) /* within the limits, as the engine keeps them */
        a->params[k] = a->descs[k].min + (int32_t)(trnd() % (uint32_t)(a->descs[k].max - a->descs[k].min + 1));
    return a;
}

/* Parameter changes queued as (k, value) pairs, as the text input leaves
 * them: three items of four, up to eleven pairs. */
static oo_list *tparam_list(void)
{
    oo_list *l = (oo_list *)tnew(sizeof(oo_list));
    uint32_t i, n;
    l->item_count = 4;
    l->item_size = 8;
    l->initial = 3;
    l->count = 3;
    l->items_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
    l->flags_buf = (oo_buffer *)tnew(sizeof(oo_buffer));
    l->items_buf->step = 12;
    l->items_buf->elem = 4;
    l->items_buf->bytes = 12;
    l->items_buf->data = tnew(12);
    l->flags_buf->step = 3;
    l->flags_buf->elem = 1;
    l->flags_buf->bytes = 3;
    l->flags_buf->data = tnew(3);
    l->items = (void **)l->items_buf->data;
    l->flags = (uint8_t *)l->flags_buf->data;
    for (i = 0; i < 3; ++i) {
        l->items[i] = tnew(32);
        l->flags[i] = 0;
    }
    n = trnd() % 12;
    for (i = 0; i < n; ++i) {
        int32_t *pair = (int32_t *)l->items[i / 4] + 2 * (i % 4);
        pair[0] = (int32_t)(trnd() % 22);
        pair[1] = (int32_t)(trnd() % 700) - 100;
        l->flags[i / 4] = 1;
    }
    l->rd_item = l->rd_pos = 0;
    l->wr_item = n / 4;
    l->wr_pos = n % 4;
    l->busy = (int32_t)n;
    return l;
}

/* The symbols' characters, in order, and class codes the class tests know. */
static const uint16_t g_ralpha[9] = {0, 10, 32, '0', '1', '2', 'a', 'b', 'c'};
static const uint16_t g_rclass[6] = {0xE720, 0xE723, 0xE730, 0xE72A, 0xE75E, 0xE7FF};

static uint16_t trule_elem(void) { return one_in(5) ? g_rclass[trnd() % 6] : g_ralpha[1 + trnd() % 8]; }

/* A list of one to three rules at data[*at], then 0xE7FF: a left context
 * (backwards), the target's marker and elements, a right context, the
 * replacement's marker and characters. */
static void trule_list(uint16_t *data, uint32_t *at)
{
    const uint32_t rules = 1 + trnd() % 3;
    uint32_t r, j, n;
    for (r = 0; r < rules; ++r) {
        n = trnd() % 3;
        for (j = 0; j < n; ++j) data[(*at)++] = trule_elem();
        if (n && data[*at - n] == 0xE7FF) data[*at - n] = 0xE720; /* 0xE7FF first would end the list */
        n = trnd() % 3;
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = trule_elem();
        n = trnd() % 3;
        for (j = 0; j < n; ++j) data[(*at)++] = trule_elem();
        n = trnd() % 4;
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = one_in(4) ? (uint16_t)(1 + trnd() % 300) : g_ralpha[1 + trnd() % 8];
    }
    data[(*at)++] = 0xE7FF;
}

/* The second (one symbol) or third (two symbols) index of a rule table:
 * sorted keys, the lists' offsets (some none, some shared), the lists. */
#define TRULE_WORDS 3000
static void trule_index(oo_rule_table *t, int which)
{
    uint16_t *keys = (uint16_t *)tnew(2 * 9), *data = (uint16_t *)tnew(2 * TRULE_WORDS);
    uint32_t n = 0, i, count, at = 0, *w;
    for (i = 0; i < 9; ++i)
        if (!one_in(3)) keys[n++] = g_ralpha[i];
    count = which == 1 ? n : n * n;
    w = (uint32_t *)tnew(4 * (count ? count : 1));
    for (i = 0; i < count; ++i) {
        if (one_in(5)) {
            w[i] = 0xFFFFFFFFu;
        } else if ((i && one_in(4)) || at > TRULE_WORDS - 40) {
            w[i] = i ? w[i - 1] : 0xFFFFFFFFu;
        } else {
            w[i] = 2 * at;
            trule_list(data, &at);
        }
    }
    if (which == 1) {
        t->count1 = (int32_t)n;
        t->keys1 = one_in(8) ? NULL : (const uint8_t *)keys;
        t->words1 = (const uint8_t *)w;
        t->part[3] = (const uint8_t *)data;
    } else {
        t->count2 = (int32_t)n;
        t->keys2 = one_in(8) ? NULL : (const uint8_t *)keys;
        t->words2 = (const uint8_t *)w;
        t->part[4] = (const uint8_t *)data;
    }
}

static oo_rule_table *trules_full(void)
{
    oo_rule_table *t = trules();
    trule_index(t, 1);
    trule_index(t, 2);
    return t;
}

/* The second array as the runs leave it, zeros past them. */
static void truns_buffer(oo_symbol *o)
{
    o->buf18->step = 256 * 8;
    o->buf18->elem = 8;
    o->buf18->bytes = 256 * 8;
    o->buf18->data = tnew(256 * 8);
    memset(o->buf18->data, 0, 256 * 8);
    o->data18 = o->buf18->data;
}

/* A text object ready for the rules: full buffers, its symbols carrying
 * few parameter changes and flags, its places, parameters and queued
 * changes for TEXTS. */
static oo_symbol *trule_object(int cls)
{
    oo_symbol *o = tclass_object(cls, 1);
    void **places = (void **)tnew(4 * sizeof(void *));
    oo_char_table *dfgr = &((oo_language_data *)*o->lang)->chars[3];
    uint8_t *e = (uint8_t *)tnew(6 * (dfgr->count + 1));
    int i;
    /* Skimming reads the entry after DFGR's for a letter not in it, in the
     * file in the engine: here an entry of the node, not the heap. */
    if (dfgr->count) memcpy(e, dfgr->entries, 6 * dfgr->count);
    dfgr->entries = e;
    for (i = 0; i < TSYMS; ++i) {
        oo_sym *s = &o->syms[i];
        s->f10 = (uint16_t)(one_in(5) ? trnd() % 3 : 0);
        s->f0E = (uint16_t)(one_in(4) ? trnd() & 0x0F0F : 0);
        s->f0C = (uint16_t)(one_in(3) ? '|' : g_ralpha[trnd() % 9]);
        if (i < 2 || i >= TSYMS - 2) continue; /* the boundaries stay */
        if (one_in(8)) s->flags = (uint16_t)(one_in(2) ? 0x1000 : 0x8000);
        if (one_in(10)) s->flags |= 0x4000;
        if (one_in(12)) s->code2 = (uint16_t)("()*+-,"[trnd() % 6]);
    }
    truns_buffer(o);
    o->rules = trules_full();
    o->pending = (int32_t)(trnd() % 30);
    o->reserved = (int32_t)(trnd() % 40);
    o->list = one_in(4) ? NULL : tparam_list();
    o->aux = tparams_aux();
    if (o->params) {
        o->params[15] = (int32_t)(trnd() % 3);
        o->params[16] = (int32_t)(trnd() % 3);
        o->params[2] = one_in(2) ? 0 : (int32_t)(trnd() % 4);
    }
    *(int32_t *)&places[0] = (int32_t)(trnd() % 3) - 1;
    places[1] = tnew(0x30C);
    o->voice = (int32_t *)&places[0];
    o->header = (oo_voice_header **)&places[1];
    o->acc_flags = (uint16_t)(one_in(2) ? 0 : trnd());
    o->acc_count = (uint16_t)(one_in(2) ? 0 : trnd() % 9);
    o->held_count = (uint16_t)(trnd() % 4);
    o->held_flags = (uint16_t)(trnd() % 4);
    if (cls != OO_CLASS_PROSODY) {
        o->f58 = o->syms + 2 + trnd() % 12;
        o->cur = o->f58 + trnd() % 12;
        o->f5C = o->syms + 2 + trnd() % 30;
    } else {
        o->cur = o->syms + 2 + trnd() % 24;
    }
    o->end = o->syms + 2 + trnd() % 24;
    return o;
}

/* A rule of a list of its own, split. */
static oo_rule_parts *trule_parts(void)
{
    uint16_t *data = (uint16_t *)tnew(2 * 64);
    oo_rule_parts *p = (oo_rule_parts *)tnew(sizeof(oo_rule_parts));
    uint32_t at = 0, k = trnd() % 3;
    trule_list(data, &at);
    if (!oo_rule_split(data, p)) return NULL;
    while (k-- && *p->after2 != 0xE7FF) oo_rule_split(p->after2, p);
    return p;
}

enum {
    R_SET, R_APPLY_LIST, R_PARAM_CHANGES, R_RUNS, R_TRY, R_APPLY, R_RUN, R_STAGE, R_STAGE_INPUT, R_WORDS,
    R_WORD_CLASSES, R_MARKS, R_STRESS, R_STRESS_FROM, R_KINDS
};
static const char *const r_names[R_KINDS] = {"params_set",  "params_apply_list", "rules_param_changes",
                                             "rules_runs",  "rules_try",         "rules_apply",
                                             "rules_run",   "rules_stage",       "rules_stage_input",
                                             "rules_words", "rules_word_classes", "rules_marks",
                                             "rules_stress", "rules_stress_from"};

typedef struct rargs {
    oo_symbol *src, *dst;
    oo_rule_parts *parts;
    oo_channel_aux *aux;
    int32_t *params;
    oo_list *list;
    oo_sym *p, *q;
    int32_t a, b, c;
} rargs;

static rargs trule_build(int kind)
{
    static const int32_t flag_set[8] = {0, 1, 4, 0x101, 0x201, 0x100, 0x200, 0x305};
    rargs g;
    memset(&g, 0, sizeof g);
    g.a = (int32_t)trnd();
    g.b = (int32_t)trnd();
    g.c = flag_set[trnd() % 8] | (one_in(5) ? (int32_t)(trnd() & 0xFFFF) : 0);
    if (one_in(6)) g.c |= (int32_t)(trnd() & 0x7FFF0000u);
    switch (kind) {
    case R_SET:
    case R_APPLY_LIST:
        g.aux = tparams_aux();
        g.params = (int32_t *)tnew(20 * 4);
        g.list = tparam_list();
        g.a = one_in(8) ? 20 + (int32_t)(trnd() % 4) : (int32_t)(trnd() % 20);
        {
            const oo_param_desc *d = &g.aux->descs[g.a < 20 ? g.a : 0];
            g.b = one_in(3)   ? d->min - 1 + (int32_t)(trnd() % 3)
                  : one_in(2) ? d->max - 1 + (int32_t)(trnd() % 3)
                              : (int32_t)(trnd() % 900) - 200;
        }
        g.c = (int32_t)(trnd() % 2) | (one_in(4) ? (int32_t)(trnd() & 0xFF00) : 0);
        break;
    case R_STRESS:
        g.p = tsyms();
        g.q = tsyms();
        {
            int i;
            for (i = 2; i < TSYMS - 2; ++i) {
                g.p[i].flags = (uint16_t)(one_in(3) ? 0x1000 : one_in(3) ? 0x8000 : one_in(2) ? 0 : 0x1080);
                g.q[i].flags = (uint16_t)(one_in(3) ? 0 : 0x80);
                g.q[i].code2 = (uint16_t)("123Auxz "[trnd() % 8]);
            }
        }
        g.a = (int32_t)(trnd() % 20);
        g.b = (int32_t)(trnd() % 10);
        break;
    default: {
        static const int cls_of[R_KINDS][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
                                               {0, 0}, {1, 2}, {2, 1}, {3, 4}, {0, 0}, {3, 4}};
        const int c1 = cls_of[kind][0] ? cls_of[kind][0] : 1 + (int)(trnd() % 4);
        const int c2 = cls_of[kind][1] ? cls_of[kind][1] : 1 + (int)(trnd() % 4);
        g.src = trule_object(c1);
        g.dst = trule_object(c2);
        g.dst->end = g.dst->syms + 2 + trnd() % 20;
        if (kind == R_TRY || kind == R_APPLY) {
            g.parts = one_in(12) ? NULL : trule_parts();
            if (kind == R_APPLY && !g.parts) g.parts = trule_parts();
            g.a = (int32_t)(1 + trnd() % 2) | (one_in(5) ? (int32_t)(trnd() & 0x7FFF0000u) : 0);
            if (kind == R_TRY && one_in(12)) g.dst = NULL;
        }
        if (kind == R_RUN || kind == R_STAGE_INPUT) g.a = (int32_t)(trnd() % 30);
        if (kind == R_RUNS) {
            g.a = one_in(2) ? 0x180 : (int32_t)(trnd() & 0xFFFF);
            g.b = (int32_t)(trnd() % 40);
        }
        if (kind == R_WORD_CLASSES) {
            g.src->pending = (int32_t)(trnd() % 10);
            g.dst->f5C = g.dst->syms + 2 + trnd() % 10;
            g.dst->end = g.dst->f5C + trnd() % 15;
            g.dst->pending = (int32_t)(trnd() % 10);
        }
        if (kind == R_STRESS_FROM) g.dst->pending = (int32_t)(trnd() % 10);
        break;
    }
    }
    return g;
}

typedef uint32_t(__fastcall *p_set_fn)(const void *, void *, int32_t *, int32_t, int32_t);
typedef uint32_t(__cdecl *p_list_fn)(void *, const void *, int32_t *, uint32_t);
typedef void(__fastcall *r_obj_fn)(void *, void *, void *);
typedef void(__fastcall *r_runs_fn)(void *, void *, const void *, uint32_t, uint32_t);
typedef uint32_t(__fastcall *r_try_fn)(void *, void *, void *, void *, int32_t, int32_t);
typedef void(__fastcall *r_apply_fn)(void *, void *, void *, const void *, int32_t);
typedef uint32_t(__fastcall *r_run_fn)(void *, void *, void *, uint32_t, int32_t);
typedef void(__fastcall *r_stage_fn)(void *, void *, void *, int32_t);
typedef void(__fastcall *r_stage3_fn)(void *, void *, void *, uint32_t, int32_t);
typedef void(__cdecl *r_stress_fn)(void *, const void *, uint32_t, int32_t);

static uintptr_t trule_run(int kind, const rargs *g, int side)
{
    switch (kind) {
    case R_SET:
        return side ? oo_params_set(g->aux, g->params, g->a, g->b)
                    : (uint8_t)((p_set_fn)ORIG(0x2340D6F0))(g->aux, NULL, g->params, g->a, g->b);
    case R_APPLY_LIST:
        return side ? oo_params_apply_list(g->list, g->aux, g->params, (uint8_t)g->c)
                    : (uint8_t)((p_list_fn)ORIG(0x2340D850))(g->list, g->aux, g->params, (uint32_t)g->c);
    case R_PARAM_CHANGES:
        if (side) oo_rules_param_changes(g->src, g->dst);
        else ((r_obj_fn)ORIG(0x23418260))(g->src, NULL, g->dst);
        return 0;
    case R_RUNS:
        if (side) oo_rules_runs(g->src, g->src->cur, (uint32_t)g->a, (uint32_t)g->b);
        else ((r_runs_fn)ORIG(0x23418040))(g->src, NULL, g->src->cur, (uint32_t)g->a, (uint32_t)g->b);
        return 0;
    case R_TRY:
        return side ? (uint16_t)oo_rules_try(g->src, g->dst, g->parts, g->a, g->c)
                    : (uint16_t)((r_try_fn)ORIG(0x2341AA50))(g->src, NULL, g->dst, g->parts, g->a, g->c);
    case R_APPLY:
        if (side) oo_rules_apply(g->dst, g->src, g->parts, g->a);
        else ((r_apply_fn)ORIG(0x2341A570))(g->dst, NULL, g->src, g->parts, g->a);
        return 0;
    case R_RUN:
        return side ? (uint16_t)oo_rules_run(g->src, g->dst, (uint32_t)g->a, g->c)
                    : (uint16_t)((r_run_fn)ORIG(0x2341ABA0))(g->src, NULL, g->dst, (uint32_t)g->a, g->c);
    case R_STAGE:
        if (side) oo_rules_stage(g->src, g->dst, g->c);
        else ((r_stage_fn)ORIG(0x23418310))(g->src, NULL, g->dst, g->c);
        return 0;
    case R_STAGE_INPUT:
        if (side) oo_rules_stage_input(g->src, g->dst, (uint32_t)g->a, g->c);
        else ((r_stage3_fn)ORIG(0x23418350))(g->src, NULL, g->dst, (uint32_t)g->a, g->c);
        return 0;
    case R_WORDS:
        if (side) oo_rules_words(g->src, g->dst, g->c);
        else ((r_stage_fn)ORIG(0x23419DE0))(g->src, NULL, g->dst, g->c);
        return 0;
    case R_WORD_CLASSES:
        if (side) oo_rules_word_classes(g->src, g->dst);
        else ((r_obj_fn)ORIG(0x23418870))(g->src, NULL, g->dst);
        return 0;
    case R_MARKS:
        if (side) oo_rules_marks(g->src, g->dst);
        else ((r_obj_fn)ORIG(0x23418BC0))(g->src, NULL, g->dst);
        return 0;
    case R_STRESS:
        if (side) oo_rules_stress(g->p + 2, g->q + 2, (uint32_t)g->a, g->b);
        else ((r_stress_fn)ORIG(0x23418D40))(g->p + 2, g->q + 2, (uint32_t)g->a, g->b);
        return 0;
    case R_STRESS_FROM:
        if (side) oo_rules_stress_from(g->src, g->dst);
        else ((r_obj_fn)ORIG(0x2341A260))(g->src, NULL, g->dst);
        return 0;
    }
    return 0;
}

/* For replaying one round of the rule tests (OC_SEED=hex OC_KIND=name):
 * where a crash happened, and both sides' objects before and after. */
static LONG WINAPI tcrash(EXCEPTION_POINTERS *x)
{
    printf("crash %08lX at %p reading %p\n", (unsigned long)x->ExceptionRecord->ExceptionCode,
           x->ExceptionRecord->ExceptionAddress, (void *)x->ExceptionRecord->ExceptionInformation[1]);
    fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void tdump(const char *what, const oo_symbol *o)
{
    int i;
    if (!o) return;
    printf("  %s: cur %d end %d pending %d reserved %d f5C %d\n   ", what, (int)(o->cur - o->syms),
           (int)(o->end - o->syms), o->pending, o->reserved, o->kind == 2 ? -1 : (int)(o->f5C - o->syms));
    for (i = 0; i < 40; ++i) printf(" %X/%X/%X", o->syms[i].code2, o->syms[i].flags, o->syms[i].f0C);
    printf("\n");
}

static void test_text_rules(int rounds)
{
    long checks = 0, before = g_bad;
    int kind, r, side;
    const char *only_seed = getenv("OC_SEED"), *only_kind = getenv("OC_KIND");
    if (only_seed) AddVectoredExceptionHandler(1, tcrash);

    for (kind = 0; kind < R_KINDS; ++kind) {
        const int n = only_seed ? 1 : kind == R_RUN || kind == R_TRY || kind == R_STAGE ? rounds * 3 + 100 : rounds + 50;
        if (only_kind && strcmp(only_kind, r_names[kind])) continue;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = only_seed ? (uint32_t)strtoul(only_seed, NULL, 16) : rnd() | 1;
            uintptr_t ret[2] = {0, 0};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", r_names[kind], r, seed);
                fflush(stdout);
            }
            for (side = 0; side < 2; ++side) {
                rargs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                g = trule_build(kind);
                if (only_seed) {
                    printf("side %d before, a %d c %X\n", side, g.a, g.c);
                    tdump("src", g.src);
                    tdump("dst", g.dst);
                }
                alloc_hooks(1);
                ret[side] = trule_run(kind, &g, side);
                alloc_hooks(0);
                if (only_seed) {
                    printf("side %d after: %X\n", side, (unsigned)ret[side]);
                    tdump("src", g.src);
                    tdump("dst", g.dst);
                }
                sort_nodes(side);
            }
            checks++;
            tcompare(r_names[kind], r, seed, ret);
        }
    }
    printf("text rules: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the input's scan, with the voice list ---- */

typedef uint32_t(__fastcall *scan_fn)(void *, void *, uint8_t *);

static void test_text_scan(int rounds)
{
    static voice_globals saved;
    static uint8_t after[2][VSNAP_SIZE];
    long checks = 0, before = g_bad;
    char ctx[120];
    int r, side, i;

    voice_globals_save(&saved);
    {
        int64_t t = 0; /* the runtime's gmtime makes its buffer once: not while a test records */
        ((void *(__cdecl *)(int64_t *))ORIG(0x2342D47D))(&t);
    }
    for (r = 0; r < rounds + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        uintptr_t ret[2] = {0, 0};
        voice_file_system();
        g_fixed_time = 1700000000;
        for (side = 0; side < 2; ++side) {
            oo_voice_list *list;
            oo_symbol *o;
            uint8_t *done;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            list = vbuild();
            for (i = 0; i < 6; ++i) { /* voices in use: character tables to read */
                oo_language_data *d = list->entries[i].lang_data;
                int k;
                if (d)
                    for (k = 0; k < 4; ++k) tchar_table(&d->chars[k]);
            }
            o = trule_object(OO_CLASS_TEXTS);
            o->cur = o->syms + 2 + trnd() % 20;
            for (i = 2; i < TSYMS - 2; ++i) {
                oo_sym *s = &o->syms[i];
                s->code = (uint16_t)(one_in(4) ? 32 : one_in(6) ? 13 : 'a' + trnd() % 30);
                s->flags = (uint16_t)(one_in(6) ? 0x8000 : 0);
                if (one_in(4)) s->code2 = (uint16_t)(one_in(2) ? 32 : 13);
                if (one_in(8)) {
                    s->f0E |= 0x1F;
                    s->voice_key = one_in(5) ? trnd() : oo_voice_entry_key(&list->entries[trnd() % 6]);
                }
            }
            if (one_in(2)) { /* a voice change where the scan starts */
                o->cur->f0E |= 0x1F;
                o->cur->voice_key = oo_voice_entry_key(&list->entries[trnd() % 6]);
            }
            *o->voice = (int32_t)(trnd() % 7) - 1;
            done = (uint8_t *)tnew(4);
            voice_hooks(1);
            ret[side] = side ? (uint32_t)oo_text_scan_input(o, done) : ((scan_fn)ORIG(0x23419A60))(o, NULL, done);
            voice_hooks(0);
            vsnap(after[side]);
            sort_nodes(side);
        }
        checks++;
        tcompare("text_scan_input", r, seed, ret);
        if (!same_memory(after[0], after[1], VSNAP_SIZE)) {
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "text_scan_input, round %d, seed %08x, at +0x%X", r, seed,
                        (unsigned)g_diff_at);
            fail("the voice data", ctx);
        }
    }
    voice_globals_load(&saved);
    g_nfs = 0; /* the files are static */
    printf("text scan: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the text input and the queue's helpers for the text API ---- */

/* A text object of a class for these tests: full buffers, cursors near the
 * start, few symbols written; TEXTS with its parameters, limits and a list
 * of changes; the channel's places. */
static oo_symbol *tinput_object(int cls)
{
    oo_symbol *o = tclass_object(cls, 1);
    void **places = (void **)tnew(4 * sizeof(void *));
    truns_buffer(o);
    o->cur = o->syms + 2 + trnd() % 10;
    o->end = o->syms + 2 + trnd() % 20;
    o->pending = (int32_t)(trnd() % 20);
    o->reserved = (int32_t)(trnd() % 40);
    if (cls != OO_CLASS_PROSODY) {
        o->f58 = o->syms + 2 + trnd() % 10;
        o->f5C = o->syms + 2 + trnd() % 10;
    }
    o->held_count = (uint16_t)(one_in(2) ? 0 : trnd() % 5);
    o->held_flags = (uint16_t)(one_in(2) ? 0 : trnd());
    o->list = cls == OO_CLASS_TEXTS && !one_in(5) ? tparam_list() : NULL;
    o->aux = tparams_aux();
    if (cls == OO_CLASS_TEXTS && !o->params) o->params = (int32_t *)tnew(20 * 4);
    *(int32_t *)&places[0] = (int32_t)(trnd() % 3) - 1;
    places[1] = tnew(0x30C);
    o->voice = (int32_t *)&places[0];
    o->header = (oo_voice_header **)&places[1];
    o->voice_key = (uint32_t)trnd();
    return o;
}

/* A queue of 13 such objects, of the classes the engine's has. */
static oo_text_queue *tinput_queue(void)
{
    static const int cls[13] = {1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 3, 2, 4};
    oo_text_queue *q = (oo_text_queue *)tnew(sizeof(oo_text_queue));
    int k;
    q->pending = (int32_t)(trnd() % 30);
    for (k = 0; k < 13; ++k) q->stage[k] = tinput_object(cls[k]);
    return q;
}

/* Parameter changes for a text of n characters, in order of place, some
 * past its end: voices, languages, others, and kinds past the table. */
static oo_tts_param *ttts_params(int32_t n, uint32_t *count)
{
    oo_tts_param *p;
    uint32_t i, at = 0;
    *count = one_in(4) ? 0 : 1 + trnd() % 8;
    p = (oo_tts_param *)tnew(16 * (*count ? *count : 1));
    for (i = 0; i < *count; ++i) {
        at += one_in(2) ? 0 : trnd() % 4;
        if (one_in(8)) at = (uint32_t)n + trnd() % 3;
        p[i].text_index = at;
        p[i].kind = one_in(4) ? 7 : one_in(3) ? 12 : one_in(8) ? 20 + (int32_t)(trnd() % 80) : (int32_t)(trnd() % 20);
        p[i].value = p[i].kind == 7 ? (int32_t)(trnd() % 5) - (one_in(6) ? 2 : 0)
                     : p[i].kind == 12 ? (int32_t)(trnd() % 8) - 1
                                       : (int32_t)(trnd() % 600) - 100;
    }
    return p;
}

static uint16_t *ttext(int32_t n)
{
    uint16_t *t = (uint16_t *)tnew(2 * (size_t)(n ? n : 1));
    int32_t i;
    for (i = 0; i < n; ++i) t[i] = (uint16_t)(one_in(5) ? 32 : one_in(9) ? trnd() % 0x3000 : 'a' + trnd() % 26);
    return t;
}

enum {
    N_ADD_TEXT, N_VOICE_KEY, N_LANGUAGE_INDEX, N_PARAM_MASK, N_APPLY_ARRAY, N_SYNTH_QUEUE, N_SYMS_TO_TEXT,
    N_ADD_NEWLINE, N_LOAD_PARAMS, N_QUEUE_CHANGE, N_QUEUE_CLEAR, N_QUEUE_INPUT, N_QUEUE_LOAD_PARAMS, N_QUEUE_CHANGES,
    N_QUEUE_APPEND, N_QUEUE_COUNTS, N_QUEUE_STRINGS, N_KINDS
};
static const char *const n_names[N_KINDS] = {
    "texts_add_text",     "voice_key_find",     "language_index",     "param_mask",
    "params_apply_array", "synth_queue_changes", "syms_to_text",      "symbol_add_newline",
    "symbol_load_params", "symbol_queue_change", "text_queue_clear",  "text_queue_input",
    "text_queue_load_params", "text_queue_changes", "text_queue_append", "text_queue_counts",
    "text_queue_strings"};

typedef struct nargs {
    oo_symbol *o, *in;
    oo_text_queue *q;
    oo_tts_param *p;
    uint32_t count;
    uint16_t *text, *out[3];
    int32_t a, b, n;
    uint32_t *key;
    oo_channel_aux *aux;
    oo_synth *synth;
    int32_t *change, *counts;
} nargs;

static nargs tinput_build(int kind, const oo_voice_list *list)
{
    nargs g;
    memset(&g, 0, sizeof g);
    g.n = (int32_t)(trnd() % 30);
    g.text = ttext(g.n);
    g.p = ttts_params(g.n, &g.count);
    g.key = (uint32_t *)tnew(4);
    *g.key = one_in(3) ? (uint32_t)trnd() : oo_voice_entry_key(&list->entries[trnd() % 6]);
    g.a = (int32_t)(trnd() % 8) - 1;
    g.b = (int32_t)(trnd() % 5) - 1;
    switch (kind) {
    case N_ADD_TEXT:
    case N_ADD_NEWLINE:
    case N_LOAD_PARAMS:
    case N_QUEUE_CHANGE:
        g.o = tinput_object(kind == N_ADD_TEXT ? OO_CLASS_TEXTS : 1 + (int)(trnd() % 4));
        g.o->voice_key = *g.key;
        g.change = (int32_t *)tnew(8);
        break;
    case N_LANGUAGE_INDEX:
        g.a = one_in(4) ? (int32_t)trnd() % 100 : one_in(3) ? 0 : one_in(2) ? 1 : 44;
        break;
    case N_APPLY_ARRAY:
        g.aux = tparams_aux();
        break;
    case N_SYNTH_QUEUE:
        g.synth = (oo_synth *)tnew(16); /* the original only reads +0x0C */
        g.synth->changes = one_in(5) ? NULL : tparam_list();
        break;
    case N_SYMS_TO_TEXT:
        g.o = tinput_object(1 + (int)(trnd() % 4));
        g.out[0] = (uint16_t *)tnew(2 * 64);
        break;
    default:
        g.q = tinput_queue();
        g.in = tinput_object(OO_CLASS_TEXTS);
        g.counts = (int32_t *)tnew(12);
        for (g.a = 0; g.a < 3; ++g.a) {
            g.q->stage[10 + g.a]->reserved = (int32_t)(trnd() % 30);
            g.out[g.a] = (uint16_t *)tnew(2 * 64);
        }
        g.a = 0;
        break;
    }
    return g;
}

typedef uint32_t(__fastcall *n_add_fn)(void *, void *, const uint16_t *, int32_t, const void *, uint32_t);
typedef uint32_t(__cdecl *n_key_fn)(int32_t, int32_t, uint32_t *);
typedef int32_t(__fastcall *n_lang_fn)(const void *, void *, int32_t);
typedef uint32_t(__cdecl *n_mask_fn)(const void *);
typedef void(__fastcall *n_array_fn)(void *, void *, const void *, uint32_t);
typedef uint32_t(__fastcall *n_queue_array_fn)(void *, void *, const void *, uint32_t);
typedef uint16_t *(__cdecl *n_text_fn)(uint16_t *, const void *, uint32_t);
typedef void(__fastcall *n_this_fn)(void *, void *);
typedef void(__fastcall *n_ptr_fn)(void *, void *, const void *);
typedef uint32_t(__fastcall *n_append_fn)(void *, void *, void *);
typedef void(__fastcall *n_three_fn)(const void *, void *, void *, void *, void *);

static uintptr_t tinput_run(int kind, const nargs *g, int side)
{
    switch (kind) {
    case N_ADD_TEXT:
        return side ? oo_texts_add_text(g->o, g->text, g->n, g->p, g->count)
                    : (uint8_t)((n_add_fn)ORIG(0x23419860))(g->o, NULL, g->text, g->n, g->p, g->count);
    case N_VOICE_KEY:
        return side ? oo_voice_key_find(g->a, g->b, g->key) : ((n_key_fn)ORIG(0x234184D0))(g->a, g->b, g->key);
    case N_LANGUAGE_INDEX:
        return (uint32_t)(side ? oo_language_index(g->a) : ((n_lang_fn)ORIG(0x234230B0))(ORIG(0x234802E8), NULL, g->a));
    case N_PARAM_MASK: {
        uint32_t i, r = 0;
        for (i = 0; i < g->count; ++i) {
            const uint16_t m = side ? oo_param_mask(&g->p[i]) : (uint16_t)((n_mask_fn)ORIG(0x2340D810))(&g->p[i]);
            r = r * 31 + m;
        }
        return r;
    }
    case N_APPLY_ARRAY:
        if (side) oo_params_apply_array(g->aux, g->p, g->count);
        else ((n_array_fn)ORIG(0x2340D7D0))(g->aux, NULL, g->p, g->count);
        return 0;
    case N_SYNTH_QUEUE:
        return side ? oo_synth_queue_changes(g->synth, g->p, g->count)
                    : (uint8_t)((n_queue_array_fn)ORIG(0x23412BE0))(g->synth, NULL, g->p, g->count);
    case N_SYMS_TO_TEXT: {
        const uint32_t n = (uint32_t)(g->n % 40);
        return (uintptr_t)(side ? oo_syms_to_text(g->out[0], g->o->syms + 2, n)
                                : ((n_text_fn)ORIG(0x23419450))(g->out[0], g->o->syms + 2, n));
    }
    case N_ADD_NEWLINE:
        if (side) oo_symbol_add_newline(g->o);
        else ((n_this_fn)ORIG(0x23417ED0))(g->o, NULL);
        return 0;
    case N_LOAD_PARAMS:
        if (side) oo_symbol_load_params(g->o);
        else ((n_this_fn)ORIG(0x234182E0))(g->o, NULL);
        return 0;
    case N_QUEUE_CHANGE:
        g->change[0] = g->a;
        g->change[1] = g->b;
        if (side) oo_symbol_queue_change(g->o, g->change);
        else ((n_ptr_fn)ORIG(0x23418250))(g->o, NULL, g->change);
        return 0;
    case N_QUEUE_CLEAR:
        if (side) oo_text_queue_clear(g->q);
        else ((n_this_fn)ORIG(0x2341ECA0))(g->q, NULL);
        return 0;
    case N_QUEUE_INPUT:
        return side ? oo_text_queue_input(g->q, g->text, g->n, g->p, g->count)
                    : (uint8_t)((n_add_fn)ORIG(0x2341ECC0))(g->q, NULL, g->text, g->n, g->p, g->count);
    case N_QUEUE_LOAD_PARAMS:
        if (side) oo_text_queue_load_params(g->q);
        else ((n_this_fn)ORIG(0x2341ED00))(g->q, NULL);
        return 0;
    case N_QUEUE_CHANGES:
        return side ? oo_text_queue_changes(g->q, g->p, g->count)
                    : (uint8_t)((n_queue_array_fn)ORIG(0x2341ED30))(g->q, NULL, g->p, g->count);
    case N_QUEUE_APPEND:
        return side ? oo_text_queue_append(g->q, g->in)
                    : (uint8_t)((n_append_fn)ORIG(0x2341EDB0))(g->q, NULL, g->in);
    case N_QUEUE_COUNTS:
        if (side) oo_text_queue_counts(g->q, &g->counts[0], &g->counts[1], &g->counts[2]);
        else ((n_three_fn)ORIG(0x2341EE30))(g->q, NULL, &g->counts[0], &g->counts[1], &g->counts[2]);
        return 0;
    case N_QUEUE_STRINGS:
        if (side) oo_text_queue_strings(g->q, g->out[0], g->out[1], g->out[2]);
        else ((n_three_fn)ORIG(0x2341EE60))(g->q, NULL, g->out[0], g->out[1], g->out[2]);
        return 0;
    }
    return 0;
}

static void test_text_input(int rounds)
{
    static voice_globals saved;
    long checks = 0, before = g_bad;
    int kind, r, side;

    voice_globals_save(&saved);
    for (kind = 0; kind < N_KINDS; ++kind) {
        const int n = kind == N_ADD_TEXT || kind == N_VOICE_KEY ? rounds * 2 + 100 : rounds / 2 + 30;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            uintptr_t ret[2] = {0, 0};
            voice_file_system();
            for (side = 0; side < 2; ++side) {
                oo_voice_list *list;
                nargs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                list = vbuild();
                g = tinput_build(kind, list);
                alloc_hooks(1);
                ret[side] = tinput_run(kind, &g, side);
                alloc_hooks(0);
                sort_nodes(side);
            }
            checks++;
            tcompare(n_names[kind], r, seed, ret);
        }
    }
    voice_globals_load(&saved);
    g_nfs = 0; /* the files are static */
    printf("text input: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the text API's exports, on a channel of test objects ---- */

enum { EV_WAIT = 40, EV_TICKS, EV_POST, EV_SET_EVENT };
static DWORD g_wait_result;
static DWORD WINAPI fake_WaitForSingleObject(HANDLE h, DWORD ms)
{
    record(EV_WAIT, (void *)((uintptr_t)h + ms * 16u));
    return g_wait_result;
}
static DWORD WINAPI fake_GetTickCount(void)
{
    record(EV_TICKS, NULL);
    return 123456;
}
static BOOL WINAPI fake_PostThreadMessageW(DWORD thread, UINT msg, WPARAM w, LPARAM l)
{
    record(EV_POST, (void *)(uintptr_t)(thread + msg * 7u + w * 13u + (uintptr_t)l * 17u));
    return TRUE;
}
static BOOL WINAPI fake_SetEvent(HANDLE h)
{
    record(EV_SET_EVENT, h);
    return TRUE;
}
uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    return fake_WaitForSingleObject((HANDLE)semaphore, ms) == WAIT_OBJECT_0;
}
uint32_t oo_plat_ticks(void) { return fake_GetTickCount(); }
/* The engine's start, the debugger check and the configuration program's
 * helpers, faked: they record that they ran and give the round's answers.
 * The original's start would start the engine thread, and its launcher
 * would run Oconfig.exe, which writes the real settings. */
enum { EV_START = 80, EV_DEBUGGER, EV_IS_HOST, EV_FIND_WINDOW, EV_RAISE, EV_LAUNCH, EV_DEVICE_LOAD };
static int32_t g_start_result, g_device_result;
static uint8_t g_debugger_result, g_is_host_result;
static HWND g_window_result;
static uint32_t g_exit_result;
static uint32_t wide_hash(const wchar_t *w)
{
    uint32_t h = 2166136261u;
    if (!w) return 0;
    while (*w) h = (h ^ (uint32_t)*w++) * 16777619u;
    return h;
}
static int32_t __cdecl fx_device_load(void)
{
    record(EV_DEVICE_LOAD, NULL);
    return g_device_result;
}
static int32_t __cdecl fx_start(void)
{
    record(EV_START, NULL);
    return g_start_result;
}
static uint8_t __cdecl fx_debugger(void)
{
    record(EV_DEBUGGER, NULL);
    return g_debugger_result;
}
static uint8_t __cdecl fx_is_host(void)
{
    record(EV_IS_HOST, NULL);
    return g_is_host_result;
}
static HWND WINAPI fake_FindWindowW(const wchar_t *cls, const wchar_t *title)
{
    record(EV_FIND_WINDOW, (void *)(uintptr_t)wide_hash(cls));
    record(EV_FIND_WINDOW, (void *)(uintptr_t)wide_hash(title));
    return g_window_result;
}
static BOOL __cdecl fx_raise(HWND w)
{
    record(EV_RAISE, w);
    return TRUE;
}
static uint8_t __cdecl fx_launch(HMODULE m, const wchar_t *option, int32_t wait, DWORD *exit_code)
{
    record(EV_LAUNCH, m);
    record(EV_LAUNCH, (void *)(uintptr_t)wide_hash(option));
    record(EV_LAUNCH, (void *)(uintptr_t)wait);
    *exit_code = g_exit_result;
    return 1;
}

/* The fakes in place of the original's (the debugger check too when asked).
 * The original's device loading would load the audio DLL. */
static void startup_hooks(int on, int debugger)
{
    static uint8_t saved[6][5];
    static void *saved_find;
    static int hooked_debugger;
    static uint8_t saved_c[5], saved_load[5];
    jump_hook(0x23406940, (void *)fx_start, saved[0], on);
    self_hook((void *)oo_engine_start, (void *)fx_start, saved_c, on); /* never a thread: the C's start too */
    jump_hook(0x23401390, (void *)fx_device_load, saved[5], on);
    self_hook((void *)oo_device_load, (void *)fx_device_load, saved_load, on);
    jump_hook(0x23424DB0, (void *)fx_is_host, saved[1], on);
    jump_hook(0x23402570, (void *)fx_raise, saved[2], on);
    jump_hook(0x23424B90, (void *)fx_launch, saved[3], on);
    if (on ? debugger : hooked_debugger) jump_hook(0x23402940, (void *)fx_debugger, saved[4], on);
    hooked_debugger = on && debugger;
    iat_hook("USER32.dll", "FindWindowW", (void *)fake_FindWindowW, &saved_find, on);
}

void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    const DWORD thread = *(DWORD *)ORIG(0x2346E520);
    if (thread) ((BOOL(WINAPI *)(DWORD, UINT, WPARAM, LPARAM)) * iat_slot("USER32.dll", "PostThreadMessageW"))(
        thread, message, wparam, 0); /* the tests' fake there, as the original's */
}
void oo_plat_engine_signal(void)
{
    const HANDLE event = *(HANDLE *)ORIG(0x2346E518);
    if (event) fake_SetEvent(event);
}
uint8_t oo_plat_debugger_seen(void) { return ((uint8_t(__cdecl *)(void))ORIG(0x23402940))(); }
void oo_plat_engine_kill_timer(void) { ((void(__cdecl *)(void))ORIG(0x23407980))(); }
void oo_plat_engine_join(uint32_t ms)
{
    HANDLE *const thread = (HANDLE *)ORIG(0x2346E510);
    if (!*thread) return;
    fake_WaitForSingleObject(*thread, ms);
    rec_close(*thread);
    *thread = NULL;
}
void oo_plat_refuse_debugger(int32_t variant)
{
    if (variant == 0) ((void(__cdecl *)(void))ORIG(0x2342AA10))();
    else ((void(__cdecl *)(void *))ORIG(0x234027F0))(NULL);
}
int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    __try {
        return fn(arg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return failed;
    }
}
struct oo_channel **oo_global_channels(void) { return (struct oo_channel **)ORIG(0x23456410); }
uint32_t *oo_global_open_channels(void) { return (uint32_t *)ORIG(0x2346E528); }
uint32_t *oo_global_channel_limit(void) { return (uint32_t *)ORIG(0x2346E52C); }
uint8_t *oo_global_engine_running(void) { return (uint8_t *)ORIG(0x2346E525); }
const void *oo_global_languages(void) { return ORIG(0x234802F0); }
uint8_t *oo_global_without_orpheus_dll(void) { return (uint8_t *)ORIG(0x23483DB0); }
int32_t oo_global_speech_on(void) { return *(int32_t *)ORIG(0x2347B338); }
/* The pump (src/engine/pump.c) is not built into this program: TTSPTS's test
 * stops before it, so this is the original's. */
int oo_channel_pump(oo_channel *ch) { return ((int(__fastcall *)(oo_channel *, void *))ORIG(0x23407730))(ch, NULL); }
/* So are what TTSGetUnits and TTSGetPros reach after their refusals: an
 * utterance's preparation (still the original's everywhere) and the block
 * functions (src/engine/block.c and pump.c, not built in here). */
void oo_channel_clear_block(oo_channel *ch) { ((void(__fastcall *)(oo_channel *, void *))ORIG(0x234015C0))(ch, NULL); }
void oo_channel_queue_events(oo_channel *ch, oo_synth *s)
{
    ((void(__fastcall *)(oo_channel *, void *, oo_synth *))ORIG(0x23406F70))(ch, NULL, s);
}
void oo_channel_select_mode(oo_channel *ch, oo_synth *s)
{
    ((void(__fastcall *)(oo_channel *, void *, oo_synth *))ORIG(0x23407030))(ch, NULL, s);
}
void oo_channel_synth_block(oo_channel *ch, oo_synth *s, int32_t *count)
{
    ((void(__fastcall *)(oo_channel *, void *, oo_synth *, int32_t *))ORIG(0x23407460))(ch, NULL, s, count);
}
int32_t oo_global_rate(void) { return *(int32_t *)ORIG(0x2347B33C); }
/* The configuration program is never run: the fakes stand in for the
 * original's helpers on both sides. */
uint8_t oo_plat_config_is_host(void) { return fx_is_host(); }
uint8_t oo_plat_config_raise(void)
{
    HWND w = fake_FindWindowW(L"OCONFIG", L"OCONFIG");
    if (!w) return 0;
    fx_raise(w);
    return 1;
}
void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    wchar_t wide[16];
    int k;
    for (k = 0; k < 15 && option[k]; ++k) wide[k] = (wchar_t)(uint8_t)option[k];
    wide[k] = 0;
    fx_launch(*(HMODULE *)ORIG(0x2346E504), wide, 1, (DWORD *)exit_code);
}
struct oo_install_desc *oo_global_install_desc(void) { return (struct oo_install_desc *)ORIG(0x2347FAB8); }
void oo_global_version(uint16_t *major, uint16_t *minor)
{
    *major = 3;
    *minor = 6;
}
const struct oo_product *oo_global_default_product(void) { return (const struct oo_product *)ORIG(0x23451E70); }
void *oo_global_engine_lock(void) { return *(void **)ORIG(0x2346E51C); }

/* A rule table with all three indexes, built where it is kept. */
static void trules_into(oo_rule_table *t) { *t = *trules_full(); }

/* A language for the pipeline: nine rule tables and the character tables
 * (DFGR with an entry past its end), and a voice header's two tables. */
static void tlanguage(void **places)
{
    oo_language_data *d = (oo_language_data *)tnew(sizeof(oo_language_data));
    oo_voice_header *h = (oo_voice_header *)tnew(0x30C);
    uint8_t *e;
    int k;
    for (k = 0; k < 9; ++k) trules_into(&d->rules[k]);
    trules_into(&h->stva);
    trules_into(&h->stvp);
    for (k = 0; k < 12; ++k) {
        if (k < 4) tchar_table(&d->chars[k]);
        else memset(&d->chars[k], 0, sizeof d->chars[k]);
    }
    e = (uint8_t *)tnew(6 * (d->chars[3].count + 1));
    if (d->chars[3].count) memcpy(e, d->chars[3].entries, 6 * d->chars[3].count);
    d->chars[3].entries = e;
    *(int32_t *)&places[0] = (int32_t)(trnd() % 3) - 1;
    places[1] = d;
    places[2] = d->chars;
    places[3] = h;
}

static void tshare(oo_symbol *o, void **places)
{
    o->voice = (int32_t *)&places[0];
    o->lang = &places[1];
    o->lang700 = &places[2];
    o->header = (oo_voice_header **)&places[3];
}

/* A channel for the text API: its input, its two queues sharing one
 * language, a synthesiser's queue of changes, TTSTTP's three buffers, the
 * fields the other exports read. */
static oo_channel *tapi_channel(int big_synth)
{
    oo_channel *ch = (oo_channel *)tnew(sizeof(oo_channel));
    void **places = (void **)tnew(4 * sizeof(void *));
    int k;
    tlanguage(places);
    ch->lock = (void *)(uintptr_t)0x9000;
    ch->aux = tparams_aux();
    ch->input = tinput_object(OO_CLASS_TEXTS);
    tshare(ch->input, places);
    ch->text = tinput_queue();
    ch->text2 = tinput_queue();
    for (k = 0; k < 13; ++k) {
        tshare(ch->text->stage[k], places);
        tshare(ch->text2->stage[k], places);
    }
    /* the synthesiser: its queue of changes, and for the exports that go
     * further into it (its parameters, its voice) the whole of it */
    ch->synth = (oo_synth *)tnew(big_synth ? sizeof(oo_synth) : 16);
    ch->synth->changes = one_in(5) ? NULL : tparam_list();
    for (k = 0; k < 3; ++k) {
        ch->bufs[k] = (oo_buffer *)tnew(sizeof(oo_buffer));
        ch->bufs[k]->step = 2048;
        ch->bufs[k]->elem = 2;
        ch->bufs[k]->bytes = 2048;
        ch->bufs[k]->data = tnew(2048);
    }
    ch->talking = one_in(3);
    ch->queued_flag = one_in(3);
    ch->mute = 0;
    ch->charset = (uint16_t *)tmaybe(8);
    ch->voice_infos = (oo_voice_info *)tmaybe(8);
    ch->audio_method = one_in(3) ? 0 : 1 + (int32_t)(trnd() % 2);
    ch->wave_format.tag = (uint16_t)(one_in(4) ? 3 : 1);
    ch->wave_format.extra = (uint16_t)(trnd() % 3);
    return ch;
}

enum {
    A_TTP, A_APPEND, A_SPEAK_APPEND, A_APPEND_PLAIN, A_MUTE, A_GET_PARAMS, A_DESC_PARAMS, A_VOICE_DATA, A_SET_METHOD,
    A_GET_METHOD, A_GET_FORMAT, A_SET_FORMAT, A_SET_STATUS, A_INSTALL_DESC, A_PARAM_VALUE, A_INJECT, A_READ_STATUS,
    A_GET_VOICES, A_GET_CHARSET,
    S_FIRST, S_OPEN = S_FIRST, S_CLOSE, S_VERSION, S_CONFIG, S_DIALOG, S_PTS, S_GET_PROS, S_GET_UNITS, S_GET_LANGS,
    S_DESC, S_GET_PARAMS, S_PARAM_VALUE, S_CHARSET, S_MUTE, S_READ_STATUS, S_TTP, S_APPEND, S_APPEND_CONTEXT,
    S_SPEAK_APPEND, S_SPEAK, S_INJECT, S_VOICE_DATA, S_GET_FORMAT, S_SET_FORMAT, S_GET_METHOD, S_SET_STATUS,
    S_GET_VOICES, S_GET_VOICES_EX, S_SET_METHOD, A_KINDS
};
static const char *const a_names[A_KINDS] = {
    "tts_ttp",           "tts_append_in_context", "tts_speak_append",    "tts_append",          "tts_mute",
    "tts_get_params",    "tts_desc_params",       "tts_get_voice_data_ptr", "tts_set_audio_method",
    "tts_get_audio_method", "tts_get_wave_format", "tts_set_wave_format", "tts_set_status",     "tts_get_install_desc",
    "tts_get_param_value", "tts_inject_params",    "tts_read_status",     "tts_get_voices",      "tts_get_charset",
    "sdk_open",          "sdk_close",             "sdk_version",         "sdk_config",          "sdk_dialog",
    "sdk_pts",           "sdk_get_pros",          "sdk_get_units",       "sdk_get_langs",       "sdk_desc_params",
    "sdk_get_params",    "sdk_get_param_value",   "sdk_get_charset",     "sdk_mute",            "sdk_read_status",
    "sdk_ttp",           "sdk_append",            "sdk_append_in_context", "sdk_speak_append",  "sdk_speak",
    "sdk_inject_params", "sdk_get_voice_data_ptr", "sdk_get_wave_format", "sdk_set_wave_format",
    "sdk_get_audio_method", "sdk_set_status",     "sdk_get_voices",      "sdk_get_voices_ex",   "sdk_set_audio_method"};

typedef struct aargs {
    uint32_t number, n_params, n, context, end;
    oo_tts_param *params;
    uint16_t *text;
    uint16_t **out;
    int32_t a, b, c;
    void *buf;
} aargs;

/* TTSMute's waits: the engine thread clears the channel's flag after this
 * many. */
static int g_mute_waits;
static uint32_t g_mute_channel;
enum { EV_SLEEP = 50 };
static void WINAPI fake_Sleep(DWORD ms)
{
    record(EV_SLEEP, (void *)(uintptr_t)ms);
    if (--g_mute_waits == 0) {
        oo_channel *ch = ((oo_channel **)ORIG(0x23456410))[g_mute_channel];
        if (ch) ch->mute = 0;
    }
}
static void(WINAPI *g_sleep)(DWORD) = fake_Sleep;
void oo_plat_sleep(uint32_t ms) { g_sleep(ms); }
/* through A3s.dll's import, so that a test's fake there sees the C side's calls too */
void oo_plat_exchange(volatile int32_t *target, int32_t value)
{
    ((LONG(WINAPI *)(volatile LONG *, LONG)) * iat_slot("KERNEL32.dll", "InterlockedExchange"))(
        (volatile LONG *)target, value);
}

/* Stand-ins for the exports the SDK wrappers reach that are still the
 * original's: each records which it is and its arguments. */
enum { EV_EXPORT = 60 };
static void rec_args(int which, int n, const uintptr_t *a)
{
    int i;
    record(EV_EXPORT, (void *)(uintptr_t)which);
    for (i = 0; i < n; ++i) record(EV_EXPORT, (void *)a[i]);
}

/* The SDK's callback for TTS_SetAudioMethod's: what it was given. */
static uint32_t __stdcall fx_sdk_callback(int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks)
{
    const uintptr_t a[4] = {(uintptr_t)pcm, n, (uintptr_t)marks, nmarks};
    rec_args(10, 4, a);
    return 110;
}

static void sdk_hooks(int on)
{
    startup_hooks(on, 0);
}

static void api_hooks(int on)
{
    static void *saved[6];
    iat_hook("KERNEL32.dll", "ReleaseSemaphore", (void *)fake_ReleaseSemaphore, &saved[4], on);
    iat_hook("KERNEL32.dll", "WaitForSingleObject", (void *)fake_WaitForSingleObject, &saved[0], on);
    iat_hook("KERNEL32.dll", "GetTickCount", (void *)fake_GetTickCount, &saved[1], on);
    iat_hook("USER32.dll", "PostThreadMessageW", (void *)fake_PostThreadMessageW, &saved[2], on);
    iat_hook("KERNEL32.dll", "SetEvent", (void *)fake_SetEvent, &saved[3], on);
    iat_hook("KERNEL32.dll", "Sleep", (void *)fake_Sleep, &saved[5], on);
}

typedef int32_t(__stdcall *a_ttp_fn)(uint32_t, uint32_t, const void *, uint32_t, const uint16_t *, uint16_t **,
                                     uint16_t **, uint16_t **);
typedef int32_t(__stdcall *a_append_fn)(uint32_t, uint32_t, const void *, uint32_t, const uint16_t *, uint32_t,
                                        uint32_t);
typedef int32_t(__stdcall *a_append5_fn)(uint32_t, uint32_t, const void *, uint32_t, const uint16_t *);
typedef int32_t(__stdcall *a_speak_fn)(uint32_t);
typedef int32_t(__stdcall *a_ptr_fn)(uint32_t, void *);
typedef int32_t(__stdcall *a_ptr2_fn)(uint32_t, void *, void *);
typedef int32_t(__stdcall *a_method_fn)(uint32_t, int32_t, void *);
typedef int32_t(__stdcall *a_desc_fn)(void *);
typedef int32_t(__stdcall *a_value_fn)(uint32_t, int32_t, int32_t, void *);
typedef int32_t(__stdcall *a_inject_fn)(uint32_t, uint32_t, const void *);
typedef int32_t(__stdcall *a_voices_fn)(uint32_t, int32_t, void *, void *);
typedef int32_t(__stdcall *a_charset_fn)(uint32_t, void *, void *, uint32_t);

static aargs tapi_build(int kind)
{
    static const int32_t languages[8] = {1, 44, 7, -5, -1, 0, 3, 44};
    aargs g;
    uint32_t **table = (uint32_t **)ORIG(0x23456410);
    int k;
    memset(&g, 0, sizeof g);
    for (k = 0; k < 33; ++k) table[k] = NULL;
    g.number = kind >= S_FIRST ? 0 : one_in(10) ? 33 + trnd() % 3 : trnd() % 33;
    if (g.number < 33 && !one_in(10))
        table[g.number] = (uint32_t *)tapi_channel(kind == A_INJECT || kind == A_VOICE_DATA || kind == S_INJECT ||
                                                   kind == S_VOICE_DATA);
    if (kind == S_CLOSE) table[0] = NULL; /* closing a channel is test_close's */
    g_mute_channel = g.number < 33 ? g.number : 0;
    g_mute_waits = (int)(trnd() % 120);
    g_wait_result = one_in(10) ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    *(DWORD *)ORIG(0x2346E520) = one_in(3) ? 0 : 0x777;
    *(HANDLE *)ORIG(0x2346E518) = one_in(3) ? NULL : (HANDLE)(uintptr_t)0x888;
    *(void **)ORIG(0x2346E51C) = one_in(2) ? NULL : (void *)(uintptr_t)0x5550;
    g.n = trnd() % 24;
    g.text = one_in(12) ? NULL : ttext((int32_t)g.n);
    g.params = ttts_params((int32_t)g.n, &g.n_params);
    if (one_in(12)) g.params = NULL;
    g.context = one_in(2) ? 0 : trnd() % (g.n + 1);
    g.end = one_in(2) ? g.n : trnd() % (g.n + 1);
    g.out = (uint16_t **)tnew(3 * sizeof(uint16_t *));
    g.buf = tnew(256);
    g.a = (int32_t)(trnd() % 26) - 3;
    g.b = (int32_t)(trnd() % 900) - 300;
    g.c = (int32_t)(trnd() % 17);
    switch (kind) {
    case A_SET_METHOD:
    case S_SET_METHOD: g.a = one_in(4) ? 128 : one_in(4) ? (int32_t)(trnd() % 300) : 1 + (int32_t)(trnd() % 2); break;
    case A_SET_FORMAT:
    case S_SET_FORMAT: {
        oo_wave_format *f = (oo_wave_format *)g.buf;
        f->tag = (uint16_t)(one_in(3) ? 2 : 1);
        f->extra = (uint16_t)(trnd() % 3);
        break;
    }
    case A_GET_VOICES:
    case S_GET_VOICES_EX: g.a = languages[trnd() % 8]; break;
    case S_GET_VOICES: /* for -1 the original copies from whatever array channel 0 has, through NULL too */
        g.a = languages[trnd() % 8];
        if (g.a == -1) g.a = 44;
        break;
    case A_SET_STATUS:
    case S_SET_STATUS: ((int32_t *)g.buf)[0] = one_in(2) ? 0 : (int32_t)(trnd() % 3); break;
    case A_GET_CHARSET:
    case S_CHARSET: g.c = one_in(8) ? 0 : one_in(8) ? 16 + (int32_t)(trnd() % 3) : 1 + (int32_t)(trnd() % 15); break;
    case A_PARAM_VALUE:
    case S_PARAM_VALUE:
        g.a = one_in(4) ? 12 : one_in(5) ? 14 : g.a;
        g.b = one_in(3) ? (int32_t)(trnd() % 8) - 1 : g.b;
        break;
    default: break;
    }
    if (one_in(12)) g.buf = NULL;
    return g;
}

/* The SDK's wrappers: the C's, or the original's own exports. */
typedef int32_t(__stdcall *s0_fn)(void);
typedef int32_t(__stdcall *s1_fn)(uintptr_t);
typedef int32_t(__stdcall *s2_fn)(uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s3_fn)(uintptr_t, uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s4_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s5_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s6_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s7_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef int32_t(__stdcall *s8_fn)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                                  uintptr_t);
typedef uint32_t(__stdcall *s_callback_fn)(uint32_t, int16_t *, uint32_t, oo_mark *, uint32_t);

static uintptr_t tsdk_run(int kind, const aargs *g, int side)
{
    uint8_t *b = (uint8_t *)g->buf;
    const uintptr_t np = g->n_params, pp = (uintptr_t)g->params, n = g->n, t = (uintptr_t)g->text;
    const uintptr_t a = (uintptr_t)g->a, bb = (uintptr_t)g->b, c = (uintptr_t)g->c;
    if (!b) return 0;
    switch (kind) {
    case S_OPEN: return 0; /* opening a channel is test_open's */
    case S_CLOSE: return (uint32_t)(side ? oo_sdk_close() : ((s0_fn)ORIG(0x23407CD0))());
    case S_VERSION: return (uint32_t)(side ? oo_sdk_version() : ((s0_fn)ORIG(0x23407CE0))());
    case S_CONFIG: return (uint32_t)(side ? oo_sdk_config() : ((s0_fn)ORIG(0x23407CF0))());
    case S_DIALOG:
        return (uint32_t)(side ? oo_sdk_dialog(g->a, g->b, (uint32_t)g->c, (int32_t)np, (int32_t)n)
                               : ((s5_fn)ORIG(0x23407D00))(a, bb, c, np, n));
    case S_PTS: return 0; /* phonemes to speech are test_pts's */
    case S_GET_PROS: return 0; /* units and prosody are test_pts's */
    case S_GET_UNITS: return 0;
    case S_GET_LANGS:
        return (uint32_t)(side ? oo_sdk_get_langs(b, b + 8) : ((s2_fn)ORIG(0x23407F60))((uintptr_t)b, (uintptr_t)(b + 8)));
    case S_DESC:
        return (uint32_t)(side ? oo_sdk_desc_params((int32_t *)b, (const oo_param_desc **)(b + 8))
                               : ((s2_fn)ORIG(0x23407D10))((uintptr_t)b, (uintptr_t)(b + 8)));
    case S_GET_PARAMS:
        return (uint32_t)(side ? oo_sdk_get_params((int32_t *)b) : ((s1_fn)ORIG(0x23407D30))((uintptr_t)b));
    case S_PARAM_VALUE:
        return (uint32_t)(side ? oo_sdk_get_param_value(g->a, g->b, (int32_t *)b)
                               : ((s3_fn)ORIG(0x23407D40))(a, bb, (uintptr_t)b));
    case S_CHARSET:
        return (uint32_t)(side ? oo_sdk_get_charset((int32_t *)b, (uint16_t **)(b + 8), (uint32_t)g->c)
                               : ((s3_fn)ORIG(0x23407D60))((uintptr_t)b, (uintptr_t)(b + 8), c));
    case S_MUTE: return (uint32_t)(side ? oo_sdk_mute((uint32_t)g->a) : ((s1_fn)ORIG(0x23407D80))(a));
    case S_READ_STATUS:
        return (uint32_t)(side ? oo_sdk_read_status((int32_t *)b) : ((s1_fn)ORIG(0x23407D90))((uintptr_t)b));
    case S_TTP:
        return (uint32_t)(side ? oo_sdk_ttp(g->n_params, g->params, g->n, g->text, &g->out[0], &g->out[1], &g->out[2])
                               : ((s7_fn)ORIG(0x23407DA0))(np, pp, n, t, (uintptr_t)&g->out[0], (uintptr_t)&g->out[1],
                                                           (uintptr_t)&g->out[2]));
    case S_APPEND:
        return (uint32_t)(side ? oo_sdk_append(g->n_params, g->params, g->n, g->text)
                               : ((s4_fn)ORIG(0x23407E70))(np, pp, n, t));
    case S_APPEND_CONTEXT:
        return (uint32_t)(side ? oo_sdk_append_in_context(g->n_params, g->params, g->n, g->text, g->context, g->end)
                               : ((s6_fn)ORIG(0x23407E90))(np, pp, n, t, g->context, g->end));
    case S_SPEAK_APPEND: return (uint32_t)(side ? oo_sdk_speak_append() : ((s0_fn)ORIG(0x23407EC0))());
    case S_SPEAK:
        return (uint32_t)(side ? oo_sdk_speak(g->n_params, g->params, g->n, g->text)
                               : ((s4_fn)ORIG(0x23407ED0))(np, pp, n, t));
    case S_INJECT:
        return (uint32_t)(side ? oo_sdk_inject_params(g->n_params, g->params) : ((s2_fn)ORIG(0x23407EF0))(np, pp));
    case S_VOICE_DATA:
        return (uint32_t)(side ? oo_sdk_get_voice_data_ptr((const void **)b) : ((s1_fn)ORIG(0x23407F10))((uintptr_t)b));
    case S_GET_FORMAT:
        return (uint32_t)(side ? oo_sdk_get_wave_format((oo_wave_format *)b) : ((s1_fn)ORIG(0x23407F20))((uintptr_t)b));
    case S_SET_FORMAT:
        return (uint32_t)(side ? oo_sdk_set_wave_format((const oo_wave_format *)b)
                               : ((s1_fn)ORIG(0x23407F30))((uintptr_t)b));
    case S_GET_METHOD:
        return (uint32_t)(side ? oo_sdk_get_audio_method((int32_t *)b) : ((s1_fn)ORIG(0x23407F40))((uintptr_t)b));
    case S_SET_STATUS:
        return (uint32_t)(side ? oo_sdk_set_status((const int32_t *)b) : ((s1_fn)ORIG(0x23407F50))((uintptr_t)b));
    case S_GET_VOICES:
        return (uint32_t)(side ? oo_sdk_get_voices(g->a, (uint32_t *)b, (oo_sdk_voice_info **)(b + 8))
                               : ((s3_fn)ORIG(0x23407F70))(a, (uintptr_t)b, (uintptr_t)(b + 8)));
    case S_GET_VOICES_EX:
        return (uint32_t)(side ? oo_sdk_get_voices_ex(g->a, (int32_t *)b, (oo_voice_info **)(b + 8))
                               : ((s3_fn)ORIG(0x234080C0))(a, (uintptr_t)b, (uintptr_t)(b + 8)));
    case S_SET_METHOD: {
        /* each side installs its own function as the channel's callback:
         * called once, with what it then calls, and taken out again */
        oo_channel *ch = ((oo_channel **)ORIG(0x23456410))[0];
        oo_sdk_audio_fn fn = one_in(5) ? NULL : fx_sdk_callback;
        const int32_t r = side ? oo_sdk_set_audio_method(g->a, fn)
                               : ((s2_fn)ORIG(0x23408110))(a, (uintptr_t)fn);
        if (ch && (ch->callback == oo_sdk_audio_callback || (void *)ch->callback == ORIG(0x234080E0))) {
            const uint32_t got = ch->callback(9, (int16_t *)b, 7, (oo_mark *)(b + 16), 3);
            record(EV_EXPORT, (void *)(uintptr_t)got);
            ch->callback = NULL;
        }
        return (uint32_t)r;
    }
    }
    return 0;
}

static uintptr_t tapi_run(int kind, const aargs *g, int side)
{
    void *b = g->buf;
    switch (kind) {
    case A_TTP:
        return (uint32_t)(side ? oo_tts_ttp(g->number, g->n_params, g->params, g->n, g->text, &g->out[0], &g->out[1],
                                            &g->out[2])
                               : ((a_ttp_fn)ORIG(0x23403930))(g->number, g->n_params, g->params, g->n, g->text,
                                                              &g->out[0], &g->out[1], &g->out[2]));
    case A_APPEND:
        return (uint32_t)(side ? oo_tts_append_in_context(g->number, g->n_params, g->params, g->n, g->text, g->context,
                                                          g->end)
                               : ((a_append_fn)ORIG(0x23404120))(g->number, g->n_params, g->params, g->n, g->text,
                                                                 g->context, g->end));
    case A_SPEAK_APPEND:
        return (uint32_t)(side ? oo_tts_speak_append(g->number) : ((a_speak_fn)ORIG(0x23404420))(g->number));
    case A_APPEND_PLAIN:
        return (uint32_t)(side ? oo_tts_append(g->number, g->n_params, g->params, g->n, g->text)
                               : ((a_append5_fn)ORIG(0x23405AA0))(g->number, g->n_params, g->params, g->n, g->text));
    case A_MUTE: return (uint32_t)(side ? oo_tts_mute(g->number) : ((a_speak_fn)ORIG(0x23403800))(g->number));
    case A_GET_PARAMS:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_params(g->number, (int32_t *)b)
                               : ((a_ptr_fn)ORIG(0x234033F0))(g->number, b));
    case A_DESC_PARAMS:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_desc_params(g->number, (int32_t *)b, (const oo_param_desc **)((uint8_t *)b + 8))
                               : ((a_ptr2_fn)ORIG(0x234032E0))(g->number, b, (uint8_t *)b + 8));
    case A_VOICE_DATA:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_voice_data_ptr(g->number, (const void **)b)
                               : ((a_ptr_fn)ORIG(0x23404620))(g->number, b));
    case A_SET_METHOD:
        return (uint32_t)(side ? oo_tts_set_audio_method(g->number, g->a, (oo_audio_fn)b)
                               : ((a_method_fn)ORIG(0x23404A20))(g->number, g->a, b));
    case A_GET_METHOD:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_audio_method(g->number, (int32_t *)b)
                               : ((a_ptr_fn)ORIG(0x23404920))(g->number, b));
    case A_GET_FORMAT:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_wave_format(g->number, (oo_wave_format *)b)
                               : ((a_ptr_fn)ORIG(0x23404720))(g->number, b));
    case A_SET_FORMAT:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_set_wave_format(g->number, (const oo_wave_format *)b)
                               : ((a_ptr_fn)ORIG(0x23404820))(g->number, b));
    case A_SET_STATUS:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_set_status(g->number, (const int32_t *)b)
                               : ((a_ptr_fn)ORIG(0x23404B20))(g->number, b));
    case A_INSTALL_DESC:
        return (uint32_t)(side ? oo_tts_get_install_desc((const void **)b) : ((a_desc_fn)ORIG(0x23402FA0))(b));
    case A_PARAM_VALUE:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_param_value(g->number, g->a, g->b, (int32_t *)b)
                               : ((a_value_fn)ORIG(0x234034F0))(g->number, g->a, g->b, b));
    case A_INJECT:
        return (uint32_t)(side ? oo_tts_inject_params(g->number, g->n_params, g->params)
                               : ((a_inject_fn)ORIG(0x234045A0))(g->number, g->n_params, g->params));
    case A_READ_STATUS:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_read_status(g->number, (int32_t *)b)
                               : ((a_ptr_fn)ORIG(0x23403890))(g->number, b));
    case A_GET_VOICES:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_voices(g->number, g->a, (int32_t *)b, (oo_voice_info **)((uint8_t *)b + 8))
                               : ((a_voices_fn)ORIG(0x23404CD0))(g->number, g->a, b, (uint8_t *)b + 8));
    case A_GET_CHARSET:
        if (!b) return 0;
        return (uint32_t)(side ? oo_tts_get_charset(g->number, (int32_t *)b, (uint16_t **)((uint8_t *)b + 8),
                                                    (uint32_t)g->c)
                               : ((a_charset_fn)ORIG(0x234035D0))(g->number, b, (uint8_t *)b + 8, (uint32_t)g->c));
    default: return tsdk_run(kind, g, side);
    }
}

/* The voices in use for the export tests: names ended by a 0, and
 * character tables with an entry past their count (TTSGetCharSet reads
 * it). */
static void tapi_voices(oo_voice_list *list)
{
    int i, k;
    for (i = 0; i < 6; ++i) {
        oo_voice_entry *v = &list->entries[i];
        memset(v->voice_name, 0, sizeof v->voice_name);
        set_wide(v->voice_name, i % 2 ? "Voice B" : "Voice A");
        if (v->lang_data) {
            for (k = 0; k < 4; ++k) {
                oo_char_table *t = &v->lang_data->chars[k];
                uint8_t *e;
                tchar_table(t);
                e = (uint8_t *)tnew(6 * (t->count + 1));
                if (t->count) memcpy(e, t->entries, 6 * t->count);
                t->entries = e;
            }
        }
    }
}

/* TTSGetCharSet reads the character table of the voice it takes, the one
 * taken most recently; one loaded from a broken test file has none, and the
 * original then reads through NULL outside any guard. That voice is made
 * one in use, with tables. */
static void tapi_charset_voice(oo_voice_list *list)
{
    const int32_t k = oo_voice_list_recent(list);
    oo_voice_entry *v;
    int i;
    if (k < 0) return;
    v = &list->entries[k];
    if (v->users > 0 && v->lang_data) return;
    v->users = 1;
    v->header = (oo_voice_header *)tnew(0x30C);
    v->header->extra = NULL;
    v->lang_data = (oo_language_data *)tnew(0x34C);
    for (i = 0; i < 4; ++i) {
        oo_char_table *t = &v->lang_data->chars[i];
        uint8_t *e;
        tchar_table(t);
        e = (uint8_t *)tnew(6 * (t->count + 1));
        if (t->count) memcpy(e, t->entries, 6 * t->count);
        t->entries = e;
    }
}

static void test_text_api(int rounds)
{
    static voice_globals saved;
    static uint8_t after[2][VSNAP_SIZE];
    static uint32_t saved_table[33];
    const DWORD saved_thread = *(DWORD *)ORIG(0x2346E520);
    const HANDLE saved_event = *(HANDLE *)ORIG(0x2346E518);
    void *const saved_engine_lock = *(void **)ORIG(0x2346E51C);
    long checks = 0, before = g_bad;
    char ctx[120];
    int kind, r, side;
    const char *only_seed = getenv("OC_SEED"), *only_kind = getenv("OC_KIND");

    voice_globals_save(&saved);
    memcpy(saved_table, ORIG(0x23456410), sizeof saved_table);
    {
        int64_t t = 0; /* the runtime's gmtime makes its buffer once: not while a test records */
        ((void *(__cdecl *)(int64_t *))ORIG(0x2342D47D))(&t);
    }
    if (only_seed || getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < A_KINDS; ++kind) {
        const int n = only_seed ? 1
                      : kind == A_TTP ? rounds / 2 + 50
                      : kind == A_INJECT || kind == A_VOICE_DATA ? rounds / 4 + 30
                                                                  : rounds + 50;
        if (only_kind && strcmp(only_kind, a_names[kind])) continue;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = only_seed ? (uint32_t)strtoul(only_seed, NULL, 16) : rnd() | 1;
            uintptr_t ret[2] = {0, 0};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", a_names[kind], r, seed);
                fflush(stdout);
            }
            voice_file_system();
            g_fixed_time = 1700000000;
            for (side = 0; side < 2; ++side) {
                oo_voice_list *list;
                aargs g;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                list = vbuild();
                tapi_voices(list);
                if (kind == A_GET_CHARSET || kind == S_CHARSET) tapi_charset_voice(list);
                g = tapi_build(kind);
                voice_hooks(1);
                api_hooks(1);
                sdk_hooks(1);
                ret[side] = tapi_run(kind, &g, side);
                sdk_hooks(0);
                api_hooks(0);
                voice_hooks(0);
                if (only_seed) printf("side %d: %d, %d events\n", side, (int)ret[side], g_nev[side]);
                vsnap(after[side]);
                sort_nodes(side);
            }
            checks++;
            tcompare(a_names[kind], r, seed, ret);
            if (!same_memory(after[0], after[1], VSNAP_SIZE)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, at +0x%X", a_names[kind], r, seed,
                            (unsigned)g_diff_at);
                fail("the voice data", ctx);
            }
        }
    }
    memcpy(ORIG(0x23456410), saved_table, sizeof saved_table);
    *(DWORD *)ORIG(0x2346E520) = saved_thread;
    *(HANDLE *)ORIG(0x2346E518) = saved_event;
    *(void **)ORIG(0x2346E51C) = saved_engine_lock;
    voice_globals_load(&saved);
    g_nfs = 0; /* the files are static */
    printf("text API: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- closing: TTSClose, TTSCloseDown and the engine's stop ---- */

/* The engine thread's part while channels close: it clears a channel's
 * mute flag after some waits of 5 ms, and lets a channel go (its +0x50)
 * after some waits of 10 ms. */
static int g_close_mute_waits, g_close_release_waits;
enum { EV_KILL_TIMER = 70, EV_FREE_LIBRARY };
static void WINAPI fake_close_sleep(DWORD ms)
{
    oo_channel **table = (oo_channel **)ORIG(0x23456410);
    int k;
    record(EV_SLEEP, (void *)(uintptr_t)ms);
    if (ms == 5 && --g_close_mute_waits <= 0) {
        for (k = 0; k < 33; ++k)
            if (table[k]) table[k]->mute = 0;
        g_close_mute_waits = 3;
    }
    if (ms == 10 && --g_close_release_waits <= 0) {
        for (k = 0; k < 33; ++k)
            if (table[k]) table[k]->f50 = 0;
        g_close_release_waits = 4;
    }
}
static BOOL WINAPI fake_KillTimer(HWND w, UINT_PTR id)
{
    record(EV_KILL_TIMER, (void *)(id + (w ? 1u : 0u)));
    return TRUE;
}
static BOOL WINAPI fake_FreeLibrary(HMODULE m)
{
    record(EV_FREE_LIBRARY, m);
    return TRUE;
}

static void close_hooks(int on)
{
    static void *saved[6];
    iat_hook("KERNEL32.dll", "Sleep", (void *)fake_close_sleep, &saved[0], on);
    iat_hook("USER32.dll", "PostThreadMessageW", (void *)fake_PostThreadMessageW, &saved[1], on);
    iat_hook("KERNEL32.dll", "SetEvent", (void *)fake_SetEvent, &saved[2], on);
    iat_hook("KERNEL32.dll", "WaitForSingleObject", (void *)fake_WaitForSingleObject, &saved[3], on);
    iat_hook("USER32.dll", "KillTimer", (void *)fake_KillTimer, &saved[4], on);
    iat_hook("KERNEL32.dll", "FreeLibrary", (void *)fake_FreeLibrary, &saved[5], on);
    g_sleep = on ? fake_close_sleep : fake_Sleep;
}

/* The engine's globals the closing functions change, as values: the
 * channel table's entries become node numbers for the comparison. */
#define CLOSE_GLOBALS 6
static void close_globals(uint32_t *out)
{
    out[0] = *(uint32_t *)ORIG(0x2346E528);
    out[1] = *(uint32_t *)ORIG(0x2346E52C);
    out[2] = *(uint8_t *)ORIG(0x2346E525);
    out[3] = *(uint32_t *)ORIG(0x2346E510);
    out[4] = *(uint32_t *)ORIG(0x2346E984);
    out[5] = *(uint32_t *)ORIG(0x234540E4);
}

/* A buffer as its constructor leaves it: no data yet. */
static oo_buffer *tclose_buffer(int32_t count, int32_t elem)
{
    oo_buffer *b = (oo_buffer *)tnew(sizeof(oo_buffer));
    b->data = NULL;
    b->bytes = 0;
    b->step = count * elem;
    b->elem = elem;
    return b;
}

/* A channel's effects as an open channel has them: some effects with their
 * files, mappings and views, and every buffer there. */
static oo_effects *tclose_effects(void)
{
    oo_effects *e = (oo_effects *)tnew(sizeof *e);
    const int32_t n = (int32_t)(trnd() % 5);
    int32_t i;
    e->source.effects = n;
    e->source.samples_buf = tclose_buffer(10, 4);
    e->source.lengths_buf = tclose_buffer(10, 4);
    e->source.queue_buf = tclose_buffer(10, 2);
    e->files_buf = tclose_buffer(10, 4);
    e->maps_buf = tclose_buffer(10, 4);
    e->views_buf = tclose_buffer(10, 4);
    e->beep_buf = tclose_buffer(10, 2);
    e->silence_buf = tclose_buffer(10, 2);
    e->files = (void **)tnew(4 * (size_t)(n + 1));
    e->maps = (void **)tnew(4 * (size_t)(n + 1));
    e->views = (const void **)tnew(4 * (size_t)(n + 1));
    for (i = 0; i < n; ++i) {
        e->files[i] = one_in(3) ? NULL : (void *)(uintptr_t)(0x7000 + 16 * i);
        e->maps[i] = one_in(3) ? NULL : (void *)(uintptr_t)(0x7008 + 16 * i);
        e->views[i] = traw();
    }
    return e;
}

enum { Z_CLOSE, Z_CLOSE_DOWN, Z_SDK_CLOSE, Z_STOP, Z_KINDS };
static const char *const z_names[Z_KINDS] = {"tts_close", "tts_close_down", "sdk_close", "engine_stop"};

static void test_close(int rounds)
{
    static uint8_t saved[GLOBALS_SIZE], after[2][GLOBALS_SIZE];
    static uint32_t saved_table[33], tables[2][33], engine[2][CLOSE_GLOBALS], saved_engine[CLOSE_GLOBALS];
    static uint8_t freed[MAX_NODES];
    const DWORD saved_thread = *(DWORD *)ORIG(0x2346E520);
    const HANDLE saved_event = *(HANDLE *)ORIG(0x2346E518);
    void *const saved_engine_lock = *(void **)ORIG(0x2346E51C);
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r, side, i;

    save_globals(saved);
    memcpy(saved_table, ORIG(0x23456410), sizeof saved_table);
    close_globals(saved_engine);
    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < Z_KINDS; ++kind) {
        const int n = rounds / 4 + 30;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0}, id = 0;
            uint32_t number = 0;
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", z_names[kind], r, seed);
                fflush(stdout);
            }
            for (side = 0; side < 2; ++side) {
                oo_channel **table = (oo_channel **)ORIG(0x23456410);
                int channels, k;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                for (k = 0; k < 33; ++k) table[k] = NULL;
                /* one to three channels, whole trees as the destructor test
                 * builds them, in the table */
                channels = kind == Z_CLOSE_DOWN ? 1 + (int)(trnd() % 3) : 1;
                for (k = 0; k < channels; ++k) {
                    const uint32_t at = kind == Z_SDK_CLOSE && k == 0 ? 0 : trnd() % 33;
                    if (!table[at]) {
                        oo_channel *ch = (oo_channel *)tbuild(K_CHANNEL, &id);
                        /* an open channel always has its effects: TTSClose
                         * does not look */
                        ch->sfx18 = (oo_sfx_source *)tclose_effects();
                        ch->sfx = ch->sfx18;
                        table[at] = ch;
                    }
                    if (k == 0) number = at;
                }
                if (kind == Z_CLOSE && one_in(10)) number = 33 + trnd() % 3;
                if (kind == Z_STOP) table[number] = NULL;
                *(uint32_t *)ORIG(0x2346E528) = trnd() % 4;
                *(uint32_t *)ORIG(0x2346E52C) = one_in(2) ? number + 1 : 1 + trnd() % 33;
                *(uint8_t *)ORIG(0x2346E525) = (uint8_t)(trnd() % 2);
                *(uint32_t *)ORIG(0x2346E510) = one_in(3) ? 0 : 0x4440;
                *(uint32_t *)ORIG(0x2346E984) = one_in(3) ? 0 : 0x4441;
                *(DWORD *)ORIG(0x2346E520) = one_in(3) ? 0 : 0x777;
                *(HANDLE *)ORIG(0x2346E518) = one_in(3) ? NULL : (HANDLE)(uintptr_t)0x888;
                *(void **)ORIG(0x2346E51C) = one_in(2) ? NULL : (void *)(uintptr_t)0x5550;
                g_close_mute_waits = (int)(trnd() % 6);
                g_close_release_waits = (int)(trnd() % 14);
                hooks(1);
                alloc_hooks(1); /* what unloading reserves becomes nodes too */
                close_hooks(1);
                switch (kind) {
                case Z_CLOSE:
                    ret[side] = side ? oo_tts_close(number) : ((int32_t(__stdcall *)(uint32_t))ORIG(0x23405140))(number);
                    break;
                case Z_CLOSE_DOWN:
                    ret[side] = side ? oo_tts_close_down() : ((int32_t(__stdcall *)(void))ORIG(0x23405AD0))();
                    break;
                case Z_SDK_CLOSE:
                    ret[side] = side ? oo_sdk_close() : ((int32_t(__stdcall *)(void))ORIG(0x23407CD0))();
                    break;
                default: ret[side] = side ? oo_engine_stop() : ((int32_t(__cdecl *)(void))ORIG(0x234063F0))(); break;
                }
                close_hooks(0);
                alloc_hooks(0);
                hooks(0);
                save_globals(after[side]);
                memcpy(tables[side], table, sizeof tables[side]);
                close_globals(engine[side]);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", z_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of frees and calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, call %d: kind %d/%d",
                                    z_names[kind], r, seed, i, g_ev[0][i].kind, g_ev[1][i].kind);
                        fail("frees and calls", ctx);
                        if (getenv("OC_SHOW")) {
                            int j;
                            for (j = i - 3 < 0 ? 0 : i - 3; j < i + 3 && j < g_nev[0]; ++j)
                                printf("  %d: %d %08x (node %d) / %d %08x (node %d)\n", j, g_ev[0][j].kind,
                                       (unsigned)g_ev[0][j].value, node_of(0, g_ev[0][j].value), g_ev[1][j].kind,
                                       (unsigned)g_ev[1][j].value, node_of(1, g_ev[1][j].value));
                        }
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("trees", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i]) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d at +0x%X", z_names[kind], r,
                                seed, i, (unsigned)g_diff_at);
                    fail("what is left", ctx);
                    break;
                }
            }
            for (i = 0; i < 33; ++i)
                if (!same_value(tables[0][i], tables[1][i])) {
                    fail("the channel table", ctx);
                    break;
                }
            if (memcmp(engine[0], engine[1], sizeof engine[0])) fail("the engine's globals", ctx);
            if (!same_memory(after[0], after[1], GLOBALS_SIZE)) fail("voice data", ctx);
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    load_globals(saved);
    memcpy(ORIG(0x23456410), saved_table, sizeof saved_table);
    *(uint32_t *)ORIG(0x2346E528) = saved_engine[0];
    *(uint32_t *)ORIG(0x2346E52C) = saved_engine[1];
    *(uint8_t *)ORIG(0x2346E525) = (uint8_t)saved_engine[2];
    *(uint32_t *)ORIG(0x2346E510) = saved_engine[3];
    *(uint32_t *)ORIG(0x2346E984) = saved_engine[4];
    *(DWORD *)ORIG(0x2346E520) = saved_thread;
    *(HANDLE *)ORIG(0x2346E518) = saved_event;
    *(void **)ORIG(0x2346E51C) = saved_engine_lock;
    printf("closing: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the version, the languages and the configuration program ---- */

enum { E_VERSION, E_LANGS, E_CONFIG, E_DIALOG, E_KINDS };
static const char *const e_names[E_KINDS] = {"tts_version", "tts_get_langs", "tts_config", "tts_dialog"};

static void test_engine_info(int rounds)
{
    static uint8_t out[2][16];
    static uint32_t engine[2][CLOSE_GLOBALS], saved_engine[CLOSE_GLOBALS];
    uint8_t *const desc = (uint8_t *)ORIG(0x2347FAB8);
    uint8_t *const no_dll = (uint8_t *)ORIG(0x23483DB0);
    int32_t *const n_langs = (int32_t *)ORIG(0x234802E8);
    const uint8_t saved_desc0E = desc[0x0E], saved_desc10 = desc[0x10], saved_no_dll = *no_dll;
    const int32_t saved_langs = *n_langs;
    const DWORD saved_thread = *(DWORD *)ORIG(0x2346E520);
    const HANDLE saved_event = *(HANDLE *)ORIG(0x2346E518);
    void *const saved_engine_lock = *(void **)ORIG(0x2346E51C);
    static const int32_t starts[4] = {8, 14, 18, 1};
    long checks = 0, before = g_bad;
    char ctx[160];
    int kind, r, side, i;

    close_globals(saved_engine);
    for (kind = 0; kind < E_KINDS; ++kind) {
        const int n = rounds / 4 + 50;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0}, start, langs, a1, a2, a4, a5;
            uint32_t open, pages, exit_code, thread_handle, timer, thread_id;
            uint8_t running, debugger, is_host, d0E, d10, nd;
            HWND window;
            HANDLE event;
            void *lock;
            int mode;

            g_tseed = seed;
            start = one_in(4) ? starts[trnd() % 4] : 0;
            debugger = (uint8_t)one_in(5);
            is_host = (uint8_t)one_in(5);
            window = one_in(4) ? (HWND)(uintptr_t)0x1234 : NULL;
            switch (trnd() % 4) {
            case 0: exit_code = 0; break;
            case 1: exit_code = 1; break;
            case 2: exit_code = 0x80000000u; break;
            default: exit_code = trnd(); break;
            }
            d0E = (uint8_t)(trnd() % 3);
            d10 = (uint8_t)(trnd() % 3);
            nd = (uint8_t)(trnd() % 3);
            langs = (int32_t)(trnd() % 40);
            open = trnd() % 2;
            running = (uint8_t)(trnd() % 2);
            thread_handle = one_in(3) ? 0 : 0x4440;
            timer = one_in(3) ? 0 : 0x4441;
            thread_id = one_in(3) ? 0 : 0x777;
            event = one_in(3) ? NULL : (HANDLE)(uintptr_t)0x888;
            lock = one_in(2) ? NULL : (void *)(uintptr_t)0x5550;
            pages = trnd() & 0xFFFF;
            for (i = 0; i < 5; ++i)
                if (one_in(3)) pages |= 0x20000u << i;
            if (one_in(8)) pages |= 0xFFC00000u & trnd();
            a1 = (int32_t)trnd();
            a2 = (int32_t)trnd();
            a4 = (int32_t)trnd();
            a5 = (int32_t)trnd();
            mode = (int)(trnd() % 6); /* 0 to 2: good pointers; 3: NULL; 4 and 5: one that faults */

            for (side = 0; side < 2; ++side) {
                uint8_t *const o = out[side];
                g_side = side;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                memset(o, 0xA5, sizeof out[side]);
                g_start_result = start;
                g_debugger_result = debugger;
                g_is_host_result = is_host;
                g_window_result = window;
                g_exit_result = exit_code;
                desc[0x0E] = d0E;
                desc[0x10] = d10;
                *no_dll = nd;
                *n_langs = langs;
                *(uint32_t *)ORIG(0x2346E528) = open;
                *(uint8_t *)ORIG(0x2346E525) = running;
                *(uint32_t *)ORIG(0x2346E510) = thread_handle;
                *(uint32_t *)ORIG(0x2346E984) = timer;
                *(DWORD *)ORIG(0x2346E520) = thread_id;
                *(HANDLE *)ORIG(0x2346E518) = event;
                *(void **)ORIG(0x2346E51C) = lock;
                hooks(1);
                close_hooks(1);
                startup_hooks(1, 1);
                switch (kind) {
                case E_VERSION: {
                    oo_version_info *const v =
                        mode == 3 ? NULL : mode >= 4 ? (oo_version_info *)(uintptr_t)0x10 : (oo_version_info *)o;
                    ret[side] = side ? oo_tts_version(v)
                                     : ((int32_t(__stdcall *)(oo_version_info *))ORIG(0x23402FF0))(v);
                    break;
                }
                case E_LANGS: {
                    int32_t *const c = mode == 4 ? (int32_t *)(uintptr_t)0x10 : (int32_t *)o;
                    const void **const l = mode == 5 ? (const void **)(uintptr_t)0x10 : (const void **)(o + 8);
                    ret[side] = side ? oo_tts_get_langs(c, l)
                                     : ((int32_t(__stdcall *)(int32_t *, const void **))ORIG(0x23404C20))(c, l);
                    break;
                }
                case E_CONFIG:
                    ret[side] = side ? oo_tts_config() : ((int32_t(__stdcall *)(void))ORIG(0x23403140))();
                    break;
                default:
                    ret[side] = side ? oo_tts_dialog(a1, a2, pages, a4, a5)
                                     : ((int32_t(__stdcall *)(int32_t, int32_t, uint32_t, int32_t, int32_t))ORIG(
                                           0x234031C0))(a1, a2, pages, a4, a5);
                    break;
                }
                startup_hooks(0, 1);
                close_hooks(0);
                hooks(0);
                close_globals(engine[side]);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", e_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || g_ev[0][i].value != g_ev[1][i].value) {
                        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, call %d: kind %d/%d",
                                    e_names[kind], r, seed, i, g_ev[0][i].kind, g_ev[1][i].kind);
                        fail("calls", ctx);
                        break;
                    }
            }
            if (memcmp(out[0], out[1], sizeof out[0])) fail("what it gave", ctx);
            if (memcmp(engine[0], engine[1], sizeof engine[0])) fail("the engine's globals", ctx);
        }
    }
    desc[0x0E] = saved_desc0E;
    desc[0x10] = saved_desc10;
    *no_dll = saved_no_dll;
    *n_langs = saved_langs;
    *(uint32_t *)ORIG(0x2346E528) = saved_engine[0];
    *(uint32_t *)ORIG(0x2346E52C) = saved_engine[1];
    *(uint8_t *)ORIG(0x2346E525) = (uint8_t)saved_engine[2];
    *(uint32_t *)ORIG(0x2346E510) = saved_engine[3];
    *(uint32_t *)ORIG(0x2346E984) = saved_engine[4];
    *(DWORD *)ORIG(0x2346E520) = saved_thread;
    *(HANDLE *)ORIG(0x2346E518) = saved_event;
    *(void **)ORIG(0x2346E51C) = saved_engine_lock;
    g_start_result = 0;
    g_debugger_result = g_is_host_result = 0;
    g_window_result = NULL;
    g_exit_result = 0;
    printf("version, languages and configuration: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- start-up and opening: TTSStartUp, TTSOpen and TTS_Open ---- */

enum { O_STARTUP, O_OPEN, O_SDK_OPEN, O_KINDS };
static const char *const o_names[O_KINDS] = {"tts_startup", "tts_open", "sdk_open"};

static void test_open(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    /* the four the original takes: 44100 Hz is OpenOrpheus's own, made from 22050 (src/engine/doubled.h) */
    static const int32_t rates[4] = {22050, 11025, 16000, 8000};
    static const int32_t starts[4] = {8, 14, 18, 1};
    static uint32_t tables[2][33], engine[2][CLOSE_GLOBALS], saved_engine[CLOSE_GLOBALS], saved_table[33];
    static uint8_t freed[MAX_NODES];
    wchar_t *folder = (wchar_t *)ORIG(0x2347FACA), saved_folder[262];
    uint8_t *const desc = (uint8_t *)ORIG(0x2347FAB8);
    int32_t *const speech = (int32_t *)ORIG(0x2347B338), *const rate = (int32_t *)ORIG(0x2347B33C);
    const int32_t saved_speech = *speech, saved_rate = *rate;
    const uint8_t saved_expired = desc[0x11];
    const DWORD saved_thread = *(DWORD *)ORIG(0x2346E520);
    const HANDLE saved_event = *(HANDLE *)ORIG(0x2346E518);
    void *const saved_engine_lock = *(void **)ORIG(0x2346E51C);
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    memcpy(saved_folder, folder, sizeof saved_folder);
    memcpy(saved_table, ORIG(0x23456410), sizeof saved_table);
    close_globals(saved_engine);
    wcscpy_s(folder, 262, L"T:\\");
    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < O_KINDS; ++kind) {
        const int n = kind == O_STARTUP ? rounds / 10 + 30 : rounds / 25 + 20;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            /* a voice list always, as when the engine has started: destroying
             * a channel releases its voices from the list without looking */
            const int p = (int)(rnd() % 3), voices = 1;
            int32_t ret[2] = {0, 0};
            uint32_t got[2] = {0xDEAD, 0xDEAD};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", o_names[kind], r, seed);
                fflush(stdout);
            }
            if (kind != O_STARTUP) fake_folder();
            for (side = 0; side < 2; ++side) {
                const oo_res_tables saved_res = *oo_global_res_tables();
                oo_channel **const table = (oo_channel **)ORIG(0x23456410);
                int32_t method;
                oo_audio_fn callback;
                int k, fill;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                oo_global_res_tables()->refs = 0;
                if (voices && kind != O_STARTUP) fake_voice_list(1);
                /* the engine as the round has it */
                g_start_result = one_in(12) ? starts[trnd() % 4] : 0;
                g_debugger_result = (uint8_t)one_in(16);
                g_device_result = one_in(3) ? 2 : 0;
                *speech = one_in(6) ? 0 : one_in(8) ? 2 : 1;
                desc[0x11] = (uint8_t)one_in(16);
                *rate = rates[trnd() % 4];
                /* often none open and the engine running, as for the first channel:
                 * the stop then ends the engine thread */
                *(uint32_t *)ORIG(0x2346E528) = one_in(14) ? 32 + trnd() % 3 : one_in(2) ? 0 : trnd() % 32;
                *(uint8_t *)ORIG(0x2346E525) = (uint8_t)!one_in(4);
                *(uint32_t *)ORIG(0x2346E510) = one_in(3) ? 0 : 0x4440;
                *(uint32_t *)ORIG(0x2346E984) = one_in(3) ? 0 : 0x4441;
                *(DWORD *)ORIG(0x2346E520) = one_in(3) ? 0 : 0x777;
                *(HANDLE *)ORIG(0x2346E518) = one_in(3) ? NULL : (HANDLE)(uintptr_t)0x888;
                *(void **)ORIG(0x2346E51C) = one_in(2) ? NULL : (void *)(uintptr_t)0x5550;
                g_close_mute_waits = (int)(trnd() % 6);
                g_close_release_waits = 100;
                /* channels already open: none, some, all of 1 to 31, or channel 0 */
                for (k = 0; k < 33; ++k) table[k] = NULL;
                fill = one_in(8) ? 2 : (int)(trnd() % 4);
                if (fill == 2 && !one_in(4)) fill = 1;
                for (k = 0; k < 33; ++k) {
                    const int open = fill == 1 ? one_in(3) : fill == 2 ? k >= 1 && k < 32 : fill == 3 ? k == 0 : 0;
                    if (open) table[k] = (oo_channel *)tnew(sizeof(oo_channel));
                }
                /* the high-water mark: often the slot the channel will take */
                for (k = 1; k < 32 && table[k]; ++k) {}
                *(uint32_t *)ORIG(0x2346E52C) = one_in(3) ? (uint32_t)k : trnd() % 34;
                /* methods 1 (with a callback) and 2 succeed; 0 loads the internal
                 * device, whose opening fails here (no audio DLL) */
                method = kind == O_SDK_OPEN ? 0 : one_in(4) ? (int32_t)(trnd() % 5) - 1 : 1 + (int32_t)(trnd() % 2);
                callback = one_in(5) ? NULL : some_callback;
                _control87(pcs[p], _MCW_PC);
                x87_set_pc(model_pcs[p]);
                hooks(1);
                channel_hooks(1);
                close_hooks(1);
                startup_hooks(1, 1);
                switch (kind) {
                case O_STARTUP:
                    ret[side] = side ? oo_tts_startup() : ((int32_t(__stdcall *)(void))ORIG(0x23402F70))();
                    break;
                case O_OPEN:
                    ret[side] = side ? oo_tts_open(&got[side], method, callback)
                                     : ((int32_t(__stdcall *)(uint32_t *, int32_t, oo_audio_fn))ORIG(0x23404F60))(
                                           &got[side], method, callback);
                    break;
                default: ret[side] = side ? oo_sdk_open() : ((int32_t(__stdcall *)(void))ORIG(0x23407CB0))(); break;
                }
                startup_hooks(0, 1);
                close_hooks(0);
                channel_hooks(0);
                hooks(0);
                _control87(_PC_53, _MCW_PC);
                x87_set_pc(X87_PC53);
                memcpy(tables[side], table, sizeof tables[side]);
                close_globals(engine[side]);
                if (voices && kind != O_STARTUP) fake_voice_list(0);
                *oo_global_res_tables() = saved_res;
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, voices %d, precision %d", o_names[kind],
                        r, seed, voices, (int)model_pcs[p]);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (got[0] != got[1]) fail("channel number", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of allocations, frees and calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        _snprintf_s(ctx + strlen(ctx), sizeof ctx - strlen(ctx), _TRUNCATE, ", event %d of kind %d", i,
                                    g_ev[0][i].kind);
                        fail("allocations, frees and calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                o_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was built", ctx);
                    break;
                }
            }
            for (i = 0; i < 33; ++i)
                if (!same_value(tables[0][i], tables[1][i])) {
                    fail("the channel table", ctx);
                    break;
                }
            if (memcmp(engine[0], engine[1], sizeof engine[0])) fail("the engine's globals", ctx);
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    memcpy(folder, saved_folder, sizeof saved_folder);
    memcpy(ORIG(0x23456410), saved_table, sizeof saved_table);
    *speech = saved_speech;
    *rate = saved_rate;
    desc[0x11] = saved_expired;
    *(uint32_t *)ORIG(0x2346E528) = saved_engine[0];
    *(uint32_t *)ORIG(0x2346E52C) = saved_engine[1];
    *(uint8_t *)ORIG(0x2346E525) = (uint8_t)saved_engine[2];
    *(uint32_t *)ORIG(0x2346E510) = saved_engine[3];
    *(uint32_t *)ORIG(0x2346E984) = saved_engine[4];
    *(DWORD *)ORIG(0x2346E520) = saved_thread;
    *(HANDLE *)ORIG(0x2346E518) = saved_event;
    *(void **)ORIG(0x2346E51C) = saved_engine_lock;
    g_start_result = g_device_result = 0;
    g_debugger_result = 0;
    printf("start-up and opening: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- phonemes to speech: TTSPTS as far as it goes before synthesis, and
 * its characters as symbols ---- */

enum { PT_PTS, PT_SDK_PTS, PT_UNITS, PT_SDK_UNITS, PT_PROS, PT_SDK_PROS, PT_CHARS, PT_KINDS };
static const char *const pt_names[PT_KINDS] = {"tts_pts", "sdk_pts", "tts_get_units", "sdk_get_units",
                                               "tts_get_pros", "sdk_get_pros", "syms_from_chars"};
typedef int32_t(__stdcall *get_units_fn)(uint32_t, uint32_t, const oo_tts_param *, uint32_t, const uint16_t *,
                                         uint32_t, const uint16_t *, oo_position **);
typedef int32_t(__stdcall *get_pros_fn)(uint32_t, uint32_t, const oo_tts_param *, uint32_t, const uint16_t *, uint32_t,
                                        const uint16_t *, uint32_t **, uint16_t **);
typedef int32_t(__stdcall *sdk_units_fn)(uint32_t, const oo_tts_param *, uint32_t, const uint16_t *, uint32_t,
                                         const uint16_t *, oo_position **);
typedef int32_t(__stdcall *sdk_pros_fn)(uint32_t, const oo_tts_param *, uint32_t, const uint16_t *, uint32_t,
                                        const uint16_t *, uint32_t **, uint16_t **);

typedef void(__cdecl *syms_from_chars_fn)(const oo_char_table *, oo_sym *, const uint16_t *, uint32_t);

/* A voice list in which every voice that a lookup can find is in use and
 * has no language data: TTSPTS then stops with 8 before it synthesises. */
static void tpts_voices(void)
{
    oo_voice_list *list = (oo_voice_list *)ORIG(0x2346E758);
    const int32_t n = (int32_t)(trnd() % 5);
    oo_voice_entry *v = (oo_voice_entry *)tnew(5 * sizeof(oo_voice_entry));
    int32_t k;
    for (k = 0; k < n; ++k) {
        v[k].lang = (int16_t)(1 + trnd() % 5);
        v[k].users = 1 + (int32_t)(trnd() % 3);
        v[k].file = (int32_t)(trnd() % 4);
        v[k].lang_data = NULL;
    }
    list->count = n;
    list->entries = v;
}

static void test_pts(int rounds)
{
    static uint8_t out[2][40 * 20];
    static uint32_t saved_table[33], tables[2][33];
    static uint8_t saved_langs[4 + 140 * 4], saved_list[sizeof(oo_voice_list)];
    static uint8_t freed[MAX_NODES];
    uint8_t *const langs = (uint8_t *)ORIG(0x234802E8);
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    memcpy(saved_table, ORIG(0x23456410), sizeof saved_table);
    memcpy(saved_langs, langs, sizeof saved_langs);
    memcpy(saved_list, ORIG(0x2346E758), sizeof saved_list);
    /* four languages, ids 1 to 4 */
    *(int32_t *)langs = 4;
    for (i = 0; i < 4; ++i) *(int32_t *)(langs + 8 + 140 * i) = i + 1;
    for (kind = 0; kind < PT_KINDS; ++kind) {
        const int n = rounds / 4 + 40;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0};
            for (side = 0; side < 2; ++side) {
                oo_channel **const table = (oo_channel **)ORIG(0x23456410);
                uint16_t chars[40];
                oo_tts_param params[4];
                uint32_t number, n_params, n_phon, n_pros, k;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                memset(out[side], 0xA5, sizeof out[side]);
                for (k = 0; k < 40; ++k) chars[k] = (uint16_t)(one_in(4) ? trnd() % 200 : 'a' + trnd() % 30);
                if (kind == PT_CHARS) {
                    oo_char_table t;
                    const uint32_t count = trnd() % 41;
                    oo_sym *dst = one_in(10) ? NULL : (oo_sym *)out[side];
                    tchar_table(&t);
                    hooks(1);
                    if (side) oo_syms_from_chars(&t, dst, chars, count);
                    else ((syms_from_chars_fn)ORIG(0x234193B0))(&t, dst, chars, count);
                    hooks(0);
                } else {
                    for (k = 0; k < 33; ++k) table[k] = NULL;
                    for (k = 0; k < 33; ++k) {
                        oo_channel *ch;
                        if (!one_in(3) && k != 0) continue;
                        ch = (oo_channel *)tnew(sizeof(oo_channel));
                        ch->lock = (void *)(uintptr_t)0x9000;
                        ch->synth = (oo_synth *)tnew(sizeof(oo_synth));
                        ch->synth->param_values[12] = (int32_t)(trnd() % 6) - 1; /* the language */
                        ch->synth->param_values[7] = (int32_t)(trnd() % 3);      /* the voice */
                        table[k] = ch;
                    }
                    if (one_in(10)) table[0] = NULL;
                    tpts_voices();
                    number = one_in(4) ? 0 : trnd() % 36;
                    n_params = one_in(3) ? 0 : 1 + trnd() % 4;
                    for (k = 0; k < 4; ++k) {
                        params[k].text_index = trnd() % 8;
                        params[k].phon_index = trnd() % 8;
                        params[k].kind = trnd() % 20;
                        params[k].value = (int32_t)(trnd() % 300);
                    }
                    n_phon = one_in(6) ? 0 : 1 + trnd() % 20;
                    n_pros = one_in(6) ? 0 : 1 + trnd() % 20;
                    g_wait_result = one_in(6) ? WAIT_TIMEOUT : WAIT_OBJECT_0;
                    hooks(1);
                    api_hooks(1);
                    {
                        const oo_tts_param *const pp = one_in(6) ? NULL : params;
                        const uint16_t *const ph = chars, *const pr = chars + 20;
                        /* what the refusals leave untouched */
                        oo_position **const units = (oo_position **)out[side];
                        uint32_t **const durations = (uint32_t **)out[side];
                        uint16_t **const pitches = (uint16_t **)(out[side] + 8);
                        switch (kind) {
                        case PT_PTS:
                            ret[side] = side ? oo_tts_pts(number, n_params, pp, n_phon, ph, n_pros, pr)
                                             : ((int32_t(__stdcall *)(uint32_t, uint32_t, const oo_tts_param *, uint32_t,
                                                                      const uint16_t *, uint32_t,
                                                                      const uint16_t *))ORIG(0x23405270))(
                                                   number, n_params, pp, n_phon, ph, n_pros, pr);
                            break;
                        case PT_SDK_PTS:
                            ret[side] = side ? oo_sdk_pts(n_params, pp, n_phon, ph, n_pros, pr)
                                             : ((int32_t(__stdcall *)(uint32_t, const oo_tts_param *, uint32_t,
                                                                      const uint16_t *, uint32_t,
                                                                      const uint16_t *))ORIG(0x23407DD0))(
                                                   n_params, pp, n_phon, ph, n_pros, pr);
                            break;
                        case PT_UNITS:
                            ret[side] = side ? oo_tts_get_units(number, n_params, pp, n_phon, ph, n_pros, pr, units)
                                             : ((get_units_fn)ORIG(0x23403D40))(number, n_params, pp, n_phon, ph,
                                                                                n_pros, pr, units);
                            break;
                        case PT_SDK_UNITS:
                            ret[side] = side ? oo_sdk_get_units(n_params, pp, n_phon, ph, n_pros, pr, units)
                                             : ((sdk_units_fn)ORIG(0x23407E40))(n_params, pp, n_phon, ph, n_pros, pr,
                                                                                units);
                            break;
                        case PT_PROS:
                            ret[side] = side ? oo_tts_get_pros(number, n_params, pp, n_phon, ph, n_pros, pr, durations,
                                                               pitches)
                                             : ((get_pros_fn)ORIG(0x234054F0))(number, n_params, pp, n_phon, ph,
                                                                               n_pros, pr, durations, pitches);
                            break;
                        default:
                            ret[side] = side ? oo_sdk_get_pros(n_params, pp, n_phon, ph, n_pros, pr, durations, pitches)
                                             : ((sdk_pros_fn)ORIG(0x23407E00))(n_params, pp, n_phon, ph, n_pros, pr,
                                                                               durations, pitches);
                            break;
                        }
                    }
                    api_hooks(0);
                    hooks(0);
                    memcpy(tables[side], table, sizeof tables[side]);
                }
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", pt_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (memcmp(out[0], out[1], sizeof out[0])) fail("the symbols", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i)
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d at +0x%X", pt_names[kind], r,
                                seed, i, (unsigned)g_diff_at);
                    fail("what is left", ctx);
                    break;
                }
            if (kind != PT_CHARS)
                for (i = 0; i < 33; ++i)
                    if (!same_value(tables[0][i], tables[1][i])) {
                        fail("the channel table", ctx);
                        break;
                    }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    memcpy(ORIG(0x23456410), saved_table, sizeof saved_table);
    memcpy(langs, saved_langs, sizeof saved_langs);
    memcpy(ORIG(0x2346E758), saved_list, sizeof saved_list);
    printf("phonemes to speech: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- an utterance's start: the next utterance, two positions to a
 * phoneme, the positions' levels, the pitch's sentence state ---- */

enum { PR_NEXT, PR_SPLIT, PR_LEVELS, PR_PITCH, PR_KINDS };
static const char *const pr_names[PR_KINDS] = {"synth_next_utterance", "synth_split_positions", "synth_levels",
                                               "pitch"};

typedef uint8_t(__fastcall *next_utterance_fn)(oo_synth *, void *, oo_unit_queue *);
typedef void(__fastcall *synth0_fn)(oo_synth *, void *);
typedef void(__fastcall *pitch0_fn)(oo_pitch *, void *);
typedef int32_t(__fastcall *pitch_question_fn)(oo_pitch *, void *, uint8_t, const oo_sym *);
typedef int32_t(__fastcall *pitch_ending_fn)(oo_pitch *, void *, const oo_sym *);
typedef oo_sym *(__cdecl *sym_newline_fn)(oo_sym *, int16_t);

/* A symbol as the unit queue holds them: the endings, the class flags and
 * the marks an utterance's start looks at. In a run (run 1 to 3) nothing
 * ends or cuts the utterance, so that it reaches a limit: with every flag
 * (476 for 0xC000), without 0xC000 (492 for 0x1000), without 0x1000 too
 * (499 in all). Otherwise it may end it, cut it, or be a boundary. */
static void tprep_sym(oo_sym *y, int run)
{
    static const uint16_t codes[] = {'a', 'b', '.', '?', '!', ':', 10, ',', 32};
    static const uint16_t flagsets[] = {0, 0x0200, 0x2000, 0x1000, 0x8000, 0x9000, 0x8200, 0xC000, 0x4000};
    static const uint16_t keep[4] = {0xFFFF, 0xBFFF, 0x3FFF, 0x2FFF};
    static const int sets[4] = {9, 8, 4, 3};
    y->code = (uint16_t)trnd();
    y->code2 = !run && one_in(12) ? 0xE7FF : codes[trnd() % 9];
    y->flags = flagsets[trnd() % sets[run]];
    if (one_in(4)) y->flags = (uint16_t)(y->flags | (trnd() & 0x0FFF));
    y->flags = (uint16_t)(y->flags & keep[run]);
    y->f06 = (uint16_t)trnd();
    y->voice_key = trnd();
    y->f0C = one_in(8) ? (uint16_t)(one_in(2) ? 'q' : 'Q') : (uint16_t)(trnd() % 200);
    y->f0E = (uint16_t)((trnd() & 0xFFEF) | (!run && one_in(30) ? 0x10 : 0));
    y->f10 = (uint16_t)trnd();
    y->f12 = (uint16_t)trnd();
}

/* A unit queue with n symbols, built by the C list (on both sides alike);
 * a run's last three may end it. */
static oo_unit_queue *tprep_queue(int n, int run)
{
    oo_unit_queue *q = (oo_unit_queue *)tnew(sizeof(oo_list));
    oo_sym y;
    int k;
    oo_list_init(q, 2, 16, (int32_t)sizeof(oo_sym));
    for (k = 0; k < n; ++k) {
        tprep_sym(&y, k < n - 3 ? run : 0);
        oo_list_push(q, &y);
    }
    if (one_in(6)) q->busy = 0;
    return q;
}

/* Positions as an utterance's preparation leaves them for the halving: up
 * to ten parts each, the kinds and marks it looks at. */
static void tprep_positions(oo_synth *s, int count)
{
    int k, j;
    for (k = 0; k < count + 4; ++k) {
        oo_position *p = &s->positions[k];
        p->flags = (uint16_t)(one_in(4) ? (one_in(2) ? 0x8000 : 0x4000) | (trnd() & 0x3FFF) : trnd() & 0x3FFF);
        p->ratio_num = (uint16_t)trnd();
        p->ratio_den = (uint16_t)(one_in(10) ? 0 : trnd() % 600);
        p->place = (uint16_t)(trnd() % 4);
        p->parts = (int32_t)(trnd() % 11);
        for (j = 0; j < 20; ++j) p->part[j] = one_in(10) ? (int32_t)trnd() : (int32_t)(trnd() % 300);
        p->mem7C = (void *)(uintptr_t)(one_in(2) ? 0 : trnd());
        p->w8A = (uint16_t)(one_in(2) ? 0 : trnd());
        p->w8E = (uint16_t)(trnd() % 3);
        p->w90 = (uint16_t)(trnd() % 3);
        if (one_in(3)) p->parts = 2;
        p->kind = (uint16_t)(trnd() % 9);
    }
}

/* A voice with segment and unit tables, and positions that point into
 * them, ended by a boundary. */
static void tprep_levels(oo_synth *s)
{
    oo_voice_header *v = (oo_voice_header *)tnew(0x30C);
    oo_segment *seg = (oo_segment *)tnew(8 * sizeof(oo_segment));
    oo_unit_record *u = (oo_unit_record *)tnew(64 * sizeof(oo_unit_record));
    const int n = 1 + (int)(trnd() % 40);
    int k;
    v->sample_rate = (uint16_t)(one_in(8) ? 0 : one_in(2) ? 16000 + trnd() % 6050 : trnd());
    for (k = 0; k < 8; ++k) seg[k].duration = (uint16_t)(one_in(6) ? 0 : trnd() % 800);
    for (k = 0; k < 64; ++k) {
        u[k].peak = (int16_t)(one_in(4) ? (int16_t)trnd() : (int16_t)(trnd() % 1500));
        u[k].length = (uint16_t)(trnd() % 400);
    }
    v->segments = seg;
    v->units = u;
    s->voice = v;
    for (k = 1; k <= n; ++k) {
        oo_position *p = &s->positions[k];
        p->code = (uint16_t)(trnd() % 0xE7FF);
        p->flags = (uint16_t)(one_in(5) ? 0x8000 : trnd() & 0x7FFF);
        p->segment = trnd() % 8;
        p->unit = 1 + (int32_t)(trnd() % 50);
        p->unit_count = (int32_t)(trnd() % 10) - 1;
        p->ratio_den = (uint16_t)trnd();
    }
    s->positions[n + 1].code = 0xE7FF;
}

static void test_prep(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    for (kind = 0; kind < PR_KINDS; ++kind) {
        const int n = kind == PR_PITCH ? rounds + 50 : rounds / 15 + 30;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            const int p = (int)(rnd() % 3);
            int32_t ret[2] = {0, 0};
            for (side = 0; side < 2; ++side) {
                oo_synth *s = NULL;
                oo_unit_queue *q = NULL;
                oo_pitch *pt = NULL;
                oo_sym *y = NULL;
                int16_t nl_kind = 0;
                uint8_t marked = 0;
                int what = 0;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                hooks(1);
                alloc_hooks(1);
                switch (kind) {
                case PR_NEXT: {
                    const int mode = (int)(trnd() % 5); /* short, mixed, or a run to each limit */
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    if (mode == 0) q = tprep_queue((int)(trnd() % 12), 0);
                    else if (mode == 1) q = tprep_queue((int)(trnd() % 200), 0);
                    else q = tprep_queue(470 + (int)(trnd() % 40), mode - 1);
                    break;
                }
                case PR_SPLIT:
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    s->voice = (oo_voice_header *)tnew(0x30C);
                    s->voice->flags = trnd() | (one_in(6) ? 0 : 0x100u);
                    if (one_in(6)) s->voice->flags &= ~0x100u;
                    s->f61AAC = (int32_t)(trnd() % 40);
                    tprep_positions(s, s->f61AAC);
                    break;
                case PR_LEVELS:
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    tprep_levels(s);
                    break;
                default:
                    pt = (oo_pitch *)tnew(sizeof(oo_pitch));
                    pt->question = (int32_t)(trnd() % 5);
                    y = (oo_sym *)tnew(sizeof(oo_sym));
                    tprep_sym(y, 0);
                    marked = (uint8_t)(trnd() % 3);
                    nl_kind = (int16_t)((int32_t)(trnd() % 4) - 1);
                    what = (int)(trnd() % 4);
                    break;
                }
                _control87(pcs[p], _MCW_PC);
                x87_set_pc(model_pcs[p]);
                switch (kind) {
                case PR_NEXT:
                    ret[side] = side ? oo_synth_next_utterance(s, q)
                                     : ((next_utterance_fn)ORIG(0x23412E00))(s, NULL, q);
                    break;
                case PR_SPLIT:
                    if (side) oo_synth_split_positions(s);
                    else ((synth0_fn)ORIG(0x23413B00))(s, NULL);
                    break;
                case PR_LEVELS:
                    if (side) oo_synth_levels(s);
                    else ((synth0_fn)ORIG(0x2340DB80))(s, NULL);
                    break;
                default:
                    switch (what) {
                    case 0:
                        if (side) oo_pitch_reset(pt);
                        else ((pitch0_fn)ORIG(0x23410FE0))(pt, NULL);
                        break;
                    case 1:
                        ret[side] = side ? oo_pitch_question(pt, marked, y)
                                         : ((pitch_question_fn)ORIG(0x23411040))(pt, NULL, marked, y);
                        break;
                    case 2:
                        ret[side] = side ? oo_pitch_ending(pt, y) : ((pitch_ending_fn)ORIG(0x234110A0))(pt, NULL, y);
                        break;
                    default:
                        ret[side] = side ? (oo_sym_newline(y, nl_kind) == y)
                                         : (((sym_newline_fn)ORIG(0x23421B20))(y, nl_kind) == y);
                        break;
                    }
                    break;
                }
                _control87(_PC_53, _MCW_PC);
                x87_set_pc(X87_PC53);
                alloc_hooks(0);
                hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, precision %d", pr_names[kind], r, seed,
                        (int)model_pcs[p]);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                pr_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("an utterance's start: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the segments' LUNT rules: finding a rule for a position, and the
 * positions' join parameters from the segments the rules name ---- */

/* Positions' phonemes, sorted (the indexes' keys are), and the class codes
 * the positions' tests know, with digits and two they do not. */
static const uint16_t g_lalpha[6] = {32, '.', 'a', 'b', 'c', 'd'};
static const uint16_t g_lclass[20] = {0xE720, 0xE721, 0xE723, 0xE724, 0xE72E, 0xE73A, 0xE73C, 0xE75E, 0xE730, 0xE731,
                                      0xE732, 0xE733, 0xE734, 0xE735, 0xE736, 0xE737, 0xE738, 0xE739, 0xE72A, 0xE750};

/* Rules and positions take three of the phonemes, so that rules match far
 * enough for their class codes to be tested. */
static uint16_t tlunt_elem(void) { return one_in(2) ? g_lclass[trnd() % 20] : g_lalpha[2 + trnd() % 3]; }

/* A list of one to three rules, then 0xE7FF. With `values`, every rule
 * gives one value below it. */
static void tlunt_list(uint16_t *data, uint32_t *at, uint32_t values)
{
    const uint32_t rules = 1 + trnd() % 3;
    uint32_t r, j, n;
    for (r = 0; r < rules; ++r) {
        n = trnd() % 3;
        for (j = 0; j < n; ++j) data[(*at)++] = tlunt_elem();
        n = trnd() % 3;
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = tlunt_elem();
        n = trnd() % 3;
        for (j = 0; j < n; ++j) data[(*at)++] = tlunt_elem();
        n = values ? 1 : trnd() % 3;
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = (uint16_t)(values ? trnd() % values : trnd());
    }
    data[(*at)++] = 0xE7FF;
}

/* An index of one key (which 1) or two (which 2) in a LUNT table. */
static void tlunt_index(oo_rule_table *t, int which, uint32_t values)
{
    uint16_t *keys = (uint16_t *)tnew(2 * 6), *data = (uint16_t *)tnew(2 * TRULE_WORDS);
    uint32_t n = 0, i, count, at = 0, *w;
    for (i = 0; i < 6; ++i)
        if (!one_in(4)) keys[n++] = g_lalpha[i];
    count = which == 1 ? n : n * n;
    w = (uint32_t *)tnew(4 * (count ? count : 1));
    for (i = 0; i < count; ++i) {
        if (one_in(6)) {
            w[i] = 0xFFFFFFFFu;
        } else if ((i && one_in(4)) || at > TRULE_WORDS - 40) {
            w[i] = i ? w[i - 1] : 0xFFFFFFFFu;
        } else {
            w[i] = 2 * at;
            tlunt_list(data, &at, values);
        }
    }
    if (which == 1) {
        t->count1 = (int32_t)n;
        t->keys1 = one_in(10) ? NULL : (const uint8_t *)keys;
        t->words1 = (const uint8_t *)w;
        t->part[3] = (const uint8_t *)data;
    } else {
        t->count2 = (int32_t)n;
        t->keys2 = one_in(10) ? NULL : (const uint8_t *)keys;
        t->words2 = (const uint8_t *)w;
        t->part[4] = (const uint8_t *)data;
    }
}

/* Positions from p[0] to p[n - 1] between boundaries (no flags), the class
 * flags the tests look at, and boundaries after them too. */
static void tlunt_positions(oo_position *p, int n, int tail)
{
    int k;
    p[0].code = 0xE7FF;
    p[0].flags = 0;
    for (k = 1; k < n - 1; ++k) {
        /* each flag the tests look at on its own, and a low nibble up to 15 */
        uint16_t f = (uint16_t)(trnd() % 16);
        if (one_in(5)) f |= 0x4000;
        if (one_in(5)) f |= 0x8000;
        if (one_in(3)) f |= 0x800;
        if (one_in(3)) f |= (uint16_t)(trnd() & 0x780);
        if (one_in(3)) f |= 0x040;
        if (one_in(3)) f |= 0x020;
        if (one_in(3)) f |= 0x010;
        if (one_in(3)) f |= 0x400;
        p[k].code = g_lalpha[2 + trnd() % 3];
        p[k].flags = f;
    }
    for (k = n - 1; k < n + tail; ++k) {
        p[k].code = 0xE7FF;
        p[k].flags = 0;
    }
}

enum { LU_FIND, LU_CHOOSE, LU_KINDS };
static const char *const lu_names[LU_KINDS] = {"lunt_find", "synth_choose_segments"};
typedef int16_t(__cdecl *lunt_find_fn)(const oo_voice_header *, oo_position *, int16_t *);

static void test_lunt(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    for (kind = 0; kind < LU_KINDS; ++kind) {
        const int n = kind == LU_FIND ? rounds * 10 + 300 : rounds / 15 + 40;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0};
            int16_t found[2][2] = {{0x5A5A, 0x5A5A}, {0x5A5A, 0x5A5A}};
            for (side = 0; side < 2; ++side) {
                oo_voice_header *v;
                oo_synth *s = NULL;
                oo_position *arr = NULL, *p = NULL;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                v = (oo_voice_header *)tnew(0x30C);
                if (kind == LU_FIND) {
                    const int npos = 4 + (int)(trnd() % 30);
                    tlunt_index(&v->lunt, 1, 0);
                    tlunt_index(&v->lunt, 2, 0);
                    arr = (oo_position *)tnew((size_t)(npos + 4) * sizeof(oo_position));
                    tlunt_positions(arr, npos, 4);
                    p = &arr[1 + trnd() % (uint32_t)(npos - 2)];
                } else {
                    /* LCND: values index it; e and e + 1 there, an UHDR record's
                     * index; UHDR: a count and a first segment; the segments */
                    const uint32_t nl = 24, nu = 8, ns = 40;
                    int32_t *lcnd = (int32_t *)tnew(4 * nl);
                    uint8_t *uhdr = (uint8_t *)tnew(8 * nu);
                    oo_segment *seg = (oo_segment *)tnew(ns * sizeof(oo_segment));
                    const int npos = 4 + (int)(trnd() % 40);
                    uint32_t k;
                    /* each value serves both as an index into LCND and as an
                     * UHDR record's: 0 (none) or 1 to 7 */
                    for (k = 0; k < nl; ++k) lcnd[k] = one_in(4) ? 0 : 1 + (int32_t)(trnd() % (nu - 1));
                    for (k = 0; k < nu; ++k) {
                        const int16_t c = (int16_t)(trnd() % 5) - (one_in(8) ? 2 : 0);
                        const int32_t first = (int32_t)(trnd() % (ns - 5));
                        memcpy(uhdr + 8 * k, &c, 2);
                        memcpy(uhdr + 8 * k + 4, &first, 4);
                    }
                    v->lcnd = (const uint8_t *)lcnd;
                    v->uhdr = uhdr;
                    v->segments = seg;
                    tlunt_index(&v->lunt, 1, nl);
                    tlunt_index(&v->lunt, 2, nl);
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    s->voice = v;
                    tlunt_positions(&s->positions[1], npos, 8);
                }
                hooks(1);
                switch (kind) {
                case LU_FIND:
                    ret[side] = side ? oo_lunt_find(v, p, found[side])
                                     : ((lunt_find_fn)ORIG(0x23421010))(v, p, found[side]);
                    break;
                default:
                    if (side) oo_synth_choose_segments(s);
                    else ((synth0_fn)ORIG(0x23413920))(s, NULL);
                    break;
                }
                hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", lu_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (memcmp(found[0], found[1], sizeof found[0])) fail("what it found", ctx);
            if (g_nev[0] != g_nev[1]) fail("number of calls", ctx);
            memset(freed, 0, sizeof freed);
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                lu_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("segments' rules: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the cursor: an utterance's start, the step from unit to unit and
 * from position to position, and the formant voices' tracks ---- */

#define TCU_SEGS 12
#define TCU_UNITS 160 /* units start before 60, for positions and segments */
#define TCU_TUNITS 24 /* units the tracks know: SPKR's second list */
#define TCU_RECS 6    /* the tracks' records: its third */

typedef void(__fastcall *tracks_plan_fn)(oo_tracks *, void *, int32_t, int32_t);
typedef void(__fastcall *tracks_shift_fn)(oo_tracks *, void *, int32_t, const void *, int32_t);
typedef uint8_t(__fastcall *this_u8_fn)(void *, void *);
typedef int32_t(__cdecl *ms_speed_fn)(int32_t, int32_t);

/* Durations: often 0, sometimes negative, small enough that a period added
 * to them stays a positive int16 (the original divides by a sum with it). */
static int16_t tcu_ms(void) { return (int16_t)(one_in(4) ? 0 : one_in(6) ? -(int32_t)(trnd() % 60) : trnd() % 300); }

/* A track record whose rank often ties with others. */
static void tcu_rec(oo_track_rec *r)
{
    int k;
    r->rank = (int16_t)(one_in(6) ? (int16_t)trnd() : (int16_t)(10 * (trnd() % 4)));
    for (k = 0; k < 13; ++k) {
        r->target[k] = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)(trnd() % 4000));
        r->base[k] = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)((int32_t)(trnd() % 2000) - 1000));
        r->percent[k] = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)(trnd() % 101));
        r->own_ms[k] = tcu_ms();
        r->other_ms[k] = tcu_ms();
    }
}

static int32_t tcu_speed(void)
{
    if (one_in(3)) return 100;
    if (one_in(12)) return 0;
    return one_in(10) ? (int32_t)(trnd() % 2000) - 1000 : 10 + (int32_t)(trnd() % 400);
}

/* A voice with segments, units (one before the table's start, which a
 * position without units reads), and the tracks' SPKR lists. A rate of 0
 * only with `zero_rate`: the resampler's set-up divides by it, in the
 * original too, so a voice never has it there. */
static oo_voice_header *tcu_voice(int zero_rate)
{
    oo_voice_header *v = (oo_voice_header *)tnew(0x30C);
    oo_segment *seg = (oo_segment *)tnew(TCU_SEGS * sizeof(oo_segment));
    oo_unit_record *u = (oo_unit_record *)tnew((TCU_UNITS + 1) * sizeof(oo_unit_record)) + 1;
    int16_t *map = (int16_t *)tnew(TCU_TUNITS * 3 * sizeof(int16_t));
    oo_track_rec *recs = (oo_track_rec *)tnew(TCU_RECS * sizeof(oo_track_rec));
    /* the units' levels: random, level, or falling to none and staying
     * there (no rise at all: the seek's first bound is kept) */
    const int levels = (int)(trnd() % 4), fall = 20 + (int)(trnd() % 80);
    /* the units' joins: at the threshold, all below it (positions lose
     * theirs), or anything */
    const int joins = (int)(trnd() % 3);
    int k;

    v->sample_rate = (uint16_t)(zero_rate && one_in(8) ? 0 : one_in(2) ? 16000 : 8000 + trnd() % 14050);
    v->flags = (trnd() & ~0x100u) | (one_in(3) ? 0x100u : 0);
    for (k = 0; k < TCU_SEGS; ++k) {
        seg[k].code = (uint16_t)(one_in(3) ? 32 : trnd() % 300);
        seg[k].w1C = (uint16_t)(one_in(6) ? trnd() : trnd() % 600);
        seg[k].unit = (int32_t)(trnd() % 60);
        seg[k].unit_count = (int16_t)(one_in(10) ? -(int32_t)(trnd() % 3) : (int32_t)(trnd() % 30));
    }
    for (k = -1; k < TCU_UNITS; ++k) {
        if (levels == 0) u[k].peak = (int16_t)(one_in(4) ? 0 : (int32_t)(trnd() % 3000) - 500);
        else if (levels == 1) u[k].peak = (int16_t)(one_in(8) ? 0 : 700);
        else u[k].peak = (int16_t)(2000 - fall * (k + 1) > 0 ? 2000 - fall * (k + 1) : 0);
        if (joins == 0) u[k].params[OO_UP_JOIN] = (int16_t)(one_in(2) ? 50 : 49);
        else if (joins == 1) u[k].params[OO_UP_JOIN] = (int16_t)(trnd() % 50);
        else u[k].params[OO_UP_JOIN] = (int16_t)(one_in(10) ? (int16_t)trnd() : (int16_t)(trnd() % 101));
        u[k].start = (uint16_t)(one_in(8) ? trnd() : trnd() % 3000);
        u[k].length = (uint16_t)(one_in(8) ? trnd() : trnd() % 500);
    }
    for (k = 0; k < TCU_TUNITS; ++k) map[3 * k] = (int16_t)(trnd() % TCU_RECS);
    for (k = 0; k < TCU_RECS; ++k) tcu_rec(&recs[k]);
    v->segments = seg;
    v->units = u;
    v->spkr1 = map;
    v->spkr2 = recs;
    return v;
}

/* A position with units for the tracks (part[0..9], -1 for none) and their
 * durations (part[10..19]), a segment (or none) and units in the voice. */
static void tcu_position(oo_position *p)
{
    int j;
    p->code = (uint16_t)(one_in(3) ? 32 : trnd() % 300);
    p->flags = (uint16_t)trnd();
    p->w06 = (uint16_t)(one_in(6) ? trnd() : trnd() % 600);
    p->ratio_den = (uint16_t)(one_in(10) ? 0 : trnd() % 800);
    p->place = (uint16_t)(trnd() % 4);
    p->parts = one_in(10) ? 0 : 1 + (int32_t)(trnd() % 10);
    for (j = 0; j < 10; ++j) p->part[j] = one_in(6) ? -1 : (int32_t)(trnd() % TCU_TUNITS);
    for (j = 10; j < 20; ++j) p->part[j] = (int32_t)(one_in(10) ? trnd() % 3000 : trnd() % 300);
    if (one_in(3)) {
        int32_t *params = (int32_t *)tnew(20 * sizeof(int32_t));
        params[0] = tcu_speed();
        p->mem7C = params;
    } else {
        p->mem7C = NULL;
    }
    p->join = (uint16_t)(one_in(3) ? 0 : one_in(2) ? 50 : one_in(4) ? trnd() % 120 : 100);
    p->kind = (uint16_t)(one_in(5) ? 6 : one_in(2) ? (one_in(3) ? 2 : 1 + 6 * (trnd() % 2)) : trnd() % 9);
    p->segment = one_in(5) ? 0xFFFFFFFFu : trnd() % TCU_SEGS;
    p->unit = one_in(8) ? -1 : (int32_t)(trnd() % 60); /* where the segments' units are */
    p->unit_count = p->unit == -1 ? 0 : (int32_t)(trnd() % 41);
    p->seek_ms = one_in(4)   ? (int32_t)p->ratio_den
                 : one_in(3) ? (int32_t)(trnd() % 1000)
                             : (int32_t)p->ratio_den - (int32_t)(trnd() % 100);
}

/* A history of `count` items of `item` bytes, or one without data. */
static oo_history *tcu_history(size_t item)
{
    oo_history *h = (oo_history *)tnew(sizeof *h);
    h->count = one_in(4) ? 0 : (int32_t)(trnd() % 5);
    h->data = one_in(5) ? NULL : tnew((size_t)(h->count ? h->count : 1) * item);
    return h;
}

/* Tracks part-way through an utterance. */
static void tcu_tracks(oo_tracks *t, const oo_track_rec *recs)
{
    int k;
    t->prev = one_in(3) ? -1 : (int32_t)(trnd() % TCU_TUNITS);
    t->cur = one_in(3) ? -1 : (int32_t)(trnd() % TCU_TUNITS);
    t->next = one_in(3) ? -1 : (int32_t)(trnd() % TCU_TUNITS);
    t->end = one_in(6) ? (int32_t)(trnd() % 3000) : 20000 + (int32_t)(trnd() % 400000);
    t->next_end = one_in(6) ? 20000 : (int32_t)(trnd() % 400000);
    for (k = 0; k < 3; ++k) t->rec[k] = one_in(4) ? oo_global_track_defaults() : recs + trnd() % TCU_RECS;
}

enum { CU_SPEED, CU_SHIFT, CU_PLAN, CU_STEP, CU_START, CU_KINDS };
static const char *const cu_names[CU_KINDS] = {"ms_at_speed", "tracks_shift", "tracks_plan", "synth_step",
                                               "synth_start"};

static void test_cursor(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    static const int32_t rates[] = {22050, 11025, 16000, 44100};
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < CU_KINDS; ++kind) {
        const int n = kind == CU_SPEED  ? rounds * 10 + 100
                      : kind == CU_SHIFT ? rounds + 100
                      : kind == CU_PLAN  ? rounds * 2 + 100
                      : kind == CU_STEP  ? rounds + 100
                                         : rounds / 12 + 40;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            const int p = (int)(rnd() % 3);
            int32_t ret[2] = {0, 0};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", cu_names[kind], r, seed);
                fflush(stdout);
            }
            for (side = 0; side < 2; ++side) {
                oo_synth *s = NULL;
                oo_tracks *t = NULL;
                oo_voice_header *v = NULL;
                int32_t a = 0, b = 0;
                int what = 0;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                hooks(1);
                alloc_hooks(1);
                switch (kind) {
                case CU_SPEED:
                    /* not the inputs that divide by 0 or overflow the division */
                    do {
                        a = one_in(8) ? (int32_t)trnd() : (int32_t)(trnd() % 2000) - 100;
                        b = one_in(3) ? 100 : one_in(8) ? (int32_t)trnd() : (int32_t)(trnd() % 1200) - 100;
                    } while ((b > 100 && (oo_add32(oo_imul32(oo_sub32(b, 100), a), 8500) == 0 ||
                                          oo_add32(oo_imul32(oo_sub32(b, 100), a), 8500) == -1)) ||
                             b == -1);
                    break;
                case CU_SHIFT:
                    v = tcu_voice(1);
                    t = (oo_tracks *)tnew(sizeof *t);
                    tcu_tracks(t, v->spkr2);
                    what = one_in(3);
                    a = one_in(4) ? -1 : (int32_t)(trnd() % TCU_TUNITS);
                    b = (int32_t)trnd();
                    break;
                case CU_PLAN: {
                    oo_track_rec *recs = (oo_track_rec *)tnew(TCU_RECS * sizeof(oo_track_rec));
                    for (i = 0; i < TCU_RECS; ++i) tcu_rec(&recs[i]);
                    t = (oo_tracks *)tnew(sizeof *t);
                    tcu_tracks(t, recs);
                    a = 1000 + (int32_t)(trnd() % 40000);
                    b = tcu_speed();
                    break;
                }
                case CU_STEP: {
                    int32_t pos = 2 + (int32_t)(trnd() % 4), k;
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    s->voice = v = tcu_voice(1);
                    s->tracks = t = (oo_tracks *)tnew(sizeof *t);
                    tcu_tracks(t, v->spkr2);
                    for (k = pos - 1; k <= pos + 3; ++k) tcu_position(&s->positions[k]);
                    s->pos = pos;
                    s->next_pos = pos + 1;
                    s->cursor = &s->positions[pos];
                    s->part = (int32_t)(trnd() % (uint32_t)(s->cursor->parts + 1));
                    if (one_in(2) && s->cursor->parts > 0) s->part = s->cursor->parts - 1;
                    s->f61AAC = pos - 3 + (int32_t)(trnd() % 5);
                    s->state61B2C = one_in(5) ? 1 : one_in(10) ? 2 : 0;
                    s->unit_state = one_in(4) ? 2 : (int32_t)(trnd() % 7);
                    s->end_time = (int32_t)(trnd() % 400000);
                    s->time_c = one_in(3)   ? s->end_time
                                : one_in(2) ? s->end_time + (int32_t)(trnd() % 30000)
                                            : (int32_t)(trnd() % 400000);
                    s->rate = one_in(10) ? 0 : rates[trnd() % 4];
                    s->samples_b = (int32_t)(trnd() % 20000);
                    s->param_values[0] = tcu_speed();
                    s->params = s->param_values;
                    s->contour = &s->contours[trnd() % 10];
                    s->period_us = 1000 + (int32_t)(trnd() % 30000);
                    s->first_half = (uint8_t)(trnd() % 2);
                    break;
                }
                default: {
                    int k;
                    s = (oo_synth *)tnew(sizeof(oo_synth));
                    s->voice = v = tcu_voice(0);
                    s->tracks = (oo_tracks *)tnew(sizeof(oo_tracks));
                    for (k = 1; k <= 3; ++k) tcu_position(&s->positions[k]);
                    s->param_values[0] = tcu_speed();
                    s->rate = rates[trnd() % 4];
                    s->first_half = (uint8_t)(trnd() % 2);
                    s->hist[0] = tcu_history(4);
                    s->hist[1] = tcu_history(4);
                    s->hist[2] = tcu_history(30);
                    s->unit_interp = (oo_interpolator *)tnew(sizeof(oo_interpolator));
                    s->unit_decim = (oo_decimator *)tnew(sizeof(oo_decimator));
                    O_INTERP_NEW(s->unit_interp, NULL, 25);
                    O_DECIM_NEW(s->unit_decim, NULL, 25);
                    break;
                }
                }
                _control87(pcs[p], _MCW_PC);
                x87_set_pc(model_pcs[p]);
                switch (kind) {
                case CU_SPEED:
                    ret[side] = side ? oo_ms_at_speed(a, b) : ((ms_speed_fn)ORIG(0x23421BD0))(a, b);
                    break;
                case CU_SHIFT:
                    if (what)
                        ret[side] = side ? oo_tracks_shift_end(t) : ((this_u8_fn)ORIG(0x234125D0))(t, NULL);
                    else if (side)
                        oo_tracks_shift(t, a, v, b);
                    else
                        ((tracks_shift_fn)ORIG(0x234124E0))(t, NULL, a, &v->spkr_count0, b);
                    break;
                case CU_PLAN:
                    if (side) oo_tracks_plan(t, a, b);
                    else ((tracks_plan_fn)ORIG(0x23412610))(t, NULL, a, b);
                    break;
                case CU_STEP:
                    ret[side] = side ? oo_synth_step(s) : ((this_u8_fn)ORIG(0x2340FCA0))(s, NULL);
                    break;
                default:
                    if (side) oo_synth_start(s);
                    else ((synth0_fn)ORIG(0x2340FA30))(s, NULL);
                    break;
                }
                _control87(_PC_53, _MCW_PC);
                x87_set_pc(X87_PC53);
                alloc_hooks(0);
                hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, precision %d", cu_names[kind], r, seed,
                        (int)model_pcs[p]);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                cu_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("the cursor and the tracks: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the words: their units' durations by rule, their contours, and the
 * pitch's tune and range ---- */

typedef int32_t(__cdecl *unit_duration_fn)(int32_t, int32_t, int32_t, uint8_t *, const oo_synth_slot *, int32_t,
                                           const int16_t *, const int16_t *);
typedef void(__fastcall *word_fit_fn)(oo_synth_part *, void *, int32_t, int32_t, int32_t);
typedef void(__fastcall *word_contour_fn)(oo_synth_part *, void *, const oo_pitch_info *, const oo_pitch *,
                                          const int16_t *);
typedef void(__fastcall *word_follow_fn)(oo_synth_part *, void *, const oo_synth_part *);
typedef void(__fastcall *pitch_tune_fn)(oo_pitch *, void *, const oo_pitch_info *, oo_synth_part *);

/* class flags, each bit the rules test drawn on its own */
static uint16_t twd_flags(void)
{
    static const uint16_t bits[] = {0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x4000, 0x8000};
    uint16_t f = (uint16_t)(trnd() & 0xF);
    int k;
    for (k = 0; k < (int)(sizeof bits / sizeof bits[0]); ++k)
        if (one_in(3)) f |= bits[k];
    return f;
}

/* a growable buffer of 20 elements, so that reserving 20 takes no memory */
static oo_buffer *twd_buffer(uint32_t elem)
{
    oo_buffer *b = (oo_buffer *)tnew(sizeof *b);
    b->data = tnew(20 * elem);
    b->step = 20 * elem;
    b->elem = elem;
    b->bytes = 20 * elem;
    return b;
}

/* a contour of 0 to 5 points */
static void twd_contour(oo_contour *c)
{
    int k;
    c->kind = (int32_t)(trnd() % 5) - 1;
    c->level = (int32_t)(trnd() % 5) - 1;
    c->end_level = (int32_t)(trnd() % 3);
    c->value0 = (int32_t)(trnd() % 2000) - 1000;
    c->time0 = (int32_t)(trnd() % 400) - 50;
    c->count = (int32_t)(trnd() % 6);
    for (k = 0; k < 5; ++k) {
        c->value[k] = (int32_t)(trnd() % 3000) - 1500;
        c->dur[k] = one_in(5) ? 0 : (int32_t)(trnd() % 400);
    }
}

/* a word of up to 5 phonemes and their units, with buffers like the
 * engine's */
static oo_synth_part *twd_word(void)
{
    oo_synth_part *w = (oo_synth_part *)tnew(sizeof *w);
    int32_t k, n = 0;
    w->stress = (int32_t)(trnd() % 6);
    w->f04 = (int32_t)(trnd() % 6);
    w->f08 = (int32_t)(trnd() % 6);
    w->buf10 = twd_buffer(2);
    w->buf18 = twd_buffer(2);
    w->buf20 = twd_buffer(4);
    w->buf34 = twd_buffer(16);
    w->ph_flags = (int16_t *)w->buf10->data;
    w->ph_ms = (int16_t *)w->buf18->data;
    w->ph_units = (int32_t *)w->buf20->data;
    w->unit = (oo_part_unit *)w->buf34->data;
    w->phonemes = (int32_t)(trnd() % 6);
    for (k = 0; k < w->phonemes; ++k) {
        w->ph_flags[k] = (int16_t)(one_in(4) ? 0x200 : twd_flags());
        w->ph_units[k] = (int32_t)(trnd() % 5);
        if (n + w->ph_units[k] > 20) w->ph_units[k] = 0;
        n += w->ph_units[k];
    }
    w->units = one_in(6) ? (int32_t)(trnd() % 21) : n;
    w->duration = 0;
    for (k = 0; k < 20; ++k) {
        w->unit[k].unit = one_in(6) ? -1 : (int32_t)(trnd() % 30);
        w->unit[k].duration = (int32_t)(trnd() % 300);
        w->duration += k < w->units ? w->unit[k].duration : 0;
    }
    if (one_in(5)) w->duration = (int32_t)(trnd() % 1000);
    if (one_in(10)) w->duration = 0;
    w->tone = one_in(2) ? 0 : (int32_t)(trnd() % 16);
    twd_contour(&w->contour);
    return w;
}

/* a pitch state with the fields these read, and its tunes */
static oo_pitch *twd_pitch(oo_pitch_info **tunes)
{
    oo_pitch *pt = (oo_pitch *)tnew(sizeof *pt);
    oo_pitch_info *t = (oo_pitch_info *)tnew(4 * sizeof *t);
    int k;
    for (k = 0; k < 4; ++k) {
        t[k].fall_long = (int16_t)((int32_t)(trnd() % 1600) - 800);
        t[k].fall_short = (int16_t)((int32_t)(trnd() % 1600) - 800);
        t[k].range = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)(trnd() % 1500));
        t[k].final = (int16_t)(one_in(4) ? 0 : (int32_t)(trnd() % 1600) - 800); /* 0: no step */
    }
    pt->tune = (int32_t)(trnd() % 4);
    pt->info = &t[trnd() % 4];
    pt->ending = (int32_t)(trnd() % 8) - 1;
    pt->prev_ending = one_in(3) ? 3 + 2 * (int32_t)(trnd() % 2) : (int32_t)(trnd() % 7);
    pt->up = (int32_t)(trnd() % 800);
    pt->down = (int32_t)(trnd() % 800);
    *tunes = t;
    return pt;
}

/* a TSTR or TTON record: a stretch flag, a limit, its kind, a word, then
 * for each level a count (up to 5) and five steps in cents */
static int16_t *twd_record(void)
{
    int16_t *r = (int16_t *)tnew(22 * sizeof(int16_t));
    int k;
    r[0] = (int16_t)(one_in(2) ? 0 : 1);
    r[1] = (int16_t)(50 + trnd() % 200);
    r[2] = (int16_t)(one_in(5) ? -1 : (int32_t)(trnd() % 5) - 1);
    for (k = 0; k < 3; ++k) {
        int j;
        r[4 + 6 * k] = (int16_t)(one_in(8) ? -1 : (int32_t)(trnd() % 6));
        for (j = 0; j < 5; ++j) r[5 + 6 * k + j] = (int16_t)(one_in(4) ? 0 : (int32_t)(trnd() % 600) - 300);
    }
    return r;
}

enum { WD_DURATION, WD_FIT, WD_CONTOUR, WD_SPEED, WD_FOLLOW, WD_TUNE, WD_RANGE, WD_KINDS };
static const char *const wd_names[WD_KINDS] = {"unit_duration", "word_fit", "word_contour", "word_at_speed",
                                               "word_follow", "pitch_tune", "pitch_range"};

static void test_words(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < WD_KINDS; ++kind) {
        const int n = kind == WD_DURATION ? rounds * 10 + 200 : rounds + 100;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", wd_names[kind], r, seed);
                fflush(stdout);
            }
            for (side = 0; side < 2; ++side) {
                oo_synth_part *w = NULL, *prev = NULL;
                oo_pitch *pt = NULL;
                oo_pitch_info *tunes = NULL;
                int16_t *rec = NULL;
                int32_t a = 0, b = 0, c = 0;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                hooks(1);
                alloc_hooks(1);
                switch (kind) {
                case WD_DURATION: {
                    oo_synth_slot *sl = (oo_synth_slot *)tnew(5 * sizeof(oo_synth_slot));
                    int16_t *unit = (int16_t *)tnew(3 * sizeof(int16_t)), *pct = (int16_t *)tnew(28 * sizeof(int16_t));
                    uint8_t *lengthen = (uint8_t *)tnew(4);
                    int k;
                    for (k = 0; k < 5; ++k) sl[k].w4 = (int16_t)twd_flags();
                    unit[1] = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)(trnd() % 400));
                    unit[2] = (int16_t)(one_in(8) ? (int16_t)trnd() : (int16_t)(trnd() % 200));
                    for (k = 0; k < 28; ++k) pct[k] = (int16_t)(one_in(10) ? (int16_t)trnd() : (int16_t)(40 + trnd() % 120));
                    *lengthen = (uint8_t)(trnd() % 2);
                    a = (int32_t)(trnd() % 6);
                    b = (int32_t)(trnd() % 6);
                    c = (int32_t)(trnd() % 6);
                    ret[side] = side ? oo_unit_duration(a, b, c, lengthen, sl + 2, (int32_t)(trnd() % 4), unit, pct)
                                     : ((unit_duration_fn)ORIG(0x234114C0))(a, b, c, lengthen, sl + 2,
                                                                            (int32_t)(trnd() % 4), unit, pct);
                    break;
                }
                case WD_FIT:
                    w = twd_word();
                    a = one_in(4) ? (int32_t)(trnd() % 3000) - 500 : w->duration + (int32_t)(trnd() % 400) - 200;
                    b = (int32_t)(trnd() % 2);
                    c = (int32_t)(trnd() % 300);
                    break;
                case WD_CONTOUR:
                    w = twd_word();
                    if (one_in(2)) {
                        w->f04 = 4;
                        w->f08 = 3 + (int32_t)(trnd() % 2);
                    }
                    pt = twd_pitch(&tunes);
                    rec = twd_record();
                    break;
                case WD_SPEED:
                    w = twd_word();
                    a = one_in(3) ? 100 : one_in(10) ? 0 : (int32_t)(trnd() % 400);
                    break;
                case WD_FOLLOW:
                    w = twd_word();
                    prev = twd_word();
                    break;
                case WD_TUNE:
                    w = twd_word();
                    pt = twd_pitch(&tunes);
                    break;
                default:
                    pt = twd_pitch(&tunes);
                    a = one_in(5) ? -1500 : one_in(3) ? 5000 + (int32_t)(trnd() % 3) - 1 : (int32_t)(trnd() % 12000) - 500;
                    break;
                }
                switch (kind) {
                case WD_DURATION:
                    break;
                case WD_FIT:
                    if (side) oo_word_fit(w, a, b, c);
                    else ((word_fit_fn)ORIG(0x23410E50))(w, NULL, a, b, c);
                    break;
                case WD_CONTOUR:
                    if (side) oo_word_contour(w, tunes, pt, rec);
                    else ((word_contour_fn)ORIG(0x23411D10))(w, NULL, tunes, pt, rec);
                    break;
                case WD_SPEED:
                    if (side) oo_word_at_speed(w, a);
                    else ((this_i_fn)ORIG(0x23412010))(w, NULL, a);
                    break;
                case WD_FOLLOW:
                    if (side) oo_word_follow(w, prev);
                    else ((word_follow_fn)ORIG(0x23410E00))(w, NULL, prev);
                    break;
                case WD_TUNE:
                    if (side) oo_pitch_tune(pt, tunes, w);
                    else ((pitch_tune_fn)ORIG(0x234112C0))(pt, NULL, tunes, w);
                    break;
                default:
                    if (side) oo_pitch_range(pt, a);
                    else ((this_i_fn)ORIG(0x23411380))(pt, NULL, a);
                    break;
                }
                alloc_hooks(0);
                hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", wd_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                wd_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("the words: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the utterance's words into positions: a slot's events, pauses,
 * skipping to a word, and a word's place, phonemes and units ---- */

#define TUT_SLOTS 48

static const uint16_t g_uphon[6] = {'a', 'b', 'c', 'd', 'e', 'f'}; /* the language's phonemes, sorted */

typedef uint8_t(__fastcall *slot_events_fn)(oo_synth *, void *, oo_synth_slot *, void *);
typedef void(__fastcall *synth_pause_fn)(oo_synth *, void *, oo_position *, int32_t);
typedef uint8_t(__fastcall *pause_ending_fn)(oo_synth *, void *, oo_position *, int32_t);
typedef int16_t(__fastcall *skip_slots_fn)(oo_synth *, void *, void *);
typedef void(__fastcall *read_word_fn)(oo_synth *, void *, void *);
typedef uint8_t(__fastcall *sfx_queue_fn)(oo_sfx_source *, void *, int16_t);

/* Parameter changes as tparam_list makes them, more of them pauses and
 * sounds. A pause is never negative: the original counts a negative one
 * down through every 32-bit value. */
static oo_list *tut_changes(void)
{
    oo_list *l = tparam_list();
    const uint32_t n = l->wr_item * 4 + l->wr_pos;
    uint32_t i;
    for (i = 0; i < n; ++i) {
        int32_t *pair = (int32_t *)l->items[i / 4] + 2 * (i % 4);
        if (one_in(3)) pair[0] = one_in(2) ? 4 : 13;
        if (pair[0] == 4 && pair[1] < 0) pair[1] = -pair[1];
        if (pair[0] == 13) pair[1] = (int32_t)(trnd() % 14) - 2;
    }
    return l;
}

/* an effects source with room for 20 in its queue */
static oo_sfx_source *tut_sfx(void)
{
    oo_sfx_source *x = (oo_sfx_source *)tnew(sizeof *x);
    x->effects = (int16_t)(1 + trnd() % 12);
    x->count = (int16_t)(trnd() % 4);
    x->queue_buf = twd_buffer(2);
    x->queue = (int16_t *)x->queue_buf->data;
    return x;
}

/* A voice: SPKR's phoneme list (first units, -1 for none, then the next
 * phoneme's) and units (inherent and minimum durations), and the prosody
 * tables. */
static oo_voice_header *tut_voice(void)
{
    oo_voice_header *v = (oo_voice_header *)tnew(0x30C);
    int16_t *list0 = (int16_t *)tnew(16 * sizeof(int16_t)), *units = (int16_t *)tnew(40 * 3 * sizeof(int16_t));
    int16_t *tdur = (int16_t *)tnew(28 * sizeof(int16_t)), *tstr = (int16_t *)tnew(5 * 44),
            *tton = (int16_t *)tnew(16 * 44);
    oo_pitch_info *tpit = (oo_pitch_info *)tnew(4 * sizeof(oo_pitch_info));
    int k, u = 0;

    v->spkr_count0 = (int16_t)(one_in(4) ? 4 + trnd() % 3 : 6);
    for (k = 0; k < 16; ++k) {
        if (k > 0 && k < 7 && one_in(4)) {
            list0[k] = -1;
        } else {
            list0[k] = (int16_t)u;
            u += 1 + (int)(trnd() % 4);
        }
    }
    v->spkr0 = list0;
    v->spkr_count1 = (int16_t)(15 + trnd() % 25);
    for (k = 0; k < 40; ++k) {
        units[3 * k + 1] = (int16_t)(trnd() % 300);
        units[3 * k + 2] = (int16_t)(trnd() % 150);
    }
    v->spkr1 = units;
    for (k = 0; k < 28; ++k) tdur[k] = (int16_t)(40 + trnd() % 120);
    for (k = 0; k < 21; ++k) {
        int16_t *r = k < 5 ? tstr + 22 * k : tton + 22 * (k - 5);
        int j;
        r[0] = (int16_t)(trnd() % 2);
        r[1] = (int16_t)(50 + trnd() % 200);
        r[2] = (int16_t)((int32_t)(trnd() % 4) - 1);
        for (j = 0; j < 3; ++j) {
            int i;
            r[4 + 6 * j] = (int16_t)(trnd() % 6);
            for (i = 0; i < 5; ++i) r[5 + 6 * j + i] = (int16_t)(one_in(4) ? 0 : (int32_t)(trnd() % 600) - 300);
        }
    }
    for (k = 0; k < 4; ++k) {
        tpit[k].fall_long = (int16_t)((int32_t)(trnd() % 1600) - 800);
        tpit[k].fall_short = (int16_t)((int32_t)(trnd() % 1600) - 800);
        tpit[k].range = (int16_t)(trnd() % 1500);
        tpit[k].final = (int16_t)(one_in(4) ? 0 : (int32_t)(trnd() % 1600) - 800);
    }
    v->tdur = (const uint8_t *)tdur;
    v->tstr = (const uint8_t *)tstr;
    v->tton = (const uint8_t *)tton;
    v->tpit = (const uint8_t *)tpit;
    return v;
}

/* The slots of an utterance: two blanks, then words (a boundary flagged
 * 0x1000 or 0x4000 with a stress mark, and up to four phonemes), some
 * after a pause (0x8000), and a boundary 0xE7FF; changes and events here
 * and there (no change of voice: that loads voices). The first slot of
 * each word and the end in starts[], their count returned. */
static int tut_slots(oo_synth *s, int32_t *starts, int32_t *end)
{
    static const int16_t marks[6] = {'1', '2', '3', 'A', '|', 0};
    int32_t k = 2, j, n = 0;
    for (j = 0; j < TUT_SLOTS; ++j) {
        oo_synth_slot *sl = &s->slots[j];
        sl->w2 = 32;
        sl->w4 = (int16_t)0x8000;
        sl->w10 = (int16_t)(one_in(5) ? 1 + trnd() % 2 : 0);
        sl->wE = (int16_t)(one_in(5) ? (one_in(3) ? 0x60 : one_in(2) ? 0x20 : 0x40) : 0);
        sl->w12 = marks[trnd() % 6];
    }
    while (k < TUT_SLOTS - 7) {
        int32_t m = 1 + (int32_t)(trnd() % 4);
        if (one_in(4)) {
            s->slots[k].w4 = (int16_t)(one_in(3) ? 0xA000 : 0x8000);
            if (one_in(2)) s->slots[k].w12 = '|'; /* a phrase's end, which a word's place looks for */
            ++k;
        }
        s->slots[k].w2 = 32;
        s->slots[k].w4 = (int16_t)(one_in(4) ? 0x4000 : 0x1000);
        starts[n++] = k;
        ++k;
        for (j = 0; j < m; ++j, ++k) {
            oo_synth_slot *sl = &s->slots[k];
            uint16_t f = (uint16_t)(twd_flags() & 0x0FFF);
            if (one_in(3)) f = (uint16_t)(0x800 | (f & 0x7F0) | (one_in(2) ? trnd() % 16 : 0));
            if (one_in(10)) f |= 0x2000;
            sl->w2 = (int16_t)(one_in(8) ? 'z' : g_uphon[trnd() % 6]);
            sl->w4 = (int16_t)f;
        }
    }
    s->slots[k].w2 = (int16_t)0xE7FF;
    s->slots[k].w4 = 0;
    *end = k;
    return n;
}

/* A synthesiser part-way through an utterance's slots. */
static oo_synth *tut_synth(int32_t *starts, int *nstarts, int32_t *end)
{
    oo_synth *s = (oo_synth *)tnew(sizeof(oo_synth));
    oo_language_data *ld = (oo_language_data *)tnew(sizeof(oo_language_data));
    uint8_t *ent = (uint8_t *)tnew(6 * 6);
    int k;
    for (k = 0; k < 6; ++k) {
        ent[6 * k] = (uint8_t)g_uphon[k];
        ent[6 * k + 1] = 0;
    }
    ld->chars[1].entries = ent;
    ld->chars[1].count = 6;
    s->lang_data = ld;
    s->voice = tut_voice();
    s->sfx = tut_sfx();
    s->changes = one_in(6) ? NULL : tut_changes();
    s->aux = tparams_aux();
    /* the word and phrase pauses' limits start at 0, as the engine's: a pause
     * below 0 leaves its position as it was, and still counted, so the
     * original would read whatever the memory held */
    for (k = 5; k <= 6; ++k) {
        oo_param_desc *d = &s->aux->descs[k];
        if (d->min < 0) d->min = 0;
        if (d->max < d->min) d->max = d->min;
        if (s->aux->params[k] < d->min) s->aux->params[k] = d->min;
    }
    s->parts[0] = twd_word();
    s->parts[1] = twd_word();
    if (one_in(2)) s->parts[0]->tone = 0;
    if (one_in(3)) s->parts[0]->f04 = one_in(2) ? 1 : 2; /* the places that look for a phrase's end */
    s->param_values[0] = one_in(3) ? 100 : 40 + (int32_t)(trnd() % 300);
    s->f61AAC = (int32_t)(trnd() % 40);
    s->phonemes = (int32_t)(trnd() % 5);
    s->words = (int32_t)(trnd() % 3);
    s->lengthen = (uint8_t)(trnd() % 2);
    s->events = (uint8_t)(trnd() % 2);
    s->pitch.up = (int32_t)(trnd() % 800);
    s->pitch.down = (int32_t)(trnd() % 800);
    s->pitch.tune = (int32_t)(trnd() % 4);
    s->pitch.ending = (int32_t)(trnd() % 7);
    s->rate = one_in(10) ? 0 : 11025 * (1 + (int32_t)(trnd() % 4));
    *nstarts = tut_slots(s, starts, end);
    return s;
}

enum { UT_QUEUE, UT_EVENTS, UT_PAUSE, UT_ENDING, UT_SKIP, UT_WORD, UT_KINDS };
static const char *const ut_names[UT_KINDS] = {"sfx_queue", "slot_events", "synth_pause", "pause_for_ending",
                                               "skip_slots", "read_word"};

static void test_utterance(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int kind, r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (kind = 0; kind < UT_KINDS; ++kind) {
        const int n = kind == UT_QUEUE ? rounds * 3 + 100 : rounds / 2 + 60;
        for (r = 0; r < n; ++r) {
            const uint32_t seed = rnd() | 1;
            int32_t ret[2] = {0, 0};
            if (getenv("OC_SHOW")) {
                printf("%s %d %08x\n", ut_names[kind], r, seed);
                fflush(stdout);
            }
            for (side = 0; side < 2; ++side) {
                oo_synth *s = NULL;
                oo_sfx_source *x = NULL;
                int32_t starts[TUT_SLOTS], end = 0, a = 0, at;
                int nstarts = 0;
                g_side = side;
                g_tseed = seed;
                g_ntn[side] = 0;
                g_nev[side] = 0;
                hooks(1);
                alloc_hooks(1);
                if (kind == UT_QUEUE) {
                    x = tut_sfx();
                    a = (int32_t)(trnd() % 16) - 2;
                    ret[side] = side ? oo_sfx_queue(x, (int16_t)a) : ((sfx_queue_fn)ORIG(0x234175C0))(x, NULL, (int16_t)a);
                } else {
                    s = tut_synth(starts, &nstarts, &end);
                    at = starts[trnd() % (uint32_t)nstarts];
                    switch (kind) {
                    case UT_EVENTS: {
                        oo_synth_slot *sl = &s->slots[2 + trnd() % (uint32_t)(end - 2)];
                        ret[side] = side ? oo_synth_slot_events(s, sl, NULL)
                                         : ((slot_events_fn)ORIG(0x234142A0))(s, NULL, sl, NULL);
                        break;
                    }
                    case UT_PAUSE:
                    case UT_ENDING: {
                        oo_position *p = &s->positions[1 + trnd() % 30];
                        p->mem7C = one_in(2) ? NULL : tnew(8);
                        p->sfx_pending = (int32_t)(trnd() % 5);
                        a = one_in(6) ? -(int32_t)(trnd() % 50) : one_in(6) ? 0 : (int32_t)(trnd() % 600);
                        if (kind == UT_PAUSE) {
                            if (side) oo_synth_pause(s, p, a);
                            else ((synth_pause_fn)ORIG(0x23413010))(s, NULL, p, a);
                        } else {
                            ret[side] = side ? oo_synth_pause_for_ending(s, p, a)
                                             : ((pause_ending_fn)ORIG(0x23413160))(s, NULL, p, a);
                        }
                        break;
                    }
                    case UT_SKIP:
                        /* at a word's boundary, or the pause before it */
                        s->phon = at - (one_in(3) && s->slots[at - 1].w4 < 0 ? 1 : 0);
                        s->phon_prev = s->phon - 1;
                        s->phon_next = s->phon + 1;
                        s->slot_count = end - s->phon + (int32_t)(trnd() % 3) - 1;
                        s->word = at;
                        s->word_next = at;
                        ret[side] = side ? oo_synth_skip_slots(s, NULL) : ((skip_slots_fn)ORIG(0x23414F70))(s, NULL, NULL);
                        break;
                    default: {
                        /* at a word's first phoneme, the word cursors on it */
                        int32_t nx = at + 1;
                        while (nx < end && !(s->slots[nx].w4 & 0x5000)) nx++;
                        s->phon = at + 1;
                        s->phon_prev = at;
                        s->phon_next = at + 2;
                        s->word = at;
                        s->word_prev = at > 3 ? at - 2 : 2;
                        s->word_next = nx;
                        s->slot_count = end - s->phon + (int32_t)(trnd() % 3) - 1;
                        if (s->slot_count < 0) s->slot_count = 0;
                        if (side) oo_synth_read_word(s, NULL);
                        else ((read_word_fn)ORIG(0x23414740))(s, NULL, NULL);
                        break;
                    }
                    }
                }
                alloc_hooks(0);
                hooks(0);
                sort_nodes(side);
            }
            checks++;
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", ut_names[kind], r, seed);
            if (ret[0] != ret[1]) fail("result", ctx);
            if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
                fail("number of calls", ctx);
            } else {
                for (i = 0; i < g_nev[0]; ++i)
                    if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                        fail("calls", ctx);
                        break;
                    }
            }
            memset(freed, 0, sizeof freed);
            for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
                const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
                if (nd >= 0) freed[nd] = 1;
            }
            if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
            for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
                if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
                if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                                ut_names[kind], r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
            }
            for (side = 0; side < 2; ++side)
                for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        }
    }
    printf("the utterance's words: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- an utterance's positions from its slots (0x23415050), with each
 * position's pitch and the pause and boundary after the last ---- */

typedef void(__fastcall *build_positions_fn)(oo_synth *, void *, void *);

static void test_positions(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    const int n = rounds / 3 + 60;
    int r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (r = 0; r < n; ++r) {
        const uint32_t seed = rnd() | 1;
        if (getenv("OC_SHOW")) {
            printf("build_positions %d %08x\n", r, seed);
            fflush(stdout);
        }
        for (side = 0; side < 2; ++side) {
            oo_synth *s;
            int32_t starts[TUT_SLOTS], end = 0, k;
            int nstarts = 0;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            hooks(1);
            alloc_hooks(1);
            s = tut_synth(starts, &nstarts, &end);
            /* the positions' parameter arrays: none, or one of 20 */
            for (k = 0; k < 80; ++k) s->positions[k].mem7C = one_in(6) ? tnew(0x50) : NULL;
            /* contours of no more than five points, as the words make them */
            for (k = 0; k < 500; ++k) s->contours[k].count = (int32_t)(trnd() % 6);
            s->f61AAC = 0;
            s->f61AA8 = 0;
            s->words = (int32_t)(trnd() % 2);
            s->phonemes = (int32_t)(trnd() % 3);
            s->slot_count = end - 1 - (int32_t)(trnd() % 3);
            s->param_values[5] = one_in(3) ? 0 : (int32_t)(trnd() % 300);
            s->param_values[6] = one_in(3) ? 0 : (int32_t)(trnd() % 300);
            s->pending = (int32_t)(trnd() % 2);
            s->pitch.prev_ending = (int32_t)(trnd() % 7);
            if (side) oo_synth_build_positions(s, NULL);
            else ((build_positions_fn)ORIG(0x23415050))(s, NULL, NULL);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "build_positions, round %d, seed %08x", r, seed);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "build_positions, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    printf("an utterance's positions: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the unit search's tree (the engine's one, at 0x2347FA80): random
 * operations on it from empty, every result and the tree compared ---- */

typedef int32_t(__fastcall *tree_init_fn)(void *, void *);
typedef int32_t(__cdecl *tree_one_fn)(int32_t);
typedef void(__cdecl *tree_void_fn)(int32_t);

#define TTREE_OPS 5200

/* whether node i is `root` or below it */
static int ttree_below(const oo_tree *t, int32_t i, int32_t root)
{
    int depth;
    for (depth = 0; i != -1 && depth < 3 * TTREE_OPS; ++depth) {
        if (i == root) return 1;
        i = t->nodes[i].parent;
    }
    return 0;
}

/* Forget root and the nodes below it, before they are freed: a node whose
 * parent is freed must not be used again, which the engine never does. */
static void ttree_forget(const oo_tree *t, int32_t *live, int *nlive, int32_t root)
{
    int j = 0, k;
    for (k = 0; k < *nlive; ++k)
        if (!ttree_below(t, live[k], root)) live[j++] = live[k];
    *nlive = j;
}

static void test_tree(int rounds)
{
    static uint8_t freed[MAX_NODES];
    oo_tree *const global = (oo_tree *)ORIG(0x2347FA80);
    long checks = 0, before = g_bad;
    char ctx[200];
    const int n = rounds / 6 + 40;
    int r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (r = 0; r < n; ++r) {
        const uint32_t seed = rnd() | 1;
        if (getenv("OC_SHOW")) {
            printf("tree %d %08x\n", r, seed);
            fflush(stdout);
        }
        for (side = 0; side < 2; ++side) {
            int32_t *results, *live, *links;
            int nlive = 0, nlinks = 0, ops, big, k;
            oo_tree *snap;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            hooks(1);
            alloc_hooks(1);
            results = (int32_t *)tnew(TTREE_OPS * sizeof(int32_t));
            live = (int32_t *)tnew(TTREE_OPS * sizeof(int32_t));
            links = (int32_t *)tnew(TTREE_OPS * sizeof(int32_t));
            memset(results, 0, TTREE_OPS * sizeof(int32_t));
            memset(global, 0, sizeof *global);
            results[0] = side ? oo_tree_init(global) : ((tree_init_fn)ORIG(0x23420780))(global, NULL);
            /* big 0: a thousand taken from empty, so the arrays grow with
             * the put index still 0, then a few freed; 1: many
             * freed too, so that the rings run out with frees in them; 2: as
             * many freed as taken, so that the rings wrap without growing */
            big = (int)(trnd() % 5);
            ops = big == 0   ? 1300 + (int)(trnd() % 100)
                  : big == 1 ? 3000 + (int)(trnd() % 100)
                  : big == 2 ? 5000 + (int)(trnd() % 100)
                             : 20 + (int)(trnd() % 300);
            for (k = 1; k < ops; ++k) {
                uint32_t what = trnd() % 5;
                if (big == 0) what = k > 1000 && one_in(12) ? what : 0;
                if (big == 1) what = trnd() % 100 < 65 ? 0 : what;
                if (big == 2) {
                    const uint32_t d = trnd() % 100;
                    what = nlive + nlinks < 400 ? (d < 70 ? 0 : 1) : d < 3 ? 3 : d < 75 ? 4 : 2;
                }
                int32_t a = -1, got = 0;
                if (what == 0 || nlive == 0) {
                    /* a child of a live node, or a root */
                    if (nlive && !one_in(5)) a = live[trnd() % (uint32_t)nlive];
                    got = side ? oo_tree_add_child(a) : ((tree_one_fn)ORIG(0x23421220))(a);
                    if (got != -1 && nlive < TTREE_OPS) live[nlive++] = got;
                } else if (what == 1) {
                    /* a link of its own or after another */
                    if (nlinks && one_in(2)) a = links[trnd() % (uint32_t)nlinks];
                    got = side ? oo_tree_link_after(a) : ((tree_one_fn)ORIG(0x23421150))(a);
                    if (got != -1 && nlinks < TTREE_OPS) links[nlinks++] = got;
                } else if (what == 2 && nlinks) {
                    const uint32_t j = trnd() % (uint32_t)nlinks;
                    if (side) oo_tree_link_remove(links[j]);
                    else ((tree_void_fn)ORIG(0x234211C0))(links[j]);
                    links[j] = links[--nlinks];
                } else if (what == 3) {
                    const int32_t node = live[trnd() % (uint32_t)nlive];
                    ttree_forget(global, live, &nlive, node);
                    if (side) oo_tree_delete(node);
                    else ((tree_void_fn)ORIG(0x23421290))(node);
                } else {
                    /* the node and the ancestors it would free, as prune finds them */
                    const int32_t node = live[trnd() % (uint32_t)nlive];
                    int32_t top = node, up;
                    if (global->nodes[node].first == -1) {
                        for (up = global->nodes[node].parent; up != -1; up = global->nodes[up].parent) {
                            const oo_tree_link *only = &global->links[global->nodes[up].first];
                            if (only->prev != -1 || only->next != -1) break;
                            top = up;
                        }
                        ttree_forget(global, live, &nlive, top);
                    }
                    got = side ? oo_tree_prune(node) : ((tree_one_fn)ORIG(0x23421390))(node);
                }
                results[k] = got;
            }
            /* the tree as it ends, then the engine's global cleared again */
            snap = (oo_tree *)tnew(sizeof *snap);
            memcpy(snap, global, sizeof *snap);
            if (one_in(3)) {
                if (side) oo_tree_free(global);
                else ((tree_init_fn)ORIG(0x23420610))(global, NULL);
                memcpy(snap, global, sizeof *snap);
            }
            memset(global, 0, sizeof *global);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "tree, round %d, seed %08x", r, seed);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "tree, round %d, seed %08x, node %d of %u bytes, at +0x%X", r,
                            seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    printf("the unit search's tree: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the unit search (0x2341F740 to 0x2341FDD0, 0x2340D950): whole
 * searches as the root 0x2340E110 makes them, on a voice of random tables
 * shaped like the voices' (a fifth of the segments without units, some
 * candidates following on from others or ending at the last segment) ---- */

typedef int32_t(__cdecl *search_s_fn)(oo_search *);
typedef int32_t(__cdecl *search_add_fn)(oo_search *, const oo_voice_header *, int32_t, oo_position *, int32_t,
                                        int32_t);
typedef int32_t(__cdecl *search_no_rule_fn)(oo_search *, oo_position *);
typedef int32_t(__cdecl *search_keep_fn)(oo_search *, uint32_t);
typedef int32_t(__cdecl *search_one_fn)(int32_t);
typedef void(__cdecl *search_apply_fn)(const oo_voice_header *, int32_t, oo_position *);

#define TS_STEPS 120
#define TS_RESULTS (3 * TS_STEPS + 16)

static void ts_put16(uint8_t *p, int32_t v)
{
    const uint16_t w = (uint16_t)v;
    memcpy(p, &w, 2);
}

static void ts_put32(uint8_t *p, int32_t v) { memcpy(p, &v, 4); }

/* a voice's search tables, random but well formed; with `index`, LCND
 * starts with that many words, each an entry's offset, for the rules'
 * values */
static oo_voice_header *ts_voice(int32_t *entries, int *nentries, int index)
{
    oo_voice_header *v = (oo_voice_header *)tnew(sizeof *v);
    const int big = one_in(4);
    const int nunit = 400 + (int)(trnd() % 400), nseg = 40 + (int)(trnd() % 160);
    const int ncand = 20 + (int)(trnd() % 60), nentry = 8 + (int)(trnd() % 24);
    oo_unit_record *units = (oo_unit_record *)tnew((size_t)nunit * sizeof *units);
    oo_segment *segs = (oo_segment *)tnew((size_t)(nseg + 3) * sizeof *segs); /* the search reads on past the last */
    uint8_t *uhdr = (uint8_t *)tnew(8 * (size_t)ncand);
    uint8_t *lcnd = (uint8_t *)tnew(4 * ((size_t)nentry * 14 + (size_t)index));
    int j, c, off = index, prev_first = 0, prev_count = 1;

    for (j = 0; j < 11; ++j) v->pho_scale[j] = (uint16_t)(big ? trnd() : trnd() % 1000);
    for (j = 0; j < 7; ++j) v->pro_scale[j] = (uint16_t)(big ? trnd() : trnd() % 1000);
    for (j = 0; j < 18; ++j) v->anl_scale[j] = (uint16_t)(big ? trnd() : trnd() % 600);
    /* a divisor of 1 with big scales: the paths' costs overflow */
    v->weight = one_in(20) ? 0 : big && one_in(2) ? (one_in(2) ? 1 : (int32_t)trnd()) : 1 + (int32_t)(trnd() % 6400);
    for (j = 0; j < nseg; ++j) {
        oo_segment *g = &segs[j];
        if (one_in(5)) {
            g->unit_count = 0;
            g->unit = -1;
        } else {
            g->unit_count = (int16_t)(1 + trnd() % 12);
            g->unit = one_in(40) ? -1 : (int32_t)(trnd() % (uint32_t)(nunit - g->unit_count + 1));
        }
        if (one_in(2)) { /* words near their neighbours', some of them equal */
            for (c = 0; c < 12; ++c) g->params[c] = (uint16_t)(trnd() % 3);
            g->w1C = (uint16_t)(trnd() % 3);
            g->duration = (uint16_t)(trnd() % 3);
        }
    }
    for (j = 0; j < ncand; ++j) {
        int32_t count = 1 + (int32_t)(trnd() % 4), first;
        if (one_in(50)) count = (int32_t)(trnd() % 2) - 1; /* none of the voices' has 0 or -1 */
        if (count <= 0) first = 2 + (int32_t)(trnd() % (uint32_t)(nseg - 2));
        else if (one_in(10)) first = nseg - count; /* to the last segment */
        else if (one_in(3) && prev_first + prev_count + count <= nseg) first = prev_first + prev_count; /* follows */
        else first = (int32_t)(trnd() % (uint32_t)(nseg - count + 1));
        ts_put16(uhdr + 8 * j, count);
        ts_put16(uhdr + 8 * j + 2, (int32_t)trnd());
        ts_put32(uhdr + 8 * j + 4, first);
        if (count > 0) {
            prev_first = first;
            prev_count = count;
        }
    }
    for (j = 0; j < nentry; ++j) {
        const int32_t count = one_in(10) ? 0 : 1 + (int32_t)(trnd() % 12);
        entries[j] = off;
        ts_put32(lcnd + 4 * off, count);
        for (c = 0; c < count; ++c) ts_put32(lcnd + 4 * (off + 1 + c), (int32_t)(trnd() % (uint32_t)ncand));
        off += count + 1;
    }
    for (j = 0; j < index; ++j) ts_put32(lcnd + 4 * j, entries[trnd() % (uint32_t)nentry]);
    *nentries = nentry;
    v->lcnd = lcnd;
    v->uhdr = uhdr;
    v->segments = segs;
    v->units = units;
    return v;
}

static void test_search(int rounds)
{
    static uint8_t freed[MAX_NODES];
    oo_tree *const global = (oo_tree *)ORIG(0x2347FA80);
    long checks = 0, before = g_bad;
    char ctx[200];
    const int n = rounds / 10 + 30;
    int r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (r = 0; r < n; ++r) {
        const uint32_t seed = rnd() | 1;
        if (getenv("OC_SHOW")) {
            printf("search %d %08x\n", r, seed);
            fflush(stdout);
        }
        for (side = 0; side < 2; ++side) {
            int32_t entries[40], *results, best, path;
            int nentries, nres = 0, steps, npos, last, k, j, since = 0;
            const oo_voice_header *v;
            oo_position *pos;
            oo_search *s;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            hooks(1);
            alloc_hooks(1);
            results = (int32_t *)tnew(TS_RESULTS * sizeof(int32_t));
            memset(results, 0, TS_RESULTS * sizeof(int32_t));
            v = ts_voice(entries, &nentries, 0);
            steps = 10 + (int)(trnd() % TS_STEPS);
            npos = 2 + 4 * steps + 8;
            last = one_in(2) ? npos - 4 : 2 + steps; /* nearer: the steps reach it, and candidates go past it */
            pos = (oo_position *)tnew((size_t)npos * sizeof *pos);
            for (j = 0; j < npos; ++j) {
                pos[j].code = (uint16_t)(one_in(6) ? 0xE7FF : trnd() % 60);
                if (one_in(2)) {
                    pos[j].w06 = (uint16_t)(trnd() % 3);
                    pos[j].join = (uint16_t)(trnd() % 3);
                    pos[j].w8A = (uint16_t)(trnd() % 3);
                }
            }
            s = (oo_search *)tnew(sizeof *s);
            memset(global, 0, sizeof *global);
            results[nres++] = side ? oo_search_start(s) : ((search_s_fn)ORIG(0x2341F740))(s);
            for (j = 0, k = 2; j < steps; ++j) {
                if (one_in(6)) {
                    results[nres++] = side ? oo_search_no_rule(s, &pos[k])
                                           : ((search_no_rule_fn)ORIG(0x2341FB10))(s, &pos[k]);
                    ++k;
                } else {
                    const int32_t e = entries[trnd() % (uint32_t)nentries];
                    results[nres++] = side ? oo_search_add(s, v, e, pos, k, last)
                                           : ((search_add_fn)ORIG(0x2341FDD0))(s, v, e, pos, k, last);
                    k += 1 + (int)(trnd() % 3);
                }
                if (k > last) k = last;
                if (++since >= 10 || one_in(8)) {
                    const uint32_t keep = one_in(4) ? 1 + trnd() % 25 : 10;
                    since = 0;
                    results[nres++] = side ? oo_search_keep(s, keep) : ((search_keep_fn)ORIG(0x2341FBF0))(s, keep);
                }
            }
            best = side ? oo_search_keep(s, 1) : ((search_keep_fn)ORIG(0x2341FBF0))(s, 1);
            results[nres++] = best;
            path = side ? oo_search_path(best) : ((search_one_fn)ORIG(0x2341F8A0))(best);
            results[nres++] = path;
            if (side) oo_search_apply(v, path, &pos[1]);
            else ((search_apply_fn)ORIG(0x2341F970))(v, path, &pos[1]);
            if (!one_in(3)) /* else the path stays, with its links, for the tree's comparison */
                results[nres++] = side ? oo_search_free_list(path) : ((search_one_fn)ORIG(0x2341FAE0))(path);
            if (one_in(2)) results[nres++] = side ? oo_search_end(s) : ((search_s_fn)ORIG(0x2341F7C0))(s);
            memset(global, 0, sizeof *global);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "search, round %d, seed %08x", r, seed);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "search, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    printf("the unit search: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the natural voices' unit selection (0x2340E110): the rules and the
 * search over a synthesiser's positions ---- */

typedef int32_t(__fastcall *select_units_fn)(oo_synth *, void *);

#define TS_INDEX 24

/* Rules that always match: one key each for 'a', 'b' and 'c', one rule
 * each, covering that position, with a value; no rules of two keys. Steps
 * then run on without one of the positions a step without a rule marks
 * (kind 2), so that the search keeps its ends every 10 steps. */
static void tsel_easy_rules(oo_rule_table *t)
{
    uint16_t *keys = (uint16_t *)tnew(2 * 3), *data = (uint16_t *)tnew(2 * 15);
    uint32_t *w = (uint32_t *)tnew(4 * 3);
    int i;
    for (i = 0; i < 3; ++i) {
        keys[i] = g_lalpha[2 + i];
        w[i] = 2 * 5 * (uint32_t)i;
        data[5 * i] = 0xE801;
        data[5 * i + 1] = keys[i];
        data[5 * i + 2] = 0xE801;
        data[5 * i + 3] = (uint16_t)(trnd() % TS_INDEX);
        data[5 * i + 4] = 0xE7FF;
    }
    t->count1 = 3;
    t->keys1 = (const uint8_t *)keys;
    t->words1 = (const uint8_t *)w;
    t->part[3] = (const uint8_t *)data;
    t->count2 = 0;
    t->keys2 = NULL;
}

static void test_select(int rounds)
{
    static uint8_t freed[MAX_NODES];
    oo_tree *const global = (oo_tree *)ORIG(0x2347FA80);
    long checks = 0, before = g_bad;
    char ctx[200];
    const int n = rounds / 15 + 30;
    int r, side, i;

    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (r = 0; r < n; ++r) {
        const uint32_t seed = rnd() | 1;
        int32_t ret[2] = {0, 0};
        if (getenv("OC_SHOW")) {
            printf("select %d %08x\n", r, seed);
            fflush(stdout);
        }
        for (side = 0; side < 2; ++side) {
            int32_t entries[40];
            int nentries, npos, k, easy;
            oo_voice_header *v;
            oo_synth *s;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            hooks(1);
            alloc_hooks(1);
            v = ts_voice(entries, &nentries, TS_INDEX);
            easy = one_in(2);
            if (easy) {
                tsel_easy_rules(&v->lunt);
            } else {
                tlunt_index(&v->lunt, 1, TS_INDEX);
                tlunt_index(&v->lunt, 2, TS_INDEX);
            }
            s = (oo_synth *)tnew(sizeof *s);
            s->voice = v;
            /* positions[1] a boundary, then the utterance's, then boundaries */
            npos = 4 + (int)(trnd() % 120);
            tlunt_positions(&s->positions[1], npos, 12);
            for (k = 1; k < npos + 13; ++k) {
                oo_position *p = &s->positions[k];
                p->kind = (uint16_t)(easy ? trnd() % 12 / 4 * 4 : trnd() % 12); /* easy: 0, 4 and 8 */
                if (one_in(2)) {
                    p->w06 = (uint16_t)(trnd() % 3);
                    p->join = (uint16_t)(trnd() % 3);
                }
            }
            if (one_in(12)) s->positions[2].code = 0xE7FF; /* nothing to choose */
            /* the last position + 3 at one of the boundaries after them, in
             * half the rounds the first, which candidates go past */
            s->f61AAC = npos - 3 + (one_in(2) ? 0 : (int32_t)(trnd() % 8));
            memset(global, 0, sizeof *global);
            ret[side] = side ? oo_synth_select_units(s) : ((select_units_fn)ORIG(0x2340E110))(s, NULL);
            memset(global, 0, sizeof *global);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "select, round %d, seed %08x", r, seed);
        if (ret[0] != ret[1]) fail("result", ctx);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "select, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    printf("the unit selection: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the runtime's qsort and wcstoul (0x2342D570, 0x2342DA0E) against
 * the ports in src/common/crt.c ---- */

typedef void(__cdecl *qsort_fn)(void *, size_t, size_t, int(__cdecl *)(const void *, const void *));
typedef unsigned long(__cdecl *wcstoul_fn)(const wchar_t *, wchar_t **, int);

static uint8_t *g_qbase;
static uint32_t g_qcalls[2][4096];
static int g_nq[2], g_qkey; /* 0: the first byte's low bits, 1: the first word, unsigned, 2: signed */

static int __cdecl tq_compare(const void *a, const void *b)
{
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    if (g_nq[g_side] < 4096) g_qcalls[g_side][g_nq[g_side]++] = (uint32_t)(x - g_qbase) << 16 | (uint32_t)(y - g_qbase);
    if (g_qkey == 0) return (x[0] & 3) - (y[0] & 3);
    if (g_qkey == 1) {
        uint32_t u, v;
        memcpy(&u, x, 4);
        memcpy(&v, y, 4);
        return v <= u ? v < u : -1;
    }
    {
        int32_t u, v;
        memcpy(&u, x, 4);
        memcpy(&v, y, 4);
        return u < v ? -1 : u > v;
    }
}

/* characters wcstoul meets: digits of several scripts, spaces of every
 * kind it knows, signs, letters, the hex prefix's x */
static uint16_t tq_char(void)
{
    static const uint16_t odd[] = {' ', '\t', '\n', 0x0B, 0x0C, '\r', 0xA0, 0x85, 0x1680, 0x2003, 0x200B, 0x2028,
                                   0x3000, 0xFEFF, '-', '+', 'x', 'X', 'z', 'Z', 'g', 0x0660, 0x0669, 0x06F5,
                                   0x0966, 0x0E59, 0x0F21, 0x17E9, 0x1819, 0xFF10, 0xFF19, 0xFF21, 0x00B2, 0xFFFF};
    const uint32_t r = trnd() % 8;
    if (r < 4) return (uint16_t)('0' + trnd() % 10);
    if (r < 6) return odd[trnd() % (sizeof odd / sizeof odd[0])];
    if (r == 6) return (uint16_t)((one_in(2) ? 'a' : 'A') + trnd() % 26);
    return (uint16_t)(trnd() & 0xFFFF);
}

static void test_crt(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;

    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        static const uint32_t widths[] = {1, 2, 4, 7, 12, 140};
        uint8_t *arr[2];
        uint32_t n, width;
        g_tseed = seed;
        width = widths[trnd() % 6];
        n = one_in(3) ? trnd() % 10 : trnd() % 300;
        g_qkey = width < 4 ? 0 : (int)(trnd() % 3);
        for (side = 0; side < 2; ++side) {
            g_side = side;
            g_tseed = seed * 7 + 1;
            g_nq[side] = 0;
            arr[side] = (uint8_t *)malloc((size_t)n * width + 1);
            for (i = 0; i < (int)(n * width); ++i) arr[side][i] = (uint8_t)(one_in(2) ? trnd() % 4 : trnd());
            g_qbase = arr[side];
            if (side) oo_crt_qsort(arr[side], n, width, tq_compare);
            else ((qsort_fn)ORIG(0x2342D570))(arr[side], n, width, tq_compare);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "qsort, round %d, seed %08x, %u of %u bytes", r, seed, n, width);
        if (g_nq[0] != g_nq[1] || memcmp(g_qcalls[0], g_qcalls[1], (size_t)g_nq[0] * 4)) fail("comparisons", ctx);
        if (memcmp(arr[0], arr[1], (size_t)n * width)) fail("order", ctx);
        free(arr[0]);
        free(arr[1]);
    }
    for (r = 0; r < 10 * rounds + 1000; ++r) {
        static const int32_t bases[] = {0, 10, 10, 10, 16, 8, 2, 36};
        uint16_t text[24];
        const uint16_t *end1 = NULL;
        wchar_t *end0 = NULL;
        uint32_t v[2];
        const int len = (int)(trnd() % 20);
        int32_t base = one_in(6) ? 2 + (int32_t)(trnd() % 35) : bases[trnd() % 8];
        const int with_end = !one_in(4);
        for (i = 0; i < len; ++i) {
            text[i] = tq_char();
            if (!text[i]) text[i] = '0';
        }
        text[len] = 0;
        if (one_in(8)) { /* base 0: what picks the base, hex prefixes and look-alikes */
            static const char *const forms[] = {"0x1F", "0X", "0xg", "ax12", "fX9", "x5", "+0x7", "-0x2a", "0",
                                                "00", "07", "08", " 0x10", "Zx3", "9x", "0b1"};
            const char *f = forms[trnd() % 16];
            int k;
            for (k = 0; f[k]; ++k) text[k] = (uint16_t)f[k];
            text[k] = 0;
            base = one_in(4) ? 16 : 0;
        } else if (one_in(6)) { /* a sign and a long run of digits: past the range, either way */
            int k = 0, j;
            if (one_in(2)) text[k++] = ' ';
            text[k++] = (uint16_t)(one_in(2) ? '-' : '+');
            for (j = 0; j < 8 + (int)(trnd() % 8); ++j) text[k++] = (uint16_t)('0' + trnd() % 10);
            text[k] = 0;
        }
        v[0] = (uint32_t)((wcstoul_fn)ORIG(0x2342DA0E))((const wchar_t *)text, with_end ? &end0 : NULL, base);
        v[1] = oo_crt_wcstoul(text, with_end ? &end1 : NULL, base);
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "wcstoul, round %d, base %d, %d characters", r, base, len);
        if (v[0] != v[1]) fail("value", ctx);
        if (with_end && (const uint16_t *)end0 != end1) fail("end", ctx);
    }
    printf("the runtime's qsort and wcstoul: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the installed languages (0x234269C0, 0x23423070): folders of the
 * languages' folder, in the fake file system ---- */

typedef int32_t(__cdecl *lang_build_fn)(oo_language_list *);
typedef void(__fastcall *lang_release_fn)(oo_language_list *, void *);

static void tlang_add(const wchar_t *name, int dir, uint32_t attributes, uint8_t *data, uint32_t size, int fail)
{
    fake_file *f = &g_fs[g_nfs++];
    wcscpy_s(f->name, 64, name);
    f->dir = dir;
    f->attributes = attributes;
    f->data = data;
    f->size = size;
    f->fail = fail;
}

/* A .tts file's header: mostly a good one, with a description that may
 * run on without a terminator. */
static uint8_t *tlang_header(uint32_t *size)
{
    uint8_t *d = (uint8_t *)calloc(1, 160);
    oo_file_header h;
    const char *format = one_in(8) ? "OrpheusUnit" : one_in(12) ? "Orphe" : "Orpheus";
    int k, n;
    memset(&h, 0, sizeof h);
    h.size = one_in(12) ? 0 : 1000 + trnd() % 100000;
    for (k = 0; format[k]; ++k) h.format[k] = (uint16_t)format[k];
    n = one_in(5) ? 32 : (int)(trnd() % 32);
    for (k = 0; k < n; ++k) h.description[k] = (uint16_t)(one_in(8) ? 1 + trnd() % 0xFFFE : 'a' + trnd() % 26);
    h.version[0] = (uint16_t)(one_in(10) ? trnd() % 5 : 3);
    h.version[1] = (uint16_t)(one_in(10) ? trnd() % 5 : 3);
    h.f78 = one_in(3) ? 0 : trnd();
    memcpy(d, &h, sizeof h);
    *size = one_in(10) ? (uint32_t)(trnd() % 124) : 124 + trnd() % 20;
    return d;
}

static void tlang_fs(const wchar_t *base)
{
    int k;
    const int n = (int)(trnd() % 10);
    for (k = 0; k < g_nfs; ++k) free(g_fs[k].data);
    g_nfs = 0;
    if (one_in(6)) {
        wchar_t dot[64], dots[64];
        _snwprintf_s(dot, 64, _TRUNCATE, L"%s.", base);
        _snwprintf_s(dots, 64, _TRUNCATE, L"%s..", base);
        tlang_add(dot, 1, 0, NULL, 0, 0);
        tlang_add(dots, 1, 0, NULL, 0, 0);
    }
    for (k = 0; k < n && g_nfs < 40; ++k) {
        wchar_t name[8], path[64];
        uint32_t id = one_in(6) ? trnd() % 3 : 1 + trnd() % 60, attributes = 0;
        uint32_t size;
        uint8_t *data;
        const uint32_t how = trnd() % 12;
        const uint16_t uni[] = {0x0661, 0x3000, 0xFF11, 0x2003};
        switch (how) {
        case 0: _snwprintf_s(name, 8, _TRUNCATE, L"%u", id); break;
        case 1: _snwprintf_s(name, 8, _TRUNCATE, L" %04u", id); break;
        case 2: _snwprintf_s(name, 8, _TRUNCATE, L"-%04u", id); id = 0u - id; break;
        case 3: _snwprintf_s(name, 8, _TRUNCATE, L"%04ua", id); break;
        case 4: name[0] = uni[trnd() % 4], name[1] = (wchar_t)('0' + id % 10), name[2] = 0; break;
        case 5: _snwprintf_s(name, 8, _TRUNCATE, L"abcde"); id = 0; break;
        case 6: _snwprintf_s(name, 8, _TRUNCATE, L"%06u", id); break; /* too long for ????? */
        default: _snwprintf_s(name, 8, _TRUNCATE, L"%05u", id); break;
        }
        if (how == 4) id = 0x5A5A5A5A; /* not known: whatever the parse gives; its files below by the name */
        _snwprintf_s(path, 64, _TRUNCATE, L"%s%s", base, name);
        if (one_in(10)) attributes = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE;
        if (one_in(12)) attributes = FILE_ATTRIBUTE_NORMAL;
        tlang_add(path, attributes != FILE_ATTRIBUTE_NORMAL, attributes, NULL, 0, 0);
        if (how == 4 || how == 5 || how == 6) continue;
        /* its .tts file and a voice, where the original looks: by the number */
        if (!one_in(6)) {
            const int fail = one_in(10) ? 4 : one_in(12) ? 1 : 0;
            data = tlang_header(&size);
            _snwprintf_s(path, 64, _TRUNCATE, L"%s%5.5d\\%5.5d.tts", base, (int32_t)id, (int32_t)id);
            tlang_add(path, 0, 0, data, size, fail);
        }
        if (!one_in(5)) {
            _snwprintf_s(path, 64, _TRUNCATE, L"%s%5.5d\\Voice.vcx", base, (int32_t)id);
            tlang_add(path, 0, 0, NULL, 0, 0);
        }
    }
}

static void test_languages(int rounds)
{
    static uint8_t freed[MAX_NODES];
    uint16_t *const tts_folder = (uint16_t *)ORIG(0x234839A0);
    uint16_t saved_tts[260], saved_install[260], saved_lexicon[260], left[2][260];
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;

    memcpy(saved_tts, tts_folder, sizeof saved_tts);
    memcpy(saved_install, (void *)ORIG(0x2347D2D0), sizeof saved_install);
    memcpy(saved_lexicon, (void *)ORIG(0x2347B758), sizeof saved_lexicon);
    for (r = 0; r < rounds + 200; ++r) {
        const uint32_t seed = rnd() | 1;
        const int empty = (int)(rnd() % 8) == 0, release = (int)(rnd() % 4) == 0;
        int32_t ret[2] = {0, 0};
        g_tseed = seed * 3 + 1;
        tlang_fs(empty ? L"E\\Language\\" : L"L\\");
        for (side = 0; side < 2; ++side) {
            oo_language_list *list;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            set_wide(tts_folder, empty ? "" : "L\\");
            set_wide((uint16_t *)ORIG(0x2347D2D0), "E");
            set_wide((uint16_t *)ORIG(0x2347B758), "X");
            list = (oo_language_list *)tnew(sizeof *list);
            list->users = one_in(6) ? (int32_t)(trnd() % 3) : 0;
            if (release) list->count = (int32_t)(trnd() % 100);
            hooks(1);
            fs_hooks(1);
            if (release) {
                if (side) oo_language_list_release(list);
                else ((lang_release_fn)ORIG(0x23423070))(list, NULL);
            } else {
                ret[side] = side ? oo_language_list_build(list) : ((lang_build_fn)ORIG(0x234269C0))(list);
            }
            fs_hooks(0);
            hooks(0);
            memcpy(left[side], tts_folder, sizeof left[side]);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "languages, round %d, seed %08x, %d entries", r, seed, g_nfs);
        if (memcmp(left[0], left[1], sizeof left[0])) fail("the languages' folder", ctx);
        if (ret[0] != ret[1]) fail("result", ctx);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "languages, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    memcpy(tts_folder, saved_tts, sizeof saved_tts);
    memcpy((void *)ORIG(0x2347D2D0), saved_install, sizeof saved_install);
    memcpy((void *)ORIG(0x2347B758), saved_lexicon, sizeof saved_lexicon);
    printf("the installed languages: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the voice lists' files (0x23425980, 0x234261D0): InstalledVoices
 * and UserVoices in a settings folder in memory ---- */

typedef uint8_t(__cdecl *vcn_read_fn)(int32_t, oo_voice_list *);
typedef uint8_t(__cdecl *vcn_write_fn)(int32_t, const oo_voice_list *);

static uint32_t fnv_bytes(const void *p, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u, k;
    for (k = 0; k < n; ++k) h = (h ^ b[k]) * 16777619u;
    return h;
}
static BOOL WINAPI fake_WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD done, LPOVERLAPPED ov)
{
    record(EV_WRITE, (void *)(uintptr_t)n);
    record(EV_WRITE, (void *)(uintptr_t)fnv_bytes(buf, n));
    if (ov || (uintptr_t)h < 0xA000u) g_bad_flags++;
    if (g_fs_store) { /* kept, for a later read */
        const int w = (int)(((uintptr_t)h - 0xA000u) / 16u);
        if (w >= 6 && w < g_nfs) {
            free(g_fs[w].data);
            g_fs[w].data = (uint8_t *)malloc(n ? n : 1);
            memcpy(g_fs[w].data, buf, n);
            g_fs[w].size = n;
        }
    }
    if (done) *done = g_write_short && n ? n - 1 : n;
    return TRUE;
}
static BOOL WINAPI fake_DeleteFileW(LPCWSTR path)
{
    record(EV_DELETE, (void *)(uintptr_t)fnv_bytes(path, 2 * (uint32_t)wcslen(path)));
    if (g_fs_store) {
        const int w = fs_lookup(path);
        if (w >= 6) g_fs[w].name[0] = 0; /* gone */
    }
    return TRUE;
}
void *oo_plat_create(const uint16_t *path)
{
    HANDLE h = fake_CreateFileW((LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return h == INVALID_HANDLE_VALUE ? OO_NO_HANDLE : (void *)h;
}
uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    DWORD done = 0;
    const BOOL ok = fake_WriteFile((HANDLE)file, buf, n, &done, NULL);
    *written = done;
    return (uint8_t)(ok != 0);
}
void oo_plat_delete(const uint16_t *path) { fake_DeleteFileW((LPCWSTR)path); }
/* the voice data's lock, as hybrid.c makes it; the edition check, the original's */
void *oo_plat_lock_new(void)
{
    void *cs = oo_plat_new(0x18);
    InitializeCriticalSection((LPCRITICAL_SECTION)cs);
    return cs;
}
void oo_plat_lock_delete(void *lock)
{
    DeleteCriticalSection((LPCRITICAL_SECTION)lock);
    oo_plat_free(lock);
}
void oo_plat_languages_ahead(const uint16_t *folder) { (void)folder; }
uint8_t oo_plat_all_voices(void) { return ((uint8_t(__cdecl *)(HMODULE))ORIG(0x234249C0))(*(HMODULE *)ORIG(0x2346E504)); }
uint8_t oo_plat_exact_synthesis(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 0; }
void oo_plat_debug(const char *msg) { (void)msg; } /* oo_channel_flush, which no test runs */

static void vcn_hooks(int on)
{
    static void *saved[3];
    fs_hooks(on);
    iat_hook("KERNEL32.dll", "GetFileSize", (void *)fake_GetFileSize, &saved[0], on);
    iat_hook("KERNEL32.dll", "WriteFile", (void *)fake_WriteFile, &saved[1], on);
    iat_hook("KERNEL32.dll", "DeleteFileW", (void *)fake_DeleteFileW, &saved[2], on);
}

#define TV_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

/* A voice list file of n voices: the 21 chunks the original writes, maybe
 * shuffled, one missing, an unknown one, or one pointing outside. Strings
 * end inside their field, some at its last character. */
static uint8_t *tvcn_file(uint32_t *size)
{
    static const uint32_t tags[21][2] = {
        {TV_TAG('U', 'N', 'M', 'V'), 4},  {TV_TAG('U', 'V', 'I', 'X'), 4},  {TV_TAG('V', 'U', 'I', 'D'), 4},
        {TV_TAG('V', 'L', 'D', 'D'), 4},  {TV_TAG('V', 'S', 'W', 'T'), 4},  {TV_TAG('V', 'B', 'I', 'X'), 4},
        {TV_TAG('V', 'F', 'I', 'L'), 84}, {TV_TAG('V', 'N', 'A', 'M'), 64}, {TV_TAG('V', 'B', 'N', 'M'), 64},
        {TV_TAG('V', 'C', 'S', 'F'), 4},  {TV_TAG('V', 'C', 'A', 'H'), 4},  {TV_TAG('V', 'C', 'A', 'T'), 4},
        {TV_TAG('V', 'C', 'D', 'P'), 4},  {TV_TAG('V', 'C', 'I', 'N'), 4},  {TV_TAG('V', 'C', 'G', 'E'), 4},
        {TV_TAG('V', 'C', 'A', 'G'), 4},  {TV_TAG('V', 'C', 'H', 'Z'), 4},  {TV_TAG('V', 'C', 'V', 'C'), 4},
        {TV_TAG('V', 'C', 'P', 'L'), 4},  {TV_TAG('V', 'C', 'M', 'T'), 4},  {TV_TAG('X', 'T', 'R', 'A'), 4}};
    const uint32_t n = one_in(8) ? 0 : 1 + trnd() % 20;
    int order[21], k, j, chunks = 21;
    uint32_t off, total = 4 + 21 * 12;
    uint8_t *f;
    for (k = 0; k < 21; ++k) {
        order[k] = k;
        total += (k == 0 || k == 1 ? 4 : n * tags[k][1]) + 8;
    }
    if (one_in(3)) /* the count stays first: columns before it are read with the last count */
        for (k = 20; k > 1; --k) {
            const int t = 1 + (int)(trnd() % (uint32_t)k), x = order[k];
            order[k] = order[t];
            order[t] = x;
        }
    if (one_in(10)) chunks = 20; /* one of them missing */
    f = (uint8_t *)calloc(1, total + 64);
    memcpy(f, &chunks, 4);
    off = 4 + (uint32_t)chunks * 12;
    for (j = 0; j < chunks; ++j) {
        const int t = order[j];
        uint32_t len = t == 0 || t == 1 ? 4 : n * tags[t][1], v = off;
        uint8_t *col = f + off;
        memcpy(f + 4 + 12 * j, &tags[t][0], 4);
        /* outside, skipped: only the list's word and the unknown chunk. Skipping the count reads
         * this file's columns with the last one's; skipping a column leaves its fields as the
         * allocator left them, for the writer: what the original does, but not comparable */
        if (one_in(12) && (t == 1 || t == 20)) v = total + 100;
        memcpy(f + 4 + 12 * j + 4, &v, 4);
        memcpy(f + 4 + 12 * j + 8, &len, 4);
        if (t == 0) {
            memcpy(col, &n, 4);
        } else if (t == 6 || t == 7 || t == 8) {
            const uint32_t width = tags[t][1] / 2;
            for (k = 0; k < (int)n; ++k) {
                /* within the field: a longer one is read on into the next fields, and the writer then
                 * copies it past its buffer, in the original too */
                const uint32_t chars = one_in(8) ? width - 1 : trnd() % width;
                uint16_t *s16 = (uint16_t *)(void *)(col + 2 * width * (uint32_t)k);
                uint32_t c;
                for (c = 0; c < chars && c < width + 9; ++c) s16[c] = (uint16_t)('A' + trnd() % 26);
                if (chars < width) s16[chars] = 0;
            }
            if (n) ((uint16_t *)(void *)(col + 2 * width * (n - 1)))[width - 1] = 0;
        } else {
            for (k = 0; k < (int)(len / 4); ++k) {
                const uint32_t w = trnd();
                memcpy(col + 4 * k, &w, 4);
            }
        }
        off += len + 8;
    }
    *size = one_in(15) ? 0 : off;
    return f;
}

static void test_vcn(int rounds)
{
    static uint8_t freed[MAX_NODES];
    uint16_t *const settings = (uint16_t *)ORIG(0x2347D4E0);
    uint16_t saved[260];
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;

    memcpy(saved, settings, sizeof saved);
    if (getenv("OC_SHOW")) AddVectoredExceptionHandler(1, tcrash);
    for (r = 0; r < rounds + 200; ++r) {
        const uint32_t seed = rnd() | 1;
        uint8_t ret[2][3] = {{0}};
        int k;
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        if (getenv("OC_SHOW")) {
            printf("vcn %d %08x\n", r, seed);
            fflush(stdout);
        }
        g_tseed = seed * 5 + 3;
        for (k = 0; k < g_nfs; ++k) free(g_fs[k].data);
        g_nfs = 0;
        for (k = 0; k < 4; ++k) {
            static const wchar_t *const names[4] = {L"S\\InstalledVoices.vcn", L"S\\InstalledVoices.ini",
                                                    L"S\\UserVoices.vcn", L"S\\UserVoices.ini"};
            uint32_t size;
            uint8_t *data;
            if (one_in(3)) continue;
            data = tvcn_file(&size);
            tlang_add(names[k], 0, 0, data, size, one_in(12) ? 4 : one_in(20) ? 5 : 0);
        }
        g_create_fail = (int)(rnd() % 10) == 0;
        g_write_short = (int)(rnd() % 10) == 0;
        for (side = 0; side < 2; ++side) {
            const int which = (int)(seed % 3) == 2 ? 0 : 1;
            oo_voice_list *list;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            set_wide(settings, "S");
            hooks(1);
            alloc_hooks(1);
            vcn_hooks(1);
            list = (oo_voice_list *)tnew(sizeof *list);
            list->buf = NULL;
            list->count = (int32_t)(trnd() % 3); /* columns before the count fill these in */
            list->entries = (oo_voice_entry *)tnew(2 * sizeof(oo_voice_entry));
            for (k = 0; k < 2; ++k) { /* names that end in their fields, for the writer */
                list->entries[k].name[41] = 0;
                list->entries[k].voice_name[31] = 0;
                list->entries[k].voice_name[63] = 0;
            }
            /* read, read again over it, then write it back */
            for (k = 0; k < 2; ++k)
                ret[side][k] = side ? oo_voice_list_read(k ? which : 1 - which, list)
                                    : ((vcn_read_fn)ORIG(0x23425980))(k ? which : 1 - which, list);
            if (list->count >= 0 && list->count <= 20 && list->entries)
                ret[side][2] = side ? oo_voice_list_write(which, list) : ((vcn_write_fn)ORIG(0x234261D0))(which, list);
            vcn_hooks(0);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice files, round %d, seed %08x", r, seed);
        if (getenv("OC_SEED")) { /* the calls of a replayed round, side by side */
            int q;
            printf("ret %d %d %d / %d %d %d; calls %d / %d\n", ret[0][0], ret[0][1], ret[0][2], ret[1][0], ret[1][1],
                   ret[1][2], g_nev[0], g_nev[1]);
            for (q = 0; q < g_nev[0] || q < g_nev[1]; ++q)
                printf("%3d  %3d %08x   %3d %08x\n", q, q < g_nev[0] ? g_ev[0][q].kind : -1,
                       q < g_nev[0] ? (unsigned)(uintptr_t)g_ev[0][q].value : 0, q < g_nev[1] ? g_ev[1][q].kind : -1,
                       q < g_nev[1] ? (unsigned)(uintptr_t)g_ev[1][q].value : 0);
        }
        if (memcmp(ret[0], ret[1], sizeof ret[0])) fail("result", ctx);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice files, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    memcpy(settings, saved, sizeof saved);
    if (g_bad_flags) printf("voice files: %ld calls with other flags than the hybrid's\n", g_bad_flags);
    printf("the voice lists' files: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the voice list's functions (0x23424160 to 0x23424880) on random
 * lists, and the scan, the build and the end (0x23426F70, 0x23427610,
 * 0x23427A70) on the voice files in memory ---- */

typedef oo_voice_list *(__fastcall *vl_init_fn)(oo_voice_list *, void *);
typedef int32_t(__fastcall *vl_append_fn)(oo_voice_list *, void *, const oo_voice_entry *, uint8_t);
typedef void(__fastcall *vl_copy_objects_fn)(oo_voice_list *, void *, int32_t, const oo_voice_entry *);
typedef uint8_t(__fastcall *vl_k_fn)(oo_voice_list *, void *, int32_t);
typedef uint8_t(__fastcall *vl_same_fn)(const oo_voice_list *, void *, const oo_voice_list *);
typedef int32_t(__fastcall *vl_find_fn)(const oo_voice_list *, void *, const uint16_t *, int32_t);
typedef int32_t(__fastcall *vl_list_fn)(oo_voice_list *, void *);
typedef uint8_t(__fastcall *vl_copy_fn)(oo_voice_list *, void *, const oo_voice_list *, uint8_t);
typedef int32_t(__cdecl *vl_scan_fn)(oo_voice_list *, const oo_language_list *);
typedef uint8_t(__cdecl *vl_build_fn)(oo_voice_list *, const oo_language_list *);
typedef void(__cdecl *vl_end_fn)(oo_voice_list *);

/* an entry as a list holds it: names that end in their fields, a header
 * and language data of its own or none */
static void tvl_entry(oo_voice_entry *e)
{
    static const char *const names[4] = {"Brad", "Lucy", "Dave", "Alan"};
    const char *n = names[trnd() % 4];
    int k;
    e->f000 = (uint16_t)(trnd() % 4);
    e->lang = (int16_t)(one_in(2) ? 1 : 44);
    e->users = 0;
    e->file = -1;
    e->name[41] = 0;
    for (k = 0; n[k]; ++k) e->voice_name[k] = e->voice_name[32 + k] = (uint16_t)n[k];
    e->voice_name[k] = e->voice_name[32 + k] = 0;
    if (one_in(4)) e->voice_name[32] = 'X'; /* a second name of its own */
    *(uint32_t *)((uint8_t *)e + 0xE8) = one_in(3) ? 0x1000 : trnd() & 0x30;
    e->header = NULL;
    e->lang_data = NULL;
    if (one_in(3)) {
        e->header = (oo_voice_header *)tnew(sizeof(oo_voice_header));
        e->header->unit_count = trnd() % 8;
        e->header->extra = one_in(2) ? tnew(4 * e->header->unit_count + 4) : NULL;
    }
    if (one_in(3)) e->lang_data = (oo_language_data *)tnew(sizeof(oo_language_data));
}

static void test_vlist(int rounds)
{
    static uint8_t freed[MAX_NODES];
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;
    oo_cached_file *const caches[3] = {(oo_cached_file *)ORIG(0x23483EE8), (oo_cached_file *)ORIG(0x2348D078),
                                       (oo_cached_file *)ORIG(0x23496208)};
    static oo_cached_file saved_caches[3][OO_CACHED_FILES];
    for (i = 0; i < 3; ++i) memcpy(saved_caches[i], caches[i], sizeof saved_caches[i]);
    /* the original's runtime makes its _gmtime64 buffer the first time a
     * header's defaults ask for the date: made here, outside the rounds */
    {
        static uint8_t scratch[0x30C];
        ((void(__fastcall *)(void *, void *))ORIG(0x23422D60))(scratch, NULL);
    }

    for (r = 0; r < rounds / 2 + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        int32_t log[2][64];
        int nlog[2] = {0, 0};
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_voice_list *l[2];
            oo_voice_entry *pool;
            int k, op;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            hooks(1);
            alloc_hooks(1);
            voice_hooks(1);
            pool = (oo_voice_entry *)tnew(6 * sizeof *pool);
            for (k = 0; k < 3; ++k) tvl_entry(&pool[k]);
            /* twins: each the same as one of the first three but for one field */
            memcpy(&pool[3], &pool[0], sizeof pool[0]);
            pool[3].method ^= 1;
            memcpy(&pool[4], &pool[1], sizeof pool[0]);
            pool[4].voice_name[33] ^= 1;
            memcpy(&pool[5], &pool[2], sizeof pool[0]);
            pool[5].f000 ^= 1;
            for (k = 0; k < 3; ++k) { /* the caches, empty but for a voice file with two users */
                oo_cached_file *const c = caches[k];
                int q;
                memset(c, 0, OO_CACHED_FILES * sizeof *c);
                for (q = 0; q < OO_CACHED_FILES; ++q) c[q].id = -1, c[q].view.file = OO_NO_HANDLE;
            }
            caches[0][OO_CACHED_FILES - 1].users = 2;
            for (k = 0; k < 2; ++k) {
                l[k] = (oo_voice_list *)tnew(sizeof *l[k]);
                if (side) oo_voice_list_init(l[k]);
                else ((vl_init_fn)ORIG(0x23424160))(l[k], NULL);
            }
            for (op = 0; op < 30 && nlog[side] < 61; ++op) { /* an operation logs up to three results */
                oo_voice_list *const a = l[trnd() % 2], *const b = l[trnd() % 2];
                const uint32_t what = trnd() % 11;
                int32_t got = 0;
                if (what <= 2 || !a->count) {
                    const oo_voice_entry *e = &pool[trnd() % 6];
                    const uint8_t key = (uint8_t)one_in(3);
                    got = side ? oo_voice_list_append(a, e, key) : ((vl_append_fn)ORIG(0x23424190))(a, NULL, e, key);
                } else if (what == 3) {
                    const int32_t k2 = (int32_t)(trnd() % (uint32_t)a->count);
                    const oo_voice_entry *e = &pool[trnd() % 6];
                    if (side) oo_voice_list_copy_objects(a, k2, e);
                    else ((vl_copy_objects_fn)ORIG(0x23424260))(a, NULL, k2, e);
                } else if (what == 4) {
                    const int32_t k2 = (int32_t)(trnd() % (uint32_t)a->count);
                    if (one_in(3)) { /* as if loaded: its last user, so its objects are freed */
                        a->entries[k2].users = 1;
                        a->entries[k2].file = OO_CACHED_FILES - 1;
                    }
                    got = side ? oo_voice_list_remove(a, k2) : ((vl_k_fn)ORIG(0x23424700))(a, NULL, k2);
                } else if (what == 5) {
                    got = side ? oo_voice_list_same(a, b) : ((vl_same_fn)ORIG(0x234243D0))(a, NULL, b);
                } else if (what == 6) {
                    const oo_voice_entry *e = &pool[trnd() % 6];
                    got = side ? oo_voice_list_find_name(a, e->voice_name + 32, e->lang)
                               : ((vl_find_fn)ORIG(0x234245B0))(a, NULL, e->voice_name + 32, e->lang);
                } else if (what == 7 && a != b) {
                    const uint8_t key = (uint8_t)one_in(3);
                    got = side ? oo_voice_list_copy(a, b, key) : ((vl_copy_fn)ORIG(0x234247D0))(a, NULL, b, key);
                } else if (what == 8) {
                    uint32_t h = 2166136261u;
                    int32_t q;
                    if (side) oo_voice_list_sort(a);
                    else ((void(__fastcall *)(oo_voice_list *, void *))ORIG(0x23424840))(a, NULL);
                    for (q = 0; q < a->count; ++q) h = (h ^ oo_voice_entry_key(&a->entries[q]) ^ a->entries[q].method) * 16777619u;
                    got = (int32_t)h; /* the order it left */
                } else if (what == 10 && a != b && one_in(2)) {
                    /* twins: the same list but for one entry's one field, compared */
                    const int t = (int)(trnd() % 3);
                    if (side) oo_voice_list_copy(b, a, 0), oo_voice_list_append(a, &pool[t], 0), oo_voice_list_append(b, &pool[t + 3], 0);
                    else ((vl_copy_fn)ORIG(0x234247D0))(b, NULL, a, 0), ((vl_append_fn)ORIG(0x23424190))(a, NULL, &pool[t], 0),
                         ((vl_append_fn)ORIG(0x23424190))(b, NULL, &pool[t + 3], 0);
                    got = side ? oo_voice_list_same(a, b) : ((vl_same_fn)ORIG(0x234243D0))(a, NULL, b);
                    if (one_in(2) && a->count > 1) { /* and the next to last taken out */
                        log[side][nlog[side]++] = got;
                        got = side ? oo_voice_list_remove(a, a->count - 2) : ((vl_k_fn)ORIG(0x23424700))(a, NULL, a->count - 2);
                        if (got && a->count && nlog[side] < 63) { /* the order it left */
                            uint32_t h = 2166136261u;
                            int32_t q;
                            for (q = 0; q < a->count; ++q)
                                h = (h ^ oo_voice_entry_key(&a->entries[q]) ^ a->entries[q].method) * 16777619u;
                            log[side][nlog[side]++] = got;
                            got = (int32_t)h;
                        }
                    }
                } else if (what == 9) {
                    got = side ? oo_voice_list_release_entry(a, 0) : ((vl_k_fn)ORIG(0x234243A0))(a, NULL, 0);
                } else {
                    got = one_in(2) ? (side ? oo_voice_list_release(a) : ((vl_list_fn)ORIG(0x23424880))(a, NULL))
                                    : (side ? oo_voice_list_clear(a) : ((vl_list_fn)ORIG(0x23424630))(a, NULL));
                }
                log[side][nlog[side]++] = got;
            }
            voice_hooks(0);
            alloc_hooks(0);
            hooks(0);
            for (k = 0; k < 3; ++k) { /* the caches as the calls left them */
                void *const copy = tnew(OO_CACHED_FILES * sizeof(oo_cached_file));
                memcpy(copy, caches[k], OO_CACHED_FILES * sizeof(oo_cached_file));
            }
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice list, round %d, seed %08x", r, seed);
        if (getenv("OC_SEED")) { /* the calls and results of a replayed round, side by side */
            int q;
            for (q = 0; q < nlog[0] || q < nlog[1]; ++q)
                printf("op %2d: %d / %d\n", q, q < nlog[0] ? log[0][q] : -99, q < nlog[1] ? log[1][q] : -99);
            for (q = 0; q < g_nev[0] || q < g_nev[1]; ++q)
                printf("%3d  %3d %08x   %3d %08x\n", q, q < g_nev[0] ? g_ev[0][q].kind : -1,
                       q < g_nev[0] ? (unsigned)(uintptr_t)g_ev[0][q].value : 0, q < g_nev[1] ? g_ev[1][q].kind : -1,
                       q < g_nev[1] ? (unsigned)(uintptr_t)g_ev[1][q].value : 0);
        }
        if (nlog[0] != nlog[1] || memcmp(log[0], log[1], sizeof log[0][0] * (size_t)nlog[0])) fail("results", ctx);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice list, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    for (i = 0; i < 3; ++i) memcpy(caches[i], saved_caches[i], sizeof saved_caches[i]);
    printf("the voice list's functions: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* The fake voice file's VOHI (random bytes) made a voice of language 1:
 * its key, flags of the edition test, a name that ends, its checksum
 * (CSUM) put right. */
static void tvb_patch_voice(void)
{
    uint8_t *const u = g_vf[0] + 0x84, *vohi = NULL, *csum = NULL;
    static const uint32_t flags[5] = {0, 0x10, 0x20, 0x30, 0x1000};
    const uint32_t count = *(const uint32_t *)u;
    uint32_t k;
    for (k = 0; k < count && k < 23; ++k) {
        uint8_t *const p = u + *(const uint32_t *)(u + 8 + 12 * k);
        if (!memcmp(u + 4 + 12 * k, "VOHI", 4)) vohi = p;
        if (!memcmp(u + 4 + 12 * k, "CSUM", 4)) csum = p;
    }
    if (!vohi) return;
    memset(vohi, 0, 64);
    set_wide((uint16_t *)(void *)vohi, one_in(2) ? "Brad" : "Lucy");
    *(uint32_t *)(void *)(vohi + 0x124) = 1u << 16 | (trnd() % 4);
    *(uint32_t *)(void *)(vohi + 0x110) = flags[trnd() % 5];
    if (csum) *(uint32_t *)(void *)csum = (uint32_t)oo_checksum(vohi, 0x128);
}

/* Each entry's file name cleared after its terminator: the scan's
 * template leaves the rest of it as the original's stack had it (never
 * written to a file: the writer stops at the terminator). */
static void tvb_clean(const oo_voice_list *l)
{
    int32_t k;
    int c;
    if (!l->entries) return;
    for (k = 0; k < l->count; ++k) {
        for (c = 0; c < 42 && l->entries[k].name[c]; ++c) {}
        for (; c < 42; ++c) l->entries[k].name[c] = 0;
    }
}

/* The voice list at start-up and shut-down: builds, an end, builds again
 * reading the files the first wrote, over the voice files in memory, with
 * the languages sometimes changed in between. */
static void test_vbuild(int rounds)
{
    static uint8_t freed[MAX_NODES];
    uint16_t *const settings = (uint16_t *)ORIG(0x2347D4E0), *const tts = (uint16_t *)ORIG(0x234839A0);
    oo_voice_list *const installed = (oo_voice_list *)ORIG(0x2346E530);
    void **const lock = (void **)ORIG(0x23483E34);
    uint16_t saved_settings[260], saved_tts[260];
    uint8_t saved_installed[sizeof(oo_voice_list)];
    static uint8_t vf_saved[sizeof g_vf[0]];
    oo_cached_file *const caches[3] = {(oo_cached_file *)ORIG(0x23483EE8), (oo_cached_file *)ORIG(0x2348D078),
                                       (oo_cached_file *)ORIG(0x23496208)};
    static oo_cached_file saved_caches[3][OO_CACHED_FILES];
    void *const saved_lock = *lock;
    fake_file base[8];
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;

    memcpy(saved_settings, settings, sizeof saved_settings);
    memcpy(saved_tts, tts, sizeof saved_tts);
    memcpy(saved_installed, installed, sizeof saved_installed);
    for (i = 0; i < 3; ++i) memcpy(saved_caches[i], caches[i], sizeof saved_caches[i]);
    {   /* the runtime's _gmtime64 buffer, made outside the rounds */
        static uint8_t scratch[0x30C];
        ((void(__fastcall *)(void *, void *))ORIG(0x23422D60))(scratch, NULL);
    }
    for (r = 0; r < rounds / 3 + 60; ++r) {
        const uint32_t seed = rnd() | 1;
        int32_t ret[2][8];
        int nret[2] = {0, 0};
        voice_file_system(); /* the same files for both sides */
        g_tseed = seed * 11 + 5;
        if (!one_in(5)) tvb_patch_voice();
        memcpy(base, g_fs, sizeof base);
        memcpy(vf_saved, g_vf[0], sizeof vf_saved);
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            static const int32_t ids[4] = {1, 44, 7, 44};
            oo_language_list *langs;
            oo_voice_list *list, *found, *snap;
            int pass, k;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            memcpy(g_fs, base, sizeof base);
            memcpy(g_vf[0], vf_saved, sizeof vf_saved);
            g_nfs = 6;
            g_fs_store = 1;
            set_wide(settings, "S");
            set_wide(tts, "T:\\Language\\");
            memset(installed, 0, sizeof *installed);
            *lock = NULL;
            for (k = 0; k < 3; ++k) { /* the caches: one file mapped in each */
                oo_cached_file *const c = caches[k];
                int q;
                memset(c, 0, OO_CACHED_FILES * sizeof *c);
                for (q = 0; q < OO_CACHED_FILES; ++q) c[q].id = -1, c[q].view.file = OO_NO_HANDLE;
                c[0].mapped = 1, c[0].id = 1, c[0].users = 1, c[0].path[0] = 'x';
                c[0].view.file = FAKE_FILE(0), c[0].view.mapping = FAKE_MAP(0), c[0].view.data = g_vf[0], c[0].view.size = 100;
            }
            hooks(1);
            alloc_hooks(1);
            vcn_hooks(1);
            voice_hooks(1);
            langs = (oo_language_list *)tnew(sizeof *langs);
            langs->count = 1 + (int32_t)(trnd() % 3);
            for (k = 0; k < langs->count; ++k) langs->recs[k].id = ids[trnd() % 4];
            list = (oo_voice_list *)tnew(sizeof *list);
            found = (oo_voice_list *)tnew(sizeof *found);
            if (side) oo_voice_list_init(list), oo_voice_list_init(found);
            else ((vl_init_fn)ORIG(0x23424160))(list, NULL), ((vl_init_fn)ORIG(0x23424160))(found, NULL);
            /* the scan on its own, once or twice; it keeps the edition's flag where TTSVersion reads it */
            *(uint8_t *)ORIG(0x23483DB0) = (uint8_t)trnd();
            ret[side][nret[side]++] = side ? oo_voice_list_scan(found, langs) : ((vl_scan_fn)ORIG(0x23426F70))(found, langs);
            ret[side][nret[side]++] = *(uint8_t *)ORIG(0x23483DB0);
            if (one_in(4))
                ret[side][nret[side]++] = side ? oo_voice_list_scan(found, langs) : ((vl_scan_fn)ORIG(0x23426F70))(found, langs);
            for (pass = 0; pass < 2; ++pass) {
                ret[side][nret[side]++] = side ? oo_voice_list_build(list, langs) : ((vl_build_fn)ORIG(0x23427610))(list, langs);
                if (one_in(4))
                    ret[side][nret[side]++] = side ? oo_voice_list_build(list, langs) : ((vl_build_fn)ORIG(0x23427610))(list, langs);
                snap = (oo_voice_list *)tnew(sizeof *snap); /* the installed list as it was */
                memcpy(snap, installed, sizeof *snap);
                if (side) oo_voice_list_end(list);
                else ((vl_end_fn)ORIG(0x23427A70))(list);
                *lock = NULL;
                /* between the two: the installed list's file gone, or a language less */
                if (one_in(3))
                    for (k = 6; k < g_nfs; ++k)
                        if (wcsstr(g_fs[k].name, L"Installed")) g_fs[k].size = 0;
                if (one_in(3) && langs->count > 1) --langs->count;
                if (one_in(3)) tvb_patch_voice(); /* maybe another name: the users' list loses the old one */
            }
            voice_hooks(0);
            vcn_hooks(0);
            alloc_hooks(0);
            hooks(0);
            for (k = 0; k < 3; ++k) { /* the caches as the end left them */
                void *const copy = tnew(OO_CACHED_FILES * sizeof(oo_cached_file));
                memcpy(copy, caches[k], OO_CACHED_FILES * sizeof(oo_cached_file));
            }
            tvb_clean(list);
            tvb_clean(found);
            if (installed->users) tvb_clean(installed);
            g_fs_store = 0;
            for (k = 6; k < g_nfs; ++k) free(g_fs[k].data);
            g_nfs = 6;
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice list built, round %d, seed %08x", r, seed);
        if (nret[0] != nret[1] || memcmp(ret[0], ret[1], sizeof ret[0][0] * (size_t)nret[0])) fail("results", ctx);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        memset(freed, 0, sizeof freed);
        for (i = 0; i < g_nev[0] && i < MAX_EVENTS; ++i) {
            const int nd = g_ev[0][i].kind == EV_FREE ? node_of(0, g_ev[0][i].value) : -1;
            if (nd >= 0) freed[nd] = 1;
        }
        if (g_ntn[0] != g_ntn[1]) fail("number of blocks", ctx);
        for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i) {
            if (freed[i] || g_tn[0][i].size != g_tn[1][i].size) continue;
            if (!same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "voice list built, round %d, seed %08x, node %d of %u bytes, at +0x%X",
                            r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
        }
        for (side = 0; side < 2; ++side)
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
    }
    memcpy(settings, saved_settings, sizeof saved_settings);
    memcpy(tts, saved_tts, sizeof saved_tts);
    memcpy(installed, saved_installed, sizeof saved_installed);
    for (i = 0; i < 3; ++i) memcpy(caches[i], saved_caches[i], sizeof saved_caches[i]);
    *lock = saved_lock;
    printf("the voice list built and ended: %ld compared, %ld mismatches\n", checks, g_bad - before);
}




/* ---- the engine's settings at start-up (0x23417440, 0x23416C90) -------------
 * Both sides run with the same fake registry, folders, audio libraries,
 * system version and message boxes: the original through its imports, the
 * C through platform functions made as hybrid.c makes them, on these fakes.
 * The state they share is one block of the original's globals, from Wave
 * Out's device list to the drivers' entry points (0x23479F08 to 0x2347D704):
 * the device lists, the settings record and its copy, the lexicons'
 * folder, the system's version, the engine's and settings' folders and the
 * flags, set the same before each side and compared after. */
enum { EV_REG_OPEN = 100, EV_REG_QUERY, EV_REG_DATA, EV_REG_CLOSE, EV_LOAD_LIB, EV_UNLOAD_LIB, EV_PROC, EV_ENUM,
       EV_VERSION, EV_MODULE, EV_SHFOLDER, EV_MKDIR, EV_ALERT, EV_DLL_OPEN, EV_DLL_CLOSE };

#define SET_BLOCK 0x23479F08u
#define SET_BLOCK_SIZE (0x2347D704u - SET_BLOCK)

static const char *const k_set_names[9] = {"Speech On/Off", "Sample Rate", "Sound Effects Volume",
                                           "Synthesis Threshold", "Muting Type", "Output Type",
                                           "DS Muting Type", "Wave Out Dev Name", "DirectSound Dev Name"};
static const char *const k_set_devices[6] = {"Microsoft Sound Mapper", "Primary Sound Driver", "Speakers",
                                             "Headphones (USB)", "SB Live! Wave Device", "Modem #0 Line Playback"};
static struct {
    int store;                    /* the key opens */
    struct {
        int present;
        uint32_t size;
        uint8_t data[600];
    } values[9];
    int driver[2];                /* 0 missing, 1 without AudioEnum, 2 lists */
    oo_device_list lists[2];      /* what each AudioEnum gives */
    int platform;
    int module_fails;
    wchar_t module[200];
    int folder_fails;
    wchar_t folder[200];
    int orpheus_dll;
} g_set;

static uint32_t set_hash(const wchar_t *s)
{
    uint32_t h = 2166136261u;
    for (; *s; ++s) h = (h ^ (uint32_t)*s) * 16777619u;
    return h;
}
static int set_value(const wchar_t *name)
{
    int k, c;
    for (k = 0; k < 9; ++k) {
        for (c = 0; k_set_names[k][c] && name[c] == (wchar_t)k_set_names[k][c]; ++c) {
        }
        if (!k_set_names[k][c] && !name[c]) return k;
    }
    return -1;
}
static int ends_with(const wchar_t *s, const wchar_t *tail)
{
    const size_t n = wcslen(s), m = wcslen(tail);
    return n >= m && !wcscmp(s + n - m, tail);
}

static LSTATUS WINAPI fake_RegOpenKeyExW(HKEY key, LPCWSTR sub, DWORD options, REGSAM sam, PHKEY out)
{
    record(EV_REG_OPEN, (void *)(uintptr_t)((uintptr_t)key ^ (sub ? set_hash(sub) : 1u) ^ options ^ sam));
    if (!g_set.store) return ERROR_FILE_NOT_FOUND;
    *out = (HKEY)(uintptr_t)0x4B4B0001u;
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI fake_RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                                            LPDWORD size)
{
    const int k = set_value(name);
    record(EV_REG_QUERY, (void *)(uintptr_t)(set_hash(name) ^ (uintptr_t)key ^ *size));
    record(EV_REG_DATA, data);
    if (reserved || type) g_bad_flags++;
    if (k < 0 || !g_set.values[k].present) return ERROR_FILE_NOT_FOUND;
    if (*size < g_set.values[k].size) {
        *size = g_set.values[k].size;
        return ERROR_MORE_DATA;
    }
    memcpy(data, g_set.values[k].data, g_set.values[k].size);
    *size = g_set.values[k].size;
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI fake_RegCloseKey(HKEY key)
{
    record(EV_REG_CLOSE, key);
    return ERROR_SUCCESS;
}
static void WINAPI fake_audio_enum(int kind, void *list)
{
    record(EV_ENUM, list);
    memcpy(list, &g_set.lists[kind], sizeof(oo_device_list));
}
static void WINAPI fake_audio_enum_wave(void *list) { fake_audio_enum(0, list); }
static void WINAPI fake_audio_enum_ds(void *list) { fake_audio_enum(1, list); }
static HMODULE WINAPI fake_LoadLibraryW(LPCWSTR path)
{
    const int kind = ends_with(path, L"\\OrpDSF.dll") ? 1 : ends_with(path, L"\\OrpABF.dll") ? 0 : -1;
    record(EV_LOAD_LIB, (void *)(uintptr_t)set_hash(path));
    if (kind < 0 || !g_set.driver[kind]) return NULL;
    return (HMODULE)(uintptr_t)(0x6B6B0000u + (unsigned)kind);
}
static BOOL WINAPI fake_set_FreeLibrary(HMODULE h)
{
    record(EV_UNLOAD_LIB, h);
    return TRUE;
}
static FARPROC WINAPI fake_GetProcAddress(HMODULE h, LPCSTR name)
{
    const int kind = (int)((uintptr_t)h - 0x6B6B0000u);
    record(EV_PROC, (void *)(uintptr_t)((uintptr_t)h ^ (uintptr_t)strcmp(name, "AudioEnum")));
    if ((kind != 0 && kind != 1) || g_set.driver[kind] != 2 || strcmp(name, "AudioEnum")) return NULL;
    return kind ? (FARPROC)fake_audio_enum_ds : (FARPROC)fake_audio_enum_wave;
}
static BOOL WINAPI fake_GetVersionExW(LPOSVERSIONINFOW v)
{
    record(EV_VERSION, (void *)(uintptr_t)v->dwOSVersionInfoSize);
    memset((uint8_t *)v + 4, 0, v->dwOSVersionInfoSize - 4);
    v->dwMajorVersion = 5;
    v->dwPlatformId = (DWORD)g_set.platform;
    return TRUE;
}
static DWORD WINAPI fake_GetModuleFileNameW(HMODULE h, LPWSTR path, DWORD n)
{
    record(EV_MODULE, (void *)(uintptr_t)n);
    (void)h;
    if (g_set.module_fails) return 0;
    wcscpy_s(path, n, g_set.module);
    return (DWORD)wcslen(path);
}
static HRESULT WINAPI fake_SHGetFolderPathW(HWND w, int csidl, HANDLE token, DWORD flags, LPWSTR path)
{
    record(EV_SHFOLDER, (void *)(uintptr_t)((uintptr_t)csidl ^ (uintptr_t)w ^ (uintptr_t)token ^ flags));
    if (g_set.folder_fails) return E_FAIL;
    wcscpy_s(path, 260, g_set.folder);
    return S_OK;
}
static BOOL WINAPI fake_CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sa)
{
    record(EV_MKDIR, (void *)(uintptr_t)(set_hash(path) ^ (uintptr_t)sa));
    return TRUE;
}
static int WINAPI fake_MessageBoxW(HWND w, LPCWSTR text, LPCWSTR caption, UINT type)
{
    record(EV_ALERT, (void *)(uintptr_t)(set_hash(text) * 3u ^ set_hash(caption) ^ type ^ (uintptr_t)w));
    return IDOK;
}
/* the edition check's: an Orpheus.dll beside the module, or not */
static HANDLE WINAPI fake_set_CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                          DWORD disposition, DWORD flags, HANDLE templ)
{
    record(EV_DLL_OPEN, (void *)(uintptr_t)(set_hash(path) ^ access ^ share ^ disposition ^ flags));
    (void)sa, (void)templ;
    return g_set.orpheus_dll && ends_with(path, L"\\Orpheus.dll") ? (HANDLE)(uintptr_t)0x7C7C0001u
                                                                   : INVALID_HANDLE_VALUE;
}
static BOOL WINAPI fake_set_CloseHandle(HANDLE h)
{
    record(EV_DLL_CLOSE, h);
    return TRUE;
}

static void settings_hooks(int on)
{
    static void *saved[14];
    iat_hook("ADVAPI32.dll", "RegOpenKeyExW", (void *)fake_RegOpenKeyExW, &saved[0], on);
    iat_hook("ADVAPI32.dll", "RegQueryValueExW", (void *)fake_RegQueryValueExW, &saved[1], on);
    iat_hook("ADVAPI32.dll", "RegCloseKey", (void *)fake_RegCloseKey, &saved[2], on);
    iat_hook("KERNEL32.dll", "LoadLibraryW", (void *)fake_LoadLibraryW, &saved[3], on);
    iat_hook("KERNEL32.dll", "FreeLibrary", (void *)fake_set_FreeLibrary, &saved[4], on);
    iat_hook("KERNEL32.dll", "GetProcAddress", (void *)fake_GetProcAddress, &saved[5], on);
    iat_hook("KERNEL32.dll", "GetVersionExW", (void *)fake_GetVersionExW, &saved[6], on);
    iat_hook("KERNEL32.dll", "GetModuleFileNameW", (void *)fake_GetModuleFileNameW, &saved[7], on);
    iat_hook("SHELL32.dll", "SHGetFolderPathW", (void *)fake_SHGetFolderPathW, &saved[8], on);
    iat_hook("KERNEL32.dll", "CreateDirectoryW", (void *)fake_CreateDirectoryW, &saved[9], on);
    iat_hook("USER32.dll", "MessageBoxW", (void *)fake_MessageBoxW, &saved[10], on);
    iat_hook("KERNEL32.dll", "CreateFileW", (void *)fake_set_CreateFileW, &saved[11], on);
    iat_hook("KERNEL32.dll", "CloseHandle", (void *)fake_set_CloseHandle, &saved[12], on);
}

/* The C side's platform, as hybrid.c makes it, on the fakes. */
void *oo_plat_settings_open(void)
{
    HKEY key = NULL;
    if (fake_RegOpenKeyExW(HKEY_CURRENT_USER, *(LPCWSTR *)ORIG(0x2347D6EC), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return NULL;
    return key;
}
int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    DWORD n = *size;
    const LSTATUS r = fake_RegQueryValueExW((HKEY)store, (LPCWSTR)name, NULL, NULL, (LPBYTE)data, &n);
    *size = n;
    return (int32_t)r;
}
void oo_plat_settings_close(void *store) { fake_RegCloseKey((HKEY)store); }
uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    return ((uint8_t(__cdecl *)(HMODULE, uint16_t *))ORIG(0x23424970))(*(HMODULE *)ORIG(0x2346E504), path);
}
uint8_t oo_plat_user_folder(uint16_t path[262])
{
    if (fake_SHGetFolderPathW(NULL, 0x801A, NULL, 0, (LPWSTR)path) < 0) return 0;
    lstrcatW((LPWSTR)path, L"\\Orpheus");
    fake_CreateDirectoryW((LPCWSTR)path, NULL);
    return 1;
}
void oo_plat_make_folder(const uint16_t *path) { fake_CreateDirectoryW((LPCWSTR)path, NULL); }
static HMODULE *set_driver_slot(int32_t kind) { return (HMODULE *)ORIG(kind ? 0x2347D6F4 : 0x2347D6F8); }
uint8_t oo_plat_audio_driver_open(int32_t kind)
{
    WCHAR path[260];
    HMODULE *const slot = set_driver_slot(kind);
    lstrcpyW(path, (LPCWSTR)ORIG(0x2347D2D0));
    lstrcatW(path, kind ? L"\\OrpDSF.dll" : L"\\OrpABF.dll");
    *slot = ((HMODULE(__cdecl *)(HMODULE *, LPCWSTR))ORIG(0x234248C0))(slot, path);
    return (uint8_t)(*slot != NULL);
}
uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    FARPROC *const entry = (FARPROC *)ORIG(kind ? 0x2347D6FC : 0x2347D700);
    *entry = fake_GetProcAddress(*set_driver_slot(kind), "AudioEnum");
    if (!*entry) return 0;
    ((void(WINAPI *)(void *))*entry)(list);
    return 1;
}
void oo_plat_audio_driver_close(int32_t kind)
{
    ((void(__cdecl *)(HMODULE *))ORIG(0x234248F0))(set_driver_slot(kind));
}
int32_t oo_plat_os_platform(void)
{
    OSVERSIONINFOW *const v = (OSVERSIONINFOW *)ORIG(0x2347B968);
    ((BOOL(__cdecl *)(OSVERSIONINFOW *))ORIG(0x234248A0))(v);
    return (int32_t)v->dwPlatformId;
}
void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    fake_MessageBoxW(NULL, (LPCWSTR)text, (LPCWSTR)caption, type);
}

static void set_name(uint16_t *dst, const char *src)
{
    do *dst++ = (uint16_t)(uint8_t)*src;
    while (*src++);
}
/* a device list: up to 10 devices from the pool (or DirectSound's 102 or
 * 103), every name terminated (the original copies a name to its
 * terminator) and the rest zero */
static void set_list(oo_device_list *l, int ds)
{
    int k;
    memset(l, 0, sizeof *l);
    l->count = ds && one_in(6) ? 102 + (int32_t)(trnd() % 2) : (int32_t)(trnd() % 5 == 0 ? 0 : trnd() % 11);
    for (k = 0; k < 10; ++k) {
        if (k < l->count || one_in(4)) set_name(l->names[k], k_set_devices[trnd() % 6]);
        l->caps[k] = (int32_t)(trnd() % 4);
    }
}
static const char *const k_set_paths[5] = {"C:\\Program Files\\Orpheus\\A3s.dll", "D:\\OrpTTS\\A3s.dll",
                                           "C:\\A3s.dll", "A3s.dll", "E:\\Speech\\Engines\\Orpheus TTS\\A3s.dll"};
static void set_dword_value(int k, int good)
{
    static const int32_t good_picks[7][4] = {{0, 1, 1, 0},     {8000, 16000, 8000, 16000},  {0, 40, 100, 55},
                                             {0, 100, 50, 99}, {0, 1, 1, 0},                {0, 1, 0, 1},
                                             {0, 1, 0, 0}};
    static const int32_t picks[7][6] = {{0, 1, 1, 2, -1, 1},
                                        {8000, 11025, 16000, 22050, 44100, 16000},
                                        {0, 40, 100, 101, -1, 55},
                                        {0, 100, 101, -5, 50, 99},
                                        {0, 1, 2, -1, 1, 0},
                                        {0, 1, 2, -1, 1, 1},
                                        {0, 1, 2, -1, 1, 0}};
    const int32_t v = good ? good_picks[k][trnd() % 4] : one_in(8) ? (int32_t)trnd() : picks[k][trnd() % 6];
    g_set.values[k].size = !good && one_in(8) ? (uint32_t)(trnd() % 3) * 2 + 2 : 4; /* 2, 4 or 6 bytes now and then */
    if (k == 0 && one_in(2)) g_set.values[k].size = 2; /* the first value is read only when it fits in 2 bytes */
    memset(g_set.values[k].data, 0, sizeof g_set.values[k].data);
    memcpy(g_set.values[k].data, &v, 4);
    g_set.values[k].data[4] = (uint8_t)trnd();
    g_set.values[k].data[5] = (uint8_t)trnd();
}
static void set_scenario(void)
{
    const int good = one_in(2); /* a store with only values the engine takes */
    int k;
    memset(&g_set, 0, sizeof g_set);
    g_set.store = !one_in(4);
    for (k = 0; k < 9; ++k) {
        g_set.values[k].present = !one_in(3);
        if (k < 7) {
            set_dword_value(k, good);
        } else { /* a device's name, as long as the store holds it */
            uint16_t name[256] = {0};
            set_name(name, one_in(6) ? "" : k_set_devices[trnd() % 6]);
            g_set.values[k].size = one_in(8) ? 520 + (uint32_t)(trnd() % 60) : 2 * ((uint32_t)wcslen((wchar_t *)name) + 1);
            memcpy(g_set.values[k].data, name, sizeof name);
        }
    }
    if (good && one_in(2)) { /* one value just out of range, the rest as the engine takes them */
        static const int32_t bad[7] = {2, 44100, 101, -1, 2, 2, 2};
        k = (int)(trnd() % 7);
        memcpy(g_set.values[k].data, &bad[k], 4);
        g_set.values[k].present = 1;
    }
    for (k = 0; k < 2; ++k) {
        g_set.driver[k] = one_in(5) ? 0 : one_in(6) ? 1 : 2;
        set_list(&g_set.lists[k], k);
    }
    g_set.platform = one_in(2) ? 2 : 1;
    g_set.module_fails = one_in(10);
    {
        const char *p = k_set_paths[trnd() % 5];
        for (k = 0; p[k]; ++k) g_set.module[k] = (wchar_t)(uint8_t)p[k];
        g_set.module[k] = 0;
    }
    g_set.folder_fails = one_in(5);
    wcscpy_s(g_set.folder, 200, one_in(2) ? L"C:\\Users\\Someone\\AppData\\Roaming" : L"X:\\Fake AppData");
    g_set.orpheus_dll = one_in(3);
}

static void test_settings(int rounds)
{
    static uint8_t saved[SET_BLOCK_SIZE], base[SET_BLOCK_SIZE], after[2][SET_BLOCK_SIZE];
    uint8_t *const block = (uint8_t *)ORIG(SET_BLOCK);
    long checks = 0, before = g_bad;
    const long flags_before = g_bad_flags;
    char ctx[200];
    int r, side, i;

    /* nothing in the original sets the settings' key name: so the original reads HKEY_CURRENT_USER itself */
    if (*(void **)ORIG(0x2347D6EC)) printf("note: the settings' key name is set at load\n");
    memcpy(saved, block, sizeof saved);
    for (r = 0; r < rounds / 2 + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        const int32_t mode = one_in(4) ? 2 : (int32_t)(trnd() % 2);
        uint8_t from_store;
        int32_t kind;
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        g_tseed = seed;
        set_scenario();
        from_store = (uint8_t)!one_in(4);
        /* the block before: stale device lists, flags, handles left loaded, folders */
        memcpy(base, saved, sizeof base);
        for (kind = 0; kind < 2; ++kind) {
            oo_device_list l;
            set_list(&l, (int)kind);
            memcpy(base + (kind ? 0x2347BEA0u : 0x23479F08u) - SET_BLOCK, &l, sizeof l);
        }
        base[0x2347D6EA - SET_BLOCK] = (uint8_t)one_in(2);
        base[0x2347D6EB - SET_BLOCK] = (uint8_t)one_in(2); /* the rates' flags as an earlier start left them */
        base[0x2347D6F0 - SET_BLOCK] = (uint8_t)one_in(2);
        base[0x2347D6F3 - SET_BLOCK] = (uint8_t)one_in(6);
        for (kind = 0; kind < 2; ++kind) {
            const uint32_t h = one_in(4) ? 0x6B6B0000u + (uint32_t)kind : 0;
            memcpy(base + (kind ? 0x2347D6F4u : 0x2347D6F8u) - SET_BLOCK, &h, 4);
        }
        if (one_in(3)) memset(base + 0x2347D4E0u - SET_BLOCK, 0, 2);
        if (one_in(3)) memset(base + 0x2347B758u - SET_BLOCK, 0, 2);
        for (side = 0; side < 2; ++side) {
            g_side = side;
            g_tseed = seed * 7 + 3;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            memcpy(block, base, sizeof base);
            hooks(1);
            settings_hooks(1);
            if (side) {
                oo_settings_folders(mode);
                oo_settings_load((oo_settings *)ORIG(0x2347B338), from_store);
            } else {
                ((void(__cdecl *)(HMODULE, int32_t))ORIG(0x23416C90))(*(HMODULE *)ORIG(0x2346E504), mode);
                ((void(__cdecl *)(void *, int32_t))ORIG(0x23417440))(ORIG(0x2347B338), from_store);
            }
            settings_hooks(0);
            hooks(0);
            memcpy(after[side], block, sizeof after[side]);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "settings, round %d, seed %08x", r, seed);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        if (memcmp(after[0], after[1], sizeof after[0])) {
            for (i = 0; i < (int)sizeof after[0] && after[0][i] == after[1][i]; ++i) {
            }
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "settings, round %d, seed %08x, at %08X", r, seed,
                        SET_BLOCK + (unsigned)i);
            fail("what was left", ctx);
        }
    }
    memcpy(block, saved, sizeof saved);
    if (g_bad_flags != flags_before) fail("the original's registry calls differ from hybrid.c's", "settings");
    printf("the settings at start-up: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the engine thread and its start (0x23406940, 0x234064F0, 0x23406280) ---
 * Both sides run with the same fakes for every Windows call (through
 * A3s.dll's imports, which the C side's platform functions here call too)
 * and for everything the thread calls, the original's through jumps on its
 * entries and the C's through jumps on the C functions' entries (each in
 * another file, so not inlined). The tick is the real one on both sides,
 * with the channel's lock and tick faked under it. The original's thread
 * runs on the test thread; its ExitThread jumps back. */
enum { EV_ENG_LOCK = 130, EV_ENG_UNLOCK, EV_ENG_TICK, EV_ENG_THREAD, EV_ENG_SLEEP, EV_ENG_BUILD, EV_ENG_WINDOW_BUILD,
       EV_ENG_PEEK, EV_ENG_CREATE_WINDOW, EV_ENG_EVENT, EV_ENG_WAIT, EV_ENG_IN_SEND, EV_ENG_REPLY, EV_ENG_BEEP,
       EV_ENG_DISPATCH, EV_ENG_CLOSE, EV_ENG_DESTROY, EV_ENG_UNREGISTER, EV_ENG_EXCHANGE, EV_ENG_EXIT, EV_ENG_CLASS,
       EV_ENG_DESC, EV_ENG_FOLDERS, EV_ENG_SETTINGS, EV_ENG_LANGUAGES, EV_ENG_CHECK, EV_ENG_TIMER, EV_ENG_DEVICE,
       EV_ENG_MIXER, EV_ENG_RESET, EV_ENG_KILL_TIMER, EV_ENG_DESC_RESET, EV_ENG_WINDOW_RELEASE, EV_ENG_LIST_END,
       EV_ENG_RESULT };

#define VIA_IAT(dll, name, type) ((type)*iat_slot(dll, name))

static struct {
    int queue_on;               /* PostThreadMessageW feeds the thread's queue */
    uint32_t queue[64][2];      /* messages and their wparam */
    int nqueue, next, available; /* each wait lets a few more of them through */
    uint32_t waits[64];         /* what each wait gives; after them, a failed wait */
    int nwaits, wait_at;
    int ready_at, status_at;    /* the start's fake Sleep: on which sleep the thread gets ready, and its state */
    int32_t status;
    int sleeps;
    uint8_t build_result;
    int thread_fails;
    int event_fails;            /* 0, or which CreateEventW call fails (1 or 2) */
    int events_made, windows_made;
    jmp_buf exit_jump;
} g_eng;

/* the channels' lock and tick, under the real tick */
static uint8_t eng_lock(oo_channel *ch, uint32_t ms)
{
    record(EV_ENG_LOCK, ch);
    record(EV_ENG_LOCK, (void *)(uintptr_t)ms);
    return (uint8_t)!one_in(4);
}
static void eng_unlock(oo_channel *ch) { record(EV_ENG_UNLOCK, ch); }
static int eng_tick(oo_channel *ch, int32_t volume)
{
    record(EV_ENG_TICK, ch);
    record(EV_ENG_TICK, (void *)(intptr_t)volume);
    if (one_in(3)) ch->talking = !ch->talking;
    return 0;
}
static uint8_t __fastcall o_eng_lock(oo_channel *ch, void *edx, uint32_t ms)
{
    (void)edx;
    return eng_lock(ch, ms);
}
static void __fastcall o_eng_unlock(oo_channel *ch, void *edx)
{
    (void)edx;
    eng_unlock(ch);
}
static int __fastcall o_eng_tick(oo_channel *ch, void *edx, int32_t volume)
{
    (void)edx;
    return eng_tick(ch, volume);
}
static void eng_channel_hooks(int on)
{
    static uint8_t saved[6][5];
    jump_hook(0x23401B30, (void *)o_eng_lock, saved[0], on);
    jump_hook(0x23401B50, (void *)o_eng_unlock, saved[1], on);
    jump_hook(0x23401F60, (void *)o_eng_tick, saved[2], on);
    self_hook((void *)oo_channel_lock, (void *)eng_lock, saved[3], on);
    self_hook((void *)oo_channel_unlock, (void *)eng_unlock, saved[4], on);
    self_hook((void *)oo_channel_tick, (void *)eng_tick, saved[5], on);
}
/* a table of up to 33 channels, some missing, each ticked or not, talking or not */
static void eng_channels(void)
{
    oo_channel **const table = (oo_channel **)ORIG(0x23456410);
    int k;
    for (k = 0; k < 33; ++k) {
        table[k] = NULL;
        if (one_in(3)) continue;
        table[k] = (oo_channel *)tnew(sizeof(oo_channel));
        table[k]->f50 = !one_in(4);
        table[k]->talking = one_in(3);
        table[k]->mute = !one_in(3);
    }
}

/* ---- the start's fakes ---- */
static HANDLE WINAPI fake_eng_CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T stack, LPTHREAD_START_ROUTINE fn, LPVOID arg,
                                           DWORD flags, LPDWORD id)
{
    record(EV_ENG_THREAD, (void *)(uintptr_t)((uintptr_t)sa ^ stack ^ (uintptr_t)arg ^ flags));
    (void)fn;
    if (g_eng.thread_fails) return NULL;
    if (id) *id = 0x777;
    return (HANDLE)(uintptr_t)0x7E7E0001u;
}
static void WINAPI fake_eng_Sleep(DWORD ms)
{
    record(EV_ENG_SLEEP, (void *)(uintptr_t)ms);
    ++g_eng.sleeps;
    if (g_eng.sleeps == g_eng.ready_at) *(volatile LONG *)ORIG(0x2346E500) = 1;
    if (g_eng.sleeps == g_eng.status_at) *(int32_t *)ORIG(0x2347FAC0) = g_eng.status;
}
static uint8_t eng_build(oo_voice_list *list, const oo_language_list *langs)
{
    record(EV_ENG_BUILD, list);
    record(EV_ENG_BUILD, langs);
    return g_eng.build_result;
}
static const int16_t *eng_window_build(int32_t size)
{
    record(EV_ENG_WINDOW_BUILD, (void *)(intptr_t)size);
    return NULL;
}

/* ---- the thread's fakes ---- */
static BOOL WINAPI fake_eng_PeekMessageW(LPMSG m, HWND w, UINT lo, UINT hi, UINT remove)
{
    record(EV_ENG_PEEK, (void *)(uintptr_t)((uintptr_t)w ^ lo * 3u ^ hi * 5u ^ remove * 7u));
    if (!remove || g_eng.next >= g_eng.available) return FALSE;
    memset(m, 0, sizeof *m);
    m->message = g_eng.queue[g_eng.next][0];
    m->wParam = g_eng.queue[g_eng.next][1];
    ++g_eng.next;
    return TRUE;
}
static BOOL WINAPI fake_eng_PostThreadMessageW(DWORD thread, UINT msg, WPARAM w, LPARAM l)
{
    record(EV_POST, (void *)(uintptr_t)(thread + msg * 7u + w * 13u + (uintptr_t)l * 17u));
    if (g_eng.nqueue < 64) {
        g_eng.queue[g_eng.nqueue][0] = msg;
        g_eng.queue[g_eng.nqueue][1] = (uint32_t)w;
        ++g_eng.nqueue;
        g_eng.available = g_eng.nqueue; /* a message posted is there at once, with all before it */
    }
    return TRUE;
}
static HWND WINAPI fake_eng_CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int cx,
                                            int cy, HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    record(EV_ENG_CREATE_WINDOW, (void *)(uintptr_t)(wide_hash(cls) ^ wide_hash(title) * 3u ^ ex ^ style ^
                                                     (uint32_t)x ^ (uint32_t)y * 5u ^ (uint32_t)cx * 7u ^
                                                     (uint32_t)cy * 11u ^ (uintptr_t)parent ^ (uintptr_t)menu ^
                                                     (uintptr_t)param));
    (void)inst;
    return (HWND)(uintptr_t)(0x5100u + (unsigned)++g_eng.windows_made);
}
static HANDLE WINAPI fake_eng_CreateEventW(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCWSTR name)
{
    record(EV_ENG_EVENT, (void *)(uintptr_t)((uintptr_t)sa ^ (uintptr_t)manual * 3u ^ (uintptr_t)initial * 5u ^
                                            (uintptr_t)name));
    if (++g_eng.events_made == g_eng.event_fails) return NULL;
    return (HANDLE)(uintptr_t)(0x5200u + (unsigned)g_eng.events_made);
}
static DWORD WINAPI fake_eng_MsgWait(DWORD n, const HANDLE *events, BOOL all, DWORD ms, DWORD mask)
{
    record(EV_ENG_WAIT, (void *)(uintptr_t)(n ^ (uintptr_t)all * 3u ^ mask * 5u));
    record(EV_ENG_WAIT, (void *)(uintptr_t)ms);
    record(EV_ENG_WAIT, events[0]);
    record(EV_ENG_WAIT, events[1]);
    g_eng.available += 1 + (int)(trnd() % 2);
    if (g_eng.available > g_eng.nqueue) g_eng.available = g_eng.nqueue;
    return g_eng.wait_at < g_eng.nwaits ? g_eng.waits[g_eng.wait_at++] : WAIT_FAILED;
}
static BOOL WINAPI fake_eng_InSendMessage(void)
{
    record(EV_ENG_IN_SEND, NULL);
    return one_in(5);
}
static BOOL WINAPI fake_eng_ReplyMessage(LRESULT r)
{
    record(EV_ENG_REPLY, (void *)r);
    return TRUE;
}
static BOOL WINAPI fake_eng_MessageBeep(UINT t)
{
    record(EV_ENG_BEEP, (void *)(uintptr_t)t);
    return TRUE;
}
static BOOL WINAPI fake_eng_TranslateMessage(const MSG *m)
{
    oo_channel **const table = (oo_channel **)ORIG(0x23456410);
    record(EV_ENG_DISPATCH, (void *)(uintptr_t)m->message);
    /* meanwhile another thread opens or closes channels: what a tick a message asks for sees */
    if (one_in(2)) {
        if (table[0]) {
            table[0] = NULL;
        } else {
            table[0] = (oo_channel *)tnew(sizeof(oo_channel));
            table[0]->f50 = 1;
            table[0]->talking = one_in(2);
        }
    }
    if (one_in(2)) *(uint32_t *)ORIG(0x2346E52C) = trnd() % 34;
    return TRUE;
}
static LRESULT WINAPI fake_eng_DispatchMessageW(const MSG *m)
{
    record(EV_ENG_DISPATCH, (void *)(uintptr_t)(m->message + 1));
    return 0;
}
static BOOL WINAPI fake_eng_CloseHandle(HANDLE h)
{
    record(EV_ENG_CLOSE, h);
    return TRUE;
}
static BOOL WINAPI fake_eng_DestroyWindow(HWND w)
{
    record(EV_ENG_DESTROY, w);
    return TRUE;
}
static BOOL WINAPI fake_eng_UnregisterClassW(LPCWSTR cls, HINSTANCE inst)
{
    record(EV_ENG_UNREGISTER, (void *)(uintptr_t)wide_hash(cls));
    (void)inst;
    return TRUE;
}
static LONG WINAPI fake_eng_InterlockedExchange(volatile LONG *target, LONG value)
{
    const LONG old = *target;
    record(EV_ENG_EXCHANGE, (void *)target);
    record(EV_ENG_EXCHANGE, (void *)(intptr_t)value);
    *target = value;
    return old;
}
static void WINAPI fake_eng_ExitThread(DWORD code)
{
    record(EV_ENG_RESULT, (void *)(uintptr_t)code);
    longjmp(g_eng.exit_jump, 1);
}

/* the thread's callees: the original's (cdecl or thiscall) and the C's */
static char __cdecl o_eng_class(LPCWSTR cls)
{
    record(EV_ENG_CLASS, (void *)(uintptr_t)wide_hash(cls));
    return 1;
}
static int __fastcall o_eng_desc(void *desc, void *edx, HMODULE m)
{
    uint8_t *const d = (uint8_t *)desc;
    int32_t v;
    (void)edx, (void)m;
    record(EV_ENG_DESC, desc);
    v = one_in(4) ? 2 : 1;
    memcpy(d + 4, &v, 4);
    v = g_eng.status;
    memcpy(d + 8, &v, 4);
    d[0x0C] = (uint8_t)one_in(2);
    d[0x0E] = (uint8_t)one_in(5);
    return 0;
}
static void eng_folders(int32_t mode) { record(EV_ENG_FOLDERS, (void *)(intptr_t)mode); }
static BOOL __cdecl o_eng_folders(HMODULE m, int32_t mode)
{
    (void)m;
    eng_folders(mode);
    return TRUE;
}
static void eng_settings(oo_settings *s, uint8_t from_store)
{
    record(EV_ENG_SETTINGS, s);
    record(EV_ENG_SETTINGS, (void *)(uintptr_t)from_store);
    record(EV_ENG_SETTINGS, (void *)(uintptr_t)*(uint8_t *)ORIG(0x2347D6F3)); /* loads only when 0 */
    *(uint8_t *)ORIG(0x2347D6F3) = 1;
    ((uint8_t *)s)[trnd() % sizeof *s] = (uint8_t)trnd(); /* the copy after it must have it */
}
static int32_t eng_languages(oo_language_list *l)
{
    record(EV_ENG_LANGUAGES, l);
    return 1;
}
static char __fastcall o_eng_check(void *desc, void *edx)
{
    (void)edx;
    record(EV_ENG_CHECK, desc);
    return (char)one_in(6);
}
static void __cdecl o_eng_timer(HWND w)
{
    record(EV_ENG_TIMER, w);
    if (one_in(4)) *(int32_t *)ORIG(0x2347FAC0) = 4; /* the state read again after it */
}
static void __cdecl o_eng_device_reset(void) { record(EV_ENG_DEVICE, NULL); }
static int32_t __cdecl o_eng_mixer_stop(int32_t channel)
{
    record(EV_ENG_MIXER, (void *)(intptr_t)channel);
    return 0;
}
static void eng_reset(oo_channel *ch) { record(EV_ENG_RESET, ch); }
static void __fastcall o_eng_reset(oo_channel *ch, void *edx)
{
    (void)edx;
    eng_reset(ch);
}
static void __cdecl o_eng_kill_timer(HWND w) { record(EV_ENG_KILL_TIMER, w); }
static void __fastcall o_eng_desc_reset(void *desc, void *edx, HMODULE m)
{
    (void)edx, (void)m;
    record(EV_ENG_DESC_RESET, desc);
}
static void eng_window_release(void) { record(EV_ENG_WINDOW_RELEASE, NULL); }
static void eng_list_end(oo_voice_list *l) { record(EV_ENG_LIST_END, l); }

static void eng_thread_hooks(int on)
{
    static uint8_t saved[26][5];
    static void *saved_iat[16];
    static const char *const k32[5] = {"CreateEventW", "CloseHandle", "InterlockedExchange", "ExitThread",
                                       "MsgWaitForMultipleObjects"};
    void *const k32_fns[5] = {(void *)fake_eng_CreateEventW, (void *)fake_eng_CloseHandle,
                              (void *)fake_eng_InterlockedExchange, (void *)fake_eng_ExitThread,
                              (void *)fake_eng_MsgWait};
    static const char *const user[9] = {"PeekMessageW", "CreateWindowExW", "InSendMessage", "ReplyMessage",
                                        "MessageBeep", "TranslateMessage", "DispatchMessageW", "DestroyWindow",
                                        "UnregisterClassW"};
    void *const user_fns[9] = {(void *)fake_eng_PeekMessageW,   (void *)fake_eng_CreateWindowExW,
                               (void *)fake_eng_InSendMessage,  (void *)fake_eng_ReplyMessage,
                               (void *)fake_eng_MessageBeep,    (void *)fake_eng_TranslateMessage,
                               (void *)fake_eng_DispatchMessageW, (void *)fake_eng_DestroyWindow,
                               (void *)fake_eng_UnregisterClassW};
    int k;
    for (k = 0; k < 5; ++k) iat_hook(k == 4 ? "USER32.dll" : "KERNEL32.dll", k32[k], k32_fns[k], &saved_iat[k], on);
    for (k = 0; k < 9; ++k) iat_hook("USER32.dll", user[k], user_fns[k], &saved_iat[5 + k], on);
    iat_hook("USER32.dll", "PostThreadMessageW", (void *)fake_eng_PostThreadMessageW, &saved_iat[14], on);
    jump_hook(0x23406470, (void *)o_eng_class, saved[0], on);
    jump_hook(0x23422AC0, (void *)o_eng_desc, saved[1], on);
    jump_hook(0x23416C90, (void *)o_eng_folders, saved[2], on);
    jump_hook(0x23417440, (void *)eng_settings, saved[3], on);
    jump_hook(0x234269C0, (void *)eng_languages, saved[4], on);
    jump_hook(0x23422560, (void *)o_eng_check, saved[5], on);
    jump_hook(0x23428790, (void *)o_eng_timer, saved[6], on);
    jump_hook(0x23401400, (void *)o_eng_device_reset, saved[7], on);
    jump_hook(0x23402780, (void *)o_eng_mixer_stop, saved[8], on);
    jump_hook(0x234016F0, (void *)o_eng_reset, saved[9], on);
    jump_hook(0x234287C0, (void *)o_eng_kill_timer, saved[10], on);
    jump_hook(0x23422570, (void *)o_eng_desc_reset, saved[11], on);
    jump_hook(0x23417940, (void *)eng_window_release, saved[12], on);
    jump_hook(0x23427A70, (void *)eng_list_end, saved[13], on);
    self_hook((void *)oo_settings_folders, (void *)eng_folders, saved[14], on);
    self_hook((void *)oo_settings_load, (void *)eng_settings, saved[15], on);
    self_hook((void *)oo_language_list_build, (void *)eng_languages, saved[16], on);
    self_hook((void *)oo_channel_reset, (void *)eng_reset, saved[17], on);
    self_hook((void *)oo_window_release, (void *)eng_window_release, saved[18], on);
    self_hook((void *)oo_voice_list_end, (void *)eng_list_end, saved[19], on);
    self_hook((void *)oo_device_reset, (void *)o_eng_device_reset, saved[24], on);
    self_hook((void *)oo_mixer_stop, (void *)o_eng_mixer_stop, saved[25], on);
}

/* ---- the C side's platform for the thread, as hybrid.c makes it, through A3s.dll's imports ---- */
#define ENG_HINSTANCE (*(HINSTANCE *)ORIG(0x2346E504))
#define ENG_CLASS ((LPCWSTR)ORIG(0x234442D0))
static MSG g_eng_msg;
static DWORD WINAPI eng_thread_entry(LPVOID unused)
{
    (void)unused;
    return oo_engine_thread();
}
uint8_t oo_plat_engine_thread_start(void)
{
    HANDLE *const thread = (HANDLE *)ORIG(0x2346E510);
    if (*thread) return 0;
    *thread = VIA_IAT("KERNEL32.dll", "CreateThread", HANDLE(WINAPI *)(LPSECURITY_ATTRIBUTES, SIZE_T,
                                                                       LPTHREAD_START_ROUTINE, LPVOID, DWORD,
                                                                       LPDWORD))(
        NULL, 0, eng_thread_entry, NULL, 0, (DWORD *)ORIG(0x2346E520));
    return (uint8_t)(*thread != NULL);
}
void oo_plat_engine_thread_open(void)
{
    MSG m;
    VIA_IAT("USER32.dll", "PeekMessageW", BOOL(WINAPI *)(LPMSG, HWND, UINT, UINT, UINT))(&m, NULL, 0x400, 0x400, 0);
    ((char(__cdecl *)(LPCWSTR))ORIG(0x23406470))(ENG_CLASS);
}
void oo_plat_install_desc_fill(void)
{
    ((void(__fastcall *)(void *, void *, HINSTANCE))ORIG(0x23422AC0))(ORIG(0x2347FAB8), NULL, ENG_HINSTANCE);
}
void oo_plat_engine_windows(void)
{
    typedef HWND(WINAPI * create_fn)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE,
                                     LPVOID);
    HWND *const first = (HWND *)ORIG(0x2346E508), *const second = (HWND *)ORIG(0x2346E50C);
    LPCWSTR title;
    if (!*first)
        *first = VIA_IAT("USER32.dll", "CreateWindowExW", create_fn)(
            0, ENG_CLASS, (LPCWSTR)ORIG(0x23444380), 0xCF0000, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            CW_USEDEFAULT, NULL, NULL, ENG_HINSTANCE, NULL);
    if (*(uint8_t *)ORIG(0x2347FAC6)) title = (LPCWSTR)ORIG(0x23444350);
    else if (*(int32_t *)ORIG(0x2347FAC0) == 4) title = (LPCWSTR)ORIG(0x23444324);
    else title = (LPCWSTR)ORIG(0x2344430C);
    if (!*second)
        *second = VIA_IAT("USER32.dll", "CreateWindowExW", create_fn)(0, ENG_CLASS, title, 0xCF0000, CW_USEDEFAULT,
                                                                       CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                                                       NULL, NULL, ENG_HINSTANCE, NULL);
}
uint8_t oo_plat_engine_event_new(int32_t k)
{
    HANDLE *const event = (HANDLE *)ORIG(k ? 0x2346E518 : 0x2346E514);
    *event = VIA_IAT("KERNEL32.dll", "CreateEventW", HANDLE(WINAPI *)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCWSTR))(
        NULL, FALSE, FALSE, NULL);
    return (uint8_t)(*event != NULL);
}
void oo_plat_install_watch_start(void)
{
    int32_t *const status = (int32_t *)ORIG(0x2347FAC0);
    if (((char(__fastcall *)(void *, void *))ORIG(0x23422560))(ORIG(0x2347FAB8), NULL)) return;
    if (*status != 4) {
        ((void(__cdecl *)(HWND))ORIG(0x23428790))(*(HWND *)ORIG(0x2346E508));
        if (*status != 4) return;
    }
    if (oo_plat_config_is_host() || *(uint8_t *)ORIG(0x2347D6F1)) return;
    if (!oo_plat_config_raise()) {
        DWORD code;
        ((uint8_t(__cdecl *)(HINSTANCE, LPCWSTR, int32_t, DWORD *))ORIG(0x23424B90))(
            ENG_HINSTANCE, (LPCWSTR)ORIG(0x234442C4), 0, &code);
    }
}
uint32_t oo_plat_engine_wait(uint32_t ms)
{
    HANDLE events[2];
    DWORD woke;
    events[0] = *(HANDLE *)ORIG(0x2346E514);
    events[1] = *(HANDLE *)ORIG(0x2346E518);
    woke = VIA_IAT("USER32.dll", "MsgWaitForMultipleObjects", DWORD(WINAPI *)(DWORD, const HANDLE *, BOOL, DWORD,
                                                                                DWORD))(2, events, FALSE, ms, 0x4FF);
    if (VIA_IAT("USER32.dll", "InSendMessage", BOOL(WINAPI *)(void))())
        VIA_IAT("USER32.dll", "ReplyMessage", BOOL(WINAPI *)(LRESULT))(1);
    return woke;
}
uint8_t oo_plat_engine_message(uint32_t *message, uint32_t *wparam)
{
    if (!VIA_IAT("USER32.dll", "PeekMessageW", BOOL(WINAPI *)(LPMSG, HWND, UINT, UINT, UINT))(
            &g_eng_msg, NULL, 0, 0, PM_REMOVE | PM_NOYIELD))
        return 0;
    *message = g_eng_msg.message;
    *wparam = (uint32_t)g_eng_msg.wParam;
    return 1;
}
void oo_plat_engine_dispatch(void)
{
    VIA_IAT("USER32.dll", "TranslateMessage", BOOL(WINAPI *)(const MSG *))(&g_eng_msg);
    VIA_IAT("USER32.dll", "DispatchMessageW", LRESULT(WINAPI *)(const MSG *))(&g_eng_msg);
}
void oo_plat_engine_thread_close(void)
{
    HANDLE *const events[2] = {(HANDLE *)ORIG(0x2346E514), (HANDLE *)ORIG(0x2346E518)};
    HWND *const first = (HWND *)ORIG(0x2346E508), *const second = (HWND *)ORIG(0x2346E50C);
    MSG m;
    int k;
    while (VIA_IAT("USER32.dll", "PeekMessageW", BOOL(WINAPI *)(LPMSG, HWND, UINT, UINT, UINT))(
        &m, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) {
    }
    for (k = 0; k < 2; ++k)
        if (*events[k]) {
            VIA_IAT("KERNEL32.dll", "CloseHandle", BOOL(WINAPI *)(HANDLE))(*events[k]);
            *events[k] = NULL;
        }
    ((void(__cdecl *)(HWND))ORIG(0x234287C0))(*first);
    if (*(int32_t *)ORIG(0x2347FAC0))
        ((void(__fastcall *)(void *, void *, HINSTANCE))ORIG(0x23422570))(ORIG(0x2347FAB8), NULL, ENG_HINSTANCE);
    if (*second) {
        VIA_IAT("USER32.dll", "DestroyWindow", BOOL(WINAPI *)(HWND))(*second);
        *second = NULL;
    }
    if (*first) {
        VIA_IAT("USER32.dll", "DestroyWindow", BOOL(WINAPI *)(HWND))(*first);
        *first = NULL;
    }
    VIA_IAT("USER32.dll", "UnregisterClassW", BOOL(WINAPI *)(LPCWSTR, HINSTANCE))(ENG_CLASS, ENG_HINSTANCE);
}
void oo_plat_beep(void) { VIA_IAT("USER32.dll", "MessageBeep", BOOL(WINAPI *)(UINT))(MB_ICONEXCLAMATION); }
/* The internal device's library on the original's globals, as hybrid.c has it; the system's
 * functions through A3s.dll's import slots, so that the same fakes serve both sides. */
#define OC_DEVICE_FN(k) (*(FARPROC *)ORIG(0x234540C8 + 4 * (k)))
uint8_t oo_plat_device_library_load(int32_t kind)
{
    WCHAR *const path = (WCHAR *)ORIG(0x23453EC0);
    HMODULE *const module = (HMODULE *)ORIG(0x234540DC);
    lstrcpyW(path, (LPCWSTR)ORIG(0x2347FACA));
    lstrcatW(path, *(LPCWSTR *)ORIG(kind ? 0x23450004 : 0x23450000));
    *module = ((HMODULE(__cdecl *)(HMODULE *, LPCWSTR))ORIG(0x234248C0))(module, path);
    return (uint8_t)(*module != NULL);
}
void oo_plat_device_library_error(void) { *(DWORD *)ORIG(0x234540E0) = VIA_IAT("KERNEL32.dll", "GetLastError", DWORD(WINAPI *)(void))(); }
uint8_t oo_plat_device_library_bind(void)
{
    static const char *const names[5] = {"AudioVersion", "AudioClose", "AudioOut", "AudioQuery", "AudioOpen"};
    static const int slots[5] = {0, 2, 3, 4, 1};
    const HMODULE module = *(HMODULE *)ORIG(0x234540DC);
    int k;
    for (k = 0; k < 5; ++k)
        OC_DEVICE_FN(slots[k]) = VIA_IAT("KERNEL32.dll", "GetProcAddress", FARPROC(WINAPI *)(HMODULE, LPCSTR))(
            module, names[k]);
    for (k = 0; k < 5; ++k)
        if (!OC_DEVICE_FN(k)) break;
    if (k == 5) return 1;
    *(DWORD *)ORIG(0x234540E0) = VIA_IAT("KERNEL32.dll", "GetLastError", DWORD(WINAPI *)(void))();
    oo_plat_device_library_unbind();
    return 0;
}
void oo_plat_device_library_unbind(void)
{
    int k;
    for (k = 0; k < 5; ++k) OC_DEVICE_FN(k) = NULL;
}
void oo_plat_device_library_free(void) { ((DWORD(__cdecl *)(HMODULE *))ORIG(0x234248F0))((HMODULE *)ORIG(0x234540DC)); }
uint32_t oo_plat_device_version(void) { return ((uint32_t(WINAPI *)(void))OC_DEVICE_FN(0))(); }
int32_t oo_plat_device_open(int32_t rate)
{
    return ((int32_t(WINAPI *)(HINSTANCE, int32_t))OC_DEVICE_FN(1))(ENG_HINSTANCE, rate);
}
void oo_plat_device_close(void) { ((int32_t(WINAPI *)(HINSTANCE))OC_DEVICE_FN(2))(ENG_HINSTANCE); }
int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    return ((int32_t(WINAPI *)(HINSTANCE, const int16_t *, int32_t, const oo_device_mark *, int32_t))OC_DEVICE_FN(3))(
        ENG_HINSTANCE, pcm, n, marks, nmarks);
}
/* The prompts' files and the user's locale, through A3s.dll's imports as the original asks for them. */
uint8_t oo_plat_file_exists(const uint16_t *path)
{
    return VIA_IAT("KERNEL32.dll", "GetFileAttributesW", DWORD(WINAPI *)(LPCWSTR))((LPCWSTR)path) !=
           INVALID_FILE_ATTRIBUTES;
}
void oo_plat_profile_done(const uint16_t *path) { (void)path; }

void oo_plat_profile_new(const uint16_t *path)
{
    const DWORD mark = 0xFEFF;
    DWORD written = 0;
    const HANDLE file = VIA_IAT("KERNEL32.dll", "CreateFileW",
                                HANDLE(WINAPI *)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE))(
        (LPCWSTR)path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    VIA_IAT("KERNEL32.dll", "WriteFile", BOOL(WINAPI *)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED))(
        file, &mark, 2, &written, NULL);
    VIA_IAT("KERNEL32.dll", "CloseHandle", BOOL(WINAPI *)(HANDLE))(file);
}
void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path)
{
    VIA_IAT("KERNEL32.dll", "WritePrivateProfileStringW", BOOL(WINAPI *)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR))(
        (LPCWSTR)section, (LPCWSTR)key, (LPCWSTR)value, (LPCWSTR)path);
}
uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path)
{
    return VIA_IAT("KERNEL32.dll", "GetPrivateProfileStringW",
                   DWORD(WINAPI *)(LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, DWORD, LPCWSTR))(
        (LPCWSTR)section, (LPCWSTR)key, (LPCWSTR)def, (LPWSTR)out, size, (LPCWSTR)path);
}
uint32_t oo_plat_user_locale(void) { return VIA_IAT("KERNEL32.dll", "GetUserDefaultLCID", LCID(WINAPI *)(void))(); }
/* What the record is filled from, as hybrid.c has it; the system's functions through A3s.dll's imports. */
void oo_plat_module_path(void *module, uint16_t path[260])
{
    VIA_IAT("KERNEL32.dll", "GetModuleFileNameW", DWORD(WINAPI *)(HMODULE, LPWSTR, DWORD))((HMODULE)module,
                                                                                        (LPWSTR)path, 260);
}
void oo_plat_short_path(uint16_t path[260])
{
    VIA_IAT("KERNEL32.dll", "GetShortPathNameW", DWORD(WINAPI *)(LPCWSTR, LPWSTR, DWORD))((LPCWSTR)path,
                                                                                       (LPWSTR)path, 260);
}
uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    const LPCWSTR key = ((char(__cdecl *)(HMODULE))ORIG(0x234249C0))((HMODULE)module) ? (LPCWSTR)ORIG(0x23444268)
                                                                                       : (LPCWSTR)ORIG(0x23444220);
    return ((uint8_t(__fastcall *)(void *, void *, LPCWSTR))ORIG(0x234011C0))(product, NULL, key);
}
void oo_plat_licence_reset(void) { ((int(__cdecl *)(void))ORIG(0x234281E0))(); }
/* pump.c is not compiled here: the channel's tick is the original's */
int oo_channel_tick(oo_channel *ch, int32_t volume_scale)
{
    return ((int(__fastcall *)(oo_channel *, void *, int32_t))ORIG(0x23401F60))(ch, NULL, volume_scale);
}

/* the channel reset's callees, faked on both sides (each is compared on its own elsewhere); the
 * output's clear runs for real on both, as the C's may be inlined into the reset */
static void eng_callee(int which, const void *obj) { record(EV_ENG_RESET + 100 + which, obj); }
static void eng_c_load_params(oo_text_queue *q) { eng_callee(0, q); }
static void eng_c_refresh(oo_symbol *s) { eng_callee(1, s); }
static void eng_c_queue_clear(oo_text_queue *q) { eng_callee(2, q); }
static void eng_c_list_reset(oo_list *l) { eng_callee(3, l); }
static void eng_c_clear_positions(oo_synth *s) { eng_callee(4, s); }
static void eng_c_reload_params(oo_synth *s) { eng_callee(5, s); }
static void eng_c_fs_reset(oo_fsynth *f, uint8_t cascade)
{
    eng_callee(6, f);
    eng_callee(7, (void *)(uintptr_t)cascade);
}
static void eng_c_sfx_clear(oo_sfx_source *x) { eng_callee(8, x); }
static void eng_c_interp_clear(oo_interpolator *x) { eng_callee(9, x); }
static void eng_c_decim_clear(oo_decimator *x) { eng_callee(10, x); }
static void __fastcall eng_o_load_params(void *q, void *edx) { (void)edx, eng_callee(0, q); }
static void __fastcall eng_o_refresh(void *x, void *edx) { (void)edx, eng_callee(1, x); }
static void __fastcall eng_o_queue_clear(void *q, void *edx) { (void)edx, eng_callee(2, q); }
static void __fastcall eng_o_list_reset(void *l, void *edx) { (void)edx, eng_callee(3, l); }
static void __fastcall eng_o_clear_positions(void *x, void *edx) { (void)edx, eng_callee(4, x); }
static void __fastcall eng_o_reload_params(void *x, void *edx) { (void)edx, eng_callee(5, x); }
static void __fastcall eng_o_fs_reset(void *f, void *edx, uint32_t cascade)
{
    (void)edx;
    eng_callee(6, f);
    eng_callee(7, (void *)(uintptr_t)(uint8_t)cascade);
}
static void __fastcall eng_o_sfx_clear(void *x, void *edx) { (void)edx, eng_callee(8, x); }
static void __fastcall eng_o_interp_clear(void *x, void *edx) { (void)edx, eng_callee(9, x); }
static void __fastcall eng_o_decim_clear(void *x, void *edx) { (void)edx, eng_callee(10, x); }
static void eng_reset_hooks(int on)
{
    static uint8_t saved[20][5];
    static const uint32_t va[10] = {0x2341ED00, 0x23417E90, 0x2341ECA0, 0x23421680, 0x23412B70,
                                    0x23412BB0, 0x2341E400, 0x23417670, 0x23415CA0, 0x23415700};
    void *const o[10] = {(void *)eng_o_load_params,  (void *)eng_o_refresh,       (void *)eng_o_queue_clear,
                         (void *)eng_o_list_reset,    (void *)eng_o_clear_positions, (void *)eng_o_reload_params,
                         (void *)eng_o_fs_reset,      (void *)eng_o_sfx_clear,     (void *)eng_o_interp_clear,
                         (void *)eng_o_decim_clear};
    void *const c[10] = {(void *)oo_text_queue_load_params, (void *)oo_symbol_refresh,     (void *)oo_text_queue_clear,
                         (void *)oo_list_reset,             (void *)oo_synth_clear_positions,
                         (void *)oo_synth_reload_params,    (void *)oo_fs_reset,           (void *)oo_sfx_clear,
                         (void *)oo_interp_clear,           (void *)oo_decim_clear};
    void *const cf[10] = {(void *)eng_c_load_params,  (void *)eng_c_refresh,       (void *)eng_c_queue_clear,
                          (void *)eng_c_list_reset,    (void *)eng_c_clear_positions, (void *)eng_c_reload_params,
                          (void *)eng_c_fs_reset,      (void *)eng_c_sfx_clear,     (void *)eng_c_interp_clear,
                          (void *)eng_c_decim_clear};
    int k;
    for (k = 0; k < 10; ++k) {
        jump_hook(va[k], o[k], saved[k], on);
        self_hook(c[k], cf[k], saved[10 + k], on);
    }
}

/* The engine's globals the three parts touch, kept and put back. */
static const struct {
    uint32_t va, size;
} k_eng_globals[] = {{0x2346E500, 0x30}, {0x23456410, 33 * 4}, {0x2347FAB8, 0x20}, {0x2347D6F0, 4},
                     {0x2347B338, 0x41C}, {0x2347BA80, 0x41C}, {0x234523BC, 4}, {0x234802E8, 4}};
#define ENG_NGLOBALS (sizeof k_eng_globals / sizeof k_eng_globals[0])
static void eng_globals(uint8_t *buf, int save)
{
    size_t k, at = 0;
    for (k = 0; k < ENG_NGLOBALS; ++k) {
        uint8_t *const g = (uint8_t *)ORIG(k_eng_globals[k].va);
        if (save) memcpy(buf + at, g, k_eng_globals[k].size);
        else memcpy(g, buf + at, k_eng_globals[k].size);
        at += k_eng_globals[k].size;
    }
}
#define ENG_GLOBALS_SIZE (0x30 + 33 * 4 + 0x20 + 4 + 0x41C + 0x41C + 4 + 4)

static void eng_compare(const char *what, int r, uint32_t seed, const int32_t result[2],
                        uint8_t after[2][ENG_GLOBALS_SIZE])
{
    char ctx[200];
    int i;
    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x", what, r, seed);
    if (getenv("OC_SEED")) { /* the calls of a replayed round, side by side */
        for (i = 0; i < g_nev[0] || i < g_nev[1]; ++i)
            printf("%3d  %3d %08x   %3d %08x\n", i, i < g_nev[0] ? g_ev[0][i].kind : -1,
                   i < g_nev[0] ? (unsigned)g_ev[0][i].value : 0, i < g_nev[1] ? g_ev[1][i].kind : -1,
                   i < g_nev[1] ? (unsigned)g_ev[1][i].value : 0);
        printf("results %d / %d\n", result[0], result[1]);
    }
    if (result[0] != result[1]) fail("results", ctx);
    if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
        fail("number of calls", ctx);
    } else {
        for (i = 0; i < g_nev[0]; ++i)
            if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                fail("calls", ctx);
                break;
            }
    }
    for (i = 0; i < g_ntn[0] && i < g_ntn[1]; ++i)
        if (g_tn[0][i].size != g_tn[1][i].size || !same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
            fail("what was left", ctx);
            break;
        }
    for (i = 0; i < 33; ++i) { /* the channel table: each side's own channels */
        uint32_t p0, p1;
        memcpy(&p0, after[0] + 0x30 + 4 * i, 4);
        memcpy(&p1, after[1] + 0x30 + 4 * i, 4);
        if (!same_value(p0, p1)) {
            fail("channel table", ctx);
            break;
        }
    }
    memcpy(after[1] + 0x30, after[0] + 0x30, 33 * 4);
    if (memcmp(after[0], after[1], ENG_GLOBALS_SIZE)) {
        for (i = 0; i < ENG_GLOBALS_SIZE && after[0][i] == after[1][i]; ++i) {
        }
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, globals at %d", what, r, seed, i);
        fail("globals", ctx);
    }
}

static void test_engine(int rounds)
{
    static uint8_t saved[ENG_GLOBALS_SIZE], after[2][ENG_GLOBALS_SIZE];
    void(WINAPI *const sleep_before)(DWORD) = g_sleep;
    long checks = 0, before = g_bad;
    int r, side, part;

    eng_globals(saved, 1);
    for (r = 0; r < rounds / 2 + 60; ++r) {
        const uint32_t seed = rnd() | 1;
        int32_t result[2] = {0, 0};
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        part = r % 4;
        for (side = 0; side < 2; ++side) {
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            eng_globals(saved, 0);
            hooks(1);
            if (part == 0) { /* the tick */
                uint32_t first = trnd() % 34, limit = trnd() % 35, ms = trnd();
                eng_channels();
                if (one_in(4)) *(int32_t *)ORIG(0x234523BC) = (int32_t)(trnd() % 101);
                eng_channel_hooks(1);
                if (one_in(3)) first = 0, limit = 33;
                if (side) oo_engine_tick(first, limit, &ms);
                else ((void(__cdecl *)(uint32_t, uint32_t, uint32_t *))ORIG(0x23406280))(first, limit, &ms);
                eng_channel_hooks(0);
                result[side] = (int32_t)ms;
            } else if (part == 1) { /* the start */
                static void *saved_iat[2];
                static uint8_t saved_fn[4][5];
                memset(&g_eng, 0, sizeof g_eng);
                *(uint8_t *)ORIG(0x2346E525) = (uint8_t)one_in(8);              /* already running */
                *(HANDLE *)ORIG(0x2346E510) = one_in(8) ? (HANDLE)(uintptr_t)0x7E7E0009u : NULL; /* a thread left */
                *(volatile LONG *)ORIG(0x2346E500) = 0;
                *(int32_t *)ORIG(0x2347FAC0) = 0;
                *(uint32_t *)ORIG(0x2346E528) = one_in(6);                     /* channels open: the stop does nothing */
                *(int32_t *)ORIG(0x234802E8) = one_in(6) ? 0 : 3;
                g_eng.thread_fails = one_in(8);
                g_eng.ready_at = one_in(6) ? 999 : 1 + (int)(trnd() % (one_in(3) ? 520 : 4));
                g_eng.status_at = one_in(6) ? 2000 : g_eng.ready_at + (int)(trnd() % (one_in(3) ? 520 : 3));
                g_eng.status = one_in(4) ? 1 : 3;
                g_eng.build_result = (uint8_t)!one_in(5);
                iat_hook("KERNEL32.dll", "CreateThread", (void *)fake_eng_CreateThread, &saved_iat[0], 1);
                iat_hook("KERNEL32.dll", "Sleep", (void *)fake_eng_Sleep, &saved_iat[1], 1);
                g_sleep = fake_eng_Sleep;
                jump_hook(0x23427610, (void *)eng_build, saved_fn[0], 1);
                jump_hook(0x23417880, (void *)eng_window_build, saved_fn[1], 1);
                self_hook((void *)oo_voice_list_build, (void *)eng_build, saved_fn[2], 1);
                self_hook((void *)oo_window_build, (void *)eng_window_build, saved_fn[3], 1);
                result[side] = side ? oo_engine_start() : ((int32_t(__cdecl *)(void))ORIG(0x23406940))();
                self_hook((void *)oo_window_build, (void *)eng_window_build, saved_fn[3], 0);
                self_hook((void *)oo_voice_list_build, (void *)eng_build, saved_fn[2], 0);
                jump_hook(0x23417880, (void *)eng_window_build, saved_fn[1], 0);
                jump_hook(0x23427610, (void *)eng_build, saved_fn[0], 0);
                g_sleep = sleep_before;
                iat_hook("KERNEL32.dll", "Sleep", (void *)fake_eng_Sleep, &saved_iat[1], 0);
                iat_hook("KERNEL32.dll", "CreateThread", (void *)fake_eng_CreateThread, &saved_iat[0], 0);
            } else if (part == 3) { /* the channel reset, as the thread does it after TTSMute */
                oo_channel *const ch = (oo_channel *)tnew(sizeof(oo_channel));
                ch->text = (oo_text_queue *)tnew(16);
                ch->text2 = (oo_text_queue *)tnew(16);
                ch->input = (oo_text_input *)tnew(16);
                ch->units = (oo_unit_queue *)tnew(16);
                ch->synth = (oo_synth *)tnew(sizeof(oo_synth));
                ch->fsynth = (struct oo_fsynth *)tnew(16);
                ch->sfx18 = (oo_sfx_source *)tnew(16);
                ch->sfx_interp = (oo_interpolator *)tnew(16);
                ch->sfx_decim = (oo_decimator *)tnew(16);
                ch->charset = one_in(3) ? NULL : (uint16_t *)tnew(8);
                /* muted at the end of an utterance (2) or in the middle of one */
                ch->synth->state61B2C = one_in(2) ? 2 : (int32_t)(trnd() % 3 == 2 ? trnd() : trnd() % 2);
                eng_reset_hooks(1);
                if (side) oo_channel_reset(ch);
                else ((void(__fastcall *)(oo_channel *, void *))ORIG(0x234016F0))(ch, NULL);
                eng_reset_hooks(0);
                /* OpenOrpheus's fix: the C ends the synthesiser's utterance,
                 * which the original leaves as it was (docs/functions.md) */
                if (!side) ch->synth->state61B2C = 2;
            } else { /* the thread */
                int k;
                memset(&g_eng, 0, sizeof g_eng);
                eng_channels();
                g_eng.status = one_in(5) ? 4 : one_in(6) ? 0 : 3;
                g_eng.event_fails = one_in(8) ? 1 + (int)(trnd() % 2) : 0;
                g_eng.nwaits = (int)(trnd() % 12);
                for (k = 0; k < g_eng.nwaits; ++k) {
                    static const uint32_t woke[6] = {0, 1, 2, 258, 258, 258};
                    g_eng.waits[k] = one_in(20) ? WAIT_FAILED : woke[trnd() % 6];
                }
                g_eng.nqueue = (int)(trnd() % 10);
                for (k = 0; k < g_eng.nqueue; ++k) {
                    static const uint32_t msgs[6] = {0x8014, 0x801E, 0x8028, 0x8028, 0x0113, 0x800A};
                    g_eng.queue[k][0] = one_in(8) ? msgs[5] : msgs[trnd() % 5];
                    g_eng.queue[k][1] = one_in(3) ? 0 : trnd() % 33;
                }
                *(DWORD *)ORIG(0x2346E520) = 0x777;                      /* the thread's id, for its own posts */
                *(uint32_t *)ORIG(0x2346E52C) = trnd() % 34;             /* one past the highest channel open */
                *(uint8_t *)ORIG(0x2347D6F3) = (uint8_t)one_in(2);       /* the settings loaded, from before */
                *(uint8_t *)ORIG(0x2347D6F1) = (uint8_t)one_in(4);
                *(HWND *)ORIG(0x2346E508) = NULL;
                *(HWND *)ORIG(0x2346E50C) = one_in(6) ? (HWND)(uintptr_t)0x5199u : NULL;
                g_is_host_result = (uint8_t)one_in(3);
                g_window_result = one_in(2) ? (HWND)(uintptr_t)0x5300u : NULL;
                g_debugger_result = (uint8_t)one_in(8);
                startup_hooks(1, 1);
                eng_channel_hooks(1);
                eng_thread_hooks(1);
                if (side) {
                    result[side] = (int32_t)oo_engine_thread();
                    record(EV_ENG_RESULT, (void *)(uintptr_t)result[side]);
                } else if (!setjmp(g_eng.exit_jump)) {
                    result[side] = (int32_t)((DWORD(WINAPI *)(LPVOID))ORIG(0x234064F0))(NULL);
                    record(EV_ENG_RESULT, (void *)(uintptr_t)result[side]);
                } else {
                    result[side] = 1001; /* by ExitThread */
                }
                eng_thread_hooks(0);
                eng_channel_hooks(0);
                startup_hooks(0, 1);
            }
            hooks(0);
            sort_nodes(side);
            eng_globals(after[side], 1);
        }
        checks++;
        eng_compare(part == 0   ? "engine tick"
                    : part == 1 ? "engine start"
                    : part == 3 ? "channel reset"
                                : "engine thread",
                    r, seed, result, after);
        for (side = 0; side < 2; ++side) { /* the round's nodes, now compared */
            int k;
            for (k = 0; k < g_ntn[side]; ++k) free(g_tn[side][k].p);
            g_ntn[side] = 0;
        }
    }
    eng_globals(saved, 0);
    printf("the engine thread, its start, its tick and the channel reset: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- synthesis from analysis: block modes 5 and 6, and 7 (0x23410870, 0x23410AE0) ----
 * What the blocks call is faked on both sides and recorded (the next unit,
 * the formant synthesiser, the filter, the gain); the histories are the real
 * ones, with their allocations recorded. */
enum { EV_ANA_STEP = 200, EV_ANA_SYNTH, EV_ANA_FILTER, EV_ANA_GAIN };

static void ana_step(oo_synth *s, int which)
{
    record(EV_ANA_STEP + 0, (void *)(intptr_t)which);
    record(EV_ANA_STEP + 0, s);
    if (which == 1 && one_in(2)) s->unit_params[trnd() % 15] = (int16_t)trnd(); /* the blend changes them */
}
static int32_t ana_choose(oo_synth *s) { ana_step(s, 0); return 0; }
static int32_t ana_params(oo_synth *s) { ana_step(s, 1); return 0; }
static int32_t ana_level(oo_synth *s) { ana_step(s, 2); return 0; }
static int32_t __fastcall o_ana_choose(oo_synth *s, void *edx) { (void)edx; return ana_choose(s); }
static int32_t __fastcall o_ana_params(oo_synth *s, void *edx) { (void)edx; return ana_params(s); }
static int32_t __fastcall o_ana_level(oo_synth *s, void *edx) { (void)edx; return ana_level(s); }
static int32_t ana_synth(oo_synth *s, void *unit_synth, int16_t *params, uint32_t flags, int16_t *block, int32_t *count)
{
    int32_t k, n;
    uint32_t h = 2166136261u;
    for (k = 0; k < 15; ++k) h = (h ^ (uint16_t)params[k]) * 16777619u;
    record(EV_ANA_SYNTH, s);
    record(EV_ANA_SYNTH, unit_synth);
    record(EV_ANA_SYNTH, (void *)(uintptr_t)h);
    record(EV_ANA_SYNTH, (void *)(uintptr_t)flags);
    record(EV_ANA_SYNTH, block);
    record(EV_ANA_SYNTH, (void *)(intptr_t)*count);
    n = *count < 0 ? 0 : *count > OO_OUT_CAPACITY ? OO_OUT_CAPACITY : *count;
    if (one_in(4)) n = (int32_t)(trnd() % (uint32_t)(n + 1));
    for (k = 0; k < n; ++k) block[k] = one_in(3) ? (int16_t)trnd() : (int16_t)(trnd() % 2001 - 1000);
    *count = n;
    return n;
}
static int32_t __fastcall o_ana_synth(oo_synth *s, void *edx, void *unit_synth, int16_t *params, uint32_t flags,
                                     int16_t *block, int32_t *count)
{
    (void)edx;
    return ana_synth(s, unit_synth, params, flags, block, count);
}
static void ana_filter(oo_biquad *f, const int16_t *in, int16_t *out, int n)
{
    int k;
    record(EV_ANA_FILTER, f);
    record(EV_ANA_FILTER, in);
    record(EV_ANA_FILTER, out);
    record(EV_ANA_FILTER, (void *)(intptr_t)n);
    record(EV_ANA_FILTER, (void *)(uintptr_t)(f->w1 == 0.0 && f->w2 == 0.0)); /* cleared first */
    for (k = 0; k < n && k < OO_OUT_CAPACITY; ++k) out[k] = (int16_t)(in[k] ^ 0x55);
}
static void __fastcall o_ana_filter(oo_biquad *f, void *edx, const int16_t *in, int16_t *out, int n)
{
    (void)edx;
    ana_filter(f, in, out, n);
}
static int32_t ana_gain(const oo_synth *s, int32_t pos, const int16_t *block, int32_t level, int32_t n)
{
    static const int32_t gains[6] = {0, 100, 37, 150, 1000, 400000};
    record(EV_ANA_GAIN, s);
    record(EV_ANA_GAIN, (void *)(intptr_t)pos);
    record(EV_ANA_GAIN, block);
    record(EV_ANA_GAIN, (void *)(intptr_t)level);
    record(EV_ANA_GAIN, (void *)(intptr_t)n);
    return one_in(8) ? (int32_t)trnd() : gains[trnd() % 6];
}
static int32_t __fastcall o_ana_gain(const oo_synth *s, void *edx, int32_t pos, const int16_t *block, int32_t level,
                                    int32_t n)
{
    (void)edx;
    return ana_gain(s, pos, block, level, n);
}
static void ana_hooks(int on)
{
    static uint8_t saved[12][5];
    jump_hook(0x2340C370, (void *)o_ana_choose, saved[0], on);
    jump_hook(0x2340E290, (void *)o_ana_params, saved[1], on);
    jump_hook(0x2340E490, (void *)o_ana_level, saved[2], on);
    jump_hook(0x2340E080, (void *)o_ana_synth, saved[3], on);
    jump_hook(0x23401500, (void *)o_ana_filter, saved[4], on);
    jump_hook(0x2340E690, (void *)o_ana_gain, saved[5], on);
    self_hook((void *)oo_units_choose, (void *)ana_choose, saved[6], on);
    self_hook((void *)oo_units_params, (void *)ana_params, saved[7], on);
    self_hook((void *)oo_units_level, (void *)ana_level, saved[8], on);
    self_hook((void *)oo_formant_synth, (void *)ana_synth, saved[9], on);
    self_hook((void *)oo_biquad_run, (void *)ana_filter, saved[10], on);
    self_hook((void *)oo_units_gain, (void *)ana_gain, saved[11], on);
}
/* a history of 3 items of `size` bytes, maybe without data or empty, read and written anywhere in it */
static oo_history *ana_history(uint32_t size)
{
    oo_history *h = (oo_history *)tnew(sizeof(oo_history));
    h->count = one_in(10) ? 0 : 3;
    h->data = one_in(10) ? NULL : tnew(3 * size);
    h->p8 = h->data ? (uint8_t *)h->data + size * (trnd() % 3) : NULL;
    h->pC = h->data ? (uint8_t *)h->data + size * (trnd() % 3) : NULL;
    return h;
}

static void test_analysis(int rounds)
{
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;
    for (r = 0; r < rounds / 2 + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        const int step = r % 4 != 3; /* 0x23410870, or the hand-over 0x23410AE0 */
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_synth *s;
            int16_t *block;
            int32_t *count, rate, blocks, b;
            void *unit_synth;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            s = (oo_synth *)tnew(sizeof(oo_synth));
            s->voice = (oo_voice_header *)tnew(sizeof(oo_voice_header));
            s->voice->flags = trnd() & (one_in(2) ? 0x3FFu : 0xFFFFFFFFu);
            s->hist[0] = ana_history(4);
            s->hist[1] = ana_history(4);
            s->hist[2] = ana_history(30);
            for (i = 0; i < 15; ++i) s->unit_params[i] = (int16_t)(trnd() % 400);
            if (one_in(3)) s->unit_params[OO_UP_PITCH] = (int16_t)(one_in(3) ? 0 : one_in(2) ? -(int)(trnd() % 300) : trnd());
            block = (int16_t *)tnew(OO_OUT_CAPACITY * 2);
            count = (int32_t *)tnew(4);
            unit_synth = tnew(16);
            rate = one_in(6) ? -(int32_t)(trnd() % 30000) : one_in(2) ? 22050 : (int32_t)(trnd() % 50000);
            blocks = 1 + (int)(trnd() % 5); /* several in a row: the histories fill and wrap */
            hooks(1);
            alloc_hooks(1);
            ana_hooks(1);
            for (b = 0; b < blocks; ++b) {
                s->pos = (int32_t)trnd();
                s->level = (int32_t)trnd();
                if (side)
                    (step ? oo_analysis_block : oo_analysis_handover)(s, unit_synth, block, count, rate);
                else
                    ((void(__fastcall *)(oo_synth *, void *, void *, int16_t *, int32_t *, int32_t))ORIG(
                        step ? 0x23410870 : 0x23410AE0))(s, NULL, unit_synth, block, count, rate);
            }
            ana_hooks(0);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "analysis %s, round %d, seed %08x", step ? "block" : "hand-over", r,
                    seed);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        if (g_ntn[0] != g_ntn[1]) {
            fail("number of blocks", ctx);
        } else {
            for (i = 0; i < g_ntn[0]; ++i)
                if (g_tn[0][i].size != g_tn[1][i].size || !same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "analysis, round %d, seed %08x, node %d of %u at +0x%X", r,
                                seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
        }
        for (side = 0; side < 2; ++side) { /* the round's nodes, now compared */
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
            g_ntn[side] = 0;
        }
    }
    printf("synthesis from analysis (modes 5 to 7): %ld compared, %ld mismatches\n", checks, g_bad - before);
}


/* ---- the unit decoder's set-up (0x23409260), with the parametric encodings
 * 3 and 4 no voice file has: from an empty decoder, one to three set-ups in a
 * row, each freeing what the one before made; every allocation recorded, at
 * each of the FPU's precisions (the spread values are summed in the FPU) ---- */
static void test_decsetup(int rounds)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    long checks = 0, before = g_bad;
    char ctx[200];
    int r, side, i;
    for (r = 0; r < rounds / 2 + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3);
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_decoder *d;
            int k, times;
            int32_t a4;
            g_side = side;
            g_tseed = seed;
            g_ntn[side] = 0;
            g_nev[side] = 0;
            d = (oo_decoder *)tnew(sizeof(oo_decoder));
            memset(d, 0, sizeof *d); /* as the decoder's constructor leaves it */
            times = 1 + (int)(trnd() % 3);
            /* one size for every set-up of the round: a later one keeps the store's buffer from the first
             * and clears as much of it as its own size says, past its end when that is larger (the original
             * does the same; the engine never sets the decoder up for these encodings at all) */
            a4 = one_in(8) ? 0 : (int32_t)(trnd() % 40) + 1;
            hooks(1);
            alloc_hooks(1);
            _control87(pcs[p], _MCW_PC);
            x87_set_pc(model_pcs[p]);
            for (k = 0; k < times; ++k) {
                const int32_t encoding = one_in(4) ? 1 + (int32_t)(trnd() % 6) : 3 + (int32_t)(trnd() % 2);
                const int32_t a3 = (int32_t)trnd(), a5 = (int32_t)(trnd() % 300), rate = (int32_t)trnd();
                if (side) oo_decoder_setup(d, encoding, a3, a4, a5, rate);
                else
                    ((void(__fastcall *)(oo_decoder *, void *, int32_t, int32_t, int32_t, int32_t, int32_t))ORIG(
                        0x23409260))(d, NULL, encoding, a3, a4, a5, rate);
                /* decoding in between leaves the store's buffers full: the next set-up clears them */
                if (k + 1 == times) break;
                for (i = 0; i < (int)sizeof d->store.unk000; ++i) d->store.unk000[i] = (uint8_t)trnd();
                if (d->store.aux && d->store.aux->a)
                    for (i = 0; i <= d->store.aux->n; ++i) ((double *)d->store.aux->a)[i] = (double)(int32_t)trnd();
                if (d->store.mem218)
                    for (i = 0; i <= d->store.w214; ++i) ((double *)d->store.mem218)[i] = (double)(int32_t)trnd();
            }
            _control87(_PC_53, _MCW_PC);
            x87_set_pc(X87_PC53);
            alloc_hooks(0);
            hooks(0);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "decoder set-up, round %d, seed %08x, precision %d", r, seed,
                    (int)model_pcs[p]);
        if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
            fail("number of calls", ctx);
        } else {
            for (i = 0; i < g_nev[0]; ++i)
                if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                    fail("calls", ctx);
                    break;
                }
        }
        if (g_ntn[0] != g_ntn[1]) {
            fail("number of blocks", ctx);
        } else {
            for (i = 0; i < g_ntn[0]; ++i)
                if (g_tn[0][i].size != g_tn[1][i].size || !same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "decoder set-up, round %d, seed %08x, node %d of %u at +0x%X",
                                r, seed, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                    fail("what was left", ctx);
                    break;
                }
        }
        for (side = 0; side < 2; ++side) {
            for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
            g_ntn[side] = 0;
        }
    }
    printf("the unit decoder's set-up: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the parametric decoder (encodings 3 and 4, which no voice file has):
 * its parts called directly, then the whole decode on a decoder each side
 * sets up itself; random inputs from the same seed on both sides, every
 * allocation recorded, at each of the FPU's precisions ---- */

static double lpc_rnd(double lo, double hi) { return lo + (hi - lo) * ((double)trnd() / 4294967296.0); }

static double *lpc_doubles(int n, double lo, double hi)
{
    double *d = (double *)tnew((size_t)(n > 0 ? n : 0) * 8 + 8);
    int i;
    for (i = 0; i < n; ++i) d[i] = lpc_rnd(lo, hi);
    return d;
}

/* frequencies as the decoder has them, or anything */
static double *lpc_freqs(int n)
{
    double *x = lpc_doubles(n, -0.1, 0.7);
    int i, kind = (int)(trnd() % 4);
    if (kind == 0) { /* rising, as spaced */
        double v = lpc_rnd(0.0, 0.05);
        for (i = 0; i < n; ++i) x[i] = v += lpc_rnd(0.0, 0.06);
    } else if (kind == 1) { /* the decoder's spread values */
        for (i = 0; i < n; ++i) x[i] = (0.5 + i) * 0.499 / n;
    } else if (kind == 2 && n >= 3) {
        /* the top two scaled down, and the third within a rounding of the limit the second leaves
         * (the spacing keeps that limit unrounded: this tells it from a double at 64 bits) */
        const x87_pc was = x87_get_pc();
        x87_t r, v;
        const int nudge = (int)(trnd() % 3) - 1;
        for (i = 0; i < n - 3; ++i) x[i] = 0.3 * (i + 1) / (n - 3);
        x[n - 1] = lpc_rnd(0.55, 0.7);
        x[n - 2] = lpc_rnd(0.5, x[n - 1] - 0.002);
        x87_set_pc(X87_PC64);
        r = x87_div(x87_from_f64(0.499), x87_from_f64(x[n - 1]));
        v = x87_mul(r, x87_from_f64(x[n - 2]));
        x[n - 3] = x87_to_f64(x87_sub(v, x87_from_f64(0.001)));
        if (nudge) x[n - 3] = nextafter(x[n - 3], nudge > 0 ? 1.0 : 0.0);
        x87_set_pc(was);
        return x;
    }
    if (n && one_in(16)) x[(int)(trnd() % (uint32_t)n)] = one_in(2) ? 0.0 : x[0];
    return x;
}

static void lpc_set_pc(int p)
{
    static const unsigned int pcs[] = {_PC_24, _PC_53, _PC_64};
    static const x87_pc model_pcs[] = {X87_PC24, X87_PC53, X87_PC64};
    _control87(pcs[p], _MCW_PC);
    x87_set_pc(model_pcs[p]);
}

/* The round's calls and what both sides left, then the nodes freed. */
static void lpc_compare(const char *what, int r, uint32_t seed, int p)
{
    char ctx[200];
    int i, side;
    _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, precision %d", what, r, seed, p);
    if (g_nev[0] != g_nev[1] || g_nev[0] > MAX_EVENTS) {
        fail("number of calls", ctx);
    } else {
        for (i = 0; i < g_nev[0]; ++i)
            if (g_ev[0][i].kind != g_ev[1][i].kind || !same_value(g_ev[0][i].value, g_ev[1][i].value)) {
                if (getenv("OC_DUMP"))
                    fprintf(stderr, "call %d of %d: kind %d value %08x, the C's kind %d value %08x\n", i, g_nev[0],
                            g_ev[0][i].kind, (unsigned)g_ev[0][i].value, g_ev[1][i].kind, (unsigned)g_ev[1][i].value);
                fail("calls", ctx);
                break;
            }
    }
    if (g_ntn[0] != g_ntn[1]) {
        fail("number of blocks", ctx);
    } else {
        for (i = 0; i < g_ntn[0]; ++i)
            if (g_tn[0][i].size != g_tn[1][i].size || !same_memory(g_tn[0][i].p, g_tn[1][i].p, g_tn[0][i].size)) {
                _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "%s, round %d, seed %08x, precision %d, node %d of %u at +0x%X",
                            what, r, seed, p, i, (unsigned)g_tn[0][i].size, (unsigned)g_diff_at);
                fail("what was left", ctx);
                break;
            }
    }
    for (side = 0; side < 2; ++side) {
        for (i = 0; i < g_ntn[side]; ++i) free(g_tn[side][i].p);
        g_ntn[side] = 0;
    }
}

static void lpc_begin(int side, uint32_t seed)
{
    g_side = side;
    g_tseed = seed;
    g_ntn[side] = 0;
    g_nev[side] = 0;
}
static void lpc_hooks(int on, int p)
{
    if (on) {
        hooks(1);
        alloc_hooks(1);
        lpc_set_pc(p);
    } else {
        lpc_set_pc(1);
        alloc_hooks(0);
        hooks(0);
    }
}

/* the FPU's precision as the call left it: the model's must be the same */
static void lpc_check_pc(const char *what)
{
    const unsigned int pc = _control87(0, 0) & _MCW_PC;
    if (x87_get_pc() != (pc == _PC_24 ? X87_PC24 : pc == _PC_53 ? X87_PC53 : X87_PC64))
        fail("precision control afterwards", what);
}

typedef void(__cdecl *lpc_dequant_fn)(const uint8_t *, double *, double *, int32_t, int32_t);
typedef void(__cdecl *lpc_x_n_fn)(double *, int32_t);
typedef void(__cdecl *lpc_x_y_n_fn)(const double *, double *, int32_t);
typedef void(__fastcall *lpc_set_coefs_fn)(oo_dec_aux *, void *, const double *, const double *);
typedef void(__fastcall *lpc_filter_fn)(oo_dec_aux *, void *, const double *, double *, int32_t);
typedef double(__fastcall *lpc_push_fn)(oo_dec_entry *, void *, const double *, int32_t);
typedef double(__fastcall *lpc_repeat_fn)(oo_dec_entry *, void *, int32_t);
typedef double(__fastcall *lpc_middle_fn)(oo_dec_entry *, void *);
typedef uint8_t(__cdecl *lpc_deemph_fn)(int16_t *, int32_t, double, double *);
typedef uint8_t(__fastcall *lpc_excite_fn)(oo_dec_store *, void *, int16_t *, double *, const uint8_t *,
                                           const uint8_t *, const uint8_t *, const uint8_t *, const uint8_t *,
                                           const uint8_t *, int32_t);
typedef void(__cdecl *lpc_synth_fn)(oo_dec_aux *, double *, int32_t, int32_t, double, const int16_t *, int16_t *,
                                    int32_t, int32_t, int32_t);

/* the decoder's parts, one of eleven a round */
static void test_lpc(int rounds)
{
    static const char *const names[] = {"dequantise", "spacing", "cosines", "polynomial", "frequencies to predictor",
                                        "coefficients", "filter", "ring push", "ring repeat", "ring middle",
                                        "de-emphasis"};
    long checks = 0, before = g_bad;
    int r, side;
    for (r = 0; r < rounds * 4 + 200; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3), k = r % 11;
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            int n;
            lpc_begin(side, seed);
            n = one_in(10) ? (int)(trnd() % 3) : (int)(trnd() % 41);
            switch (k) {
            case 0: { /* 0x2340CAE0 */
                const uint8_t *src = (const uint8_t *)tnew((size_t)n * 2 + 2);
                double *out = (double *)tnew((size_t)n * 8 + 8), *prev = lpc_doubles(n, -1.0, 1.0);
                const int32_t mode = one_in(8) ? (int32_t)(trnd() % 5) - 1 : (int32_t)(trnd() % 2);
                lpc_hooks(1, p);
                if (side) oo_lpc_dequant(src, out, prev, n, mode);
                else ((lpc_dequant_fn)ORIG(0x2340CAE0))(src, out, prev, n, mode);
                break;
            }
            case 1: { /* 0x2340CCA0 */
                double *x = lpc_freqs(n);
                lpc_hooks(1, p);
                if (side) oo_lpc_space(x, n);
                else ((lpc_x_n_fn)ORIG(0x2340CCA0))(x, n);
                break;
            }
            case 2: { /* 0x2340CE00 */
                double *x = one_in(4) ? lpc_doubles(n, -3000.0, 3000.0) : lpc_freqs(n);
                double *out = (double *)tnew((size_t)n * 8 + 8);
                lpc_hooks(1, p);
                if (side) oo_lpc_cos(x, out, n);
                else ((lpc_x_y_n_fn)ORIG(0x2340CE00))(x, out, n);
                break;
            }
            case 3: { /* 0x2340CE40, n / 2 + 1 coefficients and always two */
                const double *x = lpc_doubles(n + 2, -1.0, 1.0);
                double *a = (double *)tnew((size_t)n * 4 + 16);
                lpc_hooks(1, p);
                if (side) oo_lpc_poly(x, a, n);
                else ((lpc_x_y_n_fn)ORIG(0x2340CE40))(x, a, n);
                break;
            }
            case 4: { /* 0x2340CF50: the predictor's middle coefficient stays as it was for an odd n */
                double *lsf = lpc_freqs(n), *a = (double *)tnew((size_t)n * 8 + 8);
                lpc_hooks(1, p);
                if (side) oo_lpc_from_lsf(lsf, a, n);
                else ((lpc_x_y_n_fn)ORIG(0x2340CF50))(lsf, a, n);
                break;
            }
            case 5: { /* 0x2340C6C0 */
                oo_dec_aux *f = (oo_dec_aux *)tnew(sizeof(oo_dec_aux));
                const double *b, *c;
                f->n = one_in(10) ? -(int32_t)(trnd() % 3) : n;
                f->b = tnew((size_t)n * 8 + 8);
                f->c = tnew((size_t)n * 8 + 8);
                b = lpc_doubles(n + 1, -2.0, 2.0);
                c = lpc_doubles(n + 1, -2.0, 2.0);
                lpc_hooks(1, p);
                if (side) oo_lpc_set_coefs(f, b, c);
                else ((lpc_set_coefs_fn)ORIG(0x2340C6C0))(f, NULL, b, c);
                break;
            }
            case 6: { /* 0x2340C720, in place half the time */
                oo_dec_aux *f = (oo_dec_aux *)tnew(sizeof(oo_dec_aux));
                const int count = one_in(10) ? 0 : (int)(trnd() % 300);
                double *in, *out;
                f->n = n;
                f->x = one_in(4) ? 1.0 : lpc_rnd(-3.0, 3.0);
                f->a = lpc_doubles(n + 1, -3000.0, 3000.0);
                f->b = lpc_doubles(n + 1, -0.3, 0.3);
                f->c = one_in(2) ? lpc_doubles(n + 1, 0.0, 0.0) : lpc_doubles(n + 1, -1.0, 1.0);
                in = lpc_doubles(count, -32768.0, 32768.0);
                out = one_in(2) ? in : (double *)tnew((size_t)count * 8 + 8);
                lpc_hooks(1, p);
                if (side) oo_lpc_filter(f, in, out, count);
                else ((lpc_filter_fn)ORIG(0x2340C720))(f, NULL, in, out, count);
                break;
            }
            case 7:
            case 8:
            case 9: { /* 0x23421FA0, 0x234220D0, 0x23422260 */
                oo_dec_entry *e = (oo_dec_entry *)tnew(sizeof(oo_dec_entry));
                const int16_t count = (int16_t)(one_in(4) ? 1 + trnd() % 12 : 7), m = (int16_t)(trnd() % 20);
                const double *src = lpc_doubles(m, 0.0, 0.5);
                double *res = (double *)tnew(8);
                e->count = count;
                e->w0A = (int16_t)(trnd() % (uint32_t)count);
                e->a = lpc_doubles(count, one_in(3) ? 1.0 : -2.0, 2.0);
                e->b = lpc_doubles(count, 0.0, 0.5);
                lpc_hooks(1, p);
                if (side)
                    *res = k == 7 ? oo_lpc_entry_push(e, src, m) : k == 8 ? oo_lpc_entry_repeat(e, m)
                                                                         : oo_lpc_entry_middle(e);
                else
                    *res = k == 7   ? ((lpc_push_fn)ORIG(0x23421FA0))(e, NULL, src, m)
                           : k == 8 ? ((lpc_repeat_fn)ORIG(0x234220D0))(e, NULL, m)
                                    : ((lpc_middle_fn)ORIG(0x23422260))(e, NULL);
                break;
            }
            default: { /* 0x23422290 */
                const int count = one_in(10) ? -(int)(trnd() % 3) : (int)(trnd() % 300);
                int16_t *x = (int16_t *)tnew((size_t)(count > 0 ? count : 0) * 2 + 2);
                double *state = lpc_doubles(1, -40000.0, 40000.0);
                const double a = one_in(3) ? 0.96 : lpc_rnd(-1.2, 1.2);
                uint8_t *res = (uint8_t *)tnew(1);
                lpc_hooks(1, p);
                if (side) *res = oo_lpc_deemphasis(x, count, a, state);
                else *res = ((lpc_deemph_fn)ORIG(0x23422290))(x, count, a, state);
                break;
            }
            }
            lpc_check_pc(names[k]);
            lpc_hooks(0, p);
            sort_nodes(side);
        }
        checks++;
        lpc_compare(names[k], r, seed, p);
    }
    printf("the parametric decoder's parts: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* 0x23416C00: a frame's excitation, by each of the store's methods */
static void test_lpc_excite(int rounds)
{
    crt_rand_fn orig_rand = (crt_rand_fn)ORIG(0x2342BE77);
    crt_srand_fn orig_srand = (crt_srand_fn)ORIG(0x2342BE6A);
    long checks = 0, before = g_bad;
    int r, side, i;
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3);
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_dec_store *st;
            int16_t *buf;
            double *level;
            uint8_t *f, *res;
            int32_t *next, n;
            lpc_begin(side, seed);
            st = (oo_dec_store *)tnew(sizeof(oo_dec_store));
            st->f208 = one_in(8) ? (int32_t)(trnd() % 7) - 1 : (int32_t)(trnd() % 4);
            st->w20C = (int16_t)(one_in(10) ? -(int)(trnd() % 3) : (int)(trnd() % 40));
            st->d200 = one_in(4) ? 0.0 : lpc_rnd(0.0, 2.0);
            if (one_in(2))
                for (i = 0; i < 256; ++i) ((int16_t *)(void *)st->unk000)[i] = (int16_t)(trnd() % 6001) - 3000;
            buf = (int16_t *)tnew(0x200);
            level = lpc_doubles(1, -1.0, 1.0);
            f = (uint8_t *)tnew(200); /* scale, gain, noise, then pulses and their positions */
            if (one_in(3)) f[1] = (uint8_t)(one_in(2) ? 0 : 255);
            for (i = 0; i < 40; ++i)
                if (one_in(5)) f[124 + i] = 255;
            n = one_in(8) ? (int32_t)(trnd() % 3) : one_in(2) ? (int32_t)(trnd() % 600) : 160;
            res = (uint8_t *)tnew(1);
            next = (int32_t *)tnew(4);
            lpc_hooks(1, p);
            if (side) {
                oo_crt_srand(seed);
                *res = oo_lpc_excite(st, buf, level, f, f + 1, f + 4, f + 4, f + 124, f + 2, n);
                *next = oo_crt_rand();
            } else {
                orig_srand(seed);
                *res = ((lpc_excite_fn)ORIG(0x23416C00))(st, NULL, buf, level, f, f + 1, f + 4, f + 4, f + 124, f + 2,
                                                        n);
                *next = orig_rand();
            }
            lpc_check_pc("excitation");
            lpc_hooks(0, p);
            sort_nodes(side);
        }
        checks++;
        lpc_compare("excitation", r, seed, p);
    }
    printf("the parametric excitations: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* 0x2340D200: a frame's synthesis, from the frame or from a ramp and noise */
static void test_lpc_synth(int rounds)
{
    crt_rand_fn orig_rand = (crt_rand_fn)ORIG(0x2342BE77);
    crt_srand_fn orig_srand = (crt_srand_fn)ORIG(0x2342BE6A);
    long checks = 0, before = g_bad;
    int r, side, i;
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3);
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_dec_aux *f;
            double *lsf, gain;
            int16_t *frame, *out;
            int32_t order, mix, count, rate, reset, *next;
            lpc_begin(side, seed);
            order = one_in(8) ? (int32_t)(trnd() % 3) : (int32_t)(trnd() % 25);
            f = (oo_dec_aux *)tnew(sizeof(oo_dec_aux));
            f->n = order;
            f->a = lpc_doubles(order + 1, -2000.0, 2000.0);
            f->b = tnew((size_t)order * 8 + 8);
            f->c = tnew((size_t)order * 8 + 8);
            lsf = lpc_freqs(order);
            frame = one_in(3) ? NULL : (int16_t *)tnew(0x200);
            if (frame && one_in(2))
                for (i = 0; i < 256; ++i) frame[i] = (int16_t)(trnd() % 4001) - 2000;
            count = one_in(10) ? (int32_t)(trnd() % 3) : (int32_t)(trnd() % 600);
            out = (int16_t *)tnew((size_t)count * 2 + 2);
            mix = one_in(4) ? (int32_t)(trnd() % 201) - 50 : (int32_t)(trnd() % 101);
            gain = one_in(4) ? 1.0 : lpc_rnd(0.0, 2.0);
            reset = (int32_t)(trnd() % 2);
            rate = one_in(8) ? -(int32_t)(trnd() % 1000) : one_in(2) ? 22050 : (int32_t)(trnd() % 50000);
            next = (int32_t *)tnew(4);
            lpc_hooks(1, p);
            if (side) {
                oo_crt_srand(seed);
                oo_lpc_synth(f, lsf, order, mix, gain, frame, out, (uint8_t)reset, count, rate);
                *next = oo_crt_rand();
            } else {
                orig_srand(seed);
                ((lpc_synth_fn)ORIG(0x2340D200))(f, lsf, order, mix, gain, frame, out, reset, count, rate);
                *next = orig_rand();
            }
            lpc_check_pc("synthesis");
            lpc_hooks(0, p);
            sort_nodes(side);
        }
        checks++;
        lpc_compare("synthesis", r, seed, p);
    }
    printf("the parametric synthesis: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* 0x23408CE0's encodings 3 and 4: frames in a row through a decoder each
 * side sets up with its own set-up (0x23409260) */
static void test_lpc_decode(int rounds)
{
    crt_rand_fn orig_rand = (crt_rand_fn)ORIG(0x2342BE77);
    crt_srand_fn orig_srand = (crt_srand_fn)ORIG(0x2342BE6A);
    long checks = 0, frames = 0, before = g_bad;
    int r, side, i;
    for (r = 0; r < rounds / 2 + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3);
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_decoder *d;
            int32_t encoding, a3, a4, a5, rate, *next;
            int k, times;
            lpc_begin(side, seed);
            d = (oo_decoder *)tnew(sizeof(oo_decoder));
            memset(d, 0, sizeof *d); /* as the decoder's constructor leaves it */
            encoding = 3 + (int32_t)(trnd() % 2);
            a3 = one_in(8) ? (int32_t)(trnd() % 6) : (int32_t)(trnd() % 4);
            /* order 0 leaves the filter part without its arrays: the first frame writes through a null
             * pointer, in the original as in the C */
            a4 = one_in(8) ? 1 + (int32_t)(trnd() % 2) : 1 + (int32_t)(trnd() % 24);
            a5 = one_in(8) ? 0 : (int32_t)(trnd() % 30);
            rate = one_in(2) ? 22050 : 8000 + (int32_t)(trnd() % 40000);
            times = 1 + (int)(trnd() % 8);
            next = (int32_t *)tnew(4);
            lpc_hooks(1, p);
            if (side) {
                oo_crt_srand(seed);
                oo_decoder_setup(d, encoding, a3, a4, a5, rate);
            } else {
                orig_srand(seed);
                ((void(__fastcall *)(oo_decoder *, void *, int32_t, int32_t, int32_t, int32_t, int32_t))ORIG(
                    0x23409260))(d, NULL, encoding, a3, a4, a5, rate);
            }
            for (k = 0; k < times; ++k) {
                uint8_t *src = one_in(4) ? NULL : (uint8_t *)tnew(256);
                const int32_t n = one_in(8) ? (int32_t)(trnd() % 3) : (int32_t)(trnd() % 400);
                const int32_t n2 = one_in(8) ? (int32_t)(trnd() % 3) : one_in(2) ? n : (int32_t)(trnd() % 400);
                const int32_t level = one_in(4) ? (int32_t)trnd() : (int32_t)(trnd() % 101);
                const int32_t a8 = (int32_t)(trnd() & ~0xFFu) | (one_in(3) ? 0 : (int32_t)(1 + trnd() % 255));
                const int32_t a9 = (int32_t)(trnd() & ~0xFFu) | (one_in(3) ? 0 : (int32_t)(1 + trnd() % 255));
                const double a10 = one_in(4) ? 0.5 : lpc_rnd(0.0, 1.0);
                int16_t *dst = (int16_t *)tnew((size_t)n2 * 2 + 2);
                if (src && one_in(2))
                    for (i = 0; i < 2 * a4; i += 2) src[i + 1] = (uint8_t)(src[i + 1] % 64); /* smaller frequencies */
                if (side) oo_unit_decode(d, encoding, src, dst, n, n2, level, a8, a9, a10);
                else O_UNIT_DECODE(d, NULL, encoding, src, dst, n, n2, level, a8, a9, a10);
                if (!side) frames++;
            }
            *next = side ? oo_crt_rand() : orig_rand();
            lpc_check_pc("decode");
            lpc_hooks(0, p);
            sort_nodes(side);
        }
        checks++;
        lpc_compare("decode", r, seed, p);
    }
    printf("the parametric decode: %ld rounds and %ld frames compared, %ld mismatches\n", checks, frames,
           g_bad - before);
}

/* ---- block modes 2 to 4, the parametric units (0x2340FF40, 0x234104F0) ----
 * As for synthesis from analysis, what the blocks call is faked on both
 * sides and recorded (the next unit, the formant synthesiser, the filter,
 * the gain, and here the unit decoder, the units' data offsets and the
 * resampler); the histories are the real ones. At each precision: the
 * smoothing weight is worked out in the FPU. */
enum { EV_PAR_DECODE = 220, EV_PAR_OFFSET, EV_PAR_RESAMPLE };

static void par_decode(void *d, int32_t enc, const uint8_t *src, int16_t *dst, int32_t n, int32_t n2, int32_t level,
                       int32_t a8, int32_t a9, double a10)
{
    uint32_t bits[2];
    int32_t k, m;
    memcpy(bits, &a10, 8);
    record(EV_PAR_DECODE, d);
    record(EV_PAR_DECODE, (void *)(intptr_t)enc);
    record(EV_PAR_DECODE, src);
    record(EV_PAR_DECODE, dst);
    record(EV_PAR_DECODE, (void *)(intptr_t)n);
    record(EV_PAR_DECODE, (void *)(intptr_t)n2);
    record(EV_PAR_DECODE, (void *)(intptr_t)level);
    record(EV_PAR_DECODE, (void *)(intptr_t)a8);
    record(EV_PAR_DECODE, (void *)(intptr_t)a9);
    record(EV_PAR_DECODE, (void *)(uintptr_t)bits[0]);
    record(EV_PAR_DECODE, (void *)(uintptr_t)bits[1]);
    m = n2 < 0 ? 0 : n2 > 11168 ? 11168 : n2;
    for (k = 0; k < m; ++k) dst[k] = (int16_t)trnd();
}
static void __fastcall o_par_decode(void *d, void *edx, int32_t enc, const uint8_t *src, int16_t *dst, int32_t n,
                                    int32_t n2, int32_t level, int32_t a8, int32_t a9, double a10)
{
    (void)edx;
    par_decode(d, enc, src, dst, n, n2, level, a8, a9, a10);
}
static int32_t par_offset(const oo_synth *s, int32_t rel)
{
    record(EV_PAR_OFFSET, s);
    record(EV_PAR_OFFSET, (void *)(intptr_t)rel);
    return (int32_t)(trnd() % 200);
}
static int32_t __fastcall o_par_offset(const oo_synth *s, void *edx, int32_t rel)
{
    (void)edx;
    return par_offset(s, rel);
}
static int32_t par_resample(void *dec, void *itp, const int16_t *src, int16_t *dst, int32_t n, int32_t flush)
{
    int32_t k, m = (int32_t)(trnd() % (OO_OUT_CAPACITY + 1));
    record(EV_PAR_RESAMPLE, dec);
    record(EV_PAR_RESAMPLE, itp);
    record(EV_PAR_RESAMPLE, src);
    record(EV_PAR_RESAMPLE, dst);
    record(EV_PAR_RESAMPLE, (void *)(intptr_t)n);
    record(EV_PAR_RESAMPLE, (void *)(intptr_t)(flush & 0xFF));
    for (k = 0; k < m; ++k) dst[k] = (int16_t)(src[k % 11168] ^ (int16_t)trnd());
    return one_in(8) ? (int32_t)(trnd() % 3) - 1 : m;
}
static void par_hooks(int on)
{
    static uint8_t saved[6][5];
    jump_hook(0x23408CE0, (void *)o_par_decode, saved[0], on);
    jump_hook(0x2340E890, (void *)o_par_offset, saved[1], on);
    jump_hook(0x23416430, (void *)par_resample, saved[2], on); /* cdecl */
    self_hook((void *)oo_unit_decode, (void *)par_decode, saved[3], on);
    self_hook((void *)oo_units_data_offset, (void *)par_offset, saved[4], on);
    self_hook((void *)oo_resample, (void *)par_resample, saved[5], on);
}

/* none, below 0, or 20 and up: never so near 0 that a block not decoded, the
 * rate over the pitch long, is longer than the block's buffer */
static int16_t par_pitch(void)
{
    return (int16_t)(one_in(8) ? 0 : one_in(6) ? -(20 + (int)(trnd() % 300)) : 20 + (int)(trnd() % 620));
}

static void test_parametric(int rounds)
{
    long checks = 0, before = g_bad;
    int r, side, i;
    for (r = 0; r < rounds / 2 + 50; ++r) {
        const uint32_t seed = rnd() | 1;
        const int p = (int)(rnd() % 3), step = r % 4 != 3; /* 0x2340FF40, or the hand-over 0x234104F0 */
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_synth *s;
            oo_unit_record *units;
            int16_t *block;
            int32_t *count, rate, blocks, b;
            void *unit_synth;
            lpc_begin(side, seed);
            s = (oo_synth *)tnew(sizeof(oo_synth));
            s->voice = (oo_voice_header *)tnew(sizeof(oo_voice_header));
            s->voice->flags = trnd() & (one_in(4) ? 0xFFFFFFFFu : 0x3FFu);
            if (!one_in(4)) s->voice->flags |= 0x90u; /* units, and the parametric path */
            s->voice->sample_rate = (uint16_t)(one_in(4) ? trnd() : 8000 + trnd() % 20000);
            s->voice->encoding = (uint16_t)(one_in(4) ? trnd() % 7 : 3 + trnd() % 2);
            units = (oo_unit_record *)tnew(68 * sizeof(oo_unit_record));
            for (i = 0; i < 68; ++i) units[i].length = (uint16_t)(one_in(8) ? 0 : trnd() % 400);
            s->voice->units = units + 4; /* unit_index may be a little below 0 */
            s->voice->data = (const uint8_t *)tnew(256);
            s->cursor = (oo_position *)tnew(sizeof(oo_position));
            s->hist[0] = ana_history(4);
            s->hist[1] = ana_history(4);
            s->hist[2] = ana_history(30);
            /* pitches the engine could have (32 to 640 Hz), none or below 0: a block not decoded is
             * the rate over the pitch long */
            if (s->hist[2]->data)
                for (i = 0; i < 3; ++i) {
                    const int16_t v = par_pitch();
                    memcpy((uint8_t *)s->hist[2]->data + 30 * i + 2 * OO_UP_PITCH, &v, 2);
                }
            s->unit_decim = (oo_decimator *)traw();
            s->unit_interp = (oo_interpolator *)traw();
            for (i = 0; i < 15; ++i) s->unit_params[i] = (int16_t)(trnd() % 400);
            s->unit_params[OO_UP_PITCH] = par_pitch();
            if (one_in(3)) s->unit_params[OO_UP_JOIN] = (int16_t)trnd();
            block = (int16_t *)tnew(OO_OUT_CAPACITY * 2);
            count = (int32_t *)tnew(4);
            unit_synth = tnew(16);
            rate = one_in(6) ? -(int32_t)(trnd() % 30000) : one_in(2) ? 22050 : (int32_t)(trnd() % 50000);
            blocks = 1 + (int)(trnd() % 5); /* several in a row: the histories fill and wrap */
            lpc_hooks(1, p);
            ana_hooks(1);
            par_hooks(1);
            for (b = 0; b < blocks; ++b) {
                s->pos = (int32_t)trnd();
                s->level = (int32_t)trnd();
                s->cursor->unit = one_in(4) ? -1 : (int32_t)(trnd() % 40);
                s->cursor->unit_count = one_in(3) ? 0 : (int32_t)(1 + trnd() % 20);
                s->unit_index = one_in(8) ? -(int32_t)(trnd() % 4) : (int32_t)(trnd() % 20);
                s->prev_unit = one_in(4) ? s->unit_index : s->unit_index - (int32_t)(trnd() % 5);
                s->no_units = (uint8_t)one_in(5);
                s->method = one_in(6) ? (int32_t)(1 + trnd() % 2) : 0;
                if (side)
                    step ? oo_parametric_block(s, unit_synth, block, count, rate)
                         : oo_parametric_handover(s, block, count, rate);
                else if (step)
                    ((void(__fastcall *)(oo_synth *, void *, void *, int16_t *, int32_t *, int32_t))ORIG(
                        0x2340FF40))(s, NULL, unit_synth, block, count, rate);
                else
                    ((void(__fastcall *)(oo_synth *, void *, int16_t *, int32_t *, int32_t))ORIG(0x234104F0))(
                        s, NULL, block, count, rate);
            }
            lpc_check_pc(step ? "parametric block" : "parametric hand-over");
            par_hooks(0);
            ana_hooks(0);
            lpc_hooks(0, p);
            sort_nodes(side);
        }
        checks++;
        lpc_compare(step ? "parametric block" : "parametric hand-over", r, seed, p);
    }
    printf("the parametric units (modes 2 to 4): %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the internal audio device (0x23401390, 0x234014B0, 0x23401430,
 * 0x23401460, 0x23401400) and the wave-out mixer (0x234026B0, 0x23402780):
 * a fake audio library in A3s.dll's imports, its loading and its functions
 * recorded; random operations in a row on both sides, from nothing loaded
 * back to nothing loaded, with random settings (the output type falls back
 * from DirectSound) ---- */
enum { EV_DEV_LOAD = 240, EV_DEV_FREE, EV_DEV_PROC, EV_DEV_VERSION, EV_DEV_OPEN, EV_DEV_CLOSE, EV_DEV_OUT, EV_DEV_OP };

static uint32_t dev_whash(const wchar_t *w)
{
    uint32_t h = 2166136261u;
    while (w && *w) h = (h ^ (uint32_t)*w++) * 16777619u;
    return h;
}
static uint32_t dev_hash(const char *c)
{
    uint32_t h = 2166136261u;
    while (c && *c) h = (h ^ (uint8_t)*c++) * 16777619u;
    return h;
}
static HMODULE WINAPI fake_dev_LoadLibraryW(LPCWSTR path)
{
    record(EV_DEV_LOAD, (void *)(uintptr_t)dev_whash(path));
    if (one_in(4)) {
        SetLastError(1000 + trnd() % 100);
        return NULL;
    }
    return (HMODULE)(uintptr_t)(0x50000 + (trnd() % 64) * 0x1000);
}
static BOOL WINAPI fake_dev_FreeLibrary(HMODULE h)
{
    record(EV_DEV_FREE, h);
    if (!one_in(8)) return TRUE;
    SetLastError(2000 + trnd() % 100);
    return FALSE;
}
static DWORD WINAPI fake_AudioVersion(void)
{
    record(EV_DEV_VERSION, NULL);
    return one_in(5) ? trnd() : 0x20000u | (trnd() & 0xFFFFu);
}
static int32_t WINAPI fake_AudioOpen(HINSTANCE h, int32_t rate)
{
    record(EV_DEV_OPEN, h);
    record(EV_DEV_OPEN, (void *)(intptr_t)rate);
    return one_in(5) ? (int32_t)(1 + trnd() % 5) : 0;
}
static int32_t WINAPI fake_AudioClose(HINSTANCE h)
{
    record(EV_DEV_CLOSE, h);
    return (int32_t)(trnd() % 3);
}
static int32_t WINAPI fake_AudioOut(HINSTANCE h, const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    int32_t k;
    record(EV_DEV_OUT, h);
    record(EV_DEV_OUT, pcm);
    record(EV_DEV_OUT, (void *)(intptr_t)n);
    record(EV_DEV_OUT, (void *)(intptr_t)nmarks);
    for (k = 0; k < nmarks && k < 4; ++k) { /* what the marks say, not where they are */
        record(EV_DEV_OUT, (void *)(intptr_t)marks[k].type);
        record(EV_DEV_OUT, (void *)(intptr_t)marks[k].value);
        record(EV_DEV_OUT, (void *)(intptr_t)marks[k].pos);
        record(EV_DEV_OUT, (void *)(intptr_t)marks[k].unk0c);
    }
    return (int32_t)(trnd() % 2);
}
static void WINAPI fake_AudioQuery(int32_t *status) { (void)status; }
static FARPROC WINAPI fake_dev_GetProcAddress(HMODULE h, LPCSTR name)
{
    static const char *const names[5] = {"AudioVersion", "AudioOpen", "AudioClose", "AudioOut", "AudioQuery"};
    const FARPROC fns[5] = {(FARPROC)fake_AudioVersion, (FARPROC)fake_AudioOpen, (FARPROC)fake_AudioClose,
                            (FARPROC)fake_AudioOut, (FARPROC)fake_AudioQuery};
    int k;
    record(EV_DEV_PROC, h);
    record(EV_DEV_PROC, (void *)(uintptr_t)dev_hash(name));
    if (one_in(16)) {
        SetLastError(3000 + trnd() % 100);
        return NULL;
    }
    for (k = 0; k < 5; ++k)
        if (!strcmp(name, names[k])) return fns[k];
    return NULL;
}
static void dev_hooks(int on)
{
    static void *saved[3];
    iat_hook("KERNEL32.dll", "LoadLibraryW", (void *)fake_dev_LoadLibraryW, &saved[0], on);
    iat_hook("KERNEL32.dll", "FreeLibrary", (void *)fake_dev_FreeLibrary, &saved[1], on);
    iat_hook("KERNEL32.dll", "GetProcAddress", (void *)fake_dev_GetProcAddress, &saved[2], on);
}

/* A block into the output buffer (0x23406AA0), with its volume and marks: the
 * original's refusals too, whose first block of an utterance may never fit. */
static void test_emit(int rounds)
{
    long checks = 0, before = g_bad;
    int r, side;
    for (r = 0; r < rounds * 4 + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        for (side = 0; side < 2; ++side) {
            static const int32_t volumes[6] = {0, 25, 50, 100, 100, 100};
            oo_channel *ch;
            int16_t *in;
            int32_t n, *ret;
            lpc_begin(side, seed);
            ch = (oo_channel *)tnew(sizeof(oo_channel));
            ch->synth = (oo_synth *)tnew(sizeof(oo_synth));
            in = (int16_t *)tnew(OO_OUT_CAPACITY * 2);
            ret = (int32_t *)tnew(4);
            ch->synth->params = (int32_t *)tnew(20 * 4);
            ch->synth->params[8] = one_in(3) ? (int32_t)(trnd() % 300) - 100 : volumes[trnd() % 6];
            ch->volume_scale = one_in(4) ? (int32_t)(trnd() % 200) : 100;
            ch->capacity = one_in(2) ? 172 : 1379;
            ch->out_count = one_in(2) ? 0 : (int32_t)(trnd() % (uint32_t)(ch->capacity + 1));
            n = one_in(3) ? ch->capacity - ch->out_count + (int32_t)(trnd() % 5) - 2 : (int32_t)(trnd() % 1500);
            if (n < 0) n = 0;
            ch->pending_count = (int32_t)(trnd() % 3);
            ch->mark_count = one_in(4) ? OO_MAX_MARKS - (int32_t)(trnd() % 3) : (int32_t)(trnd() % OO_MAX_MARKS);
            if (one_in(2)) ch->pending_marks[0].type = 2; /* an index mark */
            *ret = (uint8_t)(side ? oo_channel_emit(ch, in, n)
                                  : ((int(__fastcall *)(oo_channel *, void *, const int16_t *, int32_t))ORIG(0x23406AA0))(
                                        ch, NULL, in, n));
            sort_nodes(side);
        }
        checks++;
        lpc_compare("channel_emit", r, seed, 0);
    }
    printf("a block into the output buffer: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

static void test_device(int rounds)
{
    oo_settings *const set = oo_global_settings();
    const oo_settings saved = *set;
    long checks = 0, ops = 0, before = g_bad;
    int r, side, k;
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        uint8_t after[2][0x1C + 520 + 4];
        char ctx[120];
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            int n;
            lpc_begin(side, seed);
            memset(ORIG(0x23453EC0), 0, 520); /* the path, and the error kept */
            *(DWORD *)ORIG(0x234540E0) = 0;
            set->output = one_in(4) ? (int32_t)(trnd() % 4) - 1 : (int32_t)(trnd() % 2);
            set->muting = (int32_t)(trnd() % 3);
            set->rate = one_in(4) ? (int32_t)trnd() : 22050;
            n = 1 + (int)(trnd() % 12);
            dev_hooks(1);
            for (k = 0; k < n; ++k) {
                const int op = (int)(trnd() % 7);
                const int32_t channel = one_in(3) ? -1 : (int32_t)(trnd() % 3);
                int32_t res = 0;
                uint8_t state = 0xA5;
                switch (op) {
                case 0: res = side ? oo_device_load() : ((int32_t(__cdecl *)(void))ORIG(0x23401390))(); break;
                case 1: side ? oo_device_unload() : ((void(__cdecl *)(void))ORIG(0x234014B0))(); break;
                case 2: res = side ? oo_device_open() : ((int32_t(__cdecl *)(void))ORIG(0x23401430))(); break;
                case 3: side ? oo_device_close() : ((void(__cdecl *)(void))ORIG(0x23401460))(); break;
                case 4: side ? oo_device_reset() : ((void(__cdecl *)(void))ORIG(0x23401400))(); break;
                case 5:
                    res = side ? oo_mixer_query(channel, &state)
                               : ((int32_t(__cdecl *)(int32_t, uint8_t *))ORIG(0x234026B0))(channel, &state);
                    break;
                default:
                    res = side ? oo_mixer_stop(channel) : ((int32_t(__cdecl *)(int32_t))ORIG(0x23402780))(channel);
                    break;
                }
                record(EV_DEV_OP, (void *)(intptr_t)op);
                record(EV_DEV_OP, (void *)(intptr_t)res);
                record(EV_DEV_OP, (void *)(uintptr_t)state);
                if (!side) ops++;
            }
            if (side) oo_device_unload(); /* back to nothing loaded */
            else ((void(__cdecl *)(void))ORIG(0x234014B0))();
            dev_hooks(0);
            memcpy(after[side], ORIG(0x234540C8), 0x1C); /* the functions, the module, the error */
            memcpy(after[side] + 0x1C, ORIG(0x23453EC0), 520);
            memcpy(after[side] + 0x1C + 520, &set->output, 4);
            *set = saved;
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "device, round %d, seed %08x", r, seed);
        if (memcmp(after[0], after[1], sizeof after[0])) fail("device globals", ctx);
        lpc_compare("device", r, seed, 1);
    }
    printf("the internal audio device and the mixer: %ld rounds, %ld operations, %ld mismatches\n", checks, ops,
           g_bad - before);
}

/* ---- the prompts (0x234078C0, 0x23407970, 0x23422840, 0x234227B0,
 * 0x23405B20, 0x23422A40): random locales, and prompts files of random
 * texts through fake profile functions in A3s.dll's imports, read into the
 * original's own tables and buffer on both sides (restored in between),
 * several loads in a row so that a load's defaults sit in the buffer it
 * reads into ---- */
enum { EV_PR_ATTR = 260, EV_PR_CREATE, EV_PR_WRITE_FILE, EV_PR_CLOSE, EV_PR_WRITE, EV_PR_READ, EV_PR_LOCALE, EV_PR_OP };
#define PR_TABLE_BYTES (320 * 8)
#define PR_BUFFER_CHARS 16000

static uint32_t pr_hash(const wchar_t *w)
{
    uint32_t h = 2166136261u;
    if (!w) return 1;
    while (*w) h = (h ^ (uint32_t)*w++) * 16777619u;
    return h;
}
static int g_pr_long; /* the fake file's texts are long: the budget runs out */
static DWORD WINAPI fake_pr_GetFileAttributesW(LPCWSTR path)
{
    record(EV_PR_ATTR, (void *)(uintptr_t)pr_hash(path));
    return one_in(3) ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_NORMAL;
}
static HANDLE WINAPI fake_pr_CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                         DWORD disposition, DWORD flags, HANDLE templ)
{
    record(EV_PR_CREATE, (void *)(uintptr_t)pr_hash(path));
    record(EV_PR_CREATE, (void *)(uintptr_t)(access ^ share * 3 ^ disposition * 5 ^ flags * 7 ^ (sa ? 1u << 30 : 0)));
    record(EV_PR_CREATE, templ);
    return one_in(6) ? INVALID_HANDLE_VALUE : (HANDLE)(uintptr_t)0x7100;
}
static BOOL WINAPI fake_pr_WriteFile(HANDLE h, LPCVOID data, DWORD n, LPDWORD written, LPOVERLAPPED ov)
{
    record(EV_PR_WRITE_FILE, h);
    record(EV_PR_WRITE_FILE, (void *)(uintptr_t)n);
    record(EV_PR_WRITE_FILE, (void *)(uintptr_t)(n >= 2 ? *(const uint16_t *)data : 0xFFFFFFFFu));
    record(EV_PR_WRITE_FILE, ov);
    if (written) *written = n;
    return h != INVALID_HANDLE_VALUE;
}
static BOOL WINAPI fake_pr_CloseHandle(HANDLE h)
{
    record(EV_PR_CLOSE, h);
    return TRUE;
}
static BOOL WINAPI fake_pr_WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR path)
{
    record(EV_PR_WRITE, (void *)(uintptr_t)pr_hash(section));
    record(EV_PR_WRITE, (void *)(uintptr_t)pr_hash(key));
    record(EV_PR_WRITE, (void *)(uintptr_t)pr_hash(value));
    record(EV_PR_WRITE, (void *)(uintptr_t)pr_hash(path));
    return TRUE;
}
static DWORD WINAPI fake_pr_GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD size,
                                                     LPCWSTR path)
{
    const uint16_t *const base = (const uint16_t *)ORIG(0x23466800);
    const int32_t room = PR_BUFFER_CHARS - 2 - (int32_t)((const uint16_t *)out - base); /* the test keeps inside */
    int32_t n, k;
    record(EV_PR_READ, (void *)(uintptr_t)pr_hash(section));
    record(EV_PR_READ, (void *)(uintptr_t)pr_hash(key));
    record(EV_PR_READ, (void *)(uintptr_t)pr_hash(def));
    record(EV_PR_READ, (void *)(uintptr_t)size);
    record(EV_PR_READ, (void *)(uintptr_t)pr_hash(path));
    if (one_in(4)) { /* not in the file: the default, copied as the system copies it, forward */
        for (n = 0; def && def[n] && n + 1 < (int32_t)size && n < room; ++n) out[n] = def[n];
        out[n] = 0;
        return (DWORD)n;
    }
    n = g_pr_long ? 300 + (int32_t)(trnd() % 700) : (int32_t)(trnd() % 40);
    if (n > (int32_t)size - 1) n = (int32_t)size - 1;
    if (n > room) n = room;
    if (n < 0) n = 0;
    for (k = 0; k < n; ++k) out[k] = (wchar_t)(0x20 + trnd() % 0x5F);
    out[n] = 0;
    return (DWORD)n;
}
/* a locale: anything, or one of a language with several (that language's first locale gives another
 * number), maybe with sorting bits above the locale */
static uint32_t pr_locale(void)
{
    static const uint16_t real[12] = {0x0809, 0x0409, 0x0C09, 0x0807, 0x0407, 0x0C0C, 0x040C, 0x0416,
                                      0x0816, 0x0404, 0x0804, 0x080A};
    if (one_in(3)) return trnd();
    if (one_in(3)) return 0x400u + trnd() % 0x5000u;
    return real[trnd() % 12] | (one_in(3) ? (1u + trnd() % 15u) << 16 : 0u);
}
static LCID WINAPI fake_pr_GetUserDefaultLCID(void)
{
    record(EV_PR_LOCALE, NULL);
    return (LCID)pr_locale();
}
static void pr_hooks(int on)
{
    static void *saved[7];
    static const char *const names[7] = {"GetFileAttributesW", "CreateFileW", "WriteFile", "CloseHandle",
                                         "WritePrivateProfileStringW", "GetPrivateProfileStringW", "GetUserDefaultLCID"};
    void *const fakes[7] = {(void *)fake_pr_GetFileAttributesW, (void *)fake_pr_CreateFileW, (void *)fake_pr_WriteFile,
                            (void *)fake_pr_CloseHandle, (void *)fake_pr_WritePrivateProfileStringW,
                            (void *)fake_pr_GetPrivateProfileStringW, (void *)fake_pr_GetUserDefaultLCID};
    int k;
    for (k = 0; k < 7; ++k) iat_hook("KERNEL32.dll", names[k], fakes[k], &saved[k], on);
}
/* a random wide string of up to max characters, in the round's nodes */
static wchar_t *pr_string(int max)
{
    const int n = (int)(trnd() % (uint32_t)(max + 1));
    wchar_t *w = (wchar_t *)tnew((size_t)(n + 1) * 2);
    int k;
    for (k = 0; k < n; ++k) w[k] = (wchar_t)(0x21 + trnd() % 0x5E);
    w[n] = 0;
    return w;
}

static void test_prompts(int rounds)
{
    static uint8_t table0[PR_TABLE_BYTES], folder0[524], buffer0[PR_BUFFER_CHARS * 2];
    /* the original's globals after the buffer: a round whose texts fill it has the last ones run on into
     * them, terminators written there too, so each side starts with them as they were */
    static uint8_t beyond0[4096];
    uint8_t *const table = (uint8_t *)ORIG(0x23450050), *const folder = (uint8_t *)ORIG(0x2347FACA);
    uint8_t *const buffer = (uint8_t *)ORIG(0x23466800);
    int32_t *const language = (int32_t *)ORIG(0x23480014);
    const int32_t language0 = *language;
    long checks = 0, before = g_bad;
    int r, side, k, i;
    memcpy(table0, table, sizeof table0);
    memcpy(folder0, folder, sizeof folder0);
    memcpy(buffer0, buffer, sizeof buffer0);
    memcpy(beyond0, buffer + sizeof buffer0, sizeof beyond0);
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        const int kind = r % 4; /* 0 locales, 1 a path, 2 and 3 loads */
        static uint8_t after[2][PR_TABLE_BYTES + PR_BUFFER_CHARS * 2 + 1100];
        char ctx[120];
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_prompt *const p = (oo_prompt *)table;
            uint16_t *const b = (uint16_t *)buffer;
            uint16_t path[262 + 8];
            lpc_begin(side, seed);
            /* the same starting state on both sides: the folder, the default language, the tables, the buffer
             * holding short strings */
            {
                const wchar_t *f = pr_string(40);
                for (i = 0; f[i]; ++i) ((uint16_t *)folder)[i] = f[i];
                ((uint16_t *)folder)[i] = 0;
            }
            *language = one_in(4) ? (int32_t)(trnd() % 100000) - 10 : 0;
            for (k = 0; k < 320; ++k) {
                p[k].key = one_in(8) ? NULL : (const uint16_t *)pr_string(one_in(8) ? 0 : 12);
                wchar_t *t = pr_string(30);
                if (!t[0]) t = (wchar_t *)L"x"; /* the original's texts all start with a marker: the file gets the rest */
                p[k].text = (const uint16_t *)t;
            }
            for (i = 0; i < PR_BUFFER_CHARS; ++i) b[i] = (uint16_t)(one_in(6) ? 0 : 0x41 + trnd() % 26);
            b[PR_BUFFER_CHARS - 1] = 0;
            memcpy(buffer + sizeof buffer0, beyond0, sizeof beyond0);
            g_pr_long = one_in(3);
            memset(path, 0xEE, sizeof path);
            pr_hooks(1);
            if (kind == 0) {
                for (k = 0; k < 40; ++k) {
                    const uint32_t lcid = pr_locale();
                    const int32_t code = one_in(3) ? (int32_t)(trnd() % 60) : (int32_t)trnd();
                    int32_t a, c;
                    if (side) {
                        a = oo_language_code(lcid);
                        c = oo_activation_language(code);
                    } else {
                        a = ((int32_t(__cdecl *)(uint32_t))ORIG(0x234078C0))(lcid);
                        c = ((int32_t(__cdecl *)(int32_t))ORIG(0x23422840))(code);
                    }
                    record(EV_PR_OP, (void *)(intptr_t)a);
                    record(EV_PR_OP, (void *)(intptr_t)c);
                }
                for (k = 0; k < 8; ++k)
                    record(EV_PR_OP, (void *)(intptr_t)(side ? oo_user_language_code()
                                                             : ((int32_t(__cdecl *)(void))ORIG(0x23407970))()));
            } else if (kind == 1) {
                const int32_t number = one_in(4) ? 0 : one_in(3) ? -(int32_t)(trnd() % 100000) : (int32_t)(trnd() % 100000);
                if (side) oo_prompts_path(path, number);
                else ((void *(__cdecl *)(uint16_t *, int32_t))ORIG(0x234227B0))(path, number);
            } else {
                const int loads = 1 + (int)(trnd() % 3);
                for (k = 0; k < loads; ++k) {
                    const int32_t number = one_in(4) ? 0 : (int32_t)(trnd() % 60);
                    int32_t res;
                    if (kind == 3 && one_in(2)) { /* the reader with any section, or none */
                        const wchar_t *section = one_in(6) ? NULL : pr_string(8);
                        const wchar_t *file = one_in(6) ? NULL : pr_string(20);
                        res = side ? oo_prompts_read((const uint16_t *)file, (const uint16_t *)section)
                                   : ((int32_t(__cdecl *)(const wchar_t *, const wchar_t *))ORIG(0x23405B20))(file, section);
                    } else {
                        res = side ? oo_prompts_load(number) : ((int32_t(__cdecl *)(int32_t))ORIG(0x23422A40))(number);
                    }
                    record(EV_PR_OP, (void *)(intptr_t)res);
                }
            }
            pr_hooks(0);
            memcpy(after[side], table, PR_TABLE_BYTES);
            memcpy(after[side] + PR_TABLE_BYTES, buffer, PR_BUFFER_CHARS * 2);
            memcpy(after[side] + PR_TABLE_BYTES + PR_BUFFER_CHARS * 2, path, sizeof path);
            memcpy(after[side] + PR_TABLE_BYTES + PR_BUFFER_CHARS * 2 + sizeof path, folder, 100);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "prompts kind %d, round %d, seed %08x", kind, r, seed);
        for (k = 0; k < 2 * 320; ++k) { /* the keys and texts: the same strings, or the same place in the buffer */
            const uintptr_t a = ((const uintptr_t *)after[0])[k], b = ((const uintptr_t *)after[1])[k];
            if (!same_value(a, b)) {
                fail("prompts' tables", ctx);
                break;
            }
        }
        if (memcmp(after[0] + PR_TABLE_BYTES, after[1] + PR_TABLE_BYTES, sizeof after[0] - PR_TABLE_BYTES))
            fail("prompts' buffer or path", ctx);
        lpc_compare("prompts", r, seed, 1);
    }
    memcpy(table, table0, sizeof table0);
    memcpy(folder, folder0, sizeof folder0);
    memcpy(buffer, buffer0, sizeof buffer0);
    memcpy(buffer + sizeof buffer0, beyond0, sizeof beyond0);
    *language = language0;
    printf("the prompts and the language numbers: %ld rounds, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the install description (0x23422570, 0x23422870, and the activated
 * outcome of the licence check 0x23422AC0) and the runtime's _wcsicmp
 * (0x2342D1B0): fake module paths, short paths, installer records and
 * locales in A3s.dll's imports and in place of the original's registry
 * reader; the licence's own calls (not modelled) answer as an activated
 * copy's, unrecorded, since the C makes none ---- */
enum { EV_IN_MODULE = 280, EV_IN_SHORT, EV_IN_EDITION, EV_IN_READ, EV_IN_RESET, EV_IN_OP };
static wchar_t g_in_module[262]; /* the module's file the fake gives */
static int g_in_record;          /* 0 no installer's record, 1 this folder, 2 the one above, 3 elsewhere */
static DWORD WINAPI fake_in_GetModuleFileNameW(HMODULE module, LPWSTR out, DWORD size)
{
    DWORD n = 0;
    record(EV_IN_MODULE, module);
    record(EV_IN_MODULE, (void *)(uintptr_t)size);
    while (g_in_module[n] && n + 1 < size) {
        out[n] = g_in_module[n];
        ++n;
    }
    out[n] = 0;
    return n;
}
static DWORD WINAPI fake_in_GetShortPathNameW(LPCWSTR in, LPWSTR out, DWORD size)
{
    DWORD n;
    record(EV_IN_SHORT, (void *)(uintptr_t)pr_hash(in));
    record(EV_IN_SHORT, (void *)(uintptr_t)size);
    for (n = 0; in[n] && n + 1 < size; ++n) /* short names: some letters change case */
        out[n] = (in[n] >= 'a' && in[n] <= 'z' && (n + (DWORD)g_tseed) % 5 == 0) ? (wchar_t)(in[n] - 0x20) : in[n];
    out[n] = 0;
    return n;
}
static char __cdecl fake_in_edition(HMODULE module)
{
    record(EV_IN_EDITION, module);
    return (char)one_in(2);
}
static uint8_t __fastcall fake_in_read(oo_product *p, void *edx, LPCWSTR key)
{
    wchar_t *w;
    int k;
    (void)edx;
    record(EV_IN_READ, (void *)(uintptr_t)pr_hash(key));
    if (!g_in_record) return 0;
    for (k = 0; k < (int)sizeof *p; ++k) ((uint8_t *)p)[k] = (uint8_t)trnd();
    p->name[127] = p->code[15] = p->version[9] = p->user[127] = p->company[127] = 0;
    /* a language number the original can name: more than 8 characters overrun orpNNNNN.ini's 16 in
     * 0x234227B0, and the runtime's stack check ends the process */
    p->language = one_in(4) ? 0 : (int32_t)(trnd() % 100000);
    /* the location: this engine's folder or the one above it, in another case, or another folder */
    w = (wchar_t *)p->location;
    for (k = 0; g_in_module[k]; ++k) w[k] = (one_in(3) && g_in_module[k] >= 'a' && g_in_module[k] <= 'z')
                                               ? (wchar_t)(g_in_module[k] - 0x20) : g_in_module[k];
    w[k] = 0;
    {
        wchar_t *cut = wcsrchr(w, L'\\');
        if (cut && g_in_record >= 2) *cut = 0; /* the record names the folder above the engine's */
        if (g_in_record == 3 && cut) cut[-1] = (wchar_t)(cut[-1] ^ 1);
    }
    return 1;
}
static int __cdecl fake_in_reset(void)
{
    record(EV_IN_RESET, NULL);
    return 0;
}
/* the licence, answering as an activated copy's (its states 2 and 6), unrecorded */
static ATOM WINAPI fake_in_GlobalFindAtomW(LPCWSTR name)
{
    (void)name;
    return 0;
}
static int g_in_state;
static int __cdecl fake_in_licence_lang(HMODULE m, int lang, int z)
{
    (void)m, (void)lang, (void)z;
    return 0;
}
static int __cdecl fake_in_licence_state(HMODULE m, int *state, int z)
{
    (void)m, (void)z;
    *state = g_in_state;
    return 0;
}
static char __cdecl fake_in_logon(void) { return 0; }
static void in_hooks(int on)
{
    static uint8_t saved[7][5];
    static void *saved_iat[3];
    iat_hook("KERNEL32.dll", "GetModuleFileNameW", (void *)fake_in_GetModuleFileNameW, &saved_iat[0], on);
    iat_hook("KERNEL32.dll", "GetShortPathNameW", (void *)fake_in_GetShortPathNameW, &saved_iat[1], on);
    iat_hook("KERNEL32.dll", "GlobalFindAtomW", (void *)fake_in_GlobalFindAtomW, &saved_iat[2], on);
    jump_hook(0x234249C0, (void *)fake_in_edition, saved[0], on);
    jump_hook(0x234011C0, (void *)fake_in_read, saved[1], on);
    jump_hook(0x234281E0, (void *)fake_in_reset, saved[2], on);
    jump_hook(0x23428640, (void *)fake_in_licence_lang, saved[3], on);
    jump_hook(0x23402E80, (void *)fake_in_licence_state, saved[4], on);
    jump_hook(0x23424AB0, (void *)fake_in_logon, saved[5], on);
}
/* a module's file: a drive, one to four folders, a name */
static void in_module_path(void)
{
    int n = 0, f, k;
    const int folders = 1 + (int)(trnd() % 4);
    g_in_module[n++] = (wchar_t)('C' + trnd() % 4);
    g_in_module[n++] = ':';
    for (f = 0; f <= folders; ++f) {
        const int len = 1 + (int)(trnd() % 10);
        g_in_module[n++] = '\\';
        for (k = 0; k < len; ++k)
            g_in_module[n++] = (wchar_t)(one_in(4) ? 'A' + trnd() % 26 : one_in(8) ? 0xE0 + trnd() % 20 : 'a' + trnd() % 26);
    }
    g_in_module[n] = 0;
}
/* Shown once: the original's product read faults when a path it cuts has no backslash left (an engine at a
 * drive's root); the C keeps the path. */
static void in_crash_check(void)
{
    oo_install_desc *d = (oo_install_desc *)calloc(1, sizeof *d);
    int faulted = 0;
    wcscpy(g_in_module, L"C:\\A3S.DLL");
    g_in_record = 0;
    g_side = 0;
    g_nev[0] = 0;
    in_hooks(1);
    pr_hooks(1);
    __try {
        ((void(__fastcall *)(oo_install_desc *, void *))ORIG(0x23422870))(d, NULL);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted = 1;
    }
    g_nev[0] = 0;
    oo_install_product(d);
    pr_hooks(0);
    in_hooks(0);
    g_nev[0] = 0;
    printf("the original's product read %s on an engine at a drive's root; the C does not\n",
           faulted ? "faults" : "does NOT fault");
    if (!faulted) fail("the original's fault at a drive's root", "install");
    free(d);
}

static void test_install(int rounds)
{
    static uint8_t table0[PR_TABLE_BYTES], buffer0[PR_BUFFER_CHARS * 2];
    uint8_t *const table = (uint8_t *)ORIG(0x23450050), *const buffer = (uint8_t *)ORIG(0x23466800);
    long checks = 0, before = g_bad;
    int r, side, k;
    memcpy(table0, table, sizeof table0);
    memcpy(buffer0, buffer, sizeof buffer0);
    in_crash_check();
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        const int kind = r % 4; /* 0 the record's set-up, 1 the product, 2 the activated outcome, 3 _wcsicmp */
        static uint8_t after[2][PR_TABLE_BYTES + PR_BUFFER_CHARS * 2];
        char ctx[120];
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            oo_install_desc *d;
            void *module;
            lpc_begin(side, seed);
            d = (oo_install_desc *)tnew(sizeof(oo_install_desc));
            if (one_in(4)) d->folder[0] = 0;
            module = one_in(3) ? traw() : (void *)ENG_HINSTANCE;
            d->module = module;
            in_module_path();
            g_in_record = (int)(trnd() % 4);
            g_in_state = one_in(2) ? 2 : 6;
            /* the prompts start the same on both sides */
            memcpy(table, table0, sizeof table0);
            memcpy(buffer, buffer0, sizeof buffer0);
            in_hooks(1);
            pr_hooks(1);
            if (kind == 0) {
                if (side) oo_install_desc_init(d, module);
                else ((void(__fastcall *)(oo_install_desc *, void *, void *))ORIG(0x23422570))(d, NULL, module);
            } else if (kind == 1) {
                if (side) oo_install_product(d);
                else ((void(__fastcall *)(oo_install_desc *, void *))ORIG(0x23422870))(d, NULL);
            } else if (kind == 2) {
                if (side) oo_install_desc_activated(d, module);
                else ((void(__fastcall *)(oo_install_desc *, void *, void *))ORIG(0x23422AC0))(d, NULL, module);
            } else {
                for (k = 0; k < 30; ++k) {
                    const wchar_t *a = pr_string(6), *b = one_in(3) ? a : pr_string(6);
                    wchar_t *c = (wchar_t *)tnew(16 * 2);
                    int i;
                    for (i = 0; a[i]; ++i) /* the same letters in another case, or others */
                        c[i] = one_in(3) && a[i] >= 'a' && a[i] <= 'z' ? (wchar_t)(a[i] - 0x20)
                               : one_in(3) && a[i] >= 'A' && a[i] <= 'Z' ? (wchar_t)(a[i] + 0x20)
                               : one_in(10) ? (wchar_t)(0xC0 + trnd() % 64) : a[i];
                    c[i] = 0;
                    if (one_in(2)) b = c;
                    record(EV_IN_OP, (void *)(intptr_t)(side ? oo_crt_wcsicmp((const uint16_t *)a, (const uint16_t *)b)
                                                             : ((int(__cdecl *)(const wchar_t *, const wchar_t *))ORIG(
                                                                   0x2342D1B0))(a, b)));
                }
            }
            pr_hooks(0);
            in_hooks(0);
            memcpy(after[side], table, PR_TABLE_BYTES);
            memcpy(after[side] + PR_TABLE_BYTES, buffer, PR_BUFFER_CHARS * 2);
            sort_nodes(side);
        }
        checks++;
        _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "install kind %d, round %d, seed %08x", kind, r, seed);
        for (k = 0; k < 2 * 320; ++k)
            if (!same_value(((const uintptr_t *)after[0])[k], ((const uintptr_t *)after[1])[k])) {
                fail("install: the prompts' tables", ctx);
                break;
            }
        if (memcmp(after[0] + PR_TABLE_BYTES, after[1] + PR_TABLE_BYTES, PR_BUFFER_CHARS * 2))
            fail("install: the prompts' buffer", ctx);
        lpc_compare("install", r, seed, 1);
    }
    memcpy(table, table0, sizeof table0);
    memcpy(buffer, buffer0, sizeof buffer0);
    printf("the install description and _wcsicmp: %ld rounds, %ld mismatches\n", checks, g_bad - before);
}

/* ---- whether the synthesiser has work in hand (0x2340E070): its utterance's state ---- */
static void test_has_work(int rounds)
{
    oo_synth *s = (oo_synth *)calloc(1, sizeof(oo_synth));
    long checks = 0, before = g_bad;
    int r;
    for (r = 0; r < rounds + 100; ++r) {
        int32_t a, b;
        s->state61B2C = r % 5 < 3 ? r % 5 : (int32_t)rnd();
        a = ((int32_t(__fastcall *)(oo_synth *, void *))ORIG(0x2340E070))(s, NULL);
        b = oo_synth_has_work(s);
        checks++;
        if (a != b) fail("whether the synthesiser has work", "has_work");
    }
    free(s);
    printf("whether the synthesiser has work: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the original's constant data, as src/engine/data.c carries it for a
 * standalone engine: against the original's memory ---- */
static int data_wsame(const uint16_t *a, const uint16_t *b)
{
    if (!a || !b) return a == b;
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
static void test_data(int rounds)
{
    const oo_source *const src = (const oo_source *)ORIG(0x23451A30);
    const oo_prompt *const prompts = (const oo_prompt *)ORIG(0x23450050);
    long checks = 0, before = g_bad;
    int k;
    (void)rounds;
    checks++;
    if (sizeof(oo_data_block) != 0x5C8 || offsetof(oo_data_block, no_segment) != 0x44 ||
        offsetof(oo_data_block, default_product) != 0x7C)
        fail("the search block's layout", "data");
    if (memcmp(&oo_data_search_block, ORIG(0x23451DF4), 0x5C8)) fail("the search block and the product's defaults", "data");
    if (memcmp(&oo_data_track_defaults, ORIG(0x23451338), sizeof(oo_track_rec))) fail("the tracks' defaults", "data");
    if (memcmp(oo_data_default_shape, ORIG(0x23451A3C), sizeof oo_data_default_shape)) fail("the default shape", "data");
    if (memcmp(oo_data_default_params, ORIG(0x23451AD0), sizeof oo_data_default_params)) fail("the default parameters", "data");
    if (oo_data_default_source.len != src->len || oo_data_default_source.w1 != src->w1 ||
        oo_data_default_source.w2 != src->w2 || oo_data_default_source.end != src->end ||
        memcmp(oo_data_default_source.pulse, src->pulse, (size_t)src->len * 2))
        fail("the default source", "data");
    if (oo_data_tick_volume != *(const int32_t *)ORIG(0x234523BC)) fail("the tick volume", "data");
    for (k = 0; k < 320; ++k) {
        checks++;
        if (!data_wsame(oo_data_prompts[k].key, prompts[k].key) || !data_wsame(oo_data_prompts[k].text, prompts[k].text)) {
            char ctx[64];
            _snprintf_s(ctx, sizeof ctx, _TRUNCATE, "data, prompt %d", k);
            fail("a prompt's key or text", ctx);
        }
    }
    printf("the original's constant data: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

/* ---- the engine's state as the runtime builds it (src/engine/state.c):
 * the original's, snapshotted as it was loaded, against the C's; and the
 * cache entries' and the tree's constructors, and an entry's destructor ---- */
static struct {
    oo_voice_list voice_list, installed_voices;
    oo_tree tree;
    oo_cached_file caches[3][OO_CACHED_FILES];
    oo_language_list language_list;
    oo_install_desc install_desc;
    oo_prompt prompts[320];
} g_state0;
static void state_snapshot(void)
{
    memcpy(&g_state0.voice_list, ORIG(0x2346E758), sizeof(oo_voice_list));
    memcpy(&g_state0.installed_voices, ORIG(0x2346E530), sizeof(oo_voice_list));
    memcpy(&g_state0.tree, ORIG(0x2347FA80), sizeof(oo_tree));
    memcpy(g_state0.caches[0], ORIG(0x23483EE8), sizeof g_state0.caches[0]);
    memcpy(g_state0.caches[1], ORIG(0x2348D078), sizeof g_state0.caches[1]);
    memcpy(g_state0.caches[2], ORIG(0x23496208), sizeof g_state0.caches[2]);
    memcpy(&g_state0.language_list, ORIG(0x234802E8), sizeof(oo_language_list));
    memcpy(&g_state0.install_desc, ORIG(0x2347FAB8), sizeof(oo_install_desc));
    memcpy(g_state0.prompts, ORIG(0x23450050), sizeof g_state0.prompts);
}
static void test_state(int rounds)
{
    oo_engine_state *st = (oo_engine_state *)calloc(1, sizeof *st);
    long checks = 0, before = g_bad;
    int r, k, side;
    oo_engine_state_construct(st);
    checks++;
    if (memcmp(&st->voice_list, &g_state0.voice_list, sizeof(oo_voice_list))) fail("the voice list as built", "state");
    if (memcmp(&st->installed_voices, &g_state0.installed_voices, sizeof(oo_voice_list)))
        fail("the installed voices as built", "state");
    if (memcmp(&st->tree, &g_state0.tree, sizeof(oo_tree))) fail("the tree as built", "state");
    if (memcmp(st->voice_files, g_state0.caches[0], sizeof g_state0.caches[0]) ||
        memcmp(st->tts_files, g_state0.caches[1], sizeof g_state0.caches[1]) ||
        memcmp(st->exc_files, g_state0.caches[2], sizeof g_state0.caches[2]))
        fail("the caches as built", "state");
    if (memcmp(&st->language_list, &g_state0.language_list, sizeof(oo_language_list)))
        fail("the language list as built", "state");
    if (memcmp(&st->install_desc, &g_state0.install_desc, sizeof(oo_install_desc)))
        fail("the install description as built", "state");
    for (k = 0; k < 320; ++k)
        if (!data_wsame(st->prompts[k].key, g_state0.prompts[k].key) ||
            !data_wsame(st->prompts[k].text, g_state0.prompts[k].text))
            fail("the prompts as built", "state");
    free(st);
    /* the constructors and an entry's destructor on random entries */
    for (r = 0; r < rounds + 100; ++r) {
        const uint32_t seed = rnd() | 1;
        const int kind = r % 3;
        if (getenv("OC_SEED") && strtoul(getenv("OC_SEED"), NULL, 16) != seed) continue; /* replaying one round */
        for (side = 0; side < 2; ++side) {
            lpc_begin(side, seed);
            if (kind < 2) {
                oo_cached_file *f = (oo_cached_file *)tnew(sizeof(oo_cached_file));
                if (kind == 1) { /* an entry in use: its file mapped, or a copy, or none */
                    f->view.file = one_in(3) ? OO_NO_HANDLE : (void *)(uintptr_t)(0x6000 + trnd() % 64);
                    f->view.mapping = one_in(3) ? NULL : one_in(2) ? OO_NO_HANDLE : (void *)(uintptr_t)(0x7000 + trnd() % 64);
                    f->view.data = one_in(3) ? NULL : (uint8_t *)traw();
                }
                hooks(1);
                if (kind == 0) {
                    if (side) oo_cached_file_init(f);
                    else ((void(__fastcall *)(oo_cached_file *, void *))ORIG(0x23426F20))(f, NULL);
                } else {
                    if (side) oo_cached_file_end(f);
                    else ((void(__fastcall *)(oo_cached_file *, void *))ORIG(0x23426F60))(f, NULL);
                }
                hooks(0);
            } else {
                oo_tree *t = (oo_tree *)tnew(sizeof(oo_tree));
                if (side) oo_tree_construct(t);
                else ((void(__fastcall *)(oo_tree *, void *))ORIG(0x234203F0))(t, NULL);
            }
            sort_nodes(side);
        }
        checks++;
        lpc_compare(kind == 0 ? "cache entry built" : kind == 1 ? "cache entry let go" : "tree built", r, seed, 1);
    }
    printf("the engine's state as the runtime builds it: %ld compared, %ld mismatches\n", checks, g_bad - before);
}

int main(int argc, char **argv)
{
    static const char *const marks[] = {
        "interp_clear", "decim_clear", "interp_run/redesign", "interp_run/copy", "interp_run/sum",
        "interp_run/plain", "decim_push", "decim_short", "decim_long", "decim_run/redesign", "decim_run/copy",
        "channel_init", "channel_aux_init", "channel_setup", "channel_clear_output", "synth_reload_params",
        "channel_set_method", "channel_set_method/device", "channel_unlock",
        "synth_init", "synth_slot_init", "synth_part_reset", "synth_reset", "synth_reset_positions", "synth_set_voice",
        "synth_set_voice/found", "synth_set_voice/cache", "tracks_init", "list_init", "list_reset", "list_reset/shrink",
        "params_defaults", "params_copy", "g722_enc_init",
        "sfx_init", "effects_init", "effects_setup", "effects_setup/file", "effects_setup/wav", "effects_unload",
        "effects_unload/file",
        "buffer_init", "buffer_reserve", "buffer_reserve/new", "buffer_reserve/resize",
        "interp_init", "decim_init", "decim_init/none", "resample_factors", "resample_factors/search",
        "resample_setup", "interp_alloc", "interp_identity", "interp_design", "interp_design/other", "decim_design",
        "decim_design/other",
        "resample_ratio", "resample/copy", "resample/flush", "resample/decimate", "resample/interpolate",
        "sfx_next", "sfx_next/end", "sfx_pop", "sfx_clear",
        "peak", "fade_linear", "fade_window", "fade_window/no_gap", "crossfade", "overlap_add",
        "units_join_long", "units_join_long/rule2-3", "units_join_long/other_rule",
        "units_gain", "units_gain/kept", "units_gain/silent", "units_gain/capped",
        "units_span", "units_span/empty", "units_span/short", "units_span/very_first", "units_span/back",
        "units_span/back_stopped", "unit_start", "units_data_offset", "units_data_offset/clamped", "units_bytes",
        "units_bytes/other_encoding",
        "g722_reset", "g722_decode", "unit_decode", "unit_decode/pcm", "unit_decode/g722", "unit_decode/silence",
        "units_choose", "units_choose/start", "units_choose/step", "units_choose/hold", "units_choose/seek_start",
        "units_choose/seek", "units_choose/by_time", "units_choose/other", "units_choose/past_end", "units_seek",
        "units_seek/blend", "units_params", "units_params/blend", "units_params/floor", "units_level",
        "units_level/from_previous", "units_level/to_next", "units_level/at_start", "pitch_at", "pitch_at/high",
        "pitch_at/low", "pitch_at/floor", "pitch_at/ceiling", "pitch_ratio", "pitch_ratio/octaves",
        "pitch_ratio/down", "contour_at", "contour_at/after", "mul_q14", "mul_q14/out_of_bits",
        "formant_params", "formant_params/ended", "tracks_update", "tracks_update/other_state",
        "track_state/release_due", "ramp", "ramp/linear",
        "biquad_run_d", "biquad_run_d_noB2", "biquad_add_d", "biquad_add_d_noB2", "biquad_run_first", "biquad_run_d16",
        "biquad_preset", "biquad_preset/zero",
        "freq_warp", "freq_unwarp", "argmin_abs", "level_correct", "level_correct/unwarp", "level_correct/unvoiced",
        "fs_set_params", "fs_set_params/high_f4", "fs_changes", "fs_changes/burst", "fs_smooth", "fs_smooth_one",
        "fs_smooth_one/changed", "fs_clear_filters", "fs_noise", "fs_noise/burst", "fs_band_mix", "fs_band_level",
        "fs_pulse_reset", "fs_pulse", "fs_pulse/overrun", "fs_pulse_chunks", "fs_source", "fs_source/last",
        "fs_cascade", "fs_cascade/chain", "fs_parallel", "fs_bands/high", "resonator/no_gain",
        "overlap_shift", "fs_block", "fs_block/reset", "fs_block/cascade",
        "biquad_set_gain_at", "biquad_set_gain_at/zero", "biquad_unity_dc", "biquad_unity_dc/zero", "biquad_ratio",
        "band_gains", "design_bands", "design_high_and_source", "design_smoothing", "fs_design", "fs_reset",
        "fs_construct", "fs_init", "fs_settings_init", "fs_tables", "fs_tables/build",
        "window_build", "window_build/empty", "window_release", "window_release/free", "fs_release_tables",
        "fs_release_tables/free", "fs_destruct",
        "channel_destroy", "channel_aux_destroy", "voice_entry_release_locked", "voice_entry_release",
        "voice_entry_release/last", "cached_file_release", "cached_file_release/close", "cached_file_release/copy",
        "cached_file_find", "file_unmap", "symbol_destroy", "text_queue_destroy", "effects_destroy", "sfx_destroy",
        "synth_destroy", "synth_clear_positions", "synth_part_destroy", "unit_cache_destroy", "decoder_destroy",
        "decoder_free", "decoder_free/table2", "dec_aux_destroy", "dec_store_destroy", "dec_entry_destroy",
        "list_destroy", "buffer_release", "interp_destroy", "interp_free", "decim_destroy",
        "voice_lookup", "voice_list_find", "voice_select", "voice_select/none", "voice_select/same",
        "voice_select/in_use", "voice_select/load", "voice_select/full", "voice_entry_load", "cached_file_open",
        "cached_file_open/again", "cached_file_open/copy", "file_map", "file_map/fail", "cached_file_find_path",
        "cached_file_free", "language_file_open", "language_file_open/full", "language_folders_init",
        "voice_header_init", "voice_header_defaults", "voice_header_reset", "voice_header_parse",
        "voice_header_parse/bad", "voice_header_parse/checksum", "voice_header_parse/encoding",
        "voice_header_parse/default_source", "checksum", "chunks_have", "rule_table_setup", "rule_table_setup/none",
        "file_header_check", "language_data_parse", "language_data_parse/no_tts", "language_data_parse/no_exc",
        "language_data_parse/not_exc", "language_data_parse/outside",
        "sym_boundary", "sym_blank", "isymbol_reset", "texts_reset", "grammar_reset", "phoneme_reset",
        "symbol_refresh", "symbol_init", "symbol_select_voice", "symbol_select_voice/found", "texts_init",
        "grammar_init", "phoneme_init", "prosody_init", "text_queue_reset", "text_queue_init",
        "buffer_free", "list_grow", "list_shift", "list_remove", "list_remove/free", "list_peek", "list_advance",
        "list_advance/free", "list_advance/reuse", "list_get", "list_push", "list_push/grow", "rule_split",
        "key_search", "sym_match", "is_clause_end", "wcs_last", "wcs_after", "voice_list_find_key",
        "texts_match", "grammar_match", "phoneme_match", "prosody_match", "symbol_match/rules",
        "texts_match/spelling", "phoneme_match/digit", "symbol_at_flagless", "texts_skim", "texts_skim/weight",
        "isymbol_skim", "texts_room", "phoneme_room", "isymbol_room", "symbol_room/failed", "char_search",
        "sym_from_char", "sym_from_char/newline", "sym_from_char/unknown", "isymbol_add_chars", "isymbol_terminate",
        "symbol_copy", "isymbol_take", "grammar_take", "phoneme_take", "phoneme_take/texts", "phoneme_take/newline",
        "phoneme_take/end", "params_set", "params_apply_list", "rules_param_changes", "rules_runs", "rules_try",
        "rules_apply", "rules_apply/delete", "rules_run", "rules_run/spelling", "rules_stage", "rules_stage_input",
        "rules_words", "rules_words/default", "rules_word_classes", "rules_marks", "rules_stress",
        "rules_stress/mark", "rules_stress_from", "text_scan_input", "text_scan_input/voice", "rules_first2",
        "rules_match_forward", "rules_match_back",
        "texts_add_text", "texts_add_text/changes", "texts_add_text/held", "symbol_add_newline", "symbol_load_params",
        "symbol_queue_change", "syms_to_text", "param_mask", "voice_key_find", "voice_key_find/found", "language_index", "text_queue_clear",
        "text_queue_input", "text_queue_load_params", "text_queue_changes", "text_queue_append", "text_queue_counts",
        "text_queue_strings", "params_apply_array", "synth_queue_changes",
        "channel_lock", "tts_ttp", "tts_append_in_context", "tts_append/context", "tts_append/after", "tts_append/mark",
        "tts_speak_append", "channel_get_method", "channel_get_format", "channel_check_format", "channel_set_status",
        "channel_inject", "params_clamp", "language_id", "voice_list_recent", "voice_take_recent", "tts_append",
        "tts_mute", "tts_get_params", "tts_desc_params", "tts_get_voice_data_ptr", "tts_set_audio_method",
        "tts_get_audio_method", "tts_get_wave_format", "tts_set_wave_format", "tts_set_status", "tts_get_install_desc",
        "tts_get_param_value", "tts_get_param_value/none", "tts_inject_params", "tts_read_status", "tts_get_voices",
        "tts_get_charset",
        "sdk_open", "sdk_close", "sdk_version", "sdk_config", "sdk_dialog", "sdk_desc_params", "sdk_get_params",
        "sdk_get_param_value", "sdk_get_charset", "sdk_mute", "sdk_read_status", "sdk_ttp", "sdk_pts", "sdk_get_pros",
        "sdk_get_units", "sdk_append", "sdk_append_in_context", "sdk_speak_append", "sdk_speak", "sdk_inject_params",
        "sdk_get_voice_data_ptr", "sdk_get_wave_format", "sdk_set_wave_format", "sdk_get_audio_method",
        "sdk_set_status", "sdk_get_langs", "sdk_get_voices", "sdk_get_voices_ex", "sdk_audio_callback",
        "sdk_set_audio_method", "tts_close", "tts_close_down", "engine_stop", "engine_stop/thread", "tts_version",
        "tts_version/not_started", "tts_get_langs", "tts_config", "tts_dialog", "tts_startup", "tts_open",
        "tts_open/speech_off", "tts_open/device", "tts_open/refused", "tts_pts", "tts_pts/no_language",
        "tts_get_units", "tts_get_units/no_language", "tts_get_pros", "tts_get_pros/no_language",
        "synth_next_utterance", "synth_next_utterance/boundary", "synth_next_utterance/newline",
        "synth_split_positions", "synth_split_positions/quarter", "synth_split_positions/parts", "synth_levels",
        "synth_levels/scaled", "pitch_reset", "pitch_question", "pitch_ending", "sym_newline",
        "synth_choose_segments", "synth_choose_segments/segments", "lunt_find", "lunt_find/two", "lunt_find/none",
        "lunt_first1", "lunt_first2", "lunt_try", "lunt_result", "lunt_class", "lunt_class_c000", "lunt_class_780",
        "lunt_class_800", "lunt_class_850", "lunt_class_400", "lunt_class_780_run", "lunt_class_7a0", "lunt_class_50",
        "lunt_digit",
        "synth_start", "synth_start/segment", "synth_start/one_part", "synth_step", "synth_step/past_end",
        "synth_step/next_position", "synth_step/next_contour", "synth_step/ended", "synth_step/last_position",
        "synth_step/after_end", "cursor_scale_parts", "cursor_position_join", "cursor_position_join/none",
        "cursor_position_join/50", "cursor_position_join/100", "cursor_position_timing",
        "cursor_position_timing/shorten", "cursor_seek_setup", "cursor_seek_setup/halves", "cursor_seek_setup/rise",
        "cursor_seek_setup/no_level", "cursor_seek_rate", "cursor_seek_rate/no_time", "cursor_history_fill",
        "tracks_shift", "tracks_shift/unit", "tracks_shift_end", "tracks_shift_end/none_left", "track_slope",
        "ms_at_speed", "ms_at_speed/faster", "ms_at_speed/zero", "tracks_plan", "tracks_plan/prev_decides",
        "tracks_plan/next_decides", "tracks_plan/no_room", "tracks_plan/no_release", "tracks_plan/release_only",
        "tracks_plan/meet", "tracks_plan/hold",
        "unit_duration", "unit_duration/phrase_end", "unit_duration/f800_end", "unit_duration/f800",
        "unit_duration/unstressed", "word_fit", "word_fit/early", "word_fit/stretch", "word_level_step", "word_contour",
        "word_contour/final", "word_at_speed", "word_at_speed/longer", "word_follow", "word_follow/no_points",
        "pitch_tune", "pitch_range", "pitch_range/long", "pitch_range/halved",
        "sfx_queue", "synth_take_change", "synth_take_change/sound", "synth_take_change/pause", "synth_slot_events",
        "synth_slot_events/mark", "synth_slot_events/balance", "synth_next_word", "synth_phrase_mark",
        "synth_phrase_mark/bar", "synth_word_place", "synth_word_phonemes", "synth_word_phonemes/known", "synth_pause",
        "synth_pause/silence", "synth_pause_for_ending", "synth_pause_for_ending/half",
        "synth_pause_for_ending/short", "synth_skip_slots", "synth_read_word", "synth_read_word/tone",
        "synth_build_positions", "synth_build_positions/first_pause", "synth_build_positions/end",
        "synth_build_positions/empty", "synth_build_positions/pause", "synth_build_positions/after_pause",
        "synth_build_positions/last_pause", "synth_build_positions/end_pause", "synth_positions_pitch",
        "synth_positions_pitch/pause", "synth_end_positions",
        "tree_init", "tree_free", "tree_link_after", "tree_link_remove", "tree_add_child", "tree_delete",
        "tree_delete/child", "tree_delete/parent", "tree_prune", "tree_links_grow", "tree_nodes_grow",
        "search_start", "search_end", "search_free_list", "search_no_rule", "search_keep", "search_keep/prune",
        "search_path", "search_apply", "search_apply/none", "search_add", "search_add/no_candidates",
        "search_add/past_last", "search_add/off_blank_before", "search_add/off_blank_after",
        "search_add/no_candidate_before", "search_add/follows", "search_add/overflow", "search_add/replace",
        "search_add/full", "search_add/prune", "search_add_end", "search_prosody_cost", "search_phoneme_cost",
        "search_unit_distance", "synth_select_units", "synth_select_units/rule", "synth_select_units/end",
        "synth_select_units/keep", "crt_qsort", "crt_qsort/short", "crt_wcstoul", "crt_wcstoul/none",
        "crt_wcstoul/overflow", "language_list_build", "language_list_build/again", "language_list_build/add",
        "language_list_release", "voice_list_read", "voice_list_read/ini", "voice_list_read/short",
        "voice_list_read/incomplete", "voice_list_read/outside", "voice_list_write", "voice_list_init",
        "voice_list_clear", "voice_list_release", "voice_list_append", "voice_list_append/key",
        "voice_list_copy_objects", "voice_list_release_entry", "voice_list_same", "voice_list_find_name",
        "voice_list_remove", "voice_list_copy", "voice_list_sort", "voice_list_scan", "voice_list_scan/again",
        "voice_list_scan/file", "voice_list_scan/voice", "voice_list_build", "voice_list_build/again",
        "voice_list_build/changed", "voice_list_build/new_defaults", "voice_list_build/new_defaults/taken", "voice_list_end", "voice_list_end/files", "cached_files_release_all",
        "settings_valid", "settings_valid/no_direct_sound", "settings_read", "settings_read/store",
        "settings_check_devices", "settings_check_devices/wave_out", "settings_check_devices/old_directx",
        "settings_check_devices/direct_sound", "settings_check_devices/reset", "settings_check_devices/found",
        "settings_check_devices/not_8000", "settings_check_devices/not_16000", "settings_load", "settings_load/reset",
        "settings_folders", "settings_folders/beside", "settings_folders/user",
        "channel_reset", "channel_reset/mid_utterance", "engine_tick", "engine_tick/talking", "engine_thread_end", "engine_thread/closed",
        "engine_thread/muted", "engine_thread/muted/reset", "engine_thread", "engine_thread/no_event",
        "engine_thread/debugger", "engine_thread/wait_failed", "engine_thread/tick", "engine_start",
        "engine_start/not_ready", "engine_start/refused", "engine_start/no_voices", "analysis_block",
        "analysis_block/filter", "analysis_handover", "history_push_int", "history_push_params", "decoder_setup",
        "decoder_setup/parametric",
        "unit_decode/parametric", "lpc_dequant", "lpc_dequant/steps", "lpc_space", "lpc_cos", "lpc_poly",
        "lpc_from_lsf", "lpc_from_lsf/low_order", "lpc_set_coefs", "lpc_filter", "lpc_entry_push", "lpc_entry_repeat",
        "lpc_entry_middle", "lpc_deemphasis", "lpc_excite", "lpc_excite_noise", "lpc_excite_scale",
        "lpc_excite/unknown", "lpc_synth", "lpc_synth/frame", "lpc_synth/noise", "lpc_decode", "lpc_decode/excite",
        "lpc_decode/repeat", "lpc_decode/smooth",
        "parametric_block", "parametric_block/formant", "parametric_handover", "parametric/filter",
        "parametric/decode", "parametric_block/weight",
        "device_load", "device_load/fallback", "device_load/refused", "device_unload", "device_open", "device_close",
        "device_reset", "mixer_query", "mixer_stop", "channel_emit",
        "language_code", "language_code/default", "user_language_code", "activation_language", "prompts_path",
        "prompts_read", "prompts_read/new", "prompts_read/full", "prompts_load", "prompts_load/default",
        "install_desc_init", "install_product", "install_product/no_backslash", "install_product/recorded",
        "install_product/defaults", "install_desc_activated", "crt_wcsicmp",
        "synth_has_work",
        "engine_state_construct", "cached_file_init", "cached_file_end", "tree_construct",
        "syms_from_chars", "syms_from_chars/unknown",
    };
    HMODULE dll;
    const IMAGE_NT_HEADERS *nt;
    int rounds = argc > 2 ? atoi(argv[2]) : 300, i, missing = 0;
    const char *only = argc > 3 ? argv[3] : NULL; /* one test, by name: then the marks are not checked */
#define RUN(name) (!only || !strcmp(only, #name) ? test_##name(rounds) : (void)0)

    g_test_thread = GetCurrentThreadId();
    if (argc < 2) {
        fprintf(stderr, "usage: orig_compare path\\to\\A3s.dll [rounds [test]]\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0); /* what was printed survives a crash */
    dll = LoadLibraryExA(argv[1], NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) {
        fprintf(stderr, "cannot load %s\n", argv[1]);
        return 2;
    }
    nt = (const IMAGE_NT_HEADERS *)((const uint8_t *)dll + ((const IMAGE_DOS_HEADER *)dll)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x5498B569u) {
        fprintf(stderr, "not A3s.dll 3.06\n");
        return 2;
    }
    g_base = (uint8_t *)dll;
    state_snapshot(); /* the original's state as its runtime built it, before any test */

    RUN(buffer);
    RUN(effects);
    RUN(constructors);
    RUN(channel);
    RUN(resampler_setup);
    RUN(resampler);
    RUN(sfx);
    RUN(units);
    RUN(unit_span);
    RUN(decoder);
    RUN(prosody);
    RUN(formant);
    RUN(biquad_doubles);
    RUN(fsynth);
    RUN(fsynth_source);
    RUN(fsynth_bands);
    RUN(fsynth_block);
    RUN(crt_precision);
    RUN(biquad_design);
    RUN(fsynth_reset);
    RUN(fsynth_construct);
    RUN(window);
    RUN(fsynth_destruct);
    RUN(destructors);
    RUN(voice_files);
    RUN(voice_lookup);
    RUN(text_helpers);
    RUN(text_classes);
    RUN(text_rules);
    RUN(text_scan);
    RUN(text_input);
    RUN(text_api);
    RUN(close);
    RUN(engine_info);
    RUN(open);
    RUN(pts);
    RUN(prep);
    RUN(lunt);
    RUN(cursor);
    RUN(words);
    RUN(utterance);
    RUN(positions);
    RUN(tree);
    RUN(search);
    RUN(select);
    RUN(crt);
    RUN(languages);
    RUN(vcn);
    RUN(vlist);
    RUN(vbuild);
    RUN(settings);
    RUN(engine);
    RUN(analysis);
    RUN(decsetup);
    RUN(lpc);
    RUN(lpc_excite);
    RUN(lpc_synth);
    RUN(lpc_decode);
    RUN(parametric);
    RUN(device);
    RUN(emit);
    RUN(prompts);
    RUN(install);
    RUN(has_work);
    RUN(data);
    RUN(state);

    if (g_foreign_calls) printf("calls from other threads, not recorded: %ld\n", (long)g_foreign_calls);
    printf("coverage:");
    for (i = 0; i < (int)(sizeof marks / sizeof marks[0]); ++i) {
        long n = covered(marks[i]);
        printf(" %s=%ld", marks[i], n);
        if (!n && !only) missing++;
    }
    printf("\n");
    if (g_bad || missing) {
        printf("FAILED: %ld mismatches, %d marks not reached\n", g_bad, missing);
        return 1;
    }
    printf("OK: identical to the original\n");
    return 0;
}
