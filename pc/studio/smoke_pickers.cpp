// The headless proof of the pickers; see smoke_pickers.h.
#include "smoke_pickers.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "actor_kinds.h"
#include "i18n.h"
#include "behaviour.h"
#include "behaviour_ui.h"
#include "catalogue.h"
#include "edit_commands.h"
#include "i18n.h"
#include "pickers.h"
#include "usage.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string lookOf(const CoreItem &a) {
    const ExtJson *c = extJsonGet(&a.rest, "character"), *s = extJsonGet(&a.rest, "sprite");
    if (c != nullptr && s != nullptr) return "both";
    if (c != nullptr) return "character " + std::to_string(static_cast<int>(c->num));
    if (s != nullptr && s->str != nullptr) return std::string("sprite ") + s->str;
    return "none";
}

} // namespace

bool runPickersTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView &v = *pv;
    const Catalogue &cat = catalogue();
    std::printf("studio: pickers: %d characters (%d with sprites), %d encounters\n", static_cast<int>(cat.characters.size()), cat.withSprites, static_cast<int>(cat.encounters.size()));
    if (cat.characters.empty() || cat.encounters.empty()) return fail(err, "a catalogue is empty (is the game's data exported?)");
    int mods = 0, game = 0;
    for (const CharacterEntry &c : cat.characters) (c.id < 0 ? mods : game)++;
    int modEnc = 0;
    for (const EncounterEntry &e : cat.encounters) modEnc += e.source != "game";
    std::printf("studio: pickers: %d characters of the game, %d sprites of mods; %d encounters of mods\n", game, mods, modEnc);

    // 0. The names: every name taken from the talks is the one at least two thirds of the character's named lines agree on, and a name two sprite
    // folders share is only because both agree on it; a character the talks do not agree on shows no name ("character N") instead of a guess.
    int fromTalks = 0, unnamed = 0;
    for (const CharacterEntry &c : cat.characters) {
        if (c.id < 0) continue;
        if (c.name.empty()) { unnamed++; continue; }
        if (c.name.find('{') != std::string::npos) return fail(err, "a name keeps a control code: " + c.label);
        if (c.nameTotal > 0 && c.nameVotes * 3 < c.nameTotal * 2) return fail(err, "a name without a majority of its talks: " + c.label + " (" + std::to_string(c.nameVotes) + " of " + std::to_string(c.nameTotal) + ")");
        fromTalks += c.nameFrom == CharacterEntry::NameFrom::Talks;
        if (c.label != std::to_string(c.id) + " " + c.name) return fail(err, "the label does not carry the name: " + c.label);
        for (int other : c.sameLook) {
            const CharacterEntry *o = findCharacter(cat, other, "");
            if (o == nullptr || o->folder != c.folder) return fail(err, "same look as a character with another folder: " + c.label);
        }
    }
    for (int id : {64, 231, 232, 367, 369}) {
        const CharacterEntry *c = findCharacter(cat, id, "");
        if (c != nullptr) std::printf("studio: pickers: character %d: \"%s\" (source %d, %d of %d lines), sprite %s\n", id, c->name.c_str(), static_cast<int>(c->nameFrom), c->nameVotes, c->nameTotal, c->folder.c_str());
    }
    if (const CharacterEntry *vee = findCharacter(cat, 367, "")) // its sprite is Veemon's (P193VMOL) and three of its four named lines say Veemon: it is not a Guilmon
        if (vee->folder == "p193vmol" && vee->name != "Veemon") return fail(err, "character 367 (sprite p193vmol) is named \"" + vee->name + "\", not Veemon");
    std::printf("studio: pickers: names: %d from the talks, %d unnamed\n", fromTalks, unnamed);

    // 0b. The looks: characters that share a sprite folder are ONE card; picking it keeps the actor's own character when it has that look, else the lowest id.
    {
        size_t withLook = 0;
        for (const CharacterEntry &c : cat.characters) withLook += c.look >= 0 && c.look < static_cast<int>(cat.looks.size());
        if (withLook != cat.characters.size()) return fail(err, "a character without a look");
        std::printf("studio: pickers: %zu looks for %zu characters\n", cat.looks.size(), cat.characters.size());
        const CharacterEntry *g64 = findCharacter(cat, 64, ""), *g231 = findCharacter(cat, 231, ""), *g232 = findCharacter(cat, 232, "");
        if (g64 != nullptr && g231 != nullptr && g232 != nullptr) {
            if (g64->look != g231->look || g64->look != g232->look) return fail(err, "64, 231 and 232 (sprite p160ngir) are not one look");
            const CharacterLook &l = cat.looks[g64->look];
            if (l.ids != std::vector<int>({64, 231, 232})) return fail(err, "the look of 64 holds " + std::to_string(l.ids.size()) + " characters, not 64, 231, 232");
            if (characterForLook(cat, l, 231).id != 231 || characterForLook(cat, l, 232).id != 232 || characterForLook(cat, l, 64).id != 64) return fail(err, "an actor with 231 or 232 or 64 did not keep its character");
            if (characterForLook(cat, l, 8).id != 64 || characterForLook(cat, l, -1).id != 64) return fail(err, "an actor with another look did not get the lowest id (64)");
            for (const char *q : {"231", "p160ngir", "guil"})
                if (l.search.find(q) == std::string::npos) return fail(err, std::string("the search text of the look lacks \"") + q + "\": " + l.search);
            size_t cards = 0;
            for (const CharacterLook &o : cat.looks) cards += o.folder == l.folder && !o.partner;
            if (cards != 1) return fail(err, "the folder p160ngir has " + std::to_string(cards) + " cards");
            std::printf("studio: pickers: look \"%s\": %zu characters, 231 stays 231, another look gets %d\n", l.label.c_str(), l.ids.size(), characterForLook(cat, l, 8).id);
        } else {
            std::printf("studio: pickers: characters 64/231/232 are not all in this catalogue; the shared look is not tried\n");
        }
    }

    // 0c. What is not a character (T27, S20): only what the decomp proves is in the "Effects and emotes" section; a normal NPC and every unproven
    // character stay in the characters. Evidence: actor_kinds.cpp.
    {
        std::vector<int> chars, other;
        pickerSections("", chars, other);
        if (chars.size() + other.size() != cat.looks.size()) return fail(err, "the two sections do not hold every look");
        auto sectionOf = [&](int id) { // 0 the characters, 1 the effects and emotes, -1 not in the catalogue
            const CharacterEntry *c = findCharacter(cat, id, "");
            if (c == nullptr) return -1;
            for (int i : other) if (i == c->look) return 1;
            for (int i : chars) if (i == c->look) return 0;
            return -1;
        };
        for (const CharacterLook &l : cat.looks) {
            if (l.ids.empty() && l.kind != ActorKind::Character) return fail(err, "a mod's sprite is not a character: " + l.key);
            if (!l.ids.empty() && l.kind != actorKindOfCharacter(l.ids.front())) return fail(err, "the kind of the look " + l.key + " is not its lowest id's");
            if (actorKindIsOther(l.kind) && (actorKindLine(l.kind)[0] == 0 || actorKindExplain(l.kind)[0] == 0 || actorKindNote(l.kind)[0] == 0)) return fail(err, "a look of another kind says nothing: " + l.key);
        }
        struct Want { int id; int section; const char *what; };
        for (const Want &w : {Want{287, 1, "the birds (p174piyo)"}, Want{33, 1, "a chest (p126itmb)"}, Want{328, 1, "an object the player works (p188blok)"}, Want{3, 1, "a partner"}, Want{1, 1, "the player's own look 1 (field.c skips it as an NPC)"}, Want{106, 1, "the player's own look 0x6A"}, Want{326, 1, "the player's own look 0x146"}, Want{327, 1, "the player's own look 0x147"},
                              Want{27, 0, "Leomon"}, Want{64, 0, "Guilmon"}, Want{130, 0, "p127seid (unproven)"}, Want{316, 0, "p187stri (unproven)"}, Want{157, 0, "p156boom (talks)"}}) {
            int got = sectionOf(w.id);
            if (got == -1) { std::printf("studio: pickers: kinds: character %d (%s) is not in this catalogue\n", w.id, w.what); continue; }
            if (got != w.section) return fail(err, std::string("character ") + std::to_string(w.id) + " (" + w.what + ") is in section " + std::to_string(got) + ", want " + std::to_string(w.section));
        }
        pickerSections("piyo", chars, other); // the search still finds an effect, in its own section
        const CharacterEntry *bird = findCharacter(cat, 287, "");
        if (bird != nullptr && !bird->folder.empty() && (other.size() != 1 || !chars.empty())) return fail(err, "searching \"piyo\" does not give only the birds");
        pickerSections("", chars, other);
        std::printf("studio: pickers: kinds: %zu looks of characters, %zu of effects, partners and objects\n", chars.size(), other.size());
    }

    // 1. Actors.
    if (v.stage.actors.n < 1) return fail(err, "the stage has no actor to set");
    ItemRef a0{ItemKind::Actor, 0};
    std::string before = lookOf(v.stage.actors.v[0]);
    const CharacterEntry *original = nullptr, *sprite = nullptr;
    for (const CharacterEntry &c : cat.characters) {
        if (c.id >= 0 && original == nullptr && !c.thumbPng.empty()) original = &c;
        if (c.id < 0 && sprite == nullptr) sprite = &c;
    }
    if (original == nullptr)
        for (const CharacterEntry &c : cat.characters)
            if (c.id >= 0) { original = &c; break; }
    if (original == nullptr) return fail(err, "the catalogue has no character of the game");
    CharacterEntry want = *original;
    if (lookOf(v.stage.actors.v[0]) == "character " + std::to_string(want.id)) { // pick another one than it has
        for (const CharacterEntry &c : cat.characters)
            if (c.id >= 0 && c.id != want.id) { want = c; break; }
    }
    std::unique_ptr<EditCommand> cmd = makeSetCharacterCommand(v, a0, want);
    if (cmd == nullptr) return fail(err, "no command for the character");
    v.history.run(v, std::move(cmd));
    if (lookOf(v.stage.actors.v[0]) != "character " + std::to_string(want.id)) return fail(err, "the actor did not take the character: " + lookOf(v.stage.actors.v[0]));
    std::printf("studio: pickers: actor 0: %s -> %s (%s)\n", before.c_str(), lookOf(v.stage.actors.v[0]).c_str(), want.label.c_str());
    v.history.undo(v);
    if (lookOf(v.stage.actors.v[0]) != before) return fail(err, "undo did not restore the actor");
    v.history.redo(v);
    std::string afterOriginal = lookOf(v.stage.actors.v[0]);
    std::string spriteLook;
    ItemRef a1{ItemKind::Actor, v.stage.actors.n > 1 ? 1 : 0};
    if (sprite != nullptr) {
        std::string was = lookOf(v.stage.actors.v[a1.index]);
        cmd = makeSetCharacterCommand(v, a1, *sprite);
        if (cmd == nullptr) return fail(err, "no command for the sprite");
        v.history.run(v, std::move(cmd));
        spriteLook = lookOf(v.stage.actors.v[a1.index]);
        if (spriteLook != "sprite " + sprite->sprite) return fail(err, "the actor did not take the sprite: " + spriteLook);
        std::printf("studio: pickers: actor %d: %s -> %s\n", a1.index, was.c_str(), spriteLook.c_str());
        if (a1.index == 0) afterOriginal = spriteLook;
    } else {
        std::printf("studio: pickers: no mod sprite in the catalogue; the sprite choice is not tried\n");
    }

    // 2. Battle slots.
    if (v.stage.battles.n < 1) return fail(err, "the stage has no battle entry");
    ItemRef b0{ItemKind::Battle, 0};
    std::vector<BattleSlot> slots = battleSlots(v.stage.battles.v[0]);
    if (slots.empty()) return fail(err, "the first battle entry has no battle");
    const EncounterEntry *gameEnc = nullptr, *modEncounter = nullptr;
    for (const EncounterEntry &e : cat.encounters) {
        if (e.source == "game" && gameEnc == nullptr && e.key != slots[0].encounter) gameEnc = &e;
        if (e.source != "game" && modEncounter == nullptr) modEncounter = &e;
    }
    if (gameEnc == nullptr) return fail(err, "no encounter of the game in the catalogue");
    std::string slot0Was = slots[0].encounter, gameKey = gameEnc->key; // copies: the reload below replaces the catalogue
    cmd = makeSetEncounterCommand(v, b0, 0, gameEnc->key);
    if (cmd == nullptr) return fail(err, "no command for the encounter");
    v.history.run(v, std::move(cmd));
    if (battleSlots(v.stage.battles.v[0])[0].encounter != gameEnc->key) return fail(err, "slot 0 did not take the game's encounter");
    std::printf("studio: pickers: battle 1 slot 0: %s -> %s (%s: %s)\n", slot0Was.c_str(), gameEnc->key.c_str(), gameEnc->title.c_str(), gameEnc->members.empty() ? "?" : gameEnc->members[0].c_str());
    v.history.undo(v);
    if (battleSlots(v.stage.battles.v[0])[0].encounter != slot0Was) return fail(err, "undo did not restore the slot");
    v.history.redo(v);
    if (modEncounter != nullptr && slots.size() > 1) {
        cmd = makeSetEncounterCommand(v, b0, 1, modEncounter->key);
        v.history.run(v, std::move(cmd));
        if (battleSlots(v.stage.battles.v[0])[1].encounter != modEncounter->key) return fail(err, "slot 1 did not take the mod's encounter");
        std::printf("studio: pickers: battle 1 slot 1: -> %s (%s)\n", modEncounter->key.c_str(), modEncounter->title.c_str());
    }
    // 3. A new encounter through the form's function, then used by the last slot.
    NewEncounter ne;
    ne.mod = v.mod;
    ne.name = "picker-test";
    ne.enemies.push_back(cat.enemies.empty() ? EnemyChoice() : cat.enemies[8 % cat.enemies.size()]);
    ne.enemies[0].level = 7;
    ne.money = 55;
    ne.exp = 20;
    ne.digimonExp = 5;
    std::string key, why;
    if (!addModEncounter(ne, key, why)) return fail(err, "new encounter: " + why);
    if (addModEncounter(ne, key, why)) return fail(err, "the same encounter name was accepted twice");
    key = ne.mod + ":" + ne.name;
    const EncounterEntry *made = findEncounter(catalogue(), key);
    if (made == nullptr) return fail(err, "the new encounter is not in the catalogue after the reload");
    std::printf("studio: pickers: new encounter %s = %s (written to the mod's tables/field_encounters.json; a second one with that name is refused: %s)\n", key.c_str(),
                made->members.empty() ? "?" : made->members[0].c_str(), why.c_str());
    // 3b. A new special condition from a sentence ("+ new" next to the special select): written to the mod's tables, listed with its meaning, a repeat refused.
    {
        std::string skey, swhy;
        if (!addModSpecial(ne.mod, "picker-test-sum", 1, 5, "2", skey, swhy)) return fail(err, "new special: " + swhy);
        if (addModSpecial(ne.mod, "picker-test-sum", 1, 5, "2", skey, swhy)) return fail(err, "the same special name was accepted twice");
        bool listed = false;
        for (const RefEntry &e : specialEntries()) listed = listed || (e.key == ne.mod + ":picker-test-sum" && e.title.find("60") != std::string::npos);
        if (!listed) return fail(err, "the new special condition is not in the select, with its meaning");
        std::printf("studio: pickers: new special %s (%s), a second one with that name is refused\n", skey.c_str(), specialMeaning(skey).c_str());
        size_t game = 0;
        for (const RefEntry &e : specialEntries()) game += e.key.find(':') == std::string::npos && !e.title.empty();
        if (game < 100) return fail(err, "the select lists " + std::to_string(game) + " special conditions of the game (expected the exported rows)");
        // W24: one written form ("0x13"), and every row says what it does: conditions and actions marked, no exporter label, no raw number
        if (specialKey("19") != "0x13" || specialKey("0x13") != "0x13" || specialKey("0X93") != "0x93" || specialKey("147") != "0x93" || specialKey("0x1A") != "0x1A" || specialKey("x:y") != "x:y" || specialKey("zz") != "zz" || specialKey("600") != "600" || specialKey("") != "")
            return fail(err, "specialKey does not give one written form");
        const StudioLang langBefore = i18nLanguage();
        i18nSetLanguage(StudioLang::English); // the words below are compared in English
        for (const RefEntry &e : specialEntries()) {
            if (e.key.find(':') != std::string::npos) continue;
            if (e.key.compare(0, 2, "0x") != 0 || specialKey(e.key) != e.key) return fail(err, "the special " + e.key + " is not keyed in the form the stage files write");
            if (e.title.empty() || e.title.find("primitive") != std::string::npos || e.title.find("unknown row") != std::string::npos || e.title.find("op ") != std::string::npos || e.title.find("0x") != std::string::npos) return fail(err, "the special " + e.key + " reads \"" + e.title + "\"");
        }
        const std::string icon = specialMeaning("0x13"), port = specialMeaning("0x93"), digs = specialMeaning("0x94"), never = specialMeaning("0x72"), unlock = specialMeaning("0x11"), same = specialMeaning("19");
        std::printf("studio: pickers: specials 0x13 = \"%s\"; 0x93 = \"%s\"; 0x72 = \"%s\"; 0x11 = \"%s\"\n", icon.c_str(), port.c_str(), never.c_str(), unlock.c_str());
        i18nSetLanguage(langBefore);
        if (icon.compare(0, 7, "action:") != 0 || icon != same || port.find("step 15") == std::string::npos || digs.find("step 30") == std::string::npos || never.find("never") == std::string::npos) return fail(err, "the special meanings are not what the game does");
        std::printf("studio: pickers: specials: %zu of the game, %zu stages, %zu Digimon, %zu items, %zu cards\n", game, uiStageEntries(nullptr).size(), digimonEntries().size(), itemEntries().size(), cardEntries().size());
    }
    size_t last = slots.size() - 1;
    cmd = makeSetEncounterCommand(v, b0, last, key);
    v.history.run(v, std::move(cmd));
    if (battleSlots(v.stage.battles.v[0])[last].encounter != key) return fail(err, "the last slot did not take the new encounter");
    std::printf("studio: pickers: battle 1 slot %d -> %s\n", static_cast<int>(last), key.c_str());

    // 3c. The selects of what the game's own stages use (usage.h): the flag, the battle music and scene, the duel. Pick one of each from the lists built from the
    // exported originals, put it on the stage, and check it survives the save and the reload below.
    const UsageCatalogue &use = usageCatalogue(nullptr);
    std::printf("studio: pickers: usage: %zu flags, %zu music words, %zu arenas, %zu duels from %d original stages\n", use.flags.size(), use.music.size(), use.arenas.size(), use.duels.size(), use.stages);
    if (use.flags.empty() || use.music.empty() || use.arenas.empty() || use.duels.empty()) return fail(err, "a usage list is empty (is the game's data exported?)");
    for (const RefEntry &e : use.flags) { // a short title, a dim line (place, step) and a tooltip with the raw key; no " | " chains
        if (e.title.find(" | ") != std::string::npos || e.detail.find(" | ") != std::string::npos) return fail(err, "flag " + e.key + " shows a chain: " + e.title + " / " + e.detail);
        if (e.detail.empty() && e.tip.find("set by") == std::string::npos && e.tip.find("read by") == std::string::npos) return fail(err, "flag " + e.key + " says nowhere where it is used: " + e.title);
        if (e.tip.find(e.key) == std::string::npos) return fail(err, "flag " + e.key + " has no raw key in its tooltip");
    }
    const RefEntry &flagPick = use.flags.back(), &musicPick = use.music.back(), &arenaPick = use.arenas.back();
    const std::string flagKey = flagPick.key;
    const int musicWord = std::atoi(musicPick.key.c_str()), arenaNo = std::atoi(arenaPick.key.c_str());
    std::printf("studio: pickers: picked flag \"%s\", music \"%s\", arena \"%s\"\n", flagPick.title.c_str(), musicPick.title.c_str(), arenaPick.title.c_str());
    cmd = makeEditItemCommand(v, b0, "pick music and arena", [musicWord, arenaNo](CoreItem &c) {
        std::vector<BattleSlot> bs = battleSlots(c);
        bs[0].music = musicWord;
        bs[0].stage = arenaNo;
        battleSetSlots(c, bs);
    });
    v.history.run(v, std::move(cmd));
    cmd = makeEditItemCommand(v, a0, "pick a flag", [flagKey](CoreItem &c) {
        Behaviour b = behaviourOf(c);
        Row row;
        Arg k, f, one;
        k.s = "flag";
        f.s = flagKey;
        one.num = true;
        one.n = 1;
        row.a = {k, f, one};
        b.conditions.push_back(row);
        behaviourStore(c, b);
    });
    v.history.run(v, std::move(cmd));

    // 4. Save, load again, compare.
    char w[256] = "";
    if (coreStageSave(&v.stage, v.dir.c_str(), w, sizeof w) != 0) return fail(err, std::string("save failed: ") + w);
    v.history.markClean();
    std::unique_ptr<StageView> nv = openStageView(v.mod, v.name, v.dir, err);
    if (nv == nullptr) return false;
    pv = std::move(nv);
    StageView &r = *pv;
    if (lookOf(r.stage.actors.v[0]) != afterOriginal) return fail(err, "the reloaded actor 0 is " + lookOf(r.stage.actors.v[0]));
    if (!spriteLook.empty() && lookOf(r.stage.actors.v[a1.index]) != spriteLook) return fail(err, "the reloaded actor is " + lookOf(r.stage.actors.v[a1.index]));
    std::vector<BattleSlot> back = battleSlots(r.stage.battles.v[0]);
    if (back.size() != slots.size() || back[0].encounter != gameKey || back[last].encounter != key) return fail(err, "the reloaded battle does not hold the choices: " + std::to_string(back.size()) + " slots, slot 0 \"" + back[0].encounter + "\" (want \"" + gameKey + "\"), slot " + std::to_string(last) + " \"" + back[last].encounter + "\"");
    if (battleSlots(r.stage.battles.v[0])[0].music != musicWord || battleSlots(r.stage.battles.v[0])[0].stage != arenaNo) return fail(err, "the picked music or arena did not survive the reload");
    {
        bool haveFlag = false;
        for (const Row &row : behaviourOf(r.stage.actors.v[0]).conditions) haveFlag = haveFlag || (row.kind() == "flag" && row.a.size() >= 2 && row.a[1].s == flagKey);
        if (!haveFlag) return fail(err, "the picked flag " + flagKey + " did not survive the reload");
        std::printf("studio: pickers: flag %s, music %d and arena %d saved and reloaded\n", flagKey.c_str(), musicWord, arenaNo);
    }
    if (r.errors != 0) return fail(err, "the saved stage has " + std::to_string(r.errors) + " errors");
    std::printf("studio: pickers: saved and reloaded: actor 0 = %s, battle 1 slot 0 = %s, slot %d = %s, %d errors\n", lookOf(r.stage.actors.v[0]).c_str(), back[0].encounter.c_str(),
                static_cast<int>(last), back[last].encounter.c_str(), r.errors);
    std::printf("studio: pickers script ok\n");
    return true;
}
