# Guía de estilo de spotify-switch — sistema «Bisagra»

Instrucciones visuales para la interfaz con Plutonium (SDL2) en una sola pantalla. Adapta a
Nintendo Switch el sistema «Bisagra» de 3DSpotify.

Describe el aspecto **objetivo**. Lo que el código todavía no cumple está en §11.

---

## 1. Principios

1. Una pantalla, dos columnas: la **izquierda informa** (la ficha) y la **derecha recibe la
   interacción** (el panel). Sustituyen a las pantallas superior e inferior de la 3DS.
2. Estética limpia y geométrica: esquinas rectas, colores planos y vivos, relieve con bandas
   sólidas y sombras duras. Sin transparencias, sin brillos, sin cristal.
3. Toda pulsación, táctil o física, produce una respuesta visual inmediata (§6).
4. Todo se maneja igual de bien con mando y con los dedos. Con la consola en el dock no hay
   táctil: nada puede depender solo de él.
5. Usar exclusivamente los tokens de `include/Theme.hpp` (§10). Ningún color ni tamaño suelto
   en el código.

---

## 2. Color

Todos los colores son opacos (alfa 255).

### 2.1 Fondo y superficies

| Token       | Hex       | Uso                                                    |
|-------------|-----------|--------------------------------------------------------|
| `fondo_sup` | `#1A7049` | Parte superior del degradado de fondo.                 |
| `fondo_inf` | `#136040` | Parte inferior del degradado de fondo.                 |
| `capa`      | `#0C3F28` | Superficies: filas, paneles, pestañas, barra de botones. |
| `capa_alta` | `#17603E` | Relleno de botón secundario, pista de las barras.      |
| `capa_luz`  | `#237A52` | Banda superior del relieve de `capa_alta`, reglas.     |
| `sombra`    | `#08301E` | Sombra dura, banda inferior del relieve neutro.        |

### 2.2 Acento

| Token       | Hex       | Uso                                                   |
|-------------|-----------|-------------------------------------------------------|
| `clorofila` | `#2EE87A` | Acento principal: botón primario, fila y pestaña activas. |
| `menta`     | `#8CF5B5` | Banda superior del relieve de acento.                 |
| `musgo`     | `#1BB85C` | Banda inferior del relieve de acento, estado pulsado. |
| `lima`      | `#C6F542` | Borde de foco.                                        |
| `tinta`     | `#04140B` | Contorno, texto sobre colores claros.                 |

### 2.3 Texto

| Token       | Hex       | Uso                                |
|-------------|-----------|------------------------------------|
| `texto`     | `#FFFFFF` | Texto principal.                   |
| `texto_2`   | `#C4EED6` | Artista, álbum, metadatos, ayudas. |
| `texto_off` | `#92C3A8` | Deshabilitado. Solo sobre `capa`.  |

### 2.4 Estado

| Token       | Hex       | Uso                                             |
|-------------|-----------|-------------------------------------------------|
| `coral`     | `#FF7A66` | Errores y acciones de peligro, texto en `tinta`. |
| `coral_luz` | `#FFB0A3` | Banda superior de `coral`.                      |
| `coral_osc` | `#D85443` | Banda inferior de `coral`, `coral` pulsado.     |
| `ambar`     | `#FFD25C` | Avisos recuperables, texto en `tinta`.          |
| `ambar_luz` | `#FFE79E` | Banda superior de `ambar`.                      |
| `ambar_osc` | `#C99A1F` | Banda inferior de `ambar`.                      |

### 2.5 Combinaciones de texto permitidas

| Fondo                                                      | Texto permitido |
|------------------------------------------------------------|-----------------|
| `fondo_sup`, `fondo_inf`                                   | `texto`, `texto_2` |
| `capa`                                                     | `texto`, `texto_2`, `texto_off`, `clorofila`, `lima` |
| `capa_alta`                                                | `texto`, `texto_2` |
| `clorofila`, `musgo`, `lima`, `coral`, `coral_osc`, `ambar` | `tinta` |
| `texto_2`: solo los glifos de botón (§5.6)                 | `tinta` |
| `texto`: solo el código QR (§5.10)                         | `tinta` |

Todas tienen un contraste ≥ 4.5:1. Cualquier otra combinación está prohibida.

### 2.6 Reglas

- Degradado únicamente en el fondo (`fondo_sup` → `fondo_inf`, vertical). Plutonium no dibuja
  degradados: usar una imagen `romfs:/gfx/fondo.png` de 1920×1080.
- Sin transparencias ni mezclas alfa. Excepciones: el canal alfa de los PNG (iconos y
  logotipo) y el velo `tinta` al 70 % detrás del spinner cuando tapa contenido (§5.8).
- No usar `#1DB954` ni `#1ED760`, ni el nombre o el logotipo de Spotify como marca de la app.

---

## 3. Tipografía

### 3.1 Fuente

Fuentes compartidas del sistema (`AddDefaultAllSharedFonts`) para todo.

### 3.2 Escala

Son los cuatro tamaños que Plutonium carga por defecto: no hace falta añadir ninguno.

| Token      | Plutonium     | px | Uso                                  |
|------------|---------------|---:|--------------------------------------|
| `t_titulo` | `Large`       | 45 | Título de canción, nombre de página  |
| `t_cabeza` | `MediumLarge` | 37 | Cabecera de panel, nombre en fila    |
| `t_cuerpo` | `Medium`      | 30 | Texto general, artista, botones      |
| `t_meta`   | `Small`       | 27 | Metadatos, barra de botones. Mínimo. |

### 3.3 Reglas

- No usar tamaños por debajo de `t_meta`.
- Una línea por dato. En listas, recortar con `...` midiendo con `GetTextWidth`. En la ficha
  (§7.1), el texto que no cabe rueda (`SetClampWidth`) en vez de recortarse.
- Mayúscula solo al inicio de frase.
- Alinear a la izquierda en listas y metadatos; centrar en la ficha y en pantallas de un único
  mensaje.
- Todo texto visible sale de `lang::get(...)`, presente en `es.json` y `gb.json`, **con
  tildes y eñes**. Excepción: la selección de idioma (§7.6), que es bilingüe.

---

## 4. Forma y espacio

### 4.1 Lienzo

Se dibuja en 1920×1080 (dock). En portátil la consola lo reduce a 1280×720, es decir, a ⅔.
Por eso **toda medida de interfaz es múltiplo de 3**: cae en píxeles enteros en los dos modos.
Es la medida de la 3DS multiplicada por 3.

### 4.2 Zonas

```
 ┌────────────────────────────────────────────────────────────────┐
 │ [L]  [ Reproductor ]     [ Usuario ]       [ Ajustes ]     [R] │ 0..96   pestañas
 │                                                                │
 │   FICHA (informa)             PANEL (interacción)              │
 │   x 48..816                   x 864..1872                      │ 96..1008 contenido
 │                                                                │
 │                                                                │
 │────────────────────────────────────────────────────────────────│
 │ [A] Pausa  [ZL][ZR] Panel                Dispositivo  [+] Salir│ 1008..1080 botones
 └────────────────────────────────────────────────────────────────┘
```

| Zona     | x         | y          |
|----------|-----------|------------|
| Pestañas | 0..1920   | 0..96      |
| Ficha    | 48..816   | 132..972   |
| Panel    | 864..1872 | 132..984   |
| Botones  | 0..1920   | 1008..1080 |

- Las dos columnas son fijas en todas las pestañas. No hay mini reproductor: lo que suena se
  ve en la ficha de «Reproductor».
- La columna izquierda nunca tiene controles.

### 4.3 Espaciado (unidad 12 px)

| Token | px | Uso                                        |
|-------|---:|--------------------------------------------|
| `e1`  | 12 | Separación icono-texto y entre filas.      |
| `e2`  | 24 | Relleno interior de paneles y filas.       |
| `e3`  | 36 | Margen vertical del contenido.             |
| `e4`  | 48 | Margen lateral y separación entre columnas. |
| `e6`  | 72 | Alto de la barra de botones.               |

### 4.4 Geometría

- Esquinas rectas en todos los elementos (`border_radius = 0`). Sin círculos.
- Contorno: 3 px `tinta`.
- Relieve: banda superior de 6 px (clara) y banda inferior de 6 px (oscura).
- Sombra dura: rectángulo `sombra` del mismo tamaño, desplazado 6 px a la derecha y 6 abajo.

### 4.5 Objetivos táctiles

- Alto mínimo 96 px.
- Separación mínima de 12 px entre objetivos.

---

## 5. Componentes

### 5.1 Superficie en relieve (base de todo)

Orden de dibujo de cualquier botón o panel elevado, todo con rectángulos rellenos:

1. Sombra dura.
2. Contorno `tinta`.
3. Relleno plano.
4. Banda superior, color claro de la variante.
5. Banda inferior, color oscuro de la variante.

Implementarla una sola vez, como `Element` propio, y usarla en todas partes. Los paneles no
interactivos y las pestañas en reposo llevan relleno `capa` y contorno, sin relieve ni sombra.

### 5.2 Botón

| Variante   | Relleno     | Banda clara | Banda oscura | Texto / icono |
|------------|-------------|-------------|--------------|---------------|
| Primario   | `clorofila` | `menta`     | `musgo`      | `tinta`       |
| Secundario | `capa_alta` | `capa_luz`  | `sombra`     | `texto`       |
| Peligro    | `coral`     | `coral_luz` | `coral_osc`  | `tinta`       |

- Alto 96, padding horizontal 36, texto `t_cuerpo`.
- Controles de reproducción: cuadrados. Reproducir/pausa primario de 144; anterior y
  siguiente secundarios de 120; separados `e4`.
- Máximo un botón primario a la vista.

### 5.3 Fila de lista

```
 ┌──────────────────────────────────────────────────┐ 105 px
 │ ┌────┐ Título de la canción...                   │ t_cabeza · texto
 │ │ 81 │ Artista                                   │ t_cuerpo · texto_2
 │ └────┘                                           │
 └──────────────────────────────────────────────────┘
   12 px  miniatura 81×81, texto a e2 de ella
```

- Reposo: relleno `capa`, contorno, sin relieve. Separación `e1` entre filas.
- En foco: relleno `clorofila`, banda inferior `musgo`, todo el texto en `tinta`.
- Miniatura con contorno. Mientras carga o si no hay carátula: cuadrado `capa_alta` con el
  icono de nota en `texto_2`. El layout no cambia al llegar la imagen.
- **Pista que suena:** en lugar de la miniatura, tres barras quietas `clorofila` sobre
  `capa_alta`; la segunda línea dice «Sonando · <artista>» y en reposo el título va en
  `lima`. En foco, barras y texto en `tinta`.

### 5.4 Fila de ajuste

- 96 px de alto, a lo ancho del panel. Estados como la fila de lista.
- Etiqueta en `t_cuerpo` · `texto` a `e2` del borde izquierdo; nunca se recorta. A la derecha,
  lo que dice el tipo:

  | Tipo     | Derecha                            | A / toque                 |
  |----------|------------------------------------|---------------------------|
  | elección | `◀ valor ▶` en `t_cuerpo` · `texto_2` | pasa al valor siguiente |
  | acción   | nada                               | la ejecuta                |
  | peligro  | nada; fila con la variante de peligro (§5.2) | pide confirmación |

- Una elección se aplica al momento: no hay botón «Guardar».
- Confirmación de peligro: una burbuja «Pulsa A otra vez para cerrar sesión»; otra A (o un
  segundo toque) en 2 s la ejecuta. Sin diálogos modales.

### 5.5 Barra de pestañas

- Franja de 96 px arriba, a todo el ancho.
- Tres pestañas de 576×96 (x 96..1824): Reproductor, Usuario y Ajustes. Icono de 48 px y
  etiqueta `t_cuerpo`, centrados juntos.
- A los extremos, los glifos L y R (§5.6).
- Reposo: `capa` con contorno, contenido `texto`. Activa: relleno `clorofila`, banda inferior
  `musgo`, contenido `tinta`. Pulsada: relleno `musgo`, contenido `tinta`.
- L/R cambian a la pestaña anterior o siguiente, **sin dar la vuelta**.

El selector Artista / Cola del panel usa los mismos estados: dos segmentos de 498×96, con ZL y
ZR como atajos.

### 5.6 Barra de botones

- Franja de 72 px abajo: panel `capa` con línea superior `tinta`.
- Cada acción: glifo + etiqueta `t_meta` · `texto_2`, separadas `e4`.
- Glifo: rectángulo de 42 px de alto, relleno `texto_2`, contorno `tinta`, letra o signo en
  `tinta`. Es neutro porque los botones de Switch no tienen color.
- A la izquierda, las acciones de la vista (cuatro como mucho). A la derecha, el nombre del
  dispositivo que reproduce (`t_meta` · `texto_2`) y `[+] Salir`. Los mensajes de estado y de
  sesión ocupan el sitio del nombre del dispositivo.
- **Entrada táctil:** tras un toque se ocultan todos los glifos de botón (también L, R, ZL y
  ZR); vuelven al usar el mando. Las etiquetas y el layout no se mueven.

### 5.7 Barras de progreso y volumen

Aún no existen en la app. Cuando se añadan: 24 px (volumen 18), contorno, pista `capa_alta`,
relleno `clorofila`; la de progreso, con tirador `texto` de 18×42. Zona táctil de 96 de alto.

### 5.8 Indicador de carga

- Anillo de 8 bloques de 36×36 separados 12 px (132×132). El encendido en `clorofila`, el
  anterior en `musgo`, el resto en `capa_alta`, todos con contorno. Avanza cada 6 frames.
- Sobre la carátula (salto de pista) o a pantalla completa (cambio de idioma) va sobre el velo
  `tinta` al 70 %. Sin contenido debajo, sin velo.
- El mismo indicador en toda la aplicación.

### 5.9 Aviso y burbuja

- **Aviso** (permanece): superficie en relieve `coral` (error) o `ambar` (recuperable), icono
  48, título `t_cabeza`, explicación `t_cuerpo`, todo en `tinta`.
- **Burbuja** (pasajera): superficie en relieve `capa_alta`, centrada en el panel, a `e2`
  sobre la barra de botones; texto `t_cuerpo` · `texto`. Aparece y desaparece sin transición,
  visible 60 frames (120 si pide confirmación). Una nueva sustituye a la anterior.

### 5.10 Código QR

- Módulos `tinta` sobre un cuadrado `texto`, con contorno y sombra dura. Sin logotipo en el
  centro.
- Zona tranquila de 4 módulos por lado, dentro del cuadrado.
- Caja de 720×720 como máximo. Escala por módulo: el mayor múltiplo de 3 que quepa; nunca se
  reescala la imagen.

### 5.11 Iconos

- Rejillas de 16×16 y 24×24 dibujadas a 3× (48 y 72 px): trazo de 6 px, formas geométricas,
  extremos rectos, sin antialiasing.
- PNG en `romfs:/icons/` al tamaño final, mostrados 1:1.
- Sobre `clorofila`, `coral` y `ambar`: `tinta`. Sobre `capa`, `capa_alta` y fondo: `texto`.
- Los glifos de botón (§5.6) siguen esta misma regla de formas.

---

## 6. Estados e interacción

### 6.1 Estados de un control

| Estado        | Aspecto |
|---------------|---------|
| Reposo        | Superficie en relieve completa (§5.1). |
| Foco          | Reposo + borde de foco. En filas, además el relleno de §5.3. |
| Pulsado       | §6.3. |
| Deshabilitado | Relleno `capa`, contorno, sin relieve ni sombra, texto e icono `texto_off`. |

### 6.2 Borde de foco

- Rectángulo de 6 px `lima` por fuera del contorno, separado 3 px.
- Aparece en el mismo frame en que el control recibe el foco.
- Siempre hay exactamente un control con foco, también tras usar el táctil.

### 6.3 Estado pulsado (obligatorio en todo control)

En el mismo frame de la pulsación:

- El control entero se desplaza 6 px a la derecha y 6 abajo, sobre el sitio de su sombra.
- La sombra no se dibuja.
- Las bandas se intercambian: oscura arriba, clara abajo.
- El relleno pasa a su color oscuro: `clorofila` → `musgo`; `capa_alta` → `capa`;
  `coral` → `coral_osc`.

Se mantiene mientras siga pulsado, con un mínimo visible de 6 frames. Las pestañas no se
desplazan: solo cambian de relleno.

### 6.4 Táctil

- Pulsado al tocar dentro del control; la acción se ejecuta al levantar el dedo dentro.
- Si el dedo sale antes de levantarse, vuelve a reposo y **no** se ejecuta.
- Tocar fuera de cualquier control no hace nada.

### 6.5 Botones físicos

- La acción se ejecuta al pulsar.
- El control asociado muestra el estado pulsado, y el glifo de la barra se invierte (relleno
  `tinta`, letra `texto_2`) durante el mismo tiempo.

### 6.6 Cruceta y stick izquierdo

- Los dos se comportan igual. Manteniendo, repiten tras 18 frames, cada 6.
- El foco se mueve en el mismo frame y **no da la vuelta**: en el extremo, el control se
  desplaza 9 px en esa dirección durante 6 frames y vuelve.
- En el panel del reproductor, izquierda/derecha recorren los controles y arriba/abajo pasan
  entre controles, lista y selector.
- En Ajustes, arriba/abajo cambian de fila e izquierda/derecha cambian el valor de una
  elección.

### 6.7 Acciones optimistas

Reproducir/pausa cambia su icono en el mismo frame, sin esperar a Spotify. Al saltar de pista,
el indicador de carga (§5.8) aparece sobre la carátula en el mismo frame y los controles de
salto no aceptan otra pulsación hasta que llega la pista nueva.

---

## 7. Pantallas

Todas usan el fondo común en degradado.

### 7.1 La ficha (columna izquierda)

```
        ┌──────────────────┐  y 132
        │                  │
        │  carátula 576    │  x 144..720
        │                  │
        └──────────────────┘  y 708
           Título canción     t_titulo · texto
              Artista         t_cuerpo · texto_2
               Álbum          t_meta · texto_2
```

- Carátula con contorno y sombra dura de 9 px.
- Sin imagen: cuadrado `capa_alta` con el icono de nota.
- Textos centrados, ancho máximo 768; desde y 732, separados `e1`.
- Sin nada en reproducción: la carátula de sustitución y «No hay reproducción activa».

### 7.2 Reproductor

```
 FICHA                         PANEL
 ┌──────────────┐              [▓ Artista ▓][   Cola   ]   y 132..228
 │              │              ┌──────────────────────┐
 │   carátula   │              │ contenido            │    y 240..813
 │              │              └──────────────────────┘
 └──────────────┘
  Título / Artista                  [◀◀] [ ▶ ] [▶▶]        y 840..984
```

- Controles centrados en x 1368. Foco inicial en reproducir/pausa.
- **Cola:** 5 filas de §5.3; la primera es la que suena.
- **Artista:** foto 240×240 y, a su derecha, nombre (`t_titulo`), géneros (`t_cuerpo`),
  seguidores y popularidad (`t_meta`). Debajo, una regla `capa_luz`, la etiqueta «Álbum» y su
  portada de 150×150 con nombre, tipo y año, y número de pistas.
- Sin nada en reproducción, el panel queda vacío.

### 7.3 Usuario

- Ficha: avatar 576×576 y, debajo, el nombre (`t_titulo`).
- Panel: un panel no interactivo `capa` con una línea por dato (correo, plan, país,
  seguidores): etiqueta `t_meta` · `clorofila`, valor `t_cuerpo` · `texto`.

### 7.4 Ajustes

- Ficha: panel `capa` con el nombre de la página (`t_titulo`), una regla, y el nombre y la
  descripción de la fila en foco. Al pie, versión, autor y atribución de iconos (`t_meta`).
- Panel: filas de ajuste (§5.4). Idioma (elección) y, al final, Cerrar sesión (peligro).

### 7.5 Inicio de sesión

- Sin pestañas. Barra de botones: `[B] Volver` y `[+] Salir`.
- Izquierda: nombre de la app (`t_titulo` · `texto`), los pasos (`t_cuerpo` · `texto`), la
  URL (`t_meta` · `lima` sobre un panel `capa`) y el estado de la autorización.
- Derecha: el QR (§5.10) centrado y, debajo, «Escanea con la cámara del móvil».
- Error: aviso `coral` (§5.9) en lugar del estado.
- Sin Wi-Fi: aviso `ambar` centrado.

### 7.6 Selección de idioma

- Mensaje único centrado: «Selecciona idioma» (`t_titulo`) y «Select language» (`t_cuerpo` ·
  `texto_2`).
- Dos botones secundarios de 420×144 separados `e4`, cada uno con nombre y bandera. El que
  tiene el foco lleva el borde `lima`; no cambia de relleno.
- Izquierda/derecha mueven, A confirma, tocar un botón lo elige.

---

## 8. Movimiento

- Duraciones en frames a 60 Hz.
- Cambios de estado en un solo frame, sin interpolación ni fundidos.
- Animaciones en bucle: solo el indicador de carga y el texto que rueda.
- Las barras de la pista que suena no se mueven.

---

## 9. Rendimiento

- Ninguna petición de red en el hilo principal: todo pasa por el trabajador.
- No crear texturas ni elementos en cada frame: se crean al construir el layout.
- Llamar a `SetText`, `SetColor` y `SetImage` solo cuando cambia el contenido.
- Tras `SetImage`, volver a fijar ancho y alto.

---

## 10. Implementación: `include/Theme.hpp`

Un único fichero con los tokens; sustituye a las constantes `CLR_*` repetidas en cada `.cpp`.
Las posiciones de cada vista siguen en `LayoutConstants.hpp`, construidas con estos valores.

```cpp
#pragma once
#include <pu/Plutonium>

namespace theme {

constexpr pu::ui::Color Rgb(u8 r, u8 g, u8 b) { return { r, g, b, 255 }; }

// Fondo y superficies
constexpr auto FondoSup = Rgb(0x1A, 0x70, 0x49);
constexpr auto FondoInf = Rgb(0x13, 0x60, 0x40);
constexpr auto Capa     = Rgb(0x0C, 0x3F, 0x28);
constexpr auto CapaAlta = Rgb(0x17, 0x60, 0x3E);
constexpr auto CapaLuz  = Rgb(0x23, 0x7A, 0x52);
constexpr auto Sombra   = Rgb(0x08, 0x30, 0x1E);

// Acento
constexpr auto Clorofila = Rgb(0x2E, 0xE8, 0x7A);
constexpr auto Menta     = Rgb(0x8C, 0xF5, 0xB5);
constexpr auto Musgo     = Rgb(0x1B, 0xB8, 0x5C);
constexpr auto Lima      = Rgb(0xC6, 0xF5, 0x42);
constexpr auto Tinta     = Rgb(0x04, 0x14, 0x0B);

// Texto
constexpr auto Texto    = Rgb(0xFF, 0xFF, 0xFF);
constexpr auto Texto2   = Rgb(0xC4, 0xEE, 0xD6);
constexpr auto TextoOff = Rgb(0x92, 0xC3, 0xA8);

// Estado
constexpr auto Coral    = Rgb(0xFF, 0x7A, 0x66);
constexpr auto CoralLuz = Rgb(0xFF, 0xB0, 0xA3);
constexpr auto CoralOsc = Rgb(0xD8, 0x54, 0x43);
constexpr auto Ambar    = Rgb(0xFF, 0xD2, 0x5C);
constexpr auto AmbarLuz = Rgb(0xFF, 0xE7, 0x9E);
constexpr auto AmbarOsc = Rgb(0xC9, 0x9A, 0x1F);

// Espaciado y forma (px a 1920×1080)
constexpr s32 E1 = 12, E2 = 24, E3 = 36, E4 = 48, E6 = 72;
constexpr s32 OutlineW = 3, BevelW = 6, ShadowOff = 6, ArtShadowOff = 9;
constexpr s32 PressShift = 6, FocusW = 6, FocusGap = 3;
constexpr s32 TouchMin = 96, TabH = 96, BarH = 72, RowH = 105, ThumbSize = 81;
constexpr s32 BtnPlay = 144, BtnSkip = 120, GlyphH = 42, ArtSize = 576;

// Movimiento (frames a 60 Hz)
constexpr int AnimPressMin = 6, AnimEdge = 6, EdgeShift = 9;
constexpr int LoaderStep = 6, BubbleShow = 60, BubbleConfirm = 120;

} // namespace theme
```

---

## 11. Pendiente en el código actual

| Hoy | Según esta guía |
|-----|-----------------|
| Fondo gris `#121212`, acento `#1DB954` | Paleta de §2 |
| `romfs/spotify.png` como logotipo | Logotipo propio (§2.6) |
| Barra lateral de 250 px | Pestañas arriba (§5.5) |
| Panel derecho de 655 px | Columnas de §4.2 |
| Botones circulares y esquinas redondeadas | Cuadrados en relieve (§5.1, §5.2) |
| Barras de audio animadas | Barras quietas (§5.3) |
| `loading.png` girando | Anillo de bloques (§5.8) |
| Idioma con botón «Guardar»; cerrar sesión sin confirmar | §5.4 |
| Las pestañas y el foco dan la vuelta | Sin vuelta (§5.5, §6.6) |
| El toque actúa aunque el dedo salga del control | §6.4 |
| Cadenas sin tildes | §3.3 |
