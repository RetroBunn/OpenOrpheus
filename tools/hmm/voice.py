"""Makes a compact voice from a natural voice: hidden Markov models of its
sounds, which the engine speaks with (src/synth/hmm.h, docs/languages.md).

    python tools/hmm/voice.py NATURAL.vcx CHARS.txt FORMANT.vcx OUT.vcx --timing TSV [--extract OO_EXTRACT] [--work DIR]

NATURAL.vcx the natural voice (data/Language/NNNNN), CHARS.txt its
language's chars.txt (languages/NNNNN), FORMANT.vcx one of the language's
formant voices, whose empty unit tables the compact voice takes: it has no
recordings, so its positions go by time. TSV is the natural voice's timing
(tools/hmm/timing.py collect), which the compact voice learns to speak
each half of a phoneme with. OO_EXTRACT is oo_extract (by
default the x64 build's), which gives the recordings in file order; DIR
keeps the features and models (by default a folder beside OUT).

The voice: the natural voice's chunks, LUNT, LCND, UHDR, FSPC and ANLY the
formant voice's, PCMW the models, its header the natural voice's with
" Compact" after its name, its uid's fourth digit 3 (Brad's 0x00011000
0x00013000), speech units its one method (flags 0x1000, 0x20 and 0x40
cleared) and recording encoding 7. About a minute a voice; needs numpy,
scipy, pyworld and pysptk.
"""
import argparse
import os
import pickle
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))
import analysis  # noqa: E402
import timing  # noqa: E402
import training  # noqa: E402
import v2voices as V  # noqa: E402
import vcx  # noqa: E402

STUBS = ('LUNT', 'LCND', 'UHDR', 'FSPC', 'ANLY')
BAND_HZ = [int((a + b) / 2) for a, b in analysis.BANDS]


def u16(v):
    return struct.pack('<H', int(v) & 0xFFFF)


def fracs(values):
    """Each column's fraction bits: as many as its largest value leaves room for in 16 bits."""
    big = np.abs(values).max(axis=0)
    out = []
    for b in big:
        f = 15
        while f > 0 and b * (1 << f) > 32000:
            f -= 1
        out.append(f)
    return np.array(out)


def spread(feats):
    """The natural voice's spread of each mel-cepstral coefficient over runs of
    1.5 s (300 frames) of its recordings: the root of their mean variance."""
    mc = np.load(feats)['mc'].astype(np.float64)
    n = len(mc) // 300
    runs = mc[:n * 300].reshape(n, 300, -1)
    return np.sqrt(runs.var(axis=1).mean(axis=0))


def tree_bytes(nodes, leaves_data, qs_index):
    """A tree as PCMW has it: its question nodes (children after their parents,
    leaves as -1 - leaf) and its leaves' bytes."""
    inner = [k for k, nd in enumerate(nodes) if nd[0] == 'q']
    number = {k: i for i, k in enumerate(inner)}

    def child(k):
        return -1 - nodes[k][1] if nodes[k][0] == 'leaf' else number[k]

    out = bytearray(u16(len(inner)) + u16(len(leaves_data)))
    for k in inner:
        _, j, yes, no = nodes[k]
        out += u16(qs_index[j]) + u16(child(yes)) + u16(child(no))
    for leaf in leaves_data:
        out += leaf
    return out


def export(model, sharpen=0.0, cap=1.0, level=1.0, gain_db=0.0):
    """The models as PCMW (src/synth/hmm.h)."""
    ns = model['nstate']
    dm, db = model['dims']
    assert ns == 3
    qs = model['qs']
    flags = model['flags']
    # the means' fraction bits, over every state's leaves of each stream
    allm = np.array([lf[0] for st in range(ns) for lf in model['mc'][st][1]])
    allb = np.array([lf[0] for st in range(ns) for lf in model['bap'][st][1]])
    fm, fb = fracs(allm), fracs(allb)
    # the precisions: each coefficient's (static, delta, acceleration, every leaf) up to 65535

    def prec_scale(stream, D):
        pr = np.array([1 / lf[1] for st in range(ns) for lf in model[stream][st][1]])
        top = np.array([pr[:, [c, D + c, 2 * D + c]].max() for c in range(D)])
        return 65535 / top
    sm, sb = prec_scale('mc', dm), prec_scale('bap', db)

    def stream_leaf(lf, frac, scale, D):
        mean, var, _ = lf
        out = bytearray()
        for i in range(3 * D):
            out += struct.pack('<h', int(np.clip(round(mean[i] * (1 << frac[i])), -32768, 32767)))
        for i in range(3 * D):
            out += u16(np.clip(round(scale[i % D] / var[i]), 1, 65535))
        return bytes(out)
    out = bytearray(b'HMM\x01')
    out += u16(ns) + u16(dm) + u16(len(analysis.BANDS)) + u16(db) + u16(int(analysis.SHIFT_MS * 1000))
    out += u16(round(analysis.ALPHA * 32768)) + u16(len(flags)) + u16(len(qs))
    out += u16(round(sharpen * 256)) + u16(round(cap * 256)) + u16(round(level * 256)) + struct.pack('<h', round(gain_db * 256))
    for hz in BAND_HZ:
        out += u16(hz)
    for f in fm:
        out += u16(f)
    for f in fb:
        out += u16(f)
    for c, sd in enumerate(model['spread']):
        out += struct.pack('<h', int(np.clip(round(sd * (1 << fm[c])), 0, 32767)))
    for code in sorted(flags):
        out += u16(code) + u16(flags[code])
    for f, kind, v in qs:
        out += u16(f << 8 | {'id': 0, 'eq': 0, 'fl': 1, 'lt': 2}[kind]) + u16(v)
    qs_index = list(range(len(qs)))
    for st in range(ns):
        nodes, leaves, _ = model['mc'][st]
        out += tree_bytes(nodes, [stream_leaf(lf, fm, sm, dm) for lf in leaves], qs_index)
    for st in range(ns):
        nodes, leaves, _ = model['bap'][st]
        out += tree_bytes(nodes, [stream_leaf(lf, fb, sb, db) for lf in leaves], qs_index)
    nodes, leaves, _ = model['dur']
    out += tree_bytes(nodes, [b''.join(u16(np.clip(round(m * 256), 0, 65535)) + u16(np.clip(round(v * 256), 1, 65535))
                                       for m, v in zip(lf[0], lf[1])) for lf in leaves], qs_index)
    nodes, leaves, _ = model['level']
    out += tree_bytes(nodes, [u16(np.clip(round(lf[0][0]), 0, 100)) + u16(round(np.clip(lf[0][1], 0, 1) * 255))
                              for lf in leaves], qs_index)
    nodes, leaves, _ = model['time']
    out += tree_bytes(nodes, [struct.pack('<h', int(np.clip(round(lf[0][0] * 4096), -32768, 32767))) + u16(0)
                              for lf in leaves], qs_index)
    return bytes(out)


def voice_file(natural, formant, pcmw):
    """The compact voice's file (above)."""
    file_header, chunks = V.read_voice(natural)
    _, stubs = V.read_voice(formant)
    stubs = dict(stubs)
    out = []
    for tag, data in chunks:
        if tag in STUBS:
            data = stubs[tag]
        elif tag == 'PCMW':
            data = pcmw
        elif tag == 'VOHI':
            h = bytearray(data)
            name = h[:0x100].decode('utf-16le').split('\0')[0] + ' Compact'
            h[:0x100] = name.encode('utf-16le').ljust(0x100, b'\0')
            struct.pack_into('<H', h, 0x10E, 7)
            flags, = struct.unpack_from('<I', h, 0x110)
            struct.pack_into('<I', h, 0x110, flags & ~(0x1000 | 0x20 | 0x40))
            uid, = struct.unpack_from('<I', h, 0x124)
            struct.pack_into('<I', h, 0x124, (uid & 0xFFFF0000) | 0x3000 | (uid & 0xFFF))
            data = bytes(h)
        out.append([tag, data])
    vohi = next(d for t, d in out if t == 'VOHI')
    for c in out:
        if c[0] == 'CSUM':
            c[1] = struct.pack('<I', vcx.checksum(vohi[:0x128])) + c[1][4:]
    return V.write_voice(file_header, [tuple(c) for c in out])


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('natural')
    ap.add_argument('chars')
    ap.add_argument('formant')
    ap.add_argument('out')
    ap.add_argument('--timing', nargs='+', required=True)
    ap.add_argument('--extract', default=os.path.join(ROOT, 'build', 'x64', 'Release', 'oo_extract.exe'))
    ap.add_argument('--work')
    ap.add_argument('--reuse', action='store_true', help="keep the work folder's recordings, features and models")
    ap.add_argument('--sharpen', type=float, default=0.5)
    ap.add_argument('--cap', type=float, default=1.5)
    ap.add_argument('--level', type=float, default=1.0)
    ap.add_argument('--gain', type=float, default=0.0, help='the voice\'s own gain, dB')
    a = ap.parse_args()
    work = a.work or os.path.splitext(a.out)[0] + '_work'
    os.makedirs(work, exist_ok=True)
    wav = os.path.join(work, 'units.wav')
    feats = os.path.join(work, 'features.npz')
    models = os.path.join(work, 'models.pkl')
    timed = os.path.join(work, 'timed.pkl')
    if not (a.reuse and os.path.exists(timed)):
        subprocess.run([a.extract, a.natural, wav], check=True, stdout=subprocess.DEVNULL)
        analysis.analyse(a.natural, wav, a.chars, feats)
        training.train(feats, models)
        model = pickle.load(open(models, 'rb'))
        model['time'], model['qs'] = timing.train(a.timing, model['qs'], model['flags'])
        pickle.dump(model, open(timed, 'wb'))
    model = pickle.load(open(timed, 'rb'))
    model['spread'] = spread(feats)
    pcmw = export(model, a.sharpen, a.cap, a.level, a.gain)
    data = voice_file(a.natural, a.formant, pcmw)
    with open(a.out, 'wb') as f:
        f.write(data)
    print(f'wrote {a.out}: {len(data) / 1e6:.2f} MB (models {len(pcmw) / 1e6:.2f} MB)')


if __name__ == '__main__':
    main()
