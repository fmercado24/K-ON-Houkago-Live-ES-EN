# Versión de Linux (LNX-1)

Linux de escritorio x86_64 funciona igual que Windows: el paquete no lleva nada
del juego. El lanzador (`kon-launcher`) instala desde la ISO del jugador,
descifra el EBOOT con `pspdecrypt`, traduce el ejecutable con `psp_recomp`,
compila el resultado con el zig del paquete, lo enlaza con las bibliotecas del
port y crea los paquetes de idioma con el `python3` del sistema.

## Para jugadores

Requisitos: glibc 2.31 o posterior (Ubuntu 20.04, Debian 11, Fedora 32,
SteamOS 3 o más nuevos), X11 o Wayland, Python 3.8 o posterior, zlib
(`libz.so.1`) y unos 4 GB libres.

1. `tar xzf K-On.Houkago.Live.Recompiled-v<versión>-linux-x86_64.tar.gz`
2. Abre `kon-launcher`, pulsa **Elegir ISO/CSO** (o arrastra la ISO a la
   ventana) y después **Preparar y jugar**.
3. Sin ventana: `./kon-launcher --no-launch ruta/a/tu.iso`.

Dentro del juego, **F1** (o START + SELECT durante un segundo) abre el menú:
idioma de la interfaz y del juego, FPS, pantalla completa, estadísticas y
controles. **F11** cambia a pantalla completa y **F3** muestra los FPS. Las
teclas se cambian en `config/controls.ini`. «Salir al lanzador» cierra el
juego y vuelve a mostrar el lanzador, como en Windows.

Todavía solo en Windows: juego online (F8), informe de fallos desde el menú,
renderer Vulkan, ventana de controles del lanzador y actualizaciones
automáticas. Para actualizar en Linux se descomprime la versión nueva encima
de la carpeta; las partidas y los ajustes se conservan.

## Compilar el paquete

En una máquina Linux x86_64 con las cabeceras que lista
`tools/build_linux_deps.py` (X11, Wayland, ALSA, PulseAudio, D-Bus, udev,
zlib) más cmake, ninja, make, perl, pkg-config y wayland-scanner:

```bash
python3 tools/build_linux_deps.py      # descarga verificada y compilación
python3 tools/make_release_linux.py    # paquete y .tar.gz, auditados
```

`build_linux_deps.py` comprueba la SHA-256 de cada descarga y compila todo
con zig 0.15.2 para `x86_64-linux-gnu.2.31`:

| Pieza | Origen | Licencia | Notas |
| --- | --- | --- | --- |
| FFmpeg | commit `330caae0c1` (el de las DLL de Windows) | LGPL 2.1+ | solo ATRAC3/3+, H.264, WAV/OMA; sin rutas locales en `FFMPEG_CONFIGURATION` |
| SDL3 | 3.4.22 | zlib | X11, Wayland, ALSA y PulseAudio se cargan solo si existen |
| OpenSSL | 3.5.10 | Apache 2.0 | solo `libcrypto.a`, estática y en C, dentro de pspdecrypt (usa su DES) |
| pspdecrypt | 1.0 | GPLv3 | enlaza `libz.so.1` del sistema; no necesita OpenSSL en el PC (las distribuciones anteriores a 2022 traen OpenSSL 1.1, sin `libcrypto.so.3`) |
| DejaVu Sans | 2.37 | libre (ver `LICENSE`) | texto del menú y del lanzador |
| stb_truetype | v1.28 (`9f755b6`) | dominio público / MIT | rasteriza la fuente |

SDL3 solo ve un subconjunto de cabeceras del sistema (`build/linux-deps/sdl3-sysroot`):
nunca `/usr/include` completo, porque sus cabeceras de glibc son más nuevas
que la glibc del objetivo y romperían la compatibilidad.

Los ejecutables y bibliotecas del paquete se enlazan con `-s`: la información
de depuración de la libc++ de zig llevaría las rutas de la máquina que compila.
El lanzador usa `RUNPATH=$ORIGIN/lib` para su `libSDL3.so.0`, y el juego
compilado en el PC del jugador usa `$ORIGIN/../lib`.

## Desarrollo

Un árbol de desarrollo puede usar el SDL3 del sistema y enlazar el juego con
un corpus ya generado:

```bash
cmake -S . -B build/linux -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/zig-linux.cmake \
  -DCMAKE_BUILD_TYPE=Release -DKON_SDL3_DIR=<prefijo de SDL3> \
  -DKON_FFMPEG_DIR=build/linux-deps/prefix -DKON_FULL_AOT=ON -DKON_CORPUS_DIR=<corpus>
ninja -C build/linux kon_game kon_launcher
```

`ctest --test-dir build/linux` ejecuta las pruebas portables. Con
`KON_WINDOW_SCREENSHOT=<archivo.bmp>`, el lanzador y el juego guardan lo que
dibujan como mucho una vez por segundo; sirve para comprobar las ventanas en
pruebas automáticas.

Piezas propias de Linux: `src/native_display_linux.*` (ventana, teclado,
mandos, menú y estadísticas con SDL3), `src/launcher_linux.cpp`,
`src/linux_ui_text.hpp` (texto con stb_truetype), `src/linux_gamepad_style.hpp`,
el `PcmOutput` de SDL en `src/platform/audio.hpp` y `cmake/linux.cmake`. La
lógica del menú (`src/native_menu_model.hpp`) es la misma que en Windows.
