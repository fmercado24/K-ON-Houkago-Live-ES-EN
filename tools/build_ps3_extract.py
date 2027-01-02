"""Builds kon-ps3-extract (tools/ps3_disc/kon_ps3_extract.cpp) for the packages.

Usage: python3 tools/build_ps3_extract.py [--target linux|windows|all]

The program takes std.cpk out of the player's PS3 disc of the HD Ver. for
tools/kon_ps3_hd.py. It links libkirk and libLZR from pspdecrypt 1.0 (GPLv3),
the same pinned source archive tools/build_linux_deps.py uses for
pspdecrypt, so the program is distributed under the GPLv3 with its licence.
zig 0.15.2 compiles it on Linux for both systems:

  build/ps3_extract/linux/kon-ps3-extract        x86_64-linux-gnu.2.31
  build/ps3_extract/windows/kon-ps3-extract.exe  x86_64-windows-gnu

Only the C and C++ standard libraries are needed at run time.
"""
from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

import build_linux_deps as deps

ROOT = deps.ROOT
OUT = ROOT / 'build/ps3_extract'
SOURCE = ROOT / 'tools/ps3_disc/kon_ps3_extract.cpp'
TARGETS = {
    'linux': ('x86_64-linux-gnu.2.31', 'kon-ps3-extract'),
    'windows': ('x86_64-windows-gnu', 'kon-ps3-extract.exe'),
}
# The parts of pspdecrypt 1.0 the program uses: AES, the KIRK engine with
# AMCTRL (libkirk/*.c) and the LZR decompressor.
C_SOURCES = ['libLZR.c', 'libkirk/AES.c', 'libkirk/SHA1.c', 'libkirk/amctrl.c', 'libkirk/bn.c',
             'libkirk/ec.c', 'libkirk/kirk_engine.c']


def build(target: str) -> Path:
    triple, name = TARGETS[target]
    pspdecrypt = deps.unpack('pspdecrypt')
    out = OUT / target
    shutil.rmtree(out, ignore_errors=True)
    objects = out / 'obj'
    objects.mkdir(parents=True)
    env = deps.zig_env(OUT / 'zig-cache')
    flags = ['-target', triple, '-O2', '-g0', '-I', pspdecrypt, f'-ffile-prefix-map={pspdecrypt}=pspdecrypt',
             f'-ffile-prefix-map={ROOT}=.', '-Wno-deprecated-non-prototype']
    built = []
    for relative in C_SOURCES:
        obj = objects / (relative.replace('/', '_') + '.o')
        deps.run([deps.zig(), 'cc', *flags, '-c', pspdecrypt / relative, '-o', obj], env=env)
        built.append(obj)
    main = objects / 'kon_ps3_extract.o'
    deps.run([deps.zig(), 'c++', *flags, '-std=c++17', '-Wall', '-Wextra', '-c', SOURCE, '-o', main], env=env)
    built.append(main)
    program = out / name
    deps.run([deps.zig(), 'c++', '-target', triple, '-s', '-o', program, *built], env=env)
    shutil.copy2(pspdecrypt / 'LICENSE.TXT', out / 'kon-ps3-extract-LICENSE.txt')
    shutil.rmtree(objects)
    return program


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--target', choices=[*TARGETS, 'all'], default='all')
    args = parser.parse_args(argv)
    for target in TARGETS if args.target == 'all' else [args.target]:
        print(f'kon-ps3-extract ({target}): {build(target)}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
