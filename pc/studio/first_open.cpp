// The first-open panel; see first_open.h.
#include "first_open.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "i18n.h"
#include "theme.h"
#include "imgui.h"

#include "../../third_party/tinyfiledialogs/tinyfiledialogs.h"
#include "file_dialog.h"

extern "C" {
int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c: checks the image (a .bin or a .cue), "arg" NULL: the one the game remembers
int inputCfgReadDisc(char *out, int cap);             // shim/input_cfg.c: [disc] path of the settings file
int inputCfgSaveDisc(const char *path);               // the same, written now: only that section of the file changes
#include "../shim/port_paths.h"
}

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

const size_t kTailLines = 60;

bool pathExists(const std::string &p) {
#ifdef _WIN32
    return _access(p.c_str(), 0) == 0;
#else
    struct stat st;
    return stat(p.c_str(), &st) == 0;
#endif
}

// A file dialog tool exists (Linux: zenity or kdialog in the PATH; the others have their own), so tinyfd does not fall back to asking in a terminal.
bool haveFileDialog() {
#if defined(_WIN32) || defined(__APPLE__)
    return true;
#else
    const char *path = std::getenv("PATH");
    if (path == nullptr) return false;
    std::string all = path;
    size_t from = 0;
    while (from <= all.size()) {
        size_t colon = all.find(':', from);
        std::string dir = all.substr(from, colon == std::string::npos ? std::string::npos : colon - from);
        if (!dir.empty()) {
            for (const char *tool : {"zenity", "kdialog"})
                if (access((dir + "/" + tool).c_str(), X_OK) == 0) return true;
        }
        if (colon == std::string::npos) break;
        from = colon + 1;
    }
    return false;
#endif
}

void addLine(FirstOpen &f, const std::string &line) {
    if (line.empty()) return;
    int n = 0, total = 0, used = 0;
    if (std::sscanf(line.c_str(), "export: %d/%d %n", &n, &total, &used) == 2 && used > 0) {
        f.step = n;
        f.total = total;
        f.stepName = line.substr(static_cast<size_t>(used));
        f.subStatus.clear();
    } else if (line.compare(0, 12, "export-all: ") == 0) {
        f.subStatus = line.substr(12);
    }
    f.tail.push_back(line);
    while (f.tail.size() > kTailLines) f.tail.pop_front();
}

void addText(FirstOpen &f, const std::string &text) {
    for (char c : text) {
        if (c == '\n') {
            addLine(f, f.partial);
            f.partial.clear();
        } else if (c != '\r') {
            f.partial += c;
        }
    }
}

// The step names the exporters print are English words of the host; the known ones are translated.
const char *stepLabel(const std::string &name) {
    static const char *const known[] = {TR_NOOP("Stage data"), TR_NOOP("Videos"), TR_NOOP("Audio"), TR_NOOP("Models"), TR_NOOP("Stages"), TR_NOOP("Raw"),
                                        TR_NOOP("Partners"), TR_NOOP("Menus"), TR_NOOP("Stage objects"), TR_NOOP("Cards"), TR_NOOP("Sprites")};
    for (const char *k : known)
        if (name == k) return tr(k);
    return name.c_str();
}

std::string dataFolder() {
    char dir[PP_CAP];
    return portPath(PP_DATA, dir, sizeof dir) ? std::string(dir) : std::string();
}

void fillDisc(FirstOpen &f) {
    char remembered[1024];
    f.disc = inputCfgReadDisc(remembered, sizeof remembered) ? remembered : "";
    f.discError.clear();
}

} // namespace

bool firstOpenIsStale(const StudioOptions &opt) {
    std::string dir = dataFolder();
    if (dir.empty()) return false; // no user folder: nothing can be exported here
    if (opt.dataCurrent != nullptr) return !opt.dataCurrent(dir.c_str());
    return !pathExists(dir + "/stages/manifest.json");
}

void firstOpenCheck(FirstOpen &f, const StudioOptions &opt) {
    f.needed = firstOpenIsStale(opt);
    fillDisc(f);
    if (f.needed) f.openNow = true;
}

void firstOpenRequest(FirstOpen &f, const StudioOptions &opt) {
    (void)opt;
    if (!f.running) {
        f.finished = false;
        f.startError.clear();
        fillDisc(f);
    }
    f.openNow = true;
}

bool firstOpenStart(FirstOpen &f, const StudioOptions &opt) {
    f.startError.clear();
    f.discError.clear();
    char bin[1024];
    if (f.disc.empty() || !dpToolDisc(f.disc.c_str(), bin, sizeof bin)) {
        f.discError = f.disc.empty() ? tr("Choose the disc image first.") : tr("That is not a Digimon World 3 (Europe) disc image (.bin or .cue).");
        return false;
    }
    char remembered[1024];
    if (!inputCfgReadDisc(remembered, sizeof remembered) || f.disc != remembered) inputCfgSaveDisc(f.disc.c_str()); // the game finds the same disc next time
    std::string exe = currentExecutable();
    if (exe.empty()) {
        f.startError = tr("The Studio could not find its own executable.");
        return false;
    }
    f.tail.clear();
    f.partial.clear();
    f.step = f.total = 0;
    f.stepName.clear();
    f.subStatus.clear();
    f.finished = false;
    f.ok = false;
    f.rescanDue = false;
    std::string why;
    if (!f.child.start({exe, bin, "--export-all"}, {}, why)) {
        f.startError = why;
        return false;
    }
    (void)opt;
    f.running = true;
    return true;
}

bool firstOpenPoll(FirstOpen &f) {
    if (!f.running) return false;
    std::string out;
    bool alive = f.child.poll(out);
    addText(f, out);
    if (alive) return false;
    addLine(f, f.partial);
    f.partial.clear();
    f.running = false;
    f.finished = true;
    f.exitCode = f.child.exitCode();
    f.ok = f.exitCode == 0;
    if (f.ok) {
        f.step = f.total;
        f.rescanDue = true;
    }
    return true;
}

void firstOpenCancel(FirstOpen &f) {
    if (!f.running) return;
    f.child.cancel();
    f.running = false;
    f.finished = false;
    f.startError.clear();
}

bool drawFirstOpen(FirstOpen &f, const StudioOptions &opt) {
    bool ended = false;
    if (f.running && firstOpenPoll(f) && f.ok) ended = true;
    if (f.openNow) {
        ImGui::OpenPopup(trId("Export the game's data"));
        f.openNow = false;
        f.shown = true;
    }
    ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 34, 0), ImVec2(ImGui::GetFontSize() * 60, ImGui::GetMainViewport()->Size.y * 0.9f));
    if (!ImGui::BeginPopupModal(trId("Export the game's data"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        f.shown = false;
        return ended;
    }
    if (f.running) {
        ImGui::TextWrapped("%s", tr("Exporting the game's data from your disc. This can take several minutes; you can keep the window open."));
        ImGui::Spacing();
        float frac = f.total > 0 ? static_cast<float>(f.step) / static_cast<float>(f.total) : 0.0f;
        char overlay[64];
        std::snprintf(overlay, sizeof overlay, "%d / %d", f.step, f.total);
        ImGui::ProgressBar(frac, ImVec2(-1, 0), overlay);
        if (!f.stepName.empty()) ImGui::Text("%s", trf("Step: %s", stepLabel(f.stepName)).c_str());
        if (!f.subStatus.empty()) ImGui::TextDisabled("%s", f.subStatus.c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Cancel export"))) firstOpenCancel(f);
    } else if (f.finished && f.ok) {
        ImGui::TextWrapped("%s", tr("The game's data is ready. The originals, sprites and tables are available now."));
        ImGui::Spacing();
        if (ImGui::Button(trId("Done")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    } else {
        if (f.finished) {
            ImGui::TextColored(themeError(), "%s", trf("The export failed (exit code %d). The end of its log:", f.exitCode).c_str());
            ImGui::BeginChild("##firstOpenLog", ImVec2(0, ImGui::GetFontSize() * 10), ImGuiChildFlags_Borders);
            for (const std::string &line : f.tail) ImGui::TextUnformatted(line.c_str());
            ImGui::SetScrollHereY(1.0f);
            ImGui::EndChild();
            ImGui::Spacing();
        } else if (f.needed) {
            ImGui::TextWrapped("%s", tr("The Studio needs the game's data (the original stages, sprites and tables) and it is missing or older than this version. It is read from your own disc and kept on this computer."));
        } else {
            ImGui::TextWrapped("%s", tr("Reads the game's data from your disc again. What you edited in the exported files is kept."));
        }
        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Disc image (.bin or .cue):"));
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 30);
        char buf[1024];
        std::snprintf(buf, sizeof buf, "%s", f.disc.c_str());
        if (ImGui::InputText("##disc", buf, sizeof buf)) f.disc = buf;
        ImGui::SameLine();
        if (ImGui::Button(trId("Choose disc..."))) {
            if (haveFileDialog()) {
                FileDialogRequest req;
                req.title = tr("Choose your Digimon World 3 (Europe) disc");
                req.start = f.disc;
                req.patterns = {"*.bin", "*.cue", "*.iso", "*.BIN", "*.CUE", "*.ISO"};
                req.description = tr("Disc image (.bin, .cue, .iso)");
                fileDialogOpen(req, [&f](const std::string &chosen) { // f is the Studio's own first-open state: it outlives the picker
                    f.disc = chosen;
                    f.discError.clear();
                });
            } else {
                f.discError = tr("There is no file picker on this system (install zenity or kdialog): type the path above.");
            }
        }
        if (!f.discError.empty()) ImGui::TextColored(themeError(), "%s", f.discError.c_str());
        if (!f.startError.empty()) ImGui::TextColored(themeError(), "%s", f.startError.c_str());
        ImGui::Spacing();
        bool go = f.finished && !f.ok ? ImGui::Button(trId("Try again")) : ImGui::Button(trId("Export the game's data"));
        if (go) firstOpenStart(f, opt);
        ImGui::SameLine();
        bool leave = f.needed ? ImGui::Button(trId("Not now")) : ImGui::Button(trId("Close"));
        if (leave || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return ended;
}
