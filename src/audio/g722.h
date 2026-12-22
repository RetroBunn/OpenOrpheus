/*
 * g722.h - the decoder for the natural voices' recorded speech (voice
 * encoding 2). Decompiled from A3s.dll 3.06.
 *
 * The recordings are ITU-T G.722 at 64 kbit/s: 16 kHz speech split into
 * two sub-bands, one byte for every two samples (six bits for the low
 * band, two for the high band). The quantiser and adaptation tables are
 * the standard's. The engine resets the decoder before every unit and
 * drops the first 34 decoded samples (see oo_unit_decode).
 *
 * The state has the original's layout (261 ints, at +0x47C in the decoder
 * object): the original keeps its copy of the tables in it too.
 */
#ifndef OO_AUDIO_G722_H
#define OO_AUDIO_G722_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One sub-band's adaptive predictor (42 ints): two poles, six zeros. */
typedef struct oo_g722_band {
    int32_t s;      /* predicted signal: sp + sz */
    int32_t sp;     /* pole section */
    int32_t sz;     /* zero section */
    int32_t r[3];   /* reconstructed signal, newest first */
    int32_t a[2];   /* pole coefficients a1, a2 */
    int32_t p[3];   /* partially reconstructed signal */
    int32_t d[7];   /* quantised difference, newest first */
    int32_t b[7];   /* zero coefficients; [0] is not used */
    int32_t bp[7];  /* the new zero coefficients; [0] is not used */
    int32_t sg[3];  /* signs: of p[0] (later of d[0]), p[1], p[2] */
    int32_t sgd[7]; /* signs of d[1..6]; [0] is not used */
} oo_g722_band;

typedef struct oo_g722 {
    int32_t slow;     /* +0x000  low band predicted signal */
    int32_t detlow;   /* +0x004  low band quantiser scale */
    int32_t shigh;    /* +0x008 */
    int32_t dethigh;  /* +0x00C */
    int32_t xd[12];   /* +0x010  QMF delay line: low minus high */
    int32_t xs[12];   /* +0x040  QMF delay line: low plus high */
    int32_t nbl;      /* +0x070  low band log scale factor */
    int32_t wl[8];    /* +0x074  tables (the standard's) */
    int32_t rl42[16]; /* +0x094 */
    int32_t ilb[32];  /* +0x0D4 */
    int32_t nbh;      /* +0x154  high band log scale factor */
    int32_t wh[3];    /* +0x158 */
    int32_t rh2[4];   /* +0x164 */
    int32_t qm6[64];  /* +0x174 */
    int32_t qm2[4];   /* +0x274 */
    int32_t qm4[16];  /* +0x284 */
    oo_g722_band low; /* +0x2C4 */
    oo_g722_band high; /* +0x36C */
} oo_g722; /* 0x414 bytes */

/* Initial state and tables. Returns st, as the original does. (0x23409E80) */
oo_g722 *oo_g722_reset(oo_g722 *st);

/* (?) A G.722 encoder's state, 281 words (0x464 bytes): its quantiser
 * decision levels and index tables, the scale factor tables and its
 * adaptive state. The unit decoder has one at +0x18. */
typedef struct oo_g722_enc {
    int32_t w[281];
} oo_g722_enc;

/* Clear the state and set its tables. (0x23409610) */
void oo_g722_enc_init(oo_g722_enc *e);

/* Decode bytes from `in` into `out` until at least n samples are written:
 * two samples a byte, so an odd n writes n + 1. (0x2340A660) */
void oo_g722_decode(oo_g722 *st, const uint8_t *in, int16_t *out, int32_t n);

#ifdef __cplusplus
}
#endif

#endif /* OO_AUDIO_G722_H */
