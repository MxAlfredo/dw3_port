// The "New Digimon" template; see new_digimon.h.
#include "new_digimon.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

#include "dna_model.h"
#include "i18n.h"
#include "model_doc.h"
#include "pickers.h"
#include "model_techs.h"
#include "original_copy.h"

extern "C" {
#include "../core/json.h"
}

namespace fs = std::filesystem;

namespace {

bool fileExists(const fs::path &p) {
    std::error_code ec;
    return fs::exists(p, ec);
}

bool folderHasFiles(const fs::path &p) {
    std::error_code ec;
    for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) return true;
    return false;
}

std::string ownKey(const std::string &mod, const std::string &ref) { return ref.rfind(mod + ":", 0) == 0 ? ref.substr(mod.size() + 1) : ""; }

// The motion slots a battle can fall back on, best first: the generic attack (14, what the example pack fills with), the two idles, then whatever the donor has.
int pickFillSlot(const EffectiveModel &eff) {
    auto has = [&](int s) { return s >= 0 && s < static_cast<int>(eff.slots.size()) && (eff.slots[static_cast<size_t>(s)].origin == SlotOrigin::Inherited || eff.slots[static_cast<size_t>(s)].origin == SlotOrigin::Own); };
    for (int c : {14, 0, 1})
        if (has(c)) return c;
    for (int s = 0; s < static_cast<int>(eff.slots.size()); s++)
        if (has(s)) return s;
    return -1;
}

std::string slotList(const std::vector<int> &slots) {
    std::string out;
    for (int s : slots) out += (out.empty() ? "" : ", ") + std::to_string(s);
    return out;
}

} // namespace

bool newDigimonModelSetup(RecordDoc &form, const std::string &mod, const std::string &key, int baseId, int modelFrom, bool own, bool partner, std::string &why) {
    (void)partner;
    if (own) {
        const std::string dir = recordModDir(mod);
        return modelCreate(dir, key, modelFrom > 0 ? modelFrom : baseId, why);
    }
    const std::string base = std::to_string(baseId), look = std::to_string(modelFrom > 0 ? modelFrom : baseId);
    const std::string ids[RecordDoc::kDonors] = {base, look, look, base}; // from, model, motions, effects
    for (int d = 0; d < RecordDoc::kDonors; d++)
        if (!form.setDonor(d, ids[d], why)) return false;
    return true;
}

bool newDigimonFill(const std::string &mod, const std::string &key, const ContentIndex &ix, int &slot, std::string &why) {
    slot = -1;
    RecordDoc d;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + key, &ix, why)) return false;
    if (!d.hasModel()) return true; // the base's model or the form's own: nothing by reference to fill
    if (d.fill() >= 0) {
        slot = d.fill();
        return true;
    }
    EffectiveModel eff;
    if (!modelEffective(mod, recordModDir(mod), key, d.partnerFacet(), eff) || !eff.ok) return true; // no disc or no export: the checklist says it cannot tell
    if (eff.count(SlotOrigin::Missing) == 0) return true;
    const int pick = pickFillSlot(eff);
    if (pick < 0) {
        why = tr("The motions donor has no animation at all, so there is nothing for the empty slots to play. Pick another motions donor.");
        return true;
    }
    if (!d.setFill(pick, why) || !d.save(why)) return false;
    slot = pick;
    return true;
}

EvoRange newDigimonOriginalEvoRange(bool laterLinks) {
    static std::map<bool, EvoRange> cache;
    static std::string forDir;
    if (forDir != recordDataDir()) {
        forDir = recordDataDir();
        cache.clear();
    }
    const auto found = cache.find(laterLinks);
    if (found != cache.end()) return found->second;
    EvoRange r;
    for (const PartnerChoice &c : partnerOriginalChoices()) {
        const int id = std::atoi(c.ref.substr(c.ref.rfind('/') + 1).c_str());
        PartnerDoc p;
        std::string why;
        if (!p.open("", partnerFolderOfId(id), false, nullptr, why) || !p.openEvoTable("", why)) continue;
        for (int i = 0; i < PartnerDoc::kSlots; i++) {
            const PartnerDoc::Slot s = p.evoSlot(i);
            if (s.form == 0 || s.stat != 7) continue; // 7: the partner's level
            if ((s.need1 != 0 || s.need2 != 0) != laterLinks) continue;
            r.lo = r.known ? std::min(r.lo, s.value) : s.value;
            r.hi = r.known ? std::max(r.hi, s.value) : s.value;
            r.known = true;
        }
    }
    cache[laterLinks] = r;
    return r;
}

namespace {

using Placements = std::map<int, std::map<int, std::string>>; // encounter -> slot -> the slot's JSON (re-written as it was)

// content/encounters.json as the placements it holds; the rest of the file is kept as the loader reads it. False with a reason when it is not JSON.
bool readPlacements(const std::string &file, Placements &rows, std::string &why) {
    const std::string text = recordReadFile(file);
    if (text.empty()) return true;
    ExtJson j;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) {
        why = tr("content/encounters.json is not valid JSON: fix or remove it first.");
        return false;
    }
    const ExtJson *encs = extJsonGet(&j, "encounters");
    for (int i = 0; encs != nullptr && encs->t == 2 && i < encs->n; i++) {
        const ExtJson &slots = encs->v[i];
        for (int k = 0; slots.t == 2 && k < slots.n; k++) {
            ExtJsonBuf b;
            std::memset(&b, 0, sizeof b);
            extJsonPutValue(&b, &slots.v[k], 3);
            rows[std::atoi(encs->keys[i])][std::atoi(slots.keys[k])] = b.data != nullptr ? b.data : "";
            extJsonBufFree(&b);
        }
    }
    extJsonFree(&j);
    return true;
}

bool writePlacements(const std::string &file, const Placements &rows, std::string &why) {
    std::string out = "{\n  \"format\": \"encounters-v1\",\n  \"encounters\": {";
    bool firstEnc = true;
    for (const auto &e : rows) {
        if (e.second.empty()) continue;
        out += std::string(firstEnc ? "\n" : ",\n") + "    \"" + std::to_string(e.first) + "\": {";
        bool firstSlot = true;
        for (const auto &s : e.second) {
            out += std::string(firstSlot ? "\n" : ",\n") + "      \"" + std::to_string(s.first) + "\": " + s.second;
            firstSlot = false;
        }
        out += "\n    }";
        firstEnc = false;
    }
    out += "\n  }\n}\n";
    return recordWriteWholeFile(file, out, why);
}

} // namespace

bool newDigimonPlace(const std::string &mod, const std::string &key, const NewPlace &p, std::string &why) {
    std::string kind;
    const std::string dir = recordModDir(mod, &kind);
    if (dir.empty() || kind != "content") {
        why = tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add enemies.");
        return false;
    }
    if (p.encounter < 1 || p.encounter > 334 || p.slot < 1 || p.slot > 3 || p.level < 1 || p.level > 99) {
        why = tr("An encounter is 1 to 334, a slot 1 to 3 and a level 1 to 99.");
        return false;
    }
    const std::string full = mod + ":" + key, file = (fs::path(dir) / "content" / "encounters.json").string();
    Placements rows;
    if (!readPlacements(file, rows, why)) return false;
    std::string &cell = rows[p.encounter][p.slot];
    if (!cell.empty() && cell.find("\"" + full + "\"") == std::string::npos) {
        why = trf("Slot %d of encounter %d already holds another enemy of this mod: pick another slot.", p.slot, p.encounter);
        return false;
    }
    cell = "{ \"enemy\": \"" + full + "\", \"level\": " + std::to_string(p.level) + ", \"hp\": " + std::to_string(p.hp) + ", \"mp\": " + std::to_string(p.mp) + ", \"strength\": " + std::to_string(p.strength) + " }";
    return writePlacements(file, rows, why);
}

std::vector<std::pair<int, int>> newDigimonPlacements(const std::string &mod, const std::string &key) {
    std::vector<std::pair<int, int>> out;
    const std::string dir = recordModDir(mod);
    if (dir.empty()) return out;
    Placements rows;
    std::string why;
    if (!readPlacements((fs::path(dir) / "content" / "encounters.json").string(), rows, why)) return out;
    for (const auto &e : rows)
        for (const auto &s : e.second)
            if (s.second.find("\"" + mod + ":" + key + "\"") != std::string::npos) out.push_back({e.first, s.first});
    return out;
}

bool newDigimonUnplace(const std::string &mod, const std::string &key, int &removed, std::string &why) {
    removed = 0;
    const std::string dir = recordModDir(mod);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    const std::string file = (fs::path(dir) / "content" / "encounters.json").string();
    Placements rows;
    if (!readPlacements(file, rows, why)) return false;
    for (auto &e : rows)
        for (auto it = e.second.begin(); it != e.second.end();) {
            if (it->second.find("\"" + mod + ":" + key + "\"") != std::string::npos) {
                it = e.second.erase(it);
                removed++;
            } else {
                ++it;
            }
        }
    return removed == 0 || writePlacements(file, rows, why);
}

// ---- the checklist ----

namespace {

struct FormInfo {
    std::string key, title;
    bool partner = false;
};

PackStep makeStep(PackStep::State st, const std::string &label, const std::string &detail, const char *id = "") {
    PackStep s;
    s.id = id;
    s.state = st;
    s.label = label;
    s.detail = detail;
    return s;
}

// The model of one form and the techniques it plays, one step each.
void formSteps(const std::string &mod, const FormInfo &f, const ContentIndex &ix, bool disc, std::vector<PackStep> &out) {
    const std::string dir = recordModDir(mod);
    RecordDoc d;
    std::string why;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + f.key, &ix, why)) {
        out.push_back(makeStep(PackStep::Pending, trf("Model of %s", f.title.c_str()), why));
        return;
    }
    const bool own = fileExists(fs::path(dir) / "digimon" / f.key / "model" / "model.json");
    EffectiveModel eff;
    const bool measured = (d.hasModel() || own) && modelEffective(mod, dir, f.key, f.partner, eff) && eff.ok;
    {
        PackStep s = makeStep(PackStep::Done, trf("Model of %s: no empty motion slot", f.title.c_str()), "", "model");
        if (!d.hasModel() && !own) {
            s.detail = tr("it uses its base's model, motions and effects");
        } else if (own) {
            s.detail = measured ? trf("its own model/ folder; %d slots missing", eff.count(SlotOrigin::Missing)) : tr("its own model/ folder (started from an original)");
            if (measured && eff.missingRequired() > 0) {
                s.state = PackStep::Pending;
                s.detail = trf("its own model lacks %d motion slots a battle plays: open it in the 3D model panel and use Inherit the common ones", eff.missingRequired());
                if (f.partner) {
                    s.fix = FixOpenTab;
                    s.fixArg = TabPictures;
                } else {
                    s.fix = FixOpenForm;
                    s.fixKey = f.key;
                }
            }
        } else if (!measured) {
            s.state = disc ? PackStep::Pending : PackStep::Manual;
            s.detail = disc ? eff.why : tr("without the game's disc the Studio cannot measure the borrowed model's motion slots");
        } else if (eff.count(SlotOrigin::Missing) > 0) {
            s.state = PackStep::Pending;
            s.detail = trf("%d motion slots are empty: a battle that plays one reads garbage", eff.count(SlotOrigin::Missing));
            s.fix = FixFill;
            s.fixKey = f.key;
        } else {
            s.detail = d.fill() >= 0 ? trf("the empty motions play: %s", motionSlotName(d.fill()).c_str()) : tr("every slot has a motion");
        }
        out.push_back(s);
    }
    TechReport rep;
    int issues = 0, checked = 0;
    if (modelTechniques(mod, f.key, ix, rep)) {
        for (const TechRow &row : rep.rows) {
            checked++;
            const std::string name = row.title.empty() ? row.ref : row.title;
            int refIndex = -1;
            for (int r = 0; r < d.refs(); r++)
                if (d.ref(r).tech && d.ref(r).plain == row.label) refIndex = r;
            const bool overridden = refIndex >= 0 && !d.ref(refIndex).value.empty();
            std::string reason;
            if (row.effectsHas == 0) {
                reason = trf("the game refuses it: the effects archive of fighter %d has no script %d", row.effectsFighter, row.script);
            } else if (!row.swapNoScript.empty()) {
                reason = trf("the game refuses it: the effects archive lacks the script %d it may switch to", row.swapNoScript[0]);
            }
            if (!reason.empty()) {
                issues++;
                PackStep s = makeStep(PackStep::Pending, trf("Technique %s of %s: the model can play it", name.c_str(), f.title.c_str()), reason, "tech-bad");
                if (overridden) {
                    s.fix = FixKeepBaseTech;
                    s.fixKey = f.key;
                    s.fixArg = refIndex;
                    s.detail += std::string("  ") + tr("(fix: go back to the base's technique in this slot)");
                } else {
                    s.detail += std::string("  ") + tr("(fix: pick another technique in this slot, or another effects donor, in the form's Techniques)");
                    if (f.partner) {
                        s.fix = FixOpenTab;
                        s.fixArg = TabTechniques;
                    } else {
                        s.fix = FixOpenForm;
                        s.fixKey = f.key;
                    }
                }
                out.push_back(s);
                continue;
            }
            if (measured) {
                const std::vector<int> missing = techMissingSlots(row, eff, true);
                if (!missing.empty()) {
                    issues++;
                    PackStep s = makeStep(PackStep::Pending, trf("Technique %s of %s: the model has its motions", name.c_str(), f.title.c_str()), trf("no animation in slot %s: it would not play", slotList(missing).c_str()), "tech-bad");
                    if (d.hasModel() && d.fill() < 0) {
                        s.fix = FixFill;
                        s.fixKey = f.key;
                    } else {
                        s.detail += std::string("  ") + tr("(fix: give the model that motion, or take another motions donor)");
                        s.fix = FixOpenForm; // the donors are in the form's own record
                        s.fixKey = f.key;
                    }
                    out.push_back(s);
                }
            }
        }
    }
    if (issues == 0)
        out.push_back(makeStep(rep.ok ? PackStep::Done : PackStep::Manual, trf("Techniques of %s: every one accepted by its model", f.title.c_str()), rep.ok ? trf("%d checked against the effects archive and the model's motions", checked) : rep.why, "techs"));
}

} // namespace

std::vector<PackStep> newDigimonSteps(bool partner, const std::string &mod, const std::string &key, const std::string &team, const ContentIndex &ix) {
    std::vector<PackStep> steps = partner ? partnerPackSteps(mod, key, team) : enemySteps(mod, key, &ix);
    const std::string dir = recordModDir(mod);
    RecordDoc probe;
    const bool disc = probe.hasDisc();
    std::vector<FormInfo> forms;
    std::vector<std::string> keys; // every name the loaders may log a line about
    std::string baseFolder;
    std::vector<PartnerDoc::Evo> evos;
    if (partner) {
        PartnerDoc p;
        std::string why;
        if (p.open(mod, mod + ":" + key, false, nullptr, why)) {
            std::vector<std::string> refs{p.firstForm()};
            for (const PartnerDoc::Evo &e : p.evolutions()) refs.push_back(e.digimon);
            evos = p.evolutions();
            for (const std::string &r : refs) {
                const std::string k = ownKey(mod, r);
                if (!k.empty() && std::none_of(forms.begin(), forms.end(), [&](const FormInfo &f) { return f.key == k; })) forms.push_back({k, partnerFormTitle(ix, r), true});
            }
            const std::string b = p.base();
            if (b.rfind("dw3:partner/", 0) == 0) baseFolder = partnerFolderOfId(std::atoi(b.c_str() + 12));
        }
        keys.push_back(key);
        if (!team.empty()) keys.push_back(team);
    } else {
        forms.push_back({key, key, false});
    }
    for (FormInfo &f : forms) keys.push_back(f.key);
    for (FormInfo &f : forms) {
        RecordDoc d;
        std::string why;
        if (d.open(mod, ContentType::Digimon, mod + ":" + f.key, &ix, why) && !d.text(0, 0).empty()) f.title = d.text(0, 0);
        else if (f.title.empty()) f.title = f.key;
    }
    if (partner) { // the art files, replacing the manual "Art:" line of the pack's list
        for (size_t i = 0; i < steps.size(); i++)
            if (steps[i].label.rfind(tr("Art: portrait.png in the partner's folder"), 0) == 0) {
                steps.erase(steps.begin() + static_cast<long>(i));
                break;
            }
        const fs::path art = fs::path(dir) / "partners" / key;
        std::string missing;
        const bool portrait = fileExists(art / "portrait.png"), icon = fileExists(art / "icon.png"), field = folderHasFiles(art / "field");
        for (const auto &m : {std::make_pair(portrait, "portrait.png"), std::make_pair(icon, "icon.png"), std::make_pair(field, "field/")})
            if (!m.first) missing += std::string(missing.empty() ? "" : ", ") + m.second;
        PackStep s = makeStep(PackStep::Done, tr("Art: portrait.png, icon.png and field/ in the partner's folder"), tr("all there"), "art");
        if (!missing.empty()) {
            s.state = PackStep::Manual;
            s.detail = trf("not there: %s. The game uses its base's art for each of them, file by file; copy it as a starting point or draw your own", missing.c_str());
            if (!baseFolder.empty() && fs::is_directory(fs::path(recordDataDir()) / "partners" / baseFolder)) {
                s.fix = FixCopyArt;
                s.fixKey = key;
            } else {
                s.fix = FixOpenTab; // no base art to copy: the Pictures and model tab uploads the modder's own
                s.fixArg = TabPictures;
            }
        }
        steps.push_back(s);
    }
    {
        std::vector<std::string> titles; // forms that share a name (the wizard names them all the partner's) are told apart by their key
        for (const FormInfo &f : forms) titles.push_back(f.title);
        for (FormInfo &f : forms)
            if (std::count(titles.begin(), titles.end(), f.title) > 1) f.title += " (" + f.key + ")";
    }
    for (const FormInfo &f : forms) formSteps(mod, f, ix, disc, steps);
    if (partner) { // the Digimon Lab and DNA: what the game needs is derived from the evolution list; the pictures and the pairs are the modder's (W36c)
        PartnerDoc p;
        std::string why;
        if (p.open(mod, mod + ":" + key, false, &ix, why)) {
            int dropped = 0;
            const std::vector<PartnerDoc::LabRecipe> chart = p.labChart(dropped);
            int recipes = 0;
            for (const PartnerDoc::LabRecipe &r : chart) recipes += r.forms[0].empty() ? 0 : 1;
            PackStep lab = makeStep(dropped > 0 ? PackStep::Pending : PackStep::Done, tr("Digimon Lab: the digivolve chart shows its forms"),
                                    dropped > 0 ? trf("%d forms do not fit the chart's 16 lines and the lab will not show them: trim the evolution list", dropped) : trf("lines in the chart: %d, derived from the evolution list", recipes), "lab-chart");
            if (dropped > 0) {
                lab.fix = FixOpenTab;
                lab.fixArg = TabLab;
            }
            steps.push_back(lab);
            std::string noPicture;
            for (const FormInfo &f : forms)
                if (!fileExists(fs::path(dir) / "digimon" / f.key / "lab.png")) noPicture += (noPicture.empty() ? "" : ", ") + f.title;
            PackStep pic = makeStep(noPicture.empty() ? PackStep::Done : PackStep::Manual, tr("Digimon Lab: digimon/<form>/lab.png of each form"),
                                    noPicture.empty() ? tr("every form has its picture") : trf("optional: the lab draws a \"?\" for %s until you add a 32x32 picture", noPicture.c_str()), "lab-pictures");
            if (!noPicture.empty()) {
                pic.fix = FixOpenTab;
                pic.fixArg = TabLab;
            }
            steps.push_back(pic);
            int pairs = 0;
            DnaDoc dna;
            std::string dw;
            if (dna.open(mod, dw))
                for (const DnaDoc::Rec &r : dna.records())
                    for (const FormInfo &f : forms) pairs += (r.a == mod + ":" + f.key || r.b == mod + ":" + f.key) ? 1 : 0;
            PackStep dnaStep = makeStep(pairs > 0 ? PackStep::Done : PackStep::Manual, tr("DNA: a pair that uses one of its forms"),
                                        pairs > 0 ? trf("%d pairs of this mod use its forms", pairs) : tr("optional: the game needs no DNA entry for a partner; add a pair if you want it to make a DNA digivolution"), "dna");
            if (pairs == 0) {
                dnaStep.fix = FixOpenTab;
                dnaStep.fixArg = TabDna;
            }
            steps.push_back(dnaStep);
        }
    }
    if (partner && !evos.empty()) {
        PackStep s = makeStep(PackStep::Done, tr("Evolution levels next to the originals'"), "", "evo");
        for (const PartnerDoc::Evo &e : evos) {
            const bool later = !e.needs.empty();
            const EvoRange r = newDigimonOriginalEvoRange(later);
            s.detail += (s.detail.empty() ? "" : "; ") + partnerFormTitle(ix, e.digimon) + ": " + evoRequirementShort(partnerStatNumber(e.stat), e.value) +
                        (r.known ? " (" + trf("originals: %d-%d", r.lo, r.hi) + ")" : "");
        }
        steps.push_back(s);
    }
    {
        PackStep s = makeStep(PackStep::Done, tr("Loaders: the game's loaders log no line about it"), "", "loaders");
        s.needsLoader = true;
        if (!disc) {
            s.state = PackStep::Manual;
            s.detail = tr("needs the game's disc");
            s.noDisc = true;
        } else {
            const std::string log = recordCaptureStderr(partnerRunLoaders);
            partnerResetLoaders();
            std::vector<std::string> lines;
            std::istringstream in(log);
            for (std::string line; std::getline(in, line);)
                for (const std::string &k : keys)
                    if (!recordLoaderNoise(line) && (line.find("\"" + k + "\"") != std::string::npos || line.find("\"" + mod + ":" + k + "\"") != std::string::npos)) {
                        lines.push_back(line);
                        break;
                    }
            if (!lines.empty()) {
                s.state = PackStep::Pending;
                s.detail = trf("%d lines, the first: %s", static_cast<int>(lines.size()), lines[0].c_str());
            } else {
                s.detail = tr("0 lines");
            }
        }
        steps.push_back(s);
    }
    if (!partner)
        for (PackStep &s : steps) {
            if (s.label.rfind(tr("Model by reference: the four donors (template, model, motions, effects)"), 0) == 0 && fileExists(fs::path(dir) / "digimon" / key / "model" / "model.json")) {
                s.state = PackStep::Done;
                s.detail = tr("its own model/ folder, started from an original");
            }
            if (s.label.rfind(tr("Placed: at least one encounter uses it"), 0) == 0) {
                s.id = "placed";
                if (s.state == PackStep::Pending) {
                    s.fix = FixPlace;
                    s.fixKey = key;
                }
            }
        }
    return steps;
}

bool newDigimonFix(const PackStep &step, const std::string &mod, const ContentIndex &ix, const NewPlace &place, std::string &why) {
    switch (step.fix) {
    case FixFill: {
        int slot = -1;
        if (!newDigimonFill(mod, step.fixKey, ix, slot, why)) return false;
        if (slot < 0 && why.empty()) why = tr("Nothing to fill (or the Studio has no disc to measure the model).");
        return slot >= 0;
    }
    case FixKeepBaseTech: {
        RecordDoc d;
        if (!d.open(mod, ContentType::Digimon, mod + ":" + step.fixKey, &ix, why)) return false;
        if (step.fixArg < 0 || step.fixArg >= d.refs()) {
            why = tr("That technique slot is gone.");
            return false;
        }
        d.revertRef(step.fixArg);
        return d.save(why);
    }
    case FixCopyArt: {
        PartnerDoc p;
        if (!p.open(mod, mod + ":" + step.fixKey, false, nullptr, why)) return false;
        const std::string b = p.base(), folder = b.rfind("dw3:partner/", 0) == 0 ? partnerFolderOfId(std::atoi(b.c_str() + 12)) : "";
        if (folder.empty()) {
            why = tr("The partner has no original base to copy art from.");
            return false;
        }
        int copied = 0;
        return copyOriginalPartnerArtTo(recordDataDir(), folder, recordModDir(mod), step.fixKey, true, copied, why);
    }
    case FixPlace:
        return newDigimonPlace(mod, step.fixKey, place, why);
    case FixMakeTeam: { // the usual starter team: the partner between the first two originals that are not its base
        PartnerDoc p;
        if (!p.open(mod, mod + ":" + step.fixKey, false, nullptr, why)) return false;
        std::string pick[2];
        partnerDefaultTeamPicks(p.base(), pick);
        const std::string members[3] = {pick[0], mod + ":" + step.fixKey, pick[1]};
        return partnerCreateTeam(mod, step.fixKey + "-team", p.title() + " team", members, why);
    }
    case FixAddQuest: { // the two unlock rows; one that is there already is kept
        const std::string text = recordReadFile((fs::path(recordModDir(mod)) / "tables" / "special_conditions.json").string());
        std::string made;
        const std::string full = mod + ":" + step.fixKey;
        if (text.find("\"" + mod + ":" + step.fixKey + "-free\"") == std::string::npos && !addModSpecial(mod, step.fixKey + "-free", 1, 6, full, made, why)) return false;
        if (text.find("\"" + mod + ":give-" + step.fixKey + "\"") == std::string::npos && !addModSpecial(mod, "give-" + step.fixKey, 1, 3, full, made, why)) return false;
        return true;
    }
    case FixOpenTab:
    case FixOpenForm:
        why = tr("This button opens the place where the step is done; the window does that.");
        return false;
    case FixNone:
        break;
    }
    why = tr("This step has no button: do what its text says.");
    return false;
}
