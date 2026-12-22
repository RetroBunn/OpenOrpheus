/*
 * crt.h - functions of the C runtime built into A3s.dll (Visual C++ 2005)
 * whose results the engine depends on beyond what the C standard says:
 * the order qsort leaves equal elements in, and how wcstoul reads text.
 * Ported from the original's own code, so that every platform gives what
 * it gives. (The runtime's maths is in src/fp/crtmath.c.)
 */
#ifndef OO_COMMON_CRT_H
#define OO_COMMON_CRT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* qsort (A3s.dll 0x2342D570): a quicksort on the median of three, with a
 * selection sort for runs of 8 or fewer (0x2342D4E0). With no base and
 * elements, no width or no comparison the original raises the runtime's
 * invalid-parameter handler, which ends the process; here it returns. */
void oo_crt_qsort(void *base, uint32_t count, uint32_t width, int (*compare)(const void *, const void *));

/* wcstoul (A3s.dll 0x2342DA0E, through the runtime's wcstoxl, 0x2342D817)
 * in the C locale: spaces, a sign, a base of 0 or 2 to 36, digits in any
 * of the scripts the runtime knows (0x234365AC); ULONG_MAX past the range.
 * *end, when end is given, at the first character not read. The runtime's
 * errno is not kept. With no string or a bad base the original raises the
 * invalid-parameter handler; here it gives 0. */
uint32_t oo_crt_wcstoul(const uint16_t *s, const uint16_t **end, int32_t base);

/* _wcsicmp (A3s.dll 0x2342D1B0) in the C locale, which nothing in the
 * original changes: A to Z folded to lower case, nothing else; the
 * difference of the first characters that differ. With a string missing
 * the original raises the invalid-parameter handler, which ends the
 * process; here it gives 0x7FFFFFFF, the value that handler leaves. */
int32_t oo_crt_wcsicmp(const uint16_t *a, const uint16_t *b);

#ifdef __cplusplus
}
#endif

#endif /* OO_COMMON_CRT_H */
