/*
 * crt.c - qsort and wcstoul as the runtime built into A3s.dll has them.
 * See crt.h. Decompiled from A3s.dll 3.06 (Visual C++ 2005's library code).
 */
#include "common/crt.h"

#include <stddef.h>

#include "common/coverage.h"
#include "platform.h"

/* A3s.dll 0x2342D4B0: swap two elements, byte by byte. */
static void swap(uint8_t *a, uint8_t *b, uint32_t width)
{
    if (a == b) return;
    while (width--) {
        const uint8_t t = *a;
        *a++ = *b;
        *b++ = t;
    }
}

/* A3s.dll 0x2342D4E0: a selection sort from lo to hi (both included):
 * the largest to the end, then the rest. */
static void shortsort(uint8_t *lo, uint8_t *hi, uint32_t width, int (*compare)(const void *, const void *))
{
    while (hi > lo) {
        uint8_t *max = lo, *p;
        for (p = lo + width; p <= hi; p += width)
            if (compare(p, max) > 0) max = p;
        swap(max, hi, width);
        hi -= width;
    }
}

/* A3s.dll 0x2342D570 */
void oo_crt_qsort(void *base, uint32_t count, uint32_t width, int (*compare)(const void *, const void *))
{
    uint8_t *lostk[30], *histk[30];
    uint8_t *lo, *hi, *mid, *loguy, *higuy;
    int stkptr = 0;

    OO_COVER("crt_qsort");
    if ((!base && count) || !width || !compare) return;
    if (count < 2) return;
    lo = (uint8_t *)base;
    hi = lo + width * (count - 1);
    for (;;) {
        const uint32_t size = (uint32_t)(hi - lo) / width + 1;
        if (size <= 8) {
            OO_COVER("crt_qsort/short");
            shortsort(lo, hi, width, compare);
        } else {
            mid = lo + size / 2 * width;
            if (compare(lo, mid) > 0) swap(lo, mid, width);
            if (compare(lo, hi) > 0) swap(lo, hi, width);
            if (compare(mid, hi) > 0) swap(mid, hi, width);
            loguy = lo;
            higuy = hi;
            for (;;) {
                if (mid > loguy) {
                    do {
                        loguy += width;
                    } while (loguy < mid && compare(loguy, mid) <= 0);
                }
                if (mid <= loguy) {
                    do {
                        loguy += width;
                    } while (loguy <= hi && compare(loguy, mid) <= 0);
                }
                do {
                    higuy -= width;
                } while (higuy > mid && compare(higuy, mid) > 0);
                if (higuy < loguy) break;
                swap(loguy, higuy, width);
                if (mid == higuy) mid = loguy;
            }
            /* past the elements equal to the partition's */
            higuy += width;
            if (mid < higuy) {
                do {
                    higuy -= width;
                } while (higuy > mid && compare(higuy, mid) == 0);
            }
            if (mid >= higuy) {
                do {
                    higuy -= width;
                } while (higuy > lo && compare(higuy, mid) == 0);
            }
            /* the smaller part next, the larger on the stack */
            if (higuy - lo >= hi - loguy) {
                if (lo < higuy) {
                    lostk[stkptr] = lo;
                    histk[stkptr] = higuy;
                    ++stkptr;
                }
                if (loguy < hi) {
                    lo = loguy;
                    continue;
                }
            } else {
                if (loguy < hi) {
                    lostk[stkptr] = loguy;
                    histk[stkptr] = hi;
                    ++stkptr;
                }
                if (lo < higuy) {
                    hi = higuy;
                    continue;
                }
            }
        }
        if (--stkptr < 0) return;
        lo = lostk[stkptr];
        hi = histk[stkptr];
    }
}

/* A3s.dll 0x234365AC: a digit of any of the scripts the runtime knows,
 * its value; -1 for anything else. */
static int32_t wchar_digit(uint16_t c)
{
    static const uint16_t zeros[] = {0x0660, 0x06F0, 0x0966, 0x09E6, 0x0A66, 0x0AE6, 0x0B66, 0x0C66, 0x0CE6,
                                     0x0D66, 0x0E50, 0x0ED0, 0x0F20, 0x1040, 0x17E0, 0x1810, 0xFF10};
    size_t i;
    if (c < 0x30) return -1;
    if (c < 0x3A) return c - 0x30;
    for (i = 0; i < sizeof zeros / sizeof zeros[0]; ++i) {
        if (c < zeros[i]) return -1;
        if (c < zeros[i] + 10) return c - zeros[i];
    }
    return -1;
}

/* A3s.dll 0x23432772 for the space class (8) in the C locale: a table
 * below 256, the system's character types above it, none for 0xFFFF. */
static int is_space(uint16_t c)
{
    if (c == 0xFFFF) return 0;
    if (c < 0x100) return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0xA0;
    return oo_plat_is_space(c);
}

/* A3s.dll 0x2342DA0E, wcstoxl (0x2342D817) with its flag for unsigned */
uint32_t oo_crt_wcstoul(const uint16_t *s, const uint16_t **end, int32_t base)
{
    enum { UNSIGNED = 1, NEGATIVE = 2, OVERFLOW = 4, READ = 8 };
    const uint16_t *p = s;
    uint32_t flags = UNSIGNED, value = 0, maxval, maxdigit;
    uint16_t c;
    int32_t digit;

    OO_COVER("crt_wcstoul");
    if (end) *end = s;
    if (!s || (base && (base < 2 || base > 36))) return 0;
    c = *p++;
    while (is_space(c)) c = *p++;
    if (c == '-') {
        flags |= NEGATIVE;
        c = *p++;
    } else if (c == '+') {
        c = *p++;
    }
    if (!base) {
        if (wchar_digit(c) != 0) base = 10;
        else if (*p == 'x' || *p == 'X') base = 16;
        else base = 8;
    }
    if (base == 16 && wchar_digit(c) == 0 && (*p == 'x' || *p == 'X')) {
        ++p;
        c = *p++;
    }
    maxval = 0xFFFFFFFFu / (uint32_t)base;
    maxdigit = 0xFFFFFFFFu % (uint32_t)base;
    for (;;) {
        digit = wchar_digit(c);
        if (digit == -1) {
            /* letters, for bases above 10: A to Z and a to z from 10 */
            if ((c >= 'A' && c <= 'Z') || (uint16_t)(c - 'a') <= 25)
                digit = ((uint16_t)(c - 'a') <= 25 ? c - 0x20 : c) - 0x37;
            else
                break;
        }
        if ((uint32_t)digit >= (uint32_t)base) break;
        flags |= READ;
        if (value < maxval || (value == maxval && (uint32_t)digit <= maxdigit)) {
            value = value * (uint32_t)base + (uint32_t)digit;
        } else {
            flags |= OVERFLOW;
            if (!end) break;
        }
        c = *p++;
    }
    --p;
    if (!(flags & READ)) {
        OO_COVER("crt_wcstoul/none");
        p = s;
        value = 0;
    } else if (flags & OVERFLOW) {
        OO_COVER("crt_wcstoul/overflow");
        value = 0xFFFFFFFFu; /* and the runtime's errno to ERANGE */
    }
    if (end) *end = p;
    if (flags & NEGATIVE) value = 0u - value;
    return value;
}

/* A3s.dll 0x2342D1B0 */
int32_t oo_crt_wcsicmp(const uint16_t *a, const uint16_t *b)
{
    uint16_t f, l;
    OO_COVER("crt_wcsicmp");
    if (!a || !b) return 0x7FFFFFFF;
    do {
        f = *a++;
        l = *b++;
        if (f >= 'A' && f <= 'Z') f = (uint16_t)(f + 0x20);
        if (l >= 'A' && l <= 'Z') l = (uint16_t)(l + 0x20);
    } while (f && f == l);
    return (int32_t)f - (int32_t)l;
}
