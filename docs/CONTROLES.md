# Controles del port para PC

Abre `K-On Houkago Live Recompiled.exe` (el lanzador prepara el juego desde tu
ISO la primera vez) o el ejecutable del juego. La ventana debe tener el foco.
**F1 abre el menú de la partida**, donde está también esta guía.

## Menú de la partida

Se abre con F1 o manteniendo **START + SELECT un segundo** con cualquier mando.
En Android se abre además con el engranaje de la pantalla o con Atrás. Permite
activar o desactivar la calidad automática, cambiar los FPS, la sincronía de
las notas, la resolución interna, los idiomas y las estadísticas en pantalla,
reasignar los botones, reportar un fallo y salir al lanzador.

- Cruceta, stick o flechas para moverse y cambiar valores. A o Intro acepta. B
  o Esc vuelve. También funciona con ratón o táctil.
- El juego queda en pausa. Si había una canción en marcha, al volver hay una
  cuenta atrás de 3 segundos. En partidas locales o en línea no se pausa.
- Salir al lanzador pide confirmación: lo no guardado en el juego se pierde.
- **Sincronía de las notas** (Windows y Linux). Por encima de 30 FPS la
  pulsación llega antes al juego que a 30 (la imagen cambia más a menudo y el
  juego lee los botones más veces por segundo), y las canciones se sienten
  aceleradas. «Como a 30 FPS», la opción por defecto, retrasa los botones en
  las canciones esa diferencia: 26 ms a 144 FPS, 17 ms a 60 y nada a 30.
  «Sin retardo» juzga al instante, y también hay pasos de 10 a 60 ms. Se
  aplica al momento.
- **Ajustes avanzados** tiene lo mismo que la ventana del lanzador, para
  cuando el juego se abre sin ella (por ejemplo, con la configuración fácil de
  RecompLauncher): renderizador, tarjeta gráfica (automática, integrada,
  dedicada o cada una por su nombre), búfer de audio, Discord y el aviso de
  versiones nuevas. Se guardan al momento en `config/settings.ini` y se
  aplican al reiniciar el juego: el menú ofrece **Reiniciar para aplicar los
  cambios**, igual que al cambiar de idioma.
- Cambiar a mano los FPS o la resolución desactiva la calidad automática.
- En Android, la calidad automática usa los hercios de la pantalla y la máxima
  resolución que vaya fluida. Si el sistema limita la pantalla a 60 Hz, la
  aplicación lo avisa; activa la opción de pantalla fluida (Smooth Display) en
  los ajustes del sistema. En la AYN Thor se llama «Pantalla fluida» y está en
  Ajustes > Pantalla.

## Teclado

| Control PSP | Tecla |
| --- | --- |
| Cruceta arriba / abajo / izquierda / derecha | Flechas |
| Triángulo △ | S |
| Círculo ○ | X |
| Cruz × | Z |
| Cuadrado □ | A |
| L | Q |
| R | W |
| START | Enter |
| SELECT | Retroceso (Backspace) |
| Stick arriba / izquierda / abajo / derecha | I / J / K / L |

Se pueden mantener varias teclas a la vez. El stick admite diagonales; las
direcciones opuestas se cancelan. El stick de teclado alcanza el extremo de
cada eje, mientras que un mando puede dar posiciones intermedias.

Las etiquetas de los diálogos siguen mostrando botones PSP: **○ corresponde a
X del teclado** y **× corresponde a Z**. El botón de confirmar/volver lo decide
cada pantalla del juego: la barra inferior muestra cuál es cuál. En la
traducción inglesa aparece «✕ Enter / ○ Back» (Z confirma, X vuelve); en
japonés puede invertirse. START y SELECT conservan su significado original:
no todas las pantallas del juego responden a ellos.

El mapeo cubre todos los controles de juego de PSP. HOME, brillo, volumen,
interruptor WLAN y encendido son controles del sistema de la consola y no
acciones enviadas al juego. El cierre y el volumen se gestionan desde Windows.
Los botones se reasignan en **Controles** del menú F1: elige el dispositivo
(teclado, Xbox, PlayStation, Nintendo o genérico), muévete a una acción y
cambia su botón con ←/→; en el teclado también puedes pulsar Intro y después la
tecla nueva (Esc cancela). Se guarda al momento en `config/controls.ini` y se
aplica sin reiniciar. También se puede editar ese archivo a mano (ver README).

El port está en beta: si una función pendiente detiene el juego, el juego deja
`ultimo_fallo.txt` junto a su carpeta y el lanzador ofrece reportarlo. Una parada del
port no debe confundirse con un fallo de tecla.
