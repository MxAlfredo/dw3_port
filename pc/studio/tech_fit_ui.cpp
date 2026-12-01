// What a technique asks of a fighter, in the Studio; see tech_fit_ui.h.
#include "tech_fit_ui.h"

#include <filesystem>
#include <map>

#include "i18n.h"
#include "icons.h"
#include "model_ui.h"
#include "records_model.h"
#include "theme.h"
#include "ui_widgets.h"

namespace fs = std::filesystem;

void drawTechTags(const TechNeeds &n) {
    if (!n.ok) return;
    ImGui::TextColored(themeOk(), "%s", tr("Reusable:"));
    ImGui::SameLine();
    ImGui::TextUnformatted(techReusableText(n).c_str());
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Global ids: any fighter can start the same sprite effects and effect models, change to the same stage and play the same sounds."));
    ImGui::TextColored(themeWarn(), "%s", tr("Bound to this fighter:"));
    ImGui::SameLine();
    ImGui::TextUnformatted(techBoundText(n).c_str());
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Motion numbers of its own model, jumps and moves, camera shots and positions tuned to its body: another fighter needs the same motion slots and cameras, and the effects land where this body is."));
    if (n.sideBound) {
        ImGui::TextColored(themeWarn(), "%s", tr("It cannot be turned into the other side's script (a camera with a view of its own, or a partner's top view)."));
    }
}

namespace {

struct FitCache {
    std::map<std::string, TechFitReport> reports; // by id and mod
};
FitCache gFit;

std::string fighterLine(const FighterCaps &f, const TechFit &fit) {
    std::string out = f.name;
    if (!fit.usable) {
        out += ": ";
        std::string lacks;
        for (int s : fit.missingSlots) lacks += (lacks.empty() ? "" : ", ") + std::to_string(s);
        if (!lacks.empty()) out += trf("lacks motion slots %s", lacks.c_str());
        if (fit.camerasMissing) out += (lacks.empty() ? "" : "; ") + std::string(tr("lacks the camera rows"));
        if (fit.cannotMirror) out += (lacks.empty() && !fit.camerasMissing ? "" : "; ") + std::string(tr("is of the other side and the script cannot be mirrored"));
    }
    return out;
}

} // namespace

void drawTechFit(const char *id, const TechNeeds &n, bool scriptPartner, const std::string &mod) {
    if (!n.ok) return;
    const std::string key = std::string(id) + "|" + mod;
    ImGui::PushID(id);
    const auto it = gFit.reports.find(key);
    std::string head = tr("Who can play it as it is");
    if (it != gFit.reports.end()) {
        const TechFitReport &r = it->second;
        head += trf(" (%d of %d originals", r.originalsUsable, r.originals);
        if (!r.mods.empty()) {
            int ok = 0;
            for (const auto &m : r.mods) ok += m.second.usable ? 1 : 0;
            head += trf(", %d of %d in this mod", ok, static_cast<int>(r.mods.size()));
        }
        head += ")";
    }
    if (ImGui::TreeNode((head + "###fit").c_str())) {
        if (it == gFit.reports.end()) gFit.reports[key] = techFitReport(n, scriptPartner, techModFighters(mod));
        const TechFitReport &r = gFit.reports[key];
        ImGui::TextColored(themeTextMuted(), "%s", tr("As it is: the fighter has every motion slot the script plays and the camera rows its shots read, and (if the script is the other side's) it can be turned into this side's script."));
        if (r.originals == 0) {
            ImGui::TextColored(themeWarn(), "%s", tr("The game's fighters are read from your disc: start the Studio with it to see which originals can play this."));
        } else {
            ImGui::TextUnformatted(trf("%d of %d original fighters can play it as it is.", r.originalsUsable, r.originals).c_str());
            if (!r.usableOriginals.empty()) {
                std::string names;
                const std::vector<FighterCaps> &all = techOriginalFighters();
                for (int idn : r.usableOriginals)
                    for (const FighterCaps &f : all)
                        if (f.ref == "dw3:digimon/" + std::to_string(idn)) names += (names.empty() ? "" : ", ") + f.name;
                ImGui::TextWrapped("%s", (std::string(tr("The first ones:")) + " " + names + (r.originalsUsable > static_cast<int>(r.usableOriginals.size()) ? "..." : "")).c_str());
            }
            if (!r.lackedSlots.empty()) {
                std::string lacks;
                for (size_t i = 0; i < r.lackedSlots.size() && i < 6; i++) lacks += (lacks.empty() ? "" : ", ") + trf("slot %d (%d fighters)", r.lackedSlots[i].first, r.lackedSlots[i].second);
                ImGui::TextWrapped("%s", (std::string(tr("Missing most often:")) + " " + lacks).c_str());
            }
            if (r.originalsWrongSide > 0) ImGui::TextWrapped("%s", trf("%d more are of the other side, and the script cannot be mirrored.", r.originalsWrongSide).c_str());
        }
        if (!r.mods.empty()) {
            ImGui::TextUnformatted(tr("Digimon of this mod:"));
            for (const auto &m : r.mods) ImGui::TextColored(m.second.usable ? themeOk() : themeError(), "  %s", fighterLine(m.first, m.second).c_str());
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

namespace {

struct NoteEntry {
    long long stamp = 0;
    TechSlotNote note;
};
std::map<std::string, NoteEntry> gNotes;

} // namespace

TechSlotNote techSlotNote(const std::string &mod, const std::string &key, const std::string &techRef, const ContentIndex &names) {
    TechSlotNote out;
    out.colour = themeTextMuted();
    const std::string dir = recordModDir(mod);
    std::error_code ec;
    const auto when = dir.empty() ? fs::file_time_type() : fs::last_write_time(fs::path(dir) / "digimon" / key / "digimon.json", ec);
    const long long stamp = ec ? 0 : static_cast<long long>(when.time_since_epoch().count());
    const std::string cacheKey = mod + ":" + key + "|" + techRef;
    const auto it = gNotes.find(cacheKey);
    if (it != gNotes.end() && it->second.stamp == stamp) return it->second.note;
    TechRow row;
    bool partner = true;
    std::string why;
    if (!techRowFor(mod, key, techRef, names, row, partner, why) || row.script < 0) {
        out.text = tr("no script");
        out.tip = row.script < 0 && why.empty() ? std::string(tr("The Studio cannot tell this technique's script.")) : why;
    } else if (row.effectsHas == 0) {
        out.text = tr("no script in the donor");
        out.colour = themeError();
        out.tip = tr("The effects archive this Digimon plays with has no script in the slot this technique asks for: the loader refuses it. Pick another effects donor or take the script from another fighter (\"scripts\").");
    } else {
        TechScript sc;
        FighterCaps me;
        if (!techScriptDecode(row, !partner, nullptr, sc) || !techModFighter(mod, key, me, why)) {
            out.text = tr("cannot tell");
            out.tip = sc.ok ? why : sc.why;
        } else {
            const TechNeeds n = techNeeds(sc, partner);
            const TechFit fit = techFitOn(n, partner, me);
            out.ok = true;
            out.plays = fit.usable;
            if (fit.usable) {
                out.text = tr("plays here");
                out.colour = themeOk();
            } else {
                std::string lacks;
                for (int s : fit.missingSlots) lacks += (lacks.empty() ? "" : ", ") + std::to_string(s);
                out.text = fit.missingSlots.empty() ? std::string(tr("will not play here")) : trf("lacks %d motion slots", static_cast<int>(fit.missingSlots.size()));
                out.colour = themeError();
                if (!lacks.empty()) out.tip = trf("This Digimon has no motion for the slots %s that the script plays.", lacks.c_str()) + "\n";
                if (fit.camerasMissing) out.tip += std::string(tr("Its camera table lacks the rows the script's shots read.")) + "\n";
            }
            out.tip += std::string(tr("Reusable:")) + " " + techReusableText(n) + "\n" + tr("Bound to this fighter:") + " " + techBoundText(n);
        }
    }
    gNotes[cacheKey] = {stamp, out};
    return out;
}

void drawTechSlotNote(const std::string &mod, const std::string &formKey, const std::string &techRef, const ContentIndex &names) {
    if (techRef.empty() || techRef == "0") {
        ImGui::TextColored(themeTextMuted(), "-");
        return;
    }
    const size_t colon = formKey.find(':');
    const TechSlotNote n = techSlotNote(mod, colon == std::string::npos ? formKey : formKey.substr(colon + 1), techRef, names);
    ImGui::TextColored(n.colour, "%s", n.text.c_str());
    if (!n.tip.empty() && ImGui::IsItemHovered()) uiTooltipText(n.tip.c_str());
    if (n.ok && !n.plays) { // W37e: the fixes live in the Techniques tab of the 3D model panel (another fighter's script, a copy to edit, the missing motion slots filled)
        const std::string key = colon == std::string::npos ? formKey : formKey.substr(colon + 1);
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(ICON_PENCIL "  ") + tr("Fix...") + "###fixtech").c_str())) modelEditorOpen(mod, key, 1);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the Techniques tab of the 3D model panel for this Digimon: use another fighter's script for this technique, copy its script into the mod and edit it, or fill the missing motion slots."));
    }
}

void techSlotNotesReset() {
    gNotes.clear();
    gFit.reports.clear();
}
