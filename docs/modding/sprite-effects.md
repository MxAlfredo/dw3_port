# Efectos 2D propios (`sprite-effect-v1`)

Un mod de contenido puede traer sus **propios efectos 2D de combate** (los destellos, anillos y chispas que lanza un guion de técnica) y **reemplazar** los del juego.
Cada efecto es una carpeta `mods/<mod>/effects/<nombre>/` con `effect.json` y las imágenes PNG de sus cuadros. El juego lo lee **una vez, al cargar los mods**, lo
arma con los mismos archivos que usan los efectos del disco (hoja de sprites, animación y texturas) y el combate lo dibuja con **su propio código** de efectos 2D
(`sprite_effect.c`, `sprite_anim.c`, `sprite_drawer.c`); nada del disco se copia ni se toca. El Studio los crea y edita en la pestaña **Efectos**.

## La carpeta

```
mods/mi-mod/
  effects/
    destello/
      effect.json
      frames/f000.png   f001.png   f002.png
```

`<nombre>` es una clave (a-z, 0-9, `-` y `_`, hasta 48 caracteres). Un efecto nuevo se llama `"<mod>:<nombre>"` (aquí `mi-mod:destello`); un efecto que
**reemplaza** uno del juego conserva el número del original.

## El archivo

```json
{ "format": "sprite-effect-v1",
  "replaces": 33,
  "frames": [
    { "image": "frames/f000.png", "ticks": 6, "offset": [0, 0],  "scale": [100, 100], "blend": "none" },
    { "image": "frames/f001.png", "ticks": 5, "offset": [10, -8], "scale": [200, 150], "blend": "add" } ] }
```

| Campo | Valor |
|---|---|
| `format` | `"sprite-effect-v1"` (obligatorio) |
| `replaces` | opcional: el efecto del juego que este reemplaza (0 a 32767). Sin él, es un efecto nuevo |
| `frames` | de 1 a 128 cuadros, en el orden en que se muestran |
| `image` | PNG dentro de la carpeta del efecto (sin `/` inicial, sin `..`, sin `\`) |
| `ticks` | cuánto se muestra el cuadro, 1 a 600 (un tick es un cuadro de 60 Hz); el efecto entero dura hasta 2048 ticks |
| `offset` | `[x, y]`: dónde se dibuja respecto a la posición del efecto, en píxeles de pantalla (enteros de 16 bits) |
| `scale` | `[x, y]` en porcentaje, 1 a 800 (100: el tamaño propio de la imagen) |
| `blend` | semitransparencia del juego para el cuadro: `"none"`, `"half"`, `"add"`, `"subtract"`, `"quarter"` |

La imagen se dibuja **centrada** en la posición del efecto, más su `offset`. Un campo que el formato no conoce se rechaza.

## Lo que el juego puede dibujar (los límites)

El formato lo decide lo que el motor sabe dibujar. La textura de la hoja es **una página de 256 x 256 texeles de 4 bits** (16 colores por paleta, el primero transparente),
así que:

- cada cuadro usa **a lo sumo 15 colores** más transparencia, y es un PNG **indexado** (tipo de color 3; la transparencia en `tRNS`). El Studio convierte cualquier PNG
  al agregarlo (reduce a 15 colores y lo guarda indexado en `frames/`); a mano, un PNG con más colores se rechaza con el número del cuadro;
- un cuadro mide a lo sumo 256 x 252 texeles, y **todos juntos deben caber en la página**: se acomodan en estantes y, debajo, una fila de paletas cada cuatro cuadros
  (16 colores por cuadro). Si no caben, el mensaje dice cuántas filas ocupan;
- los colores se guardan en 5 bits por canal (como las paletas del juego); un negro puro opaco pasa a un gris casi negro, porque el 0 es el texel transparente;
- `blend` no tiene color propio: los colores opacos del cuadro se marcan como semitransparentes y el juego los mezcla con lo que hay detrás.

La página va en el mismo lugar de VRAM, `(896, 256)`, donde van las hojas de casi todos los efectos del juego, **de uno en uno**: un guion carga la imagen de un efecto
(`load_effect`) justo antes de lanzarlo, y otro `load_effect` la reemplaza. Dos efectos del mod que suenen a la vez no pueden compartir la página; lánzalos uno tras otro, cada uno
con su `load_effect` antes.

## Usarlos en un guion

En un guion propio (`digimon-script-v1`, `docs/modding/battle-scripts.md`) el campo `effect` de los comandos `effect` y `load_effect` acepta el **nombre**:

```json
{"do": "load_effect", "effect": "mi-mod:destello"},
{"do": "effect", "effect": "mi-mod:destello", "at": [0, 0, 32767]}
```

El juego lo traduce al número que le toca (los números nuevos empiezan en 3000; no son estables entre ejecuciones, el nombre sí). Un efecto que reemplaza uno del juego se
usa con el número de siempre. Un nombre que ningún mod define rechaza la ranura del guion con una línea en el registro (`--validate-mod` la muestra). `z` 32767 es una
posición de pantalla (los destellos del juego la usan); otra `z` es una posición del escenario.

## Validación

`--validate-mod <mod>` lee cada carpeta de `effects/` y escribe `sprite-fx <ruta> rejected: <motivo>` por cada una que no se puede armar (`effect.json` ilegible o fuera de
formato, un PNG que falta o no es indexado, más de 15 colores, los cuadros no caben). Una carpeta rechazada se omite; el juego sigue. Con `DW3_LOG=trace` el canal
`sprite-fx` dice cada efecto del mod que el combate empieza (`started sprite effect <id> from a mod`).

## Cómo lo engancha el motor

Las tablas del juego (`FIGHTSTG_spriteEffects`, `FIGHTSTG_effectSheets`) son arreglos de datos sin espacio para agregar, así que el port intercepta, al enlazar
(`-Wl,--wrap`, como ya hace con la GTE), las dos funciones que las leen: `FIGHTSTG_findEffectSheet` (la carga del `load_effect`) y `FIGHTSTG_startSpriteEffect`. Para el
número de un efecto del mod responden con los archivos del mod, servidos como archivos virtuales; para cualquier otro llaman a la función del juego sin tocarla. La tarea del
efecto es la del juego con su actualización cambiada por una copia de `FIGHTSTG_updateSpriteEffect` que usa la hoja del mod; de ahí en adelante todo es código del juego.
No se tocó `src/` ni `include/`. Código: `pc/shim/sprite_fx_mod.c` (formato, armado, registro), `pc/shim/sprite_fx_hook.c` (el enganche). Pruebas:
`make -C pc spritefxmodtest` y `boot <disco> --studio --studio-smoke --studio-test-effects`.

## En el Studio

La pestaña **Efectos** (al centro, junto al Mapa) tiene arriba de su lista «Tus efectos» y **Efecto nuevo...**. Un efecto abierto muestra su vista previa (reloj, barra) y los
cuadros en una línea cada uno, con su miniatura; las propiedades del cuadro elegido (ticks, desplazamiento, escala, mezcla, orden, quitar) están en el **Inspector**.
**Añadir un cuadro...** convierte cualquier PNG al formato del juego. Deshacer y rehacer, y **Guardar** escribe `effect.json` y le da su número. En el editor de guion, los
efectos del mod se eligen por su nombre.
