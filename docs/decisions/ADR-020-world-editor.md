# ADR-020 — El World Editor: todo lo que un mod puede cambiar, en el Studio

- **Estado:** ACEPTADA (2026-11-26, el dueño: "de lo otro lo veo bien"; propuesta el mismo día; el dueño: "quiero todo un world editor de todo el juego y no solo en escenarios";
  "lo mas completo que se pueda hacer y que le facilite toda la vida al modder que sea legible entendible estructurado
  limpio y que contenga las mejores practicas de ui/ux y diseño")

## Contexto

El Studio (ADR-017) edita escenarios: mapa, capas, actores, salidas, eventos, combates, objetos, parches, comportamiento,
perfiles de prueba y gestión de mods. Todo lo demás que un mod puede cambiar ya tiene formato, cargador y validador en el
juego, pero hoy se edita a mano en JSON y se arma con herramientas de línea de comandos. El mapeo del 2026-11-26 lo
resume así:

| Área | Formato en el mod | Cargador | En el Studio hoy |
|---|---|---|---|
| Tablas (~38: precios, tiendas, gimnasio, evoluciones, encuentros, cartas, botín...) | `tables/<tabla>.json` | `table_mods.c` (`TmField`: nombre, tipo, rango y nota por campo) | nada |
| Objetos | `content/items.json` | `item_ext.c` | nada |
| Técnicas | `content/techs.json` | `tech_ext.c` | nada |
| Cartas | `cards/<clave>/card.json` + `face.png` | `card_ext.c` | nada |
| Digimon (formas y enemigos) | `digimon/<clave>/digimon.json` (+ modelo por referencia) | `digimon_ext.c` | nada |
| Compañeros | `partners/<clave>/partner.json` + retrato, ícono, sprite de campo, gimnasio | `partner_ext.c`, `partner_train.c` | nada |
| Equipos iniciales, encuentros | `content/teams.json`, `content/encounters.json` | varios | selector de encuentros de combate |
| Modelos 3D | `digimon/<clave>/model/` (glTF + `model.json`) | `model_bake.c`, `tools/model_import.py` | nada |
| Arte (sprites, piezas, menús, imágenes) | PNG indexados con reglas de paleta | `sprite_data.c`, `image_data.c`... | miniaturas |
| Textos, audio, video | `text/<idioma>/*.json`, WAV, AVI | `text_data.c`, `audio_mod.c`, `video_mod.c` | textos de escenarios |

Hoy el paquete de un compañero (betamon-pack) toca más de 6 archivos que se citan por nombre (`"<mod>:<clave>"`), y la
lista de pasos está en la guía (`docs/modding/README.en.md`, "Making a partner pack").

## Decisión

### 1. Un solo editor, un solo modelo de datos

- El Studio crece a World Editor sin cambiar de base: C++ y ImGui en `pc/studio/`, los mismos lectores y validadores que el
  juego (`pc/core/` y `pc/shim/`), y nada reimplementado (ADR-017).
- **Navegador de contenido:** un panel a la izquierda con todo el contenido del mod: Escenarios, Digimon, Compañeros,
  Técnicas, Objetos, Cartas, Tablas, Arte, Textos y Audio. Tiene búsqueda, filtros (propio, original, modificado),
  miniaturas, y "Nuevo..." por tipo. El panel Mods actual pasa a ser su raíz.
- **Inspector único:** cada tipo se edita en el mismo Inspector, con el estilo de `ui_widgets` (secciones, grilla de
  propiedades, ayuda en "(?)"). Lo que no cabe en el Inspector (árbol de evoluciones, línea de tiempo de animación, visor
  3D) abre su propia ventana.

### 2. Formularios que salen de los datos, no a mano

- **Tablas:** los formularios se generan de la referencia que el juego exporta (`data/tables/<tabla>.json`: valores
  originales, rangos, notas y etiquetas de fila). Cada campo muestra el original, el valor del mod y el resultado de los
  operadores (`*k`, `+k`, `-k`). Las listas (tiendas, pasos de efectos de cartas) tienen editor de lista.
- **Registros** (objetos, técnicas, cartas, Digimon): se leen sus esquemas (`docs/modding/schema/*.json`) y la referencia
  `data/content/*.json` para los selectores de "base" con nombre.

### 3. Asistentes para los flujos largos

- **"Nuevo paquete de compañero":** formas, `partner.json`, evoluciones, equipo inicial y una misión de DDNA con plantilla
  (parche de escenario, condiciones especiales, encuentro y objeto DDNA). Termina con una lista de verificación en vivo.
- **"Nuevo enemigo":** forma, modelo por referencia y encuentro, ubicado en un escenario.
- **"Nueva carta", "Nuevo objeto" y "Nueva técnica":** parten de un original ("como este, pero...").

### 4. Arte importado con reglas visibles

- Al importar un PNG se valida contra la regla de su tipo (retrato 32×32N con 16 colores, ícono 44×28, cara de carta
  32×32 indexada, piezas de objeto del mismo tamaño, sprites de hasta 256×224 con 16 colores, gimnasio con 2 páginas × 16
  paletas). Se ofrece reducir la paleta y se muestra el resultado tal como lo dibuja el juego.
- Editor de `sprite.json` (cuadros, origen, animaciones) y de `training.json` (gimnasio) con línea de tiempo.

### 5. Modelos 3D por referencia, con visor

- La creación de modelos sigue en Blender. El Studio edita `model.json`: donante de plantilla, efectos, mapa de
  movimientos y `fill`, con un explorador de donantes.
- Un visor 3D muestra el resultado horneado y las advertencias del validador ("motion slot N has no animation").

### 6. Principios de UI/UX

1. **Una sola forma de hacer cada cosa:** el mismo navegador, Inspector, deshacer y Guardar en todos los tipos.
2. **Lo original a la vista:** cada valor se muestra junto al original, con "Volver al original".
3. **Validación en vivo:** los errores salen del validador del juego, explicados en lenguaje claro, con un clic al campo.
4. **Nada se copia del disco:** todo va por referencia (`"dw3:..."`, ADR-001); el arte importado es del modder.
5. **Probar siempre:** F5 con perfil de prueba desde cualquier tipo (por ejemplo, un enemigo nuevo se prueba en su
   encuentro).
6. **Español e inglés:** todo texto pasa por `tr()`.
7. **Recursos:** previsualizaciones con presupuesto por cuadro; nada pesado en el hilo de la interfaz.

### 7. Fases

| Fase | Contenido | Por qué en este orden |
|---|---|---|
| W1 | Navegador de contenido + inspector de tablas generado | Mayor valor por esfuerzo: unas 38 tablas a la vez (gimnasio, tiendas, cartas, botín) |
| W2 | Objetos, técnicas y cartas (registros + cara de carta 32×32) | Formularios chicos con mucho uso |
| W3 | Digimon y enemigos (`digimon.json`, encuentros, modelo por referencia con explorador de donantes) | Base de los paquetes |
| W4 | Compañeros: `partner.json`, árbol de evoluciones visual, equipos, asistente de paquete y de enemigo | Cierra "armar un paquete" de punta a punta |
| W5 | Arte: importación validada, reducción de paleta, editor de sprites y de animaciones de gimnasio, piezas de objetos | Lo que hoy se hace con scripts |
| W6 | Textos de todo el juego (con ajuste a la caja), audio y video (selección + validación + vista previa) | Completa el contenido |
| W7 | Modelos: editor de `model.json`, visor 3D del resultado horneado | Lo más pesado, al final |

Cada fase se entrega con pruebas sin pantalla (como `--studio-test-*`), capturas revisadas, documentación y la tabla de
español completa.

## Consecuencias

- El Studio pasa a ser la forma recomendada de modificar el juego; las guías de `docs/modding/` se reorganizan con el
  Studio primero, sin perder la referencia de formatos.
- Ningún formato cambia por el editor. Cuando haga falta, se suma un campo opcional (como `about`), siempre con su prueba.
- El código del Studio crece: cada tipo va en su carpeta (`pc/studio/<tipo>/`) con sus pruebas, para que un modder o
  colaborador lo encuentre.
