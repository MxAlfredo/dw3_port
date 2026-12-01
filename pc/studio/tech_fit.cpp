// What a technique's script asks of a fighter; see tech_fit.h.
#include "tech_fit.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>

#include "i18n.h"
#include "records_model.h"
#include "tech_script_names.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
#include "../shim/model_export.h"
}

namespace fs = std::filesystem;

namespace {

void addUnique(std::vector<int> &v, int x) {
    if (std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
}

std::string listOf(const std::vector<int> &v) {
    std::string out;
    for (int x : v) out += (out.empty() ? "" : ", ") + std::to_string(x);
    return out;
}

bool screenPos(const ScriptCmd &c) { return c.pos[2] == 0x7FFF || c.pos[2] == -1; } // sprite_anim.c: a screen position

} // namespace

TechTag techCommandTag(const ScriptCmd &c) {
    TechTag t;
    switch (c.op) {
    case SCRIPT_EFFECT:
        t.reusable = true;
        t.reusableWhat = trf("sprite effect %d", c.id);
        if (c.sub == 0 && !screenPos(c)) {
            t.bound = true;
            t.boundWhat = tr("fixed position");
        }
        break;
    case SCRIPT_EFFECT_MODEL:
        t.reusable = true;
        t.reusableWhat = trf("effect model %d", c.id);
        if (c.sub == 0) {
            t.bound = true;
            t.boundWhat = tr("fixed position");
        }
        break;
    case SCRIPT_STAGE:
        if (c.id != -1) {
            t.reusable = true;
            t.reusableWhat = trf("stage %d", c.id);
        }
        break;
    case SCRIPT_SOUND:
        t.reusable = true;
        t.reusableWhat = trf("sound %d", c.id);
        break;
    case SCRIPT_MODEL:
        t.bound = true;
        switch (c.sub) {
        case 0:
            if (c.id >= 2) t.boundWhat = trf("motion slot %d", c.id);
            else t.bound = false; // idle and "wait for the motion"
            break;
        case 3:
        case 7:
        case 8: t.boundWhat = tr("move"); break;
        case 4: t.boundWhat = tr("turn"); break;
        case 5:
            if (c.id >= 1) t.boundWhat = trf("jump of kind %d", c.id);
            else t.bound = false; // "wait for the jump"
            break;
        case 6: t.boundWhat = trf("the model of fighter %d", c.nargs > 2 ? c.args[2] : 0); break;
        default: t.bound = false; break; // show, hide, remove
        }
        break;
    case SCRIPT_CAMERA:
        t.bound = true;
        t.boundWhat = c.sub == 1 ? tr("camera view of its own") : trf("camera shot %d", c.id);
        break;
    default: break; // wait, hit, fade, nop, the closing command: timing
    }
    return t;
}

TechNeeds techNeeds(const TechScript &s, bool casterPartner) {
    TechNeeds n;
    if (!s.ok) return n;
    n.ok = true;
    std::set<int> shots;
    for (const ScriptCmd &c : s.cmds) {
        const TechTag t = techCommandTag(c);
        if (t.reusable) n.reusableCmds++;
        if (t.bound) n.boundCmds++;
        if (t.reusable && t.bound) n.bothCmds++;
        if (!t.reusable && !t.bound) n.neutralCmds++;
        switch (c.op) {
        case SCRIPT_EFFECT:
            addUnique(n.sprites, c.id);
            if (c.sub == 0 && !screenPos(c)) n.fixedPositions++;
            break;
        case SCRIPT_EFFECT_MODEL:
            addUnique(n.effectModels, c.id);
            if (c.sub == 0) n.fixedPositions++;
            break;
        case SCRIPT_STAGE:
            if (c.id != -1) addUnique(n.stages, c.id);
            break;
        case SCRIPT_SOUND: addUnique(n.sounds, c.id); break;
        case SCRIPT_MODEL:
            if (c.sub == 0 && c.type == 0 && c.id >= 2) addUnique(n.motionSlots, c.id);
            else if (c.sub == 3 || c.sub == 7 || c.sub == 8) n.moves++;
            else if (c.sub == 4) n.turns++;
            else if (c.sub == 5 && c.id >= 1) n.jumps++;
            break;
        case SCRIPT_CAMERA:
            if (c.sub == 1) n.rawCameras++;
            else shots.insert(c.id);
            break;
        default: break;
        }
    }
    for (std::vector<int> *v : {&n.motionSlots, &n.sprites, &n.effectModels, &n.stages, &n.sounds}) std::sort(v->begin(), v->end());
    n.shots.assign(shots.begin(), shots.end());
    n.sideBound = n.rawCameras > 0 || shots.count(4) > 0;
    for (int shot : shots) {
        if (casterPartner && shot >= 1 && shot <= 4) n.casterRows = std::max(n.casterRows, 12); // the partner's own cameras are rows 8..11 of 12
        else if (!casterPartner && shot >= 5 && shot <= 7) n.casterRows = std::max(n.casterRows, shot - 4); // the enemy's rows 0..2
    }
    return n;
}

std::string techReusableText(const TechNeeds &n) {
    std::string out;
    auto add = [&](const char *label, const std::vector<int> &v) {
        if (!v.empty()) out += (out.empty() ? "" : "; ") + std::string(label) + " " + listOf(v);
    };
    add(tr("sprite effects"), n.sprites);
    add(tr("effect models"), n.effectModels);
    add(tr("stages"), n.stages);
    add(tr("sounds"), n.sounds);
    return out.empty() ? std::string(tr("nothing global")) : out;
}

std::string techBoundText(const TechNeeds &n) {
    std::string out;
    auto add = [&](const std::string &text) { out += (out.empty() ? "" : "; ") + text; };
    if (!n.motionSlots.empty()) add(std::string(tr("motion slots")) + " " + listOf(n.motionSlots));
    if (n.jumps > 0) add(trf("%d jumps", n.jumps));
    if (n.moves > 0) add(trf("%d moves", n.moves));
    if (n.turns > 0) add(trf("%d turns", n.turns));
    if (!n.shots.empty()) add(std::string(tr("camera shots")) + " " + listOf(n.shots));
    if (n.rawCameras > 0) add(trf("%d camera views of its own", n.rawCameras));
    if (n.fixedPositions > 0) add(trf("%d effects at fixed positions", n.fixedPositions));
    return out.empty() ? std::string(tr("nothing of its own")) : out;
}

// ---- the fighters ----

namespace {

struct DiscHold {
    unsigned char *held = nullptr;
    ~DiscHold() { std::free(held); }
};

const uint8_t *discFile(void *ud, int file, size_t *len) {
    DiscHold *h = static_cast<DiscHold *>(ud);
    std::free(h->held);
    h->held = digimonExtDiscFile(file, len);
    return h->held;
}

} // namespace

const std::vector<FighterCaps> &techOriginalFighters() {
    static std::vector<FighterCaps> all;
    static bool done = false;
    if (done) return all;
    if (!recordDiscReady()) return all; // without the disc nothing is read (and nothing is cached: the disc may come later)
    done = true;
    DiscHold hold;
    const ModelExportIo io = {discFile, &hold};
    int ids[1024];
    const int n = modelExportIds(&io, ids, 1024);
    for (int i = 0; i < n; i++) {
        ModelExportInfo info;
        char err[160];
        if (modelExportInfo(&io, ids[i], &info, err, sizeof err) != 0) continue;
        FighterCaps f;
        f.ok = true;
        f.ref = "dw3:digimon/" + std::to_string(ids[i]);
        f.name = recordDigimonName(ids[i]);
        if (f.name.empty()) f.name = trf("Fighter %d", ids[i]);
        f.partner = !info.enemy;
        f.slots = info.slots;
        f.cameraRows = info.cameras;
        all.push_back(f);
    }
    std::sort(all.begin(), all.end(), [](const FighterCaps &a, const FighterCaps &b) { return std::atoi(a.ref.c_str() + 12) < std::atoi(b.ref.c_str() + 12); });
    return all;
}

bool techModFighter(const std::string &mod, const std::string &key, FighterCaps &out, std::string &why) {
    out = FighterCaps();
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty()) {
        why = "no mod";
        return false;
    }
    RecordDoc d;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + key, nullptr, why)) return false;
    EffectiveModel eff;
    if (!modelEffective(mod, dir, key, d.partnerFacet(), eff) || !eff.ok) {
        why = eff.why;
        return false;
    }
    out.ok = true;
    out.mod = true;
    out.ref = mod + ":" + key;
    out.name = key;
    out.partner = d.partnerFacet();
    for (size_t s = 0; s < eff.slots.size() && s < 64; s++)
        if (eff.slots[s].origin != SlotOrigin::Missing) out.slots |= static_cast<uint64_t>(1) << s;
    const int cam = modelCameraFighter(dir, key);
    ModelCameras c;
    std::string cw;
    out.cameraRows = cam >= 0 && modelCamerasOf(cam, c, cw) ? static_cast<int>(c.rows.size()) : out.partner ? 12 : 3; // without the export: the facet's table
    return true;
}

std::vector<FighterCaps> techModFighters(const std::string &mod) {
    std::vector<FighterCaps> out;
    const std::string dir = recordModDir(mod);
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(fs::path(dir) / "digimon", ec)) return out;
    std::vector<std::string> keys;
    for (const auto &e : fs::directory_iterator(fs::path(dir) / "digimon", ec))
        if (e.is_directory(ec) && fs::exists(e.path() / "digimon.json", ec)) keys.push_back(e.path().filename().string());
    std::sort(keys.begin(), keys.end());
    for (const std::string &k : keys) {
        FighterCaps f;
        std::string why;
        if (techModFighter(mod, k, f, why)) out.push_back(f);
    }
    return out;
}

TechFit techFitOn(const TechNeeds &n, bool scriptPartner, const FighterCaps &f) {
    TechFit r;
    auto has = [&](int slot) { return slot >= 64 || (f.slots >> slot & 1) != 0; };
    r.missingSlots = techMissingSlotsFrom(n.motionSlots, has);
    r.needsMirror = f.partner != scriptPartner;
    r.cannotMirror = r.needsMirror && n.sideBound;
    int rows = n.casterRows;
    if (r.needsMirror) { // the shots turn into the other side's: a partner's 1-3 and an enemy's 5-7 are the same shot of the other fighter
        bool sideShots = false;
        for (int s : n.shots) sideShots = sideShots || (s >= 1 && s <= 7);
        rows = sideShots ? (f.partner ? 12 : 3) : 0;
    }
    r.camerasMissing = rows > f.cameraRows;
    r.usable = r.missingSlots.empty() && !r.camerasMissing && !r.cannotMirror;
    return r;
}

TechFitReport techFitReport(const TechNeeds &n, bool scriptPartner, const std::vector<FighterCaps> &modFighters) {
    TechFitReport rep;
    rep.needs = n;
    rep.scriptPartner = scriptPartner;
    std::map<int, int> lacked;
    for (const FighterCaps &f : techOriginalFighters()) {
        rep.originals++;
        const TechFit fit = techFitOn(n, scriptPartner, f);
        if (fit.usable) {
            rep.originalsUsable++;
            if (rep.usableOriginals.size() < 12) rep.usableOriginals.push_back(std::atoi(f.ref.c_str() + 12));
        } else {
            for (int s : fit.missingSlots) lacked[s]++;
            if (fit.cannotMirror && fit.missingSlots.empty() && !fit.camerasMissing) rep.originalsWrongSide++;
        }
    }
    for (const auto &kv : lacked) rep.lackedSlots.push_back({kv.first, kv.second});
    std::stable_sort(rep.lackedSlots.begin(), rep.lackedSlots.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (const FighterCaps &f : modFighters) rep.mods.push_back({f, techFitOn(n, scriptPartner, f)});
    return rep;
}

// ---- the original techniques ----

namespace {

struct OriginalTechUsers {
    bool loaded = false;
    std::map<int, int> firstUser; // tech -> the lowest fighter that lists it
    std::map<int, std::vector<int>> allUsers; // tech -> every fighter that lists it, ascending
    std::vector<int> techs;
    std::set<int> partners;
};

OriginalTechUsers &users() {
    static OriginalTechUsers u;
    if (u.loaded) return u;
    u.loaded = true;
    const std::string dir = recordDataDir() + "/content/";
    auto parse = [&](const char *file, ExtJson &j) {
        const std::string text = recordReadFile(dir + file);
        j = ExtJson();
        return !text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0;
    };
    ExtJson j;
    if (parse("techs.json", j)) {
        const ExtJson *e = extJsonGet(&j, "entries");
        for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++)
            if (std::string(e->keys[i]).rfind("dw3:tech/", 0) == 0) u.techs.push_back(std::atoi(e->keys[i] + 9));
        extJsonFree(&j);
    }
    std::sort(u.techs.begin(), u.techs.end());
    if (parse("digimon.json", j)) {
        const ExtJson *e = extJsonGet(&j, "entries");
        std::vector<std::pair<int, const ExtJson *>> rows;
        for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++)
            if (std::string(e->keys[i]).rfind("dw3:digimon/", 0) == 0) rows.push_back({std::atoi(e->keys[i] + 12), &e->v[i]});
        std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        auto note = [&](int fighter, const std::string &ref) {
            if (ref.rfind("dw3:tech/", 0) != 0) return;
            const int t = std::atoi(ref.c_str() + 9);
            if (t > 0 && u.firstUser.find(t) == u.firstUser.end()) u.firstUser[t] = fighter;
            if (t > 0 && (u.allUsers[t].empty() || u.allUsers[t].back() != fighter)) u.allUsers[t].push_back(fighter);
        };
        for (const auto &r : rows) {
            const ExtJson *kind = extJsonGet(r.second, "kind");
            if (kind != nullptr && kind->t == 1 && kind->str != nullptr && std::string(kind->str) == "partner") u.partners.insert(r.first);
            const ExtJson *skills = extJsonGet(r.second, "skills");
            for (int i = 0; skills != nullptr && skills->t == 2 && i < skills->n; i++) {
                const ExtJson *t = extJsonGet(&skills->v[i], "tech");
                if (t != nullptr && t->t == 1 && t->str != nullptr) note(r.first, t->str);
            }
            const ExtJson *techs = extJsonGet(r.second, "techs");
            for (int i = 0; techs != nullptr && techs->t == 2 && i < techs->n; i++)
                if (techs->v[i].t == 1 && techs->v[i].str != nullptr) note(r.first, techs->v[i].str);
        }
        extJsonFree(&j);
    }
    return u;
}

int effectTicksCb(void *, int) { return -1; }
int jumpTicksCb(void *, int kind) { return battleJumpTicks(kind); }

} // namespace

std::vector<int> techOriginalTechs() { return users().techs; }

std::vector<int> techOriginalUsers(int tech) {
    const OriginalTechUsers &u = users();
    const auto it = u.allUsers.find(tech);
    return it == u.allUsers.end() ? std::vector<int>() : it->second;
}

bool techOriginalScript(int tech, TechScript &out, int &caster, bool &casterPartner, std::string &why) {
    out = TechScript();
    const OriginalTechUsers &u = users();
    const auto it = u.firstUser.find(tech);
    TechScriptData data;
    if (it == u.firstUser.end()) {
        why = tr("No original fighter uses this technique.");
        return false;
    }
    if (!recordTechScriptData(tech, data) || data.script < 0 || data.script >= 18) {
        why = tr("The Studio cannot tell this technique's script.");
        return false;
    }
    caster = it->second;
    casterPartner = u.partners.count(caster) > 0;
    ScriptContext ctx{};
    ctx.script = data.script;
    ctx.enemy = casterPartner ? 0 : 1;
    ctx.effect = data.effect;
    ctx.stage = data.stage;
    ctx.sound = data.sound;
    ctx.effectTicks = effectTicksCb; // lengths are not needed to tell what a script asks for
    ctx.jumpTicks = jumpTicksCb;
    return fighterScriptDecode(caster, data.script, &ctx, out);
}
