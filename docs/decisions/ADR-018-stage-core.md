# ADR-018 — `pc/core/`: la capa de datos sin pantalla y el modelo de escenario `stage-v2`

- **Estado:** ACEPTADA (2026-11-25; el dueño pidió el editor de mapas "pensando que funcione a un futuro con el online" y
  "no limitarnos a ps1, podemos cambiar todo lo necesario para que sea mas legible")

## Contexto

El editor de mapas del DW3 Mod Studio (ADR-017) y un futuro servidor en línea
necesitan leer, validar y guardar un escenario **sin** el juego corriendo. Qué hay hoy (mapeo del 2026-11-25, L8 del
documento de tareas):

- Ya son puros (búfer entra, búfer sale): `map_layers` (capas TMPK), `map_pack` (baldosas PACK), `png_read`,
  `png_write` y el modelo `SdStage` de `stage_data`.
- `stage_codes` y todo lector JSON dependen de `ExtJson`, que vive en `content.c` junto al registro de contenido
  (`mods.h`, `text_data.h`, `port_log.h`): por eso nada que lea JSON se puede enlazar solo.
- `stage_new` (lector de `stage-new-v1`) tiene estado estático y se registra en `mod_stages`, que incluye
  `game_state.h`. No existe ningún escritor de `stage-new-v1` ni de `stage-patch-v1`.
- Los límites que hoy pasan por este camino vienen de PS1: 255x255 celdas de 128 px, 255 baldosas, 5 sprites x 3 listas
  por baldosa, 2 pares de condiciones por ranura, ranuras de disparo 1..31 (5 bits en la capa de disparos), 8 combates
  por zona, 256 escenarios de mod, alturas solo como valores del piso.

## Decisión

### 1. `pc/core/`: datos sin pantalla

- Carpeta nueva `pc/core/` con las bibliotecas de datos del port: C99, sin SDL, GL, PsyQ, encabezados del juego ni
  estado global (todo vive en estructuras que el llamador crea y libera). Se compila como `libdw3core.a`.
- Se **mueven** ahí (no se copian): `map_layers`, `map_pack`, `png_read`, `png_write`, y `ExtJson` sale de `content.c`
  a `core/json.{c,h}`; `content.c` y el resto pasan a usarlo desde ahí. `stage_codes` se mueve cuando ya no dependa de
  `content.h`.
- Una prueba de host (`coretest`) enlaza solo `libdw3core.a` y la libc: si un archivo de `core/` llama algo de afuera,
  el enlace falla. Esa es la regla de la carpeta, no un comentario.
- El juego, el Studio, las pruebas y un servidor futuro enlazan la misma biblioteca: un solo lector por formato.

### 2. El modelo de escenario y el formato `stage-v2`

- `core/stage.{c,h}`: `CoreStage` (nombre de trabajo) con capas a resolución completa (piso, zonas, fondo indexado con
  su paleta), salidas, puntos de aparición, zonas de combate, actores, charlas y eventos. Arreglos dinámicos, nunca
  tamaños fijos. Funciones: cargar carpeta, validar (lista de problemas con ruta al campo, la que muestra el panel de
  Problemas), guardar carpeta. Cargar y guardar es una ida y vuelta exacta (prueba).
- Formato en disco `stage-v2` (mismo contenedor que hoy: `stages/<nombre>/stage.json` y PNG indexados). Cambios frente
  a `stage-new-v1`, sin compatibilidad hacia atrás (los ejemplos se reescriben, como pide la regla del dueño):
  - **IDs estables:** cada salida, actor, evento, zona y punto de aparición tiene un `id` de texto único en el
    escenario. Los índices solo existen al hornear para el motor. Un servidor manda eventos por ID.
  - **Varios puntos de aparición:** `spawns[]` reemplaza a `start`; el primero es el de siempre, los demás son para
    otros jugadores o entradas.
  - **Semilla por zona:** cada zona de combate puede llevar `seed`; sin ella el motor sigue igual. Es lo que permite
    encuentros iguales en dos clientes sin compartir el RNG global.
  - **Sin datos de dibujo en el modelo de juego:** el fondo es un archivo de imagen referenciado; el núcleo nunca toca
    VRAM ni texturas.

### 3. Los límites viven en un solo lugar

- El modelo no tiene topes. Los topes del motor actual se describen en una tabla (`coreEngineLimits`) que el horneado
  consulta y reporta como problemas legibles ("esta zona tiene 9 combates; el motor admite 8").
- Quitar un límite = cambiar el motor (con accesor `#ifdef DW3_PC` y `make VERSION=eu compare`) y subir el número en esa
  tabla. Cada tope de la lista del contexto es una tarea propia, en el orden en que el editor lo necesite.

### 4. Qué no cambia ahora

- `stage-patch-v1` (parches a escenarios originales) sigue igual; pasa a `core/` cuando el editor edite escenarios
  originales.
- Los escenarios originales siguen exportándose como `stage-v1` de referencia; unificarlos con `stage-v2` se decide
  cuando el editor los abra.

## Consecuencias

- El juego enlaza `libdw3core.a`; los cambios del juego para leer `stage-v2` van en `stage_new.c` (que se vuelve una
  capa delgada: carga con el núcleo y hornea TMPK y PACK).
- Las guías (`docs/modding/`, `schema/stage-v2.schema.json`) y los mods de ejemplo se actualizan en la misma tarea que
  cambia el formato.
- El servidor en línea, cuando exista, lee el mismo formato en el lenguaje que quiera: el contrato es el formato, no el
  código.
