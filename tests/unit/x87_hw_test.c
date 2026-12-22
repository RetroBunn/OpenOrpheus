/*
 * x87_hw_test: compare src/fp/x87.c with the real x87 FPU, bit for bit.
 *
 * For each precision control (24, 53, 64 bits) it runs millions of random
 * add / sub / mul / div / sqrt operations on both, plus the conversions
 * (fld m64/m32/fild, fstp m64/m32, fistp m16/m32), and reports any
 * difference. Operands cover close and distant exponents (cancellation,
 * alignment), values that are exact doubles, small integers and halves.
 * Extended-precision underflow is outside the model and not generated.
 * Then x87_ieee_add/sub/mul against SSE2's addsd/subsd/mulsd, including
 * results in the double denormal range and overflow.
 *
 * Windows x86 with MSVC only (inline assembly).
 *
 *   x87_hw_test [iterations per operation and precision, default 2000000]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/fp/x87.h"

#if !defined(_MSC_VER) || !defined(_M_IX86)
#error "x87_hw_test needs MSVC targeting 32-bit x86"
#endif

typedef unsigned char u8;

static uint64_t rng_state = 0x9E3779B97F4A7C15u;
static uint64_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

/* ---- hardware side ------------------------------------------------------ */

enum { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_SQRT, OP_COUNT };
static const char *op_names[OP_COUNT] = {"add", "sub", "mul", "div", "sqrt"};

static void hw_op(int op, unsigned short cw, const u8 *a, const u8 *b, u8 *r)
{
    __asm {
        fninit
        fldcw cw
        mov eax, b
        fld tbyte ptr [eax]
        mov eax, a
        fld tbyte ptr [eax]
        mov ecx, op
        cmp ecx, OP_ADD
        jne not_add
        fadd st, st(1)
        jmp done
    not_add:
        cmp ecx, OP_SUB
        jne not_sub
        fsub st, st(1)
        jmp done
    not_sub:
        cmp ecx, OP_MUL
        jne not_mul
        fmul st, st(1)
        jmp done
    not_mul:
        cmp ecx, OP_DIV
        jne not_div
        fdiv st, st(1)
        jmp done
    not_div:
        fsqrt
    done:
        mov eax, r
        fstp tbyte ptr [eax]
        fninit
    }
}

static void hw_store(unsigned short cw, const u8 *a, double *d, float *f, short *i16, int *i32)
{
    __asm {
        fninit
        fldcw cw
        mov eax, a
        fld tbyte ptr [eax]
        mov eax, d
        fst qword ptr [eax]
        mov eax, f
        fst dword ptr [eax]
        mov eax, i16
        fist word ptr [eax]
        mov eax, i32
        fistp dword ptr [eax]
        fninit
    }
}

static void hw_load(const double *d, const float *f, const int *i, u8 *rd, u8 *rf, u8 *ri)
{
    __asm {
        fninit
        mov eax, d
        fld qword ptr [eax]
        mov eax, rd
        fstp tbyte ptr [eax]
        mov eax, f
        fld dword ptr [eax]
        mov eax, rf
        fstp tbyte ptr [eax]
        mov eax, i
        fild dword ptr [eax]
        mov eax, ri
        fstp tbyte ptr [eax]
        fninit
    }
}

/* ---- operand generation ------------------------------------------------- */

static void make_bits(int sign, int exp, uint64_t sig, u8 out[10])
{
    unsigned e = (unsigned)(exp + 16383) | ((unsigned)sign << 15);
    int i;
    for (i = 0; i < 8; ++i) out[i] = (u8)(sig >> (8 * i));
    out[8] = (u8)e;
    out[9] = (u8)(e >> 8);
}

static uint64_t rand_sig(void)
{
    uint64_t s = rnd() | 0x8000000000000000u;
    switch (rnd() % 8) {
    case 0: return s & ~0x7FFull;            /* exactly a double */
    case 1: return s & ~0xFFFFFFFFFFull;     /* exactly a float */
    case 2: return 0x8000000000000000u;      /* power of two */
    case 3: return s | 0x7FF;                /* low bits all ones */
    case 4: return 0xFFFFFFFFFFFFFFFFu - (rnd() & 0xFF); /* near the top */
    default: return s;
    }
}

static int rand_exp(int range) { return (int)(rnd() % (2 * (unsigned)range + 1)) - range; }

static void rand_operand(int sign_ok, int exp, u8 out[10])
{
    make_bits(sign_ok ? (int)(rnd() & 1) : 0, exp, rand_sig(), out);
}

/* ---- comparison --------------------------------------------------------- */

static void print_bits(const char *label, const u8 *b)
{
    int i;
    printf("%s ", label);
    for (i = 9; i >= 0; --i) printf("%02X", b[i]);
    printf("\n");
}

static long failures;

static void check_op(int op, int pc, const u8 *a, const u8 *b)
{
    static const unsigned short cws[3] = {0x007F, 0x027F, 0x037F};
    int pci = pc == 24 ? 0 : pc == 53 ? 1 : 2;
    u8 hw[10], sw[10];
    x87_t xa = x87_from_bits(a), xb = x87_from_bits(b), xr;

    hw_op(op, cws[pci], a, b, hw);
    x87_set_pc((x87_pc)pc);
    switch (op) {
    case OP_ADD: xr = x87_add(xa, xb); break;
    case OP_SUB: xr = x87_sub(xa, xb); break;
    case OP_MUL: xr = x87_mul(xa, xb); break;
    case OP_DIV: xr = x87_div(xa, xb); break;
    default: xr = x87_sqrt(xa); break;
    }
    x87_to_bits(xr, sw);
    if (memcmp(hw, sw, 10) != 0) {
        if (failures < 20) {
            printf("MISMATCH %s pc%d\n", op_names[op], pc);
            print_bits("  a  ", a);
            if (op != OP_SQRT) print_bits("  b  ", b);
            print_bits("  hw ", hw);
            print_bits("  sw ", sw);
        }
        failures++;
    }
}

static void check_store(int pc, const u8 *a)
{
    static const unsigned short cws[3] = {0x007F, 0x027F, 0x037F};
    int pci = pc == 24 ? 0 : pc == 53 ? 1 : 2;
    double hd, sd;
    float hf, sf;
    short hi16, si16;
    int hi32, si32;
    x87_t x = x87_from_bits(a);
    hw_store(cws[pci], a, &hd, &hf, &hi16, &hi32);
    sd = x87_to_f64(x);
    sf = x87_to_f32(x);
    si16 = x87_to_i16(x);
    si32 = x87_to_i32(x);
    if (memcmp(&hd, &sd, 8) || memcmp(&hf, &sf, 4) || hi16 != si16 || hi32 != si32) {
        if (failures < 20) {
            uint64_t hdb, sdb;
            uint32_t hfb, sfb;
            memcpy(&hdb, &hd, 8);
            memcpy(&sdb, &sd, 8);
            memcpy(&hfb, &hf, 4);
            memcpy(&sfb, &sf, 4);
            printf("MISMATCH store pc%d\n", pc);
            print_bits("  a  ", a);
            printf("  f64 hw %016llX sw %016llX\n", (unsigned long long)hdb, (unsigned long long)sdb);
            printf("  f32 hw %08X sw %08X\n", hfb, sfb);
            printf("  i16 hw %d sw %d   i32 hw %d sw %d\n", hi16, si16, hi32, si32);
        }
        failures++;
    }
}

static void check_load(uint64_t dbits, uint32_t fbits, int iv)
{
    double d;
    float f;
    u8 hd[10], hf[10], hi[10], sd[10], sf[10], si[10];
    memcpy(&d, &dbits, 8);
    memcpy(&f, &fbits, 4);
    if (((dbits >> 52) & 0x7FF) == 0x7FF || ((fbits >> 23) & 0xFF) == 0xFF) return; /* skip inf/nan */
    hw_load(&d, &f, &iv, hd, hf, hi);
    x87_to_bits(x87_from_f64(d), sd);
    x87_to_bits(x87_from_f32(f), sf);
    x87_to_bits(x87_from_i32(iv), si);
    if (memcmp(hd, sd, 10) || memcmp(hf, sf, 10) || memcmp(hi, si, 10)) {
        if (failures < 20) {
            printf("MISMATCH load d=%016llX f=%08X i=%d\n", (unsigned long long)dbits, fbits, iv);
            print_bits("  hw d", hd);
            print_bits("  sw d", sd);
            print_bits("  hw f", hf);
            print_bits("  sw f", sf);
            print_bits("  hw i", hi);
            print_bits("  sw i", si);
        }
        failures++;
    }
}

/* SSE2 double arithmetic: op 0 add, 1 sub, 2 mul */
static void sse_op(int op, const double *a, const double *b, double *r)
{
    __asm {
        mov eax, a
        mov ecx, b
        mov edx, r
        movsd xmm0, qword ptr [eax]
        cmp op, 0
        jne not_add
        addsd xmm0, qword ptr [ecx]
        jmp done
    not_add:
        cmp op, 1
        jne not_sub
        subsd xmm0, qword ptr [ecx]
        jmp done
    not_sub:
        mulsd xmm0, qword ptr [ecx]
    done:
        movsd qword ptr [edx], xmm0
    }
}

/* a finite double with the biased exponent field e (0: denormal or zero) */
static double make_double(int sign, int e, uint64_t frac)
{
    uint64_t bits = ((uint64_t)(sign & 1) << 63) | ((uint64_t)e << 52) | (frac & 0x000FFFFFFFFFFFFFu);
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

static void check_ieee(long n)
{
    static const char *names[3] = {"add", "sub", "mul"};
    int op;
    long i;
    for (op = 0; op < 3; ++op) {
        long before = failures;
        for (i = 0; i < n; ++i) {
            int ea, eb;
            double a, b, hw, sw;
            switch (i % 5) {
            case 0: /* products in and around the denormal range */
                ea = 1 + (int)(rnd() % 1022);
                eb = 1023 - ea - (int)(rnd() % 60) + 1;
                if (eb < 0) eb = 0;
                break;
            case 1: /* denormal operands */
                ea = (int)(rnd() % 3);
                eb = (int)(rnd() % 1100);
                break;
            case 2: /* close exponents: cancellation */
                ea = 1 + (int)(rnd() % 2046);
                eb = ea + (int)(rnd() % 3) - 1;
                if (eb < 0) eb = 0;
                if (eb > 2046) eb = 2046;
                break;
            case 3: /* overflow edge */
                ea = 1000 + (int)(rnd() % 1047);
                eb = 1000 + (int)(rnd() % 1047);
                break;
            default:
                ea = (int)(rnd() % 2047);
                eb = (int)(rnd() % 2047);
                break;
            }
            a = make_double((int)rnd(), ea, rnd());
            b = make_double((int)rnd(), eb, rnd());
            if (i % 50 == 0) b = op == 1 ? a : -a; /* exact cancellation */
            sse_op(op, &a, &b, &hw);
            sw = op == 0 ? x87_ieee_add(a, b) : op == 1 ? x87_ieee_sub(a, b) : x87_ieee_mul(a, b);
            if (memcmp(&hw, &sw, 8)) {
                if (failures - before < 5)
                    printf("MISMATCH ieee %s: %.17g %.17g -> hw %.17g sw %.17g\n", names[op], a, b, hw, sw);
                failures++;
            }
        }
        printf("ieee %s: %ld mismatches in %ld\n", names[op], failures - before, n);
    }
}

int main(int argc, char **argv)
{
    long n = argc > 1 ? atol(argv[1]) : 2000000;
    static const int pcs[3] = {24, 53, 64};
    int p, op;
    long i;
    u8 a[10], b[10];

    for (p = 0; p < 3; ++p) {
        for (op = 0; op < OP_COUNT; ++op) {
            long before = failures;
            for (i = 0; i < n; ++i) {
                int ea, eb;
                switch (i % 4) {
                case 0: ea = rand_exp(40); eb = ea + rand_exp(3); break;   /* close: cancellation */
                case 1: ea = rand_exp(40); eb = ea + rand_exp(80); break;  /* alignment */
                case 2: ea = rand_exp(4000); eb = rand_exp(4000); break;   /* wide */
                default: ea = rand_exp(20); eb = rand_exp(20); break;
                }
                rand_operand(op != OP_SQRT, ea, a);
                rand_operand(1, eb, b);
                if (op == OP_SUB && i % 16 == 0) memcpy(b, a, 10);  /* exact cancellation */
                check_op(op, pcs[p], a, b);
            }
            printf("pc%-2d %-4s: %ld mismatches in %ld\n", pcs[p], op_names[op], failures - before, n);
        }
        {
            long before = failures;
            for (i = 0; i < n; ++i) {
                int e;
                switch (i % 6) {
                case 0: e = rand_exp(1100); break;                   /* double range incl. edges */
                case 1: e = -1022 - (int)(rnd() % 70); break;       /* double denormals */
                case 2: e = -126 - (int)(rnd() % 30); break;        /* float denormals */
                case 3: e = 1020 + (int)(rnd() % 8); break;         /* double overflow edge */
                case 4: e = (int)(rnd() % 36) - 3; break;           /* integer range */
                default: e = 120 + (int)(rnd() % 10); break;        /* float overflow edge */
                }
                if (i % 12 == 4) {
                    /* exact halves: (2k+1)/2 */
                    x87_t h = x87_from_i32((int32_t)((rnd() % 200001) - 100000) * 2 + 1);
                    h.exp -= 1;
                    x87_to_bits(h, a);
                } else {
                    rand_operand(1, e, a);
                }
                check_store(pcs[p], a);
            }
            printf("pc%-2d store: %ld mismatches in %ld\n", pcs[p], failures - before, n);
        }
    }
    {
        long before = failures;
        for (i = 0; i < n; ++i) check_load(rnd(), (uint32_t)rnd(), (int)rnd());
        printf("load      : %ld mismatches in %ld\n", failures - before, n);
    }
    check_ieee(n);
    printf(failures ? "FAILED: %ld mismatches\n" : "OK: software x87 matches the hardware\n", failures);
    return failures ? 1 : 0;
}
