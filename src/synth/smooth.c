/*
 * smooth.c - smoother joins for the natural voices. See smooth.h.
 * OpenOrpheus's own; integer arithmetic only.
 */
#include "synth/smooth.h"

#include <string.h>

#include "common/coverage.h"

#define ALIKE 9830  /* 0.3: two blocks enough alike to line up */
#define BETTER 655  /* 0.02: a move worth making */

/* The whole square root. */
static int64_t root(int64_t x)
{
    uint64_t v = (uint64_t)x, r = 0, b = (uint64_t)1 << 62;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
        b >>= 2;
    }
    return (int64_t)r;
}

/* xy over the roots of xx and yy, 32767 for 1. */
static int32_t ratio(int64_t xy, int64_t xx, int64_t yy)
{
    const int64_t d = root(xx) * root(yy);
    int64_t r;
    if (d < 4096) return 0; /* silence */
    r = xy * 32767 / d;
    return (int32_t)(r > 32767 ? 32767 : r < -32767 ? -32767 : r);
}

static int64_t product(const int16_t *a, const int16_t *b, int32_t n)
{
    int64_t sum = 0;
    int32_t i;
    for (i = 0; i < n; ++i) sum += (int32_t)a[i] * b[i];
    return sum;
}

int32_t oo_smooth_likeness(const int16_t *a, const int16_t *b, int32_t n)
{
    return ratio(product(a, b, n), product(a, a, n), product(b, b, n));
}

int32_t oo_smooth_align(const int16_t *was, const int16_t *wide, int32_t n, int32_t reach)
{
    const int64_t xx = product(was, was, n);
    int64_t yy = product(wide, wide, n);
    int32_t d, best = reach, best_score = -0x10000, best_like = 0, here = 0;

    OO_COVER("smooth_align");
    for (d = 0; d <= 2 * reach; ++d) {
        const int32_t like = ratio(product(was, wide + d, n), xx, yy), off = d < reach ? reach - d : d - reach;
        const int32_t score = reach ? like - off * 3277 / reach : like;
        if (d == reach) here = like;
        if (score > best_score) {
            best_score = score;
            best_like = like;
            best = d;
        }
        yy += (int32_t)wide[d + n] * wide[d + n] - (int32_t)wide[d] * wide[d];
    }
    if (best_like < ALIKE || best_score < here + BETTER) return 0;
    OO_COVER("smooth_align/moved");
    return best - reach;
}

void oo_smooth_join(oo_smooth_state *m, int32_t blocks)
{
    OO_COVER("smooth_join");
    m->blend = blocks;
    m->blend_total = blocks;
    m->left_count = m->count;
    m->left_before = m->before;
    memcpy(m->left, m->last, (size_t)m->count * sizeof m->left[0]);
}

void oo_smooth_blend(oo_smooth_state *m, int16_t *x, int32_t n, int32_t before)
{
    const int32_t period = m->left_count - m->left_before;
    int32_t i, part;

    if (m->blend <= 0) return;
    OO_COVER("smooth_blend");
    part = 256 * m->blend / (m->blend_total + 1);
    --m->blend;
    if (period <= 0) return;
    for (i = 0; i < n; ++i) {
        /* the units' starts at the same place; past either end, the period next to it again */
        int32_t at = m->left_before - before + i;
        while (at < 0) at += period;
        while (at >= m->left_count) at -= period;
        x[i] = (int16_t)((m->left[at] * part + x[i] * (256 - part)) / 256);
    }
}
