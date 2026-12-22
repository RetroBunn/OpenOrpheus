/*
 * resample.h - the sample-rate converter. Decompiled from A3s.dll 3.06.
 *
 * Integer polyphase FIR filters in Q15: an interpolator that raises the
 * rate by L and a decimator that lowers it by M. Their 25-tap filters are
 * designed for factors 2 to 11. oo_resample converts a block by L/M.
 *
 * Each channel has a pair for sound effects (11025 Hz to the output rate)
 * and the synthesiser has one for the voice, set up for every utterance
 * from the voice's rate to the output rate. The set-up (0x234162E0, not
 * decompiled yet) approximates the ratio by the nearest L/M with both
 * factors 11 or less: 11025 to 22050 Hz is 2/1, and 16000 to 22050 Hz is
 * 11/8, so the natural voices come out at 22000 Hz.
 *
 * As in the original, the phases of the decimator and of the L/M path, and
 * two work buffers, are globals shared by every channel.
 */
#ifndef OO_AUDIO_RESAMPLE_H
#define OO_AUDIO_RESAMPLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Interpolator by L (0x1C bytes). Phase k of the 25-tap prototype filter h
 * holds h[k], h[k + L], h[k + 2L], ... */
typedef struct oo_interpolator {
    int32_t taps;       /* +0x00  prototype filter length (odd) */
    int32_t phase_taps; /* +0x04  taps in each phase: (taps + up) / up */
    int32_t **coef;     /* +0x08  [up] coefficients of each phase, Q15 */
    int32_t **hist;     /* +0x0C  [up] input history of each phase, newest first */
    int32_t *outs;      /* +0x10  [up] latest output of each phase */
    int32_t up;         /* +0x14  interpolation factor L */
    int32_t factor;     /* +0x18  factor the filter was designed for */
} oo_interpolator;

/* Decimator by M (0x14 bytes). */
typedef struct oo_decimator {
    int32_t taps;   /* +0x00  filter length (odd) */
    int32_t *coef;  /* +0x04  [taps] coefficients, Q15 */
    int32_t *hist;  /* +0x08  [taps] input history, newest first */
    int32_t down;   /* +0x0C  decimation factor M */
    int32_t factor; /* +0x10  factor the filter was designed for */
} oo_decimator;

/*
 * Convert n samples by itp->up / dec->down into dst; returns the number
 * written. With `flush`, both filters start from silence, 12 zeros follow
 * the input to push the filter's delay out, and the output samples that
 * only hold that delay are dropped (natural voices, one call per stretch
 * of speech). (0x23416430, __cdecl in the original)
 */
int32_t oo_resample(oo_decimator *dec, oo_interpolator *itp, const int16_t *src, int16_t *dst, int32_t n,
                    uint8_t flush);

/*
 * Interpolate n samples by `up` into dst; returns up * n. Re-designs the
 * filter first if `up` or `factor` differ from the object's. With
 * `sum_phases` (what every caller passes) each output is the sum of the
 * latest outputs of all phases; without it, phase k's output times L.
 * (0x23416090)
 */
int32_t oo_interp_run(oo_interpolator *itp, const int16_t *src, int16_t *dst, int32_t n, int32_t up,
                      int32_t factor, uint8_t sum_phases);

/* Decimate n samples by `down` into dst; returns the number written.
 * Re-designs the filter first if `down` or `factor` differ. (0x23415F30) */
int32_t oo_decim_run(oo_decimator *dec, const int16_t *src, int16_t *dst, int32_t n, int32_t down, int32_t factor);

/* Clear the histories and phase outputs. (0x23415CA0, 0x23415700) */
void oo_interp_clear(oo_interpolator *itp);
void oo_decim_clear(oo_decimator *dec);

/* Construct an interpolator for a prototype filter of `taps` taps (made
 * odd): up = factor = 1, no arrays yet. Returns itp. (0x23415AF0) */
oo_interpolator *oo_interp_init(oo_interpolator *itp, int32_t taps);

/* Construct a decimator for `taps` taps (made odd; none when that is not
 * positive): its arrays, with the history cleared, and down = factor = 1.
 * Returns dec. (0x23415770) */
oo_decimator *oo_decim_init(oo_decimator *dec, int32_t taps);

/*
 * L and M for converting rate_in to rate_out: equal rates give 1/1, a whole
 * ratio N gives N/1 (1/N down, with N cut to 16 bits); otherwise the
 * closest of the factor pairs 3-11 over 1-10, judged by
 * |big - small * L / M| and starting from an error of rate_out. When
 * nothing beats that, *up and *down are left as they were. (0x23415D60)
 */
void oo_resample_factors(int32_t rate_in, int32_t rate_out, int32_t *up, int32_t *down);

/* Set a pair up to convert rate_in to rate_out: the interpolator gets L
 * phases and the filter for max(L, M), the decimator M and the filter for
 * M. (0x234162E0, __cdecl) */
void oo_resample_setup(oo_decimator *dec, oo_interpolator *itp, int32_t rate_in, int32_t rate_out);

/* Allocate the interpolator's arrays for `up` phases of (taps + up) / up
 * taps each. (0x23415B30) */
void oo_interp_alloc(oo_interpolator *itp, int32_t up);

/* The pass-through filter: every phase 1, 0, 0, ... (0x23415D10) */
void oo_interp_identity(oo_interpolator *itp);

/* The filter for `factor` (2-11), spread over the phases; any other factor
 * gets the pass-through filter. (0x23415FD0) */
void oo_interp_design(oo_interpolator *itp, int32_t factor);

/* Set M and the filter for `factor` (2-11); any other factor gets M = 1 and
 * the pass-through filter. (0x23415EB0) */
void oo_decim_design(oo_decimator *dec, int32_t down, int32_t factor);

/* Free the interpolator's phase arrays (coef and hist, each of `up`
 * arrays, and outs); phase_taps becomes 0. (0x23415C00) */
void oo_interp_free(oo_interpolator *itp);

/* oo_interp_free, then up = factor = 1 and taps = 0. (0x23415FB0) */
void oo_interp_destroy(oo_interpolator *itp);

/* Free the decimator's arrays; taps becomes 0. (0x234157B0) */
void oo_decim_destroy(oo_decimator *dec);

#ifdef __cplusplus
}
#endif

#endif /* OO_AUDIO_RESAMPLE_H */
