/*
 * synth.c - freeing the synthesiser object. See synth.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "synth/synth.h"

#include <stddef.h>

#include <string.h>

#include "audio/biquad.h"
#include "audio/g722.h"
#include "audio/resample.h"
#include "common/buffer.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/params.h"
#include "engine/pending.h"
#include "engine/voicedata.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"
#include "synth/formant.h"
#include "synth/prosody.h"
#include "synth/compact.h"
#include "text/symbols.h"

/* A3s.dll 0x23412B70 */
void oo_synth_clear_positions(oo_synth *s)
{
    int32_t k;

    OO_COVER("synth_clear_positions");
    for (k = 0; k < OO_SYNTH_POSITIONS; ++k) {
        if (s->positions[k].mem7C) {
            oo_plat_free(s->positions[k].mem7C);
            s->positions[k].mem7C = NULL;
        }
    }
}

/* A3s.dll 0x23411CA0 */
void oo_synth_part_destroy(oo_synth_part *p)
{
    OO_COVER("synth_part_destroy");
    if (p->buf10) oo_buffer_delete(p->buf10);
    if (p->buf18) oo_buffer_delete(p->buf18);
    if (p->buf20) oo_buffer_delete(p->buf20);
    if (p->buf34) oo_buffer_delete(p->buf34);
    p->unit = NULL;
}

/* A3s.dll 0x2340B410 */
void oo_unit_cache_destroy(oo_unit_cache *c)
{
    uint32_t i;

    OO_COVER("unit_cache_destroy");
    if (c->entries) {
        for (i = 0; i < c->count; ++i)
            if (c->entries[i].data) oo_plat_free(c->entries[i].data);
        oo_plat_free(c->entries);
    }
    c->entries = NULL;
    c->next = 0;
    c->max_size = 0;
    c->count = 0;
}

/* A3s.dll 0x23421F30 */
void oo_dec_entry_destroy(oo_dec_entry *e)
{
    OO_COVER("dec_entry_destroy");
    if (e->count <= 0) return;
    if (e->a) {
        oo_plat_free(e->a);
        e->a = NULL;
    }
    if (e->b) {
        oo_plat_free(e->b);
        e->b = NULL;
    }
    e->count = 0;
}

/* A3s.dll 0x2340C630 */
void oo_dec_aux_destroy(oo_dec_aux *a)
{
    OO_COVER("dec_aux_destroy");
    if (a->a) oo_plat_free(a->a);
    if (a->b) oo_plat_free(a->b);
    if (a->c) oo_plat_free(a->c);
    a->c = NULL;
    a->x = 0.0; /* fldz; fstp */
    a->b = NULL;
    a->a = NULL;
    a->n = 0;
}

/* A3s.dll 0x23416AD0 */
void oo_dec_store_destroy(oo_dec_store *st)
{
    OO_COVER("dec_store_destroy");
    if (st->aux) {
        oo_dec_aux_destroy(st->aux);
        oo_plat_free(st->aux);
        st->aux = NULL;
    }
    if (st->mem218) {
        oo_plat_free(st->mem218);
        st->mem218 = NULL;
    }
}

/* A3s.dll 0x234090F0 */
void oo_decoder_free(oo_decoder *d)
{
    int32_t i;

    OO_COVER("decoder_free");
    if (d->table1) {
        for (i = 0; i < d->count1; ++i) {
            if (d->table1[i]) {
                oo_dec_entry *e = d->table1[i];
                if (e) {
                    oo_dec_entry_destroy(e);
                    oo_plat_free(e);
                }
                d->table1[i] = NULL;
            }
        }
    }
    if (d->table2) {
        OO_COVER("decoder_free/table2");
        for (i = 0; i < d->count2; ++i) {
            if (d->table2[i]) {
                oo_plat_free(d->table2[i]);
                d->table2[i] = NULL;
            }
        }
        d->frame = NULL;
    }
    if (d->table1) {
        oo_plat_free(d->table1);
        d->table1 = NULL;
    }
    if (d->memB00) {
        oo_plat_free(d->memB00);
        d->memB00 = NULL;
    }
    if (d->table2) {
        oo_plat_free(d->table2);
        d->table2 = NULL;
    }
    if (d->memAF0) {
        oo_plat_free(d->memAF0);
        d->memAF0 = NULL;
    }
    if (d->memAD8) {
        oo_plat_free(d->memAD8);
        d->memAD8 = NULL;
    }
    if (d->memADC) {
        oo_plat_free(d->memADC);
        d->memADC = NULL;
    }
    d->d008 = 0.0;
    d->count2 = 0;
    d->d010 = 0.0;
    d->f004 = 0;
    d->count1 = 0;
    d->dAF8 = 0.0;
    d->fAD2 = 0;
    d->fAD4 = 0;
    d->fAE0 = 0;
}

/* A3s.dll 0x234095A0 */
void oo_decoder_destroy(oo_decoder *d)
{
    OO_COVER("decoder_destroy");
    oo_decoder_free(d);
    oo_dec_aux_destroy(&d->aux);
    oo_dec_store_destroy(&d->store);
}

/* A3s.dll 0x23414DA0. The histories' destructor is inlined. */
void oo_synth_destroy(oo_synth *s)
{
    int k;

    OO_COVER("synth_destroy");
    if (s->tracks) {
        oo_plat_free(s->tracks);
        s->tracks = NULL;
    }
    oo_synth_clear_positions(s);
    if (s->changes) {
        oo_list_destroy(s->changes);
        oo_plat_free(s->changes);
        s->changes = NULL;
    }
    for (k = 0; k < 2; ++k) {
        if (s->parts[k]) {
            oo_synth_part_destroy(s->parts[k]);
            oo_plat_free(s->parts[k]);
            s->parts[k] = NULL;
        }
    }
    if (s->unit_decim) {
        oo_decim_destroy(s->unit_decim);
        oo_plat_free(s->unit_decim);
        s->unit_decim = NULL;
    }
    if (s->unit_interp) {
        oo_interp_destroy(s->unit_interp);
        oo_plat_free(s->unit_interp);
        s->unit_interp = NULL;
    }
    for (k = 0; k < 3; ++k) {
        oo_history *h = s->hist[k];
        if (h) {
            if (h->data) oo_plat_free(h->data);
            h->data = NULL;
            h->pC = NULL;
            h->p8 = NULL;
            h->count = 0;
            oo_plat_free(h);
            s->hist[k] = NULL;
        }
    }
    if (s->cache) {
        oo_unit_cache_destroy(s->cache);
        oo_plat_free(s->cache);
        s->cache = NULL;
    }
    oo_decoder_destroy(&s->decoder);
    oo_compact_free(s); /* OpenOrpheus's own: a compact voice's tracks */
}

/* ---- construction and the resets ---- */

/* operator new's size for an array: all ones when it overflows */
static uint32_t array_size(uint32_t n, size_t elem)
{
    const uint64_t bytes = (uint64_t)n * (uint64_t)elem;
    return bytes > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)bytes;
}

/* A3s.dll 0x23417DD0 */
oo_synth_slot *oo_synth_slot_init(oo_synth_slot *r)
{
    OO_COVER("synth_slot_init");
    r->w0 = 32;
    r->w2 = 32;
    r->w4 = 512;
    r->f8 = 0;
    r->w12 = 0;
    r->w10 = 0;
    r->wE = 0;
    r->wC = 0;
    return r;
}

/* The runtime's log(2.0) (__CIlog, A3s.dll 0x2342C300), which the pitch
 * table asks for: always this double. crt_compare checks it. */
static double runtime_log2(void)
{
    const uint64_t bits = 0x3FE62E42FEFA39EFu;
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

/* A3s.dll 0x234111B0: ratio[c] = 100 * 2^(c / 1200), the power by
 * repeated multiplication on the x87. */
static void pitch_table(oo_pitch *p)
{
    const x87_t step =
        x87_from_f64(oo_crt_exp(x87_to_f64(x87_div(x87_from_f64(runtime_log2()), x87_from_f64(1200.0)))));
    const x87_t hundred = x87_from_f64(100.0);
    x87_t v = x87_from_f64(1.0);
    int c;

    for (c = 0; c < 1200; ++c) {
        p->ratio[c] = oo_crt_ftol2(x87_mul(v, hundred));
        v = x87_mul(v, step);
    }
}

/* A3s.dll 0x234121A0 */
static void pitch_init(oo_pitch *p)
{
    pitch_table(p);
    p->down = 0;
    p->up = 0;
    p->low = 0;
    p->mid = 0;
    p->high = 0;
    p->center = 0;
    p->declination = 0;
    p->contour_value = 0;
    p->ending = 0;
    p->tune = 0;
    p->prev_ending = 0;
    p->info = NULL;
    p->question = 3;
}

/* A3s.dll 0x23416610 */
static void dec_store_init(oo_dec_store *st)
{
    st->d200 = 0.0;
    st->f208 = 0;
    st->w20C = 16;
    st->w214 = 16;
    st->aux = NULL;
    st->mem218 = NULL;
}

/* A3s.dll 0x2340C610 */
static void dec_aux_init(oo_dec_aux *a)
{
    a->x = 0.0;
    a->n = 0;
    a->c = NULL;
    a->b = NULL;
    a->a = NULL;
}

/* A3s.dll 0x23408C10. Its first two steps (0x2340A640, 0x2340A650) only
 * call the encoder's and the decoder's set-up. */
static void decoder_init(oo_decoder *d)
{
    oo_g722_enc_init(&d->enc);
    oo_g722_reset(&d->g722);
    dec_store_init(&d->store);
    dec_aux_init(&d->aux);
    d->d008 = 0.0;
    d->count2 = 0;
    d->d010 = 0.0;
    d->f004 = 0;
    d->dAF8 = 0.0;
    d->count1 = 0;
    d->fAD2 = 0;
    d->fAD4 = 0;
    d->fAE0 = 0;
    d->memAD8 = NULL;
    d->memADC = NULL;
    d->table1 = NULL;
    d->memB00 = NULL;
    d->frame = NULL;
    d->table2 = NULL;
    d->memAF0 = NULL;
}

/* ---- the parametric decoder's parts (encodings 3 and 4, which no voice
 * file has: the synthesiser never sets the decoder up for them) ---- */

/* A3s.dll 0x2340E070 */
int32_t oo_synth_has_work(const oo_synth *s)
{
    OO_COVER("synth_has_work");
    return s->state61B2C != 2;
}

/* A3s.dll 0x2340C710 */
void oo_dec_aux_set_x(oo_dec_aux *a, double x) { a->x = x; }

/* A3s.dll 0x2340C690 */
void oo_dec_aux_zero(oo_dec_aux *a)
{
    int32_t i;
    for (i = 0; i < oo_add32(a->n, 1); ++i) ((double *)a->a)[i] = 0.0;
}

/* The arrays of 0x2340C8F0 and 0x2340C9E0: n + 1 zeros each. */
static void dec_aux_alloc(oo_dec_aux *a, int32_t n)
{
    int32_t i;
    a->x = 0.0;
    a->n = n;
    a->a = oo_plat_new(array_size((uint32_t)oo_add32(n, 1), 8));
    a->b = oo_plat_new(array_size((uint32_t)oo_add32(n, 1), 8));
    a->c = oo_plat_new(array_size((uint32_t)oo_add32(n, 1), 8));
    for (i = 0; i < oo_add32(a->n, 1); ++i) ((double *)a->a)[i] = 0.0;
    for (i = 0; i < oo_add32(a->n, 1); ++i) {
        ((double *)a->c)[i] = 0.0;
        ((double *)a->b)[i] = 0.0;
    }
}

/* A3s.dll 0x2340C8F0: 0x2340C610's empty object, then n + 1 of each when n is not below 0. */
static oo_dec_aux *dec_aux_init_n(oo_dec_aux *a, int32_t n)
{
    a->x = 0.0;
    a->n = 0;
    a->c = NULL;
    a->b = NULL;
    a->a = NULL;
    if (n >= 0) dec_aux_alloc(a, n);
    return a;
}

/* A3s.dll 0x2340C9E0 */
static void dec_aux_setup(oo_dec_aux *a, int32_t n)
{
    oo_dec_aux_destroy(a);
    if (n > 0) dec_aux_alloc(a, n);
}

/* A3s.dll 0x2340CAA0: n values from 0.4995 / 2n, each 0.499 / n more,
 * summed in the FPU and stored as doubles. */
static void dec_spread(double *dst, int32_t n)
{
    const x87_t step = x87_div(x87_from_f64(0.499), x87_from_i32(n));
    x87_t v = x87_mul(x87_from_f64(0.5), step);
    int32_t i;
    for (i = 0; i < n; ++i) {
        dst[i] = x87_to_f64(v);
        v = x87_add(v, step);
    }
}

/* A3s.dll 0x23416650 */
static void dec_store_clear(oo_dec_store *st)
{
    int32_t i;
    memset(st->unk000, 0, sizeof st->unk000);
    st->d200 = 0.0;
    if (st->aux) {
        oo_dec_aux_set_x(st->aux, 1.0);
        oo_dec_aux_zero(st->aux);
    }
    if (st->mem218)
        for (i = 0; i < st->w214 + 1; ++i) ((double *)st->mem218)[i] = 0.0;
}

/* A3s.dll 0x23416B20 */
static void dec_store_setup(oo_dec_store *st, int32_t f208, int16_t w214, int16_t w20C)
{
    st->d200 = 0.0;
    st->f208 = f208;
    st->w20C = w20C;
    st->w214 = w214;
    if (!st->aux) {
        oo_dec_aux *a = (oo_dec_aux *)oo_plat_new((uint32_t)sizeof(oo_dec_aux)); /* 0x20 */
        st->aux = a ? dec_aux_init_n(a, w214) : NULL;
    }
    if (!st->mem218) st->mem218 = oo_plat_new(array_size((uint32_t)(w214 + 1), 8));
    dec_store_clear(st);
}

/* A3s.dll 0x23421E90: arrays of n, made odd, of 1.0 and 0.0. */
static oo_dec_entry *dec_entry_init(oo_dec_entry *e, int16_t n)
{
    int32_t i;
    if (n < 0) return e;
    e->count = (int16_t)(n + (n + 1) % 2);
    e->a = (double *)oo_plat_new(array_size((uint32_t)e->count, 8));
    e->b = (double *)oo_plat_new(array_size((uint32_t)e->count, 8));
    e->w0A = 0;
    for (i = 0; i < e->count; ++i) {
        e->b[i] = 0.0;
        e->a[i] = 1.0;
    }
    return e;
}

/* A3s.dll 0x23421F70 */
static void dec_entry_fill(oo_dec_entry *e, double v)
{
    int32_t i;
    for (i = 0; i < e->count; ++i) {
        e->b[i] = v;
        e->w0A = 0;
    }
}

/* A3s.dll 0x23409260: free the tables and keep the rate; G.722 starts
 * both of its states afresh; the parametric encodings 3 and 4 make the
 * decoder's filters, its spread values, its table of seven-tap entries
 * and a ring of three frames. */
void oo_decoder_setup(oo_decoder *d, int32_t encoding, int32_t a3, int32_t a4, int32_t a5, int32_t rate)
{
    int32_t i;

    OO_COVER("decoder_setup");
    oo_decoder_free(d);
    d->f004 = rate;
    switch (encoding) {
    case 1:
        d->count2 = 0;
        break;
    case 2:
        oo_g722_enc_init(&d->enc);
        oo_g722_reset(&d->g722);
        d->count2 = 0;
        break;
    case 3:
    case 4:
        OO_COVER("decoder_setup/parametric");
        d->d008 = 0.96;
        d->d010 = 0.0;
        d->dAF8 = 0.0;
        d->count1 = (int16_t)a4;
        d->fAD2 = (int16_t)a5;
        d->fAD4 = (int16_t)((encoding == 3) + 1);
        d->fAE0 = 7;
        d->count2 = 3;
        dec_store_setup(&d->store, a3, (int16_t)a4, (int16_t)a5);
        dec_aux_setup(&d->aux, d->count1);
        d->memAD8 = (double *)oo_plat_new(array_size((uint32_t)d->count1, 8));
        d->memADC = (double *)oo_plat_new(array_size((uint32_t)d->count1, 8));
        d->memB00 = (double *)oo_plat_new(array_size((uint32_t)d->count1, 8));
        dec_spread(d->memAD8, d->count1);
        dec_spread(d->memADC, d->count1);
        dec_spread(d->memB00, d->count1);
        d->table1 = (oo_dec_entry **)oo_plat_new(array_size((uint32_t)d->count1, sizeof(oo_dec_entry *)));
        for (i = 0; i < d->count1; ++i) {
            oo_dec_entry *e = (oo_dec_entry *)oo_plat_new((uint32_t)sizeof(oo_dec_entry)); /* 0x18 */
            d->table1[i] = e ? dec_entry_init(e, (int16_t)(uint16_t)d->fAE0) : NULL;
            dec_entry_fill(d->table1[i], d->memB00[i]);
        }
        if (d->count2 > 0) {
            d->table2 = (void **)oo_plat_new(array_size((uint32_t)d->count2, sizeof(void *)));
        } else {
            d->table2 = (void **)oo_plat_new((uint32_t)sizeof(void *));
            d->table2[0] = oo_plat_new(0x200);
        }
        for (i = 0; i < d->count2; ++i) {
            d->table2[i] = oo_plat_new(0x200);
            memset(d->table2[i], 0, 0x200);
        }
        d->wAEC = 0;
        d->wAEE = (int16_t)(d->count2 > 0 ? d->count2 - 1 : 0);
        d->frame = d->table2[0];
        d->memAF0 = oo_plat_new(0x200);
        break;
    default:
        break;
    }
}

/* A3s.dll 0x2340B470: every entry empty. */
static void cache_reset(oo_unit_cache *c)
{
    uint32_t i;
    if (!c->entries) return;
    for (i = 0; i < c->count; ++i) {
        c->entries[i].unit = -1;
        c->entries[i].size = 0;
    }
}

/* A3s.dll 0x2340B570: `count` entries of `size` bytes, all empty. */
static oo_unit_cache *cache_init(oo_unit_cache *c, uint32_t count, uint32_t size)
{
    uint32_t i;
    c->max_size = size;
    c->count = count;
    c->next = 0;
    c->entries = (oo_unit_cache_entry *)oo_plat_new(array_size(count, sizeof(oo_unit_cache_entry)));
    if (!c->entries) return c;
    for (i = 0; i < c->count; ++i) c->entries[i].data = oo_plat_new(c->max_size);
    cache_reset(c);
    return c;
}

/* ---- the histories (block modes 2 to 7): rings of `count` items, read at
 * pC and written at p8, each wrapping to the start of its data ---- */

/* A3s.dll 0x2340F3F0: the next int read, in a block of its own the caller
 * frees; 0 when the history has none. */
static int32_t *history_read_int(oo_history *h)
{
    int32_t *v = (int32_t *)oo_plat_new(4);
    *v = 0;
    if (h->data && h->count > 0) {
        memcpy(v, h->pC, 4);
        h->pC = (uint8_t *)h->pC + 4;
    }
    if ((uintptr_t)h->pC >= (uintptr_t)((uint8_t *)h->data + 4 * (uint32_t)h->count)) h->pC = h->data;
    return v;
}

/* A3s.dll 0x2340F930 */
int32_t oo_history_push_int(oo_history *h, int32_t v)
{
    int32_t *oldest, got;
    OO_COVER("history_push_int");
    if (!h->data || !h->count) return v;
    oldest = history_read_int(h);
    got = *oldest;
    oo_plat_free(oldest);
    if (h->data && h->count) {
        memcpy(h->p8, &v, 4);
        h->p8 = (uint8_t *)h->p8 + 4;
        if ((uintptr_t)h->p8 >= (uintptr_t)((uint8_t *)h->data + 4 * (uint32_t)h->count)) h->p8 = h->data;
    }
    return got;
}

/* A3s.dll 0x2340F4A0: the next 15 parameters read, in a block of 30 bytes
 * the caller frees; zeros when the history has none. */
static int16_t *history_read_params(oo_history *h)
{
    int16_t *v = (int16_t *)oo_plat_new(30);
    memset(v, 0, 30);
    if (h->data && h->count > 0) {
        memcpy(v, h->pC, 30);
        h->pC = (uint8_t *)h->pC + 30;
    }
    if ((uintptr_t)h->pC >= (uintptr_t)((uint8_t *)h->data + 30 * (uint32_t)h->count)) h->pC = h->data;
    return v;
}

/* A3s.dll 0x2340F430 */
static void history_write_params(oo_history *h, const int16_t v[15])
{
    if (!h->data || !h->count) return;
    memcpy(h->p8, v, 30);
    h->p8 = (uint8_t *)h->p8 + 30;
    if ((uintptr_t)h->p8 >= (uintptr_t)((uint8_t *)h->data + 30 * (uint32_t)h->count)) h->p8 = h->data;
}

/* A3s.dll 0x2340F990 */
int16_t *oo_history_push_params(oo_history *h, int16_t out[15], const int16_t in[15])
{
    int16_t kept[15];
    OO_COVER("history_push_params");
    memcpy(kept, in, sizeof kept);
    if (!h->data || !h->count) {
        memcpy(out, kept, 30);
    } else {
        int16_t *oldest = history_read_params(h), got[15];
        memcpy(got, oldest, sizeof got);
        oo_plat_free(oldest);
        history_write_params(h, kept);
        memcpy(out, got, 30);
    }
    return out;
}

/* A history of 3 items of `size` bytes, as the constructor makes them. */
static oo_history *history_new(uint32_t size)
{
    oo_history *h = (oo_history *)oo_plat_new((uint32_t)sizeof(oo_history));
    if (!h) return NULL;
    h->data = oo_plat_new(array_size(3, size));
    h->count = 3;
    h->pC = h->data;
    h->p8 = h->data;
    return h;
}

/* A3s.dll 0x23410D40 */
int32_t oo_synth_part_reset(oo_synth_part *p)
{
    int i;

    OO_COVER("synth_part_reset");
    p->phonemes = 0;
    p->ph_flags = (int16_t *)oo_buffer_reserve(p->buf10, 20);
    p->ph_ms = (int16_t *)oo_buffer_reserve(p->buf18, 20);
    p->ph_units = (int32_t *)oo_buffer_reserve(p->buf20, 20);
    p->unit = (oo_part_unit *)oo_buffer_reserve(p->buf34, 20);
    for (i = 0; i < 20; ++i) {
        p->ph_flags[i] = -32768;
        p->ph_ms[i] = 0;
        p->ph_units[i] = 0;
    }
    p->units = 0;
    p->duration = 0;
    p->f30 = 0;
    p->tone = 0;
    p->contour.value0 = 0;
    p->contour.no_clamp = 0;
    p->contour.count = 0;
    p->contour.kind = -1;
    p->contour.level = 1;
    p->contour.end_level = 1;
    for (i = 0; i < 5; ++i) {
        p->contour.dur[i] = 0;
        p->contour.value[i] = 0;
    }
    p->stress = 0;
    p->f04 = 1;
    p->f08 = 1;
    return 1;
}

/* A3s.dll 0x23411B60 */
static oo_synth_part *part_init(oo_synth_part *p)
{
    int i;
    p->contour.level = 1;
    p->contour.end_level = 1;
    p->contour.value0 = 0;
    p->contour.no_clamp = 0;
    p->contour.count = 0;
    p->contour.kind = -1;
    for (i = 0; i < 5; ++i) {
        p->contour.dur[i] = 0;
        p->contour.value[i] = 0;
    }
    p->buf10 = oo_buffer_new(20, 2);
    p->buf18 = oo_buffer_new(20, 2);
    p->buf20 = oo_buffer_new(20, 4);
    p->buf34 = oo_buffer_new(20, 16);
    oo_synth_part_reset(p);
    return p;
}

/* A3s.dll 0x23412C30. Its callers carry on with s in ecx. */
int32_t oo_synth_reset(oo_synth *s)
{
    OO_COVER("synth_reset");
    s->contour = &s->contours[0];
    s->f61B40 = 20000;
    s->end_time = 20000;
    s->phon_next = 0;
    s->phon_prev = 0;
    s->phon = 0;
    s->word_next = 0;
    s->word_prev = 0;
    s->word = 0;
    s->f61AAC = 0;
    s->f61AA8 = 0;
    s->f61AB0 = 0;
    s->f116F8 = 0;
    s->slot_count = 0;
    s->pending = 0;
    s->words = 0;
    s->phonemes = 0;
    s->marks = 0;
    s->sfx_queued = 0;
    s->first_block = 1;
    s->last_block = 0;
    s->unit_index = 0;
    s->f11708 = 0;
    s->prev_unit = -1;
    s->pos = 0;
    s->state61B2C = 2;
    s->next_part = 0;
    s->samples_a = 0;
    s->time_a = 0;
    s->samples_b = 0;
    s->time_b = 0;
    s->part = 0;
    s->samples_c = 0;
    s->time_c = 0;
    s->overrun = 0;
    s->period_us = 10000;
    s->lengthen = 0;
    s->fBF9A = 0;
    s->seg_after_space = 1;
    s->pos_after_space = 1;
    s->first_half = 1;
    s->level = 0;
    return 0;
}

/* Every position starts as this record (A3s.dll 0x23444810, 0xCC bytes);
 * the original's two others, at 0x234448E0 and 0x234449B0, differ only in
 * the first three words (oo_position_from_template). */
static const uint8_t g_position_template[0xCC] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x32, 0x00, 0x02, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x10, 0x27, 0x00, 0x00,
    0x10, 0x27, 0x00, 0x00, 0x10, 0x27, 0x00, 0x00, 0x10, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* A3s.dll 0x23444810, 0x234448E0, 0x234449B0: the original copies their
 * 0xCC bytes. The pointer at +0x7C is 0 there; around it the copy is split,
 * so that the record's later fields land right where pointers are 8 bytes. */
void oo_position_from_template(oo_position *p, uint16_t code, uint16_t flags)
{
    memcpy(p, g_position_template, offsetof(oo_position, mem7C));
    p->mem7C = NULL;
    memcpy(&p->f80, g_position_template + 0x80, sizeof g_position_template - 0x80);
    p->f00 = code;
    p->code = code;
    p->flags = flags;
}

/* A3s.dll 0x23412D50. Returns s. */
oo_synth *oo_synth_reset_positions(oo_synth *s)
{
    int k;

    OO_COVER("synth_reset_positions");
    for (k = 0; k < OO_SYNTH_POSITIONS; ++k) {
        oo_position_from_template(&s->positions[k], 0, 0);
        s->balance[k] = 0;
        s->balance_set[k] = 0;
        s->mark_value[k] = 0;
        s->mark_set[k] = 0;
    }
    s->f61AA8 = 0;
    s->f61AB0 = 0;
    s->f61AAC = 0;
    s->events = 0;
    return s;
}

/* A3s.dll 0x23412BB0 */
void oo_synth_reload_params(oo_synth *s)
{
    OO_COVER("synth_reload_params");
    oo_params_copy(s->aux, s->param_values);
    s->params = s->param_values;
    if (s->changes) oo_list_reset(s->changes);
}

/* A3s.dll 0x23413310 */
void oo_synth_set_voice(oo_synth *s, int32_t language, int32_t voice, uint8_t set_pitch, uint8_t set_scale)
{
    oo_voice_entry *entry;
    int32_t k, encoding;

    OO_COVER("synth_set_voice");
    k = oo_voice_lookup(language, voice, *s->voice_slot, oo_global_voice_list());
    if (k == -1) return;
    OO_COVER("synth_set_voice/found");
    s->voice = oo_global_voices()[k].header;
    s->lang_data = oo_global_voices()[k].lang_data;
    *s->voice_slot = k;
    entry = oo_global_voices() + k;
    s->flag61AB5 = (uint8_t)((s->voice->flags & 4) == 4);
    s->shape = entry->shape;
    s->method = entry->method;
    /* OpenOrpheus's own: a compact voice (recording encoding 7, which the
     * original refuses) is played by its own synthesis only, block mode 9,
     * whatever method a voice list gives it: its file allows no other since
     * the compact voices allow speech units alone (tools/hmm), but a list
     * saved before may ask for synthesis from analysis or by rule. */
    if (s->voice->encoding == OO_COMPACT_ENCODING && s->method != 0) {
        OO_COVER("synth_set_voice/compact");
        s->method = 0;
    }
    if (set_pitch) {
        s->param_values[1] = s->shape.pitch;
        s->aux->params[1] = s->shape.pitch;
    }
    if (set_scale) {
        s->param_values[17] = s->shape.prosody_scale;
        s->aux->params[17] = s->shape.prosody_scale;
    }
    if (s->cache) {
        cache_reset(s->cache);
        if (s->cache) {
            oo_unit_cache_destroy(s->cache);
            oo_plat_free(s->cache);
        }
        s->cache = NULL;
    }
    encoding = s->voice->encoding;
    if ((uint32_t)(encoding - 1) <= 1) { /* PCM or G.722 */
        oo_unit_cache *c;
        OO_COVER("synth_set_voice/cache");
        oo_decoder_setup(&s->decoder, encoding, 0, 0, 0, s->rate);
        c = (oo_unit_cache *)oo_plat_new((uint32_t)sizeof(oo_unit_cache));
        s->cache = c ? cache_init(c, 10, 22344) : NULL;
    }
    oo_biquad_design(&s->dc_filter, 0, 0, 0, 1, 0, -640, s->voice->sample_rate);
    oo_biquad_normalize(&s->dc_filter, 2000);
    s->dc_filter.w2 = 0.0;
    s->dc_filter.w1 = 0.0;
}

/* A3s.dll 0x234147D0. Two filters it constructs on its own stack are left
 * out, as are the exception paths that free what was made. */
oo_synth *oo_synth_init(oo_synth *s, oo_channel_aux *aux, int32_t *voice_slot, struct oo_sfx_source *sfx,
                        int32_t rate)
{
    oo_tracks *t;
    oo_list *l;
    oo_synth_part *p;
    oo_decimator *dec;
    oo_interpolator *itp;
    x87_t den, gain;
    int k, i;

    OO_COVER("synth_init");
    memset(&s->compact, 0, sizeof s->compact); /* OpenOrpheus's own: a compact voice's state */
    for (k = 0; k < 504; ++k) oo_synth_slot_init(&s->slots[k]);
    pitch_init(&s->pitch);
    for (k = 0; k < 500; ++k) {
        oo_contour *c = &s->contours[k];
        c->kind = -1;
        c->level = 1;
        c->end_level = 1;
        c->value0 = 0;
        c->no_clamp = 0;
        c->count = 0;
        for (i = 0; i < 5; ++i) {
            c->dur[i] = 0;
            c->value[i] = 0;
        }
    }
    decoder_init(&s->decoder);

    t = (oo_tracks *)oo_plat_new((uint32_t)sizeof(oo_tracks));
    s->tracks = t ? oo_tracks_init(t) : NULL;
    l = (oo_list *)oo_plat_new((uint32_t)sizeof(oo_list));
    s->changes = l ? oo_list_init(l, 10, 100, 8) : NULL;
    s->aux = aux;
    oo_params_defaults(s->param_values);
    p = (oo_synth_part *)oo_plat_new((uint32_t)sizeof(oo_synth_part));
    s->parts[0] = p ? part_init(p) : NULL;
    p = (oo_synth_part *)oo_plat_new((uint32_t)sizeof(oo_synth_part));
    s->parts[1] = p ? part_init(p) : NULL;
    s->sfx = sfx;
    dec = (oo_decimator *)oo_plat_new((uint32_t)sizeof(oo_decimator));
    s->unit_decim = dec ? oo_decim_init(dec, 25) : NULL;
    itp = (oo_interpolator *)oo_plat_new((uint32_t)sizeof(oo_interpolator));
    s->unit_interp = itp ? oo_interp_init(itp, 25) : NULL;
    s->hist[0] = history_new(4);
    s->hist[1] = history_new(4);
    s->hist[2] = history_new(30);

    for (k = 0; k < 15; ++k) s->unit_params[k] = 0;
    s->seek_rate = 0x4000;
    s->seek_scale = 0x4000;
    s->unit_pos = 0;
    s->prev_unit = -1;
    s->unit_stop1 = 0;
    s->unit_stop2 = 0;
    s->seek_start = 0;
    s->seek_until = 0;
    s->seek_span = 0;
    s->seek_t0 = 0;
    s->seek_t1 = 0;
    s->seek_dt = 0;
    s->by_time = 0;
    s->no_units = 0;
    s->seg_after_space = 1;
    s->pos_after_space = 1;
    s->first_half = 1;
    s->rate = rate;
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    memset(&s->shape, 0, sizeof s->shape);
    s->method = 0;
    for (k = 0; k < 504; ++k) {
        oo_position_from_template(&s->staged[k], 0, 0);
        s->staged_balance[k] = 0;
        s->staged_balance_set[k] = 0;
        s->staged_mark_value[k] = 0;
        s->staged_mark_set[k] = 0;
    }
    s->next_pos = 0;
    s->lang_data = NULL;
    s->voice = NULL;
    s->cache = NULL;
    s->voice_slot = voice_slot;
    oo_params_copy(s->aux, s->param_values);
    s->params = s->param_values;
    if (s->changes) oo_list_reset(s->changes);
    oo_synth_reset(s);
    oo_synth_reset_positions(s);
    oo_synth_set_voice(s, s->param_values[12], s->param_values[7], 1, 1);

    oo_biquad_design(&s->dc_filter, 0, 0, 0, 1, 0, -640, rate);
    oo_biquad_normalize(&s->dc_filter, 2000);
    s->dc_filter.w2 = 0.0;
    s->dc_filter.w1 = 0.0;
    oo_biquad_design(&s->unit_filter, 1, 0, -640, 0, 0, 0, s->rate);
    oo_biquad_normalize(&s->unit_filter, 2000);
    s->unit_filter.w2 = 0.0;
    s->unit_filter.w1 = 0.0;

    /* the unit filter's gain at 0 Hz, in percent: |(1 + b2 + b1) / (1 - a1 - a2)| */
    den = x87_sub(x87_sub(x87_one(), x87_from_f64(s->unit_filter.a1)), x87_from_f64(s->unit_filter.a2));
    if (x87_cmp(x87_zero(), den) == 0) {
        gain = x87_zero();
    } else {
        gain = x87_div(x87_add(x87_add(x87_one(), x87_from_f64(s->unit_filter.b2)), x87_from_f64(s->unit_filter.b1)),
                       den);
        if (x87_cmp(gain, x87_zero()) == -1) gain = x87_chs(gain);
    }
    s->unit_filter_gain = oo_crt_ftol2(x87_mul(gain, x87_from_f64(100.0)));
    return s;
}

/* A3s.dll 0x23412BE0 */
uint8_t oo_synth_queue_changes(oo_synth *s, const oo_tts_param *p, uint32_t count)
{
    int32_t change[2];

    OO_COVER("synth_queue_changes");
    for (; count; --count, ++p) {
        change[0] = p->kind;
        change[1] = p->value;
        if (s->changes) oo_list_push(s->changes, change);
    }
    return 1;
}

/* ---- an utterance's start ---- */

/* The blank the slots start with after their boundary: a space with the
 * phonemes' flags (A3s.dll 0x234518F8, as in src/text/symbols.c). */
static const uint16_t k_blank_phoneme[4] = {32, 32, 0x8000, 0};

/* A3s.dll 0x23412E00 */
uint8_t oo_synth_next_utterance(oo_synth *s, oo_unit_queue *units)
{
    oo_sym *sym = (oo_sym *)s->slots;
    uint8_t ended = 0, text_end = 0;

    if (!units->busy) return 0;
    OO_COVER("synth_next_utterance");
    oo_synth_reset(s);
    oo_synth_reset_positions(s);
    oo_pitch_next(&s->pitch); /* the original resets it: oo_pitch_reset */
    oo_sym_boundary(sym);
    ++sym;
    oo_sym_blank(sym, k_blank_phoneme);
    ++sym;
    while (oo_list_peek(units, sym)) {
        int32_t n;
        if ((sym->flags & 0xC000) && s->slot_count >= 476) break;
        if ((sym->flags & 0x1000) && s->slot_count >= 492) break;
        n = s->slot_count;
        if (n >= 499) break;
        if (n > 0 && (sym->f0E & 0x10)) break;
        if (sym->code2 == 0xE7FF) { /* a boundary: taken, and the utterance ends */
            OO_COVER("synth_next_utterance/boundary");
            oo_list_advance(units);
            break;
        }
        s->slot_count = n + 1;
        if (!(sym->flags & 0x9000)) s->pending += 1;
        oo_list_advance(units);
        ended = (uint8_t)((sym->flags >> 14) & 1);
        if (sym->f0E & OO_SYM_TEXT_END) text_end = 1;
        ++sym;
        if (ended) break;
    }
    if (!ended) {
        OO_COVER("synth_next_utterance/newline");
        oo_sym_newline(sym, 1);
        s->slot_count += 1;
        ++sym;
        s->pending += 1;
    }
    s->pitch.prev_ending = s->pitch.ending;
    if (s->pending != 0) {
        const uint16_t c = (uint16_t)((const oo_sym *)s->slots)[2].f0C;
        oo_pitch_question(&s->pitch, (uint8_t)(c == 'q' || c == 'Q'), sym - 1);
        oo_pitch_ending(&s->pitch, sym - 1);
    }
    if (text_end) oo_pitch_text_end(&s->pitch); /* OpenOrpheus's own */
    oo_sym_blank(sym, k_blank_phoneme);
    oo_sym_boundary(sym + 1);
    return (uint8_t)(s->slot_count > 0);
}

/* ---- two positions to a phoneme ---- */

/* part[k]: past its twenty entries the original reads on into the pointer
 * after them (only with ten parts). */
static int32_t part_at(const oo_position *p, int32_t k)
{
    return k < 20 ? p->part[k] : (int32_t)(uintptr_t)p->mem7C;
}

/* Kinds 1, 2 and 7 share their duration a quarter and three quarters. */
static int quarter_kind(uint16_t kind) { return kind > 0 && (kind <= 2 || kind == 7); }

/* A3s.dll 0x23413B00 */
void oo_synth_split_positions(oo_synth *s)
{
    const oo_position *from;
    oo_position *to;
    int32_t *bal, *mark;
    uint8_t *bal_set, *mark_set;
    const int32_t *sbal, *smark;
    const uint8_t *sbal_set, *smark_set;
    int32_t k, i, j, made;

    if (!(s->voice->flags & 0x100)) return;
    OO_COVER("synth_split_positions");
    for (k = 0; k < s->f61AAC + 4; ++k) {
        s->staged[k] = s->positions[k];
        s->staged_mark_value[k] = s->mark_value[k];
        s->staged_mark_set[k] = s->mark_set[k];
        s->staged_balance[k] = s->balance[k];
        s->staged_balance_set[k] = s->balance_set[k];
    }

    from = &s->staged[2];
    to = &s->positions[2];
    bal = &s->balance[2];
    mark = &s->mark_value[2];
    bal_set = &s->balance_set[2];
    mark_set = &s->mark_set[2];
    sbal = &s->staged_balance[2];
    smark = &s->staged_mark_value[2];
    sbal_set = &s->staged_balance_set[2];
    smark_set = &s->staged_mark_set[2];
    made = 0;
    for (i = 2; i < s->f61AAC + 2; ++i) {
        uint8_t moves;
        int32_t first, sum;
        uint16_t kind;
        ++made;
        *to = *from;
        *bal++ = *sbal++;
        *mark++ = *smark++;
        *bal_set++ = *sbal_set++;
        *mark_set++ = *smark_set++;
        if (to->flags & 0xC000) { /* not a phoneme: as it is */
            ++to;
            ++from;
            continue;
        }

        /* the first half */
        moves = (uint8_t)(to->w8E != to->w90 && to->w8A == 0 && to->parts == 2);
        kind = to->kind;
        if (quarter_kind(kind)) {
            OO_COVER("synth_split_positions/quarter");
            to->ratio_num = (uint16_t)oo_div_round(oo_imul32(to->ratio_num, 25), 100);
            first = 25;
            to->ratio_den = (uint16_t)oo_div_round(oo_imul32(to->ratio_den, 25), 100);
            to->part[10] = to->ratio_den;
            to->part[11] = 0;
            to->parts = 1;
        } else if (moves) {
            const uint16_t d = to->ratio_den;
            OO_COVER("synth_split_positions/parts");
            first = d ? (uint16_t)oo_div_round(oo_imul32(to->part[10], 100), d) : 0;
            to->ratio_num = d ? (uint16_t)oo_div_round(oo_imul32(to->ratio_num, to->part[10]), d) : 0;
            to->ratio_den = (uint16_t)to->part[10];
            to->part[11] = 0;
            to->parts = 1;
        } else {
            to->ratio_num = (uint16_t)oo_div_round(oo_imul32(to->ratio_num, 50), 100);
            first = 50;
            to->ratio_den = (uint16_t)oo_div_round(oo_imul32(to->ratio_den, 50), 100);
            for (j = 0; j < to->parts; ++j) to->part[10 + j] = (uint16_t)oo_div_round(oo_imul32(to->part[10 + j], 50), 100);
        }
        if (to->place == 3) to->place = 2;
        if (moves) {
            to->w94 = 0xFFFF;
            to->w90 = 0xFFFF;
            to->w98 = 0xFFFF;
        }

        /* the second half: the same staged position again */
        ++made;
        ++to;
        *to = *from;
        ++from;
        if (quarter_kind(kind)) {
            to->ratio_num = (uint16_t)oo_div_round(oo_imul32(to->ratio_num, 75), 100);
            to->ratio_den = (uint16_t)oo_div_round(oo_imul32(to->ratio_den, 75), 100);
            for (j = 0; j < to->parts; ++j) {
                to->part[10 + j] = part_at(to, 11 + j);
                to->part[j] = to->part[j + 1];
            }
            to->part[10 + to->parts - 1] = 0;
            to->parts -= 1;
            sum = 0;
            for (j = 0; j < to->parts; ++j) sum = oo_add32(sum, to->part[10 + j]);
            for (j = 0; j < to->parts; ++j)
                to->part[10 + j] = sum ? (uint16_t)oo_div_round(oo_imul32(to->ratio_den, to->part[10 + j]), sum) : 0;
        } else if (moves) {
            const uint16_t d = to->ratio_den;
            to->ratio_num = d ? (uint16_t)oo_div_round(oo_imul32(to->ratio_num, to->part[11]), d) : 0;
            to->ratio_den = (uint16_t)to->part[11];
            to->part[10] = to->part[11];
            to->part[0] = to->part[1];
            to->parts = 1;
        } else {
            const int32_t rest = (uint16_t)(100 - first);
            to->ratio_num = (uint16_t)oo_div_round(oo_imul32(to->ratio_num, rest), 100);
            to->ratio_den = (uint16_t)oo_div_round(oo_imul32(to->ratio_den, rest), 100);
            for (j = 0; j < to->parts; ++j)
                to->part[10 + j] = (uint16_t)oo_div_round(oo_imul32(to->part[10 + j], rest), 100);
        }
        if (to->place == 1) to->place = 2;
        if (moves) {
            to->w92 = 0xFFFF;
            to->w8E = 0xFFFF;
            to->w96 = 0xFFFF;
        }
        to->mem7C = NULL;
        to->f80 = 0;
        to->sfx_pending = 0;
        *bal++ = 0;
        *mark++ = 0;
        *bal_set++ = 0;
        ++to;
        *mark_set++ = 0;
    }

    /* the closing two, and the new count */
    *to = *from;
    *bal = *sbal;
    *mark = *smark;
    *bal_set = *sbal_set;
    *mark_set = *smark_set;
    to[1] = from[1];
    s->f61AAC = made;
    for (k = 0; k < 504; ++k) {
        oo_position_from_template(&s->staged[k], 0, 0);
        s->staged_mark_value[k] = 0;
        s->staged_mark_set[k] = 0;
        s->staged_balance[k] = 0;
        s->staged_balance_set[k] = 0;
    }
}

/* ---- the positions' levels ---- */

/* A3s.dll 0x2340DB80 */
void oo_synth_levels(oo_synth *s)
{
    const oo_voice_header *v = s->voice;
    const uint16_t rate = v->sample_rate;
    const int32_t per = rate ? oo_div_round(10000000, rate) : 0;
    double k;
    oo_position *p;

    OO_COVER("synth_levels");
    k = x87_to_f64(x87_div(x87_from_f64(100.0),
                           x87_sub(x87_from_f64(oo_crt_log10_const(0)), x87_from_f64(oo_crt_log10_const(1)))));
    for (p = &s->positions[1]; p->code != 0xE7FF; ++p) {
        const oo_segment *seg;
        const oo_unit_record *u;
        int32_t peak = 0, at = 0, sum = 0, i = 0, n;
        uint8_t later = 0;
        if (p->flags == 0x8000) { /* a pause */
            p->level = 200;
            p->start = 0;
            continue;
        }
        /* the original computes both addresses from the indexes, in 32 bits */
        seg = (const oo_segment *)((const uint8_t *)v->segments + oo_imul32((int32_t)p->segment, 56));
        u = (const oo_unit_record *)((const uint8_t *)v->units + oo_imul32(p->unit, 36));
        n = p->unit_count;
        if (n > 0) {
            for (i = 0; i < n; ++i) {
                if (u[i].peak > peak) {
                    peak = u[i].peak;
                    at = sum;
                    later = (uint8_t)(i != 0);
                }
                sum = oo_add32(sum, u[i].length);
            }
        }
        if (later || u[i - 1].peak != peak) {
            /* where the loudest unit starts, scaled to the position's duration */
            const uint16_t len = seg->duration;
            const int32_t pct = len ? oo_div_round(oo_imul32(p->ratio_den, 100), len) : 0;
            OO_COVER("synth_levels/scaled");
            at = oo_div_round(oo_imul32(oo_imul32(pct, at), per), 1000);
        }
        p->level = oo_crt_ftol2(x87_mul(
            x87_from_f64(oo_crt_pow(10.0, x87_to_f64(x87_div(x87_from_i32(peak), x87_from_f64(k))))),
            x87_from_f64(200.0)));
        p->start = at;
    }
}
