/*
 * fade.h - fades, the cross-fade between blocks of speech, and the
 * overlap-add that joins them. Decompiled from A3s.dll 3.06.
 *
 * Gains are Q14 (0x4000 = 1). The windowed fades read the engine's
 * 200-point Hamming window (oo_window_build), which the engine builds at
 * start-up: its first half rises, its second half falls.
 */
#ifndef OO_AUDIO_FADE_H
#define OO_AUDIO_FADE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The window the windowed fades read (A3s.dll 0x2347D704, 8 bytes on
 * x86): built by the first reference and freed after the last. */
typedef struct oo_window {
    int16_t *w; /* NULL until built */
    int32_t refs;
} oo_window;

/* Take a reference to the window, building it on the first: point i of
 * `size` is (int)(15170 (0.54 + 0.46 cos(3.14159 (i - h) / h))) with
 * h = size / 2, a Hamming window that peaks at point h. Returns the window,
 * NULL if it is not built (size <= 0, or no memory). The original's
 * allocation is twice the size it uses. (0x23417880) */
const int16_t *oo_window_build(int32_t size);

/* Drop a reference to the window; with none left it is freed. (0x23417940) */
void oo_window_release(void);

/* The larger magnitude of the lowest and the highest of n samples; x[0]
 * is read even when n is 0. 0 when n < 0. (0x23421DE0) */
int32_t oo_peak(const int16_t *x, int32_t n);

/* Linear fade in over the first `in` samples and out over the last `out`
 * of n, in steps of (0x4000 + d / 2) / d with d = length + 1. (0x23417780) */
void oo_fade_linear(int16_t *x, int32_t n, int32_t in, int32_t out);

/*
 * Window n samples with the window of `size` points: up to `lead`,
 * silence (window point 0) and then the rising half over the last `rise`
 * samples; after `gap` untouched samples, the falling half over `fall`;
 * the rest gets window point 199. Lengths that do not fit are cut down.
 * (0x23417A70)
 */
void oo_fade_window(int16_t *x, int32_t n, int32_t rise, int32_t fall, int32_t lead, int32_t gap, int32_t size);

/*
 * Fade a block's head and tail before the overlap-add: the `head` samples
 * ending at `prev` (the length of the previous block's tail that overlaps
 * this one) fade in, and `fade` samples starting `skip` after `prev` fade
 * out, linearly or with the window. (0x23417CD0)
 */
void oo_crossfade(uint8_t head_linear, uint8_t tail_linear, int16_t *x, int32_t n, int32_t head, int32_t fade,
                  int32_t prev, int32_t skip, int32_t size);

/* Add the `prev` samples saved from the previous block to the start of x
 * (saturating), then save the last `keep` of its n samples. (0x23417970) */
void oo_overlap_add(int16_t *x, int16_t *saved, int32_t n, int32_t prev, int32_t keep);

/* Put the `prev` samples saved from the previous block in front of x's n
 * samples (x must have room), then save the last `keep` of the n + prev.
 * Returns n + prev, or n + prev - keep when keep <= 0. (0x234179F0) */
int32_t oo_overlap_shift(int16_t *x, int16_t *saved, int32_t n, int32_t prev, int32_t keep);

#ifdef __cplusplus
}
#endif

#endif /* OO_AUDIO_FADE_H */
