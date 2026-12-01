#ifndef PC_DNA_EXT_H
#define PC_DNA_EXT_H

/*
 * DNA (the pair technique) from content mods (W33b, S23).
 *
 * In battle, the switch card offers "DV ADN" (DNA digivolve) when the incoming partner is the active one's pair: the two partner
 * forms combine, a third Digimon comes out and does its special technique. The original game keeps one pair per form (DigimonData.
 * pairPartner and pairTech) and bakes the Digimon that comes out into the effects script 12 of each form (model command 6 with the
 * fighter id inline: `2 6 2 <incoming form>` and `2 6 3 <third Digimon>`; battle_script.c). A mod cannot change those rows, so
 * a mod declares a pair in content/dna.json (format "dna-v1"). A record is an ORIGINAL pair of the game with ONE form swapped (W34e): the animation is the
 * original pair's own, every original model plays exactly as in the game, the Digimon that comes out is the pair's own and is never moved; only the new form's model is
 * placed, in the slot of the form it replaces:
 *
 *   { "format": "dna-v1",
 *     "pairs": { "river-dragon": { "a": "mymod:seadramon", "b": "dw3:digimon/259", "tech": "mymod:torrent",
 *                                  "framing": { "up": 0, "back": 0 } } } }
 *
 *   a, b     the two forms, in either order: one is a form of the game's own DNA pairs (the 22 forms of the 11 pairs; dnaExtScenes lists them), it stays and plays the slot
 *            and role it has in the game; the other (an original form that is in no pair, or a new one "<mod>:<key>") takes the place of that form's original partner: its slot in
 *            the animation, framed like the partner's model was. A record with two forms of the game's pairs (an original in a foreign slot), or with none, is refused.
 *   tech     the pair technique ("dw3:tech/<id>" or "<mod>:<key>"): its MP is what both partners pay. It must use script 12 (the pair animation).
 *   digimon  optional: the Digimon that comes out. Absent: the original pair's own (what its script 12 brings out). It is never moved or scaled. It plays its motions 12 and 56,
 *            so a record whose Digimon lacks one of them is refused.
 *   framing  optional {"up": n, "back": n}: the modder's tweak of the new model's place on top of the automatic one. up: -100..100, percent of the model's own height (raises it);
 *            back: -50..300, percent farther from the camera than the automatic place (its head stays where it is on the screen and gets smaller; negative: closer).
 *            Absent or 0: automatic. Only the new model moves.
 *
 * The scene played is the original pair's own script 12: that of the form that stays when it is the active one (the new form is the incoming one), that of the form the new one
 * replaces when the new one is active (it is the caster). The new model keeps its own size; it is moved (dna_ext.c pcDnaPlace) so the top of its box (the head) lands where the
 * replaced model's did (a taller model, farther along the line from the camera by the ratio of the heights, up to 2), and its motions 38 and 44 (the caster's) must exist.
 *
 * The pair is "<mod>:<key>". A record for a pair that already exists replaces it in both directions: an original pair of the game or
 * the record of an earlier mod (the later mod wins, and within a file the later key). The pairs the game or other
 * records give the two forms with other forms are not touched. A record the loader cannot take is refused with a line in words
 * ("[dna] <file> pair "<key>" rejected: ...") and nothing of it reaches the game.
 *
 * The game asks through the accessors of include/engine/digimon_access.h (pcDigimonPairTech, pcDnaBegin, pcDnaScriptFighter), defined
 * in dna_ext.c; nothing in the PS1 build changes.
 */

#include <stddef.h>

/* Reads the active content mods' content/dna.json. Call after digimonExtLoad and techExtLoad (names resolve). Returns the records kept. */
int dnaExtLoad(void);
/* Forgets every record and the battle state */
void dnaExtReset(void);

int dnaExtCount(void);

typedef struct DnaExtInfo {
    char name[96];   /* "<mod>:<key>" */
    int a, b;        /* DIGIMON_DATA row + 1 of the two forms */
    int tech;        /* the pair technique (1-based number, like DigimonData.pairTech) */
    int digimon;     /* fighter id of the Digimon that comes out */
    int replaces;    /* 1 when an original pair or an earlier record of the same pair is replaced */
    int mod, keep, taken; /* DIGIMON_DATA row + 1: the new form, the original pair form that stays, the original partner of `keep` whose place the new form takes */
    int up, back;    /* "framing": percent of the model's height, 0 automatic */
} DnaExtInfo;
int dnaExtAt(int i, DnaExtInfo *out); /* 1: filled, 0: no such record */

/* The pair `refA` + `refB` (DIGIMON_DATA row + 1, either order): 1 and the technique and the Digimon in *tech / *digimon (either may be
   NULL), or 0 when no record covers it. */
int dnaExtFind(int refA, int refB, int *tech, int *digimon);

/* What a partner form pairs with (the Studio's "Pair / DNA" panel): the pairs of the form `ref`, the original game's (read from the
   rows: `digimon` is the Digimon its script 12 brings out (digimonExtScriptModel), else -1) and the records'. A record that replaces an original
   pair is listed in place of it (the original's is listed too, `replaced` 1). */
typedef struct DnaExtPair {
    int other;        /* the pair's other form, DIGIMON_DATA row + 1 */
    int tech;         /* the pair technique, 1-based */
    int digimon;      /* fighter id of the Digimon that comes out; -1: unknown (the game's script decides) */
    int takes;        /* a record's pair: DIGIMON_DATA row + 1 of the original form this one takes the place of (0: this form is the one that stays, or an original pair) */
    int framingUp, framingBack; /* a record's "framing" (percent of the new model's height), 0 automatic */
    int original;     /* 1: the game's own pair (read only) */
    int replaced;     /* 1: an original pair that a record replaces */
    char record[96];  /* the record's "<mod>:<key>" for a mod pair, "" for an original */
    int mp;           /* what both partners pay: the technique's MP */
    char otherName[96], techName[96], digimonName[96]; /* "dw3:digimon/<id>" / "<mod>:<key>" as a file writes them ("" when unknown) */
} DnaExtPair;
int dnaExtPairsOf(int ref, DnaExtPair *out, int cap);

/* The name of the partner form of `ref` (DIGIMON_DATA row + 1) as a file writes it ("dw3:digimon/<id>" or "<mod>:<key>"), "" when there is none */
int dnaExtFormName(int ref, char *out, size_t cap);
/* The blast forms (what a blast turns the form into by level tier: 1-3, 4-18, 19-38, 39-69, 70 and up) of the form `ref`, as names ("" for none).
   `names` is 5 strings of 96 bytes. 1 when the form exists. */
int dnaExtBlastNames(int ref, char names[5][96]);

/* The words the loader accepts for a record, for the Studio's form: 1 when {a, b, tech, digimon ("" or NULL: the pair's own), framing up and back} would be taken (names as the file writes
   them), else 0 and the reason in `why` (the words after "rejected:"). */
/* The stage of a partner form (DIGIMON_DATA row + 1): DNA_CHAMPION, DNA_ULTIMATE or DNA_MEGA, 0 when unknown (the partners' base forms, a form of a mod that no partner.json
   gives an own-line Lv.). A record swaps a form for another of the same stage. */
#define DNA_CHAMPION 1
#define DNA_ULTIMATE 2
#define DNA_MEGA 3
int dnaExtStage(int ref);
const char *dnaExtStageWord(int stage); /* "Champion", "Ultimate", "Mega", "" */
int dnaExtCheck(const char *a, const char *b, const char *tech, const char *digimon, int up, int back, char *why, size_t cap);

/* The game's own pairs, the pairs a record can build on (the Studio's picker): the first form, the form it pairs with, the Digimon the
   script brings out (-1 unknown without a disc), the technique, and the FighterInfo heights of the three (-1 unknown). One entry per pair, 11 in the game. */
typedef struct DnaExtScene {
    int a, b;       /* the two forms' ids (DigimonData.id) */
    int result;     /* the fighter id its script 12 brings out */
    int tech;       /* the pair technique, 1-based */
    int heightA, heightB, heightResult;
} DnaExtScene;
int dnaExtScenes(DnaExtScene *out, int cap);

/* How many partner form refs there are (DIGIMON_DATA rows + 1, the originals and the mods'); and whether the form `ref` can be the Digimon that comes out: 1 it has the
   motions 12 and 56 the pair animation plays on it, 0 it lacks one, -1 unknown (no disc probe). The Studio's result picker marks them. */
int dnaExtRowCount(void);
int dnaExtResultAnimates(int ref);

/* The new model's placement (W34e, dna_ext.c): the height (model_size.h) of the model of an original fighter of a pair, 0 when unknown */
int dnaExtSceneSize(int fighter);
/* The centre (y of the middle of the model's box, relative to its origin) measured the same way as dnaExtSceneSize, 0 when unknown */
int dnaExtSceneCentre(int fighter);
/* The pure math: the origin `pos` (x y z) of the new model, whose box has height h and middle c, placed so the top of its box lands where the top of the box of the model it takes the place of
   (height s, middle sc) was, on the line from `eye` (a taller model farther by h / s, up to 2; a shorter one at the same depth; never scaled); then the framing: `back` percent farther along that
   line, `up` percent of h up. 1 when pos changed, 0 when h is unknown or nothing moves. */
int dnaExtPlace(const int eye[3], int pos[3], int h, int c, int s, int sc, int up, int back);

#endif
