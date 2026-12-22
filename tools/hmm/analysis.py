"""A natural voice's recordings as a compact voice's training data (tools/hmm/voice.py).

    python tools/hmm/analysis.py VOICE.vcx UNITS.wav CHARS.txt OUT.npz

UNITS.wav is oo_extract's (the recordings in file order). Every 5 ms: the
spectral envelope as a mel-cepstrum (WORLD's CheapTrick, SPTK's sp2mc), the
aperiodicity in five bands (D4C), voicing; the pitch comes from the units
themselves (a voiced unit, ANLY word 12 above 1, is one period). Each frame
is labelled with its segment: the segments are half-phonemes, two to a
phoneme, a space between words. Each segment's loudest unit (ANLY's word 0)
and where it starts give the level model. CHARS.txt is the language's
chars.txt: its phonemes' class flags, which the models' questions ask.
Needs numpy, pyworld and pysptk (pip install pyworld pysptk; pyworld wants
setuptools below 81, for pkg_resources).
"""
import struct, sys, os
import numpy as np
from concurrent.futures import ProcessPoolExecutor
import warnings
warnings.filterwarnings('ignore')
import pyworld, pysptk

FS = 22050
SHIFT_MS = 5.0
ORDER = 34
ALPHA = 0.455
FFT = 1024
BANDS = [(0, 1000), (1000, 2000), (2000, 4000), (4000, 6000), (6000, 11025)]


def chunks(d):
    base = 0x84
    n = struct.unpack_from('<I', d, base)[0]
    out = {}
    for i in range(n):
        o = base + 4 + 12 * i
        tag = d[o:o + 4].decode('latin-1')
        at, size = struct.unpack_from('<II', d, o + 4)
        out[tag] = (base + at, size)
    return out


def phoneme_flags(chars):
    lines = open(chars, encoding='utf-8').read().split('\n')
    start = next(i for i, ln in enumerate(lines) if ln.startswith('table DFPH'))
    flags = {}
    for ln in lines[start + 1:]:
        if not ln.strip() or ln.startswith('table '):
            break
        sym, _, fl = ln.split()[:3]
        code = int(sym[2:], 16) if sym.startswith('U+') else ord(sym)
        flags[code] = int(fl, 16)
    return flags


def analyse_chunk(job):
    x, f0, t, lo = job
    f0 = f0.astype(np.float64)
    sp = pyworld.cheaptrick(x, f0, t, FS, fft_size=FFT)
    ap = pyworld.d4c(x, f0, t, FS, fft_size=FFT)
    mc = pysptk.sp2mc(sp, order=ORDER, alpha=ALPHA)
    freqs = np.arange(FFT // 2 + 1) * FS / FFT
    bap = np.stack([10 * np.log10(np.clip(ap[:, (freqs >= a) & (freqs < b)].mean(axis=1) ** 2, 1e-6, 1))
                    for a, b in BANDS], axis=1)
    return lo, mc.astype(np.float32), bap.astype(np.float32)


def analyse(vcx, wav, chars, out):
    d = open(vcx, 'rb').read()
    ch = chunks(d)
    at, size = ch['ANLY']
    units = size // 36
    length = np.array([struct.unpack_from('<H', d, at + 36 * u + 0x22)[0] for u in range(units)])
    voiced = np.array([struct.unpack_from('<h', d, at + 36 * u + 2 + 24)[0] > 1 for u in range(units)])
    peak = np.array([struct.unpack_from('<h', d, at + 36 * u)[0] for u in range(units)])
    start = np.concatenate([[0], np.cumsum(length)])
    at, size = ch['FSPC']
    segs = []
    for i in range(size // 56):
        code = struct.unpack_from('<H', d, at + 56 * i)[0]
        first = struct.unpack_from('<i', d, at + 56 * i + 0x2C)[0]
        count = struct.unpack_from('<h', d, at + 56 * i + 0x34)[0]
        segs.append((code, first, count))
    import wave
    w = wave.open(wav)
    assert w.getframerate() == FS, w.getframerate()
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64)
    total = len(x)
    assert start[-1] <= total, (start[-1], total)

    # the pitch at every sample's unit, and the frames' grid
    hop = FS * SHIFT_MS / 1000
    nframes = int(total / hop)
    centre = (np.arange(nframes) * hop).astype(np.int64)
    unit_of = np.searchsorted(start, centre, side='right') - 1
    unit_of = np.clip(unit_of, 0, units - 1)
    f0 = np.where(voiced[unit_of], FS / length[unit_of], 0.0)

    # each frame's segment, and the half-phoneme index (0 or 1) of each segment
    seg_of = np.full(nframes, -1, dtype=np.int32)
    seg_code = np.array([s[0] for s in segs], dtype=np.int32)
    seg_lo = np.full(len(segs), -1, dtype=np.int64)
    seg_hi = np.full(len(segs), -1, dtype=np.int64)
    seg_peak = np.zeros(len(segs), dtype=np.int16)
    seg_peak_at = np.zeros(len(segs), dtype=np.float32)
    for i, (code, first, count) in enumerate(segs):
        if count <= 0 or first < 0:
            continue
        a, b = start[first], start[first + count]
        seg_lo[i], seg_hi[i] = a, b
        k = int(np.argmax(peak[first:first + count]))
        seg_peak[i] = peak[first + k]
        seg_peak_at[i] = (start[first + k] - a) / max(1, b - a)
        fa, fb = int(np.ceil(a / hop)), int(np.ceil(b / hop))
        seg_of[fa:min(fb, nframes)] = i
    half = np.zeros(len(segs), dtype=np.int8)
    i = 0
    while i < len(segs):
        j = i
        while j < len(segs) and segs[j][0] == segs[i][0] and segs[i][0] != 32:
            j += 1
        for k in range(i, j):
            half[k] = (k - i) % 2
        i = max(j, i + 1)

    # analysis in pieces of about 20 s, cut between segments, with a margin
    jobs = []
    piece = 20 * FS
    margin = FFT * 2
    lo = 0
    bounds = sorted(set(int(v) for v in seg_lo if v >= 0))
    while lo < nframes:
        hi_sample = centre[lo] + piece
        k = np.searchsorted(bounds, hi_sample)
        cut = bounds[k] if k < len(bounds) else total
        hi = min(nframes, int(np.ceil(cut / hop)))
        if hi <= lo:
            hi = nframes
        s0 = max(0, centre[lo] - margin)
        s1 = min(total, centre[hi - 1] + margin)
        jobs.append((x[s0:s1].copy(), f0[lo:hi], (centre[lo:hi] - s0) / FS, lo))
        lo = hi
    mc = np.zeros((nframes, ORDER + 1), dtype=np.float32)
    bap = np.zeros((nframes, len(BANDS)), dtype=np.float32)
    with ProcessPoolExecutor(max_workers=max(1, (os.cpu_count() or 2) - 1)) as ex:
        for lo, m, b in ex.map(analyse_chunk, jobs):
            mc[lo:lo + len(m)] = m
            bap[lo:lo + len(b)] = b
    np.savez_compressed(out, mc=mc, bap=bap, f0=f0.astype(np.float32), seg_of=seg_of, seg_code=seg_code,
                        seg_half=half, seg_lo=seg_lo, seg_hi=seg_hi, seg_peak=seg_peak, seg_peak_at=seg_peak_at,
                        flags=np.array(sorted(phoneme_flags(chars).items()), dtype=np.int32))
    vf = (f0 > 0).mean()
    print(f'{os.path.basename(vcx)}: {total / FS / 60:.1f} min, {nframes} frames ({vf:.0%} voiced), '
          f'{len(segs)} segments, {(seg_of >= 0).mean():.1%} of frames labelled; {len(jobs)} pieces')


if __name__ == '__main__':
    analyse(*sys.argv[1:5])
