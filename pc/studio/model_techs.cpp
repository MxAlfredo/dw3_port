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

// The fighter whose effects archive animates the Digimon, and which member says so.
void effectsOf(const std::string &dir, const std::string &key, int baseId, int &fighter, std::string &via, std::vector<std::pair<int, std::pair<int, int>>> &overrides) {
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
                if (f >= 0 && sl != nullptr && sl->t == 0) overrides.push_back({std::atoi(sc->keys[i]), {f, static_cast<int>(sl->num)}});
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

int scriptOf(const std::string &ref, const ContentIndex &names) {
    const int tech = originalTechOf(ref);
    if (tech > 0) return recordTechScript(tech);
    const size_t colon = ref.find(':');
    if (colon == std::string::npos) return -1;
    RecordDoc t;
    std::string why;
    if (!t.open(ref.substr(0, colon), ContentType::Tech, ref, &names, why)) return -1;
    const int f = t.fieldOf("script");
    return f < 0 ? -1 : static_cast<int>(t.result(f));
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
    std::vector<std::pair<int, std::pair<int, int>>> overrides;
    effectsOf(dir, key, d.baseId(), out.effectsFighter, out.effectsVia, overrides);
    for (int r = 0; r < d.refs(); r++) {
        if (!d.ref(r).tech) continue;
        const std::string ref = d.refResult(r);
        if (ref.empty() || ref == "0") continue;
        TechRow row;
        row.ref = ref;
        row.label = d.ref(r).plain;
        const size_t colon = ref.find(':');
        const bool original = digits(ref) || ref.rfind("dw3:", 0) == 0;
        const ContentEntry *e = contentAt(names, ContentType::Tech, original || colon == std::string::npos ? "" : ref.substr(0, colon), digits(ref) ? "dw3:tech/" + ref : ref);
        if (e != nullptr) row.title = e->title;
        row.script = scriptOf(ref, names);
        row.effectsFighter = out.effectsFighter;
        auto has = [&](int script, bool &over, int &from, int &slot) {
            for (const auto &o : overrides)
                if (o.first == script) {
                    over = true;
                    from = o.second.first;
                    slot = o.second.second;
                    return recordFighterHasScript(from, slot);
                }
            return recordFighterHasScript(out.effectsFighter, script);
        };
        if (row.script >= 0) {
            row.effectsHas = has(row.script, row.overridden, row.overFrom, row.overSlot);
            row.slots = motionSlotsOfScript(row.script);
            if (out.partner && row.script == 5) row.swapScripts = {6, 8};
            else if (out.partner && row.script == 6) row.swapScripts = {8};
            for (int s : row.swapScripts) {
                for (int slot : motionSlotsOfScript(s)) row.swapSlots.push_back(slot);
                bool o = false;
                int f = -1, sl = -1;
                if (has(s, o, f, sl) == 0) row.swapNoScript.push_back(s);
            }
        }
        out.rows.push_back(row);
    }
    out.ok = true;
    return true;
}

std::vector<int> techMissingSlots(const TechRow &row, const EffectiveModel &model, bool includeSwap) {
    std::vector<int> out;
    auto scan = [&](const std::vector<int> &slots) {
        for (int s : slots)
            if (s >= 0 && s < static_cast<int>(model.slots.size()) && model.slots[static_cast<size_t>(s)].origin == SlotOrigin::Missing) out.push_back(s);
    };
    scan(row.slots);
    if (includeSwap) scan(row.swapSlots);
    return out;
}

bool techPlayCommand(const std::string &mod, const std::string &key, const TechRow &row, const std::string &exe, const std::string &disc, TechPlay &out, std::string &why) {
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
    const int n = previewEnv(fighter.c_str(), -1, row.ref.c_str(), 0, nullptr, names, values, 6);
    for (int i = 0; i < n; i++) out.env.push_back({names[i], values[i]});
    out.args = {exe, disc, "--preview-technique"};
    return true;
}
