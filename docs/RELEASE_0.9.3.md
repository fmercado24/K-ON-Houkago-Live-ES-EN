## English

Songs above 30 FPS no longer feel rushed, the F1 menu now has every setting
of the launcher window, and if you own the PS3 version of the game you can
use its HD textures.

### Changes

- **Notes feel like at 30 FPS.** In 0.9.2 songs still felt rushed above
  30 FPS. The timing windows are the same at any frame rate, but at 30 FPS
  the same press is judged 26–40 ms later: the game waits for the next frame
  and each picture stays on screen for 33 ms. A player used to 30 FPS (or to
  the PSP) presses early at 144. The new option **Note timing** in the F1
  menu, set to **As at 30 FPS** by default, delays the buttons by that
  difference during songs: 26 ms at 144 FPS, 17 ms at 60 and nothing at 30.
  **No delay** and fixed steps from 10 to 60 ms are there too. Measured
  with automatic presses on each note as it is heard: at 144 FPS with the
  option, the results match 30 FPS.
- **Every setting in the F1 menu.** RecompLauncher's easy setup opens the
  game without the launcher window, so the graphics card and other settings
  could not be changed. F1 now has **Advanced settings** (renderer, graphics
  card by name, audio buffer, Discord and the new version notice) with
  **Restart to apply the changes**, and **Controls** to remap the buttons of
  each device without leaving the game. The RecompLauncher page adds note
  timing, graphics card and renderer.
- **Optional HD textures from your PS3 disc (Windows).** *K-On! Houkago
  Live!! HD Ver.* for PS3 has larger copies (2× or 4×) of 548 textures:
  menus, song effects and part of the stages and characters. If you own it
  as an `.iso`, add it in the launcher next to your PSP ISO; in RecompLauncher
  it is an optional add-on. Setting up copies its texture archive (about
  540 MB) and makes the HD textures from it (185 MB, about 3–5 minutes the
  first time). They are drawn with the Vulkan renderer at an internal
  resolution above 1×. Translated textures stay translated. Turn them off
  in F1 > Advanced settings. Nothing of the PS3 game comes with the
  download: everything is made on your PC from your own disc.

### Known limits

- The HD textures are Windows only for now: the Linux version has no Vulkan
  renderer yet. The PS3 disc does not replace the PSP one: you still need
  your PSP ISO or CSO.
- Android stays on 0.9.0 for now.
- The rest is as in 0.9.2: on Linux there is no online game, no bug report
  from the menu, no Vulkan renderer and no automatic update yet.

### How to update

- **Windows:** the launcher offers the update when it opens.
- **Linux:** extract
  `K-On.Houkago.Live.Recompiled-v0.9.3-linux-x86_64.tar.gz` where you
  extracted the previous version. Your saves, settings and installed disc
  stay.
- **RecompLauncher:** it updates the game itself.
- Either way, the game and its translations are prepared again the first
  time (a few minutes).

## Español

Las canciones a más de 30 FPS ya no se sienten aceleradas, el menú F1 tiene
todos los ajustes de la ventana del lanzador y, si tienes la versión de PS3
del juego, puedes usar sus texturas HD.

### Novedades

- **Las notas se sienten como a 30 FPS.** En la 0.9.2 las canciones se
  seguían sintiendo aceleradas a más de 30 FPS. Las ventanas de juicio son
  las mismas a cualquier FPS, pero a 30 la misma pulsación se juzga 26–40 ms
  más tarde: el juego espera al siguiente fotograma y cada imagen se queda
  33 ms en pantalla. Quien se ha acostumbrado a 30 FPS (o a la PSP) pulsa
  antes de tiempo a 144. La opción nueva **Sincronía de las notas** del menú
  F1, por defecto **Como a 30 FPS**, retrasa los botones esa diferencia
  durante las canciones: 26 ms a 144 FPS, 17 ms a 60 y nada a 30. También
  están **Sin retardo** y pasos fijos de 10 a 60 ms. Medido con
  pulsaciones automáticas al oír cada nota: a 144 FPS con la opción salen
  los mismos resultados que a 30.
- **Todos los ajustes en el menú F1.** La configuración fácil de
  RecompLauncher abre el juego sin la ventana del lanzador, así que no se
  podía cambiar la tarjeta gráfica ni otros ajustes. El menú F1 tiene ahora
  **Ajustes avanzados** (renderizador, tarjeta gráfica por su nombre, búfer
  de audio, Discord y aviso de versiones nuevas) con **Reiniciar para
  aplicar los cambios**, y **Controles** para reasignar los botones de cada
  dispositivo sin salir del juego. La página de RecompLauncher añade la
  sincronía de las notas, la tarjeta gráfica y el renderizador.
- **Texturas HD opcionales desde tu disco de PS3 (Windows).** *K-On!
  Houkago Live!! HD Ver.* para PS3 tiene copias más grandes (2× o 4×) de 548
  texturas: menús, efectos de las canciones y parte de los escenarios y
  personajes. Si lo tienes en `.iso`, añádelo en el lanzador junto a tu ISO
  de PSP; en RecompLauncher es un *add-on* opcional. La preparación copia su
  archivo de texturas (unos 540 MB) y crea con él las texturas HD (185 MB,
  unos 3–5 minutos la primera vez). Se dibujan con el renderizador Vulkan y
  una resolución interna mayor que 1×. Las texturas traducidas siguen
  traducidas. Se desactivan en F1 > Ajustes avanzados. La descarga no trae
  nada del juego de PS3: todo se crea en tu PC a partir de tu propio disco.

### Limitaciones conocidas

- Las texturas HD son solo para Windows por ahora: la versión de Linux aún
  no tiene renderizador Vulkan. El disco de PS3 no sustituye al de PSP:
  sigues necesitando tu ISO o CSO de PSP.
- Android sigue en la 0.9.0 por ahora.
- El resto, como en la 0.9.2: en Linux aún no hay juego online, informe de
  fallos desde el menú, renderizador Vulkan ni actualizaciones automáticas.

### Cómo actualizar

- **Windows:** el lanzador ofrece la actualización al abrirse.
- **Linux:** descomprime
  `K-On.Houkago.Live.Recompiled-v0.9.3-linux-x86_64.tar.gz` donde
  descomprimiste la versión anterior. Tus partidas, ajustes y disco
  instalado se conservan.
- **RecompLauncher:** actualiza el juego por sí solo.
- En todos los casos, la primera vez el juego y sus traducciones se
  preparan de nuevo (unos minutos).
