// The script editor window; see tech_edit_ui.h.
#include "tech_edit_ui.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "inspector.h"
#include "tech_edit.h"
#include "tech_timeline.h"
#include "theme.h"
#include "ui_widgets.h"
#include "workspaces.h"

extern "C" {
#include "../shim/effect_model_mod.h"
#include "../shim/sprite_fx_mod.h"
}

namespace {

struct Editor {
    bool open = false;
    ScriptEditorHost host;
    ScriptDoc doc;
    std::string message;
    bool messageOk = true;
    uint64_t seenRevision = 0;
    TechScript decoded; // the rows on the clock, decoded from memory on each edit
    bool playing = false;
    int insertDef = 0;
    int sel = -1;  // the selected row (its fields are in the Inspector)
};
Editor E;

std::string kindLabel(const ScriptCmdDef *d) {
    const std::string n = d->name;
    if (n == "hits") return tr("Hits (start the other side's script)");
    if (n == "motion") return tr("Motion");
    if (n == "show") return tr("Show model");
    if (n == "hide") return tr("Hide model");
    if (n == "move") return tr("Move model");
    if (n == "turn") return tr("Turn model");
    if (n == "jump") return tr("Jump");
    if (n == "add") return tr("Add a fighter's model");
    if (n == "home") return tr("Move model home");
    if (n == "away") return tr("Move model away");
    if (n == "remove") return tr("Remove model");
    if (n == "effect") return tr("Sprite effect");
    if (n == "load_effect") return tr("Load sprite effect");
    if (n == "stage") return tr("Stage");
    if (n == "load_stage") return tr("Load stage");
    if (n == "camera") return tr("Camera shot");
    if (n == "camera_own") return tr("Camera, own view");
    if (n == "effect_model") return tr("Effect model");
    if (n == "load_effect_model") return tr("Load effect model");
    if (n == "fade_out") return tr("Fade out");
    if (n == "fade_in") return tr("Fade in");
    if (n == "nop8") return tr("Nothing (8)");
    if (n == "nop9") return tr("Nothing (9)");
    if (n == "sound") return tr("Sound");
    if (n == "wait") return tr("Wait");
    if (n == "end") return tr("End");
    return tr("End (255)");
}

std::string fieldLabel(const std::string &n) {
    if (n == "model") return tr("model");
    if (n == "motion") return tr("motion");
    if (n == "at") return tr("position");
    if (n == "time") return tr("time");
    if (n == "rot") return tr("rotation");
    if (n == "spare") return tr("spare");
    if (n == "kind") return tr("kind");
    if (n == "distance") return tr("distance");
    if (n == "fighter") return tr("fighter");
    if (n == "effect") return tr("effect");
    if (n == "stage") return tr("stage");
    if (n == "fadeOut") return tr("fade out");
    if (n == "fadeIn") return tr("fade in");
    if (n == "view") return tr("view");
    if (n == "eye") return tr("eye");
    if (n == "look") return tr("look");
    if (n == "target") return tr("target");
    if (n == "roll") return tr("roll");
    if (n == "proj") return tr("projection");
    if (n == "frames") return tr("frames");
    if (n == "sound") return tr("sound");
    if (n == "ticks") return tr("ticks");
    return n;
}

const char *fieldTip(int kind) {
    switch (kind) {
    case SF_MODEL: return tr("0 the script's own side, 1 to 3 the partner's models, 4 to 6 the enemy's");
    case SF_MOTION: return tr("0 waits for the motion that plays, 1 goes back to the idle, 2 and more play that motion slot of the model");
    case SF_JUMP: return tr("0 waits for the jump, 1 to 6 start one (4 takes a distance)");
    case SF_EFFECT: return tr("A sprite effect of the game; 9999 is the technique's own");
    case SF_EFFECT_MODEL: return tr("An effect model of the game (a projectile, a ring)");
    case SF_STAGE: return tr("-1 none, 0 the battle's stage, 56 the technique's own");
    case SF_SOUND: return tr("A battle sound; 98 and 99 are the sounds of a hit");
    case SF_VIEW: return tr("0 the enemy's view, 1 to 4 and 5 to 7 a fighter's camera shots");
    case SF_TIME: return tr("In ticks (60 per second); 0 happens at once");
    case SF_POS: return tr("x, y, z as the script holds them (the game negates y and z)");
    case SF_ROT: return tr("4096 to a turn");
    case SF_HITS: return tr("0 and 5 start the other side's script; the others do nothing");
    default: return "";
    }
}

// One number box. The edit is applied when it is committed (Enter, or the box loses focus), so a typed number is one undo step.
bool numberBox(const char *id, int &value, float width) {
    int v = value;
    ImGui::SetNextItemWidth(width);
    const bool entered = ImGui::InputInt(id, &v, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue);
    const bool done = entered || ImGui::IsItemDeactivatedAfterEdit();
    if (done && v != value) {
        value = v;
        return true;
    }
    return false;
}

// A picker of the ids the game has (sprite effects, effect models) next to the number: the combo lists them, the box types any.
bool idBox(const char *id, int &value, float width, const std::vector<int> &ids, int special) {
    bool changed = false;
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(width);
    const char *modName = special == 9999 ? sfxmNameOfId(value) : emodNameOfId(value); // a mod's own effect or effect model is shown by its name
    const std::string cur = value == special ? tr("technique's own") : modName != nullptr ? std::string(modName) : std::to_string(value);
    if (ImGui::BeginCombo("##pick", cur.c_str())) {
        if (special != -2 && ImGui::Selectable((std::string(tr("technique's own")) + " (" + std::to_string(special) + ")").c_str(), value == special)) {
            value = special;
            changed = true;
        }
        for (int i : ids) {
            const char *mn = special == 9999 ? sfxmNameOfId(i) : emodNameOfId(i);
            if (ImGui::Selectable((mn != nullptr ? std::string(mn) : std::to_string(i)).c_str(), i == value)) {
                value = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
    return changed;
}

void decode() {
    std::vector<unsigned char> bytes;
    std::string why;
    E.decoded = TechScript();
    if (!E.doc.bytes(bytes, why)) {
        E.decoded.why = why;
        return;
    }
    const ModelView *mv = E.host.motions ? E.host.motions() : nullptr;
    techScriptDecodeBytes(E.host.row, !E.host.partner, mv, bytes.data(), bytes.size(), E.decoded);
}

// The values of a row as a short line for the list: "effect 1010", "position (0, -300, 3000)", "model 4  motion 14".
std::string rowSummary(const ScriptRow &r) {
    const ScriptCmdDef *d = scriptDef(r.def);
    std::string out;
    int v = 0;
    ScriptRow cur = r;
    auto add = [&](const std::string &part) { out += (out.empty() ? "" : "   ") + part; };
    for (int k = 0; k < d->nf; k++) {
        const ScriptField &f = d->f[k];
        if (scriptFieldPresent(&cur, k)) {
            std::string vals;
            for (int j = 0; j < f.count; j++) vals += (j ? ", " : "") + std::to_string(r.v[v + j]);
            add(fieldLabel(f.name) + (f.count > 1 ? " (" + vals + ")" : " " + vals));
        }
        v += f.count;
    }
    if (d->op == 5 && d->sub == 1) add(fieldLabel("proj") + " " + std::to_string(r.v[v]));
    return out;
}

// The fields of row `i` as number boxes and pickers (the Inspector's body for a selected row); every committed edit is one undo step of the document.
void drawRowFields(int i, const ScriptEnv &env) {
    const ScriptRow &r = E.doc.rows()[static_cast<size_t>(i)];
    const ScriptCmdDef *d = scriptDef(r.def);
    const float em = ImGui::GetFontSize();
    int v = 0;
    ScriptRow cur = r; // the widgets read this copy; a committed edit goes through the document (one undo step)
    if (ImGui::BeginTable("##fields", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("##n", ImGuiTableColumnFlags_WidthFixed, em * 5.5f);
        ImGui::TableSetupColumn("##v", ImGuiTableColumnFlags_WidthStretch);
        auto field = [&](const char *name, int kind, int count, bool present, int &valueIdx) {
            if (present) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", fieldLabel(name).c_str());
                if (ImGui::IsItemHovered() && fieldTip(kind)[0] != '\0') uiTooltipText(fieldTip(kind));
                ImGui::TableNextColumn();
                const float boxW = count > 1 ? em * 4.2f : em * 8.f;
                for (int j = 0; j < count; j++) {
                    int val = cur.v[valueIdx + j];
                    bool changed = false;
                    ImGui::PushID(valueIdx + j);
                    if (j > 0) ImGui::SameLine();
                    if (kind == SF_EFFECT) changed = idBox("##v", val, boxW, scriptEffectIds(), 9999);
                    else if (kind == SF_EFFECT_MODEL) changed = idBox("##v", val, boxW, scriptEffectModelIds(), -2);
                    else changed = numberBox("##v", val, boxW);
                    if (changed) E.doc.setValue(i, valueIdx + j, val);
                    ImGui::PopID();
                }
            }
            valueIdx += count;
        };
        for (int k = 0; k < d->nf; k++) field(d->f[k].name, d->f[k].kind, d->f[k].count, scriptFieldPresent(&cur, k), v);
        if (d->op == 5 && d->sub == 1) field("proj", SF_NUM, 1, true, v); // a camera with a view of its own: the projection distance follows the fields
        ImGui::EndTable();
    }
}

// The Inspector's body for the selected row: its command, its fields, the row's tools and the reason a row the interpreter would refuse is refused.
void drawRowInspector() {
    if (!E.open || E.sel < 0 || E.sel >= static_cast<int>(E.doc.rows().size())) return;
    const int i = E.sel;
    const ScriptRow &r = E.doc.rows()[static_cast<size_t>(i)];
    const ScriptCmdDef *d = scriptDef(r.def);
    const bool last = i == static_cast<int>(E.doc.rows().size()) - 1;
    const ScriptEnv env = scriptEnvOf(E.host.model, E.host.partner);
    ImGui::PushID("rowinsp");
    ImGui::TextColored(themeTextMuted(), "%s", trf("%s, row %d", scriptEditorTitle().c_str(), i + 1).c_str());
    if (E.decoded.ok && i < static_cast<int>(E.decoded.cmds.size())) {
        ImGui::TextColored(themeTextMuted(), "%s", trf("runs at tick %d (%s)", E.decoded.cmds[static_cast<size_t>(i)].start, scriptLengthText(E.decoded.cmds[static_cast<size_t>(i)].start).c_str()).c_str());
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (last) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(kindLabel(d).c_str());
    } else if (ImGui::BeginCombo("##kind", kindLabel(d).c_str())) {
        for (int k = 0; k < scriptDefCount(); k++) {
            const ScriptCmdDef *o = scriptDef(k);
            if (o->op == 0 || o->op == 255) continue; // the closing command is the last row, always
            if (ImGui::Selectable(kindLabel(o).c_str(), k == r.def)) E.doc.setKind(i, k);
        }
        ImGui::EndCombo();
    }
    std::string why;
    if (!E.doc.checkRow(env, i, why)) {
        ImGui::PushStyleColor(ImGuiCol_Text, themeError());
        ImGui::TextWrapped("%s", why.c_str());
        ImGui::PopStyleColor();
    }
    drawRowFields(i, env);
    ImGui::BeginDisabled(last || i == 0);
    if (ImGui::Button((std::string(ICON_ARROW_UP) + "###up").c_str())) {
        E.doc.moveRow(i, -1);
        E.sel = i - 1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(last || i + 1 >= static_cast<int>(E.doc.rows().size()) - 1);
    if (ImGui::Button((std::string(ICON_ARROW_DOWN) + "###down").c_str())) {
        E.doc.moveRow(i, 1);
        E.sel = i + 1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Insert below") + "###ins").c_str())) {
        E.doc.insert(i + 1, E.insertDef);
        E.sel = i + 1;
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Insert a command below (the kind picked at the bottom of the list)"));
    ImGui::SameLine();
    ImGui::BeginDisabled(last);
    if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Delete") + "###del").c_str())) {
        E.doc.erase(i);
        if (E.sel >= static_cast<int>(E.doc.rows().size())) E.sel = static_cast<int>(E.doc.rows().size()) - 1;
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

// What the timeline asked for, applied to the document: the same document, checks and undo as the list.
void applyTimeline(const TimelineOut &o) {
    std::vector<int> starts;
    if (E.decoded.ok)
        for (const ScriptCmd &c : E.decoded.cmds) starts.push_back(c.start);
    std::string why;
    int at = -1;
    if (o.select >= 0) scriptEditorSelectRow(o.select);
    if (o.seek >= 0 && E.host.seek) E.host.seek(o.seek);
    if (o.moveRow >= 0 && E.decoded.ok) {
        if (E.doc.moveToTick(o.moveRow, o.moveTick, starts, at, why)) {
            E.message.clear();
            scriptEditorSelectRow(at);
        } else {
            E.message = why;
            E.messageOk = false;
        }
    }
    if (o.addLane >= 0 && E.decoded.ok) {
        const int def = scriptDefByName(timelineLaneDefault(o.addLane));
        if (def >= 0 && E.doc.insertAtTick(def, o.addTick, starts, at, why)) {
            E.message.clear();
            scriptEditorSelectRow(at);
        } else {
            E.message = why;
            E.messageOk = false;
        }
    }
}

// The keys of the list while the editor has the focus: Up and Down move the selection, Alt with them moves the row, Delete deletes it, Ctrl+Z / Ctrl+Y undo and redo.
void handleKeys() {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || ImGui::GetIO().WantTextInput) return;
    const int n = static_cast<int>(E.doc.rows().size());
    const bool alt = ImGui::GetIO().KeyAlt, ctrl = ImGui::GetIO().KeyCtrl;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) E.doc.undo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) E.doc.redo();
    if (E.sel < 0 || E.sel >= n) return;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && E.sel > 0) {
        if (alt && E.sel < n - 1) {
            E.doc.moveRow(E.sel, -1);
            E.sel--;
        } else if (!alt) {
            scriptEditorSelectRow(E.sel - 1);
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && E.sel < n - 1) {
        if (alt && E.sel < n - 2) {
            E.doc.moveRow(E.sel, 1);
            E.sel++;
        } else if (!alt) {
            scriptEditorSelectRow(E.sel + 1);
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete) && E.sel < n - 1) E.doc.erase(E.sel);
    if (E.sel >= static_cast<int>(E.doc.rows().size())) E.sel = static_cast<int>(E.doc.rows().size()) - 1;
}

// One line of the list for row `i`: its number, the tick it runs on, the command and its values. A click selects it (its fields are in the Inspector).
void drawRow(int i, const ScriptEnv &env, int tick) {
    const ScriptRow &r = E.doc.rows()[static_cast<size_t>(i)];
    const ScriptCmdDef *d = scriptDef(r.def);
    const float em = ImGui::GetFontSize();
    std::string why;
    const bool ok = E.doc.checkRow(env, i, why);
    ImGui::PushID(i);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    if (ImGui::Selectable("##row", E.sel == i, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, 0))) scriptEditorSelectRow(i);
    if (ImGui::IsItemHovered() && !ok) uiTooltipText(why.c_str());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImU32 muted = ImGui::GetColorU32(ok ? themeTextMuted() : themeError()), text = ImGui::GetColorU32(ImGuiCol_Text);
    const float y = p0.y + ImGui::GetStyle().FramePadding.y * 0.5f;
    char num[16];
    std::snprintf(num, sizeof num, "%2d", i + 1);
    dl->AddText(ImVec2(p0.x + em * 0.3f, y), muted, num);
    if (tick >= 0) {
        std::snprintf(num, sizeof num, "%4d", tick);
        dl->AddText(ImVec2(p0.x + em * 2.6f, y), ImGui::GetColorU32(themeTextMuted()), num);
    }
    dl->AddText(ImVec2(p0.x + em * 6.2f, y), text, kindLabel(d).c_str());
    dl->AddText(ImVec2(p0.x + em * 21.f, y), ImGui::GetColorU32(themeTextMuted()), rowSummary(r).c_str());
    ImGui::PopID();
}

} // namespace

bool scriptEditorOpen(const ScriptEditorHost &host, const std::string &path, std::string &why) {
    E.doc = ScriptDoc();
    if (!E.doc.openFile(path, why)) return false;
    E.host = host;
    E.open = true;
    E.message.clear();
    E.sel = -1;
    E.seenRevision = 0;
    E.insertDef = scriptDefByName("wait");
    workspaceOpenBattleDocument();
    return true;
}

bool scriptEditorIsOpen() { return E.open; }
void scriptEditorClose() {
    E.open = false;
    E.doc = ScriptDoc();
    E.sel = -1;
}

void scriptEditorSelectRow(int row) {
    if (!E.open || row < 0 || row >= static_cast<int>(E.doc.rows().size())) return;
    E.sel = row;
    inspectorSetSelection(trf("Script row %d", row + 1), drawRowInspector, []() { return E.open && E.sel >= 0 && E.sel < static_cast<int>(E.doc.rows().size()); });
}

int scriptEditorSelectedRow() { return E.open ? E.sel : -1; }
int scriptEditorSlot() { return E.open ? E.host.slot : -1; }

bool scriptEditorTestEdit() {
    if (!E.open) return false;
    E.doc.insert(0, scriptDefByName("wait")); // a wait is a valid command whatever the script holds
    return true;
}

bool scriptEditorCanUndo() { return E.open && E.doc.canUndo(); }
bool scriptEditorCanRedo() { return E.open && E.doc.canRedo(); }
void scriptEditorUndo() {
    if (E.open) E.doc.undo();
}
void scriptEditorRedo() {
    if (E.open) E.doc.redo();
}

bool scriptEditorDirty() { return E.open && E.doc.dirty(); }

// The Save of the technique's document: writes the script file when it changed (the game's interpreter must accept every command).
bool scriptEditorSave(std::string &why) {
    if (!E.open || !E.doc.dirty()) return true;
    const ScriptEnv env = scriptEnvOf(E.host.model, E.host.partner);
    E.messageOk = E.doc.save(env, why);
    E.message = E.messageOk ? trf("Saved %s", E.doc.path().c_str()) : why;
    if (E.messageOk && E.host.saved) E.host.saved();
    return E.messageOk;
}

std::string scriptEditorTitle() { return trf("Script, slot %d", E.host.slot); }

void drawScriptEditorBody(const StageBrowser &) {
    if (!E.open) return;
    const float em = ImGui::GetFontSize();
    const ScriptEnv env = scriptEnvOf(E.host.model, E.host.partner);
    if (E.seenRevision != E.doc.revision()) {
        decode();
        if (E.playing && E.host.play && E.decoded.ok) E.host.play(E.decoded, true); // the player follows every edit
        E.seenRevision = E.doc.revision();
    }
    ImGui::TextColored(themeTextMuted(), "%s", trf("%s of %s", E.host.row.title.empty() ? E.host.row.ref.c_str() : E.host.row.title.c_str(), E.host.key.c_str()).c_str());
    themePushCaption();
    ImGui::TextWrapped("%s", tr("This script belongs to the Digimon: one command per row. Click a row to edit its values in the Inspector. Every edit is checked against what the game's interpreter accepts and plays from memory; the technique's Save writes the file the game loads."));
    themePopText();
    ImGui::BeginDisabled(!E.doc.canUndo());
    if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Undo") + "###undo").c_str())) E.doc.undo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!E.doc.canRedo());
    if (ImGui::Button((std::string(ICON_REDO_2 "  ") + tr("Redo") + "###redo").c_str())) E.doc.redo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    int bad = -2;
    std::string why;
    const bool valid = E.doc.check(env, bad, why);
    ImGui::BeginDisabled(!E.decoded.ok || !E.host.play);
    if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Play") + "###play").c_str())) {
        E.playing = true;
        E.host.play(E.decoded, false);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Plays the script as it is now in the 3D view of the Model panel, without saving; it follows each edit."));
    ImGui::SameLine();
    if (E.decoded.ok) ImGui::TextColored(themeTextMuted(), "%s", trf("%d commands, %s", static_cast<int>(E.doc.rows().size()), scriptLengthText(E.decoded.total).c_str()).c_str());
    if (valid) ImGui::TextColored(themeOk(), "%s", tr("Every command is one the game runs as written."));
    else ImGui::TextColored(themeError(), "%s", why.c_str());
    if (!E.message.empty()) ImGui::TextColored(E.messageOk ? themeTextMuted() : themeError(), "%s", E.message.c_str());
    {
        TimelineIn in;
        in.doc = &E.doc;
        in.decoded = &E.decoded;
        in.selected = E.sel;
        in.playTick = E.host.playTick ? E.host.playTick() : -1.0;
        const float h = std::min(em * 14.5f, std::max(em * 9.f, ImGui::GetContentRegionAvail().y * 0.4f));
        const TimelineOut out = drawScriptTimeline(in, h);
        applyTimeline(out);
    }
    if (ImGui::BeginChild("##rows", ImVec2(0, ImGui::GetContentRegionAvail().y - em * 2.4f), ImGuiChildFlags_Borders)) {
        handleKeys();
        for (int i = 0; i < static_cast<int>(E.doc.rows().size()); i++) {
            const int tick = E.decoded.ok && i < static_cast<int>(E.decoded.cmds.size()) ? E.decoded.cmds[static_cast<size_t>(i)].start : -1;
            drawRow(i, env, tick);
        }
    }
    ImGui::EndChild();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("New commands are:"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 16);
    if (ImGui::BeginCombo("##newkind", kindLabel(scriptDef(E.insertDef)).c_str())) {
        for (int k = 0; k < scriptDefCount(); k++) {
            const ScriptCmdDef *o = scriptDef(k);
            if (o->op == 0 || o->op == 255) continue;
            if (ImGui::Selectable(kindLabel(o).c_str(), k == E.insertDef)) E.insertDef = k;
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add at the end") + "###addend").c_str())) E.doc.insert(static_cast<int>(E.doc.rows().size()), E.insertDef);
    ImGui::SameLine();
    ImGui::BeginDisabled(!E.decoded.ok);
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add at the playhead") + "###addplayhead").c_str())) {
        const double head = E.host.playTick ? E.host.playTick() : -1.0;
        TimelineOut o;
        o.addLane = timelineLaneOf(scriptDef(E.insertDef)) >= 0 ? timelineLaneOf(scriptDef(E.insertDef)) : LANE_BODY;
        o.addTick = head >= 0 ? static_cast<int>(head) : E.sel >= 0 && E.sel < static_cast<int>(E.decoded.cmds.size()) ? E.decoded.cmds[static_cast<size_t>(E.sel)].start : 0;
        std::vector<int> starts;
        for (const ScriptCmd &c : E.decoded.cmds) starts.push_back(c.start);
        std::string why;
        int at = -1;
        if (E.doc.insertAtTick(E.insertDef, o.addTick, starts, at, why)) scriptEditorSelectRow(at);
        else {
            E.message = why;
            E.messageOk = false;
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Adds the kind picked here at the player's clock (or at the selected row's tick) without moving the other commands. Double-click a lane of the timeline to add its kind there."));
}
