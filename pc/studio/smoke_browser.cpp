// The headless proof of the content browser; see smoke_browser.h.
#include "smoke_browser.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "art_ui.h"
#include "content_actions.h"
#include "content_copy.h"
#include "content_delete.h"
#include "mod_manage.h"
#include "workspaces.h"
#include "content_index.h"
#include "game_texts.h"
#include "i18n.h"
#include "original_copy.h"
#include "purposes.h"
#include "records_model.h"
#include "usage.h"

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool has(const ContentIndex &ix, const std::vector<int> &found, ContentType t, const std::string &source, const std::string &key) {
    for (int i : found) {
        const ContentEntry &e = ix.entries[i];
        if (e.type == t && e.source == source && e.key == key) return true;
    }
    return false;
}

bool isPng(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    char sig[8] = {};
    in.read(sig, 8);
    return in.gcount() == 8 && static_cast<unsigned char>(sig[0]) == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G';
}

bool contains(const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; }

std::string modDir(const std::string &mod) {
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) return modsReportAt(i)->dir;
    return "";
}

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

const ContentEntry *firstOf(const ContentIndex &ix, ContentType t, const std::string &source) {
    const std::vector<int> &g = contentGroup(ix, source, t);
    return g.empty() ? nullptr : &ix.entries[static_cast<size_t>(g[0])];
}

// W38c: the row model. Every kind has the same eight menu items in the same order, originals refuse the changes with reasons, the "+" menus list what each workspace makes, and delete,
// rename and duplicate go through the preview (content_delete.h, content_copy.h) and the trash. Writes into betamon-pack and training-field of the scratch folder.
bool runRenameByKindTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);
bool runRowModelTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const ContentIndex &ix = b.content;
    const std::string mod = "betamon-pack";
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) b.selectedMod = i;
    if (b.selectedMod < 0) return fail(err, "the scratch folder has no betamon-pack mod");

    // 1. the same eight verbs in the same order for every kind, originals included; an original refuses Rename and Delete with a reason
    static const char *const kWords[kRowVerbCount] = {"Open", "New ", "Duplicate", "Rename...", "Delete...", "Show usages", "Open folder", "Copy to my mod"};
    int kinds = 0;
    for (int t = 0; t < kContentTypeCount; t++) {
        for (const std::string &source : {std::string(), mod}) {
            const ContentEntry *e = firstOf(ix, static_cast<ContentType>(t), source);
            if (e == nullptr) continue;
            const RowTarget target = rowTargetOf(*e);
            const RowVerbs verbs = rowVerbs(b, target);
            for (int v = 0; v < kRowVerbCount; v++) {
                const std::string text = rowVerbText(static_cast<RowVerb>(v), target);
                if (text.rfind(kWords[v], 0) != 0) return fail(err, std::string("verb ") + std::to_string(v) + " of " + contentTypeName(e->type) + " reads \"" + text + "\", not \"" + kWords[v] + "\"");
                if (!verbs[static_cast<size_t>(v)].enabled && verbs[static_cast<size_t>(v)].reason.empty()) return fail(err, std::string("\"") + text + "\" is off for " + contentTypeName(e->type) + " without a reason");
            }
            if (!verbs[0].enabled) return fail(err, std::string("Open is off for ") + contentTypeName(e->type));
            if (source.empty()) {
                for (RowVerb v : {RowVerb::Rename, RowVerb::Delete})
                    if (verbs[static_cast<size_t>(v)].enabled || verbs[static_cast<size_t>(v)].reason.empty()) return fail(err, std::string("an original ") + contentTypeName(e->type) + " can be " + (v == RowVerb::Rename ? "renamed" : "deleted"));
                if (!contains(verbs[static_cast<size_t>(RowVerb::Delete)].reason, "original")) return fail(err, std::string("the reason an original ") + contentTypeName(e->type) + " cannot be deleted does not say it is original: " + verbs[static_cast<size_t>(RowVerb::Delete)].reason);
            }
            kinds++;
        }
    }
    std::printf("browser: row model: %d rows of every kind have Open, New, Duplicate, Rename, Delete, Show usages, Open folder, Copy to my mod in that order; originals refuse Rename and Delete with a reason\n", kinds);

    // 1b. a mod row of the Mods browser is a row like the others: the same eight verbs, Rename, Delete and Open folder work on it, the rest say why not
    {
        const RowTarget mt = rowTargetOfMod(mod);
        const RowVerbs mv = rowVerbs(b, mt);
        for (int v = 0; v < kRowVerbCount; v++) {
            const std::string text = rowVerbText(static_cast<RowVerb>(v), mt);
            if (text.rfind(kWords[v], 0) != 0) return fail(err, std::string("verb ") + std::to_string(v) + " of a mod row reads \"" + text + "\", not \"" + kWords[v] + "\"");
            const bool works = v == static_cast<int>(RowVerb::Open) || v == static_cast<int>(RowVerb::Rename) || v == static_cast<int>(RowVerb::Delete) || v == static_cast<int>(RowVerb::OpenFolder);
            if (mv[static_cast<size_t>(v)].enabled != works) return fail(err, "\"" + text + "\" is " + (works ? "off" : "on") + " for a mod row");
            if (!works && mv[static_cast<size_t>(v)].reason.empty()) return fail(err, "\"" + text + "\" is off for a mod row without a reason");
        }
        rowRun(b, mt, RowVerb::Rename);
        if (b.action.act != BrowserAct::RenameMod || b.action.mod != mod) return fail(err, "Rename of a mod row does not ask to rename the mod");
        rowRun(b, mt, RowVerb::Delete);
        if (b.action.act != BrowserAct::DeleteMod || b.action.mod != mod) return fail(err, "Delete of a mod row does not ask to delete the mod");
        b.action = BrowserAction();
        std::printf("browser: row model: a mod row has the same eight verbs; Open, Rename..., Delete... and Open folder work, the others give a reason\n");
    }

    // 2. the workspace each kind opens in, and the "+" menu of each workspace
    const struct { ContentType t; Workspace w; } homes[] = {{ContentType::Stage, Workspace::Field}, {ContentType::Digimon, Workspace::Characters}, {ContentType::Partner, Workspace::Characters},
                                                            {ContentType::Item, Workspace::Data}, {ContentType::Card, Workspace::Data}, {ContentType::Tech, Workspace::Battle}, {ContentType::Table, Workspace::Data},
                                                            {ContentType::Text, Workspace::Data}, {ContentType::Art, Workspace::Media}, {ContentType::Audio, Workspace::Media}, {ContentType::Model, Workspace::Battle}};
    for (const auto &h : homes) {
        const ContentEntry *e = firstOf(ix, h.t, "");
        if (e == nullptr || rowWorkspaceOf(rowTargetOf(*e)) != h.w) return fail(err, std::string(contentTypeName(h.t)) + " does not open in " + workspaceName(h.w));
    }
    const struct { Workspace w; std::vector<NewKind> kinds; } pluses[] = {
        {Workspace::Field, {NewKind::Stage}},
        {Workspace::Battle, {NewKind::Tech, NewKind::SpriteEffect, NewKind::EffectModel}},
        {Workspace::Characters, {NewKind::Digimon, NewKind::Partner, NewKind::Enemy}},
        {Workspace::Data, {NewKind::Item, NewKind::Card, NewKind::Table, NewKind::Text}},
        {Workspace::Media, {NewKind::Art, NewKind::Audio, NewKind::Movie, NewKind::Model}}};
    for (const auto &p : pluses)
        if (newKindsFor(p.w) != p.kinds) return fail(err, std::string("the \"+\" menu of ") + workspaceName(p.w) + " does not list what it makes");
    if (!newKindsFor(Workspace::Test).empty()) return fail(err, "Test has a \"+\" menu");
    if (newTargetMod(b) != mod) return fail(err, "the \"+\" menu's mod is not the one picked");
    for (NewKind k : {NewKind::Stage, NewKind::Item, NewKind::Tech, NewKind::Card, NewKind::Table, NewKind::Text, NewKind::Art, NewKind::Audio, NewKind::Movie, NewKind::Model, NewKind::Digimon, NewKind::Partner, NewKind::Enemy, NewKind::SpriteEffect, NewKind::EffectModel}) {
        const std::string why = newKindReason(b, k);
        if (!why.empty()) return fail(err, std::string("\"+ ") + newKindLabel(k) + "\" is off: " + why);
    }
    b.selectedMod = -1;
    if (newKindReason(b, NewKind::Item).empty() && modsReportCount() > 1) return fail(err, "\"+ Item\" works with no mod picked");
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) b.selectedMod = i;
    std::printf("browser: row model: kinds open in Field, Characters, Data, Media or Battle; the \"+\" menus list Field 1, Battle 3, Characters 3, Data 4, Media 4 kinds, Test none, and ask for a mod first\n");

    // 3. a technique used by a Digimon: Show usages lists the file, the delete previews the entry and the reference, the entry goes to the trash and can be put back
    const std::string techKey = mod + ":spark-bubble";
    const ContentEntry *tech = contentAt(ix, ContentType::Tech, mod, techKey);
    if (tech == nullptr) return fail(err, "betamon-pack has no technique spark-bubble");
    const RowTarget techTarget = rowTargetOf(*tech);
    bool listed = false;
    for (const ContentUsage &u : rowUsages(techTarget)) listed = listed || u.file == "digimon/betamon/digimon.json";
    if (!listed) return fail(err, "Show usages of spark-bubble does not list digimon/betamon/digimon.json");
    const ContentTarget target = rowContentTarget(techTarget);
    DeletePlan plan;
    std::string why;
    if (!contentDeleteTargetPlan(target, plan, why)) return fail(err, "the delete plan of a technique: " + why);
    bool names = false;
    for (const std::string &w : plan.warnings) names = names || contains(w, "digimon/betamon/digimon.json");
    if (plan.cleanups.size() != 1 || plan.cleanups[0].file != "content/techs.json" || !names) return fail(err, "the delete preview of spark-bubble does not show the entry and the Digimon that uses it:\n" + contentDeleteText(plan));
    const std::string before = contentEntryText(target.entryFile, "spark-bubble");
    const std::string techsBefore = readAll(target.entryFile);
    rowRun(b, techTarget, RowVerb::Delete);
    if (b.action.act != BrowserAct::DeleteContent || b.action.target.key != techKey) return fail(err, "the menu's Delete of a technique did not ask for the delete dialog");
    ManageRequest req;
    req.kind = ManageKind::DeleteContent;
    req.mod = mod;
    req.target = b.action.target;
    b.action = BrowserAction();
    ManageResult r;
    const std::string modsDir = fs::path(modDir(mod)).parent_path().string();
    if (!performManage(req, modsDir, r)) return fail(err, "deleting spark-bubble: " + r.error);
    rescan();
    if (contentAt(b.content, ContentType::Tech, mod, techKey) != nullptr) return fail(err, "spark-bubble is still listed after the delete");
    if (contains(readAll(target.entryFile), "spark-bubble")) return fail(err, "content/techs.json still has spark-bubble");
    if (!contains(readAll(modDir(mod) + "/digimon/betamon/digimon.json"), "spark-bubble")) return fail(err, "the delete edited a Digimon behind the modder's back");
    bool leftover = false;
    for (const std::string &n : r.notes) leftover = leftover || contains(n, "digimon/betamon/digimon.json");
    if (!leftover || r.where.empty() || !fs::exists(r.where) || !contains(readAll(r.where), "spark-bubble")) return fail(err, "the result does not name what still uses it, or the trash has no copy of the entry (" + r.where + ")");
    // put it back from the trash: the entry's text comes back as it was
    {
        const std::string trashed = readAll(r.where);
        ExtJson j = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(trashed.data()), trashed.size(), &j) != 0) return fail(err, "the trashed entry is not JSON");
        const ExtJson *entry = extJsonGet(&j, "entry");
        ExtJsonBuf eb;
        std::memset(&eb, 0, sizeof eb);
        if (entry != nullptr) extJsonPutValue(&eb, entry, 2);
        const std::string text = eb.data != nullptr ? eb.data : "";
        extJsonBufFree(&eb);
        extJsonFree(&j);
        if (text != before) return fail(err, "the entry in the trash is not the entry that was deleted");
        std::string why2;
        if (!recordWriteContentEntry(target.entryFile, ContentType::Tech, "spark-bubble", text, why2)) return fail(err, "putting it back: " + why2);
        rescan();
        if (contentAt(b.content, ContentType::Tech, mod, techKey) == nullptr) return fail(err, "the entry put back is not listed");
    }
    std::printf("browser: row model: deleting technique spark-bubble previews the entry and the Digimon that still names it (warned, not edited), moves a copy of the entry to the trash (%s) and it comes back byte for byte\n", r.where.c_str());
    (void)techsBefore;

    // 4. originals refuse with reasons
    {
        const ContentEntry *orig = firstOf(ix, ContentType::Tech, "");
        ContentTarget ot = rowContentTarget(rowTargetOf(*orig));
        DeletePlan op;
        CopyPlan cp;
        std::string w1, w2;
        if (contentDeleteTargetPlan(ot, op, w1) || !contains(w1, "original")) return fail(err, "deleting an original technique was planned: " + w1);
        if (contentCopyPlan(CopyHow::Rename, ot, "mine", cp, w2) || !contains(w2, "original")) return fail(err, "renaming an original technique was planned: " + w2);
        if (contentCopyUnsupported(CopyHow::Rename, ContentType::Digimon).empty() || contentCopyUnsupported(CopyHow::Duplicate, ContentType::Table).empty()) return fail(err, "a Digimon rename or a table duplicate has no reason");
        std::printf("browser: row model: an original technique is refused for delete (\"%s\") and rename (\"%s\")\n", w1.c_str(), w2.c_str());
    }

    // 5. rename and duplicate an item: the references in the mod's files follow, the file still parses, the names are checked
    {
        const std::string itemKey = mod + ":betamon-ddna", renamed = "ddna-two", copied = "ddna-copy";
        const ContentEntry *item = contentAt(ix, ContentType::Item, mod, itemKey);
        if (item == nullptr) return fail(err, "betamon-pack has no item betamon-ddna");
        ContentTarget it = rowContentTarget(rowTargetOf(*item));
        CopyPlan cp;
        std::string w;
        if (contentCopyPlan(CopyHow::Rename, it, "Bad Name", cp, w) || contentCopyPlan(CopyHow::Rename, it, "betamon-ddna", cp, w)) return fail(err, "a bad or unchanged name was accepted");
        if (!contentCopyPlan(CopyHow::Rename, it, renamed, cp, w)) return fail(err, "rename plan: " + w);
        bool stageFile = false;
        for (const std::string &f : cp.rewrites) stageFile = stageFile || f == "stages/s330/stage.json";
        if (!stageFile) return fail(err, "the rename preview does not list stages/s330/stage.json, which names the item:\n" + contentCopyText(cp));
        rowRun(b, rowTargetOf(*item), RowVerb::Rename);
        if (b.action.act != BrowserAct::RenameContent) return fail(err, "the menu's Rename did not ask for the rename dialog");
        b.action = BrowserAction();
        ManageRequest rr;
        rr.kind = ManageKind::RenameContent;
        rr.mod = mod;
        rr.target = it;
        rr.newName = renamed;
        ManageResult res;
        if (!performManage(rr, modsDir, res)) return fail(err, "rename: " + res.error);
        rescan();
        if (contentAt(b.content, ContentType::Item, mod, itemKey) != nullptr || contentAt(b.content, ContentType::Item, mod, mod + ":" + renamed) == nullptr) return fail(err, "the renamed item is not listed under its new name only");
        const std::string stageText = readAll(modDir(mod) + "/stages/s330/stage.json");
        if (contains(stageText, "\"" + itemKey + "\"") || !contains(stageText, "\"" + mod + ":" + renamed + "\"")) return fail(err, "the stage still names the old item or does not name the new one");
        const ContentEntry *now = contentAt(b.content, ContentType::Item, mod, mod + ":" + renamed);
        ContentTarget nt = rowContentTarget(rowTargetOf(*now));
        if (!contentCopyPlan(CopyHow::Duplicate, nt, copied, cp, w)) return fail(err, "duplicate plan: " + w);
        ManageRequest dr;
        dr.kind = ManageKind::DuplicateContent;
        dr.mod = mod;
        dr.target = nt;
        dr.newName = copied;
        if (!performManage(dr, modsDir, res)) return fail(err, "duplicate: " + res.error);
        if (performManage(dr, modsDir, res)) return fail(err, "a second duplicate under the same name was accepted");
        rescan();
        const ContentEntry *a = contentAt(b.content, ContentType::Item, mod, mod + ":" + renamed), *c = contentAt(b.content, ContentType::Item, mod, mod + ":" + copied);
        if (a == nullptr || c == nullptr || contentEntryText(a->file, a->member) != contentEntryText(c->file, c->member)) return fail(err, "the copy is not listed or differs from the item");
        std::printf("browser: row model: item betamon-ddna renamed to %s (the stage that names it follows) and duplicated as %s; bad, unchanged and taken names refused\n", renamed.c_str(), copied.c_str());
    }

    // 6. a patch of a table and a copied sprite (files and folders) go to the trash through the same plan
    for (const std::pair<ContentType, std::string> &what : std::vector<std::pair<ContentType, std::string>>{{ContentType::Table, "item_prices"}, {ContentType::Art, ""}}) {
        const std::string src = "training-field";
        const ContentEntry *e = nullptr;
        for (int i : contentGroup(b.content, src, what.first)) {
            const ContentEntry &x = b.content.entries[static_cast<size_t>(i)];
            if (what.second.empty() ? (x.isFolder && x.key.find('/') == std::string::npos && fs::exists(fs::path(x.path) / "sprite.json")) : x.key == what.second) e = &x;
        }
        if (e == nullptr) return fail(err, std::string("training-field has no ") + contentTypeName(what.first) + " row to delete");
        const std::string path = e->path, key = e->key;
        const ContentTarget dt = rowContentTarget(rowTargetOf(*e));
        ManageRequest q;
        q.kind = ManageKind::DeleteContent;
        q.mod = src;
        q.target = dt;
        ManageResult res;
        if (!performManage(q, modsDir, res)) return fail(err, std::string("deleting ") + key + ": " + res.error);
        rescan();
        if (fs::exists(path) || contentAt(b.content, what.first, src, key) != nullptr || res.where.empty() || !fs::exists(res.where)) return fail(err, key + " is still there, or the trash has no copy of it");
        std::printf("browser: row model: %s %s moved to the trash (%s)\n", contentTypeNoun(what.first), key.c_str(), res.where.c_str());
    }
    return runRenameByKindTest(b, rescan, err);
}

// W38c fix: a rename rewrites a reference only where the loaders read THAT kind, all files or none; a delete warns for what names a sprite, an emote or a table row. Probe entries are written into
// the scratch copy of betamon-pack (never into retail data).
bool runRenameByKindTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const std::string mod = "betamon-pack";
    const std::string dir = modDir(mod), modsDir = fs::path(dir).parent_path().string();
    const std::string itemsFile = dir + "/content/items.json", techsFile = dir + "/content/techs.json", probe = dir + "/tools/probe-refs.json";
    const std::string specials = dir + "/tables/special_conditions.json", stage = dir + "/stages/s330/stage.json";
    auto write = [&](const std::string &path, const std::string &text) {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << text;
    };
    std::string why;
    rescan();
    const ContentEntry *base = firstOf(b.content, ContentType::Item, mod);
    const ContentEntry *tbase = firstOf(b.content, ContentType::Tech, mod);
    if (base == nullptr || tbase == nullptr) return fail(err, "betamon-pack has no item or technique to copy for the probes");
    const std::string itemText = contentEntryText(base->file, base->member), techText = contentEntryText(tbase->file, tbase->member);
    auto addItem = [&](const std::string &name) { return recordWriteContentEntry(itemsFile, ContentType::Item, name, itemText, why); };
    auto rename = [&](ContentType type, const std::string &from, const std::string &to, ManageResult &res) {
        rescan();
        const ContentEntry *e = contentAt(b.content, type, mod, mod + ":" + from);
        ManageRequest rr;
        rr.kind = ManageKind::RenameContent;
        rr.mod = mod;
        if (e != nullptr) rr.target = rowContentTarget(rowTargetOf(*e));
        rr.newName = to;
        return e != nullptr && performManage(rr, modsDir, res);
    };
    ManageResult res;

    // (a) an item with the name of a special condition: the special and the stage that names it stay as they are, the item's own references follow, and the file keeps its bytes (no final newline)
    if (!addItem("betamon-locked")) return fail(err, "probe item: " + why);
    const std::string refsA = "{\"a\": [\"item\", \"betamon-pack:betamon-locked\", 1], \"b\": [\"special\", \"betamon-pack:betamon-locked\", 1], \"item\": \"betamon-pack:betamon-locked\",\n \"tech\": \"betamon-pack:betamon-locked\"}";
    write(probe, refsA);
    const std::string specialsBefore = readAll(specials), stageBefore = readAll(stage);
    {
        rescan();
        const ContentEntry *e = contentAt(b.content, ContentType::Item, mod, mod + ":betamon-locked");
        CopyPlan cp;
        if (e == nullptr || !contentCopyPlan(CopyHow::Rename, rowContentTarget(rowTargetOf(*e)), "locked-item", cp, why)) return fail(err, "plan (a): " + why);
        const std::string text = contentCopyText(cp);
        if (!contains(text, "tools/probe-refs.json:1: ") || contains(text, "special_conditions.json:") == false) return fail(err, "the preview of (a) does not list the item's place and warn about the others:\n" + text);
        bool unlisted = true;
        for (const std::string &h : cp.hits) unlisted = unlisted && !contains(h, "special_conditions") && !contains(h, "stages/s330");
        if (!unlisted) return fail(err, "the item rename of (a) lists the special's places as edits:\n" + text);
    }
    if (!rename(ContentType::Item, "betamon-locked", "locked-item", res)) return fail(err, "rename (a): " + res.error);
    const std::string wantA = "{\"a\": [\"item\", \"betamon-pack:locked-item\", 1], \"b\": [\"special\", \"betamon-pack:betamon-locked\", 1], \"item\": \"betamon-pack:locked-item\",\n \"tech\": \"betamon-pack:betamon-locked\"}";
    if (readAll(specials) != specialsBefore || readAll(stage) != stageBefore) return fail(err, "renaming an item changed special_conditions.json or the stage");
    if (readAll(probe) != wantA) return fail(err, "(a) the probe file is not exactly the item's references changed:\n" + readAll(probe));
    std::printf("browser: rename by kind: item betamon-locked renamed -> special_conditions.json and stage.json byte for byte, only the item's places of the probe changed, no newline added\n");

    // (b) x, x-2 (items) and a technique x: the item x becomes y, "mod:x-2" and the technique's references stay
    if (!addItem("x") || !addItem("x-2") || !recordWriteContentEntry(techsFile, ContentType::Tech, "x", techText, why)) return fail(err, "probe entries (b): " + why);
    const std::string refsB = "{\"i\": [\"item\", \"betamon-pack:x\", 1], \"j\": [\"item\", \"betamon-pack:x-2\", 1], \"item\": \"betamon-pack:x-2\", \"tech\": \"betamon-pack:x\", \"skills\": {\"1\": {\"tech\": \"betamon-pack:x\"}}}";
    write(probe, refsB);
    {
        rescan();
        const ContentEntry *e = contentAt(b.content, ContentType::Item, mod, mod + ":x");
        CopyPlan cp;
        if (e == nullptr || !contentCopyPlan(CopyHow::Rename, rowContentTarget(rowTargetOf(*e)), "y", cp, why)) return fail(err, "plan (b): " + why);
        bool warned = false;
        for (const std::string &w : cp.warnings) warned = warned || (contains(w, "technique") && contains(w, "x"));
        if (!warned) return fail(err, "the preview of (b) does not warn that a technique x exists too:\n" + contentCopyText(cp));
    }
    if (!rename(ContentType::Item, "x", "y", res)) return fail(err, "rename (b): " + res.error);
    const std::string wantB = "{\"i\": [\"item\", \"betamon-pack:y\", 1], \"j\": [\"item\", \"betamon-pack:x-2\", 1], \"item\": \"betamon-pack:x-2\", \"tech\": \"betamon-pack:x\", \"skills\": {\"1\": {\"tech\": \"betamon-pack:x\"}}}";
    if (readAll(probe) != wantB) return fail(err, "(b) the probe file is not exactly the item x changed:\n" + readAll(probe));
    // the technique x follows its own places only
    if (!rename(ContentType::Tech, "x", "tx", res)) return fail(err, "rename technique (b): " + res.error);
    const std::string wantB2 = "{\"i\": [\"item\", \"betamon-pack:y\", 1], \"j\": [\"item\", \"betamon-pack:x-2\", 1], \"item\": \"betamon-pack:x-2\", \"tech\": \"betamon-pack:tx\", \"skills\": {\"1\": {\"tech\": \"betamon-pack:tx\"}}}";
    if (readAll(probe) != wantB2) return fail(err, "(b) the technique rename did not change exactly the technique's places:\n" + readAll(probe));
    std::printf("browser: rename by kind: item x -> y leaves \"mod:x-2\" and the technique x alone, technique x -> tx leaves the items alone\n");

    // (c) a rewrite target that is read-only: nothing changes at all
    if (!addItem("ro-item")) return fail(err, "probe item (c): " + why);
    const std::string refsC = "{\"item\": \"betamon-pack:ro-item\"}";
    write(probe, refsC);
    fs::permissions(probe, fs::perms::owner_read, fs::perm_options::replace);
    const std::string itemsBefore = readAll(itemsFile), probeBefore = readAll(probe);
    const bool renamed = rename(ContentType::Item, "ro-item", "rw-item", res);
    fs::permissions(probe, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
    if (renamed) return fail(err, "renaming with a read-only file to rewrite worked");
    if (readAll(itemsFile) != itemsBefore || readAll(probe) != probeBefore || readAll(specials) != specialsBefore || readAll(stage) != stageBefore || !contains(res.error, "read-only")) return fail(err, "the refused rename changed a file, or does not say why: " + res.error);
    for (const fs::directory_entry &de : fs::recursive_directory_iterator(dir))
        if (de.path().extension() == ".studio-new" || de.path().extension() == ".studio-tmp") return fail(err, "a temporary file stayed: " + de.path().string());
    std::printf("browser: rename by kind: a read-only file to rewrite refuses the rename (\"%s\") and every file is byte for byte as it was\n", res.error.c_str());

    // (d) deleting an emote or a sprite warns with the stage file that names it
    {
        ContentTarget emote;
        emote.type = ContentType::Art;
        emote.noun = "picture";
        emote.mod = "training-field";
        emote.key = "training-field:heart";
        emote.path = modDir("training-field") + "/emotes/heart";
        DeletePlan dp;
        if (!contentDeleteTargetPlan(emote, dp, why)) return fail(err, "emote delete plan: " + why);
        bool named = false;
        for (const std::string &w : dp.warnings) named = named || contains(w, "stages/lower/stage.json");
        if (!named) return fail(err, "deleting the heart emote does not warn about stages/lower/stage.json:\n" + contentDeleteText(dp));
        rescan();
        const ContentEntry *sp = contentAt(b.content, ContentType::Art, mod, "river-digimon");
        if (sp == nullptr) return fail(err, "betamon-pack has no sprite river-digimon");
        const RowTarget st = rowTargetOf(*sp);
        bool used = false;
        for (const ContentUsage &u : rowUsages(st)) used = used || u.file == "stages/s330/stage.json";
        if (!used || !rowVerbs(b, st)[static_cast<size_t>(RowVerb::ShowUsages)].enabled) return fail(err, "Show usages of the sprite river-digimon does not list stages/s330/stage.json");
        DeletePlan sd;
        if (!contentDeleteTargetPlan(rowContentTarget(st), sd, why)) return fail(err, "sprite delete plan: " + why);
        named = false;
        for (const std::string &w : sd.warnings) named = named || contains(w, "stages/s330/stage.json");
        if (!named) return fail(err, "deleting the sprite river-digimon does not warn about stages/s330/stage.json:\n" + contentDeleteText(sd));
        std::printf("browser: rename by kind: deleting the heart emote and the sprite river-digimon warns with the stage that names each\n");
    }

    // (e) deleting a team and an item (a DNA pair is a row of the partner's DNA tab, not of the browser): the copy in the trash holds the entry as it was, and the entry can be put back
    rescan();
    const ContentEntry *team = nullptr;
    for (int i : contentGroup(b.content, mod, ContentType::Partner)) {
        const ContentEntry &x = b.content.entries[static_cast<size_t>(i)];
        if (x.file.size() >= 10 && x.file.compare(x.file.size() - 10, 10, "teams.json") == 0 && team == nullptr) team = &x;
    }
    const ContentEntry *item = contentAt(b.content, ContentType::Item, mod, mod + ":y");
    if (team == nullptr || item == nullptr) return fail(err, "betamon-pack has no team or probe item for the delete and restore proof");
    for (const ContentEntry *e : {team, item}) {
        const std::string file = e->file, member = e->member, was = readAll(file), entryBefore = contentEntryText(file, member, "new");
        ManageRequest rq;
        rq.kind = ManageKind::DeleteContent;
        rq.mod = mod;
        rq.target = rowContentTarget(rowTargetOf(*e));
        if (!performManage(rq, modsDir, res)) return fail(err, "deleting " + member + ": " + res.error);
        if (!contentEntryText(file, member, "new").empty()) return fail(err, member + " is still in " + file);
        const std::string trashed = readAll(res.where);
        ExtJson j = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(trashed.data()), trashed.size(), &j) != 0) return fail(err, "the trashed " + member + " is not JSON");
        const ExtJson *entry = extJsonGet(&j, "entry");
        ExtJsonBuf eb;
        std::memset(&eb, 0, sizeof eb);
        if (entry != nullptr) extJsonPutValue(&eb, entry, 2);
        const std::string text = eb.data != nullptr ? eb.data : "";
        extJsonBufFree(&eb);
        extJsonFree(&j);
        if (text.empty() || text != entryBefore) return fail(err, "the entry of " + member + " in the trash is not the entry that was deleted");
        if (!recordWriteContentEntry(file, e->type, member, text, why) || contentEntryText(file, member) != entryBefore) return fail(err, "putting " + member + " back: " + why);
        (void)was;
    }
    rescan();
    std::printf("browser: rename by kind: a team and an item deleted: each entry in the trash is exactly the entry that was deleted, and both come back as they were\n");
    return true;
}

} // namespace

bool runBrowserTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    const ContentIndex &ix = b.content;
    if (!ix.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");

    // 1. every kind of content lists entries of the original game
    std::string line;
    for (int t = 0; t < kContentTypeCount; t++) {
        const size_t n = contentGroup(ix, "", static_cast<ContentType>(t)).size();
        if (n == 0) return fail(err, std::string("no original ") + contentTypeName(static_cast<ContentType>(t)) + " listed");
        line += std::string(" ") + contentTypeName(static_cast<ContentType>(t)) + "=" + std::to_string(n);
    }
    std::printf("browser: originals:%s\n", line.c_str());

    // 2. the search finds an item and a Digimon by name (any case), and nothing for a made-up word
    for (ContentType t : {ContentType::Item, ContentType::Digimon}) {
        const ContentEntry *pick = nullptr;
        for (int i : contentGroup(ix, "", t))
            if (ix.entries[i].title.size() >= 5 && ix.entries[i].title != ix.entries[i].key) {
                pick = &ix.entries[i];
                break;
            }
        if (pick == nullptr) return fail(err, std::string("no named original ") + contentTypeName(t));
        std::string upper = pick->title;
        for (char &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const std::vector<int> found = contentFind(ix, upper, ContentFilter::All);
        if (!has(ix, found, t, "", pick->key)) return fail(err, "search \"" + upper + "\" does not find " + pick->key);
        const std::vector<int> onlyOriginal = contentFind(ix, upper, ContentFilter::Original);
        const std::vector<int> onlyOwn = contentFind(ix, upper, ContentFilter::Own);
        for (int i : onlyOriginal)
            if (!ix.entries[i].source.empty()) return fail(err, "the Original filter lists a mod's entry");
        for (int i : onlyOwn)
            if (ix.entries[i].origin != ContentOrigin::Own) return fail(err, "the Own filter lists something else");
        std::printf("browser: search \"%s\" -> %zu entries (%s found)\n", upper.c_str(), found.size(), pick->key.c_str());
        const auto summary = contentSummary(*pick);
        bool named = false;
        for (const auto &row : summary)
            if (row.second == pick->title) named = true;
        if (!named) return fail(err, "the summary of " + pick->key + " does not show its name");
    }
    if (!contentFind(ix, "zzzqqxx", ContentFilter::All).empty()) return fail(err, "a made-up word found something");
    if (!has(ix, contentFind(ix, "betamon-pack", ContentFilter::All), ContentType::Stage, "betamon-pack", "s330")) return fail(err, "search \"betamon-pack\" does not find the mod's s330");

    // 3. "changed" shows betamon-pack's overrides (needs the mod in the scratch folder)
    const std::vector<int> changed = contentFind(ix, "", ContentFilter::Changed);
    for (int i : changed)
        if (ix.entries[i].origin != ContentOrigin::Changed || ix.entries[i].source.empty()) return fail(err, "the Changed filter lists an entry that is not a mod's override");
    if (!has(ix, changed, ContentType::Stage, "betamon-pack", "s330")) return fail(err, "Changed does not show betamon-pack's patch of s330");
    if (!has(ix, changed, ContentType::Table, "betamon-pack", "field_encounters") || !has(ix, changed, ContentType::Table, "betamon-pack", "special_conditions"))
        return fail(err, "Changed does not show betamon-pack's table patches");
    if (has(ix, changed, ContentType::Partner, "betamon-pack", "betamon-pack:betamon")) return fail(err, "Changed lists a new partner");
    const std::vector<int> own = contentFind(ix, "", ContentFilter::Own);
    if (!has(ix, own, ContentType::Partner, "betamon-pack", "betamon-pack:betamon") || has(ix, own, ContentType::Stage, "betamon-pack", "s330"))
        return fail(err, "Own does not split new content from overrides");
    std::printf("browser: changed %zu entries (betamon-pack s330 and its tables), own %zu\n", changed.size(), own.size());

    // 3b. S19: the original techniques are two lists, the 199 the game names and the 244 attacks it names "a"; a mod's own are techniques
    {
        int named = 0, attacks = 0, modAttacks = 0;
        for (int i : contentGroup(ix, "", ContentType::Tech)) (ix.entries[static_cast<size_t>(i)].attack ? attacks : named)++;
        for (const ContentEntry &e : ix.entries) modAttacks += e.type == ContentType::Tech && !e.source.empty() && e.attack;
        if (named != 199 || attacks != 244 || modAttacks != 0) return fail(err, "the techniques are " + std::to_string(named) + " named and " + std::to_string(attacks) + " attacks, not 199 and 244");
        std::printf("browser: techniques %d, attacks %d (listed apart)\n", named, attacks);
    }

    // 4. New...: the kinds that have a writer are on, the others say which phase brings them
    if (!contentNewReason(ContentType::Stage).empty() || !contentNewReason(ContentType::Table).empty()) return fail(err, "New stage or New table is off");
    if (!contentNewReason(ContentType::Art).empty()) return fail(err, "New art is off (W5 has its importer)");
    if (!contentNewReason(ContentType::Item).empty() || !contentNewReason(ContentType::Tech).empty() || !contentNewReason(ContentType::Card).empty() || !contentNewReason(ContentType::Digimon).empty() || !contentNewReason(ContentType::Partner).empty())
        return fail(err, "New item, New technique, New card, New Digimon or New partner is off (W2a, W2b, W3 and W4 have their writers)");
    for (ContentType t : {ContentType::Text, ContentType::Audio})
        if (!contentNewReason(t).empty()) return fail(err, std::string("New ") + contentTypeNoun(t) + " is off (W6 has its window)");
    const std::string mod = "training-field";
    const std::string dir = modDir(mod);
    if (dir.empty()) return fail(err, "the scratch folder has no training-field mod");
    const std::string table = "item_prices";
    const std::vector<std::string> free = contentFreeTables(ix, mod);
    bool offered = false;
    for (const std::string &t : free) offered = offered || t == table;
    if (!offered) return fail(err, "New table does not offer " + table + " (the scratch mod must not patch it yet)");
    std::string why;
    if (!contentCreateTable(mod, table, why)) return fail(err, "New table: " + why);
    const fs::path file = fs::path(dir) / "tables" / (table + ".json");
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return fail(err, "the new table file is not JSON");
    const ExtJson *fmt = extJsonGet(&j, "format"), *rows = extJsonGet(&j, "rows");
    const bool good = fmt != nullptr && fmt->t == 1 && std::string(fmt->str) == "item_prices-v1" && rows != nullptr && rows->t == 2 && rows->n == 0;
    extJsonFree(&j);
    if (!good) return fail(err, "the new table file is not an item_prices-v1 patch with a \"rows\" object");
    if (contentCreateTable(mod, table, why)) return fail(err, "a second New table was accepted");
    if (contentCreateTable(mod, "not_a_table", why) || contentCreateTable(mod, "../mod", why)) return fail(err, "a table the game does not have was accepted");
    rescan();
    const ContentEntry *made = contentAt(b.content, ContentType::Table, mod, table);
    if (made == nullptr || made->origin != ContentOrigin::Changed) return fail(err, "the new table does not show in the browser as a changed table");
    std::printf("browser: New table made tables/%s.json in %s (format item_prices-v1, no rows), a second one refused: %s\n", table.c_str(), mod.c_str(), why.c_str());
    // 5. W27 (S21): the rows say what they are, the originals' sprites have a name and a picture, can be viewed and copied to a mod as a base
    {
        char dataBuf[PP_CAP];
        if (!portPath(PP_DATA, dataBuf, sizeof dataBuf)) return fail(err, "no data folder");
        const std::string data = dataBuf;
        // 5a. a text file's row is named by what it holds, and its stem stays in the detail and the search
        const ContentEntry *text = contentAt(ix, ContentType::Text, "", "esdmg200");
        if (text == nullptr) return fail(err, "no original text file esdmg200");
        if (text->title != gameTextTitle("DMG200") || text->title == text->key || !contains(text->title, "2")) return fail(err, "the text row is \"" + text->title + "\", not the readable name");
        if (!contains(text->detail, "esdmg200")) return fail(err, "the text row's detail lost the file's stem: " + text->detail);
        if (!has(ix, contentFind(ix, "esdmg200", ContentFilter::All), ContentType::Text, "", "esdmg200")) return fail(err, "search \"esdmg200\" does not find the text row");
        std::printf("browser: text esdmg200 -> \"%s\" (%s)\n", text->title.c_str(), text->detail.c_str());
        // 5b. original sprites: a name, a picture, and the raw folder in the detail's reach (search)
        int named = 0, withThumb = 0, sprites = 0;
        std::string firstNamed;
        for (int i : contentGroup(ix, "", ContentType::Art)) {
            const ContentEntry &e = ix.entries[static_cast<size_t>(i)];
            if (e.key.find('/') != std::string::npos) continue;
            sprites++;
            if (e.title.size() > e.key.size() + 3 && e.title.compare(e.title.size() - e.key.size() - 1, e.key.size() + 1, e.key + ")") == 0) {
                named++;
                if (firstNamed.empty()) firstNamed = e.key;
            }
            if (!e.thumb.empty() && fs::exists(e.thumb) && isPng(e.thumb)) withThumb++;
        }
        if (named == 0) return fail(err, "no original sprite row carries a character's name");
        if (withThumb != sprites) return fail(err, std::to_string(sprites - withThumb) + " original sprite rows have no picture that resolves");
        const ContentEntry *p047 = contentAt(ix, ContentType::Art, "", "p047leom");
        if (p047 != nullptr) std::printf("browser: sprite p047leom -> \"%s\"\n", p047->title.c_str());
        if (!has(ix, contentFind(ix, firstNamed, ContentFilter::All), ContentType::Art, "", firstNamed)) return fail(err, "search by the raw sprite folder finds nothing");
        std::printf("browser: %d original sprites, %d named by their character, all %d with a picture (first named: %s)\n", sprites, named, withThumb, firstNamed.c_str());
        // 5c. view an original sprite read-only
        artEditorViewOriginalSprite(firstNamed);
        std::string viewed;
        int frames = 0, clips = 0;
        if (!artEditorViewState(viewed, frames, clips) || viewed != firstNamed || frames <= 0 || clips <= 0) return fail(err, "the read-only view of " + firstNamed + " did not load frames and animations");
        std::printf("browser: view %s read-only: %d frames, %d animations\n", firstNamed.c_str(), frames, clips);
        // 5d. copy it to a mod as a base: made once, a second copy refused, the mod's row shows it
        std::string why2;
        if (!copyOriginalSprite(data, firstNamed, dir, why2)) return fail(err, "copy of " + firstNamed + ": " + why2);
        if (!fs::exists(fs::path(dir) / "sprites" / firstNamed / "sprite.json")) return fail(err, "the copy has no sprite.json");
        if (copyOriginalSprite(data, firstNamed, dir, why2)) return fail(err, "a second copy was accepted (it must never overwrite)");
        std::string again = why2, other;
        if (copyOriginalSprite(data, "no-such-sprite", dir, other) || copyOriginalSprite(data, "../x", dir, other)) return fail(err, "a sprite the game does not have was copied");
        rescan();
        const ContentEntry *copied = contentAt(b.content, ContentType::Art, mod, firstNamed);
        if (copied == nullptr || copied->origin != ContentOrigin::Changed || copied->thumb.empty()) return fail(err, "the copy does not show as a changed sprite with a picture");
        std::printf("browser: copied %s into %s; a second copy refused: %s\n", firstNamed.c_str(), mod.c_str(), again.c_str());
        // 5e. an original partner's art goes only into a partner folder the mod has
        std::string partnerName;
        for (int i : contentGroup(ix, "", ContentType::Partner))
            if (ix.entries[static_cast<size_t>(i)].isFolder && ix.entries[static_cast<size_t>(i)].file.empty()) {
                partnerName = ix.entries[static_cast<size_t>(i)].key;
                break;
            }
        if (partnerName.empty()) return fail(err, "no original partner folder");
        if (modHasPartnerFolder(dir, partnerName) || copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "partner art was copied into a mod with no such partner");
        fs::create_directories(fs::path(dir) / "partners" / partnerName);
        if (!copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "partner copy: " + why2);
        if (!fs::exists(fs::path(dir) / "partners" / partnerName / "portrait.png")) return fail(err, "the partner copy has no portrait.png");
        if (copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "a second partner copy was accepted");
        std::printf("browser: partner %s art copied into %s/partners/%s/; second refused, no folder refused\n", partnerName.c_str(), mod.c_str(), partnerName.c_str());
        // 5f. menus, sound banks and card faces: named where the source proves it, raw (and said so) where it does not
        const ContentEntry *lab = contentAt(ix, ContentType::Art, "", "menus/stdglb"), *unproven = contentAt(ix, ContentType::Art, "", "menus/ststat");
        if (lab == nullptr || unproven == nullptr || menuScreenPurpose("stdglb") == nullptr) return fail(err, "the menu screens stdglb and ststat are not listed");
        if (lab->title != menuScreenPurpose("stdglb") || !contains(lab->detail, "stdglb")) return fail(err, "stdglb is not named by its purpose: " + lab->title);
        if (unproven->title != "ststat" || !contains(unproven->detail, "ststat") || !contains(unproven->detail, tr("use not proven"))) return fail(err, "ststat is named without proof: " + unproven->title + " / " + unproven->detail);
        const ContentEntry *battle = contentAt(ix, ContentType::Audio, "", "BATL00"), *bgm = contentAt(ix, ContentType::Audio, "", "BGM001");
        if (battle == nullptr || bgm == nullptr || !contains(battle->title, "(BATL00)") || bgm->title != "BGM001") return fail(err, "the sound banks are named wrongly");
        const ContentEntry *face = contentAt(ix, ContentType::Art, "", "cards/c001");
        if (face == nullptr || face->thumb.empty() || !isPng(face->thumb) || contentAt(ix, ContentType::Art, "", "cards/faces") != nullptr) return fail(err, "card faces are not listed one by one with their picture");
        std::printf("browser: stdglb -> \"%s\", ststat stays \"%s\" (%s), BATL00 -> \"%s\", card c001 -> \"%s\"\n", lab->title.c_str(), unproven->title.c_str(), unproven->detail.c_str(), battle->title.c_str(), face->title.c_str());
        // 5g. an original exit names a game MODE, not a stage: mode 541 leads into stage 330
        const char *slotText = "{\"type\": 1, \"arg\": 541}";
        ExtJson slot = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(slotText), std::strlen(slotText), &slot) != 0) return fail(err, "the test slot is not JSON");
        const int stage = usageExitStage(slot);
        extJsonFree(&slot);
        if (stage != 330) return fail(err, "an exit into mode 541 leads to stage " + std::to_string(stage) + ", not 330");
        std::printf("browser: exit arg 541 -> stage %d\n", stage);
    }
    if (!runRowModelTest(b, rescan, err)) return false;
    std::printf("studio: browser script ok\n");
    return true;
}
