// The Inspector panel; see inspector.h.
#include "art_ui.h"
#include "model_ui.h"
#include "media_ui.h"
#include "partner_editor.h"
#include "dna_ui.h"
#include "record_editor.h"
#include "table_editor.h"
#include "inspector.h"
#include "connections.h"

#include "content_browser.h"

#include <array>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <map>
#include <string>
#include <vector>

#include "behaviour_ui.h"
#include "edit_commands.h"
#include "imgui.h"
#include "kick_tree.h"
#include "modes.h"
#include "places.h"
#include "imgui_internal.h" // SetKeyOwner and ActiveId: the canvas owns the arrow keys, a text field its text
#include "panels.h"
#include "pieces.h"
#include "pickers.h"
#include "stage_browser.h" // modStatusWord
#include "test_profile.h"
#include "icons.h"
#include "theme.h"
#include "usage.h"
#include "ui_widgets.h"
#include "workspaces.h"
#include "i18n.h"
#include "previews.h"

extern "C" {
#include "../shim/mods.h"
}

const char *const kInspectorWindow = TR_NOOP("Inspector");

namespace {

char gIdError[128] = "";  // why the last id typed was refused; empty when there is nothing to say
ItemRef gShown;           // the item the Inspector showed last frame

// W37f: the selection of a big view (inspector.h inspectorSetSelection). `sig` is what the rest of the Studio had selected when it was set; another selection ends it.
struct DocSelection {
    std::string title, sig;
    std::function<void()> draw;
    std::function<bool()> valid;
    bool sigTaken = false;
};
DocSelection gDocSel;

std::string selectionSignature(int selectedMod, const StageView *view, const StageBrowser *browser) {
    char b[160];
    std::snprintf(b, sizeof b, "%d|%d|%d|%d|%s", selectedMod, view != nullptr ? static_cast<int>(view->selected.kind) : -1, view != nullptr ? view->selected.index : -1,
                  browser != nullptr && browser->sel.active ? 1 : 0, browser != nullptr && browser->sel.active ? browser->sel.key.c_str() : "");
    return b;
}


// ---- the mod's manifest: name, author and the description that can be edited ----

struct ModNote {
    std::string dir;                // the folder read last
    std::string name, author, text; // from mod.json; text is the description on disk
    bool readable = false;
    std::array<char, 2048> edit{};  // what the description field holds while it is typed in
    std::string message;            // the result of the last save
};
ModNote gModNote;

bool readWholeFile(const std::string &path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::string stringMember(const ExtJson &o, const char *key) {
    const ExtJson *m = extJsonGet(&o, key);
    return m != nullptr && m->t == 1 && m->str != nullptr ? m->str : "";
}

void loadModNote(const std::string &dir) {
    gModNote = ModNote();
    gModNote.dir = dir;
    std::string text;
    ExtJson root = {};
    if (!readWholeFile(dir + "/mod.json", text) || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return;
    if (root.t == 2) {
        gModNote.name = stringMember(root, "name");
        gModNote.author = stringMember(root, "author");
        gModNote.text = stringMember(root, "description");
        gModNote.readable = true;
        std::snprintf(gModNote.edit.data(), gModNote.edit.size(), "%s", gModNote.text.c_str());
    }
    extJsonFree(&root);
}

// Writes mod.json again with "description" set (taken out when empty): every other member keeps its value and its place.
bool saveModDescription(const std::string &dir, const std::string &description, std::string &err) {
    std::string text;
    ExtJson root = {};
    if (!readWholeFile(dir + "/mod.json", text) || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0 || root.t != 2) {
        err = tr("mod.json cannot be read");
        extJsonFree(&root);
        return false;
    }
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    bool first = true, wrote = false;
    for (int i = 0; i < root.n; i++) {
        if (std::strcmp(root.keys[i], "description") == 0) {
            wrote = true;
            if (description.empty()) continue;
            extJsonPutKey(&b, 1, first, "description");
            extJsonPutString(&b, description.c_str());
        } else {
            extJsonPutKey(&b, 1, first, root.keys[i]);
            extJsonPutValue(&b, &root.v[i], 1);
        }
        first = false;
    }
    if (!wrote && !description.empty()) {
        extJsonPutKey(&b, 1, first, "description");
        extJsonPutString(&b, description.c_str());
        first = false;
    }
    extJsonPutClose(&b, 0, !first, '}');
    extJsonBufPut(&b, "\n");
    extJsonFree(&root);
    if (b.failed || b.data == nullptr) {
        extJsonBufFree(&b);
        err = tr("out of memory");
        return false;
    }
    std::ofstream out(dir + "/mod.json", std::ios::binary | std::ios::trunc);
    out << b.data;
    extJsonBufFree(&b);
    if (!out.good()) {
        err = tr("could not write mod.json");
        return false;
    }
    return true;
}

// What the Inspector asked for this frame, for the Studio to do (it may have to ask about unsaved changes first): "Create patch", "Turn the mod on/off" and, in the Test mode, "Test".
InspectorRequest gRequest;

void drawMod(int selectedMod) {
    if (selectedMod < 0 || selectedMod >= modsReportCount()) return;
    const ModsReport *r = modsReportAt(selectedMod);
    uiBadge(tr("Mod"), themeAccent());
    ImGui::SameLine();
    uiTextEllipsis(r->name);
    if (gModNote.dir != r->dir) loadModNote(r->dir);
    if (uiGridBegin("##mod")) {
        if (gModNote.readable && !gModNote.name.empty() && gModNote.name != r->name) {
            uiGridRow(tr("name"));
            uiTextEllipsis(gModNote.name.c_str());
        }
        if (!gModNote.author.empty()) {
            uiGridRow(tr("author"));
            uiTextEllipsis(gModNote.author.c_str());
        }
        uiGridRow(tr("version"));
        uiTextEllipsis(r->version);
        uiGridRow(tr("kind"));
        uiTextEllipsis(r->kind);
        uiGridRow(tr("state"));
        uiTextEllipsis(modStatusWord(r->status));
        uiGridRow(tr("folder"));
        uiTextEllipsis(r->dir);
        uiGridEnd();
    }
    if (r->status != MODS_REP_REJECTED && r->status != MODS_REP_MISSING) { // one click to turn the mod on or off (the game's own Mods settings: setModEnabled)
        const bool on = r->status == MODS_REP_ACTIVE;
        if (ImGui::Button(on ? trId("Turn the mod off") : trId("Turn the mod on"), ImVec2(-FLT_MIN, 0))) {
            inspectorRequestSetEnabled(r->name, !on);
        }
        if (ImGui::IsItemHovered()) uiTooltipText(on ? tr("The game stops loading this mod. Nothing is deleted.") : tr("The game loads this mod again, in the load order."));
    }
    if (!gModNote.readable || !uiSection(trId("Description"), true)) return;
    if (gModNote.text.empty()) ImGui::TextDisabled("%s", tr("No description yet. Say what the mod does so others can tell."));
    else ImGui::TextWrapped("%s", gModNote.text.c_str());
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("Edit the description"));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextMultiline("##moddesc", gModNote.edit.data(), gModNote.edit.size(), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 5.5f), ImGuiInputTextFlags_WordWrap);
    const bool changed = gModNote.text != gModNote.edit.data();
    ImGui::BeginDisabled(!changed);
    if (ImGui::Button(trId("Save description"))) {
        std::string err;
        const std::string typed = gModNote.edit.data();
        if (saveModDescription(r->dir, typed, err)) {
            gModNote.text = typed;
            gModNote.message = tr("Saved to mod.json.");
        } else {
            gModNote.message = err;
        }
    }
    ImGui::EndDisabled();
    if (!gModNote.message.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", gModNote.message.c_str());
    }
}

// The stage open in the Map: name, key and size as rows (plain text on an original), and its "about" note (editable for a mod stage and for a patch).
void drawStage(StageView &v) {
    if (!uiSection(trId("Stage"), true)) return;
    if (uiGridBegin("##stage")) {
        uiGridRow(tr("name"));
        uiTextEllipsis((v.readOnly && !v.originalName.empty() ? v.originalName : v.name).c_str());
        uiGridRow(tr("key"));
        uiTextEllipsis((v.mod + ":" + v.name).c_str());
        uiGridRow(tr("size"));
        uiTextEllipsis(trf("%d x %d px", v.mapW, v.mapH).c_str());
        uiGridEnd();
    }
    if (v.readOnly) return; // an original has no note of its own
    static std::array<char, 1024> buf{};
    static const StageView *shownFor = nullptr;
    const ImGuiID id = ImGui::GetID("##stageabout");
    const std::string now = stageAbout(v);
    if (ImGui::GetCurrentContext()->ActiveId != id || shownFor != &v) std::snprintf(buf.data(), buf.size(), "%s", now.c_str());
    shownFor = &v;
    ImGui::TextDisabled("%s", v.patch ? tr("About this patch") : tr("About this stage"));
    ImGui::InputTextMultiline("##stageabout", buf.data(), buf.size(), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4.5f), ImGuiInputTextFlags_WordWrap);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        std::unique_ptr<EditCommand> cmd = makeSetStageAboutCommand(v, buf.data());
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
}


// The strip at the top of the Inspector when the open stage is an original (the badge and the one primary button: Create patch) or a patch (the badge).
void drawStageBanner(StageView &v, bool withTest) {
    const std::string badge = inspectorBadge(v);
    if (!badge.empty()) {
        ImGui::AlignTextToFramePadding();
        uiBadge(badge.c_str(), v.readOnly ? themeInfo() : themeAccent());
    }
    ImGui::PushStyleColor(ImGuiCol_Button, themeAccent());
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeAccent());
    ImGui::PushStyleColor(ImGuiCol_Text, themeBackground());
    if (!inspectorStageActions(v).empty()) { // the one primary action of an original stage
        if (ImGui::Button(trId("Create patch"), ImVec2(-FLT_MIN, 0))) gRequest.createPatch = true;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The game's own stage is never changed. A patch is a small file in one of your mods that adds actors, exits, events, battle zones, kick trees and objects to it; the original stays as it is. Pick the mod in the next step."));
    }
    if (withTest && !v.readOnly) {
        if (ImGui::Button(trId("Test (F5)"), ImVec2(-FLT_MIN, 0))) gRequest.test = true;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Starts the game in this stage with the test profile below."));
    }
    ImGui::PopStyleColor(3);
    if (v.patch && nextBattleAreaOnMap(v)) { // the original's map paints a zone the game's list does not have: the patch can add its fights
        if (ImGui::Button(trId("Add battle zone"), ImVec2(-FLT_MIN, 0))) {
            std::unique_ptr<EditCommand> cmd = makeAddBattleZoneCommand(v);
            if (cmd != nullptr) {
                v.history.run(v, std::move(cmd));
                v.selected = ItemRef{ItemKind::Battle, v.stage.battles.n - 1};
            }
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("This stage's map paints a battle zone the game has no fights for. Adds them (the first fight of the stage, copied): change them in the Inspector."));
    }
    if (!badge.empty() || withTest) ImGui::Spacing();
}

// A member of the item that the model does not type: one row, its value as JSON cut to the room there is (the whole text is the tooltip).
void drawMember(const char *key, const ExtJson &value) {
    ExtJsonBuf buf = {};
    extJsonPutValue(&buf, &value, 0);
    uiGridRow(key);
    uiTextEllipsis(buf.data != nullptr ? buf.data : "");
    extJsonBufFree(&buf);
}

const char *const kDirNames[8] = {TR_NOOP("down"), TR_NOOP("down-left"), TR_NOOP("left"), TR_NOOP("up-left"), TR_NOOP("up"), TR_NOOP("up-right"), TR_NOOP("right"), TR_NOOP("down-right")};

// The text of a field. While it is being typed in, the typed text stays; otherwise it follows the item. Returns true in
// the frame the field is left after a change (Enter, Tab or a click elsewhere); `typed` then holds the new text.
bool textField(const char *label, const std::string &current, std::string &typed) {
    static std::map<ImGuiID, std::array<char, 96>> buffers; // one per field, kept while it is being typed in
    ImGuiID id = ImGui::GetID(label);
    std::array<char, 96> &buf = buffers[id];
    if (ImGui::GetCurrentContext()->ActiveId != id) std::snprintf(buf.data(), buf.size(), "%s", current.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText(label, buf.data(), buf.size());
    if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
    typed = buf.data();
    return true;
}

// One whole-number field as wide as the cell: only leaving it after a change commits.
bool intField(const char *label, int &value) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt((std::string("##") + label).c_str(), &value, 0, 0);
    return ImGui::IsItemDeactivatedAfterEdit();
}

const StageBrowser *gBrowser = nullptr; // the stage browser of the frame being drawn: its place names title the usage lists

// A whole number that names something the game uses (a battle's scene or music): a searchable list of the values the original stages use, with where, and a
// raw number accepted too. True in the frame a value is chosen (`value` then holds it).
bool numberPick(const char *id, const std::vector<RefEntry> &entries, int &value) {
    std::string chosen;
    if (!uiRefPicker(id, entries, std::to_string(value), chosen, nullptr, -FLT_MIN, true)) return false;
    char *end = nullptr;
    const long n = std::strtol(chosen.c_str(), &end, 0);
    if (end == chosen.c_str() || *end != '\0' || n < 0 || n > 0x7FFFFFFFL) return false;
    value = static_cast<int>(n);
    return true;
}

// Two whole-number fields side by side in one cell (x and y, width and height); true when either was left after a change.
bool intPair(const char *label, int &a, int &b) {
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    ImGui::SetNextItemWidth(half);
    ImGui::InputInt((std::string("##") + label + "1").c_str(), &a, 0, 0);
    bool done = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputInt((std::string("##") + label + "2").c_str(), &b, 0, 0);
    return done | ImGui::IsItemDeactivatedAfterEdit();
}

void runEdit(StageView &v, const std::string &label, const std::function<void(CoreItem &)> &change) {
    std::unique_ptr<EditCommand> cmd = makeEditItemCommand(v, v.selected, label, change);
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}

void drawId(StageView &v, const CoreItem &it) {
    std::string typed;
    std::string current = it.id != nullptr ? it.id : "";
    uiGridRow(tr("name"), tr("The name this item has inside the mod; the mod's files and messages refer to it. Only a-z, 0-9, - and _ ."));
    const bool original = itemIsOriginal(v, v.selected); // the id of an original item names its place in the stage's list ("actor-3"): it stays
    ImGui::BeginDisabled(original);
    const bool typedId = textField("##id", current, typed);
    ImGui::EndDisabled();
    if (typedId && !original) {
        if (typed == current) return;
        if (!extValidKey(typed.c_str())) {
            std::snprintf(gIdError, sizeof gIdError, "%s", tr("not valid: 1 to 48 characters of a-z, 0-9, - and _"));
        } else if (itemIdTaken(v, typed.c_str(), v.selected)) {
            std::snprintf(gIdError, sizeof gIdError, tr("\"%s\" is already used by another item"), typed.c_str());
        } else {
            gIdError[0] = '\0';
            runEdit(v, trf("rename %s", itemTitle(v, v.selected).c_str()), [&](CoreItem &c) {
                std::free(c.id);
                c.id = static_cast<char *>(std::malloc(typed.size() + 1));
                if (c.id != nullptr) std::memcpy(c.id, typed.c_str(), typed.size() + 1);
            });
        }
    }
    if (gIdError[0] != '\0') {
        uiGridRow("");
        { const ImVec4 bad = themeError(); uiTextEllipsis(gIdError, &bad); }
    }
}

// The item's note: one field in the General section; empty takes the member out.
void drawAbout(StageView &v, const CoreItem &it) {
    static std::map<ImGuiID, std::array<char, 512>> buffers;
    uiGridRow(tr("about"), tr("A note for people who read the mod: what this is for. The game ignores it."));
    const ImGuiID id = ImGui::GetID("##about");
    std::array<char, 512> &buf = buffers[id];
    const std::string current = itemAbout(it);
    if (ImGui::GetCurrentContext()->ActiveId != id) std::snprintf(buf.data(), buf.size(), "%s", current.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##about", buf.data(), buf.size());
    if (ImGui::IsItemDeactivatedAfterEdit() && current != buf.data()) {
        const std::string typed = buf.data();
        runEdit(v, trf("edit the note of %s", itemTitle(v, v.selected).c_str()), [typed](CoreItem &c) {
            if (typed.empty()) itemRemoveRest(c, "about");
            else itemSetRestString(c, "about", typed.c_str());
        });
    }
}

std::string targetText(const CoreItem &it) { return connectionTargetText(it); }

// The stage an exit leads to: a search over the originals (number and place name) and the enabled mods' stages; a typed number is accepted. The item keeps the JSON the game reads ("stage": 12 or "stage": "<mod>:<name>").
void drawTarget(StageView &v, const CoreItem &it, const StageBrowser *browser) {
    std::string current = targetText(it);
    auto setTarget = [&](const std::string &text) {
        std::unique_ptr<EditCommand> cmd = makeSetTargetCommand(v, v.selected, text);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    };
    uiGridRow(tr("stage"), tr("A stage of a mod or an original one: search by place name or number, or type the number."));
    std::string chosen;
    if (uiRefPicker("##stage", uiStageEntries(browser), current, chosen, nullptr, -FLT_MIN, true) && chosen != current) setTarget(chosen);
}

// x and y: for a slot they are where the exit leads in the target stage, for the rest where the item stands.
// Where the game's own item stood, for an original item of a patch that was moved: the arrow next to x / y puts it back.
bool originalPlace(const StageView &v, ItemRef r, int *x, int *y) {
    if (!v.patch || !itemIsOriginal(v, r)) return false;
    const std::vector<std::string> &base = v.patchBase[static_cast<int>(r.kind)];
    if (r.index < 0 || r.index >= static_cast<int>(base.size())) return false;
    CoreItem orig = {};
    const bool ok = patchItemFromText(base[static_cast<size_t>(r.index)], &orig) && orig.hasX && orig.hasY;
    if (ok) {
        *x = orig.x;
        *y = orig.y;
    }
    coreItemFree(&orig);
    return ok;
}

void drawPlace(StageView &v, const CoreItem &it, bool slot) {
    int x = it.x, y = it.y;
    uiGridRow(slot ? tr("target x / y") : "x / y");
    int ox = 0, oy = 0;
    const bool moved = !slot && originalPlace(v, v.selected, &ox, &oy) && (ox != it.x || oy != it.y);
    const ImVec2 rowMin = ImGui::GetCursorScreenPos();
    bool edited = false;
    if (moved) {
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x * 2) * 0.5f;
        ImGui::SetNextItemWidth(half);
        ImGui::InputInt("##xy1", &x, 0, 0);
        edited = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(half);
        ImGui::InputInt("##xy2", &y, 0, 0);
        edited |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        const bool rowHot = ImGui::IsMouseHoveringRect(rowMin, ImVec2(rowMin.x + ImGui::GetContentRegionAvail().x + ImGui::GetFrameHeight() * 2, rowMin.y + ImGui::GetFrameHeight()));
        ImGui::PushStyleColor(ImGuiCol_Text, rowHot ? themeAccent() : themeTextMuted()); // the arrow shows plainly while the pointer is on the row
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (ImGui::Button(ICON_UNDO_2 "##xyreset", ImVec2(ImGui::GetFrameHeight(), 0))) {
            std::unique_ptr<EditCommand> back = makeMoveItemCommand(v, v.selected, ox, oy);
            if (back != nullptr) v.history.run(v, std::move(back));
            edited = false;
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", trf("Back to the original: %d, %d", ox, oy).c_str());
    } else {
        edited = intPair("xy", x, y);
    }
    if (edited && (x != it.x || y != it.y)) {
        std::unique_ptr<EditCommand> move = makeMoveItemCommand(v, v.selected, x, y);
        if (move != nullptr) v.history.run(v, std::move(move));
    }
}

void drawDir(StageView &v, const CoreItem &it, const char *label) {
    int dir = it.dir;
    char current[24];
    std::snprintf(current, sizeof current, "%s", dir >= 0 && dir < 8 ? tr(kDirNames[dir]) : "?");
    uiGridRow(tr(label));
    if (!ImGui::BeginCombo("##dir", current)) return;
    for (int d = 0; d < 8; d++) {
        if (ImGui::Selectable(tr(kDirNames[d]), d == dir) && d != dir)
            runEdit(v, trf("set dir of %s", itemTitle(v, v.selected).c_str()), [d](CoreItem &c) { c.dir = d; });
    }
    ImGui::EndCombo();
}

void drawArea(StageView &v, const CoreItem &it) {
    CoreArea a = it.area;
    uiGridRow(tr("rectangle x / y"));
    bool edited = intPair("areapos", a.x, a.y);
    uiGridRow(tr("rectangle w / h"));
    edited |= intPair("areasize", a.w, a.h);
    if (edited && (a.x != it.area.x || a.y != it.area.y || a.w != it.area.w || a.h != it.area.h))
        runEdit(v, trf("resize rectangle of %s", itemTitle(v, v.selected).c_str()), [a](CoreItem &c) {
            c.area.x = a.x;
            c.area.y = a.y;
            c.area.w = a.w;
            c.area.h = a.h;
        });
    if (it.area.hasFacing) {
        uiGridRow(tr("rectangle facing"));
        ImGui::Text("%d", it.area.facing);
    }
}

// A battle entry (shim/stage_mods.c parseBattle reads it): the number of its area in areas.png, the rate, and 1 to 8
// battles {"encounter", "stage", "music"}. Each field is its own undoable edit.
const int kMaxAreas = 16;    // SD_AREAS_MAX of shim/stage_data.h
const int kMaxBattles = 8;

int numberMember(const CoreItem &it, const char *key) {
    const ExtJson *j = extJsonGet(&it.rest, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : 0;
}

// A focused dialog for the editors that would crowd the Inspector: the Inspector keeps a summary and an "Edit..." button that asks for it.
enum class EditModal { None, Fights, Prizes };
EditModal gModalWant = EditModal::None; // set by a button of the Inspector; drawEditModals opens it

// The fights of a battle zone, one block each, inside the "Fights" dialog: encounter (a searchable select), scene and music.
void drawBattleSlots(StageView &v, const CoreItem &it) {
    std::vector<BattleSlot> slots = battleSlots(it);
    const ExtJson *raw = extJsonGet(&it.rest, "slots");
    if (raw == nullptr || raw->t != 4) {
        uiGridRow(tr("fights"));
        uiTextEllipsis(tr("\"slots\" is missing or is not a list."), nullptr);
        uiGridRow("");
        if (ImGui::SmallButton(trId("Make one fight")))
            runEdit(v, trf("reset battles of %s", itemTitle(v, v.selected).c_str()), [](CoreItem &c) { battleSetSlots(c, {BattleSlot{"1", 1}}); });
        return;
    }
    for (size_t i = 0; i < slots.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::Text(tr("fight %d"), static_cast<int>(i) + 1);
        ImGui::TableSetColumnIndex(1);
        bool remove = slots.size() > 1 && !battleZoneFixed(v, v.selected) && ImGui::SmallButton(trId("Remove")); // an original zone keeps its fights: a patch changes them by place
        std::vector<BattleSlot> next = slots;
        std::string typed;
        bool changed = false;
        uiGridRow(tr("encounter"));
        if (drawEncounterField(slots[i].encounter, v.mod, typed, -FLT_MIN) && !typed.empty() && typed != slots[i].encounter) {
            next[i].encounter = typed;
            changed = true;
        }
        int stage = slots[i].stage, music = slots[i].music;
        uiGridRow(tr("battle scene"), tr("The scene the fight is drawn on: pick one an original fight uses (they are listed with where). Keep the one of an existing fight unless you know another."));
        if (numberPick("##fightstage", usageCatalogue(gBrowser).arenas, stage) && stage >= 0 && stage != slots[i].stage) { next[i].stage = stage; changed = true; }
        uiGridRow(tr("battle music"), tr("The music the fight plays: pick one an original fight uses (they are listed with where). Keep the one of an existing fight unless you know another."));
        if (numberPick("##music", usageCatalogue(gBrowser).music, music) && music >= 0 && music != slots[i].music) { next[i].music = music; changed = true; }
        if (remove) next.erase(next.begin() + static_cast<long>(i));
        ImGui::PopID();
        if (changed || remove) {
            runEdit(v, remove ? trf("remove a battle of %s", itemTitle(v, v.selected).c_str()) : trf("edit a battle of %s", itemTitle(v, v.selected).c_str()), [&next](CoreItem &c) { battleSetSlots(c, next); });
            return; // the item changed under the loop
        }
    }
    if (static_cast<int>(slots.size()) < kMaxBattles && !battleZoneFixed(v, v.selected)) {
        uiGridRow("");
        if (ImGui::SmallButton(trId("+ fight"))) {
            std::vector<BattleSlot> next = slots;
            next.push_back(slots.empty() ? BattleSlot{"1", 1} : slots.back());
            runEdit(v, trf("add a battle to %s", itemTitle(v, v.selected).c_str()), [&next](CoreItem &c) { battleSetSlots(c, next); });
        }
    }
}


void drawBattle(StageView &v, const CoreItem &it) {
    int area = numberMember(it, "area"), rate = numberMember(it, "rate");
    uiGridRow(tr("zone number"), extJsonGet(&it.rest, "area") == nullptr ? tr("The number painted in areas.png (1 to 16): the zone's number.") : tr("The number of this zone in areas.png (1 to 16). Fights happen only on the cells painted with it, lit on the map while it is selected; the dashed box around them is only a handle to pick it.")); 
    if (battleZoneFixed(v, v.selected)) {
        ImGui::BeginDisabled(); // the original's zone is named by its number: the patch edits the rate and the fights, not which cells they belong to
        intField("area number", area);
        ImGui::EndDisabled();
    } else if (intField("area number", area) && area >= 1 && area <= kMaxAreas && area != numberMember(it, "area"))
        runEdit(v, trf("set zone of %s", itemTitle(v, v.selected).c_str()), [area](CoreItem &c) { itemSetRestNumber(c, "area", area); });
    uiGridRow(tr("fight frequency"), tr("How often a fight starts while walking in this zone (0 to 65535: higher is more often)."));
    if (intField("rate", rate) && rate >= 0 && rate <= 65535 && rate != numberMember(it, "rate"))
        runEdit(v, trf("set rate of %s", itemTitle(v, v.selected).c_str()), [rate](CoreItem &c) { itemSetRestNumber(c, "rate", rate); });

    const std::vector<BattleSlot> slots = battleSlots(it);
    uiGridRow(tr("fights"), tr("What can attack the player in this zone; one of them is picked at each fight."));
    if (slots.empty()) ImGui::TextDisabled("%s", tr("(none)"));
    const Catalogue &cat = catalogue();
    for (size_t i = 0; i < slots.size(); i++) {
        const EncounterEntry *e = findEncounter(cat, slots[i].encounter);
        const std::string label = e != nullptr ? e->title : slots[i].encounter.empty() ? std::string(tr("(none)")) : slots[i].encounter;
        uiTextEllipsis((std::to_string(i + 1) + "  " + label).c_str());
        if (e != nullptr && !e->enemyRefs.empty()) previewEnemyStrip(e->enemyRefs, e->members, e->mod, ImGui::GetFontSize() * 2.5f); // W28: who is in it
    }
    uiGridRow("");
    if (ImGui::Button(trId("Edit fights..."), ImVec2(-FLT_MIN, 0))) gModalWant = EditModal::Fights;
}

// The prize table of the stage's hidden spots (one table for all of them; "common" and "rare"): one row a result, each edit an undoable command on the stage.
void drawPrizeTable(StageView &v, int table, const char *title, const char *help) {
    std::vector<PrizeRow> rows;
    uiGridRow(title, help);
    if (!spotPrizes(v, table, rows)) {
        uiTextEllipsis(tr("The table holds something the Studio cannot edit as rows."), nullptr, tr("Edit the \"prize\" of \"hiddenSpots\" in stage.json."));
        return;
    }
    ImGui::TextDisabled("%s", rows.empty() ? tr("(empty)") : trf("%d results", static_cast<int>(rows.size())).c_str());
    auto commit = [&](const std::vector<PrizeRow> &next) {
        std::unique_ptr<EditCommand> cmd = makeSetSpotPrizesCommand(v, table, next);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    };
    for (size_t i = 0; i < rows.size(); i++) {
        ImGui::PushID(table * 1000 + static_cast<int>(i));
        const PrizeRow &r = rows[i];
        std::vector<PrizeRow> next = rows;
        bool changed = false;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::Text(tr("result %d"), static_cast<int>(i) + 1);
        ImGui::TableSetColumnIndex(1);
        const bool remove = ImGui::SmallButton(trId("Remove"));
        if (r.kind == PrizeRow::Encounter) {
            std::string typed;
            uiGridRow(tr("encounter"));
            if (drawEncounterField(r.encounter, v.mod, typed, -FLT_MIN) && !typed.empty() && typed != r.encounter) {
                next[i].encounter = typed;
                changed = true;
            }
            int stage = r.stage, music = r.music;
            uiGridRow(tr("battle scene"), tr("The scene the fight is drawn on: pick one an original fight uses (they are listed with where). Keep the one of an existing fight unless you know another."));
            if (numberPick("##fightstage", usageCatalogue(gBrowser).arenas, stage) && stage >= 0 && stage != r.stage) { next[i].stage = stage; changed = true; }
            uiGridRow(tr("battle music"), tr("The music the fight plays: pick one an original fight uses (they are listed with where). Keep the one of an existing fight unless you know another."));
            if (numberPick("##music", usageCatalogue(gBrowser).music, music) && music >= 0 && music != r.music) { next[i].music = music; changed = true; }
        } else if (r.kind == PrizeRow::Item) {
            std::string typed;
            uiGridRow(tr("item"));
            if (uiRefPicker("##prizeitem", itemEntries(), r.item, typed, nullptr, -FLT_MIN, true) && !typed.empty() && typed != r.item) {
                next[i].item = typed;
                changed = true;
            }
        } else {
            uiGridRow(tr("result"));
            ImGui::TextDisabled("%s", tr("nothing"));
        }
        int weight = r.weight;
        uiGridRow(tr("weight"), tr("Its share of the table (1 to 1000)."));
        if (intField("weight", weight) && weight >= 1 && weight <= 1000 && weight != r.weight) {
            next[i].weight = weight;
            next[i].hasWeight = true;
            changed = true;
        }
        ImGui::PopID();
        if (remove) next.erase(next.begin() + static_cast<long>(i));
        if (changed || remove) {
            commit(next);
            return; // the table changed under the loop
        }
    }
    uiGridRow("");
    ImGui::PushID(table);
    if (rows.size() < 16 && ImGui::SmallButton(trId("+ encounter"))) {
        std::vector<PrizeRow> next = rows;
        PrizeRow add;
        for (int t = 0; t < 2 && add.encounter.empty(); t++) { // the first encounter either table has: it is one the game knows
            std::vector<PrizeRow> other;
            spotPrizes(v, t, other);
            for (const PrizeRow &o : other)
                if (o.kind == PrizeRow::Encounter) {
                    add = o;
                    add.hasWeight = false;
                    add.weight = 1;
                    break;
                }
        }
        if (add.encounter.empty()) add.encounter = "1";
        next.push_back(add);
        commit(next);
    }
    ImGui::SameLine();
    if (rows.size() < 16 && ImGui::SmallButton(trId("+ nothing"))) {
        std::vector<PrizeRow> next = rows;
        PrizeRow add;
        add.kind = PrizeRow::Nothing;
        next.push_back(add);
        commit(next);
    }
    ImGui::PopID();
}

// An object of the map (ADR-019 section 3): the piece of the stage's sheet it draws, as small whole numbers. Each field is its own undoable edit.
const struct ObjectField { const char *key; const char *label; int lo, hi; const char *hint; } kObjectFields[] = {
    {"frame", TR_NOOP("frame"), 0, 255, TR_NOOP("which piece of the sheet")},
    {"depth", TR_NOOP("depth"), 0, 255, TR_NOOP("drawing layer")},
    {"clutRow", TR_NOOP("palette row"), 0, 255, TR_NOOP("which palette of the sheet")},
    {"anim", TR_NOOP("anim"), 0, 255, TR_NOOP("1-3: an animation the stage drives; 0: none")},
};

void drawObject(StageView &v, const CoreItem &it) {
    const bool added = v.patch && !itemIsOriginal(v, v.selected); // an object a patch adds: a static frame of the stage's sheet (frame, depth, sorted)
    for (const ObjectField &f : kObjectFields) {
        if (added && std::strcmp(f.key, "frame") != 0 && std::strcmp(f.key, "depth") != 0) continue; // no palette row, no animation
        int value = extJsonGet(&it.rest, f.key) == nullptr && added && std::strcmp(f.key, "depth") == 0 ? 4 : numberMember(it, f.key);
        char help[96];
        std::snprintf(help, sizeof help, tr("%s (%d to %d)"), tr(f.hint), f.lo, f.hi);
        uiGridRow(tr(f.label), help);
        // a patch changes an original object's place and piece (frame, depth): its palette row and animation are the game's
        const bool fixed = v.patch && std::strcmp(f.key, "frame") != 0 && std::strcmp(f.key, "depth") != 0;
        ImGui::BeginDisabled(fixed);
        const bool changed = intField(f.label, value);
        ImGui::EndDisabled();
        if (changed && !fixed && value >= f.lo && value <= f.hi && (value != numberMember(it, f.key) || extJsonGet(&it.rest, f.key) == nullptr)) {
            const char *key = f.key;
            runEdit(v, trf("set %s of %s", tr(f.label), itemTitle(v, v.selected).c_str()), [key, value](CoreItem &c) { itemSetRestNumber(c, key, value); });
            return; // the item changed under the fields
        }
        if (ImGui::IsItemHovered()) uiTooltipText(help);
    }
    if (added) {
        const ExtJson *sj = extJsonGet(&it.rest, "sorted");
        bool sorted = sj != nullptr && sj->t == 3 && sj->num != 0;
        uiGridRow(tr("sorted"), tr("drawn at its own y, in front of or behind the player"));
        if (ImGui::Checkbox("##objsorted", &sorted)) runEdit(v, trf("set sorted of %s", itemTitle(v, v.selected).c_str()), [sorted](CoreItem &c) { itemSetRestJson(c, "sorted", sorted ? "true" : "false"); });
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Draws the object sorted at its own y with the player: they walk in front of or behind it. Off: it is drawn at its depth layer."));
    }
}

bool isObjectField(const char *key) {
    for (const ObjectField &f : kObjectFields)
        if (std::strcmp(f.key, key) == 0) return true;
    return false;
}

// A collapsible section; its fields are shown but cannot be typed into while the item is locked.
// A locked item (an original's) shows flat rows: the values as plain text, no input boxes to click.
struct FlatRows {
    bool on;
    explicit FlatRows(bool locked) : on(locked) {
        ImGui::BeginDisabled(on);
        if (!on) return;
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    }
    ~FlatRows() {
        if (on) {
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
        }
        ImGui::EndDisabled();
    }
};

template <class F> void section(const char *name, bool defaultOpen, bool locked, F body) {
    if (!uiSection(name, defaultOpen)) return;
    FlatRows flat(locked);
    body();
}

// The header: the kind's badge, the id and, for an actor, its sprite and look; then one line when the item cannot be edited.
void drawHeader(StageView &v, const CoreItem &it, bool locked) {
    const ImVec4 muted = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
    const bool actor = v.selected.kind == ItemKind::Actor;
    if (actor) {
        drawActorThumb(it, ImGui::GetFontSize() * 3.2f, v.mod);
        ImGui::SameLine();
    }
    else if (v.selected.kind == ItemKind::HiddenSpot || isKickTreeObject(it)) { // the picture the game draws at the spot
        if (const KickTree *kt = kickTree()) {
            const float h = ImGui::GetFontSize() * 3.2f, w = h * kt->w / kt->h;
            ImGui::Image(static_cast<ImTextureID>(kt->tex), ImVec2(w, h));
            ImGui::SameLine();
        }
    }
    ImGui::BeginGroup();
    const bool isSlot = v.selected.kind == ItemKind::Slot;
    const PlaceInfo place = placeInfo(it); // a slot is shown as the kind of place it is (places.h)
    if (isSlot) { // what the place does is the badge's tooltip
        uiBadge((std::string(place.icon) + " " + place.label).c_str(), place.colourF);
        if (ImGui::IsItemHovered()) uiTooltipText(place.about);
    } else {
        const ItemKind badgeKind = isKickTreeRef(v, v.selected) ? ItemKind::HiddenSpot : v.selected.kind;
        uiBadge((std::string(themeKindIcon(badgeKind)) + " " + itemKindLabel(v, v.selected)).c_str(), uiKindColor(badgeKind));
    }
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
    {
        const std::string name = itemName(v, v.selected);
        const std::string tip = name.empty() || it.id == nullptr ? std::string() : std::string(it.id);
        uiTextEllipsis(v.selected.kind == ItemKind::HiddenSpot ? itemTitle(v, v.selected).c_str() : !name.empty() ? name.c_str() : it.id != nullptr ? it.id : "", nullptr, tip.empty() ? nullptr : tip.c_str());
    }
    if (actor) {
        std::string look = actorLookLabel(it, v.mod);
        uiTextEllipsis(look.c_str(), &muted);
    }
    ImGui::EndGroup();
    const std::string note = itemAbout(it);
    if (!note.empty()) uiTextEllipsis(note.c_str(), &muted, note.c_str());
    if (isSlot) { // what it asks of the player, in words: one line, the whole list in its tooltip
        std::vector<std::string> needs = placeRequirements(it, v.patch && !itemIsOriginal(v, v.selected));
        if (needs.empty()) needs.push_back(tr("Nothing needed: it is always open."));
        std::string line;
        for (const std::string &need : needs) line += (line.empty() ? "" : "; ") + need;
        uiTextEllipsis(line.c_str(), &muted, line.c_str());
    }
    if (isKickTreeRef(v, v.selected)) { // one kind, whatever its source: the origin line, then what it is
        const char *origin = v.selected.kind == ItemKind::Object ? tr("Original kick tree") : v.patch ? tr("Kick tree added by this patch") : tr("Kick tree added by this mod");
        uiTextEllipsis(origin, &muted);
        uiTextEllipsis(tr("A tree the player can kick for a prize."), &muted, tr("A tree the player can kick (or search) for a prize; the game draws this palm here. Needs the Tree Boots (dw3:item/4). The prizes are shared by every kick tree of the stage."));
    }
    const ImVec4 accent = themeAccent();
    if (v.readOnly) { // the badge and the "Create patch" button at the top of the Inspector say it
    } else if (v.patch && locked) uiTextEllipsis(tr("Original item: read-only in a patch"), &accent, tr("Duplicate it to get an added item you can edit."));
    else if (v.patch && itemIsOriginal(v, v.selected)) {
        if (itemEditedByPatch(v, v.selected)) {
            uiTextEllipsis(tr("Edited by this patch"), &accent, tr("This original item differs from the game's: the patch file holds a \"patch\" entry for it."));
            if (ImGui::SmallButton(trId("Revert to original"))) {
                std::unique_ptr<EditCommand> cmd = makeRevertItemCommand(v, v.selected);
                if (cmd != nullptr) v.history.run(v, std::move(cmd));
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Takes every change of the patch to this item back: the entry leaves the file when you save. Undo brings the changes back."));
        } else {
            uiTextEllipsis(tr("Original item: changes are saved in the patch"), &muted, tr("Move it or edit it: the patch file keeps only what differs from the game's own item."));
        }
    } else if (v.patch) uiTextEllipsis(tr("Added by this patch: editable"), &muted);
}

// A placed piece picked with the Select tool (its record in "pieces"): what it is, where it stands, what it generated, and the buttons that take it away or move it (one undoable edit each).
void drawPiece(StageView &v, const PieceRecord &r) {
    const PieceDef *p = pieceRecordDef(r);
    const ImVec4 muted = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
    uiBadge((std::string(ICON_PACKAGE) + " " + tr("Piece")).c_str(), themeAccent());
    ImGui::SameLine();
    const std::string about = p != nullptr ? pieceAbout(*p) : std::string();
    uiHelpMarker(((about.empty() ? std::string() : about + "\n\n") +
                  tr("A piece is saved as one record in the stage (\"pieces\") with everything it generated: its picture, the floor under it and its strips. Moving or removing it acts on all of them (removing puts the floor back as it was); Ctrl+Z brings it back."))
                     .c_str());
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
    const std::string name = pieceRecordTitle(r);
    uiTextEllipsis(name.c_str(), nullptr, r.id.c_str());
    if (p == nullptr) ImGui::TextColored(themeWarn(), "%s", tr("This piece is not in your piece library any more; the record still moves and removes what it placed."));
    const std::string where = trf("Stands at %d,%d, %d x %d px.", r.bounds.x, r.bounds.y, r.bounds.w, r.bounds.h);
    uiTextEllipsis(where.c_str(), &muted, where.c_str());
    const std::string made = trf("Generated: %d slots, %d objects, %d kick trees%s%s.", static_cast<int>(r.slots.size()), static_cast<int>(r.objects.size()), static_cast<int>(r.spots.size()),
                                 r.hasPart ? tr(", a picture") : "", r.hasFloor ? tr(", floor cells") : "");
    uiTextEllipsis(made.c_str(), &muted, made.c_str());
    static std::string why;
    if (p != nullptr && p->stretch.on && r.stretch > 0) { // stairs, ladders, bridges and drops of your own: how many times the middle segment repeats
        int len = r.stretch;
        ImGui::BeginDisabled(v.readOnly || v.patch);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Length"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
        if (ImGui::InputInt("##pieceLength", &len, 1, 1, ImGuiInputTextFlags_EnterReturnsTrue) && len != r.stretch) {
            why.clear();
            pieceStretchSelected(v, std::max(1, std::min(len, pieceStretchMax())), why);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", trf("%d segments", r.stretch).c_str());
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetTooltip("%s", tr("How many times the middle segment of the piece repeats (1 to 24). It is one edit that rebuilds the picture, the floor and the climb strips; the handle on the map does the same."));
    }
    ImGui::BeginDisabled(v.readOnly || v.patch);
    if (ImGui::Button(trId("Remove piece"))) {
        why.clear();
        pieceRemoveSelected(v, why);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Removes this piece as one edit (the Delete key does the same with the piece picked). Drag it or use the arrow keys to move it."));
    if (!why.empty()) ImGui::TextColored(themeWarn(), "%s", why.c_str());
}

// The members of an item that no editor above shows: the "Other fields" rows.
std::vector<int> otherMembers(const StageView &v, ItemRef ref, const CoreItem &it) {
    std::vector<int> others;
    if (it.rest.t != 2) return others;
    const ItemKind kind = ref.kind;
    const bool actor = kind == ItemKind::Actor, slot = kind == ItemKind::Slot, battle = kind == ItemKind::Battle, object = kind == ItemKind::Object;
    (void)v;
    for (int i = 0; i < it.rest.n; i++) {
        const char *key = it.rest.keys[i];
        if (std::strcmp(key, "about") == 0) continue; // edited in Notes
        if (battle && (std::strcmp(key, "area") == 0 || std::strcmp(key, "rate") == 0 || std::strcmp(key, "slots") == 0)) continue; // edited above
        if (object && (isObjectField(key) || std::strcmp(key, "sorted") == 0)) continue;
        if (actor && (std::strcmp(key, "character") == 0 || std::strcmp(key, "sprite") == 0)) continue; // picked in Appearance
        if (actor && (std::strcmp(key, "conditions") == 0 || std::strcmp(key, "talks") == 0)) continue; // the behaviour
        if (slot && std::strcmp(key, "conditions") == 0) continue;
        if (kind == ItemKind::Event && std::strcmp(key, "script") == 0) continue;
        others.push_back(i);
    }
    return others;
}

// What an exit-like slot's first group is called: the kind of place decides it.
const char *slotGroupName(const CoreItem &it) {
    const PlaceKind placeKind = placeKindOf(it);
    const bool leaves = placeKind == PlaceKind::Exit || placeKind == PlaceKind::DigHole || placeKind == PlaceKind::SubPort || placeKind == PlaceKind::Launch || placeKind == PlaceKind::LaunchOut;
    return placeKind == PlaceKind::Exit ? "Exit" : leaves ? "Destination" : "Spot values";
}

void drawItem(StageView &v, const StageBrowser *browser, bool locked) {
    const CoreItem *it = itemOf(v, v.selected);
    if (it == nullptr) {
        uiEmptyHint(ICON_INFO, tr("Click an item on the map or a problem."));
        return;
    }
    if (!(v.selected == gShown)) { // another item: forget the last id error
        gShown = v.selected;
        gIdError[0] = '\0';
    }
    const ItemKind kind = v.selected.kind;
    const bool slot = kind == ItemKind::Slot, actor = kind == ItemKind::Actor, spot = kind == ItemKind::HiddenSpot;
    drawHeader(v, *it, locked);
    // After a field is edited the item may have changed: every group starts from the item as it is now.
    auto current = [&]() { return itemOf(v, v.selected); };

    if (!spot) { // the name: always shown, it is what the item is called everywhere else (a hidden spot has no id: the game reads only its x and y)
        if (uiGridBegin("##id")) {
            {
                FlatRows flat(locked);
                drawId(v, *it);
            }
            uiGridEnd();
        }
        it = current();
        if (it == nullptr) return;
    }

    for (const std::string &group : inspectorGroupsFor(v, v.selected)) {
        it = current();
        if (it == nullptr) return;
        if (group == "Exit" || group == "Destination" || group == "Spot values") {
            section(group == "Exit" ? trId("Exit") : group == "Destination" ? trId("Destination") : trId("Spot values"), true, locked, [&] {
                if (!uiGridBegin("##exit")) return;
                drawTarget(v, *current(), browser);
                const CoreItem *c = current();
                if (c != nullptr && c->hasX && c->hasY) drawPlace(v, *c, true);
                c = current();
                if (c != nullptr && c->hasDir) drawDir(v, *c, TR_NOOP("arrives facing"));
                c = current();
                if (c != nullptr && (group == "Exit" || group == "Destination") && connectionLeaves(placeKindOf(*c))) connectionsDrawTargetRows(v, *c);
                uiGridEnd();
            });
        } else if (group == "Position") {
            section(trId("Position"), true, locked, [&] {
                if (!uiGridBegin("##position")) return;
                const CoreItem *c = current();
                if (!slot && c != nullptr) {
                    if (c->hasX && c->hasY) {
                        drawPlace(v, *c, false);
                    } else {
                        if (c->hasX) { uiGridRow("x"); ImGui::Text("%d", c->x); }
                        if (c->hasY) { uiGridRow("y"); ImGui::Text("%d", c->y); }
                    }
                    c = current();
                    if (c != nullptr && c->hasDir) drawDir(v, *c, TR_NOOP("dir"));
                    c = current();
                }
                if (c != nullptr && c->hasArea) drawArea(v, *c);
                uiGridEnd();
            });
        } else if (group == "Appearance") {
            section(trId("Appearance"), true, locked, [&] {
                if (!uiGridBegin("##appearance")) return;
                if (actor && current() != nullptr) {
                    uiGridRow(tr("character"));
                    drawCharacterField(v, *current());
                } else if (current() != nullptr) {
                    drawObject(v, *current());
                }
                uiGridEnd();
            });
        } else if (group == "Behaviour") {
            if (uiSection(trId("Behaviour"), true)) drawBehaviourSummary(v, *it, locked);
        } else if (group == "Battle") {
            section(trId("Battle zone"), true, locked, [&] {
                if (uiGridBegin("##battle")) {
                    drawBattle(v, *current());
                    uiGridEnd();
                }
            });
        } else if (group == "Prizes") {
            if (v.readOnly) { // an original stage: the game's own code decides the prizes
                section(trId("Prizes"), true, false, [&] {
                    uiHintLine(tr("The prizes of an original stage come from the game's code: a kick gives the stage's event battle 3 (about 4 of 5 kicks) or 6. A patch of this stage can replace them for every kick tree of the stage (hiddenSpots.prize)."));
                });
            } else {
                section(trId("Prizes"), true, locked, [&] {
                    uiHintLine(v.patch ? tr("One prize table for all the kick trees of the stage, the original ones too: it replaces the game's own prizes. What a kick gives.")
                                       : tr("One prize table for all the kick trees of the stage: what a kick gives."));
                    for (int table = 0; table < 2; table++) {
                        std::vector<PrizeRow> rows;
                        const bool editable = spotPrizes(v, table, rows);
                        ImGui::TextDisabled("%s", table == 0 ? tr("Usual prizes") : tr("Rare prizes"));
                        ImGui::SameLine();
                        ImGui::Text("%s", !editable ? tr("(cannot be shown here)") : rows.empty() ? tr("(empty)") : trf("%d results", static_cast<int>(rows.size())).c_str());
                    }
                    if (ImGui::Button(trId("Edit prizes..."), ImVec2(-FLT_MIN, 0))) gModalWant = EditModal::Prizes;
                });
            }
        } else if (group == "Notes") {
            section(trId("Notes"), false, locked, [&] { // the note for people who read the mod: closed until it is wanted
                if (!uiGridBegin("##notes")) return;
                drawAbout(v, *current());
                uiGridEnd();
            });
        } else if (group == "Other fields") {
            const std::vector<int> others = otherMembers(v, v.selected, *it);
            if (!others.empty() && uiSection(trId("Other fields"), false)) {
                if (uiGridBegin("##other")) {
                    for (int i : others) drawMember(it->rest.keys[i], it->rest.v[i]);
                    uiGridEnd();
                }
            }
        }
    }
}

// The dialogs of EditModal: the fights of a battle zone and the prize tables of the kick trees.
void drawEditModals(StageView &v) {
    static EditModal open = EditModal::None;
    if (gModalWant != EditModal::None) {
        open = gModalWant;
        gModalWant = EditModal::None;
        ImGui::OpenPopup("###editModal");
    }
    if (open == EditModal::None) return;
    const CoreItem *it = itemOf(v, v.selected);
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 34, vp->Size.y * 0.7f), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 26, em * 14), ImVec2(vp->Size.x * 0.9f, vp->Size.y * 0.9f));
    const std::string title = (open == EditModal::Fights ? trf("Fights: %s", it != nullptr && it->id != nullptr ? it->id : "") : std::string(tr("Prizes of the kick trees"))) + "###editModal";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        open = EditModal::None; // closed with Escape
        return;
    }
    if (it == nullptr) { // the selection changed under the dialog
        open = EditModal::None;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const bool locked = v.readOnly || (v.patch && itemLocked(v, v.selected));
    uiHintLine(open == EditModal::Fights ? tr("Each fight is one thing that can attack in this zone. Pick it from the list or create a new one.")
                                         : tr("What a kick gives: one result is picked by its weight. Usual results come first; the rare ones are optional."));
    ImGui::BeginChild("##editBody", ImVec2(0, -(ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y)));
    ImGui::BeginDisabled(locked);
    if (uiGridBegin("##editGrid")) {
        if (open == EditModal::Fights) drawBattleSlots(v, *it);
        else {
            drawPrizeTable(v, 0, tr("usual"), tr("The usual results: a kick picks one by weight."));
            drawPrizeTable(v, 1, tr("rare"), tr("The rare results (optional)."));
        }
        uiGridEnd();
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    if (ImGui::Button(trId("Done"), ImVec2(em * 8, 0))) {
        open = EditModal::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace

void inspectorRequestModal(const char *which) {
    gModalWant = which != nullptr && std::strcmp(which, "prizes") == 0 ? EditModal::Prizes : EditModal::Fights;
}

std::vector<std::string> inspectorGroupsFor(const StageView &v, ItemRef ref) {
    std::vector<std::string> out;
    const CoreItem *it = itemOf(v, ref);
    if (it == nullptr) return out;
    const ItemKind kind = ref.kind;
    const bool slot = kind == ItemKind::Slot, actor = kind == ItemKind::Actor, object = kind == ItemKind::Object, spot = kind == ItemKind::HiddenSpot;
    if (slot) out.push_back(slotGroupName(*it));
    if ((!slot && (it->hasX || it->hasY || it->hasDir)) || it->hasArea) out.push_back("Position");
    if (actor || object) out.push_back("Appearance");
    if (actor || slot || kind == ItemKind::Event) out.push_back("Behaviour");
    if (kind == ItemKind::Battle) out.push_back("Battle");
    if (isKickTreeRef(v, ref)) out.push_back("Prizes");
    if (!spot) out.push_back("Notes");
    if (!otherMembers(v, ref, *it).empty()) out.push_back("Other fields");
    return out;
}

std::vector<std::string> inspectorStageActions(const StageView &v) {
    std::vector<std::string> out;
    if (v.readOnly) out.push_back("Create patch");
    if (v.patch && nextBattleAreaOnMap(v)) out.push_back("Add battle zone");
    return out;
}

std::string inspectorBadge(const StageView &v) {
    if (v.readOnly) return tr("Original (read-only)");
    if (v.patch) return trf("Patch of %s", v.name.c_str());
    return "";
}

void inspectorRequestOpenStage(const std::string &mod, const std::string &stage, const std::string &event) {
    gRequest.openMod = mod;
    gRequest.openStage = stage;
    gRequest.openEvent = event;
}

void inspectorRequestSetEnabled(const std::string &mod, bool enable) {
    gRequest.setEnabledMod = mod;
    gRequest.enable = enable;
}

InspectorRequest inspectorTakeRequest() {
    InspectorRequest r = gRequest;
    gRequest = InspectorRequest();
    return r;
}

void inspectorSetSelection(const std::string &title, std::function<void()> draw, std::function<bool()> stillValid) {
    gDocSel.title = title;
    gDocSel.draw = std::move(draw);
    gDocSel.valid = std::move(stillValid);
    gDocSel.sigTaken = false;
}

void inspectorClearSelection() { gDocSel = DocSelection(); }

bool inspectorHasSelection() { return static_cast<bool>(gDocSel.draw); }

static bool gFieldShown = false;

bool inspectorShowedField() { return gFieldShown; }

void drawInspector(int selectedMod, StageView *view, StageBrowser *browser) {
    gBrowser = browser;
    gFieldShown = false;
    const bool battle = currentWorkspace() == Workspace::Battle; // Battle's Inspector is about what its browser, its docks and its documents select: never the field's stage
    if (battle) {
        view = nullptr;
        selectedMod = -1;
    }
    if (!panelOpen(PANEL_INSPECTOR)) return;
    ImGui::Begin(trId(kInspectorWindow), nullptr); // the grid takes shares of the panel's width: nothing is clipped, so no horizontal bar
    if (gDocSel.draw) {
        const std::string sig = selectionSignature(selectedMod, view, browser);
        if (!gDocSel.sigTaken) {
            gDocSel.sig = sig;
            gDocSel.sigTaken = true;
        } else if (sig != gDocSel.sig || (gDocSel.valid && !gDocSel.valid())) {
            inspectorClearSelection();
        }
    }
    const bool docSel = static_cast<bool>(gDocSel.draw);
    const bool testMode = !docSel && currentWorkspace() == Workspace::Test && view != nullptr;
    if (docSel) {
        ImGui::TextUnformatted(gDocSel.title.c_str());
        ImGui::Separator();
        const std::function<void()> draw = gDocSel.draw; // a draw may clear the selection (a deleted row)
        draw();
    }
    gFieldShown = !docSel && view != nullptr;
    if (!docSel && view != nullptr) drawStageBanner(*view, testMode);
    if (!docSel && view != nullptr) connectionsDrawNotice(*view);
    const bool item = !docSel && !testMode && view != nullptr && itemOf(*view, view->selected) != nullptr;
    if (docSel) {
    } else if (item) {
        bool locked = view->readOnly || (view->patch && itemLocked(*view, view->selected));
        drawItem(*view, browser, locked);
    } else if (PieceRecord rec; !testMode && view != nullptr && pieceSelection(*view, &rec) >= 0) {
        drawPiece(*view, rec);
    } else if (const ContentEntry *entry = !testMode && browser != nullptr && browser->sel.active ? contentAt(browser->content, browser->sel.type, browser->sel.source, browser->sel.key) : nullptr) {
        drawContentSummary(*entry, browser != nullptr ? &browser->content : nullptr, browser); // a table, item, Digimon... picked in the Mods panel (read-only until its phase of the World Editor)
    } else if (battle) {
        ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
        ImGui::TextWrapped("%s", tr("Pick a Digimon, technique, effect or stage in the Battle browser to see its properties."));
        ImGui::PopStyleColor();
    } else {
        if (!testMode) drawMod(selectedMod);
        if (view != nullptr) {
            drawStage(*view);
            connectionsDrawWaysIn(*view);
            if (!view->readOnly) drawTestProfileSection(*view, testMode); // an original has no test profile card: it is patched or copied first
        }
        if (testMode) {
        } else if (selectedMod < 0 || selectedMod >= modsReportCount()) ImGui::TextDisabled("%s", tr("Nothing selected."));
        else if (view != nullptr) ImGui::TextDisabled("%s", tr("Click an item on the map or a problem."));
    }
    drawBehaviourDialog(view, browser);
    if (view != nullptr) {
        drawEditModals(*view);
        drawTestProfileDialog(*view);
    }
    ImGui::End();
}
