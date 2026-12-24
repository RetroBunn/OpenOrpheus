/* tones.c - the contours of a tone language's words, from targets. See tones.h. */
#include "synth/tones.h"

#include <stddef.h>

#include "common/coverage.h"
#include "common/intops.h"

/* the pitches above and below which a word that ends is at the high or the
 * low level, for a word after it that follows by the original's levels */
#define HIGH_END 150
#define LOW_END (-200)

/* the fastest a word may start, cents a word: no tone ends faster */
#define FASTEST 4000

void oo_tone_contour(oo_synth_part *w, const oo_synth_part *prev, const oo_tone_targets *rec)
{
    oo_contour *c = &w->contour;
    int32_t start = rec->start, speed = rec->speed, total = w->duration, at = 0, k, end;

    OO_COVER("tone_contour");
    if (prev) {
        const oo_contour *b = &prev->contour;
        speed = 0;
        start = b->count > 0 && b->count <= 5 ? b->value[b->count - 1] : b->value0;
        if (b->kind == OO_TONE_TARGETS && b->count == 5 && b->dur[4] > 0) {
            /* the speed of its last fifth, in cents over this word */
            OO_COVER("tone_contour/moving");
            speed = oo_div_round(oo_imul32(oo_sub32(b->value[4], b->value[3]), total), b->dur[4]);
            if (speed > FASTEST) speed = FASTEST;
            if (speed < -FASTEST) speed = -FASTEST;
        }
    }
    c->kind = OO_TONE_TARGETS;
    c->value0 = start;
    c->time0 = 0;
    c->no_clamp = 1;
    c->count = 5;
    for (k = 0; k < 5; ++k) {
        const int32_t left = oo_add32(oo_imul32(start, rec->pitch[k]), oo_imul32(speed, rec->moving[k]));
        const int32_t t = oo_imul32(total, k + 1) / 5;
        c->value[k] = oo_add32(rec->target[k], oo_div_round(left, 1000));
        c->dur[k] = oo_sub32(t, at);
        at = t;
    }
    end = c->value[4];
    c->end_level = end >= HIGH_END ? 2 : end <= LOW_END ? 0 : 1;
}

/* A contour's length, ms. */
static int32_t contour_length(const oo_contour *c)
{
    int32_t t = c->time0, k;
    for (k = 0; k < c->count && k < 5; ++k) t = oo_add32(t, c->dur[k]);
    return t;
}

/* The raise at `at` ms of `total`, between the record's tenths. */
static int32_t raise_at(const oo_tone_question *q, int32_t percent, int32_t at, int32_t total)
{
    int32_t x, k;
    if (at <= 0 || total <= 0) {
        x = 0;
    } else if (at >= total) {
        x = 1000;
    } else {
        while (total > 1000000) { /* so that the product below stays in 32 bits */
            total /= 2;
            at /= 2;
        }
        x = oo_imul32(at, 1000) / total;
    }
    k = x / 100;
    x -= oo_imul32(k, 100);
    x = k >= 10 ? oo_imul32(q->raise[10], 100)
                : oo_add32(oo_imul32(q->raise[k], 100 - x), oo_imul32(q->raise[k + 1], x));
    return oo_div_round(oo_imul32(oo_div_round(x, 100), percent), 100);
}

void oo_tone_raise(oo_contour *c, int32_t n, const oo_tone_question *q, int32_t percent)
{
    int32_t total = 0, at = 0, k, j;

    OO_COVER("tone_raise");
    for (k = 0; k < n; ++k) total = oo_add32(total, contour_length(&c[k]));
    for (k = 0; k < n; ++k, ++c) {
        const int32_t length = contour_length(c);
        if (c->kind == OO_TONE_TARGETS) {
            int32_t t = at;
            c->value0 = oo_add32(c->value0, raise_at(q, percent, t, total));
            for (j = 0; j < c->count && j < 5; ++j) {
                t = oo_add32(t, c->dur[j]);
                c->value[j] = oo_add32(c->value[j], raise_at(q, percent, t, total));
            }
        }
        at = oo_add32(at, length);
    }
}

void oo_tone_raise_last(oo_contour *c, int32_t n, const oo_tone_last *q)
{
    int32_t k = n - 1, j;

    while (k >= 0 && c[k].kind == -1 && c[k].count == 0) --k; /* the pauses after it */
    if (k < 0 || c[k].kind != OO_TONE_TARGETS) return;
    OO_COVER("tone_raise_last");
    for (j = 0; j < c[k].count && j < 5; ++j) {
        const int32_t way = oo_sub32(q->high, c[k].value[j]);
        c[k].value[j] = oo_add32(c[k].value[j], oo_div_round(oo_imul32(way, q->share[j]), 100));
    }
}
