"""Packages OpenOrpheus as an NVDA add-on (.nvda-addon): the driver in
platform/nvda/addon, the 64-bit OpenOrpheus.dll beside it, and the engine's
data beside that (data/, with its compact voices, each language's rule file
built from languages/).

    cmake --preset x64 && cmake --build --preset x64-release
    python platform/nvda/build_addon.py [--out build/nvda]

NVDA 2026.1 and later is a 64-bit program, so the add-on carries the 64-bit
engine (docs/nvda.md).
"""
import argparse
import os
import shutil
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import langsrc  # noqa: E402

ADDON = os.path.join(ROOT, 'platform', 'nvda', 'addon')
DRIVER = os.path.join('synthDrivers', 'openorpheus')


def manifest_version():
    """The add-on's name and version, from its manifest."""
    values = {}
    with open(os.path.join(ADDON, 'manifest.ini'), encoding='utf-8') as f:
        for line in f:
            key, sep, value = line.partition('=')
            if sep and key.strip() in ('name', 'version'):
                values[key.strip()] = value.strip()
    return values['name'], values['version']


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--dll', default=os.path.join(ROOT, 'build', 'x64', 'Release', 'OpenOrpheus.dll'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'nvda'))
    args = ap.parse_args()
    if not os.path.isfile(args.dll):
        raise SystemExit(f'{args.dll} is missing: build the x64 preset first')
    name, version = manifest_version()
    stage = os.path.join(args.out, 'stage')
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    shutil.copytree(ADDON, stage, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    driver = os.path.join(stage, DRIVER)
    shutil.copy2(args.dll, os.path.join(driver, 'OpenOrpheus.dll'))
    langsrc.install(os.path.join(ROOT, 'data'), os.path.join(ROOT, 'languages'), driver)
    # the configuration program and its exceptions editor, 64-bit as the engine
    # (the Tools menu's item, globalPlugins/openorpheus.py)
    for f in ('OpenOConfig.exe', 'OpenOExn.dll'):
        built_file = os.path.join(os.path.dirname(args.dll), f)
        if not os.path.isfile(built_file):
            raise SystemExit(f'{built_file} is missing: build the x64 preset first')
        shutil.copy2(built_file, os.path.join(driver, f))
    # OpenOrpheus's licence and notice, beside the data's (NOTICE, from data/)
    shutil.copy2(os.path.join(ROOT, 'LICENSE'), os.path.join(driver, 'LICENSE.txt'))
    shutil.copy2(os.path.join(ROOT, 'NOTICE'), os.path.join(driver, 'NOTICE-OpenOrpheus.txt'))
    package = os.path.join(args.out, f'{name}-{version}.nvda-addon')
    with zipfile.ZipFile(package, 'w', zipfile.ZIP_DEFLATED) as z:
        for folder, dirs, files in os.walk(stage):
            dirs.sort()
            for f in sorted(files):
                path = os.path.join(folder, f)
                z.write(path, os.path.relpath(path, stage))
    print(f'wrote {package} ({os.path.getsize(package) // 1024} KB)')


if __name__ == '__main__':
    main()
