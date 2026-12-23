/*
 * ending.c - how speech ends. See ending.h.
 * OpenOrpheus's own; integer arithmetic only.
 */
#include "synth/ending.h"

#include <string.h>

#include "common/coverage.h"
#include "platform.h"
#include "synth/compact.h"
#include "synth/formant.h"

/* The most a block of the rest hands out: a channel takes no more in its first
 * block after a start (oo_channel_emit). */
#define MAX_BLOCK 172

void oo_ending_start(oo_synth *s)
{
    s->ending.on = !oo_plat_exact_synthesis();
    s->ending.count = 0;
    s->ending.at = 0;
}

void oo_ending_fade(int16_t *x, int32_t n)
{
    int32_t i;
    for (i = 0; i < n; ++i) {
        /* 3 t^2 - 2 t^3, t from 1 to 0, in Q15 */
        const int32_t t = (int32_t)((int64_t)(n - i) * 32768 / (n + 1));
        const int32_t g = (int32_t)(((int64_t)t * t >> 15) * (3 * 32768 - 2 * t) >> 15);
        x[i] = (int16_t)((int32_t)x[i] * g / 32768);
    }
}

void oo_ending_take(oo_synth *s, void *unit_synth, int32_t mode)
{
    oo_ending *const e = &s->ending;
    int32_t n = 0;

    if (!e->on) return;
    switch (mode) {
    case 1: /* a natural voice: what its last block kept back, already fading */
        OO_COVER("ending_take/units");
        n = s->overlap_prev;
        if (n <= 0 || n > (int32_t)(sizeof s->overlap / sizeof s->overlap[0])) return;
        memcpy(e->x, s->overlap, (size_t)n * sizeof e->x[0]);
        s->overlap_prev = 0;
        oo_ending_fade(e->x + n - n / 3, n / 3); /* the long joins' window does not reach 0 */
        break;
    case 8: /* a formant voice that stopped without its last block */
        n = oo_formant_ending(s, unit_synth, e->x);
        break;
    case 9: /* a compact voice: its last periods' ringing */
        n = oo_compact_ending(s, e->x);
        break;
    default:
        return;
    }
    while (n > 0 && e->x[n - 1] == 0) --n; /* an end in silence is as long as it was */
    e->count = n;
    e->at = 0;
}

void oo_ending_add(oo_synth *s, int16_t *block, int32_t n)
{
    oo_ending *const e = &s->ending;
    int32_t i;

    if (e->at >= e->count) return;
    OO_COVER("ending_add");
    for (i = 0; i < n && e->at < e->count; ++i, ++e->at) {
        const int32_t v = block[i] + e->x[e->at];
        block[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

int32_t oo_ending_rest(oo_synth *s, int16_t *block)
{
    oo_ending *const e = &s->ending;
    int32_t n = e->count - e->at;

    if (n <= 0) return 0;
    OO_COVER("ending_rest");
    if (n > MAX_BLOCK) n = MAX_BLOCK;
    memcpy(block, e->x + e->at, (size_t)n * sizeof block[0]);
    e->at += n;
    return n;
}
