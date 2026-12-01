# Modelos de efecto 3D propios

Un mod de contenido puede traer sus **propios modelos de efecto** (proyectiles, anillos, rayos: lo que lanza el comando `effect_model` de un guion de técnica) hechos a partir de un
**glTF 2.0**, con el mismo camino de importación que los modelos de los Digimon (`docs/modding/README.md` §8.1, `pc/shim/model_bake.h`). El juego los hornea **una vez, al cargar los mods**, y el combate los lanza con
la tarea de modelo de efecto del propio juego; nada del disco se copia ni se toca.

## La carpeta

```
mods/mi-mod/
  effect-models/
    anillo/
      model.json      (model-src-v1)
      model.gltf   model.bin   model.png
```

`<nombre>` es una clave (a-z, 0-9, `-` y `_`, hasta 48 caracteres). El modelo se llama `"<mod>:<nombre>"` (`mi-mod:anillo`).

`model.json` es el mismo `model-src-v1` de los Digimon (`gltf`, `fitHeight` o `scale`, `motions`...). Lo que un modelo de efecto necesita:

- las ranuras de movimiento **0 y 1** asignadas a una animación (el hornero pide las dos; la tarea del juego reproduce la primera): `"motions": {"0": {"animation": "giro", "loop": false}, "1": {"animation": "giro", "loop": false}}`;
- que la animación **no se repita** (`"loop": false`) si el efecto debe terminar con ella: la tarea acaba cuando su movimiento acaba. Con `"loop": true` el modelo se queda hasta que el guion acaba;
- un tamaño parecido al de los del juego: `fitHeight` de 500 a 1500 para un proyectil o un anillo;
- los demás avisos del hornero sobre las ranuras de combate de un luchador no valen aquí (se omiten).

Un modelo que no se puede hornear se omite con una línea `effect-models <ruta> rejected: <motivo>` en el registro (`--validate-mod` la muestra); el juego sigue.

## Usarlo en un guion

En un guion propio (`docs/modding/battle-scripts.md`) el campo `model` de `effect_model` y `load_effect_model` acepta el **nombre**:

```json
{"do": "load_effect_model", "model": "mi-mod:anillo"},
{"do": "effect_model", "model": "mi-mod:anillo", "at": [0, 0, 0], "rot": [0, 0, 0]}
```

El juego lo traduce al número que le toca (los números nuevos empiezan en 1000; el nombre es el estable). Como con los modelos del juego, el guion lo carga (`load_effect_model`) antes de
lanzarlo, y a lo sumo 3 modelos de efecto viven a la vez. La posición y el giro se escriben como los del juego (la `y` y la `z` de la posición se niegan al correr).

## Cómo lo engancha el motor

Las dos funciones que leen `FIGHTSTG_effectModels` (`FIGHTSTG_getEffectModelFile` y `FIGHTSTG_startEffectModel`) se anteponen al enlazar (`-Wl,--wrap`, `SFX_WRAPS` en `pc/Makefile`; es el mismo
mecanismo de `docs/modding/sprite-effects.md`). Para el número de un modelo del mod responden con el archivo horneado (un archivo virtual: la entrada 1 es el modelo y la 0 sus movimientos); para
cualquier otro llaman a la función del juego sin tocarla. No se tocó `src/` ni `include/`. Código: `pc/shim/effect_model_mod.c` (registro y horneado), `pc/shim/effect_model_hook.c` (el enganche).
Pruebas: `make -C pc effectmodelmodtest` y `boot <disco> --studio --studio-smoke --studio-test-effects` (un glTF que la prueba escribe, importado, usado por un guion editado; `--validate-mod` sale con 0 y el
combate lo empieza).

## En el Studio

La pestaña **Efectos** tiene «Tus modelos de efecto» y **Importar modelo de efecto...**: se elige el mod, el nombre, la altura y el `.gltf` (con su `.bin` y su PNG al lado); el Studio copia los archivos,
escribe el `model.json` (la primera animación del glTF, una vez) y hornea el modelo; si el hornero lo rechaza, no queda nada. El editor de guion lo elige por su nombre y el reproductor de técnica
lo dibuja volar.
