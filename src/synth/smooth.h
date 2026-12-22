/*
 * smooth.h - smoother joins for the natural voices. OpenOrpheus's own, not in
 * the original, and only when the synthesis is not exact
 * (oo_plat_exact_synthesis): src/synth/units.c asks for it.
 *
 * Where one recording follows another, the original goes from the one to the
 * other in a single pitch period. Two vowels a little apart then change their
 * timbre at once, which is heard as a click. Here the recording before the
 * join goes on being said, its last period again and again, under the new one,
 * fading out over some 35 ms (docs/standalone.md). Each block is also moved up
 * to half a millisecond to line up with the one before it, as the recordings'
 * pitch marks are not all in the same place in the period.
 *
 * Integer arithmetic only.
 */
#ifndef OO_SYNTH_SMOOTH_H
#define OO_SYNTH_SMOOTH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OO_SMOOTH_BLOCK 2758 /* samples in a block with its overlap, as OO_OUT_CAPACITY */
#define OO_SMOOTH_REACH 32   /* the most samples a block may be moved either way */
#define OO_SMOOTH_SPARE 128  /* what the resampler may write past a block: 12 samples by its L, at most 11 */

typedef struct oo_smooth_state {
    int32_t on;                     /* 0: the original's joins */
    int32_t count;                  /* samples in last[]; 0 when nothing came before */
    int32_t before;                 /* how many of them come before its unit's start */
    int32_t unit;                   /* that unit, in the voice's table */
    int32_t pos;                    /* and its position */
    int32_t voiced;                 /* how far it repeats the period before it (oo_smooth_likeness) */
    int32_t left_count;             /* count and before, for left[] */
    int32_t left_before;
    int32_t blend;                  /* blocks left[] still sounds in, */
    int32_t blend_total;            /* of this many */
    int16_t last[OO_SMOOTH_BLOCK];  /* the last block, before its fades */
    int16_t left[OO_SMOOTH_BLOCK];  /* the last block before the join */
    int16_t wide[OO_SMOOTH_BLOCK + 2 * OO_SMOOTH_REACH + OO_SMOOTH_SPARE]; /* a block with room to move */
} oo_smooth_state;

/* How alike two stretches of n samples are: 32767 the same but for their
 * level, 0 nothing in common (or silence), below 0 opposite. */
int32_t oo_smooth_likeness(const int16_t *a, const int16_t *b, int32_t n);

/* Where n samples of wide[], from its start to 2 * reach samples on, are most
 * like was[]: the move from `reach`, -reach to reach. 0 when nowhere is much
 * better than there. A move costs up to a tenth of the likeness. */
int32_t oo_smooth_align(const int16_t *was, const int16_t *wide, int32_t n, int32_t reach);

/* The last block is the recording before a join: it goes on for `blocks` more. */
void oo_smooth_join(oo_smooth_state *m, int32_t blocks);

/* Mix what goes on from before the join into the next block: n samples, its
 * unit starting after `before` of them. Each block less, down to none. */
void oo_smooth_blend(oo_smooth_state *m, int16_t *x, int32_t n, int32_t before);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_SMOOTH_H */
