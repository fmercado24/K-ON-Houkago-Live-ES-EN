# RecompLauncher

[RecompLauncher](https://recomplauncher.com) instala, configura y abre
recomps desde una sola aplicación. Lee el archivo
[`recomplauncher.json`](../recomplauncher.json) de la raíz del repositorio,
que los dos scripts de empaquetado copian arriba de cada paquete, junto al
programa (`tools/make_release.py` en los dos zip de Windows,
`tools/make_release_linux.py` en el `.tar.gz` de Linux). Su formato está en
la [documentación de RecompLauncher](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md)
y en su [esquema](https://recomplauncher.com/schema/recomplauncher.json).

## Qué hace RecompLauncher con el juego

1. Pide la imagen del disco del jugador (`.iso` o `.cso`). La ISO japonesa
   ULJM-05709 aparece como verificada: su tamaño y CRC-32 son los de la
   entrada de [Redump](http://redump.org/disc/88260/) (la edición original y
   la *PSP the Best* ULJM-08048 son la misma imagen).
2. Ejecuta `--prepare --game=<imagen>`: el lanzador instala el disco y
   prepara el juego sin ventana. Sin la imagen (`keeps_copy`), `--prepare`
   vuelve a preparar el juego desde el disco ya instalado, que es lo que hace
   RecompLauncher tras cada versión nueva.
   Si el jugador añade también su disco de PS3 *K-On! Houkago Live!! HD
   Ver.* en *Add-ons* (entrada opcional `ps3`, solo para Windows por ahora),
   RecompLauncher pasa además `--ps3-disc=<imagen>` y la preparación crea las
   texturas HD (sección 18 de [ROADMAP.md](ROADMAP.md)). Sin esa entrada,
   RecompLauncher quita el argumento entero.
3. Abre el juego con `--play`.
4. Edita `config/settings.ini` con los ajustes de su página (idioma del
   juego, idioma de la interfaz, FPS, sincronía de las notas, ventana,
   contador de FPS, tarjeta gráfica y renderizador) y hace copia de
   `userdata/ms0/PSP/SAVEDATA`.

Con la configuración fácil, RecompLauncher abre el juego con `--play` y la
ventana del lanzador no aparece. Por eso el menú F1 del juego tiene también
los ajustes que solo estaban en esa ventana (*Ajustes avanzados*: renderizador,
tarjeta gráfica por su nombre, búfer de audio, Discord y aviso de versiones) y
la reasignación de botones. Los que necesitan reiniciar el juego se aplican con
*Reiniciar para aplicar los cambios*, igual que al cambiar de idioma: en
Windows, con `--play`, el juego sale con el código 75 y el lanzador lo vuelve a
abrir; en Linux el juego se vuelve a ejecutar en el mismo proceso.

RecompLauncher pone `RECOMPLAUNCHER=1` en el entorno. Con ella el lanzador no
busca actualizaciones propias (`src/update_dialog.hpp`, `src/launcher_ui.hpp`
y `offer_update_headless` en `src/launcher.cpp`): las instala RecompLauncher,
que después vuelve a ejecutar `--prepare`.

## Opciones del lanzador

Las dos versiones del lanzador (`src/launcher.cpp` y
`src/launcher_linux.cpp`) comparten la lógica de `src/native_prepare.hpp`.
Sin estas opciones el lanzador funciona igual que antes.

| Opción | Qué hace | Código de salida |
| --- | --- | --- |
| `--prepare --game=<imagen>` | Comprueba la imagen, la instala y prepara el juego. Escribe líneas `progress <0-1> <texto>` | 0 si está listo; 3 con `wrong-input game <motivo>` si la imagen no es del juego; 1 en otro fallo, con el motivo en la última línea |
| `--prepare --game=<imagen> --ps3-disc=<imagen de PS3>` | Igual, y además saca del disco de PS3 las texturas HD (solo en Windows; en Linux lo avisa y sigue). La opción va siempre unida con `=` | Los mismos; 3 con `wrong-input ps3 <motivo>` si la imagen de PS3 no es la del juego |
| `--prepare` | Prepara el juego desde el disco ya instalado. Si ya está preparado escribe `progress 1 Already built` | 0; 4 si no hay disco instalado |
| `--play` | Abre el juego preparado en una ventana y devuelve su código de salida | El del juego (0 o 2 al salir normalmente); 20 si falta preparar el juego |

`--prepare` borra primero `recomp_cache/prepared.txt` y lo vuelve a escribir
solo al terminar bien. Es el archivo `prepare.done` del JSON: una
preparación cortada nunca parece terminada. `KON_GAME_EXTRA_ARGS` también se
aplica a `--play`, para las pruebas automáticas.

Para cambiar de idioma el juego se reinicia. En Linux lo hace con `execv`
(el mismo proceso). En Windows, abierto con `--play`, sale con el código 75
(`kGameRestartExit` en `src/recomplauncher.hpp`) y el lanzador lo vuelve a
abrir. Así RecompLauncher sigue esperando al mismo proceso.

## Al cambiar algo

- Un ajuste nuevo de `settings.ini` que deba verse en RecompLauncher va en
  `settings` del JSON, con las mismas claves y valores que escribe el juego.
- Cambiar de sitio las partidas, el disco instalado o los registros obliga a
  cambiar `saves` o `folders` en el mismo commit. Las partidas se emparejan
  por posición: cambia la ruta en su sitio, sin dejar la antigua.
- `tools/tests/test_recomplauncher.py` comprueba que el JSON coincide con los
  nombres de los programas, las opciones de los lanzadores, el archivo de
  `done`, el código 20 y las claves que lee el juego.
- Para validarlo contra el esquema:
  `python -m pip install jsonschema` y
  `python -c "import json,jsonschema,urllib.request; jsonschema.validate(json.load(open('recomplauncher.json')), json.load(urllib.request.urlopen('https://recomplauncher.com/schema/recomplauncher.json')))"`.

## Lo que aún no cumple

De los [Recomp Standards](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md):

- No lee imágenes CHD (solo ISO y CSO).
- Linux se publica como `.tar.gz`, no como AppImage. RecompLauncher lo
  acepta como alternativa.
- Todo se guarda en la carpeta del juego. No usa `{data}`
  (`RECOMPLAUNCHER_DATA`).
- No usa `RECOMPLAUNCHER_MODE` ni `RECOMPLAUNCHER_PAD`, ni Recomp
  Achievements.
