// The dialogs of the Mods panel's management actions; see manage_ui.h.
#include "ui_scale.h"
#include "manage_ui.h"
#include "i18n.h"
#include "theme.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "mod_zip.h"
#include "stage_copy.h"
#include "content_delete.h"
#include "content_copy.h"
#include "file_dialog.h"

namespace {

// The ### ids keep these popups apart from the windows of the same title (the Mods panel) and from the language.
const char *const kPopupId = "###manage-action";
const char *const kResultPopupId = "###manage-result";

bool isDelete(ManageKind k) { return k == ManageKind::DeleteMod || k == ManageKind::DeleteStage || k == ManageKind::DeleteDigimon || k == ManageKind::DeletePartner || k == ManageKind::DeleteContent; }
bool isContentCopy(ManageKind k) { return k == ManageKind::RenameContent || k == ManageKind::DuplicateContent; }

std::string titleOf(const ManageUi &u) {
    const ManageKind k = u.pending.kind;
    const char *noun = u.pending.target.noun.c_str();
    if (k == ManageKind::DeleteContent) return trf("Delete %s", noun);
    if (k == ManageKind::RenameContent) return trf("Rename %s", noun);
    if (k == ManageKind::DuplicateContent) return trf("Duplicate %s", noun);
    switch (k) {
    case ManageKind::NewMod: return tr("New mod");
    case ManageKind::RenameMod: return tr("Rename mod");
    case ManageKind::DeleteMod: return tr("Delete mod");
    case ManageKind::RenameStage: return tr("Rename stage");
    case ManageKind::DuplicateStage: return tr("Duplicate stage");
    case ManageKind::DeleteStage: return tr("Delete stage");
    case ManageKind::DeleteDigimon: return tr("Delete Digimon");
    case ManageKind::DeletePartner: return tr("Delete partner package");
    case ManageKind::InstallZip: return tr("Install mod");
    default: return tr("Mods");
    }
}

bool nameOk(const ManageUi &u) {
    std::string n = u.name;
    if (isContentCopy(u.pending.kind)) return contentKeyValid(n) && !u.blocked;
    if (u.pending.kind == ManageKind::NewMod || u.pending.kind == ManageKind::RenameMod) return validModFolderName(n);
    return validNewStageName(n);
}

// The preview of a rename or duplicate for the name typed now: what is made, which files get the new name, the warnings. A name that cannot be used says why (and blocks the button).
void previewCopy(ManageUi &u) {
    u.previewFor = u.name;
    CopyPlan plan;
    std::string why;
    const CopyHow how = u.pending.kind == ManageKind::RenameContent ? CopyHow::Rename : CopyHow::Duplicate;
    if (contentCopyPlan(how, u.pending.target, u.name, plan, why)) {
        u.detail = contentCopyText(plan);
        u.blocked = false;
    } else {
        u.detail = why;
        u.blocked = true;
    }
}

bool endsWithZip(const std::string &p) {
    if (p.size() < 4) return false;
    std::string t = p.substr(p.size() - 4);
    for (char &c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return t == ".zip";
}

} // namespace

void manageBegin(ManageUi &u, ManageKind kind, const std::string &mod, const std::string &stage, const std::string &modsDir, const StageView *open) {
    u.pending = ManageRequest();
    u.pending.kind = kind;
    u.pending.mod = mod;
    u.pending.stage = stage;
    u.pending.key = kind == ManageKind::DeleteDigimon || kind == ManageKind::DeletePartner ? stage : "";
    u.detail.clear();
    u.blocked = false;
    u.openStageNote.clear();
    u.kindChoice = 0;
    std::string initial;
    if (kind == ManageKind::RenameMod) initial = mod;
    else if (kind == ManageKind::RenameStage) initial = stage;
    else if (kind == ManageKind::DuplicateStage) initial = stage + "-copy";
    std::snprintf(u.name, sizeof u.name, "%s", initial.c_str());
    bool stageOpen = open != nullptr && !open->readOnly && open->mod == mod && (stage.empty() || open->name == stage);
    if (stageOpen && (kind == ManageKind::RenameMod || kind == ManageKind::DeleteMod || kind == ManageKind::RenameStage || kind == ManageKind::DeleteStage))
        u.openStageNote = trf("The open stage %s:%s is closed first (you are asked about unsaved changes).", open->mod.c_str(), open->name.c_str());
    if (kind == ManageKind::DeleteMod) {
        std::string dir = modsDir + "/" + mod;
        u.detail = trf("Moves the mod %s (%s, %d stage(s)) to %s.", mod.c_str(), dir.c_str(), countModStages(dir), trashDestinationText(dir, modsDir).c_str());
    } else if (kind == ManageKind::DeleteStage) {
        std::string dir = modsDir + "/" + mod + "/stages/" + stage;
        u.detail = trf("Moves the stage %s:%s (%s) to %s.", mod.c_str(), stage.c_str(), dir.c_str(), trashDestinationText(dir, modsDir).c_str());
    }
    if (kind == ManageKind::DeleteDigimon || kind == ManageKind::DeletePartner) { // W36a: the exact list, before confirming
        DeletePlan plan;
        std::string why;
        if (contentDeletePlan(kind == ManageKind::DeletePartner ? DeleteWhat::Partner : DeleteWhat::Digimon, mod, stage, plan, why)) {
            u.detail = contentDeleteText(plan);
        } else {
            u.detail = why;
            u.blocked = true;
        }
    }
    u.openRequested = true;
}

void manageBeginContent(ManageUi &u, ManageKind kind, const ContentTarget &target) {
    u.pending = ManageRequest();
    u.pending.kind = kind;
    u.pending.mod = target.mod;
    u.pending.target = target;
    u.detail.clear();
    u.blocked = false;
    u.openStageNote.clear();
    u.kindChoice = 0;
    u.previewFor.clear();
    const std::string bareName = target.key.rfind(target.mod + ":", 0) == 0 ? target.key.substr(target.mod.size() + 1) : target.key;
    if (kind == ManageKind::DeleteContent) {
        DeletePlan plan;
        std::string why;
        if (contentDeleteTargetPlan(target, plan, why)) {
            u.detail = contentDeleteText(plan);
        } else {
            u.detail = why;
            u.blocked = true;
        }
    } else {
        std::snprintf(u.name, sizeof u.name, "%s", kind == ManageKind::RenameContent ? bareName.c_str() : (bareName + "-copy").c_str());
        previewCopy(u);
        if (kind == ManageKind::RenameContent) { // the name is the old one until the user types: nothing to preview yet
            u.detail = tr("Type the new name.");
            u.blocked = true;
        }
    }
    u.openRequested = true;
}

void manageShowResult(ManageUi &u, const std::string &title, const ManageResult &r) {
    u.result = r;
    u.resultTitle = title;
    u.resultRequested = true;
}

void manageExportZip(ManageUi &u, const std::string &mod, const std::string &modsDir) {
    FileDialogRequest fd;
    fd.kind = FileDialogKind::Save;
    fd.title = tr("Export mod as .zip");
    fd.start = mod + ".zip";
    fd.patterns = {"*.zip"};
    fd.description = tr("Zip archive (.zip)");
    fileDialogOpen(fd, [&u, mod, modsDir](const std::string &chosen) {
        ManageRequest req;
        req.kind = ManageKind::ExportZip;
        req.mod = mod;
        req.zipPath = chosen;
        if (!endsWithZip(req.zipPath)) req.zipPath += ".zip";
        ManageResult r;
        performManage(req, modsDir, r);
        manageShowResult(u, TR_NOOP("Export mod as .zip"), r);
    });
}

void manageInstallPick(ManageUi &u, const std::string &modsDir, std::function<void()> onInstalled) {
    FileDialogRequest fd;
    fd.title = tr("Install mod from .zip");
    fd.patterns = {"*.zip"};
    fd.description = tr("Zip archive (.zip)");
    fileDialogOpen(fd, [&u, modsDir, onInstalled](const std::string &chosen) {
        if (manageInstallDropped(u, chosen.c_str(), modsDir) && onInstalled) onInstalled();
    });
}

bool manageInstallDropped(ManageUi &u, const char *path, const std::string &modsDir) {
    if (path == nullptr || !endsWithZip(path)) return false;
    ManageRequest req;
    req.kind = ManageKind::InstallZip;
    req.zipPath = path;
    ManageResult r;
    if (performManage(req, modsDir, r)) {
        manageShowResult(u, TR_NOOP("Install mod"), r);
        return true;
    }
    if (r.needsReplace) { // ask first: the old folder goes to the trash
        ModZipInfo info;
        std::string err;
        inspectModZip(path, info, err);
        u.pending = req;
        u.pending.mod = info.mod;
        u.detail = trf("A mod named %s is installed already. Replacing it moves the installed folder (%s) to %s and installs the one from %s.", info.mod.c_str(),
                       (modsDir + "/" + info.mod).c_str(), trashDestinationText(modsDir + "/" + info.mod, modsDir).c_str(), path);
        u.openStageNote.clear();
        u.openRequested = true;
        return false;
    }
    manageShowResult(u, TR_NOOP("Install mod"), r);
    return false;
}

bool drawManageDialogs(ManageUi &u, ManageRequest &req) {
    bool confirmed = false;
    ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    if (u.openRequested) {
        ImGui::OpenPopup(kPopupId);
        u.openRequested = false;
    }
    const std::string popupName = std::string(tr("Manage mods")) + kPopupId;
    const std::string resultName = std::string(tr(u.resultTitle.c_str())) + kResultPopupId; // resultTitle is an English key (TR_NOOP at the caller)
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(ImGui::GetFontSize() * 40, 4000));
    if (ImGui::BeginPopupModal(popupName.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ManageKind k = u.pending.kind;
        ImGui::TextUnformatted(titleOf(u).c_str());
        ImGui::Separator();
        bool go = false, canGo = true;
        if (k == ManageKind::InstallZip) {
            ImGui::TextWrapped("%s", u.detail.c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("%s", tr("Nothing is deleted for good: you can put it back from there."));
        } else if (isDelete(k)) {
            ImGui::TextWrapped("%s", u.detail.c_str());
            ImGui::Spacing();
            if (!u.blocked) ImGui::TextWrapped("%s", tr("Nothing is deleted for good: you can put it back from there."));
        } else if (isContentCopy(k)) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
            uiPushMono();
            if (ImGui::InputText(trId("name"), u.name, sizeof u.name, ImGuiInputTextFlags_CharsNoBlank | ImGuiInputTextFlags_EnterReturnsTrue)) go = true;
            uiPopMono();
            if (u.previewFor != u.name) previewCopy(u);
            ImGui::Spacing();
            if (u.blocked) ImGui::TextColored(themeError(), "%s", u.detail.c_str());
            else ImGui::TextWrapped("%s", u.detail.c_str());
            canGo = nameOk(u);
        } else {
            if (k == ManageKind::NewMod) ImGui::TextWrapped("%s", tr("A new mod: a folder with a mod.json, a README.txt and the folders of its kind."));
            else if (k == ManageKind::RenameMod)
                ImGui::TextWrapped(tr("Renames the mod's folder and every \"%s:...\" name inside the mod's own files. Other mods that use \"%s:...\" are not changed and may break."),
                                   u.pending.mod.c_str(), u.pending.mod.c_str());
            else if (k == ManageKind::RenameStage)
                ImGui::TextWrapped(tr("Renames the folder and the references to %s:%s in this mod's other stages (exits and warps). Other mods that use it are not changed."),
                                   u.pending.mod.c_str(), u.pending.stage.c_str());
            else if (k == ManageKind::DuplicateStage) ImGui::TextWrapped(tr("Copies %s:%s into a new stage of the same mod."), u.pending.mod.c_str(), u.pending.stage.c_str());
            ImGui::Spacing();
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
            uiPushMono(); // a name is an id: code to the modder
            if (ImGui::InputText(trId("name"), u.name, sizeof u.name, ImGuiInputTextFlags_CharsNoBlank | ImGuiInputTextFlags_EnterReturnsTrue)) go = true;
            uiPopMono();
            if (k == ManageKind::NewMod) {
                static const char *const kinds[] = {"assets", "content"};
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
                ImGui::Combo(trId("kind"), &u.kindChoice, kinds, 2);
            }
            canGo = nameOk(u);
            if (!canGo && u.name[0] != '\0')
                ImGui::TextColored(themeError(), "%s", (k == ManageKind::NewMod || k == ManageKind::RenameMod) ? tr("1 to 48 characters of a-z, 0-9, - and _")
                                                                                                                              : tr("1 to 48 characters of a-z, 0-9, - and _, and not \"s\" and three digits"));
        }
        if (!u.openStageNote.empty()) {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", u.openStageNote.c_str());
        }
        ImGui::Spacing();
        const char *label = k == ManageKind::InstallZip ? trId("Replace") : isDelete(k) ? trId("Move to trash") : k == ManageKind::NewMod ? trId("Create") : (k == ManageKind::DuplicateStage || k == ManageKind::DuplicateContent) ? trId("Duplicate") : trId("Rename");
        if (u.blocked) canGo = false;
        if (!canGo) ImGui::BeginDisabled();
        if (ImGui::Button(label)) go = true;
        if (!canGo) ImGui::EndDisabled();
        ImGui::SameLine();
        bool cancel = ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (go && canGo) {
            req = u.pending;
            req.newName = u.name;
            req.modKind = u.kindChoice == 1 ? "content" : "assets";
            if (k == ManageKind::InstallZip) req.enable = true; // the user confirmed the replace
            confirmed = true;
            ImGui::CloseCurrentPopup();
        } else if (cancel) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (u.resultRequested) {
        ImGui::OpenPopup(kResultPopupId);
        u.resultRequested = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(ImGui::GetFontSize() * 44, 4000));
    if (ImGui::BeginPopupModal(resultName.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr(u.resultTitle.c_str()));
        ImGui::Separator();
        if (!u.result.ok) ImGui::TextColored(themeError(), tr("Failed: %s"), u.result.error.c_str());
        else ImGui::TextWrapped("%s", u.result.summary.c_str());
        for (const std::string &n : u.result.notes) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", n.c_str());
        }
        ImGui::Spacing();
        if (ImGui::Button(trId("OK")) || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return confirmed;
}
