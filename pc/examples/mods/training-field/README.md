# training-field: un escenario nuevo completo, hecho solo con un mod

Dos pisos de campo nuevos, **isométricos** como los del juego: islas sobre el mar con terrazas, una rampa, una escala, saltos, un estanque, árboles para patear, pesca, un duelo con
revancha, una Tamer de cartas con revancha, una misión y letreros. Sirve para jugarlo y, sobre todo, como **base para tu propio escenario**.
No trae nada del disco: la **forma** (colisión, zonas de combate, salidas) es propia y la **imagen** se arma por referencia con los materiales de Parque Central (césped, arena, tierra, agua) que el juego lee de tu disco (ADR-021); lo genera `tools/make_stages.py` (solo biblioteca estándar de Python).

## Qué es

- **Piso de abajo** (`training-field:lower`, 1024 x 640 px): una isla en rombo (la retícula 2:1 del juego) con una terraza al fondo (+48: una **rampa** de valor 6 por su cara suroeste y dos **saltos**) y encima una terraza más alta (+65: solo se sube por la **escala**; un salto la baja), calles y senderos de arena, un estanque con tres lugares de pesca y dos manchas de pasto alto
  (combates al azar niveles 8 a 11). Una plataforma de arena en la esquina sur vuelve al Parque Central; en la terraza alta nace un **camino de arena sobre el mar** que sale del mapa por el noreste y sube al piso de arriba.
- - **Piso de arriba** (`training-field:upper`, 768 x 512 px): otra isla en rombo con una terraza (+32: unas **escaleras** de valor 5 y un salto), un anillo de entrenamiento de arena con césped, un estanque y pasto alto (niveles 13 a 16). Su **camino de arena** sale del mapa por el borde del suroeste y baja al piso de abajo: es el mismo camino, se sigue caminando en la misma dirección.
- **Árboles para patear** (5 abajo, 4 arriba): uno solo guarda el premio (un Cardmon o un Digimon de la banda; muy rara vez uno más fuerte).
- **Pesca**: tres lugares del estanque (dos en la orilla noreste, uno en la suroeste), con Digimon acuáticos, un objeto y "nada".
- **Duelo** (arriba): el campeón del anillo, tres Digimon, sin huida. Paga 500 BIT la primera vez y después ofrece **revancha** (Sí/No).
- **Cartas** (arriba): una Tamer (oponente 0x13). Comenta el resultado y ofrece **revancha** si ganaste.
- **Misión** (la guardabosques de abajo): lee los tres letreros y vence a la Tamer; paga 300 BIT y un Chip PS.
- **Material y emote propios** (hechos por el generador con sus propios números, sin arte del juego): `materials/clay` (arcilla apisonada, piso 1) pinta una **plaza en rombo isométrico** alrededor del punto de inicio del piso de abajo (`backgroundParts` con `"material": "training-field:clay"` y máscaras propias), y `emotes/heart` (corazón de 2 cuadros, 24 x 24) sale sobre el jugador cuando la guardabosques paga (el evento `heart`, que la charla `ranger-complete` corre con `run-event`).
- **Letreros**: tres, con la cabecera del propio juego. **Letrero de entrada** con el nombre del lugar ("Campo de Entrenamiento" / "Planta Baja").

## Requisitos

- **Port 1.1.0 o más nuevo.** El `mod.json` lo declara con `"port": ">=1.1.0"`: un port más viejo desactiva el mod y lo dice en el log
  (`mods: training-field disabled: needs port >=1.1.0, this is 1.0.0`).
- Tu propio disco de Digimon World 3 (EU), como para jugar al port.
- Para entrar: la **Medalla de Seiryu** (vence al Líder Seiryu en la historia). Sin ella el guía te pide volver más tarde.

## Instalar

```
pc/examples/install_examples.sh --only training-field
```

Copia el mod a tu carpeta `mods/` (queda apagado). Actívalo en **Opciones > Mods** y reinicia el port. A mano: copia la carpeta `training-field`
(sin `tools/` si no quieres regenerar el arte) a `~/.local/share/dw3port/dw3/mods/` (Linux) o `%APPDATA%\dw3port\dw3\mods\` (Windows).
Para quitarlo, borra la carpeta: una partida guardada dentro de un piso carga en el Parque Central, a los pies del guía (`fallback`).

## Cómo se juega

1. Ve al **Parque Central**, junto al lugar de entrenamiento de Leomon. Habla con el **guía** (sin la Medalla pide volver después; con ella suena el teletransporte y apareces abajo).
2. Abajo: pelea en el césped y el pasto alto, pesca (necesitas la Caña, objeto 5) y patea árboles (necesitas las botas, objeto 4). Habla con la **guardabosques**: si te faltan, te da ambas y empieza la misión.
3. Lee los letreros del estanque, de la terraza y del anillo (hablándoles de frente).
4. Sube por la rampa a la terraza, trepa la **escalera** (dibujada sobre el muro) a la terraza alta y sigue el camino de arena hasta el borde del mapa (cruz, mirando al noreste). Arriba: acepta el **duelo** con el campeón y vence a la **Tamer de cartas**.
5. Vuelve con la guardabosques: paga 300 BIT y un Chip PS. Campeón y Tamer te preguntan si quieres la revancha cuando quieras repetir.

## Cómo está hecho

```
training-field/
  mod.json                      manifiesto (mod-v1)
  stages/s330/stage.json        parche: el guía en el Parque Central (stage-patch-v1)
  stages/lower, upper/          un escenario nuevo cada uno (stage-v2)
      stage.json  background.png (un color liso)  m-*.png (máscaras)  floor.png  areas.png  triggers.png
  tables/field_encounters.json  encuentros nuevos
  text/{eng,es-419,spa}/stages.json   textos con nombre
  sprites/sign/                 sprite propio del letrero (sprite-v1)
  tools/make_stages.py          genera todo lo anterior (no hace falta para jugar)
```

### `mod.json`

```json
{ "format": "mod-v1", "name": "Training Field", "version": "1.0.0", "port": ">=1.1.0", ... }
```

`port` es la versión mínima del port (`docs/modding/README.md` §4). `requires` (otros mods) no hace falta aquí.

### Un escenario nuevo: `stage.json` y las capas PNG

`stages/<nombre>/` se registra como `"<mod>:<nombre>"` (aquí `training-field:lower`). Las capas tienen el mismo tamaño y **un valor por píxel del mapa**:

| Archivo | Qué guarda |
|---|---|
| `background.png` | la imagen base (PNG indexado, ancho y alto múltiplos de 128). Aquí es solo un color liso: cada píxel lo cubren las `backgroundParts` |
| `m-*.png` | máscaras (1 = se ve el material) de las celdas que un material cubre solo en parte; son números nuestros |
| `triggers.png` | las tiras de salto y de escala: una celda vale `dirección << 5 \| n` (n = el lugar de la ranura en `slots`) |
| `floor.png` | colisión: `0` cerrado, `1` plano, `2` a `7` pendiente (`19` = `16 + 3`: la misma pendiente espejada) |
| `areas.png` | zonas de combate: `0` sin combates, `n` = la n-ésima entrada de `battles` |

```json
{ "format": "stage-v2",
  "fallback": { "stage": 330, "x": 952, "y": 412, "dir": 0 },
  "spawns": [{ "id": "start", "x": 512, "y": 656, "dir": 4 }],
  "textFile": 211, "soundBank": 9, "music": { "bank": 9, "track": 0 } }
```

`fallback` es adonde carga una partida si quitas el mod. **Rampas y escaleras**: cada una es una sola banda diagonal de valor `5` o `6` (caminar al noreste sube) con barandas cerradas a los lados y suelo plano en los dos extremos, como en los escenarios originales
(`docs/modding/map-rules.md`). La **escala** de la terraza alta, en cambio, se dibuja sobre la cara del muro con la escalera del propio Parque Central por referencia (`LADDER`: ventana de 24 x 80 px, rieles y peldaños que se repiten cada 8 px) cortada por una máscara nuestra (dos rieles y un peldaño cada 8 px, recortada a la cara). El dibujo de una rampa o escalera trae exactamente la banda con ese valor, así que la pendiente que ves es la que caminas; `tools/make_stages.py` comprueba cada regla (`docs/stages.md` §15).

### Salidas entre los dos pisos (continuas, como en los originales)

En los escenarios originales cada salida está donde un camino sale del borde del mapa, y el jugador llega al escenario vecino **dentro de la zona de salida de regreso**, en el borde que corresponde y mirando hacia adentro (medido: el 330 sale por su borde inferior izquierdo con `dir` 1 y llega al 340 por arriba con `dir` 1; el 340 vuelve con `dir` 5 por la misma zona). Aquí igual: abajo, un camino de arena sobre el mar sale de la terraza alta hacia el noreste (`dir` 5) hasta el borde superior del mapa, y su salida (`stairs-up`) deja al jugador en el borde suroeste del piso de arriba, dentro de su salida de regreso (`stairs-down`), mirando al noreste. Subir y bajar son el mismo camino. (`dir`: 0 sur, 1 suroeste, 3 noroeste, 4 norte, 5 noreste, 7 sureste.)

### Salidas y conexión con el Parque Central

Las salidas son `slots` con un rectángulo (`area`) grande (80 x 40 a 96 x 48 px, más de 1500 px caminables): se disparan estando dentro y pulsando cruz. Los saltos (tira de 56 px de ancho), las escalas (tiras de 48 px) y la pesca (tiras largas) también son lo bastante grandes para acertar sin buscar el pixel: `tools/make_stages.py` lo comprueba (`check_slots`, `check_fish`).

```json
{ "id": "park", "stage": 330, "x": 952, "y": 412, "dir": 0, "area": { "x": 464, "y": 720, "w": 96, "h": 32 } }
```

El guía es un personaje agregado a un escenario del juego (`stages/s330/stage.json`, `stage-patch-v1`) con una charla condicionada y la acción `warp`:

```json
{ "text": "training-field:offer", "conditions": [["item", "dw3:item/9", 1]],
  "actions": [["sound", "teleport"], ["warp", "training-field:lower", 468, 450, 4]] }
```

### Encuentros nuevos

`tables/field_encounters.json` agrega filas `"<mod>:<nombre>"` con sus enemigos y recompensas; no cambian ninguna zona original. Se usan en `battles`:

```json
{ "area": 1, "rate": 3, "slots": [ { "encounter": "training-field:lower-coelamon", "stage": 1, "music": 1611137024 }, ... ] }
```

Los PS siguen `24 x nivel + 120` y las recompensas EXP `5 x nivel`, BIT `10 x nivel`, EXP de Digimon = nivel, como las filas al azar del disco
(la tabla completa está en el repo, `docs/stages.md` §14).

### Árboles para patear (`hiddenSpots`)

```json
"hiddenSpots": { "add": [ { "x": 520, "y": 150 }, ... ],
                 "prize": { "common": [ { "encounter": "training-field:tree-cardmon", "stage": 1, "music": 1611137024, "weight": 3 } ], "rare": [ ... ] } }
```

Cada punto es un árbol; uno solo tiene el premio. Las listas llevan `weight` (peso del sorteo).

### Pesca (`fishing`)

Un lugar de pesca es un slot `gauge` y, como en los originales, su zona es una **tira de celdas de `triggers.png`** a lo largo de la orilla (aquí de 24 a 32 px de grosor, 1560 a 4160 px caminables, sobre piso plano y a 8 px del agua; mucho más que el mínimo de los originales, 330 px), con la dirección de las celdas mirando al agua (1 suroeste, 5 noreste). El lanzamiento es el vector `arg`/`x` del slot (se suma a la posición del jugador; en los slots del disco su signo sigue la dirección). El slot solo se dispara si el jugador mira cerca de esa dirección (a lo sumo 45 grados). Las listas están por celda (`"1"`, `"2"`) y cada entrada es un combate, un objeto o nada:

```json
"fishing": { "default": { "1": [ { "encounter": "training-field:lake-betamon", "weight": 3, ... }, { "item": "dw3:item/43" }, { "nothing": true } ] },
             "slots": [ { "id": "fish-pier", "1": [ ... ], "2": [ ... ] } ] }
```

`default` sirve a todo slot `gauge` sin entrada propia; la orilla norte (`fish-pier`) trae las suyas.

### Preguntas y revancha (`ask`)

La acción `["ask", "<mod>:<nombre>"]` muestra Sí/No al final de la línea y guarda `1` (sí) o `2` (no) en la variable; la siguiente charla del personaje la lee:

```json
{ "text": "training-field:duel-after", "conditions": [["mod-flag", "training-field:duel-paid", 1]], "actions": [["ask", "training-field:rematch"]] },
{ "text": "training-field:duel-rematch-go", "conditions": [["mod-var", "training-field:rematch", "==", 1]],
  "actions": [["set-var", "training-field:rematch", 3], ["start-battle", "training-field:duel-trio", 1, 1611137024]] }
```

### Resultados de batalla: variables del puerto

El puerto deja el resultado cuando acaba la batalla; no hace falta volver a hablar para que cuente:

- `dw3:battle-played/<clave>` y `dw3:battle-won/<clave>`: batallas de `start-battle` (aquí `training-field/duel-trio`).
- `dw3:card-played/<oponente>` y `dw3:card-won/<oponente>`: partidas de cartas (aquí `dw3:card-won/13`, que usa la misión).

```json
{ "text": "training-field:ranger-complete",
  "conditions": [["mod-flag", "dw3:card-won/13", 1], ["mod-flag", "training-field:seen-lake", 1]],
  "actions": [["give-money", 300], ["set-var", "training-field:quest", 2]] }
```

Las banderas y variables propias (`mod-flag`, `mod-var`, `set-var`) se guardan con la partida.

### Letrero de entrada (`banner`)

```json
"banner": { "area": "training-field:banner-area", "place": "training-field:banner-lower" }
```

Dos textos con nombre que se muestran al entrar (nombre del lugar y de la planta). Están en `text/<idioma>/stages.json` (`eng` es obligatorio; `es-419` y `spa` son opcionales).

### Cabecera de hablante (`speaker-of`) y sprites propios

Un texto puede empezar con `{speaker-of:TALK04:19}`: el puerto pone la cabecera que esa entrada tiene en el disco del jugador, en el idioma que se juega.
Así el letrero se presenta como los del juego sin copiar su texto.

```json
"navi-lake": "{speaker-of:TALK04:19}This is Lake Meadow. You can fish from the north, east and south shores. Bring a Fishing Pole!"
```

Los letreros usan un sprite propio, `sprites/sign/` (`sprite.json` + PNG de 32 x 40 px), que el actor nombra con `"sprite": "sign"`. `actor_width` de 32 le da una caja de 16 px de alto
por 32 de ancho, la de los letreros del juego, para poder leerlos de frente.

## Un mapa isométrico y su imagen por referencia

El juego es isométrico: el suelo está dibujado sobre una retícula 2:1 (2 px a la derecha por 1 px hacia abajo). Por eso aquí **todo corre por las diagonales**: `u` va al sureste y `v` al suroeste, un rombo de `u` x `v` es una terraza, y la cara del acantilado cuelga bajo sus dos lados **del frente** (suroeste y sureste); los lados de atrás tocan el mar (cerrado) y no llevan cara. Las rampas y escaleras siguen la pendiente de su valor (`docs/modding/map-rules.md` §1), no la retícula.

- **Saltos y escalas.** Sus tiras son celdas de `triggers.png` puestas **a lo largo del borde suroeste** de la cara (como en los originales): la tira del salto (15 px de alto) queda pegada encima del borde; la de bajar la escala (36 x 18), pegada encima; la de subir, pegada bajo el pie de la cara y 16 px al oeste. La marca de las flechitas de un salto va **sobre el borde de la cara** (medido en los escenarios 355, 375, 395 y 345: la base de la tira es el borde superior del muro y los dientes lo cruzan: unos 6 px en el filo y 4 px sobre la pared). El generador comprueba que cada celda del salto cae en piso plano y que la llegada de cada escala cae dentro de la otra tira.
- **La imagen.** `background.png` es un color liso; las `backgroundParts` pegan **ventanas de la imagen de Parque Central (escenario 330)** de tu propio disco, una por material, y la forma la dan máscaras (`m-*.png`) hechas con los polígonos del diseño. Los materiales, en una sola tabla al principio de `tools/make_stages.py` (`WINDOWS`):

| Material | Ventana del 330 (x, y, tamaño) | Para qué |
|---|---|---|
| `grass` | (402, 768, 32) | césped y la cima de cada terraza (una sola parte repetida sobre todo el mapa) |
| `dgrass` | (348, 318, 32) | pasto alto (zona de combate 2) |
| `dirt` | (432, 376, 64) | senderos, plataformas, la banda de la rampa y de las escaleras, la orilla y las flechitas |
| `earth` | (740, 352, 32) | caras de acantilado y barandas de la rampa |
| `water` | (1536, 400, 128) | el mar y los estanques |

Cada ventana cabe en un mosaico de 128 x 128 y la suma de colores de los materiales de un mosaico queda bajo 256 (`--validate-mod` avisa si no: este mod da 0 avisos).
- **Decoración.** Palmeras (que son los árboles de patear: su pie es el punto de `hiddenSpots`), letreros, una torre y destellos de agua son las **piezas de sprites** de fábrica del Studio (`pc/studio/pieces_builtin.inc`), puestas por id desde el script.

## Regenerar el mapa

```
python3 pc/examples/mods/training-field/tools/make_stages.py
```

Escribe las capas PNG (y las máscaras), los `stage.json`, `tables/field_encounters.json`, `text/*/stages.json` y el sprite (misma salida byte a byte cada vez). Comprueba que el inicio, las salidas, las zonas de
combate, las terrazas, los puntos de pesca y los personajes se alcanzan caminando, y las reglas de los mapas originales (`docs/modding/map-rules.md`): rampas y escaleras, escalas y saltos, agua y pesca, grosor de los muros. Para cambiar el mapa, edita la disposición en el script y vuelve a correrlo.

## Comprobar el mod

```
boot "<disco>.bin" --validate-mod training-field
```

Corre los lectores reales sobre el mod y dice un problema por línea; el resultado esperado es 0 errores y 0 avisos.

## Úsalo como base para tu escenario

1. Copia la carpeta con otro nombre y cambia `name` en `mod.json` (y cambia `training-field:` por tu prefijo en los textos, los encuentros y los `stage.json`).
2. Cambia la disposición en `tools/make_stages.py` (o pinta tus propios `background.png`, `floor.png` y `areas.png` del mismo tamaño) y vuelve a generar.
3. Reubica `spawns`, las salidas (`slots`), los combates (`battles`) y, si quieres, quita árboles, pesca, duelo o cartas: cada parte es independiente.
4. Cambia el punto de entrada en `stages/s330/stage.json` o apunta otro escenario del juego con un nuevo parche.
5. Escribe tus textos en `text/<idioma>/stages.json` y valida con `--validate-mod`.

Detalles de cada formato: `docs/modding/README.md` (§6.11b, la guía "Tu primer escenario nuevo") y `docs/stages.md` (§12 a 17).

## Notas

La bandera de visita (`training-field:visited.*`) se queda en la partida si quitas el mod. Los encuentros originales no cambian.
