# Frame Tap U 0.1 (experimental, solo video)

Homebrew para Wii U (Aroma) que muestra en el televisor y el GamePad el video de una
Nintendo Switch con [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap).

**Estado: todavia no se ha compilado con devkitPro ni probado en una Wii U.**
Solo el receptor de red (`src/sft.c`) se probo en PC, contra una Switch simulada.

## Compilar

Elige una forma. El resultado es `frametap.wuhb`.

1. **Docker** (en la carpeta del proyecto):

       docker build -t frametap-builder .
       docker run --rm -v "$PWD":/project frametap-builder make

2. **GitHub Actions**: sube esta carpeta a un repositorio (incluida `.github`),
   abre Actions > build y descarga `frametap-wuhb`.
3. **devkitPro instalado**: `dkp-pacman -S wiiu-dev ppc-freetype` y luego `make`.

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

## Limitaciones de la 0.1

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

## Licencia

GPL-3.0-or-later (ver `LICENSE`). `src/font.c`, `src/font.h` y `src/shaders/` vienen de
[Moonlight Wii U](https://github.com/GaryOderNichts/moonlight-wiiu); `src/video.c` se basa
en su decodificador y renderizado. El receptor de red es codigo propio y no incluye
codigo de Switch Frame Tap.
