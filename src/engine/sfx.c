/*
 * sfx.c - the sound-effect source. See sfx.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "engine/sfx.h"

#include <stddef.h>

#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"

/* A3s.dll 0x23417610: drop the head effect. */
static void sfx_pop(oo_sfx_source *sfx)
{
    OO_COVER("sfx_pop");
    int32_t i;
    if (sfx->count <= 0) return;
    for (i = 0; i < sfx->count - 1; ++i) sfx->queue[i] = sfx->queue[i + 1];
    sfx->count = (int16_t)(sfx->count - 1);
    if (sfx->count > 0) sfx->queue = (int16_t *)oo_buffer_reserve(sfx->queue_buf, sfx->count);
}

/*
 * A3s.dll 0x23417690. The original reads the head's table entries before
 * it checks the count; here they are read after it, which only matters
 * for an empty queue, where they are not used.
 */
const int16_t *oo_sfx_next(oo_sfx_source *sfx, int32_t *got, int32_t max)
{
    int32_t id, len;
    const int16_t *p;

    *got = 0;
    if (sfx->count == 0) return NULL;
    id = sfx->queue[0];
    p = sfx->samples[id] + sfx->pos;
    len = sfx->lengths[id];
    if (oo_add32(sfx->pos, max) < len) {
        OO_COVER("sfx_next");
        *got = max;
        sfx->pos = oo_add32(sfx->pos, max);
        return p;
    }
    /* the end of this effect; the count is taken in 16 bits */
    OO_COVER("sfx_next/end");
    *got = (int16_t)(uint16_t)((uint32_t)len - (uint32_t)sfx->pos);
    sfx_pop(sfx);
    sfx->pos = 0;
    return p;
}

/* A3s.dll 0x23417670 */
void oo_sfx_clear(oo_sfx_source *sfx)
{
    OO_COVER("sfx_clear");
    sfx->queue = (int16_t *)oo_buffer_reserve(sfx->queue_buf, 10);
    sfx->count = 0;
    sfx->pos = 0;
}

/* A3s.dll 0x23417710 */
void oo_sfx_destroy(oo_sfx_source *sfx)
{
    OO_COVER("sfx_destroy");
    if (sfx->queue_buf) {
        oo_buffer_delete(sfx->queue_buf);
        sfx->queue_buf = NULL;
    }
    if (sfx->samples_buf) {
        oo_buffer_delete(sfx->samples_buf);
        sfx->samples_buf = NULL;
    }
    if (sfx->lengths_buf) {
        oo_buffer_delete(sfx->lengths_buf);
        sfx->lengths_buf = NULL;
    }
    sfx->queue = NULL;
    sfx->samples = NULL;
    sfx->lengths = NULL;
    sfx->effects = 0;
    sfx->count = 0;
    sfx->pos = 0;
}

/* A3s.dll 0x234084C0 */
void oo_effects_destroy(oo_effects *e)
{
    OO_COVER("effects_destroy");
    if (e->files_buf) oo_buffer_delete(e->files_buf);
    if (e->maps_buf) oo_buffer_delete(e->maps_buf);
    if (e->views_buf) oo_buffer_delete(e->views_buf);
    if (e->beep_buf) oo_buffer_delete(e->beep_buf);
    if (e->silence_buf) oo_buffer_delete(e->silence_buf);
    e->files_buf = NULL;
    e->maps_buf = NULL;
    e->views_buf = NULL;
    e->beep = NULL;
    e->silence = NULL;
    oo_sfx_destroy(&e->source);
}

/* ---- making the effects ---- */

/* The original's pointer arrays have 4-byte elements: sizeof(void *) on x86. */
#define new_buffer oo_buffer_new
#define PTR_SIZE ((int32_t)sizeof(void *))

/* A3s.dll 0x234174B0 */
static void sfx_init(oo_sfx_source *sfx)
{
    OO_COVER("sfx_init");
    sfx->effects = 0;
    sfx->count = 0;
    sfx->pos = 0;
    sfx->queue_buf = new_buffer(10, 2);
    sfx->samples_buf = new_buffer(10, PTR_SIZE);
    sfx->lengths_buf = new_buffer(10, 4);
    sfx->queue = (int16_t *)oo_buffer_reserve(sfx->queue_buf, 10);
    sfx->samples = (const int16_t **)oo_buffer_reserve(sfx->samples_buf, 10);
    sfx->lengths = (const int32_t *)oo_buffer_reserve(sfx->lengths_buf, 10);
}

/* A3s.dll 0x23408310 */
oo_effects *oo_effects_init(oo_effects *e)
{
    OO_COVER("effects_init");
    sfx_init(&e->source);
    /* the filters' constructor (0x23401B60) works on a filter of its own */
    e->files_buf = new_buffer(10, PTR_SIZE);
    e->maps_buf = new_buffer(10, PTR_SIZE);
    e->views_buf = new_buffer(10, PTR_SIZE);
    e->beep_buf = new_buffer(1024, 2);
    e->silence_buf = new_buffer(1024, 2);
    e->files = (void **)oo_buffer_reserve(e->files_buf, 10);
    e->maps = (void **)oo_buffer_reserve(e->maps_buf, 10);
    e->views = (const void **)oo_buffer_reserve(e->views_buf, 10);
    e->beep = (int16_t *)oo_buffer_reserve(e->beep_buf, 4410);
    e->silence = (int16_t *)oo_buffer_reserve(e->silence_buf, 220);
    return e;
}

/* A3s.dll 0x23408260: add an effect at the end of the tables. */
static void effects_add(oo_effects *e, void *file, void *map, const void *view, const int16_t *samples,
                        int32_t length)
{
    oo_sfx_source *s = &e->source;
    e->files = (void **)oo_buffer_reserve(e->files_buf, s->effects + 1);
    e->maps = (void **)oo_buffer_reserve(e->maps_buf, s->effects + 1);
    e->views = (const void **)oo_buffer_reserve(e->views_buf, s->effects + 1);
    s->samples = (const int16_t **)oo_buffer_reserve(s->samples_buf, s->effects + 1);
    s->lengths = (const int32_t *)oo_buffer_reserve(s->lengths_buf, s->effects + 1);
    e->files[s->effects] = file;
    e->maps[s->effects] = map;
    e->views[s->effects] = view;
    s->samples[s->effects] = samples;
    ((int32_t *)s->lengths)[s->effects] = length;
    s->effects = (int16_t)(s->effects + 1);
}

/* A3s.dll 0x234088C0: effect 0, 110 samples of silence. */
static void add_silence(oo_effects *e)
{
    int32_t i;
    e->silence = (int16_t *)oo_buffer_reserve(e->silence_buf, 110);
    for (i = 0; i < 110; ++i) e->silence[i] = 0;
    effects_add(e, NULL, NULL, NULL, e->silence, 110);
}

/* operator new's size for n doubles: all ones when it overflows */
static uint32_t doubles_size(int32_t n)
{
    const uint64_t bytes = (uint64_t)(uint32_t)n * 8u;
    return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes;
}

/* A3s.dll 0x23408650: effect 1, the beep. An impulse of 14000 at sample 10
 * goes through five resonators at 11025 Hz, each from rest; their outputs
 * are added and limited to -32768..32768 on the x87, and 32768 wraps to
 * -32768 in 16 bits. */
static void build_beep(oo_effects *e)
{
    static const int freq[5] = {690, 700, 1770, 2100, 4900}, bw[5] = {-1, -1, -2, -2, -3};
    static const double gain[5] = {200.0, 400.0, 180.0, 148.0, 84.0};
    int16_t *beep;
    double *sum, *in;
    int32_t i;
    int k;

    beep = (int16_t *)oo_buffer_reserve(e->beep_buf, 2205);
    e->beep = beep;
    sum = (double *)oo_plat_new(doubles_size(2205));
    in = (double *)oo_plat_new(doubles_size(2205));
    for (i = 0; i < 2205; ++i) {
        beep[i] = 0;
        in[i] = 0.0;
        sum[i] = 0.0;
    }
    in[10] = 14000.0;
    for (k = 0; k < 5; ++k) oo_biquad_design(&e->filters[k], 2, freq[k], bw[k], 1, 0, 0, 11025);
    for (k = 0; k < 5; ++k) oo_biquad_set_gain_at(&e->filters[k], gain[k], freq[k]);
    for (k = 0; k < 5; ++k) {
        e->filters[k].w2 = 0.0;
        e->filters[k].w1 = 0.0;
        oo_biquad_add_d_noB2(&e->filters[k], in, sum, 2205);
    }
    for (i = 0; i < 2205; ++i) {
        const x87_t lo = x87_from_f64(-32768.0), hi = x87_from_f64(32768.0), x = x87_from_f64(sum[i]);
        x87_t v = x;
        if (x87_cmp(lo, x) != -1) v = lo;      /* at or below the bottom, or NaN */
        else if (x87_cmp(x, hi) != -1) v = hi; /* at or above the top */
        beep[i] = (int16_t)oo_crt_ftol2(v);
    }
    oo_plat_free(sum);
    oo_plat_free(in);
    effects_add(e, NULL, NULL, NULL, e->beep, 2205);
}

/* Little-endian fields of a file in memory. */
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* A3s.dll 0x234085C0 (__stdcall): the samples of a mapped WAV file, mono
 * 16-bit PCM at `rate`, and their number; NULL when it is not one. The
 * original takes the file's end as view + 2 * (RIFF size) - 2, and reads
 * each chunk's header before checking that it is inside. */
static const int16_t *wav_samples(const uint8_t *view, int32_t *count, int16_t rate)
{
    const uintptr_t end = (uintptr_t)view + 2u * (uintptr_t)le32(view + 4) - 2u;
    const uint8_t *p, *next;

    if (le32(view) != 0x46464952u || le32(view + 8) != 0x45564157u) return NULL; /* "RIFF", "WAVE" */
    p = view + 12;
    if (le32(p) != 0x20746D66u || le16(p + 8) != 1 || le16(p + 10) != 1) return NULL; /* "fmt ", PCM, mono */
    if ((int32_t)le32(p + 12) != rate || (uintptr_t)p >= end) return NULL;
    for (;;) {
        next = p + le32(p + 4) + 8;
        if (le32(next) == 0x61746164u) break; /* "data" */
        p = next;
        if ((uintptr_t)p >= end) return NULL;
    }
    if ((uintptr_t)p >= end) return NULL;
    *count = (int32_t)(le32(next + 4) >> 1);
    return (const int16_t *)(next + 8);
}

/* A3s.dll 0x23408910: map a WAV file and add it as an effect. When it is
 * not one, its handles are closed; its view stays mapped. */
static void load_wav(oo_effects *e, const uint16_t *path, int16_t rate)
{
    void *file, *map;
    const uint8_t *view;
    const int16_t *samples;
    int32_t count;

    OO_COVER("effects_setup/file");
    file = oo_plat_open(path);
    if (file == OO_NO_HANDLE) return;
    map = oo_plat_map(file);
    if (!map) {
        oo_plat_close(file);
        return;
    }
    view = (const uint8_t *)oo_plat_view(map);
    if (view && (samples = wav_samples(view, &count, rate)) != NULL) {
        OO_COVER("effects_setup/wav");
        effects_add(e, file, map, view, samples, count);
        return;
    }
    oo_plat_close(map);
    oo_plat_close(file);
}

/* Append a string to a wide-character string. */
static void wcat(uint16_t *dst, const char *src)
{
    while (*dst) ++dst;
    while ((*dst++ = (uint16_t)(uint8_t)*src++) != 0) {}
}

/* A3s.dll 0x234089C0 */
int16_t oo_effects_setup(oo_effects *e)
{
    /* the original's buffers hold 262 and 260 characters */
    uint16_t dir[520], path[520];
    const uint16_t *folder = oo_global_folder();
    char name[16];
    int32_t i, n;

    OO_COVER("effects_setup");
    e->source.effects = 0;
    add_silence(e);
    build_beep(e);
    for (i = 0; (dir[i] = folder[i]) != 0; ++i) {}
    wcat(dir, "SFX\\");
    for (i = 0; (path[i] = dir[i]) != 0; ++i) {}
    wcat(path, "beep01.wav");
    for (n = 1;;) {
        uint8_t is_dir;
        void *find = oo_plat_find(path, &is_dir);
        if (find == OO_NO_HANDLE) return e->source.effects;
        if (!is_dir) load_wav(e, path, 11025);
        oo_plat_find_close(find);
        ++n;
        for (i = 0; (path[i] = dir[i]) != 0; ++i) {}
        /* wsprintfW "beep%02d.wav" */
        name[0] = 'b';
        name[1] = 'e';
        name[2] = 'e';
        name[3] = 'p';
        i = 4;
        if (n >= 100) name[i++] = (char)('0' + n / 100);
        name[i++] = (char)('0' + n / 10 % 10);
        name[i++] = (char)('0' + n % 10);
        name[i] = 0;
        wcat(path, name);
        wcat(path, ".wav");
        if (n >= 100) return e->source.effects;
    }
}

/* A3s.dll 0x234081A0. The original asks for the last error when an unmap
 * fails, and does nothing with it. */
void oo_effects_unload(oo_effects *e)
{
    oo_sfx_source *s = &e->source;
    int32_t i;

    OO_COVER("effects_unload");
    for (i = 0; i < s->effects; ++i) {
        if (e->maps[i]) {
            OO_COVER("effects_unload/file");
            oo_plat_unmap(e->views[i]);
            oo_plat_close(e->maps[i]);
        }
        if (e->files[i]) oo_plat_close(e->files[i]);
    }
    s->effects = 0;
    s->count = 0;
    s->pos = 0;
    e->files = (void **)oo_buffer_reserve(e->files_buf, 10);
    e->maps = (void **)oo_buffer_reserve(e->maps_buf, 10);
    s->queue = (int16_t *)oo_buffer_reserve(s->queue_buf, 10);
    e->views = (const void **)oo_buffer_reserve(e->views_buf, 10);
    s->samples = (const int16_t **)oo_buffer_reserve(s->samples_buf, 10);
    s->lengths = (const int32_t *)oo_buffer_reserve(s->lengths_buf, 10);
}

/* A3s.dll 0x234175C0 */
uint8_t oo_sfx_queue(oo_sfx_source *sfx, int16_t n)
{
    OO_COVER("sfx_queue");
    if (n < 0 || n > sfx->effects - 1) return 0;
    sfx->queue = (int16_t *)oo_buffer_reserve(sfx->queue_buf, sfx->count + 1);
    sfx->queue[sfx->count] = n;
    sfx->count++;
    return 1;
}
