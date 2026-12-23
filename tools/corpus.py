"""Run the reference corpus against a TTS DLL and compare results.

    python tools/corpus.py list
    python tools/corpus.py check-chars
    python tools/corpus.py run --dll orig/A3s.dll --out tests/golden [--jobs 4] [--only GLOB]
    python tools/corpus.py run --dll orig/A3s.dll --hybrid build/x86/Release/oo_hybrid.dll --out tests/output/hybrid
    python tools/corpus.py run --dll orig/A3s.dll --out tests/golden --only "param.*volume*" --merge
    python tools/corpus.py compare tests/golden tests/output/ours
    python tools/corpus.py compare tests/reference.tsv tests/output/ours

`run` starts one orpheus_harness process per case (see docs/determinism.md for
why) and writes, per case, <id>.wav, <id>.wav.txt, <id>.wav.ttp.txt and
<id>.input.txt, plus manifest.tsv with hashes of everything that must match.
With --hybrid it also sums the hybrid's counts over all cases into
hybrid_calls.tsv (the total, and how many cases reached each), so that every
decompiled function and branch can be checked for having run, and lists in
hybrid_rare.tsv the cases that reach each mark or patch that 25 cases or fewer
reach.
`compare` takes two output folders or manifests. When both sides have the WAV
files, it reports where the samples start to differ.

Standard library only (Python 3.11+, for tomllib).
"""
import argparse
import concurrent.futures as cf
import fnmatch
import hashlib
import os
import re
import struct
import shutil
import subprocess
import tempfile
import sys
import time
import tomllib
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_CORPUS = os.path.join(ROOT, 'tests', 'corpus', 'corpus.toml')
DEFAULT_HARNESS = os.path.join(ROOT, 'build', 'x86', 'tools', 'harness', 'Release', 'orpheus_harness.exe')
DEFAULT_LANGDIR = os.path.join(ROOT, 'orig', 'Language')
MANIFEST_FIELDS = ['id', 'status', 'rate', 'samples', 'pcm_sha256', 'marks_sha256', 'ttp_sha256']


# ---- corpus expansion -------------------------------------------------------

class Case:
    def __init__(self, cid, uid, text, params, at, mode='speak', methods=None):
        self.id, self.uid, self.text, self.params, self.at = cid, uid, text, params, at
        self.mode = mode  # 'speak' (TTSSpeak) or 'pts' (TTSTTP, then TTSPTS)
        self.methods = methods or {}  # uid -> synthesis method, in a settings folder of the case's own

    @property
    def lang(self):
        return self.uid >> 16


def _param_args(names, table, pos=None):
    out = []
    for name, value in table.items():
        if name not in names:
            raise SystemExit(f"unknown parameter name '{name}'")
        out.append(f"{names[name]}={value}" if pos is None else f"{pos}:{names[name]}={value}")
    return out


def load_corpus(path):
    with open(path, 'rb') as f:
        doc = tomllib.load(f)
    names = doc['params']
    voices = doc['voices']
    defaults = doc.get('defaults', {}).get('params', {})
    cases = []

    def voice_uid(v):
        if v not in voices:
            raise SystemExit(f"unknown voice '{v}'")
        return voices[v]

    def at_args(entries):
        out = []
        for e in entries:
            pos, rest = e.split(':', 1)
            name, value = rest.split('=', 1)
            if name not in names:
                raise SystemExit(f"unknown parameter name '{name}' in '{e}'")
            out.append(f"{int(pos)}:{names[name]}={value}")
        return out

    for g in doc['group']:
        gname = g['name']
        mode = g.get('mode', 'speak')
        if mode not in ('speak', 'pts'):
            raise SystemExit(f"group '{gname}': unknown mode '{mode}'")
        methods = {voice_uid(v): int(m) for v, m in g.get('methods', {}).items()}
        if 'cases' in g:
            for c in g['cases']:
                params = _param_args(names, {**defaults, **c.get('params', {})})
                cases.append(Case(f"{gname}.{c['id']}.{c['voice']}", voice_uid(c['voice']), c['text'],
                                  params, at_args(c.get('at', [])), mode, methods))
        else:
            variants = g.get('variants') or {'': {}}
            for tid, text in g['texts'].items():
                for vid, vparams in variants.items():
                    for v in g['voices']:
                        params = _param_args(names, {**defaults, **vparams})
                        parts = [gname, tid] + ([vid] if vid else []) + [v]
                        cases.append(Case('.'.join(parts), voice_uid(v), text, params, [], mode, methods))
    ids = [c.id for c in cases]
    dups = {i for i in ids if ids.count(i) > 1}
    if dups:
        raise SystemExit(f"duplicate case ids: {sorted(dups)}")
    return cases


# ---- character check ---------------------------------------------------------

def language_chars(langdir, code):
    """Characters in a language's DFTX table (see docs/formats.md)."""
    folder = os.path.join(langdir, f"{code:05d}")
    tts = [f for f in os.listdir(folder) if f.lower() == f"{code:05d}.tts"]
    data = open(os.path.join(folder, tts[0]), 'rb').read()
    count = struct.unpack_from('<I', data, 0x7C)[0]
    for i in range(count):
        tag = data[0x80 + i * 12:0x84 + i * 12]
        off, size = struct.unpack_from('<II', data, 0x84 + i * 12)
        if tag == b'DFTX':
            n = struct.unpack_from('<I', data, off + 4)[0]
            return {chr(struct.unpack_from('<H', data, off + 8 + k * 6)[0]) for k in range(n)}
    raise SystemExit(f"no DFTX in {folder}")


def cmd_check_chars(args):
    cases = load_corpus(args.corpus)
    tables, bad = {}, 0
    for c in cases:
        if c.lang not in tables:
            tables[c.lang] = language_chars(args.language_dir, c.lang)
        missing = sorted({ch for ch in c.text if ch not in tables[c.lang]})
        if missing:
            bad += 1
            print(f"{c.id}: not in language {c.lang}: " + " ".join(f"U+{ord(ch):04X} {ch!r}" for ch in missing))
    print(f"{len(cases)} cases checked, {bad} with characters outside their language's table")
    return 1 if bad and args.strict else 0


# ---- running -----------------------------------------------------------------

def sha256_file_part(path, skip=0):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        f.seek(skip)
        for block in iter(lambda: f.read(1 << 16), b''):
            h.update(block)
    return h.hexdigest()


def read_sidecar(path):
    info, marks = {}, []
    with open(path, encoding='utf-8-sig') as f:
        for line in f:
            line = line.rstrip('\n')
            if line.startswith('mark '):
                marks.append(line)
            elif ': ' in line:
                k, v = line.split(': ', 1)
                info[k] = v
    return info, marks


def summarize(outdir, cid, status):
    """Manifest row for one case from the files the harness wrote."""
    wav = os.path.join(outdir, cid + '.wav')
    row = {'id': cid, 'status': status, 'rate': '-', 'samples': '-', 'pcm_sha256': '-',
           'marks_sha256': '-', 'ttp_sha256': '-'}
    if status not in ('ok', 'stalled') or not os.path.exists(wav):
        return row
    with wave.open(wav) as w:
        row['rate'] = str(w.getframerate())
        row['samples'] = str(w.getnframes())
        pcm = w.readframes(w.getnframes())
    row['pcm_sha256'] = hashlib.sha256(pcm).hexdigest()
    _, marks = read_sidecar(wav + '.txt')
    row['marks_sha256'] = hashlib.sha256('\n'.join(marks).encode()).hexdigest()
    ttp = wav + '.ttp.txt'
    if os.path.exists(ttp):
        row['ttp_sha256'] = hashlib.sha256(open(ttp, 'rb').read()).hexdigest()
    return row


def settings_key(methods):
    return '-'.join(f"{uid:08x}m{m}" for uid, m in sorted(methods.items()))


def prepare_settings(args, methods):
    """A settings folder whose users' voice list gives these voices these
    synthesis methods (synthesis from analysis is 1): the original engine
    writes its lists into a folder of the run's own, then tools/vcn.py sets
    the methods. Each case then starts from a copy of it."""
    import vcn
    folder = os.path.join(args.out, '_settings', settings_key(methods))
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    first = next(iter(sorted(methods)))
    r = subprocess.run([args.harness, '--dll', args.dll, '--voice-uid', f"{first:#010x}", '--text', 'a',
                        '--out', os.path.join(folder, '_.wav'), '--settings-dir', folder],
                       capture_output=True, text=True, timeout=args.timeout)
    # the original keeps its lists under Orpheus, OpenOrpheus.dll under OpenOrpheus, Linux's library under openorpheus
    lists = next((p for p in (os.path.join(folder, name, 'PlusSettings', 'UserVoices.vcn')
                              for name in ('Orpheus', 'OpenOrpheus', 'openorpheus')) if os.path.exists(p)),
                 os.path.join(folder, 'Orpheus', 'PlusSettings', 'UserVoices.vcn'))
    if r.returncode not in (0, 8) or not os.path.exists(lists):
        raise SystemExit(f"cannot prepare the settings for {settings_key(methods)}: {r.stderr.strip()}")
    for name in ('_.wav', '_.wav.txt'):
        if os.path.exists(os.path.join(folder, name)):
            os.remove(os.path.join(folder, name))
    vcn.cmd_set(lists, [str(x) for uid, m in sorted(methods.items()) for x in (uid, 'VCMT', m)])
    return folder


def run_case(args, outdir, c):
    inp = os.path.join(outdir, c.id + '.input.txt')
    with open(inp, 'w', encoding='utf-8', newline='') as f:
        f.write(c.text)
    cmd = [args.harness, '--dll', args.dll, '--voice-uid', f"{c.uid:#010x}", '--text-file', inp,
           '--out', os.path.join(outdir, c.id + '.wav'), '--ttp']
    if c.mode == 'pts':
        cmd.append('--pts')
    for p in c.params:
        cmd += ['--param', p]
    for p in c.at:
        cmd += ['--param-at', p]
    if args.hybrid:
        cmd += ['--hybrid', args.hybrid]
    for r in args.reg or []:
        cmd += ['--reg', r]
    own = None
    if c.methods:  # a copy of the prepared settings, which the engine rewrites as it starts
        own = tempfile.mkdtemp(prefix='oo_settings_')
        shutil.rmtree(own)
        shutil.copytree(args.settings[settings_key(c.methods)], own)
        cmd += ['--settings-dir', own]
    calls = {}
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=args.timeout)
        if r.returncode in (0, 8):
            status = 'ok' if r.returncode == 0 else 'stalled'  # 8: the engine stalled (see harness.cpp)
        else:
            status = f"exit{r.returncode}:" + (r.stderr.strip().splitlines() or ['?'])[-1].replace('\t', ' ')
        calls = hybrid_calls(r.stdout)
    except subprocess.TimeoutExpired:
        status = 'timeout'
    if own:
        shutil.rmtree(own, ignore_errors=True)
    row = summarize(outdir, c.id, status)
    row['_calls'] = calls
    return row


def hybrid_calls(stdout):
    """The counts on the harness's 'hybrid calls: name=N ...' line."""
    for line in stdout.splitlines():
        if line.startswith('hybrid calls: '):
            return {k: int(v) for k, v in (t.split('=', 1) for t in line[len('hybrid calls: '):].split())}
    return {}


def cover_marks():
    """Every OO_COVER("name") in src/, as the hybrid reports it (cover.name)."""
    names = set()
    for d, _, files in os.walk(os.path.join(ROOT, 'src')):
        for fn in files:
            if fn.endswith('.c'):
                with open(os.path.join(d, fn), encoding='utf-8') as f:
                    names.update('cover.' + m for m in re.findall(r'OO_COVER\("([^"]+)"\)', f.read()))
    return names


def write_calls(path, rows):
    """Sum the hybrid counts over all cases. Returns the coverage marks in
    src/ that no case reached. (A patch count of 0 only means that original
    code no longer calls that function; the marks count calls from C too.)"""
    total, cases = {m: 0 for m in cover_marks()}, {}
    for r in rows:
        for k, v in r.get('_calls', {}).items():
            total[k] = total.get(k, 0) + v
            cases[k] = cases.get(k, 0) + (v > 0)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('name\ttotal\tcases\n')
        for k in sorted(total):
            f.write(f"{k}\t{total[k]}\t{cases.get(k, 0)}\n")
    return sorted(k[len('cover.'):] for k in total if k.startswith('cover.') and total[k] == 0)


def write_rare(path, rows, most=25):
    """The cases that reach each mark or patch that few cases reach (at most
    `most`): which inputs exercise a rare branch."""
    reached = {}
    for r in rows:
        for k, v in r.get('_calls', {}).items():
            if v > 0:
                reached.setdefault(k, []).append(r['id'])
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('name\tcases\n')
        for k in sorted(reached):
            if len(reached[k]) <= most:
                f.write(f"{k}\t{' '.join(sorted(reached[k]))}\n")


def write_manifest(path, rows):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(MANIFEST_FIELDS) + '\n')
        for r in sorted(rows, key=lambda r: r['id']):
            f.write('\t'.join(r[k] for k in MANIFEST_FIELDS) + '\n')


def cmd_run(args):
    cases = load_corpus(args.corpus)
    if args.only:
        cases = [c for c in cases if any(fnmatch.fnmatch(c.id, p) for p in args.only)]
    if not os.path.exists(args.harness):
        raise SystemExit(f"harness not found: {args.harness} (build it first)")
    os.makedirs(args.out, exist_ok=True)
    args.settings = {}
    for c in cases:
        if c.methods and settings_key(c.methods) not in args.settings:
            args.settings[settings_key(c.methods)] = prepare_settings(args, c.methods)
    t0 = time.time()
    rows = []
    with cf.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = {ex.submit(run_case, args, args.out, c): c for c in cases}
        for n, fut in enumerate(cf.as_completed(futs), 1):
            row = fut.result()
            rows.append(row)
            if row['status'] not in ('ok', 'stalled'):
                print(f"  {row['id']}: {row['status']}")
            if n % 25 == 0 or n == len(cases):
                print(f"{n}/{len(cases)} done ({time.time() - t0:.0f} s)")
    manifest = os.path.join(args.out, 'manifest.tsv')
    if args.merge and os.path.exists(manifest):
        merged = load_manifest(manifest)
        merged.update({r['id']: r for r in rows})
        write_manifest(manifest, list(merged.values()))
        print(f"merged {len(rows)} cases into {manifest} ({len(merged)} in total)")
    else:
        write_manifest(manifest, rows)
    stalled = sum(r['status'] == 'stalled' for r in rows)
    failed = sum(r['status'] not in ('ok', 'stalled') for r in rows)
    print(f"wrote {os.path.join(args.out, 'manifest.tsv')}: {len(rows)} cases, "
          f"{stalled} stalled (expected engine behaviour), {failed} failed")
    if args.hybrid:
        calls = os.path.join(args.out, 'hybrid_calls.tsv')
        never = write_calls(calls, rows)
        rare = os.path.join(args.out, 'hybrid_rare.tsv')
        write_rare(rare, rows)
        print(f"wrote {calls} and {rare}")
        lost = sum(r.get('_calls', {}).get('cover_lost', 0) > 0 for r in rows)
        if lost:
            print(f"WARNING: in {lost} cases the hybrid's coverage table was full; raise COVER_MAX")
        if never:
            print(f"coverage marks no case reached ({len(never)}): {', '.join(never)}")
    return 0


# ---- comparing ---------------------------------------------------------------

def load_manifest(path):
    if os.path.isdir(path):
        path = os.path.join(path, 'manifest.tsv')
    rows = {}
    with open(path, encoding='utf-8') as f:
        header = f.readline().rstrip('\n').split('\t')
        for line in f:
            r = dict(zip(header, line.rstrip('\n').split('\t')))
            rows[r['id']] = r
    return rows


def wav_samples(path):
    with wave.open(path) as w:
        n = w.getnframes()
        return struct.unpack(f'<{n}h', w.readframes(n))


def describe_pcm_diff(a_dir, b_dir, cid):
    pa, pb = os.path.join(a_dir, cid + '.wav'), os.path.join(b_dir, cid + '.wav')
    if not (os.path.exists(pa) and os.path.exists(pb)):
        return ''
    a, b = wav_samples(pa), wav_samples(pb)
    n = min(len(a), len(b))
    first = next((i for i in range(n) if a[i] != b[i]), None)
    diffs = sum(1 for i in range(n) if a[i] != b[i])
    maxd = max((abs(a[i] - b[i]) for i in range(n)), default=0)
    where = f"first difference at sample {first}" if first is not None else "common part identical"
    return f" ({where}, {diffs} of {n} common samples differ, max |diff| {maxd}, lengths {len(a)} vs {len(b)})"


def cmd_compare(args):
    a, b = load_manifest(args.a), load_manifest(args.b)
    a_dir = args.a if os.path.isdir(args.a) else None
    b_dir = args.b if os.path.isdir(args.b) else None
    only_a, only_b = sorted(set(a) - set(b)), sorted(set(b) - set(a))
    same, differ = 0, []
    for cid in sorted(set(a) & set(b)):
        fields = [k for k in MANIFEST_FIELDS[1:] if a[cid].get(k) != b[cid].get(k)]
        if fields:
            differ.append((cid, fields))
        else:
            same += 1
    for cid, fields in differ:
        extra = describe_pcm_diff(a_dir, b_dir, cid) if a_dir and b_dir and 'pcm_sha256' in fields else ''
        print(f"DIFF {cid}: {', '.join(fields)}{extra}")
    for cid in only_a:
        print(f"only in A: {cid}")
    for cid in only_b:
        print(f"only in B: {cid}")
    print(f"{same} identical, {len(differ)} different, {len(only_a)} only in A, {len(only_b)} only in B")
    return 0 if not differ and not only_a and not only_b else 1


def cmd_list(args):
    cases = load_corpus(args.corpus)
    for c in cases:
        print(f"{c.id}\t{c.uid:#010x}\t{c.text}")
    print(f"{len(cases)} cases", file=sys.stderr)
    return 0


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--corpus', default=DEFAULT_CORPUS)
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('list')
    p = sub.add_parser('check-chars')
    p.add_argument('--language-dir', default=DEFAULT_LANGDIR)
    p.add_argument('--strict', action='store_true')
    p = sub.add_parser('run')
    p.add_argument('--dll', required=True)
    p.add_argument('--out', required=True)
    p.add_argument('--harness', default=DEFAULT_HARNESS)
    p.add_argument('--jobs', type=int, default=4)
    p.add_argument('--timeout', type=int, default=600)
    p.add_argument('--only', action='append', help='glob on case ids; may repeat')
    p.add_argument('--hybrid', help='oo_hybrid.dll: run decompiled functions inside the original')
    p.add_argument('--reg', action='append',
                   help="NAME=VALUE in OpenOrpheus.dll's settings key, for every case (ExactSynthesis=1: "
                        'the original\'s synthesis exactly); may repeat')
    p.add_argument('--merge', action='store_true',
                   help='update the cases run in an existing manifest.tsv instead of replacing it')
    p = sub.add_parser('compare')
    p.add_argument('a')
    p.add_argument('b')
    args = ap.parse_args()
    if args.cmd == 'run':
        args.dll = os.path.abspath(args.dll)
        args.out = os.path.abspath(args.out)
        if args.hybrid:
            args.hybrid = os.path.abspath(args.hybrid)
    return {'list': cmd_list, 'check-chars': cmd_check_chars, 'run': cmd_run, 'compare': cmd_compare}[args.cmd](args)


if __name__ == '__main__':
    sys.exit(main())
