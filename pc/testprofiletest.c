/* test-profile-v1 parser (shim/test_profile.c, S13): no game, names resolved by fakes. */
#include "shim/test_profile.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            failures++;                                                     \
        }                                                                   \
    } while (0)

static int fakePartner(const char *n) {
    if (!strcmp(n, "dw3:partner/0")) return 0;
    if (!strcmp(n, "dw3:partner/3")) return 3;
    if (!strcmp(n, "zeta:bee")) return 9;
    return -1;
}
static int fakeItem(const char *n) {
    if (!strcmp(n, "dw3:item/5")) return 5;
    if (!strcmp(n, "dw3:item/4")) return 4;
    if (!strcmp(n, "zeta:gem")) return 404;
    return -1;
}
static int fakeForm(const char *n) {
    if (!strcmp(n, "dw3:digimon/12")) return 12;
    return -1;
}
static int stat5;
static int fakeStat(int stat, void *ctx) {
    (void)ctx;
    return stat == 5 ? stat5 : stat == 7 ? 25 : 0; /* the partner's stat 5 is `stat5`, its level 25 */
}
/* a partner that holds form `first` at level 1 */
static int plan1(const TpEvolution *list, int n, int first, int level, int (*statOf)(int, void *), void *ctx, int target, TpUnlocked *out, int cap) {
    memset(out, 0, sizeof *out);
    out[0].id = first;
    out[0].level = 1;
    return tpPlanForms(list, n, 1, level, statOf, ctx, target, out, cap);
}
static const TpHost HOST = {fakePartner, fakeItem, fakeForm};

static int parse(const char *text, TestProfile *out) {
    char err[200];

    return tpParse((const uint8_t *)text, strlen(text), &HOST, out, err, sizeof err);
}

int main(void) {
    TestProfile p;
    char err[200];

    /* a valid file: every member */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"about\":\"x\",\"party\":[{\"partner\":\"dw3:partner/0\",\"form\":\"dw3:digimon/12\",\"level\":20},"
                "{\"partner\":\"zeta:bee\",\"level\":10}],\"items\":{\"dw3:item/5\":1,\"zeta:gem\":7},\"money\":5000,\"progress\":12,"
                "\"flags\":[\"0x0010\",\"0x2A05\"],\"modVars\":{\"betamon-pack:quest\":1}}", &p) == 0);
    CHECK(p.nParty == 2 && p.party[0].partner == 0 && p.party[0].form == 12 && p.party[0].level == 20);
    CHECK(p.party[1].partner == 9 && p.party[1].form == -1 && p.party[1].level == 10);
    CHECK(p.nItems == 2 && p.items[0].id == 5 && p.items[0].count == 1 && p.items[1].id == 404 && p.items[1].count == 7);
    CHECK(p.money == 5000 && p.progress == 12 && p.nFlags == 2 && p.flags[0] == 0x0010 && p.flags[1] == 0x2A05);
    CHECK(p.nVars == 1 && !strcmp(p.vars[0].name, "betamon-pack:quest") && p.vars[0].value == 1);

    /* nothing but the format: every member is optional */
    CHECK(parse("{\"format\":\"test-profile-v1\"}", &p) == 0);
    CHECK(p.nParty == 0 && p.nItems == 0 && p.money == -1 && p.progress == -1 && p.nFlags == 0 && p.nVars == 0);

    /* an unknown member is skipped, the rest applies */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"mystery\":1,\"money\":7}", &p) == 0 && p.money == 7);

    /* a bad level skips that member only */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"party\":[{\"partner\":\"dw3:partner/0\",\"level\":100},"
                "{\"partner\":\"dw3:partner/3\",\"level\":5}]}", &p) == 0);
    CHECK(p.nParty == 1 && p.party[0].partner == 3 && p.party[0].level == 5);
    CHECK(parse("{\"format\":\"test-profile-v1\",\"party\":[{\"partner\":\"dw3:partner/0\",\"level\":2.5},{\"partner\":\"nope:x\",\"level\":4}]}", &p) == 0 &&
          p.nParty == 0);

    /* a bad item name or count skips that item only; an unknown form keeps the partner's form */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"items\":{\"dw3:item/9999\":1,\"dw3:item/5\":3,\"dw3:item/4\":0},"
                "\"party\":[{\"partner\":\"dw3:partner/0\",\"form\":\"dw3:digimon/999\",\"level\":3}]}", &p) == 0);
    CHECK(p.nItems == 1 && p.items[0].id == 5 && p.items[0].count == 3);
    CHECK(p.nParty == 1 && p.party[0].form == -1);

    /* range and type errors of the scalar members, a bad flag, a bad variable name */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"money\":-1,\"progress\":\"x\",\"flags\":[\"0x0010\",\"10\",\"0x5000\"],"
                "\"modVars\":{\"noprefix\":1,\"a:b\":1.5,\"a:c\":2}}", &p) == 0);
    CHECK(p.money == -1 && p.progress == -1 && p.nFlags == 1 && p.nVars == 1 && !strcmp(p.vars[0].name, "a:c"));

    /* a fourth partner is skipped */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"party\":[{\"partner\":\"dw3:partner/0\",\"level\":1},{\"partner\":\"dw3:partner/3\",\"level\":1},"
                "{\"partner\":\"zeta:bee\",\"level\":1},{\"partner\":\"zeta:bee\",\"level\":1}]}", &p) == 0 && p.nParty == 3);

    /* not a profile: the reason, nothing applies */
    CHECK(parse("{\"format\":\"other\"}", &p) == -1);
    CHECK(parse("{}", &p) == -1);
    CHECK(parse("[1]", &p) == -1);
    CHECK(tpParse((const uint8_t *)"{}", 2, &HOST, &p, err, sizeof err) == -1 && strstr(err, "test-profile-v1") != NULL);
    CHECK(tpLoad("/nonexistent/profile.json", &HOST, &p, err, sizeof err) == -1 && strstr(err, "cannot read") != NULL);

    /* "forms": "first" keeps the first form; "latest" is the default; anything else is skipped */
    CHECK(parse("{\"format\":\"test-profile-v1\",\"party\":[{\"partner\":\"dw3:partner/0\",\"level\":5},{\"partner\":\"dw3:partner/3\",\"level\":5,"
                "\"forms\":\"first\"},{\"partner\":\"zeta:bee\",\"level\":5,\"forms\":\"all\"}]}", &p) == 0);
    CHECK(p.nParty == 3 && p.party[0].forms == TP_FORMS_LATEST && p.party[1].forms == TP_FORMS_FIRST && p.party[2].forms == TP_FORMS_LATEST);

    /* the evolution rule (tpPlanForms) on a synthetic list: 10 -> 11 (needs 10 at 20), 11 -> 12 (needs 11 at 30), 13 (needs 10 at 5 and a
       stat 5 of 100), 14 (needs 12 at 60) */
    {
        static const TpEvolution list[] = {
            {11, {10, 0}, {20, 1}, 0, 1},
            {12, {11, 0}, {30, 1}, 7, 25},
            {13, {10, 0}, {5, 1}, 5, 100},
            {14, {12, 0}, {60, 1}, 0, 1},
        };
        TpUnlocked plan[16];
        int n;

        /* level 4: the need of 11 (level 20) is above the level; nothing unlocks */
        stat5 = 200;
        n = plan1(list, 4, 10, 4, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 1 && plan[0].id == 10);
        /* level 10: 13 (needs 10 at 5) unlocks, 10 is raised to 5; 11 needs 20: blocked */
        n = plan1(list, 4, 10, 10, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 2 && plan[1].id == 13 && plan[0].level == 5 && plan[1].needId[0] == 10 && plan[1].needLevel[0] == 5);
        /* the stat of 13 is too low at level 10 */
        stat5 = 50;
        n = plan1(list, 4, 10, 10, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 1);
        stat5 = 200;
        /* level 25: 11 (10 raised to 20) then 13; 12 needs level 25 stat >= 25 and 11 at 30: blocked; the list order gives 11 before 13 */
        n = plan1(list, 4, 10, 25, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 3 && plan[1].id == 11 && plan[2].id == 13 && plan[0].level == 20 && plan[1].level == 1);
        /* level 40: 11, 12 (11 raised to 30), 13; 14 needs 12 at 60: blocked; the latest is 13 (the last the rules reach) */
        n = plan1(list, 4, 10, 40, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 4 && plan[1].id == 11 && plan[2].id == 12 && plan[3].id == 13 && plan[1].level == 30 && plan[2].level == 1);
        /* level 99: 14 follows 12 (12 raised to 60) and is the latest */
        n = plan1(list, 4, 10, 99, fakeStat, NULL, -1, plan, 16);
        CHECK(n == 5 && plan[n - 1].id == 14 && plan[2].level == 60 && plan[1].level == 30 && plan[0].level == 20);
        /* a target: 12 and the forms leading to it only, without 13 and 14, and without the level 13 asked of 10 or 14 of 12 */
        n = plan1(list, 4, 10, 99, fakeStat, NULL, 12, plan, 16);
        CHECK(n == 3 && plan[0].id == 10 && plan[1].id == 11 && plan[2].id == 12 && plan[2].level == 1 && plan[1].level == 30);
        /* a target the rules do not reach at this level: the full plan comes back, its last form is not the target */
        n = plan1(list, 4, 10, 10, fakeStat, NULL, 14, plan, 16);
        CHECK(n == 2 && plan[n - 1].id != 14);
        /* nothing held (a fresh partner): an entry that needs no form unlocks first, the next one needs it */
        {
            static const TpEvolution fresh[] = {{31, {0, 0}, {1, 1}, 7, 5}, {32, {31, 0}, {10, 1}, 0, 1}};

            n = tpPlanForms(fresh, 2, 0, 12, fakeStat, NULL, -1, plan, 16);
            CHECK(n == 2 && plan[0].id == 31 && plan[1].id == 32 && plan[0].level == 10);
            n = tpPlanForms(fresh, 2, 0, 9, fakeStat, NULL, -1, plan, 16);
            CHECK(n == 1 && plan[0].id == 31);
        }
        /* a form that needs two forms */
        {
            static const TpEvolution two[] = {{21, {20, 0}, {5, 1}, 0, 1}, {22, {20, 21}, {10, 15}, 0, 1}};

            n = plan1(two, 2, 20, 15, fakeStat, NULL, -1, plan, 16);
            CHECK(n == 3 && plan[2].id == 22 && plan[0].level == 10 && plan[1].level == 15);
            n = plan1(two, 2, 20, 14, fakeStat, NULL, -1, plan, 16);
            CHECK(n == 2 && plan[n - 1].id == 21);
        }
    }

    /* the active profile */
    CHECK(tpActive() == NULL);
    parse("{\"format\":\"test-profile-v1\",\"money\":9}", &p);
    tpSetActive(&p);
    CHECK(tpActive() != NULL && tpActive()->money == 9);
    tpSetActive(NULL);
    CHECK(tpActive() == NULL);

    printf(failures == 0 ? "testprofiletest: ok\n" : "testprofiletest: %d failure(s)\n", failures);
    return failures != 0;
}
