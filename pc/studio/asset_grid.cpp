// The Assets browser; see asset_grid.h.
#include "asset_grid.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cfloat>
#include <map>
#include <string>
#include <vector>

#include "art_ui.h"
#include "card_face.h"
#include "edit_commands.h"
#include "material_library.h"
#include "texture_brush.h"
#include "tool_texture.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "panels.h"
#include "pickers.h"
#include "pieces.h"
#include "pieces_found.h"
#include "pieces_ui.h"
#include "pieces_select_ui.h"
#include "stage_browser.h"
#include "theme.h"
#include "thumbs.h"
#include "tools.h"
#include "ui_widgets.h"

const char *const kAssetsWindow = TR_NOOP("Assets");

namespace {

struct State {
    int cat = 0;         // AssetCat of the chip that is on
    int group = 0;       // the Pieces chips: 0 all, 1 movement, 2 buildings, 3 props, 4 mine
    int objectStage = 0; // 0: every exported stage (W10b)
    char search[96] = "";
    std::string armedKey; // CharacterLook::key of the look the Actor tool places
    std::string notice;
    bool noticeBad = false;
    double noticeAt = 0;
    std::string deleteId, renameId; // W15g: the piece whose delete / rename dialog opens
    bool openDelete = false, openRename = false;
    char renameBuf[96] = "";
    // W16d materials: the category chip, the open stage's mod, the thumbnails (made again when a material changes), the material a dialog is about
    int matGroup = 0;
    std::string mod;
    std::map<std::string, unsigned> matTex;
    int matTexRevision = 0;
    AssetCell matCell;
    bool openMatDelete = false, openMatRename = false, openMatEdit = false;
    int editFloor = 1;
    std::string editCategory;
} gS;

const char *const kPayload = "DW3_ASSET";

struct Payload {
    int cat, index, stage;
};

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const char *categoryLabel(const std::string &c) {
    if (c == "drops") return tr("Drops");
    if (c == "ladders") return tr("Ladders");
    if (c == "stairs") return tr("Stairs");
    if (c == "bridges") return tr("Bridges");
    if (c == "buildings") return tr("Buildings");
    if (c == "decals") return tr("Decals");
    return tr("Props");
}

bool pieceInGroup(const PieceDef &p, int group) {
    const std::string g = pieceGroup(p);
    return group == 0 || (group == 1 && g == "movement") || (group == 2 && g == "buildings") || (group == 3 && g == "props") || (group == 4 && !p.builtin);
}

void say(const std::string &text, bool bad) {
    gS.notice = text;
    gS.noticeBad = bad;
    gS.noticeAt = ImGui::GetTime();
}

AssetCell cellOfPayload(const Payload &p) {
    AssetCell c;
    c.cat = static_cast<AssetCat>(p.cat);
    c.index = p.index;
    c.found = p.stage == -1;
    c.stage = c.found ? 0 : p.stage;
    return c;
}

const PieceDef &cellPiece(const AssetCell &c) { return c.found ? piecesFound()[static_cast<size_t>(c.index)] : pieceCatalogue()[static_cast<size_t>(c.index)]; }

} // namespace

const char *assetCatName(AssetCat c) {
    switch (c) {
    case AssetCat::Pieces: return TR_NOOP("Pieces");
    case AssetCat::Objects: return TR_NOOP("Elements");
    case AssetCat::Characters: return TR_NOOP("Characters");
    case AssetCat::Materials: return TR_NOOP("Materials");
    case AssetCat::GameTextures: return TR_NOOP("Game textures");
    default: return "";
    }
}

std::vector<AssetCat> assetCategoriesFor(Mode m) {
    switch (m) {
    case Mode::Terrain: return {AssetCat::Materials, AssetCat::GameTextures}; // the Texture brush's two sources (W16d); pieces are Objects'
    case Mode::Objects: return {AssetCat::Pieces, AssetCat::Objects};
    case Mode::Events: return {AssetCat::Characters};
    default: return {};
    }
}

bool assetsDockShown(Mode m) { return !assetCategoriesFor(m).empty(); }

std::vector<AssetCell> assetCells(const AssetFilter &f) {
    std::vector<AssetCell> out;
    const std::string q = lower(f.search);
    if (f.cat == AssetCat::Pieces && f.group == 5) { // found in the game: the scan runs the first time this is opened
        const std::vector<PieceDef> &fp = piecesFound();
        for (size_t i = 0; i < fp.size(); i++) {
            AssetCell c;
            c.cat = AssetCat::Pieces;
            c.found = true;
            c.index = static_cast<int>(i);
            c.group = piecesFoundPlace(fp[i]);
            c.title = fp[i].name;
            c.about = categoryLabel(fp[i].category);
            if (!q.empty() && lower(c.title + " " + c.group + " " + fp[i].category).find(q) == std::string::npos) continue;
            out.push_back(c);
        }
    } else if (f.cat == AssetCat::Pieces) {
        const std::vector<PieceDef> &cat = pieceCatalogue();
        for (size_t i = 0; i < cat.size(); i++) {
            const PieceDef &p = cat[i];
            if (!pieceInGroup(p, f.group)) continue;
            AssetCell c;
            c.cat = AssetCat::Pieces;
            c.index = static_cast<int>(i);
            c.title = pieceName(p);
            c.about = pieceAbout(p);
            if (!q.empty() && lower(c.title + " " + p.id + " " + categoryLabel(p.category) + " " + p.category + " " + pieceGroup(p)).find(q) == std::string::npos) continue;
            out.push_back(c);
        }
    } else if (f.cat == AssetCat::Objects) {
        std::vector<int> stages;
        if (f.objectStage > 0) stages.push_back(f.objectStage);
        else stages = objectStagesWithData();
        const std::vector<OriginalStage> &known = knownOriginalStages();
        for (int stage : stages) {
            const std::vector<ObjectVariant> &vars = objectVariants(stage);
            std::string group = "s" + std::to_string(stage);
            for (const OriginalStage &os : known)
                if (os.name == group) {
                    if (!os.title.empty() || !os.area.empty()) group += "  " + (os.title.empty() ? os.area : os.title);
                    break;
                }
            for (size_t i = 0; i < vars.size(); i++) {
                const ObjectVariant &o = vars[i];
                AssetCell c;
                c.cat = AssetCat::Objects;
                c.index = static_cast<int>(i);
                c.stage = stage;
                c.group = f.objectStage > 0 ? std::string() : group;
                c.title = trf("Frame %d", o.frame);
                c.about = o.animated() ? trf("animated (%d frames)", o.frames()) : trf("used %d times", o.uses);
                if (!q.empty() && lower(c.title + " " + c.about + " " + group).find(q) == std::string::npos) continue;
                out.push_back(c);
            }
        }
    } else if (f.cat == AssetCat::Materials) {
        const std::vector<MaterialEntry> &entries = materialEntries(f.mod);
        for (size_t i = 0; i < entries.size(); i++) {
            const MaterialEntry &e = entries[i];
            const std::string category = materialCategoryOf(e.m);
            if (f.materialGroup > 0 && materialCategories()[static_cast<size_t>(f.materialGroup - 1)] != category) continue;
            AssetCell c;
            c.cat = AssetCat::Materials;
            c.index = static_cast<int>(i);
            c.title = e.m.name;
            c.ref = e.m.ref;
            c.owner = e.library ? kMaterialLibrary : f.mod;
            c.category = category;
            c.size = e.m.size;
            c.floor = e.m.floor;
            c.library = e.library;
            c.inMod = e.inMod;
            c.about = e.m.size > 0 ? trf("%d px", e.m.size) + ", " + (e.m.floor >= 0 ? toolFloorName(e.m.floor) : std::string(tr("no floor value"))) : std::string(tr("not a usable tile"));
            if (!q.empty() && lower(c.title + " " + category + " " + tr(materialCategoryLabel(category)) + " " + e.m.about).find(q) == std::string::npos) continue;
            out.push_back(c);
        }
    } else if (f.cat == AssetCat::Characters) {
        std::vector<int> characters, other;
        pickerSections(q, characters, other); // the looks of standing characters; effects and emotes stay in the picker
        const Catalogue &cat = catalogue();
        for (int i : characters) {
            AssetCell c;
            c.cat = AssetCat::Characters;
            c.index = i;
            c.title = cat.looks[static_cast<size_t>(i)].label;
            c.about = trf("%d characters with this look", static_cast<int>(std::max<size_t>(1, cat.looks[static_cast<size_t>(i)].ids.size())));
            out.push_back(c);
        }
    }
    return out;
}

std::string assetWhyNot(const StageView &v, AssetCat cat) {
    if (v.readOnly) return tr("An original stage only looks: create a patch or work on a stage of your own mod.");
    if (cat == AssetCat::Materials || cat == AssetCat::GameTextures) return toolOffered(Tool::Texture) ? std::string() : std::string(tr("A patch has no background of its own."));
    if (cat == AssetCat::Objects && v.patch) return std::string(); // a frame of the stage's own sheet; makePlaceObjectCommand refuses another stage's
    const Tool need = cat == AssetCat::Characters ? Tool::Actor : Tool::Piece;
    if (!toolOffered(need)) return tr("Pieces do not go in a patch (they change the floor): add objects from the Objects tab. A patch adds actors, exits, events, battle zones, kick trees and objects of its own stage's sheet; for pieces, use File > Copy as new stage... on the original.");
    return std::string();
}

std::unique_ptr<EditCommand> makePlaceActorCommand(StageView &v, int x, int y, const CharacterLook *look) {
    std::unique_ptr<EditCommand> place = makePlaceItemCommand(v, ItemKind::Actor, x, y);
    if (place == nullptr || look == nullptr) return place;
    // The look is an edit of the actor the placement makes: build it against the stage with the actor in, then take the actor out again, and run both as ONE command.
    const std::string label = place->label();
    place->apply(v);
    const ItemRef ref{ItemKind::Actor, v.stage.actors.n - 1};
    std::unique_ptr<EditCommand> set = makeSetCharacterCommand(v, ref, characterForLook(catalogue(), *look, -1));
    place->revert(v);
    if (set == nullptr) return place; // the default look still places the actor
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(std::move(place));
    parts.push_back(std::move(set));
    return makeCompoundCommand(std::move(parts), label);
}

std::unique_ptr<EditCommand> makeAssetPlaceCommand(StageView &v, const AssetCell &c, int mx, int my, std::string &why) {
    why = assetWhyNot(v, c.cat);
    if (!why.empty()) return nullptr;
    std::unique_ptr<EditCommand> cmd;
    if (c.cat == AssetCat::Pieces) {
        const std::vector<PieceDef> &cat = c.found ? piecesFound() : pieceCatalogue();
        if (c.index < 0 || c.index >= static_cast<int>(cat.size())) why = tr("That piece is not in the catalogue any more.");
        else cmd = piecesPlaceCommand(v, cat[static_cast<size_t>(c.index)], mx, my, why);
    } else if (c.cat == AssetCat::Objects) {
        const std::vector<ObjectVariant> &vars = objectVariants(c.stage);
        if (c.index < 0 || c.index >= static_cast<int>(vars.size())) why = tr("That object is not in the data any more.");
        else cmd = makePlaceObjectCommand(v, vars[static_cast<size_t>(c.index)], mx, my, why);
    } else if (c.cat == AssetCat::Characters) {
        const Catalogue &cat = catalogue();
        if (c.index < 0 || c.index >= static_cast<int>(cat.looks.size())) why = tr("That character is not in the data any more.");
        else {
            cmd = makePlaceActorCommand(v, mx, my, &cat.looks[static_cast<size_t>(c.index)]);
            if (cmd == nullptr) why = tr("This stage cannot take an actor here.");
        }
    }
    if (cmd == nullptr && why.empty()) why = tr("It cannot be placed there.");
    return cmd;
}

bool assetDrop(StageView &v, const AssetCell &c, int mx, int my, std::string &why) {
    std::unique_ptr<EditCommand> cmd = makeAssetPlaceCommand(v, c, mx, my, why);
    if (cmd == nullptr) return false;
    v.history.run(v, std::move(cmd));
    why.clear();
    return true;
}

const CharacterLook *assetArmedLook() {
    if (gS.armedKey.empty()) return nullptr;
    for (const CharacterLook &l : catalogue().looks)
        if (l.key == gS.armedKey) return &l;
    return nullptr;
}

bool assetsOffersNewPiece(Mode m) {
    const std::vector<AssetCat> cats = assetCategoriesFor(m);
    return std::find(cats.begin(), cats.end(), AssetCat::Pieces) != cats.end();
}

void assetsNewPiece() { pieceEditorOpenPicker(); }

bool assetsOffersNewMaterial(AssetCat c) { return c == AssetCat::Materials; }

void assetsNewMaterial(const std::string &mod) { artEditorShowImport(mod, ArtKind::Material, ""); }

void assetsMaterialAdded(const std::string &ref) {
    gS.cat = static_cast<int>(AssetCat::Materials);
    gS.matGroup = 0;
    gS.search[0] = '\0';
    textureToolChooseMaterial(ref, false);
    say(trf("Added \"%s\" to your materials library. Choose it to paint with it.", ref.substr(ref.find(':') + 1).c_str()), false);
}

int assetsMaterialGroup() { return gS.matGroup; }

std::string assetsMaterialDeleteMessage(const AssetCell &c) {
    const std::vector<std::string> uses = materialUses(c.owner, c.title);
    std::string t = trf("Delete the material \"%s\" from %s?", c.title.c_str(), c.library ? tr("your library") : trf("the mod %s", c.owner.c_str()).c_str());
    if (uses.empty()) return t + "\n" + tr("No stage uses it.");
    t += "\n" + trf("%d stage(s) use it:", static_cast<int>(uses.size()));
    for (const std::string &u : uses) t += "\n  " + u;
    return t + "\n" + (c.library ? tr("Those stages hold their own copy of the picture: they keep working, only the library's material goes.")
                                  : tr("Those stages keep naming it: the game skips the squares that use it and the validator warns until you paint them again."));
}

bool assetsDeleteMaterial(const AssetCell &c, std::string &why) {
    if (!materialDelete(c.owner, c.title, why)) {
        say(why, true);
        return false;
    }
    say(trf("Deleted the material \"%s\".", c.title.c_str()), false);
    return true;
}

bool assetsRenameMaterial(const AssetCell &c, const std::string &name, std::string &why) {
    if (!c.library) {
        why = tr("A mod's own material keeps its name: its stages refer to it.");
        say(why, true);
        return false;
    }
    if (!materialRenameLibrary(c.title, name, why)) {
        say(why, true);
        return false;
    }
    say(trf("Renamed to \"%s\".", name.c_str()), false);
    return true;
}

bool assetsEditMaterial(const AssetCell &c, int floor, const std::string &category, std::string &why) {
    if (!materialSetMeta(c.owner, c.title, floor, category, why)) {
        say(why, true);
        return false;
    }
    say(trf("Saved the floor and the category of \"%s\".", c.title.c_str()), false);
    return true;
}

bool assetsShowsMineEmptyState(const AssetFilter &f) { return f.cat == AssetCat::Pieces && f.group == 4 && f.search.empty() && assetCells(f).empty(); }

void assetsShowMine(const std::string &pieceId, const std::string &name) {
    gS.cat = static_cast<int>(AssetCat::Pieces);
    gS.group = 4;
    gS.search[0] = '\0';
    piecesToolChoosePiece(pieceId);
    say(trf("Saved \"%s\" under Mine. Drag it onto a stage of your mod to place it.", name.c_str()), false);
}

std::string assetsDeleteMessage(const std::string &pieceId, const StageView *open) {
    const PieceDef *p = pieceFind(pieceId);
    const std::string name = p != nullptr ? pieceName(*p) : pieceId;
    const PieceUse use = pieceUserUse(pieceId, open);
    std::string t = trf("Delete the piece \"%s\" from your pieces?", name.c_str());
    if (use.inOpen + use.inOthers == 0) return t + "\n" + tr("It is not placed on any stage.");
    t += "\n" + trf("It is placed %d time(s) in the open stage and %d time(s) in other stages of your mods.", use.inOpen, use.inOthers);
    for (const std::string &s : use.stages) t += "\n  " + s;
    return t + "\n" + tr("The placed copies stay as they are (their picture, floor and items stay); they can still be selected, moved and removed, but it is no longer the piece in your library.");
}

bool assetsDeletePiece(const std::string &pieceId, std::string &why) {
    const PieceDef *p = pieceFind(pieceId);
    const std::string name = p != nullptr ? pieceName(*p) : pieceId;
    if (!pieceDeleteUser(pieceId, why)) {
        say(why, true);
        return false;
    }
    piecesForgetThumb(pieceId);
    say(trf("Deleted the piece \"%s\". Placed copies stay on their stages.", name.c_str()), false);
    return true;
}

bool assetsRenamePiece(const std::string &pieceId, const std::string &name, std::string &why) {
    if (!pieceRenameUser(pieceId, name, why)) {
        say(why, true);
        return false;
    }
    say(trf("Renamed to \"%s\".", name.c_str()), false);
    return true;
}

void assetsShowCategory(AssetCat c) { gS.cat = static_cast<int>(c); }

void assetsShowGroup(int group) {
    gS.cat = static_cast<int>(AssetCat::Pieces);
    gS.group = group;
}

int assetsGroup() { return gS.group; }

std::string assetsLastNotice() { return gS.notice; }

void assetChoose(const AssetCell &c) {
    if (c.cat == AssetCat::Pieces) {
        const std::vector<PieceDef> &cat = c.found ? piecesFound() : pieceCatalogue();
        if (c.index >= 0 && c.index < static_cast<int>(cat.size())) piecesToolChoosePiece(cat[static_cast<size_t>(c.index)].id);
    } else if (c.cat == AssetCat::Objects) {
        const std::vector<ObjectVariant> &vars = objectVariants(c.stage);
        if (c.index >= 0 && c.index < static_cast<int>(vars.size())) piecesToolChooseObject(vars[static_cast<size_t>(c.index)]);
    } else if (c.cat == AssetCat::Materials) {
        textureToolChooseMaterial(c.ref, true);
    } else if (c.cat == AssetCat::Characters) {
        const Catalogue &cat = catalogue();
        if (c.index >= 0 && c.index < static_cast<int>(cat.looks.size())) {
            gS.armedKey = cat.looks[static_cast<size_t>(c.index)].key;
            toolChoose(Tool::Actor);
        }
    }
}

// ---- the panel ------------------------------------------------------------------------------------------------------------------------------

namespace {

// A flat chip: transparent until hovered, the accent underline when it is on. True when clicked.
bool chip(const std::string &label, bool on) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeElevated());
    ImGui::PushStyleColor(ImGuiCol_Text, on ? themeAccent() : themeTextMuted());
    const bool hit = ImGui::Button(label.c_str());
    ImGui::PopStyleColor(3);
    if (on) {
        const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(lo.x, hi.y - 2.0f), hi, ImGui::GetColorU32(themeAccent()));
    }
    return hit;
}

void drawFitImage(ImDrawList *dl, unsigned tex, int w, int h, ImVec2 a, ImVec2 b) {
    if (w <= 0 || h <= 0) return;
    const float s = std::min((b.x - a.x) / w, (b.y - a.y) / h);
    const ImVec2 sz(w * s, h * s), at(a.x + ((b.x - a.x) - sz.x) * 0.5f, a.y + ((b.y - a.y) - sz.y) * 0.5f);
    dl->AddImage(static_cast<ImTextureID>(tex), at, ImVec2(at.x + sz.x, at.y + sz.y));
}

// The tile of a material as a texture, kept until a material changes.
unsigned materialThumb(const AssetCell &c) {
    if (gS.matTexRevision != materialsRevision()) {
        for (auto &kv : gS.matTex) cardFaceFreeTexture(kv.second);
        gS.matTex.clear();
        gS.matTexRevision = materialsRevision();
    }
    auto it = gS.matTex.find(c.ref);
    if (it != gS.matTex.end()) return it->second;
    unsigned tex = 0;
    ArtMaterial m;
    m.ref = c.ref;
    m.name = c.title;
    std::vector<uint8_t> rgba;
    if (c.size > 0 && artMaterialRgba(m, rgba)) tex = cardFaceTexture(0, rgba.data(), c.size, c.size);
    gS.matTex[c.ref] = tex;
    return tex;
}

void drawCellArt(ImDrawList *dl, const AssetCell &c, ImVec2 a, ImVec2 b, bool hovered) {
    if (c.cat == AssetCat::Materials) {
        const unsigned tex = materialThumb(c);
        if (tex != 0) drawFitImage(dl, tex, c.size, c.size, a, b);
        if (c.inMod) { // the open mod holds it
            const ImVec2 sz = ImGui::CalcTextSize(ICON_PACKAGE);
            dl->AddText(ImVec2(b.x - sz.x - 2, a.y + 1), IM_COL32(255, 255, 255, 230), ICON_PACKAGE);
        }
    } else if (c.cat == AssetCat::Pieces) {
        piecesDrawPieceArt(dl, cellPiece(c), a, b);
    } else if (c.cat == AssetCat::Objects) {
        const ObjectVariant &o = objectVariants(c.stage)[static_cast<size_t>(c.index)];
        int frame = -1;
        if (o.animated() && hovered) frame = o.cycleFirst + static_cast<int>(ImGui::GetTime() * 60.0 / std::max(1, o.cycleDelay)) % o.frames(); // the game's own cycle, on hover
        piecesDrawObjectArt(dl, o, a, b, frame);
    } else {
        const CharacterLook &l = catalogue().looks[static_cast<size_t>(c.index)];
        const Thumb *t = l.thumbPng.empty() ? nullptr : thumbGet(l.thumbPng);
        if (t != nullptr && t->tex != 0) {
            drawFitImage(dl, t->tex, t->w, t->h, a, b);
        } else {
            const ImVec2 sz = ImGui::CalcTextSize(ICON_USER);
            dl->AddText(ImVec2((a.x + b.x - sz.x) * 0.5f, (a.y + b.y - sz.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_USER);
        }
    }
}

std::string cellTooltip(const AssetCell &c, const std::string &why) {
    std::string tip = c.title;
    if (!c.about.empty()) tip += "\n" + c.about;
    if (c.cat == AssetCat::Pieces) {
        const PieceDef &p = cellPiece(c);
        if (p.hasArt) tip += "\n" + trf("Art: stage %d, region %d,%d  %d x %d px. The picture comes from your disc.", p.artStage, p.art.x, p.art.y, p.art.w, p.art.h);
        if (!p.slots.empty()) tip += "\n" + trf("Slots it adds: %d", static_cast<int>(p.slots.size()));
    } else if (c.cat == AssetCat::Objects) {
        const ObjectVariant &ov = objectVariants(c.stage)[static_cast<size_t>(c.index)];
        tip += "\n" + trf("Frame %d of the sheet of stage %d.", ov.frame, c.stage);
        if (ov.hasSortY) tip += "\n" + trf("Drawn sorted against the player, %d px under its point.", ov.sortOff);
        const ObjectFootprint &fp = objectFootprint(ov);
        if (fp.ok) tip += "\n" + (fp.cells > 0 ? trf("Collision as in the original: %d closed floor cells under its base.", fp.cells) : std::string(tr("No collision: the original had open floor under it.")));
    } else if (c.cat == AssetCat::Materials) {
        tip += "\n" + std::string(tr(materialCategoryLabel(c.category))) + ", " + (c.library ? tr("in your library") : tr("only in this mod"));
        if (c.library && c.inMod) tip += "\n" + std::string(tr("This mod already holds a copy."));
        if (c.size == 0) tip += "\n" + std::string(tr("Its picture is not a square of 8, 16, 32, 64 or 128 px: import it again as a material."));
        tip += "\n\n" + std::string(why.empty() ? tr("Click to paint with it: the Texture brush takes it. A library material is copied into the mod the first time you paint with it.") : why.c_str());
        return tip;
    }
    tip += "\n\n" + std::string(why.empty() ? tr("Drag it onto the map to place it, or click to choose it in its tool.") : why);
    return tip;
}

// One cell: the picture on a dark field, the name under it. Returns true when clicked.
bool drawCell(const StageView &v, const AssetCell &c, bool picked, ImVec2 size, const std::string &why) {
    ImGui::PushID(c.index + static_cast<int>(c.cat) * 100000 + c.stage * 1000000 + (c.found ? 500000 : 0));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton("##cell", size);
    const bool hovered = ImGui::IsItemHovered();
    if (c.cat == AssetCat::Materials && ImGui::BeginPopupContextItem("##matmenu")) {
        ImGui::BeginDisabled(!c.library);
        if (ImGui::MenuItem(tr("Rename..."))) {
            gS.matCell = c;
            std::snprintf(gS.renameBuf, sizeof gS.renameBuf, "%s", c.title.c_str());
            gS.openMatRename = true;
        }
        ImGui::EndDisabled();
        if (ImGui::MenuItem(tr("Edit floor and category..."))) {
            gS.matCell = c;
            gS.editFloor = c.floor >= 0 ? c.floor : 1;
            gS.editCategory = c.category;
            gS.openMatEdit = true;
        }
        if (ImGui::MenuItem(tr("Delete material..."), "Del")) {
            gS.matCell = c;
            gS.openMatDelete = true;
        }
        ImGui::EndPopup();
    }
    if (c.cat == AssetCat::Materials && hovered && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        gS.matCell = c;
        gS.openMatDelete = true;
    }
    if (c.cat == AssetCat::Pieces && !c.found && ImGui::BeginPopupContextItem("##cellmenu")) { // your own pieces: change which pixels are the object
        const PieceDef &mp = cellPiece(c);
        ImGui::BeginDisabled(mp.builtin || !mp.hasArt);
        if (ImGui::MenuItem(tr("Edit cut-out..."))) {
            std::string why;
            piecesToolChoosePiece(mp.id);
            pieceEditorOpenCutout(mp, why);
        }
        ImGui::EndDisabled();
        ImGui::BeginDisabled(mp.builtin);
        if (ImGui::MenuItem(tr("Rename..."))) {
            gS.renameId = mp.id;
            std::snprintf(gS.renameBuf, sizeof gS.renameBuf, "%s", pieceName(mp).c_str());
            gS.openRename = true;
        }
        if (ImGui::MenuItem(tr("Delete piece..."), "Del")) {
            gS.deleteId = mp.id;
            gS.openDelete = true;
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    if (c.cat == AssetCat::Pieces && !c.found && hovered && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !cellPiece(c).builtin) {
        gS.deleteId = cellPiece(c).id;
        gS.openDelete = true;
    }
    if (c.cat != AssetCat::Materials && ImGui::BeginDragDropSource()) { // a material is painted with the brush, not dropped
        const Payload pl = {static_cast<int>(c.cat), c.index, c.found ? -1 : c.stage};
        ImGui::SetDragDropPayload(kPayload, &pl, sizeof pl);
        ImGui::TextUnformatted(trf("Drop %s on the map", c.title.c_str()).c_str());
        ImGui::EndDragDropSource();
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float r = themeSpace(1), pad = themeSpace(1);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(hovered ? themeElevated() : ImVec4(0, 0, 0, 0)), r);
    const ImVec2 a(p.x + pad, p.y + pad), b(p.x + size.x - pad, p.y + pad + (size.x - pad * 2));
    dl->AddRectFilled(a, b, IM_COL32(16, 18, 24, 255), r);
    ImGui::PushClipRect(a, b, true);
    drawCellArt(dl, c, ImVec2(a.x + 2, a.y + 2), ImVec2(b.x - 2, b.y - 2), hovered);
    ImGui::PopClipRect();
    if (!why.empty()) dl->AddRectFilled(a, b, IM_COL32(24, 26, 32, 140), r); // dimmed: this stage cannot take it
    { // the name over two lines, cut with "..." when it needs more; the whole name is in the tooltip
        const ImU32 text = ImGui::GetColorU32(why.empty() ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        const float wrap = size.x - pad * 2, line = ImGui::GetTextLineHeight();
        ImFont *font = ImGui::GetFont();
        const float fs = ImGui::GetFontSize();
        const char *at = c.title.c_str(), *end = at + c.title.size();
        for (int row = 0; row < 2 && at < end; row++) {
            const char *stop = font->CalcWordWrapPosition(fs, at, end, wrap);
            if (stop == at) stop = at + 1; // a word wider than the cell: cut it
            std::string part(at, stop);
            const char *next = stop;
            while (next < end && *next == ' ') next++;
            if (row == 1 && next < end) { // more text than two lines: the second ends with "..."
                part = std::string(at, end);
                while (!part.empty() && ImGui::CalcTextSize((part + "...").c_str()).x > wrap) {
                    size_t cut = part.size() - 1;
                    while (cut > 0 && (static_cast<unsigned char>(part[cut]) & 0xC0) == 0x80) cut--; // never inside a UTF-8 character
                    part.erase(cut);
                }
                part += "...";
            }
            while (!part.empty() && part.back() == ' ') part.pop_back();
            dl->AddText(ImVec2(a.x, b.y + 1 + line * static_cast<float>(row)), text, part.c_str());
            at = next;
        }
    }
    if (picked) dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(themeAccent()), r, 0, 2.0f);
    if (hovered && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) ImGui::SetTooltip("%s", cellTooltip(c, why).c_str());
    ImGui::PopID();
    (void)v;
    return hit;
}

bool isPicked(const AssetCell &c) {
    if (c.cat == AssetCat::Materials) return textureToolChosenMaterial() == c.ref;
    if (c.cat == AssetCat::Pieces) return activeTool() == Tool::Piece && piecesToolChosenPiece() == cellPiece(c).id;
    if (c.cat == AssetCat::Characters) return activeTool() == Tool::Actor && assetArmedLook() == &catalogue().looks[static_cast<size_t>(c.index)];
    return false;
}


// W15g: the confirmation of "Delete piece..." and the name box of "Rename...".
void drawPieceDialogs(const StageView *open) {
    const ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    if (gS.openDelete) {
        ImGui::OpenPopup(trId("Delete piece"));
        gS.openDelete = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Delete piece"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(assetsDeleteMessage(gS.deleteId, open).c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Delete"))) {
            std::string why;
            assetsDeletePiece(gS.deleteId, why);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (gS.openRename) {
        ImGui::OpenPopup(trId("Rename piece"));
        gS.openRename = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Rename piece"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("New name for the piece:"));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##renamepiece", gS.renameBuf, sizeof gS.renameBuf, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (ImGui::Button(trId("Rename")) || enter) {
            std::string why;
            if (assetsRenamePiece(gS.renameId, gS.renameBuf, why)) ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// W16d: the confirmation of "Delete material...", the name box of "Rename..." and the floor and category of "Edit floor and category...".
void drawMaterialDialogs() {
    const ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    if (gS.openMatDelete) {
        ImGui::OpenPopup(trId("Delete material"));
        gS.openMatDelete = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Delete material"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(assetsMaterialDeleteMessage(gS.matCell).c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Delete"))) {
            std::string why;
            assetsDeleteMaterial(gS.matCell, why);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (gS.openMatRename) {
        ImGui::OpenPopup(trId("Rename material"));
        gS.openMatRename = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Rename material"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("New name for the material:"));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##renamematerial", gS.renameBuf, sizeof gS.renameBuf, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (ImGui::Button(trId("Rename")) || enter) {
            std::string why;
            const bool wasChosen = textureToolChosenMaterial() == gS.matCell.ref;
            if (assetsRenameMaterial(gS.matCell, gS.renameBuf, why)) {
                if (wasChosen) textureToolChooseMaterial(std::string(kMaterialLibrary) + ":" + gS.renameBuf, false);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (gS.openMatEdit) {
        ImGui::OpenPopup(trId("Edit material"));
        gS.openMatEdit = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Edit material"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(gS.matCell.title.c_str());
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
        if (ImGui::BeginCombo(trId("Floor it gives"), toolFloorStatusName(gS.editFloor).c_str())) {
            for (int v = 0; v < 24; v++) {
                if (v > 7 && v < 16) continue;
                if (ImGui::Selectable(toolFloorStatusName(v).c_str(), gS.editFloor == v)) gS.editFloor = v;
            }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
        if (ImGui::BeginCombo(trId("Category"), tr(materialCategoryLabel(gS.editCategory)))) {
            for (const std::string &cat : materialCategories())
                if (ImGui::Selectable(tr(materialCategoryLabel(cat)), gS.editCategory == cat)) gS.editCategory = cat;
            ImGui::EndCombo();
        }
        ImGui::Spacing();
        if (ImGui::Button(trId("Save"))) {
            std::string why;
            if (assetsEditMaterial(gS.matCell, gS.editFloor, gS.editCategory, why)) {
                if (textureToolChosenMaterial() == gS.matCell.ref) textureToolChooseMaterial(gS.matCell.ref, false); // the brush reads the new floor
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

} // namespace

void drawAssetsPanel(StageView *v) {
    if (!panelOpen(PANEL_ASSETS)) return;
    if (!assetsDockShown(currentMode())) return; // W17: a mode with nothing to place has no dock at all (no Begin: the tab goes away and Flags and Problems take the room)
    if (activeTool() != Tool::Actor) gS.armedKey.clear(); // the look is armed only for the Actor tool the click chose
    ImGui::Begin(trId(kAssetsWindow));
    if (v == nullptr) {
        uiEmptyHint(ICON_GRID_2X2, tr("Open a stage to place pieces, objects and characters, or paint textures, from here."));
        ImGui::End();
        return;
    }
    const std::vector<AssetCat> cats = assetCategoriesFor(currentMode());
    if (std::find(cats.begin(), cats.end(), static_cast<AssetCat>(gS.cat)) == cats.end()) gS.cat = static_cast<int>(cats[0]);
    const AssetCat cat = static_cast<AssetCat>(gS.cat);
    gS.mod = v->mod;

    // the chips and the search
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(themeSpace(1), ImGui::GetStyle().ItemSpacing.y));
    for (size_t i = 0; i < cats.size(); i++) {
        const std::string label = std::string(tr(assetCatName(cats[i]))) + "###assetcat" + std::to_string(static_cast<int>(cats[i]));
        if (i > 0) { // a narrow dock wraps the chips to the next line instead of cutting the last one
            const float w = ImGui::CalcTextSize(tr(assetCatName(cats[i]))).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x + themeSpace(2);
            if (ImGui::GetItemRectMax().x + w <= ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x) ImGui::SameLine();
        }
        if (chip(label, cats[i] == cat)) gS.cat = static_cast<int>(cats[i]);
    }
    if (cat == AssetCat::Pieces) {
        const char *const groups[] = {TR_NOOP("All"), TR_NOOP("Movement"), TR_NOOP("Buildings"), TR_NOOP("Props"), TR_NOOP("Mine"), TR_NOOP("Found in the game")};
        uiSameLineIfFitsWidth(ImGui::CalcTextSize("|").x + themeSpace(3));
        ImGui::TextDisabled("|");
        for (int i = 0; i < 6; i++) {
            uiSameLineIfFitsWidth(ImGui::CalcTextSize(tr(groups[i])).x + ImGui::GetStyle().FramePadding.x * 2 + themeSpace(2));
            if (chip(std::string(tr(groups[i])) + "###assetgroup" + std::to_string(i), gS.group == i)) gS.group = i;
        }
    } else if (cat == AssetCat::Materials) {
        ImGui::SameLine(0, themeSpace(3));
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        if (chip(std::string(tr("All")) + "###matgroup0", gS.matGroup == 0)) gS.matGroup = 0;
        for (size_t i = 0; i < materialCategories().size(); i++) {
            const std::string label = std::string(tr(materialCategoryLabel(materialCategories()[i])));
            const float w = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x;
            if (ImGui::GetItemRectMax().x + w <= ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x) ImGui::SameLine(); // a narrow dock wraps the chips instead of cutting them
            if (chip(label + "###matgroup" + std::to_string(i + 1), gS.matGroup == static_cast<int>(i + 1))) gS.matGroup = static_cast<int>(i + 1);
        }
    } else if (cat == AssetCat::Objects) {
        const std::vector<OriginalStage> &stages = knownOriginalStages();
        ImGui::SameLine(0, themeSpace(3));
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
        if (v->patch) gS.objectStage = coreStageOriginalNumber(&v->stage); // a patch draws the frames of its own stage's sheet only
        std::string now = gS.objectStage == 0 ? std::string(tr("All stages")) : "s" + std::to_string(gS.objectStage);
        for (const OriginalStage &s : stages)
            if (gS.objectStage > 0 && s.name == now && !s.title.empty()) now += "  " + s.title;
        ImGui::BeginDisabled(v->patch);
        if (ImGui::BeginCombo("##assetstage", now.c_str())) {
            if (ImGui::Selectable(tr("All stages"), gS.objectStage == 0)) gS.objectStage = 0;
            for (const OriginalStage &s : stages) {
                const int n = s.name.size() >= 2 ? std::atoi(s.name.c_str() + 1) : 0;
                if (n > 0 && ImGui::Selectable((s.name + "  " + (s.title.empty() ? s.area : s.title)).c_str(), n == gS.objectStage)) gS.objectStage = n;
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", v->patch ? tr("A patch adds objects of its own stage's sheet: these are the frames the original uses. They are static and have no collision; the picture comes from your disc.")
                                              : tr("The original stage whose objects the grid shows, or all of them grouped by place. They are placed with that stage's sheet, with the collision of their base as in the original; the picture comes from your disc."));
    }
    ImGui::PopStyleVar();
    // "New piece..." / "New material..." and the search box at the right edge, the last notice before them (Game textures has its own stage search)
    const bool showSearch = cat != AssetCat::GameTextures;
    const float searchW = showSearch ? ImGui::GetFontSize() * 13 : 0.0f;
    const bool newButton = cat == AssetCat::Materials || (cat == AssetCat::Pieces && assetsOffersNewPiece(currentMode()));
    const std::string newLabel = std::string(ICON_PLUS "  ") + (cat == AssetCat::Materials ? tr("New material...") : tr("New piece..."));
    const float newW = newButton ? ImGui::CalcTextSize(newLabel.c_str()).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x : 0.0f;
    if (showSearch || newButton) {
        ImGui::SameLine();
        const float room = ImGui::GetContentRegionAvail().x;
        if (room >= searchW + newW) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - searchW - newW);
        else ImGui::NewLine(); // the chips took the row: the buttons go under them
    }
    if (newButton) {
        if (ImGui::Button((newLabel + "###newasset").c_str())) {
            if (cat == AssetCat::Materials) assetsNewMaterial(v->mod);
            else assetsNewPiece();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", cat == AssetCat::Materials ? tr("Make a material from a PNG of yours: a tiling picture with the floor it gives. It goes to your library, which every mod shares.")
                                                              : tr("Cut a building, stairs or anything else out of an original stage, with its collision, and keep it as a piece of your own."));
        if (showSearch) ImGui::SameLine();
    }
    if (showSearch) {
        ImGui::SetNextItemWidth(searchW);
        ImGui::InputTextWithHint("##assetsearch", (std::string(ICON_SEARCH "  ") + tr("Search assets...")).c_str(), gS.search, sizeof gS.search);
    }
    if (!gS.notice.empty() && ImGui::GetTime() - gS.noticeAt < 8.0) {
        ImVec4 col = gS.noticeBad ? themeWarn() : themeTextMuted();
        uiTextEllipsis(gS.notice.c_str(), &col);
    }

    // the grid
    AssetFilter f;
    f.cat = cat;
    f.group = gS.group;
    f.objectStage = gS.objectStage;
    f.materialGroup = gS.matGroup;
    f.mod = v->mod;
    f.search = gS.search;
    const std::vector<AssetCell> cells = assetCells(f);
    const std::string why = assetWhyNot(*v, cat);
    ImGui::BeginChild("##assetgrid", ImVec2(0, 0), ImGuiChildFlags_Borders);
    const float em = ImGui::GetFontSize();
    const ImVec2 size(em * 5.6f, em * 5.6f + ImGui::GetTextLineHeight() * 2 + themeSpace(2)); // the picture and a name of two lines
    if (cat == AssetCat::GameTextures) { // the originals' squares: the stage list and its picture, a click on a square arms the Texture brush
        textureToolChoosePicker(em);
        ImGui::EndChild();
        ImGui::End();
        return;
    }
    const float right = ImGui::GetContentRegionAvail().x;
    float x = 0;
    std::string lastGroup;
    for (const AssetCell &c : cells) {
        if (c.group != lastGroup) { // browse-all: one header per place
            lastGroup = c.group;
            ImGui::SeparatorText(c.group.c_str());
            x = 0;
        }
        if (x > 0 && x + size.x > right) x = 0;
        else if (x > 0) ImGui::SameLine();
        if (!ImGui::IsRectVisible(size)) { // thousands of frames: only the visible ones are drawn (and composed)
            ImGui::Dummy(size);
            x += size.x + ImGui::GetStyle().ItemSpacing.x;
            continue;
        }
        if (drawCell(*v, c, isPicked(c), size, why)) {
            assetChoose(c);
            if (c.cat == AssetCat::Materials) say(why.empty() ? trf("%s is chosen: drag on the map with the Texture brush to paint it.", c.title.c_str()) : why, !why.empty());
            else say(why.empty() ? trf("%s is chosen: click on the map to place it.", c.title.c_str()) : why, !why.empty());
        }
        x += size.x + ImGui::GetStyle().ItemSpacing.x;
    }
    if (cells.empty() && cat == AssetCat::Materials && f.search.empty() && f.materialGroup == 0) {
        uiEmptyHint(ICON_LAYERS, tr("Your materials: a tiling picture of yours (grass, wood, water...) with the floor it gives, to paint stages with. Every mod shares them."));
        ImGui::Spacing();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetFontSize() * 1.2f, ImGui::GetFontSize() * 0.5f));
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New material...") + "###newmaterialbig").c_str())) assetsNewMaterial(v->mod);
        ImGui::PopStyleVar();
    } else if (cells.empty() && assetsShowsMineEmptyState(f)) {
        uiEmptyHint(ICON_PACKAGE, tr("Your own pieces: cut a building, stairs or anything from an original stage, with its collision."));
        ImGui::Spacing();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetFontSize() * 1.2f, ImGui::GetFontSize() * 0.5f));
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New piece...") + "###newpiecebig").c_str())) assetsNewPiece();
        ImGui::PopStyleVar();
    } else if (cells.empty()) {
        if (cat == AssetCat::Objects && gS.objectStage > 0 && objectVariants(gS.objectStage).empty()) uiEmptyHint(ICON_PACKAGE, tr("This stage has no objects in your exported data."));
        else if (cat == AssetCat::Characters && catalogue().characters.empty()) uiEmptyHint(ICON_USER, tr("No characters to show. Export the game's data first (File > Export the game's data...)."));
        else uiEmptyHint(ICON_SEARCH, tr("No asset matches."));
    }
    ImGui::EndChild();
    drawPieceDialogs(v);
    drawMaterialDialogs();
    ImGui::End();
}

void assetsMapDropTarget(StageView &v, float mapX, float mapY) {
    if (!ImGui::BeginDragDropTarget()) return;
    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload(kPayload)) {
        if (pl->DataSize == static_cast<int>(sizeof(Payload))) {
            const AssetCell c = cellOfPayload(*static_cast<const Payload *>(pl->Data));
            std::string why;
            if (assetDrop(v, c, static_cast<int>(mapX), static_cast<int>(mapY), why)) say(tr("Placed. Ctrl+Z takes it back."), false);
            else say(why, true);
        }
    }
    ImGui::EndDragDropTarget();
}
