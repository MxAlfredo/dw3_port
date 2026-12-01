#include "lab_view.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "art_import.h"
#include "art_ui.h"
#include "card_face.h"
#include "i18n.h"
#include "imgui.h"
#include "theme.h"
#include "ui_widgets.h"
#include "../core/png_read.h"
extern "C" {
#include "../shim/lab_chart.h"
#include "../shim/lab_sheet.h"
#include "../shim/partner_art.h"
}

extern "C" unsigned char *pcCdReadDiscFile(int file, size_t *len); // shim/host_cd.c: the disc's bytes of a file number (NULL without a disc)

namespace fs = std::filesystem;

namespace {

constexpr int kLabSheetFile = 0x2C5; // FILE_LAB_SPRITES of the European disc (include/menus/digimon_lab.h); the textures are the next file

struct Sheet {
    bool tried = false;
    int frames = 0;
    std::vector<std::vector<uint8_t>> rgba; // [frame] 32x32x4, empty when the frame could not be decoded
} gSheet;

void loadSheet() {
    if (gSheet.tried) return;
    gSheet.tried = true;
    size_t n1 = 0, n2 = 0;
    unsigned char *sheet = pcCdReadDiscFile(kLabSheetFile, &n1), *tex = pcCdReadDiscFile(kLabSheetFile + 1, &n2);
    gSheet.rgba.assign(LAB_SHEET_FRAMES, std::vector<uint8_t>());
    if (sheet != nullptr && tex != nullptr) {
        for (int f = 0; f < LAB_SHEET_FRAMES; f++) {
            std::vector<uint8_t> px(kLabSide * kLabSide * 4);
            if (labSheetFrame(sheet, n1, tex, n2, f, px.data()) == 0) {
                gSheet.rgba[static_cast<size_t>(f)] = px;
                gSheet.frames++;
            }
        }
    }
    std::free(sheet);
    std::free(tex);
}

bool readFile(const std::string &path, std::vector<uint8_t> &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

// An indexed PNG as RGBA (index 0 of a picture with tRNS clear stays clear); w x h as the file has them.
bool pngRgba(const std::vector<uint8_t> &bytes, std::vector<uint8_t> &rgba, int &w, int &h) {
    PngImage p;
    char why[160];
    if (pngReadIndexed(bytes.data(), bytes.size(), &p, why, sizeof why) != 0) return false;
    w = p.w;
    h = p.h;
    rgba.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 0);
    for (int i = 0; i < w * h; i++) {
        const int idx = p.px[i];
        rgba[static_cast<size_t>(i) * 4] = p.rgb[3 * idx];
        rgba[static_cast<size_t>(i) * 4 + 1] = p.rgb[3 * idx + 1];
        rgba[static_cast<size_t>(i) * 4 + 2] = p.rgb[3 * idx + 2];
        rgba[static_cast<size_t>(i) * 4 + 3] = idx < p.nAlpha ? p.alpha[idx] : 255;
    }
    pngImageFree(&p);
    return true;
}

std::string labFilePath(const std::string &mod, const std::string &key) {
    const std::string dir = artModDir(mod);
    return dir.empty() ? std::string() : (fs::path(dir) / "digimon" / key / "lab.png").string();
}

} // namespace

int labViewSheetFrames() {
    loadSheet();
    return gSheet.frames;
}

LabPictureFile labPictureCheck(const std::string &path) {
    LabPictureFile r;
    std::error_code ec;
    if (path.empty() || !fs::is_regular_file(path, ec)) return r;
    r.present = true;
    std::vector<uint8_t> bytes;
    if (!readFile(path, bytes)) {
        r.why = tr("The file cannot be read.");
        return r;
    }
    PngImage p;
    char why[200];
    if (pngReadIndexed(bytes.data(), bytes.size(), &p, why, sizeof why) == 0) {
        r.w = p.w;
        r.h = p.h;
        pngImageFree(&p);
    }
    PaArt art;
    int reduced = 0;
    if (paLabFromPngFit(bytes.data(), bytes.size(), &art, &reduced, why, sizeof why) != 0) {
        r.why = why; // the game's own words
        return r;
    }
    paFree(&art);
    r.ok = true;
    r.reducedFrom = reduced;
    return r;
}

namespace {
const std::string kDw3Digimon = "dw3:digimon/";

// the file a mod patches an original form's lab picture with: digimon/d<nnn>/lab.png
std::string originalPatchPath(const std::string &mod, int id) {
    char key[16];
    std::snprintf(key, sizeof key, "d%03d", id);
    return mod.empty() ? std::string() : labFilePath(mod, key);
}
} // namespace

std::string labFormKeyOf(const std::string &ref, const std::string &mod) {
    if (mod.empty()) return std::string();
    if (ref.rfind(kDw3Digimon, 0) == 0) {
        const int id = std::atoi(ref.c_str() + kDw3Digimon.size());
        if (labChartFrameOf(id) < 0) return std::string();
        char key[16];
        std::snprintf(key, sizeof key, "d%03d", id);
        return key;
    }
    const size_t colon = ref.find(':');
    if (colon == std::string::npos || ref.compare(0, colon, mod) != 0) return std::string();
    return ref.substr(colon + 1);
}

LabPicture labPictureOf(const std::string &ref, const std::string &mod) {
    LabPicture pic;
    const std::string &dw3 = kDw3Digimon;
    if (ref.rfind(dw3, 0) == 0) {
        const int id = std::atoi(ref.c_str() + dw3.size());
        const std::string patch = originalPatchPath(mod, id);
        if (labFormKeyOf(ref, mod).size() > 0 && labPictureCheck(patch).ok) {
            std::vector<uint8_t> bytes, px;
            int w = 0, h = 0;
            if (readFile(patch, bytes) && pngRgba(bytes, px, w, h) && w == kLabSide && h == kLabSide) {
                pic.source = LabPicture::Mod;
                pic.rgba = px;
                return pic;
            }
        }
        const int frame = labChartFrameOf(id);
        loadSheet();
        if (frame >= 0 && frame < LAB_SHEET_FRAMES && !gSheet.rgba[static_cast<size_t>(frame)].empty()) {
            pic.source = LabPicture::Original;
            pic.rgba = gSheet.rgba[static_cast<size_t>(frame)];
        }
        return pic;
    }
    const size_t colon = ref.find(':');
    if (colon == std::string::npos) return pic;
    const std::string path = labFilePath(ref.substr(0, colon), ref.substr(colon + 1));
    if (!labPictureCheck(path).ok) return pic;
    std::vector<uint8_t> bytes, px;
    int w = 0, h = 0;
    if (readFile(path, bytes) && pngRgba(bytes, px, w, h) && w == kLabSide && h == kLabSide) {
        pic.source = LabPicture::Mod;
        pic.rgba = px;
    }
    return pic;
}

LabPicture labPictureFromPortrait(const std::string &path) {
    LabPicture pic;
    std::vector<uint8_t> bytes, px;
    int w = 0, h = 0;
    if (path.empty() || !readFile(path, bytes) || !pngRgba(bytes, px, w, h) || w < kLabSide || h != kLabSide) return pic;
    pic.rgba.assign(kLabSide * kLabSide * 4, 0);
    for (int y = 0; y < kLabSide; y++) std::memcpy(&pic.rgba[static_cast<size_t>(y) * kLabSide * 4], &px[static_cast<size_t>(y) * static_cast<size_t>(w) * 4], kLabSide * 4);
    pic.source = LabPicture::Portrait;
    return pic;
}

// ---- textures ----

namespace {

std::map<std::string, unsigned> gTex; // key -> GL texture

unsigned textureOf(const std::string &key, const LabPicture &pic) {
    if (pic.source == LabPicture::Missing) return 0;
    auto it = gTex.find(key);
    if (it != gTex.end()) return it->second;
    const unsigned t = cardFaceTexture(0, pic.rgba.data(), kLabSide, kLabSide);
    gTex[key] = t;
    return t;
}

std::string fileStamp(const std::string &path) {
    std::error_code ec;
    const auto t = fs::last_write_time(path, ec);
    return ec ? std::string("-") : std::to_string(static_cast<long long>(t.time_since_epoch().count())) + ":" + std::to_string(fs::file_size(path, ec));
}

// the cache key of a form reference: a mod file's changes with the file
std::string refKey(const std::string &ref, const std::string &mod) {
    const size_t colon = ref.find(':');
    if (ref.rfind("dw3:", 0) == 0 && !mod.empty()) return ref + "@" + mod + "@" + fileStamp(originalPatchPath(mod, std::atoi(ref.c_str() + kDw3Digimon.size())));
    if (ref.rfind("dw3:", 0) == 0 || colon == std::string::npos) return ref;
    return ref + "@" + fileStamp(labFilePath(ref.substr(0, colon), ref.substr(colon + 1)));
}

int gPage = 0;

const ImU32 kTan = IM_COL32(200, 168, 96, 255);
const ImU32 kNavy = IM_COL32(10, 18, 70, 255);
const ImU32 kPanel = IM_COL32(18, 28, 90, 255);
const ImU32 kFrameDark = IM_COL32(8, 8, 12, 255);

// A form's picture in the lab's frame at screen position `p0`, `k` screen pixels to a game pixel; the "?" of the lab's empty row when there is none.
void drawFramed(ImDrawList *dl, ImVec2 p0, float k, unsigned tex, bool hover = false) {
    const ImVec2 a(p0.x - 2 * k, p0.y - 2 * k), b(p0.x + (kLabSide + 2) * k, p0.y + (kLabSide + 2) * k);
    dl->AddRectFilled(a, b, kFrameDark);
    if (tex != 0) dl->AddImage(static_cast<ImTextureID>(tex), p0, ImVec2(p0.x + kLabSide * k, p0.y + kLabSide * k));
    else {
        const char *q = "?";
        const float fs = 14 * k;
        const ImVec2 sz = ImGui::GetFont()->CalcTextSizeA(fs, 1000.f, 0.f, q);
        dl->AddText(ImGui::GetFont(), fs, ImVec2(p0.x + (kLabSide * k - sz.x) / 2, p0.y + (kLabSide * k - sz.y) / 2), kTan, q);
    }
    dl->AddRect(a, b, hover ? IM_COL32(255, 255, 255, 255) : kTan, 0.f, 0, std::max(1.f, 1.5f * k));
}

} // namespace

void labViewInvalidate() {
    for (auto &kv : gTex) cardFaceFreeTexture(kv.second);
    gTex.clear();
}

int labChartViewPage() { return gPage; }
void labChartViewSetPage(int page) { gPage = std::max(0, std::min(3, page)); }

void labChartView(const std::string &name, const std::vector<LabViewRecipe> &chart, const std::string &firstForm, const std::string &portraitPath,
                  const std::function<std::string(const std::string &)> &titleOf, const std::string &mod) {
    if (chart.size() < 16) return;
    const float em = ImGui::GetFontSize();
    // page arrows (the game's L1 / R1)
    ImGui::PushID("labchartview");
    if (ImGui::Button("<##prev")) labChartViewSetPage(gPage - 1);
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%d/4", gPage + 1);
    ImGui::SameLine();
    if (ImGui::Button(">##next")) labChartViewSetPage(gPage + 1);
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", tr("L1 / R1 turn the page in the game."));
    const float avail = ImGui::GetContentRegionAvail().x;
    const float k = std::max(1.f, std::min(avail / 320.f, em * 0.9f * 0.5f * 3.f));
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(320 * k, 240 * k));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    dl->AddRectFilled(o, P(320, 240), kPanel);
    // the title bar and the page counter, as the game's
    dl->AddRectFilled(P(0, 14), P(162, 37), kNavy);
    dl->AddRect(P(0, 14), P(162, 37), IM_COL32(110, 110, 210, 255), 0.f, 0, std::max(1.f, k));
    dl->AddText(ImGui::GetFont(), 9 * k, P(8, 20), IM_COL32(235, 235, 245, 255), trf("%s digivolution", name.c_str()).c_str());
    dl->AddRectFilled(P(240, 14), P(320, 37), kNavy);
    dl->AddRect(P(240, 14), P(320, 37), IM_COL32(110, 110, 210, 255), 0.f, 0, std::max(1.f, k));
    dl->AddText(ImGui::GetFont(), 9 * k, P(250, 20), IM_COL32(235, 235, 245, 255), (std::to_string(gPage + 1) + "/4").c_str());

    // the big picture of the first form
    LabPicture big = labPictureOf(firstForm, mod);
    if (big.source == LabPicture::Missing) big = labPictureFromPortrait(portraitPath);
    const std::string bigKey = big.source == LabPicture::Portrait ? "portrait:" + portraitPath + "@" + fileStamp(portraitPath) : refKey(firstForm, mod);
    std::string hover;
    // a click on a picture opens the Art window's import for that form in the open mod (W35b); a chart with no mod to write into does nothing
    const std::string clickHint = std::string("\n") + tr("Click to change the picture.");
    auto cellOver = [&](ImVec2 p0) {
        return mouse.x >= p0.x && mouse.x <= p0.x + kLabSide * k && mouse.y >= p0.y && mouse.y <= p0.y + kLabSide * k && ImGui::IsWindowHovered();
    };
    auto cellClick = [&](const std::string &ref) {
        const std::string key = labFormKeyOf(ref, mod);
        if (key.empty()) return false;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) artEditorShowImport(mod, ArtKind::LabPicture, "", key);
        return true;
    };
    const bool bigOver = cellOver(P(20, 50));
    drawFramed(dl, P(20, 50), k, textureOf(bigKey, big), bigOver && !labFormKeyOf(firstForm, mod).empty());
    if (bigOver && !firstForm.empty()) {
        const bool can = cellClick(firstForm);
        hover = (titleOf ? titleOf(firstForm) : firstForm) + (big.source == LabPicture::Portrait ? std::string("\n") + tr("No lab picture yet: the portrait stands in for it.") : std::string()) + (can ? clickHint : std::string());
    }
    const int firstCell = gPage * 4;
    int lastLine = -1, firstLine = -1;
    for (int m = 0; m < 4; m++) {
        const LabViewRecipe &r = chart[static_cast<size_t>(firstCell + m)];
        int first = -1, last = -1;
        for (int n = 0; n < 5; n++)
            if (!r.forms[n].empty()) {
                if (first < 0) first = n;
                last = n;
            }
        if (first < 0) continue;
        const float y = 50.f + m * 46.f;
        if (firstLine < 0) firstLine = m;
        lastLine = m;
        // the connectors: from the trunk to the first form of the line, and between the forms
        const float cy = y + 16.f;
        const float ct = std::max(1.f, 4.f * k);
        dl->AddRectFilled(P(61, cy - 2), P(74 + first * 40.f, cy + 2), kTan);
        for (int n = first; n < last; n++) dl->AddRectFilled(P(74 + n * 40.f + 34, cy - 2), P(74 + (n + 1) * 40.f - 2, cy + 2), kTan);
        (void)ct;
        for (int n = first; n <= last; n++) {
            const std::string &ref = r.forms[n];
            if (ref.empty()) continue;
            const ImVec2 p0 = P(74.f + n * 40.f, y);
            const LabPicture pic = labPictureOf(ref, mod);
            const bool over = cellOver(p0);
            drawFramed(dl, p0, k, textureOf(refKey(ref, mod), pic), over);
            if (over) hover = (titleOf ? titleOf(ref) : ref) + (pic.source == LabPicture::Missing ? std::string("\n") + tr("No picture: the lab draws a \"?\".") : std::string()) + (cellClick(ref) ? clickHint : std::string());
        }
    }
    if (firstLine >= 0) dl->AddRectFilled(P(59, 66), P(63, 50.f + lastLine * 46.f + 18), kTan); // the trunk down from the big picture
    if (firstLine < 0) dl->AddText(ImGui::GetFont(), 9 * k, P(80, 110), IM_COL32(180, 180, 210, 255), tr("(empty)"));
    dl->AddText(ImGui::GetFont(), 8 * k, P(285, 208), IM_COL32(235, 235, 245, 255), "R1");
    dl->AddRect(o, P(320, 240), IM_COL32(110, 110, 210, 255));
    if (!hover.empty()) uiTooltipText(hover.c_str());
    ImGui::TextColored(themeTextMuted(), "%s", labViewSheetFrames() > 0 ? tr("The originals' pictures are read from your own disc; a form of a mod shows its lab picture, or a \"?\" when it has none.")
                                                                     : tr("The game's own pictures need your disc (it is not open here): the originals show a \"?\" in this view; in the game they have theirs."));
    ImGui::PopID();
}

// ---- the slot ----

void labPictureSlot(const std::string &mod, const std::string &formKey) {
    const std::string path = labFilePath(mod, formKey);
    const LabPictureFile f = labPictureCheck(path);
    ImGui::PushID("labpicslot");
    ImGui::TextWrapped("%s", tr("Digimon Lab picture: exactly 32x32 pixels, up to 16 colours, colour 0 transparent (a PNG). The lab draws it in its chart wherever the partner shows this form, and a partner's first form also as the big picture. Without one the lab draws a \"?\"; a partner's first form then shows its portrait."));
    if (path.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Open the mod first."));
        ImGui::PopID();
        return;
    }
    ImGui::TextColored(themeTextMuted(), "digimon/%s/lab.png", formKey.c_str());
    if (!f.present) {
        ImGui::TextColored(themeWarn(), "%s", tr("No lab picture yet: the lab shows a \"?\" for this form."));
    } else if (!f.ok) {
        ImGui::TextColored(themeError(), "%s", trf("The game refuses this file: %s", f.why.c_str()).c_str());
        ImGui::TextWrapped("%s", tr("Import it again with the Art window: it cuts and scales a picture to 32x32 and reduces the colours, showing the result before it writes."));
    } else {
        ImGui::TextColored(themeOk(), "%s", f.reducedFrom != 0 ? trf("The game takes it, reducing its %d colours to 16.", f.reducedFrom).c_str() : tr("The game takes it as it is."));
        const std::string ref = mod + ":" + formKey;
        const LabPicture pic = labPictureOf(ref);
        const unsigned tex = textureOf(refKey(ref, mod), pic);
        const float em = ImGui::GetFontSize();
        const float k = std::max(2.f, em * 0.25f);
        const ImVec2 o = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2((kLabSide + 4) * k * 2 + em * 2, (kLabSide + 4) * k));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        drawFramed(dl, ImVec2(o.x + 2 * k, o.y + 2 * k), k, tex);                                                 // as the lab draws it (frame and all)
        dl->AddRectFilled(ImVec2(o.x + (kLabSide + 4) * k + em, o.y), ImVec2(o.x + (kLabSide + 4) * k * 2 + em, o.y + (kLabSide + 4) * k), IM_COL32(60, 60, 70, 255));
        if (tex != 0) dl->AddImage(static_cast<ImTextureID>(tex), ImVec2(o.x + (kLabSide + 4) * k + em + 2 * k, o.y + 2 * k), ImVec2(o.x + (kLabSide + 4) * k + em + (kLabSide + 2) * k, o.y + (kLabSide + 2) * k));
        ImGui::TextColored(themeTextMuted(), "%s", tr("Left: in the lab's frame. Right: on grey, as the file is."));
    }
    if (ImGui::Button((std::string(f.present ? tr("Replace the picture...") : tr("Choose a picture...")) + "###labpick").c_str())) artEditorShowImport(mod, ArtKind::LabPicture, "", formKey);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the Art window on this form: pick any picture, it is checked against the lab's rules, cut and scaled to 32x32 if needed and reduced to 16 colours, with a preview of each step, and written into the mod."));
    ImGui::PopID();
}
