// The Art window; see art_ui.h.
#include "art_ui.h"
#include "documents.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>

extern "C" {
#include "../shim/port_paths.h"
}

#include "anim_model.h"
#include "asset_grid.h"
#include "card_face.h"
#include "catalogue.h"
#include "i18n.h"
#include "icons.h"
#include "material_library.h"
#include "imgui.h"
#include "inspector.h"
#include "stage_browser.h"
#include "tools.h"
#include "theme.h"
#include "ui_widgets.h"
#include "file_dialog.h"

namespace fs = std::filesystem;

#define kInfoLabel(i) artKindInfo(static_cast<ArtKind>(i)).label

namespace {

struct Pic {
    unsigned tex = 0;
    int w = 0, h = 0;
};

// One animation editor's state (the sprite tab and the training tab each have one).
struct AnimUi {
    AnimDoc doc;
    std::map<std::string, Pic> pics; // by file name
    int clip = 0, selStep = -1, selFrame = -1; // the picked step of the animation, or the picked frame of the sprite (the Inspector shows it)
    bool playing = true;
    double acc = 0;     // ticks played in the current step
    int playStep = 0;
    float speed = 60.f; // ticks a second in the preview: the game's rate is not proven, the slider lets you judge
    std::string message;
    bool messageOk = true;
};

// One open picture, sprite or training: a document (documents.h) of its own, which page it shows is fixed when it opens.
struct State {
    std::string id;          // the document's id: "art:import:<n>", "art:sprite:<mod>/<folder>", "art:training:<mod>/<partner>/<training>", "art:original:<sprite>"
    bool wantFocus = true;   // bring its tab forward on the next frame
    ArtTab tab = ArtTab::Import;
    std::string what;        // Sprite / Training: the folder the document opened ("<sprite>" or "<partner>/<training>")
    std::string mod;
    bool viewOnly = false;   // W27: a sprite of the game's own data/sprites shown read-only (no mod, no Save); viewName is its folder
    std::string viewName;
    // import
    ArtRequest req;
    char key[64] = "", sub[64] = "", path[600] = "";
    bool keyAuto = true;           // material: the name is the one suggested from the file (a typed name is never replaced by a suggestion)
    std::string category = "other"; // material: the dock group the new material goes to
    FaceSource src;
    bool haveSrc = false;
    ArtPlan plan;
    ArtImage img;
    bool imported = false;
    unsigned srcTex = 0, fitTex = 0, redTex = 0, curTex = 0, origTex = 0;
    int curW = 0, curH = 0, origW = 0, origH = 0;
    bool menuKnown = false;      // menu piece: the size and colour mode came from the export's menu.json (else the person types them)
    std::string menuNote;        // why the export could not say (shown under the fields)
    std::vector<std::string> menuScreens;
    std::vector<std::string> gameList; // game picture: "folder/file/stem" of the export's images/ (W35c)
    std::vector<ArtMenuPiece> menuPieces; // of the screen typed in `key`
    std::string menuPiecesOf;    // the screen menuPieces was read for
    // what exists for the target fields (S12): refreshed when the form changes (refreshTargets)
    std::vector<std::string> stageList, partnerList, formList, cardList, objStageList, objPieceList;
    std::string objPiecesOf;     // the stage objPieceList was read for
    char newSprite[64] = "";     // the Sprite tab's "new sprite.json": the folder's name
    std::string newSpriteMsg;
    bool newSpriteOk = true;
    std::string readError, message;
    bool messageOk = true;
    bool dirty = true;
    AnimUi anim; // the sprite or training this document edits (tab Sprite or Training)
};
std::vector<std::unique_ptr<State>> gDocs;
State *S = nullptr; // the document being drawn or touched

State *docFind(const std::string &id) {
    for (auto &d : gDocs)
        if (d->id == id) return d.get();
    return nullptr;
}

// The document for `id`, made (blank) when it is not open yet; S points at it and its tab comes forward. `fresh` tells the caller to fill it.
bool docOpen(const std::string &id, ArtTab tab, const std::string &mod, Workspace ws) {
    setWorkspace(ws);
    State *d = docFind(id);
    const bool fresh = d == nullptr;
    if (fresh) {
        gDocs.push_back(std::make_unique<State>());
        d = gDocs.back().get();
        d->id = id;
        d->tab = tab;
        d->mod = mod;
    }
    d->wantFocus = true;
    S = d;
    return fresh;
}

int gImportSerial = 0;

void freePic(Pic &p) {
    cardFaceFreeTexture(p.tex);
    p.w = p.h = 0;
}

void freeImportTextures() {
    cardFaceFreeTexture(S->srcTex);
    cardFaceFreeTexture(S->fitTex);
    cardFaceFreeTexture(S->redTex);
    cardFaceFreeTexture(S->curTex);
    cardFaceFreeTexture(S->origTex);
}

void freeAnim(AnimUi &a) {
    for (auto &kv : a.pics) freePic(kv.second);
    a.pics.clear();
}

const Pic *picOf(AnimUi &a, const std::string &file) {
    if (file.empty()) return nullptr;
    auto it = a.pics.find(file);
    if (it == a.pics.end()) {
        Pic p;
        FaceSource fs2;
        std::string why;
        if (cardFaceLoadFile((fs::path(a.doc.folder()) / file).string(), fs2, why)) {
            p.tex = cardFaceTexture(0, fs2.rgba.data(), fs2.w, fs2.h);
            p.w = fs2.w;
            p.h = fs2.h;
        }
        it = a.pics.emplace(file, p).first;
    }
    return it->second.tex != 0 ? &it->second : nullptr;
}

void drawPic(const char *caption, unsigned tex, int w, int h, float box) {
    ImGui::BeginGroup();
    ImGui::TextColored(themeTextMuted(), "%s", caption);
    const float k = std::min(box / static_cast<float>(std::max(w, 1)), box / static_cast<float>(std::max(h, 1)));
    const ImVec2 size(static_cast<float>(w) * k, static_cast<float>(h) * k);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + box, at.y + box), ImGui::GetColorU32(ImGuiCol_FrameBg));
    if (tex != 0) {
        ImGui::SetCursorScreenPos(ImVec2(at.x + (box - size.x) * 0.5f, at.y + (box - size.y) * 0.5f));
        ImGui::Image(static_cast<ImTextureID>(tex), size);
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + box + ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(box, 0));
    ImGui::EndGroup();
}

// ---- the import tab ----

std::string modDirOf(const std::string &mod) { return artModDir(mod); }

// The picture of the game's own export at the kind's place (ADR-020 S3: the original beside the mod's). Nothing of it is ever written into a mod.
void loadOriginal() {
    cardFaceFreeTexture(S->origTex);
    S->origW = S->origH = 0;
    const std::string path = artOriginalFile(catalogue().dataDir, S->plan.relPath);
    if (path.empty()) return;
    FaceSource o;
    std::string why;
    if (!cardFaceLoadFile(path, o, why)) return;
    S->origTex = cardFaceTexture(0, o.rgba.data(), o.w, o.h);
    S->origW = o.w;
    S->origH = o.h;
}

// A menu piece's size comes from the export's menu.json when it knows the piece (the disc fixes it); else the person types it.
void fillMenuSize() {
    S->menuKnown = false;
    S->menuNote.clear();
    if (S->req.kind == ArtKind::GameImage) { // the original's own size and colours (the export's PNG)
        if (S->key[0] == 0 || S->sub[0] == 0) return;
        S->req.key = S->key;
        S->req.sub = S->sub;
        std::string why;
        S->menuKnown = artGameImageFill(catalogue().dataDir, S->req, why);
        if (!S->menuKnown) S->menuNote = why;
        return;
    }
    if (S->req.kind != ArtKind::MenuPiece) return;
    const std::string data = catalogue().dataDir;
    if (S->menuScreens.empty()) S->menuScreens = artMenuScreens(data);
    if (S->menuPiecesOf != S->req.key) {
        S->menuPiecesOf = S->req.key;
        S->menuPieces.clear();
        std::string why;
        if (!S->req.key.empty()) artMenuPieces(data, S->req.key, S->menuPieces, why);
    }
    if (S->req.key.empty() || S->req.sub.empty()) return;
    std::string why;
    S->menuKnown = artMenuFill(data, S->req, why);
    if (!S->menuKnown) S->menuNote = why;
}

// The lists the target fields pick from, for the kind on the form; a name that is not in its list is cleared (the form never holds a target nothing would use).
bool inList(const std::vector<std::string> &l, const char *v) { return std::find(l.begin(), l.end(), v) != l.end(); }

void refreshTargets() {
    const std::string data = catalogue().dataDir;
    switch (S->req.kind) {
    case ArtKind::GameImage:
        if (S->gameList.empty()) S->gameList = artGameImages(data);
        break;
    case ArtKind::Portrait:
    case ArtKind::Icon:
    case ArtKind::PartnerField:
    case ArtKind::Training:
        S->partnerList = artPartnerTargets(S->mod, data);
        if (!inList(S->partnerList, S->key)) S->key[0] = 0;
        if (S->req.kind == ArtKind::Training && !inList(artTrainingNames(), S->sub)) S->sub[0] = 0;
        break;
    case ArtKind::LabPicture:
        S->formList = artLabFormTargets(S->mod);
        if (!inList(S->formList, S->key)) S->key[0] = 0;
        break;
    case ArtKind::CardFace:
        S->cardList = artCardTargets(S->mod);
        if (!inList(S->cardList, S->key)) S->key[0] = 0;
        break;
    case ArtKind::ObjectPiece:
        if (S->objStageList.empty() || S->objPiecesOf == "\x01") S->objStageList = artObjectStages(S->mod, data);
        if (!inList(S->objStageList, S->key)) S->key[0] = 0;
        if (S->objPiecesOf != S->key) {
            S->objPiecesOf = S->key;
            S->objPieceList = S->key[0] != 0 ? artObjectPieces(S->mod, data, S->key) : std::vector<std::string>();
        }
        if (!inList(S->objPieceList, S->sub)) S->sub[0] = 0;
        break;
    case ArtKind::StageBackground:
        S->stageList = artModStages(S->mod);
        if (!inList(S->stageList, S->key)) S->key[0] = 0;
        break;
    default: break;
    }
}

void recompute() {
    S->dirty = false;
    refreshTargets();
    cardFaceFreeTexture(S->fitTex);
    cardFaceFreeTexture(S->redTex);
    S->imported = false;
    S->message.clear();
    fillMenuSize();
    if (!S->haveSrc) {
        S->plan = artPlan(S->req, 0, 0);
        S->plan.issues.clear();
        S->plan.ok = false;
    } else {
        S->imported = artImport(S->req, S->src, S->plan, S->img);
        if (S->imported) {
            S->fitTex = cardFaceTexture(0, S->img.resizedRgba.data(), S->img.w, S->img.h);
            const std::vector<uint8_t> rgba = artRgba(S->img);
            S->redTex = cardFaceTexture(0, rgba.data(), S->img.w, S->img.h);
        }
    }
    // the file the mod has now at that place, and the game's own
    cardFaceFreeTexture(S->curTex);
    S->curW = S->curH = 0;
    const std::string dir = modDirOf(S->req.mod);
    if (!dir.empty() && !S->plan.relPath.empty()) {
        FaceSource cur;
        std::string why;
        if (cardFaceLoadFile((fs::path(dir) / S->plan.relPath).string(), cur, why)) {
            S->curTex = cardFaceTexture(0, cur.rgba.data(), cur.w, cur.h);
            S->curW = cur.w;
            S->curH = cur.h;
        }
    }
    loadOriginal();
}

// A material's name from the picture's file, unique in the library ("wood.png" -> "wood", then "wood-2"), unless the person typed one.
void suggestMaterialName() {
    if (S->req.kind != ArtKind::Material || !S->haveSrc || (S->key[0] != 0 && !S->keyAuto)) return;
    std::snprintf(S->key, sizeof S->key, "%s", materialSuggestName(S->path).c_str());
    S->keyAuto = true;
}

void loadPicture(const std::string &path) {
    std::snprintf(S->path, sizeof S->path, "%s", path.c_str());
    S->readError.clear();
    S->haveSrc = cardFaceLoadFile(path, S->src, S->readError);
    cardFaceFreeTexture(S->srcTex);
    if (S->haveSrc) S->srcTex = cardFaceTexture(0, S->src.rgba.data(), S->src.w, S->src.h);
    suggestMaterialName();
    S->dirty = true;
}

bool libraryHasMaterial(const char *name) {
    for (const MaterialEntry &e : materialEntries(kMaterialLibrary))
        if (e.m.name == name) return true;
    return false;
}

// "Write" of a material: into the library, then the dock selects it and the form is ready for the next one.
void writeMaterial(ArtRequest &r) {
    std::string written, why;
    S->messageOk = artWrite(r, S->plan, S->img, written, why);
    S->message = S->messageOk ? trf("Added \"%s\" to your materials library.", S->key) : why;
    if (!S->messageOk) {
        S->dirty = true;
        return;
    }
    assetsMaterialAdded(std::string(kMaterialLibrary) + ":" + S->key);
    S->haveSrc = false;
    S->path[0] = 0;
    cardFaceFreeTexture(S->srcTex);
    S->key[0] = 0;
    S->keyAuto = true;
    S->req.about.clear();
    const std::string keepMessage = S->message;
    recompute();
    S->message = keepMessage;
}

void pickPicture() {
    const std::string id = S->id; // the picker answers later, when another document may be the one being drawn
    FileDialogRequest req;
    req.title = tr("Choose a picture");
    req.patterns = {"*.png"};
    req.description = tr("PNG picture (.png)");
    fileDialogOpen(req, [id](const std::string &path) {
        State *d = docFind(id);
        if (d == nullptr) return; // closed while the picker was up
        State *keep = S;
        S = d;
        loadPicture(path);
        S = keep;
    });
}

void drawNewSprite();

void drawImportTab() {
    const float em = ImGui::GetFontSize();
    ArtRequest &r = S->req;
    r.mod = r.kind == ArtKind::Material ? kMaterialLibrary : S->mod; // a material goes to the library every mod shares, the other kinds into the open mod
    r.category = S->category;
    // the kind
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Kind of picture"));
    ImGui::SameLine(em * 11);
    ImGui::SetNextItemWidth(em * 22);
    if (ImGui::BeginCombo("##artkind", tr(artKindInfo(r.kind).label))) {
        for (int i = 0; i < kArtKinds; i++)
            if (ImGui::Selectable(tr(kInfoLabel(i)), static_cast<int>(r.kind) == i)) {
                r.kind = static_cast<ArtKind>(i);
                S->key[0] = S->sub[0] = 0; // a name of one kind's target means nothing to another's
                S->keyAuto = true;
                suggestMaterialName();
                S->objStageList.clear();
                S->objPiecesOf = "\x01";
                S->menuPiecesOf = "\x01";
                refreshTargets();
                fillMenuSize();
                S->dirty = true;
            }
        ImGui::EndCombo();
    }
    const ArtKindInfo &info = artKindInfo(r.kind);
    ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The loader reads")) + ": " + info.where).c_str());
    ImGui::TextWrapped("%s", (std::string(tr("Rule")) + ": " + tr(info.rule)).c_str());
    ImGui::Spacing();
    // the names the kind needs
    auto text = [&](const char *label, char *buf, size_t cap, const char *help) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", label);
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::InputText((std::string("##") + label).c_str(), buf, cap)) S->dirty = true;
        if (ImGui::IsItemHovered()) uiTooltipText(help);
    };
    // a target that must already exist: a combo of what the mod and the game have (S12), never a typed name
    auto pick = [&](const char *label, char *buf, size_t cap, const std::vector<std::string> &items, const char *help, const char *none, bool clearSub) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", label);
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        ImGui::BeginDisabled(items.empty());
        if (ImGui::BeginCombo((std::string("##") + label).c_str(), buf[0] != 0 ? buf : tr("choose one"))) {
            static char filter[48] = "";
            if (items.size() > 12) {
                if (ImGui::IsWindowAppearing()) {
                    filter[0] = 0;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::InputTextWithHint("##pickfilter", (std::string(ICON_SEARCH "  ") + tr("Search...")).c_str(), filter, sizeof filter);
            }
            for (const std::string &it : items) {
                if (filter[0] != 0 && it.find(filter) == std::string::npos) continue;
                if (ImGui::Selectable(it.c_str(), it == buf)) {
                    std::snprintf(buf, cap, "%s", it.c_str());
                    if (clearSub) S->sub[0] = 0;
                    S->dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(help);
        if (items.empty()) ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, none);
    };
    auto number = [&](const char *label, int &v, int lo, int hi, const char *help) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", label);
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 8);
        if (ImGui::InputInt((std::string("##") + label).c_str(), &v, 1, 10)) {
            v = std::max(lo, std::min(hi, v));
            S->dirty = true;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(help);
    };
    switch (r.kind) {
    case ArtKind::Portrait:
        pick(tr("Partner's folder"), S->key, sizeof S->key, S->partnerList, tr("The partner this picture belongs to: one of the mod's partners (partners/<key>/) or an original one. Make a new partner first (Partners > New...)."),
             tr("This mod has no partner and the game's data is not exported: create a partner first."), false);
        number(tr("Cells"), r.cells, 1, 8, tr("How many cells of 32x32 the strip has (the portrait's animation steps through them)."));
        break;
    case ArtKind::Icon:
        pick(tr("Partner's folder"), S->key, sizeof S->key, S->partnerList, tr("The partner this picture belongs to: one of the mod's partners (partners/<key>/) or an original one. Make a new partner first (Partners > New...)."),
             tr("This mod has no partner and the game's data is not exported: create a partner first."), false);
        break;
    case ArtKind::FieldSprite:
        text(tr("Sprite's folder"), S->key, sizeof S->key, tr("The folder of the sprite in the mod (sprites/<name>/). A new name starts a sprite: once its frames are in, New sprite.json (below) makes the sprite.json the game reads."));
        number(tr("Frame number"), r.number, 0, 999, tr("The frame's file is <number>.png (3 digits); sprite.json names it."));
        break;
    case ArtKind::PartnerField:
        pick(tr("Partner's folder"), S->key, sizeof S->key, S->partnerList, tr("The partner whose field sprite this is: one of the mod's partners (partners/<key>/) or an original one. The frames are partners/<key>/field/<number>.png."),
             tr("This mod has no partner and the game's data is not exported: create a partner first."), false);
        number(tr("Frame number"), r.number, 0, 999, tr("The frame's file is <number>.png (3 digits), as the partner's field sprite names its frames."));
        break;
    case ArtKind::GameImage: {
        const std::string current = S->key[0] != 0 && S->sub[0] != 0 ? std::string(S->key) + "/" + S->sub : std::string();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Game picture"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 22);
        ImGui::BeginDisabled(S->gameList.empty());
        if (ImGui::BeginCombo("##gameimage", current.empty() ? tr("choose one") : current.c_str())) {
            static char filter[48] = "";
            if (ImGui::IsWindowAppearing()) {
                filter[0] = 0;
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::InputTextWithHint("##gamefilter", (std::string(ICON_SEARCH "  ") + tr("Search...")).c_str(), filter, sizeof filter);
            for (const std::string &it : S->gameList) {
                if (filter[0] != 0 && it.find(filter) == std::string::npos) continue;
                if (ImGui::Selectable(it.c_str(), it == current)) {
                    const size_t cut = it.rfind('/');
                    std::snprintf(S->key, sizeof S->key, "%s", it.substr(0, cut).c_str());
                    std::snprintf(S->sub, sizeof S->sub, "%s", it.substr(cut + 1).c_str());
                    S->dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("The picture of the game's export (data/images/<folder>/<file>/<NN>_<MM>.png): the logos and title, the country window, the card battle windows, the common field sheet, the world map and the stage backgrounds s415bg01/02 and s815bg01/02."));
        if (S->gameList.empty()) ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, tr("The game's data is not exported yet (File > Export the game's data...)."));
        else if (S->menuKnown) ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The original is")) + " " + trf("%dx%d", r.menuW, r.menuH) + ", " + (r.eightBit ? tr("256 colours") : tr("16 colours")) + (r.gameClear ? std::string(", ") + tr("colour 0 transparent") : std::string())).c_str());
        else if (!S->menuNote.empty() && S->key[0] != 0) ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, S->menuNote.c_str());
        break;
    }
    case ArtKind::Training:
        pick(tr("Partner's folder"), S->key, sizeof S->key, S->partnerList, tr("The partner whose gym training this is: one of the mod's partners (partners/<key>/) or an original one."),
             tr("This mod has no partner and the game's data is not exported: create a partner first."), false);
        pick(tr("Training"), S->sub, sizeof S->sub, artTrainingNames(), tr("The training's folder: the twelve the gym has (punch, defense, yoga, study, jump-rope, the tolerances, thunder-defense, missile-defense and haunting)."), "", false);
        number(tr("Sprite number"), r.number, 0, 999, tr("The sprite's file is <number>.png (3 digits); training.json names it."));
        break;
    case ArtKind::LabPicture:
        pick(tr("Form's folder"), S->key, sizeof S->key, S->formList, tr("The Digimon form this picture is for: one of the mod's own forms (digimon/<key>/) or an original one (d<nnn>, the fighter's number) to patch its picture. The lab draws it in the chart wherever the partner shows that form."),
             tr("This mod has no Digimon form yet: make one first (Digimon > New...)."), false);
        break;
    case ArtKind::CardFace:
        pick(tr("Card's key"), S->key, sizeof S->key, S->cardList, tr("The card this face is for: one of the mod's cards (cards/<key>/, made in Cards > New...) or c001 to c316, an original card's picture."), "", false);
        break;
    case ArtKind::ObjectPiece:
        pick(tr("Stage"), S->key, sizeof S->key, S->objStageList, tr("The stage whose object piece you replace: a stage of the mod that draws objects, or an original stage s<nnn> whose export lists its pieces."),
             tr("There is no stage with object pieces: export the game's data first (File > Export the game's data...) or make a stage that draws objects."), true);
        pick(tr("Piece's name"), S->sub, sizeof S->sub, S->objPieceList, tr("The piece to replace (stages/<stage>/objects/<piece>.png): the stage's pieces, as the export or the mod's sheets name them."),
             S->key[0] != 0 ? tr("This stage has no object pieces to replace.") : tr("Choose the stage first."), false);
        if (ImGui::Checkbox(tr("256 colours (8-bit object)"), &r.eightBit)) S->dirty = true;
        break;
    case ArtKind::MenuPiece: {
        // the screen and the piece come from the export's menu.json: a list to pick from, the size and the colour mode are read from it
        if (S->menuScreens.empty()) {
            ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, tr("The menu pieces come from the game's export: export the game's data first (File > Export the game's data...)."));
            break;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Screen"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::BeginCombo("##menuscreen", S->key[0] != 0 ? S->key : tr("choose one"))) {
            for (const std::string &sc : S->menuScreens)
                if (ImGui::Selectable(sc.c_str(), sc == S->key)) {
                    std::snprintf(S->key, sizeof S->key, "%s", sc.c_str());
                    S->sub[0] = 0;
                    S->dirty = true;
                }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The screen's folder name, as in data/menus/ (stmcrd, stdglb, ...)."));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Piece's name"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        ImGui::BeginDisabled(S->menuPieces.empty());
        if (ImGui::BeginCombo("##menupiece", S->sub[0] != 0 ? S->sub : tr("choose one"))) {
            for (const ArtMenuPiece &p : S->menuPieces) {
                const std::string stem = p.file.size() > 4 ? p.file.substr(0, p.file.size() - 4) : p.file;
                const std::string label = stem + "  " + trf("%dx%d", p.w, p.h) + (p.eightBit ? "  256" : "");
                if (ImGui::Selectable((label + "##" + stem).c_str(), stem == S->sub)) {
                    std::snprintf(S->sub, sizeof S->sub, "%s", stem.c_str());
                    S->dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("The piece's file name without .png, as in data/menus/<screen>/ (f000p00)."));
        if (S->menuKnown) ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("Size from the game's menu.json")) + ": " + trf("%dx%d", r.menuW, r.menuH) + ", " + (r.eightBit ? tr("256 colours") : tr("16 colours"))).c_str());
        else if (!S->menuNote.empty() && S->key[0] != 0 && S->sub[0] != 0) ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, S->menuNote.c_str());
        break;
    }
    case ArtKind::StageBackground:
        pick(tr("Stage"), S->key, sizeof S->key, S->stageList, tr("The stage of this mod that gets the picture (stages/<name>/background.png). It replaces the stage's whole picture: to paint a texture on the ground, import a Material and use the Texture brush."),
             tr("This mod has no stage of its own yet: make one first (the Mods panel, Create stage... under the mod)."), false);
        break;
    case ArtKind::Material: {
        char before[sizeof S->key];
        std::snprintf(before, sizeof before, "%s", S->key);
        text(tr("Material's name"), S->key, sizeof S->key, tr("The name of the material in your library (letters, digits, - and _). It starts as the picture's file name; a name that exists asks before it replaces that material."));
        if (std::strcmp(before, S->key) != 0) S->keyAuto = false;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Tile size"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 8);
        if (ImGui::BeginCombo("##matsize", trf("%d px", r.materialSize).c_str())) {
            for (const int side : {8, 16, 32, 64, 128})
                if (ImGui::Selectable(trf("%d px", side).c_str(), r.materialSize == side)) {
                    r.materialSize = side;
                    S->dirty = true;
                }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The side of the square tile that repeats. The sizes divide the 128 px tiles of the picture, so a painted square never crosses a tile border."));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Floor it gives"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::BeginCombo("##matfloor", toolFloorStatusName(r.floor).c_str())) {
            for (int v = 0; v < 24; v++) {
                if (v > 7 && v < 16) continue;
                if (ImGui::Selectable(toolFloorStatusName(v).c_str(), r.floor == v)) {
                    r.floor = v;
                    S->dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Where the character can walk on this material: closed (a wall), flat (walkable) or a ramp. The Texture brush paints this floor value under the squares, so the picture and the walking match."));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Note"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 22);
        char note[160];
        std::snprintf(note, sizeof note, "%s", r.about.c_str());
        if (ImGui::InputText("##matabout", note, sizeof note)) r.about = note;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Optional: what the material is, for you (materials/<name>.json \"about\")."));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Category"));
        ImGui::SameLine(em * 11);
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::BeginCombo("##matcategory", tr(materialCategoryLabel(S->category)))) {
            for (const std::string &c : materialCategories())
                if (ImGui::Selectable(tr(materialCategoryLabel(c)), S->category == c)) {
                    S->category = c;
                    S->dirty = true;
                }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The group the material has in the Assets dock of the Terrain mode."));
        break;
    }
    }
    r.key = S->key;
    r.sub = S->sub;
    if (ImGui::Checkbox(trId("Fit the picture to the size"), &r.fit)) S->dirty = true;
    if (ImGui::IsItemHovered()) uiTooltipText(tr("When the picture is not the size the kind asks for, cut its edges to the right proportions and resize it. Untick to be told the difference instead."));
    ImGui::Spacing();
    // the picture
    if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Choose a picture...") + "###artpick").c_str())) pickPicture();
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Any PNG of yours (8-bit colour or a palette). The Studio never takes pixels from the game's disc."));
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", S->haveSrc ? S->path : tr("no picture yet"));
    if (!S->readError.empty()) ImGui::TextColored(themeError(), "%s", S->readError.c_str());
    if (S->dirty) recompute();
    // the issues
    for (const ArtIssue &i : S->plan.issues) {
        ImGui::PushStyleColor(ImGuiCol_Text, i.error ? themeError() : themeTextMuted());
        ImGui::TextWrapped("%s %s", i.error ? ICON_CIRCLE_ALERT : ICON_INFO, i.text.c_str());
        ImGui::PopStyleColor();
    }
    // the pictures: yours, fitted, reduced; then the mod's own file at that place and the game's original (the original beside the mod's, ADR-020)
    const float box = em * 9;
    if (S->haveSrc) {
        drawPic(tr("Your picture"), S->srcTex, S->src.w, S->src.h, box);
        ImGui::SameLine();
        drawPic(tr("Fitted to the size"), S->fitTex, std::max(S->img.w, 1), std::max(S->img.h, 1), box);
        ImGui::SameLine();
        drawPic(tr("Reduced: what the game will use"), S->redTex, std::max(S->img.w, 1), std::max(S->img.h, 1), box);
        if (S->imported) {
            std::string line = trf("%dx%d", S->img.w, S->img.h) + ", " + trf("%d colours", S->img.colors);
            if (S->img.transparent) line += ", " + std::string(tr("colour 0 transparent"));
            ImGui::TextColored(themeTextMuted(), "%s", line.c_str());
        }
    }
    if (S->curTex != 0 || S->origTex != 0) {
        if (S->origTex != 0) {
            drawPic(tr("In the game (original)"), S->origTex, S->origW, S->origH, box);
            ImGui::SameLine();
        }
        if (S->curTex != 0) drawPic(tr("In the mod now"), S->curTex, S->curW, S->curH, box);
        if (S->origTex != 0 && S->curTex != 0 && (S->origW != S->curW || S->origH != S->curH))
            ImGui::TextColored(themeTextMuted(), "%s", trf("The original is %dx%d, the mod's picture is %dx%d.", S->origW, S->origH, S->curW, S->curH).c_str());
    } else if (!S->plan.relPath.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", catalogue().dataDir.empty() ? tr("The game's data is not exported yet, so the original picture is not shown.") : tr("The game has no original picture at this place: it is a new one."));
    }
    ImGui::Spacing();
    const bool material = r.kind == ArtKind::Material;
    const bool replaces = material && S->key[0] != 0 && libraryHasMaterial(S->key);
    ImGui::BeginDisabled(!S->imported || (S->mod.empty() && !material));
    const std::string writeLabel = std::string(ICON_SAVE "  ") + (material ? tr("Add to the materials library") : tr("Write into the mod")) + "###artwrite";
    if (ImGui::Button(writeLabel.c_str())) {
        if (replaces) {
            ImGui::OpenPopup("###replacematerial");
        } else if (material) {
            writeMaterial(r);
        } else {
            std::string written, why;
            S->messageOk = artWrite(r, S->plan, S->img, written, why);
            S->message = S->messageOk ? trf("Written: %s", written.c_str()) : why;
            S->dirty = true;
            if (S->messageOk) { // show it as "in the mod now"
                const std::string keepMessage = S->message;
                recompute();
                S->message = keepMessage;
            }
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(S->imported ? tr("Writes the reduced picture where the loader reads it, then reads it back as the game does.") : tr("Pick a picture that fits the rule first."));
    if (replaces) ImGui::TextColored(themeWarn(), "%s %s", ICON_INFO, tr("Your library already has a material with this name: adding replaces its picture."));
    const std::string replaceTitle = std::string(tr("Replace the material?")) + "###replacematerial";
    if (ImGui::BeginPopupModal(replaceTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(trf("The library already has a material called \"%s\". Replace its picture and floor with this one? Mods that already copied it keep their copy.", S->key).c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Replace"))) {
            writeMaterial(r);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (!S->message.empty()) ImGui::TextColored(S->messageOk ? themeOk() : themeError(), "%s", S->message.c_str());
    if (r.kind == ArtKind::FieldSprite) { // the frames are in; the sprite.json that names them opens as the sprite's own tab
        ImGui::Spacing();
        ImGui::Separator();
        drawNewSprite();
    }
}

// ---- the animation editors ----

// Opens the sprite folder (`what` = "<sprite>") or the training ("<partner>/<training>") of the document's mod into `a`.
bool openAnim(AnimUi &a, ArtTab tab, const std::string &what) {
    freeAnim(a);
    a.message.clear();
    a.clip = 0;
    a.selStep = -1;
    a.playStep = 0;
    a.acc = 0;
    const std::string dir = modDirOf(S->mod);
    const fs::path folder = tab == ArtTab::Sprite ? fs::path(dir) / "sprites" / what : fs::path(dir) / "partners" / fs::path(what).parent_path() / "training" / fs::path(what).filename();
    std::string why;
    if (!a.doc.open(tab == ArtTab::Sprite ? AnimFormat::Sprite : AnimFormat::Training, folder.string(), why)) {
        a.message = why;
        a.messageOk = false;
        return false;
    }
    return true;
}

// The picked step or frame is the Inspector's selection: the frame's picture and file, and for a step its time and offset. The document is found again by id every frame, so a
// closed one leaves nothing behind.
void drawFrameInspector(const std::string &docId) {
    State *d = docFind(docId);
    if (d == nullptr) return;
    State *keep = S;
    S = d;
    AnimUi &a = d->anim;
    AnimDoc &doc = a.doc;
    int frameId = -1;
    const AnimStep *step = nullptr;
    if (a.selFrame >= 0 && a.selFrame < static_cast<int>(doc.frames.size())) {
        frameId = doc.frames[static_cast<size_t>(a.selFrame)].id;
    } else if (a.selStep >= 0 && a.clip >= 0 && a.clip < static_cast<int>(doc.clips.size()) && a.selStep < static_cast<int>(doc.clips[static_cast<size_t>(a.clip)].steps.size())) {
        step = &doc.clips[static_cast<size_t>(a.clip)].steps[static_cast<size_t>(a.selStep)];
        frameId = step->frame;
    }
    for (const AnimFrameRef &f : doc.frames) {
        if (f.id != frameId) continue;
        ImGui::TextColored(themeTextMuted(), "%s", trf("Frame %d: %s", f.id, f.image.c_str()).c_str());
        if (const Pic *p = picOf(a, f.image)) {
            drawPic(tr("Picture"), p->tex, p->w, p->h, ImGui::GetFontSize() * 10);
            ImGui::TextColored(themeTextMuted(), "%dx%d", p->w, p->h);
        } else {
            ImGui::TextColored(themeWarn(), "%s", tr("This frame's picture is not in the folder."));
        }
    }
    if (step != nullptr) ImGui::Text("%s", trf("Shown for %d ticks, offset %d, %d", step->time, step->x, step->y).c_str());
    S = keep;
}

void inspectFrame(const std::string &docId, const std::string &title) {
    inspectorSetSelection(title, [docId]() { drawFrameInspector(docId); }, [docId]() {
        const State *d = docFind(docId);
        return d != nullptr && (d->anim.selStep >= 0 || d->anim.selFrame >= 0);
    });
}

// The frame a step shows, drawn where the sprite's origin is (the canvas' lower middle).
void drawCanvas(AnimUi &a, const AnimClip *c, int stepIdx, float size) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + size, at.y + size), ImGui::GetColorU32(ImGuiCol_FrameBg));
    const ImVec2 origin(at.x + size * 0.5f, at.y + size * 0.72f);
    dl->AddLine(ImVec2(origin.x - 6, origin.y), ImVec2(origin.x + 6, origin.y), IM_COL32(120, 200, 120, 200));
    dl->AddLine(ImVec2(origin.x, origin.y - 6), ImVec2(origin.x, origin.y + 6), IM_COL32(120, 200, 120, 200));
    if (c != nullptr && stepIdx >= 0 && stepIdx < static_cast<int>(c->steps.size())) {
        const AnimStep &s = c->steps[static_cast<size_t>(stepIdx)];
        const int fi = a.doc.frameIndex(s.frame);
        if (fi >= 0) {
            const AnimFrameRef &f = a.doc.frames[static_cast<size_t>(fi)];
            const Pic *p = picOf(a, f.image);
            if (p != nullptr) {
                const float zoom = std::max(1.f, std::min(4.f, std::floor(size / static_cast<float>(std::max(p->w, p->h) + 24))));
                // a sprite's origin sits at the canvas' lower middle; a training's frames carry big origins (the scene's coordinates), so the picture is kept
                // relative to the middle of the animation's first frame, which keeps it on the canvas while the steps still move it
                float bx = origin.x, by = origin.y, rx = 0, ry = 0;
                if (a.doc.format() == AnimFormat::Training && !c->steps.empty()) {
                    const int ri = a.doc.frameIndex(c->steps[0].frame);
                    if (ri >= 0) {
                        const AnimFrameRef &rf = a.doc.frames[static_cast<size_t>(ri)];
                        const Pic *rp = picOf(a, rf.image);
                        bx = at.x + size * 0.5f;
                        by = at.y + size * 0.5f;
                        rx = static_cast<float>(rf.ox) + (rp != nullptr ? static_cast<float>(rp->w) * 0.5f : 0.f);
                        ry = static_cast<float>(rf.oy) + (rp != nullptr ? static_cast<float>(rp->h) * 0.5f : 0.f);
                    }
                }
                const ImVec2 a0(bx + (static_cast<float>(f.ox + s.x) - rx) * zoom, by + (static_cast<float>(f.oy + s.y) - ry) * zoom);
                dl->PushClipRect(at, ImVec2(at.x + size, at.y + size), true);
                dl->AddImage(static_cast<ImTextureID>(p->tex), a0, ImVec2(a0.x + static_cast<float>(p->w) * zoom, a0.y + static_cast<float>(p->h) * zoom));
                dl->PopClipRect();
            }
        }
    }
    ImGui::Dummy(ImVec2(size, size));
}

void advance(AnimUi &a, const AnimClip &c) {
    if (c.steps.empty()) return;
    a.playStep = std::min(a.playStep, static_cast<int>(c.steps.size()) - 1);
    if (!a.playing) return;
    a.acc += static_cast<double>(ImGui::GetIO().DeltaTime) * static_cast<double>(a.speed);
    for (int guard = 0; guard < 64; guard++) {
        const double len = std::max(1, c.steps[static_cast<size_t>(a.playStep)].time);
        if (a.acc < len) break;
        a.acc -= len;
        if (a.playStep + 1 < static_cast<int>(c.steps.size())) a.playStep++;
        else if (a.doc.format() == AnimFormat::Sprite && !c.loop) {
            a.acc = 0; // plays once: the last step is held
            break;
        } else a.playStep = 0;
    }
}

void drawTimeline(AnimUi &a, AnimClip &c) {
    const float em = ImGui::GetFontSize();
    const float width = std::max(em * 20, ImGui::GetContentRegionAvail().x);
    const float height = em * 2.4f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + width, at.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);
    const int total = std::max(1, a.doc.ticks(c));
    float x = at.x;
    ImGui::InvisibleButton("##timeline", ImVec2(width, height));
    const bool clicked = ImGui::IsItemClicked();
    const float mouseX = ImGui::GetIO().MousePos.x;
    for (size_t i = 0; i < c.steps.size(); i++) {
        const float w = std::max(em * 1.2f, width * static_cast<float>(std::max(1, c.steps[i].time)) / static_cast<float>(total));
        const ImVec2 p0(x, at.y + 2), p1(std::min(x + w, at.x + width) - 1, at.y + height - 2);
        const bool sel = a.selStep == static_cast<int>(i);
        const bool bad = !a.doc.stepProblem(c.steps[i]).empty();
        dl->AddRectFilled(p0, p1, bad ? IM_COL32(190, 70, 70, 255) : sel ? IM_COL32(90, 150, 230, 255) : IM_COL32(70, 100, 150, 255), 3.f);
        char label[16];
        std::snprintf(label, sizeof label, "%d", c.steps[i].frame);
        if (p1.x - p0.x > em * 1.4f) dl->AddText(ImVec2(p0.x + 4, p0.y + 3), IM_COL32_WHITE, label);
        if (clicked && mouseX >= p0.x && mouseX <= p1.x) {
            a.selStep = static_cast<int>(i);
            a.playing = false;
            a.playStep = static_cast<int>(i);
        }
        if (static_cast<int>(i) == a.playStep) dl->AddRect(p0, p1, IM_COL32(255, 220, 90, 255), 3.f, 0, 2.f);
        x += w;
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("One block per step; its width is its time and its number the frame. Click a block to pause on it."));
}

// "New sprite.json": a sprite folder with frames and no sprite.json gets one (anim_model.h animNewSprite: the loader's own layout, checked by sprBankAddDir).
void drawNewSprite() {
    const std::string importId = S->id;
    const float em = ImGui::GetFontSize();
    const std::string dir = modDirOf(S->mod);
    const std::vector<std::string> cand = animSpriteCandidates(dir);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("New sprite.json"));
    ImGui::SameLine(em * 8);
    ImGui::SetNextItemWidth(em * 22);
    if (ImGui::BeginCombo("##newspritepick", S->newSprite[0] != 0 ? S->newSprite : tr("a folder with pictures"))) {
        if (cand.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("No folder of sprites/ has pictures without a sprite.json."));
        for (const std::string &n : cand)
            if (ImGui::Selectable(n.c_str(), n == S->newSprite)) std::snprintf(S->newSprite, sizeof S->newSprite, "%s", n.c_str());
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The folders of sprites/<name>/ in this mod that have frame pictures and no sprite.json. You can also type a name."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 12);
    ImGui::InputTextWithHint("##newspritename", tr("folder name"), S->newSprite, sizeof S->newSprite);
    ImGui::SameLine();
    ImGui::BeginDisabled(S->mod.empty());
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Create") + "###newspritego").c_str())) {
        const std::string name = S->newSprite;
        std::string why;
        if (name.empty()) {
            S->newSpriteMsg = trf("Write the %s.", tr("sprite's folder"));
            S->newSpriteOk = false;
        } else if (!extValidKey(name.c_str())) {
            S->newSpriteMsg = trf("The %s \"%s\" is not valid: use only a-z, 0-9, - and _ (1 to 48 characters).", tr("sprite's folder"), name.c_str());
            S->newSpriteOk = false;
        } else if (animNewSprite((fs::path(dir) / "sprites" / name).string(), why)) {
            const std::string mod = S->mod;
            artEditorShowAnim(mod, ArtTab::Sprite, name); // its own tab; S points at it now
            S = docFind(importId); // back to this form
            S->newSpriteMsg = trf("Made sprites/%s/sprite.json: one animation with every frame, and the poses STAND, WALK, RUN and STOP. The game's parser took the folder.", name.c_str());
            S->newSpriteOk = true;
            S->newSprite[0] = 0;
        } else {
            S->newSpriteMsg = why;
            S->newSpriteOk = false;
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Makes sprite.json from the pictures of the folder: one looping animation that shows each frame in turn, with the feet at the actor's tile. Edit it below."));
    if (!S->newSpriteMsg.empty()) ImGui::TextColored(S->newSpriteOk ? themeOk() : themeError(), "%s", S->newSpriteMsg.c_str());
}

void drawAnimEditor(AnimUi &a, ArtTab tab) {
    const float em = ImGui::GetFontSize();
    AnimDoc &d = a.doc;
    const bool sprite = tab == ArtTab::Sprite;
    if (!d.isOpen()) {
        if (!a.message.empty()) ImGui::TextColored(themeError(), "%s", a.message.c_str());
        return;
    }
    ImGui::TextColored(themeTextMuted(), "%s", d.file().c_str());
    if (d.clips.empty()) {
        a.clip = 0;
    } else {
        a.clip = std::max(0, std::min(a.clip, static_cast<int>(d.clips.size()) - 1));
    }
    // animations
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Animation"));
    ImGui::SameLine(em * 8);
    for (size_t i = 0; i < d.clips.size(); i++) {
        ImGui::SameLine();
        if (ImGui::Selectable((std::string(tr("anim")) + " " + std::to_string(d.clips[i].id) + "###clip" + std::to_string(i)).c_str(), a.clip == static_cast<int>(i), ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(em * 4.5f, 0))) {
            a.clip = static_cast<int>(i);
            a.playStep = 0;
            a.acc = 0;
            a.selStep = -1;
        }
    }
    ImGui::SameLine();
    const bool canAddClip = !(tab == ArtTab::Training && d.clips.size() >= 6);
    ImGui::BeginDisabled(!canAddClip);
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New animation") + "###newclip").c_str())) {
        AnimClip c;
        c.id = d.nextClipId();
        AnimStep s;
        s.frame = d.frames.empty() ? 0 : d.frames[0].id;
        s.time = sprite ? 8 : 4;
        c.steps.push_back(s);
        d.clips.push_back(c);
        d.touch();
        a.clip = static_cast<int>(d.clips.size()) - 1;
    }
    ImGui::EndDisabled();
    if (d.clips.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("This file has no animation yet."));
    } else {
        AnimClip &c = d.clips[static_cast<size_t>(a.clip)];
        advance(a, c);
        // the live preview and the controls beside it
        ImGui::BeginGroup();
        drawCanvas(a, &c, a.playing || a.selStep < 0 ? a.playStep : a.selStep, em * 14);
        if (ImGui::Button(a.playing ? (std::string(ICON_X "  ") + tr("Pause") + "###animplay").c_str() : (std::string(ICON_PLAY "  ") + tr("Play") + "###animplay").c_str())) {
            a.playing = !a.playing;
            if (a.playing) a.selStep = -1;
        }
        ImGui::SetNextItemWidth(em * 8);
        ImGui::SliderFloat(trId("Ticks a second##speed"), &a.speed, 5.f, 120.f, "%.0f");
        if (ImGui::IsItemHovered()) uiTooltipText(tr("How fast the preview plays. A tick is the unit of the time column; the game's own rate is not proven here, so judge the feel in the game (F5)."));
        ImGui::EndGroup();
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::Text("%s", trf("Animation %d: %d steps, %d ticks", c.id, static_cast<int>(c.steps.size()), d.ticks(c)).c_str());
        if (sprite) {
            if (ImGui::Checkbox(trId("Loops"), &c.loop)) d.touch();
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Off: the animation plays once and holds its last step."));
        } else ImGui::TextColored(themeTextMuted(), "%s", tr("The last step is held. The preview repeats."));
        drawTimeline(a, c);
        ImGui::EndGroup();
        ImGui::Spacing();
        // the steps
        if (ImGui::BeginTable("##steps", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, em * 2);
            ImGui::TableSetupColumn(tr("Frame"), ImGuiTableColumnFlags_WidthFixed, em * 6);
            ImGui::TableSetupColumn(tr("Time"), ImGuiTableColumnFlags_WidthFixed, em * 6);
            ImGui::TableSetupColumn("x", ImGuiTableColumnFlags_WidthFixed, em * 6);
            ImGui::TableSetupColumn("y", ImGuiTableColumnFlags_WidthFixed, em * 6);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 9);
            ImGui::TableSetupColumn(tr("Problem"), ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            int del = -1, up = -1, dup = -1;
            for (size_t i = 0; i < c.steps.size(); i++) {
                AnimStep &s = c.steps[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (ImGui::Selectable((std::to_string(i + 1) + "###stepsel").c_str(), a.selStep == static_cast<int>(i), 0, ImVec2(em * 2, 0))) {
                    a.selStep = static_cast<int>(i);
                    a.selFrame = -1;
                    a.playing = false;
                    inspectFrame(S->id, trf("Step %d", static_cast<int>(i) + 1));
                }
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(em * 5.5f);
                if (ImGui::BeginCombo("##frame", std::to_string(s.frame).c_str())) {
                    for (const AnimFrameRef &f : d.frames)
                        if (ImGui::Selectable((std::to_string(f.id) + (f.image.empty() ? "" : "  " + f.image)).c_str(), f.id == s.frame)) {
                            s.frame = f.id;
                            d.touch();
                        }
                    ImGui::EndCombo();
                }
                auto cell = [&](const char *id, int &v) {
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(em * 5.5f);
                    if (ImGui::InputInt(id, &v, 0, 0)) {
                        d.touch();
                        a.selStep = static_cast<int>(i);
                    }
                };
                cell("##time", s.time);
                cell("##x", s.x);
                cell("##y", s.y);
                ImGui::TableNextColumn();
                if (ImGui::SmallButton(ICON_ARROW_UP)) up = static_cast<int>(i);
                ImGui::SameLine();
                if (ImGui::SmallButton(ICON_COPY)) dup = static_cast<int>(i);
                ImGui::SameLine();
                if (ImGui::SmallButton(ICON_TRASH_2)) del = static_cast<int>(i);
                ImGui::TableNextColumn();
                const std::string p = d.stepProblem(s);
                if (!p.empty()) ImGui::TextColored(themeError(), "%s", p.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
            if (up > 0) {
                std::swap(c.steps[static_cast<size_t>(up)], c.steps[static_cast<size_t>(up) - 1]);
                d.touch();
            }
            if (dup >= 0) {
                c.steps.insert(c.steps.begin() + dup + 1, c.steps[static_cast<size_t>(dup)]);
                d.touch();
            }
            if (del >= 0) {
                c.steps.erase(c.steps.begin() + del);
                d.touch();
            }
        }
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add step") + "###addstep").c_str())) {
            AnimStep s = c.steps.empty() ? AnimStep() : c.steps.back();
            if (c.steps.empty() && !d.frames.empty()) s.frame = d.frames[0].id;
            c.steps.push_back(s);
            d.touch();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(d.clips.size() < 2);
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Delete animation") + "###delclip").c_str())) {
            d.clips.erase(d.clips.begin() + a.clip);
            d.touch();
            a.playStep = 0;
        }
        ImGui::EndDisabled();
    }
    // the frames (sprite: add a picture of the folder as a frame)
    if (sprite && uiHeaderRow((std::string(tr("Frames")) + "###animframes").c_str())) {
        int del = -1;
        for (size_t i = 0; i < d.frames.size(); i++) {
            const Pic *p = picOf(a, d.frames[i].image);
            ImGui::PushID(static_cast<int>(i));
            ImGui::AlignTextToFramePadding();
            if (ImGui::Selectable((std::to_string(d.frames[i].id) + "###framesel").c_str(), a.selFrame == static_cast<int>(i), 0, ImVec2(em * 3, 0))) {
                a.selFrame = static_cast<int>(i);
                a.selStep = -1;
                inspectFrame(S->id, trf("Frame %d", d.frames[i].id));
            }
            ImGui::SameLine(em * 4);
            ImGui::TextUnformatted(d.frames[i].image.c_str());
            if (p != nullptr) {
                ImGui::SameLine(em * 14);
                ImGui::TextColored(themeTextMuted(), "%dx%d", p->w, p->h);
            }
            ImGui::SameLine(em * 20);
            if (ImGui::SmallButton(ICON_TRASH_2)) del = static_cast<int>(i);
            ImGui::PopID();
        }
        if (del >= 0) {
            d.frames.erase(d.frames.begin() + del);
            d.touch();
        }
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::BeginCombo("##addframe", tr("Add a picture of the folder as a frame"))) {
            for (const std::string &n : d.pictures()) {
                bool used = false;
                for (const AnimFrameRef &f : d.frames) used = used || f.image == n;
                if (used) continue;
                if (ImGui::Selectable(n.c_str())) {
                    AnimFrameRef f;
                    f.id = d.nextFrameId();
                    f.image = n;
                    d.frames.push_back(f);
                    d.touch();
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::Spacing();
    // save / revert and what the game's parser says
    const std::vector<std::string> bad = d.problems();
    for (size_t i = 0; i < bad.size() && i < 4; i++) ImGui::TextColored(themeError(), "%s %s", ICON_CIRCLE_ALERT, bad[i].c_str());
    ImGui::BeginDisabled(!d.changed() || !bad.empty());
    if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###animsave").c_str())) {
        std::string why;
        a.messageOk = d.save(why);
        a.message = a.messageOk ? (d.loaderNote().empty() ? tr("Saved; the game's own parser took the whole folder.") : trf("Saved, but the game's parser says: %s", d.loaderNote().c_str())) : why;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!d.changed());
    if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Revert") + "###animrevert").c_str())) {
        openAnim(a, tab, S->what);
    }
    ImGui::EndDisabled();
    if (d.changed()) {
        ImGui::SameLine();
        uiBadge(tr("not saved"), themeWarn());
    }
    if (!a.message.empty()) ImGui::TextColored(a.messageOk && d.loaderNote().empty() ? themeOk() : themeWarn(), "%s", a.message.c_str());
}

// W27: the animations of one of the game's own sprites, read-only: the same canvas, play controls and timeline, and the steps as plain text. Nothing here writes a file.
void drawAnimView(AnimUi &a) {
    const float em = ImGui::GetFontSize();
    AnimDoc &d = a.doc;
    ImGui::TextColored(themeTextMuted(), "%s", trf("%s: the game's own sprite, read-only. To change it, copy it to your mod as a base first (the sprite's Inspector).", S->viewName.c_str()).c_str());
    if (!d.isOpen()) {
        ImGui::TextColored(themeError(), "%s", a.message.empty() ? tr("This sprite could not be read.") : a.message.c_str());
        return;
    }
    ImGui::TextColored(themeTextMuted(), "%s", d.file().c_str());
    if (d.clips.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("This file has no animation."));
        return;
    }
    a.clip = std::max(0, std::min(a.clip, static_cast<int>(d.clips.size()) - 1));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Animation"));
    for (size_t i = 0; i < d.clips.size(); i++) {
        ImGui::SameLine();
        if (ImGui::Selectable((std::string(tr("anim")) + " " + std::to_string(d.clips[i].id) + "###vclip" + std::to_string(i)).c_str(), a.clip == static_cast<int>(i), ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(em * 4.5f, 0))) {
            a.clip = static_cast<int>(i);
            a.playStep = 0;
            a.acc = 0;
            a.selStep = -1;
        }
    }
    AnimClip &c = d.clips[static_cast<size_t>(a.clip)];
    advance(a, c);
    ImGui::BeginGroup();
    drawCanvas(a, &c, a.playing || a.selStep < 0 ? a.playStep : a.selStep, em * 14);
    if (ImGui::Button(a.playing ? (std::string(ICON_X "  ") + tr("Pause") + "###vplay").c_str() : (std::string(ICON_PLAY "  ") + tr("Play") + "###vplay").c_str())) {
        a.playing = !a.playing;
        if (a.playing) a.selStep = -1;
    }
    ImGui::SetNextItemWidth(em * 8);
    ImGui::SliderFloat(trId("Ticks a second##vspeed"), &a.speed, 5.f, 120.f, "%.0f");
    ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::Text("%s", trf("Animation %d: %d steps, %d ticks", c.id, static_cast<int>(c.steps.size()), d.ticks(c)).c_str());
    ImGui::TextColored(themeTextMuted(), "%s", c.loop ? tr("Loops") : tr("Plays once"));
    drawTimeline(a, c);
    ImGui::EndGroup();
    ImGui::Spacing();
    if (ImGui::BeginTable("##vsteps", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, em * 2);
        ImGui::TableSetupColumn(tr("Frame"), ImGuiTableColumnFlags_WidthFixed, em * 8);
        ImGui::TableSetupColumn(tr("Time"), ImGuiTableColumnFlags_WidthFixed, em * 5);
        ImGui::TableSetupColumn("x", ImGuiTableColumnFlags_WidthFixed, em * 5);
        ImGui::TableSetupColumn("y", ImGuiTableColumnFlags_WidthFixed, em * 5);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < c.steps.size(); i++) {
            const AnimStep &s = c.steps[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", static_cast<int>(i) + 1);
            ImGui::TableNextColumn();
            const int fi = d.frameIndex(s.frame);
            ImGui::Text("%d  %s", s.frame, fi >= 0 ? d.frames[static_cast<size_t>(fi)].image.c_str() : "");
            ImGui::TableNextColumn();
            ImGui::Text("%d", s.time);
            ImGui::TableNextColumn();
            ImGui::Text("%d", s.x);
            ImGui::TableNextColumn();
            ImGui::Text("%d", s.y);
        }
        ImGui::EndTable();
    }
}

} // namespace

void artEditorViewOriginalSprite(const std::string &name) {
    char data[PP_CAP];
    docOpen("art:original:" + name, ArtTab::Sprite, "", Workspace::Media);
    S->viewOnly = true;
    S->viewName = name;
    AnimUi &a = S->anim;
    freeAnim(a);
    a.message.clear();
    a.clip = 0;
    a.selStep = -1;
    a.playStep = 0;
    a.acc = 0;
    std::string why;
    if (!portPath(PP_DATA, data, sizeof data) || !a.doc.open(AnimFormat::Sprite, (fs::path(data) / "sprites" / name).string(), why)) {
        a.doc.close();
        a.message = why.empty() ? tr("The game's data is not exported yet (File > Export the game's data...).") : why;
    }
}

bool artEditorViewState(std::string &name, int &frames, int &clips) {
    State *d = nullptr;
    for (auto &x : gDocs)
        if (x->viewOnly) d = x.get();
    if (d == nullptr) return false;
    name = d->viewName;
    frames = static_cast<int>(d->anim.doc.frames.size());
    clips = static_cast<int>(d->anim.doc.clips.size());
    return d->anim.doc.isOpen();
}

void artEditorRequest(const std::string &mod) {
    docOpen("art:import:" + std::to_string(++gImportSerial), ArtTab::Import, mod, Workspace::Media);
    S->req.fit = false;
    refreshTargets();
    fillMenuSize();
}

bool artEditorImportAsked(std::string &mod, ArtKind &kind, std::string &key, std::string &sub) {
    State *d = nullptr; // the import form that was opened last
    for (auto &x : gDocs)
        if (x->tab == ArtTab::Import) d = x.get();
    if (d == nullptr || !d->wantFocus) return false;
    mod = d->mod;
    kind = d->req.kind;
    key = d->key;
    sub = d->sub;
    return true;
}

void artEditorShowImport(const std::string &mod, ArtKind kind, const std::string &pngPath, const std::string &key, const std::string &sub) {
    // One form per picture: the same kind of picture for the same target (mod, kind, key, sub) is the tab that is already open.
    const std::string id = "art:import:" + mod + "/" + std::to_string(static_cast<int>(kind)) + "/" + key + "/" + sub;
    const bool fresh = docOpen(id, ArtTab::Import, mod, Workspace::Media);
    if (!fresh && pngPath.empty()) return;
    S->req = ArtRequest();
    S->req.kind = kind;
    S->req.fit = true;
    S->menuScreens.clear();
    S->menuPiecesOf = "\x01";
    S->objStageList.clear();
    S->objPiecesOf = "\x01";
    S->key[0] = S->sub[0] = 0;
    switch (kind) { // plausible names so the screenshot shows a complete form; the targets that must exist are picked by the caller (`key`, `sub`) or in the form
    case ArtKind::FieldSprite: std::snprintf(S->key, sizeof S->key, "my-sprite"); break;
    case ArtKind::Training: std::snprintf(S->sub, sizeof S->sub, "punch"); break;
    case ArtKind::MenuPiece:
        std::snprintf(S->key, sizeof S->key, "stmcrd");
        std::snprintf(S->sub, sizeof S->sub, "f000p00");
        break;
    case ArtKind::Material: S->keyAuto = true; break; // the name comes from the picture's file (suggestMaterialName), never one name for every import
    default: break;
    }
    if (!key.empty()) std::snprintf(S->key, sizeof S->key, "%s", key.c_str());
    if (!sub.empty()) std::snprintf(S->sub, sizeof S->sub, "%s", sub.c_str());
    if (kind == ArtKind::Material) { // a new material starts without a picture: its name is suggested from the file that gets chosen
        S->haveSrc = false;
        S->path[0] = 0;
        cardFaceFreeTexture(S->srcTex);
        S->category = "other";
    }
    refreshTargets();
    fillMenuSize();
    if (!pngPath.empty()) loadPicture(pngPath);
}

void artEditorShowAnim(const std::string &mod, ArtTab tab, const std::string &what) {
    const bool sprite = tab == ArtTab::Sprite;
    docOpen(std::string(sprite ? "art:sprite:" : "art:training:") + mod + "/" + what, tab, mod, Workspace::Media);
    openAnim(S->anim, tab, what);
    S->what = what;
}

bool artEditorSelectStep(const std::string &id, int step) {
    State *d = docFind(id);
    if (d == nullptr || !d->anim.doc.isOpen()) return false;
    d->anim.selStep = step;
    d->anim.selFrame = -1;
    d->anim.playing = false;
    inspectFrame(id, trf("Step %d", step + 1));
    return true;
}

bool artEditorSelectFrame(const std::string &id, int frame) {
    State *d = docFind(id);
    if (d == nullptr || !d->anim.doc.isOpen() || frame < 0 || frame >= static_cast<int>(d->anim.doc.frames.size())) return false;
    d->anim.selFrame = frame;
    d->anim.selStep = -1;
    inspectFrame(id, trf("Frame %d", d->anim.doc.frames[static_cast<size_t>(frame)].id));
    return true;
}

bool artEditorIsOpen() { return !gDocs.empty(); }

std::string artEditorSpriteId(const std::string &mod, const std::string &sprite) { return "art:sprite:" + mod + "/" + sprite; }
std::string artEditorOriginalId(const std::string &sprite) { return "art:original:" + sprite; }
std::vector<std::string> artEditorOpenIds() {
    std::vector<std::string> ids;
    for (auto &d : gDocs) ids.push_back(d->id);
    return ids;
}

namespace {

// The animation that is not saved: it is what the document asks about when it closes (the import writes its file at once).
bool animsDirty() { return !S->viewOnly && S->tab != ArtTab::Import && S->anim.doc.isOpen() && S->anim.doc.changed(); }

bool saveAnims(std::string &why) {
    AnimUi &a = S->anim;
    if (!a.doc.isOpen() || !a.doc.changed()) return true;
    if (!a.doc.problems().empty()) {
        why = a.doc.problems()[0];
        return false;
    }
    a.messageOk = a.doc.save(why);
    a.message = a.messageOk ? (a.doc.loaderNote().empty() ? tr("Saved; the game's own parser took the whole folder.") : trf("Saved, but the game's parser says: %s", a.doc.loaderNote().c_str())) : why;
    return a.messageOk;
}

std::string titleOf() {
    if (S->viewOnly) return std::string(tr("Original sprite")) + ": " + S->viewName;
    switch (S->tab) {
    case ArtTab::Sprite: return std::string(tr("Sprite")) + ": " + S->what;
    case ArtTab::Training: return std::string(tr("Training")) + ": " + S->what;
    default: return std::string(tr("Picture")) + (S->key[0] != 0 ? ": " + std::string(S->key) + (S->sub[0] != 0 ? "/" + std::string(S->sub) : "") : "");
    }
}

} // namespace

void drawArtEditor(const StageBrowser &b) {
    (void)b;
    for (size_t i = 0; i < gDocs.size(); i++) { // (a document may open another while it draws: index, not iterator)
        S = gDocs[i].get();
        if (S->wantFocus) {
            S->wantFocus = false;
            documentFocus(S->id);
        }
        DocumentSpec spec;
        spec.workspace = Workspace::Media;
        spec.id = S->id;
        spec.title = titleOf();
        spec.dirty = animsDirty();
        if (!S->viewOnly && S->tab != ArtTab::Import) spec.save = [](std::string &why) { return saveAnims(why); };
        const DocumentFrame frame = documentBegin(spec);
        if (frame == DocumentFrame::Closed) {
            freeImportTextures();
            freeAnim(S->anim);
            S->anim.doc.close();
            gDocs.erase(gDocs.begin() + static_cast<std::ptrdiff_t>(i));
            i--;
            continue;
        }
        if (frame != DocumentFrame::Shown) continue;
        if (S->viewOnly) {
            drawAnimView(S->anim);
        } else if (S->tab == ArtTab::Import) {
            if (S->mod.empty() && S->req.kind != ArtKind::Material) ImGui::TextColored(themeError(), "%s", tr("Select a mod in the Mods panel first: the art is written into it."));
            drawImportTab();
        } else {
            drawAnimEditor(S->anim, S->tab);
        }
        documentEnd();
    }
}
