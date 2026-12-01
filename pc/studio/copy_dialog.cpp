// The "Copy as new stage" dialog; see copy_dialog.h.
#include "ui_scale.h"
#include "copy_dialog.h"

#include <cstdio>
#include <vector>

#include "imgui.h"
#include "theme.h"
#include "stage_copy.h"
#include "i18n.h"

extern "C" {
#include "../shim/mods.h"
}

namespace {

const char *const kPopup = "###copy-as-new";

// The mods that can hold the copy: valid mods with a folder, in the report's order.
std::vector<int> candidateMods() {
    std::vector<int> out;
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->dir[0] != '\0' && r->status != MODS_REP_REJECTED && r->status != MODS_REP_MISSING) out.push_back(i);
    }
    return out;
}

} // namespace

void openCopyDialog(CopyDialog &d, const StageView &original, bool patch) {
    d.openRequested = true;
    d.patch = patch;
    d.blank = false;
    d.canCopy = true;
    d.originalName = original.name;
    d.error.clear();
    d.modChoice = 0;
    d.newMod[0] = '\0';
    std::snprintf(d.stageName, sizeof d.stageName, "%s-copy", original.name.c_str());
}

void openNewStageDialog(CopyDialog &d, const StageView *original, const std::string &mod) {
    const bool canCopy = original != nullptr && original->readOnly && coreStageOriginalNumber(&original->stage) != 0;
    if (canCopy) openCopyDialog(d, *original);
    else {
        d.openRequested = true;
        d.patch = false;
        d.canCopy = false;
        d.originalName.clear();
        d.error.clear();
        d.modChoice = 0;
        d.newMod[0] = '\0';
    }
    d.blank = !canCopy;
    std::snprintf(d.stageName, sizeof d.stageName, "%s", canCopy ? (original->name + "-copy").c_str() : "new-stage");
    std::vector<int> mods = candidateMods();
    for (int i = 0; i < static_cast<int>(mods.size()); i++)
        if (mod == modsReportAt(mods[i])->name) d.modChoice = i;
}

namespace {

// The blank stage's size (tiles of 128 px, the engine's cap on the total) and its ground.
void blankControls(CopyDialog &d) {
    const int cell = coreEngineLimits.cellPixels, maxTiles = coreEngineLimits.maxBackgroundTiles;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::SliderInt(trId("width"), &d.tilesW, 1, 32, "%d");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::SliderInt(trId("height"), &d.tilesH, 1, 32, "%d");
    const bool tooBig = d.tilesW * d.tilesH > maxTiles;
    if (tooBig) ImGui::TextColored(themeError(), tr("%d x %d px: %d tiles of %d px, the engine holds %d"), d.tilesW * cell, d.tilesH * cell, d.tilesW * d.tilesH, cell, maxTiles);
    else ImGui::TextDisabled(tr("%d x %d px (%d of %d tiles of %d px)"), d.tilesW * cell, d.tilesH * cell, d.tilesW * d.tilesH, maxTiles, cell);
    if (d.ground < 0 || d.ground >= kBlankGroundCount) d.ground = 0;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
    if (ImGui::BeginCombo(trId("ground"), tr(kBlankGrounds[d.ground].label))) {
        for (int i = 0; i < kBlankGroundCount; i++)
            if (ImGui::Selectable(tr(kBlankGrounds[i].label), d.ground == i)) d.ground = i;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The ground is a square of Central Park's picture repeated over the whole map, by reference: your mod holds no art of the game. Paint over it later with the texture brush."));
}

} // namespace

bool drawCopyDialog(CopyDialog &d, CopyRequest &req) {
    if (d.openRequested) {
        ImGui::OpenPopup(kPopup);
        d.openRequested = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    const char *title = d.patch ? tr("Create patch") : d.canCopy && !d.blank ? tr("Copy as new stage") : tr("New stage");
    if (!ImGui::BeginPopupModal((std::string(title) + kPopup).c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return false;
    bool confirmed = false;
    if (!d.patch && d.canCopy) { // what the new stage starts from
        if (ImGui::RadioButton(trId("Blank"), d.blank)) d.blank = true;
        ImGui::SameLine();
        if (ImGui::RadioButton(trf("Copy of %s", d.originalName.c_str()).c_str(), !d.blank)) d.blank = false;
        ImGui::Spacing();
    }
    if (d.patch) ImGui::TextWrapped(tr("Makes a patch of %s in a mod: the game's own stage stays as it is and the patch adds to it actors, exits, events, battle zones, kick trees and objects of its own sheet."), d.originalName.c_str());
    else if (d.blank)
        ImGui::TextWrapped("%s", tr("Makes an empty stage in a mod: a flat open floor with a closed border, a start in the middle and the ground you pick. "
                                    "Draw it with the texture brush, pieces and objects."));
    else
        ImGui::TextWrapped(tr("Copies %s into a mod as a stage you can edit. The background and the objects' sprites stay the game's own (referenced, not copied); "
                              "the floor, areas and triggers are copied from the original."),
                           d.originalName.c_str());
    if (!d.patch && !d.canCopy) ImGui::TextDisabled("%s", tr("To start from a stage of the game instead, pick it in the Original filter of the Mods browser and open it first."));
    ImGui::Spacing();

    std::vector<int> mods = candidateMods();
    int newEntry = static_cast<int>(mods.size());
    if (d.modChoice > newEntry) d.modChoice = newEntry;
    if (mods.empty()) d.modChoice = 0;
    std::string preview = d.modChoice < newEntry ? modsReportAt(mods[d.modChoice])->name : tr("New mod...");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
    if (ImGui::BeginCombo(trId("mod"), preview.c_str())) {
        for (int i = 0; i < newEntry; i++)
            if (ImGui::Selectable(modsReportAt(mods[i])->name, d.modChoice == i)) d.modChoice = i;
        if (ImGui::Selectable(trId("New mod..."), d.modChoice == newEntry)) d.modChoice = newEntry;
        ImGui::EndCombo();
    }
    bool createMod = d.modChoice == newEntry;
    if (createMod) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
        uiPushMono();
        ImGui::InputText(trId("new mod's name"), d.newMod, sizeof d.newMod);
        uiPopMono();
    }
    if (!d.patch) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
        uiPushMono();
        ImGui::InputText(trId("stage name"), d.stageName, sizeof d.stageName);
        uiPopMono();
        ImGui::TextDisabled("%s", tr("a-z, 0-9, - and _ (1 to 48); the stage is <mod>:<name>"));
    }
    if (!d.patch && d.blank) blankControls(d);
    if (!d.error.empty()) ImGui::TextColored(themeError(), "%s", d.error.c_str());
    ImGui::Spacing();

    if (ImGui::Button(d.patch ? trId("Create patch") : d.blank ? trId("Create") : trId("Copy"))) {
        std::string mod = createMod ? d.newMod : modsReportAt(mods[d.modChoice])->name, name = d.patch ? d.originalName : d.stageName;
        if (!validModFolderName(mod)) d.error = createMod ? tr("the new mod's name is 1 to 48 characters of a-z, 0-9, - and _") : tr("pick a mod");
        else if (!d.patch && !validNewStageName(name)) d.error = tr("the stage's name is 1 to 48 characters of a-z, 0-9, - and _, and not \"s\" and three digits");
        else if (!d.patch && d.blank && d.tilesW * d.tilesH > coreEngineLimits.maxBackgroundTiles) d.error = tr("the map is too big: make it smaller");
        else {
            req.mod = mod;
            req.name = name;
            req.createMod = createMod;
            req.patch = d.patch;
            req.blank = !d.patch && d.blank;
            req.tilesW = d.tilesW;
            req.tilesH = d.tilesH;
            req.ground = d.ground;
            d.error.clear();
            confirmed = true;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return confirmed;
}
