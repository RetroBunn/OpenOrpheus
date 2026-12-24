/*
 * x87_vectors: portable consistency check for src/fp (x87 model and the
 * exp/cos ports), src/common/intops.h (the original's integer semantics)
 * the resampler, the fades and the G.722 decoder (src/audio/), __ftol2_sse,
 * rand(), the formant synthesiser (src/synth/fsynth.c), and choosing and
 * loading voices from files in memory (src/engine/voicedata.c, voicefile.c).
 *
 * Runs a fixed pseudo-random sequence of x87 operations at all three
 * precision settings, then exp and cos over the engine's ranges, the
 * integer helpers and the resampler, and prints an FNV-1a hash of every
 * result bit for each. Any build, on any compiler, CPU or word size, must
 * print the same hashes as the MSVC x86 build, whose results
 * tests/unit/x87_hw_test.c, crt_compare.c and orig_compare.c check against
 * the real FPU and the original's own code.
 *
 *   x87_vectors [iterations, default 1000000]
 */
#include <stddef.h>
#include <stdint.h>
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
#include "engine/block.h"
#include "engine/install.h"
#include "engine/pending.h"
#include "engine/pump.h"
#include "engine/settings.h"
#include "engine/sfx.h"
#include "engine/voicedata.h"
#include "engine/voicefile.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "synth/cursor.h"
#include "synth/formant.h"
#include "synth/fsynth.h"
#include "synth/lpc.h"
#include "synth/lunt.h"
#include "synth/prosody.h"
#include "synth/select.h"
#include "synth/smooth.h"
#include "synth/tones.h"
#include "synth/synth.h"
#include "synth/utterance.h"
#include "synth/hmm.h"
#include "synth/words.h"
#include "text/rules.h"
#include "text/symbols.h"

static uint64_t state = 0x2545F4914F6CDD1Du;
static uint64_t rnd(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

static uint64_t hash = 1469598103934665603u;
static void mix(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; ++i) hash = (hash ^ b[i]) * 1099511628211u;
}

static x87_t operand(void)
{
    uint8_t b[10];
    uint64_t sig = rnd() | 0x8000000000000000u;
    int exp = (int)(rnd() % 2001) - 1000;
    unsigned e;
    int i;
    if (rnd() % 4 == 0) sig &= ~0x7FFull; /* exact double */
    e = (unsigned)(exp + 16383) | (unsigned)((rnd() & 1) << 15);
    for (i = 0; i < 8; ++i) b[i] = (uint8_t)(sig >> (8 * i));
    b[8] = (uint8_t)e;
    b[9] = (uint8_t)(e >> 8);
    return x87_from_bits(b);
}

static int32_t rnd_in(int32_t lo, int32_t hi) { return lo + (int32_t)(rnd() % (uint64_t)(hi - lo + 1)); }

/* The resampler for every L/M up to 11/11, with random filters, histories
 * and blocks, with and without flushing. M ascends, because the decimators
 * share their phase (see decim_long in src/audio/resample.c). */
static void resample_vectors(long rounds)
{
    static int16_t src[4064], dst[12 * 4064];
    int32_t up, down, k, i;
    long r;
    for (down = 1; down <= 11; ++down) {
        for (up = 1; up <= 11; ++up) {
            oo_interpolator itp;
            oo_decimator dec;
            itp.taps = dec.taps = 25;
            itp.up = up;
            itp.factor = up > down ? up : down;
            itp.phase_taps = (up + 25) / up;
            itp.coef = (int32_t **)malloc(sizeof(int32_t *) * (size_t)up);
            itp.hist = (int32_t **)malloc(sizeof(int32_t *) * (size_t)up);
            itp.outs = (int32_t *)malloc(sizeof(int32_t) * (size_t)up);
            for (k = 0; k < up; ++k) {
                itp.coef[k] = (int32_t *)malloc(sizeof(int32_t) * (size_t)itp.phase_taps);
                itp.hist[k] = (int32_t *)malloc(sizeof(int32_t) * (size_t)itp.phase_taps);
                for (i = 0; i < itp.phase_taps; ++i) {
                    itp.coef[k][i] = rnd_in(-40000, 40000);
                    itp.hist[k][i] = (int16_t)rnd();
                }
                itp.outs[k] = rnd_in(-(1 << 20), 1 << 20);
            }
            dec.down = dec.factor = down;
            dec.coef = (int32_t *)malloc(sizeof(int32_t) * 25);
            dec.hist = (int32_t *)malloc(sizeof(int32_t) * 25);
            for (i = 0; i < 25; ++i) {
                dec.coef[i] = rnd_in(-40000, 40000);
                dec.hist[i] = (int16_t)rnd();
            }
            for (r = 0; r < rounds; ++r) {
                int32_t n = rnd() % 4 ? rnd_in(61, 4000) : rnd_in(0, 60), got;
                uint8_t flush = (uint8_t)(rnd() % 3 == 0);
                for (i = 0; i < n; ++i) src[i] = (int16_t)rnd();
                got = oo_resample(&dec, &itp, src, dst, n, flush);
                mix(&got, sizeof got);
                if (got > 0) mix(dst, sizeof(int16_t) * (size_t)got);
                for (k = 0; k < up; ++k) {
                    mix(itp.hist[k], sizeof(int32_t) * (size_t)itp.phase_taps);
                    mix(&itp.outs[k], sizeof(int32_t));
                }
                mix(dec.hist, sizeof(int32_t) * 25);
            }
            for (k = 0; k < up; ++k) {
                free(itp.coef[k]);
                free(itp.hist[k]);
            }
            free(itp.coef);
            free(itp.hist);
            free(itp.outs);
            free(dec.coef);
            free(dec.hist);
        }
    }
}

/* The window the windowed fades read; for the fade vectors any table will
 * do. The window vectors build the real one in its place. */
static int16_t g_window[200];
static oo_window g_window_state = {g_window, 1};
struct oo_window *oo_global_window(void) { return &g_window_state; }

/* The formant synthesiser's default source; for the vectors any will do. */
static int16_t g_pulse[80];
static oo_source g_default_source = {72, 10000, 100, 71, g_pulse};
const oo_source *oo_global_default_source(void) { return &g_default_source; }
static const int16_t g_default_params[15] = {250, 500, 800, 1500};
const int16_t *oo_global_default_params(void) { return g_default_params; }

/* Stand-ins for the resonator tables the original builds at start-up, the
 * default source's steps, and the host services. */
static double g_res_cos[2000], g_res_a2[100], g_res_r[100];
static oo_res_tables g_res = {g_res_cos, g_res_a2, 2000, 100, g_res_r, 1};
struct oo_res_tables *oo_global_res_tables(void) { return &g_res; }
static const int16_t g_default_shape[18] = {1, 2, 3, 4, 5, 7, 9, 11, 12, 14, 15, 16, 14, 13, 10, 7, 3, 0};
const int16_t *oo_global_default_shape(void) { return g_default_shape; }
int64_t oo_plat_time(void) { return 0; }
void *oo_plat_new(uint32_t size) { return calloc(1, size ? size : 1); } /* cleared: the voice files' writer leaves bytes */
void oo_plat_free(void *p) { free(p); }

/* The original's constants around its blank segment (A3s.dll 0x23451DF4 to
 * 0x23451E8F), byte for byte, in one block, as pending.h asks: the unit
 * search steps off the blank segment onto the bytes either side of it. */
struct consts_block {
    uint16_t no_params[12];   /* 0x23451DF4 */
    uint8_t no_candidate[8];  /* 0x23451E0C */
    oo_unit_record unit;      /* 0x23451E14 */
    oo_segment seg;           /* 0x23451E38 */
    uint8_t after[0x9C - 0x7C]; /* 0x23451E70 */
};
_Static_assert(sizeof(struct consts_block) == 0x9C && offsetof(struct consts_block, seg) == 0x44, "the block's layout");
static const union {
    uint8_t b[0x9C];
    struct consts_block s;
} g_consts = {{
        0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10,
        0x00, 0x10, 0x32, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
        0x00, 0x00, 0xFA, 0x00, 0xF4, 0x01, 0xDC, 0x05, 0xC4, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x0A, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00, 0x10,
        0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x32, 0x00, 0x02, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x00, 0x64, 0x00, 0x4F, 0x00, 0x72, 0x00,
        0x70, 0x00, 0x68, 0x00, 0x65, 0x00, 0x75, 0x00, 0x73, 0x00, 0x20, 0x00, 0x54, 0x00, 0x54, 0x00,
        0x53, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
const uint16_t *oo_global_no_params(void) { return g_consts.s.no_params; }
const uint8_t *oo_global_no_candidate(void) { return g_consts.s.no_candidate; }
const oo_unit_record *oo_global_default_unit(void) { return &g_consts.s.unit; }
const oo_segment *oo_global_no_segment(void) { return &g_consts.s.seg; }
/* the original's default record (A3s.dll 0x23451338) */
static const oo_track_rec g_track_defaults = {100,
                                              {250, 500, 1500, 2500},
                                              {0},
                                              {100, 100, 100, 100, 50, 50, 50, 50, 50, 50, 50, 50, 100},
                                              {0},
                                              {0, 0, 0, 0, 10, 10, 10, 10, 10, 10, 10, 10, 0}};
const oo_track_rec *oo_global_track_defaults(void) { return &g_track_defaults; }
static oo_tree g_tree;
struct oo_tree *oo_global_tree(void) { return &g_tree; }

/* The voice data: the voice list, the language table and the file caches,
 * with a file system in memory of one voice file, one .tts file and one
 * .exc file. Empty (no language) except during the voice vectors. */
static oo_voice_list g_vlist;
static oo_voice_entry g_ventries[6];
static int32_t g_nlang, g_lang_ids[6];
static oo_cached_file g_caches[3][OO_CACHED_FILES];
static uint16_t g_tts_folder[260], g_exc_folder[260];
static uint16_t g_install_folder[264] = {'E', ':', 0}, g_lexicon_folder[264] = {'L', ':', 0};
static uint8_t g_vfile[3][16384];
static uint32_t g_vsize[3];
static int g_vfail[3]; /* 1: open fails, 2: the mapping, 3: the view */

struct oo_voice_list *oo_global_voice_list(void) { return &g_vlist; }
struct oo_voice_entry *oo_global_voices(void) { return g_vlist.entries; }
struct oo_cached_file *oo_global_voice_files(void) { return g_caches[0]; }
struct oo_cached_file *oo_global_tts_files(void) { return g_caches[1]; }
struct oo_cached_file *oo_global_exc_files(void) { return g_caches[2]; }
void *oo_global_data_lock(void) { return NULL; }
int32_t oo_global_language_count(void) { return g_nlang; }
int32_t oo_global_language_id(int32_t language) { return g_lang_ids[language]; }
uint16_t *oo_global_install_folder(void) { return g_install_folder; }
uint16_t *oo_global_lexicon_folder(void) { return g_lexicon_folder; }
uint16_t *oo_global_tts_folder(void) { return g_tts_folder; }
uint16_t *oo_global_exc_folder(void) { return g_exc_folder; }

/* A file by its extension; every path asked for is hashed. */
void *oo_plat_open(const uint16_t *path)
{
    size_t n = 0;
    int k;
    while (path[n]) ++n;
    mix(path, 2 * n);
    if (n < 4) return OO_NO_HANDLE;
    k = path[n - 1] == 'x' ? 0 : path[n - 1] == 's' || path[n - 1] == 'i' ? 1 : path[n - 1] == 'c' || path[n - 1] == 'n' ? 2 : -1;
    if (k < 0 || g_vfail[k] == 1) return OO_NO_HANDLE;
    return &g_vfile[k];
}
void *oo_plat_map(void *file)
{
    const int k = (int)((uint8_t(*)[16384])file - g_vfile);
    return g_vfail[k] == 2 ? NULL : file;
}
const void *oo_plat_view(void *mapping)
{
    const int k = (int)((uint8_t(*)[16384])mapping - g_vfile);
    return g_vfail[k] == 3 ? NULL : mapping;
}
uint32_t oo_plat_file_size(void *file) { return g_vsize[(uint8_t(*)[16384])file - g_vfile]; }
void oo_plat_unmap(const void *view) { (void)view; }
void oo_plat_close(void *handle) { (void)handle; }
void oo_plat_lock(void *lock) { (void)lock; }
void oo_plat_unlock(void *lock) { (void)lock; }

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}
static void put_wide(uint8_t *p, const char *s)
{
    do put16(p, (uint8_t)*s), p += 2;
    while (*s++);
}

/* An index record at f + at, its tables after it, offsets from f + base. */
static uint32_t put_rules(uint8_t *f, uint32_t at, uint32_t base)
{
    uint32_t end = at + 24, k, j;
    put32(f + at, (uint32_t)rnd());
    for (k = 0; k < 5; ++k) {
        uint32_t n = (uint32_t)(rnd() % 6);
        if (rnd() % 4 == 0) {
            put32(f + at + 4 + 4 * k, 0);
            continue;
        }
        put32(f + at + 4 + 4 * k, end - base);
        put32(f + end, n);
        end += 4;
        for (j = 0; j < (n + 1) / 2 + n + 2; ++j, end += 4) put32(f + end, (uint32_t)rnd());
    }
    return end;
}

static const char *const g_vtags[] = {"VOHI", "WPHO", "WPRO", "WANL", "NPHO", "NPRO", "NANL", "FSPC", "ANLY",
                                      "TPIT", "TSTR", "TTON", "TDUR", "PULS", "SPKR", "PCMW", "CSUM", "LCND",
                                      "UHDR", "STVA", "STVP", "LUNT", "ZZZZ"};
static const char *const g_ltags[] = {"STAN", "STGR", "STTP", "STSY", "STPP", "STPR", "STBN", "STAC", "DFTX",
                                      "DFPH", "DFPR", "DFGR", "OPAN", "OPGR", "OPTX", "OPPP", "OPBN", "OPAC",
                                      "OPPR", "ZZZZ"};

/* A voice file: its unit at 0x84, most of the time a good one. */
static void make_voice_file(void)
{
    uint8_t *f = g_vfile[0], *u = f + 0x84;
    const int bad = (int)(rnd() % 4) == 0;
    static const uint8_t zeros[0x128];
    const uint8_t *vohi = zeros;
    uint32_t order[23], count = 22, k, end;
    memset(f, 0, sizeof g_vfile[0]);
    put32(f + 0x80, 0x84);
    for (k = 0; k < 23; ++k) order[k] = k;
    if (bad && rnd() % 3 == 0) order[rnd() % 16] = 22; /* a required chunk missing */
    if (rnd() % 8 == 0) {                              /* VOHI after CSUM */
        order[0] = 16;
        order[16] = 0;
    }
    if (rnd() % 8 == 0) count = (uint32_t)(rnd() % 3 == 0 ? 0 : 200 + rnd() % 3);
    put32(u, count);
    end = 4 + 12 * 23;
    for (k = 0; k < 23; ++k) {
        const uint32_t t = order[k];
        uint32_t size = 0, j;
        uint8_t *p = u + end;
        memcpy(u + 4 + 12 * k, g_vtags[t], 4);
        put32(u + 8 + 12 * k, end);
        switch (t) {
        case 0: /* VOHI */
            size = bad && rnd() % 4 == 0 ? 0x120 : 0x128;
            for (j = 0; j < 0x128; ++j) p[j] = (uint8_t)rnd();
            vohi = p;
            put16(p + 0x10E, rnd() % 5 == 0 ? (uint32_t)(rnd() % 8) : 1 + (uint32_t)(rnd() % 2));
            break;
        case 1: case 2: case 3: case 4: case 5: case 6: /* the scales */
            size = 36;
            for (j = 0; j < 18; ++j)
                put16(p + 2 * j, rnd() % 3 == 0 ? (uint32_t)rnd() : (uint32_t)(rnd() % 7000));
            break;
        case 7: size = 0x38 * (uint32_t)(rnd() % 4); /* one draw per statement */
            size += bad && rnd() % 4 == 0;
            break;
        case 8: size = 0x24 * (uint32_t)(rnd() % 4); /* one draw per statement */
            size += bad && rnd() % 4 == 0;
            break;
        case 13: { /* PULS: up to 8 sources */
            const uint32_t n = (uint32_t)(rnd() % 9);
            put16(p, n);
            for (j = 0; j < n; ++j) {
                put16(p + 4 + 12 * j, rnd() % 4 == 0 ? 0 : (uint32_t)rnd());
                put16(p + 6 + 12 * j, (uint32_t)rnd());
                put16(p + 8 + 12 * j, (uint32_t)rnd());
                put16(p + 10 + 12 * j, (uint32_t)rnd());
                put32(p + 12 + 12 * j, (uint32_t)(rnd() % 200));
            }
            size = 4 + 12 * n + 200;
            if (rnd() % 16 == 0) { /* Anders' layout, without padding: read 4 bytes in, the pulse leaves the data */
                const uint32_t m = 1 + (uint32_t)(rnd() % 3);
                put16(p, m);
                for (j = 0; j < m; ++j) {
                    put16(p + 2 + 12 * j, 72);
                    put16(p + 4 + 12 * j, 10000);
                    put16(p + 6 + 12 * j, 100);
                    put16(p + 8 + 12 * j, 71);
                    put32(p + 10 + 12 * j, 2 + 12 * m + 144 * j);
                }
                put16(p + 2 + 12 * m, 0x0280); /* what the original takes for the high half of the first offset */
                size = 2 + 12 * m + 144 * m;
                if (rnd() % 3 == 0) size -= 2; /* the last pulse does not fit: the default source instead */
            }
            break;
        }
        case 14: /* SPKR */
            put16(p, (uint32_t)(rnd() % 5));
            put16(p + 2 + 2 * (p[0] | p[1] << 8), (uint32_t)(rnd() % 5));
            size = 64;
            break;
        case 16: /* CSUM: the checksum of VOHI's part of the header, as it is when CSUM comes */
            put32(p, (uint32_t)oo_checksum(vohi, 0x128) + (uint32_t)(bad && rnd() % 3 == 0));
            size = 4;
            break;
        case 18: size = 8 * (uint32_t)(rnd() % 4); /* one draw per statement */
            size += bad && rnd() % 4 == 0;
            break;
        case 19: case 20: case 21: size = put_rules(u, end, end) - end; break;
        default: size = (uint32_t)(rnd() % 64); break;
        }
        put32(u + 12 + 12 * k, size);
        end += size + 4;
    }
    g_vsize[0] = 0x84 + end;
    put32(f, g_vsize[0]);
}

/* A .tts file (format "Orpheus" 3, mostly) and an .exc file. */
static void make_language_files(void)
{
    uint8_t *f = g_vfile[1], *e = g_vfile[2];
    const uint32_t count = rnd() % 10 == 0 ? (uint32_t)(rnd() % 3) * 150 : 20;
    uint32_t k, end = 0x80 + 12 * 20;
    memset(f, 0, sizeof g_vfile[1]);
    memset(e, 0, sizeof g_vfile[2]);
    put_wide(f + 4, rnd() % 10 == 0 ? "Orpheux" : "Orpheus");
    put16(f + 0x74, rnd() % 10 == 0 ? 2 : 3);
    put32(f + 0x7C, count);
    for (k = 0; k < 20; ++k) {
        const uint32_t t = rnd() % 12 == 0 ? 19 : k == 19 ? (uint32_t)(rnd() % 12) : k;
        uint32_t start = end, j;
        memcpy(f + 0x80 + 12 * k, g_ltags[t], 4);
        if (t < 8) {
            end = put_rules(f, end, 0);
        } else if (t < 12) {
            const uint32_t n = (uint32_t)(rnd() % 5);
            put16(f + end, rnd() % 6 == 0 ? 0xFFFF : (uint32_t)rnd());
            put32(f + end + 4, n);
            end += 8 + 6 * n;
            for (j = start + 8; j < end; ++j) f[j] = (uint8_t)rnd();
        } else {
            end += (uint32_t)(rnd() % 16);
        }
        put32(f + 0x84 + 12 * k, rnd() % 12 == 0 ? 20000 : start);
        put32(f + 0x88 + 12 * k, end - start + (rnd() % 12 == 0 ? 30000 : 0));
        end += 4;
    }
    g_vsize[1] = end;
    put32(f, rnd() % 12 == 0 ? 0 : end);
    put_wide(e + 4, rnd() % 6 == 0 ? "Orpheus" : "OrpheusExns");
    put16(e + 0x74, 3);
    g_vsize[2] = rnd() % 8 == 0 ? 0 : put_rules(e, 0x7C, 0);
    put32(e, g_vsize[2]);
}

/* A pointer as an offset from one of the files, or from a copy of one. */
static void mix_ref(const void *p, const uint8_t *base)
{
    uint32_t off = p ? (uint32_t)((const uint8_t *)p - base) : 0xFFFFFFFFu;
    mix(&off, 4);
}

static void mix_rules(const oo_rule_table *t, const uint8_t *base)
{
    int k;
    mix(&t->f00, 4);
    for (k = 0; k < 5; ++k) mix_ref(t->part[k], base);
    mix(&t->count0, 4);
    mix_ref(t->keys0, base);
    mix_ref(t->words0, base);
    mix_ref(t->after0, base);
    mix(&t->count1, 4);
    mix_ref(t->keys1, base);
    mix_ref(t->words1, base);
    mix(&t->count2, 4);
    mix_ref(t->keys2, base);
    mix_ref(t->words2, base);
}

static void mix_header(const oo_voice_header *h)
{
    const uint8_t *u = g_vfile[0] + 0x84;
    int k;
    mix(h, 0x128);
    mix(&h->uhdr_count, 4);
    mix(&h->segment_count, 4);
    mix(&h->unit_count, 4);
    mix(&h->data_size, 4);
    mix(h->pho_scale, sizeof h->pho_scale);
    mix(h->pro_scale, sizeof h->pro_scale);
    mix(h->anl_scale, sizeof h->anl_scale);
    mix(&h->weight, 4);
    mix_ref(h->npho, u);
    mix_ref(h->npro, u);
    mix_ref(h->nanl, u);
    mix_ref(h->lcnd, u);
    mix_ref(h->uhdr, u);
    mix_ref(h->segments, u);
    mix_ref(h->units, u);
    mix_ref(h->puls, u);
    mix_ref(h->spkr, u);
    mix_ref(h->data, u);
    mix(&h->unit_header, 4);
    mix_rules(&h->stva, u);
    mix_rules(&h->stvp, u);
    mix_rules(&h->lunt, u);
    mix_ref(h->tpit, u);
    mix_ref(h->tstr, u);
    mix_ref(h->tton, u);
    mix_ref(h->tdur, u);
    mix(&h->source_count, 2);
    for (k = 0; k < h->source_count && k < 8; ++k) {
        mix(&h->sources[k].len, 8);
        mix_ref(h->sources[k].pulse, u);
    }
    if (h->spkr) {
        mix(&h->spkr_count0, 2);
        mix_ref(h->spkr0, u);
        mix(&h->spkr_count1, 2);
        mix_ref(h->spkr1, u);
        mix(&h->spkr_count2, 2);
        mix_ref(h->spkr2, u);
    }
}

static void mix_language(const oo_language_data *d, const uint8_t *exc)
{
    int k;
    mix(&d->header, sizeof d->header);
    for (k = 0; k < 8; ++k) mix_rules(&d->rules[k], g_vfile[1]);
    mix_rules(&d->rules[OO_RULES_EXC], exc);
    for (k = 0; k < 12; ++k) {
        mix(&d->chars[k].f00, 2);
        mix(&d->chars[k].count, 4);
        mix_ref(d->chars[k].entries, g_vfile[1]);
    }
}

/* The voice data: headers and language data parsed on their own, then
 * lookups through a voice list of six voices in four languages. */
static void voice_vectors(long rounds)
{
    static const int32_t ids[6] = {1, 44, 0, -5, 351, 70000};
    static const uint16_t name[] = {'0', '0', '0', '0', '1', '\\', 'v', '.', 'v', 'c', 'x', 0};
    long r;
    int32_t k, j;
    for (r = 0; r < rounds; ++r) {
        oo_voice_header *h = (oo_voice_header *)malloc(sizeof *h);
        oo_language_data *d = (oo_language_data *)malloc(sizeof *d);
        int32_t current = -1;
        uint8_t ok;
        if (!h || !d) exit(2);
        make_voice_file();
        make_language_files();
        oo_voice_header_init(h);
        ok = oo_voice_header_parse(h, g_vfile[0] + 0x84, (uint8_t)(rnd() % 4 == 0));
        mix(&ok, 1);
        if (ok) mix_header(h);
        memset(d, 0, sizeof *d);
        {
            const uint8_t *tts = rnd() % 10 ? g_vfile[1] : NULL, *exc;
            exc = rnd() % 5 ? g_vfile[2] : NULL;
            ok = oo_language_data_parse(d, tts, exc);
        }
        mix(&ok, 1);
        mix_language(d, g_vfile[2]);
        free(h);
        free(d);

        /* the voice list: the language table, the caches, the folders */
        g_nlang = 1 + (int32_t)(rnd() % 6);
        for (k = 0; k < 6; ++k) g_lang_ids[k] = ids[(k + r) % 6];
        memset(g_caches, 0, sizeof g_caches);
        for (k = 0; k < 3; ++k)
            for (j = 0; j < OO_CACHED_FILES; ++j) g_caches[k][j].id = -1;
        g_tts_folder[0] = 0;
        g_exc_folder[0] = 0;
        for (k = 1; k < 3; ++k) g_vfail[k] = rnd() % 8 == 0 ? 1 + (int)(rnd() % 3) : 0;
        memset(g_ventries, 0, sizeof g_ventries);
        for (k = 0; k < 6; ++k) {
            g_ventries[k].lang = (int16_t)ids[rnd() % 5];
            g_ventries[k].file = -1;
            g_ventries[k].idle = -1;
            memcpy(g_ventries[k].name, name, sizeof name);
        }
        g_vlist.count = 6;
        g_vlist.entries = g_ventries;
        oo_language_folders_init();
        memcpy(g_vlist.folder, g_tts_folder, sizeof g_tts_folder);
        for (k = 0; k < 8; ++k) {
            int32_t got, language, voice;
            if (rnd() % 6 == 0) { /* the .exc file's language is the voice's: give the files a fresh look */
                make_voice_file();
                make_language_files();
            }
            language = (int32_t)(rnd() % 7) - 1;
            voice = (int32_t)(rnd() % 4) - 1;
            got = oo_voice_lookup(language, voice, current, &g_vlist);
            mix(&got, 4);
            if (got >= 0) {
                const oo_voice_entry *v = &g_ventries[got];
                mix(&v->users, 4);
                mix(&v->file, 4);
                mix(&v->idle, 4);
                if (v->users == 1) { /* loaded now: its header and language data */
                    const int32_t x = oo_cached_file_find(g_caches[2], v->lang);
                    mix_header(v->header);
                    mix_language(v->lang_data, x >= 0 ? g_caches[2][x].view.data : NULL);
                }
                current = got;
            }
        }
        for (k = 0; k < 6; ++k) {
            mix(&g_ventries[k].users, 4);
            mix(&g_ventries[k].idle, 4);
        }
        for (k = 0; k < 3; ++k)
            for (j = 0; j < OO_CACHED_FILES; ++j) {
                mix(&g_caches[k][j].users, 4);
                mix(&g_caches[k][j].id, 4);
                mix(&g_caches[k][j].mapped, 1);
            }
        for (k = 0; k < 6; ++k)
            while (g_ventries[k].users > 0 && g_ventries[k].file != -1) oo_voice_entry_release(&g_ventries[k]);
        for (k = 0; k < 6; ++k) { /* entries never released: the parsers' output */
            free(g_ventries[k].header);
            free(g_ventries[k].lang_data);
        }
    }
    g_nlang = 0;
    g_vlist.count = 0;
}

/* The text classes' tags: any five addresses will do. */
static const uint8_t g_vtables[5] = {0};
const void *oo_global_vtable(int32_t cls) { return &g_vtables[cls]; }

/* A text object's state: its class's tag, the cursors as places in its
 * array, the first symbols. */
static void mix_symbol(const oo_symbol *o)
{
    int32_t v[8], k;
    for (k = 0; k < 5; ++k)
        if (o->vtable == &g_vtables[k]) v[0] = k;
    v[1] = (int32_t)(o->cur - o->syms);
    v[2] = (int32_t)(o->end - o->syms);
    v[3] = o->kind;
    v[4] = o->pending;
    v[5] = o->reserved;
    v[6] = o->kind == 2 ? -1 : (int32_t)(o->f58 - o->syms);
    v[7] = o->kind == 2 ? -1 : (int32_t)(o->f5C - o->syms);
    mix(v, sizeof v);
    mix(&o->letter, 2);
    mix(&o->space, 2);
    /* not the voice key (no voice list here), nor the third symbol, which a
     * reset leaves as it was: memory nobody set */
    for (k = 0; k < 2; ++k) {
        mix(&o->syms[k].code, 6);
        mix(&o->syms[k].voice_key, 4);
        mix(&o->syms[k].f0C, 8);
    }
}

/* The channel's text side, built and reset: a TEXTS object and a queue of
 * 13 stages, with no voice to choose. */
static void text_vectors(void)
{
    oo_channel_aux *aux = (oo_channel_aux *)calloc(1, sizeof *aux);
    oo_symbol *input = (oo_symbol *)malloc(OO_SYMBOL_SIZE);
    oo_text_queue *q = (oo_text_queue *)malloc(sizeof *q);
    int32_t voice = -1, k;
    void *lang = NULL, *lang700 = NULL;
    oo_voice_header *header = NULL;
    if (!aux || !input || !q) exit(2);
    oo_texts_init(input, aux, &voice, &lang, &lang700, &header);
    oo_text_queue_init(q, aux, &voice, &lang, &lang700, &header);
    mix_symbol(input);
    for (k = 0; k < 13; ++k) mix_symbol(q->stage[k]);
    q->stage[3]->cur += 5;
    q->stage[9]->end += 7;
    oo_text_queue_reset(q);
    for (k = 0; k < 13; ++k) mix_symbol(q->stage[k]);
    mix(input->params, 20 * sizeof(int32_t));
    oo_symbol_destroy(input);
    oo_text_queue_destroy(q);
    free(input);
    free(q);
    free(aux);
}

/* The list's queue operations on random sequences, and the rule
 * interpreter's helpers on random input: what is read and returned. */
static void list_vectors(long rounds)
{
    static uint16_t keys[64], str[32], rule[128];
    static oo_sym syms[64];
    long r;
    int32_t k, i;
    for (r = 0; r < rounds; ++r) {
        oo_list l;
        uint8_t in[16], out[16];
        int32_t n, v;
        oo_rule_parts parts;
        const uint32_t initial = 1 + (uint32_t)(rnd() % 4); /* one draw per statement */
        const int32_t per_item = 1 + (int32_t)(rnd() % 5), size = 1 + (int32_t)(rnd() % 12);
        oo_list_init(&l, initial, per_item, size);
        for (k = 0; k < 200; ++k) {
            const uint32_t op = (uint32_t)(rnd() % 20);
            uint8_t got = 0;
            if (op < 9) {
                for (i = 0; i < 16; ++i) in[i] = (uint8_t)rnd();
                oo_list_push(&l, in);
                continue;
            }
            memset(out, 0, sizeof out);
            if (op < 14) got = oo_list_get(&l, out);
            else if (op < 18) got = oo_list_peek(&l, out);
            else got = oo_list_advance(&l);
            mix(&got, 1);
            mix(out, sizeof out);
            mix(&l.busy, 4);
            mix(&l.count, 4);
        }
        oo_list_destroy(&l);

        n = (int32_t)(rnd() % 66) - 2;
        keys[0] = (uint16_t)(rnd() % 100);
        for (i = 1; i < 64; ++i) keys[i] = (uint16_t)(keys[i - 1] + rnd() % 50);
        v = oo_key_search(keys, (uint16_t)(rnd() % 3000), n);
        mix(&v, 4);

        for (i = 0; i < 64; ++i) {
            syms[i].code2 = (uint16_t)('a' + rnd() % 2);
            syms[i].flags = (uint16_t)rnd();
        }
        /* a string between two zeros: matched forwards from its first
         * character or backwards from its last, as the callers do */
        str[0] = 0;
        for (i = 1; i <= 6; ++i) str[i] = rnd() % 4 == 0 ? 32 : (uint16_t)('a' + rnd() % 2);
        str[7] = 0;
        v = r % 2 ? oo_sym_match(&syms[20], str + 1, 1) : oo_sym_match(&syms[40], str + 6, -1);
        mix(&v, 4);

        n = 0;
        for (i = 0; i < 2; ++i) {
            const int32_t m = (int32_t)(rnd() % 6), c = (int32_t)(rnd() % 8);
            for (k = 0; k < m; ++k) rule[n++] = (uint16_t)(rnd() % 0xE800);
            rule[n++] = (uint16_t)(0xE800 + c);
            for (k = 0; k < c; ++k) rule[n++] = (uint16_t)rnd();
        }
        rule[n] = 0xE800;
        if (oo_rule_split(rule, &parts)) {
            int32_t o[6];
            o[0] = parts.n1;
            o[1] = (int32_t)(parts.part1 - rule);
            o[2] = (int32_t)(parts.after1 - rule);
            o[3] = parts.n2;
            o[4] = (int32_t)(parts.part2 - rule);
            o[5] = (int32_t)(parts.after2 - rule);
            mix(o, sizeof o);
        }
    }
}

/* The text classes' methods on random symbols: a rule table whose first
 * index gives classes, character tables, the four classes. What is
 * hashed: results, cursors as places in the arrays, the symbols written. */
static void class_vectors(long rounds)
{
    static const uint16_t codes[20] = {0xE720, 0xE721, 0xE723, 0xE724, 0xE72A, 0xE72B, 0xE72E,
                                       0xE72F, 0xE73A, 0xE73C, 0xE73F, 0xE75E, 0xE77E, 0xE730,
                                       'k',    'Q',    'a',    'B',    '1',    0x0135};
    static const uint16_t flag_set[16] = {0x01,  0x02,  0x04,  0x08,  0x20,  0x40,  0x80,   0x100,
                                          0x200, 0x400, 0x800, 0x850, 0x780, 0x2,   0x8000, 0xC000};
    static uint16_t data[200], keys[4];
    static uint32_t offsets[4];
    static uint8_t entries[4][6 * 40];
    static oo_language_data lang;
    static int32_t params[20];
    long r;
    int32_t k, i;
    for (r = 0; r < rounds; ++r) {
        oo_symbol o, from;
        oo_rule_table rules;
        oo_buffer b14, b18, f14, f18;
        void *lang_p = &lang, *chars_p = lang.chars;
        oo_sym *c;
        int32_t v[4], at = 0;

        /* the rule table: four classes, each a 0, strings, an empty one */
        memset(&rules, 0, sizeof rules);
        for (k = 0; k < 4; ++k) {
            const int32_t strings = (int32_t)(rnd() % 3);
            keys[k] = codes[(k * 5 + r) % 20];
            offsets[k] = (uint32_t)(2 * at);
            data[at++] = 0;
            for (i = 0; i < strings; ++i) {
                const int32_t len = 1 + (int32_t)(rnd() % 3);
                int32_t j;
                for (j = 0; j < len; ++j) data[at++] = (uint16_t)(rnd() % 4 == 0 ? 32 : 'a' + rnd() % 3);
                data[at++] = 0;
            }
            data[at++] = 0;
        }
        while (at < 200) data[at++] = 0;
        rules.f00 = (int32_t)(rnd() % 2 ? 0x10000u : 0u);
        rules.count0 = 4;
        rules.keys0 = (const uint8_t *)keys;
        rules.words0 = (const uint8_t *)offsets;
        rules.after0 = (const uint8_t *)data;

        /* character tables: sorted characters with mapped codes and flags */
        for (k = 0; k < 4; ++k) {
            uint16_t ch = (uint16_t)(rnd() % 8);
            const uint32_t n = 5 + (uint32_t)(rnd() % 35);
            uint32_t e;
            for (e = 0; e < n; ++e) {
                const uint16_t mapped = (uint16_t)('a' + rnd() % 3), fl = (uint16_t)rnd();
                ch = (uint16_t)(ch + 1 + rnd() % 12);
                entries[k][6 * e] = (uint8_t)ch;
                entries[k][6 * e + 1] = (uint8_t)(ch >> 8);
                entries[k][6 * e + 2] = (uint8_t)mapped;
                entries[k][6 * e + 3] = (uint8_t)(mapped >> 8);
                entries[k][6 * e + 4] = (uint8_t)fl;
                entries[k][6 * e + 5] = (uint8_t)(fl >> 8);
            }
            lang.chars[k].f00 = (uint16_t)(rnd() % 3);
            lang.chars[k].count = n;
            lang.chars[k].entries = entries[k];
        }
        params[2] = (int32_t)(rnd() % 32);
        params[3] = (int32_t)(rnd() % 9);
        params[19] = (int32_t)(rnd() % 3) - 1;

        /* two objects of random classes, 48 symbols between boundaries */
        for (k = 0; k < 2; ++k) {
            oo_symbol *s = k ? &from : &o;
            oo_buffer *a = k ? &f14 : &b14, *bb = k ? &f18 : &b18;
            const int32_t cls = 1 + (int32_t)(rnd() % 4);
            memset(s, 0, sizeof *s);
            oo_buffer_init(a, 256, 20);
            oo_buffer_init(bb, 256, 8);
            s->vtable = oo_global_vtable(cls);
            s->kind = cls == 1 ? 0 : cls == 3 ? 1 : cls == 4 ? 2 : 3;
            s->buf14 = a;
            s->buf18 = bb;
            s->syms = (oo_sym *)oo_buffer_reserve(a, 256);
            s->data18 = oo_buffer_reserve(bb, 256);
            memset(s->syms, 0, 256 * sizeof(oo_sym));
            for (i = 0; i < 48; ++i) {
                oo_sym *y = &s->syms[i];
                if (i < 2 || i >= 46) {
                    oo_sym_boundary(y);
                    continue;
                }
                y->code2 = (uint16_t)(rnd() % 6 == 0 ? 32 : rnd() % 8 == 0 ? 10 : 'a' + rnd() % 3);
                y->flags = rnd() % 5 == 0 ? 0 : flag_set[rnd() % 16];
                y->f0C = (uint16_t)rnd();
                y->f10 = (uint16_t)rnd();
            }
            s->cur = s->syms + 2 + rnd() % 40;
            s->end = s->syms + 2 + rnd() % 20;
            s->f58 = s->syms + rnd() % 48;
            s->f5C = s->syms + rnd() % 48;
            s->rules = &rules;
            s->params = cls == 1 ? params : NULL;
            s->lang = &lang_p;
            s->lang700 = &chars_p;
            s->letter = (uint16_t)('a' + rnd() % 3);
        }

        /* the methods */
        for (k = 0; k < 6; ++k) {
            const uint32_t code = codes[rnd() % 20];
            const int32_t step = rnd() % 3 == 0 ? -1 : 1;
            c = o.syms + 2 + rnd() % 44;
            v[0] = oo_symbol_match(&o, &c, code, step);
            v[1] = (int32_t)(c - o.syms);
            v[2] = oo_symbol_at_flagless(&o);
            v[3] = o.letter;
            mix(v, sizeof v);
        }
        {
            static const uint8_t text[8] = {'a', 10, 'b', ' ', 200, 'c', 7, 'a'};
            const uint32_t key = (uint32_t)rnd(); /* one draw per statement */
            const uint32_t count = 1 + (uint32_t)(rnd() % 8);
            v[0] = oo_symbol_add_chars(&o, text, key, 1, 2, 3, count);
            oo_symbol_terminate(&o, 4, 5);
            oo_symbol_take(&o, &from);
            oo_symbol_take(&o, &from);
            v[1] = oo_symbol_room(&o, (int32_t)(rnd() % 400));
            v[2] = (int32_t)(o.end - o.syms);
            v[3] = (int32_t)(o.cur - o.syms);
            mix(v, sizeof v);
            for (i = 0; i < v[2] + 2; ++i) {
                mix(&o.syms[i].code, 6);
                mix(&o.syms[i].voice_key, 12);
            }
            if (o.vtable == oo_global_vtable(1)) {
                v[0] = oo_symbol_skim(&o, (int32_t)(rnd() % 2));
                mix(v, 4);
            }
        }
        oo_buffer_release(&b14);
        oo_buffer_release(&b18);
        oo_buffer_release(&f14);
        oo_buffer_release(&f18);
    }
}

/* ---- the rule interpreter, the stages and the queue's pump ---- */

static const uint16_t g_valpha[9] = {0, 10, 32, '0', '1', '2', 'a', 'b', 'c'};
static const uint16_t g_vclass[6] = {0xE720, 0xE723, 0xE730, 0xE72A, 0xE75E, 0xE7FF};

static uint16_t vrule_elem(void) { return rnd() % 5 == 0 ? g_vclass[rnd() % 6] : g_valpha[1 + rnd() % 8]; }

/* A list of one to three rules, then 0xE7FF (as in tests/unit/orig_compare.c). */
static void vrule_list(uint16_t *data, uint32_t *at)
{
    const uint32_t rules = 1 + (uint32_t)(rnd() % 3);
    uint32_t r, j, n;
    for (r = 0; r < rules; ++r) {
        n = (uint32_t)(rnd() % 3);
        for (j = 0; j < n; ++j) data[(*at)++] = vrule_elem();
        if (n && data[*at - n] == 0xE7FF) data[*at - n] = 0xE720;
        n = (uint32_t)(rnd() % 3);
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = vrule_elem();
        n = (uint32_t)(rnd() % 3);
        for (j = 0; j < n; ++j) data[(*at)++] = vrule_elem();
        n = rnd() % 6 == 0 ? 0 : 1 + (uint32_t)(rnd() % 2); /* deleting rarely, so that some text gets through */
        data[(*at)++] = (uint16_t)(0xE800 + n);
        for (j = 0; j < n; ++j) data[(*at)++] = g_valpha[1 + rnd() % 8];
    }
    if (rnd() % 4) { /* a last rule without context, as the language files end their lists */
        data[(*at)++] = 0xE800;
        data[(*at)++] = 0xE801;
        data[(*at)++] = g_valpha[3 + rnd() % 6];
    }
    data[(*at)++] = 0xE7FF;
}

/* Rule tables in static storage: the class index (four classes of
 * strings), the one-symbol and two-symbol indexes and their lists. */
#define VRULE_TABLES 11
#define VRULE_WORDS 3000
static uint16_t g_vr_data[VRULE_TABLES][3][VRULE_WORDS], g_vr_keys[VRULE_TABLES][3][9];
static uint32_t g_vr_words[VRULE_TABLES][3][81];
static void vrule_table(oo_rule_table *t, int slot)
{
    int32_t k, which;
    uint32_t at = 0;
    memset(t, 0, sizeof *t);
    for (k = 0; k < 4; ++k) {
        const int32_t strings = (int32_t)(rnd() % 3);
        int32_t i;
        g_vr_keys[slot][0][k] = g_vclass[k];
        g_vr_words[slot][0][k] = 2 * at;
        g_vr_data[slot][0][at++] = 0;
        for (i = 0; i < strings; ++i) {
            const int32_t len = 1 + (int32_t)(rnd() % 3);
            int32_t j;
            for (j = 0; j < len; ++j) g_vr_data[slot][0][at++] = rnd() % 4 == 0 ? 32 : g_valpha[6 + rnd() % 3];
            g_vr_data[slot][0][at++] = 0;
        }
        g_vr_data[slot][0][at++] = 0;
    }
    t->f00 = rnd() % 2 ? 0x10000 : 0;
    t->count0 = 4;
    t->keys0 = (const uint8_t *)g_vr_keys[slot][0];
    t->words0 = (const uint8_t *)g_vr_words[slot][0];
    t->after0 = (const uint8_t *)g_vr_data[slot][0];
    for (which = 1; which <= 2; ++which) {
        uint32_t n = 0, i, count;
        at = 0;
        for (i = 0; i < 9; ++i)
            if (rnd() % 3) g_vr_keys[slot][which][n++] = g_valpha[i];
        count = which == 1 ? n : n * n;
        for (i = 0; i < count; ++i) {
            uint32_t *w = &g_vr_words[slot][which][i];
            if (rnd() % 5 == 0) {
                *w = 0xFFFFFFFFu;
            } else if ((i && rnd() % 4 == 0) || at > VRULE_WORDS - 40) {
                *w = i ? w[-1] : 0xFFFFFFFFu;
            } else {
                *w = 2 * at;
                vrule_list(g_vr_data[slot][which], &at);
            }
        }
        if (which == 1) {
            t->count1 = (int32_t)n;
            t->keys1 = (const uint8_t *)g_vr_keys[slot][1];
            t->words1 = (const uint8_t *)g_vr_words[slot][1];
            t->part[3] = (const uint8_t *)g_vr_data[slot][1];
        } else {
            t->count2 = (int32_t)n;
            t->keys2 = (const uint8_t *)g_vr_keys[slot][2];
            t->words2 = (const uint8_t *)g_vr_words[slot][2];
            t->part[4] = (const uint8_t *)g_vr_data[slot][2];
        }
    }
}

/* Character tables for the four classes, an entry more than they hold
 * (skimming reads the one after DFGR's). */
static uint8_t g_vr_entries[4][6 * 41];
static void vchar_tables(oo_language_data *lang)
{
    int32_t k;
    for (k = 0; k < 4; ++k) {
        uint16_t ch = (uint16_t)(rnd() % 8);
        const uint32_t n = 5 + (uint32_t)(rnd() % 35);
        uint32_t e;
        memset(g_vr_entries[k], 0, sizeof g_vr_entries[k]);
        for (e = 0; e < n; ++e) {
            const uint16_t mapped = rnd() % 3 == 0 ? 32 : (uint16_t)('a' + rnd() % 3), fl = (uint16_t)rnd();
            ch = (uint16_t)(ch + 1 + rnd() % 12);
            if (e == n / 2 && ch < 32) ch = 32;
            g_vr_entries[k][6 * e] = (uint8_t)ch;
            g_vr_entries[k][6 * e + 1] = (uint8_t)(ch >> 8);
            g_vr_entries[k][6 * e + 2] = (uint8_t)mapped;
            g_vr_entries[k][6 * e + 3] = (uint8_t)(mapped >> 8);
            g_vr_entries[k][6 * e + 4] = (uint8_t)fl;
            g_vr_entries[k][6 * e + 5] = (uint8_t)(fl >> 8);
        }
        lang->chars[k].f00 = (uint16_t)(rnd() % 3);
        lang->chars[k].count = n;
        lang->chars[k].entries = g_vr_entries[k];
    }
}

/* Parameter limits as the engine's for the skim level, others wide. */
static void vparam_limits(oo_channel_aux *aux)
{
    int32_t k;
    for (k = 0; k < 20; ++k) {
        aux->descs[k].min = -50;
        aux->descs[k].max = 450;
    }
    aux->descs[3].min = 0;
    aux->descs[3].max = 8;
}

/* A text object for the vectors: its buffers filled with a pattern first,
 * 48 symbols between boundaries, parameters and queued changes for TEXTS. */
typedef struct vobj {
    oo_symbol o;
    oo_buffer b14, b18;
    oo_list list;
} vobj;
static void vobject(vobj *v, int32_t cls, oo_rule_table *rules, void **lang_p, void **chars_p, int32_t *params,
                    oo_channel_aux *aux)
{
    oo_symbol *s = &v->o;
    int32_t i;
    memset(s, 0, sizeof *s);
    oo_buffer_init(&v->b14, 256, 20);
    oo_buffer_init(&v->b18, 256, 8);
    s->vtable = oo_global_vtable(cls);
    s->kind = cls == 1 ? 0 : cls == 3 ? 1 : cls == 4 ? 2 : 3;
    s->buf14 = &v->b14;
    s->buf18 = &v->b18;
    s->syms = (oo_sym *)oo_buffer_reserve(&v->b14, 256);
    s->data18 = oo_buffer_reserve(&v->b18, 256);
    for (i = 0; i < 256; ++i) {
        memset(&s->syms[i], 0, sizeof(oo_sym));
        s->syms[i].code2 = 32;
        s->syms[i].flags = 0x80;
    }
    memset(s->data18, 0, 256 * 8);
    for (i = 0; i < 48; ++i) {
        oo_sym *y = &s->syms[i];
        if (i < 2 || i >= 46) {
            oo_sym_boundary(y);
            continue;
        }
        y->code = (uint16_t)('a' + rnd() % 26);
        y->code2 = g_valpha[rnd() % 9];
        y->flags = (uint16_t)(rnd() % 5 == 0 ? 0 : rnd() % 4 == 0 ? (rnd() % 2 ? 0x1000 : 0x8000) : 0x80 << (rnd() % 3));
        if (rnd() % 10 == 0) y->flags |= 0x4000;
        if (rnd() % 12 == 0) y->code2 = (uint16_t)"()*+-,"[rnd() % 6];
        y->voice_key = (uint32_t)rnd();
        y->f0C = rnd() % 3 == 0 ? '|' : g_valpha[rnd() % 9];
        y->f0E = (uint16_t)(rnd() % 4 == 0 ? rnd() & 0x0F0F : 0);
        y->f10 = (uint16_t)(rnd() % 5 == 0 ? rnd() % 3 : 0);
        y->f12 = 32;
    }
    s->f58 = s->syms + 2 + rnd() % 12;
    s->cur = s->f58 + rnd() % 12;
    s->f5C = s->syms + 2 + rnd() % 30;
    s->end = s->syms + 2 + rnd() % 20;
    s->pending = (int32_t)(rnd() % 30);
    s->reserved = (int32_t)(rnd() % 40);
    s->rules = rules;
    s->lang = lang_p;
    s->lang700 = chars_p;
    s->letter = 45;
    s->space = 32;
    s->voice_key = (uint32_t)rnd();
    s->held_count = (uint16_t)(rnd() % 4);
    s->held_flags = (uint16_t)(rnd() % 4);
    s->acc_flags = (uint16_t)(rnd() % 2 ? 0 : rnd());
    s->acc_count = (uint16_t)(rnd() % 9);
    oo_list_init(&v->list, 3, 4, 8);
    if (cls == 1) {
        const int32_t n = (int32_t)(rnd() % 12);
        s->params = params;
        s->aux = aux;
        s->list = &v->list;
        for (i = 0; i < n; ++i) {
            int32_t pair[2];
            pair[0] = (int32_t)(rnd() % 22);
            pair[1] = (int32_t)(rnd() % 700) - 100;
            oo_list_push(&v->list, pair);
        }
    }
}

static void vobject_free(vobj *v)
{
    oo_list_destroy(&v->list);
    oo_buffer_release(&v->b14);
    oo_buffer_release(&v->b18);
}

/* The symbols an object holds up to its end (from the third), as values. */
static void mix_syms(const oo_symbol *o)
{
    const oo_sym *p;
    int32_t n = 0;
    for (p = o->syms + 2; p < o->end && n < 256; ++p, ++n) {
        mix(&p->code2, 4);
        mix(&p->voice_key, 4);
        mix(&p->f0C, 8);
    }
    mix(&n, 4);
}

static void rule_vectors(long rounds)
{
    static oo_language_data lang;
    static oo_rule_table tables[2];
    static int32_t params[20];
    static oo_channel_aux aux;
    long r;
    for (r = 0; r < rounds; ++r) {
        vobj a, b;
        void *lang_p = &lang, *chars_p = lang.chars;
        int32_t v[4], k, cls1, cls2;
        const int32_t kind = (int32_t)(r % 8), flags = (int32_t)(rnd() % 2 ? 0x101 : rnd() % 2 ? 0x201 : rnd() % 8);
        vrule_table(&tables[0], 0);
        vrule_table(&tables[1], 1);
        vchar_tables(&lang);
        vparam_limits(&aux);
        for (k = 0; k < 20; ++k) params[k] = (int32_t)(rnd() % 3);
        params[3] = (int32_t)(rnd() % 9);
        params[19] = (int32_t)(rnd() % 3) - 1;
        cls1 = kind == 2 ? 1 : kind == 3 ? 2 : kind == 4 || kind == 5 ? 3 : 1 + (int32_t)(rnd() % 4);
        cls2 = kind == 2 ? 2 : kind == 3 ? 1 : kind == 4 || kind == 5 ? 4 : 1 + (int32_t)(rnd() % 4);
        vobject(&a, cls1, &tables[0], &lang_p, &chars_p, params, &aux);
        vobject(&b, cls2, &tables[1], &lang_p, &chars_p, params, &aux);
        switch (kind) {
        case 0:
        case 1: v[0] = (uint16_t)oo_rules_run(&a.o, &b.o, (uint32_t)(rnd() % 30), flags); break;
        case 2: oo_rules_words(&a.o, &b.o, flags); break;
        case 3:
            a.o.pending = (int32_t)(rnd() % 10);
            b.o.f5C = b.o.syms + 2 + rnd() % 10;
            b.o.end = b.o.f5C + rnd() % 15;
            oo_rules_word_classes(&a.o, &b.o);
            break;
        case 4: oo_rules_marks(&a.o, &b.o); break;
        case 5:
            b.o.pending = (int32_t)(rnd() % 10);
            oo_rules_stress_from(&a.o, &b.o);
            break;
        case 6: oo_rules_stage(&a.o, &b.o, flags); break;
        default: {
            uint8_t done = 0;
            if (a.o.kind == 0) {
                v[1] = oo_text_scan_input(&a.o, &done);
                v[2] = done;
                mix(&v[1], 8);
            }
            oo_rules_stage_input(&a.o, &b.o, (uint32_t)(rnd() % 30), flags);
            break;
        }
        }
        if (kind <= 1) mix(&v[0], 4);
        v[0] = (int32_t)(a.o.cur - a.o.syms);
        v[1] = (int32_t)(b.o.end - b.o.syms);
        v[2] = a.o.pending;
        v[3] = b.o.pending;
        mix(v, sizeof v);
        mix(&b.o.reserved, 4);
        mix(&b.o.acc_flags, 4);
        mix_syms(&a.o);
        mix_syms(&b.o);
        mix(params, sizeof params);
        if (b.o.kind != 2) {
            v[0] = (int32_t)(b.o.f5C - b.o.syms);
            v[1] = (int32_t)(a.o.f58 - a.o.syms);
            mix(v, 8);
        }
        vobject_free(&a);
        vobject_free(&b);
    }
}

/* The queue at work: a channel's text side built (no voice to choose),
 * language data and a voice header with random rule tables, a few words
 * in the input stage, pumped until nothing waits; the phonemes it gives. */
static long pump_vectors(long rounds)
{
    long units_out = 0;
    static oo_language_data lang;
    static oo_voice_header header;
    long r;
    for (r = 0; r < rounds; ++r) {
        oo_channel_aux *aux = (oo_channel_aux *)calloc(1, sizeof *aux);
        oo_text_queue *q = (oo_text_queue *)malloc(sizeof *q);
        int32_t voice = -1, k, i, left;
        void *lang_p = NULL, *chars_p = NULL;
        oo_voice_header *header_p = NULL;
        oo_list units;
        uint8_t text[16];
        const int32_t n = 4 + (int32_t)(rnd() % 12);
        if (!aux || !q) exit(2);
        vparam_limits(aux);
        oo_text_queue_init(q, aux, &voice, &lang_p, &chars_p, &header_p);
        for (k = 0; k < 9; ++k) vrule_table(&lang.rules[k], k);
        vrule_table(&header.stva, 9);
        vrule_table(&header.stvp, 10);
        vchar_tables(&lang);
        lang_p = &lang;
        chars_p = lang.chars;
        header_p = &header;
        for (k = 0; k < 13; ++k) { /* a pattern where nothing was written */
            oo_symbol *s = q->stage[k];
            for (i = 2; i < 256; ++i) {
                memset(&s->syms[i], 0, sizeof(oo_sym));
                s->syms[i].code2 = 32;
                s->syms[i].flags = 0x80;
            }
            memset(s->data18, 0, 256 * 8);
            s->cur = s->end = s->syms + 2;
        }
        for (i = 0; i < n; ++i) text[i] = (uint8_t)(rnd() % 5 == 0 ? ' ' : rnd() % 9 == 0 ? '.' : 'a' + rnd() % 3);
        oo_symbol_add_chars(q->stage[0], text, 0, 0, 0, 0, (uint32_t)n);
        oo_symbol_terminate(q->stage[0], 0, 0);
        q->pending = q->stage[0]->pending;
        oo_list_init(&units, 2, 16, sizeof(oo_sym));
        for (k = 0, left = 1; k < 8 && left; ++k) {
            oo_sym out;
            left = oo_text_queue_pump(q, &units);
            mix(&left, 4);
            mix(&q->f04, 1);
            while (oo_list_get(&units, &out)) {
                ++units_out;
                mix(&out.code2, 4);
                mix(&out.f0C, 8);
            }
        }
        oo_list_destroy(&units);
        oo_text_queue_destroy(q);
        free(q);
        free(aux);
    }
    return units_out;
}

/* ---- the text API ---- */

/* The channel table and the services the API uses, for one channel. */
static struct oo_channel *g_vchannel;
/* The channel table (only channel 0 used) and the engine's globals. */
static struct oo_channel *g_vchannels[33];
static uint32_t g_vopen, g_vlimit;
static uint8_t g_vrunning;
struct oo_channel **oo_global_channels(void)
{
    g_vchannels[0] = g_vchannel;
    return g_vchannels;
}
uint32_t *oo_global_open_channels(void) { return &g_vopen; }
uint32_t *oo_global_channel_limit(void) { return &g_vlimit; }
uint8_t *oo_global_engine_running(void) { return &g_vrunning; }
static oo_install_desc g_install_desc_rec;
struct oo_install_desc *oo_global_install_desc(void) { return &g_install_desc_rec; }
void oo_global_version(uint16_t *major, uint16_t *minor)
{
    *major = 3;
    *minor = 6;
}
const struct oo_product *oo_global_default_product(void)
{
    static oo_product p;
    return &p;
}
void oo_plat_module_path(void *module, uint16_t path[260])
{
    (void)module;
    path[0] = 0;
}
void oo_plat_short_path(uint16_t path[260]) { (void)path; }
uint8_t oo_plat_product_read(void *module, struct oo_product *product)
{
    (void)module;
    (void)product;
    return 0;
}
void oo_plat_licence_reset(void) {}
/* the engine's start, the languages, Orpheus.dll, and the configuration
 * program: what they give is chosen, what they are asked is counted */
static int32_t g_vstart, g_vlaunches;
static uint8_t g_vno_dll, g_vhost, g_vwindow, g_vlang_records[2 * 140];
static uint32_t g_vexit;
int32_t oo_engine_start(void) { return g_vstart; }
const void *oo_global_languages(void) { return g_vlang_records; }
uint8_t *oo_global_without_orpheus_dll(void) { return &g_vno_dll; }
static int32_t g_vspeech = 1;
int32_t oo_global_speech_on(void) { return g_vspeech; }
int32_t oo_global_rate(void) { return 22050; }
/* The pump (src/engine/pump.c) needs functions that are still the
 * original's; here it only counts. TTSPTS calls it. */
static int32_t g_vpumps;
int oo_channel_pump(struct oo_channel *ch)
{
    (void)ch;
    return ++g_vpumps;
}
/* The rest of an utterance's preparation (still the original's) and the
 * block functions (src/engine/block.c and pump.c need more of it). */
void oo_channel_clear_block(oo_channel *ch) { (void)ch; }
void oo_channel_queue_events(oo_channel *ch, oo_synth *s)
{
    (void)ch;
    (void)s;
}
void oo_channel_select_mode(oo_channel *ch, oo_synth *s)
{
    (void)ch;
    (void)s;
}
void oo_channel_synth_block(oo_channel *ch, oo_synth *s, int32_t *count)
{
    (void)ch;
    (void)s;
    *count = 0;
}
uint8_t oo_plat_config_is_host(void) { return g_vhost; }
uint8_t oo_plat_config_raise(void) { return g_vwindow; }
void oo_plat_config_run(const char *option, uint32_t *exit_code)
{
    int32_t h = 0;
    while (*option) h = h * 31 + *option++;
    g_vlaunches = g_vlaunches * 7 + h;
    *exit_code = g_vexit;
}
void *oo_global_engine_lock(void) { return NULL; }

/* The exports still the original's: each gives a number from its
 * arguments' values, so that what the wrappers pass is hashed. */

/* The SDK's callback for TTS_SetAudioMethod's. */
static uint32_t OO_STDCALL vsdk_callback(int16_t *pcm, uint32_t n, oo_mark *marks, uint32_t nmarks)
{
    (void)pcm;
    (void)marks;
    return 77 + n * 3 + nmarks;
}
uint8_t oo_plat_semaphore_wait(void *semaphore, uint32_t ms)
{
    (void)semaphore;
    (void)ms;
    return 1;
}
int32_t oo_plat_semaphore_release(void *semaphore)
{
    (void)semaphore;
    return 1;
}
void oo_plat_engine_post(uint32_t message, uint32_t wparam)
{
    (void)message;
    (void)wparam;
}
void oo_plat_engine_signal(void) {}
void oo_plat_exchange(volatile int32_t *target, int32_t value) { *target = value; }
void oo_plat_sleep(uint32_t ms) { (void)ms; }
uint8_t oo_plat_debugger_seen(void) { return 0; }
void oo_plat_refuse_debugger(int32_t variant) { (void)variant; }
/* closing: what the engine's stop does is counted */
static int32_t g_vstops;
uint8_t oo_plat_device_library_load(int32_t kind)
{
    (void)kind;
    return 0; /* no device: TTSOpen's channel 0 gets 2 */
}
void oo_plat_device_library_error(void) {}
uint8_t oo_plat_device_library_bind(void) { return 0; }
void oo_plat_device_library_unbind(void) {}
void oo_plat_device_library_free(void) { g_vstops += 1000; }
uint32_t oo_plat_device_version(void) { return 0; }

/* No files: a prompts file is never there, nothing is made or written, and
 * every value read is the default, as for a key a file does not have. */
uint8_t oo_plat_file_exists(const uint16_t *path)
{
    (void)path;
    return 0;
}
void oo_plat_profile_new(const uint16_t *path) { (void)path; }
void oo_plat_profile_done(const uint16_t *path) { (void)path; }
void oo_plat_profile_write(const uint16_t *section, const uint16_t *key, const uint16_t *value, const uint16_t *path)
{
    (void)section;
    (void)key;
    (void)value;
    (void)path;
}
uint32_t oo_plat_profile_read(const uint16_t *section, const uint16_t *key, const uint16_t *def, uint16_t *out,
                              uint32_t size, const uint16_t *path)
{
    uint32_t n = 0;
    (void)section;
    (void)key;
    (void)path;
    if (!size) return 0;
    while (def && def[n] && n + 1 < size) {
        out[n] = def[n];
        ++n;
    }
    out[n] = 0;
    return n;
}
uint32_t oo_plat_user_locale(void) { return 0x0809; /* English (United Kingdom) */ }
int32_t oo_plat_device_write(const int16_t *pcm, int32_t n, const oo_device_mark *marks, int32_t nmarks)
{
    (void)pcm;
    (void)n;
    (void)marks;
    (void)nmarks;
    return 0;
}
void oo_plat_engine_kill_timer(void) { g_vstops += 10; }
void oo_plat_engine_join(uint32_t ms) { g_vstops += (int32_t)ms; }
int32_t oo_plat_guarded(int32_t (*fn)(void *), void *arg, int32_t failed)
{
    (void)failed;
    return fn(arg);
}
uint32_t oo_plat_ticks(void) { return 1000; }

/* What the rest of lifecycle.c and sfx.c, linked with the lock, ask for;
 * the vectors do not call them. */
void *oo_plat_semaphore_new(void) { return NULL; }
int32_t oo_plat_device_open(int32_t rate)
{
    (void)rate;
    return 2;
}
void oo_plat_device_close(void) {}
static const uint16_t g_no_folder[1] = {0};
const uint16_t *oo_global_folder(void) { return g_no_folder; }
/* A folder of up to 12 entries for the languages' search; a .vcx file
 * found when g_vfind_any is set. Every pattern asked for is hashed. */
static uint16_t g_vdir_name[12][8];
static uint32_t g_vdir_attr[12];
static int g_nvdir, g_vdir_at, g_vfind_any;
void *oo_plat_find(const uint16_t *path, uint8_t *is_dir)
{
    size_t n = 0;
    while (path[n]) ++n;
    mix(path, 2 * n);
    *is_dir = 0;
    return g_vfind_any ? (void *)&g_vfind_any : OO_NO_HANDLE;
}
void oo_plat_find_close(void *find) { (void)find; }
void *oo_plat_find_first(const uint16_t *pattern, uint32_t *attributes, uint16_t name[260])
{
    size_t n = 0;
    while (pattern[n]) ++n;
    mix(pattern, 2 * n);
    if (!g_nvdir) return OO_NO_HANDLE;
    g_vdir_at = 0;
    *attributes = g_vdir_attr[0];
    memcpy(name, g_vdir_name[0], sizeof g_vdir_name[0]);
    return &g_vdir_at;
}
uint8_t oo_plat_find_next(void *find, uint32_t *attributes, uint16_t name[260])
{
    (void)find;
    if (++g_vdir_at >= g_nvdir) return 0;
    *attributes = g_vdir_attr[g_vdir_at];
    memcpy(name, g_vdir_name[g_vdir_at], sizeof g_vdir_name[0]);
    return 1;
}
uint8_t oo_plat_read(void *file, void *buf, uint32_t n, uint32_t *got)
{
    const int k = (int)((uint8_t(*)[16384])file - g_vfile);
    const uint32_t m = n < g_vsize[k] ? n : g_vsize[k];
    *got = 0;
    if (g_vfail[k] == 4) return 0;
    memcpy(buf, g_vfile[k], m);
    *got = m;
    return 1;
}
static uint16_t g_settings_folder[264] = {'S', ':', 0};
static oo_voice_list g_installed;
static oo_language_list g_language_list;
struct oo_language_list *oo_global_language_list(void) { return &g_language_list; }
static void *g_data_lock;
struct oo_voice_list *oo_global_installed_voices(void) { return &g_installed; }
void **oo_global_data_lock_slot(void) { return &g_data_lock; }
void *oo_plat_lock_new(void) { return NULL; }
void oo_plat_lock_delete(void *lock) { (void)lock; }
uint8_t oo_plat_all_voices(void) { return 1; }
void oo_plat_languages_ahead(const uint16_t *folder) { (void)folder; }
uint8_t oo_plat_exact_synthesis(void) { return 1; }
uint8_t oo_plat_keeps_voice_keys(void) { return 0; }
uint16_t *oo_global_settings_folder(void) { return g_settings_folder; }
/* written files: hashed, the bytes as written */
void *oo_plat_create(const uint16_t *path)
{
    size_t n = 0;
    while (path[n]) ++n;
    mix(path, 2 * n);
    return (void *)g_settings_folder;
}
uint8_t oo_plat_write(void *file, const void *buf, uint32_t n, uint32_t *written)
{
    (void)file;
    mix(buf, n);
    *written = n;
    return 1;
}
void oo_plat_delete(const uint16_t *path)
{
    size_t n = 0;
    while (path[n]) ++n;
    mix(path, 2 * n);
}
/* as platform/null.c */
uint8_t oo_plat_is_space(uint16_t c)
{
    return c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000;
}

/* Every stage's unwritten symbols a pattern, its cursors at the start. */
static void vpattern(oo_text_queue *q)
{
    int32_t k, i;
    for (k = 0; k < 13; ++k) {
        oo_symbol *s = q->stage[k];
        for (i = 2; i < 256; ++i) {
            memset(&s->syms[i], 0, sizeof(oo_sym));
            s->syms[i].code2 = 32;
            s->syms[i].flags = 0x80;
        }
        memset(s->data18, 0, 256 * 8);
        s->cur = s->end = s->syms + 2;
    }
}

/* A string up to its 0, as values; its length. */
static int32_t mix_text(const uint16_t *t)
{
    int32_t n = 0;
    if (!t) {
        mix(&n, 4);
        return 0;
    }
    while (t[n] && n < 4096) ++n;
    mix(t, (size_t)n * 2);
    mix(&n, 4);
    return n;
}

static long api_vectors(long rounds)
{
    long chars = 0;
    static oo_language_data lang;
    static oo_voice_header header;
    long r;
    int32_t k;
    {
        oo_tts_param p;
        memset(&p, 0, sizeof p);
        for (k = 0; k < 100; ++k) {
            uint16_t m;
            p.kind = k;
            m = oo_param_mask(&p);
            mix(&m, 2);
        }
    }
    for (r = 0; r < rounds; ++r) {
        oo_channel *ch = (oo_channel *)calloc(1, sizeof(oo_channel));
        oo_channel_aux *aux = (oo_channel_aux *)calloc(1, sizeof *aux);
        oo_synth *synth = (oo_synth *)calloc(1, sizeof(oo_synth));
        oo_text_queue *q1 = (oo_text_queue *)malloc(sizeof *q1), *q2 = (oo_text_queue *)malloc(sizeof *q2);
        oo_symbol *input = (oo_symbol *)malloc(OO_SYMBOL_SIZE);
        oo_list *changes = (oo_list *)malloc(sizeof(oo_list));
        int32_t voice = -1, i, v[4];
        void *lang_p = NULL, *chars_p = NULL;
        oo_voice_header *header_p = NULL;
        uint16_t text[24], *grammar = NULL, *phonemes = NULL, *prosody = NULL;
        oo_tts_param params[8];
        const uint32_t n = 4 + (uint32_t)(rnd() % 20), n_params = (uint32_t)(rnd() % 8);
        uint32_t at = 0, context, end;
        if (!ch || !aux || !synth || !q1 || !q2 || !input || !changes) exit(2);
        vparam_limits(aux);
        for (k = 0; k < 20; ++k) aux->params[k] = aux->descs[k].min + (int32_t)(rnd() % 3);
        oo_texts_init(input, aux, &voice, &lang_p, &chars_p, &header_p);
        oo_text_queue_init(q1, aux, &voice, &lang_p, &chars_p, &header_p);
        oo_text_queue_init(q2, aux, &voice, &lang_p, &chars_p, &header_p);
        for (k = 0; k < 9; ++k) vrule_table(&lang.rules[k], k);
        vrule_table(&header.stva, 9);
        vrule_table(&header.stvp, 10);
        vchar_tables(&lang);
        lang_p = &lang;
        chars_p = lang.chars;
        header_p = &header;
        vpattern(q1);
        vpattern(q2);
        /* without a voice list the constructors leave the voice keys as
         * they were, and the symbols written take them */
        input->voice_key = 0x10002;
        for (k = 0; k < 13; ++k) q1->stage[k]->voice_key = q2->stage[k]->voice_key = (uint32_t)(0x10000 + k);
        synth->changes = oo_list_init(changes, 10, 100, 8);
        ch->aux = aux;
        ch->input = input;
        ch->text = q1;
        ch->text2 = q2;
        ch->synth = synth;
        for (k = 0; k < 3; ++k) {
            ch->bufs[k] = oo_buffer_new(1024, 2);
            oo_buffer_reserve(ch->bufs[k], 1024);
        }
        g_vchannel = ch;
        for (i = 0; i < (int32_t)n; ++i)
            text[i] = (uint16_t)(rnd() % 5 == 0 ? ' ' : rnd() % 9 == 0 ? '.' : 'a' + rnd() % 3);
        for (i = 0; i < (int32_t)n_params; ++i) {
            const uint32_t kind = (uint32_t)(rnd() % 3 == 0 ? 20 + rnd() % 80 : rnd() % 20);
            at += (uint32_t)(rnd() % 3);
            params[i].text_index = at;
            params[i].phon_index = 0;
            params[i].kind = (int32_t)kind;
            params[i].value = (int32_t)(rnd() % 5);
        }
        context = rnd() % 2 ? 0 : (uint32_t)(rnd() % n);
        end = rnd() % 2 ? n : (uint32_t)(rnd() % (n + 1));

        v[0] = oo_tts_ttp(0, n_params, params, n, text, &grammar, &phonemes, &prosody);
        mix(&v[0], 4);
        mix_text(grammar);
        chars += mix_text(phonemes);
        mix_text(prosody);
        mix(aux->params, sizeof aux->params);

        v[1] = oo_tts_append_in_context(0, n_params, params, n, text, context, end);
        v[2] = (int32_t)(input->end - input->syms);
        v[3] = changes->busy;
        mix(v + 1, 12);
        mix_syms(input);
        mix(&input->held_count, 4);
        mix(&input->voice_key, 4);
        mix(&ch->queued_flag, 8);

        v[0] = oo_tts_speak_append(0);
        v[1] = q1->pending;
        v[2] = (int32_t)(q1->stage[0]->end - q1->stage[0]->syms);
        mix(v, 12);
        mix_syms(q1->stage[0]);
        v[0] = oo_tts_speak_append(1); /* no such channel */
        mix(v, 4);

        /* the other exports on the same channel */
        {
            int32_t values[20], status[2], got = 0, count = 0;
            oo_wave_format f;
            const oo_param_desc *descs = NULL;
            oo_voice_info *infos = NULL;
            ch->queued_flag = (int32_t)(rnd() % 2);
            ch->queued_mark = (int32_t)(rnd() % 100);
            ch->talking = (int32_t)(rnd() % 2);
            ch->audio_method = (int32_t)(rnd() % 3);
            v[0] = oo_tts_get_params(0, values);
            mix(v, 4);
            mix(values, sizeof values);
            v[0] = oo_tts_desc_params(0, &count, &descs);
            v[1] = count;
            v[2] = descs == aux->descs;
            mix(v, 12);
            v[0] = oo_tts_read_status(0, status);
            mix(v, 4);
            mix(status, 8);
            for (k = 0; k < 4; ++k) {
                const int32_t which = (int32_t)(rnd() % 24) - 2, value = (int32_t)(rnd() % 1200) - 100;
                v[0] = oo_tts_get_param_value(0, which, value, &got);
                v[1] = got;
                mix(v, 8);
            }
            v[0] = oo_tts_inject_params(0, n_params, params);
            mix(v, 4);
            mix(synth->param_values, sizeof synth->param_values);
            memset(&f, 0, sizeof f);
            v[0] = oo_tts_get_wave_format(0, &f);
            v[1] = oo_tts_set_wave_format(0, &f);
            f.tag = 2;
            v[2] = oo_tts_set_wave_format(0, &f);
            status[0] = (int32_t)(rnd() % 2);
            status[1] = (int32_t)(rnd() % 50);
            v[3] = oo_tts_set_status(0, status);
            mix(v, 16);
            mix(ch->device_status, sizeof ch->device_status);
            v[0] = oo_tts_get_voices(0, -1, &count, &infos);
            v[1] = count;
            v[2] = oo_tts_get_voices(0, 1, &count, &infos);
            v[3] = oo_tts_get_audio_method(0, &got);
            mix(v, 16);
            mix(&got, 4);

            /* the SDK's single-channel wrappers */
            v[0] = oo_sdk_open();
            { /* without a channel 0: closing is not for this channel's parts */
                struct oo_channel *keep = g_vchannel;
                g_vchannel = NULL;
                v[1] = oo_sdk_close();
                g_vchannel = keep;
            }
            v[2] = oo_sdk_version();
            v[3] = oo_sdk_config();
            mix(v, 16);
            v[0] = oo_sdk_dialog(1, 2, 0x20000, 4, 5);
            v[1] = oo_sdk_pts(n_params, params, n, text, 3, text);
            v[2] = oo_sdk_get_langs(&count, &infos);
            v[3] = oo_sdk_read_status(status);
            mix(v, 16);
            mix(status, 8);
            { /* units and prosody: the same refusals as TTSPTS, or no utterance */
                oo_position *units = NULL;
                uint32_t *durations = NULL;
                uint16_t *pitches = NULL;
                v[0] = oo_sdk_get_units(n_params, params, n, text, 3, text, &units);
                v[1] = oo_sdk_get_pros(n_params, params, n, text, 3, text, &durations, &pitches);
                v[2] = oo_sdk_get_units(n_params, params, 0, text, 3, text, &units);
                v[3] = (units != NULL) + 2 * (durations != NULL) + 4 * (pitches != NULL);
                mix(v, 16);
                if (durations && pitches && n) {
                    mix(durations, 4 * n);
                    mix(pitches, 2 * n);
                }
            }
            v[0] = oo_sdk_get_param_value(1, 9999, &got);
            v[1] = got;
            v[2] = oo_sdk_mute(5);
            v[3] = oo_sdk_set_audio_method(1, vsdk_callback);
            mix(v, 16);
            if (ch->callback) {
                oo_mark marks[2];
                int16_t pcm[4] = {0, 0, 0, 0};
                v[0] = (int32_t)ch->callback(0, pcm, 4, marks, 2);
                mix(v, 4);
            }
            v[0] = (int32_t)oo_sdk_audio_callback(0, NULL, 1, NULL, 0);
            mix(v, 4);

            /* the version, the languages and the configuration program */
            for (k = 0; k < 6; ++k) {
                oo_version_info info;
                int32_t lang_count = -1;
                const void *records = NULL;
                g_vstart = rnd() % 3 == 0 ? 14 : 0;
                g_vno_dll = (uint8_t)(rnd() % 2);
                g_install_desc_rec.evaluation = (uint8_t)(rnd() % 2);
                g_install_desc_rec.beta = (uint8_t)(rnd() % 2);
                g_vopen = (uint32_t)(rnd() % 2);
                memset(&info, 0x5A, sizeof info);
                v[0] = oo_tts_version(&info);
                v[1] = info.major | (int32_t)info.minor << 16;
                v[2] = (int32_t)info.flags;
                v[3] = oo_tts_get_langs(&lang_count, &records);
                mix(v, 16);
                v[0] = lang_count;
                v[1] = records == g_vlang_records;
                g_vhost = (uint8_t)(rnd() % 4 == 0);
                g_vwindow = (uint8_t)(rnd() % 4 == 0);
                g_vexit = rnd() % 3 == 0 ? 0 : (uint32_t)rnd();
                g_vlaunches = 0;
                v[2] = oo_tts_config();
                v[3] = oo_tts_dialog(1, 2, (uint32_t)rnd() & 0x3F0000u, 4, 5);
                mix(v, 16);
                mix(&g_vlaunches, 4);
            }

            /* characters as symbols through a character table (TTSPTS) */
            {
                uint8_t entries[6 * 12];
                oo_char_table t;
                oo_sym out[16];
                uint16_t chars[16];
                uint16_t c = 30;
                for (k = 0; k < 12; ++k) {
                    c = (uint16_t)(c + 1 + rnd() % 9);
                    entries[6 * k] = (uint8_t)c;
                    entries[6 * k + 1] = (uint8_t)(c >> 8);
                    entries[6 * k + 2] = (uint8_t)('a' + k);
                    entries[6 * k + 3] = 0;
                    entries[6 * k + 4] = (uint8_t)rnd();
                    entries[6 * k + 5] = (uint8_t)rnd();
                }
                t.f00 = 0;
                t.f02 = 0;
                t.count = 12;
                t.entries = entries;
                for (k = 0; k < 16; ++k) chars[k] = (uint16_t)(30 + rnd() % 100);
                memset(out, 0x5A, sizeof out);
                oo_syms_from_chars(&t, out, chars, (uint32_t)(rnd() % 17));
                mix(out, sizeof out);
            }

            /* start-up, and opening as far as it goes without making a channel */
            for (k = 0; k < 6; ++k) {
                uint32_t number = 0xDEAD;
                g_vstart = rnd() % 4 == 0 ? 8 : 0;
                g_vopen = rnd() % 4 == 0 ? 32 : 1;
                g_vspeech = rnd() % 3 == 0 ? 0 : 1;
                g_install_desc_rec.expired = (uint8_t)(rnd() % 3 == 0);
                g_vrunning = 0;
                v[0] = oo_tts_startup();
                v[1] = oo_tts_open(&number, 0, NULL); /* channel 0 is the test channel */
                v[2] = (int32_t)number;
                v[3] = (int32_t)g_vopen;
                mix(v, 16);
            }
            g_vspeech = 1;
            g_install_desc_rec.expired = 0;
            g_vstart = 0;

            /* the engine's stop, as the channels' count and its flag are */
            for (k = 0; k < 3; ++k) {
                g_vopen = (uint32_t)(rnd() % 2);
                g_vrunning = (uint8_t)(rnd() % 2);
                g_vstops = 0;
                v[0] = oo_engine_stop();
                v[1] = g_vstops;
                v[2] = g_vrunning;
                mix(v, 12);
            }
        }

        g_vchannel = NULL;
        for (k = 0; k < 3; ++k) oo_buffer_delete(ch->bufs[k]);
        oo_list_destroy(changes);
        oo_symbol_destroy(input);
        oo_text_queue_destroy(q1);
        oo_text_queue_destroy(q2);
        free(changes);
        free(input);
        free(q1);
        free(q2);
        free(synth);
        free(aux);
        free(ch);
    }
    return chars;
}

/* The runtime's malloc and realloc. During the buffer vectors they never
 * fail and are never written to, so that only the sizes asked for are
 * hashed. */
static uint8_t g_fake_block[16];
static int g_fake_alloc;
void *oo_plat_malloc(uint32_t size)
{
    if (g_fake_alloc) return g_fake_block;
    return malloc(size ? size : 1);
}
void *oo_plat_realloc(void *p, uint32_t size)
{
    if (g_fake_alloc) return g_fake_block;
    return realloc(p, size ? size : 1);
}

/* The formant synthesiser's functions on random objects and parameters,
 * at every precision control. Only values are hashed, not pointers. */
/* exact: the original's synthesis; 0, OpenOrpheus's improvements to it */
static void fsynth_vectors(long rounds, uint8_t exact)
{
    static oo_fsynth s;
    static oo_fsettings set;
    static double noise[OO_FS_MAX], src_out[OO_FS_MAX];
    static int32_t src_vals[600];
    static int16_t block_out[8192];
    static const int16_t g_shape[18] = {1, 2, 3, 4, 5, 7, 9, 11, 12, 14, 15, 16, 14, 13, 10, 7, 3, 0};
    static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
    long r;
    int32_t k, j;

    for (k = 0; k < 80; ++k) g_pulse[k] = (int16_t)rnd();
    for (k = 0; k < 2000; ++k) g_res_cos[k] = 2.0 - (double)k / 1000.0;
    for (k = 0; k < 100; ++k) {
        g_res_r[k] = 1.0 - (double)(k + 1) / 300.0;
        g_res_a2[k] = -g_res_r[k] * g_res_r[k];
    }
    for (k = 0; k < 47; ++k) set.w[k] = rnd_in(1, 4000);
    for (k = 0; k < OO_FS_NOISE; ++k) s.noise_table[k] = (double)rnd_in(-20000, 20000) / 3.0;
    s.settings = &set;
    s.exact = exact;
    oo_crt_srand(12345);
    for (r = 0; r < rounds; ++r) {
        int16_t p[15];
        uint8_t fc;
        int32_t b = rnd_in(0, 7);
        x87_set_pc(pcs[r % 3]);
        s.mode = rnd_in(0, 2);
        s.chunk_count = rnd_in(0, 60);
        for (j = 0; j < OO_FS_CHUNKS; ++j) {
            s.chunk_len[j] = rnd() % 8 ? 10 : rnd_in(0, 10);
            s.chunk_vals[0][j] = rnd_in(0, 16);
        }
        for (k = 0; k < 64; ++k) s.amp[k] = rnd_in(0, 33000);
        for (k = 0; k < 32; ++k) s.mix[k] = rnd_in(0, 0x4000);
        for (k = 0; k < 46; ++k) {
            s.bq[k].gain = (double)rnd_in(0, 20000) / 10000.0;
            s.bq[k].a1 = (double)rnd_in(-20000, 20000) / 10000.0;
            s.bq[k].a2 = (double)rnd_in(-10000, 10000) / 10000.0;
            s.bq[k].b1 = (double)rnd_in(-20000, 20000) / 10000.0;
            s.bq[k].b2 = (double)rnd_in(-10000, 10000) / 10000.0;
            s.bq[k].w1 = (double)rnd_in(-30000, 30000);
            s.bq[k].w2 = (double)rnd_in(-30000, 30000);
        }
        for (k = 0; k < 15; ++k) {
            p[k] = (int16_t)(k <= 3 ? rnd_in(150, 5000) : k <= 12 ? rnd_in(-3, 66) : k == 13 ? rnd_in(20, 700) : 3);
            s.threshold[k] = (int16_t)rnd_in(0, 8);
        }
        /* without the warp, the level correction unwarps F0 and F1, which
         * divides by zero for 2765 (the original too) */
        if (r % 3 == 0 && r % 4 == 0)
            for (k = 0; k < 2; ++k)
                if (p[k] == 2765) p[k] = 2766;
        s.high_count = rnd_in(0, 4);
        s.burst_len = rnd_in(0, 300);
        s.burst_pos = s.burst_len ? rnd_in(0, s.burst_len - 1) : 0;
        s.burst_value = rnd_in(-30000, 30000);
        oo_fs_set_params(&s, r % 2 ? &g_default_source : NULL, p, (uint8_t)(r % 4 != 0), (uint8_t)(r % 3 == 0));
        oo_fs_changes(&s, (uint8_t)(r % 5 == 0), (uint8_t)(r % 7 == 0), &fc);
        oo_fs_smooth(&s);
        oo_fs_noise(&s, noise, rnd_in(0, 600));
        for (k = 0; k < OO_FS_MAX; ++k) s.voice[k] = (double)rnd_in(-30000, 30000);
        if (exact) {
            s.breath_added = 50; /* must not count */
        } else {
            s.breath_added = rnd_in(-5, 100);
            set.w[7 + b] = rnd_in(-93, 0);
        }
        oo_fs_band_mix(&s, b, s.voice, noise);
        oo_fs_band_level(&s, b, s.band[b]);
        oo_fs_clear_filters(&s);
        mix(s.params, sizeof s.params);
        mix(s.prev_params, sizeof s.prev_params);
        mix(s.changed, sizeof s.changed);
        mix(&fc, 1);
        mix(&s.voicing, sizeof s.voicing);
        mix(&s.burst, 1);
        mix(&s.unvoiced, 3);
        mix(&s.pulse_len, sizeof(int32_t) * 2);
        mix(&s.source_1, sizeof s.source_1);
        mix(&s.source_2, sizeof s.source_2);
        mix(s.track, sizeof s.track);
        mix(noise, sizeof noise);
        mix(s.band[b], sizeof s.band[b]);
        mix(s.chunk_vals[2 + b], sizeof s.chunk_vals[2 + b]);
        for (k = 0; k < 46; ++k) {
            mix(&s.bq[k].w1, sizeof(double));
            mix(&s.bq[k].w2, sizeof(double));
        }

        /* the glottal source, with stable smoothing filters */
        set.w[0] = 22050;
        s.pulse = g_pulse;
        s.shape = g_shape;
        s.pulse_len = rnd_in(20, 80);
        s.pulse_end = rnd_in(1, s.pulse_len);
        s.f6A9C4 = 50;
        s.decim_phase = rnd_in(0, 3);
        s.chunk_count = rnd_in(0, 60);
        s.params[13] = (int16_t)rnd_in(60, 600);
        s.changed[13] = (int16_t)(r % 3 == 0);
        for (k = 0; k < OO_FS_CHUNKS; ++k) s.track[13][k] = (double)rnd_in(60, 600);
        for (k = 0; k < 4; ++k) {
            oo_biquad *f = &s.bq[k == 0 ? 45 : k];
            double a = (double)rnd_in(0, 9500) / 10000.0;
            memset(f, 0, sizeof *f);
            f->gain = 1.0 - a;
            f->a1 = a;
            f->w1 = f->w2 = (double)rnd_in(0, 9000);
        }
        oo_fs_pulse_reset(&s, 100.0, 200.0);
        {
            int32_t got = oo_fs_source(&s, src_out, src_vals);
            mix(&got, sizeof got);
            mix(src_out, sizeof(double) * (size_t)got);
        }
        mix(src_vals, sizeof src_vals);
        mix(s.chunk_len, sizeof s.chunk_len);
        mix(&s.chunk_count, sizeof s.chunk_count);
        mix(&s.phase, sizeof(double) * 4);
        mix(&s.pulse_pos, sizeof(int32_t) * 3);
        set.w[0] = rnd_in(1, 4000);

        /* the band networks */
        s.n = 0;
        for (j = 0; j < s.chunk_count; ++j) s.n += s.chunk_len[j];
        for (k = 0; k < 25 * 49; ++k) (&s.bw_table[0][0])[k] = rnd_in(-50, 900);
        for (b = 2; b < 10; ++b)
            for (j = 0; j < OO_FS_CHUNKS; ++j) s.chunk_vals[b][j] = rnd_in(0, 48);
        for (k = 0; k < 4; ++k)
            for (j = 0; j < OO_FS_CHUNKS; ++j) s.track[k][j] = (double)rnd_in(-100, 2200);
        for (j = 0; j < OO_FS_CHUNKS; ++j) s.track_extra[j] = 1900.0;
        for (k = 0; k < OO_FS_BANDS; ++k)
            for (j = 0; j < s.n; ++j) s.band[k][j] = (double)rnd_in(-30000, 30000);
        for (j = 0; j < s.n; ++j) s.noise[j] = (double)rnd_in(-30000, 30000);
        /* the cascade mixes bands again, and their mix indexes the bandwidth
         * rules: keep it in range as the engine's settings do */
        set.w[5] = rnd_in(0, 32);
        for (j = 0; j < OO_FS_CHUNKS; ++j) s.chunk_vals[0][j] = rnd_in(0, 16);
        s.f6AA08 = (double)rnd_in(0, 20000) / 10000.0;
        s.amp[2] = rnd_in(0, 30000);
        s.voicing = rnd_in(0, 100);
        s.high_count = rnd_in(0, 3);
        if (r % 2)
            oo_fs_cascade(&s);
        else
            oo_fs_parallel(&s);
        mix(s.out, sizeof(double) * (size_t)s.n);
        mix(s.work, sizeof(double) * (size_t)s.n);
        mix(s.pitch_class, sizeof s.pitch_class);
        for (k = 0; k < 46; ++k) {
            mix(&s.bq[k].a1, sizeof(double) * 2);
            mix(&s.bq[k].gain, sizeof(double));
        }

        /* whole blocks, with settings like the engine's (the band mixes
         * must stay inside the bandwidth rules) */
        set.w[0] = 22050;
        set.w[5] = 32;
        {
            uint8_t first = (uint8_t)(r % 5 == 0), last = 0;
            int32_t blk;
            s.limit_gain = rnd_in(OO_FS_FULL / 2, OO_FS_FULL);
            for (blk = 0; blk < 3; ++blk) {
                int32_t got;
                for (k = 0; k < 15; ++k)
                    p[k] = (int16_t)(k <= 3 ? 300 + 800 * k + rnd_in(0, 600) : k <= 12 ? rnd_in(0, 63)
                                                                     : k == 13 ? rnd_in(60, 400) : 0);
                uint8_t join = (uint8_t)(rnd() % 2), all; /* one at a time: argument order is not fixed */
                all = (uint8_t)(rnd() % 8 == 0);
                last = (uint8_t)(blk == 2 && r % 3 == 0);
                got = oo_fs_block(&s, p, NULL, &first, &last, (uint8_t)(r % 2), join, all, 0, 0, block_out);
                mix(&got, sizeof got);
                if (got > 0) mix(block_out, sizeof(int16_t) * (size_t)got);
                mix(&s.overlap_len, sizeof s.overlap_len);
            }
            if (!s.exact) { /* the limiter on samples of every size */
                const int32_t count = rnd_in(1, 500), top = 1 << rnd_in(4, 29), rate = rnd_in(8000, 48000);
                for (k = 0; k < count; ++k) {
                    s.wide[k] = (int32_t)(rnd() % (uint32_t)top);
                    if (rnd() % 2) s.wide[k] = -s.wide[k];
                }
                const int32_t kept = r % 3 ? rnd_in(1, OO_FS_TAIL) : 0;
                oo_fs_limit(&s, block_out, count, kept, rate);
                mix(s.overlap, sizeof s.overlap);
                for (k = 0; k < count; ++k)
                    if (block_out[k] > OO_FS_LIMIT || block_out[k] < -OO_FS_LIMIT) {
                        printf("FAILED: the limiter let %d through\n", block_out[k]);
                        exit(1);
                    }
                mix(block_out, sizeof(int16_t) * (size_t)count);
                mix(&s.limit_gain, sizeof s.limit_gain);
            }
        }
        set.w[0] = rnd_in(1, 4000);
        set.w[5] = rnd_in(1, 4000);

        /* the reset: every filter designed for a rate */
        {
            static const int32_t rates[4] = {8000, 11025, 22050, 44100};
            set.w[0] = rates[r % 4];
            set.w[1] = set.w[0] / 10;
            for (k = 15; k <= 19; ++k) set.w[k] = rnd_in(40, 400);
            s.high_count = rnd_in(0, 4);
            for (k = 0; k < 4; ++k) {
                s.high_f[k] = rnd_in(3400, 7000);
                s.high_bw[k] = rnd_in(100, 400);
                s.high_bw2[k] = rnd_in(100, 600);
                s.high_lo[k] = s.high_f[k] - 2 * s.high_bw[k];
                s.high_hi[k] = s.high_f[k] + 2 * s.high_bw[k];
            }
            s.f6A9C0 = 50;
            oo_fs_reset(&s, (uint8_t)(r % 2));
            for (k = 0; k < 46; ++k) {
                mix(&s.bq[k].gain_copy, sizeof(double) * 7);
                mix(&s.bq[k].w1, sizeof(double) * 2);
            }
            mix(s.band_gain, sizeof s.band_gain);
            mix(&s.f6AA08, sizeof s.f6AA08);
            mix(&s.phase, sizeof(double) * 4);
            mix(s.params, sizeof s.params);
            set.w[0] = rnd_in(1, 4000);
        }
    }
    x87_set_pc(X87_PC53);
}

/* The tones from targets (OpenOrpheus's own, integers only): chains of words,
 * some of no length, some after a word of another kind, records of any values. */
static void tone_vectors(long rounds)
{
    static oo_synth_part part[2];
    long r;
    memset(part, 0, sizeof part);
    for (r = 0; r < rounds; ++r) {
        oo_synth_part *const w = &part[r & 1], *const before = &part[~r & 1];
        oo_tone_targets rec;
        int16_t *const v = &rec.start;
        int32_t k;
        rec.mark = OO_TONE_TARGETS;
        for (k = 0; k < 21; ++k) v[k] = (int16_t)(rnd() % 4001 - 2000);
        if (r % 97 == 0) for (k = 0; k < 21; ++k) v[k] = (int16_t)rnd();
        w->duration = r % 13 == 0 ? (int32_t)(rnd() % 6) : (int32_t)(rnd() % 1500);
        if (r % 7 == 0) before->contour.kind = -1;
        if (r % 29 == 0) before->contour.count = 0;
        oo_tone_contour(w, r % 11 == 0 ? NULL : before, &rec);
        mix(&w->contour.value0, sizeof w->contour.value0);
        mix(w->contour.value, sizeof w->contour.value);
        mix(w->contour.dur, sizeof w->contour.dur);
        mix(&w->contour.end_level, sizeof w->contour.end_level);
    }
    /* questions: utterances of up to 12 contours, one kind and the other */
    for (r = 0; r < rounds; ++r) {
        oo_contour c[12];
        oo_tone_question q;
        const int32_t n = (int32_t)(rnd() % 13), percent = (int32_t)(rnd() % 101);
        oo_tone_last last;
        int32_t k, j;
        memset(c, 0, sizeof c);
        for (k = 0; k < 11; ++k) q.raise[k] = (int16_t)(rnd() % 1201 - 200);
        for (k = 0; k < n; ++k) {
            c[k].kind = rnd() % 4 ? OO_TONE_TARGETS : -1;
            c[k].count = (int32_t)(rnd() % 6);
            c[k].time0 = (int32_t)(rnd() % 50);
            c[k].value0 = (int32_t)(rnd() % 2001) - 1000;
            for (j = 0; j < c[k].count; ++j) {
                c[k].dur[j] = (int32_t)(rnd() % (r % 50 == 0 ? 900000 : 200));
                c[k].value[j] = (int32_t)(rnd() % 2001) - 1000;
            }
        }
        oo_tone_raise(c, n, &q, percent);
        for (k = 0; k < n; ++k) {
            mix(&c[k].value0, sizeof c[k].value0);
            mix(c[k].value, sizeof c[k].value);
        }
        memset(&last, 0, sizeof last);
        last.high = (int16_t)(rnd() % 1001 - 200);
        for (k = 0; k < 5; ++k) last.share[k] = (int16_t)(rnd() % 121 - 10);
        oo_tone_raise_last(c, n, &last);
        for (k = 0; k < n; ++k) mix(c[k].value, sizeof c[k].value);
    }
}

/* The natural voices' smoother joins (OpenOrpheus's own, integers only): blocks
 * of a noisy sawtooth, its period, level and place in it changing from one to the next. */
static void smooth_vectors(long rounds)
{
    static oo_smooth_state m;
    static int16_t x[OO_SMOOTH_BLOCK];
    long r;
    memset(&m, 0, sizeof m);
    for (r = 0; r < rounds; ++r) {
        const int32_t before = 12 + (int32_t)(rnd() % 1000), body = 40 + (int32_t)(rnd() % 1000), n = before + body;
        const int32_t reach = (int32_t)(rnd() % (OO_SMOOTH_REACH + 1)), period = 40 + (int32_t)(rnd() % 300);
        const int32_t level = 1 << (rnd() % 16), from = (int32_t)(rnd() % 64);
        int32_t i, v;
        for (i = 0; i < n + 2 * reach; ++i) {
            const int32_t at = (i + from) % period, saw = at * 2 * level / period - level;
            v = saw + (int32_t)(rnd() % (uint32_t)(level / 4 + 1));
            m.wide[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        if (m.count > 0) {
            const int32_t a = m.before < before ? m.before : before, b = m.count - m.before < body ? m.count - m.before : body;
            v = oo_smooth_align(m.last + m.before - a, m.wide + before - a, a + b, reach);
            mix(&v, sizeof v);
            if (rnd() % 4 == 0) oo_smooth_join(&m, (int32_t)(rnd() % 6));
            v = oo_smooth_likeness(m.last, m.wide, m.count < n ? m.count : n);
            mix(&v, sizeof v);
        }
        memcpy(x, m.wide + reach, (size_t)n * sizeof x[0]);
        oo_smooth_blend(&m, x, n, before);
        mix(x, (size_t)n * sizeof x[0]);
        memcpy(m.last, x, (size_t)n * sizeof x[0]);
        m.count = n;
        m.before = before;
    }
}

/* The fades, cross-fade, overlap-add and peak, on random blocks and
 * lengths (some out of range: the margins take the stray writes). */
static void fade_vectors(long rounds)
{
    static int16_t buf[64 + 3000 + 64], saved[64 + 1400 + 64];
    int16_t *x = buf + 64;
    long r;
    int32_t i;
    for (i = 0; i < 200; ++i) g_window[i] = (int16_t)rnd_in(0, 16384);
    for (r = 0; r < rounds; ++r) {
        int32_t n = rnd_in(0, 1500);
        for (i = 0; i < (int32_t)(sizeof buf / sizeof buf[0]); ++i) buf[i] = (int16_t)rnd();
        switch (r % 5) {
        case 0: {
            int32_t p = oo_peak(x, rnd_in(-3, n));
            mix(&p, sizeof p);
            break;
        }
        case 1: oo_fade_linear(x, n, rnd_in(-3, n + 3), rnd_in(-3, n + 3)); break;
        case 2:
            oo_fade_window(x, n, rnd_in(-5, n + 20), rnd_in(0, n + 20), rnd_in(-5, n + 40), rnd_in(0, n + 20),
                           rnd() & 1 ? 200 : rnd_in(2, 200));
            break;
        case 3: {
            int32_t prev = rnd_in(0, n), head = rnd_in(0, prev + 5), skip = rnd_in(0, n - prev);
            int32_t fade = rnd_in(0, n - prev - skip + 5);
            oo_crossfade((uint8_t)(rnd() & 1), (uint8_t)(rnd() & 1), x, n, head, fade, prev, skip, 200);
            break;
        }
        default: {
            int32_t prev = rnd_in(-3, n < 1379 ? n : 1379), keep = rnd_in(-3, n < 1379 ? n : 1379);
            for (i = 0; i < (int32_t)(sizeof saved / sizeof saved[0]); ++i) saved[i] = (int16_t)rnd();
            oo_overlap_add(x, saved + 64, n, prev, keep);
            mix(saved, sizeof saved);
            break;
        }
        }
        mix(buf, sizeof buf);
    }
}

/* __ftol2_sse on x87 values from 2^-8 to 2^41, both signs. */
/* An utterance's start: the next utterance from a unit queue, two
 * positions to a phoneme, the positions' levels (the x87 and the runtime's
 * pow and ftol2, at each precision), the pitch's sentence state and the
 * newline symbol. Positions are mixed field by field: the record holds a
 * pointer. */
static void prep_vectors(long rounds)
{
    static oo_synth s;
    static oo_voice_header v;
    static oo_segment seg[8];
    static oo_unit_record u[64];
    static oo_pitch pt;
    static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
    long r;
    int k, j, n;

    for (r = 0; r < rounds; ++r) {
        /* the next utterance */
        {
            oo_list q;
            oo_sym y;
            int32_t got;
            n = (int)(rnd() % 30);
            oo_list_init(&q, 2, 16, (int32_t)sizeof(oo_sym));
            for (k = 0; k < n; ++k) {
                const uint32_t x = (uint32_t)rnd();
                static const uint16_t codes[8] = {'a', 'b', '.', '?', '!', ':', 10, 0xE7FF};
                static const uint16_t flagsets[8] = {0, 0x0200, 0x8000, 0x1000, 0x9000, 0xC000, 0x4000, 0x2000};
                memset(&y, 0, sizeof y);
                y.code = (uint16_t)x;
                y.code2 = codes[(x >> 16) % (k == n - 1 ? 7 : 8)];
                y.flags = flagsets[(x >> 20) % 8];
                y.f0C = (uint16_t)((x >> 24) % 4 == 0 ? 'q' : 'z');
                y.f0E = (uint16_t)((x >> 27) % 16 == 0 ? 0x10 : 0);
                oo_list_push(&q, &y);
            }
            got = oo_synth_next_utterance(&s, &q);
            mix(&got, 4);
            mix(&s.slot_count, 4);
            mix(&s.pending, 4);
            mix(&s.pitch.question, 4);
            mix(&s.pitch.ending, 4);
            mix(&s.pitch.tune, 4);
            mix(&s.pitch.prev_ending, 4);
            for (k = 0; k < s.slot_count + 4 && k < 504; ++k) mix(&s.slots[k], sizeof(oo_synth_slot));
            mix(&q.busy, 4);
            oo_list_destroy(&q);
        }

        /* two positions to a phoneme */
        v.flags = 0x100;
        s.voice = &v;
        s.f61AAC = (int32_t)(rnd() % 20);
        for (k = 0; k < s.f61AAC + 4; ++k) {
            oo_position *p = &s.positions[k];
            uint32_t x = (uint32_t)rnd();
            p->flags = (uint16_t)((x & 3) == 0 ? 0x8000 : (x >> 2) & 0x3FFF);
            p->ratio_num = (uint16_t)(x >> 16);
            x = (uint32_t)rnd();
            p->ratio_den = (uint16_t)(x % 600);
            p->place = (uint16_t)((x >> 12) % 4);
            p->parts = (int32_t)((x >> 16) % 11);
            p->kind = (uint16_t)((x >> 20) % 9);
            p->w8A = (uint16_t)(((x >> 24) & 1) ? 0 : 7);
            p->w8E = (uint16_t)((x >> 25) % 3);
            p->w90 = (uint16_t)((x >> 27) % 3);
            p->mem7C = NULL;
            for (j = 0; j < 20; ++j) p->part[j] = (int32_t)(rnd() % 300);
        }
        oo_synth_split_positions(&s);
        mix(&s.f61AAC, 4);
        for (k = 0; k < s.f61AAC + 4; ++k) {
            const oo_position *p = &s.positions[k];
            mix(&p->flags, 2);
            mix(&p->ratio_num, 2);
            mix(&p->ratio_den, 2);
            mix(&p->place, 2);
            mix(&p->parts, 4);
            mix(p->part, sizeof p->part);
            mix(&p->w8E, 2);
            mix(&p->w90, 2);
            mix(&p->w92, 2);
            mix(&p->w94, 2);
            mix(&p->w96, 2);
            mix(&p->w98, 2);
            mix(&p->sfx_pending, 4);
        }

        /* the positions' levels */
        k = (int)(rnd() % 4);
        v.sample_rate = (uint16_t)(k == 0 ? 0 : 16000 + 2000 * k);
        v.segments = seg;
        v.units = u;
        for (k = 0; k < 8; ++k) seg[k].duration = (uint16_t)(rnd() % 800);
        for (k = 0; k < 64; ++k) {
            u[k].peak = (int16_t)(rnd() % 1500);
            u[k].length = (uint16_t)(rnd() % 400);
        }
        n = 1 + (int)(rnd() % 20);
        for (k = 1; k <= n; ++k) {
            oo_position *p = &s.positions[k];
            const uint32_t x = (uint32_t)rnd();
            p->code = (uint16_t)(1 + x % 1000);
            p->flags = (uint16_t)((x >> 10) % 5 == 0 ? 0x8000 : (x >> 13) & 0x7FFF);
            p->segment = (x >> 20) % 8;
            p->unit = 1 + (int32_t)((x >> 23) % 50);
            p->unit_count = (int32_t)((x >> 29) % 8) - 1;
            p->ratio_den = (uint16_t)rnd();
        }
        s.positions[n + 1].code = 0xE7FF;
        x87_set_pc(pcs[r % 3]);
        oo_synth_levels(&s);
        x87_set_pc(X87_PC53);
        for (k = 1; k <= n; ++k) {
            mix(&s.positions[k].level, 4);
            mix(&s.positions[k].start, 4);
        }

        /* the pitch's sentence state and the newline symbol */
        {
            oo_sym y;
            int32_t got[3];
            const uint32_t x = (uint32_t)rnd();
            static const uint16_t codes[8] = {'a', '.', '?', '!', ':', 10, ',', 32};
            memset(&y, 0, sizeof y);
            y.code2 = codes[x % 8];
            pt.question = (int32_t)((x >> 3) % 5);
            got[0] = oo_pitch_question(&pt, (uint8_t)((x >> 6) % 3), &y);
            got[1] = oo_pitch_ending(&pt, &y);
            got[2] = (int32_t)(oo_sym_newline(&y, (int16_t)((int32_t)((x >> 8) % 4) - 1)) == &y);
            mix(got, sizeof got);
            mix(&y, sizeof y);
            mix(&pt.question, 4);
            mix(&pt.ending, 4);
            mix(&pt.tune, 4);
            if ((x >> 10) % 7 == 0) oo_pitch_reset(&pt);
            mix(&pt.center, 4 * 12);
        }
    }
}

/* The segments' LUNT rules: a small table with class codes and digits in
 * both indexes, found for every position, then the positions' join
 * parameters from the segments the rules name. */
/* the cursor: an utterance's start and the steps through its units, with
 * the tracks they plan, on a small random voice */
static int32_t cursor_rec_index(const oo_track_rec *r, const oo_track_rec *recs)
{
    return r == oo_global_track_defaults() ? -1 : (int32_t)(r - recs);
}

static void cursor_mix(const oo_synth *s, const oo_track_rec *recs)
{
    const oo_tracks *t = s->tracks;
    const int32_t at = (int32_t)(s->cursor - s->positions), contour = (int32_t)(s->contour - s->contours);
    int32_t k;

    mix(&at, 4);
    mix(&contour, 4);
    mix(&s->params[0], 4);
    mix(&s->pos, 4);
    mix(&s->next_pos, 4);
    mix(&s->part, 4);
    mix(&s->next_part, 4);
    mix(&s->state61B2C, 4);
    mix(&s->unit_state, 4);
    mix(&s->end_time, 4);
    mix(&s->time_c, 4);
    mix(&s->overrun, 4);
    mix(&s->f61B40, 4);
    mix(&s->seek_end, 4);
    mix(&s->unit_stop1, 4);
    mix(&s->unit_stop2, 4);
    mix(&s->seek_start, 4);
    mix(&s->seek_until, 4);
    mix(&s->seek_span, 4);
    mix(&s->seek_t0, 4);
    mix(&s->seek_t1, 4);
    mix(&s->seek_dt, 4);
    mix(&s->seek_rate, 4);
    mix(&s->seek_scale, 4);
    mix(&s->by_time, 1);
    mix(&s->no_units, 1);
    mix(&s->seg_after_space, 1);
    mix(&s->pos_after_space, 1);
    mix(&s->first_half, 1);
    mix(&s->cursor->join, 2);
    mix(&s->cursor->ratio_den, 2);
    mix(&s->cursor->part[10], 40);
    mix(&t->prev, 4);
    mix(&t->cur, 4);
    mix(&t->next, 4);
    mix(&t->end, 4);
    mix(&t->next_end, 4);
    for (k = 0; k < 3; ++k) {
        const int32_t i = cursor_rec_index(t->rec[k], recs);
        mix(&i, 4);
    }
    mix(t->after, sizeof t->after);
    mix(t->state, sizeof t->state);
    mix(t->attack_ms, sizeof t->attack_ms);
    mix(t->hold_ms, sizeof t->hold_ms);
    mix(t->release_ms, sizeof t->release_ms);
    mix(t->start, sizeof t->start);
    mix(t->target, sizeof t->target);
    mix(t->final, sizeof t->final);
}

static void cursor_vectors(long rounds)
{
    static oo_synth s;
    static oo_voice_header v;
    static oo_tracks tracks;
    static oo_segment segs[8];
    static oo_unit_record units[1 + 160];
    static int16_t map[24 * 3];
    static oo_track_rec recs[6];
    static oo_history hist[3];
    static int32_t h0[4], h1[3], pparams[20];
    static int16_t h2[4 * 15];
    static const int32_t rates[4] = {22050, 11025, 16000, 44100};
    oo_interpolator itp;
    oo_decimator dec;
    long r;
    int32_t k, j, step;

    for (k = -50; k < 3000; k += 37) {
        static const int32_t speeds[9] = {100, 0, 50, 99, 101, 150, 300, 1000, -40};
        for (j = 0; j < 9; ++j) {
            const int32_t d = oo_ms_at_speed(k, speeds[j]);
            mix(&d, 4);
        }
    }

    oo_interp_init(&itp, 25);
    oo_decim_init(&dec, 25);
    s.unit_interp = &itp;
    s.unit_decim = &dec;
    s.voice = &v;
    s.tracks = &tracks;
    hist[0].data = h0;
    hist[0].count = 4;
    hist[1].data = h1;
    hist[1].count = 3;
    hist[2].data = h2;
    hist[2].count = 4;
    for (k = 0; k < 3; ++k) s.hist[k] = &hist[k];
    v.segments = segs;
    v.units = units + 1; /* a position without units reads the one before */
    v.spkr1 = map;
    v.spkr2 = recs;

    for (r = 0; r < rounds; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const int32_t n = 3 + (int32_t)(x % 6);

        /* never 0: the resampler's set-up divides by it, in the original too */
        v.sample_rate = (uint16_t)((x >> 3) % 4 == 0 ? 8000 : (x >> 3) % 4 == 1 ? 11025 : 16000);
        v.flags = (x >> 5) % 2 ? 0x100u : 0;
        for (k = 0; k < 8; ++k) {
            const uint32_t y = (uint32_t)rnd();
            segs[k].code = (uint16_t)(y % 3 == 0 ? 32 : y % 300);
            segs[k].w1C = (uint16_t)((y >> 9) % 7 == 0 ? (y >> 12) & 0xFFFF : (y >> 12) % 600);
            segs[k].unit = (int32_t)((y >> 4) % 60);
            segs[k].unit_count = (int16_t)((y >> 20) % 30);
        }
        for (k = 0; k < 161; ++k) {
            const uint32_t y = (uint32_t)rnd();
            units[k].peak = (int16_t)(y % 4 == 0 ? 0 : (int32_t)((y >> 2) % 3000) - 500);
            units[k].params[OO_UP_JOIN] = (int16_t)((y >> 14) % 101);
            units[k].start = (uint16_t)((y >> 8) % 3000);
            units[k].length = (uint16_t)((y >> 20) % 500);
        }
        for (k = 0; k < 24; ++k) map[3 * k] = (int16_t)(rnd() % 6);
        for (k = 0; k < 6; ++k) {
            recs[k].rank = (int16_t)(10 * (rnd() % 4));
            for (j = 0; j < 13; ++j) {
                const uint32_t y = (uint32_t)rnd();
                recs[k].target[j] = (int16_t)(y % 4000);
                recs[k].base[j] = (int16_t)((int32_t)((y >> 12) % 2000) - 1000);
                recs[k].percent[j] = (int16_t)((y >> 23) % 101);
                recs[k].own_ms[j] = (int16_t)((y >> 3) % 4 == 0 ? 0 : (y >> 5) % 300);
                recs[k].other_ms[j] = (int16_t)((y >> 7) % 4 == 0 ? 0 : (y >> 14) % 300);
            }
        }
        for (k = 1; k <= n + 3; ++k) {
            oo_position *p = &s.positions[k];
            const uint32_t y = (uint32_t)rnd(), z = (uint32_t)rnd();
            p->code = (uint16_t)(y % 3 == 0 ? 32 : y % 300);
            p->flags = (uint16_t)(z & 0xFFFF);
            p->w06 = (uint16_t)((y >> 4) % 600);
            p->ratio_den = (uint16_t)((y >> 8) % 800);
            p->place = (uint16_t)((y >> 18) % 4);
            p->parts = (int32_t)((y >> 20) % 11);
            for (j = 0; j < 10; ++j) p->part[j] = rnd() % 6 == 0 ? -1 : (int32_t)(rnd() % 24);
            for (j = 10; j < 20; ++j) p->part[j] = (int32_t)(rnd() % 40);
            p->mem7C = k % 3 == 0 ? pparams : NULL;
            p->join = (uint16_t)((z >> 16) % 3 * 50);
            p->kind = (uint16_t)((z >> 18) % 9);
            p->segment = (z >> 22) % 5 == 0 ? 0xFFFFFFFFu : (z >> 25) % 8;
            p->unit = (z >> 28) % 8 == 0 ? -1 : (int32_t)(rnd() % 80);
            p->unit_count = p->unit == -1 ? 0 : (int32_t)(rnd() % 41);
            p->seek_ms = (int32_t)p->ratio_den - (int32_t)(rnd() % 100);
        }
        s.f61AAC = n;
        s.f61AA8 = (int32_t)(x >> 8);
        s.rate = rates[(x >> 6) % 4];
        s.param_values[0] = (x >> 10) % 3 == 0 ? 100 : 40 + (int32_t)((x >> 12) % 300);
        pparams[0] = (x >> 14) % 3 == 0 ? 100 : 60 + (int32_t)((x >> 16) % 200);
        s.first_half = (uint8_t)((x >> 20) % 2);
        for (k = 0; k < 4; ++k) h0[k] = (int32_t)rnd();
        oo_synth_start(&s);
        cursor_mix(&s, recs);
        mix(h0, sizeof h0);
        mix(h1, sizeof h1);
        mix(h2, sizeof h2);
        for (k = 0; k < itp.up; ++k) mix(itp.coef[k], sizeof(int32_t) * (size_t)itp.phase_taps);
        for (step = 0; step < 400 && s.state61B2C != 2; ++step) {
            uint8_t moved;
            s.time_c = oo_add32(s.time_c, s.period_us);
            s.samples_b = oo_add32(s.samples_b, 100 + (int32_t)(rnd() % 300));
            s.period_us = 2000 + (int32_t)(rnd() % 10000);
            if (rnd() % 7 == 0) s.unit_state = 2;
            moved = oo_synth_step(&s);
            mix(&moved, 1);
            cursor_mix(&s, recs);
        }
    }
    oo_interp_destroy(&itp);
    oo_decim_destroy(&dec);
}

/* the words: units' durations by rule, contours, the speech rate, and the
 * pitch's tune and range */
static void words_mix(const oo_synth_part *w)
{
    int32_t k;
    mix(&w->stress, 4);
    mix(&w->f04, 4);
    mix(&w->f08, 4);
    mix(&w->duration, 4);
    for (k = 0; k < 20; ++k) mix(&w->unit[k].duration, 4);
    mix(&w->contour.kind, 4);
    mix(&w->contour.level, 4);
    mix(&w->contour.end_level, 4);
    mix(&w->contour.value0, 4);
    mix(&w->contour.time0, 4);
    mix(&w->contour.no_clamp, 1);
    mix(&w->contour.count, 4);
    mix(w->contour.value, sizeof w->contour.value);
    mix(w->contour.dur, sizeof w->contour.dur);
}

static void words_pitch_mix(const oo_pitch *p, const oo_pitch_info *tunes)
{
    const int32_t info = (int32_t)(p->info - tunes);
    mix(&info, 4);
    mix(&p->center, 4);
    mix(&p->high, 4);
    mix(&p->mid, 4);
    mix(&p->low, 4);
    mix(&p->up, 4);
    mix(&p->down, 4);
    mix(&p->declination, 4);
    mix(&p->contour_value, 4);
}

static void words_vectors(long rounds)
{
    static oo_synth_part words[2];
    static oo_pitch pt;
    static oo_pitch_info tunes[4];
    static oo_synth_slot slots[5];
    static int16_t pct[28], unit[3], rec[22];
    static const int32_t speeds[6] = {100, 0, 60, 99, 150, 400};
    long r;
    int32_t k, j;
    uint8_t lengthen = 0;

    for (k = 0; k < 2; ++k) {
        words[k].buf10 = oo_buffer_new(20, 2);
        words[k].buf18 = oo_buffer_new(20, 2);
        words[k].buf20 = oo_buffer_new(20, 4);
        words[k].buf34 = oo_buffer_new(20, 16);
        oo_synth_part_reset(&words[k]);
        memset(words[k].unit, 0, 20 * sizeof words[k].unit[0]); /* the reset leaves the units as they are */
    }
    for (r = 0; r < rounds; ++r) {
        oo_synth_part *w = &words[r % 2], *prev = &words[(r + 1) % 2];
        const uint32_t x = (uint32_t)rnd();
        int32_t n = 0, d;

        /* the duration rules, over every stress and place */
        for (k = 0; k < 5; ++k) slots[k].w4 = (int16_t)(rnd() & 0xFFFF);
        for (k = 0; k < 28; ++k) pct[k] = (int16_t)(40 + rnd() % 120);
        unit[1] = (int16_t)(rnd() % 400);
        unit[2] = (int16_t)(rnd() % 200);
        for (k = 0; k < 6; ++k) {
            for (j = 0; j < 6; ++j) {
                d = oo_unit_duration(k, j, (k + j + (int32_t)(x % 3)) % 6, &lengthen, slots + 2, (int32_t)(x % 4), unit,
                                     pct);
                mix(&d, 4);
                mix(&lengthen, 1);
            }
        }

        /* a word */
        w->stress = (int32_t)(x % 6);
        w->f04 = (x >> 3) % 2 ? 4 : (int32_t)((x >> 4) % 6);
        w->f08 = (x >> 7) % 2 ? 3 + (int32_t)((x >> 8) % 2) : (int32_t)((x >> 9) % 6);
        w->tone = (x >> 12) % 2 ? 0 : (int32_t)((x >> 13) % 16);
        w->phonemes = (int32_t)((x >> 17) % 6);
        for (k = 0; k < w->phonemes; ++k) {
            w->ph_flags[k] = (int16_t)((rnd() % 4) ? (int16_t)(rnd() & 0xFFFF) : 0x200);
            w->ph_units[k] = (int32_t)(rnd() % 5);
            n += w->ph_units[k];
        }
        w->units = n;
        w->duration = 0;
        for (k = 0; k < 20; ++k) {
            w->unit[k].unit = rnd() % 6 ? (int32_t)(rnd() % 30) : -1;
            w->unit[k].duration = (int32_t)(rnd() % 300);
            if (k < n) w->duration += w->unit[k].duration;
        }

        /* its pitch */
        for (k = 0; k < 4; ++k) {
            tunes[k].fall_long = (int16_t)((int32_t)(rnd() % 1600) - 800);
            tunes[k].fall_short = (int16_t)((int32_t)(rnd() % 1600) - 800);
            tunes[k].range = (int16_t)(rnd() % 1500);
            tunes[k].final = (int16_t)((int32_t)(rnd() % 1600) - 800);
        }
        pt.tune = (int32_t)((x >> 20) % 4);
        pt.ending = (int32_t)((x >> 22) % 7);
        pt.prev_ending = (int32_t)((x >> 25) % 7);
        oo_pitch_tune(&pt, tunes, w);
        oo_pitch_range(&pt, (x >> 28) % 2 ? 5001 + (int32_t)(rnd() % 8000) : (int32_t)(rnd() % 5001));
        words_pitch_mix(&pt, tunes);

        /* its record and contour, at the speech rate, and the next word */
        rec[0] = (int16_t)(rnd() % 2);
        rec[1] = (int16_t)(50 + rnd() % 200);
        rec[2] = (int16_t)((int32_t)(rnd() % 4) - 1);
        for (k = 0; k < 3; ++k) {
            rec[4 + 6 * k] = (int16_t)(rnd() % 6);
            for (j = 0; j < 5; ++j) rec[5 + 6 * k + j] = (int16_t)(rnd() % 4 ? (int32_t)(rnd() % 600) - 300 : 0);
        }
        oo_word_contour(w, tunes, &pt, rec);
        words_mix(w);
        oo_word_at_speed(w, speeds[r % 6]);
        words_mix(w);
        {
            /* one draw per statement: arguments have no order */
            const int32_t total = (int32_t)(rnd() % 3000);
            const int32_t stretch = (int32_t)(rnd() % 2);
            const int32_t limit = (int32_t)(rnd() % 300);
            oo_word_fit(w, total, stretch, limit);
        }
        words_mix(w);
        oo_word_follow(prev, w);
        words_mix(prev);
    }
    for (k = 0; k < 2; ++k) oo_synth_part_destroy(&words[k]);
}

/* the utterance's words: slots read a word at a time, with their events,
 * pauses and sounds queued, each word's phonemes, units and contour */
static void utterance_mix(const oo_synth *s, const oo_sfx_source *fx)
{
    const oo_synth_part *w = s->parts[0];
    int32_t k;
    mix(&s->phon, 4);
    mix(&s->phon_prev, 4);
    mix(&s->phon_next, 4);
    mix(&s->word, 4);
    mix(&s->word_prev, 4);
    mix(&s->word_next, 4);
    mix(&s->slot_count, 4);
    mix(&s->phonemes, 4);
    mix(&s->words, 4);
    mix(&s->lengthen, 1);
    mix(&s->events, 1);
    mix(&s->sfx_queued, 4);
    mix(&s->marks, 4);
    mix(&fx->count, 2);
    for (k = 0; k < fx->count; ++k) mix(&fx->queue[k], 2);
    mix(&w->stress, 4);
    mix(&w->f04, 4);
    mix(&w->f08, 4);
    mix(&w->tone, 4);
    mix(&w->phonemes, 4);
    for (k = 0; k < w->phonemes; ++k) {
        mix(&w->ph_flags[k], 2);
        mix(&w->ph_ms[k], 2);
        mix(&w->ph_units[k], 4);
    }
    mix(&w->units, 4);
    for (k = 0; k < w->units; ++k) {
        mix(&w->unit[k].unit, 4);
        mix(&w->unit[k].duration, 4);
        mix(&w->unit[k].place, 4);
    }
    mix(&w->duration, 4);
    mix(&w->contour.count, 4);
    mix(&w->contour.end_level, 4);
    mix(&w->contour.time0, 4);
    mix(w->contour.value, sizeof w->contour.value);
    mix(w->contour.dur, sizeof w->contour.dur);
}

/* the positions an utterance makes, field by field, and the contours */
static void positions_mix(const oo_synth *s)
{
    const int32_t n = s->f61AAC + 4, contour = (int32_t)(s->contour - s->contours);
    int32_t k;
    mix(&s->f61AAC, 4);
    mix(&s->f61AA8, 4);
    mix(&contour, 4);
    for (k = 0; k < n && k < 120; ++k) {
        const oo_position *p = &s->positions[k];
        mix(&p->f00, 2);
        mix(&p->code, 2);
        mix(&p->flags, 2);
        mix(&p->w06, 2);
        mix(&p->ratio_num, 2);
        mix(&p->stress, 2);
        mix(&p->tone, 2);
        mix(&p->place, 2);
        mix(&p->word_f08, 2);
        mix(&p->word_f04, 2);
        mix(&p->pitch, 2);
        mix(&p->ratio_den, 2);
        mix(&p->place2, 2);
        mix(&p->parts, 4);
        mix(p->part, sizeof p->part);
        mix(&p->sfx_pending, 4);
        mix(&p->f80, 4);
        if (p->mem7C) mix(p->mem7C, 20 * sizeof(int32_t));
    }
    for (k = 0; k < 40; ++k) {
        const oo_contour *c = &s->contours[k];
        mix(&c->kind, 4);
        mix(&c->level, 4);
        mix(&c->end_level, 4);
        mix(&c->value0, 4);
        mix(&c->count, 4);
        mix(c->value, sizeof c->value);
        mix(c->dur, sizeof c->dur);
    }
}

static void utterance_vectors(long rounds)
{
    static oo_synth s;
    static oo_voice_header v;
    static oo_language_data ld;
    static uint8_t ent[36];
    static int16_t list0[16], units[120], tdur[28], tstr[110], tton[352];
    static oo_pitch_info tpit[4];
    static oo_sfx_source fx;
    static oo_channel_aux aux;
    static oo_list changes;
    static oo_synth_part words[2];
    static const uint16_t phon[6] = {'a', 'b', 'c', 'd', 'e', 'f'};
    static const int16_t marks[6] = {'1', '2', '3', 'A', '|', 0};
    long r;
    int32_t k, j;

    for (k = 0; k < 6; ++k) ent[6 * k] = (uint8_t)phon[k];
    ld.chars[1].entries = ent;
    ld.chars[1].count = 6;
    for (k = 0; k < 20; ++k) {
        aux.descs[k].min = 0;
        aux.descs[k].max = k == 3 ? 8 : 1000;
    }
    oo_list_init(&changes, 3, 4, 8);
    fx.effects = 9;
    fx.queue_buf = oo_buffer_new(20, 2);
    for (k = 0; k < 2; ++k) {
        words[k].buf10 = oo_buffer_new(20, 2);
        words[k].buf18 = oo_buffer_new(20, 2);
        words[k].buf20 = oo_buffer_new(20, 4);
        words[k].buf34 = oo_buffer_new(20, 16);
        oo_synth_part_reset(&words[k]);
        memset(words[k].unit, 0, 20 * sizeof words[k].unit[0]);
    }
    for (k = 0; k < 1200; ++k) s.pitch.ratio[k] = 100 + k / 12;
    s.voice = &v;
    s.lang_data = &ld;
    s.sfx = &fx;
    s.aux = &aux;
    s.changes = &changes;
    s.parts[0] = &words[0];
    s.parts[1] = &words[1];
    v.spkr0 = list0;
    v.spkr1 = units;
    v.tdur = (const uint8_t *)tdur;
    v.tstr = (const uint8_t *)tstr;
    v.tton = (const uint8_t *)tton;
    v.tpit = (const uint8_t *)tpit;

    for (r = 0; r < rounds; ++r) {
        const uint32_t x = (uint32_t)rnd();
        int32_t at = 2, end, u = 0, steps;

        /* the voice */
        v.spkr_count0 = (int16_t)(x % 4 == 0 ? 4 + (x >> 2) % 3 : 6);
        for (k = 0; k < 16; ++k) {
            const uint32_t y = (uint32_t)rnd();
            if (k > 0 && k < 7 && y % 4 == 0) {
                list0[k] = -1;
            } else {
                list0[k] = (int16_t)u;
                u += 1 + (int32_t)((y >> 3) % 4);
            }
        }
        v.spkr_count1 = (int16_t)(15 + (x >> 5) % 25);
        for (k = 0; k < 40; ++k) {
            const uint32_t y = (uint32_t)rnd();
            units[3 * k + 1] = (int16_t)(y % 300);
            units[3 * k + 2] = (int16_t)((y >> 12) % 150);
        }
        for (k = 0; k < 28; ++k) tdur[k] = (int16_t)(40 + rnd() % 120);
        for (k = 0; k < 21; ++k) {
            int16_t *rec = k < 5 ? tstr + 22 * k : tton + 22 * (k - 5);
            const uint32_t y = (uint32_t)rnd();
            rec[0] = (int16_t)(y % 2);
            rec[1] = (int16_t)(50 + (y >> 1) % 200);
            rec[2] = (int16_t)((int32_t)((y >> 9) % 4) - 1);
            for (j = 0; j < 3; ++j) {
                int32_t i;
                rec[4 + 6 * j] = (int16_t)((y >> (12 + 3 * j)) % 6);
                for (i = 0; i < 5; ++i) rec[5 + 6 * j + i] = (int16_t)((int32_t)(rnd() % 600) - 300);
            }
        }
        for (k = 0; k < 4; ++k) {
            tpit[k].fall_long = (int16_t)((int32_t)(rnd() % 1600) - 800);
            tpit[k].fall_short = (int16_t)((int32_t)(rnd() % 1600) - 800);
            tpit[k].range = (int16_t)(rnd() % 1500);
            tpit[k].final = (int16_t)((int32_t)(rnd() % 1600) - 800);
        }

        /* the slots: two blanks, words after boundaries, some pauses */
        for (k = 0; k < 48; ++k) {
            const uint32_t y = (uint32_t)rnd();
            s.slots[k].w2 = 32;
            s.slots[k].w4 = (int16_t)0x8000;
            s.slots[k].w10 = (int16_t)(y % 5 == 0 ? 1 + (y >> 3) % 2 : 0);
            s.slots[k].wE = (int16_t)((y >> 5) % 5 == 0 ? 0x20 << ((y >> 8) % 2) : 0);
            s.slots[k].w12 = marks[(y >> 10) % 6];
        }
        while (at < 41) {
            const uint32_t y = (uint32_t)rnd();
            const int32_t m = 1 + (int32_t)(y % 4);
            if ((y >> 2) % 4 == 0) s.slots[at++].w4 = (int16_t)((y >> 4) % 3 ? 0x8000 : 0xA000);
            s.slots[at].w4 = (int16_t)((y >> 6) % 4 ? 0x1000 : 0x4000);
            at++;
            for (j = 0; j < m; ++j, ++at) {
                const uint32_t z = (uint32_t)rnd();
                uint16_t f = (uint16_t)(z & 0x0FFF);
                if ((z >> 12) % 3 == 0) f = (uint16_t)(0x800 | (f & 0x7F0) | ((z >> 14) % 2 ? (z >> 16) % 16 : 0));
                s.slots[at].w2 = (int16_t)((z >> 20) % 8 == 0 ? 'z' : phon[(z >> 23) % 6]);
                s.slots[at].w4 = (int16_t)f;
            }
        }
        end = at;
        s.slots[end].w2 = (int16_t)0xE7FF;
        s.slots[end].w4 = 0;

        /* parameter changes waiting: pauses, sounds and others */
        for (k = 0; k < (int32_t)(x >> 10) % 4; ++k) {
            const uint32_t y = (uint32_t)rnd();
            int32_t pair[2];
            pair[0] = y % 3 == 0 ? 4 : y % 3 == 1 ? 13 : (int32_t)((y >> 2) % 20);
            pair[1] = pair[0] == 13 ? (int32_t)((y >> 7) % 14) - 2 : (int32_t)((y >> 7) % 300);
            oo_list_push(&changes, pair);
        }

        /* the utterance from its start, a word at a time */
        fx.count = 0;
        s.phon = 2;
        s.phon_prev = 1;
        s.phon_next = 3;
        s.word = 2;
        s.word_next = 2;
        s.slot_count = end - 2;
        s.phonemes = 0;
        s.words = 0;
        s.f61AAC = (int32_t)((x >> 12) % 30);
        s.param_values[0] = (x >> 16) % 3 ? 100 : 60 + (int32_t)((x >> 18) % 200);
        s.pitch.up = (int32_t)((x >> 20) % 800);
        s.pitch.down = (int32_t)((x >> 22) % 800);
        s.pitch.tune = (int32_t)((x >> 24) % 4);
        s.pitch.ending = (int32_t)((x >> 26) % 7);
        s.rate = 11025 * (1 + (int32_t)((x >> 29) % 4));
        words[0].f04 = 1;
        if (r % 2 == 0) {
            /* the whole utterance's positions, their pitch and the end */
            s.f61AAC = 0;
            s.f61AA8 = 0;
            s.slot_count = end - 1;
            s.param_values[5] = (x >> 3) % 3 ? (int32_t)((x >> 5) % 200) : 0;
            s.param_values[6] = (x >> 7) % 3 ? (int32_t)((x >> 9) % 200) : 0;
            s.pending = (int32_t)((x >> 11) % 2);
            s.pitch.prev_ending = (int32_t)((x >> 13) % 7);
            oo_synth_build_positions(&s, NULL);
            positions_mix(&s);
            continue;
        }
        for (steps = 0; steps < 40 && s.slot_count > 0; ++steps) {
            oo_synth_part *t;
            int16_t skipped;
            oo_word_follow(s.parts[0], s.parts[1]); /* as the original starts each word */
            skipped = oo_synth_skip_slots(&s, NULL);
            mix(&skipped, 2);
            if (s.slot_count <= 0) break;
            oo_synth_read_word(&s, NULL);
            utterance_mix(&s, &fx);
            t = s.parts[0];
            s.parts[0] = s.parts[1];
            s.parts[1] = t;
        }
        for (k = 0; k < 3; ++k) {
            oo_position *p = &s.positions[1 + k];
            const int32_t ms = (int32_t)(rnd() % 400) - 50;
            uint8_t got;
            oo_synth_pause(&s, p, ms);
            got = oo_synth_pause_for_ending(&s, p + 3, ms);
            mix(&got, 1);
            mix(&p->sfx_pending, 4);
            mix(&p->ratio_den, 2);
            mix(&p[3].ratio_den, 2);
        }
        mix(&fx.count, 2);
    }
    for (k = 0; k < 2; ++k) oo_synth_part_destroy(&words[k]);
}

/* the unit search's tree: operations from empty, every result and the
 * arrays at the end (the engine's tree is g_tree here) */
static int tree_below(const oo_tree *t, int32_t i, int32_t root)
{
    int depth;
    for (depth = 0; i != -1 && depth < 5000; ++depth) {
        if (i == root) return 1;
        i = t->nodes[i].parent;
    }
    return 0;
}

static void tree_forget(const oo_tree *t, int32_t *live, int *nlive, int32_t root)
{
    int j = 0, k;
    for (k = 0; k < *nlive; ++k)
        if (!tree_below(t, live[k], root)) live[j++] = live[k];
    *nlive = j;
}

static void tree_vectors(long rounds)
{
    static int32_t live[1500], links[1500];
    oo_tree *t = &g_tree;
    long r;

    for (r = 0; r < rounds; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const int big = x % 8 == 0, wrap = x % 8 == 1; /* grown, or the rings wrapped */
        const int ops = big ? 1300 + (int)((x >> 3) % 100) : wrap ? 3000 + (int)((x >> 3) % 100) : 20 + (int)((x >> 3) % 200);
        int nlive = 0, nlinks = 0, k;
        int32_t got = oo_tree_init(t);
        uint32_t i;
        mix(&got, 4);
        for (k = 1; k < ops; ++k) {
            const uint32_t y = (uint32_t)rnd();
            uint32_t what = big ? (k > 1000 && y % 12 == 0 ? (y >> 4) % 5 : 0) : y % 5;
            const uint32_t pick = y >> 8;
            int32_t a = -1;
            got = 0;
            if (wrap) what = nlive + nlinks < 400 ? (y % 100 < 70 ? 0 : 1) : y % 100 < 3 ? 3 : y % 100 < 75 ? 4 : 2;
            if (what == 0 || nlive == 0) {
                if (nlive && (y >> 5) % 5) a = live[pick % (uint32_t)nlive];
                got = oo_tree_add_child(a);
                if (got != -1 && nlive < 1500) live[nlive++] = got;
            } else if (what == 1) {
                if (nlinks && (y >> 5) % 2) a = links[pick % (uint32_t)nlinks];
                got = oo_tree_link_after(a);
                if (got != -1 && nlinks < 1500) links[nlinks++] = got;
            } else if (what == 2 && nlinks) {
                const uint32_t j = pick % (uint32_t)nlinks;
                oo_tree_link_remove(links[j]);
                links[j] = links[--nlinks];
            } else if (what == 3) {
                const int32_t node = live[pick % (uint32_t)nlive];
                tree_forget(t, live, &nlive, node);
                oo_tree_delete(node);
            } else {
                const int32_t node = live[pick % (uint32_t)nlive];
                int32_t top = node, up;
                if (t->nodes[node].first == -1) {
                    for (up = t->nodes[node].parent; up != -1; up = t->nodes[up].parent) {
                        const oo_tree_link *only = &t->links[t->nodes[up].first];
                        if (only->prev != -1 || only->next != -1) break;
                        top = up;
                    }
                    tree_forget(t, live, &nlive, top);
                }
                got = oo_tree_prune(node);
            }
            mix(&got, 4);
        }
        mix(&t->link_put, 4);
        mix(&t->link_take, 4);
        mix(&t->link_cap, 4);
        mix(&t->node_put, 4);
        mix(&t->node_take, 4);
        mix(&t->node_cap, 4);
        /* only what the operations hold: the arrays and rings are never
         * cleared, and growing leaves part of a ring unwritten */
        for (i = 0; i < (uint32_t)nlive; ++i) mix(&t->nodes[live[i]], sizeof t->nodes[0]);
        for (i = 0; i < (uint32_t)nlinks; ++i) mix(&t->links[links[i]], sizeof t->links[0]);
        if (r % 3 == 0) oo_tree_free(t);
    }
    oo_tree_free(t);
}

/* the unit search: whole searches as the root makes them, on a voice of
 * random tables, every result and the positions hashed */
static void put16le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32le(uint8_t *p, uint32_t v)
{
    put16le(p, v);
    put16le(p + 2, v >> 16);
}

static void search_vectors(long rounds)
{
    enum { NUNIT = 500, NSEG = 120, NCAND = 60, NENTRY = 24, STEPS = 60, NPOS = 2 + 4 * STEPS + 8 };
    static oo_unit_record units[NUNIT];
    static oo_segment segs[NSEG + 3];
    static uint8_t uhdr[8 * NCAND], lcnd[4 * NENTRY * 14];
    static oo_position pos[NPOS];
    static oo_voice_header v;
    long r;

    for (r = 0; r < rounds / 4 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const int big = x % 4 == 0;
        int32_t entries[NENTRY], results[3 * STEPS + 16], best, path;
        int nres = 0, j, c, k, off = 0, since = 0, steps, last;
        oo_search s;

        memset(&v, 0, sizeof v);
        memset(units, 0, sizeof units);
        memset(segs, 0, sizeof segs);
        memset(pos, 0, sizeof pos);
        memset(results, 0, sizeof results);
        for (j = 0; j < 11; ++j) v.pho_scale[j] = (uint16_t)(big ? rnd() : rnd() % 1000);
        for (j = 0; j < 7; ++j) v.pro_scale[j] = (uint16_t)(big ? rnd() : rnd() % 1000);
        for (j = 0; j < 18; ++j) v.anl_scale[j] = (uint16_t)(big ? rnd() : rnd() % 600);
        v.weight = (x >> 2) % 20 == 0 ? 0 : big ? ((x >> 7) % 2 ? 1 : (int32_t)rnd()) : 1 + (int32_t)(rnd() % 6400);
        for (j = 0; j < NUNIT; ++j) {
            units[j].peak = (int16_t)rnd();
            for (c = 0; c < 15; ++c) units[j].params[c] = (int16_t)rnd();
        }
        for (j = 0; j < NSEG + 3; ++j) {
            oo_segment *g = &segs[j];
            const uint32_t y = (uint32_t)rnd();
            const uint32_t range = y % 2 ? 3 : 65536;
            if (y % 5 == 1) {
                g->unit_count = 0;
                g->unit = -1;
            } else {
                g->unit_count = (int16_t)(1 + (y >> 4) % 12);
                g->unit = (y >> 8) % 40 == 0 ? -1 : (int32_t)(rnd() % (uint32_t)(NUNIT - g->unit_count + 1));
            }
            for (c = 0; c < 12; ++c) g->params[c] = (uint16_t)(rnd() % range);
            g->w1C = (uint16_t)(rnd() % range);
            g->duration = (uint16_t)(rnd() % range);
            for (c = 0; c < 12; ++c) g->unk20[c] = (uint8_t)rnd();
            g->link = (int32_t)rnd();
        }
        for (j = 0; j < NCAND; ++j) {
            const uint32_t y = (uint32_t)rnd();
            int32_t count = 1 + (int32_t)(y % 4), first;
            if ((y >> 2) % 50 == 0) count = (int32_t)((y >> 8) % 2) - 1;
            if (count <= 0) first = 2 + (int32_t)(rnd() % (NSEG - 2));
            else if ((y >> 9) % 10 == 0) first = NSEG - count;
            else first = (int32_t)(rnd() % (uint32_t)(NSEG - count + 1));
            put16le(uhdr + 8 * j, (uint32_t)count);
            put16le(uhdr + 8 * j + 2, 0);
            put32le(uhdr + 8 * j + 4, (uint32_t)first);
        }
        for (j = 0; j < NENTRY; ++j) {
            const int32_t count = rnd() % 10 == 0 ? 0 : 1 + (int32_t)(rnd() % 12);
            entries[j] = off;
            put32le(lcnd + 4 * off, (uint32_t)count);
            for (c = 0; c < count; ++c) put32le(lcnd + 4 * (off + 1 + c), (uint32_t)(rnd() % NCAND));
            off += count + 1;
        }
        v.lcnd = lcnd;
        v.uhdr = uhdr;
        v.segments = segs;
        v.units = units;
        for (j = 0; j < NPOS; ++j) {
            const uint32_t range = rnd() % 2 ? 3 : 65536;
            pos[j].code = (uint16_t)(rnd() % 6 == 0 ? 0xE7FF : rnd() % 60);
            pos[j].w06 = (uint16_t)(rnd() % range);
            pos[j].ratio_num = (uint16_t)(rnd() % range);
            pos[j].join = (uint16_t)(rnd() % range);
            pos[j].w8A = (uint16_t)(rnd() % range);
            pos[j].kind = (uint16_t)(rnd() % range);
        }
        steps = 10 + (int)(rnd() % (STEPS - 10));
        last = (x >> 8) % 2 ? NPOS - 4 : 2 + steps;
        results[nres++] = oo_search_start(&s);
        for (j = 0, k = 2; j < steps; ++j) {
            if (rnd() % 6 == 0) {
                results[nres++] = oo_search_no_rule(&s, &pos[k]);
                ++k;
            } else {
                const int32_t e = entries[rnd() % NENTRY];
                results[nres++] = oo_search_add(&s, &v, e, pos, k, last);
                k += 1 + (int)(rnd() % 3);
            }
            if (k > last) k = last;
            if (++since >= 10 || rnd() % 8 == 0) {
                const uint32_t keep = rnd() % 4 == 0 ? 1 + (uint32_t)(rnd() % 25) : 10;
                since = 0;
                results[nres++] = oo_search_keep(&s, keep);
            }
        }
        best = oo_search_keep(&s, 1);
        results[nres++] = best;
        path = oo_search_path(best);
        results[nres++] = path;
        oo_search_apply(&v, path, &pos[1]);
        results[nres++] = oo_search_free_list(path);
        results[nres++] = oo_search_end(&s);
        mix(results, sizeof results);
        mix(&s, sizeof s);
        /* what the search writes, from +0x88 on: words in the same order on
         * every platform (before it, a pointer makes the layout differ) */
        for (j = 0; j < NPOS; ++j)
            mix((const uint8_t *)&pos[j] + offsetof(oo_position, join),
                offsetof(oo_position, start) + 4 - offsetof(oo_position, join));
    }
}

/* the unit selection: the rules and the search over a synthesiser's
 * positions, on fixed rules and random search tables */
static void select_vectors(long rounds)
{
    enum { NUNIT = 300, NSEG = 80, NCAND = 40, NENTRY = 12, NINDEX = 16 };
    /* one key: 'a', 'b', 'c'; two keys: 'a', 'b'; every rule with a value,
     * an index into LCND's first 16 words */
    static const uint16_t part3[] = {
        0xE720, 0xE801, 'a', 0xE721, 0xE801, 3, 0xE801, 'a', 0xE801, 5, 0xE7FF, /* 'a' at 0 */
        0xE733, 0xE801, 'b', 0xE73A, 0xE801, 7, 0xE801, 'b', 0xE801, 1, 0xE7FF, /* 'b' at 11 */
    };
    static const uint32_t words1[3] = {0, 2 * 11, 0xFFFFFFFFu};
    static const uint16_t keys1[3] = {'a', 'b', 'c'};
    static const uint16_t part4[] = {
        0xE802, 'a', 'a', 0xE801, 9, 0xE7FF,                     /* (a, a) at 0 */
        0xE724, 0xE802, 'a', 0xE72E, 0xE75E, 0xE801, 11, 0xE7FF, /* (a, b) at 6 */
        0xE802, 'b', 0xE73C, 0xE801, 13, 0xE7FF,                 /* (b, b) at 14 */
    };
    static const uint32_t words2[4] = {0, 2 * 6, 0xFFFFFFFFu, 2 * 14};
    static const uint16_t keys2[2] = {'a', 'b'};
    static const uint16_t codes[5] = {'a', 'b', 'c', 32, 'a'};
    static oo_unit_record units[NUNIT];
    static oo_segment segs[NSEG + 3];
    static uint8_t uhdr[8 * NCAND], lcnd[4 * (NINDEX + NENTRY * 14)];
    static oo_voice_header v;
    static oo_synth syn;
    long r;
    int j, c, k;

    v.lunt.count1 = 3;
    v.lunt.keys1 = (const uint8_t *)keys1;
    v.lunt.words1 = (const uint8_t *)words1;
    v.lunt.part[3] = (const uint8_t *)part3;
    v.lunt.count2 = 2;
    v.lunt.keys2 = (const uint8_t *)keys2;
    v.lunt.words2 = (const uint8_t *)words2;
    v.lunt.part[4] = (const uint8_t *)part4;
    v.lcnd = lcnd;
    v.uhdr = uhdr;
    v.segments = segs;
    v.units = units;
    syn.voice = &v;
    for (r = 0; r < rounds / 8 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        int32_t entries[NENTRY], ret;
        int off = NINDEX, n;

        for (j = 0; j < 11; ++j) v.pho_scale[j] = (uint16_t)(rnd() % 1000);
        for (j = 0; j < 7; ++j) v.pro_scale[j] = (uint16_t)(rnd() % 1000);
        for (j = 0; j < 18; ++j) v.anl_scale[j] = (uint16_t)(rnd() % 600);
        v.weight = x % 20 == 0 ? 0 : 1 + (int32_t)(rnd() % 6400);
        for (j = 0; j < NUNIT; ++j) {
            units[j].peak = (int16_t)rnd();
            for (c = 0; c < 15; ++c) units[j].params[c] = (int16_t)rnd();
        }
        for (j = 0; j < NSEG + 3; ++j) {
            oo_segment *g = &segs[j];
            const uint32_t y = (uint32_t)rnd();
            const uint32_t range = y % 2 ? 3 : 65536;
            if (y % 5 == 1) {
                g->unit_count = 0;
                g->unit = -1;
            } else {
                g->unit_count = (int16_t)(1 + (y >> 4) % 12);
                g->unit = (int32_t)(rnd() % (uint32_t)(NUNIT - g->unit_count + 1));
            }
            for (c = 0; c < 12; ++c) g->params[c] = (uint16_t)(rnd() % range);
            g->w1C = (uint16_t)(rnd() % range);
            g->duration = (uint16_t)(rnd() % range);
            for (c = 0; c < 12; ++c) g->unk20[c] = (uint8_t)rnd();
            g->link = (int32_t)rnd();
        }
        for (j = 0; j < NCAND; ++j) {
            const int32_t count = 1 + (int32_t)(rnd() % 4);
            const int32_t first = (int32_t)(rnd() % (uint32_t)(NSEG - count + 1));
            put16le(uhdr + 8 * j, (uint32_t)count);
            put16le(uhdr + 8 * j + 2, 0);
            put32le(uhdr + 8 * j + 4, (uint32_t)first);
        }
        for (j = 0; j < NENTRY; ++j) {
            const int32_t count = rnd() % 10 == 0 ? 0 : 1 + (int32_t)(rnd() % 12);
            entries[j] = off;
            put32le(lcnd + 4 * off, (uint32_t)count);
            for (c = 0; c < count; ++c) put32le(lcnd + 4 * (off + 1 + c), (uint32_t)(rnd() % NCAND));
            off += count + 1;
        }
        for (j = 0; j < NINDEX; ++j) put32le(lcnd + 4 * j, (uint32_t)entries[rnd() % NENTRY]);
        /* positions[1] a boundary, the utterance's, then boundaries */
        memset(syn.positions, 0, sizeof syn.positions);
        n = 4 + (int)(rnd() % 100);
        for (k = 1; k < n + 13; ++k) {
            oo_position *p = &syn.positions[k];
            const uint32_t y = (uint32_t)rnd();
            uint16_t f = (uint16_t)(y % 10);
            if ((y >> 4) % 5 == 0) f |= 0xC000;
            if ((y >> 7) % 3 == 0) f |= 0x800;
            if ((y >> 9) % 4 == 0) f |= 0x050;
            if ((y >> 11) % 3 == 0) f |= (uint16_t)((y >> 13) & 0x780);
            if ((y >> 24) % 4 == 0) f |= 0x040;
            if ((y >> 26) % 4 == 0) f |= 0x020;
            if ((y >> 28) % 4 == 0) f |= 0x400;
            p->code = k == 1 || k > n ? 0xE7FF : codes[(y >> 29) % 5];
            p->flags = k == 1 || k > n ? 0 : f;
            p->kind = (uint16_t)(rnd() % 12);
            p->w06 = (uint16_t)(rnd() % 3);
            p->join = (uint16_t)(rnd() % 3);
        }
        syn.f61AAC = n - 2 + (int32_t)((x >> 8) % 8); /* + 3: one of the boundaries */
        ret = oo_synth_select_units(&syn);
        mix(&ret, 4);
        mix(&syn.search, sizeof syn.search);
        for (k = 0; k < OO_SYNTH_POSITIONS; ++k)
            mix((const uint8_t *)&syn.positions[k] + offsetof(oo_position, join),
                offsetof(oo_position, start) + 4 - offsetof(oo_position, join));
    }
}

/* the runtime's qsort and wcstoul */
static int vq_key;
static int vq_compare(const void *a, const void *b)
{
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    if (vq_key == 0) return (x[0] & 3) - (y[0] & 3);
    return x[1] == y[1] ? (x[0] > y[0]) - (x[0] < y[0]) : x[1] < y[1] ? -1 : 1;
}

static void crt_vectors(long rounds)
{
    static uint8_t arr[300 * 12];
    static const uint16_t odd[] = {' ', '\t', 0xA0, 0x1680, 0x2003, 0x3000, 0x200B, '-', '+', 'x', 'X', 'z',
                                   0x0660, 0x0669, 0x06F5, 0x0E59, 0x1819, 0xFF10, 0xFF19, 0x00B2, 0xFFFF};
    long r;
    int i;

    for (r = 0; r < rounds; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const uint32_t width = 1 + x % 12, n = (x >> 4) % 4 == 0 ? (x >> 8) % 10 : (x >> 8) % 300;
        vq_key = width < 2 ? 0 : (int)((x >> 20) % 2);
        for (i = 0; i < (int)(n * width); ++i) {
            const uint32_t y = (uint32_t)rnd();
            arr[i] = (uint8_t)(y % 2 ? (y >> 1) % 4 : y >> 8);
        }
        oo_crt_qsort(arr, n, width, vq_compare);
        mix(arr, (size_t)n * width);
    }
    for (r = 0; r < 4 * rounds; ++r) {
        static const int32_t bases[] = {0, 10, 10, 16, 8, 2, 36, 7};
        uint16_t text[24];
        const uint16_t *end = NULL;
        const uint32_t x = (uint32_t)rnd();
        const int len = (int)(x % 20);
        const int32_t base = bases[(x >> 5) % 8];
        uint32_t v;
        int32_t at;
        for (i = 0; i < len; ++i) {
            const uint32_t y = (uint32_t)rnd();
            text[i] = (uint16_t)(y % 2 ? '0' + (y >> 1) % 10 : y % 4 == 2 ? odd[(y >> 2) % 21] : 'a' + (y >> 2) % 26);
        }
        text[len] = 0;
        v = oo_crt_wcstoul(text, (x >> 8) % 4 ? &end : NULL, base);
        at = end ? (int32_t)(end - text) : -1;
        mix(&v, 4);
        mix(&at, 4);
    }
}

/* the installed languages, from a folder listing and one .tts header */
static void language_vectors(long rounds)
{
    static oo_language_list list;
    static const uint16_t chars[] = {'0', '1', '2', '7', '9', ' ', '-', '+', 'a', 0x0661, 0x3000, 0xFF13, '.'};
    long r;
    int k, i;

    for (r = 0; r < rounds / 4 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        oo_file_header h;
        int32_t ret;
        g_nvdir = (int)(x % 9);
        for (k = 0; k < g_nvdir; ++k) {
            const uint32_t y = (uint32_t)rnd();
            const int len = 1 + (int)(y % 5);
            for (i = 0; i < len; ++i) {
                const uint32_t z = (uint32_t)rnd();
                g_vdir_name[k][i] = z % 3 ? (uint16_t)('0' + (z >> 2) % 10) : chars[(z >> 2) % 13];
            }
            g_vdir_name[k][len] = 0;
            g_vdir_attr[k] = (y >> 4) % 8 == 0 ? 0x80 : (y >> 4) % 8 == 1 ? 0x2010 : 0x10;
        }
        memset(&h, 0, sizeof h);
        h.size = (x >> 4) % 10 ? 1000 : 0;
        for (i = 0; i < 7; ++i) h.format[i] = (uint16_t)"Orpheus"[i];
        if ((x >> 8) % 8 == 0) h.format[3] = 'X';
        for (i = 0; i < 32; ++i) h.description[i] = (uint16_t)((x >> 11) % 4 == 0 || i < 10 ? 'a' + (int)(rnd() % 26) : 0);
        h.version[0] = (uint16_t)((x >> 13) % 8 ? 3 : 2);
        h.version[1] = 3;
        h.f78 = (uint32_t)rnd();
        memcpy(g_vfile[1], &h, sizeof h);
        g_vsize[1] = (x >> 16) % 8 ? 124 : 100;
        g_vfail[1] = (x >> 19) % 10 == 0 ? 4 : (x >> 19) % 10 == 1 ? 1 : 0;
        g_vfind_any = (x >> 23) % 5 != 0;
        g_tts_folder[0] = 0;
        if ((x >> 26) % 4) {
            g_tts_folder[0] = 'L';
            g_tts_folder[1] = '\\';
            g_tts_folder[2] = 0;
        }
        list.users = (x >> 28) % 6 == 0 ? 1 : 0;
        ret = oo_language_list_build(&list);
        mix(&ret, 4);
        mix(&list, sizeof list);
        mix(g_tts_folder, sizeof g_tts_folder);
        if ((x >> 30) % 2) {
            oo_language_list_release(&list);
            mix(&list, sizeof list);
        }
    }
    g_nvdir = 0;
    g_vfind_any = 0;
    g_vfail[1] = 0;
}

/* the voice lists' files: one written as the original writes them, maybe
 * shuffled or short a chunk, read (the .ini when the .vcn will not open)
 * and written back */
static void vcn_vectors(long rounds)
{
    static const uint32_t tags[21][2] = {
        {0x564D4E55, 4},  {0x58495655, 4},  {0x44495556, 4},  {0x44444C56, 4},  {0x54575356, 4},  {0x58494256, 4},
        {0x4C494656, 84}, {0x4D414E56, 64}, {0x4D4E4256, 64}, {0x46534356, 4},  {0x48414356, 4},  {0x54414356, 4},
        {0x50444356, 4},  {0x4E494356, 4},  {0x45474356, 4},  {0x47414356, 4},  {0x5A484356, 4},  {0x43564356, 4},
        {0x4C504356, 4},  {0x544D4356, 4},  {0x41525458, 4}};
    static oo_voice_list list;
    long r;
    int k, j;

    memset(&list, 0, sizeof list);
    for (r = 0; r < rounds / 8 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const uint32_t n = x % 8 == 0 ? 0 : 1 + (x >> 3) % 12;
        const int which = (int)((x >> 7) % 2), chunks = (x >> 8) % 10 == 0 ? 20 : 21;
        int order[21];
        uint32_t off;
        uint8_t ok, done = 0;
        uint8_t *const f = g_vfile[2]; /* the .vcn, and a copy as the .ini below */
        memset(f, 0, sizeof g_vfile[0]);
        for (k = 0; k < 21; ++k) order[k] = k;
        if ((x >> 13) % 3 == 0) /* the count stays first: columns before it fill the old records in */
            for (k = 20; k > 1; --k) {
                const int t = 1 + (int)(rnd() % (uint32_t)k), y = order[k];
                order[k] = order[t];
                order[t] = y;
            }
        put32le(f, (uint32_t)chunks);
        off = 4 + 12 * (uint32_t)chunks;
        for (j = 0; j < chunks; ++j) {
            const int t = order[j];
            const uint32_t len = t < 2 ? 4 : n * tags[t][1];
            uint8_t *const col = f + off;
            put32le(f + 4 + 12 * j, tags[t][0]);
            put32le(f + 8 + 12 * j, off); /* never outside: the fields it skips keep what realloc left */
            put32le(f + 12 + 12 * j, len);
            if (t == 0) {
                put32le(col, n);
            } else if (t >= 6 && t <= 8) {
                const uint32_t width = tags[t][1] / 2;
                for (k = 0; k < (int)n; ++k) {
                    const uint32_t chars = (uint32_t)(rnd() % width);
                    uint32_t c;
                    for (c = 0; c < chars; ++c) put16le(col + 2 * (width * (uint32_t)k + c), 'A' + (uint32_t)(rnd() % 26));
                }
            } else {
                for (k = 0; k < (int)(len / 4); ++k) put32le(col + 4 * k, (uint32_t)rnd());
            }
            off += len + 8;
        }
        memcpy(g_vfile[1], f, sizeof g_vfile[1]);
        g_vsize[1] = g_vsize[2] = (x >> 15) % 12 == 0 ? 0 : off;
        g_vfail[2] = (x >> 19) % 4 == 0 ? 1 : (x >> 19) % 12 == 1 ? 4 : 0; /* the .vcn will not open, or read */
        g_vfail[1] = 0;
        ok = oo_voice_list_read(which, &list);
        mix(&ok, 1);
        mix(&list.count, 4);
        mix(&list.f008, 4);
        mix(&list.users, 4);
        for (k = 0; ok && k < list.count; ++k) {
            /* the numbers, and each name to its terminator (the rest of its field is not written) */
            const oo_voice_entry *e = &list.entries[k];
            const uint16_t *const names[3] = {e->name, e->voice_name, e->voice_name + 32};
            int q, c;
            mix(e, offsetof(oo_voice_entry, name));
            mix((const uint8_t *)e + 0xE8, 0x114 - 0xE8);
            for (q = 0; q < 3; ++q)
                for (c = 0; c < 64 && names[q][c]; ++c) mix(&names[q][c], 2);
        }
        if (ok && list.count <= 12) done = oo_voice_list_write(which, &list);
        mix(&done, 1);
    }
    if (list.buf) {
        oo_buffer_release(list.buf);
        free(list.buf);
    }
    g_vfail[1] = g_vfail[2] = 0;
}

/* the voice list's functions: random operations on two lists, from a pool
 * of entries with and without headers; the results and the entries hashed
 * (no pointers, names to their terminator) */
static void vlist_mix(const oo_voice_list *l)
{
    int32_t k;
    int c;
    mix(&l->users, 4);
    mix(&l->count, 4);
    mix(&l->f008, 4);
    for (k = 0; l->entries && k < l->count; ++k) {
        const oo_voice_entry *e = &l->entries[k];
        const uint8_t has = (uint8_t)((e->header != NULL) | (e->lang_data != NULL) << 1);
        mix(e, offsetof(oo_voice_entry, name));
        for (c = 0; c < 42 && e->name[c]; ++c) mix(&e->name[c], 2);
        for (c = 0; c < 64 && e->voice_name[c]; ++c) mix(&e->voice_name[c], 2);
        mix((const uint8_t *)e + 0xE8, 0x114 - 0xE8);
        mix(&has, 1);
    }
}

static void vlist_vectors(long rounds)
{
    static oo_voice_entry pool[6];
    static oo_voice_header headers[6];
    static oo_language_data langs[6];
    static uint32_t extras[6][8];
    static const char *const names[4] = {"Brad", "Lucy", "Dave", "Alan"};
    long r;

    for (r = 0; r < rounds / 4 + 1; ++r) {
        oo_voice_list l[2];
        int k, op;
        memset(pool, 0, sizeof pool);
        for (k = 0; k < 6; ++k) {
            oo_voice_entry *const e = &pool[k];
            const uint32_t x = (uint32_t)rnd();
            const char *n = names[x % 4];
            int c;
            e->f000 = (uint16_t)((x >> 2) % 4);
            e->lang = (int16_t)((x >> 4) % 2 ? 1 : 44);
            e->file = -1;
            e->idle = (int32_t)(x >> 6) % 50;
            e->index = (int32_t)(x >> 9) % 3;
            for (c = 0; n[c]; ++c) e->voice_name[c] = e->voice_name[32 + c] = (uint16_t)n[c];
            if ((x >> 12) % 4 == 0) e->voice_name[32] = 'X';
            e->name[0] = 'v';
            put32le((uint8_t *)e + 0xE8, (x >> 14) % 3 == 0 ? 0x1000 : (x >> 16) & 0x30);
            if ((x >> 18) % 3 == 0) {
                memset(&headers[k], 0, sizeof headers[k]);
                headers[k].unit_count = (x >> 20) % 8;
                headers[k].extra = (x >> 23) % 2 ? extras[k] : NULL;
                e->header = &headers[k];
            }
            if ((x >> 24) % 3 == 0) {
                memset(&langs[k], 0, sizeof langs[k]);
                e->lang_data = &langs[k];
            }
        }
        oo_voice_list_init(&l[0]);
        oo_voice_list_init(&l[1]);
        for (op = 0; op < 30; ++op) {
            const uint32_t x = (uint32_t)rnd();
            oo_voice_list *const a = &l[x % 2], *const b = &l[(x >> 1) % 2];
            const uint32_t what = (x >> 2) % 11;
            const oo_voice_entry *const e = &pool[(x >> 6) % 6];
            int32_t got = 0;
            if (what <= 2 || !a->count) got = oo_voice_list_append(a, e, (uint8_t)((x >> 9) % 3 == 0));
            else if (what == 3) oo_voice_list_copy_objects(a, (int32_t)((x >> 9) % (uint32_t)a->count), e);
            else if (what == 4) got = oo_voice_list_remove(a, (int32_t)((x >> 9) % (uint32_t)a->count));
            else if (what == 5) got = oo_voice_list_same(a, b);
            else if (what == 6) got = oo_voice_list_find_name(a, e->voice_name + 32, e->lang);
            else if (what == 7 && a != b) got = oo_voice_list_copy(a, b, (uint8_t)((x >> 9) % 3 == 0));
            else if (what == 8) oo_voice_list_sort(a);
            else if (what == 9) got = oo_voice_list_release_entry(a, 0);
            else got = (x >> 9) % 2 ? oo_voice_list_release(a) : oo_voice_list_clear(a);
            mix(&got, 4);
        }
        vlist_mix(&l[0]);
        vlist_mix(&l[1]);
        oo_voice_list_clear(&l[0]);
        oo_voice_list_clear(&l[1]);
    }
}

/* the settings at start-up (src/engine/settings.c): random stores, audio
 * drivers, device lists and folders; the record, the lists, the flags, the
 * folders and every platform call hashed */
static struct {
    int store;
    int present[9];
    uint32_t size[9];
    uint8_t data[9][600];
    int driver[2];
    oo_device_list lists[2];
    int32_t platform;
    int engine_ok, user_ok;
} g_sv;
static oo_settings g_settings_rec;
static oo_device_list g_devices[2];
static uint8_t g_set_flags[4];
struct oo_settings *oo_global_settings(void) { return &g_settings_rec; }
struct oo_device_list *oo_global_devices(int32_t kind) { return &g_devices[kind ? 1 : 0]; }
uint8_t *oo_global_direct_sound(void) { return &g_set_flags[0]; }
uint8_t *oo_global_plays_8000(void) { return &g_set_flags[1]; }
uint8_t *oo_global_plays_16000(void) { return &g_set_flags[2]; }
uint8_t *oo_global_settings_loaded(void) { return &g_set_flags[3]; }
/* the messages: 'P' and the message's number */
oo_prompt *oo_global_prompts(void)
{
    static uint16_t texts[320][3];
    static oo_prompt table[320];
    int k;
    for (k = 0; k < 320; ++k) {
        texts[k][0] = 'P';
        texts[k][1] = (uint16_t)(k + 1);
        texts[k][2] = 0;
        table[k].key = NULL;
        table[k].text = texts[k];
    }
    return table;
}
uint16_t *oo_global_prompt_buffer(void)
{
    static uint16_t buffer[16];
    return buffer;
}
int32_t oo_global_prompt_language(void) { return 0; }
static void mix_wstr(const uint16_t *w)
{
    size_t n = 0;
    while (w[n]) ++n;
    mix(w, 2 * n + 2);
}
static int sv_value(const uint16_t *name)
{
    static const char *const names[9] = {"Speech On/Off", "Sample Rate", "Sound Effects Volume",
                                         "Synthesis Threshold", "Muting Type", "Output Type",
                                         "DS Muting Type", "Wave Out Dev Name", "DirectSound Dev Name"};
    int k, c;
    for (k = 0; k < 9; ++k) {
        for (c = 0; names[k][c] && name[c] == (uint16_t)names[k][c]; ++c) {
        }
        if (!names[k][c] && !name[c]) return k;
    }
    return -1;
}
void *oo_plat_settings_open(void)
{
    mix(&g_sv.store, sizeof g_sv.store);
    return g_sv.store ? (void *)&g_sv : NULL;
}
int32_t oo_plat_settings_query(void *store, const uint16_t *name, void *data, uint32_t *size)
{
    const int k = sv_value(name);
    (void)store;
    mix_wstr(name);
    mix(size, 4);
    if (k < 0 || !g_sv.present[k]) return 2;
    if (*size < g_sv.size[k]) {
        *size = g_sv.size[k];
        return 234;
    }
    memcpy(data, g_sv.data[k], g_sv.size[k]);
    *size = g_sv.size[k];
    return 0;
}
void oo_plat_settings_close(void *store) { mix(&store, 0); }
uint8_t oo_plat_engine_folder(uint16_t path[260])
{
    static const uint16_t engine[] = {'E', ':', '\\', 'O', 'r', 'p', 0};
    if (!g_sv.engine_ok) return 0;
    memcpy(path, engine, sizeof engine);
    return 1;
}
uint8_t oo_plat_user_folder(uint16_t path[262])
{
    static const uint16_t user[] = {'U', ':', '\\', 'O', 'r', 'p', 'h', 'e', 'u', 's', 0};
    if (!g_sv.user_ok) return 0;
    memcpy(path, user, sizeof user);
    return 1;
}
void oo_plat_make_folder(const uint16_t *path) { mix_wstr(path); }
uint8_t oo_plat_audio_driver_open(int32_t kind)
{
    mix(&kind, 4);
    return (uint8_t)(g_sv.driver[kind] != 0);
}
uint8_t oo_plat_audio_driver_list(int32_t kind, void *list)
{
    if (g_sv.driver[kind] != 2) return 0;
    memcpy(list, &g_sv.lists[kind], sizeof(oo_device_list));
    return 1;
}
void oo_plat_audio_driver_close(int32_t kind) { mix(&kind, 4); }
int32_t oo_plat_os_platform(void) { return g_sv.platform; }
void oo_plat_alert(const uint16_t *text, const uint16_t *caption, uint32_t type)
{
    mix_wstr(text);
    mix_wstr(caption);
    mix(&type, 4);
}

static const char *const k_sv_devices[5] = {"Microsoft Sound Mapper", "Primary Sound Driver", "Speakers",
                                            "Headphones", "Line Out"};
static void sv_name(uint16_t *dst, const char *src)
{
    do *dst++ = (uint16_t)(uint8_t)*src;
    while (*src++);
}
static void sv_list(oo_device_list *l, int ds)
{
    const uint32_t x = (uint32_t)rnd();
    int k;
    memset(l, 0, sizeof *l);
    l->count = ds && x % 6 == 0 ? 102 + (int32_t)((x >> 3) % 2) : (int32_t)((x >> 4) % 11);
    for (k = 0; k < 10; ++k) {
        const uint32_t y = (uint32_t)rnd();
        if (k < l->count || y % 4 == 0) sv_name(l->names[k], k_sv_devices[(y >> 2) % 5]);
        l->caps[k] = (int32_t)((y >> 5) % 4);
    }
}
static void settings_vectors(long rounds)
{
    static const int32_t picks[7][4] = {{0, 1, 2, -1},          {8000, 11025, 16000, 22050}, {0, 40, 100, 101},
                                        {0, 100, 101, -5},      {0, 1, 2, 1},                {0, 1, 2, 0},
                                        {0, 1, 2, 0}};
    uint16_t folders[3][264];
    long r;
    memcpy(folders[0], g_install_folder, sizeof folders[0]);
    memcpy(folders[1], g_settings_folder, sizeof folders[1]);
    memcpy(folders[2], g_lexicon_folder, sizeof folders[2]);
    for (r = 0; r < rounds / 4 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const int32_t mode = (int32_t)(x % 3);
        const uint8_t from_store = (uint8_t)((x >> 2) % 4 != 0);
        int k;
        memset(&g_sv, 0, sizeof g_sv);
        g_sv.store = (x >> 4) % 4 != 0;
        g_sv.platform = (x >> 6) % 2 ? 2 : 1;
        g_sv.engine_ok = (x >> 7) % 8 != 0;
        g_sv.user_ok = (x >> 10) % 4 != 0;
        for (k = 0; k < 9; ++k) {
            const uint32_t y = (uint32_t)rnd();
            g_sv.present[k] = y % 3 != 0;
            if (k < 7) {
                const int32_t v = picks[k][(y >> 2) % 4];
                g_sv.size[k] = (y >> 4) % 8 == 0 ? 2 + 2 * ((y >> 7) % 3) : 4;
                memcpy(g_sv.data[k], &v, 4);
            } else {
                uint16_t name[256] = {0};
                sv_name(name, (y >> 2) % 6 == 0 ? "" : k_sv_devices[(y >> 5) % 5]);
                memcpy(g_sv.data[k], name, sizeof name);
                /* the name's size: past its terminator, or more than the room */
                g_sv.size[k] = (y >> 9) % 8 == 0 ? 520 : 64;
            }
        }
        for (k = 0; k < 2; ++k) {
            const uint32_t y = (uint32_t)rnd();
            g_sv.driver[k] = y % 5 == 0 ? 0 : y % 6 == 1 ? 1 : 2;
            sv_list(&g_sv.lists[k], k);
            sv_list(&g_devices[k], k);
        }
        g_set_flags[0] = (uint8_t)((x >> 12) % 2);
        g_set_flags[1] = g_set_flags[2] = 0;
        g_set_flags[3] = (uint8_t)((x >> 13) % 6 == 0);
        memset(&g_settings_rec, 0, sizeof g_settings_rec);
        oo_settings_folders(mode);
        oo_settings_load(&g_settings_rec, from_store);
        mix(&g_settings_rec, sizeof g_settings_rec);
        mix(g_devices, sizeof g_devices);
        mix(g_set_flags, sizeof g_set_flags);
        mix_wstr(g_install_folder);
        mix_wstr(g_settings_folder);
        mix_wstr(g_lexicon_folder);
    }
    memcpy(g_install_folder, folders[0], sizeof folders[0]);
    memcpy(g_settings_folder, folders[1], sizeof folders[1]);
    memcpy(g_lexicon_folder, folders[2], sizeof folders[2]);
}

/* the synthesiser's histories (block modes 2 to 7): random pushes into
 * rings of 3, with data or without, read and written anywhere in them */
static void history_vectors(long rounds)
{
    static uint8_t data[3 * 30];
    long r;
    for (r = 0; r < rounds + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        const uint32_t size = x % 2 ? 30u : 4u;
        oo_history h;
        int k, pushes = 1 + (int)((x >> 1) % 7);
        for (k = 0; k < (int)sizeof data; ++k) data[k] = (uint8_t)rnd();
        h.count = (x >> 4) % 8 == 0 ? 0 : 3;
        h.data = (x >> 7) % 8 == 0 ? NULL : data;
        h.p8 = h.data ? data + size * ((x >> 10) % 3) : NULL;
        h.pC = h.data ? data + size * ((x >> 12) % 3) : NULL;
        for (k = 0; k < pushes; ++k) {
            if (size == 4) {
                const int32_t v = (int32_t)rnd();
                const int32_t got = oo_history_push_int(&h, v);
                mix(&got, 4);
            } else {
                int16_t in[15], out[15];
                int i;
                for (i = 0; i < 15; ++i) in[i] = (int16_t)rnd();
                oo_history_push_params(&h, out, in);
                mix(out, sizeof out);
            }
        }
        mix(data, sizeof data);
        {
            const int32_t at[2] = {h.data ? (int32_t)((uint8_t *)h.p8 - data) : -1,
                                   h.data ? (int32_t)((uint8_t *)h.pC - data) : -1};
            mix(at, sizeof at);
        }
    }
}

/* the unit decoder's set-up for the parametric encodings: its spread values
 * (summed in the FPU) and its entries, at each precision */
static void decsetup_vectors(long rounds)
{
    static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
    long r;
    for (r = 0; r < rounds / 4 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        oo_decoder *d = (oo_decoder *)calloc(1, sizeof(oo_decoder));
        const int32_t a4 = (int32_t)(x % 40) + 1, encoding = 3 + (int32_t)((x >> 6) % 2);
        int32_t i, k;
        x87_set_pc(pcs[(x >> 7) % 3]);
        oo_decoder_setup(d, encoding, (int32_t)rnd(), a4, (int32_t)((x >> 9) % 300), 22050);
        x87_set_pc(X87_PC53);
        mix(&d->count1, 2);
        mix(&d->count2, 2);
        mix(&d->fAD4, 2);
        mix(&d->d008, 8);
        for (i = 0; i < d->count1; ++i) {
            mix(&d->memAD8[i], 8);
            mix(&d->memADC[i], 8);
            mix(&d->memB00[i], 8);
            mix(&d->table1[i]->count, 2);
            for (k = 0; k < d->table1[i]->count; ++k) {
                mix(&d->table1[i]->a[k], 8);
                mix(&d->table1[i]->b[k], 8);
            }
        }
        mix(&d->store.w214, 2);
        mix(&d->store.f208, 4);
        mix(&d->store.aux->n, 4);
        mix(&d->store.aux->x, 8);
        oo_decoder_free(d);
        oo_dec_store_destroy(&d->store);
        oo_dec_aux_destroy(&d->aux);
        free(d);
    }
}

/* The parametric decoder: frames through a decoder set up at each
 * precision, then the synthesis's noise path (the decode never takes it)
 * and the excitations on their own. */
static void lpc_vectors(long rounds)
{
    static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
    static uint8_t frame[256];
    static int16_t dst[512], out[700], buf[256];
    long r;
    for (r = 0; r < rounds / 4 + 1; ++r) {
        const uint32_t x = (uint32_t)rnd();
        oo_decoder *d = (oo_decoder *)calloc(1, sizeof(oo_decoder));
        const int32_t a4 = (int32_t)(x % 24) + 1, encoding = 3 + (int32_t)((x >> 6) % 2);
        int32_t i, k;
        x87_set_pc(pcs[(x >> 7) % 3]);
        oo_crt_srand(x);
        oo_decoder_setup(d, encoding, (int32_t)((x >> 9) % 4), a4, (int32_t)((x >> 11) % 30), 22050);
        for (k = 0; k < 6; ++k) {
            const uint32_t y = (uint32_t)rnd();
            const int32_t n = (int32_t)(y % 400), n2 = y & 0x10000u ? n : (int32_t)((y >> 9) % 400);
            for (i = 0; i < (int32_t)sizeof frame; ++i) frame[i] = (uint8_t)rnd();
            for (i = 0; i < a4; ++i) frame[2 * i + 1] = (uint8_t)(frame[2 * i + 1] % 64);
            oo_lpc_decode(d, y % 5 ? frame : NULL, dst, n, n2, (int16_t)(y % 101), (uint8_t)((y >> 20) & 1),
                          (uint8_t)((y >> 21) & 1), (double)((y >> 22) % 100) / 100.0);
            mix(dst, (size_t)n2 * 2);
            mix(&d->d010, 8);
            mix(&d->dAF8, 8);
            mix(d->memB00, (size_t)a4 * 8);
            mix(d->store.unk000, sizeof d->store.unk000);
        }
        {
            oo_dec_aux f;
            double lsf[24];
            const int32_t order = (int32_t)((x >> 13) % 24), count = (int32_t)((x >> 18) % 700);
            memset(&f, 0, sizeof f);
            f.n = order;
            f.a = calloc((size_t)order + 1, 8);
            f.b = calloc((size_t)order + 1, 8);
            f.c = calloc((size_t)order + 1, 8);
            for (i = 0; i < order; ++i) lsf[i] = (double)(rnd() % 1000) / 1600.0;
            oo_lpc_synth(&f, lsf, order, (int32_t)(x % 140) - 20, 1.5, NULL, out, (uint8_t)(x & 1), count, 22050);
            mix(out, (size_t)count * 2);
            mix(f.a, ((size_t)order + 1) * 8);
            free(f.a);
            free(f.b);
            free(f.c);
        }
        for (i = 0; i < (int32_t)sizeof frame; ++i) frame[i] = (uint8_t)rnd();
        d->store.f208 = (int32_t)(x % 4);
        d->store.w20C = 30;
        for (i = 124; i < 154; ++i) frame[i] = (uint8_t)(frame[i] % 2 ? 255 : frame[i]);
        oo_lpc_excite(&d->store, buf, &d->dAF8, frame, frame + 1, frame + 4, frame + 4, frame + 124, frame + 2,
                      (int32_t)(x % 300));
        mix(buf, sizeof buf);
        mix(&d->dAF8, 8);
        mix(&d->store.d200, 8);
        x87_set_pc(X87_PC53);
        oo_decoder_free(d);
        oo_dec_store_destroy(&d->store);
        oo_dec_aux_destroy(&d->aux);
        free(d);
    }
}

static void lunt_vectors(long rounds)
{
    /* one key: 'a', 'b', 'c'; rules: left context, 0xE800 + n1, target,
     * right context, 0xE800 + n2, value */
    static const uint16_t part3[] = {
        0xE720, 0xE801, 'a', 0xE721, 0xE801, 3, 0xE801, 'a', 0xE801, 5, 0xE7FF,       /* 'a' at 0 */
        0xE733, 0xE801, 'b', 0xE73A, 0xE801, 7, 0xE801, 'b', 0xE800, 0xE7FF,           /* 'b' at 11 */
    };
    static const uint32_t words1[3] = {0, 2 * 11, 0xFFFFFFFFu};
    static const uint16_t keys1[3] = {'a', 'b', 'c'};
    /* two keys: 'a', 'b'; a square of offsets */
    static const uint16_t part4[] = {
        0xE802, 'a', 'a', 0xE801, 9, 0xE7FF,                                         /* (a, a) at 0 */
        0xE724, 0xE802, 'a', 0xE72E, 0xE75E, 0xE801, 11, 0xE7FF,                     /* (a, b) at 6 */
        0xE802, 'b', 0xE73C, 0xE801, 13, 0xE7FF,                                     /* (b, b) at 14 */
    };
    static const uint32_t words2[4] = {0, 2 * 6, 0xFFFFFFFFu, 2 * 14};
    static const uint16_t keys2[2] = {'a', 'b'};
    static const int32_t lcnd[16] = {0, 1, 2, 3, 0, 5, 6, 7, 1, 2, 3, 4, 5, 6, 7, 0};
    static uint8_t uhdr[8 * 8];
    static oo_segment segs[40];
    static oo_synth s;
    static oo_voice_header v;
    static oo_position pos[48];
    static const uint16_t codes[5] = {'a', 'b', 'c', 32, 'a'};
    long r;
    int k, n;

    v.lunt.count1 = 3;
    v.lunt.keys1 = (const uint8_t *)keys1;
    v.lunt.words1 = (const uint8_t *)words1;
    v.lunt.part[3] = (const uint8_t *)part3;
    v.lunt.count2 = 2;
    v.lunt.keys2 = (const uint8_t *)keys2;
    v.lunt.words2 = (const uint8_t *)words2;
    v.lunt.part[4] = (const uint8_t *)part4;
    v.lcnd = (const uint8_t *)lcnd;
    v.uhdr = uhdr;
    v.segments = segs;
    s.voice = &v;
    for (k = 0; k < 8; ++k) {
        const int16_t c = (int16_t)(k % 4);
        const int32_t first = 4 * k;
        memcpy(uhdr + 8 * k, &c, 2);
        memcpy(uhdr + 8 * k + 4, &first, 4);
    }
    for (k = 0; k < 40; ++k) {
        int j;
        for (j = 0; j < 12; ++j) segs[k].params[j] = (uint16_t)(k * 100 + j);
    }
    for (r = 0; r < rounds; ++r) {
        n = 4 + (int)(rnd() % 40);
        for (k = 0; k < n + 8; ++k) {
            const uint32_t x = (uint32_t)rnd();
            uint16_t f = (uint16_t)(x % 10);
            if ((x >> 4) % 5 == 0) f |= 0xC000;
            if ((x >> 7) % 3 == 0) f |= 0x800;
            if ((x >> 9) % 4 == 0) f |= 0x050;
            if ((x >> 11) % 3 == 0) f |= (uint16_t)((x >> 13) & 0x780);
            if ((x >> 24) % 4 == 0) f |= 0x040;
            if ((x >> 26) % 4 == 0) f |= 0x020;
            if ((x >> 28) % 4 == 0) f |= 0x400;
            pos[k].code = codes[(x >> 29) % 5];
            pos[k].flags = f;
            if (k == 0 || k >= n - 1) {
                pos[k].code = 0xE7FF;
                pos[k].flags = 0;
            }
        }
        for (k = 1; k < n - 1; ++k) {
            int16_t found[2] = {0x5A5A, 0x5A5A};
            const int16_t got = oo_lunt_find(&v, &pos[k], found);
            mix(&got, 2);
            mix(found, 4);
        }
        /* the same positions in the synthesiser */
        for (k = 0; k < n + 8; ++k) {
            s.positions[1 + k].code = pos[k].code;
            s.positions[1 + k].flags = pos[k].flags;
        }
        oo_synth_choose_segments(&s);
        for (k = 2; k < n + 4; ++k) {
            mix(&s.positions[k].join, 2);
            mix(&s.positions[k].w8A, 2);
            mix(&s.positions[k].w8C, 2);
            mix(&s.positions[k].w8E, 2);
            mix(&s.positions[k].w90, 2);
            mix(&s.positions[k].w92, 2);
            mix(&s.positions[k].w94, 2);
            mix(&s.positions[k].w96, 2);
            mix(&s.positions[k].w98, 2);
            mix(&s.positions[k].w9A, 2);
            mix(&s.positions[k].kind, 2);
        }
    }
}

static void ftol2_vectors(long n)
{
    long i;
    for (i = 0; i < n; ++i) {
        uint8_t b[10];
        uint64_t sig = rnd() | 0x8000000000000000u;
        unsigned e = (unsigned)((int)(rnd() % 50) - 8 + 16383) | (unsigned)((rnd() & 1) << 15);
        int32_t v, k;
        if (rnd() % 5 == 0) sig &= ~((1ull << 40) - 1);
        for (k = 0; k < 8; ++k) b[k] = (uint8_t)(sig >> (8 * k));
        b[8] = (uint8_t)e;
        b[9] = (uint8_t)(e >> 8);
        v = oo_crt_ftol2(x87_from_bits(b));
        mix(&v, sizeof v);
    }
}

int main(int argc, char **argv)
{
    long n = argc > 1 ? atol(argv[1]) : 1000000;
    static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
    long i;
    int p;
    for (p = 0; p < 3; ++p) {
        x87_set_pc(pcs[p]);
        for (i = 0; i < n; ++i) {
            x87_t a = operand(), b = operand(), r[5];
            uint8_t bits[10];
            double d;
            float f;
            int16_t s;
            int32_t w;
            int k, c;
            r[0] = x87_add(a, b);
            r[1] = x87_sub(a, b);
            r[2] = x87_mul(a, b);
            r[3] = x87_div(a, b);
            r[4] = x87_sqrt(x87_abs(a));
            for (k = 0; k < 5; ++k) {
                x87_to_bits(r[k], bits);
                mix(bits, 10);
            }
            d = x87_to_f64(a);
            f = x87_to_f32(b);
            a.exp = (int32_t)(rnd() % 40) - 4; /* integer range for fistp */
            s = x87_to_i16(a);
            w = x87_to_i32(a);
            c = x87_cmp(a, b);
            mix(&d, 8);
            mix(&f, 4);
            mix(&s, 2);
            mix(&w, 4);
            mix(&c, sizeof c);
        }
    }
    printf("x87 vectors: %ld per precision, hash %016llx\n", n, (unsigned long long)hash);

    hash = 1469598103934665603u;
    for (i = 0; i < n; ++i) {
        /* exp over [-750, 709] and the engine's [-4, 0]; cos over
         * [-90000, 90000] and the engine's [0, 2pi] */
        /* volatile: the inputs must not depend on FMA contraction either */
        double u = (double)(rnd() >> 11) / 9007199254740992.0, e, c;
        volatile double pe = (i & 1) ? -4.0 * u : 1459.0 * u, pc = (i & 1) ? 6.2832 * u : 180000.0 * u;
        double xe = (i & 1) ? pe : pe - 750.0;
        double xc = (i & 1) ? pc : pc - 90000.0;
        e = oo_crt_exp(xe);
        c = oo_crt_cos(xc);
        mix(&e, 8);
        mix(&c, 8);
    }
    printf("crt vectors: %ld exp + cos, hash %016llx\n", n, (unsigned long long)hash);

    hash = 1469598103934665603u;
    for (i = 0; i < n; ++i) {
        /* random values, plus edges: 0, +-1, INT_MIN, INT_MAX, +-10, +-10000 */
        static const int32_t edges[] = {0, 1, -1, 2147483647, -2147483647 - 1, 10, -10, 10000, -10000};
        int32_t a = (i % 7 == 0) ? edges[(uint32_t)rnd() % 9u] : (int32_t)(uint32_t)rnd();
        int32_t b = (i % 5 == 0) ? edges[(uint32_t)rnd() % 9u] : (int32_t)(uint32_t)rnd();
        int32_t d = (int32_t)((uint32_t)rnd() % 20001u) - 10000, r[7];
        if (d == 0 || d == -1) d = 10; /* INT_MIN / -1 traps, in the original too */
        r[0] = oo_sar32(a, (int)((uint32_t)b & 31u));
        r[1] = oo_imul32(a, b);
        r[2] = oo_add32(a, b);
        r[3] = oo_sub32(a, b);
        r[4] = oo_half_abs(a);
        r[5] = oo_div_round(a, d);
        r[6] = oo_div_round(a, (i & 1) ? 10 : 10000);
        mix(r, sizeof r);
    }
    printf("int vectors: %ld, hash %016llx\n", n, (unsigned long long)hash);

    hash = 1469598103934665603u;
    {
        long rounds = n / 30000 > 0 ? n / 30000 : 1;
        resample_vectors(rounds);
        printf("resample vectors: %ld per L/M, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    /* the resampler's set-up: constructors, factors and filters for pairs of rates */
    hash = 1469598103934665603u;
    {
        static const int32_t rates[8] = {6000, 8000, 11025, 16000, 22050, 32000, 44100, 48000};
        int32_t a, b, k;
        for (a = 0; a < 8; ++a) {
            for (b = 0; b < 8; ++b) {
                oo_interpolator itp;
                oo_decimator dec;
                oo_interp_init(&itp, 25 - (a + b) % 3);
                oo_decim_init(&dec, 25 - (a + b) % 3);
                oo_resample_setup(&dec, &itp, rates[a], rates[b]);
                mix(&itp.taps, sizeof itp.taps);
                mix(&itp.phase_taps, sizeof itp.phase_taps);
                mix(&itp.up, sizeof itp.up);
                mix(&itp.factor, sizeof itp.factor);
                for (k = 0; k < itp.up; ++k) mix(itp.coef[k], sizeof(int32_t) * (size_t)itp.phase_taps);
                mix(&dec.taps, sizeof dec.taps);
                mix(&dec.down, sizeof dec.down);
                mix(&dec.factor, sizeof dec.factor);
                mix(dec.coef, sizeof(int32_t) * (size_t)dec.taps);
                oo_interp_destroy(&itp);
                oo_decim_destroy(&dec);
            }
        }
        printf("resampler set-up vectors: 64, hash %016llx\n", (unsigned long long)hash);
    }

    /* the growable buffer's sizes: ceil(need / step) on the x87, at every
     * precision, with quotients just above a whole number */
    hash = 1469598103934665603u;
    {
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        const long count_n = n / 100 > 0 ? n / 100 : 1;
        long k;
        g_fake_alloc = 1;
        for (k = 0; k < count_n; ++k) {
            oo_buffer b;
            const int32_t step_n = rnd_in(1, 1100), elem = 1 << (rnd() % 4);
            int32_t count;
            x87_set_pc(pcs[k % 3]);
            oo_buffer_init(&b, step_n, elem);
            if (rnd() % 2) {
                count = (int32_t)rnd();
            } else { /* one draw per statement: C leaves the order of operands open */
                count = rnd_in(1 << 20, 1 << 22) * step_n;
                count += rnd_in(1, 2);
            }
            oo_buffer_reserve(&b, count);
            mix(&b.bytes, sizeof b.bytes);
            count = (int32_t)rnd();
            oo_buffer_reserve(&b, count);
            mix(&b.bytes, sizeof b.bytes);
        }
        g_fake_alloc = 0;
        x87_set_pc(X87_PC53);
        printf("buffer vectors: %ld, hash %016llx\n", count_n, (unsigned long long)hash);
    }

    /* the synthesiser's constructor: the pitch table (exp, then 1200
     * products), its two filters and the unit filter's gain, at several
     * rates and every precision */
    hash = 1469598103934665603u;
    {
        static const int32_t rates[4] = {8000, 11025, 22050, 44100};
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        int k;
        for (k = 0; k < 6; ++k) {
            oo_synth *syn = (oo_synth *)calloc(1, sizeof(oo_synth));
            oo_channel_aux *aux = (oo_channel_aux *)calloc(1, sizeof(oo_channel_aux));
            int32_t slot = -1;
            if (!syn || !aux) return 2;
            x87_set_pc(pcs[k % 3]);
            oo_synth_init(syn, aux, &slot, NULL, rates[k % 4]);
            mix(syn->pitch.ratio, sizeof syn->pitch.ratio);
            mix(&syn->dc_filter, sizeof syn->dc_filter);
            mix(&syn->unit_filter, sizeof syn->unit_filter);
            mix(&syn->unit_filter_gain, sizeof syn->unit_filter_gain);
            mix(syn->decoder.enc.w, sizeof syn->decoder.enc.w);
            mix(syn->param_values, sizeof syn->param_values);
            oo_synth_destroy(syn);
            free(syn);
            free(aux);
        }
        x87_set_pc(X87_PC53);
        printf("synthesiser vectors: 6, hash %016llx\n", (unsigned long long)hash);
    }

    hash = 1469598103934665603u;
    list_vectors(n / 300 > 0 ? n / 300 : 1);
    printf("list vectors: %ld, hash %016llx\n", n / 300 > 0 ? n / 300 : 1, (unsigned long long)hash);

    hash = 1469598103934665603u;
    class_vectors(n / 300 > 0 ? n / 300 : 1);
    printf("class vectors: %ld, hash %016llx\n", n / 300 > 0 ? n / 300 : 1, (unsigned long long)hash);

    hash = 1469598103934665603u;
    text_vectors();
    printf("text vectors: 1, hash %016llx\n", (unsigned long long)hash);

    hash = 1469598103934665603u;
    rule_vectors(n / 100 > 0 ? n / 100 : 1);
    printf("rule vectors: %ld, hash %016llx\n", n / 100 > 0 ? n / 100 : 1, (unsigned long long)hash);

    hash = 1469598103934665603u;
    {
        const long phonemes = pump_vectors(n / 1000 > 0 ? n / 1000 : 1);
        printf("pump vectors: %ld (%ld phonemes), hash %016llx\n", n / 1000 > 0 ? n / 1000 : 1, phonemes,
               (unsigned long long)hash);
    }

    hash = 1469598103934665603u;
    {
        const long chars = api_vectors(n / 1000 > 0 ? n / 1000 : 1);
        printf("api vectors: %ld (%ld phoneme characters), hash %016llx\n", n / 1000 > 0 ? n / 1000 : 1, chars,
               (unsigned long long)hash);
    }

    hash = 1469598103934665603u;
    voice_vectors(n / 1000 > 0 ? n / 1000 : 1);
    printf("voice vectors: %ld, hash %016llx\n", n / 1000 > 0 ? n / 1000 : 1, (unsigned long long)hash);

    hash = 1469598103934665603u;
    fade_vectors(n / 30 > 0 ? n / 30 : 1);
    printf("fade vectors: %ld, hash %016llx\n", n / 30 > 0 ? n / 30 : 1, (unsigned long long)hash);

    hash = 1469598103934665603u;
    ftol2_vectors(n);
    printf("ftol2 vectors: %ld, hash %016llx\n", n, (unsigned long long)hash);

    /* pow over its paths: ordinary, the engine's levels and squares,
     * negative x with integer y, random bit patterns */
    hash = 1469598103934665603u;
    {
        long i;
        for (i = 0; i < n; ++i) {
            uint64_t xb = rnd(), yb = rnd();
            double x, y, r;
            switch (i % 5) {
            case 0: x = (double)rnd_in(1, 1000000) / 1000.0; y = (double)rnd_in(-10000, 10000) / 1000.0; break;
            case 1: x = 10.0; y = (double)rnd_in(-5700, 600) / 2000.0; break;
            case 2: x = (double)rnd_in(-20000, 20000) / 10000.0; y = 2.0; break;
            case 3: x = -(double)rnd_in(1, 100000) / 100.0; y = (double)rnd_in(-20, 20); break;
            default: memcpy(&x, &xb, 8); memcpy(&y, &yb, 8); break;
            }
            r = oo_crt_pow(x, y);
            mix(&r, sizeof r);
        }
        printf("pow vectors: %ld, hash %016llx\n", n, (unsigned long long)hash);
    }

    /* G.722: random bytes from the reset state, and from random predictor states */
    hash = 1469598103934665603u;
    {
        static uint8_t in[1024];
        static int16_t out[2048];
        static oo_g722 st;
        long rounds = n / 300 > 0 ? n / 300 : 1, r;
        int k;
        for (r = 0; r < rounds; ++r) {
            for (k = 0; k < 1024; ++k) in[k] = (uint8_t)rnd();
            oo_g722_reset(&st);
            if (r & 1) {
                int32_t *w = &st.slow, *b = (int32_t *)&st.low;
                for (k = 0; k < 29; ++k) w[k] = (int32_t)rnd();
                st.nbh = (int32_t)rnd();
                for (k = 0; k < 84; ++k) b[k] = (int32_t)rnd();
            }
            oo_g722_decode(&st, in, out, 2048);
            mix(out, sizeof out);
            mix(&st, sizeof st);
        }
        printf("g722 vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    /* the biquad's runs on doubles, at every precision control */
    hash = 1469598103934665603u;
    {
        static double in[512], out[512];
        static int16_t out16[512];
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        long rounds = n / 300 > 0 ? n / 300 : 1, r;
        int k;
        for (r = 0; r < rounds; ++r) {
            oo_biquad f;
            int32_t m = (int32_t)(rnd() % 512);
            memset(&f, 0, sizeof f);
            f.gain = (double)(int32_t)(rnd() % 20000) / 10000.0;
            f.a1 = (double)((int32_t)(rnd() % 40000) - 20000) / 10000.0;
            f.a2 = (double)((int32_t)(rnd() % 20000) - 10000) / 10000.0;
            f.b1 = (double)((int32_t)(rnd() % 40000) - 20000) / 10000.0;
            f.b2 = r % 9 == 0 ? -1.0 - f.b1 : (double)((int32_t)(rnd() % 20000) - 10000) / 10000.0;
            f.w1 = (double)((int32_t)(rnd() % 60000) - 30000);
            f.w2 = (double)((int32_t)(rnd() % 60000) - 30000);
            for (k = 0; k < 512; ++k) {
                in[k] = (double)((int32_t)(rnd() % 2000000) - 1000000) / 7.0;
                out[k] = (double)((int32_t)(rnd() % 60000) - 30000);
            }
            x87_set_pc(pcs[r % 3]);
            switch (r % 7) {
            case 0: oo_biquad_run_d(&f, in, out, m); break;
            case 1: oo_biquad_run_d_noB2(&f, in, out, m); break;
            case 2: oo_biquad_add_d(&f, in, out, m); break;
            case 3: oo_biquad_add_d_noB2(&f, in, out, m); break;
            case 4: oo_biquad_run_first(&f, in, out, m); break;
            case 5: oo_biquad_run_d16(&f, in, out16, m); break;
            default: oo_biquad_preset(&f, in[0]); break;
            }
            mix(out, sizeof out);
            mix(out16, sizeof out16);
            mix(&f.w1, sizeof f.w1);
            mix(&f.w2, sizeof f.w2);
        }
        x87_set_pc(X87_PC53);
        printf("biquad vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    /* the biquad's design, response and gains, and the runtime's sqrt, at
     * every precision control */
    hash = 1469598103934665603u;
    {
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        long rounds = n / 100 > 0 ? n / 100 : 1, r;
        for (r = 0; r < rounds; ++r) {
            oo_biquad f;
            int32_t rate = rnd_in(8000, 48000), freq = rnd_in(0, rate / 2);
            int32_t po = rnd_in(0, 2), pf = rnd_in(0, rate), pbw = rnd_in(-2000, 1000);
            int32_t zo = rnd_in(0, 2), zf = rnd_in(0, rate), zbw = rnd_in(-2000, 1000);
            uint8_t bits[10];
            x87_t v;
            memset(&f, 0, sizeof f);
            x87_set_pc(pcs[r % 3]);
            oo_biquad_init(&f, po, pf, pbw, zo, zf, zbw, rate);
            x87_to_bits(oo_biquad_response(&f, freq), bits);
            mix(bits, sizeof bits);
            switch (r % 3) {
            case 0: oo_biquad_normalize(&f, freq); break;
            case 1: oo_biquad_set_gain_at(&f, (double)rnd_in(-40, 40) / 10.0, freq); break;
            default: oo_biquad_unity_dc(&f); break;
            }
            mix(&f.gain_copy, sizeof(double) * 6);
            v = x87_from_i32(rnd_in(1, 1000000)); /* one draw per statement */
            v = x87_div(v, x87_from_i32(rnd_in(1, 1000)));
            x87_to_bits(oo_crt_sqrt(v), bits);
            mix(bits, sizeof bits);
        }
        x87_set_pc(X87_PC53);
        printf("design vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    hash = 1469598103934665603u;
    {
        long rounds = n / 1000 > 0 ? n / 1000 : 1;
        fsynth_vectors(rounds, 1);
        printf("fsynth vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    hash = 1469598103934665603u;
    {
        long rounds = n / 1000 > 0 ? n / 1000 : 1;
        prep_vectors(rounds);
        lunt_vectors(rounds);
        cursor_vectors(rounds);
        words_vectors(rounds);
        utterance_vectors(rounds);
        tree_vectors(rounds);
        search_vectors(rounds);
        select_vectors(rounds);
        crt_vectors(rounds);
        language_vectors(rounds);
        vcn_vectors(rounds);
        vlist_vectors(rounds);
        settings_vectors(rounds);
        history_vectors(rounds);
        decsetup_vectors(rounds);
        lpc_vectors(rounds);
        printf("prep vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }

    /* the formant synthesiser's constructor at several rates and precisions
     * (the stand-in tables are already built, so they are not rebuilt) */
    hash = 1469598103934665603u;
    {
        static oo_fsynth s;
        static const int32_t rates[6] = {6000, 11025, 16000, 22050, 44100, 48000};
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        int k;
        for (k = 0; k < 18; ++k) {
            x87_set_pc(pcs[k % 3]);
            oo_fs_construct(&s, rates[k % 6]);
            mix(s.settings, sizeof *s.settings);
            mix(s.noise_table, sizeof s.noise_table);
            mix(s.amp, sizeof s.amp);
            mix(s.mix, sizeof s.mix);
            mix(s.high_f, sizeof(int32_t) * 20);
            mix(&s.high_count, sizeof s.high_count);
            mix(s.bw_table, sizeof s.bw_table);
            mix(s.params, sizeof s.params);
            mix(s.threshold, sizeof s.threshold);
            mix(&s.noise_gain, sizeof s.noise_gain);
            mix(&s.burst_value, sizeof(int32_t) * 3);
            mix(&s.pulse_len, sizeof(int32_t) * 2);
            mix(&s.phase, sizeof(double) * 4);
            mix(s.track_extra, sizeof s.track_extra);
            oo_fs_destruct(&s);
        }
        x87_set_pc(X87_PC53);
        printf("construct vectors: 18, hash %016llx\n", (unsigned long long)hash);
    }

    /* the fades' window, at several sizes and precisions */
    hash = 1469598103934665603u;
    {
        static const int32_t sizes[8] = {200, 1, 2, 3, 7, 64, 199, 1000};
        static const x87_pc pcs[3] = {X87_PC24, X87_PC53, X87_PC64};
        int k;
        for (k = 0; k < 24; ++k) {
            const int16_t *w;
            g_window_state.w = NULL;
            g_window_state.refs = 0;
            x87_set_pc(pcs[k % 3]);
            w = oo_window_build(sizes[k % 8]);
            mix(w, sizeof *w * (size_t)sizes[k % 8]);
            oo_window_release();
            mix(&g_window_state.refs, sizeof g_window_state.refs);
            if (g_window_state.w) mix("kept", 4);
        }
        g_window_state.w = g_window;
        g_window_state.refs = 1;
        x87_set_pc(X87_PC53);
        printf("window vectors: 24, hash %016llx\n", (unsigned long long)hash);
    }

    /* the compact voices (OpenOrpheus's own, integers only): the tracks'
     * solver on random means and precisions; the vocoder on random frames in
     * the ranges a voice's have, voiced and not, at periods from 1 sample to
     * the most; the models' reader and trees on random models, and on
     * models broken a byte at a time, which it must refuse or read safely */
    hash = 1469598103934665603u;
    {
        static int32_t mean[3][600], out[600];
        static uint16_t prec[3][600];
        static int64_t work[5 * 600];
        static int32_t resp[OO_HMM_FFT];
        static uint8_t model[4096];
        static const uint8_t band_hz[10] = {0xF4, 0x01, 0xDC, 0x05, 0xB8, 0x0B, 0x88, 0x13, 0x40, 0x21};
        oo_hmm_model m;
        uint32_t seed = 1;
        int k, i, w;
        for (k = 0; k < 60; ++k) {
            const int32_t T = k % 10 == 0 ? rnd_in(1, 3) : rnd_in(4, 600);
            const int32_t *mp[3];
            const uint16_t *pp[3];
            for (w = 0; w < 3; ++w) {
                for (i = 0; i < T; ++i) {
                    mean[w][i] = rnd_in(-(1 << 20), 1 << 20) / (1 << (w * 2));
                    prec[w][i] = (uint16_t)(k % 7 == 0 ? rnd_in(0, 2) : rnd_in(1, 65535));
                }
                mp[w] = mean[w];
                pp[w] = prec[w];
            }
            oo_hmm_mlpg(T, mp, pp, out, work);
            mix(out, sizeof out[0] * (size_t)T);
        }
        memset(&m, 0, sizeof m);
        m.dm = 35, m.bands = 5, m.db = 6, m.alpha = 14909, m.band_hz = band_hz;
        for (k = 0; k < 200; ++k) {
            int32_t mc[OO_HMM_MAX_DM], band[OO_HMM_MAX_BANDS];
            const int32_t n = k % 9 == 0 ? rnd_in(1, 4) : rnd_in(20, k % 13 == 0 ? OO_COMPACT_MAX_PERIOD : 600);
            mc[0] = rnd_in(-5 * (1 << 24), 12 * (1 << 24));
            for (i = 1; i < m.dm; ++i) mc[i] = rnd_in(-(1 << 24), 1 << 24) / (i + 1);
            for (i = 0; i < m.bands; ++i) band[i] = rnd_in(-70 * 256, 5 * 256);
            oo_hmm_response(&m, mc, band, rnd() % 3 != 0, n, k % 5 == 0 ? 16000 : 22050, &seed, resp);
            mix(resp, sizeof resp);
            mix(&seed, sizeof seed);
        }
        for (k = 0; k < 40; ++k) {
            /* a model: three states, small streams, a few questions, trees of up to 6 nodes */
            uint8_t *p = model;
            const int dm = rnd_in(1, 4), bands = rnd_in(1, 3), db = bands + 1, nq = rnd_in(1, 5);
            int t, size, broken;
            int32_t ctx[OO_HMM_FIELDS];
#define W16(v) (put16(p, (uint32_t)(uint16_t)(v)), p += 2)
            memcpy(p, "HMM\1", 4), p += 4;
            W16(3), W16(dm), W16(bands), W16(db), W16(5000), W16(14909), W16(2), W16(nq);
            {
                const int sharpen = rnd_in(0, 256), cap = rnd_in(200, 512), level = rnd_in(0, 256);
                const int gain = rnd_in(-2560, 2560);
                W16(sharpen), W16(cap), W16(level), W16(gain);
            }
            for (i = 0; i < bands; ++i) W16(500 + 2000 * i);
            for (i = 0; i < 3 * (dm + db); ++i) {
                const int frac = rnd_in(0, 15);
                W16(frac);
            }
            for (i = 0; i < dm; ++i) {
                const int sd = rnd_in(0, 4000);
                W16(sd);
            }
            W16(65), W16(0x0820), W16(98), W16(0x0400);
            for (i = 0; i < nq; ++i) {
                const int field = rnd_in(0, OO_HMM_FIELDS - 1), kind = rnd_in(0, 2), v = rnd_in(0, 120);
                const int fk = field << 8 | kind;
                W16(fk), W16(v);
            }
            for (t = 0; t < OO_HMM_TREES; ++t) {
                const int nn = rnd_in(0, 6), nl = nn + 1;
                const int leaf = t < 3 ? 12 * dm : t < 6 ? 12 * db : t == 6 ? 12 : 4;
                int next = 0;
                W16(nn), W16(nl);
                for (i = 0; i < nn; ++i) {
                    /* children after the node: a node or one of the leaves */
                    const int q = rnd_in(0, nq - 1);
                    const int yes = i + 1 < nn && rnd() % 2 ? i + 1 : -1 - (next++ % nl);
                    const int no = -1 - (next++ % nl);
                    W16(q), W16(yes), W16(no);
                }
                for (i = 0; i < nl * leaf; ++i) *p++ = (uint8_t)rnd();
            }
#undef W16
            size = (int)(p - model);
            for (broken = 0; broken < 8; ++broken) {
                const int ok = oo_hmm_model_of(model, size, &m);
                mix(&ok, sizeof ok);
                if (ok)
                    for (i = 0; i < 20; ++i) {
                        int32_t leaf[OO_HMM_TREES];
                        int j;
                        ctx[0] = rnd() % 2 ? 65 : 98, ctx[1] = rnd_in(0, 2);
                        for (j = 2; j < OO_HMM_FIELDS; ++j) ctx[j] = rnd_in(0, 120);
                        for (t = 0; t < OO_HMM_TREES; ++t) leaf[t] = oo_hmm_leaf(&m, t, ctx);
                        mix(leaf, sizeof leaf);
                    }
                {
                    const int at = rnd_in(0, size - 1); /* broken a byte at a time */
                    model[at] = (uint8_t)rnd();
                }
                if (broken == 6) size = rnd_in(0, size);
            }
        }
        printf("compact vectors: 300, hash %016llx\n", (unsigned long long)hash);
    }

    /* last, so that the sections before draw the same numbers as they did */
    hash = 1469598103934665603u;
    {
        long rounds = n / 1000 > 0 ? n / 1000 : 1;
        fsynth_vectors(rounds, 0);
        printf("fsynth improved vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }
    hash = 1469598103934665603u;
    {
        long rounds = n / 1000 > 0 ? n / 1000 : 1;
        smooth_vectors(rounds);
        printf("smooth join vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }
    hash = 1469598103934665603u;
    {
        long rounds = n / 100 > 0 ? n / 100 : 1;
        tone_vectors(rounds);
        printf("tone vectors: %ld, hash %016llx\n", rounds, (unsigned long long)hash);
    }
    return 0;
}
