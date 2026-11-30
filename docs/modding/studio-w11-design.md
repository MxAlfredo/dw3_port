# W11: editor de escenarios al estilo Godot/Unity (propuesta)

Origen: los pedidos del dueño para el World Editor. Estudio de solo lectura del Studio de entonces. Estado:
**propuesta**, pendiente de la aprobación del dueño.

## Qué se ve tosco hoy (evidencia)

- Letra base de 18 px (`pc/studio/ui_scale.cpp:16`) con espaciado 8x8 y relleno 6: filas de unos 34 px. Capas muestra
  3 filas; el árbol de Mods lista 12 categorías por mod aunque estén en "(0)".
- Paredes de texto: el Inspector tiene 8 párrafos y 14 líneas de ayuda (`inspector.cpp`), el editor de conductas 34
  (`behaviour_ui.cpp`), Flags imprime dos párrafos sobre sus controles y la barra de opciones repite una frase fija.
- Todo pesa igual: barras de acento llenas, botones, fichas y pestañas del mismo tamaño. El mapa ocupa ~40% del ancho.
- Desalineaciones: el valor del deslizador tapa la manija (Capas), el ojo de capa es del tamaño de un botón, columnas
  del Inspector cortadas con barra horizontal.
- Un original de solo lectura muestra las mismas herramientas (apagadas) y el perfil de prueba, que no sirven ahí.

## Estructura propuesta

```
┌ Archivo Editar Ver ─────────────────────────────────────────────── ┐
│ [Terreno][Objetos][Personajes y eventos][Historia][Probar]   💾 ↶ ↷ ▶ │
├──────────────┬──────────────────────────────────┬─────────────────┤
│ Escena       │  ┌─┐                    zoom ⊕ ⊖ ▦ │ Inspector       │
│ 🔍 buscar     │  │▣│  (mapa)                       │ ▾ Posición      │
│ ▾ Capas  👁 🔒│  │▤│                               │   x   512       │
│ ▾ Actores    │  │✎│                               │   y   656       │
│   • pescador │  └─┘                               │ ▸ Apariencia    │
│ ▾ Salidas    │                                    │ ▸ Conducta  (?) │
├──────────────┴──────── s330 · 1024x768 · 512,640 · 100% · Parche ┤
│ [Assets][Problemas][Flags][Consola]   🔍  piezas objetos texturas   │
│ ▢ ▢ ▢ ▢ ▢ ▢ ▢ ▢   (miniaturas; arrastrar al mapa coloca)          │
└──────────────────────────────────────────────────────────────────┘
```

- **Modos** (pestañas arriba): filtran herramientas y paneles; los datos del escenario son los mismos.
  Terreno = pinceles de piso y áreas, textura, piezas. Objetos = seleccionar, piezas, objetos, escondites.
  Personajes y eventos = spawns, actores, salidas, batallas. Historia = banderas y guía de historia en lugar del
  Inspector. Probar = perfil de prueba y lanzar.
- **Escena** (izquierda): reemplaza Capas y el árbol de Mods. Capas con ojo y candado; ítems agrupados por tipo con
  ícono de su color. El árbol de mods pasa a Archivo > Abrir escenario y al navegador de assets.
- **Mapa**: barra de herramientas flotante dentro del mapa (íconos, nombre y tecla en el tooltip), controles de zoom
  arriba a la derecha, barra de estado abajo (escenario, tamaño, celda bajo el cursor, zoom, insignia parche/original).
- **Inspector**: grupos plegables (Posición, Apariencia, Conducta, Aparece cuando, Charlas), filas compactas
  etiqueta/valor, flecha para volver al original al pasar el mouse, notas plegadas. Sin selección: datos del escenario.
- **Abajo**: navegador de assets con miniaturas (piezas, objetos, texturas, personajes), categorías, búsqueda y
  arrastrar al mapa para colocar; pestañas Problemas, Flags y Consola.
- **Originales (S8)**: insignia "Original (solo lectura)" y un solo botón principal "Crear parche"; solo Seleccionar;
  Inspector sin campos editables. **Parches**: insignia "Parche de s330", solo herramientas que agregan.
- **Ayuda en hovers**: cada párrafo pasa a un (?) en el encabezado o al tooltip de la etiqueta; texto vacío solo cuando
  una lista está vacía, una línea tenue.

## Sistema visual

- Letra de interfaz 14 px, secundaria 12-13 px, títulos 15 px; Inter (ya incluida). Íconos Lucide 16 px en filas y
  20 px en la barra del mapa.
- Espaciado: ItemSpacing 6x4, WindowPadding 8x8, FramePadding 8x4, IndentSpacing 14, redondeo 4 (ventanas 6),
  barra de desplazamiento 10.
- Paleta oscura neutra actual con un paso más oscuro de fondo; un solo acento (azul) para selección, herramienta
  activa, botón principal y foco; colores de familia solo en íconos pequeños, nunca en texto; encabezados sin barras
  llenas.
- Inglés y español: columnas por porcentaje con elipsis y tooltip con el texto completo; botones con ícono y una
  palabra.

## Plan por partes (~400 líneas cada una, en orden)

1. Sistema visual (`theme.cpp`, `ui_scale.cpp`, `ui_widgets.cpp`).
2. Texto a hovers (`inspector`, `flags_panel`, `map_view`, `pieces_ui`, `tools`, `stage_browser`, `story_guide`).
3. Árbol de escena (`scene_tree.{h,cpp}` nuevo; reemplaza `layers_panel`).
4. Barra flotante y barra de estado del mapa (`map_view`, `tools`).
5. Pestañas de modo y diseños por modo (`studio.cpp` `buildLayout`, `menu_bar`, `modes.cpp` nuevo); versión del
   diseño en `studio.ini` para reiniciarlo una vez.
6. Inspector por grupos y estados original/parche (`inspector`, `behaviour_ui`, `stage_patch`).
7. Navegador de assets con arrastrar y soltar (`asset_grid.cpp` nuevo, `thumbs`, `pieces`, `catalogue`, `pickers`).
8. (Opcional) Ventanas modales de registros, compañeros, arte, modelos, medios y tablas como paneles acoplados.

Cada parte mantiene las pruebas `--studio-test-*` que ya existen y agrega capturas en español e inglés.
