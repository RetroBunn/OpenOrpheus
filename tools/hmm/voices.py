"""The five compact voices: how each is made, with its settings.

    python tools/hmm/voices.py collect NAME|all WORK
    python tools/hmm/voices.py make NAME|all WORK
    python tools/hmm/voices.py calibrate NAME WORK

WORK keeps each voice's timing (NAME.tsv) and work folder. collect has the
natural voice speak its sentences for the timing (tools/hmm/timing.py; from a
copy of the x64 build's DLL and harness in WORK, so that the build can link
meanwhile); make writes data/Language/NNNNN/<voice>Compact.vcx with the
voice's settings below (tools/hmm/voice.py). calibrate measures a voice
against its natural voice through the engine (the x64 build's, from a copy
in WORK), for its level share and gain:

- level: how much of the natural voices' scaling of a period the responses
  take (hmm.h). A response's peak is lower for its energy than speech's where
  it holds more noise, so the whole of it turns a voice's breathy noise up,
  and none of it leaves the others darker than their natural voices: the
  share at which the voiced sounds' 4 to 11 kHz match the natural voice's,
  against its 1 to 2 kHz, from the shares 0, 0.5 and 1;
- gain: at that share, what makes the voice as loud as its natural voice
  (whose recordings may be quieter than its levels).

Each over eight sentences from the end of its sentence list, which the
timing does not take. Needs what voice.py needs.
"""
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BUILD = os.path.join(ROOT, 'build', 'x64')
HARNESS = os.path.join(BUILD, 'tools', 'harness', 'Release', 'orpheus_harness.exe')
DLL = os.path.join(BUILD, 'Release', 'OpenOrpheus.dll')

SPEEDS = '70,100,150,200,250,350,500'
# name: (language, natural voice, formant voice, natural uid, sentences, clauses timed, level share, gain dB)
VOICES = {  # level and gain from calibrate (2026-12-21, with the trees split first by phoneme)
    'brad': ('00001', 'Brad', 'Synth', '0x00011000', 'sentences.txt', None, 0.64, 0.7),
    'lucy': ('00001', 'Lucy', 'Synth', '0x00011001', 'sentences.txt', 1500, 0.0, 0.6),
    'alan': ('00044', 'Alan', 'synth', '0x002c1000', 'sentences.txt', 1500, 0.47, 0.7),
    'carol': ('00044', 'Carol', 'synth', '0x002c1001', 'sentences.txt', 1500, 0.11, 1.2),
    'anders': ('00046', 'anders', 'synth', '0x002e1000', 'sentences_sv.txt', 1500, 0.0, 5.6),
}


def compact_uid(uid):
    u = int(uid, 16)
    return f'0x{(u & 0xFFFF0000) | 0x3000 | (u & 0xFFF):08x}'


def engine_copy(work):
    """A copy of the x64 build's DLL, harness and voices in work: (dll, harness)."""
    to = os.path.join(work, 'engine')
    if os.path.exists(to):
        shutil.rmtree(to)
    shutil.copytree(os.path.join(BUILD, 'Release', 'Language'), os.path.join(to, 'Language'))
    shutil.copy2(DLL, to)
    shutil.copy2(HARNESS, to)
    return os.path.join(to, 'OpenOrpheus.dll'), os.path.join(to, 'orpheus_harness.exe')


def collect(name, work):
    lang, natural, formant, uid, sentences, clauses, level, gain = VOICES[name]
    dll, harness = engine_copy(work)
    cmd = [sys.executable, os.path.join(HERE, 'timing.py'), 'collect', harness, dll, uid, os.path.join(HERE, sentences),
           os.path.join(work, name + '.tsv'), '--speeds', SPEEDS]
    if clauses:
        cmd += ['--clauses', str(clauses)]
    subprocess.run(cmd, check=True)


def make(name, work, out=None, level=None, gain=None, reuse=False):
    lang, natural, formant, uid, sentences, clauses, lv, gn = VOICES[name]
    data = os.path.join(ROOT, 'data', 'Language', lang)
    out = out or os.path.join(data, natural + 'Compact.vcx')
    cmd = [sys.executable, os.path.join(HERE, 'voice.py'), os.path.join(data, natural + '.vcx'),
           os.path.join(ROOT, 'languages', lang, 'chars.txt'), os.path.join(data, formant + '.vcx'), out,
           '--timing', os.path.join(work, name + '.tsv'), '--work', os.path.join(work, 'work_' + name),
           '--level', str(lv if level is None else level), '--gain', str(gn if gain is None else gain)]
    if reuse:
        cmd.append('--reuse')
    subprocess.run(cmd, check=True)


def measure(harness, dll, uid, texts, folder, tag):
    """The voice's spoken texts' voiced spectrum (its frames' power) and RMS."""
    import wave
    import pyworld
    spec, sq, n = 0, 0.0, 0
    for i, t in enumerate(texts):
        wav = os.path.join(folder, f'{tag}_{i}.wav')
        subprocess.run([harness, '--dll', dll, '--voice-uid', uid, '--param', '0=100', '--text', t, '--out', wav],
                       check=True, capture_output=True)
        w = wave.open(wav)
        x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float)
        w.close()
        sq += (x ** 2).sum()
        n += len(x)
        f0, _ = pyworld.harvest(x, 22050, f0_floor=60, f0_ceil=400, frame_period=5.0)
        for k in range(0, len(x) - 1024, 512):
            q = x[k:k + 1024]
            mid = int((k + 512) / 110.25)
            if np.sqrt((q ** 2).mean()) >= 300 and mid < len(f0) and f0[mid] > 0:
                spec = spec + np.abs(np.fft.rfft(q * np.hanning(1024))) ** 2
    return spec, 10 * np.log10(sq / max(n, 1))


def calibrate(name, work):
    lang, natural, formant, uid, sentences, clauses, lv, gn = VOICES[name]
    texts = [s for s in open(os.path.join(HERE, sentences), encoding='utf-8').read().split('\n') if s][-8:]
    dll, harness = engine_copy(work)
    target = os.path.join(os.path.dirname(dll), 'Language', lang, natural + 'Compact.vcx')
    folder = tempfile.mkdtemp(prefix='oo_calibrate_')
    f = np.fft.rfftfreq(1024, 1 / 22050)
    lvl = lambda s, lo, hi: 10 * np.log10(s[(f >= lo) & (f < hi)].mean())
    tilt = lambda s: np.mean([lvl(s, lo, hi) - lvl(s, 1000, 2000) for lo, hi in ((4000, 6000), (6000, 11025))])
    nat, nat_db = measure(harness, dll, uid, texts, folder, 'natural')
    err, loud = {}, {}
    for share in (0.0, 0.5, 1.0):
        make(name, work, out=target, level=share, gain=0.0, reuse=True)
        s, db = measure(harness, dll, compact_uid(uid), texts, folder, f'share{share}')
        err[share], loud[share] = tilt(s) - tilt(nat), db - nat_db
        print(f'{name}: share {share}: voiced 4 to 11 kHz {err[share]:+.1f} dB against the natural voice, level {loud[share]:+.1f} dB')
    # where the error crosses 0, between the shares measured
    share = 0.0 if err[0.0] >= 0 else 1.0
    for a, b in ((0.0, 0.5), (0.5, 1.0)):
        if err[a] < 0 <= err[b]:
            share = a + (b - a) * (-err[a]) / (err[b] - err[a])
            break
    share = round(share, 2)
    make(name, work, out=target, level=share, gain=0.0, reuse=True)
    _, db = measure(harness, dll, compact_uid(uid), texts, folder, 'chosen')
    print(f'{name}: level share {share}, gain {-(db - nat_db):+.1f} dB')
    shutil.rmtree(folder, ignore_errors=True)


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in ('collect', 'make', 'calibrate'):
        print(__doc__)
        return 1
    names = list(VOICES) if sys.argv[2] == 'all' else [sys.argv[2]]
    work = os.path.abspath(sys.argv[3])
    os.makedirs(work, exist_ok=True)
    for name in names:
        {'collect': collect, 'make': make, 'calibrate': calibrate}[sys.argv[1]](name, work)
    return 0


if __name__ == '__main__':
    sys.exit(main())
