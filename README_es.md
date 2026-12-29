# Spotify Switch

Cliente no oficial de Spotify para Nintendo Switch. Reproduce la música **en la
propia consola**: es un port de [3DSpotify](https://github.com/davidabejon/3DSpotify)
a Switch, no un control remoto de otro dispositivo.

[English](README.md)

> [!WARNING]
> **Léelo antes de usarla**
>
> - Es un proyecto independiente, sin afiliación ni respaldo de Spotify AB. No
>   usa la Web API oficial para reproducir: habla el protocolo de los propios
>   clientes de Spotify, descarga el audio cifrado y lo descifra. Es muy probable
>   que incumpla los términos de uso de Spotify, y **tu cuenta podría quedar
>   limitada o cerrada**. Úsala bajo tu responsabilidad.
> - Necesita una cuenta **Premium**.
> - A algunas cuentas Premium, al parecer las más recientes, se les niega la
>   clave de audio: el inicio de sesión y la búsqueda funcionan, pero todas las
>   canciones fallan con `Audio key refused (0x0001)`
>   ([librespot#1649](https://github.com/librespot-org/librespot/issues/1649)).

> [!NOTE]
> **Estado del port:** compila y llega a la pantalla de inicio de sesión en un
> emulador. Aún no se ha probado en una consola real, y la reproducción tampoco.

## Requisitos

- Una Nintendo Switch capaz de ejecutar homebrew (por ejemplo con Atmosphère) y Wi-Fi.
- Una cuenta de Spotify Premium.

## Instalación

Copia `spotify-switch.nro` a `/switch/spotify-switch/` en la tarjeta SD y ábrelo
desde el Homebrew Menu. Los ajustes y las descargas se guardan en esa carpeta.

Las versiones hasta la 0.1.x son la antigua app de control remoto, no este cliente.

## Iniciar sesión

En el primer arranque la consola muestra un código y un QR. Abre
`spotify.com/pair` en el móvil o el ordenador, inicia sesión, escribe el código y
acepta, o escanea el QR. La credencial se guarda en la SD.

## Qué hace

- **Inicio:** Canciones que te gustan, tus descargas y tus listas recientes.
- **Búsqueda:** canciones, artistas, álbumes y listas.
- **Reproducción:** controles, avance, volumen, aleatorio, repetición, cola y letra.
- **Descargas y modo sin conexión.** Una vez sin conexión, la app sigue así,
  también al reabrirla, hasta que pulses **Reintentar conexión**. Las descargas quedan cifradas y solo suenan
  en la consola y con la cuenta que las hizo.
- Español e inglés.

## Controles

| Botón | Acción |
|---|---|
| **A** | Abrir, reproducir, pausar |
| **B** | Volver |
| **X** | Ficha de la canción; letra en la pestaña de reproducción |
| **Y** | Buscar, cola o aleatorio, según diga la barra de botones |
| **L / R**, **ZL / ZR** | Cambiar de pestaña |
| **Cruceta / stick izquierdo** | Moverse; en reproducción, cambiar de pista y volumen |
| **−** | Cambiar de idioma |
| **+** | Salir |

La barra inferior indica qué hace cada botón en la pantalla actual. En modo
portátil todo se puede usar también con el táctil.

## Letras

Las letras vienen de [LRCLIB](https://lrclib.net), un tercero ajeno a Spotify.
Con el ajuste activado (por defecto), la app le envía el título, artista, álbum y
duración de cada pista que reproduces. Se desactiva en
**Ajustes → Reproducción → Letras**.

## Compilar

Instala [devkitPro](https://devkitpro.org/) con `switch-dev`, además de los
paquetes `switch-sdl2` y `switch-sdl2_ttf`, y Python 3. **libnx debe ser 4.10.0 o
posterior**: lo compilado con una anterior se cierra con error en el firmware y
Atmosphère actuales.

```sh
python tools/fetch_deps.py   # mbedTLS 3.6.7, stb_vorbis, qrcodegen
make
```

Genera `spotify-switch.nro` en la raíz del repositorio.

## Estructura

```
source/           núcleo: bucle principal, sesión, reproductor, cola, audio
source/platform/  protocolo de Spotify, red, almacenamiento
source/ui/        pantallas y componentes
source/compat/    lo que el código necesita de libctru y citro2d, sobre libnx y SDL2
source/lang/      textos en español e inglés
docs/STYLES.md    guía de estilo visual
```

## Licencia y créditos

- Apache License 2.0, ver [LICENSE](LICENSE). Autor: David Abejón.
- Port de [3DSpotify](https://github.com/davidabejon/3DSpotify), que parte de
  [SpotiBacan](https://github.com/ohquebacan/spotibacan) de
  [ohquebacan](https://github.com/ohquebacan). Ver [NOTICE](NOTICE).
