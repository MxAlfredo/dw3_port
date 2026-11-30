#ifndef TEST_PROFILE_H
#define TEST_PROFILE_H

/*
 * A test profile (`test-profile-v1`, S13 of the Mod Studio): the state a --start-stage run starts from, written as JSON by the
 * Studio (`<mod>/tests/<stage>.json`, or `<user>/tests/sNNN.json` for an original stage):
 *
 *   {"format": "test-profile-v1", "about": "...",
 *    "party": [{"partner": "dw3:partner/<n>" | "<mod>:<key>", "form": "dw3:digimon/<n>" | "<mod>:<key>" (optional), "level": 1..99,
 *                "forms": "latest" | "first" (optional, default "latest")}, ... up to 3],
 *    "items": {"dw3:item/<n>" | "<mod>:<key>": 1..99}, "money": 0..9999999, "progress": <n>,
 *    "flags": ["0xGGII", ...], "modVars": {"<mod>:<name>": <int>}}
 *
 * A partner raised to "level" also gets the digivolutions the game would have unlocked by then (tpPlanForms below) and its most
 * advanced form becomes the current one; "forms": "first" keeps only its first form, "form" names the current form (and gets the forms
 * leading to it). Every member is optional. An unknown member, a value of the wrong type or out of range, or a name that does not resolve is
 * logged ("[test-profile] ...", one line each) and that member is skipped; the rest applies. This unit only parses (no game
 * global is touched); the pad applies the result (host_pad.c, padApplyTestProfile).
 */

#include <stddef.h>
#include <stdint.h>

#define TP_PARTY_MAX 3
#define TP_ITEMS_MAX 64
#define TP_FLAGS_MAX 32
#define TP_VARS_MAX 64
#define TP_VAR_NAME_MAX 120
#define TP_LEVEL_MAX 99
#define TP_ITEM_COUNT_MAX 99
#define TP_MONEY_MAX 9999999
#define TP_PROGRESS_MAX 9999

/* How names resolve; each returns the number or -1 for an unknown name. The game supplies them (registries), a test fakes them. */
typedef struct TpHost {
    int (*partnerFind)(const char *name); /* "dw3:partner/<n>" | "<mod>:<key>" -> partner index */
    int (*itemFind)(const char *name);    /* "dw3:item/<n>" | "<mod>:<key>" -> item id */
    int (*formFind)(const char *name);    /* "dw3:digimon/<n>" | "<mod>:<key>" -> Digimon id of a partner form */
} TpHost;

typedef struct TpMember {
    int partner;
    int form; /* the Digimon id, or -1: the partner keeps its current form */
    int level;
    int forms; /* TP_FORMS_LATEST or TP_FORMS_FIRST */
} TpMember;

#define TP_FORMS_LATEST 0 /* the partner gets the digivolutions the rules unlock by `level` */
#define TP_FORMS_FIRST 1  /* it keeps its first form only */

typedef struct TpItem {
    int id;
    int count;
} TpItem;

typedef struct TpVar {
    char name[TP_VAR_NAME_MAX + 1];
    int value;
} TpVar;

typedef struct TestProfile {
    int nParty;
    TpMember party[TP_PARTY_MAX];
    int nItems;
    TpItem items[TP_ITEMS_MAX];
    int money; /* -1: not given */
    int progress; /* -1: not given */
    int nFlags;
    int flags[TP_FLAGS_MAX]; /* FLAG(group, id) = group << 8 | id */
    int nVars;
    TpVar vars[TP_VARS_MAX];
} TestProfile;

/* Parses `len` bytes of JSON. 0 with *out filled (problems of single members are logged and skipped), or -1 with the reason in err
   (not JSON, not an object, or "format" is not "test-profile-v1"). `host` may be NULL: no name resolves then. */
int tpParse(const uint8_t *data, size_t len, const TpHost *host, TestProfile *out, char *err, size_t errCap);
/* Reads and parses a file; -1 with the reason in err when it cannot be read or parsed */
int tpLoad(const char *path, const TpHost *host, TestProfile *out, char *err, size_t errCap);

/* The profile the next --start-stage run applies (a copy is kept); NULL when none */
void tpSetActive(const TestProfile *p);
const TestProfile *tpActive(void);

/*
 * The digivolutions a partner unlocks by `level` (the profile's rule; the game applies it with STFGTREP_learnDigimon, whose conditions
 * this mirrors). An entry of the partner's evolution list (include/battle/report.h Evolution, Digimon already as ids) is unlockable when
 * its form is not held yet, its stat condition holds (stat 1-6 battle stats, 7 the level, 8-14 resistances, at least `value`; stat 0 none)
 * and each form it needs (needDigimon != 0) is held at needLevel or more. The profile gives a held form the level a requirement needs,
 * never above `level`; a requirement above `level` blocks the entry. Entries are taken the way the game takes them, one at a time, the
 * first unlockable one of the list, until none is left, so the forms come out in the order the game would grant them.
 */
typedef struct TpEvolution {
    int digimon;        /* the form this entry gives (a Digimon id) */
    int needDigimon[2]; /* forms it needs, 0 for none */
    int needLevel[2];
    int stat, value;
} TpEvolution;

typedef struct TpUnlocked {
    int id;
    int level;     /* the level the rules ask of this form so far (at least 1); the caller raises the current form to the profile's level */
    int needId[2]; /* what unlocked it, 0 for none (a form already held has none) */
    int needLevel[2];
} TpUnlocked;

/* `statOf(stat, ctx)` is the partner's value of an entry's `stat`. out[0..nHeld) is what the partner holds already (id and level, filled by the
   caller; a partner's first form is not an entry of its own: it is held only once a battle teaches it); the unlocked forms follow in the order
   above; returns the total (at most outCap). With target >= 0 reachable, the unlocked forms are cut to target and the forms leading to it (the
   last one is target); unreachable, the full plan comes back and the caller sees that out[n - 1].id != target. */
int tpPlanForms(const TpEvolution *list, int n, int nHeld, int level, int (*statOf)(int stat, void *ctx), void *ctx, int target, TpUnlocked *out,
                int outCap);

#endif
