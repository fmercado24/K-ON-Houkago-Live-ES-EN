"""Linux release package (LNX-1): the port without any of the game.

The player's own ISO is installed, and the game's code is translated and
compiled on the player's PC by the launcher (src/launcher_linux.cpp,
src/native_build.hpp), as in the Windows package (tools/make_release.py).

Usage: python3 tools/make_release_linux.py [--out dist/release-linux] [--no-archive]
Run after python3 tools/build_linux_deps.py.

Writes <out>/K-On Houkago Live Recompiled/ and
  K-On.Houkago.Live.Recompiled-v<version>-linux-x86_64.tar.gz

Package contents (plain files only, no links):
  kon-launcher                 the program to open (installs, builds, plays)
  LEEME.txt / README.txt
  manifest.json, novedades.md
  recomplauncher.json          how RecompLauncher sets up and starts the game
  lib/libSDL3.so.0             SDL3 (zlib licence) and SDL3-LICENSE.txt
  recomp/                      toolkit to build the game from the ISO:
    psp_recomp, include/ (PSPRecomp, MIT), lib/*.a (the port), patches/,
    langpack/, zig/ (compiler, MIT), kit_id.txt
  tools/pspdecrypt             decrypts the disc's EBOOT (GPLv3), with its licence and
                               that of the OpenSSL code inside it (Apache 2.0)
  third_party/ffmpeg/lib/      FFmpeg libraries (LGPL 2.1+), licence and source
  assets/fonts/                DejaVu Sans (menu and launcher text) and its licence
  assets/icon.png              window icon
  config/
"""
from __future__ import annotations

import argparse
import json
import shutil
import stat
import sys
import tarfile
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_linux_deps  # noqa: E402  (what was built and how)
import make_release  # noqa: E402  (shared helpers of the Windows package)

ROOT = make_release.ROOT
NAME = make_release.NAME
DEPS = ROOT / 'build/linux-deps'
PORT = ROOT / 'build/linux-release'
FRAMEWORK = ROOT / 'build/framework-linux-zig'
ZIG = ROOT / 'third_party/toolchain/zig-x86_64-linux-0.15.2'
ZIG_VERSION = '0.15.2'
FFMPEG_COMMIT = make_release.FFMPEG_COMMIT
FFMPEG_SOURCE = make_release.FFMPEG_SOURCE
FFMPEG_LIBRARIES = ('libavutil.so.60', 'libavcodec.so.62', 'libavformat.so.62', 'libswresample.so.6')
PSPDECRYPT_SOURCE = 'https://github.com/John-K/pspdecrypt/tree/1.0'
OPENSSL_SOURCE = 'https://github.com/openssl/openssl/tree/openssl-3.5.10'
SDL_SOURCE = 'https://github.com/libsdl-org/SDL/tree/release-3.4.22'
TOP_LEVEL = {'kon-launcher', 'LEEME.txt', 'README.txt', 'novedades.md', 'manifest.json', 'recomplauncher.json',
             'config', 'recomp', 'tools', 'third_party', 'lib', 'assets'}

LEEME = '''K-On! Houkago Live!! Recompiled {version} (Linux x86_64)

Este paquete NO incluye el juego: se crea en tu PC a partir de tu propia ISO
de PSP, como Ship of Harkinian o los "Recomp" de N64.

REQUISITOS
- Linux x86_64 con glibc 2.31 o posterior (Ubuntu 20.04, Debian 11,
  Fedora 32, SteamOS 3 o mas nuevos), con X11 o Wayland.
- Python 3.8 o posterior (casi todas las distribuciones lo traen; si no:
  sudo apt install python3, sudo dnf install python3, sudo pacman -S python).
- zlib (libz.so.1), presente en todas las distribuciones.
- Unos 3-4 GB libres tras instalar.

INSTALAR Y JUGAR
1. Descomprime el archivo donde quieras:
     tar xzf K-On.Houkago.Live.Recompiled-v{version}-linux-x86_64.tar.gz
   Todo se guarda dentro de la carpeta (partidas, ajustes, el juego
   instalado): puedes moverla o copiarla entera.
2. Abre "kon-launcher" (doble clic, o ./kon-launcher en una terminal).
3. Pulsa "Elegir ISO/CSO" o arrastra tu disco a la ventana.
   DISCOS COMPATIBLES:
   - ISO o CSO estandar (CISO v1) de PSP "K-On! Hokago Live!!" (ULJM05709):
     la edicion japonesa original o una imagen de PSP con la traduccion
     inglesa ya aplicada que conserve el ejecutable y el banco de sonido
     originales.
   - NO son compatibles: la edicion HD de PS3, otros juegos de PSP,
     archivos comprimidos (ZIP/7z/RAR: extraelos primero), parches xdelta
     sueltos, PBP ni ZSO.
4. Pulsa "Preparar y jugar". La primera vez, y tras cada actualizacion,
   prepara el juego para tu PC (unos minutos, con barra de progreso).
Sin ventana: ./kon-launcher --no-launch ruta/a/tu.iso instala y prepara el
juego en la terminal.

CONTROLES
Teclado: flechas, X = Circulo, Z = Cruz, A = Cuadrado, S = Triangulo,
Q/W = L/R, Intro = START, Retroceso = SELECT. Los mandos de Xbox,
PlayStation, Switch Pro y Steam Deck funcionan al conectarlos.
F1 (o START + SELECT durante un segundo): menu del juego, con el idioma de
la interfaz y del juego (japones, ingles o espanol), FPS, pantalla completa
y estadisticas. F11: pantalla completa. F3: mostrar u ocultar los FPS.
Las teclas se cambian en config/controls.ini.

STEAM DECK
En el modo escritorio, anade kon-launcher a Steam ("Anadir un juego que no
es de Steam"). Despues se puede abrir desde el modo juego.

TEXTURAS HD OPCIONALES
Un paquete de reemplazo de texturas en formato PPSSPP (textures.ini con
hash = xxh64 e ignoreAddress = true, y la carpeta textures/) va en
"mods/hd/". Para desactivarlo, renombra la carpeta a "mods/-hd".

TODAVIA SOLO EN WINDOWS
El juego online (F8), el informe de fallos desde el menu, el motor grafico
Vulkan y las actualizaciones automaticas. Para actualizar en Linux,
descomprime la version nueva encima de esta carpeta: tus partidas y ajustes
se conservan.

PROBLEMAS
- Si el juego se cierra solo, deja ultimo_fallo.txt en esta carpeta:
  adjuntalo si abres un issue.
- Si falla la preparacion, mira recomp_cache/compilacion.log.
- Para reconstruir el juego desde cero, borra la carpeta recomp_cache.

LICENCIAS
recomp/zig: MIT. recomp/include: PSPRecomp (MIT).
lib/libSDL3.so.0: zlib (lib/SDL3-LICENSE.txt). Fuente: {sdl_source}
tools/pspdecrypt: GPLv3 (tools/pspdecrypt-LICENSE.txt). Fuente: {pspdecrypt_source}
Lleva dentro codigo de OpenSSL 3.5.10: Apache 2.0
(tools/pspdecrypt-OpenSSL-LICENSE.txt). Fuente: {openssl_source}
third_party/ffmpeg: LGPL 2.1 o posterior (third_party/ffmpeg/README.txt).
Fuente: {ffmpeg_source}
assets/fonts: DejaVu (assets/fonts/LICENSE).
K-On! y Houkago Live!! son de sus propietarios; este proyecto no tiene
relacion con ellos y no incluye ningun contenido del juego.
'''

README = '''K-On! Houkago Live!! Recompiled {version} (Linux x86_64)

This package does NOT include the game: it is made on your PC from your own
PSP ISO. LEEME.txt has the full notes in Spanish; in short:

Requirements: Linux x86_64 with glibc 2.31 or newer (Ubuntu 20.04, Debian 11,
Fedora 32, SteamOS 3 or later) and X11 or Wayland; Python 3.8 or newer;
zlib (libz.so.1); 3-4 GB of free space.

1. Extract the archive anywhere. Everything stays inside the folder.
2. Open "kon-launcher" (double click, or ./kon-launcher in a terminal).
3. Press "Choose ISO/CSO" or drop your ULJM05709 ISO/CSO on the window
   (Japanese, or a PSP image with the English translation applied).
4. Press "Prepare and play". The first time, and after each update, the game
   is prepared for your PC (a few minutes).
Without a window: ./kon-launcher --no-launch path/to/your.iso

In the game: F1 (or START + SELECT for a second) opens the menu: interface
and game language (Japanese, English or Spanish), FPS, full screen and
statistics. F11: full screen. F3: FPS counter. Keys: config/controls.ini.

Not on Linux yet: online play (F8), bug reports from the menu, the Vulkan
renderer and automatic updates. To update, extract the new version over this
folder: saves and settings are kept.

Licences: recomp/zig MIT; recomp/include PSPRecomp (MIT); lib/libSDL3.so.0
zlib ({sdl_source}); tools/pspdecrypt GPLv3 ({pspdecrypt_source}), with
OpenSSL 3.5.10 code inside, Apache 2.0 ({openssl_source});
third_party/ffmpeg LGPL 2.1+ ({ffmpeg_source}); assets/fonts DejaVu.
K-On! and Houkago Live!! belong to their owners; this project is not related
to them and contains none of the game.
'''


def copy_zig(to: Path) -> None:
    """The compiler with only what x86_64-linux-gnu needs."""
    keep_includes = {'generic-glibc', 'any-linux-any'}

    def ignore(folder, names):
        rel = Path(folder).relative_to(ZIG).as_posix()
        skip = set()
        if rel == '.':
            skip |= {'doc', 'README.md'}
        if rel == 'lib':
            skip |= {'libtsan', 'docs', 'build-web', 'init', 'fuzzer.zig'}
        if rel == 'lib/libc':
            skip |= {n for n in names if n not in ('glibc', 'include')}
        if rel == 'lib/libc/include':
            skip |= {n for n in names
                     if n not in keep_includes and not (n.startswith('x86-linux') and 'musl' not in n)}
        return skip

    shutil.copytree(ZIG, to, ignore=ignore, symlinks=False)
    (to / 'version.txt').write_text(ZIG_VERSION, encoding='ascii')


def copy_file(source: Path, target: Path, executable: bool = False) -> None:
    """A plain copy (links followed), executable or not."""
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)
    mode = 0o755 if executable else 0o644
    target.chmod(mode)


def check_output(path: Path) -> None:
    """Only replace a recognizable package, never one holding player data."""
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    if stat.S_ISLNK(info.st_mode) or not stat.S_ISDIR(info.st_mode):
        raise ValueError(f'Not a package directory: {path}')
    for item in path.iterdir():
        if item.name not in TOP_LEVEL:
            raise ValueError(f'Preserving existing data: {item}')
    if (path / 'config').is_dir() and any((path / 'config').iterdir()):
        raise ValueError(f'Preserving existing data: {path / "config"}')
    if any(path.iterdir()) and not (path / 'kon-launcher').is_file():
        raise ValueError(f'Unrecognized package: {path}')


def write_archive(archive: Path, out: Path) -> None:
    """tar.gz with the package folder; owners blanked so no local user name travels."""
    def clean(info: tarfile.TarInfo) -> tarfile.TarInfo:
        info.uid = 0
        info.gid = 0
        info.uname = ''
        info.gname = ''
        return info

    with tarfile.open(archive, 'w:gz', compresslevel=9) as tar:
        tar.add(out, arcname=out.name, recursive=False, filter=clean)
        for item in sorted(out.rglob('*')):
            if item.is_symlink():
                raise ValueError(f'Links are not packaged: {item}')
            tar.add(item, arcname=str(Path(out.name) / item.relative_to(out)), recursive=False, filter=clean)
    print(f'Archive: {archive.name} ({archive.stat().st_size // 1048576} MB)')


def build_package(staging: Path, make_archive: bool) -> None:
    ver = make_release.version()
    out = staging / NAME
    out.mkdir(parents=True)
    copy_file(PORT / 'kon_launcher', out / 'kon-launcher', executable=True)

    copy_file(DEPS / 'sdl3/lib/libSDL3.so.0', out / 'lib/libSDL3.so.0')
    copy_file(DEPS / 'sdl3/share/licenses/SDL3/LICENSE.txt', out / 'lib/SDL3-LICENSE.txt')

    kit = out / 'recomp'
    for lib in ('libkon_host.a', 'libkon_native_media.a'):
        copy_file(PORT / lib, kit / 'lib' / lib)
    copy_file(FRAMEWORK / 'libpsprecomp_core.a', kit / 'lib/libpsprecomp_core.a')
    copy_file(FRAMEWORK / 'psp_recomp', kit / 'psp_recomp', executable=True)
    shutil.copytree(ROOT / 'third_party/PSPRecomp/include', kit / 'include')
    copy_file(ROOT / 'third_party/PSPRecomp/LICENSE', kit / 'include/PSPRecomp-LICENSE.txt')
    copy_file(ROOT / 'tools/apply_logic_rate_patch.py', kit / 'patches/apply_logic_rate_patch.py')
    copy_file(ROOT / 'tools/apply_audio_sync_patch.py', kit / 'patches/apply_audio_sync_patch.py')
    # Language packs are made on the player's PC from their disc (src/native_build.hpp).
    for tool in make_release.LANGPACK_TOOLS:
        copy_file(ROOT / 'tools' / tool, kit / 'langpack/tools' / tool)
    shutil.copytree(ROOT / 'translation', kit / 'langpack/translation')
    copy_zig(kit / 'zig')
    identity = make_release.tree_hash([kit / 'lib', kit / 'psp_recomp', kit / 'include', kit / 'patches',
                                       kit / 'zig/version.txt'])
    (kit / 'kit_id.txt').write_text(f'{ver} linux {identity}', encoding='ascii')

    copy_file(DEPS / 'pspdecrypt/pspdecrypt', out / 'tools/pspdecrypt', executable=True)
    pspdecrypt_source = build_linux_deps.unpack('pspdecrypt')
    readme = (pspdecrypt_source / 'Readme.md').read_text(encoding='utf-8')
    readme += f'\n\nGPLv3 (pspdecrypt-LICENSE.txt). Source code: {PSPDECRYPT_SOURCE} (release 1.0),\n'
    readme += 'built unchanged with zig for x86_64-linux-gnu.2.31 (tools/build_linux_deps.py of this project).\n'
    readme += f'It is linked with libcrypto from OpenSSL 3.5.10 ({OPENSSL_SOURCE}), Apache 2.0\n'
    readme += '(pspdecrypt-OpenSSL-LICENSE.txt), so it needs no OpenSSL on the PC.\n'
    (out / 'tools/pspdecrypt-LEEME.md').write_text(readme, encoding='utf-8')
    copy_file(pspdecrypt_source / 'LICENSE.TXT', out / 'tools/pspdecrypt-LICENSE.txt')
    copy_file(build_linux_deps.unpack('openssl') / 'LICENSE.txt', out / 'tools/pspdecrypt-OpenSSL-LICENSE.txt')

    media = out / 'third_party/ffmpeg'
    for lib in FFMPEG_LIBRARIES:
        copy_file(DEPS / 'prefix/lib' / lib, media / 'lib' / lib)
    ffmpeg_source = build_linux_deps.unpack('ffmpeg')
    copy_file(ffmpeg_source / 'COPYING.LGPLv2.1', media / 'LICENSE.txt')
    options = ' '.join(build_linux_deps.FFMPEG_OPTIONS)
    (media / 'README.txt').write_text(
        'FFmpeg shared libraries used by K-On! Houkago Live!! Recompiled (Linux).\n\n'
        f'Source: FFmpeg commit {FFMPEG_COMMIT} (8.1 branch)\n'
        f'  {FFMPEG_SOURCE}\n'
        f'Libraries: {", ".join(FFMPEG_LIBRARIES)}\n'
        'Built with zig 0.15.2 for x86_64-linux-gnu.2.31 by tools/build_linux_deps.py of this project,\n'
        f'with: configure {options}\n'
        'No GPL or version-3 components: licence LGPL 2.1 or later (LICENSE.txt in this folder).\n',
        encoding='utf-8')

    for font in ('DejaVuSans.ttf', 'DejaVuSans-Bold.ttf', 'LICENSE'):
        copy_file(DEPS / 'fonts' / font, out / 'assets/fonts' / font)
    copy_file(ROOT / 'assets/branding/icon_512.png', out / 'assets/icon.png')
    (out / 'config').mkdir()

    values = {'version': ver, 'sdl_source': SDL_SOURCE, 'pspdecrypt_source': PSPDECRYPT_SOURCE,
              'openssl_source': OPENSSL_SOURCE,
              'ffmpeg_source': FFMPEG_SOURCE}
    (out / 'LEEME.txt').write_text(LEEME.format(**values), encoding='utf-8')
    (out / 'README.txt').write_text(README.format(**values), encoding='utf-8')
    copy_file(ROOT / f'docs/RELEASE_{ver}.md', out / 'novedades.md')
    manifest = {'version': ver, 'platform': 'linux-x86_64', 'toolchain': f'zig {ZIG_VERSION}; python system'}
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    # At the top of the archive, next to the program (docs/RECOMPLAUNCHER.md).
    copy_file(ROOT / 'recomplauncher.json', out / 'recomplauncher.json')

    audited = [out]
    if make_archive:
        archive = staging / f'K-On.Houkago.Live.Recompiled-v{ver}-linux-x86_64.tar.gz'
        write_archive(archive, out)
        audited.append(archive)
    # SEC-5: the package is not releasable if the publication audit finds anything.
    make_release.audit_release(audited)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--out', type=Path, default=ROOT / 'dist/release-linux')
    parser.add_argument('--no-archive', action='store_true')
    args = parser.parse_args()
    destination = args.out.absolute()
    destination.mkdir(parents=True, exist_ok=True)
    check_output(destination / NAME)
    with tempfile.TemporaryDirectory(dir=destination, prefix='.package-') as tmp:
        staging = Path(tmp)
        build_package(staging, not args.no_archive)
        check_output(destination / NAME)
        make_release.replace_outputs(staging, destination)
    print(f'Package in {destination / NAME}')


if __name__ == '__main__':
    main()
