/*
 * crtrand.c - the C runtime's rand(). See crtrand.h.
 */
#include "common/crtrand.h"

#if defined(_MSC_VER)
#define OO_TLS __declspec(thread)
#else
#define OO_TLS _Thread_local
#endif

/* The state of the calling thread; 0 means "not seeded" = the CRT's 1. */
static OO_TLS uint32_t tls_seed;
static OO_TLS int tls_seeded;

static int32_t rand_port(void)
{
    uint32_t x = tls_seeded ? tls_seed : 1u;
    x = x * 214013u + 2531011u;
    tls_seed = x;
    tls_seeded = 1;
    return (int32_t)((x >> 16) & 0x7FFFu);
}

static void srand_port(uint32_t seed)
{
    tls_seed = seed;
    tls_seeded = 1;
}

#if defined(OO_HYBRID)
static int(__cdecl *orig_rand)(void);
static void(__cdecl *orig_srand)(unsigned int);

void oo_crt_bind_rand(int(__cdecl *rand_fn)(void), void(__cdecl *srand_fn)(unsigned int))
{
    orig_rand = rand_fn;
    orig_srand = srand_fn;
}

int32_t oo_crt_rand(void) { return orig_rand ? (int32_t)orig_rand() : rand_port(); }
void oo_crt_srand(uint32_t seed)
{
    if (orig_srand)
        orig_srand(seed);
    else
        srand_port(seed);
}
#else
int32_t oo_crt_rand(void) { return rand_port(); }
void oo_crt_srand(uint32_t seed) { srand_port(seed); }
#endif
