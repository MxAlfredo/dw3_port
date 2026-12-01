// The Inspector's behaviour sections; see behaviour_ui.h.
#include "behaviour_ui.h"
#include "emotes.h"
#include "usage.h"
#include "catalogue.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "behaviour.h"
#include "edit_commands.h"
#include "flags_panel.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "mod_texts.h"
#include "pickers.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"
#include "i18n.h"

extern "C" {
#include "../core/stage_codes.h"
#include "../core/stage_vocab.h"
#include "../shim/mods.h"
}

namespace {

// The dialog: opened by behaviourOpenDialog, drawn by drawBehaviourDialog. `gPage` is -1 for "Appears when" or the index of a talk.
bool gDlgRequest = false;
int gDlgRequestPage = -1;
bool gDlgOpen = false;
int gPage = -1;
int gTab = 0;                // the tab of a talk page that is shown (Text, Conditions, Actions); kept when another page is picked
bool gTabForce = false;      // the frame after another page was picked: select gTab again
int gDepth = 0;              // the undo depth when the dialog opened ("Discard changes" goes back to it)
ItemRef gDlgItem;


// The text of a field kept while it is typed in; true in the frame it is left after a change.
bool textEdit(const char *label, const std::string &current, std::string &out, float width, float height = 0.0f) {
    static std::map<ImGuiID, std::vector<char>> buffers;
    ImGuiID id = ImGui::GetID(label);
    std::vector<char> &buf = buffers[id];
    size_t cap = height > 0.0f ? 8192 : 256;
    if (buf.size() != cap) buf.assign(cap, '\0');
    if (ImGui::GetCurrentContext()->ActiveId != id) std::snprintf(buf.data(), buf.size(), "%s", current.c_str());
    ImGui::SetNextItemWidth(width);
    if (height > 0.0f) ImGui::InputTextMultiline(label, buf.data(), buf.size(), ImVec2(width, height), ImGuiInputTextFlags_WordWrap); // wrapped on screen only: no line break is added to the text
    else ImGui::InputText(label, buf.data(), buf.size());
    if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
    out = buf.data();
    return true;
}

bool intEdit(const char *label, int &value, int lo, int hi) {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::InputInt(label, &value, 0, 0);
    bool done = ImGui::IsItemDeactivatedAfterEdit();
    if (done) value = std::max(lo, std::min(hi, value));
    return done;
}

std::string lowerText(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "steps 14 to 38", and when the steps have names, what they are.
std::string rangeText(const ProgressRange &r) {
    std::string out = trf("steps %d to %d", r.min, r.max);
    const std::string a = usageStepTitle(r.min, false), b = usageStepTitle(r.max, false);
    if (!a.empty() && !b.empty()) out += " (" + trf("from %s to %s", a.c_str(), b.c_str()) + ")";
    return out;
}

// A button with the current name that opens a searchable list; true in the frame one is chosen.
// `allowRaw`: a typed text that is no entry of the list is offered as "Use <text>", so a value the list does not know (a number, 0x94) is still accepted.
bool refPicker(const char *id, const std::vector<RefEntry> &entries, const std::string &current, std::string &chosen, const char *emptyLabel = nullptr, float width = 0.0f, bool allowRaw = false) {
    std::string label = current.empty() ? (emptyLabel != nullptr ? emptyLabel : tr("(none)")) : current;
    for (const RefEntry &e : entries)
        if (e.key == current) {
            label = e.title.empty() ? e.key : e.detail.empty() ? e.title + "  " + e.key : e.title; // an entry with a detail line keeps its raw key for the tooltip and the search
            break;
        }
    std::string popup = std::string("##pick") + id;
    if (ImGui::Button((label + "###" + id).c_str(), ImVec2(width, 0.0f))) ImGui::OpenPopup(popup.c_str());
    if (!current.empty() && ImGui::IsItemHovered())
        for (const RefEntry &e : entries)
            if (e.key == current && !e.tip.empty()) {
                uiTooltipText(e.tip.c_str());
                break;
            }
    bool picked = false;
    if (ImGui::BeginPopup(popup.c_str())) {
        static char search[64] = "";
        if (ImGui::IsWindowAppearing()) {
            search[0] = '\0';
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputTextWithHint("##search", tr("search"), search, sizeof search);
        std::string q = lowerText(search);
        ImGui::BeginChild("##list", ImVec2(ImGui::GetFontSize() * (entries.empty() || (entries[0].group.empty() && entries[0].detail.empty()) ? 24 : 38), ImGui::GetFontSize() * 16));
        int shown = 0;
        std::string lastGroup, lastSub;
        if (allowRaw && search[0] != '\0') {
            bool known = false;
            for (const RefEntry &e : entries) known = known || e.key == search;
            if (!known && ImGui::Selectable(trf("Use \"%s\"", search).c_str())) {
                chosen = search;
                picked = true;
                ImGui::CloseCurrentPopup();
            }
        }
        for (const RefEntry &e : entries) {
            if (!q.empty() && e.search.find(q) == std::string::npos) continue;
            if (++shown > 300) {
                ImGui::TextDisabled("%s", tr("... type more to narrow the list"));
                break;
            }
            if (!e.group.empty() && e.group != lastGroup) { // a chapter header (the story's areas)
                ImGui::SeparatorText(e.group.c_str());
                lastGroup = e.group;
                lastSub.clear();
            }
            if (!e.subgroup.empty() && e.subgroup != lastSub) { // the milestone the entries below belong to
                const ImVec4 muted = themeTextMuted();
                uiTextEllipsis(e.subgroup.c_str(), &muted);
                lastSub = e.subgroup;
            }
            if (!e.detail.empty()) { // a short title with a dim line under it; the raw key is in the tooltip and the search
                if (uiTwoLineRow((std::string("##") + e.key).c_str(), nullptr, nullptr, e.title, e.detail, e.key == current, e.tip.empty() ? e.key + "\n" + e.title : e.tip)) {
                    chosen = e.key;
                    picked = true;
                    ImGui::CloseCurrentPopup();
                }
                continue;
            }
            std::string row = e.title.empty() ? e.key : e.title + "   " + e.key;
            if (ImGui::Selectable((row + "##" + e.key).c_str(), e.key == current)) {
                chosen = e.key;
                picked = true;
                ImGui::CloseCurrentPopup();
            }
        }
        if (entries.empty()) ImGui::TextDisabled("%s", tr("The game's data is not exported: type a name in the JSON instead."));
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    return picked;
}

// A mod flag or counter: a combo with the names the mod's stages use, and a way to make a new one.
bool flagCombo(StageView &v, const char *id, const std::string &current, bool counter, std::string &chosen, const char *emptyLabel = nullptr, float width = 0.0f) {
    bool picked = false;
    ImGui::SetNextItemWidth(width > 0.0f ? width : ImGui::GetFontSize() * 15);
    std::string shown = current.empty() ? (emptyLabel != nullptr ? emptyLabel : tr("(none)")) : current;
    if (ImGui::BeginCombo(id, shown.c_str())) {
        for (const std::string &n : flagNames(v, counter)) {
            if (ImGui::Selectable(n.c_str(), n == current) && n != current) {
                chosen = n;
                picked = true;
            }
        }
        ImGui::Separator();
        static char nameBuf[64] = "";
        static std::string error;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11);
        ImGui::InputTextWithHint("##newname", tr("new name"), nameBuf, sizeof nameBuf);
        ImGui::SameLine();
        if (ImGui::Button(trId("+ new"))) {
            if (flagReserve(v, nameBuf, counter, error)) {
                chosen = v.mod + ":" + nameBuf;
                picked = true;
                nameBuf[0] = '\0';
                error.clear();
            }
        }
        if (!error.empty()) ImGui::TextColored(themeError(), "%s", error.c_str());
        ImGui::EndCombo();
    }
    return picked;
}

std::string argText(const Arg &a) { return a.num ? std::to_string(static_cast<long>(a.n)) : a.s; }

void setArgText(Arg &a, const std::string &text, bool allowNumber) {
    bool digits = allowNumber && !text.empty() && text.find_first_not_of("0123456789") == std::string::npos;
    a.num = digits;
    a.n = digits ? std::atof(text.c_str()) : 0;
    a.s = digits ? "" : text;
}

// The stages a warp can go to, as a list to search: the originals with their titles ("330  Central Park") and the enabled mods' stages ("<mod>:<name>").
const std::vector<RefEntry> &stageEntries(const StageBrowser *browser) {
    static std::vector<RefEntry> list;
    static size_t signature = static_cast<size_t>(-1);
    size_t now = browser == nullptr ? 0 : browser->originals.size();
    if (browser != nullptr)
        for (const std::vector<std::string> &m : browser->stagesOfMod) now = now * 31 + m.size();
    if (now == signature) return list;
    signature = now;
    list.clear();
    if (browser == nullptr) return list;
    for (const OriginalStage &o : browser->originals) {
        if (!isOriginalStageName(o.name.c_str()) || o.name.size() < 2) continue;
        RefEntry e;
        e.key = std::to_string(std::atoi(o.name.c_str() + 1));
        e.title = o.title;
        e.search = lowerText(e.key + " " + o.title);
        list.push_back(std::move(e));
    }
    for (int i = 0; i < modsReportCount() && i < static_cast<int>(browser->stagesOfMod.size()); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        for (const std::string &name : browser->stagesOfMod[i]) {
            RefEntry e;
            e.key = std::string(r->name) + ":" + name;
            e.search = lowerText(e.key);
            list.push_back(std::move(e));
        }
    }
    return list;
}

// The stage a warp goes to: a search over the originals (by number or place name) and the enabled mods' stages; a typed number is accepted too.
bool stageArg(StageView &v, const StageBrowser *browser, Arg &a) {
    std::string chosen;
    (void)v;
    if (!refPicker("stage", stageEntries(browser), argText(a), chosen, nullptr, ImGui::GetFontSize() * 15, true)) return false;
    setArgText(a, chosen, true);
    return true;
}

// "+ new": makes a special condition of the stage's mod (tables/special_conditions.json) from a sentence, so nobody has to know primitives and ops.
struct NewSpecial {
    char name[64] = "";
    int kind = 0;       // index in kSpecialKinds
    int levelSum = 45;  // the party's level sum
    int partner = 0;    // a partner of the game, 0-7
    int range = 0;      // index in the story windows
    std::string error;
    bool opened = false;
};
NewSpecial gNewSpecial;

const struct SpecialKind { const char *label; int primitive, op; } kSpecialKinds[] = {
    {TR_NOOP("the party's levels add up to ... or more"), 1, 5},
    {TR_NOOP("a partner is unlocked"), 1, 1},
    {TR_NOOP("a partner is locked"), 1, 6},
    {TR_NOOP("the story is inside a window"), 3, 0},
};


// The button and its popup. True in the frame a condition was made: `chosen` is its "<mod>:<name>".
bool newSpecialButton(const StageView &v, std::string &chosen) {
    bool made = false;
    ImGui::BeginDisabled(v.readOnly || v.mod.empty());
    if (ImGui::SmallButton(trId("+ new"))) {
        gNewSpecial = NewSpecial();
        ImGui::OpenPopup("##newspecial");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Makes a new special condition in this mod (tables/special_conditions.json) from a sentence, and picks it."));
    if (ImGui::BeginPopup("##newspecial")) {
        NewSpecial &f = gNewSpecial;
        ImGui::TextUnformatted(tr("New special condition"));
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
        ImGui::InputTextWithHint("##name", tr("name (a-z, 0-9, - and _)"), f.name, sizeof f.name);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22);
        if (ImGui::BeginCombo("##kind", tr(kSpecialKinds[f.kind].label))) {
            for (int i = 0; i < 4; i++)
                if (ImGui::Selectable(tr(kSpecialKinds[i].label), f.kind == i)) f.kind = i;
            ImGui::EndCombo();
        }
        const std::vector<ProgressRange> ranges = progressRangeList();
        if (f.kind == 0) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
            ImGui::InputInt(tr("level sum"), &f.levelSum, 0, 0);
            f.levelSum = std::max(30, std::min(1500, f.levelSum));
            ImGui::SameLine();
            uiHelpMarker(trf("The game counts in steps of 15 from 30: this means %d.", ((f.levelSum - 30 + 14) / 15) * 15 + 30).c_str());
        } else if (f.kind == 1 || f.kind == 2) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
            if (ImGui::BeginCombo("##partner", gamePartnerName(f.partner))) {
                for (int i = 0; i < 8; i++)
                    if (ImGui::Selectable(gamePartnerName(i), f.partner == i)) f.partner = i;
                ImGui::EndCombo();
            }
        } else if (ranges.empty()) {
            ImGui::TextDisabled("%s", tr("The game's data is not exported: no story windows to choose."));
        } else {
            f.range = std::min(f.range, static_cast<int>(ranges.size()) - 1);
            const ProgressRange &r = ranges[static_cast<size_t>(f.range)];
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 30);
            if (ImGui::BeginCombo("##range", rangeText(r).c_str())) {
                for (size_t i = 0; i < ranges.size(); i++)
                    if (ImGui::Selectable(rangeText(ranges[i]).c_str(), static_cast<int>(i) == f.range)) f.range = static_cast<int>(i);
                ImGui::EndCombo();
            }
        }
        if (ImGui::Button(trId("Create"))) {
            std::string arg = f.kind == 0 ? std::to_string((f.levelSum - 30 + 14) / 15) : f.kind == 3 && !ranges.empty() ? std::to_string(ranges[static_cast<size_t>(f.range)].row) : std::to_string(f.partner);
            std::string key, why;
            if (f.kind == 3 && ranges.empty()) f.error = tr("no story window to use");
            else if (addModSpecial(v.mod, f.name, kSpecialKinds[f.kind].primitive, kSpecialKinds[f.kind].op, arg, key, why)) {
                chosen = key;
                made = true;
                ImGui::CloseCurrentPopup();
            } else {
                f.error = why;
            }
        }
        if (!f.error.empty()) ImGui::TextColored(themeError(), "%s", f.error.c_str());
        ImGui::EndPopup();
    }
    return made;
}

enum class RowOp { None, Changed, Remove, Up, Down };

// The one-line help of every row kind (core/stage_vocab.c): listed here so the check reads them; shown with helpWord().
const char *const kHelpTexts[] = {
    TR_NOOP("a balloon over a character: style 0 is the red exclamation mark, 1 the scribble, 2-10 the other pictures of the balloon sheet and from 11 the emotes of a mod by name"),
    TR_NOOP("a command of the field: stop the partners, show or hide a group of objects, shake the camera, search the event spot or play a sound of the game's sound test"),
    TR_NOOP("a command that one original stage owns: only that stage understands it"),
    TR_NOOP("move the lift of the stage up or down"),
    TR_NOOP("a character walks to a point, then faces a direction"),
    TR_NOOP("a code this table has no name for (kept as it is)"),
    TR_NOOP("a text box says a line"),
    TR_NOOP("after the line, ask Yes/No; the counter becomes 1 (yes) or 2 (no)"),
    TR_NOOP("close a balloon: it pops shut"),
    TR_NOOP("give (1) or take away (0) the card"),
    TR_NOOP("give (1) or take away (0) the item"),
    TR_NOOP("go to the training screen"),
    TR_NOOP("leave for another stage"),
    TR_NOOP("leave the field at a point (ends the event)"),
    TR_NOOP("make the mod counter this number"),
    TR_NOOP("make the stage's actors again in place (no stage load): the ones whose conditions now hold appear, the others go"),
    TR_NOOP("open the Digi-Lab"),
    TR_NOOP("open the card shop"),
    TR_NOOP("open the inn"),
    TR_NOOP("open the item shop"),
    TR_NOOP("open the naming screen"),
    TR_NOOP("play a shared sound"),
    TR_NOOP("put a character at a point of the map"),
    TR_NOOP("run an event of the stage"),
    TR_NOOP("run one of the game's script commands (ids 800 and up)"),
    TR_NOOP("run the special action (the game's own row of SPECIAL_CONDITIONS)"),
    TR_NOOP("set (1) or clear (0) the game's flag"),
    TR_NOOP("set (1) or clear (0) the mod flag"),
    TR_NOOP("set a character's animation set and facing"),
    TR_NOOP("set the story progress"),
    TR_NOOP("start a card game"),
    TR_NOOP("start a field battle"),
    TR_NOOP("start the game's event battle"),
    TR_NOOP("start the listed event of the stage"),
    TR_NOOP("the camera follows a character (snap 1: at once)"),
    TR_NOOP("the camera points at a spot (snap 1: at once)"),
    TR_NOOP("the flash of the icon that follows the player"),
    TR_NOOP("the game's flag is set (1) or clear (0)"),
    TR_NOOP("the mod counter compares to the number"),
    TR_NOOP("the mod flag is set (1) or clear (0)"),
    TR_NOOP("the party's total reaches (1) or does not reach (0) the threshold row"),
    TR_NOOP("the player arrived from this place (warp)"),
    TR_NOOP("the player gets money"),
    TR_NOOP("the player has (1) or lacks (0) the card"),
    TR_NOOP("the player has (1) or lacks (0) the item"),
    TR_NOOP("the player pays money"),
    TR_NOOP("the special condition holds (1) or does not (0)"),
    TR_NOOP("the story progress is (1) or is not (0) this number"),
    TR_NOOP("the warp's argument is this number"),
    TR_NOOP("wait some frames (60 a second)"),
    TR_NOOP("wait until the character gets to its goal"),
    TR_NOOP("wait until the character's animation ends"),
    TR_NOOP("wait until the text box closes"),
    nullptr,
};

const char *helpWord(const char *english) {
    (void)kHelpTexts;
    return english == nullptr ? nullptr : tr(english);
}

// The Studio's word for a row kind and for an argument in the UI's language. The vocabulary's names ("balloon-close", "follow") are what the stage file writes: the file keeps them,
// only what the modder reads changes (World Editor S6).
const char *kindWord(const char *name) {
    if (!std::strcmp(name, "flag")) return tr("flag");
    if (!std::strcmp(name, "mod-flag")) return tr("mod-flag");
    if (!std::strcmp(name, "mod-var")) return tr("mod-var");
    if (!std::strcmp(name, "set-var")) return tr("set-var");
    if (!std::strcmp(name, "ask")) return tr("ask");
    if (!std::strcmp(name, "item")) return tr("item");
    if (!std::strcmp(name, "card")) return tr("card");
    if (!std::strcmp(name, "special")) return tr("special");
    if (!std::strcmp(name, "progress")) return tr("progress");
    if (!std::strcmp(name, "party-stat")) return tr("party-stat");
    if (!std::strcmp(name, "place")) return tr("place");
    if (!std::strcmp(name, "place-arg")) return tr("place-arg");
    if (!std::strcmp(name, "event-battle")) return tr("event-battle");
    if (!std::strcmp(name, "start-event")) return tr("start-event");
    if (!std::strcmp(name, "training")) return tr("training");
    if (!std::strcmp(name, "card-battle")) return tr("card-battle");
    if (!std::strcmp(name, "shop")) return tr("shop");
    if (!std::strcmp(name, "card-shop")) return tr("card-shop");
    if (!std::strcmp(name, "inn")) return tr("inn");
    if (!std::strcmp(name, "lab")) return tr("lab");
    if (!std::strcmp(name, "naming")) return tr("naming");
    if (!std::strcmp(name, "give-money")) return tr("give-money");
    if (!std::strcmp(name, "take-money")) return tr("take-money");
    if (!std::strcmp(name, "set-progress")) return tr("set-progress");
    if (!std::strcmp(name, "warp")) return tr("warp");
    if (!std::strcmp(name, "sound")) return tr("sound");
    if (!std::strcmp(name, "start-battle")) return tr("start-battle");
    if (!std::strcmp(name, "run-event")) return tr("run-event");
    if (!std::strcmp(name, "refresh-actors")) return tr("refresh-actors");
    if (!std::strcmp(name, "raw")) return tr("raw");
    if (!std::strcmp(name, "pose")) return tr("pose");
    if (!std::strcmp(name, "command")) return tr("command");
    if (!std::strcmp(name, "balloon")) return tr("balloon");
    if (!std::strcmp(name, "balloon-close")) return tr("balloon-close");
    if (!std::strcmp(name, "item-signal")) return tr("item-signal");
    if (!std::strcmp(name, "field-command")) return tr("field-command");
    if (!std::strcmp(name, "lift")) return tr("lift");
    if (!std::strcmp(name, "stage-command")) return tr("stage-command");
    if (!std::strcmp(name, "walk")) return tr("walk");
    if (!std::strcmp(name, "talk")) return tr("talk");
    if (!std::strcmp(name, "wait")) return tr("wait");
    if (!std::strcmp(name, "wait-box")) return tr("wait-box");
    if (!std::strcmp(name, "wait-walk")) return tr("wait-walk");
    if (!std::strcmp(name, "wait-anim")) return tr("wait-anim");
    if (!std::strcmp(name, "leave")) return tr("leave");
    if (!std::strcmp(name, "follow")) return tr("follow");
    if (!std::strcmp(name, "look-at")) return tr("look-at");
    return name;
}

const char *argWord(const char *label) {
    if (!std::strcmp(label, "answer counter")) return tr("answer counter");
    if (!std::strcmp(label, "argument")) return tr("argument");
    if (!std::strcmp(label, "balloon")) return tr("balloon");
    if (!std::strcmp(label, "battle")) return tr("battle");
    if (!std::strcmp(label, "box")) return tr("box");
    if (!std::strcmp(label, "card")) return tr("card");
    if (!std::strcmp(label, "character")) return tr("character");
    if (!std::strcmp(label, "code")) return tr("code");
    if (!std::strcmp(label, "command")) return tr("command");
    if (!std::strcmp(label, "command id")) return tr("command id");
    if (!std::strcmp(label, "counter")) return tr("counter");
    if (!std::strcmp(label, "dir")) return tr("dir");
    if (!std::strcmp(label, "direction")) return tr("direction");
    if (!std::strcmp(label, "encounter")) return tr("encounter");
    if (!std::strcmp(label, "event")) return tr("event");
    if (!std::strcmp(label, "flag")) return tr("flag");
    if (!std::strcmp(label, "frames")) return tr("frames");
    if (!std::strcmp(label, "holds")) return tr("holds");
    if (!std::strcmp(label, "inn")) return tr("inn");
    if (!std::strcmp(label, "is")) return tr("is");
    if (!std::strcmp(label, "item")) return tr("item");
    if (!std::strcmp(label, "kind")) return tr("kind");
    if (!std::strcmp(label, "mode")) return tr("mode");
    if (!std::strcmp(label, "number")) return tr("number");
    if (!std::strcmp(label, "place")) return tr("place");
    if (!std::strcmp(label, "progress")) return tr("progress");
    if (!std::strcmp(label, "set")) return tr("set");
    if (!std::strcmp(label, "shop")) return tr("shop");
    if (!std::strcmp(label, "signal")) return tr("signal");
    if (!std::strcmp(label, "snap")) return tr("snap");
    if (!std::strcmp(label, "sound")) return tr("sound");
    if (!std::strcmp(label, "special")) return tr("special");
    if (!std::strcmp(label, "stage")) return tr("stage");
    if (!std::strcmp(label, "style")) return tr("style");
    if (!std::strcmp(label, "text")) return tr("text");
    if (!std::strcmp(label, "threshold row")) return tr("threshold row");
    if (!std::strcmp(label, "training")) return tr("training");
    if (!std::strcmp(label, "value")) return tr("value");
    if (!std::strcmp(label, "x")) return tr("x");
    if (!std::strcmp(label, "y")) return tr("y");
    if (!std::strcmp(label, "fight stage")) return tr("fight stage");
    if (!std::strcmp(label, "field command")) return tr("field command");
    if (!std::strcmp(label, "music")) return tr("music");
    return label;
}

// A character as a picker shows it: its name, else the player look it is, else its number and the sprite that shows it (never "unnamed" alone).
std::string characterTitle(const CharacterEntry &c) {
    if (!c.name.empty()) return c.name;
    if (playerLookName(c.id) != nullptr) return playerLookName(c.id);
    return c.folder.empty() ? trf("character %d", c.id) : trf("character %d (sprite %s)", c.id, c.folder.c_str());
}

// The game's shared sounds (stage_codes.c) by name in the UI language; a name the table does not know is shown as it is.
const char *soundWord(const char *name) {
    static const struct {
        const char *key, *label;
    } words[] = {{"select", TR_NOOP("Select")},          {"cancel", TR_NOOP("Cancel")},         {"cursor", TR_NOOP("Cursor")},          {"menu-open", TR_NOOP("Menu opens")},
                 {"menu-close", TR_NOOP("Menu closes")}, {"menu-move", TR_NOOP("Menu move")},   {"menu-confirm", TR_NOOP("Menu confirm")}, {"count", TR_NOOP("Counting")},
                 {"recovery", TR_NOOP("Recovery")},      {"teleport", TR_NOOP("Teleport")},     {"win-jingle", TR_NOOP("Victory jingle")}, {"inn-jingle", TR_NOOP("Inn jingle")}};
    for (const auto &w : words)
        if (std::strcmp(w.key, name) == 0) return tr(w.label);
    return name;
}

// One argument of a row. `slot` is its index in row.a (1 and up). True when the row changed in a way to commit.
bool drawArg(StageView &v, const StageBrowser *browser, Row &row, int slot, const ScvArg &def, int use) {
    Arg &a = row.a[static_cast<size_t>(slot)];
    ImGui::TextDisabled("%s", argWord(def.label));
    ImGui::SameLine();
    bool changed = false;
    switch (def.kind) {
    case SCV_NUMBER: {
        if (!a.num) { ImGui::TextColored(themeWarn(), "%s", a.s.c_str()); break; }
        const bool arena = std::strcmp(def.label, "fight stage") == 0, music = std::strcmp(def.label, "music") == 0, progress = std::strcmp(def.label, "progress") == 0;
        if (arena || music || progress) { // a battle's scene and music, or a story step: the ones the original stages use, by where; a raw number is accepted too
            std::string chosen;
            const UsageCatalogue &u = usageCatalogue(browser);
            if (refPicker(progress ? "progress" : arena ? "arena" : "music", progress ? u.progress : arena ? u.arenas : u.music, std::to_string(static_cast<long>(a.n)), chosen, nullptr, ImGui::GetFontSize() * 16, true)) {
                char *end = nullptr;
                const long n = std::strtol(chosen.c_str(), &end, 0);
                if (end != chosen.c_str() && *end == '\0' && n >= def.lo && n <= def.hi && static_cast<double>(n) != a.n) { a.n = static_cast<double>(n); changed = true; }
            }
            break;
        }
        if (use == SCV_SCRIPT && std::strcmp(def.label, "character") == 0) { // the actor a command acts on is found by its character number (script.c FIELDSTG_findActor)
            static std::vector<RefEntry> everyone;
            static size_t everyoneFor = 0;
            const Catalogue &cat = catalogue();
            if (everyoneFor != cat.characters.size() + 1) {
                everyone.clear();
                for (const CharacterEntry &c : cat.characters) {
                    if (c.id < 0) continue;
                    RefEntry e;
                    e.key = std::to_string(c.id);
                    e.title = characterTitle(c);
                    e.search = lowerText(e.key + " " + e.title);
                    everyone.push_back(std::move(e));
                }
                everyoneFor = cat.characters.size() + 1;
            }
            std::vector<RefEntry> list; // the stage's own actors first: they are who a script usually moves
            for (int i = 0; i < v.stage.actors.n; i++) {
                const ExtJson *ch = extJsonGet(&v.stage.actors.v[i].rest, "character");
                if (ch == nullptr || ch->t != 0 || v.stage.actors.v[i].id == nullptr) continue;
                RefEntry e;
                e.key = std::to_string(static_cast<int>(ch->num));
                std::string name = itemName(v, ItemRef{ItemKind::Actor, i}, false);
                if (name.empty()) // never the actor's id alone: who it is by its character (the catalogue), then where it is
                    for (const CharacterEntry &c : cat.characters)
                        if (c.id == static_cast<int>(ch->num)) name = characterTitle(c);
                e.title = (name.empty() ? trf("character %d", static_cast<int>(ch->num)) : name) + " (" + v.stage.actors.v[i].id + ")";
                e.search = lowerText(e.key + " " + e.title);
                list.push_back(std::move(e));
            }
            list.insert(list.end(), everyone.begin(), everyone.end());
            std::string chosen;
            if (refPicker("scriptchar", list, std::to_string(static_cast<long>(a.n)), chosen, nullptr, ImGui::GetFontSize() * 14, true)) {
                char *end = nullptr;
                const long n = std::strtol(chosen.c_str(), &end, 0);
                if (end != chosen.c_str() && *end == '\0' && n >= def.lo && n <= def.hi && static_cast<double>(n) != a.n) { a.n = static_cast<double>(n); changed = true; }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The character of the actor the command acts on: one of this stage's actors, or any character number"));
            break;
        }
        int n = static_cast<int>(a.n);
        if (intEdit("##n", n, static_cast<int>(def.lo), static_cast<int>(def.hi)) && n != static_cast<int>(a.n)) { a.n = n; changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("%ld to %ld"), def.lo, def.hi);
        break;
    }
    case SCV_BOOL: {
        if (!a.num) { ImGui::TextColored(themeWarn(), "%s", a.s.c_str()); break; }
        int n = a.n != 0 ? 1 : 0;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
        const char *no = use == SCV_CONDITION ? tr("0  does not hold") : tr("0  clear / take");
        const char *yes = use == SCV_CONDITION ? tr("1  holds") : tr("1  set / give");
        if (ImGui::BeginCombo("##b", n ? yes : no)) {
            if (ImGui::Selectable(yes, n == 1) && n != 1) { a.n = 1; changed = true; }
            if (ImGui::Selectable(no, n == 0) && n != 0) { a.n = 0; changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case SCV_FLAG: {
        std::string chosen; // every flag the original stages use, with who sets and who reads it; a flag typed as "GG:II" is accepted too (the game has no others to add)
        if (refPicker("flag", usageCatalogue(browser).flags, argText(a), chosen, nullptr, ImGui::GetFontSize() * 16, true)) { setArgText(a, chosen, false); changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The game's own flag: pick one the original stages use (search by what it marks or by who sets it). The game has no others to add; for your own, use a mod flag."));
        break;
    }
    case SCV_ITEM:
    case SCV_CARD: {
        std::string chosen;
        const std::vector<RefEntry> &list = def.kind == SCV_ITEM ? itemEntries() : cardEntries();
        if (refPicker(def.kind == SCV_ITEM ? "item" : "card", list, argText(a), chosen)) { setArgText(a, chosen, false); changed = true; }
        break;
    }
    case SCV_SPECIAL: {
        std::string chosen;
        // one written form: a number typed or found in an old file is looked up as the "0x13" the pickers and the stage files write
        if (refPicker("special", specialEntries(), specialKey(argText(a)), chosen, nullptr, ImGui::GetFontSize() * 14, true)) { setArgText(a, specialKey(chosen), false); changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("A condition or action of the game (search by what it does) or one of your mod's"));
        ImGui::SameLine();
        if (newSpecialButton(v, chosen)) { setArgText(a, chosen, false); changed = true; }
        std::string meaning = specialMeaning(specialKey(argText(a)));
        if (!meaning.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", meaning.c_str());
        }
        break;
    }
    case SCV_MODNAME: {
        bool counter = row.kind() != "mod-flag";
        std::string chosen;
        if (flagCombo(v, "##modname", a.s, counter, chosen)) { setArgText(a, chosen, false); changed = true; }
        break;
    }
    case SCV_COMPARE: {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
        if (ImGui::BeginCombo("##cmp", a.s.c_str())) {
            for (int i = 0; i < SC_CMP_COUNT; i++)
                if (ImGui::Selectable(scCmpName(i), a.s == scCmpName(i)) && a.s != scCmpName(i)) { a.s = scCmpName(i); changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case SCV_STAGE: changed = stageArg(v, browser, a); break;
    case SCV_ENCOUNTER: {
        std::string chosen;
        if (drawEncounterField(argText(a), v.mod, chosen) && !chosen.empty() && chosen != argText(a)) { setArgText(a, chosen, true); changed = true; }
        break;
    }
    case SCV_SOUND: {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
        if (ImGui::BeginCombo("##snd", soundWord(a.s.c_str()))) {
            for (int i = 0; i < SC_SOUND_COUNT; i++)
                if (ImGui::Selectable(soundWord(scSoundName(i)), a.s == scSoundName(i)) && a.s != scSoundName(i)) { a.s = scSoundName(i); a.num = false; changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case SCV_EVENT: { // the events of this stage by id; a number of the game's own events is accepted too
        std::vector<RefEntry> events;
        for (int i = 0; i < v.stage.events.n; i++) {
            if (v.stage.events.v[i].id == nullptr) continue;
            RefEntry e;
            e.key = v.stage.events.v[i].id;
            const std::string name = itemName(v, ItemRef{ItemKind::Event, i});
            e.title = name.empty() ? trf("event %d of this stage", i + 1) : name;
            e.search = lowerText(e.key + " " + e.title);
            events.push_back(std::move(e));
        }
        std::string chosen;
        if (refPicker("event", events, argText(a), chosen, nullptr, ImGui::GetFontSize() * 11, true)) { setArgText(a, chosen, true); changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("An event of this stage (search by id), or the number of one of the game's own events"));
        break;
    }
    case SCV_DUEL: {
        std::string chosen; // the duels the original stages start, with the opponent; "opponent:variant" typed is accepted too
        if (refPicker("duel", usageCatalogue(browser).duels, argText(a), chosen, nullptr, ImGui::GetFontSize() * 16, true)) { setArgText(a, chosen, false); changed = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("A card duel the original stages start (search by opponent or stage)."));
        break;
    }
    case SCV_CHOICE: { // a preset's style, signal or balloon: each value by its name (emotes.cpp)
        if (!a.num) { ImGui::TextColored(themeWarn(), "%s", a.s.c_str()); break; }
        const long now = static_cast<long>(a.n);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * (std::strcmp(def.label, "signal") == 0 ? 17 : std::strcmp(def.label, "style") == 0 ? 20 : std::strcmp(def.label, "field command") == 0 ? 24 : std::strcmp(def.label, "direction") == 0 ? 11 : 9.5f));
        if (ImGui::BeginCombo("##choice", presetChoiceName(def.label, now).c_str())) {
            const long last = std::strcmp(def.label, "style") == 0 ? std::max(def.hi, emoteStyleCount() - 1) : def.hi; // the mods' own balloons follow the game's 11
            for (long c = def.lo; c <= last; c++)
                if (ImGui::Selectable(presetChoiceName(def.label, c).c_str(), c == now) && c != now) { a.n = static_cast<double>(c); changed = true; }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered() && std::strcmp(def.label, "balloon") == 0) ImGui::SetTooltip("%s", tr("The game can show four balloons at once: open and close the same number."));
        if (ImGui::IsItemHovered() && std::strcmp(def.label, "style") == 0) ImGui::SetTooltip("%s", tr("The game's balloons, then your mod's own emotes. Add a new one in Main character > Emotes > New emote... (24x24 pixels, up to 16 colours). A talk reaches a balloon by running this event."));
        break;
    }
    case SCV_HEXCODE: ImGui::TextUnformatted(argText(a).c_str()); break;
    case SCV_TEXT: // edited in the dialog's Texts tab
        ImGui::TextUnformatted(a.num ? trf("line %d of the stage's own text", static_cast<int>(a.n)).c_str() : a.s.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The words of a talk are written in the Texts tab."));
        break;
    }
    return changed;
}

// One condition or action row. `use` is SCV_CONDITION or SCV_ACTION.
RowOp drawRow(StageView &v, const StageBrowser *browser, Row &row, int use, bool first, bool last) {
    RowOp op = RowOp::None;
    const ScvKind *kind = row.opaque ? nullptr : scvKindFindFor(use, row.kind().c_str());
    const char *current = kind != nullptr ? kindWord(kind->name) : "?";
    ImGui::BeginGroup();
    if (kind == nullptr || row.kind() == "raw") {
        ImGui::TextColored(themeWarn(), "%s", tr("raw code"));
        ImGui::SameLine();
        ImGui::TextUnformatted(rowJson(row).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("(read-only: the Studio has no name for it; edit the JSON)"));
    } else {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * (use == SCV_SCRIPT ? 12 : 9));
        if (ImGui::BeginCombo("##kind", current)) {
            for (int i = 0;; i++) {
                const ScvKind *k = scvKindFor(use, i);
                if (k == nullptr) break;
                if (use == SCV_SCRIPT && std::strcmp(k->name, "talk") == 0 && k != kind) continue; // a talk needs a text: "+ talk" makes both
                const char *help = helpWord(use == SCV_CONDITION ? k->asCondition : k->asAction);
                if (ImGui::Selectable(kindWord(k->name), k == kind) && k != kind) {
                    row = defaultRow(k->name, v.mod, use);
                    op = RowOp::Changed;
                }
                if (help != nullptr && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help);
            }
            ImGui::EndCombo();
        }
        const char *help = helpWord(use == SCV_CONDITION ? kind->asCondition : kind->asAction);
        if (help != nullptr && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help);
        bool anyAdvanced = false;
        for (int i = 0; i < kind->nargs && op == RowOp::None; i++) {
            size_t slot = static_cast<size_t>(i) + 1;
            if (slot >= row.a.size()) break;
            if (kind->args[i].advanced) { anyAdvanced = true; continue; }
            ImGui::SameLine();
            ImGui::PushID(i);
            if (drawArg(v, browser, row, static_cast<int>(slot), kind->args[i], use)) op = RowOp::Changed;
            ImGui::PopID();
        }
        if (use == SCV_SCRIPT && row.kind() == SCV_PRESET_STAGE_COMMAND && row.a.size() > 1 && row.a[1].num) { // which original stage understands the command
            const int owner = scvStageCommandOwner(static_cast<long>(row.a[1].n));
            std::string who = owner > 0 ? std::to_string(owner) : std::string();
            for (const RefEntry &e : stageEntries(browser))
                if (e.key == who && !e.title.empty()) who += "  " + e.title;
            ImGui::SameLine();
            ImGui::TextDisabled("%s", owner > 0 ? trf("(its own command of stage %s)", who.c_str()).c_str() : tr("(no original stage owns this command)"));
        }
        if (anyAdvanced && op == RowOp::None) { // the numbers the game ignores or the raw ids: behind a toggle
            ImGuiStorage *store = ImGui::GetStateStorage();
            const ImGuiID openId = ImGui::GetID("##numbers");
            const bool open = store->GetBool(openId, false);
            ImGui::SameLine();
            if (ImGui::SmallButton(((open ? tr("hide numbers") : tr("numbers")) + std::string("###numbers")).c_str())) store->SetBool(openId, !open);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The raw numbers of the row. The game ignores the argument of most commands; leave them as they are unless you know what the stage expects."));
            for (int i = 0; open && i < kind->nargs && op == RowOp::None; i++) {
                size_t slot = static_cast<size_t>(i) + 1;
                if (slot >= row.a.size() || !kind->args[i].advanced) continue;
                ImGui::SameLine();
                ImGui::PushID(i);
                if (drawArg(v, browser, row, static_cast<int>(slot), kind->args[i], use)) op = RowOp::Changed;
                ImGui::PopID();
            }
        }
    }
    ImGui::EndGroup();
    ImGui::SameLine();
    if (ImGui::SmallButton("x")) op = RowOp::Remove;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Remove this row"));
    if (!first) { ImGui::SameLine(); if (ImGui::SmallButton("^")) op = RowOp::Up; }
    if (!last) { ImGui::SameLine(); if (ImGui::SmallButton("v")) op = RowOp::Down; }
    return op;
}

// A list of rows. Returns true when the list changed and must be committed. `maxRows` > 0: the most rows the list holds (a slot's conditions: two).
bool drawRows(StageView &v, const StageBrowser *browser, std::vector<Row> &rows, int use, const char *addLabel, size_t maxRows = 0) {
    bool changed = false;
    for (size_t i = 0; i < rows.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        RowOp op = drawRow(v, browser, rows[i], use, i == 0, i + 1 == rows.size());
        ImGui::PopID();
        if (op == RowOp::Remove) { rows.erase(rows.begin() + static_cast<long>(i)); return true; }
        if (op == RowOp::Up && i > 0) { std::swap(rows[i], rows[i - 1]); return true; }
        if (op == RowOp::Down && i + 1 < rows.size()) { std::swap(rows[i], rows[i + 1]); return true; }
        if (op == RowOp::Changed) changed = true;
    }
    const bool full = maxRows > 0 && rows.size() >= maxRows;
    ImGui::BeginDisabled(full);
    if (ImGui::SmallButton(trId(addLabel))) {
        ImGui::OpenPopup(addLabel);
    }
    ImGui::EndDisabled();
    if (full && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(tr("At most %d rows here."), static_cast<int>(maxRows));
    if (ImGui::BeginPopup(addLabel)) {
        for (int i = 0;; i++) {
            const ScvKind *k = scvKindFor(use, i);
            if (k == nullptr) break;
            if (use == SCV_SCRIPT && std::strcmp(k->name, "talk") == 0) continue; // "+ talk" makes the command with its text
            const char *help = helpWord(use == SCV_CONDITION ? k->asCondition : k->asAction);
            std::string label = std::string(kindWord(k->name)) + (help != nullptr ? std::string("   ") + help : std::string());
            if (ImGui::Selectable(label.c_str())) {
                rows.push_back(defaultRow(k->name, v.mod, use));
                changed = true;
            }
        }
        ImGui::EndPopup();
    }
    return changed;
}

// `what` is an English key (TR_NOOP at the caller): the undo label reads "<what> of <item>".
void commit(StageView &v, const Behaviour &b, const char *what) {
    std::unique_ptr<EditCommand> cmd = makeSetBehaviourCommand(v, v.selected, b, trf("%s of %s", tr(what), itemTitle(v, v.selected).c_str()));
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}

// The text of one talk, per language. English is required; another language that is empty shows the English line.
void drawTexts(StageView &v, const Talk &t) {
    std::string name = ModTexts::shortName(t.text, v.mod);
    if (name.empty()) {
        ImGui::TextColored(themeWarn(), tr("The text \"%s\" belongs to another mod: it is edited there."), t.text.c_str());
        return;
    }
    const float width = ImGui::GetContentRegionAvail().x - 8.0f;
    const float em = ImGui::GetFontSize();
    for (int lang = 0; lang < kTextLangCount; lang++) {
        const std::string *now = v.texts.lang[lang].find(name);
        if (lang == 1 && ImGui::TreeNodeEx("##other", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", tr("Other languages (empty: the English line is shown)"))) {
            // opened below; the loop continues inside the node
        } else if (lang == 1) {
            return;
        }
        ImGui::PushID(lang);
        ImGui::TextDisabled("%s%s", kTextLangs[lang], lang == 0 ? tr(" (required)") : "");
        std::string typed;
        if (textEdit("##text", now != nullptr ? *now : std::string(), typed, width, em * (lang == 0 ? 7.0f : 4.5f))) {
            std::unique_ptr<EditCommand> cmd = makeSetTextCommand(v, lang, name, typed);
            if (cmd != nullptr) v.history.run(v, std::move(cmd));
        }
        ImGui::PopID();
        if (lang == 0 && (now == nullptr || now->empty())) ImGui::TextColored(themeError(), "%s", tr("No English text: the game rejects the stage until there is one."));
    }
    ImGui::TreePop();
}

std::string previewOf(const StageView &v, const Talk &t) {
    const std::string words = talkWordsOf(v, t, 48);
    if (!words.empty()) return words;
    if (t.text.empty()) return t.hasEntry ? trf("line %d of the stage's own text", t.entry) : std::string(tr("(no text)"));
    std::string name = ModTexts::shortName(t.text, v.mod);
    const std::string *eng = name.empty() ? nullptr : v.texts.lang[0].find(name);
    if (eng == nullptr) return t.text;
    std::string one = eng->substr(0, eng->find('\n'));
    return one.size() > 48 ? one.substr(0, 45) + "..." : one;
}

// A talk's name: the first words it says, else its number ("Talk 2"). The number stays in the tooltips.
std::string talkTitle(const StageView &v, const Talk &t, int number) {
    const std::string words = talkWordsOf(v, t, 40);
    return words.empty() ? trf("Talk %d", number) : "\"" + words + "\"";
}

// A row as one short line: "mod-flag mymod:met 1".
// The name of an item, card or game flag an argument refers to ("dw3:item/5", a bare number or "1A:1F"), or the argument as written when nothing names it.
std::string namedArg(ScvArgKind kind, const Arg &a) {
    const std::string text = argText(a);
    const std::vector<RefEntry> *list = nullptr;
    std::string key = text;
    if (kind == SCV_ITEM) {
        list = &itemEntries();
        if (a.num) key = "dw3:item/" + text;
    } else if (kind == SCV_CARD) {
        list = &cardEntries();
        if (a.num) key = "dw3:card/" + text;
    } else if (kind == SCV_FLAG) {
        list = &usageCatalogue(nullptr).flags;
    }
    if (list == nullptr) return text;
    for (const RefEntry &e : *list)
        if (e.key == key && !e.title.empty()) return e.title;
    return text;
}

std::string rowText(const Row &r) {
    if (r.opaque) return r.json;
    std::string out;
    const ScvKind *def = r.a.empty() ? nullptr : scvKindFind(r.kind().c_str());
    for (size_t i = 0; i < r.a.size(); i++) {
        const Arg &a = r.a[i];
        if (!out.empty()) out += ' ';
        if (out.empty() && !a.num) out += scriptKindWord(a.s.c_str()); // the kind in the modder's words
        else if (def != nullptr && i >= 1 && i - 1 < static_cast<size_t>(def->nargs)) out += namedArg(def->args[i - 1].kind, a); // an item, card or flag by its name
        else out += argText(a);
    }
    if (r.kind() == "special" && r.a.size() >= 3) { // a mod's row in words; value 0 asks that it does NOT hold
        std::string meaning = modSpecialMeaning(argText(r.a[1]));
        if (!meaning.empty()) out += " (" + (argText(r.a[2]) == "0" ? trf("not: %s", meaning.c_str()) : meaning) + ")";
    }
    return out;
}

std::string rowsText(const std::vector<Row> &rows, const char *separator) {
    std::string out;
    for (const Row &r : rows) {
        if (!out.empty()) out += separator;
        out += rowText(r);
    }
    return out;
}

const char *const kRuleHelp = TR_NOOP("The game says the FIRST talk whose conditions all hold and then runs its actions (src/field/field_mode/actor_control.c). "
                                      "A talk without conditions always holds, so the last one must have none.");

// ---- the dialog ----

enum class PageOp { None, Add, Duplicate, Delete, Up, Down };

// "Duplicate": a new talk with a text of its own (the same lines in every language) and the same conditions and actions, right after the original.
void duplicateTalk(StageView &v, size_t from) {
    const CoreItem *it = itemOf(v, v.selected);
    if (it == nullptr) return;
    Talk src = behaviourOf(*it).talks[from];
    std::string name = ModTexts::shortName(src.text, v.mod);
    const std::string *eng = name.empty() ? nullptr : v.texts.lang[0].find(name);
    std::string full;
    std::unique_ptr<EditCommand> cmd = makeAddTalkCommand(v, v.selected, eng != nullptr ? *eng : std::string("Hello."), &full);
    if (cmd == nullptr) return;
    v.history.run(v, std::move(cmd));
    it = itemOf(v, v.selected);
    if (it == nullptr) return;
    Behaviour b = behaviourOf(*it);
    Talk &made = b.talks.back();
    made.conditions = src.conditions;
    made.actions = src.actions;
    made.extras = src.extras;
    std::rotate(b.talks.begin() + static_cast<long>(from) + 1, b.talks.end() - 1, b.talks.end());
    commit(v, b, TR_NOOP("duplicate a talk"));
    std::string copy = ModTexts::shortName(full, v.mod);
    for (int lang = 1; lang < kTextLangCount && !name.empty() && !copy.empty(); lang++) {
        const std::string *text = v.texts.lang[lang].find(name);
        if (text == nullptr || text->empty()) continue;
        cmd = makeSetTextCommand(v, lang, copy, *text);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
}

// Runs one of the page list's buttons on the actor as it is now; `page` follows the talk that was moved or made.
void runPageOp(StageView &v, PageOp op, int &page) {
    const CoreItem *it = itemOf(v, v.selected);
    if (it == nullptr || op == PageOp::None) return;
    Behaviour b = behaviourOf(*it);
    const int n = static_cast<int>(b.talks.size());
    if (op == PageOp::Add) {
        std::unique_ptr<EditCommand> cmd = makeAddTalkCommand(v, v.selected, "Hello.", nullptr);
        if (cmd != nullptr) {
            v.history.run(v, std::move(cmd));
            page = n;
        }
        return;
    }
    if (page < 0 || page >= n) return;
    if (op == PageOp::Duplicate) {
        duplicateTalk(v, static_cast<size_t>(page));
        page++;
    } else if (op == PageOp::Delete) {
        b.talks.erase(b.talks.begin() + page);
        commit(v, b, TR_NOOP("delete a talk"));
        page = std::min(page, n - 2);
    } else if (op == PageOp::Up && page > 0) {
        std::swap(b.talks[static_cast<size_t>(page)], b.talks[static_cast<size_t>(page) - 1]);
        commit(v, b, TR_NOOP("move a talk"));
        page--;
    } else if (op == PageOp::Down && page + 1 < n) {
        std::swap(b.talks[static_cast<size_t>(page)], b.talks[static_cast<size_t>(page) + 1]);
        commit(v, b, TR_NOOP("move a talk"));
        page++;
    }
}

// The left list: "Appears when" and the talks, with the buttons that add, copy, delete and move them. Returns the page picked.
int drawPageList(StageView &v, const Behaviour &b, bool locked, PageOp &op) {
    int picked = gPage;
    ImGui::TextDisabled("%s", tr("Pages"));
    ImGui::SameLine();
    uiHelpMarker(tr(kRuleHelp));
    ImGui::BeginDisabled(locked);
    const int n = static_cast<int>(b.talks.size());
    bool onTalk = gPage >= 0 && gPage < n;
    if (ImGui::SmallButton(trId("+ Talk"))) op = PageOp::Add;
    ImGui::BeginDisabled(!onTalk);
    uiSameLineIfFits(tr("Duplicate"));
    if (ImGui::SmallButton(trId("Duplicate"))) op = PageOp::Duplicate;
    uiSameLineIfFits(tr("Delete"));
    if (ImGui::SmallButton(trId("Delete"))) op = PageOp::Delete;
    ImGui::BeginDisabled(!onTalk || gPage == 0);
    uiSameLineIfFits(tr("Up"));
    if (ImGui::SmallButton(trId("Up"))) op = PageOp::Up;
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!onTalk || gPage + 1 >= n);
    uiSameLineIfFits(tr("Down"));
    if (ImGui::SmallButton(trId("Down"))) op = PageOp::Down;
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::Separator();

    std::string head = b.conditions.empty() ? std::string(tr("Appears when: always")) : trf("Appears when: %d condition(s)", static_cast<int>(b.conditions.size()));
    if (ImGui::Selectable((head + "###page-1").c_str(), gPage == -1)) picked = -1;
    ImGui::Spacing();
    for (int i = 0; i < n; i++) {
        const Talk &t = b.talks[static_cast<size_t>(i)];
        std::string label = talkTitle(v, t, i + 1) + "###page" + std::to_string(i);
        if (ImGui::Selectable(label.c_str(), gPage == i)) picked = i;
        if (ImGui::IsItemHovered()) {
            std::string tip = trf("Talk %d", i + 1) + ": " + previewOf(v, t) + "\n" + (t.conditions.empty() ? std::string(tr("always")) : trf("%d condition(s)", static_cast<int>(t.conditions.size()))) + ", " + trf("%d action(s)", static_cast<int>(t.actions.size()));
            uiTooltipText(tip.c_str());
        }
        ImGui::Indent(ImGui::GetFontSize() * 1.2f);
        if (t.conditions.empty()) ImGui::TextDisabled(tr("always, %d act"), static_cast<int>(t.actions.size()));
        else ImGui::TextDisabled(tr("conditions: %d, actions: %d"), static_cast<int>(t.conditions.size()), static_cast<int>(t.actions.size()));
        ImGui::Unindent(ImGui::GetFontSize() * 1.2f);
    }
    if (n == 0) ImGui::TextDisabled("%s", tr("No talks yet."));
    return picked;
}

bool tabItem(const char *label, int index) {
    ImGuiTabItemFlags flags = gTabForce && gTab == index ? ImGuiTabItemFlags_SetSelected : 0;
    bool open = ImGui::BeginTabItem(label, nullptr, flags);
    if (open && !gTabForce) gTab = index;
    return open;
}

// The page picked, on the right: "Appears when" or a talk with its tabs.
void drawPage(StageView &v, const StageBrowser *browser, Behaviour &b) {
    const int n = static_cast<int>(b.talks.size());
    if (gPage < 0 || gPage >= n) {
        ImGui::SeparatorText(tr("Appears when"));
        ImGui::SameLine();
        uiHelpMarker(tr("The actor is on the map only while every row holds. No rows: always."));
        ImGui::PushID("appears");
        if (drawRows(v, browser, b.conditions, SCV_CONDITION, TR_NOOP("+ condition"))) commit(v, b, TR_NOOP("edit appears-when"));
        ImGui::PopID();
        if (b.conditions.empty()) ImGui::TextDisabled("%s", tr("No conditions: the actor is always on the map."));
        return;
    }
    Talk &t = b.talks[static_cast<size_t>(gPage)];
    ImGui::SeparatorText(talkTitle(v, t, gPage + 1).c_str());
    if (gPage + 1 == n && !t.conditions.empty()) ImGui::TextColored(themeWarn(), "%s", tr("The last talk has conditions: the game rejects the stage unless the last talk has none."));
    bool changed = false;
    if (ImGui::BeginTabBar("##talktabs")) {
        if (tabItem(trId("Text"), 0)) {
            ImGui::PushID(gPage);
            if (t.text.empty()) {
                if (t.hasEntry) ImGui::TextWrapped(tr("Says line %d of the stage's own text (the game's)."), t.entry);
                else ImGui::TextWrapped("%s", tr("Has no text."));
                if (ImGui::SmallButton(trId("Write my own text"))) {
                    std::unique_ptr<EditCommand> cmd = makeOwnTextCommand(v, v.selected, static_cast<size_t>(gPage), "...");
                    if (cmd != nullptr) v.history.run(v, std::move(cmd));
                }
            } else {
                drawTexts(v, t);
            }
            ImGui::PopID();
            ImGui::EndTabItem();
        }
        std::string conditionsLabel = std::string(tr("Conditions")) + (t.conditions.empty() ? std::string() : " (" + std::to_string(t.conditions.size()) + ")") + "###conditions";
        if (tabItem(conditionsLabel.c_str(), 1)) {
            ImGui::PushID(gPage);
            uiHintLine(tr("Says this talk only while every row holds. No rows: always."));
            changed |= drawRows(v, browser, t.conditions, SCV_CONDITION, TR_NOOP("+ condition"));
            ImGui::PopID();
            ImGui::EndTabItem();
        }
        std::string actionsLabel = std::string(tr("Actions")) + (t.actions.empty() ? std::string() : " (" + std::to_string(t.actions.size()) + ")") + "###actions";
        if (tabItem(actionsLabel.c_str(), 2)) {
            ImGui::PushID(gPage);
            uiHintLine(tr("Runs in order after the text."));
            changed |= drawRows(v, browser, t.actions, SCV_ACTION, TR_NOOP("+ action"));
            ImGui::PopID();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    gTabForce = false;
    if (changed) commit(v, b, TR_NOOP("edit a talk"));
}

// A slot (an exit or trigger) has one page: "Opens when". The game tests its two conditions before it acts (src/field/field_mode/trigger.c, FIELDSTG_offerTrigger).
const size_t kSlotConditionsMax = 2;

void drawSlotPage(StageView &v, const StageBrowser *browser, Behaviour &b) {
    ImGui::SeparatorText(tr("Opens when"));
    ImGui::SameLine();
    uiHelpMarker(tr("The exit or trigger works only while every row holds (at most two: src/field/field_mode/trigger.c). No rows: always."));
    ImGui::PushID("opens");
    if (drawRows(v, browser, b.conditions, SCV_CONDITION, TR_NOOP("+ condition"), kSlotConditionsMax)) commit(v, b, TR_NOOP("edit opens-when"));
    ImGui::PopID();
    if (b.conditions.empty()) ImGui::TextDisabled("%s", tr("No conditions: it always works."));
    if (b.conditions.size() > kSlotConditionsMax) ImGui::TextColored(themeError(), "%s", tr("A slot holds at most two conditions: the game rejects the stage."));
}

// An event has the pages Script (its commands) and Texts (the words of its talk commands, per language).
void drawEventPage(StageView &v, const StageBrowser *browser, const CoreItem &event) {
    EventScript s = scriptOf(event);
    bool changed = false;
    if (ImGui::BeginTabBar("##eventtabs")) {
        std::string scriptLabel = std::string(tr("Script")) + (s.rows.empty() ? std::string() : " (" + std::to_string(s.rows.size()) + ")") + "###script";
        if (tabItem(scriptLabel.c_str(), 0)) {
            uiHintLine(tr("The commands run in order when something starts the event (an exit of the type event, or a run-event action)."));
            if (ImGui::SmallButton(trId("+ talk"))) {
                std::unique_ptr<EditCommand> cmd = makeAddEventTalkCommand(v, v.selected, "Hello.", nullptr);
                if (cmd != nullptr) v.history.run(v, std::move(cmd));
                ImGui::EndTabItem();
                ImGui::EndTabBar();
                gTabForce = false;
                return;
            }
            ImGui::SameLine();
            uiHelpMarker(tr("Adds a talk command with a new text of its own. Other commands are added with \"+ command\"."));
            ImGui::PushID("script");
            changed |= drawRows(v, browser, s.rows, SCV_SCRIPT, TR_NOOP("+ command"));
            ImGui::PopID();
            if (s.rows.empty()) ImGui::TextDisabled("%s", tr("The script is empty: the event does nothing."));
            ImGui::EndTabItem();
        }
        const std::vector<size_t> talks = scriptTalkRows(s);
        std::string textsLabel = std::string(tr("Texts")) + (talks.empty() ? std::string() : " (" + std::to_string(talks.size()) + ")") + "###texts";
        if (tabItem(textsLabel.c_str(), 1)) {
            if (talks.empty()) ImGui::TextDisabled("%s", tr("No talk commands: there is no text to write."));
            for (size_t n = 0; n < talks.size(); n++) {
                const Row &r = s.rows[talks[n]];
                Talk t;
                if (r.a.size() > 2 && !r.a[2].num) t.text = r.a[2].s;
                ImGui::PushID(static_cast<int>(n));
                ImGui::SeparatorText(talkTitle(v, t, static_cast<int>(n) + 1).c_str());
                if (t.text.empty()) ImGui::TextWrapped(tr("Says line %d of the stage's own text (the game's)."), r.a.size() > 2 ? static_cast<int>(r.a[2].n) : 0);
                else drawTexts(v, t);
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    gTabForce = false;
    if (changed) {
        std::unique_ptr<EditCommand> cmd = makeSetScriptCommand(v, v.selected, s, trf("%s of %s", tr("edit the script"), itemTitle(v, v.selected).c_str()));
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
}

void closeDialog() {
    ImGui::CloseCurrentPopup();
    gDlgOpen = false;
}

} // namespace

const char *scriptKindWord(const char *name) { return kindWord(name); }
const char *scriptKindHelp(const char *english) { return helpWord(english); }

const std::vector<RefEntry> &uiStageEntries(const StageBrowser *browser) { return stageEntries(browser); }

bool uiRefPicker(const char *id, const std::vector<RefEntry> &entries, const std::string &current, std::string &chosen, const char *emptyLabel, float width, bool allowRaw) { return refPicker(id, entries, current, chosen, emptyLabel, width, allowRaw); }
bool uiFlagCombo(StageView &v, const char *id, const std::string &current, bool counter, std::string &chosen, const char *emptyLabel, float width) { return flagCombo(v, id, current, counter, chosen, emptyLabel, width); }

std::string talkRulesText(const std::vector<Row> &rows, bool conditions) {
    if (rows.empty()) return conditions ? tr("always") : tr("no actions");
    return rowsText(rows, "; ");
}

std::string appearsWhenText(const CoreItem &actor) {
    Behaviour b = behaviourOf(actor);
    if (b.conditions.empty()) return tr("always");
    return rowsText(b.conditions, "; ");
}

void behaviourOpenDialog(int page) {
    gDlgRequest = true;
    gDlgRequestPage = page;
}

void behaviourFocusTalk(int talk) { behaviourOpenDialog(talk); }

// The Inspector's Behaviour section of a slot: when it works and the event it starts.
void drawSlotSummary(StageView &v, const CoreItem &slot, bool locked) {
    Behaviour b = behaviourOf(slot);
    if (uiGridBegin("##opens")) {
        uiGridRow(tr("Opens when"), tr("The exit or trigger works only while every row holds (at most two: src/field/field_mode/trigger.c). No rows: always."));
        if (b.conditions.empty()) {
            uiTextEllipsis(tr("always"));
        } else {
            std::string text = trf("%d condition(s): ", static_cast<int>(b.conditions.size())) + rowsText(b.conditions, "; ");
            uiTextEllipsis(text.c_str(), nullptr, rowsText(b.conditions, "\n").c_str());
        }
        const ExtJson *ev = extJsonGet(&slot.rest, "event");
        const ExtJson *type = extJsonGet(&slot.rest, "type");
        const ExtJson *arg = extJsonGet(&slot.rest, "arg");
        const bool eventType = type != nullptr && ((type->t == 1 && type->str != nullptr && std::strcmp(type->str, "event") == 0) || (type->t == 0 && type->num == 8));
        if ((ev != nullptr && ev->t == 1 && ev->str != nullptr) || (eventType && arg != nullptr && arg->t == 0)) {
            uiGridRow(tr("Starts the event"));
            uiTextEllipsis(ev != nullptr && ev->t == 1 && ev->str != nullptr ? ev->str : std::to_string(static_cast<long>(arg->num)).c_str());
        }
        uiGridEnd();
    }
    if (b.conditions.size() > kSlotConditionsMax) { const ImVec4 errorColour = themeError(); uiTextEllipsis(tr("A slot holds at most two conditions: the game rejects the stage."), &errorColour); }
    if (ImGui::SmallButton(locked ? trId("View behaviour...") : trId("Edit behaviour..."))) behaviourOpenDialog(-1);
    if (!locked && kindAddable(v, ItemKind::Event)) {
        ImGui::SameLine();
        if (ImGui::SmallButton(trId("+ New event"))) { // the exit starts a new, empty event; its script opens next
            std::unique_ptr<EditCommand> cmd = makeAddEventForSlotCommand(v, v.selected);
            if (cmd != nullptr) {
                v.history.run(v, std::move(cmd));
                behaviourOpenDialog(-1);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Makes an empty event and sets this exit to start it (one undo step). Write its script in the dialog that opens."));
    }
}

// The Inspector's Behaviour section of an event: its script in numbers, the first words, and what starts it.
void drawEventSummary(StageView &v, const CoreItem &event, bool locked) {
    EventScript s = scriptOf(event);
    const std::vector<size_t> talks = scriptTalkRows(s);
    if (uiGridBegin("##event")) {
        uiGridRow(tr("Script"), tr("The commands the event runs in order."));
        uiTextEllipsis(trf("%d command(s), %d talk(s)", static_cast<int>(s.rows.size()), static_cast<int>(talks.size())).c_str());
        if (!talks.empty()) {
            const Row &r = s.rows[talks[0]];
            Talk t;
            if (r.a.size() > 2 && !r.a[2].num) t.text = r.a[2].s;
            else if (r.a.size() > 2) { t.hasEntry = true; t.entry = static_cast<int>(r.a[2].n); }
            uiGridRow(tr("First words"));
            uiTextEllipsis(previewOf(v, t).c_str());
        }
        std::string by;
        for (ItemRef r : slotsStartingEvent(v, event)) by += (by.empty() ? "" : ", ") + itemTitle(v, r);
        uiGridRow(tr("Started by"), tr("The exits whose event is this one; a run-event action of an actor's talk can also start it."));
        if (by.empty()) uiTextEllipsis(tr("no exit"), nullptr, tr("No exit of this stage starts it."));
        else uiTextEllipsis(by.c_str(), nullptr, by.c_str());
        uiGridEnd();
    }
    if (ImGui::SmallButton(locked ? trId("View behaviour...") : trId("Edit behaviour..."))) behaviourOpenDialog(-1);
    ImGui::SameLine();
    ImGui::BeginDisabled(locked);
    if (ImGui::SmallButton(trId("+ talk"))) {
        std::unique_ptr<EditCommand> cmd = makeAddEventTalkCommand(v, v.selected, "Hello.", nullptr);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
    ImGui::EndDisabled();
}

void drawBehaviourSummary(StageView &v, const CoreItem &actor, bool locked) {
    if (v.selected.kind == ItemKind::Slot) {
        drawSlotSummary(v, actor, locked);
        return;
    }
    if (v.selected.kind == ItemKind::Event) {
        drawEventSummary(v, actor, locked);
        return;
    }
    Behaviour b = behaviourOf(actor);
    if (uiGridBegin("##appears")) {
        uiGridRow(tr("Appears when"), tr("The actor is on the map only while every row holds. No rows: always."));
        if (b.conditions.empty()) {
            uiTextEllipsis(tr("always"));
        } else {
            std::string text = trf("%d condition(s): ", static_cast<int>(b.conditions.size())) + rowsText(b.conditions, "; ");
            uiTextEllipsis(text.c_str(), nullptr, rowsText(b.conditions, "\n").c_str());
        }
        uiGridEnd();
    }
    if (b.talks.empty()) {
        ImGui::TextDisabled("%s", tr("No talks: the actor says nothing."));
    } else if (ImGui::BeginTable("##talks", 4, ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        const float em = ImGui::GetFontSize();
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
        ImGui::TableSetupColumn(tr("Text"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(tr("Condition"), ImGuiTableColumnFlags_WidthFixed, em * 7.5f);
        ImGui::TableSetupColumn(tr("Action"), ImGuiTableColumnFlags_WidthFixed, em * 7.5f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < b.talks.size(); i++) {
            const Talk &t = b.talks[i];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            std::string number = std::to_string(i + 1) + "###talk" + std::to_string(i);
            if (ImGui::Selectable(number.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0))
                behaviourOpenDialog(static_cast<int>(i));
            if (ImGui::IsItemHovered()) uiTooltipText((previewOf(v, t) + "\n" + tr("Double-click to edit this talk.")).c_str());
            ImGui::TableSetColumnIndex(1);
            uiTextEllipsis(previewOf(v, t).c_str());
            ImGui::TableSetColumnIndex(2);
            { const std::string words = ::talkRulesText(t.conditions, true); uiTextEllipsis(words.c_str(), nullptr, rowsText(t.conditions, "\n").c_str()); }
            ImGui::TableSetColumnIndex(3);
            { const std::string words = ::talkRulesText(t.actions, false); uiTextEllipsis(words.c_str(), nullptr, rowsText(t.actions, "\n").c_str()); }
        }
        ImGui::EndTable();
    }
    if (!b.talks.empty() && !b.talks.back().conditions.empty())
        { const ImVec4 warnColour = themeWarn(); uiTextEllipsis(tr("The last talk has conditions: the game rejects the stage unless it has none."), &warnColour); }
    if (ImGui::SmallButton(locked ? trId("View behaviour...") : trId("Edit behaviour..."))) behaviourOpenDialog(-1);
    uiSameLineIfFits(tr("+ Talk"));
    ImGui::BeginDisabled(locked);
    if (ImGui::SmallButton(trId("+ Talk"))) {
        std::unique_ptr<EditCommand> cmd = makeAddTalkCommand(v, v.selected, "Hello.", nullptr);
        if (cmd != nullptr) {
            v.history.run(v, std::move(cmd));
            behaviourOpenDialog(static_cast<int>(b.talks.size()));
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    uiHelpMarker(tr(kRuleHelp));
}

std::unique_ptr<EditCommand> makeSetSpeakerCommand(const StageView &v, const CoreItem &actor, const std::string &name) {
    std::vector<std::unique_ptr<EditCommand>> parts;
    std::vector<std::string> done;
    for (const Talk &t : behaviourOf(actor).talks) {
        std::string shortName = t.text.empty() ? std::string() : ModTexts::shortName(t.text, v.mod);
        if (shortName.empty() || std::find(done.begin(), done.end(), shortName) != done.end()) continue; // another mod's text, or one two talks share
        done.push_back(shortName);
        for (int lang = 0; lang < kTextLangCount; lang++) {
            const std::string *now = v.texts.lang[lang].find(shortName);
            if (now == nullptr || now->empty()) continue; // an empty language shows the English line, label included
            std::string next = textWithSpeaker(*now, name);
            if (next == *now) continue;
            std::unique_ptr<EditCommand> cmd = makeSetTextCommand(v, lang, shortName, next);
            if (cmd != nullptr) parts.push_back(std::move(cmd));
        }
    }
    if (parts.empty()) return nullptr;
    return makeCompoundCommand(std::move(parts), name.empty() ? std::string(tr("remove the speaker name")) : trf("speaker name %s", name.c_str()));
}

std::string speakerOfActor(const StageView &v, const CoreItem &actor) {
    for (const Talk &t : behaviourOf(actor).talks) {
        std::string shortName = t.text.empty() ? std::string() : ModTexts::shortName(t.text, v.mod);
        const std::string *eng = shortName.empty() ? nullptr : v.texts.lang[0].find(shortName);
        if (eng != nullptr && !speakerOfText(*eng).empty()) return speakerOfText(*eng);
    }
    return std::string();
}

void drawBehaviourDialog(StageView *v, const StageBrowser *browser) {
    // The first frames lay the docks out and close any popup opened then (a screenshot flag asks at once): wait them out.
    if (gDlgRequest && ImGui::GetFrameCount() >= 3) {
        gDlgRequest = false;
        if (v != nullptr && (v->selected.kind == ItemKind::Actor || v->selected.kind == ItemKind::Slot || v->selected.kind == ItemKind::Event) && itemOf(*v, v->selected) != nullptr) {
            if (!gDlgOpen) {
                gDepth = v->history.undoDepth();
                gDlgItem = v->selected;
                ImGui::OpenPopup("###behaviourDialog");
            }
            gDlgOpen = true;
            gPage = gDlgRequestPage;
            gTabForce = true;
        }
    }
    if (!gDlgOpen) return;
    const CoreItem *it = v != nullptr ? itemOf(*v, gDlgItem) : nullptr;
    const bool stale = it == nullptr || !(v->selected == gDlgItem); // the stage or the selection changed under the dialog
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x * 0.8f, vp->Size.y * 0.8f), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 36, em * 22), ImVec2(FLT_MAX, FLT_MAX));
    std::string title = trf("Behaviour: %s", it != nullptr && it->id != nullptr ? it->id : "") + "###behaviourDialog";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        gDlgOpen = false; // closed with Escape
        return;
    }
    if (stale) {
        closeDialog();
        ImGui::EndPopup();
        return;
    }
    const bool locked = v->readOnly || (v->patch && itemLocked(*v, v->selected));
    Behaviour b = behaviourOf(*it);
    const int count = static_cast<int>(b.talks.size());
    if (gPage >= count) gPage = count - 1;
    if (gPage < -1) gPage = -1;
    const ItemKind dlgKind = gDlgItem.kind;
    const float footerH = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    if (dlgKind != ItemKind::Actor) {
        if (locked) ImGui::TextDisabled("%s", tr("Read-only: you can read it but not change it."));
        ImGui::BeginChild("##page", ImVec2(0, -footerH), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::BeginDisabled(locked);
        if (dlgKind == ItemKind::Slot) drawSlotPage(*v, browser, b);
        else drawEventPage(*v, browser, *it);
        ImGui::EndDisabled();
        ImGui::EndChild();
        gTabForce = false;
    } else {
        if (locked) ImGui::TextDisabled("%s", tr("Read-only: you can read the talks but not change them."));
        { // the name the game shows above the talks: it is part of each text, so one field writes it into all of them
            const float em2 = ImGui::GetFontSize();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Speaker name"));
            ImGui::SameLine();
            if (locked) ImGui::BeginDisabled();
            std::string current = speakerOfActor(*v, *it), typed;
            if (textEdit("##speaker", current, typed, em2 * 14.0f) && typed != current) {
                std::unique_ptr<EditCommand> cmd = makeSetSpeakerCommand(*v, *it, typed);
                if (cmd != nullptr) v->history.run(*v, std::move(cmd));
            }
            if (locked) ImGui::EndDisabled();
            ImGui::SameLine();
            uiHelpMarker(tr("The name shown above this actor's talks in the game. It is written at the start of every text of the talks, in every "
                         "language, as {hablante}Name{hablante}. Empty: no name. The actor's id is never shown in the game."));
            if (current.size() > 18) {
                ImGui::SameLine();
                ImGui::TextColored(themeWarn(), "%s", tr("longer than the 18 letters the game's name box holds"));
            }
        }

        const ImGuiStyle &style = ImGui::GetStyle();
        const float footer = ImGui::GetFrameHeightWithSpacing() + style.ItemSpacing.y;
        PageOp op = PageOp::None;
        int picked = gPage;
        ImGui::BeginChild("##pages", ImVec2(std::max(em * 16.0f, ImGui::GetContentRegionAvail().x * 0.26f), -footer), ImGuiChildFlags_Borders);
        picked = drawPageList(*v, b, locked, op);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##page", ImVec2(0, -footer), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::BeginDisabled(locked);
        drawPage(*v, browser, b);
        ImGui::EndDisabled();
        ImGui::EndChild();
        // The page changes and the buttons act after both panes are drawn: a text field left by this click commits to the page it was drawn on.
        if (op != PageOp::None) runPageOp(*v, op, picked);
        if (picked != gPage) {
            gPage = picked;
            gTabForce = true;
        }

    }

    const int changes = v->history.undoDepth() - gDepth;
    if (ImGui::Button(trId("Done"), ImVec2(em * 7, 0))) closeDialog();
    ImGui::SameLine();
    ImGui::BeginDisabled(locked || changes <= 0);
    if (ImGui::Button(trId("Discard changes"))) {
        while (v->history.undoDepth() > gDepth) v->history.undo(*v);
        closeDialog();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (changes > 0) ImGui::TextDisabled(tr("%d change(s) since this window opened"), changes);
    ImGui::EndPopup();
}
