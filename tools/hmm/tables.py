"""Writes src/synth/hmmtab.c: the compact voices' constant tables.

    python tools/hmm/tables.py src/synth/hmmtab.c

The engine computes the compact voices in integers only, so that every
compiler and width gives the same samples; these tables are the few
functions it needs, rounded once here:

- oo_hmm_cos: cos(2 pi i / 4096) in Q30, i from 0 to 4096; the FFT's twiddles
  are every eighth (its 512 points), the responses' phases the rest;
- oo_hmm_exp2_table: 2^(i / 256) in Q30, i from 0 to 256 (the exponential);
- oo_hmm_db_amp, oo_hmm_db_root: 10^(-i / 200) and 10^(-i / 400) in Q15, i
  from 0 to 600: an aperiodicity of -i / 10 dB as an amplitude, and its
  square root;
- oo_hmm_level: a segment's loudest unit (0 to 100, as ANLY gives it) as a
  position's level, 200 times 10^(q / k) with k = 100 / log10(16384 / 200),
  cut to an integer as oo_synth_levels does.
"""
import math
import sys


def rows(values, per=8):
    out = []
    for i in range(0, len(values), per):
        out.append('    ' + ', '.join(str(v) for v in values[i:i + per]) + ',')
    return '\n'.join(out)


def main():
    path = sys.argv[1]
    cos = [round(math.cos(2 * math.pi * i / 4096) * (1 << 30)) for i in range(4097)]
    exp2 = [round(2 ** (i / 256) * (1 << 30)) for i in range(257)]
    db_amp = [round(10 ** (-i / 200) * 32768) for i in range(601)]
    db_root = [round(10 ** (-i / 400) * 32768) for i in range(601)]
    k = 100 / (math.log10(16384) - math.log10(200))
    level = [int(200 * 10 ** (q / k)) for q in range(101)]
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('/*\n * hmmtab.c - the compact voices\' constant tables (src/synth/hmm.h).\n'
                ' * Written by tools/hmm/tables.py: do not edit.\n */\n'
                '#include "synth/hmm.h"\n\n')
        f.write(f'const int32_t oo_hmm_cos[4097] = {{\n{rows(cos)}\n}};\n\n')
        f.write(f'const uint32_t oo_hmm_exp2_table[257] = {{\n{rows(exp2)}\n}};\n\n')
        f.write(f'const int32_t oo_hmm_db_amp[601] = {{\n{rows(db_amp, 12)}\n}};\n\n')
        f.write(f'const int32_t oo_hmm_db_root[601] = {{\n{rows(db_root, 12)}\n}};\n\n')
        f.write(f'const int16_t oo_hmm_level[101] = {{\n{rows(level, 12)}\n}};\n')
    print(f'wrote {path}')


if __name__ == '__main__':
    main()
