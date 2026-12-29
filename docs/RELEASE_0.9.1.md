## English

The game can now be installed and played from RecompLauncher. The Windows
launcher no longer opens a console window, and on Linux the frame rate
chosen in the F1 menu is kept.

### Changes

- **RecompLauncher.** The release carries a `recomplauncher.json`, so
  RecompLauncher can install the game from your own PSP disc image (.iso or
  .cso), prepare it for your PC without a window, start it straight away and
  back up your saves. Its game page offers the game language, the interface
  language, the frame rate, the window mode and the FPS counter. When
  RecompLauncher starts the game, our own update check is off:
  RecompLauncher installs each new version and prepares the game again.
- **Two launcher options** for launchers like RecompLauncher, on Windows and
  Linux: `--prepare [--game=<image>]` installs the disc and prepares the
  game, printing its progress; `--play` starts the prepared game. Without
  them the launcher opens as before.
- **Windows: no console window.** In 0.9.0 a black console window opened
  next to the launcher. It no longer does.
- **Linux: the frame rate stays.** A frame rate chosen in the F1 menu could
  go back to 30 the next time the game started. It is kept now.

### Known limits

- With RecompLauncher, the game keeps everything in its own folder, as
  always. CHD images are not read, and the Linux build is a `.tar.gz`, not
  an AppImage.
- The rest is as in 0.9.0: on Linux there is no online game, no bug report
  from the menu, no Vulkan renderer and no automatic update yet.

### How to update

- **Windows:** the launcher offers the update when it opens.
- **Linux:** extract
  `K-On.Houkago.Live.Recompiled-v0.9.1-linux-x86_64.tar.gz` where you
  extracted 0.9.0. Your saves, settings and installed disc stay.
- Either way, the game is prepared again the first time (a few minutes).

## Español

El juego ya se puede instalar y jugar desde RecompLauncher. El lanzador de
Windows ya no abre una ventana de consola y, en Linux, se conservan los FPS
elegidos en el menú F1.

### Novedades

- **RecompLauncher.** La release incluye un `recomplauncher.json`, así que
  RecompLauncher puede instalar el juego desde tu propia imagen del disco de
  PSP (.iso o .cso), prepararlo para tu PC sin abrir ventanas, abrirlo
  directamente y hacer copias de tus partidas. Su página del juego ofrece el
  idioma del juego, el de la interfaz, los FPS, el modo de ventana y el
  contador de FPS. Cuando RecompLauncher abre el juego, nuestra búsqueda de
  actualizaciones se desactiva: RecompLauncher instala cada versión nueva y
  vuelve a preparar el juego.
- **Dos opciones del lanzador** para lanzadores como RecompLauncher, en
  Windows y Linux: `--prepare [--game=<imagen>]` instala el disco y prepara
  el juego mostrando el progreso; `--play` abre el juego ya preparado. Sin
  ellas el lanzador se abre como siempre.
- **Windows: sin ventana de consola.** En la 0.9.0 se abría una ventana
  negra de consola junto al lanzador. Ya no.
- **Linux: los FPS se conservan.** Los FPS elegidos en el menú F1 podían
  volver a 30 al abrir el juego de nuevo. Ahora se conservan.

### Limitaciones conocidas

- Con RecompLauncher el juego guarda todo en su propia carpeta, como
  siempre. No lee imágenes CHD, y la versión de Linux es un `.tar.gz`, no
  una AppImage.
- El resto, como en la 0.9.0: en Linux aún no hay juego online, informe de
  fallos desde el menú, renderer Vulkan ni actualizaciones automáticas.

### Cómo actualizar

- **Windows:** el lanzador ofrece la actualización al abrirse.
- **Linux:** descomprime
  `K-On.Houkago.Live.Recompiled-v0.9.1-linux-x86_64.tar.gz` donde
  descomprimiste la 0.9.0. Tus partidas, ajustes y disco instalado se
  conservan.
- En los dos casos, la primera vez el juego se prepara de nuevo (unos
  minutos).
