#include "actor_kinds.h"

#include "i18n.h"

// Evidence (src/, include/), the only entries that are listed:
//
// Effect: 287 (0x11F, folder p174piyo).
//   - src/field/stages/west_sector/wstag615.c script531 and src/field/stages/byakko_city/wstag685.c script413: SCRIPT_PLACE(0x11F, ...) puts it one
//     pixel (west_sector) or a few pixels (byakko_city) from another actor, the script calls FIELD_COMMAND_PLAY_PIYOPIYO (SOUND_PIYOPIYO,
//     src/field/field_mode/commands.c) and then parks it at (0, 0) again (byakko_city: SCRIPT_PLACE(0x11F, 0, 0)).
//   - its only FieldActorEntry (actor11 in wstag615.c, actor21 in wstag685.c) has talks == NULL and the position (0, 0): nobody talks to it.
//   - src/field/field_mode/actor.c FIELDSTG_createActor: key1 0x11F is one of the characters that get hasShadow = 0 (it does not stand on the ground).
//   - its sprite (the export's sprites/p174piyo, FIELD/SPRT/P174PIYO.BIN) composed and looked at: three 24x24 frames of yellow chicks circling, one looped animation
//     (STAND, 5 ticks a frame) drawn 33 pixels over the feet (animation steps y = -33): the look of a dizzy character, which is what the owner calls it.
//   Not proven by the code: the word "dizzy" itself (the code only plays the PIYOPIYO sound while it is on screen); the picture is.
//
// Prop, chests: 33 (0x21), 77-87 (0x4D-0x57), 340-344 (0x154-0x158) and 347 (0x15B), all folder p126itmb.
//   - src/field/field_mode/actor_control.c runTalk: exactly these keys set isTreasure, which keeps the actor from turning to the player
//     (actor->keepsDir stays unset only for the others) and runs the treasure talk; every FieldActorEntry of them has talks.
//
// Prop, objects the player works: 328 (0x148), 351 (0x15F), 352 (0x160), folder p188blok.
//   - src/field/field_mode/actor_control.c FIELDSTG_talkToActorAt: for these keys the player does ACTOR_USE and the object takes ACTOR_USED
//     instead of ACTOR_TALK; setUsedFlag sets the flags 8, 9 and 0xA once used. include/field/field_map.h ACTOR_USE: "works one of the objects
//     0x148, 0x15F and 0x160". None of their FieldActorEntry has talks (src/field/stages/underground).
//
// PlayerLook: 1, 0x6A (106), 0x146 (326) and 0x147 (327).
//   - src/field/field_mode/field.c, the loop that creates the NPCs (switch (npc->id) { case 1: case 0x6A: case 0x146: case 0x147: break; ...}) and
//     FIELDSTG_refreshActors (the same four ids `continue`): no actor task is made for such an entry, so nothing is drawn.
//   - field.c createParty: the first of these entries whose conditions hold makes the PLAYER (kind 0, no partners) with that character, which is why a
//     stage that lists one changes the player's own look. include/field/field_map.h: "A field can list one of the player's other characters, 1, 0x6A,
//     0x146 or 0x147, to lead instead, without partners".
//
// Companion: 3-10, the party's partners.
//   - include/field/field_map.h FIELD_CHARACTER_PARTNERS = 3 ("+ the partner"): FIELDSTG_updateField creates them for the party, and
//     src/field/field_mode/actor.c FIELDSTG_createActor gives every actor of kind & 0xE (the party's followers) FIELDSTG_followLeader and a Trail.
//
// Looked at and left as normal characters, because the decomp does not prove them (leads for later):
//   - 130, 131, 316, 319 (p127seid, p128tisd, p187stri, p175spmm): hasShadow = 0, scripted-only and parked at (0, 0) like the birds, but a script
//     also makes others talk "to" them or show the item icon right after (FIELD_COMMAND_ICON3); what they are is not shown by the C.
//   - 213, 214 (p016rdmd, p149sncm) of spy_satellite: float (213 has no shadow, 214 raises the talk box, speech.c), but they talk: characters.
//   - 384-386 (0x180-0x182, p197blxe): FIELDSTG_talkToActorAt never talks to them; nothing says what they are.
//   - 317 (p183bomb), 318 (p182bomp), p156boom (157-162, 174-177, 251, 281, 314): p156boom has talks in most stages, so it is not an effect.
//   - Emotes: the balloons over a head (FIELDSTG_drawBalloon, balloon.c) and the player's icon (FIELDSTG_updateActorIcon, actor_icon.c) are drawn
//     from the field sprite sheet FIELD_SPRITES_FILE, not from a character number: there is no character to list.
ActorKind actorKindOfCharacter(int id) {
    if (id == 287) return ActorKind::Effect;
    if (id == 33 || (id >= 77 && id <= 87) || (id >= 340 && id <= 344) || id == 347) return ActorKind::Prop;
    if (id == 328 || id == 351 || id == 352) return ActorKind::Prop;
    if (id >= 3 && id <= 10) return ActorKind::Companion;
    if (id == 1 || id == 0x6A || id == 0x146 || id == 0x147) return ActorKind::PlayerLook;
    return ActorKind::Character;
}

const char *playerLookName(int id) {
    switch (id) {
    case 1: return tr("The main character's look in the Real World and some scenes");
    case 2: return tr("The main character's usual look");
    case 0x6A: return tr("The main character's look in Asuka City (story step 13)");
    case 0x146: return tr("The main character in the Circuit Board tunnels");
    case 0x147: return tr("The main character in the Seabed tunnels (flies)");
    default: return nullptr;
    }
}

bool actorKindIsOther(ActorKind k) { return k != ActorKind::Character; }

const char *actorKindLine(ActorKind k) {
    switch (k) {
    case ActorKind::Effect: return tr("An effect: it shows for a moment next to a character");
    case ActorKind::Emote: return tr("An emote");
    case ActorKind::Companion: return tr("A partner that follows the player");
    case ActorKind::Prop: return tr("An object: a chest or something the player works");
    case ActorKind::PlayerLook: return tr("The player's own character: the game draws nothing for it here");
    case ActorKind::Character: break;
    }
    return "";
}

const char *actorKindExplain(ActorKind k) {
    switch (k) {
    case ActorKind::Effect: return tr("Yellow chicks circling over a head, the look of someone dizzy. The game only shows it from a script, for a moment, next to the player or another character. Nobody talks to it.");
    case ActorKind::Emote: return tr("A small picture over a character's head.");
    case ActorKind::Companion: return tr("In the game the party's partner walks behind the player. Place it to show a partner in a scene.");
    case ActorKind::Prop: return tr("The game treats it as an object: the player opens or works it instead of having a chat.");
    case ActorKind::PlayerLook: return tr("This is one of the looks of the player's own character. A stage that lists it as an actor gets no NPC: the game skips it, and if its conditions hold the player takes this look instead. Pick another character for an NPC.");
    case ActorKind::Character: break;
    }
    return "";
}

const char *actorKindNote(ActorKind k) {
    switch (k) {
    case ActorKind::Effect: return tr("This is an effect, not a character to talk to.");
    case ActorKind::Emote: return tr("This is an emote, not a character to talk to.");
    case ActorKind::Companion: return tr("This is a partner that follows the player, not a character to talk to.");
    case ActorKind::Prop: return tr("This is an object, not a character to talk to.");
    case ActorKind::PlayerLook: return tr("This is the player's own character: the game draws nothing for it as an actor here. Pick another one.");
    case ActorKind::Character: break;
    }
    return "";
}
