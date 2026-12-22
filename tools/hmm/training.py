"""Context-dependent HMMs for one voice, from analysis.py's features (tools/hmm/voice.py).

    python tools/hmm/training.py IN.npz OUT.pkl [passes]

Each half-phoneme segment is three states, left to right. A state's output
is a diagonal Gaussian over the mel-cepstrum with its deltas (one stream)
and over the band aperiodicities and voicing with their deltas (another);
its duration in frames is a Gaussian too. The states' Gaussians are tied by
decision trees, one per state and stream, grown by the MDL criterion over
questions on the phoneme, its half, its neighbours (two each side), their
class flags and the word boundaries. The first pass splits each segment
evenly into its states; later passes align them by Viterbi with the
models of the pass before.
"""
import collections, sys, pickle, time
import numpy as np

NSTATE = 3
FLAG_BITS = [0x8000, 0x4000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010]
MIN_OCC = 20
MDL = 1.0


def deltas(x):
    p = np.pad(x, ((1, 1), (0, 0)), mode='edge')
    d1 = 0.5 * (p[2:] - p[:-2])
    d2 = p[2:] - 2 * p[1:-1] + p[:-2]
    return np.concatenate([x, d1, d2], axis=1)


def contexts(seg_code, seg_half, seg_lo):
    """Each segment's context: (cur, half, prev, next, prev2, next2, wb_before, wb_after),
    the neighbours phonemes (pairs of segments), a space a word boundary."""
    n = len(seg_code)
    phon = []          # (code, [segments], wb_before)
    wb = True
    i = 0
    while i < n:
        c = seg_code[i]
        if c == 32 or seg_lo[i] < 0:
            wb = True
            i += 1
            continue
        segs = [i]
        if i + 1 < n and seg_code[i + 1] == c and seg_half[i + 1] == 1 and seg_half[i] == 0:
            segs.append(i + 1)
        phon.append((c, segs, wb))
        wb = False
        i = segs[-1] + 1
    ctx = {}
    for k, (c, segs, wbb) in enumerate(phon):
        prev = phon[k - 1][0] if k > 0 else 0
        prev2 = phon[k - 2][0] if k > 1 else 0
        nxt = phon[k + 1][0] if k + 1 < len(phon) else 0
        nxt2 = phon[k + 2][0] if k + 2 < len(phon) else 0
        wba = phon[k + 1][2] if k + 1 < len(phon) else True
        for h, s in enumerate(segs):
            ctx[s] = (int(c), h if len(segs) == 2 else 2, int(prev), int(nxt), int(prev2), int(nxt2), int(wbb), int(wba))
    return ctx


def make_questions(codes, flags):
    """Questions: (field, kind, value). kind 'id' code ==, 'fl' flags & value, 'eq' field == value."""
    qs = []
    for f in (0, 2, 3, 4, 5):
        for c in codes:
            qs.append((f, 'id', c))
        for b in FLAG_BITS:
            qs.append((f, 'fl', b))
        if f != 0:
            qs.append((f, 'id', 0))
    qs += [(1, 'eq', 0), (1, 'eq', 1), (1, 'eq', 2), (6, 'eq', 1), (7, 'eq', 1)]
    return qs


def answer(qs, ctx_list, flags):
    A = np.zeros((len(ctx_list), len(qs)), dtype=bool)
    for j, (f, kind, v) in enumerate(qs):
        col = np.array([c[f] for c in ctx_list])
        if kind == 'id' or kind == 'eq':
            A[:, j] = col == v
        else:
            A[:, j] = np.array([(flags.get(int(x), 0) & v) != 0 for x in col])
    return A


def loglik(N, S1, S2, floor):
    N = np.maximum(N, 1e-9)
    var = np.maximum(S2 / N[..., None] - (S1 / N[..., None]) ** 2, floor)
    return -0.5 * N * (S1.shape[-1] * (1 + np.log(2 * np.pi)) + np.log(var).sum(axis=-1))


def grow(N, S1, S2, A, floor, total, forced=()):
    """A tree over the contexts with occupancy N and sums S1, S2; A[c, q] the answers.
    Returns (nodes, leaves, leaf_of_context): nodes[k] = ('q', j, yes, no) or ('leaf', id).
    forced: lists of questions which split the contexts first, a list a level, as a
    chain (a context goes to the first question it answers yes, or on to the next):
    the phoneme, then its half, so that every phoneme has its own states, however
    rare it is (a diphthong of a few segments was otherwise tied to the vowels around
    it, and came out as their average). Below them, the MDL criterion."""
    D = S1.shape[1]
    thresh = MDL * D * np.log(total)
    Af = A.astype(np.float64)
    nodes = []
    leaf_of = np.zeros(len(N), dtype=np.int32)
    leaves = []

    def build(idx):
        n, s1, s2 = N[idx].sum(), S1[idx].sum(0), S2[idx].sum(0)
        base = loglik(n, s1, s2, floor)
        Qa = Af[idx]
        ny = Qa.T @ N[idx]
        s1y = Qa.T @ S1[idx]
        s2y = Qa.T @ S2[idx]
        nn, s1n, s2n = n - ny, s1 - s1y, s2 - s2y
        ok = (ny >= MIN_OCC) & (nn >= MIN_OCC)
        if not ok.any():
            return None
        gain = loglik(ny, s1y, s2y, floor) + loglik(nn, s1n, s2n, floor) - base
        gain[~ok] = -np.inf
        j = int(np.argmax(gain))
        if gain[j] < thresh:
            return None
        return j

    def leaf(idx, parent):
        lid = len(leaves)
        n = N[idx].sum()
        if n >= 1:
            s1, s2 = S1[idx].sum(0), S2[idx].sum(0)
            mean = s1 / n
            var = np.maximum(s2 / n - mean ** 2, floor)
        else:  # no frames of its own here: its parent's
            mean, var = parent
        leaves.append((mean, var, n))
        leaf_of[idx] = lid
        nodes.append(('leaf', lid))
        return len(nodes) - 1

    def stats(idx, parent):
        n = N[idx].sum()
        if n < 1:
            return parent
        s1, s2 = S1[idx].sum(0), S2[idx].sum(0)
        mean = s1 / n
        return mean, np.maximum(s2 / n - mean ** 2, floor)

    def rec(idx, level, parent):
        here = stats(idx, parent)
        if level < len(forced):
            return chain(idx, [j for j in forced[level] if A[idx, j].any()], level, here)
        j = build(idx)
        if j is None:
            return leaf(idx, here)
        k = len(nodes)
        nodes.append(None)
        y = rec(idx[A[idx, j]], level, here)
        no = rec(idx[~A[idx, j]], level, here)
        nodes[k] = ('q', j, y, no)
        return k

    def chain(idx, qlist, level, here):
        while qlist and not A[idx, qlist[0]].any():
            qlist = qlist[1:]
        if not qlist:
            return rec(idx, level + 1, here)
        j = qlist[0]
        yes, no = idx[A[idx, j]], idx[~A[idx, j]]
        if len(no) == 0:
            return rec(yes, level + 1, here)
        k = len(nodes)
        nodes.append(None)
        y = rec(yes, level + 1, here)
        n = chain(no, qlist[1:], level, here)
        nodes[k] = ('q', j, y, n)
        return k

    sys.setrecursionlimit(100000)
    whole = np.arange(len(N))
    n0 = max(N.sum(), 1)
    mean0 = S1.sum(0) / n0
    rec(whole, 0, (mean0, np.maximum(S2.sum(0) / n0 - mean0 ** 2, floor)))
    return nodes, leaves, leaf_of


def train(src, out, passes=3):
    z = np.load(src)
    mc, bap, f0 = z['mc'], z['bap'], z['f0']
    seg_of, seg_code, seg_half, seg_lo = z['seg_of'], z['seg_code'], z['seg_half'], z['seg_lo']
    flags = {int(a): int(b) for a, b in z['flags']}
    voiced = (f0 > 0).astype(np.float32)[:, None]
    obs_m = deltas(mc.astype(np.float64))
    obs_b = deltas(np.concatenate([bap, voiced], axis=1).astype(np.float64))
    floor_m = 0.01 * obs_m.var(0)
    floor_b = 0.01 * obs_b.var(0)
    nframes = len(mc)

    ctx = contexts(seg_code, seg_half, seg_lo)
    segs = sorted(ctx)
    # each segment's frames
    order = np.argsort(seg_of, kind='stable')
    so = seg_of[order]
    first = np.searchsorted(so, segs, side='left')
    last = np.searchsorted(so, segs, side='right')
    frames = {s: order[a:b] for s, a, b in zip(segs, first, last)}
    segs = [s for s in segs if len(frames[s]) > 0]
    ctx_list = sorted(set(ctx[s] for s in segs))
    cid = {c: k for k, c in enumerate(ctx_list)}
    seg_cid = np.array([cid[ctx[s]] for s in segs])
    codes = sorted(set(c[0] for c in ctx_list) | set(c[2] for c in ctx_list) | set(c[3] for c in ctx_list))
    codes = [c for c in codes if c != 0]
    qs = make_questions(codes, flags)
    A = answer(qs, ctx_list, flags)
    # the phoneme, most frequent first, then its half
    by_count = collections.Counter(c[0] for c in ctx_list)
    forced = ([qs.index((0, 'id', c)) for c, _ in by_count.most_common()],
              [qs.index((1, 'eq', 0)), qs.index((1, 'eq', 1))])
    print(f'{len(segs)} segments, {len(ctx_list)} contexts, {len(qs)} questions, {nframes} frames')

    # initial alignment: even
    state = np.full(nframes, -1, dtype=np.int8)
    for s in segs:
        fr = frames[s]
        n = len(fr)
        if n >= NSTATE:
            state[fr] = (np.arange(n) * NSTATE) // n
        elif n == 2:
            state[fr] = [0, 2]
        else:
            state[fr] = [1]
    model = None
    C = len(ctx_list)
    for it in range(passes):
        t0 = time.time()
        frame_cid = np.full(nframes, -1, dtype=np.int64)
        for s, c in zip(segs, seg_cid):
            frame_cid[frames[s]] = c
        model = {'qs': qs, 'flags': flags, 'mc': [], 'bap': [], 'nstate': NSTATE}
        for st in range(NSTATE):
            sel = (state == st) & (frame_cid >= 0)
            cc = frame_cid[sel]
            for name, obs, floor in (('mc', obs_m, floor_m), ('bap', obs_b, floor_b)):
                X = obs[sel]
                N = np.bincount(cc, minlength=C).astype(np.float64)
                S1 = np.zeros((C, X.shape[1]))
                S2 = np.zeros((C, X.shape[1]))
                np.add.at(S1, cc, X)
                np.add.at(S2, cc, X * X)
                nodes, leaves, leaf_of = grow(N, S1, S2, A, floor, sel.sum(), forced)
                model[name].append((nodes, leaves, leaf_of))
        # durations: per segment, frames in each state
        dur = np.zeros((len(segs), NSTATE))
        for k, s in enumerate(segs):
            dur[k] = np.bincount(state[frames[s]], minlength=NSTATE)[:NSTATE]
        N = np.bincount(seg_cid, minlength=C).astype(np.float64)
        S1 = np.zeros((C, NSTATE))
        S2 = np.zeros((C, NSTATE))
        np.add.at(S1, seg_cid, dur)
        np.add.at(S2, seg_cid, dur * dur)
        dfloor = np.full(NSTATE, 0.5)
        global MIN_OCC
        keep = MIN_OCC
        MIN_OCC = 10
        model['dur'] = grow(N, S1, S2, A, dfloor, len(segs), forced)
        lv = np.stack([z['seg_peak'][segs].astype(np.float64), z['seg_peak_at'][segs].astype(np.float64)], axis=1)
        S1 = np.zeros((C, 2)); S2 = np.zeros((C, 2))
        np.add.at(S1, seg_cid, lv); np.add.at(S2, seg_cid, lv * lv)
        model['level'] = grow(N, S1, S2, A, np.array([1.0, 0.001]), len(segs), forced)
        MIN_OCC = keep
        nl = [len(model['mc'][st][1]) for st in range(NSTATE)], [len(model['bap'][st][1]) for st in range(NSTATE)], len(model['dur'][1]), len(model['level'][1])
        print(f'pass {it + 1}: leaves mc {nl[0]}, bap {nl[1]}, dur {nl[2]}, level {nl[3]} ({time.time() - t0:.0f} s)')
        if it == passes - 1:
            break
        # realign by Viterbi within each segment
        t0 = time.time()
        total_ll = 0.0
        for k, (s, c) in enumerate(zip(segs, seg_cid)):
            fr = frames[s]
            n = len(fr)
            ll = np.zeros((NSTATE, n))
            for st in range(NSTATE):
                for name, obs in (('mc', obs_m), ('bap', obs_b)):
                    nodes, leaves, leaf_of = model[name][st]
                    mean, var, _ = leaves[leaf_of[c]]
                    x = obs[fr]
                    ll[st] += -0.5 * (((x - mean) ** 2 / var).sum(1) + np.log(2 * np.pi * var).sum())
            dm, dv, _ = model['dur'][1][model['dur'][2][c]]
            cum = np.concatenate([np.zeros((NSTATE, 1)), np.cumsum(ll, axis=1)], axis=1)
            if n < NSTATE:
                continue
            best, arg = -np.inf, None
            a = np.arange(1, n - 1)[:, None]
            b = np.arange(2, n)[None, :]
            valid = b > a
            sc = cum[0, a] + (cum[1, b] - cum[1, a]) + (cum[2, n] - cum[2, b])
            d0, d1, d2 = a, b - a, n - b
            sc = sc - 0.5 * ((d0 - dm[0]) ** 2 / dv[0] + (d1 - dm[1]) ** 2 / dv[1] + (d2 - dm[2]) ** 2 / dv[2])
            sc = np.where(valid, sc, -np.inf)
            i, j = np.unravel_index(int(np.argmax(sc)), sc.shape)
            aa, bb = int(a[i, 0]), int(b[0, j])
            st = np.zeros(n, dtype=np.int8)
            st[aa:bb] = 1
            st[bb:] = 2
            state[fr] = st
            total_ll += sc[i, j]
        print(f'  aligned: log likelihood per frame {total_ll / nframes:.2f} ({time.time() - t0:.0f} s)')
    model['ctx_fields'] = ('cur', 'half', 'prev', 'next', 'prev2', 'next2', 'wb_before', 'wb_after')
    model['dims'] = (mc.shape[1], bap.shape[1] + 1)
    model['state'] = state
    model['seg_ctx'] = {int(s): ctx[s] for s in segs}
    pickle.dump(model, open(out, 'wb'))


if __name__ == '__main__':
    train(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 3)
