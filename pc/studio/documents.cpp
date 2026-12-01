// The documents' shell; see documents.h.
#include "documents.h"

#include <algorithm>
#include <map>
#include <set>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "imgui_internal.h" // ImGuiWindow::WasActive
#include "theme.h"
#include "ui_widgets.h"

namespace {

struct Entry {
    DocumentSpec spec;
    bool shown = false;
};

std::map<std::string, Entry> gNow, gPrev; // the documents listed this frame and last frame (the question and Ctrl+S use last frame's, which is complete)
std::set<std::string> gClosed;            // asked to close and confirmed: the next documentBegin of each reports Closed
std::string gFocusReq;                    // the tab to bring to the front when it is drawn
int gFocusTries = 0;                      // frames it has asked for
std::string gFocusNow, gFocusPrev;        // the document whose window has the focus (this frame, last frame)
std::string gAsk;                         // the document whose close question is up
bool gAskOpen = false;                    // the question must be opened this frame
bool gQuitAsk = false, gQuitOpen = false, gQuitGo = false;
std::string gAskMessage;
std::map<std::string, int> gEpoch;        // the layout epoch each document was docked in

std::string windowName(const DocumentSpec &spec) { return spec.title + (spec.dirty ? " *" : "") + "###doc:" + spec.id; }

const Entry *entryOf(const std::string &id) {
    const auto it = gPrev.find(id);
    if (it != gPrev.end()) return &it->second;
    const auto now = gNow.find(id);
    return now != gNow.end() ? &now->second : nullptr;
}

// Saves a document by the registry's last frame (it may not be drawn: another workspace); false with the reason.
bool saveEntry(const Entry &e, std::string &why) {
    if (!e.spec.save) return true; // nothing to write
    return e.spec.save(why);
}

} // namespace

DocumentFrame documentBegin(const DocumentSpec &spec) {
    Entry &e = gNow[spec.id];
    e.spec = spec;
    e.shown = false;
    if (gClosed.erase(spec.id) > 0) {
        gNow.erase(spec.id);
        return DocumentFrame::Closed;
    }
    if (spec.workspace != currentWorkspace()) return DocumentFrame::Hidden;
    const ImGuiID centre = workspaceCentreDock();
    const int epoch = workspaceLayoutEpoch();
    int &seen = gEpoch.try_emplace(spec.id, -1).first->second;
    if (centre != 0) ImGui::SetNextWindowDockID(centre, seen != epoch ? ImGuiCond_Always : ImGuiCond_Appearing); // a rebuilt layout puts every document back in the centre
    seen = epoch;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x * 0.5f, vp->Size.y * 0.7f), ImGuiCond_FirstUseEver); // (only when it floats)
    const std::string name = windowName(spec);
    const bool wantFocus = gFocusReq == spec.id;
    if (wantFocus) { // a new tab asks for the focus as it opens; one that exists selects its tab (until it is the one in front: the dock settles over a frame or two)
        const ImGuiWindow *w = ImGui::FindWindowByName(name.c_str());
        if (w != nullptr && w->WasActive) {
            ImGui::SetWindowFocus(name.c_str());
            if (w->DockNode != nullptr && w->DockNode->TabBar != nullptr) w->DockNode->TabBar->NextSelectedTabId = w->TabId; // (the dock keeps the tab it had until it is told)
        } else ImGui::SetNextWindowFocus();
    }
    bool open = true;
    const bool visible = ImGui::Begin(name.c_str(), &open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing); // (the focus is asked for when a document is opened, not taken by every tab that comes back with its workspace)
    if (wantFocus && workspaceSettled() && ((visible && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) || ++gFocusTries > 30)) { // (not before the workspace's layout is in: loading it selects the tabs it saved)
        gFocusReq.clear();
        gFocusTries = 0;
    }
    if (!open) { // the tab's close button
        ImGui::End();
        if (spec.dirty) {
            gAsk = spec.id;
            gAskOpen = true;
            return DocumentFrame::Hidden;
        }
        gNow.erase(spec.id);
        gEpoch.erase(spec.id);
        return DocumentFrame::Closed;
    }
    if (!visible) {
        ImGui::End();
        return DocumentFrame::Hidden;
    }
    e.shown = true;
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) gFocusNow = spec.id;
    return DocumentFrame::Shown;
}

void documentEnd() { ImGui::End(); }

void documentToolbar(const DocumentSpec &spec, const std::string &status, bool statusOk, const std::function<void()> &extra) {
    if (spec.save) {
        ImGui::BeginDisabled(!spec.dirty);
        if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###docsave").c_str())) {
            std::string why;
            spec.save(why);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Save this document (Ctrl+S when it has the focus)."));
        if (spec.revert) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!spec.dirty);
            if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Revert") + "###docrevert").c_str())) spec.revert();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Throw away the changes that are not saved and read the file again."));
        }
    }
    if (extra) {
        if (spec.save) ImGui::SameLine();
        extra();
    }
    if (!status.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(statusOk ? themeOk() : themeError(), "%s", status.c_str());
    } else if (spec.dirty) {
        ImGui::SameLine();
        ImGui::TextColored(themeWarn(), "%s", tr("Edited, not saved"));
    }
    ImGui::Separator();
}

void documentFocus(const std::string &id) {
    gFocusReq = id;
    gFocusTries = 0;
}

void documentForget(const std::string &id) {
    gNow.erase(id);
    gPrev.erase(id);
    gEpoch.erase(id);
    gClosed.erase(id);
    if (gAsk == id) gAsk.clear();
}

void documentsBeginFrame() {
    gPrev.swap(gNow);
    gNow.clear();
    gFocusPrev = gFocusNow;
    gFocusNow.clear();
}

void documentsDraw() {
    // The question of one document that closes with unsaved changes.
    if (!gAsk.empty() && entryOf(gAsk) == nullptr) gAsk.clear(); // it is gone
    const std::string title = std::string(tr("Unsaved changes")) + "###docunsaved";
    if (gAskOpen && !gAsk.empty()) ImGui::OpenPopup(title.c_str());
    gAskOpen = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const Entry *e = gAsk.empty() ? nullptr : entryOf(gAsk);
        if (e == nullptr) ImGui::CloseCurrentPopup();
        else {
            ImGui::Text(tr("%s has changes that are not saved."), e->spec.title.c_str());
            ImGui::TextUnformatted(tr("What should happen to them?"));
            if (!gAskMessage.empty()) ImGui::TextColored(themeError(), "%s", gAskMessage.c_str());
            ImGui::Spacing();
            bool done = false;
            if (ImGui::Button(trId("Save"))) done = documentsAnswer(DocumentAnswer::Save);
            ImGui::SameLine();
            if (ImGui::Button(trId("Discard"))) done = documentsAnswer(DocumentAnswer::Discard) || done;
            ImGui::SameLine();
            if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) done = documentsAnswer(DocumentAnswer::Cancel) || done;
            if (gAsk.empty()) ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    // Quit with unsaved documents.
    const std::string quitTitle = std::string(tr("Unsaved changes")) + "###docquit";
    if (gQuitAsk) {
        gQuitAsk = false;
        gQuitOpen = true;
        ImGui::OpenPopup(quitTitle.c_str());
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(quitTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("These documents have changes that are not saved:"));
        for (const auto &kv : gPrev)
            if (kv.second.spec.dirty) ImGui::BulletText("%s", kv.second.spec.title.c_str());
        if (!gAskMessage.empty()) ImGui::TextColored(themeError(), "%s", gAskMessage.c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Save all"))) documentsAnswerQuit(DocumentAnswer::Save);
        ImGui::SameLine();
        if (ImGui::Button(trId("Discard"))) documentsAnswerQuit(DocumentAnswer::Discard);
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) documentsAnswerQuit(DocumentAnswer::Cancel);
        if (!gQuitOpen) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void documentsRequestClose(const std::string &id) {
    const Entry *e = entryOf(id);
    if (e == nullptr) return;
    if (e->spec.dirty) {
        gAsk = id;
        gAskOpen = true;
    } else gClosed.insert(id);
}

bool documentsAnswer(DocumentAnswer a) {
    const Entry *e = gAsk.empty() ? nullptr : entryOf(gAsk);
    if (e == nullptr) return false;
    if (a == DocumentAnswer::Cancel) {
        gAsk.clear();
        gAskMessage.clear();
        return true;
    }
    if (a == DocumentAnswer::Save) {
        std::string why;
        if (!saveEntry(*e, why)) {
            gAskMessage = why;
            return false;
        }
    }
    gClosed.insert(gAsk);
    gAsk.clear();
    gAskMessage.clear();
    return true;
}

bool documentsAnswerQuit(DocumentAnswer a) {
    if (!gQuitOpen && !gQuitAsk) return false;
    if (a == DocumentAnswer::Save) {
        std::string why;
        for (const auto &kv : gPrev)
            if (kv.second.spec.dirty && !saveEntry(kv.second, why)) {
                gAskMessage = kv.second.spec.title + ": " + why;
                return false;
            }
    }
    gQuitAsk = false;
    gQuitOpen = false;
    gAskMessage.clear();
    gQuitGo = a != DocumentAnswer::Cancel;
    return true;
}

bool documentsSaveFocused(std::string &why) {
    const Entry *e = gFocusPrev.empty() ? nullptr : entryOf(gFocusPrev);
    if (e == nullptr) {
        why = "no document has the focus";
        return false;
    }
    if (!e->spec.save) {
        why = "the document is read-only";
        return false;
    }
    return e->spec.save(why);
}

bool documentsSaveAll(std::string &why) {
    for (const auto &kv : gPrev)
        if (kv.second.spec.dirty && !saveEntry(kv.second, why)) {
            why = kv.second.spec.title + ": " + why;
            return false;
        }
    return true;
}

bool documentsSave(const std::string &id, std::string &why) {
    const Entry *e = entryOf(id);
    if (e == nullptr || !e->spec.save) {
        why = e == nullptr ? "no such document" : "the document is read-only";
        return false;
    }
    return e->spec.save(why);
}

bool documentsRevert(const std::string &id) {
    const Entry *e = entryOf(id);
    if (e == nullptr || !e->spec.revert || !e->spec.dirty) return false;
    e->spec.revert();
    return true;
}

bool documentsHandleSave() {
    if (ImGui::GetIO().WantTextInput || !ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) return false;
    const Entry *e = gFocusPrev.empty() ? nullptr : entryOf(gFocusPrev);
    if (e == nullptr || !e->spec.save) return false;
    if (e->spec.dirty) {
        std::string why;
        e->spec.save(why);
    }
    return true;
}

std::string documentsFocusedId() { return gFocusPrev; }

std::vector<std::string> documentsOpen() {
    std::vector<std::string> out;
    for (const auto &kv : gPrev) out.push_back(kv.first);
    return out;
}

std::vector<std::string> documentsOpenIn(Workspace w) {
    std::vector<std::string> out;
    for (const auto &kv : gPrev)
        if (kv.second.spec.workspace == w) out.push_back(kv.first);
    return out;
}

bool documentsListedIn(Workspace w) {
    for (const auto &kv : gNow)
        if (kv.second.spec.workspace == w) return true;
    return false;
}

bool documentsIsOpen(const std::string &id) { return gPrev.count(id) > 0; }
bool documentsIsShown(const std::string &id) {
    const auto it = gPrev.find(id);
    return it != gPrev.end() && it->second.shown;
}
bool documentsIsDirty(const std::string &id) {
    const auto it = gPrev.find(id);
    return it != gPrev.end() && it->second.spec.dirty;
}

bool documentsAnyDirty() {
    for (const auto &kv : gPrev)
        if (kv.second.spec.dirty) return true;
    return false;
}

std::string documentsFrontIn(Workspace w) {
    for (const auto &kv : gPrev)
        if (kv.second.spec.workspace == w && kv.second.shown) return kv.first;
    return std::string();
}

std::string documentsQuestion() { return gAsk; }

void documentsAskQuit() { gQuitAsk = true; }
bool documentsQuitAsked() { return gQuitAsk || gQuitOpen; }
bool documentsTakeQuitGo() {
    const bool go = gQuitGo;
    gQuitGo = false;
    return go;
}
