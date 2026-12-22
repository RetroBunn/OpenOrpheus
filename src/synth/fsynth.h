/*
 * fsynth.h - the formant synthesiser (the "unit synthesiser" object at
 * channel +0x3C). Decompiled from A3s.dll 3.06; every function names its
 * original.
 *
 * Each call (oo_fs_block) turns one block's 15 parameter words into one
 * pitch period of samples:
 *
 *   words 0-3   formant frequencies F1-F4, Hz
 *   words 4-11  levels of the eight bands, 0-63 in steps of 1 dB
 *   word 12     voicing (0 = unvoiced, 63 = fully voiced)
 *   word 13     pitch, Hz
 *   word 14     voice source entry (set by oo_formant_synth)
 *
 * The block is worked in chunks of 10 samples: each parameter goes through
 * a smoothing filter once per chunk (the tracks). A glottal pulse from the
 * voice's source entry and a noise table drive eight bands; band filters
 * on top give the formants, and the result is filtered once more to 16-bit
 * samples. Successive blocks are joined with an overlap.
 *
 * Layout: the struct matches the original object (0x785E8 bytes) at the
 * offsets given, which the hybrid build checks: the decompiled
 * functions share the object with the original code. OpenOrpheus's own
 * fields follow it.
 */
#ifndef OO_SYNTH_FSYNTH_H
#define OO_SYNTH_FSYNTH_H

#include <stdint.h>

#include "audio/biquad.h"
#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    OO_FS_MAX = 2758,    /* samples a block can hold */
    OO_FS_CHUNKS = 275,  /* chunks of 10 samples */
    OO_FS_NOISE = 8192,  /* noise table */
    OO_FS_TAIL = 1379,   /* overlap kept for the next block */
    OO_FS_BANDS = 8,
    OO_FS_FULL = 32768,  /* the limiter's gain when it does nothing */
    OO_FS_LIMIT = 32000, /* the loudest sample it lets through */
};

/* The settings that depend on the sample rate (0xBC bytes, built by
 * 0x2341B070 from the table at 0x23451A60). Indexed by word:
 *   0 sample rate; 3, 4 the burst at the start of a sound (ms, percent);
 *   5 noise level; 6 step of the mix table; 7-14 voicing offset of each
 *   band; 15-29 bandwidth rules; 30-37 bandwidth offset of each band;
 *   40-42 change thresholds; 43-45 the voicing estimate; 46 noise power. */
typedef struct oo_fsettings {
    int32_t w[47];
} oo_fsettings;

/* The resonator tables, shared by every channel and built by the first
 * (A3s.dll 0x2346E994, 24 bytes on x86; 0x2340B7B0 releases them). */
typedef struct oo_res_tables {
    double *cos;       /* 2 cos(2 pi f / rate), by warped frequency f */
    double *a2;        /* -exp(-2 pi b / rate), by bandwidth b / 8 Hz */
    int32_t cos_count; /* oo_freq_warp(rate / 2) */
    int32_t bw_count;  /* 100 */
    double *r;         /* exp(-pi b / rate) */
    int32_t refs;
} oo_res_tables;

typedef struct oo_fsynth {
    double noise_table[OO_FS_NOISE];   /* +0x00000  filled with rand() when built */
    double noise[OO_FS_MAX];           /* +0x10000  noise for this block */
    double voice[OO_FS_MAX];           /* +0x15630  glottal source for this block */
    double pulses[11026];              /* +0x1AC60  the source at four times the rate */
    double work[OO_FS_MAX];            /* +0x304F0 */
    double out[OO_FS_MAX];             /* +0x35B20  sum of the bands */
    int32_t chunk_vals[10][OO_FS_CHUNKS]; /* +0x3B150 [0] source shape per chunk, [2 + b] band b's mix */
    double band[OO_FS_BANDS][OO_FS_MAX]; /* +0x3DC48 */
    int32_t bw_table[25][49];          /* +0x68DC8  bandwidth rules */
    int32_t pitch_class[OO_FS_CHUNKS]; /* +0x6A0EC */
    int32_t chunk_len[OO_FS_CHUNKS];   /* +0x6A538 */
    int32_t n;                         /* +0x6A984  samples in this block */
    int32_t chunk_count;               /* +0x6A988 */
    int32_t mode;                      /* +0x6A98C  0 first block, 1 middle, 2 last */
    int32_t f6A990, f6A994, f6A998;    /* +0x6A990  1017, 4821, 0x4000 */
    int32_t noise_gain;                /* +0x6A99C */
    uint8_t burst;                     /* +0x6A9A0  start the next noise with a burst */
    uint8_t pad6A9A1[3];
    int32_t burst_value;               /* +0x6A9A4 */
    int32_t burst_len;                 /* +0x6A9A8  samples of silence before... */
    int32_t burst_pos;                 /* +0x6A9AC  ...and the click within them */
    int32_t f6A9B0;                    /* +0x6A9B0 */
    const oo_source *source;           /* +0x6A9B4  the voice source entry */
    int32_t source_1;                  /* +0x6A9B8  max(1000, source word 1) */
    int32_t f6A9BC;
    int32_t f6A9C0;                    /* +0x6A9C0  50 */
    int32_t f6A9C4;                    /* +0x6A9C4  50 */
    int32_t source_2;                  /* +0x6A9C8  source word 2 * 100 / 50 */
    int32_t pulse_len;                 /* +0x6A9CC  samples of the glottal pulse */
    int32_t pulse_end;                 /* +0x6A9D0  where it is cut */
    const int16_t *pulse;              /* +0x6A9D4 */
    const int16_t *shape;              /* +0x6A9D8  18 steps */
    int32_t pad6A9DC;
    double band_gain[5];               /* +0x6A9E0 */
    double f6AA08;                     /* +0x6AA08 */
    oo_fsettings *settings;            /* +0x6AA10 */
    int32_t amp[64];                   /* +0x6AA14  level 0-63 to amplitude, 1.0 = 16384 */
    int32_t mix[32];                   /* +0x6AB14  voiced/noise mix, 1.0 = 16384 */
    int32_t high_f[4];                 /* +0x6AB94  formants above F4 */
    int32_t high_bw[4];
    int32_t high_bw2[4];
    int32_t high_lo[4];
    int32_t high_hi[4];
    int32_t pad6ABE4;
    /* +0x6ABE8 filters: 0 first-order, 1-3 the source, 4-5 extra, 6-10 the
     * bands, 11-30 the formants above F4 (5 each), 31 the output, 32-43
     * the parameter smoothing, 45 the pitch smoothing */
    oo_biquad bq[46];
    int32_t high_count;                /* +0x6C178  formants above F4 below half the rate */
    int16_t params[15];                /* +0x6C17C  this block's */
    int16_t threshold[15];             /* +0x6C19A  smallest change that counts */
    int16_t changed[15];               /* +0x6C1B8 */
    int16_t pad6C1D6;
    double track_extra[OO_FS_CHUNKS];  /* +0x6C1D8 */
    double track[15][OO_FS_CHUNKS];    /* +0x6CA70  smoothed parameters, one per chunk */
    int32_t voicing;                   /* +0x74B58  percent */
    int32_t pad74B5C;
    /* the glottal source, at four times the rate */
    double phase;                      /* +0x74B60  advances by the pitch; a period is 4 x rate */
    double pulse_acc;                  /* +0x74B68  how far the pulse is read... */
    double pulse_acc_prev;             /* +0x74B70  ...and one sample earlier */
    double carry;                      /* +0x74B78  part of the next sample */
    int32_t pulse_pos;                 /* +0x74B80  next sample of the pulse */
    int32_t shape_pos;                 /* +0x74B84  0-17, how far through the pulse */
    int32_t decim_phase;               /* +0x74B88  where the next block's every fourth sample starts */
    uint8_t unvoiced, was_unvoiced, full_voice, pad74B8F; /* +0x74B8C */
    int32_t overlap_len;               /* +0x74B90  from the last block */
    int32_t next_overlap;              /* +0x74B94  for the next */
    int16_t overlap[1380];             /* +0x74B98 */
    double tail[OO_FS_TAIL];           /* +0x75660 */
    int32_t tail_chunks[OO_FS_CHUNKS]; /* +0x78178 */
    int16_t prev_params[15];           /* +0x785C4 */
    int16_t pad785E2[3];
    /* OpenOrpheus's own, past the end of the original's object: */
    uint8_t exact;                     /* the original's synthesis (oo_plat_exact_synthesis) */
    int32_t breath_added;              /* what the voice's voicing setting took from the block's parameter 12 */
    int32_t limit_gain;                /* the limiter's gain, 1.0 = OO_FS_FULL */
    int32_t wide[OO_FS_MAX];           /* a block before it */
} oo_fsynth;

/* The frequency warp the formant frequencies go through, and its inverse.
 * (0x23422310, 0x23422370; __cdecl) */
int32_t oo_freq_warp(int32_t f);
int32_t oo_freq_unwarp(int32_t f);

/* Index of the smallest |x| among n samples (the first on a tie; 0 for
 * n < 0). (0x23421E30) */
int32_t oo_argmin_abs(const int16_t *x, int32_t n);

/* The block's parameters into s->params, and the source entry (NULL: the
 * default one). warp: put F1-F4 through oo_freq_warp; flags: correct the
 * levels first (oo_level_correct). (0x2341B230) */
void oo_fs_set_params(oo_fsynth *s, const oo_source *source, const int16_t *params, uint8_t warp, uint8_t flags);

/* Subtract the level each band gains from the formants and the pitch
 * (tables in the original's data). warped: F2 is already warped.
 * (0x2341E540) */
void oo_level_correct(int16_t *p, uint8_t warped);

/* Which parameters changed enough to count; the voicing estimate; the
 * levels to amplitudes. *formants_changed is set when F2-F4 changed.
 * (0x2341B410) */
void oo_fs_changes(oo_fsynth *s, uint8_t all, uint8_t all_pitch, uint8_t *formants_changed);

/* Smooth parameters 0-11 into their tracks for this block's chunks.
 * (0x2341D400, with 0x2341B880 for each) */
void oo_fs_smooth(oo_fsynth *s);
void oo_fs_smooth_one(oo_fsynth *s, int32_t k, int32_t scale);

/* Clear the state of the band and formant filters. (0x2341C8B0) */
void oo_fs_clear_filters(oo_fsynth *s);

/* n samples of noise from the table into out[], after the burst if one
 * is due. Calls rand(). (0x2341B9F0) */
void oo_fs_noise(oo_fsynth *s, double *out, int32_t n);

/* Band b from the voiced source and the noise, mixed chunk by chunk.
 * (0x2341BA90) */
void oo_fs_band_mix(oo_fsynth *s, int32_t b, const double *voiced, const double *noise);

/* Scale buf[] by band b's level track, chunk by chunk. (0x2341BC60) */
void oo_fs_band_level(oo_fsynth *s, int32_t b, double *buf);

/* OpenOrpheus's own limiter, when the synthesis is not exact: s->wide's n
 * samples into out[], a block that would pass OO_FS_LIMIT made quieter as a
 * whole and not cut flat. kept: how many samples of s->overlap come straight
 * before them (0: none); rate: the sample rate. */
void oo_fs_limit(oo_fsynth *s, int16_t *out, int32_t n, int32_t kept, int32_t rate);

/* Start the glottal source again at the pulse's cut, with the phase
 * scaled by num / den. (0x2341B950) */
void oo_fs_pulse_reset(oo_fsynth *s, double num, double den);

/* Up to *count samples of the glottal source at four times the rate into
 * out[]: the pulse, read at `speed` and restarted every period of `pitch`
 * Hz. *count becomes the samples made; returns 1 when the pulse reached
 * its cut. (0x2341D490) */
uint8_t oo_fs_pulse(oo_fsynth *s, double *out, double pitch, double speed, int32_t *count);

/* The source chunk by chunk (40 samples at four times the rate), each at
 * the smoothed pitch, until the pulse is cut; each chunk's place in the
 * pulse goes to vals[]. Returns the samples made. (0x2341D680) */
int32_t oo_fs_pulse_chunks(oo_fsynth *s, double *out, int32_t *vals);

/* The bands through their formant resonators into out[]: in cascade,
 * each formant's output mixed with noise into the next (0x2341BCC0), or in
 * parallel (0x2341C2C0); then F1 and the formants above F4 are added. The
 * resonators' coefficients come from the start-up tables chunk by chunk. */
void oo_fs_cascade(oo_fsynth *s);
void oo_fs_parallel(oo_fsynth *s);

/* One block: the 15 parameter words and the voice's source entry (NULL:
 * the default) into 16-bit samples in block[]; returns how many. *first
 * and *last mark the utterance's first and last blocks (and are cleared).
 * cascade: the band networks in cascade; join: always cross-fade with the
 * previous block (as when F2-F4 change); all, all_pitch: count every
 * parameter, or the pitch, as changed; flags: correct the levels. Blocks
 * are joined by keeping the last half of each, delayed or cross-faded.
 * (0x2341D940) */
int32_t oo_fs_block(oo_fsynth *s, const int16_t *params, const oo_source *source, uint8_t *first, uint8_t *last,
                    uint8_t cascade, uint8_t join, uint8_t all, uint8_t all_pitch, uint8_t flags, int16_t *block);

/* Construct the synthesiser in s's memory for the output rate (at least
 * 8000): its settings, the formants above F4 that fit below half the rate,
 * the noise table (rand(), seeded from the clock) and the rest of oo_fs_init.
 * Returns s. (0x2341DFE0) */
oo_fsynth *oo_fs_construct(oo_fsynth *s, int32_t rate);

/* The tables, levels, mixes, thresholds, bandwidth rules, noise and the
 * default source for the rate. (0x2341D010) */
void oo_fs_init(oo_fsynth *s, int32_t rate);

/* The settings for a rate. (0x2341B070) */
void oo_fs_settings_init(oo_fsettings *st, int32_t rate);

/* Count one more user of the resonator tables, building them for the rate
 * when there was none. (0x2340B660) */
void oo_fs_tables(int32_t rate);

/* Count one user fewer of the resonator tables, freeing them when that
 * leaves none (also when the count was already 0; a negative count is left
 * alone). (0x2340B7B0) */
void oo_fs_release_tables(void);

/* Destroy the synthesiser: free its settings and release the resonator
 * tables. The object's own memory is the caller's. (0x2341CF40) */
void oo_fs_destruct(oo_fsynth *s);

/* Design every filter for the output rate: the five band resonators and
 * their gains (cascade: no zeros at DC above F2), the formants above F4,
 * the source filters, the parameter smoothing and the output filter; then
 * clear their state. (0x2341E3A0) */
void oo_fs_design(oo_fsynth *s, uint8_t cascade);

/* Before an utterance: oo_fs_design, then clear the buffers and the
 * joins, start from the default parameters and reset the source.
 * (0x2341E400) */
void oo_fs_reset(oo_fsynth *s, uint8_t cascade);

/* This block's glottal source into out[] at the output rate: the pulse,
 * filtered and taken every fourth sample. Sets the chunks from
 * chunk_count on; returns the samples, with 20 ms more for the last block.
 * (0x2341D7C0) */
int32_t oo_fs_source(oo_fsynth *s, double *out, int32_t *vals);

#ifdef __cplusplus
}
#endif

#endif /* OO_SYNTH_FSYNTH_H */
