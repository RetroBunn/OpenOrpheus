/*
 * hmm.c - a compact voice's models and an utterance's preparation (see
 * hmm.h). OpenOrpheus's own; integers only.
 */
#include "synth/hmm.h"

#include <stddef.h>
#include <string.h>

#include "common/coverage.h"
#include "platform.h"

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int32_t rds16(const uint8_t *p) { return (int32_t)(int16_t)rd16(p); }

/* x / 2^n rounded, half away from zero, without shifting a negative value */
static int64_t shift_round(int64_t x, int n)
{
    const int64_t half = (int64_t)1 << (n - 1);
    return x >= 0 ? (x + half) >> n : -((-x + half) >> n);
}

/* a / b rounded, half away from zero; b above 0 */
static int64_t div_round(int64_t a, int64_t b)
{
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

static int64_t clamp64(int64_t x, int64_t lo, int64_t hi) { return x < lo ? lo : x > hi ? hi : x; }

/* ---- the models ---- */

/* A tree's bytes from p, checked: its nodes and leaves (of leaf_bytes each),
 * every child after its parent and inside the tree, every question asked
 * one there is. The bytes after it, or NULL. */
static const uint8_t *tree_of(const uint8_t *p, const uint8_t *end, int32_t leaf_bytes, int32_t nq, oo_hmm_tree *t)
{
    int32_t k;
    if (end - p < 4) return NULL;
    t->nnodes = (int32_t)rd16(p);
    t->nleaves = (int32_t)rd16(p + 2);
    p += 4;
    if (t->nleaves < 1 || end - p < (ptrdiff_t)t->nnodes * 6 + (ptrdiff_t)t->nleaves * leaf_bytes) return NULL;
    t->nodes = p;
    for (k = 0; k < t->nnodes; ++k) {
        const uint8_t *n = p + 6 * k;
        const int32_t q = (int32_t)rd16(n), yes = rds16(n + 2), no = rds16(n + 4);
        if (q >= nq) return NULL;
        if (yes >= 0 ? yes <= k || yes >= t->nnodes : -1 - yes >= t->nleaves) return NULL;
        if (no >= 0 ? no <= k || no >= t->nnodes : -1 - no >= t->nleaves) return NULL;
    }
    p += 6 * t->nnodes;
    t->leaves = p;
    return p + (ptrdiff_t)t->nleaves * leaf_bytes;
}

int oo_hmm_model_of(const uint8_t *data, int32_t size, oo_hmm_model *m)
{
    const uint8_t *p, *end;
    int32_t k;

    OO_COVER("hmm_model_of");
    if (!data || size < 28 || data[0] != 'H' || data[1] != 'M' || data[2] != 'M' || data[3] != 1) return 0;
    end = data + size;
    m->nstate = (int32_t)rd16(data + 4);
    m->dm = (int32_t)rd16(data + 6);
    m->bands = (int32_t)rd16(data + 8);
    m->db = (int32_t)rd16(data + 10);
    m->frame_us = (int32_t)rd16(data + 12);
    m->alpha = (int32_t)rd16(data + 14);
    m->nflags = (int32_t)rd16(data + 16);
    m->nq = (int32_t)rd16(data + 18);
    m->sharpen = (int32_t)rd16(data + 20);
    m->cap = (int32_t)rd16(data + 22);
    m->level = (int32_t)rd16(data + 24);
    m->gain_db = rds16(data + 26);
    if (m->nstate != 3 || m->dm < 1 || m->dm > OO_HMM_MAX_DM || m->bands < 1 ||
        m->bands > OO_HMM_MAX_BANDS || m->db != m->bands + 1 || m->frame_us < 1000 || m->alpha >= 32768)
        return 0;
    p = data + 28;
    if (end - p < 2 * ((ptrdiff_t)m->bands + 4 * m->dm + 3 * m->db + 2 * (ptrdiff_t)m->nflags + 2 * (ptrdiff_t)m->nq))
        return 0;
    m->band_hz = p, p += 2 * m->bands;
    m->frac_m = p, p += 6 * m->dm;
    m->frac_b = p, p += 6 * m->db;
    m->spread = p, p += 2 * m->dm;
    for (k = 0; k < 3 * m->dm; ++k)
        if (rd16(m->frac_m + 2 * k) > 15) return 0;
    for (k = 0; k < 3 * m->db; ++k)
        if (rd16(m->frac_b + 2 * k) > 15) return 0;
    m->flags = p, p += 4 * m->nflags;
    m->questions = p, p += 4 * m->nq;
    for (k = 0; k < m->nq; ++k) {
        const uint32_t fk = rd16(m->questions + 4 * k);
        if ((fk >> 8) >= OO_HMM_FIELDS || (fk & 0xFF) > 2) return 0;
    }
    for (k = 0; k < OO_HMM_TREES; ++k) {
        const int32_t leaf = k < OO_HMM_TREE_B ? 12 * m->dm : k < OO_HMM_TREE_DUR ? 12 * m->db
                             : k == OO_HMM_TREE_DUR ? 4 * m->nstate : 4; /* the level's and the time's 4 */
        p = tree_of(p, end, leaf, m->nq, &m->tree[k]);
        if (!p) return 0;
    }
    return 1;
}

/* a phoneme's class flags, from the models' own table (sorted by phoneme) */
static uint32_t flags_of(const oo_hmm_model *m, int32_t code)
{
    int32_t lo = 0, hi = m->nflags - 1;
    while (lo <= hi) {
        const int32_t mid = (lo + hi) / 2, c = (int32_t)rd16(m->flags + 4 * mid);
        if (c == code) return rd16(m->flags + 4 * mid + 2);
        if (c < code) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

int32_t oo_hmm_leaf(const oo_hmm_model *m, int tree, const int32_t ctx[OO_HMM_FIELDS])
{
    const oo_hmm_tree *t = &m->tree[tree];
    int32_t k = 0;

    if (t->nnodes == 0) return 0;
    for (;;) {
        const uint8_t *n = t->nodes + 6 * k;
        const uint8_t *q = m->questions + 4 * rd16(n);
        const uint32_t fk = rd16(q), v = rd16(q + 2);
        const int32_t x = ctx[fk >> 8];
        const uint32_t kind = fk & 0xFF;
        const int yes = kind == 0 ? (uint32_t)x == v : kind == 1 ? (flags_of(m, x) & v) != 0 : (int64_t)x < (int64_t)v;
        const int32_t child = rds16(n + (yes ? 2 : 4));
        if (child < 0) return -1 - child;
        k = child; /* after its parent: the walk ends */
    }
}

/* ---- the tracks ---- */

void oo_hmm_mlpg(int32_t T, const int32_t *const mean[3], const uint16_t *const prec[3], int32_t *out, int64_t *work)
{
    /* the normal equations of the statics given the three windows (-0.5, 0,
     * 0.5 and 1, -2, 1), times 4: P banded, two diagonals each side; solved
     * as L D L': d, l1 (L below the diagonal, Q16) and l2 (two below) */
    int64_t *const d = work, *const l1 = work + T, *const l2 = work + 2 * T, *const y = work + 3 * T,
                   *const r = work + 4 * T;
    const uint16_t *const p0 = prec[0], *const p1 = prec[1], *const p2 = prec[2];
    const int32_t *const m0 = mean[0], *const m1 = mean[1], *const m2 = mean[2];
    const int64_t LMAX = (int64_t)1 << 18, YMAX = (int64_t)1 << 44;
    int32_t t;

#define DIAG(i) (4 * (int64_t)p0[i] + ((i) + 1 < T ? (int64_t)p1[(i) + 1] + 4 * (int64_t)p2[(i) + 1] : 0) + \
                 ((i) >= 1 ? (int64_t)p1[(i) - 1] + 4 * (int64_t)p2[(i) - 1] : 0) + 16 * (int64_t)p2[i])
#define OFF1(i) (-8 * ((int64_t)p2[i] + (int64_t)p2[(i) + 1])) /* (i, i + 1) */
#define OFF2(i) (-(int64_t)p1[(i) + 1] + 4 * (int64_t)p2[(i) + 1]) /* (i, i + 2) */
    for (t = 0; t < T; ++t) {
        int64_t v = 4 * (int64_t)p0[t] * m0[t] - 8 * (int64_t)p2[t] * m2[t];
        if (t + 1 < T) v += -2 * (int64_t)p1[t + 1] * m1[t + 1] + 4 * (int64_t)p2[t + 1] * m2[t + 1];
        if (t >= 1) v += 2 * (int64_t)p1[t - 1] * m1[t - 1] + 4 * (int64_t)p2[t - 1] * m2[t - 1];
        r[t] = v;
        l1[t] = 0;
        l2[t] = 0;
    }
    for (t = 0; t < T; ++t) {
        int64_t a = DIAG(t);
        if (t >= 1) a -= shift_round(l1[t] * l1[t] * d[t - 1], 32);
        if (t >= 2) a -= shift_round(l2[t] * l2[t] * d[t - 2], 32);
        d[t] = a < 1 ? 1 : a;
        if (t + 2 < T) l2[t + 2] = clamp64(div_round(OFF2(t) * 65536, d[t]), -LMAX, LMAX);
        if (t + 1 < T) {
            int64_t num = OFF1(t);
            if (t >= 1) num -= shift_round(shift_round(l2[t + 1] * l1[t], 16) * d[t - 1], 16);
            l1[t + 1] = clamp64(div_round(num * 65536, d[t]), -LMAX, LMAX);
        }
    }
#undef DIAG
#undef OFF1
#undef OFF2
    for (t = 0; t < T; ++t) {
        int64_t v = r[t];
        if (t >= 1) v -= shift_round(l1[t] * y[t - 1], 16);
        if (t >= 2) v -= shift_round(l2[t] * y[t - 2], 16);
        y[t] = clamp64(v, -YMAX, YMAX);
    }
    for (t = T - 1; t >= 0; --t) {
        int64_t v = div_round(y[t], d[t]);
        if (t + 1 < T) v -= shift_round(l1[t + 1] * out[t + 1], 16);
        if (t + 2 < T) v -= shift_round(l2[t + 2] * out[t + 2], 16);
        out[t] = (int32_t)clamp64(v, -((int64_t)1 << 30), (int64_t)1 << 30);
    }
}

/* ---- the utterance ---- */

static int is_speech(const oo_position *p)
{
    return p->code != 32 && p->code != 0xE7FF && !(p->flags & 0x8000);
}

/* room for n values of size bytes in *p, which holds *have: 0 without memory */
static int room(void **p, int32_t *have, int32_t n, uint32_t size)
{
    void *q;
    if (n <= *have) return 1;
    q = oo_plat_malloc((uint32_t)n * size);
    if (!q) return 0;
    if (*p) oo_plat_free(*p);
    *p = q;
    *have = n;
    return 1;
}

void oo_hmm_free(oo_compact_utterance *u)
{
    OO_COVER("hmm_free");
    if (u->first) oo_plat_free(u->first);
    if (u->count) oo_plat_free(u->count);
    if (u->dur_us) oo_plat_free(u->dur_us);
    if (u->frames) oo_plat_free(u->frames);
    memset(u, 0, sizeof *u);
}

/* A run's track of mel-cepstral coefficient c (in its static's bits + 2)
 * widened about its mean: the natural voice's spread over its own,
 * sharpen 256ths of the way there, at most cap 256ths, never narrowed. */
static void sharpen(const oo_hmm_model *m, int32_t c, int32_t *track, int32_t T)
{
    int64_t sum = 0, sq = 0, mean, var, f;
    int32_t i;
    uint32_t own;
    const int64_t target = (int64_t)rds16(m->spread + 2 * c) * 4; /* in the track's bits */
    if (T < 2 || target <= 0) return;
    for (i = 0; i < T; ++i) sum += track[i];
    mean = div_round(sum, T);
    for (i = 0; i < T; ++i) {
        /* sixteenths, so that the squares and their sum fit */
        const int64_t d = clamp64(shift_round((int64_t)track[i] - mean, 4), -((int64_t)1 << 22), (int64_t)1 << 22);
        sq += d * d;
    }
    var = sq / T;
    {
        uint64_t x = (uint64_t)var, r = 0, bit = (uint64_t)1 << 62;
        while (bit > x) bit >>= 2;
        while (bit) {
            if (x >= r + bit) x -= r + bit, r = (r >> 1) + bit;
            else r >>= 1;
            bit >>= 2;
        }
        own = (uint32_t)r * 16; /* the spread, in the track's bits */
    }
    if (own == 0) return;
    /* the factor, 256ths: 1 + sharpen (target / own - 1), between 1 and cap */
    f = 256 + div_round((int64_t)m->sharpen * (div_round(target * 256, own) - 256), 256);
    f = clamp64(f, 256, m->cap > 256 ? m->cap : 256);
    if (f == 256) return;
    for (i = 0; i < T; ++i)
        track[i] = (int32_t)clamp64(mean + shift_round(((int64_t)track[i] - mean) * f, 8), -((int64_t)1 << 30),
                                    (int64_t)1 << 30);
}

/* the context of position k, a speech position (above): its phoneme, half,
 * neighbours, word boundaries, stress, its phoneme's duration by rule at its
 * speed and the speed (speed[], each position's) */
static void context_of(const oo_position *pos, const int32_t *phon, const int32_t *head, int32_t nph, int32_t np,
                       const int32_t *speed, int32_t k, int32_t ctx[OO_HMM_FIELDS])
{
    const int32_t ph = phon[k], h0 = head[ph], last = h0 + 1 < np && phon[h0 + 1] == ph ? h0 + 1 : h0;
    ctx[0] = pos[k].code;
    ctx[1] = last == h0 ? 2 : k == h0 ? 0 : 1;
    ctx[2] = ph >= 1 ? pos[head[ph - 1]].code : 0;
    ctx[3] = ph + 1 < nph ? pos[head[ph + 1]].code : 0;
    ctx[4] = ph >= 2 ? pos[head[ph - 2]].code : 0;
    ctx[5] = ph + 2 < nph ? pos[head[ph + 2]].code : 0;
    ctx[6] = pos[h0].place == 1;
    ctx[7] = pos[last].place == 3;
    ctx[8] = pos[k].stress;
    ctx[10] = speed[h0];
    ctx[9] = (int32_t)div_round(((int64_t)pos[h0].ratio_num + (last != h0 ? pos[last].ratio_num : 0)) * 100, ctx[10]);
}

/* the time (ms) the time tree gives a half: its phoneme's duration by rule
 * at its speed (ctx[9]) times the leaf's ratio */
static int64_t predict_ms(const oo_hmm_model *m, const int32_t ctx[OO_HMM_FIELDS])
{
    int32_t e;
    const uint32_t mant = oo_hmm_exp2(
        (int32_t)shift_round((int64_t)rds16(m->tree[OO_HMM_TREE_TIME].leaves + 4 * oo_hmm_leaf(m, OO_HMM_TREE_TIME, ctx)) *
                                 OO_HMM_LOG2E_Q16,
                             12),
        &e);
    const int64_t t = (int64_t)ctx[9] * mant; /* times 2^(e - 30) */
    const int64_t ms = e >= 30 ? t * ((int64_t)1 << (e - 30 > 20 ? 20 : e - 30)) : shift_round(t, 30 - e > 62 ? 62 : 30 - e);
    return clamp64(ms, 1, 60000);
}

/* a stream's mean (its value with frac bits) in the static's bits + 2 */
static int32_t to_work(int32_t q, int32_t frac, int32_t frac_static)
{
    const int32_t sh = frac_static + 2 - frac;
    int64_t v = sh >= 0 ? (int64_t)q * ((int64_t)1 << sh) : shift_round(q, -sh);
    return (int32_t)clamp64(v, -((int64_t)1 << 27), (int64_t)1 << 27);
}

int oo_hmm_prepare(oo_synth *s, const oo_hmm_model *m, oo_compact_utterance *u)
{
    oo_position *const pos = s->positions;
    const int32_t ns = m->nstate, dm = m->dm, db = m->db, width = dm + db;
    int32_t np = 2, k, total = 0, longest = 0, run = 0, i;
    int32_t *phon = NULL, *mean = NULL, *speed = NULL, *canon = NULL;
    const uint8_t **leaves = NULL;
    uint16_t *precs = NULL;
    int64_t *work = NULL;
    int32_t *track = NULL;
    int ok = 0;

    OO_COVER("hmm_prepare");
    u->voice = NULL;
    while (np < OO_SYNTH_POSITIONS && pos[np].code != 0xE7FF) ++np;
    {
        void *a = u->first, *b = u->count, *c = u->dur_us;
        int32_t h1 = u->positions_size, h2 = u->positions_size, h3 = u->positions_size;
        if (!room(&a, &h1, np, sizeof(int32_t))) return 0;
        u->first = (int32_t *)a;
        if (!room(&b, &h2, np, sizeof(int32_t))) return 0;
        u->count = (int32_t *)b;
        if (!room(&c, &h3, np, sizeof(int32_t))) return 0;
        u->dur_us = (int32_t *)c;
        u->positions_size = h1 < h2 ? (h1 < h3 ? h1 : h3) : (h2 < h3 ? h2 : h3);
    }
    u->positions = np;
    /* the phonemes: each speech position's phoneme, by its index among them */
    phon = (int32_t *)oo_plat_malloc((uint32_t)np * sizeof(int32_t) * 4);
    if (!phon) return 0;
    speed = phon + 2 * np;
    canon = phon + 3 * np;
    {
        /* each position's speed: the parameters a position carries (a
         * change in the text) last until the next that carries them */
        const int32_t *par = s->params;
        for (k = 0; k < np; ++k) {
            if (k >= 2 && pos[k].mem7C) par = (const int32_t *)pos[k].mem7C;
            speed[k] = (int32_t)clamp64(par ? par[0] : 100, 10, 1000);
        }
    }
    {
        int32_t *const head = phon + np; /* each phoneme's first position */
        int32_t nph = 0;
        for (k = 2; k < np; ++k) {
            phon[k] = -1;
            if (!is_speech(&pos[k])) continue;
            if (k > 2 && is_speech(&pos[k - 1]) && pos[k - 1].code == pos[k].code && phon[k - 1] >= 0 &&
                head[phon[k - 1]] == k - 1) {
                phon[k] = phon[k - 1]; /* the second half */
                continue;
            }
            head[nph] = k;
            phon[k] = nph++;
        }
        /* each half's time: its phoneme's duration by rule times what the
         * time tree gives (the natural voice's), the one part it goes by */
        for (k = 2; k < np; ++k) {
            int32_t ctx[OO_HMM_FIELDS], j;
            int64_t ms;
            canon[k] = 0;
            if (phon[k] < 0) continue;
            context_of(pos, phon, head, nph, np, speed, k, ctx);
            if (ctx[9] <= 0) continue;
            ms = predict_ms(m, ctx);
            /* faster than normal, the half's frames are its time at the
             * normal speed's, gone through in its own: the tracks reach each
             * sound's targets as they do at the normal speed, where made
             * over its fewer frames they could not (their deltas, from the
             * normal speed, smooth them), and it mumbles; as a formant
             * voice goes through each sound whole */
            canon[k] = (int32_t)ms;
            if (ctx[10] > 100) {
                int32_t at100[OO_HMM_FIELDS];
                memcpy(at100, ctx, sizeof at100);
                at100[10] = 100;
                at100[9] = (int32_t)div_round((int64_t)ctx[9] * ctx[10], 100);
                canon[k] = (int32_t)clamp64(predict_ms(m, at100), ms, 60000);
            }
            pos[k].ratio_den = (uint16_t)ms;
            pos[k].parts = 1;
            /* a position going by time ends with the first period past its
             * time, half a period late on average, where the natural
             * voice's times have that in them: it ends half a period (at its
             * target pitch) before */
            {
                const int32_t hz = pos[k].pitch >= 50 && pos[k].pitch <= 600 ? pos[k].pitch : 120;
                pos[k].part[10] = (int32_t)clamp64(ms - div_round(500, hz), 1, 60000);
            }
            for (j = 11; j < 20; ++j) pos[k].part[j] = 0;
        }
        /* each speech position's frames and state leaves */
        for (k = 0; k < np; ++k) {
            u->first[k] = total;
            u->count[k] = 0;
            u->dur_us[k] = k >= 2 ? (int32_t)pos[k].ratio_den * 1000 : 0;
            if (k < 2 || phon[k] < 0) continue;
            u->count[k] = (int32_t)clamp64(div_round((int64_t)(canon[k] > 0 ? canon[k] : pos[k].ratio_den) * 1000, m->frame_us), 1, 100000);
            total += u->count[k];
        }
        leaves = (const uint8_t **)oo_plat_malloc((uint32_t)(total > 0 ? total : 1) * 2 * sizeof(const uint8_t *));
        if (!leaves) goto done;
        for (k = 2; k < np; ++k) {
            int32_t ctx[OO_HMM_FIELDS], d[OO_HMM_MAX_STATES], dm_[OO_HMM_MAX_STATES], dv[OO_HMM_MAX_STATES];
            int64_t sm = 0, sv = 0;
            int32_t n = u->count[k], j, f, st, sum = 0;
            const uint8_t *leaf;
            const int32_t ph = phon[k];
            if (ph < 0) continue;
            context_of(pos, phon, head, nph, np, speed, k, ctx);
            /* the states' frames: the durations' means, moved together by
             * their variances to the position's frames (HTS's rho) */
            leaf = m->tree[OO_HMM_TREE_DUR].leaves + 4 * ns * oo_hmm_leaf(m, OO_HMM_TREE_DUR, ctx);
            for (st = 0; st < ns; ++st) {
                dm_[st] = (int32_t)rd16(leaf + 4 * st);
                dv[st] = (int32_t)rd16(leaf + 4 * st + 2);
                if (dv[st] < 1) dv[st] = 1;
                sm += dm_[st];
                sv += dv[st];
            }
            for (st = 0; st < ns; ++st) {
                const int64_t v = div_round((int64_t)dm_[st] * sv + ((int64_t)n * 256 - sm) * dv[st], 256 * sv);
                d[st] = v < 1 ? 1 : (int32_t)clamp64(v, 1, 100000);
                sum += d[st];
            }
            while (sum > n) { /* too many: the longest gives one, if it can */
                int32_t big = 0;
                for (st = 1; st < ns; ++st)
                    if (d[st] > d[big]) big = st;
                if (d[big] <= 1) break;
                d[big]--, sum--;
            }
            while (sum < n) { /* too few: the state longest on average takes them */
                int32_t big = 0;
                for (st = 1; st < ns; ++st)
                    if (dm_[st] > dm_[big]) big = st;
                d[big] += n - sum;
                sum = n;
            }
            if (n < ns) { /* fewer frames than states: the middle one */
                for (st = 0; st < ns; ++st) d[st] = 0;
                d[ns / 2] = n;
            }
            f = u->first[k];
            for (st = 0; st < ns; ++st) {
                const uint8_t *const lm =
                    m->tree[OO_HMM_TREE_M + st].leaves + (ptrdiff_t)12 * dm * oo_hmm_leaf(m, OO_HMM_TREE_M + st, ctx);
                const uint8_t *const lb =
                    m->tree[OO_HMM_TREE_B + st].leaves + (ptrdiff_t)12 * db * oo_hmm_leaf(m, OO_HMM_TREE_B + st, ctx);
                for (j = 0; j < d[st] && f < u->first[k] + n; ++j, ++f) {
                    leaves[2 * f] = lm;
                    leaves[2 * f + 1] = lb;
                }
            }
            /* the level: the segment's loudest unit, where it starts */
            leaf = m->tree[OO_HMM_TREE_LEVEL].leaves + 4 * oo_hmm_leaf(m, OO_HMM_TREE_LEVEL, ctx);
            {
                const int32_t peak = (int32_t)clamp64(rd16(leaf), 0, 100), at = (int32_t)clamp64(rd16(leaf + 2), 0, 255);
                pos[k].level = oo_hmm_level[peak];
                pos[k].start = (int32_t)((int64_t)at * u->dur_us[k] / 255);
            }
        }
    }
    /* the runs of speech positions between pauses: each one's tracks */
    for (k = 2; k <= np; ++k) {
        if (k < np && u->count[k] > 0) {
            run += u->count[k];
            continue;
        }
        if (run > longest) longest = run;
        run = 0;
    }
    {
        void *f = u->frames;
        int32_t have = u->frames_size;
        if (!room(&f, &have, (total > 0 ? total : 1) * width, sizeof(int16_t))) goto done;
        u->frames = (int16_t *)f;
        u->frames_size = have;
    }
    if (longest > 0) {
        mean = (int32_t *)oo_plat_malloc((uint32_t)longest * 3 * sizeof(int32_t));
        precs = (uint16_t *)oo_plat_malloc((uint32_t)longest * 3 * sizeof(uint16_t));
        work = (int64_t *)oo_plat_malloc((uint32_t)longest * 5 * sizeof(int64_t));
        track = (int32_t *)oo_plat_malloc((uint32_t)longest * sizeof(int32_t));
        if (!mean || !precs || !work || !track) goto done;
    }
    {
        int32_t start = -1, end = 0;
        for (k = 2; k <= np; ++k) {
            if (k < np && u->count[k] > 0) {
                if (start < 0) start = u->first[k];
                end = u->first[k] + u->count[k];
                continue;
            }
            if (start >= 0) {
                const int32_t T = end - start;
                int32_t dim;
                for (dim = 0; dim < width; ++dim) {
                    /* a leaf: 3 D means (statics, deltas, accelerations),
                     * then 3 D precisions */
                    const int in_m = dim < dm;
                    const int32_t c = in_m ? dim : dim - dm, D = in_m ? dm : db;
                    const uint8_t *const frac = in_m ? m->frac_m : m->frac_b;
                    const int32_t fs = (int32_t)rd16(frac + 2 * c);
                    const int32_t *mp[3];
                    const uint16_t *pp[3];
                    int w;
                    for (w = 0; w < 3; ++w) {
                        int32_t *const mw = mean + (ptrdiff_t)w * longest;
                        uint16_t *const pw = precs + (ptrdiff_t)w * longest;
                        const int32_t at = w * D + c, fw = (int32_t)rd16(frac + 2 * at);
                        for (i = 0; i < T; ++i) {
                            const uint8_t *const leaf = leaves[2 * (start + i) + (in_m ? 0 : 1)];
                            mw[i] = to_work(rds16(leaf + 2 * at), fw, fs);
                            pw[i] = (uint16_t)rd16(leaf + 6 * D + 2 * at);
                        }
                        mp[w] = mw;
                        pp[w] = pw;
                    }
                    oo_hmm_mlpg(T, mp, pp, track, work);
                    if (in_m && c > 0 && m->sharpen > 0) sharpen(m, c, track, T);
                    for (i = 0; i < T; ++i)
                        u->frames[(ptrdiff_t)(start + i) * width + dim] =
                            (int16_t)clamp64(shift_round(track[i], 2), -32768, 32767);
                }
            }
            start = -1;
        }
    }
    ok = 1;
done:
    if (phon) oo_plat_free(phon);
    if (leaves) oo_plat_free(leaves);
    if (mean) oo_plat_free(mean);
    if (precs) oo_plat_free(precs);
    if (work) oo_plat_free(work);
    if (track) oo_plat_free(track);
    if (ok) u->voice = s->voice;
    return ok;
}
