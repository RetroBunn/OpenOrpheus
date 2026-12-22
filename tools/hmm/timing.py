"""A compact voice's timing, learnt from its natural voice (tools/hmm/voice.py).

    python tools/hmm/timing.py collect HARNESS DLL UID SENTENCES OUT.tsv [--speeds 70,100,200,350] [--workers 14] [--clauses N]

A natural voice does not speak a phoneme for its duration by rule: the
recording its unit search chooses decides, with the rule (each half's
position ends when its units run out, or its rule's share of the time does).
A compact voice has no recordings, so it learns how long the natural voice
speaks each half of a phoneme, from the phoneme's duration by rule, its
context and its word's stress: collect speaks the sentences with the natural
voice through the harness (each clause by itself, so that TTSGetUnits, which
takes the first utterance, has all of it) and writes, for each position,
the speed, the clause, its index, phoneme, class flags, place in its word,
stress, its share of the rule's time (ratio_num, kept) and the time it was
spoken (ratio_den, which the engine writes when the position is over).

train (called by voice.py) grows a tree over the log of each half's spoken
time over its phoneme's duration by rule at its speed (the shares, which do
not change with the speed, times 100 / speed), with the models' questions
and more: the word's stress, the duration by rule and the speed below a
threshold. Each leaf keeps the log of its halves' mean ratio, so that the
voice's times add up to the natural voice's.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import training  # noqa: E402

FIELDS = ('cur', 'half', 'prev', 'next', 'prev2', 'next2', 'wb_before', 'wb_after', 'stress', 'rule', 'speed')
RULE_STEPS = (10, 15, 20, 30, 40, 50, 60, 70, 80, 90, 100, 120, 140, 160, 200, 250, 300, 400)
SPEED_STEPS = (60, 80, 90, 110, 130, 160, 200, 250, 300)


def clauses(sentence):
    """A sentence's clauses, each ended as a statement."""
    out = []
    for part in re.split(r'[,;:]\s*', sentence):
        part = part.strip().rstrip('.!?').strip()
        if len(part.split()) >= 2:
            out.append(part + '.')
    return out


def records(path):
    """TTSGetUnits' positions from the harness's .ttp.txt."""
    out = []
    for ln in open(path, encoding='utf-8-sig'):
        if not ln.startswith('unit '):
            continue
        b = bytes.fromhex(''.join(h.replace('--', '00') for h in ln.split(':', 1)[1].split()))
        code, flags = struct.unpack_from('<HH', b, 2)
        num, = struct.unpack_from('<H', b, 0x08)
        stress, = struct.unpack_from('<H', b, 0x0A)
        place, = struct.unpack_from('<H', b, 0x0E)
        den, = struct.unpack_from('<H', b, 0x18)
        out.append((code, flags, place, stress, num, den))
    return out


def collect(harness, dll, uid, sentences, out, speeds=(70, 100, 200, 350), workers=14, limit=None):
    """Each clause's positions, written to out as they come; a clause out has is not spoken
    again, so that a collection stopped goes on where it was."""
    texts = []
    for s in open(sentences, encoding='utf-8').read().split('\n'):
        texts += clauses(s)
    texts = texts[:limit] if limit else texts
    have = set()
    if os.path.exists(out):
        for ln in open(out, encoding='utf-8').read().split('\n')[1:]:
            if ln:
                f = ln.split('\t')
                have.add((int(f[0]), int(f[1])))
    else:
        with open(out, 'w', encoding='utf-8', newline='\n') as f:
            f.write('speed\tclause\tpos\tcode\tflags\tplace\tstress\tnum\tden\n')
    jobs = [(sp, i, t) for sp in speeds for i, t in enumerate(texts) if (sp, i) not in have]
    lock = threading.Lock()
    tmp = tempfile.mkdtemp(prefix='oo_timing_')
    done = [0]

    def run(job):
        sp, i, t = job
        wav = os.path.join(tmp, f'{sp}_{i}.wav')
        r = subprocess.run([harness, '--dll', dll, '--voice-uid', uid, '--param', f'0={sp}', '--text', t, '--out', wav,
                            '--ttp'], capture_output=True, timeout=300)
        rec = records(wav + '.ttp.txt') if r.returncode == 0 and os.path.exists(wav + '.ttp.txt') else None
        for f in (wav, wav + '.ttp.txt', wav + '.txt'):
            if os.path.exists(f):
                os.remove(f)
        with lock:
            if rec:
                with open(out, 'a', encoding='utf-8', newline='\n') as f:
                    for k, x in enumerate(rec):
                        f.write(f'{sp}\t{i}\t{k}\t' + '\t'.join(str(v) for v in x) + '\n')
            done[0] += 1
            if done[0] % 1000 == 0:
                print(f'{done[0]} of {len(jobs)}', flush=True)
    with ThreadPoolExecutor(workers) as ex:
        list(ex.map(run, jobs))
    if not os.listdir(tmp):
        os.rmdir(tmp)
    print(f'{out}: {len(texts)} clauses at {len(speeds)} speeds ({len(have)} spoken before)')


def samples(tsv):
    """Each half's context (FIELDS) and the log of its spoken time over its phoneme's rule duration."""
    by = {}
    for ln in open(tsv, encoding='utf-8').read().split('\n')[1:]:
        if not ln:
            continue
        sp, i, k, code, flags, place, stress, num, den = map(int, ln.split('\t'))
        by.setdefault((sp, i), []).append((code, flags, place, stress, num, den))
    ctxs, ys = [], []
    for (sp, _), recs in by.items():
        speech = [k for k, r in enumerate(recs) if r[0] not in (0xE7FF, 32) and not r[1] & 0x8000]
        phon = []
        j = 0
        while j < len(speech):
            k = speech[j]
            grp = [k]
            if j + 1 < len(speech) and speech[j + 1] == k + 1 and recs[k + 1][0] == recs[k][0]:
                grp.append(k + 1)
            phon.append(grp)
            j += len(grp)
        for p, grp in enumerate(phon):
            code = lambda q: recs[phon[q][0]][0] if 0 <= q < len(phon) else 0
            rule = round(sum(recs[k][4] for k in grp) * 100 / sp)
            wbb, wba = int(recs[grp[0]][2] == 1), int(recs[grp[-1]][2] == 3)
            for h, k in enumerate(grp):
                den = recs[k][5]
                if rule <= 0 or den <= 0:
                    continue
                ctxs.append((recs[k][0], h if len(grp) == 2 else 2, code(p - 1), code(p + 1), code(p - 2), code(p + 2),
                             wbb, wba, recs[k][3], rule, sp))
                ys.append(np.log(den / rule))
    return ctxs, np.array(ys)


def train(tsvs, qs, flags):
    """The time tree: (nodes, leaves, leaf_of) as training.grow gives them, and the questions
    with its own added at the end: (field, 'eq', stress) and (field, 'lt', rule ms)."""
    ctxs, ys = [], []
    for t in tsvs:
        c, y = samples(t)
        ctxs += c
        ys.append(y)
    y = np.concatenate(ys)
    stresses = sorted(set(c[8] for c in ctxs))
    extra = [(8, 'eq', s) for s in stresses] + [(9, 'lt', v) for v in RULE_STEPS] + [(10, 'lt', v) for v in SPEED_STEPS]
    allq = list(qs) + extra
    ctx_list = sorted(set(ctxs))
    cid = {c: k for k, c in enumerate(ctx_list)}
    ci = np.array([cid[c] for c in ctxs])
    A = training.answer([q if q[1] != 'lt' else (q[0], 'eq', -1) for q in allq], ctx_list, flags)
    for j, (f, kind, v) in enumerate(allq):
        if kind == 'lt':
            A[:, j] = np.array([c[f] < v for c in ctx_list])
    C = len(ctx_list)
    N = np.bincount(ci, minlength=C).astype(np.float64)
    S1 = np.zeros((C, 1))
    S2 = np.zeros((C, 1))
    np.add.at(S1, ci, y[:, None])
    np.add.at(S2, ci, (y * y)[:, None])
    keep = training.MIN_OCC
    training.MIN_OCC = 30
    tree = training.grow(N, S1, S2, A, np.array([1e-4]), len(y))
    training.MIN_OCC = keep
    # each leaf: the log of its halves' mean ratio
    leaf_of = tree[2][ci]
    for lf in range(len(tree[1])):
        m = leaf_of == lf
        if m.any():
            tree[1][lf] = (np.array([np.log(np.exp(y[m]).mean())]),) + tuple(tree[1][lf][1:])
    pred = np.array([tree[1][tree[2][c]][0][0] for c in ci])
    print(f'timing: {len(y)} halves, {len(tree[1])} leaves; spoken over the prediction: '
          f'x{np.exp(np.std(y - pred)):.2f} (over half the rule: x{np.exp(np.std(y - np.log(0.5))):.2f})')
    return tree, allq


def main():
    if len(sys.argv) >= 7 and sys.argv[1] == 'collect':
        speeds, workers, limit = (70, 100, 200, 350), 14, None
        rest = sys.argv[7:]
        for k in range(0, len(rest) - 1, 2):
            if rest[k] == '--speeds':
                speeds = tuple(int(v) for v in rest[k + 1].split(','))
            elif rest[k] == '--workers':
                workers = int(rest[k + 1])
            elif rest[k] == '--clauses':
                limit = int(rest[k + 1])
        collect(*sys.argv[2:7], speeds=speeds, workers=workers, limit=limit)
        return 0
    print(__doc__)
    return 1


if __name__ == '__main__':
    sys.exit(main())
