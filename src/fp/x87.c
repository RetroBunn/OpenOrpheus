/*
 * x87.c - exact software model of the x87 FPU. See x87.h.
 *
 * Every operation first forms the exact result as a 128-bit significand
 * (plus a sticky bit for anything below it), then rounds once in x87_round().
 */
#include "x87.h"

#include <string.h>

#define EXP_MAX 16383    /* largest unbiased extended exponent */
#define EXP_MIN (-16382) /* smallest normal unbiased extended exponent */

/* ---- precision-control state ------------------------------------------ */

#if defined(OO_X87_HARDWARE_STATE)
/* Hybrid build: the decompiled code runs inside the original process, on
 * threads where the original's own code also uses the FPU, so the real
 * control word is the state. MSVC x86 only. */
#include <float.h>

x87_pc x87_get_pc(void)
{
    unsigned int cw = _control87(0, 0) & _MCW_PC;
    return cw == _PC_24 ? X87_PC24 : cw == _PC_53 ? X87_PC53 : X87_PC64;
}

void x87_set_pc(x87_pc pc)
{
    _control87(pc == X87_PC24 ? _PC_24 : pc == X87_PC53 ? _PC_53 : _PC_64, _MCW_PC);
}

void x87_finit(void)
{
    __asm finit
}
#else
#if defined(_MSC_VER)
#define OO_TLS __declspec(thread)
#else
#define OO_TLS _Thread_local
#endif

/* 0 means "not set yet" = the 53-bit default of a new Windows thread. */
static OO_TLS int tls_pc;

x87_pc x87_get_pc(void) { return tls_pc ? (x87_pc)tls_pc : X87_PC53; }
void x87_set_pc(x87_pc pc) { tls_pc = (int)pc; }
void x87_finit(void) { tls_pc = X87_PC64; }
#endif

/* ---- 128-bit helpers -------------------------------------------------- */

typedef struct u128 {
    uint64_t hi, lo;
} u128;

static u128 mul64(uint64_t a, uint64_t b)
{
    uint64_t a0 = a & 0xFFFFFFFFu, a1 = a >> 32, b0 = b & 0xFFFFFFFFu, b1 = b >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
    u128 r;
    r.lo = (mid << 32) | (p00 & 0xFFFFFFFFu);
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return r;
}

/* Leading zeros by halves: six steps, where counting bit by bit took up to 63
 * (it runs after every subtraction that cancels and on every integer load). */
static int clz64(uint64_t v)
{
    int n = 0;
    if (!v) return 64;
    if (!(v >> 32)) { n += 32; v <<= 32; }
    if (!(v >> 48)) { n += 16; v <<= 16; }
    if (!(v >> 56)) { n += 8; v <<= 8; }
    if (!(v >> 60)) { n += 4; v <<= 4; }
    if (!(v >> 62)) { n += 2; v <<= 2; }
    if (!(v >> 63)) n += 1;
    return n;
}

/* Shift right by s (0..any), OR-ing the lost bits into *sticky. */
static u128 shr128(u128 v, int s, int *sticky)
{
    u128 r;
    if (s <= 0) return v;
    if (s >= 128) {
        *sticky |= (v.hi | v.lo) != 0;
        r.hi = r.lo = 0;
    } else if (s >= 64) {
        *sticky |= v.lo != 0 || (s > 64 && (v.hi << (128 - s)) != 0);
        r.lo = s == 64 ? v.hi : v.hi >> (s - 64);
        r.hi = 0;
    } else {
        *sticky |= (v.lo << (64 - s)) != 0;
        r.lo = (v.lo >> s) | (v.hi << (64 - s));
        r.hi = v.hi >> s;
    }
    return r;
}

static u128 shl128(u128 v, int s)
{
    u128 r;
    if (s <= 0) return v;
    if (s >= 64) {
        r.hi = s == 64 ? v.lo : v.lo << (s - 64);
        r.lo = 0;
    } else {
        r.hi = (v.hi << s) | (v.lo >> (64 - s));
        r.lo = v.lo << s;
    }
    return r;
}

static int clz128(u128 v) { return v.hi ? clz64(v.hi) : 64 + clz64(v.lo); }

static int cmp128(u128 a, u128 b)
{
    if (a.hi != b.hi) return a.hi < b.hi ? -1 : 1;
    if (a.lo != b.lo) return a.lo < b.lo ? -1 : 1;
    return 0;
}

static u128 sub128(u128 a, u128 b)
{
    u128 r;
    r.lo = a.lo - b.lo;
    r.hi = a.hi - b.hi - (a.lo < b.lo);
    return r;
}

/* ---- constructors ----------------------------------------------------- */

static x87_t make(int kind, int sign)
{
    x87_t r;
    r.sig = 0;
    r.exp = 0;
    r.sign = (uint8_t)sign;
    r.kind = (uint8_t)kind;
    return r;
}

static x87_t default_nan(void) { return make(X87_NAN, 1); }

x87_t x87_zero(void) { return make(X87_ZERO, 0); }

x87_t x87_one(void)
{
    x87_t r = make(X87_NORMAL, 0);
    r.sig = 0x8000000000000000u;
    return r;
}

/*
 * Round an exact value to p significand bits, nearest even.
 * value = (m.hi:m.lo) * 2^(e - 127), m normalized (bit 127 set), and the
 * true value is a little larger when `sticky` is set.
 */
static x87_t x87_round(int sign, int32_t e, u128 m, int sticky, int p)
{
    int shift = 64 - p;
    uint64_t kept = shift ? m.hi >> shift : m.hi;
    int up;
    x87_t r;

    if (shift) {
        uint64_t rbits = m.hi & ((1ull << shift) - 1), half = 1ull << (shift - 1);
        int rest = m.lo != 0 || sticky;
        up = rbits > half || (rbits == half && (rest || (kept & 1)));
    } else {
        up = m.lo > 0x8000000000000000u || (m.lo == 0x8000000000000000u && (sticky || (kept & 1)));
    }
    if (up) {
        kept++;
        if (p == 64 ? kept == 0 : kept == (1ull << p)) {
            kept = 1ull << (p - 1);
            e++;
        }
    }
    if (e > EXP_MAX) return make(X87_INF, sign);
    if (e < EXP_MIN) return make(X87_ZERO, sign); /* extended denormals: not modelled */
    r = make(X87_NORMAL, sign);
    r.sig = p == 64 ? kept : kept << shift;
    r.exp = e;
    return r;
}

/* ---- loads -------------------------------------------------------------- */

x87_t x87_from_f64(double v)
{
    uint64_t bits;
    int32_t ex;
    uint64_t man;
    x87_t r;
    memcpy(&bits, &v, 8);
    ex = (int32_t)((bits >> 52) & 0x7FF);
    man = bits & 0x000FFFFFFFFFFFFFu;
    r = make(X87_NORMAL, (int)(bits >> 63));
    if (ex == 0x7FF) return man ? default_nan() : make(X87_INF, r.sign);
    if (ex == 0) {
        int z;
        if (!man) return make(X87_ZERO, r.sign);
        z = clz64(man);
        r.sig = man << z;
        r.exp = -1022 - (z - 11);
        return r;
    }
    r.sig = (man | 0x0010000000000000u) << 11;
    r.exp = ex - 1023;
    return r;
}

x87_t x87_from_f32(float v)
{
    uint32_t bits;
    int32_t ex;
    uint32_t man;
    x87_t r;
    memcpy(&bits, &v, 4);
    ex = (int32_t)((bits >> 23) & 0xFF);
    man = bits & 0x007FFFFFu;
    r = make(X87_NORMAL, (int)(bits >> 31));
    if (ex == 0xFF) return man ? default_nan() : make(X87_INF, r.sign);
    if (ex == 0) {
        int z;
        if (!man) return make(X87_ZERO, r.sign);
        z = clz64(man);
        r.sig = (uint64_t)man << z;
        r.exp = -126 - (z - 40);
        return r;
    }
    r.sig = (uint64_t)(man | 0x00800000u) << 40;
    r.exp = ex - 127;
    return r;
}

x87_t x87_from_i32(int32_t v)
{
    uint64_t mag;
    int z;
    x87_t r;
    if (!v) return x87_zero();
    r = make(X87_NORMAL, v < 0);
    mag = v < 0 ? (uint64_t)(-(int64_t)v) : (uint64_t)v;
    z = clz64(mag);
    r.sig = mag << z;
    r.exp = 63 - z;
    return r;
}

/* ---- stores ------------------------------------------------------------- */

/*
 * Round a NORMAL value to an IEEE binary format with p significand bits
 * (counting the implicit bit) and normal exponents emin..emax, nearest even,
 * with gradual underflow. Returns the bit pattern without the sign
 * (exponent field << (p - 1) | fraction), or sets *overflow.
 */
static uint64_t to_ieee(x87_t v, int p, int emin, int emax, int sticky, int *overflow)
{
    int32_t e = v.exp;
    int keep = p; /* significand bits representable at this exponent */
    int shift, up;
    uint64_t kept, rbits, half;

    *overflow = 0;
    if (e < emin) keep = p - (emin - e); /* denormal range */
    if (keep <= 0) {
        /* below the smallest denormal 2^(emin-p+1). keep == 0 means
         * v is in [half of it, all of it): round up unless exactly half. */
        return (keep == 0 && (v.sig > 0x8000000000000000u || sticky)) ? 1 : 0;
    }
    shift = 64 - keep; /* >= 11, since p <= 53 */
    kept = v.sig >> shift;
    rbits = v.sig & ((1ull << shift) - 1);
    half = 1ull << (shift - 1);
    up = rbits > half || (rbits == half && (sticky || (kept & 1)));
    kept += (uint64_t)up;
    if (e < emin) {
        /* denormal: the fraction field is `kept`; if rounding reached
         * 2^(p-1), that is exactly the smallest normal's bit pattern */
        return kept;
    }
    if (kept == (1ull << p)) {
        kept >>= 1;
        e++;
    }
    if (e > emax) {
        *overflow = 1;
        return 0;
    }
    return ((uint64_t)(e - emin + 1) << (p - 1)) | (kept & ((1ull << (p - 1)) - 1));
}

double x87_to_f64(x87_t v)
{
    uint64_t bits;
    int overflow;
    double d;
    switch (v.kind) {
    case X87_ZERO: bits = 0; break;
    case X87_INF: bits = 0x7FF0000000000000u; break;
    case X87_NAN: bits = 0x7FF8000000000000u; break;
    default:
        bits = to_ieee(v, 53, -1022, 1023, 0, &overflow);
        if (overflow) bits = 0x7FF0000000000000u;
        break;
    }
    bits |= (uint64_t)v.sign << 63;
    memcpy(&d, &bits, 8);
    return d;
}

float x87_to_f32(x87_t v)
{
    uint64_t bits;
    uint32_t b32;
    int overflow;
    float f;
    switch (v.kind) {
    case X87_ZERO: bits = 0; break;
    case X87_INF: bits = 0x7F800000u; break;
    case X87_NAN: bits = 0x7FC00000u; break;
    default:
        bits = to_ieee(v, 24, -126, 127, 0, &overflow);
        if (overflow) bits = 0x7F800000u;
        break;
    }
    b32 = (uint32_t)bits | ((uint32_t)v.sign << 31);
    memcpy(&f, &b32, 4);
    return f;
}

/* Round to an integer, nearest even. Returns 0 and sets *bad if |result|
 * needs more than 63 bits (callers map that to the indefinite value). */
static int64_t round_int(x87_t v, int *bad)
{
    uint64_t mag, rbits, half;
    int shift, up;
    *bad = 0;
    if (v.kind == X87_ZERO) return 0;
    if (v.kind != X87_NORMAL) { *bad = 1; return 0; }
    if (v.exp >= 63) { *bad = 1; return 0; }
    if (v.exp < -1) return 0;  /* |v| < 0.5 */
    shift = 63 - v.exp;        /* 1..64 */
    if (shift == 64) {
        /* 0.5 <= |v| < 1 */
        mag = (v.sig > 0x8000000000000000u) ? 1 : 0;  /* exactly 0.5 -> 0 (even) */
    } else {
        mag = v.sig >> shift;
        rbits = v.sig & ((1ull << shift) - 1);
        half = 1ull << (shift - 1);
        up = rbits > half || (rbits == half && (mag & 1));
        mag += (uint64_t)up;
    }
    return v.sign ? -(int64_t)mag : (int64_t)mag;
}

int16_t x87_to_i16(x87_t v)
{
    int bad;
    int64_t r = round_int(v, &bad);
    if (bad || r < -32768 || r > 32767) return (int16_t)0x8000;
    return (int16_t)r;
}

int32_t x87_to_i32(x87_t v)
{
    int bad;
    int64_t r = round_int(v, &bad);
    if (bad || r < -2147483647 - 1 || r > 2147483647) return (int32_t)0x80000000u;
    return (int32_t)r;
}

/* ---- arithmetic --------------------------------------------------------- */

static int pc_bits(void) { return (int)x87_get_pc(); }

/* Round an already-representable value to the current precision (what the
 * FPU does to a result such as x + 0). */
static x87_t round_value(x87_t a, int p)
{
    u128 m;
    if (a.kind != X87_NORMAL) return a;
    m.hi = a.sig;
    m.lo = 0;
    return x87_round(a.sign, a.exp, m, 0, p);
}

/* a + b rounded to p bits */
static x87_t add_signed(x87_t a, x87_t b, int p)
{
    int sticky = 0;
    u128 A, B, S;
    int32_t e;
    int sign, z;

    if (a.kind == X87_NAN || b.kind == X87_NAN) return default_nan();
    if (a.kind == X87_INF || b.kind == X87_INF) {
        if (a.kind == X87_INF && b.kind == X87_INF && a.sign != b.sign) return default_nan();
        return a.kind == X87_INF ? a : b;
    }
    if (a.kind == X87_ZERO && b.kind == X87_ZERO) return make(X87_ZERO, a.sign & b.sign);
    if (a.kind == X87_ZERO) return round_value(b, p);
    if (b.kind == X87_ZERO) return round_value(a, p);

    /* make |a| >= |b| */
    if (a.exp < b.exp || (a.exp == b.exp && a.sig < b.sig)) {
        x87_t t = a;
        a = b;
        b = t;
    }
    A.hi = a.sig;
    A.lo = 0;
    B.hi = b.sig;
    B.lo = 0;
    B = shr128(B, a.exp - b.exp, &sticky);
    e = a.exp;
    sign = a.sign;

    if (a.sign == b.sign) {
        S.lo = A.lo + B.lo;
        S.hi = A.hi + B.hi + (S.lo < A.lo);
        if (S.hi < A.hi || (S.hi == A.hi && S.lo < A.lo)) {
            /* carry out of bit 127 */
            sticky |= (int)(S.lo & 1);
            S.lo = (S.lo >> 1) | (S.hi << 63);
            S.hi = (S.hi >> 1) | 0x8000000000000000u;
            e++;
        }
    } else {
        S = sub128(A, B);
        if (sticky) {
            /* true B was slightly larger: step one unit down, keep sticky */
            u128 one;
            one.hi = 0;
            one.lo = 1;
            S = sub128(S, one);
        }
        if (!S.hi && !S.lo && !sticky) return make(X87_ZERO, 0);
        z = clz128(S);
        S = shl128(S, z);
        e -= z;
    }
    return x87_round(sign, e, S, sticky, p);
}

x87_t x87_add(x87_t a, x87_t b) { return add_signed(a, b, pc_bits()); }

x87_t x87_sub(x87_t a, x87_t b)
{
    if (b.kind != X87_NAN) b.sign ^= 1;
    return add_signed(a, b, pc_bits());
}

x87_t x87_mul(x87_t a, x87_t b)
{
    int sign = a.sign ^ b.sign;
    u128 P;
    int32_t e;
    if (a.kind == X87_NAN || b.kind == X87_NAN) return default_nan();
    if (a.kind == X87_INF || b.kind == X87_INF) {
        if (a.kind == X87_ZERO || b.kind == X87_ZERO) return default_nan();
        return make(X87_INF, sign);
    }
    if (a.kind == X87_ZERO || b.kind == X87_ZERO) return make(X87_ZERO, sign);
    P = mul64(a.sig, b.sig);
    if (P.hi & 0x8000000000000000u) {
        e = a.exp + b.exp + 1;
    } else {
        P = shl128(P, 1);
        e = a.exp + b.exp;
    }
    return x87_round(sign, e, P, 0, pc_bits());
}

x87_t x87_div(x87_t a, x87_t b)
{
    int sign = a.sign ^ b.sign;
    uint64_t r, d;
    int carry, i, sticky;
    u128 Q;
    int32_t e;
    if (a.kind == X87_NAN || b.kind == X87_NAN) return default_nan();
    if (a.kind == X87_INF) return b.kind == X87_INF ? default_nan() : make(X87_INF, sign);
    if (b.kind == X87_INF) return make(X87_ZERO, sign);
    if (b.kind == X87_ZERO) return a.kind == X87_ZERO ? default_nan() : make(X87_INF, sign);
    if (a.kind == X87_ZERO) return make(X87_ZERO, sign);

    /* 66 quotient bits by restoring division, the first one being 1 */
    r = a.sig;
    d = b.sig;
    e = a.exp - b.exp;
    carry = 0;
    if (r < d) {
        carry = (int)(r >> 63);
        r <<= 1;
        e--;
    }
    Q.hi = Q.lo = 0;
    for (i = 0; i < 66; ++i) {
        int bit = carry || r >= d;
        if (bit) r -= d;
        Q = shl128(Q, 1);
        Q.lo |= (uint64_t)bit;
        carry = (int)(r >> 63);
        r <<= 1;
    }
    sticky = r != 0 || carry;
    Q = shl128(Q, 62); /* 66 bits -> bit 127 */
    return x87_round(sign, e, Q, sticky, pc_bits());
}

x87_t x87_sqrt(x87_t a)
{
    /* digit-by-digit binary square root over 67 result bits */
    u128 M, rem, root, trial;
    int32_t E, half_e;
    int i, len, sticky;
    if (a.kind == X87_NAN) return default_nan();
    if (a.kind == X87_ZERO) return a;          /* sqrt(-0) = -0 */
    if (a.sign) return default_nan();
    if (a.kind == X87_INF) return a;

    E = a.exp - 63;  /* a = sig * 2^E */
    M.hi = 0;
    M.lo = a.sig;
    if (E & 1) {     /* make the exponent even */
        M = shl128(M, 1);
        E -= 1;
    }
    /* M has at most 65 bits: treat it as 66 bits = 33 pairs, then 34 zero pairs */
    rem.hi = rem.lo = 0;
    root.hi = root.lo = 0;
    for (i = 0; i < 67; ++i) {
        uint64_t pair = 0;
        if (i < 33) {
            int bitpos = 64 - 2 * i;  /* top pair is bits 65..64 of the 66-bit M */
            u128 t = M;
            int dummy = 0;
            t = shr128(t, bitpos, &dummy);
            pair = t.lo & 3;
        }
        rem = shl128(rem, 2);
        rem.lo |= pair;
        trial = shl128(root, 2);
        trial.lo |= 1;
        root = shl128(root, 1);
        if (cmp128(rem, trial) >= 0) {
            rem = sub128(rem, trial);
            root.lo |= 1;
        }
    }
    sticky = rem.hi != 0 || rem.lo != 0;
    /* sqrt(a) = root * 2^(E/2 - 34) */
    len = 128 - clz128(root);
    half_e = E / 2;
    root = shl128(root, 128 - len);
    return x87_round(0, half_e - 34 + len - 1, root, sticky, pc_bits());
}

x87_t x87_chs(x87_t a)
{
    if (a.kind != X87_NAN) a.sign ^= 1;
    return a;
}

x87_t x87_abs(x87_t a)
{
    a.sign = 0;
    return a;
}

int x87_cmp(x87_t a, x87_t b)
{
    int s;
    if (a.kind == X87_NAN || b.kind == X87_NAN) return 2;
    if (a.kind == X87_ZERO && b.kind == X87_ZERO) return 0;
    if (a.kind == X87_ZERO) return b.sign ? 1 : -1;
    if (b.kind == X87_ZERO) return a.sign ? -1 : 1;
    if (a.sign != b.sign) return a.sign ? -1 : 1;
    s = a.sign ? -1 : 1;
    if (a.kind == X87_INF || b.kind == X87_INF) {
        if (a.kind == b.kind) return 0;
        return a.kind == X87_INF ? s : -s;
    }
    if (a.exp != b.exp) return a.exp > b.exp ? s : -s;
    if (a.sig != b.sig) return a.sig > b.sig ? s : -s;
    return 0;
}

/* ---- raw 80-bit form ---------------------------------------------------- */

void x87_to_bits(x87_t v, uint8_t out[10])
{
    uint64_t sig = 0;
    unsigned ex = 0;
    int i;
    switch (v.kind) {
    case X87_ZERO: break;
    case X87_INF: ex = 0x7FFF; sig = 0x8000000000000000u; break;
    case X87_NAN: ex = 0x7FFF; sig = 0xC000000000000000u; break;
    default: ex = (unsigned)(v.exp + 16383); sig = v.sig; break;
    }
    ex |= (unsigned)v.sign << 15;
    for (i = 0; i < 8; ++i) out[i] = (uint8_t)(sig >> (8 * i));
    out[8] = (uint8_t)ex;
    out[9] = (uint8_t)(ex >> 8);
}

x87_t x87_from_bits(const uint8_t in[10])
{
    uint64_t sig = 0;
    unsigned ex;
    int i;
    x87_t r;
    for (i = 0; i < 8; ++i) sig |= (uint64_t)in[i] << (8 * i);
    ex = (unsigned)in[8] | ((unsigned)in[9] << 8);
    r = make(X87_NORMAL, (int)(ex >> 15));
    ex &= 0x7FFF;
    if (ex == 0x7FFF) {
        if ((sig << 1) == 0) return make(X87_INF, r.sign);
        return default_nan();
    }
    if (ex == 0) {
        int z;
        if (!sig) return make(X87_ZERO, r.sign);
        z = clz64(sig); /* extended denormal / pseudo-denormal */
        r.sig = sig << z;
        r.exp = EXP_MIN - z;
        return r;
    }
    if (!(sig & 0x8000000000000000u)) return default_nan(); /* unnormal: invalid on modern FPUs */
    r.sig = sig;
    r.exp = (int32_t)ex - 16383;
    return r;
}

/* ---- IEEE double arithmetic -------------------------------------------- */

/* A sum rounded to 53 bits within the extended exponent range is the IEEE
 * double sum: a result in the double range needs no second rounding, and a
 * sum that falls in the denormal range is exact. */
double x87_ieee_add(double a, double b) { return x87_to_f64(add_signed(x87_from_f64(a), x87_from_f64(b), 53)); }

double x87_ieee_sub(double a, double b)
{
    x87_t y = x87_from_f64(b);
    if (y.kind != X87_NAN) y.sign ^= 1;
    return x87_to_f64(add_signed(x87_from_f64(a), y, 53));
}

/* A product is rounded once, from the exact 106-bit product, to the double
 * format, denormals included. */
double x87_ieee_mul(double a, double b)
{
    const x87_t x = x87_from_f64(a), y = x87_from_f64(b);
    x87_t r;
    u128 P;
    uint64_t bits;
    int overflow;
    double d;

    if (x.kind != X87_NORMAL || y.kind != X87_NORMAL) return x87_to_f64(x87_mul(x, y)); /* exact */
    P = mul64(x.sig, y.sig);
    r = make(X87_NORMAL, x.sign ^ y.sign);
    if (P.hi & 0x8000000000000000u) {
        r.exp = x.exp + y.exp + 1;
    } else {
        P = shl128(P, 1);
        r.exp = x.exp + y.exp;
    }
    r.sig = P.hi;
    bits = to_ieee(r, 53, -1022, 1023, P.lo != 0, &overflow);
    if (overflow) bits = 0x7FF0000000000000u;
    bits |= (uint64_t)r.sign << 63;
    memcpy(&d, &bits, 8);
    return d;
}
