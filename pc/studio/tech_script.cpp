// A technique's battle script as readable rows; see tech_script.h.
#include "tech_script.h"

#include <cstdio>
#include <cstdlib>

#include "effects_ui.h"
#include "inspector.h"
#include "tech_edit_ui.h"
#include "i18n.h"
#include "imgui.h"
#include "model_doc.h"
#include "tech_script_names.h"
#include "theme.h"
#include "records_model.h"
#include "ui_widgets.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
#include "../shim/script_json.h"
}

namespace {

struct MotionLengths {
    const ModelView *mv;
    int own; // the caster's own model number (0 or 0x10): the only one whose model the Studio has
};

// The ticks motion `motion` of the caster's own model takes until it is done: the game keeps one key per tick (model_view.h modelViewMotion). A motion that loops is never
// done (-1), and a model of the other side is not known.
int motionTicks(void *ud, int model, int motion) {
    const MotionLengths *m = static_cast<const MotionLengths *>(ud);
    if (m->mv == nullptr || model != m->own || motion < 0 || motion >= MV_SLOTS) return -1;
    std::vector<int> frames(4096);
    int loopFrom = -1;
    const int n = modelViewMotion(m->mv, motion, frames.data(), static_cast<int>(frames.size()), &loopFrom);
    return n > 0 && loopFrom < 0 ? n : -1;
}

int effectTicks(void *, int effect) { return effectTicksOf(effect); }

// The game's jump table (move.c): a script's wait for its jump lasts as long as the jump (W37c).
int jumpTicks(void *, int kind) { return battleJumpTicks(kind); }

bool decodeBytes(const unsigned char *bytes, size_t len, const ScriptContext &ctx, TechScript &out) {
    ScriptDecoded d;
    char why[240] = "";
    if (scriptDecode(bytes, len, &ctx, &d, why, sizeof why) != 0) {
        out.why = why;
        return false;
    }
    out.cmds.assign(d.cmd, d.cmd + d.n);
    out.endTick = d.endTick;
    out.total = d.total;
    out.approx = d.approx;
    out.ok = true;
    scriptDecodedFree(&d);
    return true;
}

bool fetch(int fighter, int slot, const ScriptContext &ctx, TechScript &out) {
    out = TechScript();
    out.fighter = fighter;
    out.slot = slot;
    size_t len = 0;
    char why[200] = "";
    unsigned char *bytes = digimonExtEffectsScript(fighter, slot, &len, why, sizeof why);
    if (bytes == nullptr) {
        out.why = why[0] != '\0' ? why : tr("That slot of the effects archive is empty.");
        return false;
    }
    const bool ok = decodeBytes(bytes, len, ctx, out);
    std::free(bytes);
    return ok;
}

} // namespace

bool fighterScriptDecode(int fighter, int slot, const ScriptContext *ctx, TechScript &out) {
    ScriptContext c{};
    if (ctx != nullptr) c = *ctx;
    else {
        c.script = slot;
        c.effect = c.stage = c.sound = SCRIPT_UNKNOWN;
    }
    return fetch(fighter, slot, c, out);
}

namespace {

// The context a technique's script is decoded in: its effect, stage and sound, the lengths of the caster's motions, the sprite effects and the jumps.
ScriptContext techContext(const TechRow &row, bool enemy, MotionLengths &lens) {
    ScriptContext ctx{};
    ctx.script = row.script;
    ctx.enemy = enemy ? 1 : 0;
    ctx.effect = row.effect;
    ctx.stage = row.stage;
    ctx.sound = row.sound;
    ctx.motionTicks = motionTicks;
    ctx.effectTicks = effectTicks; // the sprite effects' lengths (shim/sprite_fx.h) make the script's end wait for them
    ctx.jumpTicks = jumpTicks;
    ctx.ud = &lens;
    return ctx;
}

} // namespace

bool techScriptDecodeBytes(const TechRow &row, bool enemy, const ModelView *motions, const unsigned char *bytes, size_t len, TechScript &out) {
    out = TechScript();
    MotionLengths lens{motions, enemy ? 0x10 : 0};
    const ScriptContext ctx = techContext(row, enemy, lens);
    return decodeBytes(bytes, len, ctx, out);
}

bool techScriptDecode(const TechRow &row, bool enemy, const ModelView *motions, TechScript &out) {
    out = TechScript();
    if (row.script < 0 || row.script >= 18) {
        out.why = tr("The Studio cannot tell this technique's script.");
        return false;
    }
    const int fighter = row.overridden ? row.overFrom : row.effectsFighter, slot = row.overridden ? row.overSlot : row.script;
    MotionLengths lens{motions, enemy ? 0x10 : 0};
    const ScriptContext ctx = techContext(row, enemy, lens);
    if (!row.scriptFile.empty()) { // W37e: the mod's own script of this slot
        const std::string text = recordReadFile(row.scriptFile);
        ScriptRows rows;
        char why[240] = "";
        unsigned char *bytes = nullptr;
        size_t len = 0;
        if (text.empty()) {
            out.why = trf("%s cannot be read.", row.scriptFile.c_str());
            return false;
        }
        if (scriptRowsFromJson(reinterpret_cast<const unsigned char *>(text.data()), text.size(), &rows, why, sizeof why) != 0 || scriptRowsToBytes(&rows, &bytes, &len, why, sizeof why) != 0) {
            scriptRowsFree(&rows);
            out.why = why;
            return false;
        }
        scriptRowsFree(&rows);
        const bool ok = decodeBytes(bytes, len, ctx, out);
        std::free(bytes);
        return ok;
    }
    if (fighter < 0) {
        out.why = tr("No original fighter's effects archive plays this technique.");
        return false;
    }
    return fetch(fighter, slot, ctx, out);
}

namespace {

std::string who(const ScriptCmd &c) {
    if (c.type <= 0) return tr("Own model");
    return c.type <= 3 ? trf("Partner model %d", c.type) : trf("Enemy model %d", c.type - 3);
}

std::string at(const ScriptCmd &c) { return trf("(%d, %d, %d)", c.pos[0], c.pos[1], c.pos[2]); }

std::string modelText(const ScriptCmd &c) {
    const int arg = c.nargs > 2 ? c.args[2] : 0;
    switch (c.sub) {
    case 0:
        if (c.id == 0) return trf("%s: wait for its motion to end", who(c).c_str());
        if (c.id == 1) return trf("%s: idle motion", who(c).c_str());
        return trf("%s: Motion %d (%s)", who(c).c_str(), c.id, motionSlotName(c.id).c_str());
    case 1: return trf("%s: show", who(c).c_str());
    case 2: return trf("%s: hide", who(c).c_str());
    case 3: return c.nargs > 5 && c.args[5] != 0 ? trf("%s: move to %s over %d ticks", who(c).c_str(), at(c).c_str(), c.args[5]) : trf("%s: move to %s", who(c).c_str(), at(c).c_str());
    case 4: return trf("%s: turn to (%d, %d, %d)", who(c).c_str(), c.nargs > 2 ? c.args[2] : 0, c.nargs > 3 ? -c.args[3] : 0, c.nargs > 4 ? -c.args[4] : 0);
    case 5:
        if (c.id == 0) return trf("%s: wait for its jump", who(c).c_str());
        return c.id == 4 && c.nargs > 3 ? trf("%s: jump of kind 4, distance %d", who(c).c_str(), c.args[3]) : trf("%s: jump of kind %d", who(c).c_str(), c.id);
    case 6: return trf("Add the model of fighter %d as model %d", arg, c.model);
    case 7: return c.nargs > 2 && c.args[2] != 0 ? trf("%s: back home over %d ticks", who(c).c_str(), c.args[2]) : trf("%s: back home", who(c).c_str());
    case 8: return c.nargs > 2 && c.args[2] != 0 ? trf("%s: away from home over %d ticks", who(c).c_str(), c.args[2]) : trf("%s: away from home", who(c).c_str());
    case 9: return trf("Remove model %d", c.model);
    default: return trf("Model command %d", c.sub);
    }
}

} // namespace

std::string scriptRowText(const ScriptCmd &c) {
    switch (c.op) {
    case SCRIPT_END: return tr("End");
    case SCRIPT_HITS:
        if (c.sub == 0) return tr("Hit: the target reacts to the last hit");
        if (c.sub == 5) return tr("Hit: the target reacts to the next hit");
        return tr("Hit");
    case SCRIPT_MODEL: return modelText(c);
    case SCRIPT_EFFECT: {
        const std::string own = c.own ? std::string(" ") + tr("(the technique's)") : std::string();
        if (c.sub == 1) return trf("Load sprite effect %d", c.id) + own;
        return trf("Sprite effect %d at %s", c.id, at(c).c_str()) + own;
    }
    case SCRIPT_STAGE:
        if (c.id == -1) return tr("No stage change");
        if (c.sub == 1) return trf("Load stage %d", c.id);
        return c.id == 0 ? tr("Back to the battle's stage") : trf("Stage %d", c.id);
    case SCRIPT_CAMERA: {
        const int time = c.nargs > 0 ? c.args[0] : 0;
        const std::string over = time != 0 ? std::string(" ") + trf("over %d ticks", time) : std::string();
        if (c.sub == 1) return tr("Camera with its own view") + over;
        return trf("Camera shot %d", c.id) + over;
    }
    case SCRIPT_EFFECT_MODEL:
        if (c.sub == 1) return trf("Load effect model %d", c.id);
        return trf("Effect model %d at %s", c.id, at(c).c_str());
    case SCRIPT_FADE: return c.sub == 0 ? trf("Fade the screen out over %d ticks", c.id) : trf("Fade the screen back in over %d ticks", c.id);
    case SCRIPT_NOP8:
    case SCRIPT_NOP9: return tr("Nothing (the game ignores it)");
    case SCRIPT_SOUND: {
        const std::string name = techSoundFileName(c.id);
        return name.empty() ? trf("Sound %d", c.id) : trf("Sound %d (%s)", c.id, name.c_str());
    }
    case SCRIPT_WAIT: return trf("Wait %d", c.id);
    default: return trf("Command %d", c.op);
    }
}

std::string scriptApproxText(int approx) {
    std::string out;
    auto add = [&](int bit, const char *text) {
        if (approx & bit) out += (out.empty() ? "" : "\n") + std::string(text);
    };
    add(SCRIPT_APPROX_MOTION, tr("Waits for a motion whose length the Studio does not know: counted as 0 ticks."));
    add(SCRIPT_APPROX_JUMP, tr("Waits for a jump whose length the Studio does not know: counted as 0 ticks."));
    add(SCRIPT_APPROX_LOAD, tr("The game waits while a file loads here; how long depends on the disc: counted as 0 ticks."));
    add(SCRIPT_APPROX_HIT, tr("The sound depends on the result of the hit: the technique's own is shown."));
    add(SCRIPT_APPROX_UNRESOLVED, tr("Names the technique's own value, which the Studio does not have here."));
    add(SCRIPT_APPROX_TAIL, tr("The game also waits for the effects, jumps and reactions of the target that are still playing."));
    add(SCRIPT_APPROX_STAGE, tr("A stage that resolves to none while the command has fade times: the game would read them as commands."));
    return out;
}

std::string scriptRowNote(const ScriptCmd &c) {
    std::string words = trf("Words %d to %d:", c.word, c.word + c.words - 1) + " " + std::to_string(c.op);
    for (int i = 0; i < c.nargs; i++) words += " " + std::to_string(c.args[i]);
    const std::string approx = scriptApproxText(c.approx);
    return approx.empty() ? words : words + "\n\n" + approx;
}

std::string scriptLengthText(int ticks) {
    char sec[32];
    std::snprintf(sec, sizeof sec, "%.1f", ticks / 60.0);
    return trf("%d ticks (%s s)", ticks, sec);
}

// A click on a row of a script: when the script is the one the editor has open the row is selected there (editable in the Inspector), else the Inspector shows its words
// (read-only: an original's script is not edited, the Digimon's own copy is).
static void selectRow(const ScriptCmd &c, int index, bool inEditor) {
    if (inEditor) {
        scriptEditorSelectRow(index);
        return;
    }
    inspectorSetSelection(trf("Script row %d", index + 1), [c]() {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Read-only: this is an original script. Copy it into the Digimon to edit it."));
        ImGui::TextWrapped("%s", scriptRowText(c).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", trf("runs at tick %d", c.start).c_str());
        if (c.ticks > 0) ImGui::TextColored(themeTextMuted(), "%s", trf("waits %d ticks", c.ticks).c_str());
        const std::string note = scriptRowNote(c);
        if (!note.empty()) ImGui::TextWrapped("%s", note.c_str());
    });
}

void drawTechScript(const char *id, const TechScript &s, bool inEditor) {
    static int selectedRow = -1; // the row last clicked in any list (the Inspector shows one at a time)
    ImGui::PushID(id);
    if (!s.ok) {
        ImGui::TextColored(themeWarn(), "%s", s.why.c_str());
        ImGui::PopID();
        return;
    }
    if (ImGui::BeginTable("##script", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn(tr("Tick"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 3.5f);
        ImGui::TableSetupColumn(tr("Command"), ImGuiTableColumnFlags_WidthStretch);
        int row = 0;
        for (const ScriptCmd &c : s.cmds) {
            ImGui::PushID(row++);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(themeTextMuted(), "%d", c.start);
            ImGui::TableNextColumn();
            const int index = row - 1;
            if (ImGui::Selectable((scriptRowText(c) + "###row").c_str(), selectedRow == index)) { // a click selects the row: its words are in the Inspector
                if (c.op == SCRIPT_EFFECT && !inEditor) effectsViewerOpen(c.id); // W37b: a sprite effect shows in the Effects panel (its info in the Inspector)
                else selectRow(c, index, inEditor);
                selectedRow = index;
            }
            if (ImGui::IsItemHovered()) uiTooltipText(((c.op == SCRIPT_EFFECT ? effectName(c.id) + "\n" + tr("Click to see this effect play in the Effects panel.") + "\n\n" : std::string()) + scriptRowNote(c)).c_str());
            if (c.approx != 0) {
                ImGui::SameLine();
                ImGui::TextColored(themeWarn(), "~");
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextColored(themeTextMuted(), "%s", trf("Length: %s", scriptLengthText(s.total).c_str()).c_str());
    if (s.approx != 0) {
        ImGui::SameLine();
        ImGui::TextColored(themeWarn(), "%s", tr("(approximate)"));
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Rows marked ~ wait for something the game decides while it plays (a motion's or a jump's length, a file that loads, the target's reaction). Hover a row to see which."));
    }
    ImGui::PopID();
}
