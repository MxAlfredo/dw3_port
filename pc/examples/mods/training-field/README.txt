training-field
==============

A complete new-stage example built only with a mod: two isometric field floors (islands on the game's 2:1 lattice) with their own layout and collision and a picture made by reference from Central Park's own turf, sand, earth and water (read from your disc): terraces with a ramp, stairs, a ladder and drops, ponds, kick trees,
fishing, a duel with a rematch, a card Tamer with a rematch, a ranger quest, signs and an entry banner. Also a base for your own stage.

Requirements
  Port 1.1.0 or newer (mod.json: "port": ">=1.1.0"; an older port disables the mod and logs why), your own Digimon World 3 (EU) disc,
  and the Seiryu Badge (item 9) to be let in.

What it does
  A guide in Central Park (stage 330, beside Leomon's training spot) warps you to the lower floor (training-field:lower, 1024 x 640 px, grass, a pond, a terrace (+48: a ramp and two drops) with a higher one on it (+65: a ladder and a drop), tall grass, levels 8-11). A sand pad on the high terrace leads to the upper floor (training-field:upper, 768 x 512 px, a terrace with stairs and a drop, a training
  ring, a pond, levels 13-16). Kick trees (5 below / 4 above, one holds the prize), fishing (three spots at the pond, each a long strip of cells along the shore, 24-32 px thick, facing the water; needs the Fishing Pole, item 5; trees need item 4),
  the ring champion (three Digimon, no running; 500 BIT once; then asks if you want a rematch), a card player (opponent 0x13, asks for a rematch after a win),
  and the ranger's quest (read the three signs, beat the card player: 300 BIT and an HP Chip). Entering a floor shows its place name. It also carries one material and one emote of its own, drawn by the generator from its own numbers: materials/clay (a packed-clay plaza, an isometric diamond around the start point of the lower floor) and emotes/heart (a two-frame heart over the player when the ranger pays, run by the event "heart" from her reward talk).

How to play
  Install, enable in Options > Mods, restart. Central Park -> talk to the guide -> fight/fish/kick trees below -> ramp, ladder (drawn on the wall with Central Park's own ladder) and the sand causeway that leaves the map to the north-east up -> duel and cards -> back to the ranger.

How it is made (details and snippets in README.md, Spanish)
  mod.json                     manifest (mod-v1), with "port": ">=1.1.0"
  stages/s330/stage.json      stage-patch-v1: the guide (conditions, sound, warp action)
  stages/<floor>/             stage-v2: stage.json + background.png (a plain colour under the backgroundParts), m-*.png (masks), floor.png (0 closed, 1 flat, 2-7 slope, 19 = 16+3 mirrored), areas.png (battle zones), triggers.png (drop and climb strips)
  tables/field_encounters.json new rows "training-field:..." with their own enemies and rewards (hp 24 x level + 120, EXP 5 x level, BIT 10 x level)
  text/{eng,es-419,spa}/stages.json named texts (eng required); {speaker-of:TALK04:19} takes the game's own speaker header from the player's disc
  sprites/sign/               own sign sprite (sprite-v1, 32 x 40 px), used with "sprite": "sign"
  Features: hiddenSpots (trees + prize lists with weights), fishing (gauge slots, cells 1/2 lists), the "ask" action (Yes/No -> variable 1/2) for rematches,
  port variables dw3:battle-won/<key> and dw3:card-won/<opponent> set when a battle ends, banner {area, place}, mod-flag/mod-var/set-var saved with the game.
  tools/make_stages.py (Python standard library only) lays out the island, writes the PNGs and the stage.json files, encounters and texts from one layout; running it again gives
  the same files:  python3 pc/examples/mods/training-field/tools/make_stages.py

Check:  boot "<disc>.bin" --validate-mod training-field   (expect 0 errors)

Use it as a base: copy the folder, rename it and the "training-field:" prefix, change the layout in make_stages.py (or paint your own same-size PNG layers), move start/slots/battles,
drop the parts you do not want, write your texts, validate. See docs/modding/README.md section 6.11b and docs/stages.md sections 12-17.

Install: pc/examples/install_examples.sh --only training-field (switched off), enable in Options > Mods, restart. Remove it by deleting the folder:
a saved game inside a floor loads in Central Park. The layout, collision, battle zones and text are original; the picture is only numbers (windows of stage 330's background) that the game resolves from your own disc when it loads the stage.

The two floors join like the original stages: a sand causeway leaves each map edge (lower: north-east from the high terrace; upper: south-west) and you arrive inside the partner's exit zone at the matching edge, walking on the same way.
