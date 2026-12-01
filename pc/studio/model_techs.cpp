// The techniques of a Digimon and their motion slots; see model_techs.h.
#include "model_techs.h"

#include <cstdlib>
#include <filesystem>

#include "i18n.h"
#include "records_model.h"

extern "C" {
#include "../core/json.h"
#include "../shim/preview_args.h"
}

namespace fs = std::filesystem;

namespace {

bool digits(const std::string &s) {
    if (s.empty()) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

int originalTechOf(const std::string &ref) {
    if (digits(ref)) return std::atoi(ref.c_str());
    return ref.rfind("dw3:tech/", 0) == 0 && digits(ref.substr(9)) ? std::atoi(ref.c_str() + 9) : 0;
}

std::string strMember(const ExtJson *o, const char *key) {
    const ExtJson *v = extJsonGet(o, key);
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

bool parseFile(const std::string &path, ExtJson &j) {
    const std::string text = recordReadFile(path);
    j = ExtJson();
    return !text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0;
}

namespace {
// One entry of the form's "model.scripts": slot `script` plays slot `slot` of fighter `from`'s archive, or (W37e, file not empty) the mod's own script file.
struct ScriptOver {
    int script = -1, from = -1, slot = -1;
    std::string file; // absolute path of digimon/<key>/<file>
};
} // namespace

// The fighter whose effects archive animates the Digimon, and which member says so.
void effectsOf(const std::string &dir, const std::string &key, int baseId, int &fighter, std::string &via, std::vector<ScriptOver> &overrides) {
    fighter = baseId;
    via = "base";
    ExtJson j;
    if (parseFile(dir + "/digimon/" + key + "/digimon.json", j)) {
        const ExtJson *m = extJsonGet(&j, "model");
        if (m != nullptr && m->t == 1 && m->str != nullptr && std::string(m->str).rfind("dw3:digimon/", 0) == 0) {
            const int id = ModelDoc::fighterId(m->str);
            if (id >= 0) {
                fighter = id;
                via = "model";
            }
        } else if (m != nullptr && m->t == 2) {
            const int eff = ModelDoc::fighterId(strMember(m, "effects")), from = ModelDoc::fighterId(strMember(m, "from"));
            if (eff >= 0) {
                fighter = eff;
                via = "effects donor";
            } else if (from >= 0) {
                fighter = from;
                via = "template";
            }
            const ExtJson *sc = extJsonGet(m, "scripts");
            for (int i = 0; sc != nullptr && sc->t == 2 && i < sc->n; i++) {
                const ExtJson *src = &sc->v[i];
                const ExtJson *sl = extJsonGet(src, "slot");
                const int f = ModelDoc::fighterId(strMember(src, "from"));
                const std::string file = strMember(src, "file");
                if (f >= 0 && sl != nullptr && sl->t == 0) overrides.push_back({std::atoi(sc->keys[i]), f, static_cast<int>(sl->num), ""});
                else if (!file.empty()) overrides.push_back({std::atoi(sc->keys[i]), -1, -1, dir + "/digimon/" + key + "/" + file});
            }
        }
        extJsonFree(&j);
    }
    if (via != "base") return;
    // an own model/ folder: its model.json's effects, else its template, else the original's it starts from
    ExtJson mj;
    if (!parseFile(dir + "/digimon/" + key + "/model/model.json", mj)) return;
    int eff = ModelDoc::fighterId(strMember(&mj, "effects")), tpl = ModelDoc::fighterId(strMember(&mj, "template"));
    const std::string from = strMember(&mj, "from");
    extJsonFree(&mj);
    if ((eff < 0 || tpl < 0) && from.rfind("dw3:model/", 0) == 0) {
        const std::string folder = ModelDoc::originalFolder(std::atoi(from.c_str() + 10));
        ExtJson oj;
        if (!folder.empty() && parseFile(folder + "/model.json", oj)) {
            if (eff < 0) eff = ModelDoc::fighterId(strMember(&oj, "effects"));
            if (tpl < 0) tpl = ModelDoc::fighterId(strMember(&oj, "template"));
            extJsonFree(&oj);
        }
    }
    if (eff >= 0) {
        fighter = eff;
        via = "model.json effects";
    } else if (tpl >= 0) {
        fighter = tpl;
        via = "model.json template";
    }
}

// What the technique gives its script: an original's from the export, a mod technique's from its record (its base's values and its own overrides). script -1 when
// neither can be read.
TechScriptData scriptDataOf(const std::string &ref, const ContentIndex &names) {
    TechScriptData out;
    const int tech = originalTechOf(ref);
    if (tech > 0) {
        recordTechScriptData(tech, out);
        return out;
    }
    const size_t colon = ref.find(':');
    if (colon == std::string::npos) return out;
    RecordDoc t;
    std::string why;
    if (!t.open(ref.substr(0, colon), ContentType::Tech, ref, &names, why)) return out;
    auto value = [&](const char *field, int fallback) {
        const int f = t.fieldOf(field);
        return f < 0 ? fallback : static_cast<int>(t.result(f));
    };
    out.script = value("script", -1);
    out.effect = value("scriptEffect", 0);
    out.sound = value("scriptSound", 0);
    out.stage = value("element", 0) >= 2 || value("family", 0) >= 2 ? value("scriptStage", -1) : -1;
    return out;
}

} // namespace

namespace {

// One technique of a Digimon as a row: what it gives its script, whose archive plays it (the "scripts" overrides included) and the motion slots that script asks for.
TechRow makeRow(const std::string &ref, const std::string &label, const ContentIndex &names, int effectsFighter, bool partner, const std::vector<ScriptOver> &overrides) {
    TechRow row;
    row.ref = ref;
    row.label = label;
    const size_t colon = ref.find(':');
    const bool original = digits(ref) || ref.rfind("dw3:", 0) == 0;
    const ContentEntry *e = contentAt(names, ContentType::Tech, original || colon == std::string::npos ? "" : ref.substr(0, colon), digits(ref) ? "dw3:tech/" + ref : ref);
    if (e != nullptr) row.title = e->title;
    const TechScriptData data = scriptDataOf(ref, names);
    row.script = data.script;
    row.effect = data.effect;
    row.stage = data.stage;
    row.sound = data.sound;
    row.effectsFighter = effectsFighter;
    auto has = [&](int script, bool &over, int &from, int &slot) {
        for (const auto &o : overrides)
            if (o.script == script) {
                over = true;
                from = o.from;
                slot = o.slot;
                if (o.file.empty()) return recordFighterHasScript(from, slot);
                if (script == row.script) row.scriptFile = o.file;
                return 1;
            }
        return recordFighterHasScript(effectsFighter, script);
    };
    if (row.script >= 0) {
        row.effectsHas = has(row.script, row.overridden, row.overFrom, row.overSlot);
        row.slots = motionSlotsOfScript(row.script);
        if (partner && row.script == 5) row.swapScripts = {6, 8};
        else if (partner && row.script == 6) row.swapScripts = {8};
        for (int sw : row.swapScripts) {
            for (int slot : motionSlotsOfScript(sw)) row.swapSlots.push_back(slot);
            bool o = false;
            int f = -1, sl = -1;
            if (has(sw, o, f, sl) == 0) row.swapNoScript.push_back(sw);
        }
    }
    return row;
}

} // namespace

bool modelTechniques(const std::string &mod, const std::string &key, const ContentIndex &names, TechReport &out) {
    out = TechReport();
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty()) {
        out.why = "no mod";
        return false;
    }
    RecordDoc d;
    std::string why;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + key, &names, why)) {
        out.why = why;
        return false;
    }
    out.partner = d.partnerFacet();
    std::vector<ScriptOver> overrides;
    effectsOf(dir, key, d.baseId(), out.effectsFighter, out.effectsVia, overrides);
    for (int r = 0; r < d.refs(); r++) {
        if (!d.ref(r).tech) continue;
        const std::string ref = d.refResult(r);
        if (ref.empty() || ref == "0") continue;
        out.rows.push_back(makeRow(ref, d.ref(r).plain, names, out.effectsFighter, out.partner, overrides));
    }
    out.ok = true;
    return true;
}

bool techRowFor(const std::string &mod, const std::string &key, const std::string &techRef, const ContentIndex &names, TechRow &row, bool &partner, std::string &why) {
    row = TechRow();
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty() || techRef.empty() || techRef == "0") {
        why = "no mod";
        return false;
    }
    RecordDoc d;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + key, &names, why)) return false;
    partner = d.partnerFacet();
    int fighter = -1;
    std::string via;
    std::vector<ScriptOver> overrides;
    effectsOf(dir, key, d.baseId(), fighter, via, overrides);
    row = makeRow(techRef, std::string(), names, fighter, partner, overrides);
    return true;
}

TechRow techRowOriginal(int fighter, const std::string &techRef, const ContentIndex &names, bool partner) {
    return makeRow(techRef, std::string(), names, fighter, partner, std::vector<ScriptOver>());
}

std::vector<int> techMissingSlotsFrom(const std::vector<int> &needed, const std::function<bool(int)> &hasMotion) {
    std::vector<int> out;
    for (int s : needed)
        if (s >= 0 && s < MV_SLOTS && !hasMotion(s)) out.push_back(s);
    return out;
}

std::vector<int> techMissingSlots(const TechRow &row, const EffectiveModel &model, bool includeSwap) {
    // a slot the model has no entry for counts as missing; a slot past the table is not asked (as before)
    auto has = [&](int slot) { return slot >= static_cast<int>(model.slots.size()) || model.slots[static_cast<size_t>(slot)].origin != SlotOrigin::Missing; };
    std::vector<int> out = techMissingSlotsFrom(row.slots, has);
    if (includeSwap) {
        const std::vector<int> swap = techMissingSlotsFrom(row.swapSlots, has);
        out.insert(out.end(), swap.begin(), swap.end());
    }
    return out;
}

bool techPlayCommand(const std::string &mod, const std::string &key, const TechRow &row, const std::string &exe, const std::string &disc, TechPlay &out, std::string &why, bool enemy, const std::string &target) {
    out = TechPlay();
    if (row.script < 0 || row.script >= PREVIEW_SCRIPT_COUNT) {
        why = row.script < 0 ? tr("The Studio cannot tell this technique's script, so the game has nothing to play.") : trf("Script %d is not one of the 18 of an archive of effects (0 to 17).", row.script);
        return false;
    }
    if (row.effectsHas == 0) {
        why = tr("That effects archive has no script in this slot: the game would read garbage. Pick another effects donor or take the script from another fighter (\"scripts\").");
        return false;
    }
    if (exe.empty()) {
        why = tr("The Studio could not find its own program to start the game with.");
        return false;
    }
    if (disc.empty()) {
        why = tr("The game does not know your disc yet, so it cannot be started from here.\nStart the game once with your disc (run the game and pick the .bin or .cue when it asks), or start the Studio as\n  boot \"<your disc>.bin\" --studio\nand try again.");
        return false;
    }
    char names[6][32], values[6][96];
    const std::string fighter = mod + ":" + key;
    const int n = previewEnv(fighter.c_str(), -1, row.ref.c_str(), enemy ? 1 : 0, target.empty() ? nullptr : target.c_str(), names, values, 6);
    for (int i = 0; i < n; i++) out.env.push_back({names[i], values[i]});
    out.args = {exe, disc, "--preview-technique"};
    return true;
}
