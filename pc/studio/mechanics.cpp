// The Mechanics guide; see mechanics.h. Evidence is cited next to each fact as "file:line" of the decomp (src/battle/battle_mode/damage.c, include/battle/battle_mode/battle.h,
// src/engine/game/stats.c) or as the data table whose own notes say it (data/tables/evolutions.json, gym_*.json). A rule nobody proved is not written.
#include "mechanics.h"
#include "partner_model.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "panels.h"
#include "records_model.h"
#include "stage_browser.h"
#include "table_editor.h"
#include "theme.h"
#include "ui_widgets.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
#include "../shim/mods.h"
// damage.c:6-10: "the element whose boost weakens each one", indexed by element (2..8; 0 and 1 are no element). The Studio is linked with the game, so the table is read, never copied.
extern int32_t FIGHTSTG_opposedElements[];
}

namespace fs = std::filesystem;

const char *const kMechanicsWindow = TR_NOOP("Mechanics");

namespace {

constexpr int kElementFirst = 2; // battle.h:36-38 ELEMENT_FIRST: elements and families start at 2, under it none
constexpr int kFamilyFirst = 2;  // battle.h:39 FAMILY_FIRST

// ---- reading the exported tables ----

struct Table {
    ExtJson doc{};
    bool ok = false;
    ~Table() {
        if (ok) extJsonFree(&doc);
    }
    const ExtJson *rows() const { return extJsonGet(&doc, "rows"); }
};

bool readTable(const char *name, Table &t) {
    const std::string text = recordReadFile((fs::path(recordDataDir()) / "tables" / (std::string(name) + ".json")).string());
    t.ok = !text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &t.doc) == 0;
    return t.ok && t.rows() != nullptr;
}

int num(const ExtJson *o, const char *key, int dflt = 0) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 0 ? static_cast<int>(v->num) : dflt;
}

MechGain gainOf(const ExtJson *row) {
    MechGain g;
    g.base = num(row, "base");
    g.range = num(row, "range");
    return g;
}

MechEvolutions gEvo;
MechGyms gGyms;
bool gEvoRead = false, gGymsRead = false;
std::map<int, int> gFormId;
std::map<int, std::vector<std::string>> gFamilyMembers; // family -> the first names of partner forms, then enemies, that have it // DIGIMON_DATA row + 1 -> the fighter id

// The partner forms' ids by DIGIMON_DATA row + 1: the game answers digimonExtRowRef("dw3:digimon/<id>") for each original partner form (digimon_ext.c digimonExtRowRef).
void readFormIds() {
    if (!gFormId.empty()) return;
    for (int id = 1; id < 471; id++) {
        if (recordDigimonKind(id) != 1) continue;
        const long long r = digimonExtRowRef(("dw3:digimon/" + std::to_string(id)).c_str());
        if (r >= 1 && r <= 52) gFormId[static_cast<int>(r)] = id;
    }
}

// How many original Digimon (partner forms and enemies) have each family, read from the exported reference of the game's Digimon (data/content/digimon.json, "family").
// digimonExtFieldOf would need the disc's battle table for the enemies; the export holds both.
const std::map<int, int> &familyCounts() {
    static std::map<int, int> counts;
    static bool read = false;
    if (read) return counts;
    read = true;
    const std::string text = recordReadFile((fs::path(recordDataDir()) / "content" / "digimon.json").string());
    ExtJson doc{};
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &doc) != 0) return counts;
    const ExtJson *entries = extJsonGet(&doc, "entries");
    for (int i = 0; entries != nullptr && entries->t == 2 && i < entries->n; i++) {
        const ExtJson *f = extJsonGet(&entries->v[i], "family");
        if (f != nullptr && f->t == 0) counts[static_cast<int>(f->num)]++;
    }
    for (int pass = 0; pass < 2; pass++) // partner forms first: their names are the ones a modder knows
        for (int i = 0; entries != nullptr && entries->t == 2 && i < entries->n; i++) {
            const ExtJson *f = extJsonGet(&entries->v[i], "family");
            const ExtJson *kind = extJsonGet(&entries->v[i], "kind");
            const ExtJson *name = extJsonGet(&entries->v[i], "eng");
            const bool partner = kind != nullptr && kind->t == 1 && kind->str != nullptr && std::string(kind->str) == "partner";
            if (f == nullptr || f->t != 0 || name == nullptr || name->t != 1 || name->str == nullptr || partner != (pass == 0)) continue;
            std::vector<std::string> &m = gFamilyMembers[static_cast<int>(f->num)];
            if (m.size() < 2) m.push_back(name->str);
        }
    extJsonFree(&doc);
    return counts;
}

} // namespace

std::string mechFamilyLabel(int family, bool *inferred) {
    if (inferred != nullptr) *inferred = false;
    if (!mechFamilyIsSome(family)) return tr("No family");
    familyCounts();
    // The words: 2, 3, 7, 8, 10, 11 are the families of the Buster techniques 131-136 (Dino, Devil, Wing, Bug, Fish, Dramon Buster); 5 is the Machine
    // element's one; 4, 6 and 9 are named from their members only.
    const char *word = nullptr;
    bool guess = false;
    switch (family) {
    case 2: word = tr("dinosaurs"); break;
    case 3: word = tr("demons"); break;
    case 4: word = tr("undead"); guess = true; break;
    case 5: word = tr("machines"); break;
    case 6: word = tr("beasts"); guess = true; break;
    case 7: word = tr("birds"); break;
    case 8: word = tr("insects"); break;
    case 9: word = tr("plants"); guess = true; break;
    case 10: word = tr("aquatic"); break;
    case 11: word = tr("dragons"); break;
    default: break;
    }
    if (inferred != nullptr) *inferred = guess;
    std::string members;
    const auto it = gFamilyMembers.find(family);
    if (it != gFamilyMembers.end())
        for (const std::string &n : it->second) members += (members.empty() ? "" : ", ") + n;
    std::string inside = word != nullptr ? word : "";
    if (!members.empty()) inside += (inside.empty() ? "" : ": ") + members + "...";
    std::string s = trf("Family %d", family);
    if (!inside.empty()) s += " (" + inside + ")";
    if (guess) s += " " + std::string(tr("(inferred)"));
    return s;
}

std::string mechArenaName(long arena) {
    if (arena == 0) return tr("Default scene");
    if (arena >= 33 && arena <= 53) {
        const std::string name = trf("%s arena", mechElementName(static_cast<int>((arena - 33) / 3)));
        const int sub = static_cast<int>((arena - 33) % 3);
        return sub == 0 ? name : sub == 1 ? name + " " + tr("(strong)") : name + " " + tr("(variant 3)");
    }
    char file[16];
    std::snprintf(file, sizeof file, "MEFT%04ld", arena);
    return arena >= 1 && arena <= 55 ? trf("Arena %ld (file %s)", arena, file) : trf("Arena %ld", arena);
}

std::string mechFamilyAbout(int family) {
    if (!mechFamilyIsSome(family)) return trf("Family %d: none. Only values from 2 up are families (battle.h:36-39), so this Digimon gets no family bonus.", family);
    const auto it = familyCounts().find(family);
    std::string s = trf("Family %d. A technique of the same family as its target does %d%% more damage (damage.c:48-51, 170-172); a weapon of that family gives the same bonus to techniques that have no family of their own (damage.c:52-58).", family, mechFamilyBonusPercent());
    s += "\n" + trf("%d original Digimon share this family. The game names no family: the words are the Studio's, from their members and the Buster techniques.", it == familyCounts().end() ? 0 : it->second);
    return s;
}

void mechanicsReload() {
    gEvo = MechEvolutions();
    gGyms = MechGyms();
    gEvoRead = gGymsRead = false;
    gFormId.clear();
}

// ---- attributes ----

const char *mechElementName(int i) {
    switch (i) {
    case 0: return tr("Fire");
    case 1: return tr("Water");
    case 2: return tr("Ice");
    case 3: return tr("Wind");
    case 4: return tr("Thunder");
    case 5: return tr("Machine");
    case 6: return tr("Dark");
    default: return "";
    }
}

int mechElementWeakens(int i) {
    if (i < 0 || i >= kMechElements) return -1;
    return static_cast<int>(FIGHTSTG_opposedElements[i + kElementFirst]) - kElementFirst; // damage.c:24-29: boosting X weakens opposed[X]
}

int mechElementWeakenedBy(int i) {
    for (int j = 0; j < kMechElements; j++)
        if (mechElementWeakens(j) == i) return j;
    return -1;
}

int mechResistPercent(int resist) {
    // damage.c:141-150 (FIGHTSTG_computeMagicDamage), integer arithmetic as the game does it
    if (resist < 100) return 400 - resist * 3;
    if (resist >= 300) return 65 - resist / 20;
    return 125 - resist / 4;
}

int mechFamilyBonusPercent() { return 50; } // damage.c:49-51 "result += result / 2" (physical) and 170-172 (magic): half again
bool mechFamilyIsSome(int family) { return family >= kFamilyFirst; }

std::string mechStatName(const std::string &key) {
    if (key == "strength" || key == "attack") return tr("Strength");
    if (key == "defense") return tr("Defense");
    if (key == "spirit") return tr("Spirit");
    if (key == "wisdom") return tr("Wisdom");
    if (key == "speed") return tr("Speed");
    if (key == "charisma") return tr("Charisma");
    return key;
}

std::string mechAttributeBrief(const std::string &name) {
    if (name == "stats.strength" || name == "stats.attack") return tr("Physical damage");
    if (name == "stats.defense") return tr("Against physical damage");
    if (name == "stats.spirit") return tr("Magic damage, and against it");
    if (name == "stats.wisdom") return tr("Magic accuracy, statuses and heals");
    if (name == "stats.speed") return tr("Physical accuracy, evasion and running away");
    if (name == "stats.charisma") return tr("Not a battle stat; what it does is not proven");
    return "";
}

std::string mechAttributeAbout(const std::string &name) {
    if (name == "stats.strength" || name == "stats.attack")
        return tr("Physical damage: a physical technique's damage is its power times the attacker's Strength divided by the target's Defense (damage.c:99-107). An enemy's power is also scaled by the encounter's strength / 16.");
    if (name == "stats.defense") return tr("Against physical damage: the number a physical technique's damage is divided by (damage.c:99-107).");
    if (name == "stats.spirit")
        return tr("Magic damage, and against it: a magic technique's power is scaled by attacker's Spirit * 50 / target's Spirit + 50 percent, never under half or over twice the power (damage.c:131-139).");
    if (name == "stats.wisdom") return tr("Magic accuracy, statuses and heals (the game's own comment, battle.h:31).");
    if (name == "stats.speed") return tr("Physical accuracy, evasion and running away (the game's own comment, battle.h:32).");
    if (name == "stats.charisma")
        return tr("Not one of the five battle stats (battle.h:28-33). Equipment can add to it (stats.c:119). What it does is not proven here.");
    if (name.rfind("resistances.", 0) == 0) {
        const int i = std::atoi(name.c_str() + 12);
        if (i < 0 || i >= kMechElements) return "";
        const int w = mechElementWeakens(i), b = mechElementWeakenedBy(i);
        std::string s = trf("Resistance to %s (the game's element %d). Higher takes more off a magic technique of this element: 100 = no change, 0 = four times the damage, 300 or more = about half or less (damage.c:141-150).", mechElementName(i), i + kElementFirst);
        s += "\n" + trf("A Field item of this element strengthens its techniques and weakens %s ones (damage.c:16-34); %s Fields weaken this one.", mechElementName(w), mechElementName(b));
        return s;
    }
    return "";
}

// ---- the Digimon form's summary ----

MechSummary mechSummary(const RecordDoc &d) {
    MechSummary s;
    if (!d.isOpen() || !d.isDigimon()) return s;
    const char *keys[] = {"strength", "attack", "defense", "spirit", "wisdom", "speed", "charisma"};
    for (const char *k : keys) {
        const int f = d.fieldOf(std::string("stats.") + k);
        if (f < 0) continue;
        MechSummaryRow r;
        r.field = std::string("stats.") + k;
        r.label = mechStatName(k);
        r.original = d.original(f);
        r.result = d.result(f);
        r.about = mechAttributeAbout(r.field);
        s.stats.push_back(r);
    }
    for (int i = 0; i < kMechElements; i++) {
        const int f = d.fieldOf("resistances." + std::to_string(i));
        if (f < 0) continue;
        MechSummaryRow r;
        r.field = "resistances." + std::to_string(i);
        r.label = mechElementName(i);
        r.original = d.original(f);
        r.result = d.result(f);
        r.resistance = true;
        r.about = mechAttributeAbout(r.field);
        s.resistances.push_back(r);
    }
    const int ff = d.fieldOf("family");
    if (ff >= 0) {
        s.family = static_cast<int>(d.result(ff));
        s.originalFamily = d.original(ff);
        s.familyAbout = mechFamilyAbout(s.family);
    }
    return s;
}

namespace {

// One bar per value: the original as a thin tick, the result filled (amber when the mod changed it), scaled to the largest value of its group.
void drawBars(const std::vector<MechSummaryRow> &rows, bool editable) {
    long top = 100;
    for (const MechSummaryRow &r : rows) top = std::max(top, std::max(r.original, r.result));
    const float em = ImGui::GetFontSize();
    const float labelW = em * 6.5f, numW = em * 7.5f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    for (const MechSummaryRow &r : rows) {
        ImGui::PushID(r.field.c_str());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowH = ImGui::GetTextLineHeightWithSpacing();
        const float barW = std::max(em * 4, ImGui::GetContentRegionAvail().x - labelW - numW);
        const bool changed = r.result != r.original;
        dl->AddText(p, ImGui::GetColorU32(themeText()), r.label.c_str());
        const ImVec2 b0(p.x + labelW, p.y + rowH * 0.2f), b1(p.x + labelW + barW, p.y + rowH * 0.8f);
        dl->AddRectFilled(b0, b1, ImGui::GetColorU32(themeElevated()), 2.0f);
        const float fill = barW * static_cast<float>(r.result) / static_cast<float>(top);
        dl->AddRectFilled(b0, ImVec2(b0.x + std::min(fill, barW), b1.y), ImGui::GetColorU32(changed ? themeWarn() : themeAccent()), 2.0f);
        const float tick = b0.x + barW * static_cast<float>(r.original) / static_cast<float>(top);
        dl->AddLine(ImVec2(tick, p.y + rowH * 0.1f), ImVec2(tick, p.y + rowH * 0.9f), ImGui::GetColorU32(themeText()), 2.0f);
        const std::string value = changed ? trf("%ld  (was %ld)", r.result, r.original) : std::to_string(r.result);
        dl->AddText(ImVec2(p.x + labelW + barW + em * 0.5f, p.y), ImGui::GetColorU32(changed ? themeWarn() : themeTextMuted()), value.c_str());
        ImGui::InvisibleButton("##bar", ImVec2(labelW + barW + numW, rowH));
        if (ImGui::IsItemHovered() && !r.about.empty()) uiTooltipText((r.about + (editable ? "" : "")).c_str());
        ImGui::PopID();
    }
}

} // namespace

void drawMechanicsSummary(const MechSummary &s, bool editable) {
    if (!s.ok()) return;
    ImGui::TextColored(themeTextMuted(), "%s", tr("Stats"));
    ImGui::SameLine();
    uiHelpMarker(tr("The bars compare the result (filled; amber when the mod changes it) with the original value (the white tick). Hover a bar for what it does in a battle."));
    drawBars(s.stats, editable);
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Resistances"));
    drawBars(s.resistances, editable);
    ImGui::Spacing();
    const bool some = mechFamilyIsSome(s.family);
    const std::string chip = some ? mechFamilyLabel(s.family) + trf("  +%d%%", mechFamilyBonusPercent()) : mechFamilyLabel(s.family);
    uiBadge(chip.c_str(), some ? themeAccent() : themeTextMuted());
    if (ImGui::IsItemHovered() && !s.familyAbout.empty()) uiTooltipText(s.familyAbout.c_str());
    if (s.family != s.originalFamily) {
        ImGui::SameLine();
        ImGui::TextColored(themeWarn(), "%s", trf("(was %s)", mechFamilyLabel(static_cast<int>(s.originalFamily)).c_str()).c_str());
    }
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", tr("More in View > Mechanics."));
}

// ---- digivolutions ----

std::string mechStatByNumber(int stat) {
    switch (stat) {
    case 1: return tr("Strength");
    case 2: return tr("Defense");
    case 3: return tr("Spirit");
    case 4: return tr("Wisdom");
    case 5: return tr("Speed");
    case 6: return tr("Charisma");
    case 7: return tr("Level");
    default: break;
    }
    if (stat >= 8 && stat <= 14) return trf("%s resistance", mechElementName(stat - 8)); // evolutions.json "stat": 8-14 the seven resistances in the game's order
    return "";
}

int mechFormFighter(int rowPlusOne) {
    readFormIds();
    const auto it = gFormId.find(rowPlusOne);
    return it == gFormId.end() ? 0 : it->second;
}

std::string mechFormName(int rowPlusOne) {
    readFormIds();
    const auto it = gFormId.find(rowPlusOne);
    return it == gFormId.end() ? "" : recordDigimonName(it->second);
}

std::string mechEvoNeeds(const MechEvoRow &r) {
    std::string s;
    auto add = [&](const std::string &t) { s += (s.empty() ? "" : ", ") + t; };
    if (r.need1 > 0) add(evoNeedShort(mechFormName(r.need1), r.need1Level));
    if (r.need2 > 0) add(evoNeedShort(mechFormName(r.need2), r.need2Level));
    if (r.stat > 0) add(evoRequirementShort(r.stat, r.value));
    return s;
}

const MechEvolutions &mechEvolutions() {
    if (gEvoRead) return gEvo;
    gEvoRead = true;
    Table t;
    if (!readTable("evolutions", t)) return gEvo;
    for (int p = 0; p < 8; p++)
        for (int e = 0; e < 44; e++) { // evolutions.json "key": partner * 100 + entry, partner 0-7, entry 0-43
            const ExtJson *row = extJsonGet(t.rows(), std::to_string(p * 100 + e).c_str());
            if (row == nullptr) continue;
            MechEvoRow r;
            r.partner = p;
            r.entry = e;
            r.form = num(row, "digimon");
            r.need1 = num(row, "need1");
            r.need1Level = num(row, "need1Level", 1);
            r.need2 = num(row, "need2");
            r.need2Level = num(row, "need2Level", 1);
            r.stat = num(row, "stat");
            r.value = num(row, "value");
            if (r.form > 0) gEvo.used++;
            gEvo.rows.push_back(r);
        }
    gEvo.ok = !gEvo.rows.empty();
    return gEvo;
}

// ---- gyms ----

std::string mechTrainingEffect(const MechTraining &t) {
    if (t.stat >= 1 && t.stat <= 5) return trf("Raises %s", mechStatByNumber(t.stat).c_str()); // gym_trainings.json "stat": 1-5 a battle stat
    if (t.stat >= 8 && t.stat <= 14) {
        std::string s = trf("Raises %s", mechStatByNumber(t.stat).c_str());
        if (t.other >= 1 && t.other <= 5) s += "; " + trf("may lower %s", mechStatByNumber(t.other).c_str()); // "other": 1-5 a battle stat it may lower (half of the tries)
        else if (t.other == 15) s += "; " + std::string(tr("also raises the maximum HP"));
        else if (t.other == 16) s += "; " + std::string(tr("also raises the maximum MP"));
        return s;
    }
    return "";
}

const MechGyms &mechGyms() {
    if (gGymsRead) return gGyms;
    gGymsRead = true;
    Table tr_, costs, gains, losses, hpmp;
    if (!readTable("gym_trainings", tr_) || !readTable("gym_intensity_costs", costs) || !readTable("gym_stat_gains", gains) || !readTable("gym_stat_losses", losses) || !readTable("gym_hp_mp_gains", hpmp))
        return gGyms;
    const ExtJson *labels = extJsonGet(&tr_.doc, "labels");
    for (int gym = 0; gym < 14; gym++) // gym_trainings.json "key": gym * 100 + slot (0-15); the disc fills gyms 0-13
        for (int slot = 0; slot < 16; slot++) {
            const std::string key = std::to_string(gym * 100 + slot);
            const ExtJson *row = extJsonGet(tr_.rows(), key.c_str());
            if (row == nullptr || num(row, "id") == 0) continue;
            MechTraining t;
            t.gym = gym;
            t.slot = slot;
            t.id = num(row, "id");
            t.stat = num(row, "stat");
            t.other = num(row, "other");
            const ExtJson *l = labels != nullptr ? extJsonGet(labels, key.c_str()) : nullptr;
            if (l != nullptr && l->t == 1 && l->str != nullptr) t.label = l->str;
            gGyms.trainings.push_back(t);
            if (gGyms.gymNumbers.empty() || gGyms.gymNumbers.back() != gym) gGyms.gymNumbers.push_back(gym);
        }
    for (int i = 0; i < 3; i++) {
        gGyms.cost[i] = num(extJsonGet(costs.rows(), std::to_string(i).c_str()), "cost");
        gGyms.statLoss[i] = gainOf(extJsonGet(losses.rows(), std::to_string(i).c_str()));
    }
    for (int i = 0; i < 12; i++) gGyms.statGain[i] = gainOf(extJsonGet(gains.rows(), std::to_string(i).c_str()));
    for (int i = 0; i < 9; i++) gGyms.hpmpGain[i] = gainOf(extJsonGet(hpmp.rows(), std::to_string(i).c_str()));
    gGyms.ok = !gGyms.trainings.empty();
    return gGyms;
}

// ---- the window ----

namespace {

int gShotFrames = 0;
int gShotSection = 0; // 0 attributes, 1 digivolutions, 2 gyms: the section the screenshot opens (the others fold)

std::string gainText(const MechGain &g) { return g.range <= 1 ? std::to_string(g.base) : trf("%d to %d", g.base, g.base + g.range - 1); }

// A collapsible header with the muted `count` at the right edge (the same look as the Story guide's parts).
bool header(const char *id, const std::string &label, const std::string &count, bool open, int section = -1) {
    if (gShotFrames > 0 && section >= 0) ImGui::SetNextItemOpen(section == gShotSection, ImGuiCond_Always);
    else if (gShotFrames > 0 && section == -2) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    else if (open) ImGui::SetNextItemOpen(true, ImGuiCond_Appearing);
    const bool o = uiHeaderRow(id);
    const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    const float w = count.empty() ? 0.0f : ImGui::CalcTextSize(count.c_str()).x + ImGui::GetFontSize() * 0.6f;
    const float textY = lo.y + (hi.y - lo.y - ImGui::GetFontSize()) * 0.5f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(lo, ImVec2(hi.x - w - ImGui::GetFontSize() * 0.3f, hi.y), true);
    dl->AddText(ImVec2(lo.x + ImGui::GetTreeNodeToLabelSpacing(), textY), ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
    dl->PopClipRect();
    if (!count.empty()) dl->AddText(ImVec2(hi.x - w, textY), ImGui::GetColorU32(themeTextMuted()), count.c_str());
    return o;
}

void muted(const std::string &t) {
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
}

void drawAttributes() {
    muted(tr("The 13 numbers of a Digimon: six stats and seven resistances. Hover a name for what it does in a battle and where the game proves it (a file and line of the decomp)."));
    ImGui::Spacing();
    if (ImGui::BeginTable("##stats", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Stat"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(tr("What it does in a battle (hover for the rule)"), ImGuiTableColumnFlags_WidthStretch, 2.4f);
        ImGui::TableHeadersRow();
        for (const char *k : {"strength", "defense", "spirit", "wisdom", "speed", "charisma"}) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(mechStatName(k).c_str());
            if (ImGui::IsItemHovered()) uiTooltipText((mechAttributeAbout(std::string("stats.") + k) + "\n(stats." + k + ")").c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", mechAttributeBrief(std::string("stats.") + k).c_str());
            if (ImGui::IsItemHovered()) uiTooltipText(mechAttributeAbout(std::string("stats.") + k).c_str());
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Resistances and elements"));
    ImGui::SameLine();
    uiHelpMarker(tr("The seven resistances are the seven elements, in the game's order. A Field item strengthens its element and weakens the one in the second column (the pairs are read from the game's own table, damage.c:6-10, with the port's fix G1). A technique with no element gets no boost."));
    if (ImGui::BeginTable("##elements", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Resistance"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(tr("Its Field weakens"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(tr("Weakened by"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < kMechElements; i++) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(mechElementName(i));
            if (ImGui::IsItemHovered()) uiTooltipText((mechAttributeAbout("resistances." + std::to_string(i)) + "\n(resistances." + std::to_string(i) + ")").c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(mechElementName(mechElementWeakens(i)));
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(mechElementName(mechElementWeakenedBy(i)));
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("What a resistance does to magic damage"));
    if (ImGui::BeginTable("##curve", 7, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame)) {
        const int points[] = {0, 50, 100, 200, 300, 500, 999};
        for (int p : points) ImGui::TableSetupColumn(std::to_string(p).c_str());
        ImGui::TableHeadersRow();
        ImGui::TableNextRow();
        int c = 0;
        for (int p : points) {
            ImGui::TableSetColumnIndex(c++);
            ImGui::Text("%d%%", mechResistPercent(p));
        }
        ImGui::EndTable();
    }
    muted(tr("Percent of the damage that gets through, by resistance (damage.c:141-150). Physical techniques that have an element use another formula (damage.c:63-67) that is not summarized here."));
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Family"));
    muted(trf("A technique whose family is the target's does %d%% more damage; so does a weapon of that family when the technique has none (damage.c:48-58, 170-172). Families are the numbers 2 and up (battle.h:36-39); the game does not name them.", mechFamilyBonusPercent()));
}

void openTable(const StageBrowser *b, const char *table) {
    std::string src;
    if (b != nullptr && b->selectedMod >= 0 && b->selectedMod < modsReportCount()) src = modsReportAt(b->selectedMod)->name;
    tableEditorRequest(src, table);
}

void drawDigivolutions(const StageBrowser *b) {
    const MechEvolutions &e = mechEvolutions();
    if (!e.ok) {
        uiEmptyHint(ICON_INFO, tr("The game's data is not exported: open the Studio with the game's disc first."));
        return;
    }
    muted(tr("After every battle in which a partner earned experience, the game reads the partner's list in order and teaches the first entry it qualifies for and has not learned yet: one form per report. An entry asks for up to two earlier forms at a level and one stat of the partner itself (evolutions.json notes)."));
    muted(trf("The original game has %d entries for each of the 8 partners; %d of the %d name a form.", 44, e.used, static_cast<int>(e.rows.size())));
    ImGui::BeginDisabled(b == nullptr);
    if (ImGui::Button((std::string(ICON_GRID_2X2) + "  " + tr("Open the evolutions table") + "###mechevotable").c_str())) openTable(b, "evolutions");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Opens the table editor on the original entries (or on the selected mod's patch of them). A mod's own partner has its links in Partners > the partner > Forms and evolution."));
    ImGui::Spacing();
    for (int p = 0; p < 8; p++) {
        int used = 0;
        for (const MechEvoRow &r : e.rows)
            if (r.partner == p && r.form > 0) used++;
        ImGui::PushID(p);
        if (header("###evopartner", trf("Partner %d: %s", p + 1, mechFormName(p + 1).c_str()), trf("%d entries", used), false, p == 0 ? -2 : -1)) { // the partners' first forms are DIGIMON_DATA rows 0-7 (test_profile.cpp kFormIds, digimon.c)
            for (const MechEvoRow &r : e.rows) {
                if (r.partner != p || r.form == 0) continue;
                const std::string needs = mechEvoNeeds(r);
                ImGui::PushID(r.entry);
                ImGui::Indent(ImGui::GetFontSize() * 0.6f);
                ImGui::TextUnformatted(mechFormName(r.form).c_str());
                ImGui::SameLine();
                ImGui::TextColored(themeTextMuted(), "%s", needs.empty() ? tr("no requirement") : needs.c_str());
                ImGui::Unindent(ImGui::GetFontSize() * 0.6f);
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
}

void drawGyms(const StageBrowser *b) {
    const MechGyms &g = mechGyms();
    if (!g.ok) {
        uiEmptyHint(ICON_INFO, tr("The game's data is not exported: open the Studio with the game's disc first."));
        return;
    }
    muted(tr("A gym lists up to 12 trainings. Each raises one stat; a resistance training may also lower a battle stat or raise the maximum HP or MP. The gym asks training points (TP) for the intensity you choose. The tables hold no time per training: the length of an animation is its timeline in Art."));
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Cost of an intensity, in training points"));
    muted(trf("Intensity 1: %d    Intensity 2: %d    Intensity 3: %d  (gym_intensity_costs)", g.cost[0], g.cost[1], g.cost[2]));
    ImGui::TextColored(themeTextMuted(), "%s", tr("What a try adds to a battle stat"));
    if (ImGui::BeginTable("##gains", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Trainings"), ImGuiTableColumnFlags_WidthStretch, 2.6f);
        for (int i = 1; i <= 3; i++) ImGui::TableSetupColumn(trf("Intensity %d", i).c_str(), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        for (int kind = 0; kind < 2; kind++)
            for (int bonus = 0; bonus < 2; bonus++) { // gym_stat_gains.json "key": column = kind * 6 + bonus * 3 + intensity; kind 0 = trainings 1-12, kind 1 = 13-24
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted((std::string(kind == 0 ? tr("Trainings 1-12") : tr("Trainings 13-24")) + (bonus ? " + " + std::string(tr("bonus try")) : std::string())).c_str());
                for (int i = 0; i < 3; i++) {
                    ImGui::TableSetColumnIndex(i + 1);
                    ImGui::TextUnformatted(gainText(g.statGain[kind * 6 + bonus * 3 + i]).c_str());
                }
            }
        ImGui::EndTable();
    }
    muted(tr("A random number in the range is added to the stat on every try (gym_stat_gains). Resistance trainings use gym_resist_gains, chosen by the partner's resistance growth and how high the resistance already is."));
    ImGui::Spacing();
    ImGui::BeginDisabled(b == nullptr);
    if (ImGui::Button((std::string(ICON_GRID_2X2) + "  " + tr("Open the gym trainings table") + "###mechgymtable").c_str())) openTable(b, "gym_trainings");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Opens the table editor on the original gyms (or on the selected mod's patch). The training animations are edited in Art > Gym training."));
    ImGui::Spacing();
    for (const int gym : g.gymNumbers) {
        int n = 0;
        for (const MechTraining &t : g.trainings) n += t.gym == gym;
        ImGui::PushID(gym);
        if (header("###gym", gym == 0 ? std::string(tr("Gym 0: the row the game reads for an unknown gym")) : trf("Gym %d", gym), trf("%d trainings", n), false, gym == 1 ? -2 : -1)) {
            for (const MechTraining &t : g.trainings) {
                if (t.gym != gym) continue;
                ImGui::Indent(ImGui::GetFontSize() * 0.6f);
                ImGui::TextUnformatted((t.label.empty() ? trf("Training %d", t.id) : t.label).c_str());
                ImGui::SameLine();
                ImGui::TextColored(themeTextMuted(), "%s", mechTrainingEffect(t).c_str());
                ImGui::Unindent(ImGui::GetFontSize() * 0.6f);
            }
        }
        ImGui::PopID();
    }
}

} // namespace

void mechanicsRequestShot(int section) {
    gShotSection = section;
    panelOpen(PANEL_MECHANICS) = true;
    gShotFrames = 12;
}

void drawMechanicsGuide(const StageBrowser *browser) {
    if (!panelOpen(PANEL_MECHANICS)) return;
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, ImGui::GetFontSize() * 30), ImGuiCond_FirstUseEver);
    if (gShotFrames > 0) ImGui::SetNextWindowFocus();
    if (!ImGui::Begin(trId(kMechanicsWindow), &panelOpen(PANEL_MECHANICS))) {
        ImGui::End();
        return;
    }
    muted(tr("How the game's numbers work, for the Digimon, evolutions and gyms you edit. Values come from the game's own tables; rules cite the decomp. Read-only."));
    ImGui::Spacing();
    if (header("###mechattr", tr("Attributes"), tr("6 stats, 7 resistances"), true, 0)) drawAttributes();
    if (header("###mechevo", tr("Digivolutions"), "", false, 1)) drawDigivolutions(browser);
    if (header("###mechgym", tr("Gyms"), "", false, 2)) drawGyms(browser);
    if (gShotFrames > 0) gShotFrames--;
    ImGui::End();
}
