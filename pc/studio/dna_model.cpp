// DNA and blast forms in the Studio; see dna_model.h.
#include "dna_model.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

#include "i18n.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
#include "../shim/dna_ext.h"
#include "../shim/item_ext.h"
#include "../shim/mods.h"
#include "../shim/preview_args.h"
#include "../shim/tech_ext.h"
}

namespace fs = std::filesystem;

namespace {

void loadAll() {
    itemExtLoad();
    techExtLoad();
    digimonExtLoad(); // loads dna.json too (dna_ext.h)
}

void resetAll() {
    digimonExtReset(); // forgets dna.json too
    techExtReset();
    itemExtReset();
}

std::vector<std::string> linesAbout(const std::string &log, const std::vector<std::string> &needles) {
    std::vector<std::string> out;
    std::istringstream in(log);
    for (std::string line; std::getline(in, line);)
        for (const std::string &n : needles)
            if (line.find(n) != std::string::npos) {
                out.push_back(line);
                break;
            }
    return out;
}

// What the view collects, set by the capture's callback (recordCaptureStderr takes a plain function).
const std::vector<std::string> *gForms = nullptr;
DnaView *gView = nullptr;

void collect() {
    loadAll();
    {
        DnaExtScene sc[16];
        const int n = dnaExtScenes(sc, 16);
        for (int i = 0; i < n; i++) {
            DnaScene s;
            s.a = "dw3:digimon/" + std::to_string(sc[i].a);
            s.b = "dw3:digimon/" + std::to_string(sc[i].b);
            if (sc[i].result > 0) s.result = "dw3:digimon/" + std::to_string(sc[i].result);
            s.tech = sc[i].tech;
            s.heightA = sc[i].heightA;
            s.heightB = sc[i].heightB;
            s.heightResult = sc[i].heightResult;
            gView->scenes.push_back(s);
        }
        for (int ref = 1; ref <= dnaExtRowCount(); ref++) {
            char name[96];
            if (dnaExtFormName(ref, name, sizeof name)) gView->animates[name] = dnaExtResultAnimates(ref);
        }
    }
    for (const std::string &f : *gForms) {
        const long long ref = digimonExtRowRef(f.c_str());
        if (ref < 1) continue;
        DnaExtPair pairs[64];
        const int n = dnaExtPairsOf(static_cast<int>(ref), pairs, 64);
        std::vector<DnaPair> &out = gView->pairs[f];
        for (int i = 0; i < n; i++) {
            DnaPair p;
            p.other = pairs[i].otherName;
            p.tech = pairs[i].techName;
            p.digimon = pairs[i].digimonName;
            p.mp = pairs[i].mp;
            p.original = pairs[i].original != 0;
            p.replaced = pairs[i].replaced != 0;
            p.record = pairs[i].record;
            if (pairs[i].takes > 0) {
                char nm[96];
                if (dnaExtFormName(pairs[i].takes, nm, sizeof nm)) p.takes = nm;
            }
            p.up = pairs[i].framingUp;
            p.back = pairs[i].framingBack;
            out.push_back(p);
        }
        char names[5][96];
        if (dnaExtBlastNames(static_cast<int>(ref), names)) {
            std::array<std::string, 5> b;
            for (int k = 0; k < 5; k++) b[static_cast<size_t>(k)] = names[k];
            gView->blast[f] = b;
        }
    }
    resetAll();
}

std::string lastLog;

} // namespace

DnaView dnaView(const std::vector<std::string> &forms) {
    DnaView v;
    gForms = &forms;
    gView = &v;
    RecordDoc probe;
    (void)probe.hasDisc(); // gives the shim the disc's files when the Studio has one (the techniques' animations are checked against them)
    lastLog = recordCaptureStderr(collect);
    gForms = nullptr;
    gView = nullptr;
    v.problems = linesAbout(lastLog, {"dna.json", "[dna]", "field \"blastForms\"", "field \"pairPartner\""});
    // the loader also logs what it read ("[dna] pair x: forms a + b ..."): only its refusals are problems
    v.problems.erase(std::remove_if(v.problems.begin(), v.problems.end(),
                                    [](const std::string &l) { return l.find("[dna]") != std::string::npos && l.find("rejected") == std::string::npos; }),
                     v.problems.end());
    return v;
}

std::string dnaBlastTierWord(int tier) {
    static const char *const kRanges[5] = {"1-3", "4-18", "19-38", "39-69", "70+"};
    return trf("Level %s", kRanges[tier < 0 ? 0 : tier > 4 ? 4 : tier]);
}

// ---- the mod's content/dna.json ----

std::string DnaDoc::file() const {
    const std::string dir = recordModDir(mod_);
    return dir.empty() ? "" : (fs::path(dir) / "content" / "dna.json").string();
}

bool DnaDoc::open(const std::string &mod, std::string &why) {
    open_ = false;
    mod_ = mod;
    recs_.clear();
    shipped_.clear();
    notes_.clear();
    problems_.clear();
    std::string kind;
    const std::string dir = recordModDir(mod, &kind);
    if (dir.empty()) {
        why = tr("This mod has no folder.");
        return false;
    }
    const std::string body = recordReadFile(file());
    if (!body.empty()) {
        ExtJson j;
        if (extJsonParse(reinterpret_cast<const uint8_t *>(body.data()), body.size(), &j) != 0) {
            why = tr("content/dna.json is not valid JSON: fix or delete it first.");
            return false;
        }
        const ExtJson *notes = extJsonGet(&j, "notes");
        if (notes != nullptr && notes->t == 1 && notes->str != nullptr) notes_ = notes->str;
        const ExtJson *pairs = extJsonGet(&j, "pairs");
        for (int i = 0; pairs != nullptr && pairs->t == 2 && i < pairs->n; i++) {
            Rec r;
            r.key = pairs->keys[i];
            auto str = [&](const char *k) {
                const ExtJson *v = extJsonGet(&pairs->v[i], k);
                return v != nullptr && v->t == 1 && v->str != nullptr ? std::string(v->str) : std::string();
            };
            r.a = str("a");
            r.b = str("b");
            r.tech = str("tech");
            r.digimon = str("digimon");
            const ExtJson *fr = extJsonGet(&pairs->v[i], "framing");
            const ExtJson *u = fr != nullptr ? extJsonGet(fr, "up") : nullptr, *bk = fr != nullptr ? extJsonGet(fr, "back") : nullptr;
            r.up = u != nullptr && u->t == 0 ? static_cast<int>(u->num) : 0;
            r.back = bk != nullptr && bk->t == 0 ? static_cast<int>(bk->num) : 0;
            recs_.push_back(r);
            shipped_[r.key] = {r.up, r.back};
        }
        extJsonFree(&j);
    }
    open_ = true;
    snapshot_ = text();
    return true;
}

std::string DnaDoc::text() const {
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 1, 1, "format");
    extJsonPutString(&b, "dna-v1");
    if (!notes_.empty()) {
        extJsonPutKey(&b, 1, 0, "notes");
        extJsonPutString(&b, notes_.c_str());
    }
    extJsonPutKey(&b, 1, 0, "pairs");
    extJsonBufPut(&b, "{");
    for (size_t i = 0; i < recs_.size(); i++) {
        const Rec &r = recs_[i];
        extJsonPutKey(&b, 2, i == 0, r.key.c_str());
        extJsonBufPut(&b, "{");
        extJsonPutKey(&b, 3, 1, "a");
        extJsonPutString(&b, r.a.c_str());
        extJsonPutKey(&b, 3, 0, "b");
        extJsonPutString(&b, r.b.c_str());
        extJsonPutKey(&b, 3, 0, "tech");
        extJsonPutString(&b, r.tech.c_str());
        if (!r.digimon.empty()) {
            extJsonPutKey(&b, 3, 0, "digimon");
            extJsonPutString(&b, r.digimon.c_str());
        }
        if (r.up != 0 || r.back != 0) {
            extJsonPutKey(&b, 3, 0, "framing");
            extJsonBufPut(&b, "{");
            extJsonPutKey(&b, 4, 1, "up");
            extJsonPutNumber(&b, r.up);
            extJsonPutKey(&b, 4, 0, "back");
            extJsonPutNumber(&b, r.back);
            extJsonPutClose(&b, 3, 1, '}');
        }
        extJsonPutClose(&b, 2, 1, '}');
    }
    extJsonPutClose(&b, 1, !recs_.empty(), '}');
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

bool DnaDoc::changed() const { return open_ && text() != snapshot_; }

bool DnaDoc::set(const Rec &r, std::string &why) {
    if (!extValidKey(r.key.c_str())) {
        why = tr("the key must be 1 to 48 characters: lower case letters, digits, - and _");
        return false;
    }
    if (r.a.empty() || r.b.empty() || r.tech.empty()) {
        why = tr("a pair needs both forms and a technique");
        return false;
    }
    for (Rec &x : recs_)
        if (x.key == r.key) {
            x = r;
            return true;
        }
    recs_.push_back(r);
    shipped_.emplace(r.key, std::make_pair(r.up, r.back));
    return true;
}

bool DnaDoc::shipped(const std::string &key, int &up, int &back) const {
    const auto it = shipped_.find(key);
    if (it == shipped_.end()) return false;
    up = it->second.first;
    back = it->second.second;
    return true;
}

bool FramingDraft::begin(const DnaDoc &doc, const std::string &key) {
    for (const DnaDoc::Rec &r : doc.records())
        if (r.key == key) {
            savedUp = up = r.up;
            savedBack = back = r.back;
            if (!doc.shipped(key, shippedUp, shippedBack)) shippedUp = r.up, shippedBack = r.back;
            editing = true;
            return true;
        }
    return false;
}

bool FramingDraft::save(DnaDoc &doc, const std::string &key, std::string &why) {
    for (const DnaDoc::Rec &r0 : doc.records()) {
        if (r0.key != key) continue;
        DnaDoc::Rec r = r0;
        r.up = up;
        r.back = back;
        why = doc.check(r);
        if (!why.empty() || !doc.set(r, why)) return false;
        if (!doc.save(why)) {
            std::string ignored;
            doc.set(r0, ignored); // the file stays as it was: so does the document
            return false;
        }
        savedUp = up;
        savedBack = back;
        editing = false;
        return true;
    }
    why = tr("This record is not in the mod's dna.json.");
    return false;
}

void DnaDoc::remove(const std::string &key) {
    recs_.erase(std::remove_if(recs_.begin(), recs_.end(), [&](const Rec &r) { return r.key == key; }), recs_.end());
}

namespace {
const DnaDoc::Rec *gCheck = nullptr;
std::string gCheckWhy;
void runCheck() {
    loadAll();
    char why[400] = "";
    if (!dnaExtCheck(gCheck->a.c_str(), gCheck->b.c_str(), gCheck->tech.c_str(), gCheck->digimon.c_str(), gCheck->up, gCheck->back, why, sizeof why)) gCheckWhy = why;
    resetAll();
}
} // namespace

std::string DnaDoc::check(const Rec &r) const {
    gCheck = &r;
    gCheckWhy.clear();
    RecordDoc probe;
    (void)probe.hasDisc();
    (void)recordCaptureStderr(runCheck);
    gCheck = nullptr;
    return gCheckWhy;
}

bool DnaDoc::save(std::string &why) {
    if (!open_) return false;
    if (recs_.empty()) {
        std::error_code ec;
        fs::remove(file(), ec); // an empty list is no file
        snapshot_ = text();
        problems_.clear();
        return true;
    }
    if (!recordWriteWholeFile(file(), text(), why)) return false;
    snapshot_ = text();
    const DnaView v = dnaView({});
    problems_ = v.problems;
    return true;
}

// ---- blastForms ----

bool dnaSetBlast(const std::string &mod, const std::string &key, const std::array<std::string, 5> &forms, std::string &why) {
    const std::string dir = recordModDir(mod);
    if (dir.empty()) {
        why = tr("This mod has no folder.");
        return false;
    }
    const std::string path = (fs::path(dir) / "digimon" / key / "digimon.json").string();
    const std::string body = recordReadFile(path);
    ExtJson j;
    if (body.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(body.data()), body.size(), &j) != 0) {
        why = trf("%s is not readable JSON", path.c_str());
        return false;
    }
    bool any = false;
    for (const std::string &f : forms) any = any || !f.empty();
    for (const std::string &f : forms)
        if (any && f.empty()) {
            why = tr("the five blast forms are all needed (one for each level tier)");
            extJsonFree(&j);
            return false;
        }
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    bool first = true;
    for (int i = 0; i < j.n; i++) {
        if (std::strcmp(j.keys[i], "blastForms") == 0) continue;
        extJsonPutKey(&b, 1, first, j.keys[i]);
        first = false;
        extJsonPutValue(&b, &j.v[i], 1);
    }
    if (any) {
        extJsonPutKey(&b, 1, first, "blastForms");
        first = false;
        extJsonBufPut(&b, "[");
        for (size_t k = 0; k < forms.size(); k++) {
            if (k > 0) extJsonBufPut(&b, ", ");
            extJsonPutString(&b, forms[k].c_str());
        }
        extJsonBufPut(&b, "]");
    }
    extJsonPutClose(&b, 0, !first, '}');
    extJsonBufPut(&b, "\n");
    const std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    extJsonFree(&j);
    return recordWriteWholeFile(path, out, why);
}

const DnaScene *dnaPairOf(const DnaView &v, const std::string &keptForm) {
    for (const DnaScene &s : v.scenes)
        if (s.a == keptForm || s.b == keptForm) return &s;
    return nullptr;
}

bool dnaRecordFor(const DnaView &v, const std::string &pairFirst, bool replaceFirst, const std::string &newForm, DnaDoc::Rec &out, std::string &why) {
    const DnaScene *pair = nullptr;
    for (const DnaScene &s : v.scenes)
        if (s.a == pairFirst) pair = &s;
    if (pair == nullptr) {
        why = tr("Pick one of the game's pairs to build on.");
        return false;
    }
    if (newForm.empty()) {
        why = tr("Pick the new form that takes the place.");
        return false;
    }
    if (dnaPairOf(v, newForm) != nullptr) {
        why = tr("That form belongs to a pair of the game: an original cannot sit in another one's place. Pick a form of your mod or one no pair uses.");
        return false;
    }
    out.a = newForm;
    out.b = replaceFirst ? pair->b : pair->a;
    return true;
}

bool dnaPlayCommand(const std::string &a, const std::string &b, const std::string &tech, const std::string &exe, const std::string &disc, DnaPlay &out, std::string &why, int speed) {
    out = DnaPlay();
    if (a.empty() || b.empty() || tech.empty()) {
        why = tr("This pair has no form or technique to play.");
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
    static const char *const speeds[] = {"normal", "1.5", "2", "3"};
    char names[6][32], values[6][96];
    const int n = previewEnv(a.c_str(), -1, tech.c_str(), 0, nullptr, names, values, 6);
    for (int i = 0; i < n; i++) out.env.push_back({names[i], values[i]});
    out.env.push_back({"DW3_PREVIEW_DNA", b});
    out.env.push_back({"DW3_PREVIEW_SPEED", speeds[speed >= 0 && speed < 4 ? speed : 0]});
    out.args = {exe, disc, "--preview-technique"};
    return true;
}
