# Backlog

Tareas pendientes con identificador estable. El estado comprobado y sus
evidencias están en [ROADMAP.md](ROADMAP.md); aquí solo se organiza el trabajo.

**Quién:**
- **Cloud**: posible sin datos del juego (Claude Code en GitHub, pull request).
- **Local**: necesita el PC de desarrollo (juego instalado desde la ISO, GPU, audio).
- **Usuario**: necesita al propietario (hardware, decisiones, cuentas, publicar).

**Estado:** `pendiente` · `en curso` · `hecho (pendiente de verificar)` · `hecho`.
Una tarea de Cloud se reclama abriendo un PR en borrador con su identificador
en el título; se cierra actualizando esta tabla en el mismo PR.

## Última versión: 0.9.3 (Windows y Linux)

Preparada el 2 de enero de 2027: sincronía de las notas como a 30 FPS, menú
F1 con todos los ajustes del lanzador y texturas HD desde el disco de PS3
del jugador ([notas](RELEASE_0.9.3.md)). La 0.9.2 (notas con la música,
online a FPS altos) se publicó el 30 de diciembre, la 0.9.1 (RecompLauncher)
el 29 y la 0.9.0, la primera de esta versión ES/EN, el 26. Android sigue en
la 0.9.0. La última del proyecto original es la 0.8.2
([notas](RELEASE_0.8.2.md)).

## P0 — Publicación y seguridad

| ID | Tarea | Quién | Estado |
| --- | --- | --- | --- |
| SEC-1 | Exportación con auditoría, hooks locales y parche reproducible de PSPRecomp (`docs/PUBLICACION.md`) | Local | hecho (2026-10-20); falta el primer push |
| SEC-2 | Incluir en el paquete la versión exacta de FFmpeg y el enlace a su código fuente (LGPL) en `tools/make_release.py` | Cloud | hecho (2026-10-25) |
| SEC-3 | Decidir sobre el icono derivado de ilustraciones oficiales y sobre distribuir `pspdecrypt` (claves de la consola) | Usuario | pendiente el icono. El 2 de enero de 2027 el usuario decidió publicar también `tools/kon-ps3-extract.exe` (G-14), que lleva las claves AES de los paquetes de PS3 y de PSP en `tools/ps3_disc/kon_ps3_extract.cpp`, como `pspdecrypt.exe`; la auditoría lo admite en el paquete de Windows |
| SEC-4 | GitHub: activar "Keep my email addresses private" y "Block command line pushes that expose my email"; protección de rama `main` (PR obligatorio, check *Publication audit*) | Usuario | pendiente |
| SEC-5 | Auditoría automática del paquete en `make_release.py` (llamar a `audit_public.py --release` y abortar si falla) | Cloud | hecho (2026-10-25) |
| SEC-6 | Versión independiente ES/EN (`fmercado24/K-ON-Houkago-Live-ES-EN`): actualizaciones e informes de errores apuntan a ella, la auditoría reconoce su identidad pública, README/LICENSE acreditan a EDGX73 y [PUBLICACION.md](PUBLICACION.md) describe el flujo (`origin` y `upstream`) | Local + Usuario | hecho (2026-12-23): repositorio creado por el usuario; `main` se sube con el historial del original. Falta SEC-4 en este repositorio |
| RL-1 | Soporte de RecompLauncher: `recomplauncher.json`, `--prepare`/`--play` en los dos lanzadores, sin actualizaciones propias con `RECOMPLAUNCHER=1` ([RECOMPLAUNCHER.md](RECOMPLAUNCHER.md)) | Local + Usuario | hecho (pendiente de verificar): falta publicar la 0.9.1, darla de alta en recomplauncher.com y probarla desde RecompLauncher |

## P1 — Infraestructura de desarrollo y pruebas

| ID | Tarea | Quién | Estado |
| --- | --- | --- | --- |
| INF-1 | Build de Linux de las partes portables (PSPRecomp, renderer de referencia, mezclador, lógica de FPS, parsers) y sus pruebas con CMake, para CI | Cloud | en curso: la build de Linux existe (`cmake/linux.cmake`, LNX-1) y `ctest` pasa 27/27 en local; falta prepararla para CI sin SDL3 del sistema (INF-3) |
| INF-2 | Compilación cruzada de `kon_host`/`kon_launcher` para Windows desde Linux con zig 0.15.2 (sin juego), en CI | Cloud | pendiente |
| INF-3 | Workflow de CI que ejecute INF-1/INF-2 en cada PR (solo lectura, sin publicar) | Cloud | pendiente |
| INF-4 | Tareas programadas: auditoría y pruebas locales diarias; resumen de PR abiertos | Local | pendiente |
| INF-5 | Probar una actualización real 0.1.0 → 0.1.1 desde GitHub | Local + Usuario | pendiente |

## P1 — Multiplataforma y Android ([ANDROID.md](ANDROID.md))

| ID | Tarea | Quién | Estado |
| --- | --- | --- | --- |
| AND-1 | Capa de plataforma (`src/platform/`, `docs/ANDROID.md` §2): archivos, espera, calendario, energía, bibliotecas, imágenes (PNG propio), red, audio, teclado/mandos, Discord y auriculares hechos sin cambiar Windows; quedan ventana/OSK, presentación, proceso/fallos y lanzador | Cloud (diseño y código) + Local (verificación con canción completa) | en curso (primera fase hecha, 2026-10-20) |
| AND-2 | SDK, NDK y JDK portables en `third_party/android`; toolchain CMake de Android | Local | hecho (2026-10-26): JDK 21 en `third_party/java`; SDK (`android-36`, `build-tools 36.0.0`, adb r37.0.1) y NDK 28.2.13676358 instalados en `%LOCALAPPDATA%\Programs\android-sdk`; toolchain en `cmake/android.toolchain.cmake` |
| AND-3 | Compilar `psprecomp_core` y el runtime portable para `arm64-v8a`; compilar el corpus generado para arm64 | Local | fase 0 hecha (2026-10-26): núcleo 8/8 y corpus 127/127 compilados **y enlazados** con el clang del NDK (`build/android_arm64`, sección 8 de `ANDROID.md`); probes sin ventana ejecutados en emulador x86_64; falta ejecutar arm64 en un móvil real |
| AND-4 | Arranque real del juego en Android (emulador x86_64): título, guardado, hub, canción y resultado; comparación exacta de fotogramas con Windows pendiente | Local + Usuario | parcial (2026-10-27) |
| AND-5 | App Android: superficie `ANativeWindow`, AAudio, táctil y mandos, selector de ISO (SAF), almacenamiento y Activity de juego | Cloud + Local | hecho x86_64 (2026-10-27); falta S24 arm64 |
| AND-6 | Opción A: `libkon_game.so` compilado en el PC desde la ISO/corpus y empaquetado en una APK personal (no publicada) | Local | hecho (2026-10-27): APK x86_64 probada, APK arm64 generada |
| AND-7 | Opción B (objetivo final): preparar el juego en el propio teléfono; estudio de viabilidad (compilador en el APK, tiempo, memoria, W^X) | Local | pendiente |
| AND-8 | `shaderInt64`: el renderer Android actual es CPU; Vulkan/Adreno queda para la fase de rendimiento | Local | no aplica a la primera APK jugable |
| AND-9 | SSE4.1: el runtime y el corpus compilan y ejecutan en x86_64 sin SSE específico; NEON sin medir | Cloud + Local | parcial |
| AND-ES-1 | Android con la traducción: crear los paquetes de idioma en el teléfono (hoy los crea Python en el PC y la APK no lo lleva) o importarlos desde el PC | Local | pendiente |
| AND-ES-2 | APK propia de esta versión: SDK/NDK/JDK en esta máquina, clave de firma propia e identificador de aplicación distinto del original para poder instalarse junto a él | Local + Usuario | pendiente |
| AND-ES-3 | Sincronía de las notas con la música (G-8) en Android: el parche lo aplica allí `tools/logic_rate_patch.cpp` (debe seguir idéntico a `apply_logic_rate_patch.py`), hacen falta los símbolos de host del módulo del juego (`android/host_symbols.cpp`) y medirlo con AAudio | Local | pendiente |
| LNX-1 | Versión de Linux de escritorio: ventana, entrada, audio y lanzador nativos ([LINUX.md](LINUX.md)) | Local + Usuario | hecho (2026-12-27): paquete `.tar.gz` auditado; desde un paquete limpio instala la ISO, prepara el juego y lo abre en español con audio (sección 13 de [ROADMAP.md](ROADMAP.md)). Se añade a la release 0.9.0. Falta probarlo en otra distribución, con mando físico y una canción completa |
| LNX-2 | Linux en distribuciones anteriores a 2022 (informe en RecompLauncher: «no corre en Linux»). `pspdecrypt` necesitaba `libcrypto.so.3` (OpenSSL 3) y las traducciones, Python 3.10, aunque el paquete promete glibc 2.31 y Python 3.8 (sección 16 de [ROADMAP.md](ROADMAP.md)) | Local + Usuario | hecho (pendiente de verificar): en un Ubuntu 20.04 limpio (glibc 2.31, OpenSSL 1.1, Python 3.8) el paquete 0.9.2 prepara el juego con las dos traducciones y lo abre en español; antes se paraba en «pspdecrypt failed… (code 127)». El informe resultó ser de SteamOS, con otra causa (LNX-3) |
| LNX-3 | Preparación en SteamOS: el compilador se cierra con el código 139 (SIGSEGV) con varias partes a la vez (informe de RecompLauncher: Ryzen Z2 Extreme, 21 GB, juego en una tarjeta SD; sección 16 de [ROADMAP.md](ROADMAP.md)) | Local + Usuario | hecho (pendiente de verificar): las partes que faltan se reintentan de una en una y el registro anota la máquina; probado con fallos simulados en Linux y con una preparación real en Linux y en Windows. La causa no se ha reproducido; falta que quien lo informó pruebe la 0.9.2 |

## P2 — Análisis con REA

| ID | Tarea | Quién | Estado |
| --- | --- | --- | --- |
| REA-1 | Registrar REA en Claude Code con alcance local del proyecto | Local | hecho (REA 6.7.0 en `third_party/rea`, ver [REA.md](REA.md)) |
| REA-2 | WSL2 + Ghidra 12.1.3 + ghidra-allegrex v21.4 + JDK 21; proyecto en `analysis/` (privado). La copia ET_EXEC (`tools/psp_prx_to_exec.py`) ya pasa la admisión del perfil PSP de REA | Usuario (permiso WSL2) + Local | pendiente |
| REA-3 | Piloto: comparar los llamadores de `0x088EAC44`/`0x088EAC3C` con los sitios conocidos del parche de FPS | Local | pendiente |
| REA-4 | Usar REA para errores de recompilación y fidelidad (texto, efectos, pantallas sin iconos) | Local | pendiente |

## P2 — Juego y fidelidad

| ID | Tarea | Quién | Estado |
| --- | --- | --- | --- |
| G-1 | Texturas 3D ampliadas a la resolución interna | Local | pendiente: 4× probado (130,9 frente a 160,3 FPS en la canción), no aceptado; probar 2× o un umbral de tamaño |
| G-2 | Iconos de botón en pantallas no escaneadas (historia, otros modos) | Local | en curso: volcado de 40 texturas (título, carga, sala, selector, hub del álbum) y 24 badges, todos ya en la tabla; 0 nuevos. Faltan las cinco secciones del álbum, OPTION, guardado real e historia |
| G-3 | Peor tramo de 2 s a 1088p (~155 FPS) en Humming Bird y Sunday Siesta | Local | pendiente |
| G-4 | Medir Fuwa Fuwa Time | Local | pendiente |
| G-5 | Herramientas de texto, gráficos con texto y fuentes para el paquete de español | Cloud + Local | hecho (2026-12-23): paquetes `es` y `en` ([PAQUETES_DE_IDIOMA.md](PAQUETES_DE_IDIOMA.md)) creados por el lanzador desde la ISO japonesa; idioma de interfaz y de juego por separado en F1. Probado en local con Vulkan: título, avisos, guardado, diálogos de la sala, CHECK! y tutorial de Tocar en los dos idiomas; F1 y Esc con teclado abren y cierran el menú en el juego, y el menú dibujado fuera del juego muestra las dos filas de idioma en español e inglés. Los tutoriales de los demás modos solo se han revisado fuera del juego |
| G-6 | Texturas con texto aún en japonés. Hecho (241 texturas por idioma, 0 no encontradas): opciones, selector de canciones, guardar/cargar, cinta de carga, resultados, sala, Conectar, Cantar, Vestir, álbum y 44 capturas de eventos, títulos de canción sobre las ilustraciones, créditos de canciones, cortes especiales y créditos finales. Falta: capturas de menús/tutoriales del álbum (03, 05-07, 11), rótulos dentro de las capturas de los tutoriales, rótulos del escenario (pizarras, carteles). El usuario ha revisado en el juego las ya traducidas (2026-12-23) y se ven bien | Local | en curso |
| G-7 | Ver en el juego los tutoriales de Álbum, Objetos, Reloj, Conectar y Cantar y el menú F1 en la ventana (con teclado y con START + SELECT del mando); revisión de estilo de las traducciones por hablantes nativos | Local + Usuario | pendiente |
| G-8 | Notas adelantadas respecto a la música en PC: la primera nota de Hello Little Girl (justo al empezar la música) salía siempre Bad y el resto se sentía «acelerado» (informe del usuario, 144 FPS con auriculares). La partitura iba 6–8 ticks (~110–140 ms) por delante de lo que se oye, a cualquier FPS, por la cola de audio del PC. Arreglo: `tools/apply_audio_sync_patch.py` (sección 14 de [ROADMAP.md](ROADMAP.md)) | Local + Usuario | hecho (pendiente de verificar): Windows y Linux; con pulsaciones automáticas al oír cada nota, 119 de 119 Perfect a 144 FPS (antes GAME OVER). Falta que el usuario lo pruebe jugando y llevarlo a Android (AND-ES-3) |
| G-9 | Online a FPS altos: unirse a una banda fallaba («No se pudo entrar en la banda») o el juego se quedaba en negro (informe del usuario). El juego espera cada mensaje PTP por separado y, a 144 FPS, dos seguidos llegaban en la misma lectura. Arreglo en `src/native_adhoc.cpp` (sección 15 de [ROADMAP.md](ROADMAP.md)); en red local los dos necesitan 0.9.2 | Local + Usuario | hecho (pendiente de verificar): con dos instancias a 144 FPS por la sala online, la versión anterior se quedó en negro al acabar la canción («Error de comunicación»); la nueva entra a la primera, juega la canción y vuelve a la sala del club. Falta probarlo entre dos PC (U-2) |
| G-10 | Cuadro del nombre de usuario de ¡Conectar! en japonés, y nombres con signos o letras sin ancho completo que el juego no puede dibujar en español e inglés | Local + Usuario | hecho (pendiente de verificar): el cuadro va en el idioma de la interfaz y el nombre se convierte a letras y números de ancho completo (`src/native_osk_text.hpp`, prueba `native_osk_user_name`). «Ana 12» se ve «ANA 1» y «josé», «JOSE» |
| G-11 | Fondos que «tiritan» a más de 30 FPS (informe del hermano del usuario): el movimiento del grupo y la cámara del escenario avanzaba a 30 Hz. Arreglo en el parche de FPS (`tools/apply_logic_rate_patch.py` y `tools/logic_rate_patch.cpp`) | Local + Usuario | hecho (pendiente de verificar): a 144 FPS la parte de arriba del escenario cambia en el 95 % de las capturas (antes el 36 %). Falta que lo vea quien lo informó |
| G-12 | El juego se sigue sintiendo acelerado a más de 30 FPS con la 0.9.2 (informe del usuario). Las ventanas de juicio son las mismas a cualquier FPS; a 30 la misma pulsación se juzga 26–40 ms más tarde (espera al fotograma, imagen de 33 ms). Arreglo: «Sincronía de las notas» (`rhythm_delay`, por defecto «Como a 30 FPS»: 1/30 − 1/FPS de retardo en las canciones), en el menú F1 y en RecompLauncher (sección 17 de [ROADMAP.md](ROADMAP.md)) | Local + Usuario | hecho (pendiente de verificar): con pulsaciones automáticas al oír cada nota, 144 FPS con la opción juzga igual que 30 FPS (119 Great en los dos; antes 119 Perfect a 144). Falta que el usuario lo pruebe jugando. Android sin cambios (AND-ES-3) |
| G-13 | Con la configuración fácil de RecompLauncher no aparece la ventana del lanzador y no se podía cambiar la tarjeta gráfica ni el renderizador. El menú F1 tiene ahora *Ajustes avanzados* (renderizador, tarjeta gráfica por su nombre, búfer de audio, Discord, aviso de versiones) con *Reiniciar para aplicar los cambios*, y *Controles* para reasignar botones; `recomplauncher.json` añade sincronía de las notas, tarjeta gráfica y renderizador (sección 17 de [ROADMAP.md](ROADMAP.md)) | Local + Usuario | hecho (pendiente de verificar): `native_menu_model_test`, `native_menu_test` y `ctest` de Linux 29/29. Falta verlo en la ventana del juego desde RecompLauncher |
| G-14 | Texturas HD a partir del disco de PS3 del jugador (*HD Ver.*): `tools/ps3_disc/kon_ps3_extract.cpp` saca su `std.cpk` y `tools/kon_ps3_hd.py` empareja las copias ampliadas con las texturas de la PSP; el juego las usa con Vulkan a escala mayor que 1 y las traducciones siguen ganando (sección 18 de [ROADMAP.md](ROADMAP.md)). Solo en Windows. El extractor lleva las claves AES de los paquetes de PS3 y PSP (ver SEC-3) | Local + Usuario | hecho (pendiente de verificar): 548 texturas (185 MB), `native_uvr_test` y `ctest` de Linux 30/30; en el juego se ven nítidas. Falta que el usuario lo pruebe con RecompLauncher |

## Necesitan al usuario o hardware

| ID | Tarea | Estado |
| --- | --- | --- |
| U-1 | Mandos físicos distintos de Xbox (DualShock 4, DualSense, Switch Pro, genéricos) | pendiente |
| U-2 | Multijugador entre dos PC reales (LAN y online, UPnP del router), también a 144 FPS con 0.9.2 en los dos (G-9) | pendiente |
| U-3 | Latencia de extremo a extremo con cámara o sensor | pendiente |
| U-4 | Revisión en NVIDIA RTX 5050 | pendiente |
| U-5 | Sesiones largas jugadas; revisión visual de la interfaz nítida | pendiente |
| U-6 | Confirmar jugando a mano la 0.7.0 en el Galaxy S24 Ultra: incidencia de Humming Bird de 0.6.0 (no se reproduce en las grabaciones completas de 0.7.0; no darla por cerrada) y revisión manual de la tarjeta «Tension Up!»/«Tension Down», fundidos y esperas a 60/120 FPS. Medido con el binario final en un Galaxy S24 Ultra (4× fija, objetivo 120 FPS, sin resolución adaptable, sin jugar a mano): Sunday Siesta 120,02 FPS y Humming Bird 120,10 FPS de media en pantalla, 15 y 4 fotogramas retrasados de unos 15.000 y máximo 16,6 ms. La actualización desde la 0.6.1 ya se comprobó en un Galaxy S24 Ultra con una copia de la app con otro identificador: conservó partida, ISO importada, ajustes y caché; preparar de nuevo recompiló 5 de 137 unidades en unos 25 s y el juego arrancó; una preparación completa con la 0.6.1 tardó unos 6 min 34 s. Faltan otros móviles, jugar a mano y la preparación desde cero con la 0.7.0 | pendiente |

### Tirón al entrar por primera vez en una canción (Android)

El usuario notó un tirón al empezar *Sweet Bitter Beauty Song* en el S24 Ultra, solo la
primera vez (20 de diciembre, 0.8.0). Hipótesis sin medir: una canalización de Vulkan que
no se prepara al arrancar (`ensure_pipeline` en `src/native_vulkan_graphics.hpp`; la lista
previa no incluye todas las combinaciones de `key()`). Medir con la caché vacía.
