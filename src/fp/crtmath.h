/*
 * crtmath.h - the C runtime maths functions the original engine uses.
 *
 * A3s.dll links the Visual C++ 2005 runtime statically. On a CPU with SSE2
 * its exp() and cos() (and the register-argument forms __CIexp / __CIcos the
 * compiler emits) take Intel's SSE2 "pentium4" routines: the argument is
 * rounded to double and the result computed with SSE2 double arithmetic.
 * crtmath.c ports those routines exactly; see the limits listed there.
 *
 * sqrt() runs on the x87 (oo_crt_sqrt).
 *
 * The compiler converts floating point to an integer by calling
 * __ftol2_sse: oo_crt_ftol2.
 */
#ifndef OO_FP_CRTMATH_H
#define OO_FP_CRTMATH_H

#include <stdint.h>

#include "fp/x87.h"

#ifdef __cplusplus
extern "C" {
#endif

double oo_crt_exp(double x); /* VC8 exp(), pentium4 path (A3s.dll 0x2343288E) */
double oo_crt_cos(double x); /* VC8 cos(), pentium4 path (A3s.dll 0x23432FDE) */
double oo_crt_pow(double x, double y); /* VC8 pow(), pentium4 path (A3s.dll 0x23433549) */

/* VC8 __CIlog10 (A3s.dll 0x2342C1B0) at the only two values the engine
 * takes it, 16384 (which 0) and 200 (which 1): two doubles, which
 * crt_compare checks against the original's. */
double oo_crt_log10_const(int which);

/* VC8 __CIsqrt (A3s.dll 0x2342BDB0): fsqrt at the current precision. When
 * the control word is not the default 0x27F (53-bit precision, as on a new
 * thread), the runtime's exit path sees the inexact flag and hands the
 * result through its error handling, which turns it into a double: at
 * 64-bit precision, after a finit, the result is rounded twice. */
x87_t oo_crt_sqrt(x87_t v);

/* VC8 ceil() (A3s.dll 0x2342C8C0). Its SSE2 path and its x87 path both
 * give the exact ceiling of a finite double (-0.0 for -1 < x < 0); NaNs and
 * infinities come back as they are. */
double oo_crt_ceil(double x);

/* VC8 __ftol2_sse (A3s.dll 0x2342BB40), what (int) of a floating-point
 * value compiles to: ST(0) is stored as a double (rounded to nearest), then
 * truncated by cvttsd2si. Out of range or NaN gives 0x80000000. */
int32_t oo_crt_ftol2(x87_t v);

#if defined(OO_HYBRID)
/* Hybrid build only: route oo_crt_exp/oo_crt_cos to the original's own
 * cdecl double(double) entry points inside A3s.dll instead of the ports,
 * for bisecting a mismatch. NULL restores the ports. */
void oo_crt_bind_original(double(__cdecl *exp_fn)(double), double(__cdecl *cos_fn)(double));
#endif

/* 1: oo_crt_exp/oo_crt_cos reproduce the original (within crtmath.c's limits). */
int oo_crt_exact(void);

#ifdef __cplusplus
}
#endif

#endif /* OO_FP_CRTMATH_H */
