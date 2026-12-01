betamon-pack
============

Qué cambia
  Agrega un compañero nuevo, Betamon, que digivoluciona a Seadramon y a MegaSeadramon, y un cuarto equipo inicial en la
  pantalla de equipos («Paquete Río»: Veemon, Betamon y Kumamon). Quien eligió otro equipo puede conseguir a Betamon con una
  misión de DDNA hecha como las del juego (Parque Central).

Dónde verlo
  Partida nueva: la pantalla de equipos muestra el Paquete Río (D) con el retrato propio de Betamon. Parque Central (escenario 330),
  abajo donde llegas, con la historia en el progreso 14-38 y los niveles del grupo sumando 45-74: habla dos veces con el pescador
  (pide el DDNA de Betamon; el parque se rehace y aparece una serpiente de río en la orilla), habla con la serpiente (batalla de
  evento contra MegaSeadramon), habla otra vez al ganar (recibes «Betamon DDNA» y parpadea el icono de objeto recibido) y muéstrale
  el DDNA al pescador (desbloquea a Betamon; el DDNA queda en la bolsa). Betamon pelea con el modelo de batalla del enemigo Betamon
  del disco.

Línea evolutiva (como las del juego)
  El compañero del juego llega a su propia línea por el nivel del Digimon base (stat «level» de la tabla de evolución, «Lv.» en la guía de
  la comunidad): Agumon Lv. 5 -> Greymon, Lv. 20 -> MetalGreymon, Lv. 40 -> WarGreymon; Guilmon 5 -> Growlmon, 20 -> WarGrowlmon,
  40 -> Gallantmon (data/tables/evolutions.json: cada compañero tiene una fila con stat 7 y valor 5, otra con 20 y otra con 40).
  El resto de formas usan el nivel de DV de una forma de origen («needs» / need1Level: p. ej. Kabuterimon pide Stingmon DV 50).
  Betamon sigue eso. Su lista (partners/betamon/partner.json) tiene 46 entradas: la línea propia (Seadramon, un campeón, con Betamon Lv. 5 y
  MegaSeadramon, un definitivo, con Lv. 20, sin más requisitos) y las 44 formas originales, con la misma forma que las listas de los compañeros
  originales (medida en data/tables/evolutions.json): tres puntos de partida sin forma de origen (Seadramon Lv. 5, MegaSeadramon Lv. 20 e
  Imperialdramon Lv. 40, el mega de la línea de dragones, en el lugar del Lv. 40 propio de los originales), 6 formas que piden dos formas de origen
  (Paildramon, GranKuwagamon, Omnimon, Imperialdramon-P, Beelzemon, Diaboromon, como en los originales), 37 formas con una forma de origen (4 de ellas piden además un
  atributo, 7 una resistencia y MetalGreymon un Lv. 15). Los campeones tienen líneas alternas, tomadas de varios compañeros: ExVeemon sale de
  Seadramon DV 10, Digitamamon de Seadramon DV 30 + Sabiduría, Greymon de MegaSeadramon DV 30 + resistencia, Kyubimon de MegaSeadramon DV 20 + Espíritu,
  MetalMamemon de MegaSeadramon DV 20 + resistencia; de ahí cuelgan las demás (ExVeemon -> Paildramon con Stingmon, Stingmon -> Growlmon y Kabuterimon,
  Greymon -> MetalGreymon -> Dinohumon -> Hookmon...). Todas las formas se alcanzan desde esos tres puntos (profundidad máxima 9, como los originales).
  Etapas (campeón / definitivo / mega): el juego no las guarda en un campo; salen del orden de DIGIMON_DATA (filas 9-18 campeones, 19-30
  definitivos, 33-52 megas) y, para una forma de un mod, del Lv. 5 / 20 / 40 de su entrada propia en partner.json.

ADN (la técnica de pareja)
  content/dna.json da dos parejas a cada forma. Un registro es una pareja ORIGINAL del juego con UNA forma cambiada por otra de la MISMA
  etapa (dos campeones hacen un definitivo o un híbrido, dos definitivos un mega, dos megas un mega más fuerte): la animación, la cámara,
  el otro modelo y el Digimon que sale son los del juego, sin tocar; solo la forma nueva ocupa el lugar de la que reemplaza (conserva su tamaño;
  se coloca para que su cabeza quede donde quedaba la del reemplazado, y cada registro trae un ajuste «framing» hecho mirando la entrada).
  Seadramon (campeón) reemplaza a un campeón y MegaSeadramon (definitivo) a un definitivo; el compañero de la pareja es una forma original
  que Veemon o Kumamon (los otros del equipo Río) aprenden en su lista de 44 formas. Todas funcionan con cualquiera de las dos formas activa.
    Seadramon     + ExVeemon      -> Paildramon      «Dragón de Torrente»   (PM 100, poder 500), Seadramon ocupa el lugar de Stingmon
    Seadramon     + Grizzmon      -> BladeGarurumon  «Aullido de Ola»       (PM 80, poder 160), Seadramon ocupa el lugar de Growlmon
    MegaSeadramon + Digitamamon   -> MegaGargomon    «Cañón de Marea»       (PM 160, poder 360), MegaSeadramon ocupa el lugar de WarGrowlmon
    MegaSeadramon + WarGrowlmon   -> MegaGargomon    «Serpiente de Tormenta» (PM 150, poder 340), MegaSeadramon ocupa el lugar de Digitamamon
  Las técnicas no superan a la pareja original en que se basan (374, 433, 376). Las otras parejas definitivas del juego (Taomon + MagnaAngemon:
  Phoenixmon) tienen una técnica de poder 0 (no daña), por eso no se usó.
  Formas de ver una:
    - Estudio: abre el compañero Betamon > «Pareja / ADN» > «Probar este ADN»: la prueba de batalla del juego reproduce la animación
      (entran las dos formas y sale el resultado).
    - En el juego: empieza con el Paquete Río, sube a Betamon a Lv. 5 (Seadramon) y a Veemon a ExVeemon, ponlos en el grupo y en batalla
      elige Cambiar: la ficha ofrece «DV ADN» para la pareja.
    - Sin ventana: partner:0,<id de la forma Seadramon>,10,battle (pc/shim/host_pad.c) pone a Seadramon en el grupo.

Cómo está hecho
  Mod de contenido (guía 6.9b, «Hacer un paquete de compañero»):
    partners/betamon/partner.json     el compañero: base, primera forma, textos (eng, es-419), lista de evolución (Lv. 5 y 20)
    partners/betamon/                 portrait.png, icon.png, field/ y training/ (arte hecho con modelos de SpriteKiln, ver tools/)
    digimon/<forma>/lab.png           la imagen de la forma en el Laboratorio Digimon (32x32, 16 colores; tools/make_lab_art.py, con el arte propio del paquete)
    digimon/<forma>/digimon.json      Betamon, Seadramon, MegaSeadramon: plantilla de compañero, modelo, animaciones y efectos del enemigo
                                      del disco por referencia («dw3:digimon/4», «10», «61»), stats y crecimiento
    content/teams.json                el cuarto equipo inicial
    content/dna.json                  las cuatro parejas de ADN (qué forma del juego se queda, qué técnica y el ajuste «framing»)
    content/techs.json                las técnicas de pareja (torrent-dragon, wave-howl, storm-serpent, tidal-cannon)
    tables/special_conditions.json    las filas de la misión: desbloqueo, aún bloqueado, ventana de historia, suma de niveles 45 y 75
    tables/field_encounters.json      la batalla de evento de MegaSeadramon
    content/items.json                el objeto Betamon DDNA
    stages/s330/stage.json            el pescador y la serpiente de río (sprites/river-digimon, tools/make_art.py);
                                      text/<idioma>/stages.json tiene las líneas
  El balance se revisó con tools/balance_compare.py (nivel 30): cada stat de cada forma queda dentro del rango de los ocho compañeros originales.

Art
  The art (partners/betamon/ and sprites/river-digimon/) is rendered by tools/make_art.py from the SpriteKiln models in
  tools/specs/ (Betamon and MegaSeadramon), which were written for this project. Credit: DW3 port (as in mod.json). SpriteKiln
  (MIT, https://github.com/LucasJRamos/spritekiln) is an optional art tool: the port only reads the PNG and JSON files, so
  hand-drawn art works the same (overwrite the PNGs, same names and sizes). To regenerate: install SpriteKiln 0.3.0 in a venv
  (see the header of tools/make_art.py and docs/modding/README.md, "2D art with SpriteKiln") and run
  ~/.cache/spritekiln-venv/bin/python tools/make_art.py. tools/test_make_art.py checks that two runs give the same bytes.
