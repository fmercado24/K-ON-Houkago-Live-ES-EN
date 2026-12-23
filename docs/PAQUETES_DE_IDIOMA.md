# Paquetes de idioma

El juego original está en japonés. El port añade **español** e **inglés**
como paquetes de idioma que el lanzador crea en el PC de cada jugador a
partir de su propia ISO: el repositorio guarda solo nuestras traducciones y
herramientas, nunca texto, imágenes ni fuentes del juego.

## Para el jugador

- **Interfaz** (lanzador, menú F1, avisos del port) y **juego** tienen idiomas
  independientes. En el menú F1, *Ajustes → Idioma de la interfaz* cambia en
  el acto; *Idioma del juego* se guarda (`language` en `config/settings.ini`)
  y se aplica la próxima vez que el juego arranque desde el lanzador, porque
  los textos del disco se montan al empezar.
- El lanzador también ofrece el idioma del juego. Si la ISO es la japonesa,
  `en` y `es` aparecen en cuanto existen sus paquetes.
- La primera vez (y cada vez que cambian las traducciones de una
  actualización) el lanzador prepara los paquetes: «Preparando la traducción
  (es, 1-2 minutos)…». Si falla uno, el juego sigue disponible en los demás
  idiomas y el motivo queda en `recomp_cache/compilacion.log`.

## Qué contiene un paquete

```text
assets/locales/<id>/PSP_GAME/USRDIR/std.cpk   copia de std.cpk con los miembros traducidos
assets/locales/<id>/kon_exe_patch.txt         textos del ejecutable (src/native_exe_patch.hpp)
assets/locales/<id>/textures/<hash>.bmp       texturas con texto, por hash de la original
assets/locales/<id>/pack_id.txt               huella de las herramientas y traducciones usadas
```

Los identificadores son minúsculas, números y guiones (`es`, `pt-br`).
`ja` usa la extracción japonesa. El sonido y todo lo que el paquete no trae
salen de la base. `content_mount` descubre los paquetes y
`--language <id>` arranca el juego con uno.

## Cómo se construye

`tools/kon_langpack.py` (solo biblioteca estándar: se ejecuta con la Python
embebida del lanzador, `recomp/python`) lee el `std.cpk` japonés y el
ejecutable descifrado y escribe el paquete:

```bash
python tools/kon_langpack.py --std <std.cpk japonés> --lang es \
    --out assets/locales/es/PSP_GAME/USRDIR/std.cpk --elf analysis/executables/pkon.elf
```

El lanzador lo hace solo (`src/native_build.hpp`, `build_language_packs`):
las herramientas y `translation/` viajan en el paquete del port como
`recomp/langpack/`. `pack_id.txt` guarda un SHA-256 del `std.cpk`, del
ejecutable y de cada archivo de `recomp/langpack`; si no coincide, el paquete
se rehace en `<id>.nuevo` y sustituye al anterior solo cuando termina bien.
`--no-launch` prepara juego y paquetes sin abrir el juego.

### Partes

| Parte | Herramienta | Traducción | Clave |
| --- | --- | --- | --- |
| Tablas de texto KKS (menús, objetos, descripciones) | `kon_text.py` | `translation/<id>/kks.json` | tabla y fila |
| Diálogos de eventos TTS (sala del club) | `kon_event_text.py` | `translation/<id>/events.json` | archivo y fila |
| Textos del ejecutable (avisos, guardado, resultados) | `kon_exe_text.py` | `translation/<id>/exe.json` | `text_id` del original |
| Texto dibujado en texturas (títulos, barra de ayuda, tutoriales) | `kon_texture_text.py` | `translation/<id>/textures.json` | textura y sprite o rectángulo |
| Fuente | `kon_text.py` | `translation/glyphs_latin.json`, `pack.json` | — |
| Reempaquetado CPK y FMDX | `kon_cpk_patch.py`, `kon_fmdx.py` | — | — |

- **Fuente.** El juego dibuja con dos hojas de 16×16 (`SYS_RunTimeHF`, media
  anchura, y `SYS_RunTime`). El paquete conserva las letras ASCII originales,
  añade las acentuadas y signos (`glyphs_latin.json`, dibujo propio) y usa
  los códigos libres para **parejas** de letras proporcionales, de modo que el
  texto en una rejilla fija se lee con anchura variable.
  `pack.json` elige qué símbolos se copian de la hoja completa (○ × △ ♪…).
- **Ejecutable.** Sus cadenas UTF-8 se traducen a códigos de la fuente con
  una tabla de 1000 entradas. Las claves son secuencias que sobreviven al
  paso UTF-8 → Shift-JIS → UTF-8 de las ventanas de mensaje. `exe.json` no
  guarda el japonés: su clave es `text_id`, los 16 primeros dígitos
  hexadecimales del SHA-256 de la cadena original.
  `python tools/kon_exe_text.py show --elf <pkon.elf> --lang es` lista en
  local original, clave y traducción.
- **Texturas.** `translation/texture_sources.json` dice en qué archivos
  `bind/*.bin` está cada textura, en cualquier carpeta (sprites, cursores y
  objetos de la sala; lo genera
  `python tools/kon_texture_text.py --std <std.cpk>`, unos 70 s). Para cada
  entrada se borra el texto original y se dibuja el nuevo con la fuente del
  paquete. El runtime sustituye la textura decodificada por el BMP del mismo
  hash (`src/native_mods.hpp`). Las mods del usuario tienen prioridad sobre
  la traducción.

### `textures.json`

```json
{"sel_common_kiridashi.uvr": {
   "style": {"color": "ffffff", "keep": 22},
   "sprites": {"0x86e": "OK", "0x874": {"text": "Objetos", "keep": 16}}},
 "sel_tea_ensou_tutorial_1_kiridashi.uvr": {
   "style": {"outline": "010101"},
   "rects": [{"rect": [36, 28, 333, 34], "text": "Línea 1\nLínea 2",
              "background": "ffe901", "line_height": 15}]}}
```

`sprites` usa la tabla de sprites del ejecutable (identificador → rectángulo);
`rects` da el rectángulo a mano. Las claves de estilo están documentadas al
principio de `tools/kon_texture_text.py`: color, contorno, escala, negrita,
alineación, márgenes (`keep`, `top`, `bottom`, `right`), `erase`,
`background`, `inpaint` (reconstruye un fondo degradado),
`bubble`/`bubble_oval` (limpia un bocadillo y conserva su borde),
`line_height`, `spacing`, `glow`, `rotate`, `fit_ink`, y además:

- `color`/`outline`/`gradient` `"auto"`: toma los colores (y el grosor del
  contorno) del texto original de la entrada, para rótulos sobre
  transparencia; `gradient` (`[arriba, abajo]`) rellena las letras con un
  degradado vertical; `outline2`/`outline2_px` dibujan un segundo contorno.
- `letter_colors`: cada letra con el siguiente color de la lista.
- `angle`: la línea girada (grados, sentido antihorario) alrededor del centro
  de la caja; `length` y `band` dan el largo y el alto de la línea recta.
- `heal`: rectángulos `[x, y, w, h]` o polígonos `[[x, y], ...]` (relativos a
  la entrada) que se rellenan con la imagen de alrededor en vez de borrarse,
  para títulos pintados sobre ilustraciones y bocadillos de capturas. Con
  `heal_colors` solo se rellenan los píxeles de esos colores o de mezclas de
  dos de ellos (`heal_tolerance`, `heal_grow`); `heal_mode: "columns"`
  rellena desde arriba y abajo, para fondos de rayas verticales.

Si un texto no cabe y hay que estrecharlo más de un 30 %, el informe lo marca
como `squeezed`.

`translation/glyphs_latin.json` añade a la fuente letras que la hoja de medio
ancho no tiene (por ejemplo `@` y los corchetes `「」` de los créditos).

Para medir rectángulos, extrae la textura en local (nunca al repositorio).
Después reconstruye el paquete con `kon_langpack.py` y revisa los BMP de
`assets/locales/<id>/textures/` antes de probarlo en el juego.

## Qué está traducido y qué no

Traducido (es, en), según el informe de `kon_langpack.py`: tablas KKS (5722
textos), 49 eventos de la sala, 375 cadenas del ejecutable y 241 texturas. Las
texturas cubren el menú del título, la barra de ayuda, los avisos y la
pantalla de guardado y carga, los nombres de los modos, los mensajes CHECK!,
los tutoriales, las opciones, el selector de canciones y sus listas, los
resultados, la sala (objetos, nombres, reloj), Conectar, Cantar, Vestir, el
álbum (menú y 44 capturas de eventos con su bocadillo), los títulos de
canción sobre las ilustraciones (grande y pequeño), los créditos de letra y
música, los nombres de los cortes especiales y los créditos finales.

Criterios:

- Los títulos de canción en japonés se escriben en romaji en los dos idiomas
  (*Fuwa Fuwa Time*, *Watashi no Koi wa Hotchkiss*...).
- En los créditos finales se traducen cargos, encabezados, empresas y títulos;
  los nombres del reparto y de los autores de las canciones van en alfabeto
  latino (lecturas conocidas) y el resto de nombres del personal se dejan
  como en el original, en japonés, para no inventar lecturas.
- Los bocadillos de las capturas del álbum usan la línea traducida del evento
  correspondiente; si no cabe, una versión más corta.

Pendiente:

- Capturas del álbum que muestran menús o tutoriales (03, 05, 06, 07, 11),
  los rótulos pequeños dentro de las capturas de los tutoriales y algunos
  nombres de empresas de los créditos finales (se dejan en japonés).
- Rótulos que forman parte del escenario (pizarras, carteles, objetos de la
  sala, escenarios de Cantar): no se han tocado.
- Las cuatro páginas del tutorial de Vestir contienen solo un rótulo
  provisional sobre fondo blanco; parecen marcadores del juego original
  (traducido el rótulo; no se ha comprobado si el juego llega a mostrarlas).
- Ver en el juego las texturas nuevas: los paquetes se generan sin errores
  (0 texturas no encontradas), pero las pantallas no se han recorrido una a una.
- Revisión de estilo por hablantes nativos, sobre todo en los diálogos.
