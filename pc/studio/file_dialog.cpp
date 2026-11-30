// The file picker on a worker thread; see file_dialog.h.
#include "file_dialog.h"

#include <SDL.h>

#include "i18n.h"
#include "imgui.h"
#include "../../third_party/tinyfiledialogs/tinyfiledialogs.h"

namespace {

// One picker at a time: the request, the answer and the function. The worker writes `path` and `cancelled`, then sets `done`
// (SDL_AtomicSet is a full barrier), and the main thread reads them only after it sees `done`.
struct Pending {
    FileDialogRequest req;
    std::function<void(const std::string &)> onChosen;
    std::string path;
    bool cancelled = false;
};

Pending gPending;
SDL_atomic_t gBusy;  // 1 from fileDialogOpen until fileDialogPump took the answer
SDL_atomic_t gDone;  // 1 when the worker has the answer

int worker(void *) {
    std::vector<const char *> patterns;
    for (const std::string &p : gPending.req.patterns) patterns.push_back(p.c_str());
    const int n = static_cast<int>(patterns.size());
    const char *const *pat = n > 0 ? patterns.data() : nullptr;
    const char *desc = gPending.req.description.empty() ? nullptr : gPending.req.description.c_str();
    const char *chosen = gPending.req.kind == FileDialogKind::Save
                             ? tinyfd_saveFileDialog(gPending.req.title.c_str(), gPending.req.start.c_str(), n, pat, desc)
                             : tinyfd_openFileDialog(gPending.req.title.c_str(), gPending.req.start.c_str(), n, pat, desc, 0);
    gPending.cancelled = chosen == nullptr || chosen[0] == '\0';
    gPending.path = gPending.cancelled ? std::string() : std::string(chosen);
    SDL_AtomicSet(&gDone, 1);
    return 0;
}

} // namespace

bool fileDialogOpen(const FileDialogRequest &req, std::function<void(const std::string &path)> onChosen) {
    if (SDL_AtomicGet(&gBusy) != 0) return false;
    gPending = Pending();
    gPending.req = req;
    gPending.onChosen = std::move(onChosen);
    SDL_AtomicSet(&gDone, 0);
    SDL_AtomicSet(&gBusy, 1);
    SDL_Thread *t = SDL_CreateThread(worker, "file-dialog", nullptr);
    if (t == nullptr) {
        SDL_AtomicSet(&gBusy, 0);
        return false;
    }
    SDL_DetachThread(t);
    return true;
}

bool fileDialogBusy() { return SDL_AtomicGet(&gBusy) != 0; }

void fileDialogPump() {
    if (SDL_AtomicGet(&gBusy) == 0 || SDL_AtomicGet(&gDone) == 0) return;
    Pending answer = std::move(gPending);
    gPending = Pending();
    SDL_AtomicSet(&gBusy, 0);
    if (!answer.cancelled && answer.onChosen) answer.onChosen(answer.path);
}

void fileDialogDrawVeil() {
    if (!fileDialogBusy()) return;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    dl->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(0, 0, 0, 140));
    const char *text = tr("Choose the file in the file picker window.");
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 at(vp->Pos.x + (vp->Size.x - size.x) * 0.5f, vp->Pos.y + (vp->Size.y - size.y) * 0.5f);
    dl->AddText(at, ImGui::GetColorU32(ImGuiCol_Text), text);
}
