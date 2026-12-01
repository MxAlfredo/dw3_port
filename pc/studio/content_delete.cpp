// W36a (S26): see content_delete.h. The plan reads the files; the run goes through the models that already write each kind of record, so nothing here is a second writer.
#include "content_delete.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <cstring>
#include <set>

#include "dna_model.h"
#include "i18n.h"
#include "mod_manage.h"
#include "new_digimon.h"
#include "partner_model.h"
#include "pickers.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
}

namespace fs = std::filesystem;

namespace {

std::string strOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

bool parseFile(const fs::path &path, ExtJson &j) {
    const std::string text = recordReadFile(path.string());
    j = ExtJson();
    return !text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0;
}

std::string rel(const fs::path &file, const fs::path &modDir) {
    std::error_code ec;
    const fs::path r = fs::relative(file, modDir, ec);
    return ec ? file.string() : r.generic_string();
}

bool under(const fs::path &file, const fs::path &folder) {
    const std::string f = file.lexically_normal().generic_string(), d = folder.lexically_normal().generic_string();
    return f.size() >= d.size() && f.compare(0, d.size(), d) == 0 && (f.size() == d.size() || f[d.size()] == '/' || d.back() == '/');
}

std::string stripMod(const std::string &mod, const std::string &key) { return key.rfind(mod + ":", 0) == 0 ? key.substr(mod.size() + 1) : key; }

bool isOriginalFolderName(const std::string &k) { // "d330": a change to an original, never a new Digimon
    return k.size() >= 2 && k[0] == 'd' && std::all_of(k.begin() + 1, k.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

// One partner of the mod, as far as the references go.
struct PartnerRefs {
    std::string key, file, first;
    std::vector<std::string> forms; // every form it learns
    std::vector<std::pair<std::string, std::string>> needs; // (form it learns, form it needs)
};

std::vector<PartnerRefs> partnersOf(const fs::path &dir, const std::string &mod) {
    std::vector<PartnerRefs> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir / "partners", ec), end; !ec && it != end; it.increment(ec)) {
        ExtJson j;
        if (!it->is_directory(ec) || !parseFile(it->path() / "partner.json", j)) continue;
        PartnerRefs p;
        p.key = it->path().filename().string();
        p.file = (it->path() / "partner.json").string();
        p.first = strOf(&j, "firstForm");
        const ExtJson *evo = extJsonGet(&j, "evolution");
        for (int i = 0; evo != nullptr && evo->t == 4 && i < evo->n; i++) {
            const std::string to = strOf(&evo->v[i], "digimon");
            p.forms.push_back(to);
            const ExtJson *needs = extJsonGet(&evo->v[i], "needs");
            for (int k = 0; needs != nullptr && needs->t == 4 && k < needs->n; k++) p.needs.push_back({to, strOf(&needs->v[k], "digimon")});
        }
        extJsonFree(&j);
        (void)mod;
        out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const PartnerRefs &a, const PartnerRefs &b) { return a.key < b.key; });
    return out;
}

struct TeamRefs {
    std::string key;
    std::vector<std::string> members;
};

std::vector<TeamRefs> teamsOf(const fs::path &dir) {
    std::vector<TeamRefs> out;
    ExtJson j;
    if (!parseFile(dir / "content" / "teams.json", j)) return out;
    const ExtJson *nw = extJsonGet(&j, "new");
    for (int i = 0; nw != nullptr && nw->t == 2 && i < nw->n; i++) {
        TeamRefs t;
        t.key = nw->keys[i];
        const ExtJson *m = extJsonGet(&nw->v[i], "partners");
        for (int k = 0; m != nullptr && m->t == 4 && k < m->n; k++)
            if (m->v[k].t == 1 && m->v[k].str != nullptr) t.members.push_back(m->v[k].str);
        out.push_back(t);
    }
    extJsonFree(&j);
    return out;
}

struct SpecialRef {
    std::string name, arg;
};

std::vector<SpecialRef> specialsOf(const fs::path &dir, const std::string &mod) {
    std::vector<SpecialRef> out;
    ExtJson j;
    if (!parseFile(dir / "tables" / "special_conditions.json", j)) return out;
    const ExtJson *rows = extJsonGet(&j, "rows");
    for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
        std::string name = rows->keys[i];
        name = stripMod(mod, name);
        out.push_back({name, strOf(&rows->v[i], "arg")});
    }
    extJsonFree(&j);
    return out;
}

// Does the text name `name`? A plain name is a quoted string ("<mod>:<key>"); "key=value" is a member `"key": "value"` (what a loader reads by its key: a sprite is named so, bare when it is the
// mod's own), and "key=value@mod" counts only in the files of that mod (a bare name is read as the file's own mod's).
bool namesIn(const std::string &text, const std::string &name, const std::string &fileMod) {
    const size_t eq = name.find('=');
    if (eq == std::string::npos) return text.find("\"" + name + "\"") != std::string::npos;
    std::string value = name.substr(eq + 1);
    const size_t at = value.rfind('@');
    if (at != std::string::npos) {
        if (value.substr(at + 1) != fileMod) return false;
        value = value.substr(0, at);
    }
    const std::string key = "\"" + name.substr(0, eq) + "\"", want = "\"" + value + "\"";
    for (size_t p = text.find(key); p != std::string::npos; p = text.find(key, p + key.size())) {
        size_t i = p + key.size();
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) i++;
        if (i >= text.size() || text[i] != ':') continue;
        i++;
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) i++;
        if (text.compare(i, want.size(), want) == 0) return true;
    }
    return false;
}

// Every .json file of every mod that names `names` (see namesIn), outside the folders that go and the files the plan edits itself.
std::vector<ContentUsage> usagesOf(const std::vector<std::string> &names, const std::vector<std::string> &goingFolders, const std::set<std::string> &handled) {
    std::vector<ContentUsage> out;
    for (int m = 0; m < modsReportCount(); m++) {
        const ModsReport *r = modsReportAt(m);
        if (r->dir[0] == '\0') continue;
        const fs::path dir = r->dir;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            const std::string leaf = it->path().filename().string();
            if (it->is_directory(e2) && !leaf.empty() && leaf[0] == '.') {
                it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(e2) || it->path().extension() != ".json") continue;
            bool going = false;
            for (const std::string &f : goingFolders) going = going || under(it->path(), f);
            if (going || handled.count(it->path().lexically_normal().generic_string()) != 0) continue;
            const std::string text = recordReadFile(it->path().string());
            for (const std::string &n : names)
                if (namesIn(text, n, r->name)) {
                    out.push_back({r->name, rel(it->path(), dir), n});
                    break;
                }
        }
    }
    std::sort(out.begin(), out.end(), [](const ContentUsage &a, const ContentUsage &b) { return a.mod + "/" + a.file < b.mod + "/" + b.file; });
    return out;
}

std::vector<std::string> mentions(const std::vector<std::string> &names, const std::vector<std::string> &goingFolders, const std::set<std::string> &handled) {
    std::vector<std::string> out;
    for (const ContentUsage &u : usagesOf(names, goingFolders, handled)) out.push_back(u.mod + "/" + u.file + " (" + u.name + ")");
    return out;
}

std::string normal(const fs::path &p) { return p.lexically_normal().generic_string(); }

// Before an entry leaves its file, its text goes to the trash as a small file of its own, so nothing is erased for good.
bool rescueEntry(const fs::path &modsDir, const std::string &mod, const fs::path &file, const char *container, const std::string &key, DeleteResult &out, std::string &why) {
    const std::string text = contentEntryText(file.string(), key, container);
    if (text.empty()) {
        why = trf("%s has no entry %s", file.filename().string().c_str(), key.c_str());
        return false;
    }
    std::string leaf = mod + "-" + key;
    for (char &c : leaf)
        if (c == ':' || c == '/' || c == '\\') c = '-';
    const fs::path rescue = modsDir / (".removed-" + leaf + ".json");
    if (!recordWriteWholeFile(rescue.string(), "{\n  \"removed\": \"" + key + "\",\n  \"from\": \"" + file.filename().string() + "\",\n  \"entry\": " + text + "\n}", why)) return false;
    std::string where, err;
    if (!moveToTrash(rescue.string(), modsDir.string(), where, err)) {
        why = trf("could not move %s to the trash: %s", rescue.string().c_str(), err.c_str());
        std::error_code ec;
        fs::remove(rescue, ec);
        return false;
    }
    out.trashed.push_back(where);
    return true;
}

} // namespace

std::string contentEntryText(const std::string &file, const std::string &key, const char *container) {
    const std::string text = recordReadFile(file);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return "";
    std::string out;
    const ExtJson *nw = extJsonGet(&j, container);
    for (int i = 0; nw != nullptr && nw->t == 2 && i < nw->n; i++)
        if (key == nw->keys[i]) {
            ExtJsonBuf b;
            std::memset(&b, 0, sizeof b);
            extJsonPutValue(&b, &nw->v[i], 2);
            if (b.failed == 0 && b.data != nullptr) out = b.data;
            extJsonBufFree(&b);
        }
    extJsonFree(&j);
    return out;
}

bool contentDeletePlan(DeleteWhat what, const std::string &mod, const std::string &keyIn, DeletePlan &plan, std::string &why) {
    plan = DeletePlan();
    plan.what = what;
    plan.mod = mod;
    plan.key = stripMod(mod, keyIn);
    const std::string &key = plan.key;
    if (mod.empty() || mod == "dw3") {
        why = tr("That belongs to the original game: originals cannot be deleted. Only what a mod added can.");
        return false;
    }
    std::string kind;
    const std::string dirText = recordModDir(mod, &kind);
    if (dirText.empty()) {
        why = trf("there is no mod %s", mod.c_str());
        return false;
    }
    const fs::path dir = dirText;
    std::error_code ec;
    if (what == DeleteWhat::Digimon && isOriginalFolderName(key)) {
        why = tr("That folder is a change to an original Digimon, not a Digimon of the mod: originals cannot be deleted. Revert its fields in its form instead.");
        return false;
    }
    const fs::path own = what == DeleteWhat::Digimon ? dir / "digimon" / key : dir / "partners" / key;
    if (key.empty() || key.find('/') != std::string::npos || key.find("..") != std::string::npos || !fs::is_directory(own, ec) ||
        !fs::exists(own / (what == DeleteWhat::Digimon ? "digimon.json" : "partner.json"), ec)) {
        why = what == DeleteWhat::Digimon ? trf("%s has no Digimon \"%s\" of its own (originals cannot be deleted)", mod.c_str(), key.c_str())
                                         : trf("%s has no partner \"%s\" of its own (originals cannot be deleted)", mod.c_str(), key.c_str());
        return false;
    }
    plan.title = mod + ":" + key;
    const std::vector<PartnerRefs> partners = partnersOf(dir, mod);
    std::set<std::string> handled;
    std::vector<std::string> gone; // the full names that stop existing

    // the forms that go: the Digimon itself, or the partner's own forms that no other partner of any mod uses
    std::vector<std::string> forms;
    if (what == DeleteWhat::Digimon) {
        forms.push_back(key);
    } else {
        plan.folders.push_back(own.string());
        const PartnerRefs *me = nullptr;
        for (const PartnerRefs &p : partners)
            if (p.key == key) me = &p;
        std::vector<std::string> mine;
        if (me != nullptr) {
            mine.push_back(me->first);
            for (const std::string &f : me->forms) mine.push_back(f);
            for (const auto &n : me->needs) mine.push_back(n.second);
        }
        std::sort(mine.begin(), mine.end());
        mine.erase(std::unique(mine.begin(), mine.end()), mine.end());
        for (const std::string &f : mine) {
            if (f.rfind(mod + ":", 0) != 0) continue;
            const std::string fk = stripMod(mod, f);
            if (!fs::is_directory(dir / "digimon" / fk, ec)) continue;
            const std::string again = f;
            bool shared = false;
            for (const PartnerRefs &p : partners) {
                if (p.key == key) continue;
                shared = shared || p.first == again || std::find(p.forms.begin(), p.forms.end(), again) != p.forms.end();
            }
            if (shared) plan.warnings.push_back(trf("Kept digimon/%s/: another partner of %s uses it.", fk.c_str(), mod.c_str()));
            else forms.push_back(fk);
        }
    }
    for (const std::string &fk : forms) {
        plan.folders.push_back((dir / "digimon" / fk).string());
        gone.push_back(mod + ":" + fk);
    }
    if (what == DeleteWhat::Partner) gone.push_back(mod + ":" + key);

    // references to each form that goes: the other partners' evolution links, the placements, the DNA pairs
    for (const std::string &fk : forms) {
        const std::string full = mod + ":" + fk;
        for (const PartnerRefs &p : partners) {
            if (what == DeleteWhat::Partner && p.key == key) continue; // its folder goes whole
            bool touched = false;
            if (std::find(p.forms.begin(), p.forms.end(), full) != p.forms.end()) {
                plan.actions.push_back({DeletePlan::Action::EvolutionLink, p.key, full});
                plan.cleanups.push_back({rel(p.file, dir), trf("evolution link to %s (partner %s)", full.c_str(), p.key.c_str())});
                touched = true;
            }
            for (const auto &n : p.needs)
                if (n.second == full) {
                    plan.actions.push_back({DeletePlan::Action::EvolutionNeed, p.key, full});
                    plan.cleanups.push_back({rel(p.file, dir), trf("requirement of %s on %s (partner %s)", n.first.c_str(), full.c_str(), p.key.c_str())});
                    touched = true;
                    break;
                }
            if (p.first == full) plan.warnings.push_back(trf("Partner %s starts as %s: pick another first form for it, or it will not load.", p.key.c_str(), full.c_str()));
            if (touched || p.first == full) handled.insert(normal(p.file));
        }
        const std::vector<std::pair<int, int>> cells = newDigimonPlacements(mod, fk);
        if (!cells.empty()) {
            plan.actions.push_back({DeletePlan::Action::EncounterCells, fk, ""});
            std::string where;
            for (const auto &c : cells) where += (where.empty() ? "" : ", ") + trf("encounter %d slot %d", c.first, c.second);
            plan.cleanups.push_back({"content/encounters.json", trf("%s placed in %s", full.c_str(), where.c_str())});
            handled.insert(normal(dir / "content" / "encounters.json"));
        }
        DnaDoc dna;
        std::string dw;
        if (dna.open(mod, dw)) {
            bool touched = false;
            for (const DnaDoc::Rec &r : dna.records())
                if (r.a == full || r.b == full || r.digimon == full) {
                    plan.actions.push_back({DeletePlan::Action::DnaPair, r.key, full});
                    plan.cleanups.push_back({"content/dna.json", trf("pair %s (it names %s)", r.key.c_str(), full.c_str())});
                    touched = true;
                }
            if (touched) handled.insert(normal(dir / "content" / "dna.json"));
        }
    }

    // the partner's own extras: its starter team and its unlock quest rows
    if (what == DeleteWhat::Partner) {
        const std::string full = mod + ":" + key;
        for (const TeamRefs &t : teamsOf(dir)) {
            if (std::find(t.members.begin(), t.members.end(), full) == t.members.end()) continue;
            if (t.key == key + "-team") {
                plan.actions.push_back({DeletePlan::Action::Team, t.key, full});
                plan.cleanups.push_back({"content/teams.json", trf("team %s (the starter team of this partner)", t.key.c_str())});
            } else {
                plan.warnings.push_back(trf("The team %s of %s still lists %s: change its member, or the team will not load.", t.key.c_str(), mod.c_str(), full.c_str()));
            }
            handled.insert(normal(dir / "content" / "teams.json"));
        }
        for (const SpecialRef &s : specialsOf(dir, mod)) {
            if (s.arg != full) continue;
            if (s.name == key + "-free" || s.name == "give-" + key) {
                plan.actions.push_back({DeletePlan::Action::SpecialRow, s.name, full});
                plan.cleanups.push_back({"tables/special_conditions.json", trf("row %s (the unlock quest of this partner)", (mod + ":" + s.name).c_str())});
            } else {
                plan.warnings.push_back(trf("The row %s of tables/special_conditions.json of %s still names %s: remove it or point it elsewhere.", (mod + ":" + s.name).c_str(), mod.c_str(), full.c_str()));
            }
            handled.insert(normal(dir / "tables" / "special_conditions.json"));
        }
    }

    // everything else that still names it: listed, never edited behind the modder's back
    for (const std::string &m : mentions(gone, plan.folders, handled)) plan.warnings.push_back(trf("Still names it, not edited: %s", m.c_str()));
    return true;
}

bool contentDeleteTargetPlan(const ContentTarget &t, DeletePlan &plan, std::string &why) {
    plan = DeletePlan();
    plan.what = DeleteWhat::Content;
    plan.type = t.type;
    plan.noun = t.noun;
    plan.mod = t.mod;
    plan.key = t.key;
    plan.title = t.key;
    plan.names = t.names;
    if (t.mod.empty() || t.mod == "dw3") {
        why = tr("That belongs to the original game: originals cannot be deleted. Only what a mod added can.");
        return false;
    }
    const std::string dirText = recordModDir(t.mod);
    if (dirText.empty()) {
        why = trf("there is no mod %s", t.mod.c_str());
        return false;
    }
    const fs::path dir = dirText;
    std::error_code ec;
    std::set<std::string> handled;
    if (!t.entryFile.empty()) {
        if (!fs::exists(t.entryFile, ec) || !under(t.entryFile, dir)) {
            why = trf("%s is not in %s", t.entryFile.c_str(), t.mod.c_str());
            return false;
        }
        DeletePlan::Action a;
        a.kind = DeletePlan::Action::RemoveEntry;
        a.a = t.entryFile;
        a.b = t.entryKey;
        a.type = t.type;
        plan.actions.push_back(a);
        plan.cleanups.push_back({rel(t.entryFile, dir), trf("the entry %s (a copy of it goes to the trash)", t.entryKey.c_str())});
        if (contentEntryText(t.entryFile, t.entryKey).empty()) {
            why = trf("%s has no entry %s", rel(t.entryFile, dir).c_str(), t.entryKey.c_str());
            return false;
        }
        handled.insert(normal(t.entryFile));
    } else {
        if (t.path.empty() || !fs::exists(t.path, ec) || !under(t.path, dir) || normal(t.path) == normal(dir)) {
            why = trf("%s is not a file or folder of %s", t.path.c_str(), t.mod.c_str());
            return false;
        }
        plan.folders.push_back(t.path);
    }
    if (!t.note.empty()) plan.warnings.push_back(t.note);
    const std::vector<std::string> names = t.names.empty() && !t.path.empty() ? contentNamesOfPath(t.mod, t.path) : t.names;
    if (!names.empty())
        for (const std::string &m : mentions(names, plan.folders, handled)) plan.warnings.push_back(trf("Still names it, not edited: %s", m.c_str()));
    return true;
}

std::vector<std::string> contentNamesOfPath(const std::string &mod, const std::string &path) {
    const std::string dirText = recordModDir(mod);
    if (dirText.empty()) return {};
    std::error_code ec;
    const fs::path r = fs::relative(fs::path(path), fs::path(dirText), ec);
    if (ec) return {};
    std::vector<std::string> parts;
    for (const fs::path &p : r) parts.push_back(p.generic_string());
    if (parts.size() < 2) return {};
    std::string leaf = parts[1];
    if (parts.size() == 2 && fs::path(leaf).extension() == ".json") leaf = fs::path(leaf).stem().string();
    if (parts[0] == "sprites") return {"sprite=" + mod + ":" + leaf, "sprite=" + leaf + "@" + mod}; // a stage actor names it by "sprite"; bare is the mod's own
    if (parts[0] == "emotes") return {mod + ":" + leaf};                                          // a talk or a command runs it by "<mod>:<name>"
    if (parts[0] == "tables" && leaf == "special_conditions") { // the rows are named by the "special" pairs of the stages
        std::vector<std::string> out;
        ExtJson j = ExtJson();
        const std::string text = recordReadFile(path);
        if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) out.push_back(rows->keys[i]);
            extJsonFree(&j);
        }
        return out;
    }
    return {};
}

std::vector<ContentUsage> contentUsages(const std::vector<std::string> &names, const std::vector<std::string> &skipFolders, const std::vector<std::string> &skipFiles) {
    std::set<std::string> handled;
    for (const std::string &f : skipFiles) handled.insert(normal(f));
    return usagesOf(names, skipFolders, handled);
}

std::string contentDeleteText(const DeletePlan &plan) {
    std::string modsDir = fs::path(recordModDir(plan.mod)).parent_path().string();
    std::string text;
    if (plan.what == DeleteWhat::Partner) text += trf("Deletes the partner package %s of %s.", plan.key.c_str(), plan.mod.c_str());
    else if (plan.what == DeleteWhat::Content) text += trf("Deletes the %s %s of %s.", plan.noun.c_str(), plan.key.c_str(), plan.mod.c_str());
    else text += trf("Deletes the Digimon %s of %s.", plan.key.c_str(), plan.mod.c_str());
    text += "\n\n";
    for (const std::string &f : plan.folders) text += trf("Moves %s to %s.", f.c_str(), trashDestinationText(f, modsDir).c_str()) + "\n";
    if (!plan.cleanups.empty()) {
        text += std::string("\n") + tr("Cleans these references:") + "\n";
        for (const DeleteStep &s : plan.cleanups) text += "  - " + s.file + ": " + s.entry + "\n";
    }
    if (!plan.warnings.empty()) {
        text += std::string("\n") + tr("Warnings:") + "\n";
        for (const std::string &w : plan.warnings) text += "  - " + w + "\n";
    }
    return text;
}

bool contentDeleteRun(const DeletePlan &plan, DeleteResult &out) {
    out = DeleteResult();
    const std::string dirText = recordModDir(plan.mod);
    if (dirText.empty()) {
        out.error = trf("there is no mod %s", plan.mod.c_str());
        return false;
    }
    const fs::path dir = dirText;
    const std::string modsDir = dir.parent_path().string();
    // 1. the references, through the models that write each file; the folders stay until every edit worked
    std::set<std::string> partnersDone;
    std::string why;
    for (const DeletePlan::Action &a : plan.actions) {
        switch (a.kind) {
        case DeletePlan::Action::EvolutionLink:
        case DeletePlan::Action::EvolutionNeed: {
            PartnerDoc p;
            if (!p.open(plan.mod, plan.mod + ":" + a.a, false, nullptr, why)) {
                out.error = why;
                return false;
            }
            bool changed = false;
            for (int i = static_cast<int>(p.evolutions().size()) - 1; i >= 0; i--) {
                if (p.evolutions()[static_cast<size_t>(i)].digimon == a.b) {
                    p.removeEvolution(i);
                    changed = true;
                    continue;
                }
                const std::vector<PartnerDoc::Need> needs = p.evolutions()[static_cast<size_t>(i)].needs;
                for (int n = static_cast<int>(needs.size()) - 1; n >= 0; n--)
                    if (needs[static_cast<size_t>(n)].digimon == a.b) {
                        p.removeNeed(i, n);
                        changed = true;
                    }
            }
            if (changed && !p.save(why)) {
                out.error = why;
                return false;
            }
            if (changed) out.cleaned.push_back(trf("partners/%s/partner.json: links to %s removed", a.a.c_str(), a.b.c_str()));
            break;
        }
        case DeletePlan::Action::EncounterCells: {
            int n = 0;
            if (!newDigimonUnplace(plan.mod, a.a, n, why)) {
                out.error = why;
                return false;
            }
            if (n > 0) out.cleaned.push_back(trf("content/encounters.json: %d placements of %s removed", n, a.a.c_str()));
            break;
        }
        case DeletePlan::Action::DnaPair: {
            DnaDoc d;
            if (!d.open(plan.mod, why)) {
                out.error = why;
                return false;
            }
            if (plan.what == DeleteWhat::Content && !rescueEntry(dir.parent_path(), plan.mod, dir / "content" / "dna.json", "pairs", a.a, out, why)) {
                out.error = why;
                return false;
            }
            d.remove(a.a);
            if (!d.save(why)) {
                out.error = why;
                return false;
            }
            out.cleaned.push_back(trf("content/dna.json: pair %s removed", a.a.c_str()));
            break;
        }
        case DeletePlan::Action::Team:
            if (!recordRemoveContentEntry((dir / "content" / "teams.json").string(), ContentType::Partner, a.a, why)) {
                out.error = why;
                return false;
            }
            out.cleaned.push_back(trf("content/teams.json: team %s removed", a.a.c_str()));
            break;
        case DeletePlan::Action::RemoveEntry:
            if (!rescueEntry(dir.parent_path(), plan.mod, a.a, "new", a.b, out, why) || !recordRemoveContentEntry(a.a, a.type, a.b, why)) {
                out.error = why;
                return false;
            }
            out.cleaned.push_back(trf("%s: entry %s removed", rel(a.a, dir).c_str(), a.b.c_str()));
            break;
        case DeletePlan::Action::SpecialRow:
            if (!removeModSpecial(plan.mod, a.a, why)) {
                out.error = why;
                return false;
            }
            out.cleaned.push_back(trf("tables/special_conditions.json: row %s removed", a.a.c_str()));
            break;
        }
    }
    // 2. the folders, each to the trash
    for (const std::string &f : plan.folders) {
        std::string where, err;
        if (!moveToTrash(f, modsDir, where, err)) {
            out.error = trf("could not move %s to the trash: %s", f.c_str(), err.c_str());
            return false;
        }
        out.trashed.push_back(where);
    }
    // 3. what still names it
    std::vector<std::string> gone;
    if (plan.what == DeleteWhat::Partner) gone.push_back(plan.mod + ":" + plan.key);
    if (plan.what == DeleteWhat::Content) gone = plan.names;
    for (const std::string &f : plan.folders)
        if (plan.what != DeleteWhat::Content && fs::path(f).parent_path().filename() == "digimon") gone.push_back(plan.mod + ":" + fs::path(f).filename().string());
    out.leftovers = mentions(gone, {}, {});
    out.ok = true;
    return true;
}

namespace {
struct Pending {
    bool ready = false;
    DeleteWhat what = DeleteWhat::Digimon;
    std::string mod, key;
} gPending;
} // namespace

void contentDeleteRequest(DeleteWhat what, const std::string &mod, const std::string &key) {
    gPending.ready = true;
    gPending.what = what;
    gPending.mod = mod;
    gPending.key = key;
}

bool contentDeleteTake(DeleteWhat &what, std::string &mod, std::string &key) {
    if (!gPending.ready) return false;
    gPending.ready = false;
    what = gPending.what;
    mod = gPending.mod;
    key = gPending.key;
    return true;
}
