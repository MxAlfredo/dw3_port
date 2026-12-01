#define _GNU_SOURCE 1
/*
 * Host test of DNA, the pair technique from content mods (pc/shim/dna_ext.c, W33b): content/dna.json (dna-v1), the symmetric lookup,
 * a record replacing the game's own pair or an earlier record, the refusals in words, a pair with a form of a mod, the battle state
 * script 12 reads (pcDnaBegin / pcDnaScriptFighter / pcDnaModelAdded) and the pairs of a form for the Studio. No game, no disc, no window.
 *
 * Exit 0: every check held. Exit 1: at least one failed.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "engine/game_state.h"
#include "engine/digimon_access.h"
#include "shim/content.h"
#include "shim/digimon_ext.h"
#include "shim/dna_ext.h"
#include "shim/ext_state.h"
#include "shim/item_ext.h"
#include "shim/mods.h"
#include "shim/model_size.h"
#include "shim/port_fs.h"
#include "shim/port_paths.h"
#include "shim/tech_ext.h"

GameState GAME;
TechData TECHS_CARD[443];
DigimonData DIGIMON_DATA_CARD[55];
ItemInfo ITEMS[402];
u8 ITEM_TYPE_CATEGORIES[32];
static ItemInfo *stubGet(s32 id) { return id <= 0 ? NULL : &ITEMS[id - 1]; }
static s32 stubCategory(s32 id) { return ITEM_TYPE_CATEGORIES[stubGet(id)->type]; }
static s32 stubIsKind(s32 id, s32 kind) { return stubGet(id)->kind == kind; }
static s32 stubList(s32 type, s16 *out) { (void)type; (void)out; return 0; }
ItemFuncs ITEM_FUNCS = {stubGet, stubCategory, stubIsKind, stubList};

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "dnatest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static char gRoot[600];
static int gSavedErr;
static char gLogPath[700];

static void logBegin(void) {
    int fd;
    fflush(stderr);
    gSavedErr = dup(2);
    fd = open(gLogPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    dup2(fd, 2);
    close(fd);
}

static char *logEnd(void) {
    static char buf[16384];
    FILE *f;
    size_t n = 0;
    fflush(stderr);
    dup2(gSavedErr, 2);
    close(gSavedErr);
    f = fopen(gLogPath, "rb");
    if (f) {
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
    }
    buf[n] = 0;
    return buf;
}

static void putFile(const char *rel, const char *text) {
    char path[900], dir[900], *slash;
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", gRoot, rel);
    snprintf(dir, sizeof dir, "mkdir -p '%s'", path);
    slash = strrchr(dir, '/');
    *slash = '\'';
    slash[1] = 0;
    if (system(dir)) {}
    f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static void modJson(const char *mod) {
    char rel[200], text[200];
    snprintf(rel, sizeof rel, "mods/%s/mod.json", mod);
    snprintf(text, sizeof text, "{\"format\":\"mod-v1\",\"name\":\"%s\",\"version\":\"1.0\",\"kind\":\"content\"}", mod);
    putFile(rel, text);
}

/* the fake fighters file: partners 3 and 4 and enemy 206 (only the ids matter here) */
#define ROW 70
static unsigned char gTable[ROW * 2 + 8];
static unsigned char gFighters[1024];

static void put16(unsigned char *p, int v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

static void buildFiles(void) {
    int i;

    memset(gTable, 0, sizeof gTable);
    put16(gTable, 206);
    memset(gFighters, 0, sizeof gFighters);
    put16(gFighters + 4, 16);
    put16(gFighters + 8, 64);
    put16(gFighters + 12, 64 + 2 * 0xC4);
    for (i = 0; i < 3; i++) {
        static const int ids[3] = {3, 4, 206};
        put16(gFighters + 16 + 4 * i, ids[i]);
        gFighters[16 + 4 * i + 2] = (unsigned char)(i < 2 ? i : 0);
        gFighters[16 + 4 * i + 3] = (unsigned char)(i < 2 ? 5 : 0x3A);
    }
}

/* script 12 is missing from the effects archive of Digimon 6 (row 3) */
static int probe(int digimon, int slot) {
    return !(digimon == 6 && slot == 12);
}

static void buildTables(void) {
    int i;

    memset(TECHS_CARD, 0, sizeof TECHS_CARD);
    for (i = 0; i < 443; i++) {
        TECHS_CARD[i].mp = (u16)(i + 1);
        TECHS_CARD[i].script = (u8)(i % 18); /* technique n plays script (n - 1) % 18: technique 13 plays 12 */
    }
    memset(DIGIMON_DATA_CARD, 0, sizeof DIGIMON_DATA_CARD);
    for (i = 0; i < 55; i++) {
        DIGIMON_DATA_CARD[i].id = (u16)(i < 52 ? 3 + i : 468 + (i - 52));
        DIGIMON_DATA_CARD[i].nameId = (u8)(i + 1);
        DIGIMON_DATA_CARD[i].hp = 10;
        DIGIMON_DATA_CARD[i].pairPartner = 9; /* every form pairs with row 8 (reference 9) by the game's own rule ... */
        DIGIMON_DATA_CARD[i].pairTech = 7;    /* ... with technique 7 */
    }
    DIGIMON_DATA_CARD[8].pairPartner = 0;     /* row 8 itself has none: reference 9 is the partner of everybody else */
    DIGIMON_DATA_CARD[8].pairTech = 0;
    pcDigimonLinksInit();
}

static int loadAll(void) {
    char root[700];
    snprintf(root, sizeof root, "%s/mods", gRoot);
    modsInit(root, NULL);
    itemExtLoad();
    techExtSetFighterProbe(probe);
    techExtLoad();
    digimonExtSetEnemyTable(gTable, sizeof gTable);
    digimonExtSetFighters(gFighters, sizeof gFighters);
    return digimonExtLoad();
}

static void unloadAll(void) {
    digimonExtReset();
    techExtReset();
    itemExtReset();
}

static void wipe(void) {
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s/mods'", gRoot);
    if (system(cmd)) {}
}

static const DigimonData *row(int r) { return pcDigimonRef(r); }

static void testNoMods(void) {
    int tech = -1, dig = -1;

    buildTables();
    buildFiles();
    wipe();
    loadAll();
    CHECK(dnaExtCount() == 0);
    CHECK(!dnaExtFind(1, 2, &tech, &dig));
    /* the game's own rule, untouched: a form pairs with its pairPartner only, with the technique of its row */
    CHECK(pcDigimonPairTech(row(0), 9) == 7);
    CHECK(pcDigimonPairTech(row(0), 2) == 0);
    CHECK(pcDigimonPairTech(row(8), 1) == 0);
    unloadAll();
}

/* A record swaps ONE form of an original pair for another form (W34e). In the fake table every original form pairs with row 8 (reference 9, fighter 11), which has no pair of its own:
   the forms that stay are the ones with a pairPartner (fighters 3.., rows 0..), the new form is a mod's (or the original form no pair has: fighter 11). */
static const char kFormFiles[] = "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Fire\"}}";

static void testRecords(void) {
    const char *log;
    DnaExtInfo info;
    int tech = -1, dig = -1;

    buildTables();
    wipe();
    modJson("dn");
    putFile("mods/dn/digimon/fire/digimon.json", kFormFiles);
    putFile("mods/dn/digimon/water/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/4\",\"title\":{\"eng\":\"Water\"}}");
    putFile("mods/dn/content/techs.json", "{\"format\":\"techs-v1\",\"new\":{\"blaze\":{\"base\":13,\"name\":{\"eng\":\"Blaze\"}}}}");
    putFile("mods/dn/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{"
            "\"fusion\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/4\",\"tech\":\"dn:blaze\",\"digimon\":\"dw3:digimon/5\"},"
            "\"order\":{\"a\":\"dw3:digimon/10\",\"b\":\"dn:fire\",\"tech\":\"dw3:tech/31\"},"
            "\"framed\":{\"a\":\"dn:water\",\"b\":\"dw3:digimon/4\",\"tech\":\"dn:blaze\",\"framing\":{\"up\":10,\"back\":-20}},"
            "\"nameless\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/5\"},"
            "\"both-original\":{\"a\":\"dw3:digimon/3\",\"b\":\"dw3:digimon/4\",\"tech\":\"dw3:tech/13\"},"
            "\"neither\":{\"a\":\"dn:fire\",\"b\":\"dn:water\",\"tech\":\"dw3:tech/13\"},"
            "\"bad-a\":{\"a\":\"dw3:digimon/206\",\"b\":\"dw3:digimon/4\",\"tech\":\"dw3:tech/13\"},"
            "\"ghost-b\":{\"a\":\"dn:fire\",\"b\":\"nope:nobody\",\"tech\":\"dw3:tech/13\"},"
            "\"same\":{\"a\":\"dw3:digimon/3\",\"b\":\"dw3:digimon/3\",\"tech\":\"dw3:tech/13\"},"
            "\"wrong-script\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/7\",\"tech\":\"dw3:tech/14\"},"
            "\"no-tech\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/7\",\"tech\":\"nope:none\"},"
            "\"no-digimon\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/7\",\"tech\":\"dw3:tech/13\",\"digimon\":\"dw3:digimon/9999\"},"
            "\"no-script-slot\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/6\",\"tech\":\"dw3:tech/13\"},"
            "\"framing-range\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/8\",\"tech\":\"dw3:tech/13\",\"framing\":{\"up\":101}},"
            "\"framing-type\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/9\",\"tech\":\"dw3:tech/13\",\"framing\":\"high\"},"
            "\"Bad Key\":{\"a\":\"dn:fire\",\"b\":\"dw3:digimon/12\",\"tech\":\"dw3:tech/13\"}}}");
    logBegin();
    loadAll();
    log = logEnd();

    CHECK(dnaExtCount() == 3);
    CHECK(pcDigimonRowCount() == 57); /* fire is reference 56, water 57 */
    /* symmetric: either form active, the other one coming in; the original form's reference is 2 (fighter 4) and 8 (fighter 10) */
    CHECK(dnaExtFind(56, 2, &tech, &dig) && tech == techExtIdOf("dn:blaze") && dig == 5);
    tech = dig = -1;
    CHECK(dnaExtFind(2, 56, &tech, &dig) && tech == techExtIdOf("dn:blaze") && dig == 5);
    CHECK(pcDigimonPairTech(row(55), 2) == techExtIdOf("dn:blaze") && pcDigimonPairTech(row(1), 56) == techExtIdOf("dn:blaze"));
    CHECK(pcDigimonPairTech(row(55), 3) == 0 && pcDigimonPairTech(row(2), 56) == 0);
    /* the pair the game's own rule gives stays where no record covers it */
    CHECK(pcDigimonPairTech(row(0), 9) == 7 && pcDigimonPairTech(row(1), 9) == 7);
    /* the record is of the form that stays and the one that takes its original partner's place; the order in the file does not matter */
    CHECK(dnaExtAt(0, &info) && strcmp(info.name, "dn:fusion") == 0 && info.mod == 56 && info.keep == 2 && info.taken == 9 && !info.up && !info.back);
    CHECK(dnaExtAt(1, &info) && strcmp(info.name, "dn:order") == 0 && info.mod == 56 && info.keep == 8 && info.taken == 9 && info.tech == 31);
    CHECK(dnaExtAt(2, &info) && strcmp(info.name, "dn:framed") == 0 && info.mod == 57 && info.keep == 2 && info.up == 10 && info.back == -20);
    /* the result is the original pair's own when the record names none (no disc here: unknown, 0) */
    CHECK(dnaExtFind(56, 8, &tech, &dig) && tech == 31 && dig == 0);
    /* refusals, each in words and with the file */
    CHECK(strstr(log, "pair \"nameless\" rejected: \"a\", \"b\" and \"tech\" are all needed") != NULL);
    CHECK(strstr(log, "pair \"both-original\" rejected") != NULL && strstr(log, "both belong to the game's own pairs") != NULL);
    CHECK(strstr(log, "pair \"neither\" rejected: neither \"dn:fire\" nor \"dn:water\" is a form of the game's own DNA pairs") != NULL);
    CHECK(strstr(log, "pair \"bad-a\" rejected: \"a\" (\"dw3:digimon/206\") is not a partner form") != NULL);
    CHECK(strstr(log, "pair \"ghost-b\" rejected: \"b\" (\"nope:nobody\") is not a partner form") != NULL);
    CHECK(strstr(log, "pair \"same\" rejected: \"a\" and \"b\" are the same form") != NULL);
    CHECK(strstr(log, "pair \"wrong-script\" rejected: technique \"dw3:tech/14\" plays script 13, not 12") != NULL);
    CHECK(strstr(log, "pair \"no-tech\" rejected: \"tech\" (\"nope:none\") is not a technique") != NULL);
    CHECK(strstr(log, "pair \"no-digimon\" rejected: \"digimon\" (\"dw3:digimon/9999\") is not a Digimon") != NULL);
    CHECK(strstr(log, "pair \"no-script-slot\" rejected: neither") != NULL); /* an original form with no script 12 is not a form of a pair: its animation cannot play */
    CHECK(strstr(log, "pair \"framing-range\" rejected: \"framing\" is {\"up\": n, \"back\": n}") != NULL);
    CHECK(strstr(log, "pair \"framing-type\" rejected: \"framing\" is {\"up\": n, \"back\": n}") != NULL);
    CHECK(strstr(log, "pair \"Bad Key\" rejected: a key is 1-48 characters") != NULL);
    CHECK(strstr(log, "dna.json") != NULL);
    unloadAll();
    CHECK(dnaExtCount() == 0 && pcDigimonPairTech(row(0), 2) == 0); /* the reset forgets the records */
}

static void testFiles(void) {
    const char *log;

    buildTables();
    wipe();
    modJson("f1");
    modJson("f2");
    modJson("f3");
    putFile("mods/f1/content/dna.json", "not json");
    putFile("mods/f2/content/dna.json", "{\"format\":\"dna-v0\",\"pairs\":{}}");
    putFile("mods/f3/content/dna.json", "{\"format\":\"dna-v1\",\"pairs\":[1]}");
    logBegin();
    loadAll();
    log = logEnd();
    CHECK(dnaExtCount() == 0);
    CHECK(strstr(log, "f1/content/dna.json rejected: not valid JSON") != NULL);
    CHECK(strstr(log, "f2/content/dna.json rejected: \"format\" must be \"dna-v1\"") != NULL);
    CHECK(strstr(log, "f3/content/dna.json rejected: \"pairs\" must be an object of records") != NULL);
    unloadAll();
}

static void testOverride(void) {
    int tech = -1, dig = -1;
    DnaExtInfo info;

    buildTables();
    wipe();
    modJson("aa");
    modJson("bb");
    putFile("mods/aa/digimon/fire/digimon.json", kFormFiles);
    putFile("mods/aa/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{\"p\":{\"a\":\"aa:fire\",\"b\":\"dw3:digimon/4\",\"tech\":\"dw3:tech/13\",\"digimon\":\"dw3:digimon/5\"}}}");
    putFile("mods/bb/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{\"q\":{\"a\":\"dw3:digimon/4\",\"b\":\"aa:fire\",\"tech\":\"dw3:tech/31\",\"digimon\":\"dw3:digimon/7\"}}}");
    loadAll();
    /* the later mod wins for the same two forms, whichever order they are written in; the earlier record is gone */
    CHECK(dnaExtCount() == 1);
    CHECK(dnaExtFind(56, 2, &tech, &dig) && tech == 31 && dig == 7);
    CHECK(dnaExtAt(0, &info) && strcmp(info.name, "bb:q") == 0 && info.replaces);
    unloadAll();
}

static void testModForm(void) {
    const char *log;
    int tech = -1, dig = -1, rowRef;
    DnaExtPair pairs[8];
    int n, i;

    buildTables();
    wipe();
    modJson("mf");
    putFile("mods/mf/digimon/fire/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Fire\"}}");
    putFile("mods/mf/content/techs.json", "{\"format\":\"techs-v1\",\"new\":{\"blaze\":{\"base\":13,\"name\":{\"eng\":\"Blaze\"}},\"plain\":{\"base\":8,\"name\":{\"eng\":\"Plain\"}}}}");
    putFile("mods/mf/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{"
            "\"fire-dna\":{\"a\":\"mf:fire\",\"b\":\"dw3:digimon/10\",\"tech\":\"mf:blaze\",\"digimon\":\"mf:fire\"},"
            "\"bad-tech\":{\"a\":\"mf:fire\",\"b\":\"dw3:digimon/12\",\"tech\":\"mf:plain\",\"digimon\":\"dw3:digimon/5\"}}}");
    logBegin();
    loadAll();
    log = logEnd();
    rowRef = (int)digimonExtRowRef("mf:fire");
    CHECK(rowRef == 56 && pcDigimonRowCount() == 56);
    CHECK(dnaExtCount() == 1);
    CHECK(dnaExtFind(rowRef, 8, &tech, &dig) && tech == techExtIdOf("mf:blaze") && dig == digimonExtNewId("mf:fire") && dig >= 471);
    CHECK(pcDigimonPairTech(row(55), 8) == tech && pcDigimonPairTech(row(7), rowRef) == tech);
    CHECK(strstr(log, "pair \"bad-tech\" rejected: technique \"mf:plain\" plays script") != NULL);
    /* the pairs of the new form: it inherited its base's own pair (reference 9) and has the record's */
    n = dnaExtPairsOf(rowRef, pairs, 8);
    CHECK(n == 2);
    for (i = 0; i < n; i++) {
        if (pairs[i].original) CHECK(pairs[i].other == 9 && pairs[i].tech == 7 && !pairs[i].replaced && pairs[i].record[0] == '\0');
        else CHECK(pairs[i].other == 8 && pairs[i].tech == tech && strcmp(pairs[i].record, "mf:fire-dna") == 0 && pairs[i].digimon == dig);
    }
    for (i = 0; i < n; i++) {
        if (!pairs[i].original) CHECK(strcmp(pairs[i].otherName, "dw3:digimon/10") == 0 && strcmp(pairs[i].techName, "mf:blaze") == 0 && strcmp(pairs[i].digimonName, "mf:fire") == 0 && pairs[i].mp == PC_TECH(tech - 1).mp);
        else CHECK(strcmp(pairs[i].techName, "dw3:tech/7") == 0 && pairs[i].digimonName[0] == '\0'); /* no disc reader: the game's own Digimon is unknown */
    }
    {
        char names[5][96];

        CHECK(dnaExtBlastNames(rowRef, names) && names[0][0] == '\0'); /* the fake rows have no blast forms */
        CHECK(!dnaExtBlastNames(9999, names));
        CHECK(dnaExtFormName(rowRef, names[0], 96) && strcmp(names[0], "mf:fire") == 0 && dnaExtFormName(3, names[0], 96) && strcmp(names[0], "dw3:digimon/5") == 0);
    }
    /* the Studio's check, with the loader's words */
    {
        char why[300];

        CHECK(dnaExtCheck("mf:fire", "dw3:digimon/10", "mf:blaze", "dw3:digimon/5", 0, 0, why, sizeof why));
        CHECK(!dnaExtCheck("mf:fire", "mf:fire", "mf:blaze", "dw3:digimon/5", 0, 0, why, sizeof why) && strstr(why, "same form") != NULL);
        CHECK(!dnaExtCheck("mf:fire", "dw3:digimon/10", "mf:plain", "dw3:digimon/5", 0, 0, why, sizeof why) && strstr(why, "not 12") != NULL);
    }
    /* the battle state script 12 reads: the picked pair puts the incoming form in slot 1 and the record's Digimon in slot 2, once */
    pcDnaBegin(row(55), row(7));
    CHECK(pcDnaScriptFighter(1, 260) == (int)row(7)->id);
    CHECK(pcDnaScriptFighter(1, 260) == (int)row(7)->id); /* idempotent: the command runs again while the model's file loads */
    CHECK(pcDnaScriptFighter(2, 254) == dig);
    CHECK(pcDnaScriptFighter(3, 99) == 99);
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    CHECK(pcDnaScriptFighter(1, 260) == 260 && pcDnaScriptFighter(2, 254) == 254); /* done: the game's script again */
    /* a pair with no record leaves the script alone */
    pcDnaBegin(row(0), row(8));
    CHECK(pcDnaScriptFighter(1, 260) == 260 && pcDnaScriptFighter(2, 254) == 254);
    unloadAll();
}

/* The scene is the original pair's own script 12 (W34e). A fake disc: fighter 3's effects archive (file 7) brings out fighter 5, fighter 4's (file 8) fighter 6; fighters 3 and 4 are a pair
   of each other. The motions are checked: the new form's (caster) and the Digimon that comes out. */
static void put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }

static unsigned char *fakeDisc(int file, size_t *len) {
    unsigned char *d;
    int out;

    if (file != 7 && file != 8) return NULL;
    out = file == 7 ? 5 : 6;
    d = calloc(1, 512);
    put32(d, 4);                   /* entry 0: the archive starts at 4 */
    put32(d + 4, 72);              /* its first slot's offset: the table of 18 slots ends here */
    put32(d + 4 + 4 * 12, 72);     /* slot 12: the script right after the table */
    put16(d + 4 + 72, 2); put16(d + 4 + 74, 6); put16(d + 4 + 76, 2); put16(d + 4 + 78, file == 7 ? 4 : 3);
    put16(d + 4 + 80, 2); put16(d + 4 + 82, 6); put16(d + 4 + 84, 3); put16(d + 4 + 86, out);
    *len = 512;
    return d;
}

/* digimon 11 has no motion 38 (a caster that cannot play the scene), digimon 12 no motion 56 (a result that cannot) */
static int motionProbe(int digimon, int slot) {
    return !(digimon == 11 && slot == 38) && !(digimon == 12 && slot == 56);
}

static void testScene(void) {
    char why[500];
    DnaExtInfo info;
    int tech = -1, dig = -1, pos[3] = {100, -200, 300}, eye[3] = {0, 7168, -23040};

    buildTables();
    DIGIMON_DATA_CARD[0].pairPartner = 2; /* fighter 3 and fighter 4 are a pair of each other: their archives are the two scenes */
    DIGIMON_DATA_CARD[1].pairPartner = 1;
    pcDigimonLinksInit();
    buildFiles();
    put32(gFighters + 64 + 8, 7u << 16);          /* fighter 3 (partner row 0): effects file 7 entry 0 */
    put32(gFighters + 64 + 0xC4 + 8, 8u << 16);   /* fighter 4 (partner row 1): effects file 8 */
    wipe();
    modJson("sc");
    putFile("mods/sc/digimon/fire/digimon.json", kFormFiles);
    putFile("mods/sc/content/techs.json", "{\"format\":\"techs-v1\",\"new\":{\"blaze\":{\"base\":13,\"name\":{\"eng\":\"Blaze\"}}}}");
    putFile("mods/sc/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{"
            "\"with-3\":{\"a\":\"sc:fire\",\"b\":\"dw3:digimon/3\",\"tech\":\"sc:blaze\"},"
            "\"with-4\":{\"a\":\"dw3:digimon/4\",\"b\":\"sc:fire\",\"tech\":\"sc:blaze\",\"digimon\":\"dw3:digimon/9\",\"framing\":{\"up\":5}},"
            "\"is-the-pair\":{\"a\":\"dw3:digimon/3\",\"b\":\"dw3:digimon/4\",\"tech\":\"sc:blaze\"},"
            "\"no-56\":{\"a\":\"sc:fire\",\"b\":\"dw3:digimon/3\",\"tech\":\"sc:blaze\",\"digimon\":\"dw3:digimon/12\"},"
            "\"no-38\":{\"a\":\"dw3:digimon/11\",\"b\":\"dw3:digimon/3\",\"tech\":\"sc:blaze\"}}}");
    digimonExtSetDiscReader(fakeDisc);
    techExtSetMotionProbe(motionProbe);
    logBegin();
    loadAll();
    {
        const char *log = logEnd();

        CHECK(dnaExtCount() == 2);
        CHECK(strstr(log, "pair \"is-the-pair\" rejected") != NULL && strstr(log, "are a pair of the game already") != NULL);
        CHECK(strstr(log, "pair \"no-56\" rejected") != NULL && strstr(log, "no motion 56") != NULL);
        CHECK(strstr(log, "pair \"no-38\" rejected") != NULL && strstr(log, "no motion 38") != NULL);
    }
    /* the result is the original pair's own: what the scene of the form that stays brings out (fighter 3's: 5, fighter 4's: 6), unless the record names one */
    CHECK(dnaExtFind(56, 1, &tech, &dig) && dig == 5);
    CHECK(dnaExtFind(56, 2, &tech, &dig) && dig == 9);
    CHECK(dnaExtAt(0, &info) && info.mod == 56 && info.keep == 1 && info.taken == 2);
    CHECK(dnaExtAt(1, &info) && info.mod == 56 && info.keep == 2 && info.taken == 1 && info.up == 5);
    /* the battle state. The form that stays is active: its own script (file 7), the new form is the incoming one (slot 1); the new form active: the script of the form it replaces (file 8, slot 0) */
    pcDnaBegin(row(0), row(55));
    CHECK(pcDnaSceneEffects(0x00050000u) == (7u << 16));
    CHECK(pcDnaScriptFighter(1, 260) == (int)row(55)->id && pcDnaScriptFighter(2, 254) == 5); /* the result is the pair's own */
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    CHECK(pcDnaSceneEffects(0x00050000u) == 0x00050000u); /* the scene is over: the caster's own archive again */
    pcDnaBegin(row(55), row(0));
    CHECK(pcDnaSceneEffects(0x00050000u) == (8u << 16));
    CHECK(pcDnaScriptFighter(1, 260) == (int)row(0)->id); /* the original form is the incoming one: it keeps its slot and role */
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    pcDnaBegin(row(1), row(55)); /* a record that names its result (9) */
    CHECK(pcDnaSceneEffects(0x00050000u) == (8u << 16) && pcDnaScriptFighter(2, 254) == 9);
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    /* only the new form's slot is placed: slot 1 here (the original form is active, caster, slot 0), the result (slot 2) and the original caster are never touched */
    pcDnaBegin(row(0), row(55));
    pcDnaCameraEye(eye[0], eye[1], eye[2]);
    modelSizeSet((int)row(55)->id, 3000, -1500);
    CHECK(pcDnaPlace(0, 3, pos) == 0 && pos[0] == 100 && pos[1] == -200 && pos[2] == 300);
    CHECK(pcDnaPlace(2, (int)row(55)->id, pos) == 0 && pos[0] == 100 && pos[1] == -200 && pos[2] == 300);
    CHECK(pcDnaPlace(1, (int)row(55)->id, pos) == 0 && pos[0] == 100 && pos[1] == -200 && pos[2] == 300); /* no framing, and fighter 4's box is not in the table: nothing to line up */
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    pcDnaBegin(row(1), row(55)); /* with-4: framing up 5: the new form is slot 1; a model of 3000 goes up 150 */
    pcDnaCameraEye(eye[0], eye[1], eye[2]);
    CHECK(pcDnaPlace(0, 4, pos) == 0 && pos[1] == -200);
    CHECK(pcDnaPlace(1, (int)row(55)->id, pos) == 1 && pos[0] == 100 && pos[1] == -350 && pos[2] == 300);
    pcDnaModelAdded(1);
    pcDnaModelAdded(2);
    /* the Studio's check: the same words */
    CHECK(dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "", 0, 0, why, sizeof why));
    CHECK(dnaExtCheck("dw3:digimon/3", "sc:fire", "sc:blaze", NULL, 100, 100, why, sizeof why));
    CHECK(!dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "dw3:digimon/12", 0, 0, why, sizeof why) && strstr(why, "motion 56") != NULL);
    CHECK(!dnaExtCheck("dw3:digimon/3", "dw3:digimon/4", "sc:blaze", "", 0, 0, why, sizeof why) && strstr(why, "pair of the game already") != NULL);
    CHECK(!dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "", 0, 301, why, sizeof why) && strstr(why, "framing") != NULL);
    CHECK(!dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "", 0, -51, why, sizeof why) && dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "", 0, 300, why, sizeof why) && dnaExtCheck("sc:fire", "dw3:digimon/3", "sc:blaze", "", -100, -50, why, sizeof why));
    {
        DnaExtScene sc[16];

        CHECK(dnaExtScenes(sc, 16) >= 1);
    }
    digimonExtSetDiscReader(NULL);
    techExtSetMotionProbe(NULL);
    unloadAll();
}

/* W34g: a record swaps a form for another of the SAME stage. An original row's stage is its place in DIGIMON_DATA (9-18 champions, 19-30 ultimates, 33-52 megas); a form of a mod has
   the stage of its own-line Lv. in a partner.json (5 champion, 20 ultimate, 40 mega). Here every original form pairs with row 9 (a champion), so the forms that stay take its place. */
static void testStages(void) {
    const char *log;
    int tech = -1, dig = -1;

    buildTables();
    wipe();
    modJson("sg");
    putFile("mods/sg/digimon/ember/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Ember\"}}");
    putFile("mods/sg/digimon/blaze/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Blaze\"}}");
    putFile("mods/sg/digimon/glow/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Glow\"}}");
    putFile("mods/sg/digimon/lone/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"base\":\"dw3:digimon/3\",\"title\":{\"eng\":\"Lone\"}}");
    putFile("mods/sg/partners/hero/partner.json",
            "{\"format\":\"partners-partner-v1\",\"name\":\"hero\",\"base\":\"dw3:partner/3\",\"firstForm\":\"sg:glow\",\"evolution\":["
            "{\"digimon\":\"sg:ember\",\"stat\":\"level\",\"value\":5},"
            "{\"digimon\":\"sg:blaze\",\"stat\":7,\"value\":20},"
            "{\"digimon\":\"sg:glow\",\"stat\":\"level\",\"value\":40},"
            "{\"digimon\":\"sg:lone\",\"needs\":[{\"digimon\":\"sg:ember\",\"level\":10}],\"stat\":\"level\",\"value\":40}]}");
    putFile("mods/sg/content/techs.json", "{\"format\":\"techs-v1\",\"new\":{\"zap\":{\"base\":13,\"name\":{\"eng\":\"Zap\"}}}}");
    putFile("mods/sg/content/dna.json",
            "{\"format\":\"dna-v1\",\"pairs\":{"
            "\"same-stage\":{\"a\":\"sg:ember\",\"b\":\"dw3:digimon/4\",\"tech\":\"sg:zap\"},"
            "\"ultimate-for-champion\":{\"a\":\"sg:blaze\",\"b\":\"dw3:digimon/5\",\"tech\":\"sg:zap\"},"
            "\"mega-for-champion\":{\"a\":\"sg:glow\",\"b\":\"dw3:digimon/8\",\"tech\":\"sg:zap\"},"
            "\"no-stage\":{\"a\":\"sg:lone\",\"b\":\"dw3:digimon/7\",\"tech\":\"sg:zap\"}}}");
    logBegin();
    loadAll();
    log = logEnd();
    /* the stage of every kind of form */
    CHECK(dnaExtStage(9) == DNA_CHAMPION && dnaExtStage(18) == DNA_CHAMPION && dnaExtStage(31) == DNA_CHAMPION);
    CHECK(dnaExtStage(19) == DNA_ULTIMATE && dnaExtStage(30) == DNA_ULTIMATE && dnaExtStage(32) == DNA_ULTIMATE);
    CHECK(dnaExtStage(33) == DNA_MEGA && dnaExtStage(52) == DNA_MEGA);
    CHECK(dnaExtStage(2) == 0 && dnaExtStage(53) == 0 && dnaExtStage(0) == 0);
    CHECK(dnaExtStage((int)digimonExtRowRef("sg:ember")) == DNA_CHAMPION && dnaExtStage((int)digimonExtRowRef("sg:blaze")) == DNA_ULTIMATE);
    CHECK(dnaExtStage((int)digimonExtRowRef("sg:glow")) == DNA_MEGA && dnaExtStage((int)digimonExtRowRef("sg:lone")) == 0); /* an entry with "needs" gives no Lv. */
    /* the champion takes the place of a champion; the ultimate and the mega are refused, in words; the form with no stage is let through */
    CHECK(dnaExtFind((int)digimonExtRowRef("sg:ember"), 2, &tech, &dig));
    CHECK(!dnaExtFind((int)digimonExtRowRef("sg:blaze"), 3, &tech, &dig) && !dnaExtFind((int)digimonExtRowRef("sg:glow"), 4, &tech, &dig));
    CHECK(strstr(log, "pair \"ultimate-for-champion\" rejected: the new form must be the same stage as the form it replaces (\"sg:blaze\" is Ultimate, \"dw3:digimon/11\" is Champion)") != NULL);
    CHECK(strstr(log, "pair \"mega-for-champion\" rejected: the new form must be the same stage as the form it replaces (\"sg:glow\" is Mega, \"dw3:digimon/11\" is Champion)") != NULL);
    CHECK(strstr(log, "pair \"same-stage\" rejected") == NULL && strstr(log, "pair \"no-stage\" rejected") == NULL);
    CHECK(dnaExtCount() == 2);
    unloadAll();
}

/* W34e: the new model keeps its size; it is only moved so the top of its box lands where the top of the box it replaces was, plus the modder's framing */
static void testPlace(void) {
    const int eye[3] = {0, 7168, -23040};
    int pos[3] = {2150, 10035, -21504}, orig[3] = {2150, 10035, -21504}, i;

    /* the scene's own boxes (what the 11 cameras were written for), measured the same way as a mod's model: height and the y of the middle (the origin is at the feet) */
    CHECK(dnaExtSceneSize(259) == 2941 && dnaExtSceneCentre(259) == -1435);
    CHECK(dnaExtSceneSize(260) == 3027);
    CHECK(dnaExtSceneSize(368) == 4016 && dnaExtSceneSize(56) == 1024);
    CHECK(dnaExtSceneSize(474) == 0 && dnaExtSceneCentre(474) == 0); /* a mod's model is measured in the battle, not listed */
    /* a model 1.5 times as tall with its origin at its feet is placed 1.5 times as far from the eye (its head is framed as the original's was); it is never scaled */
    CHECK(dnaExtPlace(eye, pos, 4500, -2250, 3000, -1500, 0, 0) == 1);
    CHECK(pos[0] == 3225 && pos[1] == 11469 && pos[2] == -20736);
    /* a shorter model stays at the original's depth (x and z do not move), only y changes so the heads meet */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 2000, -1000, 3000, -1500, 0, 0) == 1 && pos[0] == orig[0] && pos[2] == orig[2] && pos[1] == orig[1] + (-1500 - 1500) - (-1000 - 1000));
    /* the ratio is at most 2 */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 30000, -15000, 1000, -500, 0, 0) == 1 && pos[0] == 4300 && pos[2] == -19968);
    /* the same box: nothing moves; an unknown height: nothing moves */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 3000, -1500, 0, 0) == 0 && pos[0] == orig[0] && pos[1] == orig[1] && pos[2] == orig[2]);
    CHECK(dnaExtPlace(eye, pos, 0, 0, 3000, -1500, 0, 0) == 0 && pos[1] == orig[1]);
    /* the same height but the origin not at the feet (the middle 1000 lower than the original's): the model moves up by 1000 so the tops meet; x and z stay */
    CHECK(dnaExtPlace(eye, pos, 3000, -500, 3000, -1500, 0, 0) == 1 && pos[0] == orig[0] && pos[1] == orig[1] - 1000 && pos[2] == orig[2]);
    /* the framing: up raises by a percent of the model's height (y points down); back moves it that percent farther from the eye along the line from the eye (its top stays on that line) */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 3000, -1500, 10, 0) == 1 && pos[0] == orig[0] && pos[1] == orig[1] - 300 && pos[2] == orig[2]);
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 3000, -1500, 0, 20) == 1);
    CHECK(pos[2] > orig[2] && pos[0] > orig[0]); /* the model is at +x and +z of the eye: farther is more of both */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 3000, -1500, 0, -20) == 1 && pos[2] < orig[2] && pos[0] < orig[0]);
    /* an unknown box of the replaced model (s 0): only the framing applies; a halfword limit */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 0, 0, 10, 0) == 1 && pos[1] == orig[1] - 300);
    pos[0] = 32767;
    CHECK(dnaExtPlace(eye, pos, 3000, -1500, 3000, -1500, 0, 100) == 1 && pos[0] == 32767);
    /* the game's own pairs (no mod record picked: the flag is off): the move is untouched and never waits for a measure */
    for (i = 0; i < 3; i++) pos[i] = orig[i];
    pcDnaBegin(row(0), row(8)); /* a pair with no record (or none at all): the placement is off */
    pcDnaCameraEye(eye[0], eye[1], eye[2]);
    CHECK(pcDnaPlace(0, 259, pos) == 0 && pos[0] == orig[0] && pos[1] == orig[1] && pos[2] == orig[2]);
    CHECK(pcDnaPlace(1, 474, pos) == 0 && pos[0] == orig[0]);
}

int main(void) {
    const char *tmp = getenv("TMPDIR");
    char cmd[700];

    snprintf(gRoot, sizeof gRoot, "%s/dnatest.%d", tmp != NULL && tmp[0] != '\0' ? tmp : "/tmp", (int)getpid());
    snprintf(gLogPath, sizeof gLogPath, "%s/dnatest.log", gRoot);
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/mods'", gRoot);
    if (system(cmd)) return 2;
    testNoMods();
    testRecords();
    testFiles();
    testOverride();
    testModForm();
    testStages();
    testScene();
    testPlace();
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", gRoot);
    if (system(cmd)) {}
    if (failures == 0) printf("dnatest: ok\n");
    return failures ? 1 : 0;
}
