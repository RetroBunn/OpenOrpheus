/*
 * crtmath.c - exact ports of the VC8 runtime's exp() and cos(), and of its
 * float-to-int conversion __ftol2_sse. See crtmath.h.
 *
 * On SSE2 CPUs A3s.dll's exp/cos (and __CIexp/__CIcos) run Intel's SSE2
 * libm routines (__exp_pentium4 at 0x2343288E, __cos_pentium4 at
 * 0x23432FDE). Those are plain IEEE double arithmetic, so they port to C
 * doubles exactly, one operation per instruction and in the same order, as
 * long as the compiler does real IEEE double arithmetic: no extended
 * precision (FLT_EVAL_METHOD 0, SSE2 on 32-bit x86) and no fused
 * multiply-add contraction. The checks below enforce that.
 * Packed instructions are written out per lane (a = low lane, b = high).
 *
 * Exact for every argument except:
 *   - cos(x) with |x| above about 90112, infinity or NaN: the original
 *     falls back to the x87 fcos instruction, whose results come from CPU
 *     microcode. The host cos() is used there instead.
 *   - exp(x) whose result overflows or underflows (x >= 709.79 or about
 *     x < -708.4): the runtime's error handler (_matherr / errno) may adjust
 *     the value; the port returns the value the routine computed.
 * Neither range occurs in the engine's own use.
 *
 * Verified against the original by tests/unit/crt_compare.c.
 */
#include "fp/crtmath.h"

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "common/intops.h"
#include "fp/x87.h"

#if defined(_MSC_VER)
#pragma fp_contract(off)
#if defined(_M_IX86) && (!defined(_M_IX86_FP) || _M_IX86_FP < 2)
#error "crtmath.c needs SSE2 double arithmetic: compile it with /arch:SSE2"
#endif
#else
#if !defined(__GNUC__) || defined(__clang__)
#pragma STDC FP_CONTRACT OFF /* GCC ignores this pragma; mul() below is the real guard */
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "crtmath.c needs IEEE double evaluation (FLT_EVAL_METHOD 0), e.g. -msse2 -mfpmath=sse on 32-bit x86"
#endif
#endif

#include "fp/crtmath_tables.inc"

static uint64_t bits_of(double v)
{
    uint64_t u;
    memcpy(&u, &v, 8);
    return u;
}

static double from_bits(uint64_t u)
{
    double v;
    memcpy(&v, &u, 8);
    return v;
}

/*
 * Every operation is IEEE double arithmetic done in software (src/fp/x87.c),
 * as the original's SSE2 code computes it. Plain C double arithmetic is not
 * safe here: a compiler may fuse a product with a following add into an
 * FMA (GCC's gnu modes do, across statements), and MSVC x86 uses the x87
 * for some double operations even with /arch:SSE2 (a function's last
 * operation, whose result returns in ST(0)), where the precision control
 * changes the result: the engine thread runs at 64 bits after its first
 * finit, and at 24 bits a whole run of exp() went wrong.
 */
static double mul(double a, double b) { return x87_ieee_mul(a, b); }
static double add(double a, double b) { return x87_ieee_add(a, b); }
static double sub(double a, double b) { return x87_ieee_sub(a, b); }

/* ---- exp: __exp_pentium4 (A3s.dll 0x2343288E) --------------------------- */

/* Results near overflow or underflow: final scaling on the x87 at 64-bit
 * precision, as the original does (0x23432993). */
static double exp_adjust(double res, uint64_t scale_bits, int32_t k)
{
    int32_t k1 = oo_sar32(k, 1), k2 = k - k1;
    uint64_t s_bits = (scale_bits & 0x000FFFFFFFFFFFFFu) | ((uint64_t)(uint32_t)(k1 + 0x3FF) << 52);
    uint64_t t_bits = (uint64_t)(uint32_t)(k2 + 0x3FF) << 52;
    x87_pc saved = x87_get_pc();
    x87_t a, s;
    double out;

    x87_set_pc(X87_PC64);
    a = x87_from_f64(res);
    s = x87_from_f64(from_bits(s_bits));
    a = x87_mul(a, s);
    a = x87_add(a, s);
    a = x87_mul(a, x87_from_f64(from_bits(t_bits)));
    out = x87_to_f64(a);
    x87_set_pc(saved);
    return out;
}

/* |x| below 2^-54, at or above 1024, infinite or NaN (A3s.dll 0x23432AFE). */
static double exp_special(double x)
{
    uint64_t u = bits_of(x);
    uint32_t hi = (uint32_t)(u >> 32), lo = (uint32_t)u, ahi = hi & 0x7FFFFFFFu;
    if (ahi < 0x40900000u) return add(x, 1.0);
    if (ahi >= 0x7FF00000u) {
        if (ahi > 0x7FF00000u || lo != 0) return x; /* NaN */
        return hi == 0x7FF00000u ? from_bits(0x7FF0000000000000u) : 0.0;
    }
    if (hi >= 0x80000000u) return mul(from_bits(0x0010000000000000u), from_bits(0x0010000000000000u)); /* 0 */
    return mul(from_bits(0x7FEFFFFFFFFFFFFFu), from_bits(0x7FEFFFFFFFFFFFFFu));                       /* inf */
}

static double exp_port(double x)
{
    const double L2E64 = from_bits(0x40571547652B82FEu); /* 64 / ln 2 */
    const double SHIFT = from_bits(0x4338000000000000u); /* 1.5 * 2^52 */
    const double LN2HI = from_bits(0x3F862E42FEFA0000u); /* ln 2 / 64, high part */
    const double LN2LO = from_bits(0x3D1CF79ABC9E3B3Au); /* ln 2 / 64, low part */
    const double A0 = from_bits(0x3F811074B1D108E5u), A1 = from_bits(0x3FC555555566A45Au);
    const double B0 = from_bits(0x3FA5555726ECED80u), B1 = from_bits(0x3FDFFFFFFFFFE17Bu);
    int32_t top = (int32_t)((bits_of(x) >> 48) & 0x7FFF);
    double t, n, p2, p3, r, q4a, q4b, q5a, q5b, s1, rr, rr4, m0, m1, res, scale, t0;
    uint64_t v7, scale_bits;
    int32_t big_n, k;
    int j;

    if ((uint32_t)((0x408F - top) | (top - 0x3C90)) >= 0x80000000u) return exp_special(x);

    t = mul(x, L2E64);
    t = add(t, SHIFT);
    v7 = bits_of(t);
    n = sub(t, SHIFT);
    p2 = mul(LN2HI, n);
    p3 = mul(LN2LO, n);
    r = sub(x, p2);
    big_n = (int32_t)(uint32_t)v7;
    j = (int)(big_n & 63);
    k = oo_sar32(big_n, 6);
    r = sub(r, p3);
    t0 = from_bits(exp_table[j][0]);
    q4a = mul(A0, r);
    q4b = mul(A1, r);
    s1 = r;
    rr = mul(r, r);
    q5a = add(B0, q4a);
    q5b = add(B1, q4b);
    rr4 = mul(rr, rr);
    s1 = add(s1, t0);
    scale_bits = (((uint64_t)((uint32_t)v7 & 0xFFFFFFC0u)) + 0xFFC0u) << 46; /* 2^k in the exponent field */
    m0 = mul(rr4, q5a);
    m1 = mul(rr, q5b);
    s1 = add(s1, m0);
    scale_bits |= exp_table[j][1]; /* 2^(j/64) * 2^k */
    res = add(m1, s1);
    if ((uint32_t)(k + 0x37E) > 0x77Cu) return exp_adjust(res, scale_bits, k);
    scale = from_bits(scale_bits);
    res = mul(res, scale);
    res = add(res, scale);
    return res;
}

/* ---- cos: __cos_pentium4 (A3s.dll 0x23432FDE) --------------------------- */

static double cos_port(double x)
{
    const double INV_PI32 = from_bits(0x40245F306DC9C883u); /* 32 / pi */
    const double SHIFT = from_bits(0x4338000000000000u);
    const double PI32HI = from_bits(0x3FB921FB54400000u);   /* pi / 32 in three parts */
    const double PI32MID = from_bits(0x3D90B4611A600000u);
    const double PI32LO = from_bits(0x3B63198A2E037073u);
    const double S5A = from_bits(0x3EC71DE3A556C734u), S5B = from_bits(0x3EFA01A01A01A01Au);
    const double S4A = from_bits(0xBF2A01A01A01A01Au), S4B = from_bits(0xBF56C16C16C16C17u);
    const double S3A = from_bits(0x3F81111111111111u), S3B = from_bits(0x3FA5555555555555u);
    const double S2A = from_bits(0xBFC5555555555555u), S2B = from_bits(0xBFE0000000000000u);
    uint16_t diff = (uint16_t)(((bits_of(x) >> 48) & 0x7FFF) - 0x3030u);
    double y, t, n, h, m, r1, r, l, p5a, p5b, p6a, p6b, r2, r4;
    double x0, x1, x2a, x2b, x3, x4, x5, x7, t0, t1, t2, t3;
    uint32_t idx;

    if (diff > 0x10C5u) {
        if ((int16_t)diff > 0x10C5) return cos(x); /* original: x87 fcos (not reproduced) */
        return sub(1.0, fabs(x));                  /* |x| < 2^-252 */
    }

    y = mul(INV_PI32, x);
    t = add(y, SHIFT);
    n = sub(t, SHIFT); /* nearest integer, ties to even: what cvtsd2si gives */
    h = mul(PI32HI, n);
    idx = ((uint32_t)(int32_t)n + 0x1C7610u) & 63u; /* +16: cos(x) = sin(x + pi/2) */
    t0 = from_bits(cos_table[idx][0]);
    t1 = from_bits(cos_table[idx][1]);
    t2 = from_bits(cos_table[idx][2]);
    t3 = from_bits(cos_table[idx][3]);
    m = mul(PI32MID, n);
    r1 = sub(x, h);
    l = mul(n, PI32LO);
    x7 = t1;
    x3 = r1;
    r = sub(r1, m);
    p5a = mul(S5A, r1);
    p5b = mul(S5B, r1);
    x7 = mul(x7, r);
    x3 = sub(x3, r);
    p5a = mul(p5a, r);
    p5b = mul(p5b, r);
    r2 = mul(r, r);
    x3 = sub(x3, m);
    x2a = t0;
    x2b = t1;
    x1 = sub(l, x3);
    x3 = t3;
    x2a = add(x2a, x3);
    x7 = sub(x7, x2a);
    x2a = mul(x2a, r);
    p6a = mul(S3A, r2);
    p6b = mul(S3B, r2);
    x3 = mul(x3, r);
    x2a = mul(x2a, r2);
    x2b = mul(x2b, r2);
    r4 = mul(r2, r2);
    p5a = add(p5a, S4A);
    p5b = add(p5b, S4B);
    x4 = mul(r, t0);
    p6a = add(p6a, S2A);
    p6b = add(p6b, S2B);
    p5a = mul(p5a, r4);
    p5b = mul(p5b, r4);
    x0 = x3;
    x3 = add(x3, t1);
    x1 = mul(x1, x7);
    x7 = x4;
    x4 = add(x4, x3);
    p6a = add(p6a, p5a);
    p6b = add(p6b, p5b);
    x5 = t1;
    x5 = sub(x5, x3);
    x3 = sub(x3, x4);
    x1 = add(x1, t2);
    p6a = mul(p6a, x2a);
    p6b = mul(p6b, x2b);
    x5 = add(x5, x0);
    x3 = add(x3, x7);
    x1 = add(x1, x5);
    x1 = add(x1, x3);
    x1 = add(x1, p6a);
    x1 = add(x1, p6b);
    x4 = add(x4, x1);
    return x4;
}

/* ---- pow: __pow_pentium4 (A3s.dll 0x23433549) --------------------------- */

/*
 * A transcription, one statement per instruction, of Intel's SSE2 routine:
 * log2(x) in three table steps, times y, then 2^(that) from a table and a
 * polynomial; with its own paths for a negative x (integer y), denormal x,
 * zeros, infinities, NaNs, and results that overflow or underflow. Each
 * XMM register is two 64-bit lanes; a lane the original never reads may hold
 * anything here, as there. Doubles go through the exact operations above.
 * Where the original calls the runtime's error support, the port returns the
 * value it hands over (errno is not modelled).
 */
typedef struct xmm {
    uint64_t lo, hi;
} xmm;

#include "fp/crtmath_pow_tables.inc"

enum {
    K_SHIFT = 0, /* 0x2344A800: 1.5 * 2^52 */
    K_MANT = 2,  /* 0x2344A810: fraction mask, both lanes */
    K_ONE = 4,   /* 0x2344A820: 1.0, both lanes */
    K_ABS = 6,   /* 0x2344A830: all but the sign, both lanes */
    K_EXPA = 8,  /* 0x2344A840: exp2 polynomial pair */
    K_EXPB = 10, /* 0x2344A850: exp2 polynomial pair */
    K_LN2 = 12,  /* 0x2344A860 */
    K_HIMASK = 13, /* 0x2344A868: keeps the top 26 fraction bits */
    K_NLOG2E = 14, /* 0x2344A870 */
    K_INF = 16, K_NINF = 17, K_NZERO = 18, K_NHUGE = 19, K_HUGE = 20, K_TINY = 21, K_DNAN = 22,
};

static uint64_t fadd(uint64_t a, uint64_t b) { return bits_of(add(from_bits(a), from_bits(b))); }
static uint64_t fsub(uint64_t a, uint64_t b) { return bits_of(sub(from_bits(a), from_bits(b))); }
static uint64_t fmul(uint64_t a, uint64_t b) { return bits_of(mul(from_bits(a), from_bits(b))); }
static xmm pair(const uint64_t p[2])
{
    xmm r;
    r.lo = p[0];
    r.hi = p[1];
    return r;
}
static xmm movd(uint32_t v)
{
    xmm r;
    r.lo = v;
    r.hi = 0;
    return r;
}
static void addpd(xmm *a, xmm b)
{
    a->lo = fadd(a->lo, b.lo);
    a->hi = fadd(a->hi, b.hi);
}
static void mulpd(xmm *a, xmm b)
{
    a->lo = fmul(a->lo, b.lo);
    a->hi = fmul(a->hi, b.hi);
}
static void andpd(xmm *a, xmm b)
{
    a->lo &= b.lo;
    a->hi &= b.hi;
}
static void orpd(xmm *a, xmm b)
{
    a->lo |= b.lo;
    a->hi |= b.hi;
}
static void psrlq(xmm *a, int n)
{
    a->lo >>= n;
    a->hi >>= n;
}
static uint64_t shl64(uint64_t v, uint64_t n) { return n >= 64 ? 0 : v << n; }
static void psllq(xmm *a, uint64_t n)
{
    a->lo = shl64(a->lo, n);
    a->hi = shl64(a->hi, n);
}
static uint32_t pextrw(xmm a, int k) { return (uint32_t)((k < 4 ? a.lo >> (16 * k) : a.hi >> (16 * (k - 4))) & 0xFFFFu); }
static void pinsrw3(xmm *a, uint32_t v) { a->lo = (a->lo & 0x0000FFFFFFFFFFFFu) | ((uint64_t)(v & 0xFFFFu) << 48); }
static xmm pshufd_ee(xmm a) /* the high lane twice */
{
    xmm r;
    r.lo = a.hi;
    r.hi = a.hi;
    return r;
}
static xmm pshufd_44(xmm a) /* the low lane twice */
{
    xmm r;
    r.lo = a.lo;
    r.hi = a.lo;
    return r;
}
static uint64_t dword_op(uint64_t a, uint64_t b, int what)
{
    uint64_t r = 0;
    int k;
    for (k = 0; k < 2; ++k) {
        uint32_t x = (uint32_t)(a >> (32 * k)), y = (uint32_t)(b >> (32 * k)), z;
        z = what == 0 ? x - y : (x == y ? 0xFFFFFFFFu : 0u);
        r |= (uint64_t)z << (32 * k);
    }
    return r;
}
static void psubd(xmm *a, xmm b)
{
    a->lo = dword_op(a->lo, b.lo, 0);
    a->hi = dword_op(a->hi, b.hi, 0);
}
static void pcmpeqd(xmm *a, xmm b)
{
    a->lo = dword_op(a->lo, b.lo, 1);
    a->hi = dword_op(a->hi, b.hi, 1);
}
static uint64_t maxsw0(uint64_t a) /* pmaxsw with zero, four words */
{
    uint64_t r = 0;
    int k;
    for (k = 0; k < 4; ++k) {
        int16_t w = (int16_t)(uint16_t)(a >> (16 * k));
        r |= (uint64_t)(uint16_t)(w > 0 ? w : 0) << (16 * k);
    }
    return r;
}
static uint32_t pmovmskb(xmm a)
{
    uint32_t m = 0;
    int k;
    for (k = 0; k < 8; ++k) {
        m |= (uint32_t)((a.lo >> (8 * k + 7)) & 1) << k;
        m |= (uint32_t)((a.hi >> (8 * k + 7)) & 1) << (k + 8);
    }
    return m;
}
static void cvtdq2pd(xmm *a)
{
    const int32_t l = (int32_t)(uint32_t)a->lo, h = (int32_t)(uint32_t)(a->lo >> 32);
    a->lo = bits_of((double)l);
    a->hi = bits_of((double)h);
}
static int32_t cvtsd2si(uint64_t d) { return x87_to_i32(x87_from_f64(from_bits(d))); } /* nearest even */
static uint64_t quiet(uint64_t nan) { return nan | 0x0008000000000000u; }          /* NaN + itself */

static double pow_port(double xd, double yd)
{
    const uint64_t X = bits_of(xd), Y = bits_of(yd);
    const xmm KMANT = pair(&pow_const[K_MANT]), KONE = pair(&pow_const[K_ONE]), KABS = pair(&pow_const[K_ABS]);
    xmm x0 = {0, 0}, x1 = {0, 0}, x2 = {0, 0}, x3 = {0, 0}, x4 = {0, 0}, x5 = {0, 0}, x6 = {0, 0}, x7 = {0, 0};
    uint32_t eax, ecx, edx, esi, edi;

    x0.lo = X;
    x7.lo = pow_const[K_MANT];
    x2.lo = pow_const[K_ONE];
    andpd(&x7, x0);
    x4.lo = x0.lo;
    psrlq(&x0, 44);
    eax = pextrw(x0, 0);
    orpd(&x7, x2);
    ecx = pextrw(x4, 3);
    eax &= 0xFF;
    eax = (eax + 1) & 0x1FE;
    x7.lo = fmul(x7.lo, pow_rcp1[eax / 2]);
    x5.lo = pow_rcp1[eax / 2];
    eax += eax;
    x6 = pair(pow_log1[eax / 4]);
    edx = 0x7FEF - ecx;
    ecx -= 0x10;
    ecx |= edx;
    if (ecx >= 0x80000000u) goto special_x;
    ecx = 0;
    edx = 0x3FE7F;
back_main:
    x1 = movd(edx);
    x0.lo -= x1.lo; /* psubq */
    x0.hi -= x1.hi;
    psrlq(&x0, 8);
    cvtdq2pd(&x0);
    x1.lo = pow_const[K_HIMASK];
    x3.lo = x7.lo;
    psrlq(&x7, 38);
    eax = pextrw(x7, 0);
    andpd(&x4, KMANT);
    eax &= 0xFF;
    eax = (eax + 1) & 0x1FE;
    x3.lo = fmul(x3.lo, pow_rcp2[eax / 2]);
    x5.lo = fmul(x5.lo, pow_rcp2[eax / 2]);
    eax += eax;
    addpd(&x6, pair(pow_log2[eax / 4]));
    orpd(&x4, KONE);
    x6.lo = fadd(x6.lo, x0.lo);
    andpd(&x1, x4);
    x2.lo = x3.lo;
    psrlq(&x3, 31);
    eax = pextrw(x3, 0);
    x0.lo = pow_const[K_HIMASK];
    x4.lo = fsub(x4.lo, x1.lo);
    x7.lo = pow_const[K_NLOG2E];
    eax &= 0x1FF;
    eax = (eax + 1) & 0x3FE;
    x5.lo = fmul(x5.lo, pow_rcp3[eax / 2]);
    x2.lo = fmul(x2.lo, pow_rcp3[eax / 2]);
    addpd(&x6, pair(pow_log3[eax / 2]));
    andpd(&x0, x5);
    x5.lo = fsub(x5.lo, x0.lo);
    x7.lo = fadd(x7.lo, x2.lo);
    x3.lo = x0.lo;
    x0.lo = fmul(x0.lo, x1.lo);
    x1.lo = fmul(x1.lo, x5.lo);
    x3.lo = fmul(x3.lo, x4.lo);
    x2.lo = fsub(x2.lo, x0.lo);
    x4.lo = fmul(x4.lo, x5.lo);
    x0.lo = x6.lo;
    x2.lo = fsub(x2.lo, x1.lo);
    x6.lo = fadd(x6.lo, x7.lo);
    x1.lo = Y;
    eax = pextrw(x1, 3);
    x2.lo = fsub(x2.lo, x3.lo);
    x0.lo = fsub(x0.lo, x6.lo);
    x3.lo = pow_const[K_HIMASK];
    edx = pextrw(x6, 3);
    x2.lo = fsub(x2.lo, x4.lo);
    x4.lo = x6.lo;
    x0.lo = fadd(x0.lo, x7.lo);
    x7.lo = fsub(x7.lo, x2.lo);
    x6.lo = fsub(x6.lo, x2.lo);
    x7.hi = x7.lo; /* unpcklpd */
    eax &= 0x7FF0;
    if (eax >= 0x7FF0) goto special_y;
    edx &= 0x7FF0;
    eax -= 0x3FF0;
    eax += edx;
    edx = 0x40A0 - eax;
    eax -= 0x3C70;
    edx |= eax;
    if (edx >= 0x80000000u) goto return_one_0;
back_xy_check:
    x4.lo = fsub(x4.lo, x6.lo);
    x2.lo = fsub(x2.lo, x4.lo);
    x4.lo = pow_const[K_HIMASK];
    andpd(&x3, x1);
    andpd(&x4, x6);
    x0.lo = fsub(x0.lo, x2.lo);
    x2.lo = x2.hi = 0;
    pinsrw3(&x2, 0x4060); /* 128 */
    x5.lo = x3.lo;
    x3.lo = fmul(x3.lo, x4.lo);
    x6.lo = fsub(x6.lo, x4.lo);
    x1.lo = fsub(x1.lo, x5.lo);
    x3.lo = fmul(x3.lo, x2.lo);
    x5.lo = fmul(x5.lo, x6.lo);
    x2 = pair(pow_poly[0]);
    x4.lo = fmul(x4.lo, x1.lo);
    eax = (uint32_t)cvtsd2si(x3.lo);
    x6.lo = fmul(x6.lo, x1.lo);
    x1 = pair(pow_poly[1]);
    x5.lo = fadd(x5.lo, x4.lo);
    x4 = pshufd_ee(x6);
    x5.lo = fadd(x5.lo, x6.lo);
    edx = 0x1FF7F - eax;
    eax += 0x1E1FF;
    edx |= eax;
    eax -= 0x1E1FF;
    if ((int32_t)edx <= 0) goto uf_of_cases;
    ecx += eax;
    eax &= 0x7F;
    ecx &= 0xFFFFFF80u;
    ecx += 0x1FF80;
    x4.lo = fadd(x4.lo, x0.lo);
    x0.lo = x3.lo;
    x3.lo = fadd(x3.lo, pow_const[K_SHIFT]);
    mulpd(&x2, x7);
    x3.lo = fsub(x3.lo, pow_const[K_SHIFT]);
    mulpd(&x7, x7);
    x0.lo = fsub(x0.lo, x3.lo);
    x3 = pair(pow_exp2[eax]);
    x6 = pair(&pow_const[K_EXPA]);
    mulpd(&x1, x7);
    addpd(&x2, x1);
    x1 = pshufd_ee(x2);
    x2.lo = fmul(x2.lo, x7.lo);
    x7.lo = x7.hi = 0;
    x2.lo = fadd(x2.lo, x1.lo);
    pinsrw3(&x7, 0x3F80); /* 2^-7 */
    x2.lo = fadd(x2.lo, x4.lo);
    x4.lo = pow_const[K_LN2];
    x1 = movd(ecx);
    x2.lo = fmul(x2.lo, Y);
    x0.lo = fmul(x0.lo, x7.lo);
    psllq(&x1, 45);
    x1 = pshufd_44(x1);
    x7 = pair(&pow_const[K_EXPB]);
    x5.lo = fadd(x5.lo, x2.lo);
    mulpd(&x3, x1);
    x0.lo = fadd(x0.lo, x5.lo);
    x0.hi = x0.lo;
    mulpd(&x6, x0);
    x4.lo = fmul(x4.lo, x0.lo);
    mulpd(&x0, x0);
    addpd(&x7, x6);
    mulpd(&x7, x0);
    x0.lo = fmul(x0.lo, x3.lo);
    x6 = pshufd_ee(x7);
    x0.lo = fmul(x0.lo, x7.lo);
    x5 = pshufd_ee(x3);
    x6.lo = fmul(x6.lo, x3.lo);
    x4.lo = fmul(x4.lo, x3.lo);
    x0.lo = fadd(x0.lo, x5.lo);
    x0.lo = fadd(x0.lo, x6.lo);
    x0.lo = fadd(x0.lo, x4.lo);
    x0.lo = fadd(x0.lo, x3.lo);
    return from_bits(x0.lo);

special_x: /* x not positive normal: negative, zero, denormal, infinite or NaN */
    x1.lo = Y;
    x3.lo = pow_const[K_ABS];
    eax = (uint32_t)x1.lo;
    x2.lo = x1.lo;
    andpd(&x1, x3);
    psrlq(&x1, 32);
    ecx = (uint32_t)x1.lo;
    if (ecx >= 0x7FF00000u) goto y_inf_nan_check_x;
    eax |= ecx;
    if (eax == 0) goto y_zero;
    if ((int32_t)edx >= 0) goto denormal_pos_x;
    edx = 0x7FEF - edx; /* neg; add: x's top word again */
    psllq(&x3, 52);
    orpd(&x2, x3);
    x3 = movd(0x3F3);
    psrlq(&x1, 20);
    psubd(&x1, x3);
    x3.lo = x3.hi = 0;
    x1.lo = maxsw0(x1.lo);
    x1.hi = maxsw0(x1.hi);
    psllq(&x2, x1.lo);
    pcmpeqd(&x2, x3);
    eax = pmovmskb(x2); /* y's fraction is zero: an integer */
    ecx = edx;
    edx &= 0x7FFF;
    if (edx >= 0x7FF0) goto inf_nan_x;
    eax &= 0xFF;
    if (eax != 0xFF) goto ret_invalid;
    x1.lo = Y;
    x2.lo = Y;
    x3 = movd(0x3F4);
    andpd(&x1, KABS);
    psrlq(&x1, 52);
    psubd(&x1, x3);
    x3.lo = pow_const[K_NZERO];
    psllq(&x2, x1.lo);
    pcmpeqd(&x2, x3);
    eax = pmovmskb(x2) & 0xFF; /* y odd */
    ecx = 0x3FF01;
    ecx += eax;
    ecx &= 0x40000; /* the result's sign */
    if (edx < 0x10) goto denormal_x;
    edx = 0xBFE7F;
    x3.lo = pow_const[K_MANT];
    x2.lo = pow_const[K_ONE];
    goto back_main;

y_inf_nan_check_x:
    x7.lo = X;
    x4.lo = X;
    edx = (uint32_t)x7.lo;
    psrlq(&x7, 32);
    eax = (uint32_t)x7.lo;
    ecx = eax;
    eax &= 0x7FFFFFFF;
    if (eax < 0x7FF00000u) goto y_inf_nan;
    if (eax > 0x7FF00000u) goto x_nan;
    if (edx > 0) goto x_nan;
    goto y_inf_nan;

denormal_pos_x:
    ecx = 0;
denormal_x:
    x0.lo = x0.hi = 0;
    pinsrw3(&x0, 0x43F0); /* 2^64 */
    x7.lo = pow_const[K_MANT];
    x2.lo = pow_const[K_ONE];
    x0.lo = fmul(x0.lo, x4.lo);
    edx = (uint32_t)x4.lo;
    psrlq(&x4, 32);
    eax = (uint32_t)x4.lo;
    if (edx == 0) goto zero_x;
back_den:
    andpd(&x7, x0);
    x4.lo = x0.lo;
    andpd(&x0, KABS);
    psrlq(&x0, 44);
    eax = pextrw(x0, 0);
    orpd(&x7, x2);
    eax &= 0xFF;
    eax = (eax + 1) & 0x1FE;
    x7.lo = fmul(x7.lo, pow_rcp1[eax / 2]);
    x5.lo = pow_rcp1[eax / 2];
    eax += eax;
    x6 = pair(pow_log1[eax / 4]);
    edx = 0x43E7F;
    goto back_main;

zero_x:
    edx = eax & 0x7FFFFFFF;
    if (edx != 0) goto back_den;
    if (!(Y >> 63)) goto zero_x_pos_y;
    ecx <<= 13;
    eax &= ecx;
    x0 = movd(0x7FF00000u | eax); /* infinity, signed (1 / x is computed too, and not used) */
    psllq(&x0, 32);
    return from_bits(x0.lo);
zero_x_pos_y:
    ecx <<= 13;
    eax &= ecx;
    if (eax != 0) goto ret_neg_zero;
    return 0.0;

inf_nan_x:
    x3.lo = pow_const[K_MANT];
    x1.lo = x1.hi = 0;
    andpd(&x3, x4);
    pcmpeqd(&x1, x3);
    ecx = pmovmskb(x1) & 0xFF;
    if (ecx != 0xFF) goto x_nan;
    ecx = pextrw(x4, 3) & 0x8000;
    if (ecx == 0) goto x_inf;
    eax &= 0xFF;
    if (eax != 0xFF) goto x_ninf;
    x1.lo = Y;
    x2.lo = Y;
    x3 = movd(0x3F4);
    andpd(&x1, KABS);
    psrlq(&x1, 52);
    psubd(&x1, x3);
    x3.lo = x3.hi = 0;
    psllq(&x2, x1.lo);
    pcmpeqd(&x2, x3);
    eax = pmovmskb(x2) & 0xFF;
    if (eax == 0xFF) goto x_ninf;
    x1.lo = Y;
    eax = pextrw(x1, 3) & 0x8000;
    if (eax == 0) goto ret_ninf;
ret_neg_zero:
    return from_bits(pow_const[K_NZERO]);
ret_ninf:
    return from_bits(pow_const[K_NINF]);
x_ninf:
x_inf:
    if (!(Y >> 63)) goto ret_inf;
    return 0.0;
x_nan:
    x4.lo = quiet(x4.lo);
    return from_bits(x4.lo);
ret_invalid:
    x2.lo = X;
    eax = (uint32_t)x2.lo;
    psrlq(&x2, 32);
    edx = (uint32_t)x2.lo & 0x7FFFFFFF;
    eax |= edx;
    ecx = 0;
    if (eax == 0) goto zero_x;
    return from_bits(pow_const[K_DNAN]);

special_y: /* y infinite or NaN */
    x4.lo = X;
    x2.lo = Y;
    x3.lo = pow_const[K_MANT];
    x1.lo = x1.hi = 0;
    andpd(&x3, x2);
    pcmpeqd(&x1, x3);
    eax = pmovmskb(x1) & 0xFF;
    if (eax != 0xFF) goto ret_y_nan;
    eax = (uint32_t)x4.lo;
    if (eax != 0) goto y_inf_nan;
    psrlq(&x4, 32);
    edx = (uint32_t)x4.lo;
    if (edx == 0x3FF00000u) goto ret_one;
    if (edx != 0xBFF00000u) goto y_inf_nan;
    return 1.0;
y_inf_nan:
    x3.lo = pow_const[K_MANT];
    x1.lo = x1.hi = 0;
    andpd(&x3, x2);
    pcmpeqd(&x1, x3);
    eax = pmovmskb(x1) & 0xFF;
    if (eax != 0xFF) goto ret_y_nan;
    eax = pextrw(x2, 3);
    x4.lo = X;
    eax &= 0x8000;
    ecx ^= 0xBFF00000u;
    edx |= ecx;
    if (edx == 0) goto ret_one;
    if (eax == 0) goto y_inf;
    eax = pextrw(x4, 3) & 0x7FF0;
    if (eax < 0x3FF0) goto ret_inf;
    return 0.0;
y_inf:
    eax = pextrw(x4, 3) & 0x7FF0;
    if (eax >= 0x3FF0) goto ret_inf;
    return 0.0;
ret_inf:
    return from_bits(pow_const[K_INF]);
ret_y_nan:
    x2.lo = quiet(x2.lo);
    return from_bits(x2.lo);
y_zero:
    eax = (uint32_t)x4.lo;
    psrlq(&x4, 32);
    edx = (uint32_t)x4.lo & 0x7FFFFFFF;
    ecx = eax;
    eax |= edx;
    x0.lo = pow_const[K_ONE];
    /* x a NaN: error 0x1D, whose handling returns x, quieted (0 ^ 0 is
     * error 0x1A, which keeps the 1) */
    if (edx > 0x7FF00000u || (edx == 0x7FF00000u && ecx != 0)) return from_bits(quiet(X));
    return from_bits(x0.lo);
ret_one:
    return from_bits(pow_rcp1[0]); /* 1.0 */

uf_of_cases: /* the result may overflow or underflow */
    if ((int32_t)eax <= 0) goto underflow_cases;
    if (eax >= 0x40000) goto ret_inf_of;
    edx = eax;
    eax &= 0x7F;
    ecx += 0x3FF00;
    edx -= 0x80;
    edx &= 0xFFFFFF80u;
    edi = 0x3FF0;
    goto of_cont;
underflow_cases:
    if ((int32_t)eax <= (int32_t)0xFFFC0200u) goto ret_zero_uf;
    edx = eax;
    eax &= 0x7F;
    ecx += 0x80;
    edx &= 0xFFFFFF80u;
    edx += 0x3FE80;
    edi = 0;
of_cont:
    x4.lo = fadd(x4.lo, x0.lo);
    x0.lo = x3.lo;
    x3.lo = fadd(x3.lo, pow_const[K_SHIFT]);
    esi = edx - 0x1FF80;
    mulpd(&x2, x7);
    x3.lo = fsub(x3.lo, pow_const[K_SHIFT]);
    mulpd(&x7, x7);
    x0.lo = fsub(x0.lo, x3.lo);
    x3 = pair(pow_exp2[eax]);
    x6 = pair(&pow_const[K_EXPA]);
    mulpd(&x1, x7);
    addpd(&x2, x1);
    x1 = pshufd_ee(x2);
    x2.lo = fmul(x2.lo, x7.lo);
    x2.lo = fadd(x2.lo, x1.lo);
    x2.lo = fadd(x2.lo, x4.lo);
    x4.lo = pow_const[K_LN2];
    x1 = movd(edx);
    edx -= 0x1FF80;
    edx = 0u - edx;
    edx = (uint32_t)oo_sar32((int32_t)edx, 7);
    edx += 2;
    eax = edx & 0x20;
    edx += eax;
    x7.lo = x7.hi = 0;
    pinsrw3(&x7, 0x3F80);
    x2.lo = fmul(x2.lo, Y);
    x0.lo = fmul(x0.lo, x7.lo);
    psllq(&x1, 45);
    x1 = pshufd_44(x1);
    x7 = pair(&pow_const[K_EXPB]);
    x5.lo = fadd(x5.lo, x2.lo);
    mulpd(&x3, x1);
    x0.lo = fadd(x0.lo, x5.lo);
    x0.hi = x0.lo;
    mulpd(&x6, x0);
    x4.lo = fmul(x4.lo, x0.lo);
    mulpd(&x0, x0);
    addpd(&x7, x6);
    mulpd(&x7, x0);
    x0.lo = fmul(x0.lo, x3.lo);
    x6 = pshufd_ee(x7);
    x0.lo = fmul(x0.lo, x7.lo);
    x5 = pshufd_ee(x3);
    x6.lo = fmul(x6.lo, x3.lo);
    x4.lo = fmul(x4.lo, x3.lo);
    x7 = movd(ecx);
    psllq(&x7, 45);
    x2 = movd(edx);
    x1.lo = x1.hi = ~(uint64_t)0;
    psllq(&x1, x2.lo);
    x0.lo = fadd(x0.lo, x5.lo);
    x0.lo = fadd(x0.lo, x6.lo);
    andpd(&x1, x3);
    x0.lo = fadd(x0.lo, x4.lo);
    x6.lo = x6.hi = 0;
    x4.lo = x4.hi = ~(uint64_t)0;
    psllq(&x4, x2.lo);
    x3.lo = fsub(x3.lo, x1.lo);
    x2.lo = x1.lo;
    x1.lo = fadd(x1.lo, x0.lo);
    andpd(&x1, x4);
    pinsrw3(&x6, edi);
    x2.lo = fsub(x2.lo, x1.lo);
    x0.lo = fadd(x0.lo, x2.lo);
    x0.lo = fadd(x0.lo, x3.lo);
    if ((int32_t)esi > 0) {
        x0.lo = fadd(x0.lo, x1.lo);
        x0.lo = fmul(x0.lo, x7.lo);
        x6.lo = fmul(x6.lo, x0.lo);
        x0.lo = fadd(x0.lo, x6.lo);
    } else {
        x0.lo = fmul(x0.lo, x7.lo);
        x1.lo = fmul(x1.lo, x7.lo);
        x0.lo = fadd(x0.lo, x1.lo);
        x6.lo = fmul(x6.lo, x0.lo);
        x0.lo = fadd(x0.lo, x6.lo);
    }
    return from_bits(x0.lo); /* infinity or zero: through the error support */
ret_zero_uf:
    x0.lo = fmul(pow_const[K_TINY], pow_const[K_TINY]);
    x1 = movd(ecx);
    psllq(&x1, 45);
    x0.lo |= x1.lo;
    return from_bits(x0.lo);
ret_inf_of:
    if (ecx == 0) return from_bits(fmul(pow_const[K_HUGE], pow_const[K_HUGE]));
    return from_bits(fmul(pow_const[K_NHUGE], pow_const[K_HUGE]));

return_one_0: /* the first estimate of y log2(x) is very small or very large */
    x4 = pshufd_44(x1);
    mulpd(&x4, x6);
    eax = pextrw(x4, 3) & 0x7FF0;
    edx = 0x40A0 - eax;
    eax -= 0x3C70;
    edx |= eax;
    if (edx < 0x80000000u) goto back_xy_check;
    if (eax < 0x80000000u) goto of_uf;
    ecx |= 0x1FF80; /* +-1 */
    x0 = movd(ecx);
    psllq(&x0, 45);
    return from_bits(x0.lo);
of_uf:
    x4.lo = X;
    edx = (pextrw(x4, 3) & 0x7FF0) - 0x3FF0;
    eax = pextrw(x1, 3);
    eax ^= edx;
    eax &= 0x8000;
    if (eax != 0) goto ret_zero_uf;
    goto ret_inf_of;
}

/* ---- entry points --------------------------------------------------------- */

#if defined(OO_HYBRID)
static double(__cdecl *orig_exp)(double);
static double(__cdecl *orig_cos)(double);

void oo_crt_bind_original(double(__cdecl *exp_fn)(double), double(__cdecl *cos_fn)(double))
{
    orig_exp = exp_fn;
    orig_cos = cos_fn;
}

double oo_crt_exp(double x) { return orig_exp ? orig_exp(x) : exp_port(x); }
double oo_crt_cos(double x) { return orig_cos ? orig_cos(x) : cos_port(x); }
#else
double oo_crt_exp(double x) { return exp_port(x); }
double oo_crt_cos(double x) { return cos_port(x); }
#endif
double oo_crt_pow(double x, double y) { return pow_port(x, y); }

int oo_crt_exact(void) { return 1; }

/* A3s.dll 0x2342BDB0 (__CIsqrt). An exact square root has at most 32
 * significant bits, so whether the sticky inexact flag was already set
 * makes no difference: rounding it to double changes nothing. */
x87_t oo_crt_sqrt(x87_t v)
{
    x87_t r = x87_sqrt(v);
    if (x87_get_pc() != X87_PC53) r = x87_from_f64(x87_to_f64(r));
    return r;
}

/* A3s.dll 0x2342C8C0 (ceil), on the bits: no arithmetic to round. */
double oo_crt_ceil(double x)
{
    uint64_t bits, frac;
    int e;

    memcpy(&bits, &x, 8);
    e = (int)((bits >> 52) & 0x7FF);
    if (e == 0x7FF) return x; /* NaN, infinity */
    if (e < 0x3FF) {          /* |x| < 1 */
        if ((bits << 1) == 0) return x;
        bits = bits >> 63 ? 0x8000000000000000u : 0x3FF0000000000000u; /* -0.0 or 1.0 */
    } else if (e < 0x433) { /* fraction bits left */
        frac = ((uint64_t)1 << (0x433 - e)) - 1;
        if (bits & frac) {
            if (!(bits >> 63)) bits += frac + 1; /* up to the next whole number */
            bits &= ~frac;
        }
    }
    memcpy(&x, &bits, 8);
    return x;
}

/* A3s.dll 0x2342BB40 (__ftol2_sse, SSE2 path) */
int32_t oo_crt_ftol2(x87_t v)
{
    double d = x87_to_f64(v); /* fstp qword */
    if (!(d > -2147483649.0 && d < 2147483648.0)) return INT32_MIN; /* cvttsd2si: integer indefinite */
    return (int32_t)d;
}

double oo_crt_log10_const(int which)
{
    static const uint64_t bits[2] = {0x4010DB90E68B8ABFu, 0x400268826A13EF40u};
    double d;
    memcpy(&d, &bits[which != 0], 8);
    return d;
}
