// What kind of thing a character number is in the game (T27, S20): most are standing characters, but a few are effects, props or the party's
// followers. Facts only: a number is listed when the decomp proves it (the evidence is next to the table in actor_kinds.cpp); every other number,
// and every mod sprite, stays a normal character.
#ifndef DW3_STUDIO_ACTOR_KINDS_H
#define DW3_STUDIO_ACTOR_KINDS_H

enum class ActorKind {
    Character, // a standing character (the default)
    Effect,    // a sprite a script shows for a moment (the birds), with no talk of its own
    Emote,     // reserved: none is proven (the game draws its balloons and the player's icon from the field sprite sheet, not from a character)
    Companion, // follows the player in the party
    Prop,      // a chest or an object the player works
    PlayerLook // the player's own characters (1, 0x6A, 0x146, 0x147): as an actor the game draws nothing for them
};

// The kind of the game's character `id`; Character when the decomp does not prove another.
ActorKind actorKindOfCharacter(int id);

// True for the kinds the picker shows in its "Effects and emotes" section (everything but Character).
bool actorKindIsOther(ActorKind k);
// The words for the player's own looks (characters 1, 2, 0x6A, 0x146 and 0x147): where the game shows each, never a bare number. nullptr for any other character.
const char *playerLookName(int id);

// What a card says in one line, and the plain explanation of the tooltip (translated). Empty for Character.
const char *actorKindLine(ActorKind k);
const char *actorKindExplain(ActorKind k);
// The Inspector's note under the actor's look: it is not a character to talk to. Empty for Character.
const char *actorKindNote(ActorKind k);

#endif
