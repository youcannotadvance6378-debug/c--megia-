# Frame Tap U 0.5.3 (experimental, solo video)

<img width="1344" height="756" alt="1796867020686" src="https://github.com/user-attachments/assets/6eec8b51-559f-4e5a-b78a-ff2df7adf459" />


Homebrew para Wii U (Aroma) que muestra en el televisor y el GamePad el video de una
Nintendo Switch con [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap).

**Estado:** la 0.1 compilo con GitHub Actions y mostro video en consolas reales, con un
retraso de unos 0,8 s al salir de un juego. **La 0.2 todavia no se ha compilado para
Wii U ni probado en consola.** En PC se probaron el receptor de red y la cola.

## Cambios en la 0.5.3
- **"Paquete no valido":** ya no desconecta por un paquete que no se entiende o no cabe (audio enorme, video muy grande, medidas raras):
  se descarta su contenido y se sigue (si era video, se pide un cuadro completo). Solo se desconecta si se pierde la sincronia.
  Lo descartado y lo no valido quedan anotados, con los 32 bytes de la cabecera, en `sd:/wiiu/apps/frametap/error.txt`.
- **Cuelgue al cerrar ("Menu de Wii U" sin llegar al menu):** la app anota cada paso de la salida en `salida.txt`
  (se reescribe en cada cierre). Si se cuelga, la ultima linea dice en que paso se quedo.
- El audio (SDL2) solo se inicia al conectar con el audio activado. Con el audio desactivado (boton - en el menu) la app
  no toca SDL: sirve para comprobar si el cuelgue al cerrar tiene que ver con el audio.

## Cambios en la 0.5.2
- **Corregido el parpadeo del mando** (la Switch lo conectaba y desconectaba sin parar): la app tomaba el aviso "acepto mando"
  de cada paquete por separado y lo perdia cuando llegaba un paquete sin ese bit. Ahora aguanta 3 s sin nuevas cabeceras con el bit.

## Cambios en la 0.5.1
- **Corregido:** la 0.5 nunca detectaba que la Switch aceptaba mando (el receptor descartaba el bit 128 de las cabeceras
  antes de que la app lo leyera). Ahora `mando` pasa a `SI` cuando la Switch lo acepta.
- Nueva opcion previa a conectar: **+** activa o desactiva el mando (se guarda en `mando.txt`), como - para el audio y Y para la red.
- El medidor muestra la version real y el estado del mando: `SI`, `app`, `off` (desactivado por ti) o `Switch no` (la Switch no lo acepta).
- Al pulsar B ya no dice "Se perdio la conexion" sino "Desconectado".

## Cambios en la 0.5
- **Controles:** el GamePad manda sus botones y sticks a la Switch (mensaje "SFTI", como el visor de PC).
  Requiere activar **"Controls from the viewer"** en Switch Frame Tap, en la Switch; si no, la app lo detecta y no envia nada.
- Correspondencia: A, B, X, Y, L, R, ZL, ZR, +, -, cruceta, sticks y sus pulsaciones iguales; el boton **TV** hace de HOME de la Switch.
  Sin Captura, giroscopio ni tactil.
- Mientras el mando esta activo, B/X/Y ya no son de la app. **Mantén + y - 1 segundo** para cambiar entre "mando" y "app"
  (en modo app: B desconectar, X medidor, Y audio). El medidor dice `mando SI`, `mando app` o `mando no`.
- Al desconectar, la app suelta el mando en la Switch. Si la app se cuelga, la Switch lo suelta sola a los 0,5 s y lo desconecta a los 3 s.
- Todavia no se ha probado en la consola.

## Cambios en la 0.4.1
- Audio mas estable: en la 0.4 el sonido se pausaba y se vaciaba la cola decenas de veces por sesion (medido en el CSV).
  Ahora no se pausa al quedarse sin datos, acumula 100 ms antes de empezar, y si se atrasa mas de 250 ms salta un solo paquete.
  En el CSV, `audio_vacios` es solo informativo.

## Cambios en la 0.4
- **Audio** de la Switch (PCM 48 kHz estereo; en la Switch debe estar activo "Game audio"). Se reproduce con SDL2.
  Boton **-** activa/desactiva el sonido (se guarda en audio.txt). Si el sonido va a tirones o con retraso, el
  CSV trae `audio_cola_ms`, `audio_vacios` y `audio_resync`.
- El modo de red por defecto es 512K; la tecla Y ya no pasa por 64K (peor en las pruebas).
- **Compilar necesita** el paquete `wiiu-sdl2`. La 0.4 todavia no se ha compilado ni probado en la consola.

## Cambios en la 0.3
- El medidor y el CSV guardan la **resolucion** recibida y el **nombre** de cada opcion de red rechazada.
- Nuevo modo de red **64K** (Y lo alterna; red.txt = 3).
- Medidor mas pequeno (3 lineas cortas) para tapar menos imagen.
- La 0.3 todavia no se ha compilado para la consola: se comprueba con GitHub Actions.

## Cambios en la 0.2

- Recepcion y decodificacion en hilos separados, con una cola muy corta.
- Tres modos de red, con **Y** en el menu: `basica (como 0.1)` (mismas opciones de
  socket que la 0.1), `mejorada 128K` (inicial) y `mejorada 512K`. Las mejoradas usan
  memoria extra de red y opciones TCP, como hace Moonlight.
- Medidor en pantalla (**X** lo oculta) y registro en `sd:/wiiu/apps/frametap/stats.csv`
  (cada sesion se agrega al final).

### El medidor

| Campo | Significado |
|---|---|
| video / audio Mbps | datos recibidos por segundo |
| llegan / decod / vistos | cuadros por segundo recibidos, decodificados y dibujados |
| decod ms | tiempo por cuadro (a 60 fps hay 16,7 ms) |
| cola llena % | tiempo en que la red espero porque no habia hueco para el video |
| en Switch ms | antiguedad del cuadro en la Switch al enviarlo (no es el retraso total) |

Pistas, no pruebas: **cola llena alta** y decod cerca de 16 ms o mas apuntan a la
decodificacion; **cola llena casi 0** y pocos cuadros mientras sube "en Switch" apuntan
a la red o al envio. "llegan" menor que 60 tambien es normal si el juego va a 30 fps.

### Como comparar

La misma escena, 720p Low, 30 a 60 s por modo; **B** para desconectar, **Y** para cambiar
de modo y **A** para volver a conectar. El modo basico ya incluye los hilos separados:
para comparar con la 0.1 completa, usa el `.wuhb` antiguo.

## Compilar

Elige una forma. El resultado es `frametap.wuhb`.

1. **Docker** (en la carpeta del proyecto):

       docker build -t frametap-builder .
       docker run --rm -v "$PWD":/project frametap-builder make

2. **GitHub Actions**: sube esta carpeta a un repositorio (incluida `.github`),
   abre Actions > build y descarga `frametap-wuhb`.
3. **devkitPro instalado**: `dkp-pacman -S wiiu-dev ppc-freetype wiiu-sdl2` y luego `make`.

Si falla, copia el primer error completo.

## Usar

1. Wii U: copia `frametap.wuhb` a `sd:/wiiu/apps/`.
2. Switch: instala Switch Frame Tap. En su app: Connection = **Network**,
   Max resolution = **720p**, calidad **Low** para empezar. Reinicia la consola.
3. Las dos en la misma red. Un adaptador LAN en la Wii U es lo recomendable.
4. Cierra el visor de PC o Android si esta abierto (la Switch atiende a uno solo).
5. Abre Frame Tap U, escribe la IP de la Switch con la cruceta y pulsa **A**.
6. Abre un juego en la Switch (el modulo tarda unos 30 s tras encender).

**B** desconecta. **HOME** sale. La IP se guarda en `sd:/wiiu/apps/frametap/ip.txt`.

## Limitaciones

- Sin audio (se recibe y se descarta) y sin control de la Switch.
- Sin busqueda automatica ni reconexion automatica.
- Hay que jugar con los mandos conectados a la Switch.
- Los colores pueden verse algo distintos: el shader es el de Moonlight y no se ha
  ajustado al formato de color de la Switch.
- Paquetes de video de mas de 2 MB cortan la conexion.

## Que comprobar en la primera prueba

1. La app abre y muestra la pantalla de la IP.
2. Dice "Conectado" y aparece imagen al abrir un juego.
3. Fluidez y retraso en un menu y en un juego con mucho movimiento.
4. Bloques, parpadeos, cortes o cuelgues, y cuanto tarda en pasar.
5. B y HOME responden.

## Pruebas en PC

    python3 tests/test_sft.py
    cc -pthread tests/queue_test.c src/queue.c -o /tmp/queue_test && /tmp/queue_test

## Licencia

GPL-3.0-or-later (ver `LICENSE`). `src/font.c`, `src/font.h` y `src/shaders/` vienen de
[Moonlight Wii U](https://github.com/GaryOderNichts/moonlight-wiiu); `src/video.c` se basa
en su decodificador y renderizado, y `src/net.c` en su configuracion de red. El receptor de red es codigo propio y no incluye
codigo de Switch Frame Tap.

## Créditos

- **Yesica landay**: idea, pruebas en hardware real y dirección del proyecto.
- **Claude** (Anthropic): código del cliente (protocolo, video, audio, controles).
- **Gemini** (Google): imagen del banner.
- **ChatGPT** (OpenAI): texto de presentación del proyecto.
- Protocolo del emisor: [switch-frame-tap](https://github.com/TomasUribe/switch-frame-tap).
- Fuente, shaders y video: [Moonlight Wii U](https://github.com/GaryOderNichts/moonlight-wiiu) (GPL-3.0).
