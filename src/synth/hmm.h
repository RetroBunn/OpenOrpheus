/*
 * hmm.h - the compact voices: statistical parametric voices, hidden Markov
 * models of a natural voice's sounds (src/synth/hmm.c, the vocoder in
 * src/synth/hmmvoc.c, block mode 9 in src/synth/compact.c). OpenOrpheus's
 * own: no voice of the original's is one. Integers only, so that every
 * compiler and width gives the same samples.
 *
 * A compact voice is its natural voice's header and prosody, the formant
 * voices' empty unit tables (it has no recordings, so its positions go by
 * time, as a formant voice's do), recording encoding 7 and, as PCMW, its
 * models (tools/hmm, docs/formats.md). Each half-phoneme position is the
 * states of a left-to-right model (three), each a Gaussian over the
 * mel-cepstrum, its deltas and accelerations (one stream) and over the band
 * aperiodicities and voicing with theirs (another), a Gaussian of each
 * state's frames and one of the segment's loudest unit and where it falls,
 * all tied by decision trees on the phoneme, its half, its two neighbours
 * each side, their class flags and the word boundaries, and a tree of how
 * long the natural voice speaks each half of a phoneme, given its duration
 * by rule (tools/hmm/timing.py: a natural voice's timing follows the
 * recordings its unit search chooses, which a compact voice has not). Before
 * an utterance is spoken, each half's position takes that time, its states
 * share its frames (5 ms each) by their duration models, the frames' tracks
 * come from the states' Gaussians by
 * the maximum-likelihood parameter generation, over each run of positions
 * between pauses, and each position's level from its model. Each block is
 * one pitch period at the engine's pitch: its frame's minimum-phase response
 * to the period's pulse and noise, mixed by the aperiodicity, overlap-added.
 *
 * PCMW, 16-bit little-endian words:
 *
 *   "HMM", 1        the format
 *   nstate          states a position: 3 (the trees are three states' two streams)
 *   dm              mel-cepstral coefficients (1 to OO_HMM_MAX_DM)
 *   bands           aperiodicity bands (1 to OO_HMM_MAX_BANDS)
 *   db              the second stream's values: bands + 1 (voicing)
 *   frame_us        a frame's microseconds
 *   alpha           the mel-cepstrum's frequency warping, Q15
 *   nflags          phonemes in the class table
 *   nq              questions
 *   sharpen         how far each run's mel-cepstral tracks (but c0) are
 *                   widened towards the natural voice's spread, 256ths: the
 *                   tracks come smoother than speech, and blur together
 *   cap             the most they are widened, 256ths (a run of a word or
 *                   two spreads less than speech does)
 *   level           how much of a natural voice's scaling of a period (the
 *                   level over its peak, at most 2.5 times) the responses
 *                   take, 256ths of it in dB: a response's peak is lower for
 *                   its energy than speech's where it holds more noise, so
 *                   the whole of it turns a breathy voice's noise up
 *   gain            the voice's own gain, 256ths of a dB (signed), with that
 *                   share: as loud as its natural voice, whose recordings may
 *                   be quieter than its levels (tools/hmm/voices.py)
 *   band_hz[bands]  each band's middle, Hz
 *   frac_m[3 dm]    fraction bits of each of the first stream's means
 *                   (statics, then deltas, then accelerations)
 *   frac_b[3 db]    the second stream's
 *   spread[dm]      the natural voice's spread of each mel-cepstral
 *                   coefficient over a run of 1.5 s, in its static's bits
 *   flags[nflags]   (phoneme, class flags), by phoneme: the questions' classes
 *   q[nq]           (field << 8 | kind, value): kind 0 the field is the
 *                   value, 1 its phoneme's flags have one of the value's bits,
 *                   2 the field is below the value. Fields: 0 the phoneme,
 *                   1 its half (0 the first, 1 the second, 2 a phoneme of
 *                   one position), 2 the phoneme before, 3 after, 4 two
 *                   before, 5 two after (0 none), 6 1 when a word starts
 *                   with the phoneme, 7 when one ends, 8 its word's stress,
 *                   9 the phoneme's duration by rule at its speed, ms (its
 *                   positions' shares, ratio_num, which do not change with
 *                   the speed, times 100 / speed), 10 the speed (parameter 0)
 *   nine trees      the first stream's of each state, the second's, the
 *                   durations', the level's, the time's: nnodes, nleaves, nnodes nodes
 *                   (question, yes, no: a child of 0 or more a node, after
 *                   its parent; below 0 the leaf -1 - child; with no node
 *                   the tree is its leaf 0), nleaves leaves
 *
 * A first stream's leaf is 3 dm means (each with its fraction bits) and 3 dm
 * precisions, a second's 3 db and 3 db: a precision is one over the
 * variance, in units of each coefficient's own (its static, delta and
 * acceleration together, over all leaves), at most 65535. A duration leaf is
 * each state's mean frames and their variance, 256ths; a level leaf the
 * loudest unit (0 to 100, as ANLY's) and where it starts, in 255ths of the
 * segment; a time leaf the log (natural, Q12, signed) of the half's time
 * over its phoneme's duration by rule at its speed, and 0.
 */
#ifndef OO_SYNTH_HMM_H
#define OO_SYNTH_HMM_H

#include <stdint.h>

#include "engine/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A compact voice's recording encoding (VOHI +0x10E). */
#define OO_COMPACT_ENCODING 7

#define OO_HMM_MAX_STATES 3
#define OO_HMM_MAX_DM 40
#define OO_HMM_MAX_BANDS 7
#define OO_HMM_MAX_DB (OO_HMM_MAX_BANDS + 1)
#define OO_HMM_TREES 9
#define OO_HMM_FFT 512 /* the responses' length, and the FFT's */
#define OO_COMPACT_MAX_PERIOD 2048 /* samples of one block at the voice's rate */
#define OO_HMM_LOG2E_Q16 94548 /* log2(e), Q16 */

/* The trees, in PCMW's order. */
enum { OO_HMM_TREE_M = 0, OO_HMM_TREE_B = 3, OO_HMM_TREE_DUR = 6, OO_HMM_TREE_LEVEL = 7, OO_HMM_TREE_TIME = 8 };

/* A tree: its nodes and its leaves, where PCMW has them. */
typedef struct oo_hmm_tree {
    const uint8_t *nodes, *leaves;
    int32_t nnodes, nleaves;
} oo_hmm_tree;

/* PCMW's models, as oo_hmm_model_of finds them. */
typedef struct oo_hmm_model {
    int32_t nstate, dm, bands, db, frame_us, alpha, sharpen, cap, level, gain_db;
    const uint8_t *band_hz, *frac_m, *frac_b, *spread, *flags, *questions;
    int32_t nflags, nq;
    oo_hmm_tree tree[OO_HMM_TREES];
} oo_hmm_model;

/* PCMW's models (above), checked; 0 when it is not a compact voice's. */
int oo_hmm_model_of(const uint8_t *data, int32_t size, oo_hmm_model *m);

/* A position's context: OO_HMM_FIELDS values, as the questions' fields. */
#define OO_HMM_FIELDS 11

/* The leaf a tree gives a context. */
int32_t oo_hmm_leaf(const oo_hmm_model *m, int tree, const int32_t ctx[OO_HMM_FIELDS]);

/* The utterance in the synthesiser's positions prepared for its compact
 * voice (u, oo_compact_utterance in engine/channel.h): each speech
 * position's time (ratio_den and its one part, which the position goes by;
 * its share of the rule's time, ratio_num, is kept), frames and level
 * (p->level and p->start, which oo_units_level ramps between). 0 when there
 * is no memory. */
int oo_hmm_prepare(oo_synth *s, const oo_hmm_model *m, oo_compact_utterance *u);

/* Lets go of what oo_hmm_prepare allocated. */
void oo_hmm_free(oo_compact_utterance *u);

/* The maximum-likelihood track of one coefficient over T frames: mean[w]
 * and prec[w] each frame's static (w 0), delta and acceleration means, in
 * the static's fraction bits + 2, and precisions; out the track, in the
 * same bits. work: 5 T values. */
void oo_hmm_mlpg(int32_t T, const int32_t *const mean[3], const uint16_t *const prec[3], int32_t *out, int64_t *work);

/* One period's response, OO_HMM_FFT samples (in samples), to its pulse
 * (when voiced) and n samples of noise, mixed by the aperiodicity: mc the
 * mel-cepstrum, Q24, band_db each band's aperiodicity in 256ths of a dB.
 * seed the noise's. */
void oo_hmm_response(const oo_hmm_model *m, const int32_t *mc, const int32_t *band_db, int voiced, int32_t n,
                     int32_t rate, uint32_t *seed, int32_t *out);

/* 2^(y / 65536) as a mantissa (Q30, below 2^31) and an exponent. */
uint32_t oo_hmm_exp2(int32_t y, int32_t *exponent);

/* log2(x / 65536), Q16, for x above 0. */
int32_t oo_hmm_log2(uint32_t x);

/* The tables (src/synth/hmmtab.c, tools/hmm/tables.py). */
extern const int32_t oo_hmm_cos[4097];
extern const uint32_t oo_hmm_exp2_table[257];
extern const int32_t oo_hmm_db_amp[601];
extern const int32_t oo_hmm_db_root[601];
extern const int16_t oo_hmm_level[101];

#ifdef __cplusplus
}
#endif

#endif
