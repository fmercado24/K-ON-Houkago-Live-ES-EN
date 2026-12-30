"""Linux build (LNX-1): third-party code from pinned sources, then the port.

Usage: python3 tools/build_linux_deps.py [--force] [--jobs N]

Every download is checked against its SHA-256 below and kept in
third_party/downloads (git ignores it). Everything is compiled with zig 0.15.2
for x86_64-linux-gnu.2.31, so the package runs on distributions from 2020 on
(Ubuntu 20.04, Debian 11, Fedora 32, SteamOS 3 and newer).

  build/linux-deps/prefix/       FFmpeg (LGPL): only the decoders the game uses
  build/linux-deps/sdl3/         SDL3 (zlib licence): X11, Wayland, ALSA and
                                 PulseAudio, each loaded only if present
  build/linux-deps/openssl/      OpenSSL libcrypto.a (Apache 2.0), static, for pspdecrypt
  build/linux-deps/pspdecrypt/   pspdecrypt 1.0 (GPLv3), decrypts the EBOOT
  build/linux-deps/fonts/        DejaVu Sans (menu and launcher text)
  build/framework-linux-zig/     psp_recomp and libpsprecomp_core.a
  build/linux-release/           kon_launcher, libkon_host.a, libkon_native_media.a

Then tools/make_release_linux.py makes the package.

The build machine needs cmake, ninja, make, perl, pkg-config, nm,
wayland-scanner and the development headers of X11 (with Xext, Xcursor, Xi,
Xfixes, Xrandr, Xrender, XScrnSaver, Xtst), xkbcommon, Wayland, libdecor, EGL,
ALSA, PulseAudio, D-Bus, udev and zlib. On Debian or Ubuntu:
  sudo apt install cmake ninja-build make perl pkg-config libwayland-bin \\
      libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev \\
      libxrandr-dev libxrender-dev libxss-dev libxtst-dev libxkbcommon-dev \\
      libwayland-dev libdecor-0-dev libegl-dev libasound2-dev libpulse-dev \\
      libdbus-1-dev libudev-dev zlib1g-dev
Only headers are used: SDL3 loads those libraries at run time, and pspdecrypt
links the system's libz.so.1, present on every distribution. It carries the
DES code it uses from OpenSSL inside: distributions before 2022 have
OpenSSL 1.1, without libcrypto.so.3.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOWNLOADS = ROOT / 'third_party/downloads'
DEPS = ROOT / 'build/linux-deps'
TARGET = 'x86_64-linux-gnu.2.31'
ZIG_DIR = ROOT / 'third_party/toolchain/zig-x86_64-linux-0.15.2'

# name: (url, file name, sha256)
SOURCES = {
    'zig': ('https://ziglang.org/download/0.15.2/zig-x86_64-linux-0.15.2.tar.xz',
            'zig-x86_64-linux-0.15.2.tar.xz',
            '02aa270f183da276e5b5920b1dac44a63f1a49e55050ebde3aecc9eb82f93239'),
    'ffmpeg': ('https://github.com/FFmpeg/FFmpeg/archive/330caae0c1acccd2222edc52a05940c574561ce5.tar.gz',
               'ffmpeg-330caae0c1.tar.gz',
               '67b5876ee973a26f267280b2c1eb851a0ac7a502382d20e41b7a819111886af9'),
    'sdl3': ('https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.4.22.tar.gz',
             'SDL-release-3.4.22.tar.gz',
             '57f2e10625fcc9190e3393d1c28dc9162e86c72414c50fff679d3e3c3519c349'),
    'openssl': ('https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz',
                'openssl-3.5.10.tar.gz',
                '809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03'),
    'pspdecrypt': ('https://github.com/John-K/pspdecrypt/archive/refs/tags/1.0.tar.gz',
                   'pspdecrypt-1.0.tar.gz',
                   '736cfffcbc3858e6e294781f5a329bbe157b4023ff59afe1adfca4df39ffa58b'),
    'dejavu': ('https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2',
               'dejavu-fonts-ttf-2.37.tar.bz2',
               'fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7'),
    'stb_truetype': ('https://raw.githubusercontent.com/nothings/stb/9f755b604db3492df2cbeb39bf84b81e3e3932e3/stb_truetype.h',
                     'stb_truetype-9f755b6.h',
                     '428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f'),
}

# FFmpeg as shipped (third_party/ffmpeg/README.txt in the package repeats it).
FFMPEG_OPTIONS = [
    '--target-os=linux', '--arch=x86_64', '--enable-shared', '--disable-static', '--enable-pic',
    '--disable-programs', '--disable-doc', '--disable-everything', '--disable-autodetect',
    '--disable-network', '--disable-avdevice', '--disable-avfilter', '--disable-swscale',
    '--disable-x86asm', '--enable-decoder=atrac3,atrac3p,atrac3al,atrac3pal,h264',
    '--enable-parser=h264', '--enable-demuxer=wav,oma', '--enable-protocol=file', '--enable-swresample',
]

# OpenSSL for pspdecrypt: libcrypto only, static and in plain C (it uses the
# DES functions). Nothing of it is looked for on the player's PC.
OPENSSL_OPTIONS = ['linux-x86_64', 'no-shared', 'no-asm', 'no-tests', 'no-apps', 'no-docs', 'no-module',
                   'no-engine', 'no-dso', 'no-autoload-config', '--openssldir=/etc/ssl']
# Written next to pspdecrypt: a pspdecrypt built another way is built again.
PSPDECRYPT_LINK = 'openssl-3.5.10 static, system libz.so.1'

# What SDL3 may see of the build machine: these headers and, only to read
# their sonames, these libraries. Never the whole /usr/include, whose glibc
# headers are newer than the glibc the package targets.
SDL_HEADER_DIRS = ['X11', 'xkbcommon', 'alsa', 'pulse', 'xcb', 'libdecor-0', 'dbus-1.0', 'GL', 'EGL', 'KHR']
SDL_HEADER_FILES = ['libudev.h', 'wayland-client.h', 'wayland-client-core.h', 'wayland-client-protocol.h',
                    'wayland-util.h', 'wayland-version.h', 'wayland-cursor.h', 'wayland-egl.h',
                    'wayland-egl-core.h']
SDL_LIBRARIES = ['libX11', 'libXext', 'libXcursor', 'libXi', 'libXfixes', 'libXrandr', 'libXrender', 'libXss',
                 'libXtst', 'libxkbcommon', 'libwayland-client', 'libwayland-egl', 'libwayland-cursor',
                 'libdecor-0', 'libasound', 'libpulse', 'libudev', 'libdbus-1', 'libEGL', 'libGL', 'libxcb']
SDL_OPTIONS = [
    '-DSDL_SHARED=ON', '-DSDL_STATIC=OFF', '-DSDL_TESTS=OFF', '-DSDL_EXAMPLES=OFF', '-DSDL_INSTALL_TESTS=OFF',
    '-DSDL_IBUS=OFF', '-DSDL_PIPEWIRE=OFF', '-DSDL_JACK=OFF', '-DSDL_SNDIO=OFF', '-DSDL_KMSDRM=OFF',
    '-DSDL_HIDAPI_LIBUSB=OFF', '-DSDL_RPATH=OFF', '-DSDL_FRIBIDI=OFF', '-DSDL_LIBTHAI=OFF',
]
SYSTEM_LIB = Path('/usr/lib/x86_64-linux-gnu')
SYSTEM_INCLUDE = Path('/usr/include')


def run(command: list[str], cwd: Path | None = None, env: dict[str, str] | None = None, log: Path | None = None) -> None:
    shown = ' '.join(str(part) for part in command)
    print(f'$ {shown}', flush=True)
    if log is None:
        subprocess.run([str(part) for part in command], cwd=cwd, env=env, check=True)
        return
    with open(log, 'w', encoding='utf-8') as out:
        result = subprocess.run([str(part) for part in command], cwd=cwd, env=env, stdout=out, stderr=subprocess.STDOUT)
    if result.returncode != 0:
        raise SystemExit(f'Failed ({result.returncode}); see {log}')


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def fetch(name: str) -> Path:
    url, file_name, expected = SOURCES[name]
    DOWNLOADS.mkdir(parents=True, exist_ok=True)
    path = DOWNLOADS / file_name
    if not path.is_file():
        print(f'Downloading {url}', flush=True)
        partial = path.with_name(path.name + '.part')
        with urllib.request.urlopen(url) as response, open(partial, 'wb') as out:
            shutil.copyfileobj(response, out)
        partial.rename(path)
    actual = sha256(path)
    if actual != expected:
        raise SystemExit(f'{path} has SHA-256 {actual}, expected {expected}: delete it and run again')
    return path


def unpack(name: str) -> Path:
    """The archive's single top folder, extracted once into its own folder."""
    archive = fetch(name)
    folder = DOWNLOADS / f'src-{name}'
    if not folder.is_dir():
        staging = DOWNLOADS / f'src-{name}.part'
        shutil.rmtree(staging, ignore_errors=True)
        staging.mkdir()
        with tarfile.open(archive) as tar:
            tar.extractall(staging, filter='data')
        staging.rename(folder)
    tops = [p for p in folder.iterdir() if p.is_dir()]
    if len(tops) != 1:
        raise SystemExit(f'Unexpected layout in {folder}')
    return tops[0]


def zig() -> Path:
    executable = ZIG_DIR / 'zig'
    if not executable.is_file():
        top = unpack('zig')
        ZIG_DIR.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(top, ZIG_DIR, symlinks=True)
    return executable


def zig_env(cache: Path) -> dict[str, str]:
    env = dict(os.environ)
    env['ZIG_GLOBAL_CACHE_DIR'] = str(cache)
    env['ZIG_LOCAL_CACHE_DIR'] = str(cache)
    return env


def wrappers() -> Path:
    """zig-cc and friends: one program per tool, for configure scripts."""
    folder = DEPS / 'zig-wrappers'
    folder.mkdir(parents=True, exist_ok=True)
    for tool in ('cc', 'c++', 'ar', 'ranlib'):
        target = f' -target {TARGET}' if tool in ('cc', 'c++') else ''
        script = folder / f'zig-{tool}'
        script.write_text(f'#!/bin/sh\nexec "{zig()}" {tool}{target} "$@"\n', encoding='ascii')
        script.chmod(0o755)
    return folder


def check_tools() -> None:
    tools = ('cmake', 'ninja', 'make', 'perl', 'pkg-config', 'nm', 'wayland-scanner')
    missing = [tool for tool in tools if not shutil.which(tool)]
    headers = [SYSTEM_INCLUDE / d for d in SDL_HEADER_DIRS] + [SYSTEM_INCLUDE / f for f in SDL_HEADER_FILES]
    headers += [SYSTEM_INCLUDE / 'zlib.h']
    missing += [str(h) for h in headers if not h.exists()]
    if missing:
        raise SystemExit('Missing on this machine: ' + ', '.join(missing) + '\nSee the list at the top of this script.')


def build_ffmpeg(force: bool, jobs: int) -> None:
    prefix = DEPS / 'prefix'
    if (prefix / 'lib/libavcodec.so.62').exists() and not force:
        print('FFmpeg: already built')
        return
    source = unpack('ffmpeg')
    tools = wrappers()
    build = DEPS / 'ffmpeg'
    shutil.rmtree(build, ignore_errors=True)
    shutil.rmtree(prefix, ignore_errors=True)
    build.mkdir(parents=True)
    env = zig_env(DEPS / 'zig-cache')
    run([source / 'configure', f'--prefix={prefix}', f'--cc={tools}/zig-cc', f'--cxx={tools}/zig-c++',
         f'--ar={tools}/zig-ar', f'--ranlib={tools}/zig-ranlib', '--nm=nm', *FFMPEG_OPTIONS],
        cwd=build, env=env, log=build / 'configure.log')
    config = build / 'config.h'
    text = config.read_text(encoding='utf-8')
    # zig's glibc headers for 2.31 have no sys/sysctl.h.
    text = text.replace('#define HAVE_SYSCTL 1\n', '#define HAVE_SYSCTL 0\n')
    # The libraries print their configure line: without this machine's paths.
    text = re.sub(r'--(prefix|cc|cxx|ar|ranlib)=\S+ ', '', text)
    configuration = next(line for line in text.splitlines() if 'FFMPEG_CONFIGURATION' in line)
    if str(ROOT) in configuration:
        raise SystemExit('FFmpeg would carry this machine\'s paths: ' + configuration)
    config.write_text(text, encoding='utf-8')
    run(['make', f'-j{jobs}'], cwd=build, env=env, log=build / 'make.log')
    run(['make', 'install'], cwd=build, env=env, log=build / 'install.log')


def sdl_sysroot() -> Path:
    sysroot = DEPS / 'sdl3-sysroot'
    shutil.rmtree(sysroot, ignore_errors=True)
    include = sysroot / 'usr/include'
    lib = sysroot / 'usr/lib/x86_64-linux-gnu'
    include.mkdir(parents=True)
    lib.mkdir(parents=True)
    for name in SDL_HEADER_DIRS + SDL_HEADER_FILES:
        (include / name).symlink_to(SYSTEM_INCLUDE / name)
    for name in SDL_LIBRARIES:
        if (SYSTEM_LIB / f'{name}.so').exists():
            (lib / f'{name}.so').symlink_to(SYSTEM_LIB / f'{name}.so')
    (lib / 'dbus-1.0').mkdir()
    (lib / 'dbus-1.0/include').symlink_to(SYSTEM_LIB / 'dbus-1.0/include')
    (lib / 'pkgconfig').symlink_to(SYSTEM_LIB / 'pkgconfig')
    (sysroot / 'usr/share').mkdir()
    (sysroot / 'usr/share/pkgconfig').symlink_to('/usr/share/pkgconfig')
    return sysroot


def build_sdl3(force: bool) -> None:
    prefix = DEPS / 'sdl3'
    if (prefix / 'lib/libSDL3.so.0').exists() and not force:
        print('SDL3: already built')
        return
    source = unpack('sdl3')
    zig()
    sysroot = sdl_sysroot()
    build = DEPS / 'sdl3-build'
    shutil.rmtree(build, ignore_errors=True)
    shutil.rmtree(prefix, ignore_errors=True)
    env = zig_env(DEPS / 'zig-cache')
    env['PKG_CONFIG_SYSROOT_DIR'] = str(sysroot)
    env['PKG_CONFIG_LIBDIR'] = f'{sysroot}/usr/lib/x86_64-linux-gnu/pkgconfig:{sysroot}/usr/share/pkgconfig'
    flags = f'-isystem {sysroot}/usr/include -ffile-prefix-map={source}=SDL -ffile-prefix-map={build}=SDL-build'
    run(['cmake', '-S', source, '-B', build, '-G', 'Ninja',
         f'-DCMAKE_TOOLCHAIN_FILE={ROOT}/cmake/zig-linux.cmake', f'-DKON_ZIG={zig()}',
         f'-DCMAKE_FIND_ROOT_PATH={sysroot}', '-DCMAKE_LIBRARY_ARCHITECTURE=x86_64-linux-gnu',
         '-DCMAKE_BUILD_TYPE=Release', f'-DCMAKE_INSTALL_PREFIX={prefix}', f'-DCMAKE_C_FLAGS={flags}',
         '-DCMAKE_SHARED_LINKER_FLAGS=-s', *SDL_OPTIONS], env=env, log=DEPS / 'sdl3-configure.log')
    summary = (DEPS / 'sdl3-configure.log').read_text(encoding='utf-8')
    for backend in ('x11(dynamic)', 'wayland(dynamic)', 'pulseaudio(dynamic)', 'alsa(dynamic)'):
        if backend not in summary:
            raise SystemExit(f'SDL3 would be built without {backend}: see {DEPS / "sdl3-configure.log"}')
    run(['ninja', '-C', build], env=env)
    run(['ninja', '-C', build, 'install'], env=env, log=DEPS / 'sdl3-install.log')


def build_openssl(force: bool, jobs: int) -> Path:
    """OpenSSL's libcrypto.a and headers (OPENSSL_OPTIONS), built out of its source folder."""
    out = DEPS / 'openssl'
    if (out / 'libcrypto.a').exists() and not force:
        print('OpenSSL: already built')
        return out
    source = unpack('openssl')
    tools = wrappers()
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    env = zig_env(DEPS / 'zig-cache')
    # By name, not by path: OpenSSL keeps its compiler line inside the library.
    env['PATH'] = f'{tools}{os.pathsep}{env["PATH"]}'
    env['CC'] = 'zig-cc'
    env['AR'] = 'zig-ar'
    env['RANLIB'] = 'zig-ranlib'
    prefix_maps = [f'-ffile-prefix-map={source}=openssl', f'-ffile-prefix-map={out}=openssl']
    run(['perl', source / 'Configure', *OPENSSL_OPTIONS, '-g0', *prefix_maps], cwd=out, env=env, log=out / 'configure.log')
    run(['make', f'-j{jobs}', 'build_generated'], cwd=out, env=env, log=out / 'generated.log')
    run(['make', f'-j{jobs}', 'libcrypto.a'], cwd=out, env=env, log=out / 'make.log')
    return out


def build_pspdecrypt(force: bool, jobs: int) -> None:
    out = DEPS / 'pspdecrypt'
    stamp = out / 'linked.txt'
    built_the_same_way = stamp.is_file() and stamp.read_text(encoding='utf-8') == PSPDECRYPT_LINK
    if (out / 'pspdecrypt').exists() and built_the_same_way and not force:
        print('pspdecrypt: already built')
        return
    openssl = build_openssl(force, jobs)
    openssl_source = unpack('openssl')
    source = unpack('pspdecrypt')
    shutil.rmtree(out, ignore_errors=True)
    objects = out / 'obj'
    objects.mkdir(parents=True)
    # Private include folder for zlib (see sdl_sysroot); OpenSSL's are its own.
    main = out / 'include/main'
    main.mkdir(parents=True)
    (main / 'zlib.h').symlink_to(SYSTEM_INCLUDE / 'zlib.h')
    (main / 'zconf.h').symlink_to(SYSTEM_INCLUDE / 'zconf.h')
    flags = ['-target', TARGET, '-O2', '-g0', '-isystem', openssl / 'include', '-isystem', openssl_source / 'include',
             '-isystem', main, f'-ffile-prefix-map={source}=pspdecrypt', '-Wno-deprecated-declarations',
             '-Wno-deprecated-non-prototype']
    env = zig_env(DEPS / 'zig-cache')
    c_sources = ['libLZR.c', 'kl4e.c', 'syscon_ipl_keys.c'] + sorted(p.relative_to(source).as_posix() for p in (source / 'libkirk').glob('*.c'))
    cpp_sources = ['common.cpp', 'ipl_decrypt.cpp', 'pspdecrypt_lib.cpp', 'PrxDecrypter.cpp', 'pspdecrypt.cpp', 'PsarDecrypter.cpp']
    built = []
    for name in c_sources + cpp_sources:
        obj = objects / (name.replace('/', '_') + '.o')
        compiler = 'cc' if name.endswith('.c') else 'c++'
        run([zig(), compiler, *flags, '-c', source / name, '-o', obj], cwd=source, env=env)
        built.append(obj)
    run([zig(), 'c++', '-target', TARGET, '-s', '-o', out / 'pspdecrypt', *built,
         openssl / 'libcrypto.a', SYSTEM_LIB / 'libz.so.1', '-Wl,--allow-shlib-undefined'], env=env)
    stamp.write_text(PSPDECRYPT_LINK, encoding='utf-8')


def unpack_fonts(force: bool) -> None:
    out = DEPS / 'fonts'
    if (out / 'DejaVuSans.ttf').exists() and not force:
        return
    top = unpack('dejavu')
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    for name in ('DejaVuSans.ttf', 'DejaVuSans-Bold.ttf'):
        shutil.copy2(top / 'ttf' / name, out / name)
    shutil.copy2(top / 'LICENSE', out / 'LICENSE')


def place_stb() -> None:
    target = ROOT / 'third_party/stb/stb_truetype.h'
    if target.is_file() and sha256(target) == SOURCES['stb_truetype'][2]:
        return
    header = fetch('stb_truetype')
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(header, target)


def build_framework(force: bool) -> None:
    build = ROOT / 'build/framework-linux-zig'
    if force:
        shutil.rmtree(build, ignore_errors=True)
    env = zig_env(DEPS / 'zig-cache')
    run(['cmake', '-S', ROOT / 'third_party/PSPRecomp', '-B', build, '-G', 'Ninja',
         f'-DCMAKE_TOOLCHAIN_FILE={ROOT}/cmake/zig-linux.cmake', f'-DKON_ZIG={zig()}', '-DCMAKE_BUILD_TYPE=Release',
         f'-DCMAKE_CXX_FLAGS=-g0 -ffile-prefix-map={ROOT}/=', '-DCMAKE_EXE_LINKER_FLAGS=-s',
         '-DPSPRECOMP_BUILD_TESTS=OFF', '-DPSPRECOMP_BUILD_PROFILE_TESTS=OFF'], env=env, log=DEPS / 'framework-configure.log')
    run(['ninja', '-C', build, 'psp_recomp', 'psprecomp_core'], env=env)


def build_port(force: bool) -> None:
    build = ROOT / 'build/linux-release'
    if force:
        shutil.rmtree(build, ignore_errors=True)
    env = zig_env(DEPS / 'zig-cache')
    run(['cmake', '-S', ROOT, '-B', build, '-G', 'Ninja',
         f'-DCMAKE_TOOLCHAIN_FILE={ROOT}/cmake/zig-linux.cmake', f'-DKON_ZIG={zig()}', '-DCMAKE_BUILD_TYPE=Release',
         f'-DKON_SDL3_DIR={DEPS / "sdl3"}', f'-DKON_FFMPEG_DIR={DEPS / "prefix"}', '-DKON_LINUX_RELEASE=ON',
         '-DKON_FULL_AOT=OFF'], env=env, log=DEPS / 'port-configure.log')
    run(['ninja', '-C', build, 'kon_launcher', 'kon_host', 'kon_native_media'], env=env)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--force', action='store_true', help='rebuild what is already built')
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    args = parser.parse_args()
    if sys.platform != 'linux':
        raise SystemExit('Run this on Linux (x86_64).')
    check_tools()
    DEPS.mkdir(parents=True, exist_ok=True)
    zig()
    place_stb()
    unpack_fonts(args.force)
    build_ffmpeg(args.force, args.jobs)
    build_sdl3(args.force)
    build_pspdecrypt(args.force, args.jobs)
    build_framework(args.force)
    build_port(args.force)
    print('Done. Next: python3 tools/make_release_linux.py')


if __name__ == '__main__':
    main()
