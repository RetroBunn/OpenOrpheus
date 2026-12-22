/*
 * x87.h - exact software model of the x87 floating-point unit.
 *
 * The original engine does its floating-point maths on the x87 FPU. Results
 * there depend on the precision-control setting (24, 53 or 64 significand
 * bits) and on which values stay in 80-bit registers and which are stored
 * to memory as double. Plain C double arithmetic does not reproduce that, so
 * decompiled code that must match the original bit for bit uses this type
 * instead, on any CPU:
 *
 *   - x87_t is one x87 register value (80-bit extended precision).
 *   - Every arithmetic operation rounds its exact result once, to nearest
 *     even, at the current precision control of the calling thread, keeping
 *     the extended exponent range. That is what the FPU does.
 *   - Conversions to double / float / integers behave like fstp / fistp.
 *
 * The precision-control state is per thread. It starts at 53 bits (the
 * Windows default for new threads) and x87_finit() sets it to 64 bits, as
 * the original's `finit` instructions do. In the hybrid build (decompiled
 * functions patched into the running original, Windows x86 only) the state
 * is the real FPU control word instead; see OO_X87_HARDWARE_STATE.
 *
 * Not modelled: extended-precision denormals (results below 2^-16382 flush
 * to zero), exception flags, NaN payloads (all NaNs are the default NaN),
 * and rounding modes other than round-to-nearest-even.
 *
 * Portable C99. Verified against hardware by tests/unit/x87_hw_test.c.
 */
#ifndef OO_FP_X87_H
#define OO_FP_X87_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum x87_pc { X87_PC24 = 24, X87_PC53 = 53, X87_PC64 = 64 } x87_pc;

enum { X87_ZERO = 0, X87_NORMAL = 1, X87_INF = 2, X87_NAN = 3 };

typedef struct x87_t {
    uint64_t sig;  /* significand, integer bit at bit 63 (NORMAL only) */
    int32_t exp;   /* unbiased exponent: value = sig * 2^(exp - 63) */
    uint8_t sign;  /* 1 = negative */
    uint8_t kind;  /* X87_ZERO, X87_NORMAL, X87_INF, X87_NAN */
} x87_t;

/* Precision-control state of the calling thread. */
x87_pc x87_get_pc(void);
void x87_set_pc(x87_pc pc);
/* `finit`: precision control 64 bits, round to nearest. */
void x87_finit(void);

/* Loads (fld / fild): exact, no rounding. */
x87_t x87_from_f64(double v);
x87_t x87_from_f32(float v);
x87_t x87_from_i32(int32_t v);
x87_t x87_zero(void);  /* fldz */
x87_t x87_one(void);   /* fld1 */

/* Stores: rounding to nearest even into the target format, whatever the
 * precision control (fstp m64 / m32), or to an integer (fistp; out of range
 * gives the "integer indefinite" value 0x8000 / 0x80000000). */
double x87_to_f64(x87_t v);
float x87_to_f32(x87_t v);
int16_t x87_to_i16(x87_t v);
int32_t x87_to_i32(x87_t v);

/* Arithmetic, rounded at the current precision control. */
x87_t x87_add(x87_t a, x87_t b);
x87_t x87_sub(x87_t a, x87_t b);  /* a - b */
x87_t x87_mul(x87_t a, x87_t b);
x87_t x87_div(x87_t a, x87_t b);  /* a / b */
x87_t x87_sqrt(x87_t a);
x87_t x87_chs(x87_t a);  /* fchs: exact */
x87_t x87_abs(x87_t a);  /* fabs: exact */

/* Comparison (fcom / fucom): -1 a < b, 0 equal, 1 a > b, 2 unordered. */
int x87_cmp(x87_t a, x87_t b);

/* IEEE double arithmetic (round to nearest even), done in software: what
 * SSE2 computes, whatever the x87 precision control and whatever the C
 * compiler would do with plain double arithmetic. For finite operands; a
 * NaN operand gives the x87 default NaN. */
double x87_ieee_add(double a, double b);
double x87_ieee_sub(double a, double b);
double x87_ieee_mul(double a, double b);

/* Raw 80-bit form (little-endian, as fstp tbyte stores it), for tests and
 * for handing values to and from real x87 code in the hybrid build. */
void x87_to_bits(x87_t v, uint8_t out[10]);
x87_t x87_from_bits(const uint8_t in[10]);

#ifdef __cplusplus
}
#endif

#endif /* OO_FP_X87_H */
