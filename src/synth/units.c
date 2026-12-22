/*
 * units.c - block mode 1: speech from recorded units. See units.h.
 * Decompiled from A3s.dll 3.06.
 */
#include "synth/units.h"

#include <stdlib.h>
#include <string.h>

#include "audio/biquad.h"
#include "audio/fade.h"
#include "audio/g722.h"
#include "common/coverage.h"
#include "common/intops.h"
#include "engine/pending.h"
#include "fp/crtmath.h"
#include "fp/x87.h"
#include "platform.h"
#include "synth/formant.h"
#include "synth/lpc.h"
#include "synth/prosody.h"
#include "synth/smooth.h"

/* Whether the head and the tail of a block fade linearly (A3s.dll
 * 0x23451334 and 0x23451335, both 1 at load). The head takes the kind of
 * fade the previous block's tail had. Shared by every channel. */
static uint8_t g_head_linear = 1, g_tail_linear = 1;

/* The original's saturation to 16 bits. */
static int16_t sat16(int32_t x)
{
    if (x <= -32768) return -32768;
    if (x >= 32767) return 32767;
    return (int16_t)x;
}

/* A3s.dll 0x2340F300: pct percent of n, kept within 12..1379 and n. */
static int32_t portion(int32_t pct, int32_t n)
{
    int32_t r = oo_imul32(pct, n) / 100;
    OO_COVER("units_portion");
    if (r <= 12)
        r = 12;
    else if (r >= 1379)
        r = 1379;
    return n < r ? n : r;
}

/* A3s.dll 0x2340F350 */
void oo_units_start(oo_synth *s)
{
    OO_COVER("units_start");
    s->overlap_prev = 0;
    s->overlap_next = 12;
    memset(s->overlap, 0, sizeof s->overlap);
    /* OpenOrpheus's own, past the original's object */
    s->smooth.on = !oo_plat_exact_synthesis();
    s->smooth.count = 0;
    s->smooth.blend = 0;
}

/* A3s.dll 0x2340EF10. The rule (A3s.dll 0x2346EA14) is never set, so 0. */
uint8_t oo_units_join_long(const oo_synth *s)
{
    uint16_t join = s->cursor->join;
    int at100 = join == 100, at0 = join == 0;
    int high = s->unit_params[OO_UP_JOIN] > 95, none = s->unit_params[OO_UP_JOIN] == 0;
    int32_t rule = oo_global_join_rule();

    OO_COVER("units_join_long");
    switch ((uint32_t)rule) {
    case 0:
    case 1:
        if (at100 || at0) return (uint8_t)at100;
        if (high) return 1;
        if (none) return 0;
        return rule == 0;
    case 2:
    case 3:
        OO_COVER("units_join_long/rule2-3");
        if (high || none) return (uint8_t)high;
        if (at100) return 1;
        if (at0) return 0;
        return rule == 2;
    default:
        OO_COVER("units_join_long/other_rule");
        return 0;
    }
}

/* A3s.dll 0x2340E690 */
int32_t oo_units_gain(const oo_synth *s, int32_t pos, const int16_t *block, int32_t level, int32_t n)
{
    uint16_t kind = s->positions[pos].kind;
    int32_t peak, gain;

    OO_COVER("units_gain");
    if (kind == 1 || kind == 2 || kind == 7 || kind == 6) {
        OO_COVER("units_gain/kept");
        return 100;
    }
    peak = oo_crt_ftol2(x87_from_i32(oo_peak(block, n))); /* fild, __ftol2_sse */
    if (peak == 0) {
        OO_COVER("units_gain/silent");
        return 0;
    }
    gain = oo_div_round(oo_imul32(level, 100), peak);
    if (gain > 250) {
        OO_COVER("units_gain/capped");
        return 250;
    }
    return gain;
}

/* ---- fetching the units ----------------------------------------------------- */

/* Samples per block at `rate`: one pitch period, rate / pitch, rounded. */
static int32_t frame_samples(const oo_synth *s, int32_t rate)
{
    int32_t fr = s->unit_params[OO_UP_PITCH];
    return fr ? oo_div_round(rate, fr) : 0;
}

/* A3s.dll 0x2340E730: bytes of the `rel` units after the cursor's first
 * (negative: before it), each with its header. 0 unless PCM or ADPCM. */
static int32_t units_bytes(const oo_synth *s, const oo_position *cur, int32_t rel)
{
    const oo_voice_header *v = s->voice;
    const oo_unit_record *rec = v->units + cur->unit;
    int32_t sum = 0, k;

    OO_COVER("units_bytes");
    switch (v->encoding) {
    case 1: /* PCM: two bytes a sample */
        for (k = 0; k < rel; ++k) sum = oo_add32(sum, oo_add32(v->unit_header, 2 * rec[k].length));
        for (k = 1; k <= -rel; ++k) sum = oo_sub32(sum, oo_add32(v->unit_header, 2 * rec[-k].length));
        break;
    case 2: /* ADPCM: half a byte */
        for (k = 0; k < rel; ++k) sum = oo_add32(sum, oo_add32(v->unit_header, (rec[k].length + 1) >> 1));
        for (k = 1; k <= -rel; ++k) sum = oo_sub32(sum, oo_add32(v->unit_header, (rec[-k].length + 1) >> 1));
        break;
    default:
        OO_COVER("units_bytes/other_encoding");
        break;
    }
    return sum;
}

/* A3s.dll 0x2340E890 */
int32_t oo_units_data_offset(const oo_synth *s, int32_t rel)
{
    const oo_voice_header *v = s->voice;
    const oo_position *cur = s->cursor;
    int32_t off = units_bytes(s, cur, rel);

    OO_COVER("units_data_offset");
    if (v->encoding == 2)
        off = oo_add32(oo_add32((int32_t)(((uint32_t)cur->first_sample + 1u) >> 1), off),
                       oo_imul32(cur->unit, v->unit_header));
    else
        off = oo_add32(oo_add32(oo_imul32(cur->unit, v->unit_header), off), oo_add32(cur->first_sample, cur->first_sample));
    if (off < 0) off = 0;
    if (v->data_size != -1 && off > v->data_size) {
        OO_COVER("units_data_offset/clamped");
        off = v->data_size;
    }
    return off;
}

/* A3s.dll 0x2340E830: where the window starts for unit `rel` of the
 * cursor's: its start, or (negative `rel`) minus the lengths of the units
 * before. */
static int32_t unit_start(const oo_synth *s, const oo_position *cur, int32_t rel)
{
    const oo_unit_record *rec = s->voice->units + cur->unit;
    int32_t sum = 0, k;
    OO_COVER("unit_start");
    if (rel >= 0) return rec[rel].start;
    for (k = 1; k <= -rel; ++k) sum = oo_sub32(sum, rec[-k].length);
    return sum;
}

/* A3s.dll 0x2340E910 */
void oo_units_span(const oo_synth *s, int32_t back, int32_t need, int32_t *first, int32_t *units, int32_t *lead,
                   int32_t *end, int32_t *repeat)
{
    const oo_position *cur = s->cursor;
    const oo_voice_header *v = s->voice;
    const oo_segment *prev_seg = oo_global_no_segment(), *next_seg = oo_global_no_segment();
    const oo_unit_record *rec, *r;
    int32_t i, k, rest;

    OO_COVER("units_span");
    *first = oo_add32(cur->unit, s->unit_index);
    rec = v->units + *first;
    if (rec->length == 0) {
        OO_COVER("units_span/empty");
        *first = cur->unit;
        *units = 0;
        *lead = 0;
        *end = 0;
        return;
    }
    if (cur->segment != 0) prev_seg = v->segments + (cur->segment - 1);
    if (cur->segment < v->segment_count - 1u) next_seg = v->segments + (cur->segment + 1);
    *lead = oo_sub32(s->unit_pos, back);
    *end = s->unit_pos;
    *repeat = oo_sub32(oo_add32(*lead, need), 1);
    *units = 0;

    /* forward over the units that cover the window */
    for (i = s->unit_index, r = rec; *repeat >= 0; ++i, ++r) {
        if (i >= cur->unit_count && next_seg->link == -1) {
            OO_COVER("units_span/short");
            break;
        }
        *units += 1;
        *repeat = oo_sub32(*repeat, r->length);
    }

    /* back over earlier units while the window starts before the first */
    k = s->unit_index;
    rest = oo_add32(unit_start(s, cur, k), s->unit_pos);
    rec = v->units + *first;
    if (*first == 0 && k == 0) {
        OO_COVER("units_span/very_first");
        if (*lead < 0) {
            *lead = oo_add32(*lead, rec->start);
            *end = oo_add32(*end, rec->start);
        }
        return;
    }
    if (*lead >= 0) return;
    OO_COVER("units_span/back");
    r = rec;
    do {
        if (rest <= 0 && prev_seg->link == -1) {
            OO_COVER("units_span/back_stopped");
            break;
        }
        if (k == 0) {
            *lead = oo_add32(*lead, r->start);
            *end = oo_add32(*end, r->start);
        }
        *first -= 1;
        *units += 1;
        *lead = oo_add32(*lead, r[-1].length);
        k -= 1;
        r -= 1;
        rest = oo_sub32(rest, r->length);
        *end = oo_add32(*end, r->length);
    } while (*lead < 0);
}

/* A3s.dll 0x2340B510 */
static int cache_find(const oo_unit_cache *c, oo_unit_cache_entry *item)
{
    uint32_t i;
    if (!c->entries) return 0;
    for (i = 0; i < c->count; ++i) {
        if (c->entries[i].unit == item->unit) {
            *item = c->entries[i];
            return 1;
        }
    }
    return 0;
}

/* A3s.dll 0x2340B4A0 */
static int cache_add(oo_unit_cache *c, const oo_unit_cache_entry *item)
{
    oo_unit_cache_entry *e;
    if (!c->entries) return 0;
    e = &c->entries[c->next];
    if (!e->data || item->size > c->max_size || item->unit == -1) return 0;
    memcpy(e->data, item->data, item->size);
    e->size = item->size;
    e->unit = item->unit;
    c->next = (c->next + 1u) % c->count;
    return 1;
}

/* A3s.dll 0x23408CE0. The G.722 state is at +0x47C in the decoder object;
 * the parametric encodings 3 and 4, which no voice file has, are in
 * src/synth/lpc.c. */
void oo_unit_decode(void *decoder, int32_t encoding, const uint8_t *src, int16_t *dst, int32_t n, int32_t n2,
                    int32_t level, int32_t a8, int32_t a9, double a10)
{
    OO_COVER("unit_decode");
    switch (encoding) {
    case 1: /* 16-bit PCM */
        OO_COVER("unit_decode/pcm");
        if (src)
            memcpy(dst, src, (size_t)oo_add32(n2, n2));
        else
            memset(dst, 0, (size_t)oo_add32(n2, n2));
        break;
    case 2: { /* G.722: decode 34 samples more and drop the first 34 */
        oo_g722 *st = (oo_g722 *)((uint8_t *)decoder + 0x47C);
        int32_t m = oo_add32(n2 & 1 ? oo_add32(n2, 1) : n2, 34), i;
        int16_t *buf = (int16_t *)malloc((size_t)m * 2u);
        OO_COVER("unit_decode/g722");
        oo_g722_reset(st);
        if (!buf) break; /* the original's operator new does not return here */
        if (src)
            oo_g722_decode(st, src, buf, m);
        else
            memset(buf, 0, (size_t)m * 2u);
        for (i = 0; i < n2; ++i) dst[i] = buf[i + 34];
        free(buf);
        break;
    }
    case 3:
    case 4: /* parametric */
        OO_COVER("unit_decode/parametric");
        oo_lpc_decode((oo_decoder *)decoder, src, dst, n, n2, (int16_t)level, (uint8_t)a8, (uint8_t)a9, a10);
        break;
    case 5:
    case 6: /* silence when there is no data */
        OO_COVER("unit_decode/silence");
        if (!src) memset(dst, 0, (size_t)oo_add32(n2, n2));
        break;
    default:
        break;
    }
}

/* A3s.dll 0x2340EB20: the samples of `units` units from `first` into dst,
 * from the cache or decoded (and cached). Units that would take the total
 * to 11168 samples or more are left out but still counted: returns the
 * total. */
static int32_t decode_units(oo_synth *s, int32_t first, int32_t units, int16_t *dst)
{
    int32_t end = oo_add32(first, units), total = 0, u;

    OO_COVER("decode_units");
    for (u = first; u < end; ++u) {
        oo_unit_cache_entry item;
        item.unit = u;
        item.size = 0;
        item.data = NULL;
        if (cache_find(s->cache, &item)) {
            uint32_t n = item.size >> 1;
            OO_COVER("decode_units/cached");
            total = oo_add32(total, (int32_t)n);
            if (total < 11168) {
                memcpy(dst, item.data, item.size);
                dst += n;
            }
        } else {
            int32_t len = s->voice->units[u].length;
            total = oo_add32(total, len);
            if (total < 11168) {
                int32_t off = oo_units_data_offset(s, u - s->cursor->unit);
                OO_COVER("decode_units/decoded");
                oo_unit_decode(&s->decoder, s->voice->encoding, s->voice->data + off, dst, len, len,
                               (uint16_t)s->unit_params[OO_UP_JOIN], 0, 0, 0.0);
                item.unit = u;
                item.size = (uint32_t)(2 * len);
                item.data = dst;
                cache_add(s->cache, &item);
                dst += len;
            }
        }
    }
    return total;
}

/* A3s.dll 0x23421D00: move n samples `by` places on, and with `fill` set
 * the first `by` samples to `value`. The original's memcpy copes with the
 * overlap. */
static void shift_samples(int16_t *x, int32_t n, int32_t by, uint8_t fill, int16_t value)
{
    int32_t i;
    if (!x || !by || !n) return;
    memmove(x + by, x, (size_t)oo_add32(n, n));
    if (!fill) return;
    for (i = 0; i < by; ++i) x[i] = value;
}

/* A3s.dll 0x2340EFB0 */
void oo_units_fetch(oo_synth *s, int16_t *out, int32_t *count, int32_t rate)
{
    int32_t first, units = 0, lead = 0, end = 0, repeat = 0, back, got, len, fr, sr;

    OO_COVER("units_fetch");
    memset(out, 0, OO_OUT_CAPACITY * sizeof out[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    *count = oo_add32(s->overlap_prev, frame_samples(s, rate));
    if (s->cursor->unit_count == 0 || s->no_units) {
        OO_COVER("units_fetch/none");
        return;
    }

    /* the window at the voice's rate: one frame plus the overlap */
    fr = s->unit_params[OO_UP_PITCH];
    sr = s->voice->sample_rate;
    back = rate ? oo_div_round(oo_imul32(sr, s->overlap_prev), rate) : 0;
    *count = oo_add32(fr ? oo_add32(oo_half_abs(fr), sr) / fr : 0, back);
    first = oo_add32(s->cursor->unit, s->unit_index);
    oo_units_span(s, back, oo_add32(*count, 2), &first, &units, &lead, &end, &repeat);
    if (units == 0) {
        OO_COVER("units_fetch/no_span");
        *count = oo_add32(s->overlap_prev, frame_samples(s, rate));
        return;
    }

    got = decode_units(s, first, units, s->unit_buf);
    if (lead < 0) { /* the window starts before the first unit */
        int32_t pad = -lead;
        OO_COVER("units_fetch/pad");
        shift_samples(s->unit_buf, got, pad, oo_units_join_long(s), 0);
        got += pad;
        lead = 0;
    }
    /* what is left of the window repeats the last unit */
    len = s->voice->units[first + units - 1].length;
    if (repeat > 0) {
        int32_t stop = oo_add32(len, got);
        OO_COVER("units_fetch/repeat");
        do {
            int32_t j;
            for (j = 0; got + j < stop; ++j) s->unit_buf[got + j] = s->unit_buf[got - len + j];
            repeat -= len;
            stop += len;
            got += len;
        } while (repeat > 0);
    }
    oo_resample(s->unit_decim, s->unit_interp, &s->unit_buf[lead], out, oo_add32(*count, 2), 1);
    *count = oo_add32(s->overlap_prev, frame_samples(s, rate));
}

/* The fades of the next block and how much of it overlaps the one after. */
typedef struct block_fades {
    int32_t head, fade, skip, keep_pct;
} block_fades;

/* (part of A3s.dll 0x2340F5D0) `body` samples from the unit's start, after the overlap's. */
static block_fades next_fades(oo_synth *s, int32_t body, int32_t rate)
{
    const oo_unit_record *rec = s->voice->units + oo_add32(s->cursor->unit, s->unit_index);
    const int32_t prev = s->overlap_prev;
    const uint8_t long_join = oo_units_join_long(s);
    block_fades f;

    g_head_linear = g_tail_linear;
    f.keep_pct = long_join ? 100 : 50;
    if (long_join) {
        OO_COVER("units_block/long_join");
        f.fade = rec->length;
        if (f.fade >= body) f.fade = body;
        f.skip = 0;
        g_tail_linear = 0;
    } else {
        f.fade = portion(50, body);
        f.skip = oo_sub32(body, f.fade);
        g_tail_linear = 1;
    }
    /* the head fades in over the previous unit's length, at the output rate */
    if (s->unit_index) {
        OO_COVER("units_block/next_unit");
        f.head = oo_imul32((rec - 1)->length, rate) / s->voice->sample_rate;
    } else {
        f.head = prev;
    }
    if (f.head >= prev) f.head = prev;
    return f;
}

/* A voice that asks for it has each block filtered. */
static void filter_block(oo_synth *s, int16_t *block, int32_t n)
{
    if (!(s->voice->flags & 2)) return;
    OO_COVER("units_block/filter");
    s->unit_filter.w2 = 0.0; /* fldz; fst; fstp */
    s->unit_filter.w1 = 0.0;
    oo_biquad_run(&s->unit_filter, block, block, (int16_t)n);
}

/* Scale a block by a percentage. */
static void scale_block(int16_t *block, int32_t n, int32_t gain)
{
    int32_t i;
    for (i = 0; i < n; ++i) block[i] = sat16(oo_div_round(oo_imul32(block[i], gain), 100));
}

/* ---- smoother joins: OpenOrpheus's own (src/synth/smooth.h) ---- */

#define VOICED 16000        /* 0.49: a unit that repeats the one before it this well is voiced */
#define BLEND_MS 35         /* how long the recording before a join goes on, at most, */
#define BLEND_PCT 75        /* and of the position's time */

/* How far a recorded unit repeats the one before it, or the one after it when
 * it is the first here: high for a voice. From the units just decoded. */
static int32_t repeats(const oo_synth *s, int32_t first, int32_t units, int32_t unit)
{
    const oo_unit_record *rec = s->voice->units;
    const int32_t room = (int32_t)(sizeof s->unit_buf / sizeof s->unit_buf[0]);
    int32_t at = 0, u, a, b;

    if (unit < first || unit >= first + units || units < 2) return 0;
    if (unit == first) ++unit;
    for (u = first; u < unit; ++u) at += rec[u].length;
    a = rec[unit - 1].length;
    b = rec[unit].length;
    if (at + b > room) return 0;
    return oo_smooth_likeness(s->unit_buf + at - a, s->unit_buf + at, a < b ? a : b);
}

/* As oo_units_fetch, n samples in all, with `reach` more on either side. Also
 * how far the unit repeats the one before it. */
static void fetch_wide(oo_synth *s, int16_t *out, int32_t n, int32_t reach, int32_t rate, int32_t *voiced)
{
    const int32_t sr = s->voice->sample_rate, room = (int32_t)(sizeof s->unit_buf / sizeof s->unit_buf[0]);
    const int32_t back = oo_div_round(oo_imul32(sr, oo_add32(s->overlap_prev, reach)), rate);
    const int32_t need = oo_add32(oo_div_round(oo_imul32(sr, n + 2 * reach), rate), 2);
    int32_t first = 0, units = 0, lead = 0, end = 0, repeat = 0, got, len;

    memset(out, 0, (size_t)(n + 2 * reach) * sizeof out[0]);
    memset(s->unit_buf, 0, sizeof s->unit_buf);
    *voiced = 0;
    oo_units_span(s, back, need, &first, &units, &lead, &end, &repeat);
    if (units == 0) return;
    got = decode_units(s, first, units, s->unit_buf);
    *voiced = repeats(s, first, units, oo_add32(s->cursor->unit, s->unit_index));
    if (got > room) got = room;
    if (lead < 0) { /* the window starts before the first unit */
        const int32_t pad = -lead;
        if (pad >= room) return;
        shift_samples(s->unit_buf, got + pad > room ? room - pad : got, pad, 1, 0);
        got = got + pad > room ? room : got + pad;
        lead = 0;
    }
    /* what is left of the window repeats the last unit */
    len = s->voice->units[first + units - 1].length;
    for (; repeat > 0 && len > 0 && len <= got && got + len <= room; repeat -= len, got += len)
        memcpy(s->unit_buf + got, s->unit_buf + got - len, (size_t)len * sizeof s->unit_buf[0]);
    if (lead + need > room) return;
    oo_resample(s->unit_decim, s->unit_interp, &s->unit_buf[lead], out, need, 1);
}

/* The next block as oo_units_block makes it, but lined up with the one before
 * and, after a join between two voiced recordings, with the one before the
 * join still sounding. */
static int32_t smooth_block(oo_synth *s, int16_t *block, int32_t *count, int32_t body, int32_t rate)
{
    oo_smooth_state *m = &s->smooth;
    const int32_t unit = oo_add32(s->cursor->unit, s->unit_index), prev = s->overlap_prev, n = oo_add32(prev, body);
    int32_t reach = rate / 1800, move = 0, voiced; /* half a millisecond and a little */
    block_fades f;

    OO_COVER("units_block/smooth");
    if (reach > OO_SMOOTH_REACH) reach = OO_SMOOTH_REACH;
    fetch_wide(s, m->wide, n, reach, rate, &voiced);
    if (m->count > 0) {
        /* the two blocks with their units' starts at the same place */
        const int32_t a = m->before < prev ? m->before : prev;
        const int32_t b = m->count - m->before < body ? m->count - m->before : body;
        move = oo_smooth_align(m->last + m->before - a, m->wide + prev - a, a + b, reach);
        if (s->pos != m->pos && unit != m->unit && unit != m->unit + 1) { /* another recording */
            m->blend = 0;
            if (voiced > VOICED && m->voiced > VOICED) {
                int32_t ms = s->cursor->ratio_den * BLEND_PCT / 100;
                if (ms > BLEND_MS) ms = BLEND_MS;
                oo_smooth_join(m, oo_div_round(oo_imul32(ms, rate) / 1000, body));
            }
        }
    }
    memcpy(block, m->wide + reach + move, (size_t)n * sizeof block[0]);
    filter_block(s, block, n);

    /* the original scales a block once it has its fades: the same gain, before them */
    f = next_fades(s, body, rate);
    memcpy(m->wide, block, (size_t)n * sizeof block[0]);
    oo_crossfade(g_head_linear, g_tail_linear, m->wide, n, f.head, f.fade, prev, f.skip, 200);
    scale_block(block, n, oo_units_gain(s, s->pos, m->wide, s->level, n));
    oo_smooth_blend(m, block, n, prev);
    memcpy(m->last, block, (size_t)n * sizeof block[0]);
    m->count = n;
    m->before = prev;
    m->unit = unit;
    m->pos = s->pos;
    m->voiced = voiced;

    oo_crossfade(g_head_linear, g_tail_linear, block, n, f.head, f.fade, prev, f.skip, 200);
    s->overlap_next = portion(f.keep_pct, body);
    oo_overlap_add(block, s->overlap, n, prev, s->overlap_next);
    s->overlap_prev = s->overlap_next;
    *count = oo_sub32(n, s->overlap_next);
    return s->overlap_next;
}

/* A3s.dll 0x2340F5D0 */
int32_t oo_units_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate)
{
    uint32_t flags;
    block_fades f;
    int32_t prev, body;

    OO_COVER("units_block");
    oo_units_choose(s);
    oo_units_params(s);
    oo_units_level(s);
    flags = s->voice->flags;
    if (!(flags & 0x10) || s->method != 0) {
        OO_COVER("units_block/no_units");
        return oo_formant_synth(s, unit_synth, s->unit_params, (flags >> 9) & 0xFFFFFF01u, block, count);
    }
    if (s->smooth.on) { /* OpenOrpheus's own, when the synthesis is not exact */
        body = frame_samples(s, rate);
        if (s->cursor->unit_count != 0 && !s->no_units && body > 0 && s->overlap_prev + body <= OO_SMOOTH_BLOCK)
            return smooth_block(s, block, count, body, rate);
        s->smooth.count = 0;
        s->smooth.blend = 0;
    }
    oo_units_fetch(s, block, count, rate);
    filter_block(s, block, *count);

    prev = s->overlap_prev;
    body = oo_sub32(*count, prev);
    f = next_fades(s, body, rate);
    oo_crossfade(g_head_linear, g_tail_linear, block, *count, f.head, f.fade, prev, f.skip, 200);

    s->overlap_next = portion(f.keep_pct, body);
    scale_block(block, *count, oo_units_gain(s, s->pos, block, s->level, *count));
    oo_overlap_add(block, s->overlap, *count, s->overlap_prev, s->overlap_next);
    s->overlap_prev = s->overlap_next;
    *count = oo_sub32(*count, s->overlap_next);
    return s->overlap_next;
}
