/* The parametric decoder: the unit decoder's encodings 3 and 4, which no
 * voice file has. A frame holds a predictor's line spectral frequencies and
 * an excitation (noise and pulses, or the frame before scaled, and pulses);
 * the decoder keeps a ring of excitations and smooths the frequencies over
 * seven frames, turns them into the predictor and filters the excitation. */
#ifndef OO_SYNTH_LPC_H
#define OO_SYNTH_LPC_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* n quantised values to doubles: mode 0, 16-bit over 65534; mode 1, 8-bit
 * steps added to the values before (prev), over 5080. (0x2340CAE0) */
void oo_lpc_dequant(const uint8_t *src, double *out, double *prev, int32_t n, int32_t mode);

/* Keeps n frequencies (fractions of the rate) apart and below 0.499. (0x2340CCA0) */
void oo_lpc_space(double *x, int32_t n);

/* out[i] = cos(2 pi x[i]). (0x2340CE00) */
void oo_lpc_cos(const double *x, double *out, int32_t n);

/* The first n/2 + 1 coefficients of the polynomial whose roots' cosines are
 * x[0], x[2], ... (0x2340CE40) */
void oo_lpc_poly(const double *x, double *a, int32_t n);

/* Spaces the n frequencies lsf, then writes the predictor's coefficients
 * a[0..n] (for an odd n, the middle one is left as it was). (0x2340CF50) */
void oo_lpc_from_lsf(double *lsf, double *a, int32_t n);

/* The filter's coefficients: b and c, n + 1 each. (0x2340C6C0) */
void oo_lpc_set_coefs(oo_dec_aux *f, const double *b, const double *c);

/* Filters count samples, in place when in == out. (0x2340C720) */
void oo_lpc_filter(oo_dec_aux *f, const double *in, double *out, int32_t count);

/* An entry's ring: n values pushed (0x23421FA0) or the last one repeated n
 * times (0x234220D0); both return the ring's weighted average, which the
 * entry keeps. The value at the ring's middle. (0x23422260) */
double oo_lpc_entry_push(oo_dec_entry *e, const double *src, int16_t n);
double oo_lpc_entry_repeat(oo_dec_entry *e, int16_t n);
double oo_lpc_entry_middle(const oo_dec_entry *e);

/* y = y * a + x over n samples, clipped into them; *state carries y. (0x23422290) */
uint8_t oo_lpc_deemphasis(int16_t *x, int32_t n, double a, double *state);

/* A frame's excitation into buf, by the store's method (0 and 1: noise and
 * pulses; 2 and 3: the frame before scaled, and pulses), and its level.
 * The pointers are the frame's fields (oo_lpc_decode). Returns 0 for an
 * unknown method. (0x23416C00) */
uint8_t oo_lpc_excite(oo_dec_store *st, int16_t *buf, double *level, const uint8_t *scale, const uint8_t *gain,
                      const uint8_t *pulses8, const uint8_t *pulses16, const uint8_t *positions,
                      const uint8_t *noise, int32_t n);

/* count samples into out: the excitation (frame, or without one a ramp and
 * noise mixed by mix percent), the predictor from the order frequencies
 * lsf, the filter, the clipping. (0x2340D200) */
void oo_lpc_synth(oo_dec_aux *f, double *lsf, int32_t order, int32_t mix, double gain, const int16_t *frame,
                  int16_t *out, uint8_t reset, int32_t count, int32_t rate);

/* The unit decoder for encodings 3 and 4 (0x23408CE0's cases 3 and 4):
 * src's frame (or none, to repeat the one before) into the decoder, then,
 * when synth is set or there is no frame, n2 samples into dst. */
void oo_lpc_decode(oo_decoder *d, const uint8_t *src, int16_t *dst, int32_t n, int32_t n2, int16_t mix,
                   uint8_t synth, uint8_t excite, double smooth);

#ifdef __cplusplus
}
#endif

#endif
