"""Packages OpenOrpheus as an NVDA add-on (.nvda-addon): the driver in
platform/nvda/addon, the 32-bit OpenOrpheus.dll beside it with the configuration
program, the 64-bit one in x64 below them, and the engine's data beside the first (data/, with its compact voices, each language's rule file
built from languages/).

    cmake --preset x86 && cmake --build --preset x86-release
    cmake --preset x64 && cmake --build --preset x64-release
    python platform/nvda/build_addon.py [--out build/nvda]

NVDA is a 64-bit program from 2026.1 and was a 32-bit one before, so the add-on
carries both engines, as the SAPI voices' installer does (docs/nvda.md).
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
    ap.add_argument('--x86', default=os.path.join(ROOT, 'build', 'x86', 'Release'), help="the 32-bit build's folder")
    ap.add_argument('--x64', default=os.path.join(ROOT, 'build', 'x64', 'Release'), help="the 64-bit build's folder")
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'nvda'))
    args = ap.parse_args()
    # the 32-bit configuration program and its exceptions editor serve every Windows
    # (the Tools menu's item, globalPlugins/openorpheus.py)
    built = [(os.path.join(args.x86, f), f) for f in ('OpenOrpheus.dll', 'OpenOConfig.exe', 'OpenOExn.dll')]
    built.append((os.path.join(args.x64, 'OpenOrpheus.dll'), os.path.join('x64', 'OpenOrpheus.dll')))
    for path, _ in built:
        if not os.path.isfile(path):
            raise SystemExit(f'{path} is missing: build the x86 and x64 presets first')
    name, version = manifest_version()
    stage = os.path.join(args.out, 'stage')
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    shutil.copytree(ADDON, stage, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    driver = os.path.join(stage, DRIVER)
    os.mkdir(os.path.join(driver, 'x64'))
    for path, name_in_driver in built:
        shutil.copy2(path, os.path.join(driver, name_in_driver))
    langsrc.install(os.path.join(ROOT, 'data'), os.path.join(ROOT, 'languages'), driver)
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
