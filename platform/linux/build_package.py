"""Make OpenOrpheus's archive for Linux: build/linux-package/OpenOrpheus-Linux.tar.gz.

    pip install ziglang
    python platform/linux/build_package.py

It runs on Windows as on Linux: Zig's C compiler builds the Speech Dispatcher
module and the library for each kind of computer, against the C library of 2018
(glibc 2.28), so that they run on any distribution since then. The archive
holds them with the voices, install.sh and a README (docs/linux.md).

The version is the engine's, OpenOrpheus 1.00. Nothing is installed.
"""
import concurrent.futures as cf
import gzip
import os
import re
import shutil
import subprocess
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'build', 'linux-package')
NAME = 'OpenOrpheus-Linux'
GLIBC = '2.28'
MACHINES = {'x86_64': 'x86_64-linux-gnu', 'aarch64': 'aarch64-linux-gnu', 'i386': 'x86-linux-gnu'}
LAYER = ['platform/linux/files.c', 'platform/linux/linux.c', 'src/engine/globals.c', 'src/engine/openorpheus.c']
MODULE = ['platform/linux/speechd/' + f for f in ('module.c', 'voices.c', 'text.c', 'speaker.c')]
LIBRARY = ['platform/linux/exports.c']
FLAGS = ['-std=c11', '-O2', '-flto', '-fPIC', '-fvisibility=hidden', '-D_FILE_OFFSET_BITS=64', '-Wall', '-Wextra', '-Isrc', '-Iinclude',
         '-Iplatform/linux', '-Iplatform/linux/speechd']

README = """OpenOrpheus for Linux

OpenOrpheus is the Orpheus speech synthesizer rebuilt: {voices} voices in {languages} languages. This is its module for Speech Dispatcher, by which Orca and other programs speak. It needs Speech Dispatcher 0.11 or later, on a 64-bit PC, a 64-bit ARM computer or a 32-bit PC.

To install it for yourself, unpack the archive, open a terminal in the folder, and run:

./install.sh

To install it for everyone who uses the computer:

sudo ./install.sh --system

Then log out and in again, and choose openorpheus as the speech synthesizer in Orca's preferences. To hear it without Orca:

spd-say -o openorpheus Hello

To take it away again, run ./install.sh --uninstall.

Its settings, the library for other programs (in the lib folder of each computer's folder in bin) and everything else are described in docs/linux.md at https://github.com/RetroBunn/OpenOrpheus.
"""


def core_sources():
    """The engine's files, as CMakeLists.txt lists them."""
    with open(os.path.join(ROOT, 'CMakeLists.txt'), encoding='utf-8') as f:
        block = re.search(r'set\(OO_CORE_SOURCES(.*?)\)', f.read(), re.S).group(1)
    return block.split()


def zig(*args):
    r = subprocess.run([sys.executable, '-m', 'ziglang', *args], cwd=ROOT, capture_output=True, text=True)
    said = (r.stdout + r.stderr).strip()
    if r.returncode or said:
        raise SystemExit(f"zig {' '.join(args[:6])} ...:\n{said}")


def build(machine, folder, pool):
    """The module and the library for one kind of computer."""
    cc = ['cc', '-target', f'{MACHINES[machine]}.{GLIBC}']
    objects = os.path.join(OUT, 'obj', machine)
    os.makedirs(objects, exist_ok=True)

    def compile_one(source):
        o = os.path.join(objects, source.replace('/', '_')[:-2] + '.o')
        zig(*cc, *FLAGS, '-c', source, '-o', o)
        return o
    sets = [list(pool.map(compile_one, s)) for s in (core_sources() + LAYER, MODULE, LIBRARY)]
    os.makedirs(os.path.join(folder, 'lib'), exist_ok=True)
    zig(*cc, '-O2', '-flto', '-s', '-o', os.path.join(folder, 'sd_openorpheus'), *sets[0], *sets[1],
        '-lpthread', '-ldl', '-lm')
    zig(*cc, '-O2', '-flto', '-s', '-shared', '-Wl,-z,nodelete', '-Wl,-soname,libopenorpheus.so.1', '-o',
        os.path.join(folder, 'lib', 'libopenorpheus.so.1'), *sets[0], *sets[2], '-lpthread', '-ldl', '-lm')


def main():
    top = os.path.join(OUT, NAME)
    shutil.rmtree(top, ignore_errors=True)
    os.makedirs(top)
    with cf.ThreadPoolExecutor(max_workers=max(2, (os.cpu_count() or 4) // 2)) as pool:
        for machine in MACHINES:
            build(machine, os.path.join(top, 'bin', machine), pool)
            print(f'built for {machine}')
    share = os.path.join(top, 'share', 'openorpheus')
    subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'tools', 'langsrc.py'), 'install',
                    os.path.join(ROOT, 'data'), os.path.join(ROOT, 'languages'), share], check=True)
    languages = os.listdir(os.path.join(share, 'Language'))
    voices = sum(f.lower().endswith('.vcx') for _, _, files in os.walk(share) for f in files)
    with open(os.path.join(top, 'README.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(README.format(voices=voices, languages=len(languages)))
    for source, name in (('platform/linux/install.sh', 'install.sh'), ('LICENSE', 'LICENSE'), ('NOTICE', 'NOTICE'),
                         ('LICENSE', 'share/openorpheus/LICENSE'),
                         ('NOTICE', 'share/openorpheus/NOTICE-OpenOrpheus.txt'),
                         ('include/openorpheus/openorpheus.h', 'include/openorpheus/openorpheus.h')):
        os.makedirs(os.path.dirname(os.path.join(top, name)), exist_ok=True)
        with open(os.path.join(ROOT, source), 'rb') as f, open(os.path.join(top, name), 'wb') as g:
            g.write(f.read().replace(b'\r\n', b'\n'))

    # Windows keeps no permissions: the programs' are set here, and every file is root's.
    def entry(t):
        t.uid = t.gid = 0
        t.uname = t.gname = 'root'
        t.mode = 0o755 if t.isdir() or os.path.basename(t.name) in ('install.sh', 'sd_openorpheus') else 0o644
        return t
    archive = os.path.join(OUT, NAME + '.tar.gz')
    with open(archive, 'wb') as raw, gzip.GzipFile('', 'wb', 9, raw) as z, tarfile.open(None, 'w', z) as t:
        t.add(top, NAME, filter=entry)
    print(f'{archive}: {os.path.getsize(archive) / 1e6:.1f} MB, {voices} voices in {len(languages)} languages')


if __name__ == '__main__':
    main()
