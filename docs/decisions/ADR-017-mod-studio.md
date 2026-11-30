# ADR-017 — DW3 Mod Studio: un editor todo en uno para la comunidad

- **Estado:** ACCEPTED (decisión del dueño, 2026-11-24: "lo que más recomiendes y que sea fácil para los modders")

## Contexto

La plataforma de mods ya cubre casi todo el contenido (ADR-006, ADR-016): tablas, Digimon, compañeros, técnicas, objetos,
cartas, encuentros, escenarios nuevos, personajes con charlas, modelos glTF, audio y video. Pero hacer un mod hoy exige:

1. Entrar al menú *Opciones > System > Prepare modding files* para exportar los datos pesados.
2. Escribir JSON a mano guiándose por una guía de más de 2000 líneas y 21 esquemas.
3. Usar banderas de línea de comandos (`--new-mod`, `--validate-mod`) y herramientas en Python con Pillow.
4. Arrancar el juego y llegar a mano al lugar donde se ve el cambio.

Son demasiados pasos y piden saber programar. Otros juegos lo resuelven con un editor gráfico de un solo programa
(el World Editor de Warcraft 3 es la referencia del dueño). `Feerdus95/dw3-native-port` tiene un editor de campo y un visor
de modelos aparte; su código no se puede reutilizar (son parches contra un commit fijo del decomp), pero sus documentos
(MIT) sirven como referencia de formatos.

## Decisión

### 1. Un programa aparte, el mismo motor

- **DW3 Mod Studio** es una ventana propia, separada del juego: `boot --studio`, con su propio acceso directo
  ("DW3 Mod Studio") en las versiones de escritorio (Linux y Windows). No existe en Android.
- Está en el mismo ejecutable y enlaza la misma capa de datos en C: los mismos lectores, validadores, exportadores y
  el horneado de modelos que usa el juego. Nada se reimplementa, así que lo que el Studio acepta es lo que el juego carga.
- Interfaz con Dear ImGui (MIT) sobre SDL2 + OpenGL, código nuevo en `pc/studio/` (C++ solo en esa carpeta; llama a la
  capa de datos por `extern "C"`). La dependencia se trae por referencia con versión fija (`tools/deps.sha256`).

### 2. Cero pasos previos

- Al abrir el Studio por primera vez: elegir el disco (o usar el que el juego recuerda) y exportar todo con una barra de
  progreso. Es la misma exportación idempotente de `--export-all`.
- Se quita la fila *Prepare modding files* del menú de opciones del juego: el jugador no necesita saber que existe.
  `--export-all` queda para pruebas y uso sin pantalla.

### 3. Una sola forma de trabajar

Pantalla de inicio con plantillas ("Compañero nuevo", "Enemigo nuevo", "Escenario nuevo", "Balance y precios",
"Traducción", "Reemplazar imágenes y sonidos") y la lista de mods del usuario. Dentro de un mod:

| Zona | Qué hace |
|---|---|
| Árbol del mod (izquierda) | las carpetas de `asset-v1` con nombres legibles; agregar asset con un botón, nunca crear carpetas a mano |
| Editor (centro) | la vista del asset: tabla, sprite, mapa del escenario, modelo 3D, texto |
| Inspector (derecha) | formulario generado desde el esquema JSON del asset: tipos, rangos, listas de valores, ayuda por campo |
| Problemas (abajo) | validación en vivo con los lectores reales; clic en un problema lleva al campo |
| Barra superior | **Probar**, **Exportar .zip**, **Abrir carpeta** |

- **Probar** lanza el juego en un proceso nuevo, con el mod activo, directo al lugar del asset (el combate con ese Digimon,
  el escenario, el compañero sembrado). Al ser un proceso nuevo, la regla "los mods se cargan una vez" sigue igual.
- El Studio guarda siempre en la carpeta del mod con el formato `asset-v1`: un mod hecho a mano y uno hecho en el Studio
  son lo mismo y se pueden mezclar.
- Exportar `.zip` valida antes y produce un paquete instalable; arrastrar un `.zip` al Studio lo instala.

### 4. Las herramientas en Python pasan al Studio

Vista de atlas, cambio de paleta, retrato desde modelo, importación glTF y comparación de balance se vuelven vistas del
Studio, para que un modder no necesite Python ni Pillow. Los scripts quedan para el desarrollo del port y se borran
cuando su vista exista y esté probada.

### 5. Reescrituras

Se reescribe lo que el Studio necesite, no por rendimiento: cada lector de datos pasa a ser una función pura sobre un
búfer (sin estado global del juego ni estructuras de memoria de PS1), lo que también sirve a la visión del servidor en
línea. Optimizar el juego por velocidad no es objetivo de este ADR.

### 6. Fases

1. **S1 Armazón:** ventana, primer arranque con exportación, inicio con plantillas, árbol, inspector desde esquemas,
   problemas en vivo, Probar, Exportar .zip. Con esto ya se editan todas las tablas y registros JSON.
2. **S2 Imágenes y sprites:** visor de sprites y atlas, paletas, importar PNG.
3. **S3 Escenarios:** editor de vista superior: mosaicos, alturas y rampas, objetos, personajes y charlas, salidas.
4. **S4 Modelos:** visor 3D con animaciones, importar glTF, retrato.
5. **S5 Disparadores:** la fase 3 de ADR-006 (scripts Lua) con un editor de eventos encima; tiene su propio ADR.

Cada fase termina con tests de host, una prueba sin pantalla y su sección en `docs/modding/`.

## Consecuencias

- La guía `docs/modding/` se reorganiza: primero el Studio, después la referencia de formatos para quien edita a mano.
- El juego para el jugador queda más simple (una fila menos en opciones).
- El Studio es solo de escritorio; en Android se juegan los mods, no se hacen.
- Nueva dependencia (Dear ImGui) en el build de escritorio.
