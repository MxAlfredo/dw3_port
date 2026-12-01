# ADR-021 — Arte de los escenarios originales por referencia

- **Estado:** ACEPTADA (2026-11-26). El dueño eligió "Sí, por referencia" a la pregunta: "¿permitimos 'arte por
  referencia', es decir, que un mod guarde solo 'zona X,Y,ancho,alto del fondo del escenario N' y el port la copie de tu
  propio disco al cargar, sin llevar píxeles del juego en el mod?".
- **Relacionadas:** ADR-001 (datos públicos), ADR-019 (escenarios originales y objetos), ADR-020 (World Editor, fase W8).

## Contexto

La fase W8 del World Editor (biblioteca de assets para armar mapas) encontró lo
siguiente:

- Lo grande de los escenarios originales está pintado en el fondo: puentes, escaleras, edificios, acantilados y muelles.
  El fondo es una imagen de baldosas de 128x128 en el PACK del escenario.
- Las piezas sueltas (objetos) son props chicos de una hoja por escenario. Hoy un escenario de mod puede tomar una sola
  hoja (`objectSheet`), la de un escenario original.
- La regla de ADR-001 impide que un mod lleve píxeles del juego. Por eso hoy un mod solo puede tomar prestado el fondo
  **entero** de un original, o dibujar el suyo.

## Decisión

1. **Zonas de fondo por referencia.** Un escenario de mod puede declarar zonas tomadas de fondos originales:
   escenario, rectángulo de origen y posición de destino, y opcionalmente una máscara propia del mod. El mod guarda solo
   esos números. El port compone las zonas sobre el fondo del mod al cargar, leyendo los píxeles del disco del jugador.
   Nunca se escriben píxeles del juego dentro del mod ni en sus exportaciones públicas.
2. **Varias hojas de objetos.** Se quita el límite de una hoja de objetos por escenario (regla "sin límites de PS1"):
   cada objeto puede nombrar la hoja original de la que sale. El port resuelve las hojas y sus paletas por referencia,
   igual que hoy con `objectSheet`.
3. **Piezas = arte por referencia + lo jugable.** Una pieza de la biblioteca (puente, escalera, caída, edificio) junta
   su zona de arte por referencia con sus celdas de piso, su franja de disparo y sus salidas, según
   `docs/modding/map-rules.md`. Así la imagen y la colisión siempre coinciden.
4. **Validación.** Si el disco del jugador no tiene el escenario referido, el validador lo informa con el nombre del
   escenario y la zona queda vacía. El juego no se cae.

## Consecuencias

- ADR-001 se mantiene: los repositorios y los mods solo contienen números que apuntan al disco del jugador.
- El formato de escenario y el cargador cambian. No hay compatibilidad con formatos viejos (regla del dueño).
- El Studio puede mostrar las piezas con su arte real, porque lee los datos exportados del propio jugador.
- Queda abierto: los límites de VRAM y de filas de paleta cuando se mezclan varias hojas y zonas. Se miden en W8a y W8b
  antes de prometer cantidades.

## Enmienda 1 (2026-11-26): la colisión viaja con el arte

- **Pregunta y respuesta del dueño.** Pregunta: "¿Autorizás que el Studio copie la colisión del original junto con el
  arte (escribiéndola en el `floor.png` de tu mod) y que actualice la ADR con esa regla?". Respuesta: "si osea me
  gustaria reconoocer la mayoria de assets posibles con sus colisiones y todo, y no solo los que tienen cosas como
  escaleras o eventos".
- **Hecho que la motiva** : la colisión es una capa aparte del arte: un byte por píxel
  en `floor.png` (y `floor1.png` en los escenarios de dos pisos; `src/field/field_mode/map.c:63-92`). Los objetos no
  tienen colisión propia (`StageTile`, `include/field/field_map.h:208-226`). Las piezas generadas con
  `map-rules.md` no alcanzan a los cientos de rampas, escalas y caídas de los originales, y algunas difieren del original.
- **Decisión.** Cuando el Studio copia arte de un original (pincel de textura, piezas, objetos), también puede copiar
  las celdas exactas de `floor.png` y `floor1.png` que están bajo la zona de origen. Las lee de la exportación del
  propio jugador y las escribe en el `floor.png` y el `floor1.png` del mod. Un objeto copiado lleva su `sortY` (el
  desfase del original respecto de `y`) y las celdas cerradas de su base. Esto reemplaza la regla "no se leen ni se
  copian" de `docs/stages.md` (pincel de texturas y piezas) cuando se implemente.
- **Consecuencias.** El repositorio sigue sin datos del juego (ADR-001): las piezas del catálogo guardan solo
  referencias y el Studio copia las celdas en la PC del jugador. Un mod con estas celdas lleva datos derivados del mapa
  original, igual que un escenario hecho con "Copiar como escenario nuevo". El Studio registra en el escenario qué
  zonas copió, para poder avisar al publicar.
- **Cómo queda registrado (W10a).** La pieza de biblioteca guarda solo la marca `"floorFromArt": true` junto a su `art` (escenario y rectángulo; las celdas nunca entran al repositorio ni al archivo de piezas). Al ponerla, el registro de `"pieces"` del escenario (ya existente) guarda `"copiedFloor": true`, la zona de origen en `part`/`parts` y las ventanas `floor` y `floor1` (`rect`, `stamp`, `before`); quitar la pieza devuelve ambas capas byte por byte. La enmienda no fija otro formato: se usa el registro de pieza existente.

## Enmienda 2 (2026-11-30): el suelo también por referencia (W32)

- **Problema.** La enmienda 1 copia las celdas de `floor.png` al mod. Un escenario que toma **todo** el fondo de un original (el fondo marino y el túnel del campo de entrenamiento, de `s825` / `s865`) no puede llevar el suelo del original en el repositorio público (ADR-001), y un suelo propio hecho a mano ignora las rejas y las rocas del dibujo (el jugador las atravesaba).
- **Decisión.** `stage-v2` tiene `"floorParts": [{"stage", "from": [x, y, w, h], "to": [x, y], "planes"?}]`, la misma idea que `backgroundParts`: el juego (y el Studio al abrir) copia esos rectángulos del `floor.png` / `floor1.png` de la exportación del jugador sobre el suelo del escenario al cargarlo; el `floor.png` propio del mod es la base y las zonas se dibujan encima en el orden de la lista. Si no hay exportación, queda el suelo propio con una línea de registro.
- **Consecuencias.** El mod guarda solo números; guardar desde el Studio escribe solo el suelo propio (las celdas cubiertas por una zona vuelven a la base), así que `floor.png` nunca lleva celdas derivadas. Es la alternativa a la enmienda 1 cuando el mod no quiere llevar datos derivados ni siquiera en la PC del jugador. Detalle y mensajes: `docs/stages.md` (suelo por referencia).
