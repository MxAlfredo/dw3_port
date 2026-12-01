// The technique document; see tech_doc.h.
#include "tech_doc.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>

#include "content_index.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "model_doc.h"
#include "model_techs.h"
#include "process_launch.h"
#include "record_editor.h"
#include "records_model.h"
#include "stage_browser.h"
#include "studio.h"
#include "tech_edit.h"
#include "tech_edit_ui.h"
#include "tech_fit.h"
#include "tech_fit_ui.h"
#include "tech_player.h"
#include "tech_script.h"
#include "theme.h"
#include "ui_widgets.h"

extern "C" {
#include "../shim/mods.h"
}
extern "C" int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c

namespace {

// A Digimon that plays the technique: an original fighter ("dw3:digimon/12") or a Digimon of a mod ("<mod>:<key>").
struct Caster {
    std::string ref, label;
    bool original = false;
    int fighter = -1;
    std::string mod, key;
    bool listed = true; // false: picked with "Try it on" (the Digimon does not list the technique)
};

struct Doc {
    std::string id, source, key, techRef;
    std::vector<Caster> casters;
    int sel = -1;
    bool listed = false; // the casters were searched
    // the built caster
    bool built = false;
    std::string why;
    TechRow row;
    TechCaster caster;
    bool haveCaster = false;
    bool partner = true;
    EffectiveModel eff;
    TechScript script;
    TechNeeds needs;
    bool scriptPartner = true;
    TechPlayer player;
    std::string targetRef; // who stands on the other side: "" the generic stand-in, "dw3:digimon/<n>" or "<mod>:<key>"
    long long game = 0;    // "Play in the game" (process_launch.h handle)
    std::string message;
    bool messageOk = true;
    int wantSection = -1;
    std::vector<std::string> sections;
    std::string tryPick;
    int presetCaster = -1;
};

std::map<std::string, std::unique_ptr<Doc>> gDocs;
std::map<std::string, std::pair<int, int>> gPreset; // (section, caster) asked before the document existed (the screenshots)
std::string gEditorOwner; // the document that has the script editor open (the editor is one for the Studio)

Doc *find(const std::string &id) {
    const auto it = gDocs.find(id);
    return it == gDocs.end() ? nullptr : it->second.get();
}

void release(Doc &d) {
    d.player.stop();
    if (d.haveCaster && d.caster.hasView) modelViewFree(&d.caster.view);
    d.caster = TechCaster();
    d.haveCaster = false;
    d.built = false;
    d.script = TechScript();
    d.needs = TechNeeds();
    d.eff = EffectiveModel();
}

std::string fighterName(int id) {
    const std::string n = recordDigimonName(id);
    return n.empty() ? trf("fighter %d", id) : n;
}

void addOriginal(Doc &d, int fighter, bool listed) {
    for (const Caster &c : d.casters)
        if (c.original && c.fighter == fighter) return;
    Caster c;
    c.original = true;
    c.fighter = fighter;
    c.ref = "dw3:digimon/" + std::to_string(fighter);
    c.label = fighterName(fighter) + "  (" + tr("original game") + ")";
    c.listed = listed;
    d.casters.push_back(c);
}

// The Digimon that list the technique: the originals, then the active mods' Digimon (a mod's technique is only used by mods).
void findCasters(Doc &d, const StageBrowser &b) {
    d.listed = true;
    if (d.techRef.rfind("dw3:tech/", 0) == 0)
        for (int f : techOriginalUsers(std::atoi(d.techRef.c_str() + 9))) addOriginal(d, f, true);
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        for (const FighterCaps &f : techModFighters(r->name)) {
            const size_t colon = f.ref.find(':');
            if (colon == std::string::npos) continue;
            TechReport t;
            if (!modelTechniques(r->name, f.ref.substr(colon + 1), b.content, t)) continue;
            bool uses = false;
            for (const TechRow &row : t.rows) uses = uses || row.ref == d.techRef;
            if (!uses) continue;
            Caster c;
            c.ref = f.ref;
            c.mod = r->name;
            c.key = f.ref.substr(colon + 1);
            c.label = f.name + "  (" + r->name + ")";
            d.casters.push_back(c);
        }
    }
    if (d.presetCaster >= 0 && static_cast<size_t>(d.presetCaster) < d.casters.size()) d.sel = d.presetCaster;
    if (d.sel < 0 && !d.casters.empty()) d.sel = 0;
}

int sideOf(int writer, bool casterPartner) {
    const int kind = recordDigimonKind(writer);
    return kind == 1 || (kind == 0 && casterPartner) ? 1 : 0;
}

// Builds the row, the model, the decoded script and what it needs for the picked caster.
void build(Doc &d, const StageBrowser &b) {
    release(d);
    d.built = true;
    d.why.clear();
    if (d.sel < 0 || static_cast<size_t>(d.sel) >= d.casters.size()) {
        d.why = tr("No Digimon plays this technique yet: give it to one in the Digimon's form, or pick any fighter below to try it on.");
        return;
    }
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    if (c.original) {
        d.partner = recordDigimonKind(c.fighter) == 1;
        d.row = techRowOriginal(c.fighter, d.techRef, b.content, d.partner);
        if (!techPlayOriginalCaster(c.fighter, d.caster, d.why)) {
            d.caster = TechCaster();
            return;
        }
    } else {
        std::string why;
        if (!techRowFor(c.mod, c.key, d.techRef, b.content, d.row, d.partner, why)) {
            d.why = why;
            return;
        }
        if (!techPlayModCaster(c.mod, c.key, d.partner, d.caster, d.why)) {
            d.caster = TechCaster();
            return;
        }
        modelEffective(c.mod, recordModDir(c.mod), c.key, d.partner, d.eff);
    }
    d.haveCaster = true;
    if (d.row.script < 0) {
        d.why = tr("This technique has no script: its record names none.");
        return;
    }
    techScriptDecode(d.row, !d.partner, d.caster.hasView ? &d.caster.view : nullptr, d.script);
    const int writer = d.row.overridden ? d.row.overFrom : d.row.effectsFighter;
    d.scriptPartner = sideOf(writer, d.partner) == 1;
    d.needs = techNeeds(d.script, d.scriptPartner);
}

void setTarget(const Doc &d, TechPlayHost &h) {
    h.targetFighter = -1;
    h.targetMod.clear();
    h.targetKey.clear();
    if (d.targetRef.rfind("dw3:digimon/", 0) == 0) {
        h.targetFighter = std::atoi(d.targetRef.c_str() + 12);
    } else if (const size_t colon = d.targetRef.find(':'); colon != std::string::npos) {
        h.targetMod = d.targetRef.substr(0, colon);
        h.targetKey = d.targetRef.substr(colon + 1);
    }
}

// The host of the player for `script` on the picked caster.
bool startPlayer(Doc &d, const TechScript &script, bool keepTick) {
    if (!d.haveCaster || !script.ok) return false;
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    const double at = keepTick && d.player.active() ? d.player.tick() : 0;
    TechPlayHost h;
    h.caster = d.caster.scene;
    h.casterTex = d.caster.tex;
    h.hold = d.caster.hold;
    h.row = d.row;
    h.script = script;
    h.partner = d.partner;
    if (c.original) {
        h.cameraFighter = c.fighter;
    } else {
        h.modDir = recordModDir(c.mod);
        h.key = c.key;
        h.cameraFighter = modelCameraFighter(h.modDir, c.key);
    }
    h.title = d.row.title.empty() ? d.row.ref : d.row.title;
    setTarget(d, h);
    std::string why;
    if (!d.player.start(h, why)) {
        d.message = why;
        d.messageOk = false;
        return false;
    }
    if (keepTick) d.player.jump(at);
    return true;
}

bool editCasterForm(Doc &d, const StageBrowser &b, const std::function<bool(RecordDoc &, std::string &)> &change) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    RecordDoc rd;
    std::string why;
    if (!rd.open(c.mod, ContentType::Digimon, c.ref, &b.content, why) || !change(rd, why) || !rd.save(why)) {
        d.message = why;
        d.messageOk = false;
        return false;
    }
    d.built = false; // read it again
    return true;
}

void openEditor(Doc &d) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    Doc *self = &d;
    ScriptEditorHost h;
    h.mod = c.mod;
    h.key = c.key;
    h.slot = d.row.script;
    h.row = d.row;
    h.partner = d.partner;
    h.model = d.eff;
    h.motions = [self]() -> const ModelView * { return self->haveCaster && self->caster.hasView ? &self->caster.view : nullptr; };
    h.play = [self](const TechScript &sc, bool keep) { startPlayer(*self, sc, keep); };
    h.saved = [self]() { self->built = false; };
    h.playTick = [self]() { return self->player.active() ? self->player.tick() : -1.0; };
    h.seek = [self](int tick) { self->player.seek(tick); };
    std::string why;
    if (!scriptEditorOpen(h, d.row.scriptFile, why)) {
        d.message = why;
        d.messageOk = false;
        return;
    }
    gEditorOwner = d.id;
}

void drawCasterPicker(Doc &d, const StageBrowser &b) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Plays on:"));
    ImGui::SameLine();
    const std::string shown = d.sel >= 0 && static_cast<size_t>(d.sel) < d.casters.size() ? d.casters[static_cast<size_t>(d.sel)].label : std::string(tr("no Digimon uses it"));
    if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###caster").c_str())) ImGui::OpenPopup("##casterpop");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The Digimon whose model, motions and effects archive play this technique's script: the ones that list it, or any fighter of the game to try it on."));
    int next = d.sel;
    if (ImGui::BeginPopup("##casterpop")) {
        for (size_t i = 0; i < d.casters.size(); i++)
            if (ImGui::Selectable((d.casters[i].label + "###c" + std::to_string(i)).c_str(), static_cast<int>(i) == d.sel)) next = static_cast<int>(i);
        if (d.casters.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("No Digimon lists this technique."));
        ImGui::Separator();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Try it on another fighter of the game:"));
        std::string picked;
        if (recordFighterPicker("tryon", b.content, -1, d.tryPick, true, tr("pick a fighter"), ImGui::GetFontSize() * 20, picked) && !picked.empty()) {
            d.tryPick = picked;
            addOriginal(d, std::atoi(picked.c_str()), false);
            for (size_t i = 0; i < d.casters.size(); i++)
                if (d.casters[i].original && d.casters[i].fighter == std::atoi(picked.c_str())) next = static_cast<int>(i);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (next != d.sel) {
        d.sel = next;
        d.built = false;
    }
}

void drawTargetPicker(Doc &d, const StageBrowser &b) {
    std::string shown = d.targetRef.empty() ? std::string(tr("generic")) : d.targetRef;
    if (d.targetRef.rfind("dw3:digimon/", 0) == 0) shown = fighterName(std::atoi(d.targetRef.c_str() + 12));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Target:"));
    ImGui::SameLine();
    std::string next = d.targetRef;
    if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###target").c_str())) ImGui::OpenPopup("##targetpop");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Who takes the hit: the player draws its model, camera table and place on the other side, and \"Play in the game\" uses it too. The script does not say, so this is your choice."));
    if (ImGui::BeginPopup("##targetpop")) {
        bool changed = false;
        if (ImGui::Selectable((std::string(tr("generic")) + "###tgen").c_str(), d.targetRef.empty())) {
            next.clear();
            changed = true;
        }
        std::string picked;
        const std::string cur = d.targetRef.rfind("dw3:digimon/", 0) == 0 ? d.targetRef.substr(12) : std::string();
        if (recordFighterPicker("tgtorig", b.content, d.partner ? 0 : 1, cur, false, nullptr, ImGui::GetFontSize() * 20, picked) && !picked.empty()) {
            next = "dw3:digimon/" + picked;
            changed = true;
        }
        if (changed) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (next != d.targetRef) {
        d.targetRef = next;
        if (d.player.active()) { // the same technique again, on the same tick, against the new target
            TechPlayHost h = d.player.host();
            const double at = d.player.tick();
            setTarget(d, h);
            std::string why;
            if (d.player.start(h, why)) d.player.jump(at);
            else d.message = why;
        }
    }
}

// "Play in the game" (W21i): the game's battle test plays the script on a Digimon of a mod, with the mods as they are on disk.
void playInGameButton(Doc &d) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    TechPlay play;
    std::string why;
    char bin[1024] = "";
    const bool disc = dpToolDisc(studioDiscArg(), bin, sizeof bin) != 0;
    const bool running = processRunning(d.game);
    if (!running) d.game = 0;
    bool ok = !c.original;
    if (c.original) why = tr("The game's own battle test plays the Digimon of a mod: pick one of them to play it in the game.");
    else ok = techPlayCommand(c.mod, c.key, d.row, currentExecutable(), disc ? bin : "", play, why, !d.partner, d.targetRef);
    if (ok && running) why = tr("The game from the last preview is still open: close it to play another.");
    ImGui::BeginDisabled(!ok || running);
    if (ImGui::Button((std::string(tr("Play in the game")) + "###playgame").c_str())) {
        std::string err;
        if (!launchProcess(play.args, play.env, false, nullptr, err, &d.game)) {
            d.message = trf("The game could not be started: %s", err.c_str());
            d.messageOk = false;
        } else {
            d.message = tr("Starting the game... the technique plays on a loop; close its window (or press Esc) to end it.");
            d.messageOk = true;
            std::printf("studio: preview: %s\n", commandLineText(play.args).c_str());
        }
    }
    ImGui::EndDisabled();
    if ((!ok || running) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(why.c_str());
    else if (ok && ImGui::IsItemHovered()) uiTooltipText(tr("Starts the game in its battle test and plays this technique's script on this Digimon, with the model, motions, effects and sound the game would use. It plays again and again; Esc or the window's close button ends it."));
}

// "Copy and edit": the original script goes into the Digimon's folder as a readable file, turned to its side, and the form starts using it.
bool copyAndEdit(Doc &d, const StageBrowser &b) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    const TechRow &r = d.row;
    int height = 0, distance = 0;
    scriptFormPlace(c.mod, c.key, r.effectsFighter, height, distance);
    const std::string rel = scriptFileName(r.script), path = recordModDir(c.mod) + "/digimon/" + c.key + "/" + rel;
    std::string why;
    const int slot = r.script;
    if (!scriptCopyFromOriginal(d.script.fighter, d.script.slot, d.partner, height, distance, path, why)) {
        d.message = trf("The script could not be copied: %s", why.c_str());
        d.messageOk = false;
        return false;
    }
    return editCasterForm(d, b, [slot, rel](RecordDoc &rd, std::string &w) { return rd.setScriptEntry(slot, "{\"file\": \"" + rel + "\"}", w); });
}

void drawScriptSection(Doc &d, const StageBrowser &b) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    const TechRow &r = d.row;
    if (!d.script.ok) {
        ImGui::TextColored(themeWarn(), "%s", d.script.why.empty() ? tr("This technique has no script to show.") : d.script.why.c_str());
        return;
    }
    const std::string whose = !r.scriptFile.empty() ? trf("slot %d: the Digimon's own file", r.script) : r.overridden ? trf("slot %d of %s (\"scripts\")", r.overSlot, fighterName(r.overFrom).c_str()) : trf("slot %d of %s", r.script, fighterName(r.effectsFighter).c_str());
    ImGui::TextColored(r.effectsHas == 0 ? themeError() : themeTextMuted(), "%s", (std::string(tr("Script")) + ": " + whose).c_str());
    if (r.effectsHas == 0 && ImGui::IsItemHovered()) uiTooltipText(tr("That effects archive has no script in this slot: the loader refuses this technique. Pick another effects donor or take the script from another fighter (\"scripts\")."));
    if (c.original) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("An original fighter's script: read-only. Pick a Digimon of a mod above to copy it and edit the copy."));
    } else if (!r.scriptFile.empty()) {
        if (!scriptEditorIsOpen() || gEditorOwner != d.id || scriptEditorSlot() != r.script) openEditor(d);
        if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Use the archive's script again") + "###unown").c_str())) {
            const int slot = r.script;
            scriptEditorClose();
            gEditorOwner.clear();
            editCasterForm(d, b, [slot](RecordDoc &rd, std::string &why) { return rd.setScriptEntry(slot, "", why); });
            return;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The form stops naming the file; the file stays in the mod's folder."));
        drawScriptEditorBody(b);
        return;
    } else {
        if (ImGui::Button((std::string(ICON_COPY "  ") + tr("Copy and edit") + "###copy").c_str()) && copyAndEdit(d, b)) return; // the next frame builds again and opens the editor on the copy
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Copies this script into the Digimon's folder as a readable file (scripts/slotN.json), turned to this Digimon's side, makes the form use it and opens the editor. The original is never changed."));
        static std::string donor;
        static int donorSlot = 5;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Or use the script of another fighter:"));
        std::string picked;
        if (recordFighterPicker("srcdonor", b.content, -1, donor, true, tr("pick a fighter"), ImGui::GetFontSize() * 14, picked)) donor = picked;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        ImGui::InputInt(tr("slot"), &donorSlot, 1, 1);
        donorSlot = std::max(0, std::min(17, donorSlot));
        ImGui::SameLine();
        ImGui::BeginDisabled(donor.empty());
        if (ImGui::Button((std::string(tr("Use it")) + "###usedonor").c_str())) {
            const int slot = r.script, from = donorSlot;
            const std::string who = donor;
            editCasterForm(d, b, [slot, from, who](RecordDoc &rd, std::string &w) { return rd.setScriptEntry(slot, "{\"from\": \"dw3:digimon/" + who + "\", \"slot\": " + std::to_string(from) + "}", w); });
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("This slot of the Digimon's effects archive plays that slot of the fighter's, turned to this Digimon's side when the fighter is of the other."));
    }
    const std::string head = trf("Script rows (%d, %s)", static_cast<int>(d.script.cmds.size()), scriptLengthText(d.script.total).c_str());
    ImGui::TextUnformatted(head.c_str());
    drawTechScript("script", d.script, false);
}

void drawPlayerSection(Doc &d, const StageBrowser &b) {
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    if (!d.script.ok) {
        ImGui::TextColored(themeWarn(), "%s", d.script.why.empty() ? tr("This technique has no script to play.") : d.script.why.c_str());
        return;
    }
    drawTargetPicker(d, b);
    ImGui::SameLine();
    playInGameButton(d);
    if (!c.original) {
        const std::vector<int> missing = techMissingSlots(d.row, d.eff, true);
        if (!missing.empty()) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(tr("Fill the missing motion slots")) + "###fill").c_str())) editCasterForm(d, b, [](RecordDoc &rd, std::string &w) { return rd.setFill(1, w); });
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Every motion slot the model leaves empty plays the idle (slot 1) of its motions, so the technique does not read garbage."));
        }
    }
    if (!d.message.empty()) ImGui::TextColored(d.messageOk ? themeTextMuted() : themeError(), "%s", d.message.c_str());
    if (!d.player.active() && !startPlayer(d, d.script, false) && d.message.empty()) d.message = tr("The script could not be played.");
    if (d.player.active()) d.player.draw(ImGui::GetContentRegionAvail());
}

void drawFitSection(Doc &d) {
    if (!d.needs.ok) {
        ImGui::TextColored(themeWarn(), "%s", d.script.why.empty() ? tr("There is no script to compare.") : d.script.why.c_str());
        return;
    }
    const Caster &c = d.casters[static_cast<size_t>(d.sel)];
    drawTechTags(d.needs);
    drawTechFit("fit", d.needs, d.scriptPartner, c.mod);
}

void drawUsedBySection(Doc &d, const StageBrowser &b) {
    ImGui::TextWrapped("%s", tr("The Digimon that list this technique among their skills or techs. Click one to play it on that Digimon; the arrow opens its form."));
    if (d.casters.empty()) {
        uiEmptyHint(ICON_SWORDS, tr("No Digimon uses it yet."));
        return;
    }
    for (size_t i = 0; i < d.casters.size(); i++) {
        const Caster &c = d.casters[i];
        if (!c.listed) continue;
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable((c.label + "###who").c_str(), static_cast<int>(i) == d.sel, 0, ImVec2(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 3, 0))) {
            d.sel = static_cast<int>(i);
            d.built = false;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(ICON_ARROW_UP_RIGHT) + "###open").c_str())) recordEditorRequest(c.original ? std::string() : c.mod, ContentType::Digimon, c.ref);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens this Digimon."));
        ImGui::PopID();
    }
    (void)b;
}

} // namespace

void techDocDraw(const std::string &id, const std::string &source, const std::string &key, const StageBrowser &b, const std::function<void()> &stats) {
    Doc *dp = find(id);
    if (dp == nullptr) {
        std::unique_ptr<Doc> n(new Doc());
        n->id = id;
        n->source = source;
        n->key = key;
        n->techRef = key;
        const auto pre = gPreset.find(id);
        if (pre != gPreset.end()) {
            n->wantSection = pre->second.first;
            n->presetCaster = pre->second.second;
            gPreset.erase(pre);
        }
        dp = n.get();
        gDocs[id] = std::move(n);
    }
    Doc &d = *dp;
    d.sections.clear();
    if (!d.listed) findCasters(d, b);
    if (!d.built) build(d, b);
    const bool haveCaster = d.sel >= 0 && static_cast<size_t>(d.sel) < d.casters.size();
    if (ImGui::BeginTabBar("##techsections")) {
        static const char *const labels[] = {TR_NOOP("Stats"), TR_NOOP("Script"), TR_NOOP("Player"), TR_NOOP("Fit"), TR_NOOP("Used by")};
        for (int s = 0; s < 5; s++) {
            d.sections.push_back(labels[s]);
            ImGuiTabItemFlags flags = d.wantSection == s ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem((std::string(tr(labels[s])) + "###sec" + std::to_string(s)).c_str(), nullptr, flags)) {
                if (s != 0 && s != 4) { // Script, Player and Fit work on a caster
                    drawCasterPicker(d, b);
                    ImGui::Separator();
                }
                ImGui::BeginChild("##techsection", ImVec2(0, 0));
                if (s == 0) stats();
                else if (s == 4) drawUsedBySection(d, b);
                else if (!d.built) ImGui::TextUnformatted("...");
                else if (!haveCaster || !d.haveCaster) ImGui::TextColored(themeWarn(), "%s", d.why.empty() ? tr("Nothing to show without a Digimon that plays it.") : d.why.c_str());
                else if (s == 1) drawScriptSection(d, b);
                else if (s == 2) drawPlayerSection(d, b);
                else drawFitSection(d);
                ImGui::EndChild();
                ImGui::EndTabItem();
                if (s != 2 && d.player.active()) d.player.stop(); // the player runs only while its section shows
            }
        }
        d.wantSection = -1;
        ImGui::EndTabBar();
    }
}

void techDocClose(const std::string &id) {
    Doc *d = find(id);
    if (d == nullptr) return;
    release(*d);
    if (gEditorOwner == id) {
        scriptEditorClose();
        gEditorOwner.clear();
    }
    gDocs.erase(id);
}

std::vector<std::string> techDocSections(const std::string &id) {
    const Doc *d = find(id);
    return d == nullptr ? std::vector<std::string>() : d->sections;
}

void techDocShowSection(const std::string &id, int section) {
    if (Doc *d = find(id)) d->wantSection = section;
    else gPreset[id].first = section;
}

int techDocCasterCount(const std::string &id) {
    const Doc *d = find(id);
    return d == nullptr ? -1 : static_cast<int>(d->casters.size());
}

bool techDocPlayerActive(const std::string &id) {
    const Doc *d = find(id);
    return d != nullptr && d->player.active();
}

bool techDocCasterLive(const std::string &id) {
    const Doc *d = find(id);
    return d == nullptr || !d->haveCaster || techPlayCasterLive(d->caster);
}

void techDocPickCaster(const std::string &id, int index) {
    Doc *d = find(id);
    if (d == nullptr) {
        gPreset[id].second = index;
        if (gPreset[id].first == 0) gPreset[id].first = -1;
    } else if ( index >= 0 && static_cast<size_t>(index) < d->casters.size()) {
        d->sel = index;
        d->built = false;
    }
}

bool techDocScriptDirty(const std::string &id) { return gEditorOwner == id && scriptEditorIsOpen() && scriptEditorDirty(); }

bool techDocSaveScript(const std::string &id, std::string &why) { return gEditorOwner != id || scriptEditorSave(why); }

void techDocRevertScript(const std::string &id) {
    if (gEditorOwner != id) return;
    scriptEditorClose(); // the Script section opens the file again on the next frame
    gEditorOwner.clear();
}

bool techDocCopyScript(const std::string &id, const StageBrowser &b) {
    Doc *d = find(id);
    return d != nullptr && d->built && d->sel >= 0 && static_cast<size_t>(d->sel) < d->casters.size() && !d->casters[static_cast<size_t>(d->sel)].original && d->row.scriptFile.empty() && copyAndEdit(*d, b);
}

bool techDocCanUndo(const std::string &id) { return gEditorOwner == id && scriptEditorCanUndo(); }
bool techDocCanRedo(const std::string &id) { return gEditorOwner == id && scriptEditorCanRedo(); }
void techDocUndo(const std::string &id) {
    if (gEditorOwner == id) scriptEditorUndo();
}
void techDocRedo(const std::string &id) {
    if (gEditorOwner == id) scriptEditorRedo();
}
