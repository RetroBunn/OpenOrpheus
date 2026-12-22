/*
 * units.h - block mode 1: speech from recorded units (the natural voices).
 * Decompiled from A3s.dll 3.06.
 *
 * Each block: the units' samples (decoded, G.722 for the shipped voices,
 * and resampled to the output rate), an optional filter,
 * fades at both ends, a gain that scales the block's peak to a level, and
 * an overlap-add with the previous block's tail. The last overlap_next
 * samples are held back for the next block.
 */
#ifndef OO_SYNTH_UNITS_H
#define OO_SYNTH_UNITS_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Mode 1 starts: nothing to overlap yet. (0x2340F350) */
void oo_units_start(oo_synth *s);

/*
 * The next block into block[], *count set to the samples to output; returns
 * the number of samples held back. A voice without units (or another
 * synthesis method) goes to oo_formant_synth instead, whose result is returned.
 * (0x2340F5D0)
 */
int32_t oo_units_block(oo_synth *s, void *unit_synth, int16_t *block, int32_t *count, int32_t rate);

/* The block's units at the voice's rate, resampled into out[] with the
 * flush mode; *count set to the samples a block takes at `rate` (one frame
 * plus the overlap). (0x2340EFB0) */
void oo_units_fetch(oo_synth *s, int16_t *out, int32_t *count, int32_t rate);

/*
 * Decode n2 samples of one unit from src into dst: encoding 1 is 16-bit
 * PCM, 2 is G.722 (src/audio/g722.h), 5 and 6 are silence. The parametric
 * encodings 3 and 4 go to the original, the only ones to use n, level, a8,
 * a9 and a10. Without src the output is silence. (0x23408CE0)
 */
void oo_unit_decode(void *decoder, int32_t encoding, const uint8_t *src, int16_t *dst, int32_t n, int32_t n2,
                    int32_t level, int32_t a8, int32_t a9, double a10);

/*
 * Which units cover a window of `need` samples (at the voice's rate) that
 * starts `back` samples before the read position. Sets the first unit and
 * their number, `lead` (where the window starts in them; negative when it
 * starts before them), `end`, and `repeat` (what is left of the window
 * after the last unit, to be filled by repeating it). Neighbouring
 * positions lend units unless their segment's link is -1. With an empty
 * first unit, only first, units, lead and end are set. (0x2340E910)
 */
void oo_units_span(const oo_synth *s, int32_t back, int32_t need, int32_t *first, int32_t *units, int32_t *lead,
                   int32_t *end, int32_t *repeat);

/* Byte offset in the recordings of unit `rel` of the cursor's (each unit's
 * header included), clamped to the data. (0x2340E890) */
int32_t oo_units_data_offset(const oo_synth *s, int32_t rel);

/* 1 when the next join is long: the whole block overlaps and the tail fades
 * with the window over the unit's length; 0 for half the block and a
 * linear fade. (0x2340EF10) */
uint8_t oo_units_join_long(const oo_synth *s);

/* Gain in percent that scales the block's peak to `level` (at most 250);
 * 100 for some kinds of position, 0 for a silent block. (0x2340E690) */
int32_t oo_units_gain(const oo_synth *s, int32_t pos, const int16_t *block, int32_t level, int32_t n);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_UNITS_H */
