## English

Notes now follow the music you hear, online play no longer hangs at high
frame rates, the Link! user name box is in your language, the stage no
longer jitters above 30 FPS, the Linux version works on older
distributions, and setting up survives a compiler crash.

### Changes

- **Notes in time with the music.** On PC the notes ran about 110–140 ms
  ahead of the music you hear, at any frame rate. A note right at the start
  of the music (the first one in Hello Little Girl) was always Bad, and
  songs felt rushed. Now the notes follow the music your PC has actually
  played.
- **Online: no more black screen (Windows).** At high frame rates two
  messages of the game could arrive together. Joining a band then failed, or the game stayed on a black screen and
  ended with a communication error, often right after a song. Each message
  now arrives on its own. **Both players need 0.9.2**: on a local network a
  0.9.2 player cannot join the band of a 0.9.1 player.
- **Link! user name.** The box that asks for your user name is now in the
  interface language and explains what to type. The name is saved with
  letters and digits, without accents, because those are the only
  characters the game can draw in Spanish and English.
- **The stage moves smoothly above 30 FPS.** In songs, the band, the stage
  and the camera moved 30 times a second while the rest of the picture moved
  every frame, so the backgrounds jittered. They now move every frame.
- **Linux: older distributions.** On Ubuntu 20.04, Debian 11, Linux Mint 20
  and other distributions from before 2022, setting the game up stopped at
  «pspdecrypt failed to decrypt EBOOT.BIN (code 127)»: the tool that
  decrypts the disc needed OpenSSL 3, which they don't have. It now carries
  what it needs. With Python 3.8 or 3.9 the Spanish and English
  translations could not be made either; now they can. OpenSSL is no longer
  needed; Python 3.8 or newer still is.
- **Setting up keeps going after a compiler crash.** On a SteamOS handheld,
  setting up stopped at «Compilation failed» when the compiler crashed
  while several parts of the game were compiling at once. Now the parts
  left are compiled again one at a time, and only a part that fails twice
  in a row stops it. `recomp_cache/compilacion.log` also records the
  processor, the free memory and the drive the game is on, to help with
  reports.

### Known limits

- Android stays on 0.9.0 for now: these fixes are not in the Android app
  yet.
- The rest is as in 0.9.1: on Linux there is no online game, no bug report
  from the menu, no Vulkan renderer and no automatic update yet.

### How to update

- **Windows:** the launcher offers the update when it opens.
- **Linux:** extract
  `K-On.Houkago.Live.Recompiled-v0.9.2-linux-x86_64.tar.gz` where you
  extracted the previous version. Your saves, settings and installed disc
  stay.
- Either way, the game is prepared again the first time (a few minutes).

## Español

Las notas van con la música que se oye, el juego online ya no se cuelga a
FPS altos, el cuadro del nombre de usuario de ¡Conectar! sale en tu idioma,
el escenario ya no tiembla a más de 30 FPS, la versión de Linux funciona en
distribuciones más antiguas y la preparación aguanta un fallo del
compilador.

### Novedades

- **Notas a tiempo con la música.** En PC las notas iban unos 110–140 ms por
  delante de la música que se oye, a cualquier FPS. Una nota justo al empezar
  la música (la primera de Hello Little Girl) salía siempre Bad, y las
  canciones se sentían aceleradas. Ahora las notas siguen la música que tu PC
  ya ha reproducido.
- **Online: sin pantalla en negro (Windows).** A FPS altos podían llegar
  juntos dos mensajes del juego. Entonces fallaba unirse a una banda («No se
  pudo entrar en la banda»), o el juego se quedaba en negro y acababa en un
  error de comunicación, muchas veces justo al terminar una canción. Ahora
  cada mensaje llega por separado. **Los dos jugadores necesitan la 0.9.2**:
  en red local, un jugador con 0.9.2 no puede unirse a la banda de uno con
  0.9.1.
- **Nombre de usuario de ¡Conectar!** El cuadro que pide el nombre sale en
  el idioma de la interfaz y explica qué escribir. El nombre se guarda con
  letras y números, sin acentos, porque son los únicos caracteres que el
  juego dibuja bien en español e inglés.
- **El escenario se mueve suave a más de 30 FPS.** En las canciones, el
  grupo, el escenario y la cámara se movían 30 veces por segundo mientras el
  resto de la imagen lo hacía en cada fotograma, y los fondos temblaban.
  Ahora se mueven en cada fotograma.
- **Linux: distribuciones más antiguas.** En Ubuntu 20.04, Debian 11, Linux
  Mint 20 y otras distribuciones anteriores a 2022, la preparación se paraba
  en «pspdecrypt falló al descifrar EBOOT.BIN (código 127)»: la herramienta
  que descifra el disco necesitaba OpenSSL 3, que esas distribuciones no
  traen. Ahora lleva dentro lo que necesita. Con Python 3.8 o 3.9 tampoco
  se podían crear las traducciones al español y al inglés; ahora sí. Ya no
  hace falta OpenSSL; Python 3.8 o posterior, sí.
- **La preparación sigue tras un fallo del compilador.** En una consola
  portátil con SteamOS, la preparación se paraba en «La compilación ha
  fallado» cuando el compilador se cerraba de golpe con varias partes del
  juego compilándose a la vez. Ahora las partes que faltan se vuelven a
  compilar de una en una, y solo la detiene una parte que falla dos veces
  seguidas. `recomp_cache/compilacion.log` anota además el procesador, la
  memoria libre y la unidad donde está el juego, para ayudar con los
  informes.

### Limitaciones conocidas

- Android sigue en la 0.9.0 por ahora: estos arreglos aún no están en la
  app de Android.
- El resto, como en la 0.9.1: en Linux aún no hay juego online, informe de
  fallos desde el menú, renderer Vulkan ni actualizaciones automáticas.

### Cómo actualizar

- **Windows:** el lanzador ofrece la actualización al abrirse.
- **Linux:** descomprime
  `K-On.Houkago.Live.Recompiled-v0.9.2-linux-x86_64.tar.gz` donde
  descomprimiste la versión anterior. Tus partidas, ajustes y disco
  instalado se conservan.
- En los dos casos, la primera vez el juego se prepara de nuevo (unos
  minutos).
