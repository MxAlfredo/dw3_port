// The headless proof of the workspaces; see smoke_workspaces.h.
#include "smoke_workspaces.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <filesystem>

#include "art_ui.h"
#include "audio_model.h"
#include "game_texts.h"
#include "tech_edit_ui.h"
#include "documents.h"
#include "battle_browser.h"
#include "content_actions.h"
#include "media_ui.h"
#include "partner_editor.h"
#include "table_editor.h"
#include "tech_doc.h"
#include "battle_stages.h"
#include "content_index.h"
#include "dna_player.h"
#include "effect_edit_ui.h"
#include "effect_models.h"
#include "effects_ui.h"
#include "record_editor.h"
#include "i18n.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "inspector.h"
#include "model_ui.h"
#include "modes.h"
#include "panels.h"
#include "mechanics.h"
#include "problems_panel.h"
#include "stage_browser.h"
#include "story_guide.h"
#include "ui_scale.h"
#include "workspaces.h"

extern "C" {
#include "../shim/effect_model_mod.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

ImGuiWindow *win(const char *english) { return ImGui::FindWindowByName(winId(english)); }

// Drawn in the last frame.
bool shown(const char *english) {
    ImGuiWindow *w = win(english);
    return w != nullptr && w->Active;
}

// Where a window's left edge is as a share of the screen's width.
float leftShare(const char *english) {
    ImGuiWindow *w = win(english);
    return w == nullptr ? -1.0f : (w->Pos.x - ImGui::GetMainViewport()->Pos.x) / ImGui::GetMainViewport()->Size.x;
}

const Panel kField[] = {PANEL_MODS, PANEL_MAP, PANEL_SCENE, PANEL_INSPECTOR, PANEL_PROBLEMS, PANEL_FLAGS, PANEL_ASSETS};
const Panel kFieldOnly[] = {PANEL_MAP, PANEL_SCENE, PANEL_FLAGS, PANEL_ASSETS, PANEL_PROBLEMS};
const char *name(Panel p) { return panelTitle(p); }

int gPhase = 0;
int gWait = 0;       // frames to wait after an action (the dock settles)
int gFrames = 0;     // frames since the proof started
int gGameModel = -1; // an effect model of the game (not a mod's)
std::vector<std::string> gKeys; // the fighter's and the technique's content keys the browser proof opens
float gInspectorLeft = 0.0f; // Field's Inspector, as the proof moved it

bool ready() {
    if (gFrames < 6 || !workspaceSettled()) return false;
    if (gWait > 0) {
        gWait--;
        return false;
    }
    return true;
}

void act(int frames = 4) { gWait = frames; }

std::string iniText() { return ImGui::SaveIniSettingsToMemory(); }

// ---- W38c: a double-click (rowRun Open) on each kind of row ----

struct OpenCase {
    const char *what;
    ContentType type;
    const char *source; // "" the game's, else the mod
    const char *key;
    Workspace home;
};

const OpenCase kOpenCases[] = {
    {"a mod's stage patch", ContentType::Stage, "betamon-pack", "s330", Workspace::Field},
    {"a mod's Digimon", ContentType::Digimon, "betamon-pack", "betamon-pack:betamon", Workspace::Characters},
    {"a mod's partner", ContentType::Partner, "betamon-pack", "betamon-pack:betamon", Workspace::Characters},
    {"a mod's item", ContentType::Item, "betamon-pack", "betamon-pack:betamon-ddna", Workspace::Data},
    {"a mod's technique", ContentType::Tech, "betamon-pack", "betamon-pack:spark-bubble", Workspace::Battle},
    {"a table patch", ContentType::Table, "betamon-pack", "field_encounters", Workspace::Data},
    {"a game text file", ContentType::Text, "", "esdmg200", Workspace::Data},
    {"a game sprite", ContentType::Art, "", "p047leom", Workspace::Media},
    {"a game sound bank", ContentType::Audio, "", "BATL00", Workspace::Media},
    {"a mod's 3D model", ContentType::Model, "betamon-pack", "betamon", Workspace::Battle},
};
constexpr int kOpenCaseCount = static_cast<int>(sizeof kOpenCases / sizeof kOpenCases[0]);
int gCase = 0, gStep = 0;

// The mod an original's media document is written into: the one the proof picked (the Mods browser's selection).
std::string mediaMod(const OpenCase &c) { return c.source[0] == 0 ? "betamon-pack" : c.source; }

// The id (documents.h) of the document an entry opens; "" for a kind that is not a document of Characters, Data or Media.
std::string docIdOf(const OpenCase &c, const ContentEntry &e) {
    switch (c.type) {
    case ContentType::Digimon:
    case ContentType::Item:
    case ContentType::Tech: return recordEditorId(e.source, e.type, e.key);
    case ContentType::Partner: return partnerEditorId(e.source, e.key, false);
    case ContentType::Table: return tableEditorId(e.source, e.key);
    case ContentType::Art: return c.source[0] == 0 ? artEditorOriginalId(e.key) : artEditorSpriteId(c.source, e.key); // (the game's sprite opens read-only)
    case ContentType::Text: return mediaEditorTextId(mediaMod(c), e.key.substr(2));
    case ContentType::Audio: return mediaEditorSoundId(mediaMod(c), e.key, "");
    default: return std::string();
    }
}

// The document's tab: a docked window in the middle of the workspace, never a pop-up.
bool tabInCentre(const std::string &id) {
    ImGuiWindow *w = ImGui::FindWindowByName(("###doc:" + id).c_str());
    return w != nullptr && w->Active && !(w->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Modal)) && w->DockId != 0 && w->DockId == workspaceCentreDock();
}

bool anyPopup() { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }

bool openKindsStep(StageBrowser &browser, std::string &err, bool &done) {
    if (gCase >= kOpenCaseCount) {
        gPhase = 300; // the documents: several at once, reopening, closing, Ctrl+S
        return true;
    }
    const OpenCase &c = kOpenCases[gCase];
    if (gStep == 0) { // start from a workspace that is not the home of the kind
        setWorkspace(c.home == Workspace::Test ? Workspace::Field : Workspace::Test);
        act();
        gStep = 1;
        return true;
    }
    if (gStep == 1) {
        const ContentEntry *e = contentAt(browser.content, c.type, c.source, std::string(c.key));
        if (e == nullptr && c.type == ContentType::Model) { // a mod's model: the one a Digimon takes by reference
            for (const ContentEntry &x : browser.content.entries)
                if (x.type == ContentType::Model && x.source == c.source) e = &x;
        }
        if (e == nullptr) return fail(err, std::string("no row for ") + c.what);
        if (c.type == ContentType::Digimon || c.type == ContentType::Item || c.type == ContentType::Tech) recordEditorCloseFor(e->source, e->key);
        for (int i = 0; i < modsReportCount(); i++)
            if (std::string(c.source).empty() ? std::string("betamon-pack") == modsReportAt(i)->name : std::string(c.source) == modsReportAt(i)->name) browser.selectedMod = i;
        browser.action = BrowserAction();
        rowRun(browser, rowTargetOf(*e), RowVerb::Open);
        if (c.type == ContentType::Stage && (browser.action.act != BrowserAct::OpenStage || browser.action.mod != c.source || browser.action.stage != c.key)) return fail(err, "opening a stage did not ask the Studio to open it");
        browser.action = BrowserAction();
        if (!browser.sel.active && c.type != ContentType::Stage) return fail(err, std::string("opening ") + c.what + " did not select it into the Inspector");
        act(c.home == Workspace::Battle ? 40 : 8); // (a Battle document asked for the focus for 30 frames while its dock settled: the last one's request must run out)
        gStep = 2;
        return true;
    }
    if (currentWorkspace() != c.home) return fail(err, std::string("opening ") + c.what + " went to " + workspaceName(currentWorkspace()) + ", not " + workspaceName(c.home));
    if (c.type == ContentType::Stage) {
        // a stage opens in the Map: not a document
    } else if (c.home != Workspace::Battle || c.type == ContentType::Tech) { // (a technique is a document of Battle; the 3D model is the viewer)
        const ContentEntry *e = contentAt(browser.content, c.type, c.source, std::string(c.key));
        if (e == nullptr) return fail(err, std::string("no row for ") + c.what);
        const std::string id = docIdOf(c, *e);
        if (!documentsIsOpen(id) || !documentsIsShown(id)) return fail(err, std::string("opening ") + c.what + " did not open its document (" + id + ", open " + std::to_string(documentsIsOpen(id)) + ", shown " + std::to_string(documentsIsShown(id)) + ", front " + documentsFrontIn(c.home) + ", " + [&]() { ImGuiWindow *w = ImGui::FindWindowByName(("###doc:" + id).c_str()); return w == nullptr ? std::string("no window") : "dock " + std::to_string(w->DockId) + " centre " + std::to_string(workspaceCentreDock()) + " active " + std::to_string(w->Active) + " hidden " + std::to_string(w->Hidden) + " tabvis " + std::to_string(w->DockTabIsVisible) + " nav " + (ImGui::GetCurrentContext()->NavWindow ? ImGui::GetCurrentContext()->NavWindow->Name : "-"); }() + ")");
        if (!tabInCentre(id)) return fail(err, std::string("the document of ") + c.what + " is not a tab in the middle of " + workspaceName(c.home));
        if (anyPopup()) return fail(err, std::string("opening ") + c.what + " opened a pop-up: no editor is a modal any more");
    } else if (!modelEditorIsOpen()) return fail(err, std::string("opening ") + c.what + " did not open its editor");
    std::printf("studio: workspaces: double-click on %s -> %s workspace, its editor open\n", c.what, workspaceName(c.home));
    gCase++;
    gStep = 0;
    if (gCase == kOpenCaseCount) { // the Battle rows (effects, effect models, battle stages, DNA) have the same eight verbs
        const RowTarget rows[] = {rowTargetOfEffect(RowKind::SpriteEffect, "", "5", "Effect 5", ContentOrigin::Original, 5), rowTargetOfEffect(RowKind::EffectModel, "", "3", "Effect model 3", ContentOrigin::Original, 3),
                                  rowTargetOfEffect(RowKind::BattleStage, "", "1", "Stage 1", ContentOrigin::Original, 1), rowTargetOfEffect(RowKind::GameDna, "", "0", "A + B", ContentOrigin::Original, 0)};
        for (const RowTarget &t : rows) {
            const RowVerbs v = rowVerbs(browser, t);
            if (!v[0].enabled || v[static_cast<size_t>(RowVerb::Delete)].enabled || v[static_cast<size_t>(RowVerb::Delete)].reason.empty() || v[static_cast<size_t>(RowVerb::Rename)].enabled || v[static_cast<size_t>(RowVerb::Rename)].reason.empty())
                return fail(err, "an original Battle row does not have Open and refuse Rename and Delete with a reason");
        }
        std::printf("studio: workspaces: the Battle rows (effects, effect models, battle stages, DNA animations) have the same eight verbs; the game's refuse Rename and Delete with a reason\n");
    }
    return true;
}

// W38d: several documents at once, reopening one brings its tab forward, a document with unsaved changes asks before it closes, Ctrl+S saves the focused one, quitting asks, and none of it needs the Inspector.
int gDoc = 0;
std::string gItem, gTable, gTech, gTech2;

const ContentEntry *rowOf(const StageBrowser &b, ContentType t, const char *source, const char *key) { return contentAt(b.content, t, source, key); }

// W38e: the technique is ONE document: stats, script, player, fit and users in its tabs, the same document from every place that opens a technique, and none of the old technique UIs.
int gTechStep = 0;
bool techDocStep(StageBrowser &browser, std::string &err, const std::function<void()> &next) {
    const std::string ref = "betamon-pack:spark-bubble";
    switch (gTechStep) {
    case 0: {
        const std::vector<std::string> sections = techDocSections(gTech);
        const std::vector<std::string> want = {"Stats", "Script", "Player", "Fit", "Used by"};
        if (sections != want) return fail(err, "the technique document does not have the sections Stats, Script, Player, Fit and Used by (" + std::to_string(sections.size()) + " found)");
        if (techDocCasterCount(gTech) < 1) return fail(err, "the technique document found no Digimon that plays spark-bubble (Betamon lists it)");
        std::printf("studio: workspaces: the technique document has Stats, Script, Player, Fit and Used by; %d Digimon play it\n", techDocCasterCount(gTech));
        // every entry point opens that same document: a Digimon's slot or the Techniques dock (recordEditorOpenTech), the Battle browser's row and the Mods browser's row
        recordEditorOpenTech(ref);
        battleBrowserOpen(browser, BattleKind::Technique, "betamon-pack", ref);
        const ContentEntry *e = contentAt(browser.content, ContentType::Tech, "betamon-pack", ref);
        if (e == nullptr) return fail(err, "no row for the technique");
        rowRun(browser, rowTargetOf(*e), RowVerb::Open);
        act(6);
        gTechStep = 1;
        return true;
    }
    case 1:
        if (documentsOpenIn(Workspace::Battle).size() != 1 || documentsOpenIn(Workspace::Data).size() != 2) return fail(err, "an entry point of the technique opened a second technique document or a form in Data");
        if (ImGui::FindWindowByName("###scripteditor") != nullptr) return fail(err, "the technique script editor is still a window of its own");
        std::printf("studio: workspaces: a Digimon's slot, the Battle browser and the Mods browser open the same technique document (still one tab)\n");
        techDocShowSection(gTech, 2);
        act(10);
        gTechStep = 2;
        return true;
    case 2:
        if (!techDocPlayerActive(gTech)) return fail(err, "the Player section did not play the technique");
        std::printf("studio: workspaces: the technique's Player section plays it in 3D\n");
        techDocShowSection(gTech, 0);
        act(6);
        gTechStep = 3;
        return true;
    case 3: // Player, Stats, Player again: the player's caches were freed when it stopped, the caster the document built must still be there
        if (techDocPlayerActive(gTech)) return fail(err, "the player runs while its section is not shown");
        techDocShowSection(gTech, 2);
        act(10);
        gTechStep = 4;
        return true;
    case 4: {
        if (!techDocPlayerActive(gTech)) return fail(err, "the Player section did not play the technique again after another section");
        if (!techDocCasterLive(gTech)) return fail(err, "the technique document's caster was freed when its player stopped (Stats, then Player again draws freed memory)");
        std::printf("studio: workspaces: Player, Stats, Player again plays with the caster still alive\n");
        // a second technique document: its player starting frees the shared caches while the first document's player is still in its tab
        const ContentEntry *e2 = rowOf(browser, ContentType::Tech, "betamon-pack", "betamon-pack:tidal-arrow");
        if (e2 == nullptr) return fail(err, "no row for the technique tidal-arrow");
        gTech2 = recordEditorId(e2->source, e2->type, e2->key);
        rowRun(browser, rowTargetOf(*e2), RowVerb::Open);
        act(8);
        gTechStep = 5;
        return true;
    }
    case 5:
        if (!documentsIsOpen(gTech2) || documentsOpenIn(Workspace::Battle).size() != 2) return fail(err, "a second technique did not open as its own document");
        techDocShowSection(gTech2, 2);
        act(10);
        gTechStep = 6;
        return true;
    case 6:
        if (!techDocPlayerActive(gTech2)) return fail(err, "the second technique's Player section did not play");
        if (!techDocCasterLive(gTech) || !techDocCasterLive(gTech2)) return fail(err, "starting the second technique's player freed the first document's caster");
        documentFocus(gTech); // back to the first document: its player draws with what is left of the caches
        act(12);
        gTechStep = 7;
        return true;
    case 7:
        if (!techDocPlayerActive(gTech) || !techDocCasterLive(gTech)) return fail(err, "the first technique's player lost its caster after the second one played");
        documentsRequestClose(gTech2); // closing a document stops its player and drops the caches
        act(8);
        gTechStep = 8;
        return true;
    case 8:
        if (documentsIsOpen(gTech2)) return fail(err, "the second technique did not close");
        if (!techDocCasterLive(gTech)) return fail(err, "closing the second technique freed the first one's caster");
        std::printf("studio: workspaces: two technique documents play, one closes, the other still plays with its caster\n");
        act(10);
        gTechStep = 9;
        return true;
    case 9:
        if (!techDocPlayerActive(gTech)) return fail(err, "the first technique's player stopped after the second closed");
        techDocShowSection(gTech, 0);
        act(6);
        gTechStep = 10;
        return true;
    case 10:
        if (techDocPlayerActive(gTech)) return fail(err, "the player runs while its section is not shown");
        gTechStep = 0;
        next();
        return true;
    }
    return true;
}

bool documentsStep(StageBrowser &browser, std::string &err, bool &done) {
    const ContentEntry *item = rowOf(browser, ContentType::Item, "betamon-pack", "betamon-pack:betamon-ddna");
    const ContentEntry *table = rowOf(browser, ContentType::Table, "betamon-pack", "field_encounters");
    const ContentEntry *tech = rowOf(browser, ContentType::Tech, "betamon-pack", "betamon-pack:spark-bubble");
    if (item == nullptr || table == nullptr || tech == nullptr) return fail(err, "the documents proof needs the betamon-pack item, table and technique");
    std::string why;
    switch (gDoc) {
    case 0: // an item and a table, with the Inspector closed: they do not depend on it
        gItem = recordEditorId(item->source, item->type, item->key);
        gTable = tableEditorId(table->source, table->key);
        gTech = recordEditorId(tech->source, tech->type, tech->key);
        for (const std::string &id : documentsOpen()) documentsRequestClose(id);
        act(6);
        gDoc = 1;
        return true;
    case 1:
        if (!documentsOpen().empty()) return fail(err, "documents are still open after closing them all");
        rowRun(browser, rowTargetOf(*item), RowVerb::Open);
        rowRun(browser, rowTargetOf(*table), RowVerb::Open);
        tableEditorRequest(table->source, table->key, "1"); // a row picked in the open table: it is the Inspector's selection
        act(8);
        gDoc = 20;
        return true;
    case 20: // the selection brought the Inspector forward: now it is closed, and the documents must go on
        panelOpen(PANEL_INSPECTOR) = false;
        act(6);
        gDoc = 2;
        return true;
    case 2: {
        if (currentWorkspace() != Workspace::Data) return fail(err, "an item and a table did not open in Data");
        if (!documentsIsOpen(gItem) || !documentsIsOpen(gTable) || !tabInCentre(gItem) || !tabInCentre(gTable)) return fail(err, "the item and the table are not both tabs in the middle of Data");
        if (documentsOpenIn(Workspace::Data).size() != 2) return fail(err, "Data should have exactly two documents open");
        if (shown(kInspectorWindow)) return fail(err, "the Inspector is drawn although it was closed");
        if (anyPopup()) return fail(err, "an editor opened a pop-up");
        if (documentsFrontIn(Workspace::Data) != gTable) return fail(err, "the last document opened (the table) is not the front tab");
        if (contentActionsRecentCount(Workspace::Data) < 2) return fail(err, "the Start tab does not list the documents opened in Data");
        if (!inspectorHasSelection()) return fail(err, "the table's picked row is not the Inspector's selection");
        std::printf("studio: workspaces: an item and a table are two tabs in the middle of Data, with the Inspector closed and no pop-up\n");
        rowRun(browser, rowTargetOf(*item), RowVerb::Open); // reopening what is open
        act(6);
        gDoc = 3;
        return true;
    }
    case 3:
        if (documentsOpenIn(Workspace::Data).size() != 2) return fail(err, "opening the item again made a second tab");
        if (documentsFrontIn(Workspace::Data) != gItem) return fail(err, "opening the item again did not bring its tab forward");
        std::printf("studio: workspaces: opening an open item again brings its tab forward (still two tabs)\n");
        rowRun(browser, rowTargetOf(*tech), RowVerb::Open); // a second record beside the first one
        act(6);
        gDoc = 4;
        return true;
    case 4:
        if (documentsOpenIn(Workspace::Data).size() != 2 || documentsOpenIn(Workspace::Battle).size() != (gTechStep >= 5 && gTechStep <= 7 ? 2u : 1u) || !documentsIsOpen(gTech) || !tabInCentre(gTech)) return fail(err, "a technique did not open as its own tab in the middle of Battle");
        if (gTechStep == 0) std::printf("studio: workspaces: two records and a table are Data's tabs; the technique is a tab of Battle\n");
        return techDocStep(browser, err, [&]() { gDoc = 41; });
    case 41: // back to Data: the item is edited with the technique open in the other workspace
        setWorkspace(Workspace::Data);
        act(8);
        gDoc = 42;
        return true;
    case 42:
        if (!recordEditorTestEdit(gItem) || !recordEditorTestEdit(gTech)) return fail(err, "could not edit the item and the technique");
        documentFocus(gItem);
        act(6);
        gDoc = 5;
        return true;
    case 5:
        if (!documentsIsDirty(gItem) || !documentsIsDirty(gTech) || documentsIsDirty(gTable)) return fail(err, "the dirty flag is not per document");
        if (documentsFocusedId() != gItem) return fail(err, "the focused document is " + documentsFocusedId() + ", not the item that was brought forward");
        if (!documentsSaveFocused(why)) return fail(err, "Ctrl+S on the focused item failed: " + why);
        act(4);
        gDoc = 6;
        return true;
    case 6:
        if (documentsIsDirty(gItem)) return fail(err, "Ctrl+S did not save the focused item");
        if (!documentsIsDirty(gTech)) return fail(err, "Ctrl+S saved a document that was not focused");
        std::printf("studio: workspaces: Ctrl+S saves the focused document only (the item is saved, the technique is still unsaved)\n");
        documentsRequestClose(gTech); // the tab's close button on a document with unsaved changes
        act(4);
        gDoc = 7;
        return true;
    case 7:
        if (documentsQuestion() != gTech || !documentsIsOpen(gTech) || !anyPopup()) return fail(err, "closing a document with unsaved changes did not ask");
        documentsAnswer(DocumentAnswer::Cancel);
        act(4);
        gDoc = 8;
        return true;
    case 8:
        if (!documentsQuestion().empty() || !documentsIsOpen(gTech) || !documentsIsDirty(gTech)) return fail(err, "Cancel did not keep the document open with its changes");
        documentsAskQuit(); // quitting with a document that has unsaved changes
        act(4);
        gDoc = 9;
        return true;
    case 9:
        if (!documentsQuitAsked() || !anyPopup()) return fail(err, "quitting with unsaved documents did not ask");
        documentsAnswerQuit(DocumentAnswer::Cancel);
        act(4);
        gDoc = 10;
        return true;
    case 10:
        if (documentsQuitAsked() || documentsTakeQuitGo()) return fail(err, "Cancel on the quit question did not keep the Studio open");
        std::printf("studio: workspaces: closing and quitting with unsaved changes ask, and Cancel keeps everything\n");
        documentsRequestClose(gTech);
        act(4);
        gDoc = 11;
        return true;
    case 11:
        if (!documentsAnswer(DocumentAnswer::Discard)) return fail(err, "Discard did not answer the question");
        act(4);
        gDoc = 12;
        return true;
    case 12:
        if (documentsIsOpen(gTech) || documentsOpenIn(Workspace::Data).size() != 2) return fail(err, "Discard did not close the document");
        std::printf("studio: workspaces: Discard closes the document\n");
        for (const std::string &id : documentsOpen()) documentsRequestClose(id);
        act(4);
        gDoc = 13;
        return true;
    case 13:
        if (!documentsOpen().empty()) return fail(err, "documents are still open after closing them all");
        gPhase = 400;
        return true;
    }
    return true;
}

// W38e: the browser's one tree. The game's own content is the Original filter of the same tree (no "Original game" second tree), the models are sections of their Digimon (no "3D models" node),
// the DNA pairs are in the partner's document (no "DNA: a + b" rows) and the teams are their own node.
int gTree = 0;
bool hasNode(const StageBrowser &b, const std::string &source, const std::string &name) {
    return std::find(b.drawnNodes.begin(), b.drawnNodes.end(), source + "|" + name) != b.drawnNodes.end();
}
bool anyNodeNamed(const StageBrowser &b, const std::string &name) {
    for (const std::string &n : b.drawnNodes)
        if (n.size() > name.size() && n.compare(n.size() - name.size() - 1, std::string::npos, "|" + name) == 0) return true;
    return false;
}

bool treeStep(StageBrowser &browser, std::string &err, bool &done) {
    switch (gTree) {
    case 0:
        browser.recordNodes = true;
        browser.search[0] = '\0';
        browser.filter = ContentFilter::All;
        partnerEditorRequest("betamon-pack", "betamon-pack:betamon", false);
        act(10);
        gTree = 10;
        return true;
    case 10: {
        const std::vector<std::string> tabs = partnerEditorTabs();
        if (std::find(tabs.begin(), tabs.end(), "Pair / DNA") == tabs.end()) return fail(err, "the partner document has no \"Pair / DNA\" tab");
        std::printf("studio: workspaces: the partner document has its DNA tab (%zu tabs)\n", tabs.size());
        inspectorClearSelection();
        if (!partnerEditorSelectLink(0, browser)) return fail(err, "the partner has no evolution link to pick");
        act(8);
        gTree = 11;
        return true;
    }
    case 11:
        if (!inspectorHasSelection()) return fail(err, "the picked evolution link is not the Inspector's selection");
        std::printf("studio: workspaces: a picked evolution link of the partner is the Inspector's selection (its editor is drawn there)\n");
        documentsRequestClose(partnerEditorId("betamon-pack", "betamon-pack:betamon", false));
        setWorkspace(Workspace::Data);
        act(6);
        gTree = 1;
        return true;
    case 1: {
        if (anyNodeNamed(browser, "Models")) return fail(err, "the tree still has a \"Models\" node");
        if (anyNodeNamed(browser, "Original game")) return fail(err, "the tree still has an \"Original game\" node");
        if (!hasNode(browser, "betamon-pack", "Partners") || !hasNode(browser, "betamon-pack", "Teams")) return fail(err, "a mod with a partner and a team does not have a Partners node and a Teams node");
        if (!hasNode(browser, "", "Digimon") || !hasNode(browser, "", "Items")) return fail(err, "the Everything filter does not show the game's own kinds in the same tree");
        for (const ContentEntry &e : browser.content.entries) {
            if (e.type == ContentType::Partner && e.title.rfind("DNA:", 0) == 0) return fail(err, "a \"DNA: a + b\" row is still listed under Partners");
            if (e.type == ContentType::Partner && contentIsTeam(e) && e.file.find("teams.json") == std::string::npos) return fail(err, "a team entry without its file");
        }
        std::printf("studio: workspaces: one tree: no \"3D models\" node, no \"Original game\" node, no DNA rows, the team in its own node, the game's kinds in the same tree\n");
        browser.filter = ContentFilter::Original;
        act(6);
        gTree = 2;
        return true;
    }
    case 2:
        if (hasNode(browser, "betamon-pack", "Partners") || hasNode(browser, "betamon-pack", "Stages")) return fail(err, "the Original filter still shows a mod's own nodes");
        if (!hasNode(browser, "", "Digimon") || !hasNode(browser, "", "Techniques") || !hasNode(browser, "", "Items")) return fail(err, "the Original filter does not show the originals in place");
        std::printf("studio: workspaces: the Original filter shows the game's own kinds in place and no mod's\n");
        browser.filter = ContentFilter::Own;
        act(6);
        gTree = 3;
        return true;
    case 3:
        if (hasNode(browser, "", "Digimon") || hasNode(browser, "", "Items")) return fail(err, "the Own filter shows the game's own content");
        if (!hasNode(browser, "betamon-pack", "Partners")) return fail(err, "the Own filter hides a mod's own content");
        std::printf("studio: workspaces: the Own filter shows only the mods' content\n");
        browser.filter = ContentFilter::All;
        browser.recordNodes = false;
        gPhase = 500;
        return true;
    }
    return true;
}


// W38e leftovers: one tab per picture, text file, sound and movie; the technique document's one Save covers its script; the Inspector holds a technique slot, a form and a
// step or frame of a sprite.
int gPart1 = 0;
std::vector<std::string> gMediaIds, gArtIds;

bool part1Step(StageBrowser &browser, std::string &err, bool &done) {
    const std::string mod = "betamon-pack";
    switch (gPart1) {
    case 0: {
        gArtIds = {artEditorSpriteId(mod, "river-digimon"), artEditorSpriteId("training-field", "sign")};
        artEditorShowAnim(mod, ArtTab::Sprite, "river-digimon");
        artEditorShowAnim("training-field", ArtTab::Sprite, "sign");
        artEditorShowImport(mod, ArtKind::Portrait, "", "betamon");
        artEditorShowImport(mod, ArtKind::Icon, "", "betamon");
        mediaEditorShowText(mod, 0, gameTextBase(0), -1);
        mediaEditorShowText(mod, 0, gameTextBase(1), -1);
        gMediaIds = {mediaEditorTextId(mod, gameTextBase(0)), mediaEditorTextId(mod, gameTextBase(1))};
        const std::vector<std::string> banks = soundBanks();
        if (banks.empty()) return fail(err, "no sound bank: the proof needs the exported data");
        const std::vector<SoundItem> sounds = soundItems(banks[0]);
        if (sounds.size() < 2) return fail(err, "the first sound bank has fewer than two sounds");
        mediaEditorShowAudio(mod, banks[0], sounds[0].file);
        mediaEditorShowAudio(mod, banks[0], sounds[1].file);
        gMediaIds.push_back(mediaEditorSoundId(mod, banks[0], sounds[0].file));
        gMediaIds.push_back(mediaEditorSoundId(mod, banks[0], sounds[1].file));
        const std::vector<MovieItem> movies = movieItems();
        if (movies.size() < 2) return fail(err, "fewer than two movies");
        mediaEditorShowMovies(mod, movies[0].name);
        mediaEditorShowMovies(mod, movies[1].name);
        gMediaIds.push_back(mediaEditorMovieId(mod, movies[0].name));
        gMediaIds.push_back(mediaEditorMovieId(mod, movies[1].name));
        setWorkspace(Workspace::Media);
        act(10);
        gPart1 = 1;
        return true;
    }
    case 1: {
        const size_t pictures = documentsOpenIn(Workspace::Media).size();
        for (const std::string &id : gArtIds)
            if (!documentsIsOpen(id)) return fail(err, "the sprite " + id + " is not a tab of its own");
        for (const std::string &id : gMediaIds)
            if (!documentsIsOpen(id)) return fail(err, "the item " + id + " is not a tab of its own");
        if (artEditorOpenIds().size() != 4) return fail(err, "two sprites and two pictures are not four art documents (" + std::to_string(artEditorOpenIds().size()) + ")");
        if (mediaEditorOpenIds().size() != 6) return fail(err, "two texts, two sounds and two movies are not six media documents (" + std::to_string(mediaEditorOpenIds().size()) + ")");
        std::printf("studio: workspaces: two sprites, two pictures, two texts, two sounds and two movies are ten tabs of their own (%zu in Media)\n", pictures);
        // opening what is open brings its tab forward and makes no second one
        artEditorShowAnim(mod, ArtTab::Sprite, "river-digimon");
        mediaEditorShowAudio(mod, soundBanks()[0], soundItems(soundBanks()[0])[0].file);
        act(8);
        gPart1 = 2;
        return true;
    }
    case 2: {
        if (artEditorOpenIds().size() != 4 || mediaEditorOpenIds().size() != 6) return fail(err, "reopening an item made a second tab");
        const std::string front = documentsFrontIn(Workspace::Media);
        if (front != gMediaIds[2]) return fail(err, "reopening the first sound did not bring its tab forward (front: " + front + ")");
        std::printf("studio: workspaces: reopening a sprite or a sound brings its tab forward and makes no second one\n");
        // a picker (\"+ New text\") is a document of its own that hands over to the file's tab
        mediaEditorRequest(mod, MediaTab::Texts);
        setWorkspace(Workspace::Data);
        act(8);
        gPart1 = 3;
        return true;
    }
    case 3:
        if (!documentsIsOpen("text:" + mod + ":")) return fail(err, "\"New text\" did not open the picker");
        for (const std::string &id : mediaEditorOpenIds()) documentsRequestClose(id);
        for (const std::string &id : artEditorOpenIds()) documentsRequestClose(id);
        act(6);
        gPart1 = 4;
        return true;
    case 4: {
        if (!mediaEditorOpenIds().empty() || !artEditorOpenIds().empty()) return fail(err, "closing every media and art tab left some open");
        // the technique document: Script edit -> dirty -> one Save
        recordEditorOpenTech("betamon-pack:spark-bubble");
        gTech = recordEditorId("betamon-pack", ContentType::Tech, "betamon-pack:spark-bubble");
        techDocShowSection(gTech, 1);
        act(10);
        gPart1 = 5;
        return true;
    }
    case 5: {
        const int casters = techDocCasterCount(gTech);
        if (casters < 1) return fail(err, "the technique document has no caster");
        techDocPickCaster(gTech, 0); // (a mod's Digimon is the caster the proof needs: Betamon lists the technique, and the listed ones come first)
        act(6);
        gPart1 = 6;
        return true;
    }
    case 6:
        if (!scriptEditorIsOpen() && !techDocCopyScript(gTech, browser)) return fail(err, "the Script section has no script to copy and edit (the caster is an original, or the copy failed)");
        act(10);
        gPart1 = 7;
        return true;
    case 7: {
        if (!scriptEditorIsOpen()) return fail(err, "Copy and edit did not open the script editor in the Script section");
        if (documentsIsDirty(gTech)) return fail(err, "the technique document is dirty before any edit");
        if (!scriptEditorTestEdit()) return fail(err, "no script to edit");
        act(4);
        gPart1 = 8;
        return true;
    }
    case 8: {
        if (!documentsIsDirty(gTech)) return fail(err, "a script edit does not make the technique document dirty (the \"*\" is the document's, not the script's)");
        std::printf("studio: workspaces: a script edit makes the technique document dirty\n");
        documentFocus(gTech);
        act(30);
        gPart1 = 9;
        return true;
    }
    case 9: {
        std::string why;
        if (!documentsSaveFocused(why)) return fail(err, "the one Save of the technique document did not save the script: " + why + " (focused: " + documentsFocusedId() + ")");
        if (scriptEditorDirty()) return fail(err, "after Save the script still has unsaved edits");
        act(4);
        gPart1 = 10;
        return true;
    }
    case 10:
        if (documentsIsDirty(gTech)) return fail(err, "after Save the technique document is still dirty");
        std::printf("studio: workspaces: one Save writes the technique document, the script included; it is clean after\n");
        scriptEditorTestEdit();
        act(4);
        gPart1 = 101;
        return true;
    case 101:
        documentsRequestClose(gTech);
        act(4);
        gPart1 = 11;
        return true;
    case 11:
        if (documentsQuestion() != gTech) return fail(err, "closing a technique document with an unsaved script edit did not ask (question: " + documentsQuestion() + ")");
        std::printf("studio: workspaces: closing the technique with an unsaved script edit asks Save/Discard/Cancel\n");
        {
            std::string why;
            if (!documentsAnswer(DocumentAnswer::Discard)) return fail(err, "Discard did not close the technique");
        }
        act(6);
        gPart1 = 12;
        return true;
    case 12: {
        if (documentsIsOpen(gTech)) return fail(err, "Discard left the technique open");
        // a technique slot of a Digimon is the Inspector's selection
        inspectorClearSelection();
        recordEditorRequest("betamon-pack", ContentType::Digimon, "betamon-pack:betamon");
        act(10);
        recordEditorSelectSlot(0);
        act(6);
        gPart1 = 13;
        return true;
    }
    case 13: {
        std::string slot, title;
        if (!recordEditorSlotSelected(slot, title)) return fail(err, "a picked technique slot is not the Inspector's selection");
        std::printf("studio: workspaces: a technique slot is the Inspector's selection (%s: %s)\n", slot.c_str(), title.c_str());
        inspectorClearSelection();
        partnerEditorRequest("betamon-pack", "betamon-pack:betamon", false);
        partnerEditorShowTab(4);
        act(10);
        partnerEditorSelectForm(0);
        act(6);
        gPart1 = 14;
        return true;
    }
    case 14: {
        std::string form;
        if (!partnerEditorFormSelected(form)) return fail(err, "a picked partner form is not the Inspector's selection");
        std::printf("studio: workspaces: a partner's form is the Inspector's selection (%s)\n", form.c_str());
        inspectorClearSelection();
        artEditorShowAnim(mod, ArtTab::Sprite, "river-digimon");
        setWorkspace(Workspace::Media);
        act(8);
        gPart1 = 15;
        return true;
    }
    case 15: {
        const std::string id = artEditorSpriteId(mod, "river-digimon");
        if (!artEditorSelectFrame(id, 0)) return fail(err, "the sprite has no frame to pick");
        act(4);
        if (!inspectorHasSelection()) return fail(err, "a picked sprite frame is not the Inspector's selection");
        inspectorClearSelection();
        if (!artEditorSelectStep(id, 0)) return fail(err, "the sprite's animation has no step to pick");
        act(4);
        if (!inspectorHasSelection()) return fail(err, "a picked animation step is not the Inspector's selection");
        std::printf("studio: workspaces: a sprite frame and an animation step are the Inspector's selection\n");
        documentsRequestClose(id);
        act(6);
        done = true;
        return true;
    }
    }
    return true;
}

} // namespace

// The Start tab and a document are never both drawn in one frame (a document that opens used to share a frame with it and flash the tab).
bool startNeverWithDocument(std::string &err) {
    ImGuiWindow *start = ImGui::FindWindowByName("###workspacestart");
    if (start == nullptr || !start->Active) return true;
    if (documentsListedIn(currentWorkspace())) return fail(err, "the Start tab was drawn in a frame where a document of the workspace is open");
    if (currentWorkspace() == Workspace::Battle && (panelOpen(PANEL_MODEL3D) || panelOpen(PANEL_EFFECTS) || panelOpen(PANEL_DNA))) return fail(err, "the Start tab was drawn in a frame where Battle has a 3D document open");
    return true;
}

bool workspacesTestStep(StageBrowser &browser, std::string &err, bool &done) {
    gFrames++;
    if (!startNeverWithDocument(err)) return false;
    static int stuck = 0; // frames in a row that were not ready (the waits of the steps are not stuck: they are counted down by ready())
    if (!ready()) return ++stuck < 600 + gWait || fail(err, "the workspaces never settled (phase " + std::to_string(gPhase) + ")");
    stuck = 0;
    switch (gPhase) {
    case 0: // the ini of an earlier run may hold any workspace and layout: start from Field's preset
        if (currentWorkspace() != Workspace::Field) {
            setWorkspace(Workspace::Field);
            act();
            return true;
        }
        workspaceForgetSaved(); // (after leaving the workspace of the ini: leaving writes its panels)
        workspaceRequestBuild();
        act();
        gPhase = 100;
        return true;
    case 100: { // Field: its panels are there, the Inspector on the right
        for (Panel p : kField)
            if (!shown(name(p))) return fail(err, std::string("Field does not show ") + name(p));
        if (leftShare(kInspectorWindow) < 0.5f) return fail(err, "Field's Inspector is not in the right dock");
        if (shown(kStoryWindow) || shown(kMechanicsWindow) || shown(kModelWindow) || shown(panelTitle(PANEL_EFFECTS)) || shown(panelTitle(PANEL_DNA))) return fail(err, "Field shows a panel it opens only on request");
        std::printf("studio: workspaces: Field shows %s; the Inspector is at %.0f%% of the width\n", "Mods, Map, Scene, Inspector, Problems, Flags, Assets", leftShare(kInspectorWindow) * 100);
        // a change of the user's: the Inspector moves to the Mods dock (the left)
        ImGuiWindow *mods = win(kTreeWindow);
        if (mods == nullptr || mods->DockId == 0) return fail(err, "the Mods panel has no dock");
        ImGui::DockBuilderDockWindow(winId(kInspectorWindow), mods->DockId);
        act();
        gPhase = 1;
        return true;
    }
    case 1:
        gInspectorLeft = leftShare(kInspectorWindow);
        if (gInspectorLeft > 0.3f) return fail(err, "the Inspector did not move to the left dock in Field");
        setWorkspace(Workspace::Battle);
        act();
        gPhase = 2;
        return true;
    case 2: { // Battle: its own panels only, its own layout
        if (currentWorkspace() != Workspace::Battle) return fail(err, "setWorkspace(Battle) did not switch");
        for (Panel p : kFieldOnly)
            if (shown(name(p)) || workspaceHasPanel(Workspace::Battle, p) || panelOpen(p)) return fail(err, std::string("Battle still has the field panel ") + name(p));
        if (shown(kTreeWindow) || workspaceHasPanel(Workspace::Battle, PANEL_MODS)) return fail(err, "Battle has the Mods browser: its own is the Battle browser");
        if (!shown(kBattleBrowserWindow) || leftShare(kBattleBrowserWindow) > 0.05f) return fail(err, "Battle's browser is not in the left dock");
        if (!shown(kInspectorWindow)) return fail(err, "Battle does not show the Inspector");
        if (leftShare(kInspectorWindow) < 0.5f) return fail(err, "Battle's Inspector is not in its own right dock (it kept Field's place: the layouts are not per workspace)");
        if (ImGui::FindWindowByName("###workspacestart") == nullptr || !ImGui::FindWindowByName("###workspacestart")->Active) return fail(err, "Battle has no Start tab while nothing is open");
        std::printf("studio: workspaces: Battle shows the Battle browser (left), its Start tab and the Inspector (%.0f%% of the width), no Map, Scene, Flags, Assets, Problems or Mods\n", leftShare(kInspectorWindow) * 100);
        // the browser closed from its tab and turned on again comes back in its place
        panelOpen(PANEL_BATTLE) = false;
        act();
        gPhase = 3;
        return true;
    }
    case 3: {
        if (shown(kBattleBrowserWindow)) return fail(err, "the Battle browser is still drawn after it was closed");
        panelOpen(PANEL_BATTLE) = true;
        act();
        gPhase = 30;
        return true;
    }
    case 30: {
        if (!shown(kBattleBrowserWindow) || leftShare(kBattleBrowserWindow) > 0.05f) return fail(err, "the Battle browser did not come back to its left dock");
        std::printf("studio: workspaces: the Battle browser closed and turned on again is back in the left dock\n");
        setWorkspace(Workspace::Field);
        act();
        gPhase = 4;
        return true;
    }
    case 4: { // back in Field: its own layout, not the preset
        if (currentWorkspace() != Workspace::Field) return fail(err, "going back to Field did not switch");
        for (Panel p : kField)
            if (!shown(name(p))) return fail(err, std::string("Field lost ") + name(p) + " after a visit to Battle");
        if (leftShare(kInspectorWindow) > 0.3f) return fail(err, "Field's layout was not given back: its Inspector is at " + std::to_string(leftShare(kInspectorWindow)) + " of the width, it was moved to the left");
        std::printf("studio: workspaces: back in Field the Inspector is still where the user put it (%.0f%% of the width, the preset has it at the right)\n", leftShare(kInspectorWindow) * 100);
        const char *ini = ImGui::GetIO().IniFilename;
        if (ini != nullptr) {
            const std::filesystem::path dir = std::filesystem::path(ini).parent_path();
            if (!std::filesystem::exists(dir / "studio-layout-battle.ini")) return fail(err, "the layout of Battle was not written next to studio.ini");
            std::printf("studio: workspaces: %s holds the layout Battle was left with\n", (dir / "studio-layout-battle.ini").string().c_str());
        }
        setWorkspace(Workspace::Battle);
        act();
        gPhase = 5;
        return true;
    }
    case 5: { // Battle again: its own layout with Mods beside the Inspector
        if (!panelOpen(PANEL_BATTLE) || !shown(kBattleBrowserWindow)) return fail(err, "Battle did not keep its browser");
        if (leftShare(kInspectorWindow) < 0.5f) return fail(err, "Battle's own layout was not given back");
        std::printf("studio: workspaces: Battle keeps its own panels and layout\n");
        // opening a 3D model from anywhere is Battle's: go to Field and ask for one
        setWorkspace(Workspace::Field);
        act();
        gPhase = 6;
        return true;
    }
    case 6:
        if (currentWorkspace() != Workspace::Field) return fail(err, "could not go back to Field");
        modelEditorViewOriginal(1); // what the Inspector's "3D model" button does
        act();
        gPhase = 7;
        return true;
    case 7: {
        if (currentWorkspace() != Workspace::Battle) return fail(err, "opening a 3D model did not open Battle");
        if (!panelOpen(PANEL_MODEL3D) || !shown(kModelWindow)) return fail(err, "the 3D model is not shown in Battle");
        const float share = leftShare(kModelWindow), wide = win(kModelWindow)->Size.x / ImGui::GetMainViewport()->Size.x;
        if (share < 0.1f || share > 0.3f || wide < 0.5f) return fail(err, "the 3D model is not the big middle of Battle (left edge at " + std::to_string(share) + ", width " + std::to_string(wide) + ")");
        std::printf("studio: workspaces: opening a 3D model opens Battle (the model is %.0f%% of the width, between the browser and the Inspector)\n", wide * 100);
        setWorkspace(Workspace::Field);
        act();
        gPhase = 8;
        return true;
    }
    case 8:
        if (shown(kModelWindow) || !panelOpen(PANEL_MODEL3D)) return fail(err, "the 3D model must stay open and undrawn while Field shows");
        std::printf("studio: workspaces: the 3D model stays open, undrawn, while Field shows\n");
        setWorkspace(Workspace::Test);
        act();
        gPhase = 9;
        return true;
    case 9: { // Test: the test profile in the middle, Problems under it, nothing else
        if (currentWorkspace() != Workspace::Test) return fail(err, "setWorkspace(Test) did not switch");
        if (!shown(kInspectorWindow) || !shown(kProblemsWindow)) return fail(err, "Test lacks the Inspector (the test profile) or Problems");
        for (Panel p : {PANEL_MAP, PANEL_SCENE, PANEL_FLAGS, PANEL_ASSETS, PANEL_MODS})
            if (shown(name(p))) return fail(err, std::string("Test shows ") + name(p));
        ImGuiWindow *inspector = win(kInspectorWindow);
        if (inspector->Size.x < ImGui::GetMainViewport()->Size.x * 0.6f) return fail(err, "Test's Inspector (the test profile) is not the wide middle");
        std::printf("studio: workspaces: Test shows the test profile (%.0f%% of the width) and Problems\n", inspector->Size.x / ImGui::GetMainViewport()->Size.x * 100);
        setWorkspace(Workspace::Characters);
        act();
        gPhase = 10;
        return true;
    }
    case 10: { // Characters: the browser left, the Inspector right, a Start tab
        if (!shown(kTreeWindow) || !shown(kInspectorWindow) || leftShare(kTreeWindow) > 0.05f || leftShare(kInspectorWindow) < 0.6f) return fail(err, "Characters is not [Mods | Start | Inspector]");
        if (ImGui::FindWindowByName("###workspacestart") == nullptr || !ImGui::FindWindowByName("###workspacestart")->Active) return fail(err, "Characters has no Start tab");
        for (Panel p : kFieldOnly)
            if (shown(name(p))) return fail(err, std::string("Characters shows ") + name(p));
        std::printf("studio: workspaces: Characters is [Mods | Start | Inspector]\n");
        // the workspace and its panels are in studio.ini
        const std::string ini = iniText();
        if (ini.find("Workspace=characters") == std::string::npos || ini.find("Panels.field=") == std::string::npos || ini.find("Panels.battle=") == std::string::npos || uiPrefWorkspace() != static_cast<int>(Workspace::Characters))
            return fail(err, "studio.ini does not keep the workspace and the panels of each workspace:\n" + ini.substr(0, 600));
        std::printf("studio: workspaces: studio.ini keeps Workspace=characters and a Panels line per visited workspace\n");
        // Reset this workspace's layout: the Characters preset again
        setWorkspace(Workspace::Field);
        act();
        gPhase = 11;
        return true;
    }
    case 11:
        // Field again: "Reset this workspace's layout" gives the preset back (the Inspector on the right)
        workspaceRequestBuild();
        act();
        gPhase = 12;
        return true;
    case 12:
        if (leftShare(kInspectorWindow) < 0.5f) return fail(err, "Reset this workspace's layout did not put Field's Inspector back in the right dock");
        for (Panel p : kField)
            if (!shown(name(p))) return fail(err, std::string("Field lost ") + name(p) + " after its layout was reset");
        std::printf("studio: workspaces: Reset this workspace's layout gives Field's preset back (the Inspector at %.0f%%)\n", leftShare(kInspectorWindow) * 100);
        for (Panel p : {PANEL_BATTLE, PANEL_SLOTS, PANEL_TECHS, PANEL_MODELFORM, PANEL_STAGE})
            if (shown(name(p)) || workspaceHasPanel(Workspace::Field, p)) return fail(err, std::string("Field has Battle's dock ") + name(p));
        setWorkspace(Workspace::Battle);
        act();
        gPhase = 13;
        return true;
    case 13: { // Battle: the browser lists every kind, the Inspector never shows the field's stage
        if (browser.content.entries.empty() || battleStageCount() == 0) return fail(err, "the Battle browser proof needs the exported data and the disc");
        const BattleCounts c = battleBrowserCounts(browser);
        if (c.digimon == 0 || c.techniques == 0 || c.spriteEffects == 0 || c.effectModels == 0 || c.dnaAnimations < 15 || c.stages != battleStageCount())
            return fail(err, "the Battle browser misses a kind: digimon " + std::to_string(c.digimon) + ", techniques " + std::to_string(c.techniques) + ", sprite effects " + std::to_string(c.spriteEffects) + ", effect models " + std::to_string(c.effectModels) + ", DNA animations " + std::to_string(c.dnaAnimations) + ", stages " + std::to_string(c.stages));
        std::printf("studio: workspaces: the Battle browser lists %d Digimon, %d techniques, %d sprite effects, %d effect models, %d DNA animations (the game's 11 and the mod's pairs) and %d battle stages\n", c.digimon, c.techniques, c.spriteEffects, c.effectModels, c.dnaAnimations, c.stages);
        if (inspectorShowedField()) return fail(err, "Battle's Inspector shows the field's stage");
        std::string fighter, source, tech;
        for (const ContentEntry &e : browser.content.entries) { // a Digimon of a mod (its techniques and slots have docks), and an original technique
            if (e.type == ContentType::Model && !e.source.empty() && fighter.empty()) {
                fighter = e.key;
                source = e.source;
            }
            if (e.type == ContentType::Tech && e.source.empty() && tech.empty()) tech = e.key;
        }
        if (fighter.empty()) return fail(err, "the proof needs a mod with a Digimon (betamon-pack)");
        gKeys = {fighter, tech};
        for (int id : effectModelIds())
            if (emodFind(id) == nullptr) {
                gGameModel = id;
                break;
            }
        if (!battleBrowserOpen(browser, BattleKind::Digimon, source, fighter)) return fail(err, "the Battle browser has no Digimon " + fighter);
        act();
        gPhase = 14;
        return true;
    }
    case 14: { // a Digimon opened: the model is the big middle and its docks sit beside the Inspector
        if (!modelEditorIsOpen() || !shown(kModelWindow)) return fail(err, "opening a Digimon did not open the 3D model");
        ImGuiWindow *inspector = win(kInspectorWindow);
        for (Panel p : {PANEL_SLOTS, PANEL_TECHS, PANEL_STAGE}) {
            ImGuiWindow *w = win(name(p));
            if (w == nullptr || !w->Active || w->DockId == 0 || w->DockId != inspector->DockId) return fail(err, std::string(name(p)) + " is not a tab beside the Inspector");
            if (!workspaceHasPanel(Workspace::Battle, p) || workspaceHasPanel(Workspace::Field, p)) return fail(err, std::string(name(p)) + " is not Battle's alone");
        }
        if (ImGui::FindWindowByName("###workspacestart") != nullptr && ImGui::FindWindowByName("###workspacestart")->Active && !ImGui::FindWindowByName("###workspacestart")->Hidden) return fail(err, "the Start tab stays while a document is open");
        if (inspectorShowedField()) return fail(err, "the Inspector shows the field's stage with a Digimon open");
        std::printf("studio: workspaces: a Digimon opened from the browser is the big middle; Slots, Techniques and Stage are tabs beside the Inspector, which shows nothing of the field's stage\n");
        if (!battleBrowserOpen(browser, BattleKind::SpriteEffect, "", std::to_string(effectsGameIds()[0]))) return fail(err, "no sprite effect in the browser");
        act();
        gPhase = 15;
        return true;
    }
    case 15:
        if (!panelOpen(PANEL_EFFECTS) || !shown(panelTitle(PANEL_EFFECTS))) return fail(err, "opening a sprite effect did not open the Effects document");
        if (inspectorShowedField()) return fail(err, "the Inspector shows the field's stage with an effect open");
        std::printf("studio: workspaces: a sprite effect opens the Effects document\n");
        if (!battleBrowserOpen(browser, BattleKind::EffectModel, "", std::to_string(gGameModel))) return fail(err, "no effect model in the browser");
        act();
        gPhase = 16;
        return true;
    case 16:
        if (!effectEditorActive()) return fail(err, "opening an effect model did not show it in the Effects document");
        std::printf("studio: workspaces: an effect model opens in the Effects document\n");
        if (!battleBrowserOpen(browser, BattleKind::DnaAnimation, "", "0")) return fail(err, "no DNA animation in the browser");
        act();
        gPhase = 17;
        return true;
    case 17:
        if (!panelOpen(PANEL_DNA) || !shown(panelTitle(PANEL_DNA))) return fail(err, "opening a DNA animation did not open its document");
        std::printf("studio: workspaces: a DNA animation opens its player document\n");
        if (!battleBrowserOpen(browser, BattleKind::Stage, "", "3")) return fail(err, "no battle stage in the browser");
        act(40); // (a document asks for the focus for 30 frames while its dock settles; the technique's form is a pop-up, which a change of focus closes)
        gPhase = 18;
        return true;
    case 18:
        if (!modelEditorIsOpen() || !inspectorHasSelection() || inspectorShowedField()) return fail(err, "a battle stage did not show in the 3D view with its properties in the Inspector");
        std::printf("studio: workspaces: a battle stage shows in the 3D view and its properties in the Inspector\n");
        if (!battleBrowserOpen(browser, BattleKind::Technique, "", gKeys[1])) return fail(err, "no technique in the browser");
        act(12); // the form is drawn inside the Inspector, which the selection brings forward
        gPhase = 19;
        return true;
    case 19:
        if (!recordEditorIsOpen()) return fail(err, std::string("opening a technique did not open its form (Inspector hidden ") + std::to_string(win(kInspectorWindow)->Hidden) + ", tab visible " + std::to_string(win(kInspectorWindow)->DockTabIsVisible) + ")");
        std::printf("studio: workspaces: a technique opens its form\n");
        gPhase = 200;
        return true;
    case 300: return documentsStep(browser, err, done);
    case 400: return treeStep(browser, err, done);
    case 500: return part1Step(browser, err, done);
    case 200: // W38c: every kind of row opens its editor in its workspace, whichever workspace the click came from
        return openKindsStep(browser, err, done);
    default: return true;
    }
}
