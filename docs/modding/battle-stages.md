# Escenarios de batalla

Un escenario de batalla es el fondo en 3D de un combate (el cielo y el suelo de la hierba, la cueva de hielo, la lluvia de código del DNA). Esta página dice **cómo lo guarda el juego** y **cómo lo
dibuja el Studio** detrás de "Reproducir técnica" y en la pestaña "Modelo 3D". Todavía no se pueden crear ni cambiar escenarios: es solo lectura (ver "Para editarlos" al final).

## Cómo lo guarda el juego

- `FILE_FIGHT_STAGES` (archivo `0x1CB` del disco EU) es una tabla de filas `FightStageInfo` de `0x58` bytes (`include/battle/battle_mode/stage.h`) que acaba en la primera fila cuyo modelo es 0. El disco
  tiene **57**. El número del escenario es el de su fila: es el que nombran el comando `stage` de un guion y la preparación de la batalla.
- Cada fila dice: el modelo (`archivo << 16 | entrada`), los movimientos (lo mismo; 0 si no tiene), la música (un índice de `FIGHTSTG_stageMusic`, o -1), el color al que se limpia la pantalla, hasta 8 huesos
  que se dibujan aunque su caja parezca fuera de la pantalla (`setBoneNoBoundsCheck`), y las **luces**: tres luces planas (`GsF_LIGHT`: dirección y color) más el color ambiente.
- El fondo **negro** (0, 0, 0) se dibuja como (1, 1, 1) (`FIGHTSTG_fadeStage`).
- El escenario es un modelo de batalla corriente (`FIGHTSTG_createPlainModel`, el mismo de los modelos de efecto) cuyas texturas van en la VRAM desde `(0x280, 0)`: hasta **tres páginas** de 64 medias
  palabras, una al lado de la otra (`TimLoader.loadArchive`). La entrada de textura del modelo es un archivo de TIM, uno por página.
- En un polígono, el comando de textura `0x01` lleva `u, página, v, cx, cy, modo`: la **página** es el TIM del que toma los píxeles (la página X de la textura es `0x280 + 0x40 * página`); `cx, cy` es dónde
  está su CLUT, contado desde la primera página (puede caer en otra página); el último byte es la profundidad de la textura (0: 4 bits, la única que usan los escenarios). El comando `0xE<n>` fija la
  **mezcla** de los polígonos que siguen: 0 es opaco, 1 a 4 es el modo `n - 1` de semitransparencia de la PS1 (1: B/2 + F/2, 2: B + F, 3: B - F, 4: B + F/4).
- El escenario se mueve con la ranura 0 de sus movimientos, en bucle, como un modelo de efecto (cielos que giran, lluvia): es lo que el Studio reproduce.
- Un escenario del guion: `stage <id>` cambia al escenario `id` (0 vuelve al de la batalla, -1 no hace nada, `0x38` es el de la técnica: el que da su elemento o familia), apaga el viejo y enciende el nuevo con
  los tiempos de fundido del comando; el modo 1 solo carga sus movimientos.

## Cómo lo lee el Studio

- `shim/battle_stage.c/.h` (C, sin GL ni estado): `battleStageParse` lee la tabla (los 57 del disco; `battlestagetest.c` lo comprueba con una tabla hecha a mano), `battleStageClear` el color de limpieza y
  `battleStageLightRows` las luces como filas de la matriz de luz del GTE (menos la dirección, de largo 1).
- `shim/model_view.c`: la textura es ahora un **archivo de TIM** (`ModelView.npages`, hasta `MV_PAGES` = 4, `tex[página]`); cada polígono dice su página (`MvPoly.page`), su mezcla (`abr`), la profundidad de su textura
  (`tpMode`) y si tiene textura (`textured`). `modelViewTexture` pone las páginas una al lado de la otra (`MV_TEX * npages` de ancho) y una CLUT se busca por su columna a lo largo de todas ellas.
  Los luchadores y los modelos de efecto tienen una página, mezcla 0 y página 0 en todos sus polígonos y **se leen igual que antes**: `studio/model_hash.h` saca, del disco y en cada corrida, un hash de lo que se leyó (geometría,
  UV, CLUT, claves, movimientos, la primera página y la imagen RGBA) de los **248 luchadores** y los **130 modelos de efecto**; `--studio-test-battle-stages` lo imprime y lo compara con `DW3_MODEL_HASH_EXPECT="<hash luchadores> <hash efectos>"`
  si está puesta (no se guarda nada del juego: solo se compara entre una corrida con el código viejo y otra con el nuevo).
- `studio/battle_stages.cpp/.h`: lee la tabla y cada escenario del disco bajo demanda (nada se escribe), los pone en un `ModelScene`, los dibuja (`drawBattleStage`) y arma el panel de propiedades del Inspector.
- `shim/tech_play.c`: cada tick del reloj dice el escenario que el guion dejó puesto (`TechFrame.stage`: el id, o -1 si es el de la batalla); la línea "no se muestra: los cambios de escenario" ya no existe.

## Qué se ve

- **Reproducir técnica** (pestaña Técnicas del panel Modelo 3D): detrás de la imagen, el escenario. Debajo de los controles hay una fila **Escenario**: el escenario propio de la batalla (el combate real lo da el lugar de
  la pelea; el reproductor empieza en el escenario 1) y la casilla **Seguir los escenarios del guion** (activa: una orden `stage` cambia el escenario en su tick y `stage 0` vuelve al elegido). Elegir un
  escenario, o el botón **Propiedades del escenario**, muestra sus datos en el **Inspector**: dónde está su modelo, sus movimientos, la música, el color de fondo, los huesos sin prueba de límites, las luces y qué
  tiene el modelo. La pantalla se limpia al color de la fila y el escenario se dibuja con la misma cámara de la técnica (la del juego o la órbita), en el origen, con sus luces y su movimiento (que corre desde el tick en que
  entró).
- **Modelo 3D** con la casilla **Cámara de batalla**: el mismo escenario detrás del luchador con la cámara de su fila (lista **Escenario**, "Sin escenario" lo quita). Con la órbita libre no se dibuja.
- Los huesos "sin prueba de límites" se dibujan siempre (el Studio no hace ninguna prueba de límites: dibuja todo lo que mira hacia la cámara).

## Lo aproximado (se dice en la pantalla y aquí)

- Brillo: el juego dibuja `texel * color / 128`, con el color de las luces hasta casi 2 veces; el Studio multiplica la textura por el color hasta **1** (nunca más claro que la textura), así que el escenario se ve un poco
  más apagado que en el juego.
- Semitransparencia: se mezclan con la mezcla de la PS1 (B/2 + F/2 con alfa 1/2, B + F y B + F/4 con mezcla aditiva, B - F con la resta de la GPU) **todos** los texels de un polígono semitransparente; la PS1 solo mezcla los
  que tienen el bit STP (el 15) de su color. Un texel de color 0 es transparente, como en el juego.
- Un polígono sin textura (en los escenarios del disco no hay: 0 de 41783) se dibujaría plano con su sombra; los comandos de color plano `0x02..0x05` no se leen.
- La textura se filtra en lineal (el juego la muestrea sin filtrar y con tramado).
- Un polígono con algún vértice detrás de la cámara no se dibuja (no hay recorte contra el plano cercano).
- El orden de los polígonos es por profundidad media, no la tabla de ordenación de la PS1.

## Comparado con el juego

Se compararon con `boot <disco> --preview-technique` el escenario **14** (la cueva de nieve, la que usa la prueba de batalla) y el **29** (la lluvia de código del DNA, `dw3:tech/374`): el cielo, el telón de roca y nieve, el suelo y la
cámara coinciden; la lluvia verde y las letras "DIGIMON"/katakana tienen la misma forma y la misma disposición, con otra fase (la animación no se alineó al cuadro).

## Para editarlos más adelante

Haría falta: escribir la tabla (cambiar las filas: color, huesos, luces, música) en un mod, como hoy se hace con las otras tablas (`table_mods`), y que el juego la lea de ahí; poder traer un modelo propio (el camino de
`model_bake` para el glTF, ahora con hasta tres páginas y los comandos de mezcla en el horneado, que hoy escribe una sola página y ninguna mezcla); y un `stage` propio en los guiones que lo nombre por su clave
(como el `effect_model` por nombre de `effect-models.md`). Nada de eso se hizo: esta tarea solo lee.

## Créditos

La idea de leer la tabla y las páginas de textura de un escenario y de que la fila de la matriz de luz es menos la dirección viene de `dw3-model-viewer` (MIT, `src/stage.cpp`, `src/model.cpp`, `src/game.cpp`); el código es
propio y se comprobó contra `include/battle/battle_mode/stage.h`, `src/battle/battle_mode/stage.c` y `model_mesh.c`. Lo que ese visor agrega (viento, niebla, objetos) son invenciones suyas, no del juego.
