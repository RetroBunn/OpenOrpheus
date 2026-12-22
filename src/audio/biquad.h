/*
 * biquad.h - the engine's general second-order filter.
 *
 * One section has up to two poles and two zeros, each pair given by an
 * order (0, 1 or 2), a frequency and a bandwidth in Hz:
 *
 *     H(z) = gain * (1 + b1 z^-1 + b2 z^-2) / (1 - a1 z^-1 - a2 z^-2)
 *
 * The engine uses it for the tone controls and throughout synthesis.
 * Decompiled from A3s.dll 3.06; every function names its original.
 *
 * Layout: the struct matches the original object byte for byte (0x78 bytes),
 * because the hybrid build shares these objects with the original code.
 * All arithmetic goes through the x87 model so results match bit for bit.
 */
#ifndef OO_AUDIO_BIQUAD_H
#define OO_AUDIO_BIQUAD_H

#include <stdint.h>

#include "fp/x87.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct oo_biquad {
    int32_t pole_order;  /* +0x00  0, 1 or 2 */
    int32_t pad04;
    double pole_freq;    /* +0x08  Hz */
    double pole_bw;      /* +0x10  bandwidth, Hz (negative values narrow) */
    int32_t zero_order;  /* +0x18  0, 1 or 2 */
    int32_t pad1c;
    double zero_freq;    /* +0x20  Hz */
    double zero_bw;      /* +0x28  Hz */
    int32_t rate;        /* +0x30  sample rate, Hz */
    int32_t pad34;
    double gain_copy;    /* +0x38  set together with gain; not read here */
    double gain;         /* +0x40 */
    double a1;           /* +0x48  poles */
    double a2;           /* +0x50 */
    double b2;           /* +0x58  zeros */
    double b1;           /* +0x60 */
    double w1;           /* +0x68  state */
    double w2;           /* +0x70  state */
} oo_biquad;

/* Clear the state and design the filter. Returns f. (0x2340BB80) */
oo_biquad *oo_biquad_init(oo_biquad *f, int pole_order, int pole_freq, int pole_bw, int zero_order,
                          int zero_freq, int zero_bw, int rate);

/* Compute the coefficients; gain becomes 1. The state is kept. (0x2340B820) */
void oo_biquad_design(oo_biquad *f, int pole_order, int pole_freq, int pole_bw, int zero_order,
                      int zero_freq, int zero_bw, int rate);

/* |H| at `freq` Hz without the gain factor, as the x87 leaves it. (0x2340B980) */
x87_t oo_biquad_response(const oo_biquad *f, int freq);

/* Set gain so that the response at `freq` Hz is 1. (0x2340BA90) */
void oo_biquad_normalize(oo_biquad *f, int freq);

/* Filter n samples from in to out (may be the same buffer), clipping to
 * 16 bits. Ends with the original's `finit`. (0x23401500) */
void oo_biquad_run(oo_biquad *f, const int16_t *in, int16_t *out, int n);

/* The same filter on doubles, as the formant synthesiser runs it: n
 * samples from in to out (may be the same), each rounded to double; all
 * end with `finit`. (0x2341AE50) */
void oo_biquad_run_d(oo_biquad *f, const double *in, double *out, int32_t n);
/* Without the b2 term. (0x2341B000) */
void oo_biquad_run_d_noB2(oo_biquad *f, const double *in, double *out, int32_t n);
/* Adding the output to out[]. (0x2341AF80, 0x23408130 without b2) */
void oo_biquad_add_d(oo_biquad *f, const double *in, double *out, int32_t n);
void oo_biquad_add_d_noB2(oo_biquad *f, const double *in, double *out, int32_t n);
/* The first-order form: gain, a1, b1 and w1 only. (0x2341ADF0) */
void oo_biquad_run_first(oo_biquad *f, const double *in, double *out, int32_t n);
/* Doubles in, 16-bit samples out, clipped. (0x2341AEC0) */
void oo_biquad_run_d16(oo_biquad *f, const double *in, int16_t *out, int32_t n);
/* The same without the clipping, for OpenOrpheus's own limiter
 * (oo_fs_limit): what fits 16 bits is the same sample. */
void oo_biquad_run_d32(oo_biquad *f, const double *in, int32_t *out, int32_t n);

/* Set the state for a steady input x: w1 = w2 = x / |1 + b2 + b1|, or 0
 * when that sum is 0. (0x2340BB40) */
void oo_biquad_preset(oo_biquad *f, double x);

/* Set gain so that the response at `freq` Hz is `target` (1 when the
 * response is 0); gain_copy follows. (0x2340BA50) */
void oo_biquad_set_gain_at(oo_biquad *f, double target, int freq);

/* gain_copy = 1, and gain the factor that makes the DC gain 1: 0 when
 * 1 - a1 - a2 or 1 + b2 + b1 is 0. (0x2340BAD0, which runs on into
 * 0x2340B610) */
void oo_biquad_unity_dc(oo_biquad *f);

#ifdef __cplusplus
}
#endif

#endif /* OO_AUDIO_BIQUAD_H */
