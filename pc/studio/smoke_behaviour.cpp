// The headless proof of the behaviour editor; see smoke_behaviour.h.
#include "smoke_behaviour.h"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "behaviour.h"
#include "behaviour_ui.h"
#include "catalogue.h"
#include "edit_commands.h"
#include "flags_panel.h"
#include "i18n.h"
#include "mod_texts.h"
#include "pickers.h"

extern "C" {
#include "../core/stage_vocab.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string fileOf(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

const FlagInfo *flagNamed(const StageView &v, const std::string &name) {
    for (const FlagInfo &f : flagIndex(v).flags)
        if (f.name == name) return &f;
    return nullptr;
}

struct Snapshot {
    Behaviour b;
    ModTexts texts;
    int actors = 0;
};

Snapshot snapshotOf(const StageView &v, ItemRef a) {
    Snapshot s;
    s.actors = v.stage.actors.n;
    s.texts = v.texts;
    const CoreItem *it = itemOf(v, a);
    if (it != nullptr) s.b = behaviourOf(*it);
    return s;
}

Row rowOf(const std::string &json) { // "kind|arg|arg": numbers are digits
    Row r;
    size_t at = 0;
    while (at <= json.size()) {
        size_t bar = json.find('|', at);
        std::string part = json.substr(at, bar == std::string::npos ? std::string::npos : bar - at);
        Arg a;
        a.num = !part.empty() && part.find_first_not_of("0123456789") == std::string::npos;
        a.n = a.num ? std::atof(part.c_str()) : 0;
        if (!a.num) a.s = part;
        r.a.push_back(a);
        if (bar == std::string::npos) break;
        at = bar + 1;
    }
    return r;
}

} // namespace

bool runBehaviourTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView &v = *pv;
    const std::string mod = v.mod;
    const Catalogue &cat = catalogue();
    if (v.readOnly) return fail(err, "the stage is read-only");
    int errorsBefore = v.errors;

    // 0. S6: the row kind names the modder reads go through the strings, in either language; the file's own names stay what the vocabulary says
    {
        const StudioLang before = i18nLanguage();
        int words = 0;
        for (int use : {SCV_CONDITION, SCV_ACTION, SCV_SCRIPT})
            for (int i = 0;; i++) {
                const ScvKind *k = scvKindFor(use, i);
                if (k == nullptr) break;
                i18nSetLanguage(StudioLang::English);
                const std::string en = scriptKindWord(k->name);
                i18nSetLanguage(StudioLang::Spanish);
                const std::string es = scriptKindWord(k->name);
                i18nSetLanguage(before);
                if (en != k->name) return fail(err, std::string("the English word for the row kind ") + k->name + " is " + en);
                if (es == k->name && std::strcmp(k->name, "pose") != 0) return fail(err, std::string("the row kind ") + k->name + " has no Spanish word");
                words++;
            }
        i18nSetLanguage(StudioLang::Spanish);
        const bool ok = std::string(scriptKindWord("balloon")) == "globo" && std::string(scriptKindWord("follow")) == "seguir";
        i18nSetLanguage(before);
        if (!ok) return fail(err, "balloon and follow are not globo and seguir in Spanish");
        std::printf("studio: behaviour: %d row kinds read in Spanish (balloon = globo, follow = seguir)\n", words);
        // W31a: the talks table says its conditions and actions in words, never as a bare count
        i18nSetLanguage(StudioLang::Spanish);
        const std::string noConds = talkRulesText({}, true), noActs = talkRulesText({}, false);
        std::vector<Row> one(1);
        one[0].a.push_back(Arg());
        one[0].a[0].num = false;
        one[0].a[0].s = "balloon";
        const std::string withRow = talkRulesText(one, false);
        i18nSetLanguage(before);
        if (noConds != "siempre" || noActs != "ninguna") return fail(err, "the empty talk columns read \"" + noConds + "\" / \"" + noActs + "\" instead of siempre / ninguna");
        if (withRow.empty() || std::isdigit(static_cast<unsigned char>(withRow[0])) || withRow.find("balloon") != std::string::npos) return fail(err, "a talk action row reads \"" + withRow + "\" (a number or the raw kind)");

        // the one-line help of every kind (the row tooltips and the kind picker) is translated too
        int helps = 0;
        for (int use : {SCV_CONDITION, SCV_ACTION, SCV_SCRIPT})
            for (int i = 0;; i++) {
                const ScvKind *k = scvKindFor(use, i);
                if (k == nullptr) break;
                for (const char *en : {k->asCondition, k->asAction}) {
                    if (en == nullptr || (use == SCV_SCRIPT && en == k->asCondition)) continue;
                    i18nSetLanguage(StudioLang::Spanish);
                    const std::string es = scriptKindHelp(en);
                    i18nSetLanguage(StudioLang::English);
                    const std::string back = scriptKindHelp(en);
                    i18nSetLanguage(before);
                    if (back != en) return fail(err, std::string("the English help of ") + k->name + " changed: " + back);
                    if (es == en) return fail(err, std::string("the help of the row kind ") + k->name + " has no Spanish text: " + en);
                    helps++;
                }
            }
        std::printf("studio: behaviour: %d kind help texts read in Spanish\n", helps);
    }

    // 1. The actor: placed with the tool's command, given a character with the picker's command.
    int cx = v.stage.spawns.n > 0 ? v.stage.spawns.v[0].x + 48 : 64, cy = v.stage.spawns.n > 0 ? v.stage.spawns.v[0].y : 64;
    std::unique_ptr<EditCommand> cmd = makePlaceItemCommand(v, ItemKind::Actor, cx, cy);
    if (cmd == nullptr) return fail(err, "no place command");
    v.history.run(v, std::move(cmd));
    ItemRef actor{ItemKind::Actor, v.stage.actors.n - 1};
    v.selected = actor;
    std::string actorId = itemOf(v, actor)->id;
    // the look of the first actor the stage already has (a person the game certainly draws), else the first character of the catalogue
    const CharacterEntry *look = nullptr;
    const ExtJson *own = v.stage.actors.n > 1 ? extJsonGet(&v.stage.actors.v[0].rest, "character") : nullptr;
    if (own != nullptr && own->t == 0) look = findCharacter(cat, static_cast<int>(own->num), "");
    for (size_t i = 0; look == nullptr && i < cat.characters.size(); i++)
        if (cat.characters[i].id >= 0) look = &cat.characters[i];
    if (look != nullptr) {
        cmd = makeSetCharacterCommand(v, actor, *look);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
    Snapshot start = snapshotOf(v, actor); // with the actor, before its behaviour
    (void)start;
    std::printf("studio: behaviour: actor %s placed on %s:%s\n", actorId.c_str(), mod.c_str(), v.name.c_str());

    // 2. Names for the flags (the Flags panel's "+ new flag"), then "appears when closed is off".
    std::string why;
    if (!flagReserve(v, "closed", false, why) || !flagReserve(v, "met", false, why) || !flagReserve(v, "gift", false, why)) return fail(err, "flagReserve: " + why);
    if (flagReserve(v, "closed", false, why)) return fail(err, "a flag name was reserved twice");
    if (flagReserve(v, "Bad Name", false, why)) return fail(err, "an invalid flag name was accepted");
    Behaviour b = behaviourOf(*itemOf(v, actor));
    b.conditions.push_back(rowOf("mod-flag|" + mod + ":closed|0"));
    cmd = makeSetBehaviourCommand(v, actor, b, "edit appears-when");
    if (cmd == nullptr) return fail(err, "no appears-when command");
    v.history.run(v, std::move(cmd));

    // 3. Three talks, each added with the "+ talk" command, then its conditions, actions and texts.
    const char *eng[3] = {"Hi! I'm the fisher here.\nI study the Digimon of this river.", "Take this, you earned it!\nI found it near the water.", "Nice weather today."};
    const char *spa[3] = {"¡Hola! Soy el pescador de aquí.\nEstudio los Digimon de este río.", "¡Toma esto, te lo ganaste!\nLo encontré junto al agua.", "Qué buen clima hace hoy."};
    std::vector<std::string> names;
    for (int i = 0; i < 3; i++) {
        std::string full;
        cmd = makeAddTalkCommand(v, actor, "Hello.", &full);
        if (cmd == nullptr) return fail(err, "no add-talk command");
        v.history.run(v, std::move(cmd));
        names.push_back(ModTexts::shortName(full, mod));
    }
    b = behaviourOf(*itemOf(v, actor));
    if (b.talks.size() != 3) return fail(err, "the actor has " + std::to_string(b.talks.size()) + " talks, not 3");
    // intro: first time, sets "met"
    b.talks[0].conditions.push_back(rowOf("mod-flag|" + mod + ":met|0"));
    b.talks[0].actions.push_back(rowOf("mod-flag|" + mod + ":met|1"));
    // request: after the intro, gives an item once and sets "gift"; "special 0x13" is the game's got-it icon, last as the docs say
    b.talks[1].conditions.push_back(rowOf("mod-flag|" + mod + ":met|1"));
    b.talks[1].conditions.push_back(rowOf("mod-flag|" + mod + ":gift|0"));
    b.talks[1].actions.push_back(rowOf("item|dw3:item/4|1"));
    b.talks[1].actions.push_back(rowOf("mod-flag|" + mod + ":gift|1"));
    b.talks[1].actions.push_back(rowOf("special|0x13|1"));
    // default: always holds
    cmd = makeSetBehaviourCommand(v, actor, b, "edit talks");
    if (cmd == nullptr) return fail(err, "no talks command");
    v.history.run(v, std::move(cmd));
    for (int i = 0; i < 3; i++) {
        cmd = makeSetTextCommand(v, 0, names[i], eng[i]);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
        cmd = makeSetTextCommand(v, 1, names[i], spa[i]);
        if (cmd == nullptr) return fail(err, "no Spanish text command");
        v.history.run(v, std::move(cmd));
    }
    if (v.errors != errorsBefore) return fail(err, "the stage has " + std::to_string(v.errors) + " errors after the edits (was " + std::to_string(errorsBefore) + ")");
    std::printf("studio: behaviour: 1 appears-when row, 3 talks, 3 English and 3 Spanish texts\n");

    // the speaker name: one undo step writes "{hablante}Fello{hablante}" in front of every text of the talks, in every language
    if (speakerOfText("{hablante}Ann{hablante}Hi") != "Ann" || textWithSpeaker("Hi", "Ann") != "{hablante}Ann{hablante}Hi" ||
        textWithSpeaker("{hablante}Ann{hablante}Hi", "Bo") != "{hablante}Bo{hablante}Hi" || textWithSpeaker("{hablante}Ann{hablante}Hi", "") != "Hi" ||
        textWithSpeaker("{speaker-of:TALK04:19}Hi", "Bo") != "{speaker-of:TALK04:19}Hi")
        return fail(err, "the speaker text helpers are wrong");
    {
        const int depth = v.history.undoDepth();
        cmd = makeSetSpeakerCommand(v, *itemOf(v, actor), "Fello");
        if (cmd == nullptr) return fail(err, "no speaker command");
        v.history.run(v, std::move(cmd));
        if (v.history.undoDepth() != depth + 1) return fail(err, "the speaker name is not one undo step");
        for (int i = 0; i < 3; i++)
            for (int lang = 0; lang < 2; lang++) {
                const std::string *s = v.texts.lang[lang].find(names[i]);
                if (s == nullptr || *s != "{hablante}Fello{hablante}" + std::string(lang == 0 ? eng[i] : spa[i])) return fail(err, "text " + names[i] + " lacks the speaker name");
            }
        if (speakerOfActor(v, *itemOf(v, actor)) != "Fello") return fail(err, "the actor's speaker name does not read back");
        std::printf("studio: behaviour: speaker name Fello written into 6 texts in one step\n");
    }

    // 4. The Flags panel's index.
    const FlagInfo *closed = flagNamed(v, mod + ":closed"), *met = flagNamed(v, mod + ":met"), *gift = flagNamed(v, mod + ":gift");
    if (closed == nullptr || met == nullptr || gift == nullptr) return fail(err, "the Flags index lacks a flag of the actor");
    if (met->reads.size() != 2 || met->writes.size() != 1 || gift->reads.size() != 1 || gift->writes.size() != 1 || closed->reads.size() != 1 || !closed->writes.empty())
        return fail(err, "the Flags index has wrong counts: met " + std::to_string(met->reads.size()) + "/" + std::to_string(met->writes.size()) + ", gift " + std::to_string(gift->reads.size()) + "/" +
                             std::to_string(gift->writes.size()) + ", closed " + std::to_string(closed->reads.size()) + "/" + std::to_string(closed->writes.size()));
    if (flagWarning(*closed).empty() || !flagWarning(*met).empty()) return fail(err, "the warnings are wrong (closed is read and never written; met is fine)");
    for (const FlagInfo &f : flagIndex(v).flags) {
        std::printf("studio: flags: %s (%s) read %d written %d%s%s\n", f.name.c_str(), f.counter ? "counter" : "flag", static_cast<int>(f.reads.size()), static_cast<int>(f.writes.size()),
                    flagWarning(f).empty() ? "" : " WARNING: ", flagWarning(f).c_str());
        for (const FlagUse &u : f.reads) std::printf("studio: flags:   read in %s (openable %d)\n", u.where.c_str(), u.openable);
        for (const FlagUse &u : f.writes) std::printf("studio: flags:   written in %s (openable %d)\n", u.where.c_str(), u.openable);
    }
    Snapshot done = snapshotOf(v, actor);

    // 5. Undo all: the stage is the one the test started from; redo all: it is what it was.
    int steps = 0;
    while (v.history.canUndo()) {
        v.history.undo(v);
        steps++;
    }
    if (!(v.texts == v.savedTexts)) return fail(err, "after undoing everything the texts differ from the loaded ones");
    if (v.stage.actors.n != start.actors - 1) return fail(err, "after undoing everything the actor is still there");
    if (v.history.dirty()) return fail(err, "the stage is dirty after undoing everything");
    while (v.history.canRedo()) v.history.redo(v);
    Snapshot again = snapshotOf(v, actor);
    if (!(again.b == done.b) || !(again.texts == done.texts) || again.actors != done.actors) return fail(err, "redo did not give back the same actor and texts");
    std::printf("studio: behaviour: undid %d steps (clean, no actor, texts as loaded) and redid them (same behaviour and texts)\n", steps);

    // 6. Save, load again, compare.
    if (!saveStageAndTexts(v, err)) return false;
    v.history.markClean();
    std::unique_ptr<StageView> nv = openStageView(v.mod, v.name, v.dir, err);
    if (nv == nullptr) return false;
    pv = std::move(nv);
    StageView &r = *pv;
    ItemRef ra{ItemKind::Actor, r.stage.actors.n - 1};
    Snapshot back = snapshotOf(r, ra);
    if (!(back.b == done.b)) return fail(err, "the reloaded behaviour differs from the saved one");
    if (!(back.texts == done.texts)) return fail(err, "the reloaded texts differ from the saved ones");
    if (r.errors != 0) return fail(err, "the saved stage has " + std::to_string(r.errors) + " errors");
    std::string engFile = fileOf(modDirOfStage(r) + "/text/eng/stages.json"), spaFile = fileOf(modDirOfStage(r) + "/text/spa/stages.json");
    for (const std::string &n : names)
        if (engFile.find("\"" + n + "\"") == std::string::npos || spaFile.find("\"" + n + "\"") == std::string::npos) return fail(err, "the text " + n + " is not in both stages.json files");
    std::printf("studio: behaviour: saved and reloaded: actor %s with %d talks, %d errors; texts in text/eng and text/spa of %s\n", itemOf(r, ra)->id, static_cast<int>(back.b.talks.size()), r.errors, mod.c_str());
    std::printf("studio: behaviour actor %s\n", itemOf(r, ra)->id);

    // 7. A slot's conditions and an event's script (T16): the same editor, saved with the stage.
    {
        StageView &w = *pv;
        if (w.stage.slots.n < 1) return fail(err, "the stage has no slot");
        const int baseDepth = w.history.undoDepth();
        const int slots0 = w.stage.slots.n, events0 = w.stage.events.n;
        // the first existing exit gets two conditions (the game's limit)
        ItemRef exitRef{ItemKind::Slot, 0};
        Behaviour sb = behaviourOf(*itemOf(w, exitRef));
        const size_t had = sb.conditions.size();
        sb.conditions.push_back(rowOf("mod-flag|" + mod + ":closed|0"));
        cmd = makeSetBehaviourCommand(w, exitRef, sb, "edit opens-when");
        if (cmd == nullptr) return fail(err, "no slot conditions command");
        w.history.run(w, std::move(cmd));
        if (behaviourOf(*itemOf(w, exitRef)).conditions.size() != had + 1) return fail(err, "the slot did not take the condition");
        { // "+ New event" on an exit: one step makes the event, points the exit at it and selects it; undo takes both back
            const int eventsBefore = w.stage.events.n;
            cmd = makeAddEventForSlotCommand(w, exitRef);
            if (cmd == nullptr) return fail(err, "no new-event-for-exit command");
            w.history.run(w, std::move(cmd));
            const ExtJson *link = extJsonGet(&itemOf(w, exitRef)->rest, "event");
            const CoreItem *made = w.stage.events.n == eventsBefore + 1 ? &w.stage.events.v[w.stage.events.n - 1] : nullptr;
            if (made == nullptr || link == nullptr || link->t != 1 || link->str == nullptr || w.mod + ":" + made->id != link->str || extJsonGet(&itemOf(w, exitRef)->rest, "stage") != nullptr)
                return fail(err, "the exit does not start the new event");
            if (!(w.selected.kind == ItemKind::Event && w.selected.index == w.stage.events.n - 1)) return fail(err, "the new event is not selected");
            std::printf("studio: behaviour: + New event made %s and the exit starts it\n", link->str);
            w.history.undo(w);
            if (w.stage.events.n != eventsBefore || extJsonGet(&itemOf(w, exitRef)->rest, "event") != nullptr) return fail(err, "undo did not take back the new event and the link");
            w.selected = exitRef;
        }
        // a new event with a talk, a walk and a wait; a new exit of the type event starts it, once "met" is on
        cmd = makeAddEventCommand(w);
        if (cmd == nullptr) return fail(err, "no add-event command");
        w.history.run(w, std::move(cmd));
        ItemRef ev{ItemKind::Event, w.stage.events.n - 1};
        std::string eventId = itemOf(w, ev)->id;
        std::string talkName;
        cmd = makeAddEventTalkCommand(w, ev, "Welcome to the training field!", &talkName);
        if (cmd == nullptr) return fail(err, "no add-event-talk command");
        w.history.run(w, std::move(cmd));
        cmd = makeSetTextCommand(w, 1, ModTexts::shortName(talkName, mod), "¡Bienvenido al campo de entrenamiento!");
        if (cmd == nullptr) return fail(err, "no Spanish text command for the event");
        w.history.run(w, std::move(cmd));
        EventScript es = scriptOf(*itemOf(w, ev));
        if (es.rows.size() != 1 || scriptTalkRows(es).size() != 1) return fail(err, "the event's script is not one talk");
        es.rows.insert(es.rows.begin(), rowOf("walk|2|300|400|3"));
        es.rows.insert(es.rows.begin() + 1, rowOf("wait|30"));
        // the named rows (W9): a balloon of each style, its close, an item signal, and a command row that is no preset (it stays raw)
        es.rows.insert(es.rows.begin() + 2, rowOf("balloon|2|0|803"));
        es.rows.insert(es.rows.begin() + 3, rowOf("balloon|2|1|804"));
        es.rows.insert(es.rows.begin() + 4, rowOf("balloon-close|2|803"));
        es.rows.insert(es.rows.begin() + 5, rowOf("item-signal|1|2"));
        es.rows.insert(es.rows.begin() + 6, rowOf("command|813|823|1"));
        // W24: the field commands, the lift and a stage's own command are named too; an unnamed command 813 stays raw
        es.rows.insert(es.rows.begin() + 7, rowOf("command|813|882|2"));
        es.rows.insert(es.rows.begin() + 8, rowOf("command|826|841|2"));
        es.rows.insert(es.rows.begin() + 9, rowOf("command|848|7|8"));
        es.rows.insert(es.rows.begin() + 10, rowOf("command|813|1|0"));
        {
            const char *kinds[4] = {"field-command", "lift", "stage-command", "command"};
            for (int k = 0; k < 4; k++) {
                const Row shown = scriptRowFromRaw(es.rows[static_cast<size_t>(7 + k)]);
                if (shown.kind() != kinds[k]) return fail(err, std::string("the row ") + rowJson(es.rows[static_cast<size_t>(7 + k)]) + " shows as " + shown.kind() + ", not " + kinds[k]);
                if (rowJson(scriptRowToRaw(shown)) != rowJson(es.rows[static_cast<size_t>(7 + k)])) return fail(err, "a named row does not compile back to its raw row: " + rowJson(shown));
            }
        }
        es.rows.push_back(rowOf("wait-box"));
        cmd = makeSetScriptCommand(w, ev, es, "edit the script");
        if (cmd == nullptr) return fail(err, "no script command");
        w.history.run(w, std::move(cmd));
        const int sx = w.stage.spawns.n > 0 ? w.stage.spawns.v[0].x : 64, sy = w.stage.spawns.n > 0 ? w.stage.spawns.v[0].y : 64;
        cmd = makeDrawExitCommand(w, std::max(0, sx - 16), std::max(0, sy - 16), 32, 32);
        if (cmd == nullptr) return fail(err, "no draw-exit command");
        w.history.run(w, std::move(cmd));
        ItemRef trig{ItemKind::Slot, w.stage.slots.n - 1};
        cmd = makeEditItemCommand(w, trig, "start the event", [&](CoreItem &c) { itemSetRestString(c, "event", (mod + ":" + eventId).c_str()); });
        if (cmd == nullptr) return fail(err, "no event-link command");
        w.history.run(w, std::move(cmd));
        Behaviour tb = behaviourOf(*itemOf(w, trig));
        tb.conditions.push_back(rowOf("mod-flag|" + mod + ":met|1"));
        cmd = makeSetBehaviourCommand(w, trig, tb, "edit opens-when");
        if (cmd == nullptr) return fail(err, "no trigger conditions command");
        w.history.run(w, std::move(cmd));
        if (slotsStartingEvent(w, *itemOf(w, ev)).size() != 1) return fail(err, "the event is not found as started by the exit");
        const FlagInfo *m2 = flagNamed(w, mod + ":met"), *c2 = flagNamed(w, mod + ":closed");
        bool slotReadsMet = false, slotReadsClosed = false;
        for (const FlagUse &u : m2 != nullptr ? m2->reads : std::vector<FlagUse>()) slotReadsMet = slotReadsMet || u.kind == ItemKind::Slot;
        for (const FlagUse &u : c2 != nullptr ? c2->reads : std::vector<FlagUse>()) slotReadsClosed = slotReadsClosed || u.kind == ItemKind::Slot;
        if (!slotReadsMet || !slotReadsClosed) return fail(err, "the Flags index does not count the slots' conditions");
        std::printf("studio: behaviour: slot conditions, event %s (%d commands, 1 talk) started by %s; Flags counts the slots' reads\n", eventId.c_str(), static_cast<int>(es.rows.size()), itemOf(w, trig)->id);

        std::string evJson = rowJson(scriptOf(*itemOf(w, ev)).rows[0]);
        Snapshot slotDone = snapshotOf(w, trig);
        EventScript scriptDone = scriptOf(*itemOf(w, ev));
        ModTexts textsDone = w.texts;
        Behaviour exitDone = behaviourOf(*itemOf(w, exitRef));
        int steps2 = 0;
        while (w.history.undoDepth() > baseDepth) {
            w.history.undo(w);
            steps2++;
        }
        if (w.stage.slots.n != slots0 || w.stage.events.n != events0 || behaviourOf(*itemOf(w, exitRef)).conditions.size() != had) return fail(err, "undo did not take the slot and event edits back");
        while (w.history.canRedo()) w.history.redo(w);
        if (!(behaviourOf(*itemOf(w, trig)) == slotDone.b) || !(scriptOf(*itemOf(w, ev)) == scriptDone) || !(w.texts == textsDone) || !(behaviourOf(*itemOf(w, exitRef)) == exitDone))
            return fail(err, "redo did not give back the slot and event edits");
        std::printf("studio: behaviour: undid %d slot/event steps and redid them (same)\n", steps2);

        if (!saveStageAndTexts(w, err)) return false;
        w.history.markClean();
        { // the stage.json holds only the raw rows the game reads, never the names
            const std::string saved = fileOf(w.dir + "/stage.json");
            const char *want[] = {"[\"command\", 803, 805, 2]", "[\"command\", 804, 807, 2]", "[\"command\", 803, 806, 2]", "[\"command\", 813, 824, 2]", "[\"command\", 813, 823, 1]", "[\"command\", 813, 882, 2]", "[\"command\", 826, 841, 2]", "[\"command\", 848, 7, 8]", "[\"command\", 813, 1, 0]"};
            for (const char *x : want)
                if (saved.find(x) == std::string::npos) return fail(err, std::string("stage.json lacks the raw row ") + x);
            if (saved.find("\"balloon") != std::string::npos || saved.find("item-signal") != std::string::npos || saved.find("field-command") != std::string::npos || saved.find("stage-command") != std::string::npos || saved.find("\"lift\"") != std::string::npos) return fail(err, "stage.json holds a preset name");
            std::printf("studio: behaviour: balloon, balloon-close and item-signal rows saved as the raw command rows; no preset name in stage.json\n");
        }
        std::unique_ptr<StageView> nv2 = openStageView(w.mod, w.name, w.dir, err);
        if (nv2 == nullptr) return false;
        pv = std::move(nv2);
        StageView &r2 = *pv;
        if (r2.stage.events.n != events0 + 1 || r2.stage.slots.n != slots0 + 1) return fail(err, "the reloaded stage lost the new event or exit");
        if (!(scriptOf(r2.stage.events.v[r2.stage.events.n - 1]) == scriptDone)) return fail(err, "the reloaded script differs from the saved one");
        if (!(behaviourOf(r2.stage.slots.v[r2.stage.slots.n - 1]) == slotDone.b) || !(behaviourOf(r2.stage.slots.v[0]) == exitDone)) return fail(err, "the reloaded slot conditions differ from the saved ones");
        if (!(r2.texts == textsDone)) return fail(err, "the reloaded texts differ after the event edits");
        if (r2.errors != 0) return fail(err, "the saved stage has " + std::to_string(r2.errors) + " errors");
        std::printf("studio: behaviour: saved and reloaded: event %s script %s..., exit %s with %d conditions; %d errors\n", eventId.c_str(), evJson.c_str(),
                    r2.stage.slots.v[r2.stage.slots.n - 1].id, static_cast<int>(behaviourOf(r2.stage.slots.v[r2.stage.slots.n - 1]).conditions.size()), r2.errors);
        std::printf("studio: behaviour event %s\n", eventId.c_str());
    }
    std::printf("studio: behaviour script ok\n");
    return true;
}
