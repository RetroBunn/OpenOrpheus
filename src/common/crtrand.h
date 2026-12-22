/*
 * crtrand.h - the C runtime's rand(), as the original engine has it.
 *
 * A3s.dll links the Visual C++ 2005 runtime statically. Its rand() keeps
 * its state per thread: x = x * 214013 + 2531011, returning
 * (x >> 16) & 0x7FFF; a new thread starts at 1. The engine seeds it with
 * srand(time(NULL)) when a channel opens (docs/determinism.md), and calls
 * rand() on the engine thread during synthesis.
 */
#ifndef OO_COMMON_CRTRAND_H
#define OO_COMMON_CRTRAND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t oo_crt_rand(void);       /* VC8 rand() (A3s.dll 0x2342BE77) */
void oo_crt_srand(uint32_t seed); /* VC8 srand() (A3s.dll 0x2342BE6A) */

#if defined(OO_HYBRID)
/* Hybrid build: while some of the original's rand() callers are not
 * decompiled, every call must go through the original's own rand() so that
 * they share one state. The hybrid binds it at install. */
void oo_crt_bind_rand(int(__cdecl *rand_fn)(void), void(__cdecl *srand_fn)(unsigned int));
#endif

#ifdef __cplusplus
}
#endif

#endif /* OO_COMMON_CRTRAND_H */
