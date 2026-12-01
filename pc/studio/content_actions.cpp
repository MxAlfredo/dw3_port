// The one verb set of every browser; see content_actions.h.
#include "content_actions.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "art_ui.h"
#include "content_browser.h"
#include "content_copy.h"
#include "effect_edit_ui.h"
#include "effect_models.h"
#include "effects_ui.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "media_ui.h"
#include "model_ui.h"
#include "panels.h"
#include "partner_editor.h"
#include "process_launch.h"
#include "record_editor.h"
#include "records_model.h"
#include "table_editor.h"
#include "theme.h"
#include "ui_widgets.h"

extern "C" {
#include "../shim/mods.h"
}

namespace fs = std::filesystem;

namespace {

bool endsWith(const std::string &s, const char *tail) {
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

int modIndexOf(const std::string &source) {
    for (int i = 0; i < modsReportCount(); i++)
        if (source == modsReportAt(i)->name) return i;
    return -1;
}

std::string modDirOf(const std::string &source) {
    const int i = modIndexOf(source);
    return i >= 0 ? modsReportAt(i)->dir : std::string();
}

std::string bare(const std::string &source, const std::string &key) { return key.rfind(source + ":", 0) == 0 ? key.substr(source.size() + 1) : key; }

bool isPartnerPackage(const ContentEntry &e) { return e.type == ContentType::Partner && !contentIsTeam(e); }
bool isPatch(const ContentEntry &e) { return e.type == ContentType::Stage && e.origin == ContentOrigin::Changed; }
bool isByReference(const ContentEntry &e) { return e.type == ContentType::Model && e.key.rfind(kModelRefPrefix, 0) == 0; }
bool ownerMod(const std::string &source) { return !source.empty() && modIndexOf(source) >= 0; }
// A card folder c<nnn> only replaces the picture of an original card: it has no form.
bool isCardPicture(const ContentEntry &e) { return e.type == ContentType::Card && !e.source.empty() && e.key.rfind(e.source + ":c", 0) == 0 && e.key.size() == e.source.size() + 5; }

const char *kindNoun(const RowTarget &t) {
    switch (t.kind) {
    case RowKind::Content: return t.entry.type == ContentType::Character ? tr("part") : contentTypeNoun(t.entry.type);
    case RowKind::SpriteEffect: return tr("sprite effect");
    case RowKind::EffectModel: return tr("effect model");
    case RowKind::BattleStage: return tr("battle stage");
    case RowKind::GameDna: return tr("DNA animation");
    case RowKind::Mod: return tr("mod");
    }
    return "";
}

// "This mod is not a content mod": the kinds that add game records need a content mod.
std::string contentModReason(const std::string &source, ContentType t) {
    const int i = modIndexOf(source);
    if (i >= 0 && (t == ContentType::Item || t == ContentType::Tech || t == ContentType::Card || t == ContentType::Digimon || t == ContentType::Partner || t == ContentType::Model) && std::string(modsReportAt(i)->kind) != "content")
        return tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add items, techniques, cards, Digimon or partners.");
    return "";
}

const char *originalReason() { return tr("The original game's content cannot be changed. Copy it to a mod first."); }

} // namespace

// ---- targets ----

RowTarget rowTargetOf(const ContentEntry &e) {
    RowTarget t;
    t.entry = e;
    return t;
}

RowTarget rowTargetOfMod(const std::string &mod) {
    RowTarget t;
    t.kind = RowKind::Mod;
    t.entry.source = mod;
    t.entry.key = mod;
    t.entry.title = mod;
    t.entry.origin = ContentOrigin::Own;
    return t;
}

RowTarget rowTargetOfEffect(RowKind kind, const std::string &source, const std::string &name, const std::string &title, ContentOrigin origin, int id) {
    RowTarget t;
    t.kind = kind;
    t.id = id;
    t.entry.source = source;
    t.entry.key = name;
    t.entry.title = title;
    t.entry.origin = origin;
    if (!source.empty() && (kind == RowKind::SpriteEffect || kind == RowKind::EffectModel)) {
        const std::string dir = modDirOf(source);
        if (!dir.empty()) {
            t.entry.path = dir + (kind == RowKind::SpriteEffect ? "/effects/" : "/effect-models/") + name;
            t.entry.isFolder = true;
        }
    }
    return t;
}

Workspace rowWorkspaceOf(const RowTarget &t) {
    if (t.kind == RowKind::Mod) return currentWorkspace();
    if (t.kind != RowKind::Content) return Workspace::Battle;
    switch (t.entry.type) {
    case ContentType::Stage: return Workspace::Field;
    case ContentType::Digimon:
    case ContentType::Partner:
    case ContentType::Character: return Workspace::Characters;
    case ContentType::Item:
    case ContentType::Card:
    case ContentType::Table:
    case ContentType::Text: return Workspace::Data;
    case ContentType::Art:
    case ContentType::Audio: return Workspace::Media;
    case ContentType::Tech:
    case ContentType::Model: return Workspace::Battle;
    }
    return Workspace::Data;
}

ContentTarget rowContentTarget(const RowTarget &t) {
    ContentTarget c;
    const ContentEntry &e = t.entry;
    c.mod = e.source;
    c.key = e.key;
    c.path = e.path;
    c.noun = kindNoun(t);
    if (t.kind == RowKind::SpriteEffect || t.kind == RowKind::EffectModel) {
        c.key = e.source + ":" + e.key;
        c.names = {c.key};
        return c;
    }
    if (t.kind != RowKind::Content) return c;
    c.type = e.type;
    if (e.type == ContentType::Item || e.type == ContentType::Tech || contentIsTeam(e)) {
        c.entryFile = e.file;
        c.entryKey = e.member; // as the file writes it: without the mod's name
        c.path.clear();
        c.names = {e.key};
    } else if (e.type == ContentType::Card) {
        c.names = {e.key};
    } else if (e.type == ContentType::Model) {
        c.note = trf("The Digimon %s keeps its form but loses its own model folder: check it in its form.", e.key.c_str());
    }
    return c;
}

std::vector<std::string> rowUsageNames(const RowTarget &t) {
    const ContentEntry &e = t.entry;
    switch (t.kind) {
    case RowKind::SpriteEffect:
    case RowKind::EffectModel: return e.source.empty() ? std::vector<std::string>() : std::vector<std::string>{e.source + ":" + e.key};
    case RowKind::BattleStage:
    case RowKind::GameDna:
    case RowKind::Mod: return {};
    case RowKind::Content: break;
    }
    switch (e.type) {
    case ContentType::Stage: return {e.source.empty() || e.origin == ContentOrigin::Changed ? e.key : e.source + ":" + e.key};
    case ContentType::Digimon:
    case ContentType::Partner:
    case ContentType::Tech:
    case ContentType::Item:
    case ContentType::Card: return {e.key};
    case ContentType::Model: return isByReference(e) ? std::vector<std::string>{} : std::vector<std::string>{e.key};
    case ContentType::Art:
    case ContentType::Table: return e.source.empty() || e.path.empty() ? std::vector<std::string>() : contentNamesOfPath(e.source, e.path);
    default: return {};
    }
}

std::vector<ContentUsage> rowUsages(const RowTarget &t) {
    const std::vector<std::string> names = rowUsageNames(t);
    if (names.empty()) return {};
    std::vector<std::string> skipFiles;
    if (t.kind == RowKind::Content && !t.entry.file.empty() && (t.entry.type == ContentType::Item || t.entry.type == ContentType::Tech || t.entry.type == ContentType::Table || contentIsTeam(t.entry))) skipFiles.push_back(t.entry.file); // its own definition is not a use
    std::vector<std::string> skipFolders;
    if (t.kind == RowKind::SpriteEffect || t.kind == RowKind::EffectModel || (t.kind == RowKind::Content && t.entry.isFolder && !t.entry.path.empty() && t.entry.type != ContentType::Model && !t.entry.source.empty()))
        skipFolders.push_back(t.entry.path);
    return contentUsages(names, skipFolders, skipFiles);
}

// ---- verbs ----

std::string rowVerbText(RowVerb v, const RowTarget &t) {
    switch (v) {
    case RowVerb::Open: return tr("Open");
    case RowVerb::New: return trf("New %s...", kindNoun(t));
    case RowVerb::Duplicate: return tr("Duplicate");
    case RowVerb::Rename: return tr("Rename...");
    case RowVerb::Delete: return tr("Delete...");
    case RowVerb::ShowUsages: return tr("Show usages");
    case RowVerb::OpenFolder: return tr("Open folder");
    case RowVerb::CopyToMod: return tr("Copy to my mod");
    }
    return "";
}

RowVerbs rowVerbs(const StageBrowser &b, const RowTarget &t) {
    RowVerbs out;
    auto on = [&](RowVerb v) { out[static_cast<int>(v)].enabled = true; };
    auto off = [&](RowVerb v, const std::string &why) {
        out[static_cast<int>(v)].enabled = false;
        out[static_cast<int>(v)].reason = why;
    };
    const ContentEntry &e = t.entry;
    const bool content = t.kind == RowKind::Content;
    if (t.kind == RowKind::Mod) { // a mod row: the same eight verbs; most of them are about the mod's content, not the mod
        const int mi = modIndexOf(e.source);
        const bool hasDir = mi >= 0 && modsReportAt(mi)->dir[0] != '\0';
        const std::string noMod = tr("This verb is about the content inside the mod: use it on a row of the mod.");
        on(RowVerb::Open);
        off(RowVerb::New, tr("Use + in a workspace: the new thing goes into the mod picked in the Mods browser."));
        off(RowVerb::Duplicate, tr("A mod cannot be duplicated: export it as .zip (File) and install the copy."));
        if (hasDir) on(RowVerb::Rename);
        else off(RowVerb::Rename, tr("It has no folder of its own."));
        if (hasDir) on(RowVerb::Delete);
        else off(RowVerb::Delete, tr("It has no folder of its own."));
        off(RowVerb::ShowUsages, noMod);
        if (hasDir) on(RowVerb::OpenFolder);
        else off(RowVerb::OpenFolder, tr("It has no folder of its own."));
        off(RowVerb::CopyToMod, noMod);
        return out;
    }
    const bool original = e.source.empty();
    const bool own = ownerMod(e.source);
    on(RowVerb::Open);
    // New
    NewKind nk;
    if (content && newKindOfContent(e.type, nk)) {
        const std::string why = newKindReason(b, nk);
        if (why.empty()) on(RowVerb::New);
        else off(RowVerb::New, why);
    } else if (t.kind == RowKind::SpriteEffect || t.kind == RowKind::EffectModel) {
        const std::string why = newKindReason(b, t.kind == RowKind::SpriteEffect ? NewKind::SpriteEffect : NewKind::EffectModel);
        if (why.empty()) on(RowVerb::New);
        else off(RowVerb::New, why);
    } else if (t.kind == RowKind::BattleStage) {
        off(RowVerb::New, tr("Battle stages are the game's own: a mod cannot add one yet."));
    } else if (t.kind == RowKind::GameDna) {
        off(RowVerb::New, tr("Add a DNA pair in the Pair / DNA tab of a partner of a mod (Characters)."));
    } else {
        off(RowVerb::New, contentNewReason(ContentType::Character));
    }
    // Duplicate and Rename
    for (RowVerb v : {RowVerb::Duplicate, RowVerb::Rename}) {
        const CopyHow how = v == RowVerb::Rename ? CopyHow::Rename : CopyHow::Duplicate;
        if (!content) {
            off(v, original ? std::string(originalReason()) : (t.kind == RowKind::SpriteEffect || t.kind == RowKind::EffectModel) ? tr("Scripts name an effect by its folder: copy or rename it by hand and edit the scripts.") : std::string(originalReason()));
        } else if (!own) {
            off(v, how == CopyHow::Rename ? std::string(originalReason()) : tr("Originals are copied into a mod with Copy to my mod."));
        } else if (e.type == ContentType::Stage) {
            if (isPatch(e)) off(v, tr("A patch's folder name is the stage number: it cannot be renamed or copied."));
            else on(v);
        } else if (contentIsTeam(e)) {
            off(v, how == CopyHow::Rename ? tr("A team is a row of its file: edit its key in its editor.") : tr("A team is a row of its file: add another in its editor."));
        } else if (isCardPicture(e) || (e.type == ContentType::Card && e.origin == ContentOrigin::Changed)) {
            off(v, tr("This folder replaces the picture of an original card by its number: it keeps that name."));
        } else {
            const std::string why = contentCopyUnsupported(how, e.type);
            if (why.empty()) on(v);
            else off(v, why);
        }
    }
    // Delete
    if (!content) {
        if (t.kind == RowKind::SpriteEffect || t.kind == RowKind::EffectModel) {
            if (own && !e.path.empty()) on(RowVerb::Delete);
            else off(RowVerb::Delete, tr("The original game's content cannot be deleted."));
        } else {
            off(RowVerb::Delete, tr("The original game's content cannot be deleted."));
        }
    } else if (!own) {
        off(RowVerb::Delete, tr("The original game's content cannot be deleted."));
    } else if (e.type == ContentType::Character) {
        off(RowVerb::Delete, tr("This part belongs to the main character."));
    } else if (e.type == ContentType::Digimon && e.origin == ContentOrigin::Changed) {
        off(RowVerb::Delete, tr("That folder is a change to an original Digimon, not a Digimon of the mod: originals cannot be deleted. Revert its fields in its form instead."));
    } else if (isByReference(e)) {
        off(RowVerb::Delete, tr("This model is the Digimon's reference to an original fighter: edit or delete the Digimon."));
    } else {
        on(RowVerb::Delete);
    }
    // Show usages
    if (rowUsageNames(t).empty()) off(RowVerb::ShowUsages, tr("Nothing refers to this by name: it stands for a file of the game."));
    else on(RowVerb::ShowUsages);
    // Open folder
    if (e.path.empty()) off(RowVerb::OpenFolder, tr("It has no file of its own."));
    else on(RowVerb::OpenFolder);
    // Copy to my mod
    if (!original) {
        off(RowVerb::CopyToMod, tr("It is in a mod already."));
    } else if (!content) {
        off(RowVerb::CopyToMod, tr("The game's effects and stages are used by their number: a mod replaces one with an effect of its own (+ > Sprite effect)."));
    } else if (newTargetMod(b).empty()) {
        off(RowVerb::CopyToMod, tr("Pick a mod in the Mods browser first: the copy is made into it."));
    } else {
        const bool sprite = e.type == ContentType::Art && e.key.find('/') == std::string::npos && e.isFolder && !e.path.empty() && fs::exists(fs::path(e.path) / "sprite.json");
        const bool partnerArt = isPartnerPackage(e) && e.key.find(':') == std::string::npos && e.file.empty();
        if (sprite || partnerArt || e.type == ContentType::Table) on(RowVerb::CopyToMod);
        else if (e.type == ContentType::Item || e.type == ContentType::Tech || e.type == ContentType::Card) {
            const std::string why = contentModReason(newTargetMod(b), e.type);
            if (why.empty()) on(RowVerb::CopyToMod);
            else off(RowVerb::CopyToMod, why);
        } else if (e.type == ContentType::Digimon) off(RowVerb::CopyToMod, tr("Make a new Digimon based on it with + > Digimon: the wizard asks the base and the model."));
        else if (e.type == ContentType::Stage) off(RowVerb::CopyToMod, tr("Open it, then + > Stage makes a copy of the open original."));
        else off(RowVerb::CopyToMod, tr("It is a file of the game: a mod replaces it with its own (+ in this workspace)."));
    }
    return out;
}

namespace {

// The documents opened lately in each workspace (the Start tab lists them); the newest first.
struct Recent {
    Workspace workspace;
    RowTarget target;
};
std::vector<Recent> gRecent;
StageBrowser *gRecentBrowser = nullptr;

void noteRecent(const RowTarget &t) {
    const Workspace w = rowWorkspaceOf(t);
    gRecent.erase(std::remove_if(gRecent.begin(), gRecent.end(), [&](const Recent &r) { return r.workspace == w && r.target.entry.type == t.entry.type && r.target.entry.source == t.entry.source && r.target.entry.key == t.entry.key; }), gRecent.end());
    gRecent.insert(gRecent.begin(), Recent{w, t});
    int kept = 0;
    for (size_t i = 0; i < gRecent.size();)
        if (gRecent[i].workspace == w && ++kept > 8) gRecent.erase(gRecent.begin() + static_cast<long>(i));
        else i++;
}

void openContent(StageBrowser &b, const RowTarget &t) {
    const ContentEntry &e = t.entry;
    const int mi = modIndexOf(e.source);
    if (mi >= 0) b.selectedMod = mi;
    if (e.type == ContentType::Stage) { // the Studio opens it in the Map (and the Field workspace)
        b.sel.active = false;
        b.action = BrowserAction();
        b.action.act = BrowserAct::OpenStage;
        b.action.mod = e.source.empty() ? kOriginalMod : e.source;
        b.action.stage = e.key;
        setWorkspace(Workspace::Field);
        return;
    }
    b.sel.active = true;
    b.sel.type = e.type;
    b.sel.source = e.source;
    b.sel.key = e.key;
    setWorkspace(rowWorkspaceOf(t));
    noteRecent(t);
    const bool mine = !e.source.empty();
    // the mod a game text or sound is written into: the entry's own, else the one picked
    const std::string target = mine ? e.source : newTargetMod(b);
    switch (e.type) {
    case ContentType::Table: tableEditorRequest(e.source, e.key); break;
    case ContentType::Partner:
        if (!(mine && e.file.empty())) partnerEditorRequest(e.source, e.key, contentIsTeam(e)); // (a mod's folder with art only replaces pictures: no form)
        break;
    case ContentType::Item:
    case ContentType::Tech:
    case ContentType::Digimon:
    case ContentType::Card:
        if (!isCardPicture(e)) recordEditorRequest(e.source, e.type, e.key);
        break;
    case ContentType::Art: {
        std::error_code ec;
        const bool sprite = e.isFolder && !e.path.empty() && e.key.find('/') == std::string::npos && fs::exists(fs::path(e.path) / "sprite.json", ec);
        if (mine) {
            if (sprite) artEditorShowAnim(e.source, ArtTab::Sprite, e.key);
            else artEditorRequest(e.source);
        } else if (sprite) {
            artEditorViewOriginalSprite(e.key);
        }
        break;
    }
    case ContentType::Text:
        if (!target.empty() && e.key.size() > 2) mediaEditorShowText(target, -1, e.key.substr(2), -1);
        break;
    case ContentType::Audio:
        if (!target.empty()) mediaEditorShowAudio(target, e.key, "");
        break;
    case ContentType::Model:
        if (isByReference(e)) modelEditorViewByReference(e.source, e.key.substr(std::strlen(kModelRefPrefix)));
        else if (mine) modelEditorRequest(e.source, e.key);
        else modelEditorViewOriginal(std::atoi(e.key.c_str() + e.key.rfind('/') + 1));
        break;
    case ContentType::Stage:
    case ContentType::Character: break;
    }
}

} // namespace

void rowRun(StageBrowser &b, const RowTarget &t, RowVerb v) {
    const ContentEntry &e = t.entry;
    const bool content = t.kind == RowKind::Content;
    switch (v) {
    case RowVerb::Open:
        if (content) openContent(b, t);
        else if (t.kind == RowKind::Mod) { // the mod is the Inspector's subject
            b.selectedMod = modIndexOf(e.source);
            b.sel.active = false;
        }
        break;
    case RowVerb::New: {
        NewKind nk;
        if (t.kind == RowKind::SpriteEffect) nk = NewKind::SpriteEffect;
        else if (t.kind == RowKind::EffectModel) nk = NewKind::EffectModel;
        else if (!content || !newKindOfContent(e.type, nk)) break;
        const std::string mod = newTargetMod(b);
        if (!mod.empty() && newKindReason(b, nk).empty()) {
            if (content) setWorkspace(rowWorkspaceOf(t));
            newKindRun(b, nk, mod);
        }
        break;
    }
    case RowVerb::Duplicate:
    case RowVerb::Rename:
        if (t.kind == RowKind::Mod) {
            if (v == RowVerb::Rename) {
                b.action = BrowserAction();
                b.action.act = BrowserAct::RenameMod;
                b.action.mod = e.source;
            }
            break;
        }
        if (!content) break;
        b.action = BrowserAction();
        if (e.type == ContentType::Stage) {
            b.action.act = v == RowVerb::Rename ? BrowserAct::RenameStage : BrowserAct::DuplicateStage;
            b.action.mod = e.source;
            b.action.stage = e.key;
        } else {
            b.action.act = v == RowVerb::Rename ? BrowserAct::RenameContent : BrowserAct::DuplicateContent;
            b.action.target = rowContentTarget(t);
        }
        break;
    case RowVerb::Delete:
        b.action = BrowserAction();
        if (t.kind == RowKind::Mod) {
            b.action.act = BrowserAct::DeleteMod;
            b.action.mod = e.source;
        } else if (content && e.type == ContentType::Stage) {
            b.action.act = BrowserAct::DeleteStage;
            b.action.mod = e.source;
            b.action.stage = e.key;
        } else if (content && (e.type == ContentType::Digimon || isPartnerPackage(e))) {
            b.action.act = e.type == ContentType::Digimon ? BrowserAct::DeleteDigimon : BrowserAct::DeletePartner;
            b.action.mod = e.source;
            b.action.stage = bare(e.source, e.key);
        } else {
            b.action.act = BrowserAct::DeleteContent;
            b.action.target = rowContentTarget(t);
        }
        break;
    case RowVerb::ShowUsages: rowShowUsages(b, t); break;
    case RowVerb::OpenFolder:
        if (t.kind == RowKind::Mod) {
            b.action = BrowserAction();
            b.action.act = BrowserAct::OpenFolder;
            b.action.mod = e.source;
        } else if (!e.path.empty()) {
            std::string err;
            if (!openInFileManager(e.path, err)) b.notice = err;
        }
        break;
    case RowVerb::CopyToMod: {
        const std::string mod = newTargetMod(b);
        if (!content || mod.empty() || !e.source.empty()) break;
        if (e.type == ContentType::Table) {
            b.pendingTableMod = mod;
            b.pendingTable = e.key;
        } else if (e.type == ContentType::Item || e.type == ContentType::Tech || e.type == ContentType::Card) {
            contentBrowserCreateFromBase(mod, e.type, std::atoi(e.key.c_str() + e.key.rfind('/') + 1), e.title);
        } else {
            contentBrowserCopyOriginal(isPartnerPackage(e), e.key, mod);
        }
        break;
    }
    }
}

// ---- show usages ----

namespace {

struct UsagesState {
    bool open = false, openRequested = false;
    std::string title;
    std::vector<ContentUsage> list;
} U;

} // namespace

void rowShowUsages(StageBrowser &b, const RowTarget &t) {
    (void)b;
    U.title = t.entry.title.empty() ? t.entry.key : t.entry.title;
    U.list = rowUsages(t);
    U.openRequested = true;
    U.open = true;
}

bool contentUsagesOpen() { return U.open; }

bool contentUsagesOpenEntry(StageBrowser &b, size_t index) {
    if (index >= U.list.size()) return false;
    const ContentUsage &u = U.list[index];
    const std::string dir = modDirOf(u.mod);
    const std::string abs = fs::path(dir + "/" + u.file).lexically_normal().generic_string();
    for (const ContentEntry &e : b.content.entries) {
        if (e.source != u.mod || e.type == ContentType::Character) continue;
        const std::string f = e.file.empty() ? std::string() : fs::path(e.file).lexically_normal().generic_string();
        const std::string p = e.path.empty() ? std::string() : fs::path(e.path).lexically_normal().generic_string();
        const bool sameFile = !f.empty() && f == abs;
        const bool inFolder = e.isFolder && !p.empty() && abs.size() > p.size() && abs.compare(0, p.size(), p) == 0 && abs[p.size()] == '/';
        if (sameFile || inFolder) {
            rowRun(b, rowTargetOf(e), RowVerb::Open);
            return true;
        }
    }
    std::string err;
    if (!openInFileManager(abs, err)) b.notice = err;
    return true;
}

int contentActionsRecentCount(Workspace w) {
    int n = 0;
    for (const Recent &r : gRecent) n += r.workspace == w ? 1 : 0;
    return n;
}

void contentActionsDrawRecent(Workspace w, float wrap) {
    ImGui::Dummy(ImVec2(0, themeSpace(3)));
    const float left = std::max(0.0f, (ImGui::GetWindowWidth() - wrap) * 0.5f);
    bool any = false;
    for (const Recent &r : gRecent) any = any || r.workspace == w;
    ImGui::SetCursorPosX(left);
    ImGui::TextColored(themeTextMuted(), "%s", any ? tr("Recently opened") : tr("Nothing opened yet in this session."));
    const std::vector<Recent> recent = gRecent; // opening one reorders the list
    for (const Recent &r : recent) {
        if (r.workspace != w) continue;
        const ContentEntry &e = r.target.entry;
        ImGui::SetCursorPosX(left);
        ImGui::PushID((e.key + "\n" + e.source + std::to_string(static_cast<int>(e.type))).c_str());
        const std::string label = std::string(contentTypeIcon(e.type)) + "  " + (e.title.empty() ? e.key : e.title) + "###recent";
        if (ImGui::Selectable(label.c_str(), false, 0, ImVec2(wrap, 0)) && gRecentBrowser != nullptr) openContent(*gRecentBrowser, r.target);
        if (ImGui::IsItemHovered()) uiTooltipText((std::string(contentTypeNoun(e.type)) + (e.source.empty() ? std::string() : " - " + e.source)).c_str());
        ImGui::PopID();
    }
}

void contentActionsDraw(StageBrowser &b) {
    gRecentBrowser = &b;
    if (U.openRequested) {
        ImGui::OpenPopup("###usages");
        U.openRequested = false;
    }
    const ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(ImGui::GetFontSize() * 44, ImGui::GetFontSize() * 30));
    if (!ImGui::BeginPopupModal((std::string(tr("Usages")) + "###usages").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!ImGui::IsPopupOpen("###usages")) U.open = false;
        return;
    }
    ImGui::TextWrapped("%s", trf("Where the mods name %s", U.title.c_str()).c_str());
    ImGui::Separator();
    if (U.list.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("No file of any mod names it."));
    size_t picked = U.list.size();
    for (size_t i = 0; i < U.list.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable((U.list[i].mod + "/" + U.list[i].file + "###u").c_str())) picked = i;
        if (ImGui::IsItemHovered()) uiTooltipText(trf("Opens it. It names %s.", U.list[i].name.c_str()).c_str());
        ImGui::PopID();
    }
    ImGui::Spacing();
    bool close = ImGui::Button(trId("Close")) || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (picked < U.list.size()) {
        contentUsagesOpenEntry(b, picked);
        close = true;
    }
    if (close) {
        ImGui::CloseCurrentPopup();
        U.open = false;
    }
    ImGui::EndPopup();
}

// ---- the "+" menus ----

bool newKindOfContent(ContentType t, NewKind &out) {
    switch (t) {
    case ContentType::Stage: out = NewKind::Stage; return true;
    case ContentType::Digimon: out = NewKind::Digimon; return true;
    case ContentType::Partner: out = NewKind::Partner; return true;
    case ContentType::Tech: out = NewKind::Tech; return true;
    case ContentType::Item: out = NewKind::Item; return true;
    case ContentType::Card: out = NewKind::Card; return true;
    case ContentType::Table: out = NewKind::Table; return true;
    case ContentType::Art: out = NewKind::Art; return true;
    case ContentType::Text: out = NewKind::Text; return true;
    case ContentType::Audio: out = NewKind::Audio; return true;
    case ContentType::Model: out = NewKind::Model; return true;
    case ContentType::Character: return false;
    }
    return false;
}

std::vector<NewKind> newKindsFor(Workspace w) {
    switch (w) {
    case Workspace::Field: return {NewKind::Stage};
    case Workspace::Battle: return {NewKind::Tech, NewKind::SpriteEffect, NewKind::EffectModel};
    case Workspace::Characters: return {NewKind::Digimon, NewKind::Partner, NewKind::Enemy};
    case Workspace::Data: return {NewKind::Item, NewKind::Card, NewKind::Table, NewKind::Text};
    case Workspace::Media: return {NewKind::Art, NewKind::Audio, NewKind::Movie, NewKind::Model};
    default: return {};
    }
}

const char *newKindLabel(NewKind k) {
    switch (k) {
    case NewKind::Stage: return TR_NOOP("Stage");
    case NewKind::Digimon: return TR_NOOP("Digimon (wizard)");
    case NewKind::Enemy: return TR_NOOP("Enemy (wizard)");
    case NewKind::Partner: return TR_NOOP("Partner (wizard)");
    case NewKind::Tech: return TR_NOOP("Technique");
    case NewKind::Item: return TR_NOOP("Item");
    case NewKind::Card: return TR_NOOP("Card");
    case NewKind::Table: return TR_NOOP("Table");
    case NewKind::Text: return TR_NOOP("Text");
    case NewKind::Art: return TR_NOOP("Picture");
    case NewKind::Audio: return TR_NOOP("Sound");
    case NewKind::Movie: return TR_NOOP("Movie");
    case NewKind::Model: return TR_NOOP("3D model");
    case NewKind::SpriteEffect: return TR_NOOP("Sprite effect");
    case NewKind::EffectModel: return TR_NOOP("Effect model");
    }
    return "";
}

const char *newKindIcon(NewKind k) {
    switch (k) {
    case NewKind::Stage: return ICON_MAP_PIN;
    case NewKind::Digimon:
    case NewKind::Enemy: return ICON_SWORDS;
    case NewKind::Partner: return ICON_USER;
    case NewKind::Tech:
    case NewKind::Item: return ICON_GIFT;
    case NewKind::Card: return ICON_LAYERS;
    case NewKind::Table: return ICON_GRID_2X2;
    case NewKind::Text: return ICON_PENCIL;
    case NewKind::Art: return ICON_BRUSH;
    case NewKind::Audio: return ICON_WAVES;
    case NewKind::Movie: return ICON_PLAY;
    case NewKind::Model: return ICON_BOX;
    case NewKind::SpriteEffect: return ICON_SPARKLES;
    case NewKind::EffectModel: return ICON_LAYERS;
    }
    return "";
}

std::string newTargetMod(const StageBrowser &b) {
    if (b.selectedMod >= 0 && b.selectedMod < modsReportCount()) return modsReportAt(b.selectedMod)->name;
    if (b.sel.active && modIndexOf(b.sel.source) >= 0) return b.sel.source; // a row of a mod picked (the Battle browser has no mod list)
    if (modsReportCount() == 1) return modsReportAt(0)->name;
    return "";
}

namespace {

ContentType contentTypeOfNew(NewKind k) {
    switch (k) {
    case NewKind::Stage: return ContentType::Stage;
    case NewKind::Digimon:
    case NewKind::Enemy: return ContentType::Digimon;
    case NewKind::Partner: return ContentType::Partner;
    case NewKind::Tech: return ContentType::Tech;
    case NewKind::Item: return ContentType::Item;
    case NewKind::Card: return ContentType::Card;
    case NewKind::Table: return ContentType::Table;
    case NewKind::Text: return ContentType::Text;
    case NewKind::Art: return ContentType::Art;
    case NewKind::Audio:
    case NewKind::Movie: return ContentType::Audio;
    case NewKind::Model: return ContentType::Model;
    default: return ContentType::Character;
    }
}

} // namespace

std::string newKindReason(const StageBrowser &b, NewKind k) {
    const std::string mod = newTargetMod(b);
    if (k == NewKind::SpriteEffect || k == NewKind::EffectModel) { // (the effects dialog asks which mod: any content mod will do)
        for (int i = 0; i < modsReportCount(); i++)
            if (std::string(modsReportAt(i)->kind) == "content") return "";
        return tr("There is no content mod yet: make one with New mod... (kind content).");
    }
    if (mod.empty()) return tr("Pick a mod in the Mods browser first: the new thing is made in it.");
    const ContentType t = contentTypeOfNew(k);
    std::string why = contentNewReason(t);
    if (why.empty()) why = contentModReason(mod, t);
    return why;
}

bool newKindRun(StageBrowser &b, NewKind k, const std::string &mod) {
    if (!newKindReason(b, k).empty()) return false;
    switch (k) {
    case NewKind::Stage:
        b.action = BrowserAction();
        b.action.act = BrowserAct::NewStage;
        b.action.mod = mod;
        break;
    case NewKind::Digimon: partnerWizardRequest(mod, 2); break; // W29: one entry, whose first step asks what kind of Digimon
    case NewKind::Enemy: partnerWizardRequest(mod, 1); break;
    case NewKind::Partner: partnerWizardRequest(mod, 0); break;
    case NewKind::Tech: recordNewRequest(mod, ContentType::Tech); break;
    case NewKind::Item: recordNewRequest(mod, ContentType::Item); break;
    case NewKind::Card: recordNewRequest(mod, ContentType::Card); break;
    case NewKind::Table:
        b.newTableMod = mod;
        b.wantNewTable = true;
        break;
    case NewKind::Text: mediaEditorRequest(mod, MediaTab::Texts); break;
    case NewKind::Art: artEditorRequest(mod); break;
    case NewKind::Audio: mediaEditorRequest(mod, MediaTab::Audio); break;
    case NewKind::Movie: mediaEditorRequest(mod, MediaTab::Movies); break;
    case NewKind::Model: modelEditorRequest(mod, ""); break;
    case NewKind::SpriteEffect: effectsViewerAskNew(false); break;
    case NewKind::EffectModel: effectsViewerAskNew(true); break;
    }
    return true;
}
