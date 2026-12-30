<h1 align="center">
  <img src="assets/banner.png" alt="Spotify Switch" width="424">
</h1>

<p align="center">
  Cliente no oficial de Spotify para Nintendo Switch
</p>

<p align="center">
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases/latest"><img src="https://img.shields.io/github/v/release/davidabejon/spotify-switch-remote?label=Versi%C3%B3n&color=1DB954" alt="Versión"></a>
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases"><img src="https://img.shields.io/github/downloads/davidabejon/spotify-switch-remote/total?label=Descargas%20en%20GitHub&color=007EC6" alt="Descargas en GitHub"></a>
  <a href="https://hb-app.store/switch/SpotifySwitchRemote"><img src="https://img.shields.io/badge/dynamic/regex?url=https%3A%2F%2Fswitch.cdn.fortheusers.org%2Frepo.json&search=%22SpotifySwitchRemote%22%5B%5E%7B%7D%5D%2A%3F%22app_dls%22%3A%20%3F%28%5B0-9%5D%2B%29&replace=%241&color=E60012&label=Descargas%20en%20HB%20App%20Store" alt="Homebrew App Store"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/davidabejon/spotify-switch-remote?label=Licencia&color=8A8A8A" alt="Licencia"></a>
</p>

<p align="center">
  <a href="https://github.com/davidabejon/spotify-switch-remote/releases/latest"><b>Descargar</b></a> ·
  <a href="#instalación"><b>Instalar</b></a> ·
  <a href="README.md"><b>English</b></a>
</p>

<p align="center">
  <img src="assets/playing.png" alt="Reproduciendo" width="420">
  <img src="assets/search.png" alt="Resultados de búsqueda" width="420">
</p>

> [!WARNING]
> **Compatibilidad de cuentas de Spotify**
>
> A algunas cuentas Premium, al parecer las más recientes, se les niega la clave
> de audio: el inicio de sesión y la búsqueda funcionan, pero todas las canciones
> fallan con `Audio key refused (0x0001)`, aunque la cuenta suene con normalidad
> en las apps oficiales.
>
> Es una restricción de Spotify que afecta a todos los clientes basados en
> librespot
> ([librespot#1649](https://github.com/librespot-org/librespot/issues/1649)), no
> un problema de la app ni de tu consola. Solo afecta a la reproducción en la
> consola: el [control remoto](#control-remoto) funciona con todas las cuentas
> Premium, incluidas estas.

## Descripción

Spotify Switch reproduce la música **en la propia consola**: vincula la cuenta
desde la consola, busca canciones, artistas, álbumes y listas, y reproduce el
audio en local con las carátulas. También puede
[controlar otro dispositivo](#control-remoto) mediante Spotify Connect.

Es un port de [3DSpotify](https://github.com/davidabejon/3DSpotify) a Nintendo
Switch.

## Requisitos

- Cuenta de Spotify **Premium**.
- Una Nintendo Switch capaz de ejecutar homebrew (por ejemplo con Atmosphère) y
  Wi-Fi.
- Para compilar: devkitPro con `switch-dev`, `switch-sdl2` y `switch-sdl2_ttf`,
  libnx 4.10.0 o posterior y Python 3.

## Instalación

### Homebrew App Store

La app aparece como
[Spotify Switch Remote](https://hb-app.store/switch/SpotifySwitchRemote).

> [!IMPORTANT]
> La tienda todavía ofrece la versión 0.1.3, la antigua app de control remoto, no
> este cliente. Hasta que se actualice, instálala manualmente.

### Manualmente

1. Descarga `spotify-switch.nro` de la
   [última versión publicada](https://github.com/davidabejon/spotify-switch-remote/releases/latest).
2. Cópialo a `SD:/switch/spotify-switch/`.
3. Ábrelo desde el Homebrew Menu.

Los ajustes y las descargas se guardan en esa carpeta.

## Uso de la app

### Iniciar sesión

En el primer arranque la consola muestra un código y un QR. Abre
`spotify.com/pair` en el móvil o el ordenador, inicia sesión, escribe el código y
acepta, o escanea el QR. La credencial se guarda en la SD, así que los siguientes
arranques conectan solos.

### Pestañas

| Pestaña | Qué contiene |
|---|---|
| **Inicio** | Canciones que te gustan, tus descargas y tus listas recientes. |
| **Búsqueda** | Canciones, artistas, álbumes y listas, además de tus búsquedas recientes. |
| **Reproducción** | La pista actual, sus controles, a continuación, cola y letra. |
| **Ajustes** | Opciones de General, Reproducción, Descargas, Cuenta y Actualizaciones. |

Usa **L/R** (o **ZL/ZR**), o toca una pestaña, para cambiar.

### Controles

| Botón | Acción |
|---|---|
| **A** | Abrir, reproducir, pausar |
| **B** | Volver |
| **X** | Ficha de la canción; letra en la pestaña de reproducción |
| **Y** | Buscar, cola o aleatorio, según diga la barra de botones |
| **L / R**, **ZL / ZR** | Cambiar de pestaña |
| **Cruceta / stick izquierdo** | Moverse; en reproducción, cambiar de pista |
| **Cruceta arriba / abajo** | Volumen del otro dispositivo, al controlarlo |
| **Pulsar el stick derecho** | Dispositivos, en reproducción |
| **−** | Cambiar de idioma |
| **+** | Salir (pulsar dos veces) |

La barra inferior indica qué hace cada botón en la pantalla actual. En modo
portátil todo se puede usar también con el táctil.

### Control remoto

En la pestaña de **reproducción**, la línea que dice dónde suena, sobre el título
(o pulsar el stick derecho), muestra tus dispositivos de Spotify Connect. Elige
uno y la Switch lo controla: reproducir, pausar, saltar, avanzar, aleatorio,
repetición, volumen (si el dispositivo lo permite), su cola, y poner canciones y
listas desde cualquier pestaña. Si la Switch estaba sonando, la misma canción
sigue allí; elige **Esta Switch** para traerla de vuelta.

La Switch solo controla: no aparece como dispositivo en otras apps de Spotify. No
se pueden quitar canciones de la cola de otro dispositivo, y el temporizador
queda apagado mientras se controla uno.

> [!NOTE]
> El control remoto usa una API de Spotify no documentada, que puede cambiar o
> dejar de funcionar en cualquier momento.

### Letras

Pulsa **X** en la pestaña de **reproducción** para ver la letra. Vienen
activadas; se desactivan en **Ajustes → Reproducción → Letras**.

> [!IMPORTANT]
> Las letras vienen de [LRCLIB](https://lrclib.net), un tercero ajeno a Spotify.
> Con el ajuste activado, la app le envía el título, artista, álbum y duración de
> cada pista que reproduces. Con él desactivado, la app no contacta con
> lrclib.net.

### Descargas y modo sin conexión

Las canciones, álbumes y listas (también Canciones que te gustan) se pueden
guardar en la SD. Se descargan en segundo plano.

- Las listas descargadas se pueden sincronizar a mano o al abrir la app.
- **Ajustes → Descargas → Gestor de descargas** muestra todas las descargas por
  estado, con el espacio usado y libre en la SD.
- Las descargas quedan cifradas y solo suenan en la consola y con la cuenta que
  las hizo.

Sin conexión la app reproduce tus descargas, y se reconecta sola cuando vuelve la
conexión.

### Ajustes

| Categoría | Opciones |
|---|---|
| **General** | Idioma (español o inglés), pestaña al abrir, si la consola puede suspenderse mientras suena música, borrar búsquedas recientes. |
| **Reproducción** | Estéreo o mono, calidad de streaming (96/160/320 kbps), letras, temporizador para dormir. |
| **Descargas** | Gestor de descargas, sincronizar listas al abrir, calidad de descarga. |
| **Cuenta** | Reconectar, vincular otra cuenta. |
| **Actualizaciones** | Buscar actualizaciones, novedades, comprobar al iniciar. |

La comprobación de actualizaciones solo envía a GitHub el nombre y la versión de
la app, y no instala nada: descarga el nuevo `.nro` y sustituye el anterior.

## Compilar

Instala [devkitPro](https://devkitpro.org/) con `switch-dev`, además de los
paquetes `switch-sdl2` y `switch-sdl2_ttf`, y Python 3. Desde la raíz del
repositorio:

```sh
python tools/fetch_deps.py   # mbedTLS 3.6.7, stb_vorbis, qrcodegen
make
```

Genera `spotify-switch.nro` en la raíz del repositorio.

> [!IMPORTANT]
> **libnx debe ser 4.10.0 o posterior**: lo compilado con una anterior se cierra
> con error en el firmware y Atmosphère actuales.

### Estructura

```
source/           núcleo: bucle principal, sesión, reproductor, cola, audio
source/platform/  protocolo de Spotify, red, almacenamiento
source/ui/        pantallas y componentes
source/compat/    lo que el código necesita de libctru y citro2d, sobre libnx y SDL2
source/lang/      textos en español e inglés
tests/            pruebas de la lógica de la app
tools/            descarga de dependencias y scripts de desarrollo
docs/STYLES.md    guía de estilo visual
```

## Licencia y créditos

- Licencia: Apache License 2.0, ver [LICENSE](LICENSE).
- Autor: David Abejón.
- Basado en [3DSpotify](https://github.com/davidabejon/3DSpotify). Ver [NOTICE](NOTICE).
- Proyecto no oficial, sin afiliación ni respaldo de Spotify AB. Spotify es una
  marca de Spotify AB.
