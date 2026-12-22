/*
 * crt_compare: compare the exp/cos ports (src/fp/crtmath.c) with the
 * original's own routines, bit for bit.
 *
 * Loads A3s.dll (the engine is not started; only the C runtime inside it
 * initialises) and calls its exp() and cos() directly.
 *
 *   crt_compare path\to\A3s.dll [iterations per range, default 1000000]
 *
 * Windows x86, MSVC.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fp/crtmath.h"
#include "fp/x87.h"

typedef double(__cdecl *mathfn)(double);

static uint64_t state = 0xD1B54A32D192ED03u;
static uint64_t rnd(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}
static double uniform(double lo, double hi) { return lo + (hi - lo) * ((double)(rnd() >> 11) / 9007199254740992.0); }
static double from_bits(uint64_t u)
{
    double d;
    memcpy(&d, &u, 8);
    return d;
}
static uint64_t bits_of(double d)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    return u;
}

static long total_bad;

/* The original's __ftol2_sse takes its argument in ST(0). */
static void *o_ftol2;
static int32_t orig_ftol2(const uint8_t bits[10])
{
    void *fn = o_ftol2;
    int32_t r;
    __asm {
        mov eax, bits
        fld tbyte ptr [eax]
        call fn
        mov r, eax
    }
    return r;
}

/* The original's __CIlog10 takes its argument in ST(0) and leaves the
 * result there: all 80 bits of it. */
static void *o_cilog10;
static void orig_cilog10(double x, uint8_t result[10])
{
    void *fn = o_cilog10;
    __asm {
        fld x
        call fn
        mov eax, result
        fstp tbyte ptr [eax]
    }
}

/* A normal 80-bit value of about 2^e, either sign. */
static void extended(uint8_t b[10], int e)
{
    uint64_t sig = rnd() | 0x8000000000000000u;
    unsigned ex = (unsigned)(e + 16383) | (unsigned)((rnd() & 1) << 15);
    int i;
    if (rnd() % 3 == 0) sig &= ~0x7FFull;                   /* a double */
    if (rnd() % 5 == 0) sig &= ~((1ull << 40) - 1);         /* few fraction bits: halves, integers */
    for (i = 0; i < 8; ++i) b[i] = (uint8_t)(sig >> (8 * i));
    b[8] = (uint8_t)ex;
    b[9] = (uint8_t)(ex >> 8);
}

/* in_domain: the port claims exactness for this argument */
static void check(const char *what, mathfn orig, double (*port)(double), double x, int in_domain, long *bad, long *out)
{
    double a = orig(x), b = port(x);
    int same = bits_of(a) == bits_of(b) || (a != a && b != b);
    if (!in_domain) {
        if (!same) (*out)++;
        return;
    }
    if (!same) {
        if (total_bad < 20)
            printf("MISMATCH %s(%.17g) [%016llX]: original %016llX port %016llX\n", what, x,
                   (unsigned long long)bits_of(x), (unsigned long long)bits_of(a), (unsigned long long)bits_of(b));
        (*bad)++;
        total_bad++;
    }
}

static int exp_exact(double x) { return x == x && x < 709.78 && x > -708.39; }
static int cos_exact(double x)
{
    uint16_t diff = (uint16_t)(((bits_of(x) >> 48) & 0x7FFF) - 0x3030u);
    return !(diff > 0x10C5u && (int16_t)diff > 0x10C5);
}

int main(int argc, char **argv)
{
    HMODULE dll;
    mathfn o_exp, o_cos;
    long n = argc > 2 ? atol(argv[2]) : 1000000, i;
    const IMAGE_NT_HEADERS *nt;
    int r;

    if (argc < 2) {
        fprintf(stderr, "usage: crt_compare path\\to\\A3s.dll [iterations]\n");
        return 2;
    }
    dll = LoadLibraryExA(argv[1], NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) {
        fprintf(stderr, "cannot load %s\n", argv[1]);
        return 2;
    }
    nt = (const IMAGE_NT_HEADERS *)((const uint8_t *)dll + ((const IMAGE_DOS_HEADER *)dll)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x5498B569u) {
        fprintf(stderr, "not A3s.dll 3.06\n");
        return 2;
    }
    o_exp = (mathfn)((uint8_t *)dll + 0x2BBF0); /* _exp */
    o_cos = (mathfn)((uint8_t *)dll + 0x2BC80); /* _cos */

    {
        static const struct { const char *name; double lo, hi; } ranges[] = {
            {"engine [-4, 0]", -4.0, 0.0},
            {"[-1, 1]", -1.0, 1.0},
            {"[-40, 40]", -40.0, 40.0},
            {"[-708, 709] main path", -708.0, 709.0},
            {"[600, 709.78] / [-708.39, -600] scaling path", 600.0, 709.78},
            {"underflow/overflow [-1100, 1100]", -1100.0, 1100.0},
        };
        for (r = 0; r < (int)(sizeof ranges / sizeof ranges[0]); ++r) {
            long bad = 0, out = 0;
            for (i = 0; i < n; ++i) {
                double x = uniform(ranges[r].lo, ranges[r].hi);
                if (r == 4 && (i & 1)) x = -uniform(600.0, 708.39);
                check("exp", o_exp, oo_crt_exp, x, exp_exact(x), &bad, &out);
            }
            printf("exp %-48s %ld mismatches in domain, %ld outside it\n", ranges[r].name, bad, out);
        }
        {
            long bad = 0, out = 0;
            for (i = 0; i < n; ++i) {
                double x;
                switch (i % 4) {
                case 0: x = from_bits(rnd()); break;                                       /* any double */
                case 1: x = ldexp(uniform(-1, 1), -(int)(rnd() % 80) - 40); break;         /* tiny, both paths */
                case 2: x = (double)(int32_t)(rnd() % 2000) - 1000.0; break;               /* integers */
                default: x = 709.782712893384 + uniform(-1e-9, 1e-9); break;               /* overflow edge */
                }
                check("exp", o_exp, oo_crt_exp, x, exp_exact(x), &bad, &out);
            }
            printf("exp %-48s %ld mismatches in domain, %ld outside it\n", "bit patterns, tiny, integers, edges", bad,
                   out);
        }
    }
    {
        static const struct { const char *name; double lo, hi; } ranges[] = {
            {"engine [0, 2pi]", 0.0, 6.2832},
            {"[-pi, pi]", -3.14159265358979, 3.14159265358979},
            {"[-100, 100]", -100.0, 100.0},
            {"[-90000, 90000]", -90000.0, 90000.0},
            {"large [-1e6, 1e6] (x87 fcos path)", -1e6, 1e6},
        };
        for (r = 0; r < (int)(sizeof ranges / sizeof ranges[0]); ++r) {
            long bad = 0, out = 0;
            for (i = 0; i < n; ++i) {
                double x = uniform(ranges[r].lo, ranges[r].hi);
                check("cos", o_cos, oo_crt_cos, x, cos_exact(x), &bad, &out);
            }
            printf("cos %-48s %ld mismatches in domain, %ld outside it\n", ranges[r].name, bad, out);
        }
        {
            long bad = 0, out = 0;
            for (i = 0; i < n; ++i) {
                double x;
                switch (i % 4) {
                case 0: x = from_bits(rnd()); break;
                case 1: x = ldexp(uniform(-1, 1), -(int)(rnd() % 60) - 225); break; /* around 2^-252 */
                case 2: x = (double)(int32_t)(rnd() % 200001) - 100000.0; break;
                default: x = (double)(int32_t)(rnd() % 4001 - 2000) * (3.14159265358979323846 / 64.0); break;
                }
                check("cos", o_cos, oo_crt_cos, x, cos_exact(x), &bad, &out);
            }
            printf("cos %-48s %ld mismatches in domain, %ld outside it\n", "bit patterns, tiny, integers, pi/64 grid",
                   bad, out);
        }
    }
    {
        long bad = 0;
        static const uint8_t specials[][10] = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},                /* +0 */
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80},             /* -0 */
            {0, 0, 0, 0, 0, 0, 0, 0x80, 0xFF, 0x7F},       /* +inf */
            {0, 0, 0, 0, 0, 0, 0, 0x80, 0xFF, 0xFF},       /* -inf */
            {0, 0, 0, 0, 0, 0, 0, 0xC0, 0xFF, 0x7F},       /* NaN */
            {0, 0, 0, 0, 0, 0, 0, 0x80, 0x1E, 0x40},       /* 2^31 */
            {0, 0, 0, 0, 0, 0, 0, 0x80, 0x1E, 0xC0},       /* -2^31 */
            {0, 0, 0, 0, 0, 0, 0x01, 0x80, 0x1E, 0xC0},    /* a little below -2^31 */
            {0, 0, 0, 0, 0, 0, 0xFE, 0xFF, 0x1D, 0x40},    /* a little below 2^31 */
        };
        const long nspecial = (long)(sizeof specials / sizeof specials[0]);
        o_ftol2 = (uint8_t *)dll + 0x2BB40; /* __ftol2_sse */
        for (i = 0; i < n + nspecial; ++i) {
            uint8_t b[10];
            int32_t a, p;
            if (i < nspecial)
                memcpy(b, specials[i], 10);
            else
                extended(b, (int)(rnd() % 50) - 8);
            a = orig_ftol2(b);
            p = oo_crt_ftol2(x87_from_bits(b));
            if (a != p) {
                if (total_bad < 20) printf("MISMATCH ftol2: original %ld port %ld\n", (long)a, (long)p);
                bad++;
                total_bad++;
            }
        }
        printf("ftol2 %-46s %ld mismatches\n", "2^-8 .. 2^41, both signs, specials", bad);
    }
    /* log10 of 16384 and of 200: what the levels of the positions take, two
     * constants in src/fp/crtmath.c (oo_crt_log10_const). The result must be a
     * double (its low 11 bits 0) for the constants to stand for it. */
    {
        static const double args[2] = {16384.0, 200.0};
        int k, bad = 0;
        o_cilog10 = (uint8_t *)dll + 0x2C1B0; /* __CIlog10 */
        for (k = 0; k < 2; ++k) {
            uint8_t b[10];
            uint64_t want;
            double port;
            orig_cilog10(args[k], b);
            port = oo_crt_log10_const(k);
            want = bits_of(x87_to_f64(x87_from_bits(b)));
            if (b[0] != 0 || (b[1] & 0x07) != 0 || want != bits_of(port)) {
                printf("MISMATCH log10(%g): original %02X%02X %02X%02X%02X%02X%02X%02X%02X%02X, src/fp/crtmath.c %016llX\n",
                       args[k], b[9], b[8], b[7], b[6], b[5], b[4], b[3], b[2], b[1], b[0],
                       (unsigned long long)bits_of(port));
                bad++;
                total_bad++;
            }
        }
        printf("log10 %-46s %d mismatches\n", "16384 and 200, as the levels take them", bad);
    }
    /* log(2.0): the pitch table's, a constant in src/synth/synth.c */
    {
        const mathfn o_log = (mathfn)((uint8_t *)dll + 0x2C2C0); /* _log */
        const uint64_t got = bits_of(o_log(2.0));
        if (got != 0x3FE62E42FEFA39EFull) {
            printf("MISMATCH log(2.0): original %016llX, src/synth/synth.c 3FE62E42FEFA39EF\n", (unsigned long long)got);
            total_bad++;
        }
        printf("log  %-47s %d mismatches\n", "2.0, as the pitch table takes it", got != 0x3FE62E42FEFA39EFull);
    }
    /* ceil: exact everywhere, so every value is in its domain */
    {
        const mathfn o_ceil = (mathfn)((uint8_t *)dll + 0x2C8C0); /* _ceil */
        static const double specials[] = {0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5, 4503599627370495.5,
                                          -4503599627370495.5, 4503599627370496.0, 9007199254740993.0,
                                          1e300, -1e300, 4.9e-324, -4.9e-324};
        long bad = 0, out = 0;
        for (i = 0; i < n; ++i) {
            double x;
            switch (i % 4) {
            case 0: x = from_bits(rnd()); break; /* any bit pattern, NaNs and infinities too */
            case 1: x = uniform(-1e6, 1e6); break;
            case 2: x = (double)(int64_t)(rnd() >> 12) * (rnd() & 1 ? 1.0 : -1.0); break; /* whole numbers */
            default: x = uniform(-4.0, 4.0) * (double)(1ull << (rnd() % 60)); break;
            }
            if (i < (long)(sizeof specials / sizeof specials[0])) x = specials[i];
            check("ceil", o_ceil, oo_crt_ceil, x, 1, &bad, &out);
        }
        printf("ceil %-47s %ld mismatches\n", "bit patterns, ranges, whole numbers, specials", bad);
    }
    /* pow: every path, compared bit for bit (NaN results by their bits too) */
    {
        typedef double(__cdecl * powfn)(double, double);
        const powfn o_pow = (powfn)((uint8_t *)dll + 0x2BEE0); /* _pow */
        static const uint64_t special_bits[] = {
            0x0000000000000000u, 0x8000000000000000u, 0x3FF0000000000000u, 0xBFF0000000000000u,
            0x7FF0000000000000u, 0xFFF0000000000000u, 0x7FF8000000000000u, 0xFFF8000000000000u,
            0x7FF0000000000001u, 0x0000000000000001u, 0x8000000000000001u, 0x000FFFFFFFFFFFFFu,
            0x0010000000000000u, 0x7FEFFFFFFFFFFFFFu, 0x4000000000000000u, 0xC000000000000000u,
            0x3FE0000000000000u, 0xBFE0000000000000u, 0x4008000000000000u, 0xC008000000000000u,
            0x4340000000000000u, 0xC340000000000000u, 0x4330000000000001u, 0x3FF0000000000001u,
            0x3FEFFFFFFFFFFFFFu, 0x408F400000000000u, 0xC08F400000000000u, 0x4024000000000000u,
        };
        const int nsb = (int)(sizeof special_bits / sizeof special_bits[0]);
        static const char *names[] = {
            "x in [1e-3, 1e3], y in [-10, 10]",
            "10^(k/2000), k = 600 .. -5700 (the engine's levels)",
            "x^2, x in [-2, 2] (the engine's squares)",
            "negative x, integer y",
            "any finite bit patterns",
            "near overflow and underflow",
            "special values, pairwise",
        };
        int t;
        for (t = 0; t < 7; ++t) {
            long bad = 0, count = 0;
            long m = t == 6 ? (long)nsb * nsb : t == 1 ? 6301 : n;
            for (i = 0; i < m; ++i) {
                double x, y, a, p;
                switch (t) {
                case 0: x = uniform(1e-3, 1e3); y = uniform(-10, 10); break;
                case 1: x = 10.0; y = (double)(600 - (int)(i % 6301)) / 2000.0; break;
                case 2: x = uniform(-2, 2); y = 2.0; break;
                case 3: x = -uniform(1e-3, 1e3); y = (double)((int)(rnd() % 41) - 20); break;
                case 4: x = from_bits(rnd()); y = from_bits(rnd()); break;
                case 5:
                    x = uniform(0.5, 4);
                    y = uniform(-1100, 1100) / (x > 1 ? x - 0.99 : 1);
                    if (rnd() % 2) x = -x, y = (double)(int64_t)y;
                    break;
                default: x = from_bits(special_bits[i / nsb]); y = from_bits(special_bits[i % nsb]); break;
                }
                if (t == 4 && ((bits_of(x) >> 52 & 0x7FF) == 0x7FF || (bits_of(y) >> 52 & 0x7FF) == 0x7FF)) continue;
                a = o_pow(x, y);
                p = oo_crt_pow(x, y);
                count++;
                if (bits_of(a) != bits_of(p)) {
                    if (total_bad < 20)
                        printf("MISMATCH pow(%.17g, %.17g): original %.17g (%016llx) port %.17g (%016llx)\n", x, y, a,
                               (unsigned long long)bits_of(a), p, (unsigned long long)bits_of(p));
                    bad++;
                    total_bad++;
                }
            }
            printf("pow %-48s %ld mismatches in %ld\n", names[t], bad, count);
        }
    }
    printf(total_bad ? "FAILED: %ld mismatches in the exact domain\n" : "OK: ports match the original\n", total_bad);
    return total_bad ? 1 : 0;
}
