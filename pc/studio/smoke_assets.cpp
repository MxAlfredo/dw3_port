// The headless proof of the Assets browser; see smoke_assets.h.
#include "smoke_assets.h"

#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include "asset_grid.h"
#include "catalogue.h"
#include "edit_commands.h"
#include "modes.h"
#include "pieces.h"
#include "pieces_ui.h"
#include "stage_browser.h"
#include "tools.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string catNames(const std::vector<AssetCat> &cats) {
    std::string out;
    for (AssetCat c : cats) out += (out.empty() ? "" : ",") + std::string(assetCatName(c));
    return out;
}

// What a placement changes on the stage, as one line: parts, slots, objects, actors, hidden spots and the undo depth.
std::string fingerprint(const StageView &v) {
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    const int n = static_cast<int>(parts.size());
    return "parts " + std::to_string(n) + ", slots " + std::to_string(v.stage.slots.n) + ", objects " + std::to_string(v.stage.objects.n) + ", actors " + std::to_string(v.stage.actors.n) +
           ", spots " + std::to_string(v.stage.hiddenSpots.n);
}

// The "character" number of an actor; -1 when it has none.
int actorCharacter(const StageView &v, int index) {
    const CoreItem *it = itemOf(v, ItemRef{ItemKind::Actor, index});
    const ExtJson *c = it != nullptr ? extJsonGet(&it->rest, "character") : nullptr;
    return c != nullptr && c->t == 0 ? static_cast<int>(c->num) : -1;
}

// The first cell of the category the stage takes (a piece may not fit a small map); false when none does.
bool firstPlaceable(StageView &v, AssetCat cat, const std::string &search, AssetCell &out) {
    AssetFilter f;
    f.cat = cat;
    f.search = search;
    for (const AssetCell &c : assetCells(f)) {
        std::string why;
        std::unique_ptr<EditCommand> cmd = makeAssetPlaceCommand(v, c, v.mapW / 2, v.mapH / 2, why);
        if (cmd != nullptr) {
            out = c;
            return true;
        }
    }
    return false;
}

} // namespace

bool runAssetsTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-assets needs a mod stage (run it on a scratch copy of training-field:lower)");
    toolsSetStage(false, false);

    // ---- the categories each mode shows ----
    const char *const expected[] = {"Materials,Game textures", "Pieces,Elements", "Characters", "", ""}; // Terrain (W16d: materials and the originals' textures, never pieces), Objects, Characters & events, Story, Test
    for (int m = 0; m < static_cast<int>(Mode::Count); m++) {
        const std::string got = catNames(assetCategoriesFor(static_cast<Mode>(m)));
        if (got != expected[m]) return fail(err, std::string("mode ") + modeName(static_cast<Mode>(m)) + " shows \"" + got + "\", expected \"" + expected[m] + "\"");
        std::printf("studio: assets: %s shows [%s]\n", modeName(static_cast<Mode>(m)), got.c_str());
        // W17: the dock is there only when the mode has something to place (never an empty or always-open panel)
        if (assetsDockShown(static_cast<Mode>(m)) != !got.empty()) return fail(err, std::string("the Assets dock is ") + (assetsDockShown(static_cast<Mode>(m)) ? "shown" : "hidden") + " in " + modeName(static_cast<Mode>(m)) + " but the mode shows [" + got + "]");
        if (assetsOffersNewPiece(static_cast<Mode>(m)) != (got.find("Pieces") != std::string::npos)) return fail(err, std::string("New piece... is offered in a mode without Pieces: ") + modeName(static_cast<Mode>(m)));
    }
    if (assetsDockShown(Mode::Story) || assetsDockShown(Mode::Test) || !assetsDockShown(Mode::Terrain) || !assetsDockShown(Mode::Objects) || !assetsDockShown(Mode::Events))
        return fail(err, "the Assets dock must be hidden in Story and Test and shown in Terrain, Objects and Characters & events");
    std::printf("studio: assets: the dock is shown in Terrain, Objects and Characters & events only (hidden in Story, Test)\n");

    // ---- the grids and the search ----
    AssetFilter pf;
    pf.cat = AssetCat::Pieces;
    const std::vector<AssetCell> allPieces = assetCells(pf);
    if (allPieces.empty() || allPieces.size() != pieceCatalogue().size()) return fail(err, "the Pieces grid has " + std::to_string(allPieces.size()) + " cells, the catalogue " + std::to_string(pieceCatalogue().size()));
    pf.search = lower(allPieces[0].title.substr(0, 4));
    const std::vector<AssetCell> some = assetCells(pf);
    if (some.empty() || some.size() > allPieces.size()) return fail(err, "searching \"" + pf.search + "\" gave " + std::to_string(some.size()) + " pieces");
    for (const AssetCell &c : some)
        if (lower(c.title).find(pf.search) == std::string::npos && lower(pieceCatalogue()[static_cast<size_t>(c.index)].id).find(pf.search) == std::string::npos)
            return fail(err, "the search \"" + pf.search + "\" kept \"" + c.title + "\"");
    pf.search = "zzzqqq";
    if (!assetCells(pf).empty()) return fail(err, "a search no piece matches still has cells");
    pf.search.clear();
    pf.group = 1;
    const size_t movement = assetCells(pf).size();
    pf.group = 3;
    const size_t props = assetCells(pf).size();
    if (movement != 0 || props == 0 || props >= allPieces.size()) return fail(err, "the Movement / Props chips do not narrow the pieces (the starter catalogue has no movement piece since W15c: only the modder's own)");
    pf.group = 0;
    pf.search = "cactus"; // the sprite set is found by name
    if (assetCells(pf).size() < 4) return fail(err, "searching \"cactus\" did not find the cactus pieces");
    pf.search.clear();
    std::printf("studio: assets: Pieces %zu cells (Movement %zu, Props %zu), search \"%s\" keeps %zu, a search with no match keeps 0\n", allPieces.size(), movement, props, lower(allPieces[0].title.substr(0, 4)).c_str(), some.size());

    AssetFilter of;
    of.cat = AssetCat::Objects;
    const std::vector<AssetCell> objects = assetCells(of);
    if (objects.empty()) return fail(err, "the Objects grid of stage 330 is empty (export the game's data first)");
    AssetFilter cf;
    cf.cat = AssetCat::Characters;
    const std::vector<AssetCell> chars = assetCells(cf);
    if (chars.empty()) return fail(err, "the Characters grid is empty (export the game's data first)");
    cf.search = lower(chars[0].title);
    const std::vector<AssetCell> oneChar = assetCells(cf);
    if (oneChar.empty() || oneChar.size() >= chars.size()) return fail(err, "searching the character \"" + cf.search + "\" gave " + std::to_string(oneChar.size()) + " of " + std::to_string(chars.size()));
    std::printf("studio: assets: Objects of stage 330 %zu cells; Characters %zu looks, search \"%s\" keeps %zu\n", objects.size(), chars.size(), cf.search.c_str(), oneChar.size());

    // ---- a drop places through the tools' own command; one undo takes it away ----
    const std::string base = fingerprint(*v);
    const int depth0 = v->history.undoDepth();
    AssetCell piece;
    if (!firstPlaceable(*v, AssetCat::Pieces, "", piece)) return fail(err, "no piece fits this stage");
    std::string why;
    if (!assetDrop(*v, piece, v->mapW / 2, v->mapH / 2, why)) return fail(err, "dropping the piece \"" + piece.title + "\": " + why);
    const std::string afterPiece = fingerprint(*v);
    if (afterPiece == base || v->history.undoDepth() != depth0 + 1) return fail(err, "the piece drop changed nothing or was not ONE edit: " + afterPiece);
    v->history.undo(*v);
    if (fingerprint(*v) != base || v->history.undoDepth() != depth0) return fail(err, "one undo did not take the piece away: " + fingerprint(*v));
    v->history.redo(*v);
    if (fingerprint(*v) != afterPiece) return fail(err, "redo did not bring the piece back");
    v->history.undo(*v);
    std::printf("studio: assets: dropped piece \"%s\" (%s) -> one edit; undo restores; redo repeats\n", piece.title.c_str(), afterPiece.c_str());

    const int objectsBefore = v->stage.objects.n; // the scratch stage already carries its decoration (W16b)
    AssetCell obj = objects[0];
    if (!assetDrop(*v, obj, v->mapW / 3, v->mapH / 3, why)) return fail(err, "dropping the object \"" + obj.title + "\": " + why);
    if (v->stage.objects.n != objectsBefore + 1 || v->history.undoDepth() != depth0 + 1) return fail(err, "the object drop did not add one object as one edit: " + fingerprint(*v));
    v->history.undo(*v);
    if (fingerprint(*v) != base) return fail(err, "one undo did not take the object away");
    std::printf("studio: assets: dropped object \"%s\" -> objects %d -> %d, one edit; undo restores\n", obj.title.c_str(), objectsBefore, objectsBefore + 1);

    const int actors0 = v->stage.actors.n;
    const CharacterLook *wantLook = nullptr;
    AssetCell who = chars[0];
    for (const AssetCell &c : chars) { // a look that is not the default one (character 69)
        const CharacterLook &l = catalogue().looks[static_cast<size_t>(c.index)];
        if (l.first >= 0 && catalogue().characters[static_cast<size_t>(l.first)].id != 69 && catalogue().characters[static_cast<size_t>(l.first)].id >= 0) {
            who = c;
            wantLook = &l;
            break;
        }
    }
    if (wantLook == nullptr) return fail(err, "no character look other than the default one");
    if (!assetDrop(*v, who, 200, 300, why)) return fail(err, "dropping the character \"" + who.title + "\": " + why);
    const int wantId = catalogue().characters[static_cast<size_t>(wantLook->first)].id;
    if (v->stage.actors.n != actors0 + 1 || v->history.undoDepth() != depth0 + 1) return fail(err, "the character drop did not add one actor as one edit: " + fingerprint(*v));
    if (actorCharacter(*v, actors0) != wantId) return fail(err, "the dropped actor has character " + std::to_string(actorCharacter(*v, actors0)) + ", expected " + std::to_string(wantId));
    v->history.undo(*v);
    if (fingerprint(*v) != base || v->history.undoDepth() != depth0) return fail(err, "ONE undo did not remove the dropped actor");
    std::printf("studio: assets: dropped character \"%s\" -> actor %d with character %d, one edit; one undo removes it\n", who.title.c_str(), actors0 + 1, wantId);

    // ---- a click chooses the asset in its tool ----
    assetChoose(piece);
    if (activeTool() != Tool::Piece || piecesToolChosenPiece() != pieceCatalogue()[static_cast<size_t>(piece.index)].id) return fail(err, "a click on a piece did not choose it in the Pieces tool");
    assetChoose(who);
    if (activeTool() != Tool::Actor || assetArmedLook() != wantLook) return fail(err, "a click on a character did not arm it in the Actor tool");
    std::printf("studio: assets: a click chooses the piece in the Pieces tool and the character in the Actor tool\n");
    toolChoose(Tool::Select);

    // ---- an original refuses every drop ----
    {
        const std::string dir = originalStageFolder("s330");
        std::string oerr;
        std::unique_ptr<StageView> orig = dir.empty() ? nullptr : openOriginalStageView("s330", dir, oerr);
        if (orig == nullptr) return fail(err, "original s330: " + (dir.empty() ? std::string("the data folder is unknown") : oerr));
        toolsSetStage(true, false);
        const std::string before = fingerprint(*orig);
        for (const AssetCell &c : {piece, obj, who}) {
            if (assetWhyNot(*orig, c.cat).empty()) return fail(err, std::string("an original has no reason against ") + assetCatName(c.cat));
            if (assetDrop(*orig, c, 200, 300, why) || why.empty()) return fail(err, std::string("an original took a drop of ") + assetCatName(c.cat));
        }
        if (fingerprint(*orig) != before || orig->history.undoDepth() != 0) return fail(err, "a refused drop changed the original");
        std::printf("studio: assets: original s330 refuses a piece, an object and a character (\"%s\")\n", why.c_str());
    }

    // ---- a patch takes only what adds: characters ----
    {
        const std::string dir = stageFolder("betamon-pack", "s330");
        std::string oerr;
        std::unique_ptr<StageView> patch = dir.empty() ? nullptr : openPatchStageView("betamon-pack", "s330", dir, oerr);
        if (patch == nullptr) return fail(err, "betamon-pack:s330: " + (dir.empty() ? std::string("not found") : oerr));
        toolsSetStage(false, true);
        if (assetWhyNot(*patch, AssetCat::Characters) != "") return fail(err, "a patch refuses characters: " + assetWhyNot(*patch, AssetCat::Characters));
        if (assetWhyNot(*patch, AssetCat::Pieces).empty()) return fail(err, "a patch takes pieces");
        if (!assetWhyNot(*patch, AssetCat::Objects).empty()) return fail(err, "a patch refuses objects: " + assetWhyNot(*patch, AssetCat::Objects));
        const std::string before = fingerprint(*patch);
        const int patchActors = patch->stage.actors.n;
        if (assetDrop(*patch, piece, 200, 300, why)) return fail(err, "a patch took a piece");
        AssetCell other = obj;
        other.stage = 331;
        if (assetDrop(*patch, other, 200, 300, why)) return fail(err, "a patch took an object of another stage's sheet");
        if (fingerprint(*patch) != before) return fail(err, "a refused drop changed the patch");
        if (obj.stage != 330 || !assetDrop(*patch, obj, 200, 300, why)) return fail(err, "a patch of s330 refused an object of its own sheet: " + why);
        patch->history.undo(*patch);
        if (fingerprint(*patch) != before) return fail(err, "a refused drop changed the patch");
        if (!assetDrop(*patch, who, 200, 300, why)) return fail(err, "a patch refused a character: " + why);
        if (patch->history.undoDepth() != 1 || patch->stage.actors.n != patchActors + 1) return fail(err, "the patch's character drop is not one added actor: " + fingerprint(*patch));
        patch->history.undo(*patch);
        if (fingerprint(*patch) != before) return fail(err, "one undo did not remove the actor the patch added");
        std::printf("studio: assets: patch s330 takes a character (one edit, undo removes it) and refuses pieces\n");
    }
    toolsSetStage(false, false);
    std::printf("studio: assets script ok\n");
    return true;
}
