# ADR-019 — Escenarios originales en el Studio y objetos del mapa

- **Estado:** ACEPTADA (2026-11-25; el dueño: "aun no veo que tome los datos del mapa completo [...] no puedo mover los
  ya existentes")

## Contexto

El editor del Studio (ADR-017, ADR-018) abre solo escenarios de mods en `stage-v2`. Lo que falta, según el mapeo del
2026-11-25:

- La exportación de un escenario original (`data/stages/sNNN/`) trae `stage.json` (`stage-v1`: actores, ranuras,
  eventos, combates), las baldosas de 128 px (`tiles/RR_CC.png`) y las piezas de la hoja de objetos (`objects/`).
- **No trae** las capas de piso, zonas y disparadores (viven en `S<nnn>TMPK.BIN`; las entradas las fija cada
  `setupStage` con `FIELDSTG_map.setFile`, y cambian por escenario: `wstag540` usa 2, 3 y 4), ni el fondo armado.
- **Los objetos del mapa** (árboles, carteles: `StageTile`, `include/field/field_map.h:208-226`) solo existen como
  tablas compiladas en `src/field/stages/*/wstagNNN.c`; `stage-v1` guarda solo su cantidad. Un mod no puede moverlos ni
  agregarlos, y un escenario de mod no tiene ninguno (`MsStage.objects` nunca se llena; `pcModStageSetup` pone una tabla
  vacía, `pc/boot.c:2447`).

## Decisión

### 1. La exportación trae el escenario completo (`stage-v1` versión 5)

`pcExportStageData` ya corre el `setupStage` de cada escenario; con eso sabe qué entradas del TMPK son cada capa y tiene
la tabla de objetos. Se agrega a cada `data/stages/sNNN/`:

- `floor.png`, `areas.png`, `triggers.png`: las capas decodificadas con `mlDecode` (PNG indexado, 1 píxel por píxel del
  mapa, el mismo formato que `stage-v2`).
- `background.png`: el fondo armado desde las baldosas (una sola imagen; con una paleta por baldosa en el disco, se
  guarda a color verdadero si no cabe en 256 colores).
- En `stage.json`, `objects` pasa de cantidad a lista: cada objeto con un `id` estable (`obj-<n>` por su orden en la
  tabla), `x`, `y` y los campos de `StageTile` con nombres legibles (`frame`, `depth`, `anim`, `clutRow`, `cycle`...).

### 2. El Studio abre los originales

- El panel Mods muestra "Juego original" con los escenarios exportados. Se abren con el mismo modelo del núcleo
  (`CoreStage`), cargados desde `stage-v1` v5 por una función del núcleo (`coreStageFromOriginal`).
- Un original se abre **de solo lectura**. Dos acciones: **"Copiar como escenario nuevo"** (crea un `stage-v2` en un mod,
  con fondo, capas, ítems y objetos) y, más adelante, **"Editar con un parche"** (escribe un `stage-patch-v1`).

### 3. Objetos del mapa en `stage-v2`

- `objects[]`: ítems con `id`, `x`, `y` y la pieza que dibujan. En la primera fase la pieza sale de la hoja de un
  escenario original (`"sheet": 330`, `"frame": 6`, `clutRow`, `depth`), así que un escenario copiado conserva sus
  árboles y carteles sin arte nuevo.
- El juego los construye: `stage_new` arma la tabla `StageTile` en `MsStage.objects` y usa la hoja del original como
  entrada 0 del TMPK del escenario de mod.
- En el editor son ítems más: se seleccionan, se mueven y se duplican con las herramientas que ya existen.
- Arte propio para objetos (PNG del mod) es una fase posterior.

### 4. Orden

1. Exportación v5 (capas, fondo, objetos con posición) y su prueba.
2. `coreStageFromOriginal` y los originales en el Studio, de solo lectura.
3. `objects[]` en `stage-v2`: núcleo, juego y editor; "Copiar como escenario nuevo".
4. Mover objetos de un original con un parche (`stage-patch-v1` gana una sección `objects`).

## Consecuencias

- Los datos exportados crecen (tres PNG de capas y un fondo por escenario). Siguen siendo datos del usuario, nunca del
  repositorio (ADR-001).
- `stage-v1` sube a versión 5. La exportación existente se rehace sola porque la versión cambia (ADR-005).
- El servidor en línea lee los mismos escenarios completos que el editor.
