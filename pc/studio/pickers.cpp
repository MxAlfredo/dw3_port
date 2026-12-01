// The pickers; see pickers.h.
#include "pickers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "actor_kinds.h"
#include "behaviour.h"
#include "edit_commands.h"
#include "emotes.h"
#include "imgui.h"
#include "kick_tree.h"
#include "theme.h"
#include "previews.h"
#include "thumbs.h"
#include "i18n.h"

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
}

namespace {

std::string gShotSearch;        // the search the screenshot opens the picker with
std::string gShotKind;          // "character" or "encounter" while a screenshot waits for that picker
bool gShotOpened = false;
int gShotFrames = 0;

std::string lowerText(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A picture fitted in a box, centred, pixels kept square (a whole-number zoom when it fits).
void drawFitted(ImDrawList *dl, const std::string &png, ImVec2 min, ImVec2 size) {
    const Thumb *t = thumbGet(png);
    if (t == nullptr || t->w <= 0 || t->h <= 0) {
        dl->AddRect(min, ImVec2(min.x + size.x, min.y + size.y), IM_COL32(90, 90, 100, 255));
        return;
    }
    float scale = std::min(size.x / t->w, size.y / t->h);
    if (scale >= 2.0f) scale = std::floor(scale);
    ImVec2 s(t->w * scale, t->h * scale);
    ImVec2 a(min.x + (size.x - s.x) * 0.5f, min.y + (size.y - s.y) * 0.5f);
    dl->AddImage(static_cast<ImTextureID>(t->tex), a, ImVec2(a.x + s.x, a.y + s.y));
}

std::string currentCharacterText(const CoreItem &it, int *id, std::string *sprite) {
    const ExtJson *c = extJsonGet(&it.rest, "character"), *s = extJsonGet(&it.rest, "sprite");
    *id = c != nullptr && c->t == 0 ? static_cast<int>(c->num) : -1;
    *sprite = s != nullptr && s->t == 1 && s->str != nullptr ? s->str : "";
    return "";
}

// ---- the character picker -------------------------------------------------------------------------------------------------

struct CharacterPicker {
    char search[64] = "";
    std::vector<int> shown;      // indexes in catalogue().looks that match the search: the characters, then (shownOther) the effects, partners and objects
    std::vector<int> shownOther; // the matching looks of another kind than Character (actor_kinds.h): the "Effects and emotes" section
    std::string shownFor = "\x01"; // the search `shown` was made for
    int chosen = -2;             // an index chosen this frame, -2 none
};
CharacterPicker gChar;

// What the tooltip says about a look: its label, where the name comes from, the sprite folder and the characters that have it.
std::string lookTooltip(const Catalogue &cat, const CharacterLook &l) {
    const CharacterEntry &e = cat.characters[l.first];
    std::string t = l.label;
    if (e.id < 0) return e.label;
    if (actorKindIsOther(l.kind)) t += std::string("\n") + actorKindLine(l.kind) + "\n" + actorKindExplain(l.kind);
    using From = CharacterEntry::NameFrom;
    switch (e.nameFrom) {
    case From::Partner: t += std::string("\n") + tr("from the partner"); break;
    case From::PartnerSprite: t += std::string("\n") + tr("from the partner whose field sprite it is"); break;
    case From::Talks: t += std::string("\n") + trf("from its talks (%d of %d)", e.nameVotes, e.nameTotal); break;
    case From::Disagree: t += std::string("\n") + trf("its talks name it many ways (best %d of %d)", e.nameVotes, e.nameTotal); break;
    case From::None: t += std::string("\n") + tr("no talk names it"); break;
    }
    if (!l.folder.empty()) t += std::string("\n") + trf("sprite: %s", l.folder.c_str());
    if (l.ids.size() > 1) {
        std::string ids;
        for (int id : l.ids) ids += (ids.empty() ? "" : ", ") + std::to_string(id);
        t += std::string("\n") + trf("also: %s", ids.c_str());
        t += std::string("\n") + tr("They look exactly the same: the game keeps only the sprite per character.");
    } else if (!l.ids.empty()) {
        t += std::string("\n") + (playerLookName(l.ids.front()) != nullptr ? std::string(playerLookName(l.ids.front())) : trf("character %d", l.ids.front()));
    }
    return t;
}

void drawCharacterGrid(CharacterPicker &p, const Catalogue &cat, int currentLook) {
    std::string q = lowerText(p.search);
    if (q != p.shownFor) {
        pickerSections(q, p.shown, p.shownOther);
        p.shownFor = q;
    }
    const float em = ImGui::GetFontSize();
    const ImVec2 cell(em * 6.5f, em * 6.6f), pic(em * 5.5f, em * 4.0f);
    ImGui::BeginChild("grid", ImVec2(0, 0), ImGuiChildFlags_Borders);
    int cols = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (cell.x + ImGui::GetStyle().ItemSpacing.x)));
    int rows = (static_cast<int>(p.shown.size()) + cols - 1) / cols;
    ImGuiListClipper clip;
    clip.Begin(rows, cell.y + ImGui::GetStyle().ItemSpacing.y);
    while (clip.Step()) {
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
            for (int c = 0; c < cols; c++) {
                int at = r * cols + c;
                if (at >= static_cast<int>(p.shown.size())) break;
                int index = p.shown[at];
                const CharacterLook &l = cat.looks[index];
                if (c > 0) ImGui::SameLine();
                ImGui::PushID(index);
                ImVec2 pos = ImGui::GetCursorScreenPos();
                bool clicked = ImGui::Selectable("##cell", index == currentLook, 0, cell);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                drawFitted(dl, l.thumbPng, ImVec2(pos.x + (cell.x - pic.x) * 0.5f, pos.y + 2), pic);
                ImVec2 textMin(pos.x + 2, pos.y + pic.y + 4), textMax(pos.x + cell.x - 2, pos.y + cell.y);
                dl->PushClipRect(textMin, textMax, true);
                dl->AddText(textMin, ImGui::GetColorU32(ImGuiCol_Text), l.label.c_str()); // a mod's sprite: its short name; the tooltip has the whole key
                std::string caption = l.folder;
                if (l.ids.size() > 1) caption = std::to_string(l.ids.front()) + " +" + std::to_string(l.ids.size() - 1);
                else if (l.ids.size() == 1 && l.folder.empty()) caption = std::to_string(l.ids.front());
                if (!caption.empty()) dl->AddText(ImVec2(textMin.x, textMin.y + ImGui::GetTextLineHeight()), ImGui::GetColorU32(ImGuiCol_TextDisabled), caption.c_str());
                dl->PopClipRect();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s", lookTooltip(cat, l).c_str(), l.thumbPng.empty() ? "\n" : "", l.thumbPng.empty() ? tr("(no sprite to show)") : "");
                ImGui::PopID();
                if (clicked) p.chosen = index;
            }
        }
    }
    // the scripted effects (emotes.cpp): pictures of the game's common sheet that an event script shows; they are not placed, so they list under the same header
    std::vector<const ScriptedEffect *> effects;
    for (const ScriptedEffect &e : scriptedEffects())
        if (q.empty() || lowerText(e.name).find(q) != std::string::npos || lowerText(tr(e.name)).find(q) != std::string::npos) effects.push_back(&e);
    if (p.shown.empty() && p.shownOther.empty() && effects.empty()) ImGui::TextDisabled(tr("Nothing matches \"%s\"."), p.search);
    if (!p.shownOther.empty() || !effects.empty()) { // the section after the characters: things that are not a character to talk to; placing one works the same
        ImGui::Spacing();
        ImGui::SeparatorText(tr("Effects and emotes"));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", tr("Not characters to talk to: they follow the player, show for a moment, are objects or are the player's own looks (which draw nothing as an actor). Placing the others works like any character."));
        ImGui::PopStyleColor();
        const float rowH = em * 3.2f, thumb = em * 2.8f;
        for (int index : p.shownOther) {
            const CharacterLook &l = cat.looks[index];
            ImGui::PushID(index);
            ImVec2 pos = ImGui::GetCursorScreenPos();
            float w = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
            bool clicked = ImGui::Selectable("##other", index == currentLook, 0, ImVec2(w, rowH));
            ImDrawList *dl = ImGui::GetWindowDrawList();
            drawFitted(dl, l.thumbPng, ImVec2(pos.x + 2, pos.y + (rowH - thumb) * 0.5f), ImVec2(thumb, thumb));
            ImVec2 textMin(pos.x + thumb + em * 0.6f, pos.y + em * 0.5f);
            dl->PushClipRect(textMin, ImVec2(pos.x + w - 2, pos.y + rowH), true);
            dl->AddText(textMin, ImGui::GetColorU32(ImGuiCol_Text), l.label.c_str());
            dl->AddText(ImVec2(textMin.x, textMin.y + ImGui::GetTextLineHeight() + 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), actorKindLine(l.kind));
            dl->PopClipRect();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s", lookTooltip(cat, l).c_str(), l.thumbPng.empty() ? "\n" : "", l.thumbPng.empty() ? tr("(no sprite to show)") : "");
            ImGui::PopID();
            if (clicked) p.chosen = index;
        }
        if (!effects.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("%s", tr("Scripted effects: shown by an event script, not placed"));
            const float box = em * 3.2f;
            for (size_t k = 0; k < effects.size(); k++) {
                const ScriptedEffect &e = *effects[k];
                ImGui::PushID(1000 + static_cast<int>(k));
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(box, box));
                const KickTree *tex = fieldComFrameTexture(e.frame); // composed from the player's data, with the frame's true palette
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(pos, ImVec2(pos.x + box, pos.y + box), IM_COL32(48, 52, 64, 255));
                if (tex != nullptr && tex->w > 0 && tex->h > 0) {
                    float zoom = std::min((box - 4) / tex->w, (box - 4) / tex->h);
                    if (zoom >= 1.0f) zoom = std::floor(zoom);
                    const ImVec2 sz(tex->w * zoom, tex->h * zoom), a(pos.x + (box - sz.x) * 0.5f, pos.y + (box - sz.y) * 0.5f);
                    dl->AddImage(static_cast<ImTextureID>(tex->tex), a, ImVec2(a.x + sz.x, a.y + sz.y));
                }
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextUnformatted(tr(e.name));
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(tr(e.use));
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
                ImGui::EndGroup();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
}

void characterPopup(StageView &v, const CoreItem &actor, bool open) {
    const Catalogue &cat = catalogue();
    const std::string kPopup = std::string(tr("Choose a character")) + "###choose-character";
    if (open) {
        std::snprintf(gChar.search, sizeof gChar.search, "%s", gShotKind == "character" ? gShotSearch.c_str() : "");
        gChar.shownFor = "\x01";
        ImGui::OpenPopup(kPopup.c_str());
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 44, ImGui::GetFontSize() * 34), ImGuiCond_Appearing);
    ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(kPopup.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
    int id;
    std::string sprite;
    currentCharacterText(actor, &id, &sprite);
    const CharacterEntry *now = findCharacter(cat, id, sprite, v.mod);
    int currentLook = now != nullptr ? now->look : -1;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##search", tr("search by name or number"), gChar.search, sizeof gChar.search);
    ImGui::SameLine();
    int shownCharacters = 0;
    for (const std::vector<int> *list : {&gChar.shown, &gChar.shownOther})
        for (int i : *list) shownCharacters += std::max<int>(1, static_cast<int>(cat.looks[i].ids.size()));
    ImGui::TextDisabled(tr("%d looks (%d characters)"), static_cast<int>(gChar.shown.size() + gChar.shownOther.size()), shownCharacters);
    ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFontSize() * 5);
    bool close = ImGui::Button(trId("Close"), ImVec2(ImGui::GetFontSize() * 5, 0));
    if (cat.characters.empty()) {
        ImGui::TextWrapped("%s", tr("No characters to show. Export the game's data first: run the game once with your disc (or boot <disc> --export-all), then reopen this window."));
    } else {
        gChar.chosen = -2;
        drawCharacterGrid(gChar, cat, currentLook);
    }
    if (gShotKind == "character") gShotFrames++;
    if (gChar.chosen >= 0) {
        std::unique_ptr<EditCommand> cmd = makeSetCharacterCommand(v, v.selected, characterForLook(cat, cat.looks[gChar.chosen], id));
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
        close = true;
    }
    if (close || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// ---- the encounter picker -------------------------------------------------------------------------------------------------

struct EncounterPicker {
    char search[64] = "";
    std::vector<int> shown;
    std::string shownFor = "\x01";
    int hovered = -1;
    bool form = false;           // the "new encounter" form instead of the list
    // the form
    char name[64] = "";
    std::vector<EnemyChoice> enemies;
    int ambush = 0, kind = 1, money = 0, exp = 0, digimonExp = 0;
    std::string formError, note;
    char enemySearch[48] = "";
};
EncounterPicker gEnc;

void membersText(const EncounterEntry &e) {
    const float side = ImGui::GetFontSize() * 3.f;
    for (size_t i = 0; i < e.members.size(); i++) { // W28: each enemy with its model at rest
        ImGui::PushID(static_cast<int>(i));
        if (i < e.enemyRefs.size() && !e.enemyRefs[i].empty()) previewStatic(e.enemyRefs[i], e.mod, false, side);
        else ImGui::Dummy(ImVec2(side, side));
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (side - ImGui::GetTextLineHeight()) / 2);
        ImGui::TextUnformatted(e.members[i].c_str());
        ImGui::PopID();
    }
    if (e.members.empty()) ImGui::TextDisabled("%s", tr("(no enemies listed)"));
}

// A row of the game's field_enemies table, picked from a searchable list.
bool enemyCombo(const char *label, EnemyChoice &e, const Catalogue &cat) {
    std::string preview = e.fighter > 0 ? e.name + "  " + trf("Lv %d", e.level) : std::string(tr("(none)"));
    bool changed = false;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
    if (ImGui::BeginCombo(label, preview.c_str())) {
        ImGui::InputTextWithHint("##s", tr("search"), gEnc.enemySearch, sizeof gEnc.enemySearch);
        std::string q = lowerText(gEnc.enemySearch);
        ImGui::BeginChild("list", ImVec2(ImGui::GetFontSize() * 18, ImGui::GetFontSize() * 14));
        for (const EnemyChoice &c : cat.enemies) {
            std::string text = c.name + "  " + trf("Lv %d", c.level) + "  " + trf("(HP %d)", c.hp);
            if (!q.empty() && lowerText(text).find(q) == std::string::npos) continue;
            ImGui::PushID(c.row);
            if (ImGui::Selectable(text.c_str(), c.row == e.row)) {
                e = c;
                changed = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::EndCombo();
    }
    return changed;
}

bool drawNewEncounterForm(const Catalogue &cat, const std::string &mod, std::string &madeKey) {
    bool made = false;
    ImGui::TextWrapped(tr("A new encounter of the mod \"%s\". It is written to the mod's tables/field_encounters.json right away (this part is not in Edit > Undo)."), mod.c_str());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
    ImGui::InputTextWithHint(trId("name"), tr("e.g. meadow-numemon"), gEnc.name, sizeof gEnc.name);
    if (gEnc.enemies.empty()) gEnc.enemies.push_back(cat.enemies.empty() ? EnemyChoice() : cat.enemies.front());
    ImGui::SeparatorText(tr("Enemies"));
    for (size_t i = 0; i < gEnc.enemies.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        enemyCombo(trId("enemy"), gEnc.enemies[i], cat);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        ImGui::InputInt(trId("level"), &gEnc.enemies[i].level, 1, 5);
        gEnc.enemies[i].level = std::clamp(gEnc.enemies[i].level, 1, 99);
        if (gEnc.enemies.size() > 1) {
            ImGui::SameLine();
            if (ImGui::Button(trId("Remove"))) {
                gEnc.enemies.erase(gEnc.enemies.begin() + static_cast<long>(i));
                ImGui::PopID();
                break;
            }
        }
        ImGui::PopID();
    }
    if (gEnc.enemies.size() < 3 && ImGui::Button(trId("+ enemy"))) gEnc.enemies.push_back(gEnc.enemies.back());
    ImGui::SeparatorText(tr("Rewards and rules"));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputInt(trId("money"), &gEnc.money, 10, 100);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputInt(trId("exp"), &gEnc.exp, 5, 50);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputInt(trId("digimon exp"), &gEnc.digimonExp, 5, 50);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputInt(trId("ambush chance"), &gEnc.ambush, 1, 10);
    gEnc.money = std::clamp(gEnc.money, 0, 9999999);
    gEnc.exp = std::clamp(gEnc.exp, 0, 999999);
    gEnc.digimonExp = std::clamp(gEnc.digimonExp, 0, 9999999);
    gEnc.ambush = std::clamp(gEnc.ambush, 0, 255);
    if (ImGui::Button(trId("Create encounter"))) {
        NewEncounter n;
        n.mod = mod;
        n.name = gEnc.name;
        n.enemies = gEnc.enemies;
        n.ambushChance = gEnc.ambush;
        n.kind = gEnc.kind;
        n.money = gEnc.money;
        n.exp = gEnc.exp;
        n.digimonExp = gEnc.digimonExp;
        if (addModEncounter(n, madeKey, gEnc.formError)) {
            gEnc.formError.clear();
            made = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(trId("Back to the list"))) gEnc.form = false;
    if (!gEnc.formError.empty()) ImGui::TextColored(themeError(), "%s", gEnc.formError.c_str());
    return made;
}

bool encounterPopup(const std::string &current, const std::string &mod, std::string &chosen, bool open) {
    const std::string kPopup = std::string(tr("Choose an encounter")) + "###choose-encounter";
    bool picked = false;
    if (open) {
        gEnc = EncounterPicker();
        if (gShotKind == "encounter") std::snprintf(gEnc.search, sizeof gEnc.search, "%s", gShotSearch.c_str());
        ImGui::OpenPopup(kPopup.c_str());
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 44, ImGui::GetFontSize() * 30), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(kPopup.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) return false;
    const Catalogue &cat = catalogue();
    if (gShotKind == "encounter") gShotFrames++;
    bool close = false;
    if (gEnc.form) {
        std::string made;
        if (drawNewEncounterForm(cat, mod, made)) {
            chosen = made;
            picked = true;
            close = true;
        }
    } else {
        if (!cat.exported && cat.encounters.empty()) {
            ImGui::TextWrapped("%s", tr("No encounters to show. Export the game's data first: run the game once with your disc (or boot <disc> --export-all), then reopen this window."));
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##search", tr("search by Digimon or number"), gEnc.search, sizeof gEnc.search);
        ImGui::SameLine();
        if (ImGui::Button(trId("New encounter..."))) {
            gEnc.form = true;
            gEnc.formError.clear();
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFontSize() * 5);
        if (ImGui::Button(trId("Close"), ImVec2(ImGui::GetFontSize() * 5, 0))) close = true;
        std::string q = lowerText(gEnc.search);
        if (q != gEnc.shownFor) {
            gEnc.shown.clear();
            for (size_t i = 0; i < cat.encounters.size(); i++)
                if (q.empty() || cat.encounters[i].search.find(q) != std::string::npos) gEnc.shown.push_back(static_cast<int>(i));
            gEnc.shownFor = q;
        }
        float listW = ImGui::GetContentRegionAvail().x * 0.62f;
        ImGui::BeginChild("list", ImVec2(listW, 0), ImGuiChildFlags_Borders);
        gEnc.hovered = -1;
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(gEnc.shown.size()));
        while (clip.Step()) {
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
                int index = gEnc.shown[r];
                const EncounterEntry &e = cat.encounters[index];
                std::string row = (e.source == "game" ? "#" + e.key : e.key) + "  " + e.title;
                ImGui::PushID(index);
                if (ImGui::Selectable(row.c_str(), e.key == current)) {
                    chosen = e.key;
                    picked = true;
                    close = true;
                }
                if (ImGui::IsItemHovered()) gEnc.hovered = index;
                ImGui::PopID();
            }
        }
        if (gEnc.shown.empty()) ImGui::TextDisabled(tr("Nothing matches \"%s\"."), gEnc.search);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("detail", ImVec2(0, 0), ImGuiChildFlags_Borders);
        const EncounterEntry *show = gEnc.hovered >= 0 ? &cat.encounters[gEnc.hovered] : findEncounter(cat, current);
        if (show == nullptr && gEnc.hovered < 0 && !gEnc.shown.empty()) show = &cat.encounters[gEnc.shown.front()];
        if (show != nullptr) {
            ImGui::TextWrapped("%s", show->key.c_str());
            ImGui::TextDisabled("%s", show->source == "game" ? tr("the game's encounter") : trf("mod %s", show->source.c_str()).c_str());
            ImGui::SeparatorText(tr("Enemies"));
            membersText(*show);
        } else {
            ImGui::TextDisabled("%s", tr("Point at an encounter to see who is in it."));
        }
        ImGui::EndChild();
    }
    if (close || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return picked;
}

// ---- the file the form writes ---------------------------------------------------------------------------------------------

std::string modDirOf(const std::string &mod) {
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (mod == r->name && r->dir[0] != '\0') return r->dir;
    }
    return "";
}

std::string rowJson(const NewEncounter &e) {
    std::string t = "{\"enemies\": [";
    for (size_t i = 0; i < e.enemies.size(); i++) {
        const EnemyChoice &c = e.enemies[i];
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s{\"enemy\": %d, \"level\": %d, \"hp\": %d, \"mp\": %d, \"strength\": %d}", i ? ", " : "", c.fighter, c.level, c.hp, c.mp, c.strength);
        t += buf;
    }
    char tail[200];
    std::snprintf(tail, sizeof tail, "], \"ambushChance\": %d, \"kind\": %d, \"rewards\": {\"money\": %d, \"exp\": %d, \"digimonExp\": %d}}", e.ambushChance, e.kind, e.money, e.exp, e.digimonExp);
    return t + tail;
}

ExtJson parseText(const std::string &text, bool &ok) {
    ExtJson j{};
    ok = extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0;
    return j;
}

} // namespace

// ---- commands -------------------------------------------------------------------------------------------------------------

std::unique_ptr<EditCommand> makeSetCharacterCommand(const StageView &v, ItemRef actor, const CharacterEntry &who) {
    const CharacterEntry copy = who;
    return makeEditItemCommand(v, actor, trf("set character of %s", itemTitle(v, actor).c_str()), [copy](CoreItem &c) {
        if (copy.id >= 0) {
            itemSetRestNumber(c, "character", copy.id);
            itemRemoveRest(c, "sprite");
        } else {
            itemSetRestString(c, "sprite", copy.sprite.c_str());
            itemRemoveRest(c, "character");
        }
    });
}

std::unique_ptr<EditCommand> makeSetEncounterCommand(const StageView &v, ItemRef battle, size_t slot, const std::string &key) {
    return makeEditItemCommand(v, battle, trf("set encounter of %s", itemTitle(v, battle).c_str()), [slot, key](CoreItem &c) {
        std::vector<BattleSlot> s = battleSlots(c);
        if (slot >= s.size()) return;
        s[slot].encounter = key;
        battleSetSlots(c, s);
    });
}

// Adds the row "<mod>:<name>" (rowText: the row as JSON) to <mod>/tables/<table>.json, making the file when the mod has none; false with a reason when the
// row exists or the file cannot be written. Written at once; not part of the stage's undo history.
bool addModTableRow(const std::string &mod, const char *table, const char *format, const std::string &name, const std::string &rowText, std::string &key, std::string &why) {
    namespace fs = std::filesystem;
    std::string dir = modDirOf(mod);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    key = mod + ":" + name;
    fs::path file = fs::path(dir) / "tables" / (std::string(table) + ".json");
    std::string text = std::string("{\"format\": \"") + format + "\", \"rows\": {}}";
    std::error_code ec;
    if (fs::exists(file, ec)) {
        std::ifstream f(file, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        text = ss.str();
    }
    bool ok = false;
    ExtJson root = parseText(text, ok);
    if (!ok) {
        why = trf("tables/%s.json of the mod is not valid JSON", table);
        return false;
    }
    ExtJson *rows = nullptr;
    for (int i = 0; i < root.n; i++)
        if (root.keys != nullptr && root.keys[i] != nullptr && std::strcmp(root.keys[i], "rows") == 0 && root.v[i].t == 2) rows = &root.v[i];
    for (int i = 0; rows != nullptr && i < rows->n; i++)
        if (std::strcmp(rows->keys[i], key.c_str()) == 0) {
            extJsonFree(&root);
            why = trf("\"%s\" already exists in this mod", key.c_str());
            return false;
        }
    bool rowOk = false;
    ExtJson row = parseText(rowText, rowOk);
    if (rows == nullptr || !rowOk) {
        extJsonFree(&root);
        if (rowOk) extJsonFree(&row);
        why = trf("the mod's tables/%s.json has no \"rows\" object", table);
        return false;
    }
    char **keys = static_cast<char **>(std::realloc(rows->keys, sizeof(char *) * static_cast<size_t>(rows->n + 1)));
    ExtJson *vals = static_cast<ExtJson *>(std::realloc(rows->v, sizeof(ExtJson) * static_cast<size_t>(rows->n + 1)));
    char *keyCopy = static_cast<char *>(std::malloc(key.size() + 1));
    if (keys == nullptr || vals == nullptr || keyCopy == nullptr) {
        extJsonFree(&root);
        extJsonFree(&row);
        why = tr("out of memory");
        return false;
    }
    std::memcpy(keyCopy, key.c_str(), key.size() + 1);
    keys[rows->n] = keyCopy;
    vals[rows->n] = row;
    rows->keys = keys;
    rows->v = vals;
    rows->n++;
    char *out = nullptr;
    size_t len = 0;
    bool written = false;
    if (extJsonWrite(&root, &out, &len) == 0) {
        fs::create_directories(file.parent_path(), ec);
        fs::path tmp = file;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary);
            f.write(out, static_cast<std::streamsize>(len));
            written = f.good();
        }
        if (written) {
            fs::rename(tmp, file, ec);
            written = !ec;
        }
        std::free(out);
    }
    extJsonFree(&root);
    if (!written) {
        why = trf("could not write %s", file.string().c_str());
        return false;
    }
    return true;
}

bool removeModTableRow(const std::string &mod, const char *table, const std::string &name, std::string &why) {
    namespace fs = std::filesystem;
    const std::string dir = modDirOf(mod);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    const fs::path file = fs::path(dir) / "tables" / (std::string(table) + ".json");
    std::error_code ec;
    if (!fs::exists(file, ec)) return true; // no table, no row
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    in.close();
    bool ok = false;
    ExtJson root = parseText(ss.str(), ok);
    if (!ok) {
        why = trf("tables/%s.json of the mod is not valid JSON", table);
        return false;
    }
    const std::string key = mod + ":" + name;
    bool removed = false;
    for (int r = 0; r < root.n; r++) {
        if (root.keys == nullptr || root.keys[r] == nullptr || std::strcmp(root.keys[r], "rows") != 0 || root.v[r].t != 2) continue;
        ExtJson *rows = &root.v[r];
        for (int i = 0; i < rows->n && !removed; i++) {
            if (std::strcmp(rows->keys[i], key.c_str()) != 0) continue;
            std::free(rows->keys[i]);
            extJsonFree(&rows->v[i]);
            for (int k = i; k + 1 < rows->n; k++) {
                rows->keys[k] = rows->keys[k + 1];
                rows->v[k] = rows->v[k + 1];
            }
            rows->n--;
            removed = true;
        }
    }
    if (!removed) {
        extJsonFree(&root);
        return true;
    }
    char *out = nullptr;
    size_t len = 0;
    bool written = false;
    if (extJsonWrite(&root, &out, &len) == 0) {
        fs::path tmp = file;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary);
            f.write(out, static_cast<std::streamsize>(len));
            written = f.good();
        }
        if (written) {
            fs::rename(tmp, file, ec);
            written = !ec;
        }
        std::free(out);
    }
    extJsonFree(&root);
    if (!written) {
        why = trf("could not write %s", file.string().c_str());
        return false;
    }
    return true;
}

bool addModEncounter(const NewEncounter &e, std::string &key, std::string &why) {
    if (!extValidKey(e.name.c_str())) {
        why = tr("the name must be 1 to 48 characters of a-z, 0-9, - and _");
        return false;
    }
    if (e.enemies.empty() || e.enemies.size() > 3 || e.enemies[0].fighter <= 0) {
        why = tr("give 1 to 3 enemies; the first cannot be empty");
        return false;
    }
    if (!addModTableRow(e.mod, "field_encounters", "field_encounters-v1", e.name, rowJson(e), key, why)) return false;
    catalogueReload();
    return true;
}

bool addModSpecial(const std::string &mod, const std::string &name, int primitive, int op, const std::string &arg, std::string &key, std::string &why) {
    if (!extValidKey(name.c_str())) {
        why = tr("the name must be 1 to 48 characters of a-z, 0-9, - and _");
        return false;
    }
    const bool number = !arg.empty() && arg.find_first_not_of("0123456789") == std::string::npos;
    const std::string row = "{\"primitive\": " + std::to_string(primitive) + ", \"op\": " + std::to_string(op) + ", \"arg\": " + (number ? arg : "\"" + arg + "\"") + "}";
    if (!addModTableRow(mod, "special_conditions", "special_conditions-v1", name, row, key, why)) return false;
    refEntriesReload();
    return true;
}

bool removeModSpecial(const std::string &mod, const std::string &name, std::string &why) {
    if (!removeModTableRow(mod, "special_conditions", name, why)) return false;
    refEntriesReload();
    return true;
}

// ---- the Inspector pieces -------------------------------------------------------------------------------------------------

std::string actorCharacterName(const CoreItem &actor, const std::string &mod) {
    int id;
    std::string sprite;
    currentCharacterText(actor, &id, &sprite);
    const CharacterEntry *now = findCharacter(catalogue(), id, sprite, mod);
    return now != nullptr ? now->name : std::string();
}

std::string actorLookLabel(const CoreItem &actor, const std::string &mod) {
    int id;
    std::string sprite;
    currentCharacterText(actor, &id, &sprite);
    const CharacterEntry *now = findCharacter(catalogue(), id, sprite, mod);
    if (now != nullptr) return now->label;
    if (!sprite.empty()) return sprite + " " + tr("(not found among the mods' sprites)");
    if (id >= 0) return playerLookName(id) != nullptr ? std::string(playerLookName(id)) : trf("character %d", id);
    return tr("(none)");
}

void drawThumbPng(const std::string &png, float size) {
    thumbsBeginFrame();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(size, size));
    drawFitted(ImGui::GetWindowDrawList(), png, pos, ImVec2(size, size));
}

void drawActorThumb(const CoreItem &actor, float size, const std::string &mod) {
    thumbsBeginFrame();
    int id;
    std::string sprite;
    currentCharacterText(actor, &id, &sprite);
    const CharacterEntry *now = findCharacter(catalogue(), id, sprite, mod);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 box(size, size);
    ImGui::Dummy(box);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + box.x, pos.y + box.y), IM_COL32(30, 30, 38, 255), 4.0f);
    drawFitted(dl, now != nullptr ? now->thumbPng : "", pos, box);
}

void drawCharacterField(StageView &v, const CoreItem &actor) {
    const Catalogue &cat = catalogue();
    int id;
    std::string sprite;
    currentCharacterText(actor, &id, &sprite);
    const CharacterEntry *now = findCharacter(cat, id, sprite, v.mod);
    const char *change = tr("Change...");
    const ImGuiStyle &st = ImGui::GetStyle();
    float button = ImGui::CalcTextSize(change).x + st.FramePadding.x * 2 + st.ItemSpacing.x;
    thumbsBeginFrame();
    ImGui::BeginGroup();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float textWidth = std::max(ImGui::GetContentRegionAvail().x - button, 1.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::PushClipRect(pos, ImVec2(pos.x + textWidth, pos.y + ImGui::GetFrameHeight()), true);
    std::string label = actorLookLabel(actor, v.mod);
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopClipRect();
    bool hovered = ImGui::IsItemHovered();
    ImGui::SetCursorScreenPos(ImVec2(pos.x + textWidth + st.ItemSpacing.x, pos.y + st.FramePadding.y));
    bool open = ImGui::SmallButton(trId("Change...")) || (gShotKind == "character" && !gShotOpened);
    if (gShotKind == "character") gShotOpened = true;
    ImGui::EndGroup();
    if (now != nullptr && now->look >= 0 && now->look < static_cast<int>(cat.looks.size()) && actorKindIsOther(cat.looks[now->look].kind)) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", actorKindNote(cat.looks[now->look].kind));
        ImGui::PopStyleColor();
    }
    if (hovered) ImGui::SetTooltip("%s", label.c_str());
    if (now != nullptr && now->thumbPng.empty() && now->id >= 0 && !cat.characters.empty() && cat.withSprites == 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The game gave no sprite for this character"));
    characterPopup(v, actor, open);
}

bool drawEncounterField(const std::string &current, const std::string &mod, std::string &chosen, float width) {
    thumbsBeginFrame();
    const Catalogue &cat = catalogue();
    const EncounterEntry *now = findEncounter(cat, current);
    std::string label = now != nullptr ? (now->source == "game" ? "#" + now->key + "  " : "") + now->title : current.empty() ? std::string(tr("(none)")) : current;
    bool open = ImGui::Button((label + "###enc").c_str(), ImVec2(width, 0));
    if (ImGui::IsItemHovered() && now != nullptr) {
        ImGui::BeginTooltip();
        membersText(*now);
        ImGui::EndTooltip();
    }
    if (gShotKind == "encounter" && !gShotOpened) {
        open = true;
        gShotOpened = true;
    }
    return encounterPopup(current, mod, chosen, open);
}

void pickersRequestShot(const char *which) {
    gShotKind = which != nullptr ? which : "";
    gShotSearch.clear();
    size_t colon = gShotKind.find(':'); // "character:sign": the picker opens with that search typed
    if (colon != std::string::npos) {
        gShotSearch = gShotKind.substr(colon + 1);
        gShotKind.resize(colon);
    }
    gShotOpened = false;
    gShotFrames = 0;
}

int gShotWaited = 0; // frames the screenshot has waited for its picker to open

bool pickersShotReady() {
    if (gShotKind.empty()) return true;
    gShotWaited++;
    return gShotOpened && gShotFrames >= 4 && thumbsPending() == 0;
}

// True when the picker the screenshot asked for never opened (its field is not on screen): the run must end with an error, not wait forever.
bool pickersShotStuck() {
    return !gShotKind.empty() && !gShotOpened && gShotWaited > 600;
}

void pickerSections(const std::string &lowerQuery, std::vector<int> &characters, std::vector<int> &other) {
    const Catalogue &cat = catalogue();
    characters.clear();
    other.clear();
    for (size_t i = 0; i < cat.looks.size(); i++)
        if (lowerQuery.empty() || cat.looks[i].search.find(lowerQuery) != std::string::npos) (actorKindIsOther(cat.looks[i].kind) ? other : characters).push_back(static_cast<int>(i));
}
