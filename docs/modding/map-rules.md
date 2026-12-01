# Reglas de los mapas originales (medidas de los datos)

Qué cumplen las capas de colisión de los escenarios del disco, para que un escenario nuevo (por ejemplo `training-field`) se
sienta como uno normal. Todo sale de medir `floor.png`, `floor1.png`, `triggers.png` y `stage.json` exportados
(`~/.local/share/dw3port/dw3/data/stages/sNNN/`) más el C que los lee. Son medidas, no el código del juego: lo que no se
midió se dice. Sin cadenas ni datos del disco aquí, solo números y coordenadas (ADR-001).

Método: 293 escenarios, 143 capas distintas (muchos son copias: s330/s331/s940, s345/s346/s943, s385/s386/s951...). Para
cada capa: histograma de valores, componentes conectados de cada pendiente (4-vecinos), corridas de cerrado entre
transitables, recorridos simulados con la misma aritmética entera de `FIELDSTG_getWalkStep`, y las ranuras de
`stage.json` cruzadas con `triggers.png`. Una "unidad (2,1)" es un paso de 2 px en x y 1 px en y (la dirección plana
NO/SE del juego).

## 0. Cómo camina el jugador (lo que limita el grosor de un muro)

| Dato | Valor | Evidencia |
| --- | --- | --- |
| Velocidad de la carrera (`actor->speed`) | `0x400` (NTSC, el puerto va a 60 Hz) o `0x4CC` (PAL, 50 Hz) | `src/field/field_mode/actor.c:148-156`; `pc/shim/gfx_engine.c:1498` |
| Paso por cuadro en plano | este/oeste 4.0 px (PAL 4.8); sur/norte 2.0 px (PAL 2.4); diagonal (2.83, 1.41) px | `FIELDSTG_dirVectors[0]` (`data/fieldstg.c:3601`) x velocidad / 4096 / 256 |
| Caminar (no correr) | `speed >> 2`: 1 px por cuadro, **sin** sondas | `actor_control.c:1455-1459` |
| Choque al correr | 5 sondas delante del jugador a +-6..8 px del centro; cada una, si cae en 0, devuelve el paso (2 px en x, 1 px en y) | `actor_control.c:88-114`, `1464-1474`; tablas `data/fieldstg.c:2028-2075` |
| Una celda es cerrada solo si vale 0; todo lo demás se camina | | `actor_control.c:14-40` |

**Regla 0.1.** Un muro de cerrado que el jugador no deba atravesar mide al menos 5 px en x y 3 px en y (un paso de carrera
de PAL, 4.8 x 2.4 px, más un píxel); un muro más delgado que el paso se salta. Los originales nunca se acercan a eso (ver 6).

## 1. Pendientes (valores 2-7 y 18-22)

Valores que aparecen (píxeles en las 143 capas): 2: 10 560, 3: 47 128, 4: 59 296, 5: 157 516, **6: 470 662**, 7: 7 620;
espejadas 18: 12 799, 19: 40 056, 20: 4 749, 21: 85 661, **22: 352 168**. No aparece 23. Componentes de al menos 40 px: 270.

El valor n (fila n-1 de `FIELDSTG_dirVectors`) cambia el paso de todas las direcciones salvo NO y SE, que quedan planas
(`map.c:149-160`). Con la forma sin espejar se sube yendo al norte, noreste y este, y se baja al sur, suroeste y oeste; el
bit 0x10 invierte el eje x (se sube al norte, noroeste y oeste). Paso por cuadro a velocidad NTSC:

| Valor | Este (dx, dy) | Subida por px hacia el este | Noreste (dx, dy) | Ángulo del paso NE |
| --- | --- | --- | --- | --- |
| 2 | (3.41, -1.33) | 0.390 | (2.00, -3.29) | 58.7 |
| 3 | (3.85, -0.80) | 0.208 | (2.61, -2.54) | 44.2 |
| 4 | (3.93, -0.56) | 0.142 | (2.73, -2.20) | 38.9 |
| 5 | (3.73, -1.01) | 0.271 | (2.45, -2.84) | 49.2 |
| 6 | (3.66, -1.11) | 0.302 | (2.35, -2.98) | 51.7 |
| 7 | (3.99, -0.22) | 0.055 | (2.81, -1.72) | 31.5 |

(el plano NE es (2.83, -1.41), 26.6 grados).

Forma de las bandas, 270 componentes:

| Medida | Resultado | Evidencia |
| --- | --- | --- |
| Valores más usados | 6/22 (171 componentes, 43+ escenarios), 5/21 (60), 4/18 (18), 3/19 (13), 2/20 (7), 7 (1) | `comps` de las 143 capas |
| Eje largo | sigue el paso de la pendiente: 45-52 grados para 5 y 6 (125 de 140 bandas de 6/22 a 48 px), más suave (5-20 grados) para 3, 4, 7 | ángulos de covarianza; p. ej. s330 (1312..1487, 232..383) valor 3, -43 grados |
| Largo x ancho | 6/22: 103 x 50 px (caja 109 x 102); 5/21: 75 x 36 px (caja 81 x 73); escaleras de s375: 169-181 x 36 | mediana de las 270; ancho = área / largo |
| Ancho | cuantiles 10/25/50/75/90 %: 30, 35, 36, 42, 53 px (p. ej. 50 en el puente de s330, 36 en la escalera de s375) | idem |
| Extremos | **los dos extremos cortos tocan plano (1) en todo el ancho**; los dos lados largos tocan cerrado (0) | vecinos: 71 076 px de cerrado, 35 136 de plano, 1 404 de otra pendiente (1 %) en 270 bandas; fracción de plano por banda: mediana 0.33 |
| Lado largo | cerrado sin "bordillo": el muro que sigue mide, medido en unidades (2,1), mediana 52, p10 16, mínimo 4 (239 bandas) | medición propia; p. ej. s330: la banda queda en un mar de cerrado |
| Cambio de valor dentro de una rampa | raro: 25 de 270 bandas tocan otra pendiente (s825, s835, s840, s845: 5 + 6 y espejos) | idem |

**Regla 1.1.** El eje largo de una banda va a lo largo del paso de su valor (arriba: 50 grados para 5-6, 44 para 3, 39 para 4), o
este-oeste si es suave; así quien sube por NE/SO (o E/O) no choca con el lado.
**Regla 1.2.** Ambos extremos cortos de la banda tocan flat (1), nada más; el resto del contorno es 0.
**Regla 1.3.** No hay bordillo de ancho fijo dentro de la banda: toda la banda lleva el valor. El cerrado de los lados es el
terreno (muro, agua), de al menos unas decenas de píxeles.

### Altura de una rampa

Se simuló un recorrido completo (de un extremo plano al otro, mismas cuentas enteras que el juego, restando a cada paso el
desplazamiento que habría en plano a la misma x) para las 255 bandas (de 270) donde la simulación llega al otro extremo. Las alturas caen en
**múltiplos de 16 px**:

| Altura (px, medida) | Bandas | Valor típico | Largo x ancho típico |
| --- | --- | --- | --- |
| 16 (13-16) | 19 | 5, 6, 4, 3 (tramos cortos) | 45-65 x 13-38 |
| 32 (31-32) | 37 | 5/21 (30 de 37) | 75 x 36 |
| 48 (49-50) | 142 | **6/22** | 103 x 50, 27 pasos de carrera |
| 64 (63-65) | 14 | 3, 5, 6 | 133-183 x 50 |
| 96-97 | 6 | 6/22 | 204 x 52 |
| 128 | 1 | 5 | 294 x 53 |

**Regla 1.4.** Altura de la banda = 16 x k, con k en 1, 2, 3, 4, 6 u 8; la banda mide 2.1 a 2.9 veces la altura de largo (3 mas
suave llega a 2.9, 6 es 2.15) y 36-53 px de ancho.
**Regla 1.5.** Una subida de 48 px (la más común en los originales) usa el valor 6 o 22 en una banda de unos 103 x 50 px a unos 50 grados.

## 2. Escaleras y rampas

No hay otra clase: **una escalera es una banda de pendiente** (mismos valores 5-6) cuyo arte dibuja los escalones.
Ejemplos: s375 floor.png, banda valor 6 en (736..880, 348..503), 181 x 36 px; floor1.png (822..959, 248..396), 169 x 36 y
(960..1055, 152..247), 103 x 36 (una escalera larga partida en tramos con un descanso plano entre ellos). Las barandas
no son un valor de piso: son el cerrado que rodea la banda. No hay escalones planos con un valor distinto.

**Regla 2.1.** Rampa y escalera son lo mismo; el arte dibuja la banda tal cual (ver 7). Una escalera larga se parte en tramos
de pendiente con un descanso plano (1) entre ellos.

## 3. Desniveles sin pendiente: acantilados, ladrillos, escalas

Dos clases de ranura, las dos con tiras en `triggers.png`:

| Ranura | Qué hace | Evidencia |
| --- | --- | --- |
| `climb-up` / `climb-down` (arg) | el jugador sube o baja un muro de `(arg - 1) x 16` px al pulsar cruz | `trigger.c:192-199` |
| `drop` (arg) | el jugador salta hacia abajo `arg x 16` px, sin retorno | `trigger.c:200-202` |

Medidas (137 pares subir/bajar y 52 `drop`):

| Medida | Resultado |
| --- | --- |
| Pares | siempre en pareja (137 `climb-up` y 137 `climb-down`, mismo arg) |
| Arg | 3: 11, 4: 35, 5: 21, 6: 29, 7: 8, 8: 12, 9: 11, 10: 2, 12: 5, 14, 15, 18: 1 cada uno (alturas 32 a 272 px) |
| Direcciones | `climb-down` mira 1 o 7 (abajo); `climb-up` mira 5 o 3 (arriba). Nunca 0, 2, 4, 6. `drop` mira 1 (36) o 7 (16) |
| Tira de disparo | 24-40 px de ancho (mediana 36) x 13-21 de alto (mediana 18), **sobre piso 1**, pegada al muro: la fila de abajo de la tira de `climb-down` es la primera del muro (desfase 0 en 71 de 129); la primera fila de la tira de `climb-up` es la última del muro (desfase 1 en 71 de 137) |
| Posición de la ranura | `x, y` de la ranura = centro de la tira (mediana dx 0, dy +1; máx 9 y 8) |
| Muro cerrado (medido en la vertical por el centro de la tira) | `climb`: arg 3 -> 44, 4 -> 58, 5 -> 73, 6 -> 88, 7 -> 104, 8 -> 122, 9 -> 136, 10 -> 153, 12 -> 190, 14 -> 223, 15 -> 237, 18 -> 281 px (mediana). Es decir **altura + 8 a 12 px**, o `16 x arg - 7` (+-4) |
| Muro del `drop` | arg 5 -> 62-74, 6 -> 78-91, 7 -> 94-98, 8 -> 111, 9 -> 121-127, 10 -> 142, 11 -> 159, 13 -> 191, 16 -> 239, 22 -> 334. Es `16 x arg - 17` |
| Tira del `drop` | 32-104 x 16-57 (mediana 50 x 25), pisa 2-4 px dentro del borde del muro |

Ejemplos: s330 `climb` arg 3: tira bajar (720..751, 232..248), subir (696..731, 283..301); muro vertical en x=735 de y=250 a y=295
(45 px = 32 + 13). arg 5: bajar (800..839, 272..292), subir (784..821, 359..378), muro 75 px (= 64 + 11). El muro cubre la cara
completa del bloque del arte (techo -> pie), y la tira va sobre la azotea y al pie.

**Regla 3.1.** Un desnivel con escala: muro cerrado de `16 x arg - 7` px de alto (vertical) entre dos pisos planos; `climb-down`
sobre el piso de arriba y `climb-up` en el de abajo, dos tiras de unos 36 x 18 px pegadas al muro, cada una con el centro en la
ranura (x, y) y la dirección que mira al muro (1 o 7 abajo; 5 o 3 arriba).
**Regla 3.2.** Un salto (`drop`): muro de `16 x arg - 17` px, una sola tira (mediana 50 x 25) en el borde de arriba, dirección 1 o 7.

## 4. Agua

| Medida | Resultado | Evidencia |
| --- | --- | --- |
| El agua | cerrado (0), sin valor especial; el cerrado sigue el borde del arte (agua + el barro/orilla), contorno orgánico de píxel, no en bloques | s330 (760..1100, 400..640): el lago y su orilla; s401 (0..1792, 0..1536) |
| Pesca | ranuras `gauge` (arg y x son un `Vec2` de s16 que se pasa a `playGauge`, `trigger.c:203-208`; en s330 van de -80 a 96; **su sentido no se midió**) | `trigger.c:203-208` |
| Tira del `gauge` | 282 tiras: mínimo 327 px (mediana 881, p. ej. 52 x 17); grosor de 16 a 28 px, largo de 24 a 172 | medición propia |
| Distancia al agua | desde la tira, andando en la dirección que mira, el primer cerrado queda a mediana 5 unidades, p10 14 (4-5 unidades ~ 8-10 px en x) | idem |
| Direcciones | las 8 (1: 72, 7: 49, 3: 44, 5: 29, 4: 28, 2: 27, 0: 26, 6: 7) | idem |
| Cuántas ranuras | s330: 10; s401: 7; s716: 3 | `stage.json` |
| Pisos bajo la tira | siempre 1 | idem |

**Regla 4.1.** Agua = región cerrada con el borde del arte; una tira `gauge` de 16-28 px de grosor y >= 330 px de área sobre
piso plano, a 4-5 unidades (8-10 px) de la orilla, con la dirección que mira al agua.
**Regla 4.1b (generosidad, 2026-11-28).** Los originales son el mínimo, no la meta: un jugador tiene un radio de colisión de unos 11 px, así que de una tira de grosor T (px en la retícula) solo se puede pisar T - 11 y una tira de 16 se queda en 5. En un mod conviene T = 24-32, largo de toda la orilla útil, y el lanzamiento (`arg`, `x` del slot, se suma a la posición del jugador sin mirar `dir`; el signo sigue la dirección de las celdas en los 10 slots `gauge` de s330) a medio camino del agua para cualquier punto de la tira. Las cuatro direcciones isométricas (1, 3, 5, 7) lanzan a lo largo de su eje 2:1: (-k, +k/2), (-k, -k/2), (+k, -k/2), (+k, +k/2). El slot solo se dispara si el jugador mira a lo sumo 45 grados de `dir` (`FIELDSTG_nearDirs`); los saltos de 56 px, las escalas de 48 px y las salidas de 80 x 40 o más cumplen lo mismo. `make_stages.py` del mod `training-field` lo comprueba.
**Regla 4.2.** Muelles: no se midió ninguno aparte; el puente de s330 es la referencia (5).

## 5. Puentes y dos pisos

### Puente
s330, banda valor 3 en (1312..1487, 232..383), 181 x 51 px, 9 296 px; y (1184..1295, 392..479), 92 x 50 px. El puente es una banda
de pendiente (el tramo inclinado del tablero) con tramos planos a cada lado (valor 1) y agua cerrada en los dos lados. El
tablero mide 73 px de ancho horizontal (fila y=300: x 1371..1443; y=350: x 1321..1393; y=420: x 1219..1291) = unos 51 px
perpendiculares.

### Dos pisos
Los escenarios con `floor1.png` (s540, s949, s376, s375, s934, s481, s480, s261, s260: 9 capas distintas) usan las ranuras `map` (arg
0 o 1, elige la capa; `trigger.c:83-85`) y `depth` (arg = profundidad del jugador, `trigger.c:79-82`), que se disparan
solas al pisarlas, sin pulsar nada.

| Medida | Resultado |
| --- | --- |
| Solape de las dos capas | muy poco: s375 6 815 px transitables en ambas, 263 800 solo en la 0, 15 982 solo en la 1; s540 21 102 en ambas, 390 144 y 337 784; s481 12 406, 395 185, 157 412 |
| Tiras `map` | siempre **dentro del solape** (todos los píxeles de la tira son transitables en las dos capas): s375 `map 1` (836..880, 348..378) 709 px sobre valor 6 en ambas; `map 0` (822..1047, 365..424), 1 254 px; s540 `map 0` (272..551, 416..535) 5 899 px y `map 1` (520..1807, 186..959) 6 849 px; s481 `map 0` (523..575, 1000..1026), `map 1` (496..1373, 1013..1147); s934 `map 1` (128..183, 312..344) |
| Tiras `depth` | en piso 1, sobre un tramo de una sola capa o de las dos: s375 `depth 8` (800..823, 252..295), `depth 4` (657..711, 260..287) |
| Pendiente en el solape | la escalera de s375 existe en las dos capas (banda 6 en la capa 0 y tramos 6 en la capa 1), y el cambio de capa ocurre sobre ella |

**Regla 5.1.** Dos capas solo se pisan en las zonas de cambio; en cada una hay una tira `map` de la capa a la que se entra,
totalmente sobre transitable de las dos capas (en s375, sobre la banda de la escalera).
**Regla 5.2.** `depth` solo ordena dibujo (jugador delante o detrás de la estructura); no cambia dónde se puede caminar.

## 6. Grosor de los muros

Muros rectos de más de 8 px de largo entre dos zonas transitables (cada capa distinta, `floor.png` y `floor1.png`):

| Medida | Resultado |
| --- | --- |
| Muro vertical (grosor en x) | mínimo **17 px**, luego 19, 21, 25, 32, 39, 42, 44, 47-48 (muy frecuente), 51-66... |
| Muro horizontal (grosor en y) | mínimo **9 px** (1 muro), 11, 16, 17 (4), 26, 29-34, 47-48... Picos a 16-17, 31-32 y 47-48 |
| Más delgados | solo en puntas de cuñas y diagonales (corridas de 1-4 px que aparecen donde un borde diagonal de 2:1 corta una fila); no hay un muro recto fino |
| Cerrado al lado de una banda | mediana 52 unidades (2,1), p10 16, mínimo 4 (ver 1) |
| Comparación con el paso | el paso máximo de carrera es 4 px (PAL 4.8) en x y 2 (2.4) en y: el muro más delgado entre dos zonas (9 px en y, 17 en x) es 3.5 veces el paso |

**Regla 6.1.** Un muro recto de cerrado entre dos zonas transitables mide al menos 9 px en y y 17 px en x (los originales nunca
bajan de eso); un diagonal 2:1 de un ancho similar se mide con la misma regla sobre sus ejes.
**Regla 6.2.** Con un bordillo dentro de una banda (que los originales no usan) el mínimo seguro en y son 5 px.

## 7. El fondo coincide con el piso

Comprobado a ojo con el piso y las ranuras superpuestos sobre `background.png`:

- s330 puente (1200..1560, 200..520): la banda 3 queda exactamente sobre el tramo inclinado del tablero empedrado, con los
  cortes de la banda en el borde de las piezas del arte; tramos planos a los lados; agua y parapetos son cerrado.
- s375 escalera (760..1120, 230..470): la banda 6 queda sobre los escalones dibujados, 36 px de ancho; la baranda y el muro
  de atrás son cerrado; la capa 1 dibuja el resto de la escalera.
- s330 lago (740..1100, 400..640): el cerrado sigue el borde del agua y su barro (contorno orgánico, sin cuadrícula).
- s330 azotea con escalas (660..900, 200..400): el muro cerrado cubre toda la cara del bloque (del borde del techo al pie); las
  tiras de la escala van en el borde de la azotea y en el pie, pegadas a la cara.
- s401 (bosque): los árboles y los acantilados son cerrado; los caminos entre ellos, plano.

**Regla 7.1.** Lo que se ve como piso transitable, plano; lo que se ve como obstáculo o pared, cerrado; la banda de una pendiente
se dibuja con el arte de la pendiente (escalones, empedrado) y el borde de la banda es el borde del arte.

## Diferencias con training-field hoy

Se compara `pc/examples/mods/training-field/tools/make_stages.py` con lo anterior.

| Tema | training-field hoy | Original |
| --- | --- | --- |
| Valor de la rampa | solo 3 (y 19 espejada): 0.208 px por px hacia el este | 6/22 (altura 48) y 5/21 (altura 32) son el 85 % de los casos; 3 es raro (13 de 270) |
| Eje de la rampa | horizontal (este-oeste), recta | diagonal a 45-52 grados, siguiendo el paso NE/SO de su valor |
| Tamaño de la rampa | 154 px de largo por 32 de subida (banda de 48 px de alto, 32 caminables) | 103 x 50 px para 48 de subida con el 6; 75 x 36 para 32 con el 5 |
| Bordes de la banda | dos bordillos de 8 px **dentro** de la banda (valor 0 en las filas k < 8 y k >= 40) | sin bordillo: toda la banda lleva el valor; el cerrado de los lados es el terreno, de decenas de px |
| Altura | un solo plateau de 32 px, acceso solo por rampa | alturas 16 x k; muros de escala de `16 x arg - 7` px y de salto `16 x arg - 17` px |
| Pared del plateau | cara cerrada de 32 px (= la altura) bajo el borde | para escalas 8 a 12 px más que la altura (altura + 9 de media); para saltos, 17 menos |
| Escalas y saltos | ninguna ranura `climb-up`/`climb-down`/`drop`; `stairs()` es una salida al mapa de arriba, no un desnivel | las escalas aparecen en 137 pares; los saltos, 52 |
| Dos pisos | no hay `floor1` ni `map`/`depth` | s375, s540... usan dos capas con tiras `map` sobre el solape |
| Lago | elipse cerrada con 2 px de orilla transitable; muelle plano de 32 px de ancho sobre el agua; tiras de pesca como áreas rectangulares | contorno orgánico, orilla incluida en el cerrado; el puente mide 51 px de ancho perpendicular, 73 horizontal; tira de pesca de 16-28 px de grosor y >= 330 px de área, a 4-5 unidades de la orilla |
| Grosor de los muros | rim del plateau 8 px, bordillo de rampa 8 px, valla 8 px | los originales nunca bajan de 9 px en y ni de 17 px en x en muros rectos; el bordillo de 8 px en y queda 1 px por debajo del mínimo medido |
| Comprobaciones | `check_ramps` verifica que la rampa solo toque plano en sus dos extremos; todo alcanzable a pie (relleno 16 px) | equivalente a las reglas 1.2 y 6; falta chequear que las ranuras `climb` queden pegadas al muro y que `drop` y `climb` midan lo de 3 |
| Altura del plateau | 32 px, subida 32 / 0.2079 = 154 | las alturas observadas son 16, 32, 48, 64, 96, 128; 48 es la más usada |

Qué cambiaría para "parecer un escenario normal": rampas diagonales con 5/6 (o escaleras con el 6 con peldaños dibujados),
bandas de 36-50 px sin bordillo y con terreno cerrado a los lados, alturas 16 x k, desniveles con ranuras `climb` o `drop` con
sus tiras de 36 x 18 pegadas al muro (`16 x arg - 7`), lagos orgánicos con una tira de pesca de 16-28 px, y muros rectos de
9 px o más en y.

## Piezas de la biblioteca del Studio

Desde W10a el Studio (herramienta Piezas, `docs/stages.md` sección 13) **copia** el piso de una pieza cuyo arte sale de un escenario original: al ponerla escribe en el mod las celdas exactas de `floor.png` y `floor1.png` que el original tiene bajo esa zona, leídas de la exportación del propio jugador (ADR-021 enmienda 1). Estas reglas siguen siendo la referencia para piezas **sin** zona de un original (y para revisar lo copiado): caída = muro de `16 x arg - 17` px con la franja de `drop` (48 x 24 en el original de arg 22; la mediana es 50 x 25) en el borde, 3 px dentro del muro (regla 3.2); par de escala = muro de `16 x arg - 7` px entre la franja de `climb-down` (arriba) y la de `climb-up` (abajo), la de abajo solapada con el final del muro (regla 3.1); escaleras = banda de valor 6 de 45 px de ancho a unos 50 grados, cerrada alrededor y plana en los dos extremos, con el labio superior que sigue en `floor1.png` (reglas 1.1 a 1.5, sección 2); puente = banda de valor 3 de 73 px de ancho horizontal con agua cerrada y extremos planos (sección 5); edificio = planta cerrada con la puerta como franja de salida sobre una base plana (regla 7.1). Las piezas inventadas se equivocaban frente al original (el edificio cerraba 12505 px abiertos, el puente cerraba 9480 y dejaba sin cerrar unos 4700 de pendiente): por eso se copia en vez de generar. Los números de las piezas de fábrica están en `pc/studio/pieces_builtin.inc`.

### Objetos de todos los originales (W10b)

El dock Assets > Elementos también explora los cuadros de objeto de **todos** los escenarios exportados (agrupados por lugar, con búsqueda). Al poner uno en un escenario de un mod (un parche solo toma la hoja de su propio escenario, W20) el Studio escribe el objeto con su hoja (`"sheet"`), su línea de orden (`sortY` = `y` + el desplazamiento del original) y, en la misma edición deshacible, la **huella**: un registro tipo pieza (`"piece": "object-s<escenario>-f<cuadro>"`) que estampa celdas cerradas (0) en `floor.png` y que Quitar devuelve celda por celda. Las celdas nunca se guardan en el repositorio: se miden de la exportación del jugador al usarlas.

Heurística de la huella (límites):

- Celdas de `floor.png` del escenario de origen con valor 0 que están bajo un píxel que el cuadro dibuja, en la franja de la base: de 40 px sobre a 8 px bajo la línea de orden (`sortY`) si el juego ordena el objeto, o su punto si no. El objeto "tipo" es el ejemplar con la mediana de celdas cerradas entre los usos del escenario.
- Profundidad 2 o menos (fondos, calcomanías): sin colisión, como la regla de las piezas de fábrica.
- Un objeto pegado a un muro o acantilado arrastra las celdas cerradas del muro que caen bajo su silueta; un objeto muy alto cuya base supera 48 px queda cortado; `floor1.png` no se copia.
- Medido en los 3 751 cuadros de los 281 escenarios con datos: 2 533 con huella, 1 216 sin ella (profundidad 2 o suelo abierto), 2 no medibles (sin huella: se pone solo el objeto). Ejemplo: la torre de s330 (cuadro 0, línea de orden +93) deja 796 celdas.

### Piezas encontradas en el juego (W10b)

La categoría Piezas > "Encontradas en el juego" lista candidatos que el Studio reconoce al abrirla (un escaneo por ejecución que lee solo `stage.json`, `triggers.png` y `floor.png` de la exportación del jugador; no se guarda nada). Cada candidato es una zona del fondo de un escenario original con `floorFromArt`: al ponerlo se copia el piso exacto y vienen sus ranuras.

- Escala: una ranura `climb-down` emparejada con la `climb-up` más cercana del mismo `arg` por debajo (el emparejamiento de "Guardar como pieza"). Caída: una ranura `drop` con franja de disparo.
- Zona: la franja (o las dos) con 16 px de margen; crece de 8 en 8 px mientras haya celdas de pendiente (valores 2-7 y 18-22) tocando su borde, sin pasar de 256 px por lado (las franjas nunca se cortan) y dentro del mapa. Solo se descartan los duplicados exactos (mismo escenario y misma zona). Medido: 214 escalas y 68 caídas, todas con sus ranuras.
- Límites: una zona puede incluir otras ranuras de escala o caída cercanas; las puertas (`exit`) no se incluyen; `floor1.png` se copia como en cualquier pieza con `floorFromArt`.
- Rampas, repisas, puentes y orilla **no** se detectan todavía: quedan aplazados hasta tener una detección probada.

