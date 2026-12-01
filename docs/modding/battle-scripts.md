# Guiones de técnica propios (`digimon-script-v1`)

Un Digimon nuevo de un mod puede traer su **propio guion de animación** para una ranura de su archivo de efectos, en vez de tomar el de otro luchador. El guion es un
archivo legible, un comando por fila con campos con nombre (nunca bytes). El juego lo codifica **una vez, al cargar los mods** (como todo lo demás), y lo usa en
combate como cualquier guion del disco. El Studio lo edita (editor de guion, pestaña Técnicas del panel Modelo 3D y del editor de compañeros).

## Dónde va

`mods/<mod>/digimon/<clave>/scripts/<nombre>.json`, y el `digimon.json` de la forma lo nombra en `model.scripts`:

```json
"model": { "from": "dw3:digimon/4", "effects": "dw3:digimon/4",
           "scripts": { "5": { "file": "scripts/mi-ataque.json" },
                        "6": { "from": "dw3:digimon/207", "slot": 5 } } }
```

`"<ranura>"` es 0 a 17 (`TechData.script`). `"file"` es una ruta `.json` dentro de la carpeta del Digimon (sin `/` inicial, sin `..`, sin `\`); es el único miembro de
la entrada. Un guion propio **no se convierte de lado**: se escribe para el bando de la forma (un compañero: lanzador en -z, mira a +z; un enemigo: al revés,
`docs/formats.md`, «Guiones de combate»). Si el archivo no se puede leer, no es del formato o tiene una fila que el intérprete del juego no ejecutaría, la ranura
se rechaza con una línea en el registro (`--validate-mod` la muestra) y conserva el guion del donante.

## El archivo

```json
{ "format": "digimon-script-v1",
  "commands": [
    {"do": "load_effect", "effect": 9999},
    {"do": "motion", "model": 0, "motion": 14},
    {"do": "wait", "ticks": 12},
    {"do": "effect", "effect": 9999, "at": [0, -300, 3000]},
    {"do": "end"} ] }
```

Cada valor es lo que lleva el guion (enteros de 16 bits): no hay conversión de unidades (la `y` y la `z` de una posición y de una rotación las niega el juego, como
en los guiones originales). Un comando de `commands` es un objeto con `"do"` y exactamente los campos de su tabla; uno de más o uno que falta se rechaza. El último
comando, y solo él, es `end`.

| `do` | campos | qué hace (`battle_script.c`) |
|---|---|---|
| `hits` | `kind` 0..5 | 0 y 5 arrancan el guion del otro bando (reacción al golpe) |
| `motion` | `model`, `motion` | 0 espera el movimiento en curso, 1 vuelve al reposo, 2 a 61 es la ranura |
| `show`, `hide` | `model` | enciende o apaga el modelo |
| `move` | `model`, `at` [x,y,z], `time` | lo mueve en `time` ticks (0: de golpe) |
| `turn` | `model`, `rot` [x,y,z], `spare` | lo gira (4096 por vuelta); `spare` es la palabra que el juego salta |
| `jump` | `model`, `kind` 0..6, `distance` (solo con `kind` 4) | 0 espera el salto, 1 a 6 lo arrancan |
| `add`, `remove` | `model`, `fighter` (solo `add`) | trae o quita el modelo de un luchador |
| `home`, `away` | `model`, `time` | de vuelta a su sitio, o 0x2800 lejos de él |
| `effect` | `effect`, `at` | efecto 2D en una posición (9999: el de la técnica) |
| `load_effect` | `effect` | espera a que carguen sus imágenes |
| `stage`, `load_stage` | `stage` (-1 ninguno, 0 el del combate, 56 el de la técnica), `fadeOut`, `fadeIn` (solo `stage` y si no es -1) | cambia de escenario / espera a que cargue |
| `camera` | `time`, `view` 0..7 | toma de cámara por número (0 la del enemigo, 1 a 4 y 5 a 7 las de un luchador) |
| `camera_own` | `time`, `eye`, `look`, `target`, `rot`, `roll`, `proj` | cámara con vista propia |
| `effect_model` | `model` (el modelo de efecto), `at`, `rot` | lanza un modelo de efecto |
| `load_effect_model` | `model` | espera a que cargue |
| `fade_out`, `fade_in` | `frames` | fundido de la pantalla |
| `sound` | `sound` (0x62 y 0x63: el golpe), `time` | sonido de combate |
| `wait` | `ticks` | espera (un tick es un cuadro de 60 Hz) |
| `nop8`, `nop9`, `end`, `end_ff` | | los de 8 y 9 no hacen nada; `end` y `end_ff` son el comando final (opcodes 0 y 255) |

`model` de un comando de modelo: 0 el del lado del guion, 1 a 3 los del compañero, 4 a 6 los del enemigo.

**Efectos de un mod por su nombre.** En `effect` y `load_effect` el valor puede ser el nombre `"<mod>:<efecto>"` de un efecto 2D que un mod trae
(`docs/modding/sprite-effects.md`), y en `effect_model` y `load_effect_model` el de un modelo de efecto 3D (`docs/modding/effect-models.md`); el juego lo traduce al número que le toca al cargar, y el
Studio lo escribe así al guardar. Un efecto del juego va por su número.

## Editar en el Studio

El editor de guion es una pestaña del centro, junto al Mapa y al modelo 3D (como la escena de Unity o la pantalla principal de Godot): la lista muestra **una línea por
fila** (número, tick, comando y sus valores) y las propiedades de la fila elegida están en el **Inspector** (comando, campos con su revisión, subir, bajar, insertar,
borrar). Los mismos campos se editan en el Inspector al elegir una fila de los guiones del modelo 3D (los originales se ven en solo lectura).

Encima de la lista está la **línea de tiempo**: una regla en ticks y en segundos y seis carriles (cuerpo, efectos 2D, modelos de efecto, cámara, sonido, golpes). Una
fila se elige con un clic, se **arrastra** a otro tick (las esperas se parten y se unen para que ningún otro comando cambie de tick ni el guion de largo; un comando que
él mismo espera, como un movimiento que espera su final, no se arrastra: se mueven los de alrededor o se cambia su espera) y se **agrega** con doble clic en un carril o
con «Añadir en el cabezal» (el reloj del reproductor, o el tick de la fila elegida). Un clic en la regla mueve el reproductor; el cabezal rojo sigue su reloj. Teclas:
flechas arriba y abajo cambian de fila, Alt con ellas la mueve de lugar, izquierda y derecha la mueven un tick (diez con Mayús), Supr la borra, Ctrl+Z y Ctrl+Y deshacen y
rehacen; todo es el mismo documento, con las mismas revisiones y el mismo deshacer que la lista.

## Validación

Por fila (`scriptRowCheck`): rangos que el intérprete acepta (modelo 0..6, movimiento 0..61, salto 0..6, toma 0..7, tiempos no negativos, enteros de 16 bits) y,
en el Studio, que existan lo que nombra (efecto 2D, modelo de efecto, escenario, sonido, luchador) y que el modelo tenga la ranura de movimiento. Un guion
sin comando final, o con uno en medio, se rechaza. El mismo recorrido (`scriptWalk`, `script_mirror.c`) que usa el resto del Studio lee los bytes, así que todo guion
original ida y vuelta (bytes -> filas -> JSON -> bytes) da los mismos bytes (prueba `--studio-test-script-edit`, los 2135 del disco).

Los guiones del disco son material del juego: copiar uno a un mod es para tu uso local; este repositorio no los incluye.
