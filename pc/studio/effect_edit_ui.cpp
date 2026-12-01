// The mod effects editor; see effect_edit_ui.h.
#include "effect_edit_ui.h"
#include "effect_model_doc.h"
#include "effect_models.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "card_face.h"
#include "file_dialog.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "inspector.h"
#include "theme.h"
#include "ui_widgets.h"

extern "C" {
#include "../shim/effect_model_mod.h"
#include "../shim/mods.h"
}

namespace {

constexpr int kCanvasW = 320, kCanvasH = 240;

struct Editor {
    EffectDoc doc;
    int sel = -1;            // the selected frame
    double acc = 0;
    bool playing = true;
    unsigned tex = 0;
    int lastTick = -2;
    uint64_t lastRev = 0;
    std::vector<uint8_t> rgba = std::vector<uint8_t>(static_cast<size_t>(kCanvasW) * kCanvasH * 4);
    std::vector<unsigned> thumbs; // a texture per frame
    uint64_t thumbRev = 0;
    std::string message;
    bool messageOk = true;
    // the "New effect" popup
    char newName[64] = "";
    int newMod = 0;
    bool openNew = false;
    int replaceId = 0;       // the id typed in "replaces"
    // the effect models of the mods (W37f)
    std::string modelSel;    // "<mod>:<name>" of the effect model shown, "" for none
    bool openImport = false;
    char importName[64] = "";
    int importMod = 0;
    int importHeight = 700;
    std::string importPath;
};
Editor E;

void freeThumbs() {
    for (unsigned t : E.thumbs) cardFaceFreeTexture(t);
    E.thumbs.clear();
    E.thumbRev = 0;
}

void makeThumbs() {
    if (E.thumbRev == E.doc.revision()) return;
    freeThumbs();
    E.thumbRev = E.doc.revision();
    for (int i = 0; i < E.doc.spec().nframes; i++) {
        SfxmPicture p;
        char why[200] = "";
        const std::string path = E.doc.dir() + "/" + E.doc.spec().frames[i].image;
        unsigned tex = 0;
        if (sfxmPictureRead(path.c_str(), &p, why, sizeof why) == 0) {
            std::vector<uint8_t> px(static_cast<size_t>(p.w) * p.h * 4);
            for (int k = 0; k < p.w * p.h; k++) {
                const int v = p.idx[k];
                px[static_cast<size_t>(k) * 4] = p.rgb[v * 3];
                px[static_cast<size_t>(k) * 4 + 1] = p.rgb[v * 3 + 1];
                px[static_cast<size_t>(k) * 4 + 2] = p.rgb[v * 3 + 2];
                px[static_cast<size_t>(k) * 4 + 3] = p.alpha[v];
            }
            tex = cardFaceTexture(0, px.data(), p.w, p.h);
            sfxmPictureFree(&p);
        }
        E.thumbs.push_back(tex);
    }
}

const char *blendName(int b) {
    switch (b) {
    case 0: return tr("half");
    case 1: return tr("add");
    case 2: return tr("subtract");
    case 3: return tr("quarter");
    default: return tr("none");
    }
}

// The Inspector's body for the selected frame (or the effect itself when none is).
void drawFrameInspector() {
    if (!E.doc.isOpen()) return;
    const SfxmSpec &s = E.doc.spec();
    const float em = ImGui::GetFontSize();
    ImGui::PushID("fxinsp");
    ImGui::TextUnformatted(E.doc.fullName().c_str());
    const int id = E.doc.runtimeId();
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", id >= 0 ? trf("Scripts name it \"%s\"; the game runs it as effect %d.", E.doc.fullName().c_str(), id).c_str() : tr("Not saved yet: it gets its id when you save."));
    ImGui::PopStyleColor();
    if (E.sel < 0 || E.sel >= s.nframes) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Pick a frame to edit it."));
        ImGui::PopID();
        return;
    }
    const int i = E.sel;
    const SfxmFrame &f = s.frames[i];
    ImGui::Separator();
    ImGui::TextColored(themeTextMuted(), "%s", trf("Frame %d: %s", i + 1, f.image).c_str());
    int v[2];
    ImGui::SetNextItemWidth(em * 8);
    v[0] = f.ticks;
    if (ImGui::InputInt(tr("ticks"), &v[0], 1, 10, ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) E.doc.setTicks(i, v[0]);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("How long the frame shows, in ticks (60 to a second)."));
    v[0] = f.offX;
    v[1] = f.offY;
    ImGui::SetNextItemWidth(em * 12);
    if (ImGui::InputInt2(tr("offset"), v, ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) E.doc.setOffset(i, v[0], v[1]);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Where the picture is drawn from the effect's position, in screen pixels."));
    v[0] = f.scaleX;
    v[1] = f.scaleY;
    ImGui::SetNextItemWidth(em * 12);
    if (ImGui::InputInt2(tr("scale %"), v, ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) E.doc.setScale(i, v[0], v[1]);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Percent of the picture's own size, 1 to 800 (100 is as it is)."));
    ImGui::SetNextItemWidth(em * 8);
    if (ImGui::BeginCombo(tr("blend"), blendName(f.blend))) {
        for (int b = -1; b < 4; b++)
            if (ImGui::Selectable(blendName(b), f.blend == b)) E.doc.setBlend(i, b);
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The game's semi-transparency of the frame: half (back and front at half), add, subtract or quarter."));
    ImGui::BeginDisabled(i == 0);
    if (ImGui::Button((std::string(ICON_ARROW_UP) + "###fup").c_str())) {
        E.doc.moveFrame(i, -1);
        E.sel = i - 1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(i + 1 >= s.nframes);
    if (ImGui::Button((std::string(ICON_ARROW_DOWN) + "###fdown").c_str())) {
        E.doc.moveFrame(i, 1);
        E.sel = i + 1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove the frame") + "###frm").c_str())) {
        E.doc.removeFrame(i);
        E.sel = std::min(E.sel, E.doc.spec().nframes - 1);
    }
    ImGui::PopID();
}

void selectFrame(int i) {
    E.sel = i;
    inspectorSetSelection(trf("Effect %s", E.doc.fullName().c_str()), drawFrameInspector, []() { return E.doc.isOpen(); });
}

void addFrameFrom(const std::string &path) {
    std::string why, note;
    if (E.doc.addFrame(path, 4, why, &note)) {
        E.message = note.empty() ? std::string(tr("Frame added.")) : trf("Frame added (%s).", note.c_str());
        E.messageOk = true;
        selectFrame(E.doc.spec().nframes - 1);
    } else {
        E.message = why;
        E.messageOk = false;
    }
}

std::vector<std::string> contentMods() {
    std::vector<std::string> out;
    for (int m = 0; m < modsCount(); m++)
        if (std::strcmp(modsKindOf(m), "content") == 0) out.push_back(modsNameOf(m));
    return out;
}

} // namespace

EffectDoc &effectEditorDoc() { return E.doc; }

void effectEditorSelectFrame(int i) {
    if (E.doc.isOpen() && i >= 0 && i < E.doc.spec().nframes) selectFrame(i);
}

bool effectEditorActive() { return E.doc.isOpen() || !E.modelSel.empty(); }

void effectEditorShowModel(const std::string &sel) {
    E.doc = EffectDoc();
    E.modelSel = sel;
    inspectorClearSelection();
}

void effectEditorAskNew(bool model) {
    (model ? E.openImport : E.openNew) = true;
}

void effectEditorLeave() {
    E.modelSel.clear();
    E.doc = EffectDoc();
    E.sel = -1;
    E.lastTick = -2;
}

void effectEditorFree() {
    freeThumbs();
    cardFaceFreeTexture(E.tex);
    E.tex = 0;
    effectEditorLeave();
}

bool effectEditorOpen(const std::string &mod, const std::string &name, std::string &why) {
    E.doc = EffectDoc();
    if (!E.doc.open(mod, name, why)) return false;
    E.acc = 0;
    E.lastTick = -2;
    selectFrame(E.doc.spec().nframes > 0 ? 0 : -1);
    return true;
}

bool effectEditorNew(const std::string &mod, const std::string &name, std::string &why) {
    E.doc = EffectDoc();
    if (!E.doc.create(mod, name, why)) return false;
    E.acc = 0;
    E.lastTick = -2;
    selectFrame(-1);
    return true;
}

void effectEditorList() {
    const std::vector<std::string> mods = contentMods();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Your effects"));
    if (mods.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("A content mod can have its own effects: make one in the Mods panel."));
    } else {
        for (int i = 0; i < sfxmCount(); i++) {
            const SfxmEffect *fx = sfxmAt(i);
            const std::string label = std::string(fx->mod) + ":" + fx->name + (fx->replaces >= 0 ? "  (" + trf("replaces %d", fx->replaces) + ")" : std::string());
            const bool on = E.doc.isOpen() && E.doc.mod() == fx->mod && E.doc.name() == fx->name;
            if (ImGui::Selectable((label + "###mfx" + std::to_string(i)).c_str(), on) && !on) {
                std::string why;
                if (!effectEditorOpen(fx->mod, fx->name, why)) {
                    E.message = why;
                    E.messageOk = false;
                }
            }
        }
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New effect...") + "###newfx").c_str())) E.openNew = true;
    }
    // the 3D effect models of the mods
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Your effect models"));
    if (!mods.empty()) {
        for (int i = 0; i < emodCount(); i++) {
            const EmodEffect *m = emodAt(i);
            const std::string full = std::string(m->mod) + ":" + m->name;
            if (ImGui::Selectable((full + "###mfm" + std::to_string(i)).c_str(), E.modelSel == full)) {
                E.doc = EffectDoc();
                E.modelSel = full;
                inspectorClearSelection();
            }
        }
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Import effect model...") + "###newfm").c_str())) E.openImport = true;
    }
    if (E.openImport) {
        ImGui::OpenPopup("###newfmpop");
        E.openImport = false;
    }
    if (ImGui::BeginPopupModal((std::string(tr("Import an effect model")) + "###newfmpop").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        E.importMod = std::min(E.importMod, std::max(0, static_cast<int>(mods.size()) - 1));
        if (!mods.empty() && ImGui::BeginCombo(tr("Mod"), mods[static_cast<size_t>(E.importMod)].c_str())) {
            for (size_t k = 0; k < mods.size(); k++)
                if (ImGui::Selectable(mods[k].c_str(), static_cast<int>(k) == E.importMod)) E.importMod = static_cast<int>(k);
            ImGui::EndCombo();
        }
        ImGui::InputText(tr("Name"), E.importName, sizeof E.importName);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
        ImGui::InputInt(tr("height"), &E.importHeight, 50, 100);
        ImGui::TextColored(themeTextMuted(), "%s", tr("The model's height in game units: a projectile or a ring is about 500 to 1500."));
        if (ImGui::Button(tr("Pick the glTF..."))) {
            FileDialogRequest req;
            req.title = tr("Pick the glTF file of the model");
            req.patterns = {"*.gltf"};
            req.description = tr("glTF 2.0 file (.gltf, with its .bin and PNG next to it)");
            fileDialogOpen(req, [](const std::string &path) { E.importPath = path; });
        }
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", E.importPath.empty() ? tr("no file yet") : E.importPath.c_str());
        ImGui::TextColored(themeTextMuted(), "%s", tr("Scripts call it \"<mod>:<name>\". Its first animation is the effect's motion."));
        ImGui::BeginDisabled(mods.empty() || E.importName[0] == '\0' || E.importPath.empty());
        if (ImGui::Button(tr("Import"))) {
            std::string why;
            int id = -1;
            if (effectModelImport(mods[static_cast<size_t>(E.importMod)], E.importName, E.importPath, E.importHeight, id, why)) {
                E.message = trf("Effect model %s:%s ready as %d.", mods[static_cast<size_t>(E.importMod)].c_str(), E.importName, id);
                E.messageOk = true;
                E.doc = EffectDoc();
                E.modelSel = mods[static_cast<size_t>(E.importMod)] + ":" + E.importName;
                E.importName[0] = '\0';
                E.importPath.clear();
                ImGui::CloseCurrentPopup();
            } else {
                E.message = why;
                E.messageOk = false;
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        if (!E.message.empty() && !E.messageOk) ImGui::TextColored(themeError(), "%s", E.message.c_str());
        ImGui::EndPopup();
    }
    if (E.openNew) {
        ImGui::OpenPopup("###newfxpop");
        E.openNew = false;
    }
    if (ImGui::BeginPopupModal((std::string(tr("New effect")) + "###newfxpop").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        E.newMod = std::min(E.newMod, std::max(0, static_cast<int>(mods.size()) - 1));
        if (!mods.empty() && ImGui::BeginCombo(tr("Mod"), mods[static_cast<size_t>(E.newMod)].c_str())) {
            for (size_t k = 0; k < mods.size(); k++)
                if (ImGui::Selectable(mods[k].c_str(), static_cast<int>(k) == E.newMod)) E.newMod = static_cast<int>(k);
            ImGui::EndCombo();
        }
        ImGui::InputText(tr("Name"), E.newName, sizeof E.newName);
        ImGui::TextColored(themeTextMuted(), "%s", tr("Scripts call it \"<mod>:<name>\". Letters a-z, digits, - and _."));
        ImGui::BeginDisabled(mods.empty() || E.newName[0] == '\0');
        if (ImGui::Button(tr("Create"))) {
            std::string why;
            if (effectEditorNew(mods[static_cast<size_t>(E.newMod)], E.newName, why)) {
                E.message = tr("Add the frames' pictures, then Save.");
                E.messageOk = true;
                E.newName[0] = '\0';
                ImGui::CloseCurrentPopup();
            } else {
                E.message = why;
                E.messageOk = false;
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        if (!E.message.empty() && !E.messageOk) ImGui::TextColored(themeError(), "%s", E.message.c_str());
        ImGui::EndPopup();
    }
}

// The summary of the effect model picked in the list: what it is called, the id the game runs it as, its size, and how to use it.
void drawGameEffectModel(int id) {
    ImGui::TextUnformatted(trf("Effect model %d", id).c_str());
    EffectModelInfo *info = effectModelInfo(id);
    ImGui::TextColored(themeTextMuted(), "%s", tr("An original effect model of the game: read only."));
    if (info->ok) ImGui::TextColored(themeTextMuted(), "%s", info->ticks >= kEffectModelForever ? tr("Its motion loops: it stays until the script ends.") : trf("Its motion lasts %d ticks (%.1f s); the effect ends with it.", info->ticks, info->ticks / 60.0).c_str());
    else ImGui::TextColored(themeError(), "%s", info->why.c_str());
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", tr("A technique's script throws it with an \"Effect model\" row; play such a technique in the Techniques tab to see it fly."));
    ImGui::PopStyleColor();
}

void drawEffectModel() {
    if (E.modelSel.rfind("dw3:", 0) == 0) {
        drawGameEffectModel(std::atoi(E.modelSel.c_str() + 4));
        return;
    }
    const int id = emodIdOfName(E.modelSel.c_str());
    const EmodEffect *m = emodFind(id);
    ImGui::TextUnformatted(E.modelSel.c_str());
    if (m == nullptr) {
        ImGui::TextColored(themeWarn(), "%s", tr("This effect model is not in the mods any more."));
        return;
    }
    EffectModelInfo *info = effectModelInfo(id);
    ImGui::TextColored(themeTextMuted(), "%s", trf("The game runs it as effect model %d; the script's rows name it \"%s\".", id, E.modelSel.c_str()).c_str());
    if (info->ok) ImGui::TextColored(themeTextMuted(), "%s", info->ticks >= kEffectModelForever ? tr("Its motion loops: it stays until the script ends.") : trf("Its motion lasts %d ticks (%.1f s); the effect ends with it.", info->ticks, info->ticks / 60.0).c_str());
    else ImGui::TextColored(themeError(), "%s", info->why.c_str());
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", tr("Use it in a script: an \"Effect model\" row (and a \"Load effect model\" row before it) with this name. Play a technique that throws it in the Model panel to see it fly."));
    ImGui::PopStyleColor();
    if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove the effect model") + "###rmfm").c_str())) {
        std::string why;
        if (effectModelRemove(m->mod, m->name, why)) E.modelSel.clear();
        else {
            E.message = why;
            E.messageOk = false;
        }
    }
    if (!E.message.empty()) ImGui::TextColored(E.messageOk ? themeTextMuted() : themeError(), "%s", E.message.c_str());
}

void effectEditorMain() {
    if (!E.modelSel.empty() && !E.doc.isOpen()) {
        drawEffectModel();
        return;
    }
    if (!E.doc.isOpen()) return;
    const float em = ImGui::GetFontSize();
    ImGui::TextUnformatted(E.doc.fullName().c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", E.doc.spec().replaces >= 0 ? trf("replaces the game's effect %d", E.doc.spec().replaces).c_str() : tr("a new effect"));
    if (E.doc.dirty()) {
        ImGui::SameLine();
        ImGui::TextColored(themeWarn(), "%s", tr("not saved"));
    }
    ImGui::BeginDisabled(!E.doc.canUndo());
    if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Undo") + "###fxundo").c_str())) E.doc.undo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!E.doc.canRedo());
    if (ImGui::Button((std::string(ICON_REDO_2 "  ") + tr("Redo") + "###fxredo").c_str())) E.doc.redo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!E.doc.dirty() || E.doc.spec().nframes < 1);
    if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###fxsave").c_str())) {
        std::string why;
        E.messageOk = E.doc.save(why);
        E.message = E.messageOk ? trf("Saved %s", (E.doc.dir() + "/effect.json").c_str()) : why;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add a frame...") + "###fxadd").c_str())) {
        FileDialogRequest req;
        req.title = tr("Pick a picture for the frame");
        req.patterns = {"*.png"};
        req.description = tr("PNG picture (.png)");
        fileDialogOpen(req, [](const std::string &path) { addFrameFrom(path); });
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Any PNG: it is reduced to the 15 colours and transparency the game's 4-bit textures hold, and copied into the effect's folder."));
    ImGui::SameLine();
    {
        int r = E.doc.spec().replaces;
        bool replace = r >= 0;
        if (ImGui::Checkbox(tr("Replaces a game effect"), &replace)) E.doc.setReplaces(replace ? std::max(0, E.replaceId) : -1);
        if (replace) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(em * 7);
            if (ImGui::InputInt("##repl", &r, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) {
                E.replaceId = r;
                E.doc.setReplaces(r);
            }
        }
    }
    if (!E.message.empty()) ImGui::TextColored(E.messageOk ? themeTextMuted() : themeError(), "%s", E.message.c_str());
    std::string why;
    SfxFx *fx = E.doc.preview(why);
    if (fx == nullptr) {
        ImGui::TextColored(E.doc.spec().nframes < 1 ? themeTextMuted() : themeError(), "%s", why.c_str());
    } else {
        const int ticks = sfxTicks(fx);
        if (E.playing) E.acc += static_cast<double>(ImGui::GetIO().DeltaTime) * 60.0;
        if (ticks > 0 && E.acc >= ticks + 20) E.acc = 0;
        int tick = std::max(0, std::min(ticks - 1, static_cast<int>(E.acc)));
        if (tick != E.lastTick || E.lastRev != E.doc.revision()) {
            sfxRender(fx, tick, kCanvasW, kCanvasH, kCanvasW / 2, kCanvasH / 2, E.rgba.data());
            E.tex = cardFaceTexture(E.tex, E.rgba.data(), kCanvasW, kCanvasH);
            E.lastTick = tick;
            E.lastRev = E.doc.revision();
        }
        ImGui::TextColored(themeTextMuted(), "%s", trf("%d ticks (%.1f s), tick %d", ticks, ticks / 60.0, tick).c_str());
        const float scale = std::max(1.0f, std::min(2.0f, (ImGui::GetContentRegionAvail().y - em * 12) / kCanvasH));
        const ImVec2 size(kCanvasW * scale, kCanvasH * scale), p0 = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(32, 36, 48, 255));
        if (E.tex != 0) dl->AddImage(static_cast<ImTextureID>(E.tex), p0, ImVec2(p0.x + size.x, p0.y + size.y));
        ImGui::Dummy(size);
        if (ImGui::Button(E.playing ? tr("Pause") : tr("Play"))) E.playing = !E.playing;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 18);
        int t = tick;
        if (ImGui::SliderInt("##fxscrub", &t, 0, ticks > 0 ? ticks - 1 : 0)) {
            E.acc = t;
            E.playing = false;
        }
    }
    // the frames, one line each: a thumbnail, its number, its file and ticks; a click selects it (its properties are in the Inspector)
    makeThumbs();
    ImGui::Separator();
    if (ImGui::BeginChild("##fxframes", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
        const SfxmSpec &s = E.doc.spec();
        for (int i = 0; i < s.nframes; i++) {
            ImGui::PushID(i);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float row = em * 2.2f;
            if (ImGui::Selectable("##frame", E.sel == i, 0, ImVec2(0, row))) selectFrame(i);
            ImDrawList *dl = ImGui::GetWindowDrawList();
            if (static_cast<size_t>(i) < E.thumbs.size() && E.thumbs[static_cast<size_t>(i)] != 0)
                dl->AddImage(static_cast<ImTextureID>(E.thumbs[static_cast<size_t>(i)]), ImVec2(p0.x + 2, p0.y + 1), ImVec2(p0.x + 2 + row - 2, p0.y + row - 1));
            char line[200];
            std::snprintf(line, sizeof line, "%d   %s   %d ticks   offset (%d, %d)   scale %d x %d %%   %s", i + 1, s.frames[i].image, s.frames[i].ticks, s.frames[i].offX, s.frames[i].offY, s.frames[i].scaleX, s.frames[i].scaleY, blendName(s.frames[i].blend));
            dl->AddText(ImVec2(p0.x + row + em * 0.5f, p0.y + (row - em) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), line);
            ImGui::PopID();
        }
        if (s.nframes == 0) ImGui::TextColored(themeTextMuted(), "%s", tr("No frames yet: Add a frame... brings a picture in."));
    }
    ImGui::EndChild();
}
