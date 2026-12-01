// The Mods panel; see stage_browser.h.
#include "stage_browser.h"

#include "content_browser.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "icons.h"
#include "imgui.h"
#include "theme.h"
#include "ui_widgets.h"
#include "panels.h"
#include "i18n.h"

extern "C" {
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

const char *const kTreeWindow = TR_NOOP("Mods");

bool isOriginalStageName(const char *name) {
    return (name[0] == 's' || name[0] == 'S') && std::isdigit(static_cast<unsigned char>(name[1])) &&
           std::isdigit(static_cast<unsigned char>(name[2])) && std::isdigit(static_cast<unsigned char>(name[3])) && name[4] == '\0';
}

namespace {

PlaceLookup gPlaceLookup = nullptr;

// The lines of the place-name text file the export wrote (<data>/text/<language>/<x>sstname.json, "strings": [{"index", "text"}]), by index. The first language
// folder that has it: the names are the game's, in the language it was exported in.
std::vector<std::string> placeNames(const char *stem = "stname") { // "stname": the places, "starea": the areas
    std::vector<std::string> out;
    char data[PP_CAP];
    if (!portPath(PP_DATA, data, sizeof data)) return out;
    static const char *const kLanguages[][2] = {{"eng", "es"}, {"spa", "ss"}, {"fra", "fs"}, {"ita", "is"}, {"ger", "ds"}};
    for (const auto &lang : kLanguages) {
        std::string path = std::string(data) + "/text/" + lang[0] + "/" + lang[1] + stem + ".json";
        std::FILE *f = std::fopen(path.c_str(), "rb");
        if (f == nullptr) continue;
        std::string text;
        char buf[4096];
        while (size_t n = std::fread(buf, 1, sizeof buf, f)) text.append(buf, n);
        std::fclose(f);
        ExtJson root;
        if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) continue;
        const ExtJson *list = extJsonGet(&root, "strings");
        for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
            const ExtJson *idx = extJsonGet(&list->v[i], "index"), *t = extJsonGet(&list->v[i], "text");
            if (idx == nullptr || idx->t != 0 || t == nullptr || t->t != 1 || t->str == nullptr || idx->num < 0 || idx->num > 4096) continue;
            size_t at = static_cast<size_t>(idx->num);
            if (out.size() <= at) out.resize(at + 1);
            out[at] = t->str;
        }
        extJsonFree(&root);
        break;
    }
    return out;
}

bool isFolder(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// "sNNN" folders of <data>/stages/ with a stage.json, and the name the file gives the stage. Only the start of the file is read: the
// name is the fourth member, long before the lists, and there are almost 300 stages.
std::vector<OriginalStage> originalStages() {
    std::vector<OriginalStage> out;
    std::vector<std::string> places = gPlaceLookup != nullptr ? placeNames() : std::vector<std::string>();
    std::vector<std::string> areas = gPlaceLookup != nullptr ? placeNames("starea") : std::vector<std::string>();
    std::string stages = originalStageFolder("");
    if (stages.empty()) return out;
    DIR *d = opendir(stages.c_str());
    if (d == nullptr) return out;
    while (const dirent *e = readdir(d)) {
        if (!isOriginalStageName(e->d_name)) continue;
        std::string json = stages + "/" + e->d_name + "/stage.json";
        FILE *f = std::fopen(json.c_str(), "rb");
        if (f == nullptr) continue;
        char head[4096];
        size_t n = std::fread(head, 1, sizeof head - 1, f);
        std::fclose(f);
        head[n] = '\0';
        OriginalStage o;
        o.name = e->d_name;
        const char *key = std::strstr(head, "\"name\": \"");
        if (key != nullptr) {
            key += 9;
            const char *end = std::strchr(key, '"');
            if (end != nullptr) o.title.assign(key, static_cast<size_t>(end - key));
        }
        int area = 0, place = 0;
        if (gPlaceLookup != nullptr && gPlaceLookup(std::atoi(o.name.c_str() + 1), &area, &place)) {
            if (place > 0 && place < static_cast<int>(places.size()) && !places[place].empty()) o.title = places[place];
            if (area > 0 && area < static_cast<int>(areas.size())) o.area = areas[area];
        }
        out.push_back(o);
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const OriginalStage &a, const OriginalStage &b) { return a.name < b.name; });
    return out;
}

std::vector<std::string> newStagesOf(const char *modDir) {
    std::vector<std::string> out;
    if (modDir[0] == '\0') return out;
    std::string stages = std::string(modDir) + "/stages";
    DIR *d = opendir(stages.c_str());
    if (d == nullptr) return out;
    while (const dirent *e = readdir(d)) {
        if (e->d_name[0] == '.' || isOriginalStageName(e->d_name)) continue;
        if (isFolder(stages + "/" + e->d_name)) out.push_back(e->d_name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

// The "sNNN" folders of <mod>/stages/ whose stage.json says "format": "stage-patch-v1" (the format member is near the top: only the start is read).
std::vector<std::string> patchesOf(const char *modDir) {
    std::vector<std::string> out;
    if (modDir[0] == '\0') return out;
    std::string stages = std::string(modDir) + "/stages";
    DIR *d = opendir(stages.c_str());
    if (d == nullptr) return out;
    while (const dirent *e = readdir(d)) {
        if (!isOriginalStageName(e->d_name)) continue;
        std::FILE *f = std::fopen((stages + "/" + e->d_name + "/stage.json").c_str(), "rb");
        if (f == nullptr) continue;
        char head[2048];
        size_t n = std::fread(head, 1, sizeof head - 1, f);
        std::fclose(f);
        head[n] = '\0';
        if (std::strstr(head, "\"stage-patch-v1\"") != nullptr) out.push_back(e->d_name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

void setPlaceLookup(PlaceLookup lookup) { gPlaceLookup = lookup; }

namespace {
std::vector<OriginalStage> gKnown;
bool gKnownScanned = false;
} // namespace

const std::vector<OriginalStage> &knownOriginalStages() {
    if (!gKnownScanned) {
        gKnown = originalStages();
        gKnownScanned = true;
    }
    return gKnown;
}

void scanStages(StageBrowser &b) {
    b.originals = originalStages();
    gKnown = b.originals;
    gKnownScanned = true;
    b.stagesOfMod.assign(modsReportCount(), std::vector<std::string>());
    b.patchesOfMod.assign(modsReportCount(), std::vector<std::string>());
    for (int i = 0; i < modsReportCount(); i++) {
        b.stagesOfMod[i] = newStagesOf(modsReportAt(i)->dir);
        b.patchesOfMod[i] = patchesOf(modsReportAt(i)->dir);
    }
    buildContentIndex(b);
}

const char *modStatusWord(int status) {
    switch (status) {
    case MODS_REP_ACTIVE: return tr("enabled");
    case MODS_REP_DISABLED: return tr("disabled");
    case MODS_REP_REJECTED: return tr("rejected");
    case MODS_REP_NOT_LISTED: return tr("not in the load order");
    case MODS_REP_MISSING: return tr("missing");
    default: return "?";
    }
}

std::string originalStageFolder(const std::string &name) {
    char dir[PP_CAP];
    if (!portPath(PP_DATA, dir, sizeof dir)) return "";
    return std::string(dir) + "/stages" + (name.empty() ? "" : "/" + name);
}

std::string stageFolder(const std::string &mod, const std::string &name) {
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (mod == r->name && r->dir[0] != '\0') return std::string(r->dir) + "/stages/" + name;
    }
    return "";
}

void drawStageContextMenu(StageBrowser &b, const std::string &mod, const std::string &stage, bool isPatch, bool rightClicked) {
    if (rightClicked || b.openMenuOf == mod + ":" + stage) {
        ImGui::OpenPopup("stagectx");
        if (!rightClicked) b.openMenuOf.clear();
    }
    if (!ImGui::BeginPopup("stagectx")) return;
    struct Item { const char *label; BrowserAct act; };
    static const Item items[] = {{TR_NOOP("Rename..."), BrowserAct::RenameStage}, {TR_NOOP("Duplicate..."), BrowserAct::DuplicateStage}, {TR_NOOP("Delete..."), BrowserAct::DeleteStage}};
    for (const Item &it : items) {
        if (it.act == BrowserAct::DeleteStage) ImGui::Separator();
        bool canDo = !isPatch || it.act == BrowserAct::DeleteStage; // a patch's folder name is the stage number: it cannot be renamed or copied
        if (ImGui::MenuItem(trId(it.label), nullptr, false, canDo)) {
            b.action = BrowserAction();
            b.action.act = it.act;
            b.action.mod = mod;
            b.action.stage = stage;
        }
    }
    ImGui::EndPopup();
}

bool drawStageBrowser(StageBrowser &b, const char *modsDir, const StageView *open, std::string &mod, std::string &name) {
    bool asked = false;
    if (!panelOpen(PANEL_MODS)) {
        b.drawn = true;
        return false;
    }
    ImGui::Begin(trId(kTreeWindow));
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New mod...") + "###newmod").c_str())) {
        b.action = BrowserAction();
        b.action.act = BrowserAct::NewMod;
    }
    uiSameLineIfFits(tr("Install mod..."));
    if (ImGui::Button((std::string(ICON_PACKAGE "  ") + tr("Install mod...") + "###installmod").c_str())) {
        b.action = BrowserAction();
        b.action.act = BrowserAct::InstallZip;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Install a mod from a .zip. You can also drop the .zip on this window."));
    drawContentBar(b);
    if (b.search[0] != '\0') {
        asked = drawContentSearch(b, open, mod, name);
    } else {
        int n = modsReportCount();
        if (n == 0) ImGui::TextWrapped(tr("No mods yet in %s."), modsDir ? modsDir : tr("(no mods folder)"));
        for (int i = 0; i < n; i++) {
            const ModsReport *r = modsReportAt(i);
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (b.selectedMod == i && !b.sel.active) flags |= ImGuiTreeNodeFlags_Selected;
            ImGui::PushID(i);
            bool off = r->status != MODS_REP_ACTIVE;
            if (off) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            bool openNode = ImGui::TreeNodeEx((std::string(ICON_PACKAGE "  ") + r->name + "###mod").c_str(), flags);
            if (off) ImGui::PopStyleColor();
            if (ImGui::IsItemClicked()) {
                b.selectedMod = i;
                b.sel.active = false;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", modStatusWord(r->status));
            if (b.openMenuOf == r->name) {
                ImGui::OpenPopup("modctx");
                b.openMenuOf.clear();
            }
            if (ImGui::BeginPopupContextItem("modctx")) {
                bool canToggle = r->status == MODS_REP_ACTIVE || (r->status == MODS_REP_DISABLED && r->byUser) || r->status == MODS_REP_NOT_LISTED;
                bool turnOn = r->status != MODS_REP_ACTIVE;
                if (ImGui::MenuItem(turnOn ? trId("Enable") : trId("Disable"), nullptr, false, canToggle)) {
                    b.action = BrowserAction();
                    b.action.act = BrowserAct::ToggleEnabled;
                    b.action.mod = r->name;
                    b.action.enable = turnOn;
                }
                if (!canToggle && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s: %s", modStatusWord(r->status), r->reason);
                bool hasDir = r->dir[0] != '\0';
                if (ImGui::MenuItem(trId("Rename..."), nullptr, false, hasDir)) {
                    b.action = BrowserAction();
                    b.action.act = BrowserAct::RenameMod;
                    b.action.mod = r->name;
                }
                if (ImGui::MenuItem(trId("Open folder"), nullptr, false, hasDir)) {
                    b.action = BrowserAction();
                    b.action.act = BrowserAct::OpenFolder;
                    b.action.mod = r->name;
                }
                if (ImGui::MenuItem(trId("Export as .zip..."), nullptr, false, hasDir)) {
                    b.action = BrowserAction();
                    b.action.act = BrowserAct::ExportZip;
                    b.action.mod = r->name;
                }
                ImGui::Separator();
                if (ImGui::MenuItem(trId("Delete..."), nullptr, false, hasDir)) {
                    b.action = BrowserAction();
                    b.action.act = BrowserAct::DeleteMod;
                    b.action.mod = r->name;
                }
                ImGui::EndPopup();
            }
            if (openNode) {
                for (int t = 0; t < kContentTypeCount; t++)
                    if (drawContentType(b, r->name, i, static_cast<ContentType>(t), open, mod, name)) asked = true;
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        ImGui::Dummy(ImVec2(0, themeSpace(2)));
        // the game's own content comes after the mods: it is for reference and is collapsed until asked for
        if (ImGui::TreeNodeEx(trId("Original game"), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            if (b.originals.empty()) ImGui::TextWrapped("%s", tr("Export the game's data first: File > Export the game's data... (or `boot <disc> --export-all`)."));
            for (int t = 0; t < kContentTypeCount; t++)
                if (drawContentType(b, "", -1, static_cast<ContentType>(t), open, mod, name)) asked = true;
            ImGui::TreePop();
        }
    }
    finishContentActions(b);
    ImGui::End();
    b.drawn = true;
    return asked;
}
