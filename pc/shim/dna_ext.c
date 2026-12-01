/*
 * DNA (the pair technique) from content mods: see dna_ext.h. Reads content/dna.json (format "dna-v1") of every active content mod,
 * keeps the records and answers the three questions the game asks in battle:
 *   - findPairTech / getPairDigimon (the switch card): does the active form pair with the incoming one, and with which technique;
 *   - confirmSwitchIn: a pair technique was picked, remember which pair (pcDnaBegin);
 *   - script 12's model command 6: which fighter goes in model slot 1 (the incoming form) and slot 2 (the Digimon that comes out).
 */
#include <dirent.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "engine/game_state.h"
#include "engine/tech_access.h"
#include "engine/digimon_access.h"
#include "content.h"
#include "digimon_ext.h"
#include "dna_ext.h"
#include "ext_state.h"
#include "model_size.h"
#include "mods.h"
#include "port_log.h"
#include "tech_ext.h"
#include "text_data.h"

#define DNA_SCRIPT 12 /* the effects script every pair technique plays */
#define FRAME_MAX 100 /* "framing" up: -100..100 percent of the model's height */
#define BACK_MIN -50  /* "framing" back: percent farther from the camera than the automatic place (negative: closer) */
#define BACK_MAX 300

typedef struct Rec {
    char name[96];
    int a, b, tech, digimon, replaces; /* digimon: the fighter that comes out; 0: the original pair's own */
    int mod, keep, taken;              /* DIGIMON_DATA row + 1: the new form, the original pair form that stays, the original partner of `keep` whose place the new form takes */
    int up, back;                      /* "framing": the modder's tweak of the new model's place, percent of its height (0: automatic) */
} Rec;

static Rec *sRecs;
static int sCount, sCap;

/* the stages of a mod's forms (see "stages" below) */
typedef struct ModStage {
    char name[96];
    int stage;
} ModStage;

static ModStage *sStages;
static int sNStages, sCapStages;

/* the battle state: the pair picked in the switch card, until script 12 has put both models in */
static int sIncoming = -1, sThird = -1, sPendingIn, sPendingThird;

/* the effects archive (file << 16 | entry) script 12 is read from while the pair picked plays: the scene's, 0 for the caster's own */
static unsigned sSceneRef;

/* The placement of a mod pair's new form (W34e): the scene is the original pair's own script 12, written for the model of the form the new one replaces (its box:
   sSlotH, sSlotC, in model slot sSlot: 0 the caster, 1 the incoming form). Only that slot is placed; every original model and the result are left as the script puts them.
   Cleared by every pair picked (an original pair never sets it). sEye: where the scene's latest camera shot looks from */
static int sFitOn, sSlot, sSlotH, sSlotC, sUp, sBack, sEye[3], sHaveEye, sMeasureWait;

void dnaExtReset(void) {
    sSceneRef = 0;
    free(sRecs);
    sRecs = NULL;
    sCount = sCap = 0;
    sIncoming = sThird = -1;
    sPendingIn = sPendingThird = 0;
    sFitOn = 0;
    free(sStages);
    sStages = NULL;
    sNStages = sCapStages = 0;
}

int dnaExtCount(void) {
    return sCount;
}

int dnaExtAt(int i, DnaExtInfo *out) {
    if (i < 0 || i >= sCount) return 0;
    snprintf(out->name, sizeof out->name, "%s", sRecs[i].name);
    out->a = sRecs[i].a;
    out->b = sRecs[i].b;
    out->tech = sRecs[i].tech;
    out->digimon = sRecs[i].digimon;
    out->replaces = sRecs[i].replaces;
    out->keep = sRecs[i].keep;
    out->mod = sRecs[i].mod;
    out->taken = sRecs[i].taken;
    out->up = sRecs[i].up;
    out->back = sRecs[i].back;
    return 1;
}

static int sameDna(const Rec *r, int a, int b) {
    return (r->a == a && r->b == b) || (r->a == b && r->b == a);
}

static int findRec(int a, int b) {
    int i;

    for (i = sCount - 1; i >= 0; i--) if (sameDna(&sRecs[i], a, b)) return i;
    return -1;
}

/* the fighter that comes out: the record's own, else the original pair's (what its script 12 brings out; 0 when the scripts cannot be read) */
static int recResult(const Rec *r) {
    int m;

    if (r->digimon > 0) return r->digimon;
    m = digimonExtScriptModel(PC_DIGIMON(r->keep - 1).id, DNA_SCRIPT, 2);
    return m > 0 ? m : 0;
}

int dnaExtFind(int refA, int refB, int *tech, int *digimon) {
    int i = findRec(refA, refB);

    if (i < 0) return 0;
    if (tech != NULL) *tech = sRecs[i].tech;
    if (digimon != NULL) *digimon = recResult(&sRecs[i]);
    return 1;
}

/* ---- the original pairs: the rows' own pairPartner / pairTech ---- */

static int rowOfData(const DigimonData *d) {
    int r, n = pcDigimonRowCount();

    for (r = 0; r < n; r++) if (pcDigimonRef(r) == d) return r;
    return -1;
}

/* the game's own pair of refA (row + 1) with refB, either direction: its technique, or 0 */
static int originalPairTech(int refA, int refB) {
    int n = pcDigimonRowCount();
    const DigimonData *da, *db;

    if (refA < 1 || refA > n || refB < 1 || refB > n) return 0;
    da = pcDigimonRef(refA - 1);
    db = pcDigimonRef(refB - 1);
    if (pcDigimonPair(da) != 0 && pcDigimonPair(da) == refB) return da->pairTech;
    if (pcDigimonPair(db) != 0 && pcDigimonPair(db) == refA) return db->pairTech;
    return 0;
}

/* ---- a record ---- */

/* A form of the game's own pairs (a DNA pair of the 11): an original row with a pairPartner. The record's other form takes the place of that form's partner. */
static int isOriginalPairForm(int ref) {
    const DigimonData *d;

    if (ref < 1 || ref > PC_DIGIMON_ORIG_COUNT || ref > pcDigimonRowCount()) return 0;
    d = pcDigimonRef(ref - 1);
    return pcDigimonPair(d) != 0 && pcDigimonPair(d) <= PC_DIGIMON_ORIG_COUNT && digimonExtHasScript(d->id, DNA_SCRIPT) != 0;
}

/* ---- stages (champion / ultimate / mega) ----
 * The game has no stage field; its data says it twice. DIGIMON_DATA lists the partner forms by stage (rows 9-18 champions, 19-30 ultimates, 31 Kabuterimon a champion,
 * 32 Digitamamon an ultimate, 33-52 megas: the order of every partner's 44-entry evolution list, and the guide's tables), and every pair of the game joins forms of one
 * stage (champion + champion -> an ultimate or a hybrid, ultimate + ultimate -> a mega, mega + mega -> a mega). A form of a mod has no row among those: its stage is the Lv. of
 * its own-line entry in a partner.json ("digimon": the form, "stat": "level", "value": 5 champion / 20 ultimate / 40 mega, no "needs"). Unknown (0) is never refused. */
static int originalStage(int ref) {
    if (ref >= 9 && ref <= 18) return DNA_CHAMPION;
    if (ref >= 19 && ref <= 30) return DNA_ULTIMATE;
    if (ref == 31) return DNA_CHAMPION;
    if (ref == 32) return DNA_ULTIMATE;
    if (ref >= 33 && ref <= 52) return DNA_MEGA;
    return 0;
}

static void addStage(const char *name, int stage) {
    if (sNStages == sCapStages) {
        int cap = sCapStages == 0 ? 8 : sCapStages * 2;
        ModStage *n = realloc(sStages, (size_t)cap * sizeof *n);

        if (n == NULL) return;
        sStages = n;
        sCapStages = cap;
    }
    snprintf(sStages[sNStages].name, sizeof sStages[sNStages].name, "%s", name);
    sStages[sNStages++].stage = stage;
}

/* the own-line entries of one partner.json */
static void scanPartnerStages(const char *path) {
    uint8_t *data;
    size_t len;
    ExtJson root;
    const ExtJson *evo;
    int i;

    if (tdReadFile(path, &data, &len) != 0) return;
    if (extJsonParse(data, len, &root) == 0) {
        evo = extJsonGet(&root, "evolution");
        for (i = 0; evo != NULL && evo->t == 4 && i < evo->n; i++) {
            const ExtJson *e = &evo->v[i], *form = extJsonGet(e, "digimon"), *stat = extJsonGet(e, "stat"), *value = extJsonGet(e, "value");
            int lv;

            if (e->t != 2 || form == NULL || form->t != 1 || form->str == NULL || extJsonGet(e, "needs") != NULL || stat == NULL || value == NULL || value->t != 0) continue;
            if (!((stat->t == 1 && stat->str != NULL && strcmp(stat->str, "level") == 0) || (stat->t == 0 && (int)stat->num == 7))) continue;
            lv = (int)value->num;
            if (lv == 5 || lv == 20 || lv == 40) addStage(form->str, lv == 5 ? DNA_CHAMPION : lv == 20 ? DNA_ULTIMATE : DNA_MEGA);
        }
        extJsonFree(&root);
    }
    free(data);
}

static void scanStages(int mod) {
    char dir[1200], path[1500];
    DIR *d;
    struct dirent *e;

    if (!assetModDir(mod, "partners", "", dir, sizeof dir)) return;
    d = opendir(dir);
    if (d == NULL) return;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s/partner.json", dir, e->d_name) >= (int)sizeof path) continue;
        scanPartnerStages(path);
    }
    closedir(d);
}

int dnaExtStage(int ref) {
    int i;

    if (ref < 1 || ref > pcDigimonRowCount()) return 0;
    if (ref <= PC_DIGIMON_ORIG_COUNT) return originalStage(ref);
    for (i = 0; i < sNStages; i++) {
        long long r = digimonExtRowRef(sStages[i].name);

        if (r == ref) return sStages[i].stage;
    }
    return 0;
}

const char *dnaExtStageWord(int stage) {
    return stage == DNA_CHAMPION ? "Champion" : stage == DNA_ULTIMATE ? "Ultimate" : stage == DNA_MEGA ? "Mega" : "";
}

/* the motions the pair animation plays on the Digimon of a record: the one that comes out (12 its entrance, 56 its technique) and the caster (38 and 44).
   A slot the archive leaves empty is read as the start of the file (garbage), so a record naming such a Digimon is refused with the slot in words. */
static int motionsOk(int fighter, const char *name, const int *slots, int n, const char *role, char *why, size_t cap) {
    int i;

    for (i = 0; i < n; i++) {
        if (digimonExtHasMotion(fighter, slots[i]) == 0) {
            snprintf(why, cap, "%s \"%s\" has no motion %d in its motions archive: the pair animation plays it, and a game that plays an empty motion reads "
                     "garbage (give the Digimon a model whose motions have it, or a \"fill\" slot; the originals that come out with all of them: Paildramon, "
                     "Phoenixmon, MegaGargomon, Omnimon, Imperialdramon-P, Beelzemon, Diaboromon)", role, name, slots[i]);
            return 0;
        }
    }
    return 1;
}

/* 1 and the pieces when the names are a record the game can take, else 0 and why (the words after "rejected:"). A record swaps ONE form of an original pair
   for another form: `a` and `b` are the form that stays (one of the game's own pair forms, the 22) and the form that takes its original partner's place and slot.
   `digimon` may be NULL or "": the pair's own result. */
static int checkNames(const char *a, const char *b, const char *tech, const char *digimon, int up, int back, Rec *out, char *why, size_t cap) {
    static const int kResult[2] = {12, 56}, kCaster[2] = {38, 44};
    long long ra, rb;
    int t, d = 0, keep, mod, taken;

    if (a == NULL || b == NULL || tech == NULL) {
        snprintf(why, cap, "\"a\", \"b\" and \"tech\" are all needed (names, as strings)");
        return 0;
    }
    ra = digimonExtRowRef(a);
    rb = digimonExtRowRef(b);
    if (ra < 0) {
        snprintf(why, cap, "\"a\" (\"%s\") is not a partner form (\"dw3:digimon/<id>\" of one of the game's partner forms or \"<mod>:<key>\" of a new one)", a);
        return 0;
    }
    if (rb < 0) {
        snprintf(why, cap, "\"b\" (\"%s\") is not a partner form (\"dw3:digimon/<id>\" of one of the game's partner forms or \"<mod>:<key>\" of a new one)", b);
        return 0;
    }
    if (ra == rb) {
        snprintf(why, cap, "\"a\" and \"b\" are the same form (\"%s\"): a pair needs two different forms", a);
        return 0;
    }
    if (isOriginalPairForm((int)ra) && isOriginalPairForm((int)rb)) {
        if (pcDigimonPair(pcDigimonRef((int)ra - 1)) == (int)rb) snprintf(why, cap, "\"%s\" and \"%s\" are a pair of the game already: a record swaps one of its forms for another form", a, b);
        else snprintf(why, cap, "\"%s\" and \"%s\" both belong to the game's own pairs, each to another one: a record keeps ONE form of an original pair (it plays its own "
                      "slot) and gives the form that takes its partner's place, which must not be a form of the game's pairs", a, b);
        return 0;
    }
    if (!isOriginalPairForm((int)ra) && !isOriginalPairForm((int)rb)) {
        snprintf(why, cap, "neither \"%s\" nor \"%s\" is a form of the game's own DNA pairs (the 22 forms: Studio > Pair / DNA lists the 11 pairs): one of the two must be, it keeps its own place in "
                 "the animation and the other takes its original partner's place", a, b);
        return 0;
    }
    keep = isOriginalPairForm((int)ra) ? (int)ra : (int)rb;
    mod = keep == (int)ra ? (int)rb : (int)ra;
    taken = pcDigimonPair(pcDigimonRef(keep - 1));
    if (dnaExtStage(mod) != 0 && dnaExtStage(taken) != 0 && dnaExtStage(mod) != dnaExtStage(taken)) {
        char tn[96];

        dnaExtFormName(taken, tn, sizeof tn);
        snprintf(why, cap, "the new form must be the same stage as the form it replaces (\"%s\" is %s, \"%s\" is %s): a pair of the game joins two champions, two ultimates or two "
                 "megas, and a record keeps that", mod == (int)ra ? a : b, dnaExtStageWord(dnaExtStage(mod)), tn, dnaExtStageWord(dnaExtStage(taken)));
        return 0;
    }
    t = techExtResolve(tech);
    if (t <= 0) {
        snprintf(why, cap, "\"tech\" (\"%s\") is not a technique (\"dw3:tech/<id>\" or \"<mod>:<key>\")", tech);
        return 0;
    }
    if (PC_TECH(t - 1).script != DNA_SCRIPT) {
        snprintf(why, cap, "technique \"%s\" plays script %d, not %d: only script 12 is the pair animation (the one that brings the "
                 "Digimon out); give the technique \"script\": 12 or take one that has it", tech, (int)PC_TECH(t - 1).script, DNA_SCRIPT);
        return 0;
    }
    if (digimon != NULL && digimon[0] != '\0') {
        d = contentNamedId("digimon", digimon);
        if (d >= 0) {
            if (digimonExtNameId(d) < 0) d = -1;
        } else {
            d = digimonExtNewId(digimon);
        }
        if (d < 0) {
            snprintf(why, cap, "\"digimon\" (\"%s\") is not a Digimon (\"dw3:digimon/<id>\" or \"<mod>:<key>\"; leave it out for the original pair's own)", digimon);
            return 0;
        }
        if (!motionsOk(d, digimon, kResult, 2, "the Digimon that comes out", why, cap)) return 0;
    }
    if (!motionsOk(PC_DIGIMON((int)mod - 1).id, mod == (int)ra ? a : b, kCaster, 2, "the partner form", why, cap)) return 0;
    if (digimonExtHasScript(PC_DIGIMON(taken - 1).id, DNA_SCRIPT) == 0) {
        snprintf(why, cap, "the game's own form it takes the place of has no script 12 in its effects archive");
        return 0;
    }
    if (up < -FRAME_MAX || up > FRAME_MAX || back < BACK_MIN || back > BACK_MAX) {
        snprintf(why, cap, "\"framing\": \"up\" is a whole percentage of the model's height from %d to %d and \"back\" a whole percentage of the distance from %d to %d (0: automatic)", -FRAME_MAX, FRAME_MAX, BACK_MIN, BACK_MAX);
        return 0;
    }
    if (out != NULL) {
        out->a = (int)ra;
        out->b = (int)rb;
        out->tech = t;
        out->digimon = d;
        out->keep = keep;
        out->mod = mod;
        out->taken = taken;
        out->up = up;
        out->back = back;
    }
    return 1;
}

int dnaExtCheck(const char *a, const char *b, const char *tech, const char *digimon, int up, int back, char *why, size_t cap) {
    return checkNames(a, b, tech, digimon, up, back, NULL, why, cap);
}

static const char *strMember(const ExtJson *o, const char *key) {
    const ExtJson *v = extJsonGet(o, key);

    return v != NULL && v->t == 1 && v->str != NULL ? v->str : NULL;
}

static void addRec(const Rec *r) {
    if (sCount == sCap) {
        int cap = sCap == 0 ? 8 : sCap * 2;
        Rec *n = realloc(sRecs, (size_t)cap * sizeof *n);

        if (n == NULL) return;
        sRecs = n;
        sCap = cap;
    }
    sRecs[sCount++] = *r;
}

static void takeFile(int m, const char *path, const ExtJson *root) {
    const ExtJson *fmt = extJsonGet(root, "format"), *pairs = extJsonGet(root, "pairs");
    int k;

    if (fmt == NULL || fmt->t != 1 || strcmp(fmt->str, "dna-v1") != 0) {
        plogLine("dna", "%s rejected: \"format\" must be \"dna-v1\"\n", path);
        return;
    }
    if (pairs == NULL) return;
    if (pairs->t != 2) {
        plogLine("dna", "%s rejected: \"pairs\" must be an object of records\n", path);
        return;
    }
    for (k = 0; k < pairs->n; k++) {
        const char *key = pairs->keys[k];
        const ExtJson *o = &pairs->v[k];
        char why[400];
        Rec r;
        int prev, up = 0, back = 0;
        const ExtJson *fr = extJsonGet(o, "framing");

        memset(&r, 0, sizeof r);
        if (!extValidKey(key)) {
            plogLine("dna", "%s pair \"%s\" rejected: a key is 1-48 characters of a-z, 0-9, - and _\n", path, key);
            continue;
        }
        if (o->t != 2) {
            plogLine("dna", "%s pair \"%s\" rejected: a record is an object {\"a\", \"b\", \"tech\", \"digimon\", \"framing\"}\n", path, key);
            continue;
        }
        snprintf(r.name, sizeof r.name, "%s:%s", modsNameOf(m), key);
        if (fr != NULL) {
            const ExtJson *u = extJsonGet(fr, "up"), *bk = extJsonGet(fr, "back");

            if (fr->t != 2 || (u != NULL && (u->t != 0 || !extWhole(u->num, -FRAME_MAX, FRAME_MAX))) || (bk != NULL && (bk->t != 0 || !extWhole(bk->num, BACK_MIN, BACK_MAX)))) {
                plogLine("dna", "%s pair \"%s\" rejected: \"framing\" is {\"up\": n, \"back\": n}: \"up\" a whole percentage of the model's height from %d to %d and \"back\" a whole percentage of the distance from %d to %d (0: automatic)\n", path, key, -FRAME_MAX, FRAME_MAX, BACK_MIN, BACK_MAX);
                continue;
            }
            up = u != NULL ? (int)u->num : 0;
            back = bk != NULL ? (int)bk->num : 0;
        }
        if (!checkNames(strMember(o, "a"), strMember(o, "b"), strMember(o, "tech"), strMember(o, "digimon"), up, back, &r, why, sizeof why)) {
            plogLine("dna", "%s pair \"%s\" rejected: %s\n", path, key, why);
            continue;
        }
        prev = findRec(r.a, r.b);
        r.replaces = prev >= 0 || originalPairTech(r.a, r.b) != 0;
        if (prev >= 0) {
            PLOG("dna", PLOG_MODS, "pair %s replaces the record %s (same two forms)\n", r.name, sRecs[prev].name);
            memmove(&sRecs[prev], &sRecs[prev + 1], (size_t)(sCount - prev - 1) * sizeof sRecs[0]);
            sCount--;
        } else if (r.replaces) {
            PLOG("dna", PLOG_MODS, "pair %s replaces the game's own pair of the two forms\n", r.name);
        }
        addRec(&r);
        PLOG("dna", PLOG_MODS, "pair %s: forms %d + %d, technique %d, Digimon %d comes out (0: the original pair's), form %d takes the place of %d, framing up %d back %d\n", r.name, r.a, r.b, r.tech, r.digimon, r.mod, r.taken, r.up, r.back);
    }
}

int dnaExtLoad(void) {
    int m;

    dnaExtReset();
    for (m = 0; m < modsCount(); m++) {
        char path[1200];
        uint8_t *data;
        size_t len;
        ExtJson root;

        if (strcmp(modsKindOf(m), "content") != 0) continue;
        scanStages(m);
        if (!assetModFile(m, "content", "dna.json", path, sizeof path) || tdReadFile(path, &data, &len) != 0) continue;
        if (extJsonParse(data, len, &root) != 0) {
            plogLine("dna", "%s rejected: not valid JSON\n", path);
        } else {
            takeFile(m, path, &root);
            extJsonFree(&root);
        }
        free(data);
    }
    return sCount;
}

int dnaExtRowCount(void) {
    return pcDigimonRowCount();
}

int dnaExtResultAnimates(int ref) {
    int id, a, b;

    if (ref < 1 || ref > pcDigimonRowCount()) return -1;
    id = PC_DIGIMON(ref - 1).id;
    a = digimonExtHasMotion(id, 12);
    b = digimonExtHasMotion(id, 56);
    return a == 0 || b == 0 ? 0 : a < 0 || b < 0 ? -1 : 1;
}

int dnaExtScenes(DnaExtScene *out, int cap) {
    int r, n = 0, rows = pcDigimonRowCount() < PC_DIGIMON_ORIG_COUNT ? pcDigimonRowCount() : PC_DIGIMON_ORIG_COUNT;

    for (r = 0; r < rows && n < cap; r++) {
        const DigimonData *d = pcDigimonRef(r);
        int p = pcDigimonPair(d);

        if (p == 0 || p > rows || p - 1 < r) continue; /* each pair once: from its first form's row */
        if (p - 1 == r) continue;
        out[n].a = d->id;
        out[n].b = pcDigimonRef(p - 1)->id;
        out[n].result = digimonExtScriptModel(d->id, DNA_SCRIPT, 2);
        out[n].tech = d->pairTech;
        out[n].heightA = dnaExtSceneSize(out[n].a) > 0 ? dnaExtSceneSize(out[n].a) : -1; /* the measured model heights (model_size.h) */
        out[n].heightB = dnaExtSceneSize(out[n].b) > 0 ? dnaExtSceneSize(out[n].b) : -1;
        out[n].heightResult = out[n].result > 0 && dnaExtSceneSize(out[n].result) > 0 ? dnaExtSceneSize(out[n].result) : -1;
        n++;
    }
    return n;
}

/* ---- what a form pairs with ---- */

static int hasOther(const DnaExtPair *out, int n, int other) {
    int i;

    for (i = 0; i < n; i++) if (out[i].other == other && out[i].original) return 1;
    return 0;
}

int dnaExtFormName(int ref, char *out, size_t cap) {
    int row = ref - 1, id;
    const char *n;

    out[0] = '\0';
    if (row < 0 || row >= pcDigimonRowCount()) return 0;
    id = pcDigimonRef(row)->id;
    if (row < PC_DIGIMON_ORIG_COUNT) {
        snprintf(out, cap, "dw3:digimon/%d", id);
    } else if ((n = digimonExtNewName(id)) != NULL) {
        snprintf(out, cap, "%s", n);
    }
    return out[0] != '\0';
}

static void techName(int t, char *out, size_t cap) {
    const char *n;

    out[0] = '\0';
    if (t <= 0) return;
    if (t <= techExtOriginalMax()) snprintf(out, cap, "dw3:tech/%d", t);
    else if ((n = techExtNameOf(t)) != NULL) snprintf(out, cap, "%s", n);
}

static void digimonName(int id, char *out, size_t cap) {
    const char *n;

    out[0] = '\0';
    if (id <= 0) return;
    if (id < PC_DIGIMON_FIRST_NEW_ID) snprintf(out, cap, "dw3:digimon/%d", id);
    else if ((n = digimonExtNewName(id)) != NULL) snprintf(out, cap, "%s", n);
}

int dnaExtBlastNames(int ref, char names[5][96]) {
    int k, rows = pcDigimonRowCount();
    const DigimonData *d;

    for (k = 0; k < 5; k++) names[k][0] = '\0';
    if (ref < 1 || ref > rows) return 0;
    d = pcDigimonRef(ref - 1);
    for (k = 0; k < 5; k++) dnaExtFormName(pcDigimonBlast(d, k), names[k], 96);
    return 1;
}

static void fillNames(DnaExtPair *p) {
    dnaExtFormName(p->other, p->otherName, sizeof p->otherName);
    techName(p->tech, p->techName, sizeof p->techName);
    digimonName(p->digimon, p->digimonName, sizeof p->digimonName);
    p->mp = p->tech > 0 ? PC_TECH(p->tech - 1).mp : 0;
}

int dnaExtPairsOf(int ref, DnaExtPair *out, int cap) {
    int n = 0, r, rows = pcDigimonRowCount(), i;

    if (ref < 1 || ref > rows) return 0;
    for (r = 0; r < rows && n < cap; r++) { /* the game's rows: its own pairPartner first, then the rows that name it */
        const DigimonData *d = pcDigimonRef(r);
        int p = pcDigimonPair(d), other = 0;

        if (p == 0) continue;
        if (r + 1 == ref) other = p;
        else if (p == ref) other = r + 1;
        if (other == 0 || other == ref || other > rows || hasOther(out, n, other)) continue;
        out[n].other = other;
        out[n].tech = originalPairTech(ref, other);
        out[n].digimon = digimonExtScriptModel(pcDigimonRef(ref - 1)->id, DNA_SCRIPT, 2);
        out[n].original = 1;
        out[n].takes = out[n].framingUp = out[n].framingBack = 0;
        out[n].replaced = findRec(ref, other) >= 0;
        out[n].record[0] = '\0';
        fillNames(&out[n]);
        n++;
    }
    for (i = 0; i < sCount && n < cap; i++) {
        if (sRecs[i].a != ref && sRecs[i].b != ref) continue;
        out[n].other = sRecs[i].a == ref ? sRecs[i].b : sRecs[i].a;
        out[n].tech = sRecs[i].tech;
        out[n].digimon = recResult(&sRecs[i]);
        out[n].takes = sRecs[i].mod == ref ? sRecs[i].taken : 0;
        out[n].framingUp = sRecs[i].up;
        out[n].framingBack = sRecs[i].back;
        out[n].original = 0;
        out[n].replaced = 0;
        snprintf(out[n].record, sizeof out[n].record, "%s", sRecs[i].name);
        fillNames(&out[n]);
        n++;
    }
    return n;
}

/* ---- what the game asks ---- */

int pcDigimonPairTech(const DigimonData *a, int otherRef) {
    int ra = rowOfData(a), tech;

    if (ra >= 0 && dnaExtFind(ra + 1, otherRef, &tech, NULL)) return tech;
    return pcDigimonPair(a) != 0 && pcDigimonPair(a) == otherRef ? a->pairTech : 0;
}

void pcDnaBegin(const DigimonData *active, const DigimonData *incoming) {
    int ra = rowOfData(active), rb = rowOfData(incoming), digimon;

    sIncoming = sThird = -1;
    sPendingIn = sPendingThird = 0;
    sSceneRef = 0;
    sFitOn = 0;
    if (ra >= 0 && rb >= 0 && dnaExtFind(ra + 1, rb + 1, NULL, &digimon)) {
        const Rec *rec = &sRecs[findRec(ra + 1, rb + 1)];
        /* The scene is the original pair's own script 12, played by the form that stays (it is the caster, slot 0, and the new form is the incoming one, slot 1) when it is
           the active one; when the new form is the active one, by the form it takes the place of: the new form is the caster and the original form is the incoming one, exactly
           as in the game's own pair with that form active. Either way the original keeps the slot and role it has in the game. */
        const int newIsActive = ra + 1 == rec->mod;
        const int scene = PC_DIGIMON((newIsActive ? rec->taken : rec->keep) - 1).id;
        const int taken = PC_DIGIMON(rec->taken - 1).id;

        sIncoming = incoming->id;
        sThird = digimon > 0 ? digimon : -1; /* the pair's own result stays what the script says */
        sPendingIn = 1;
        sPendingThird = sThird >= 0;
        sSceneRef = digimonExtEffectsRef(scene);
        sSlot = newIsActive ? 0 : 1;
        sSlotH = dnaExtSceneSize(taken); /* the box of the model whose place the new one takes */
        sSlotC = dnaExtSceneCentre(taken);
        sUp = rec->up;
        sBack = rec->back;
        {   /* the Studio's reference pictures (DW3_PREVIEW_FRAMING "up,back"): this run only, the file is not read or written */
            const char *env = getenv("DW3_PREVIEW_FRAMING");
            int u, b;
            char junk;

            if (env != NULL && sscanf(env, "%d,%d%c", &u, &b, &junk) == 2 && u >= -FRAME_MAX && u <= FRAME_MAX && b >= BACK_MIN && b <= BACK_MAX) {
                sUp = u;
                sBack = b;
            }
        }
        sFitOn = 1;
        sHaveEye = 0;
        sMeasureWait = 0;
        PLOG("dna", PLOG_MODS, "pair technique picked: forms %d + %d, fighter %d comes out, scene of fighter %d (effects archive %08x), new form in slot %d\n", ra + 1, rb + 1, digimon, scene, sSceneRef, sSlot);
    }
}

/* The effects archive script 12 is read from: the scene's while a record's pair is playing, else `archive` (the caster's own) */
unsigned pcDnaSceneEffects(unsigned archive) {
    if ((sPendingIn || sPendingThird) && sSceneRef != 0) {
        PLOG("dna", PLOG_MODS, "script 12 plays the scene's archive %08x instead of %08x\n", sSceneRef, archive);
        return sSceneRef;
    }
    return archive;
}

/* The fighter script 12's model command 6 puts in model `model` (1: the incoming form, 2: the Digimon that comes out) in place of the one the
   script names, `fighter`. Idempotent: the command runs again while the model's file loads. */
int pcDnaScriptFighter(int model, int fighter) {
    int use = fighter;

    if (model == 1 && sPendingIn && sIncoming >= 0) use = sIncoming;
    else if (model == 2 && sPendingThird && sThird >= 0) use = sThird;
    return use;
}

/* script 12 put model `model` in: once both are in, the pair is over */
void pcDnaModelAdded(int model) {
    if (model == 1 && sPendingIn) {
        sPendingIn = 0;
        PLOG("dna", PLOG_MODS, "script 12 model 1: fighter %d (the incoming form)\n", sIncoming);
    } else if (model == 2 && sPendingThird) {
        sPendingThird = 0;
        PLOG("dna", PLOG_MODS, "script 12 model 2: fighter %d (comes out)\n", sThird);
    }
    if (!sPendingIn && !sPendingThird) sIncoming = sThird = -1, sSceneRef = 0;
}

/* ---- the scene's camera follows the models (W34d) ---- */

/* The heights of the models of the game's own pairs (model_size.h's measure, at the third pose, of each fighter's model): what the 11 scenes' cameras were
   written for. Measured on the disc's models with DW3_SIZE_LOG=1 in the technique preview (pc/shim/dna_fit.c). */
static const struct {
    int fighter, height, centre; /* the box of the model's meshes: its height, and the y of its middle relative to the model's origin (feet up: negative) */
} kSceneSizes[] = {
    {5, 2830, -1417},
    {56, 1024, -511},
    {59, 6334, -2648},
    {148, 4746, -2182},
    {150, 6311, -3160},
    {151, 7222, -2927},
    {196, 4219, -2088},
    {211, 2552, -1282},
    {213, 5439, -2630},
    {214, 7302, -3658},
    {230, 4928, -2162},
    {254, 3531, -1763},
    {259, 2941, -1435},
    {260, 3027, -1514},
    {267, 5438, -2630},
    {367, 2584, -1264},
    {368, 4016, -2003},
    {369, 7804, -3252},
    {372, 5975, -2984},
    {374, 2764, -1299},
    {375, 2822, -1416},
    {377, 3319, -1667},
    {378, 7825, -3683},
    {381, 7641, -3707},
    {386, 2371, -1187},
    {387, 2316, -1161},
    {388, 2137, -1003},
    {468, 2684, -1344},
    {469, 3373, -1658},
    {470, 7534, -3511},
};

int dnaExtSceneSize(int fighter) {
    unsigned i;

    for (i = 0; i < sizeof kSceneSizes / sizeof kSceneSizes[0]; i++) {
        if (kSceneSizes[i].fighter == fighter) return kSceneSizes[i].height;
    }
    return 0;
}

int dnaExtSceneCentre(int fighter) {
    unsigned i;

    for (i = 0; i < sizeof kSceneSizes / sizeof kSceneSizes[0]; i++) {
        if (kSceneSizes[i].fighter == fighter) return kSceneSizes[i].centre;
    }
    return 0;
}

#define FIT_MAX 2.0 /* the farthest a taller model is placed, as a multiple of the original's distance */
#define FIT_WAIT 60 /* frames to wait for a model's height (it is measured at its third pose) before it is placed as the script says */

/* The scene's cameras and model moves are written for the model whose place the new form takes (absolute positions). The new model keeps its own size (it is never scaled),
   and a model that is no taller than the original is left at its depth. A taller one would fill the shot with more than the original's head showed, so it is placed farther along the
   line from the eye by the ratio of the heights (r = h / s, at most FIT_MAX). The point kept on that line is the top of the box (the head, in every model of the game), lined up with
   the original's: the top is placed at eye + r * (original top - eye), the origin follows (y points down: the top is the smallest y, middle - height / 2). Then the modder's framing:
   `back` percent farther (negative: closer) than that along the same line (the head stays where it is on the screen, it only gets smaller or bigger), `up` raises the model by that
   percent of its height. 1 when pos changed. */
int dnaExtPlace(const int eye[3], int pos[3], int h, int c, int s, int sc, int up, int back) {
    double v[3], r = 1.0, rb = 1.0 + back / 100.0, topOld = 0, topNew = 0;
    int i;

    if (h <= 0) return 0;
    if (rb < 0.1) rb = 0.1;
    if (s > 0) {
        if (h > s) r = (double)h / s > FIT_MAX ? FIT_MAX : (double)h / s;
        topOld = sc - s / 2;
        topNew = c - h / 2;
    }
    r *= rb;
    v[0] = eye[0] + r * (pos[0] - eye[0]);
    v[1] = eye[1] + r * (pos[1] + topOld - eye[1]) - topNew - (double)up * h / 100.0;
    v[2] = eye[2] + r * (pos[2] - eye[2]);
    {
        int out[3], changed = 0;

        for (i = 0; i < 3; i++) {
            long x = lround(v[i]);

            out[i] = x > 32767 ? 32767 : x < -32768 ? -32768 : (int)x; /* a position is a halfword in the model's control */
            changed = changed || out[i] != pos[i];
        }
        for (i = 0; i < 3; i++) pos[i] = out[i];
        return changed;
    }
}

/* The game's hooks (battle_script.c, script 12): the eye of a camera shot with a position in the script; and a model move to a position of the script (pos: x y z of
   the target, as the script puts them in the model's control): -1 when the model's height is not measured yet (the command runs again), 1 when pos was moved. Only the
   slot of the new form is ever touched */
void pcDnaCameraEye(int vpx, int vpy, int vpz) {
    sEye[0] = vpx, sEye[1] = vpy, sEye[2] = vpz;
    sHaveEye = 1;
}

int pcDnaPlace(int id, int fighter, int pos[3]) {
    int h;

    if (!sFitOn || !sHaveEye || id != sSlot) return 0;
    h = pcModelSize(fighter);
    if (h <= 0) return sMeasureWait++ < FIT_WAIT ? -1 : 0;
    sMeasureWait = 0;
    return dnaExtPlace(sEye, pos, h, pcModelCentre(fighter), sSlotH, sSlotC, sUp, sBack);
}
