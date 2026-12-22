/*
 * intops.h - integer operations with the original's exact semantics.
 *
 * C leaves some of these undefined or implementation-defined (signed
 * overflow, right shift of negative values); the original's x86 code does
 * not. These helpers give the x86 result on every compiler.
 */
#ifndef OO_COMMON_INTOPS_H
#define OO_COMMON_INTOPS_H

#include <stdint.h>

/* `sar`: arithmetic shift right, defined for negative values. */
static inline int32_t oo_sar32(int32_t v, int s) { return v >= 0 ? v >> s : ~(~v >> s); }

/* `imul r32`: 32-bit product, wrapping on overflow. */
static inline int32_t oo_imul32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

/* `add r32` / `sub r32` with wrap-around. */
static inline int32_t oo_add32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline int32_t oo_sub32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }

/* |v| by cdq; xor; sub: INT_MIN stays INT_MIN. */
static inline int32_t oo_abs32(int32_t v)
{
    uint32_t sign = (uint32_t)oo_sar32(v, 31);
    return (int32_t)(((uint32_t)v ^ sign) - sign);
}

/* |v| / 2 the way the original computes it: abs by xor/sub (INT_MIN stays
 * INT_MIN), then a signed halving that rounds toward zero (cdq; sub; sar). */
static inline int32_t oo_half_abs(int32_t v)
{
    uint32_t sign = (uint32_t)oo_sar32(v, 31);
    int32_t a = (int32_t)(((uint32_t)v ^ sign) - sign);
    return a / 2;
}

/* Division rounding half away from zero, as the original's compiled
 * (x + |d|/2) / d and (x - |d|/2) / d: the sign test is on x, the
 * adjustment wraps on overflow and the division truncates. */
static inline int32_t oo_div_round(int32_t x, int32_t d)
{
    int32_t h = oo_half_abs(d);
    return (x >= 0 ? oo_add32(x, h) : oo_sub32(x, h)) / d;
}

#endif /* OO_COMMON_INTOPS_H */
