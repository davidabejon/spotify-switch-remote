# Guía de estilo de spotify-switch — sistema «Bisagra»

Instrucciones visuales para la interfaz (SDL2) en una sola pantalla. Adapta a
Nintendo Switch el sistema «Bisagra» de 3DSpotify.

Las medidas de este documento están en **píxeles de 1920×1080**. El código dibuja en
**unidades** (1 unidad = 3 px, lienzo de 640×360) y sus valores están en
[`source/ui/theme.h`](../source/ui/theme.h): ante cualquier diferencia manda ese fichero.

---

## 1. Principios

1. Una pantalla, dos columnas: la **izquierda informa** (la ficha) y la **derecha recibe la
   interacción** (el panel). Sustituyen a las pantallas superior e inferior de la 3DS.
2. Estética limpia y geométrica: esquinas rectas, colores planos y vivos, relieve con bandas
   sólidas y sombras duras. Sin transparencias, sin brillos, sin cristal.
3. Toda pulsación, táctil o física, produce una respuesta visual inmediata (§6).
4. Todo se maneja igual de bien con mando y con los dedos. Con la consola en el dock no hay
   táctil: nada puede depender solo de él.
5. Usar exclusivamente los tokens de `source/ui/theme.h` (§10). Ningún color ni tamaño suelto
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

- Degradado únicamente en el fondo (`fondo_sup` → `fondo_inf`, vertical).
- Sin transparencias ni mezclas alfa. Excepciones: el canal alfa de los iconos y el logotipo,
  el velo tras el spinner de descarga, el de Ajustes y el de la carátula desenfocada tras la
  letra (`SCRIM_*`, `ABOUT_VEIL_*` y `LYRICS_VEIL_ALPHA` en `theme.h`).
- No usar `#1DB954` ni `#1ED760`, ni el nombre o el logotipo de Spotify como marca de la app.

---

## 3. Tipografía

### 3.1 Fuente

Fuentes compartidas del sistema (`plGetSharedFontByType`) para todo.

### 3.2 Escala

Cuatro escalas, definidas en `theme.h`:

| Token        | Escala | Uso                                  |
|--------------|-------:|--------------------------------------|
| `TXT_TITULO` |   0,75 | Título de canción, nombre de página  |
| `TXT_CABEZA` |   0,60 | Cabecera de panel, nombre en fila    |
| `TXT_CUERPO` |   0,50 | Texto general, artista, botones      |
| `TXT_META`   |   0,45 | Metadatos, barra de botones. Mínimo. |

### 3.3 Reglas

- No usar tamaños por debajo de `TXT_META`.
- Una línea por dato. En listas, recortar con `...` (`text_fit.h`). En la ficha
  (§7.1), el texto que no cabe rueda en vez de recortarse.
- Mayúscula solo al inicio de frase.
- Alinear a la izquierda en listas y metadatos; centrar en la ficha y en pantallas de un único
  mensaje.
- Todo texto visible sale de `tr(STR_...)`, presente en `lang_es.c` y `lang_en.c`, **con
  tildes y eñes**.

---

## 4. Forma y espacio

### 4.1 Lienzo

Se dibuja en 1920×1080 (dock). En portátil la consola lo reduce a 1280×720, es decir, a ⅔.
Por eso **toda medida de interfaz es múltiplo de 3**: cae en píxeles enteros en los dos modos.
Es la medida de la 3DS multiplicada por 3.

### 4.2 Zonas

```
 ┌──────────────────────────────────────────────────────────────┐
 │ L  [ Inicio ] [ Búsqueda ] [ Reproducción ] [ Ajustes ]  R  │ 0..96     pestañas
 │                                                              │
 │   FICHA (informa)          PANEL (interacción)               │
 │   x 48..816                x 864..1872                       │ 132..972  contenido
 │                                                              │
 │──────────────────────────────────────────────────────────────│
 │ [A] ...  [B] ...  [+] Salir           hora · Wi-Fi · batería │ 1008..1080 botones
 └──────────────────────────────────────────────────────────────┘
```

- Las dos columnas son fijas en todas las pestañas salvo Reproducción, que usa el ancho
  entero (§7.1). La ficha muestra el logotipo, lo que suena o la ficha de lo que está en foco.
- Nada se muestra dos veces: lo que el panel ya enseña (título, progreso, nombre de página,
  valor de un ajuste) no se repite en la ficha, ni hay dos indicadores de carga.
- El estado (hora, Wi-Fi, batería) se ve siempre, en todas las pantallas; no se puede ocultar.
- La columna izquierda nunca tiene controles (en Reproducción no hay columnas).
- **La carátula no se mueve:** 576×576, centrada en la ficha, con el borde superior en
  y = 132. Es la misma en todas las pantallas; si el texto de debajo es largo, se recorta el
  texto, nunca la carátula.
- **Mismos márgenes en todas las pantallas:** el contenido de las dos columnas empieza en
  y = 132 y acaba en y = 972. Las listas muestran filas enteras y se recortan ahí; no pasan
  por debajo de las pestañas ni de la barra de botones.
- El selector de tipos de Búsqueda va en el panel, encima de la lista.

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

Implementarla una sola vez (`draw.h`) y usarla en todas partes. Los paneles no
interactivos y las pestañas en reposo llevan relleno `capa` y contorno, sin relieve ni sombra.

### 5.2 Botón

| Variante   | Relleno     | Banda clara | Banda oscura | Texto / icono |
|------------|-------------|-------------|--------------|---------------|
| Primario   | `clorofila` | `menta`     | `musgo`      | `tinta`       |
| Secundario | `capa_alta` | `capa_luz`  | `sombra`     | `texto`       |
| Peligro    | `coral`     | `coral_luz` | `coral_osc`  | `tinta`       |

- Alto 96, padding horizontal 36, texto `TXT_CUERPO`.
- Controles de reproducción: cuadrados. Reproducir/pausa primario de 144; anterior y
  siguiente secundarios de 120; separados `e4`.
- Máximo un botón primario a la vista.

### 5.3 Fila de lista

```
 ┌──────────────────────────────────────────────────┐ 105 px
 │ ┌────┐ Título de la canción...                   │ TXT_CABEZA · texto
 │ │ 81 │ Artista                                   │ TXT_CUERPO · texto_2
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
- Etiqueta en `TXT_CUERPO` · `texto` a `e2` del borde izquierdo; nunca se recorta. A la derecha,
  lo que dice el tipo:

  | Tipo     | Derecha                            | A / toque                 |
  |----------|------------------------------------|---------------------------|
  | elección | `◀ valor ▶` en `TXT_CUERPO` · `texto_2` | pasa al valor siguiente |
  | acción   | nada                               | la ejecuta                |
  | peligro  | nada; fila con la variante de peligro (§5.2) | pide confirmación |

- Una elección se aplica al momento: no hay botón «Guardar».
- Confirmación de peligro: una burbuja «Pulsa A otra vez para cerrar sesión»; otra A (o un
  segundo toque) en 2 s la ejecuta. Sin diálogos modales.

### 5.5 Barra de pestañas

- Franja de 96 px arriba, a todo el ancho.
- Cuatro pestañas: Inicio, Búsqueda, Reproducción y Ajustes, con icono y etiqueta.
- A los extremos, los glifos L y R (§5.6).
- Reposo: `capa` con contorno, contenido `texto`. Activa: relleno `clorofila`, banda inferior
  `musgo`, contenido `tinta`. Pulsada: relleno `musgo`, contenido `tinta`.
- L/R (o ZL/ZR) cambian a la pestaña anterior o siguiente, **sin dar la vuelta**.

### 5.6 Barra de botones

- Franja de 72 px abajo: panel `capa` con línea superior `tinta`.
- Cada acción: glifo + etiqueta `TXT_META` · `texto_2`, separadas `e4`.
- Glifo: rectángulo de 42 px de alto, relleno `texto_2`, contorno `tinta`, letra o signo en
  `tinta`. Es neutro porque los botones de Switch no tienen color.
- A la izquierda (1440 px), las acciones de la vista. A la derecha, el estado: hora, Wi-Fi,
  batería y temporizador.
- **Entrada táctil:** toda la aplicación se puede manejar solo con el dedo. Cada acción de la
  barra es un objetivo táctil (96 px de alto hasta el borde inferior) que pulsa su botón. Tras
  un toque se ocultan todos los glifos (también L, R, ZL y ZR) y cada acción se dibuja como un
  botón en relieve; las de la cruceta, con una flecha a cada lado de la etiqueta, una por
  sentido. Vuelven los glifos al usar el mando.
- Lo que solo tenía botón físico tiene también un camino táctil: salir (Ajustes → General) y
  desplazar la letra sin sincronizar (arrastrando sobre la carátula).
- Los avisos de confirmación no nombran botones: «Pulsa otra vez para…».

### 5.7 Barra de progreso

24 px, contorno, pista `capa_alta`, relleno `clorofila` y tirador `texto` de 18×42. Zona
táctil de 96 de alto. No hay barra de volumen: se usa el volumen de la consola. Al controlar
otro dispositivo, su volumen se cambia con la cruceta o en la barra de botones (§7.1).

### 5.8 Indicador de carga

- Anillo de 8 bloques de 36×36 separados 12 px (132×132). El encendido en `clorofila`, el
  anterior en `musgo`, el resto en `capa_alta`, todos con contorno. Avanza cada 6 frames.
- Sobre la carátula (salto de pista) o a pantalla completa (cambio de idioma) va sobre el velo
  `tinta` al 70 %. Sin contenido debajo, sin velo.
- El mismo indicador en toda la aplicación.

### 5.9 Aviso y burbuja

- **Aviso** (permanece): superficie en relieve `coral` (error) o `ambar` (recuperable), icono
  48, título `TXT_CABEZA`, explicación `TXT_CUERPO`, todo en `tinta`.
- **Burbuja** (pasajera): superficie en relieve `capa_alta`, centrada en el panel, a `e2`
  sobre la barra de botones; texto `TXT_CUERPO` · `texto`. Aparece y desaparece sin transición,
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

| Pantalla | Ficha (izquierda) | Panel (derecha) |
|---|---|---|
| Inicio | Logotipo, o ficha de lo que suena o está en foco | Accesos: me gusta, descargas, listas recientes |
| Búsqueda | Ficha del resultado en foco | Tipos de resultado, filas y búsquedas recientes |
| Detalle | Carátula o foto y datos | Lista de canciones o álbumes |
| Reproducción | Ancho entero, ver §7.1 | |
| Ajustes | Página y descripción de la fila en foco | Filas de ajuste (§5.4) |
| Inicio de sesión | Pasos y código (sin pestañas) | QR (§5.10), o aviso y botones si falla |

Las descargas, la cola y las actualizaciones siguen el mismo reparto.

### 7.1 Reproducción

Sigue la pantalla «Reproduciendo» de Spotify en televisión, con la identidad de la aplicación.

| Zona (px de 1920×1080) | Contenido |
|---|---|
| Izquierda | Carátula en su sitio de siempre, o la letra sobre ella |
| Arriba derecha | «A continuación»: las dos pistas siguientes, que se tocan para saltar |
| Derecha, alineado con la base de la carátula | Título (104 px) en una fila; debajo, artista y álbum (63 px) en la misma, todos enlaces |
| Todo el ancho | Tiempo, barra de progreso y duración |
| Fila inferior | Descarga y letra a la izquierda; aleatorio, anterior, pausa, siguiente y repetición centrados; cola a la derecha |

Los botones de letra y cola llevan su glifo (X, Y), así que la barra de botones no los repite.

Los dispositivos no tienen botón: los abre la línea que dice dónde suena (icono de altavoz,
nombre y galón), sobre el título. Es `texto2` con «Esta Switch» y `clorofila` al controlar otro
dispositivo, cuando la cruceta arriba y abajo cambia además su volumen, si lo permite (con el
dedo, en «Volumen» de la barra de botones). Sin nada sonando va centrada bajo el mensaje; con una canción fallida, a la izquierda
de la fila inferior. El glifo de la barra de botones (RS, el stick derecho pulsado) hace lo
mismo. Abre una página con la lista de filas «Esta Switch» y los dispositivos de Spotify Connect.

### 7.2 Cola

Con la letra activada en Reproducción, sigue sobre la carátula al abrir la cola.

Como Reproducción: la carátula en su sitio y, debajo, título y artista de lo que suena, el botón
de volver y el nombre de lo que hay en cola. A la derecha, sin banda de cabecera, «A
continuación» con las marcas de aleatorio y repetición y la posición, y 6 filas. La lista no
incluye la pista que suena; con la repetición de la cola sigue desde el principio.

---

## 8. Movimiento

- Duraciones en frames a 60 Hz.
- Cambios de estado en un solo frame, sin interpolación ni fundidos.
- Animaciones en bucle: el indicador de carga, el texto que rueda y la letra sincronizada.
- Solo se dibuja un fotograma cuando algo cambia.

---

## 9. Rendimiento

- Ninguna petición de red en el hilo principal: todo pasa por el trabajador.
- No crear texturas en cada frame.
- Sin cambios en pantalla no se dibuja: se espera al siguiente frame.

---

## 10. Implementación

Los tokens (color, espaciado, tamaños y duraciones) viven en
[`source/ui/theme.h`](../source/ui/theme.h). Las formas base están en `draw.h` y el dibujo
sobre SDL2 en `source/compat/c2d.c`.

---

## 11. Defectos conocidos

- La «j» de la fuente del sistema se dibuja sin su gancho, con un hueco delante.
