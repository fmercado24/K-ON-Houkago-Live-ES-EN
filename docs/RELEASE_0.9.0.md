## English

First release of the Spanish and English version of EDGX73's port. The game
can now be played in Spanish or English, and the interface and game
languages are chosen separately.

### Changes

- **Spanish and English translations.** Menus, items, descriptions, club
  room dialogue, executable text (warnings, saving, results) and 241
  textures with text per language: song titles, credits, album, buttons and
  the ending staff roll.
- **Separate languages.** The F1 menu offers *Interface language*
  (launcher, F1 menu and port messages) and *Game language*; the launcher
  offers *App language* and *Game language*. The interface changes at once;
  the game language applies the next time the game starts from the
  launcher.
- **Built on your PC.** The launcher creates the language packs from your
  own Japanese PSP disc (ULJM05709) the first time, in one or two minutes.
  This release contains no text, images or fonts of the game, only our
  translations and tools.
- **This repository.** Updates and bug reports now point to
  `fmercado24/K-ON-Houkago-Live-ES-EN`. The rest of the port is EDGX73's
  0.8.2.

### Known limits

- Some textures are still in Japanese: a few album captures, labels inside
  the tutorial pictures and scenery labels (blackboards, signs). Staff names
  keep the original kanji, except the cast and the song authors.
- Windows and **Linux x86_64** (Linux added on 27 December). On Linux the
  online game, bug reports from the menu, the Vulkan renderer and automatic
  updates are not available yet. The Android version with the
  translations is in progress.

### How to install

- Extract `K-On.Houkago.Live.Recompiled-v0.9.0-windows.zip` into a new
  folder and open `K-On Houkago Live Recompiled.exe`. Add your Japanese PSP
  ISO and select “Prepare and play”.
- If you used EDGX73's version, its updater does not see this release. To
  keep your saves, copy its `userdata` folder into the new folder before
  opening the launcher.
- **Linux:** extract
  `K-On.Houkago.Live.Recompiled-v0.9.0-linux-x86_64.tar.gz`
  (`tar xzf ...`) and open `kon-launcher`. It needs glibc 2.31 or newer
  (Ubuntu 20.04, Debian 11, SteamOS 3 or newer), X11 or Wayland,
  Python 3.8+, OpenSSL 3 and about 4 GB free. More in the repository's
  `docs/LINUX.md`.

## Español

Primera release de la versión en español e inglés del port de EDGX73. El
juego se puede jugar en español o en inglés, y el idioma de la interfaz y el
del juego se eligen por separado.

### Novedades

- **Traducción al español y al inglés.** Menús, objetos, descripciones,
  diálogos de la sala del club, textos del ejecutable (avisos, guardado,
  resultados) y 241 texturas con texto por idioma: títulos de canciones,
  créditos, álbum, botones y créditos finales.
- **Idiomas por separado.** El menú F1 ofrece *Idioma de la interfaz*
  (lanzador, menú F1 y avisos del port) e *Idioma del juego*; el lanzador,
  *Idioma de la aplicación* e *Idioma*. La interfaz cambia en el acto; el
  idioma del juego se aplica la próxima vez que el juego arranque desde el
  lanzador.
- **Se crea en tu PC.** El lanzador prepara los paquetes de idioma la
  primera vez a partir de tu propio disco japonés de PSP (ULJM05709), en uno
  o dos minutos. Esta release no contiene texto, imágenes ni fuentes del
  juego: solo nuestras traducciones y herramientas.
- **Este repositorio.** Las actualizaciones y los informes de errores
  apuntan ahora a `fmercado24/K-ON-Houkago-Live-ES-EN`. El resto del port es
  la 0.8.2 de EDGX73.

### Limitaciones conocidas

- Quedan texturas en japonés: algunas capturas del álbum, rótulos dentro de
  las imágenes de los tutoriales y rótulos del escenario (pizarras,
  carteles). Los nombres del equipo conservan los kanji originales, salvo el
  reparto y los autores de las canciones.
- Windows y **Linux x86_64** (Linux añadido el 27 de diciembre). En Linux
  aún no hay juego online, informe de fallos desde el menú, renderer Vulkan
  ni actualizaciones automáticas. La versión de Android con la traducción
  está en preparación.

### Cómo instalar

- Descomprime `K-On.Houkago.Live.Recompiled-v0.9.0-windows.zip` en una
  carpeta nueva y abre `K-On Houkago Live Recompiled.exe`. Añade tu ISO
  japonesa de PSP y pulsa «Preparar y jugar».
- Si usabas la versión de EDGX73, su actualizador no ve esta release. Para
  conservar tus partidas, copia su carpeta `userdata` en la carpeta nueva
  antes de abrir el lanzador.
- **Linux:** descomprime
  `K-On.Houkago.Live.Recompiled-v0.9.0-linux-x86_64.tar.gz`
  (`tar xzf ...`) y abre `kon-launcher`. Necesita glibc 2.31 o posterior
  (Ubuntu 20.04, Debian 11, SteamOS 3 o más nuevos), X11 o Wayland,
  Python 3.8 o posterior, OpenSSL 3 y unos 4 GB libres. Más en
  `docs/LINUX.md` del repositorio.
