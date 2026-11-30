// The Assets browser (W11 slice 7): a bottom panel with a thumbnail grid of everything the Studio can already place on a stage. Category chips (Pieces, Objects, Characters; in Terrain,
// W16d: Materials and Game textures, which a click arms the Texture brush with) that fit the current
// mode (modes.h), a search box, a tooltip with the name and a short help, and a drag from a cell onto the map. A drop runs the SAME command the tools run (makePlacePieceCommand, makePlaceObjectCommand,
// makePlaceItemCommand + makeSetCharacterCommand), so undo, read-only originals and patches that only add behave as they do with the Pieces and Actor tools. A click on a cell chooses it in
// the matching tool instead (Pieces / Objects: the Pieces tool; Characters: the Actor tool, which then places that look). The model (assetCells, assetDrop) has no ImGui, so the headless
// proof (--studio-test-assets) reads the same cells the panel draws.
#ifndef DW3_STUDIO_ASSET_GRID_H
#define DW3_STUDIO_ASSET_GRID_H

#include <memory>
#include <string>
#include <vector>

#include "catalogue.h"
#include "edit_history.h"
#include "modes.h"
#include "material_library.h"
#include "stage_view.h"

extern const char *const kAssetsWindow;

enum class AssetCat { Pieces, Objects, Characters, Materials, GameTextures, Count };

const char *assetCatName(AssetCat c); // English; tr() it

// The categories the mode shows, in chip order: Objects Pieces and Objects; Characters & events Characters; Terrain Materials and Game textures (the Texture brush's two sources: W16d, one place);
// Story and Test none (W17: nothing twice).
std::vector<AssetCat> assetCategoriesFor(Mode m);
// True when the mode has something to place: only then does the Assets dock exist (it is not drawn, not even empty, in the other modes).
bool assetsDockShown(Mode m);

// One cell of the grid. `index` is the catalogue index of a piece (pieceCatalogue), the index in objectVariants(stage) of an object, or the index in catalogue().looks of a character.
struct AssetCell {
    AssetCat cat = AssetCat::Pieces;
    int index = -1;
    int stage = 0; // objects: the original stage whose sheet the object uses
    bool found = false; // pieces: `index` is the index in piecesFound() ("Found in the game", W10b), not in the catalogue
    std::string group; // objects, browse-all: the place the frame comes from ("s330  Central Park"); the grid shows one header per place
    std::string title, about;
    // materials: `index` is the place in materialEntries(mod)
    std::string ref, owner, category; // "<mod or studio-materials>:<name>"; kMaterialLibrary or the mod's name; one of materialCategories()
    int size = 0, floor = -1;
    bool library = false, inMod = false; // lives in the library; the open mod holds it (a library copy, or its own)
};

// Which cells a category shows. `group` filters the pieces (0 all, 1 movement, 2 buildings, 3 props, 4 mine, 5 found in the game: grouped by place); `objectStage` is the original stage the objects come from (0: every exported stage, grouped by place; W10b). `search` is
// case-insensitive text matched against the name, the id and the category.
struct AssetFilter {
    AssetCat cat = AssetCat::Pieces;
    int group = 0;
    int objectStage = 330;
    int materialGroup = 0;  // materials: 0 all, else 1 + the index in materialCategories()
    std::string mod;        // materials: the open stage's mod (its own materials are listed with the library's)
    std::string search;
};
std::vector<AssetCell> assetCells(const AssetFilter &f);

// Why the category cannot be placed on this stage right now ("" when it can): an original only looks, a patch only adds (no pieces or objects, characters yes).
std::string assetWhyNot(const StageView &v, AssetCat cat);

// The command that places the cell with its middle at map point (mx, my): the tools' own command. Null with a reason in `why`.
std::unique_ptr<EditCommand> makeAssetPlaceCommand(StageView &v, const AssetCell &c, int mx, int my, std::string &why);
// Runs it on the stage's history (what a drop on the map does); false with a reason in `why`.
bool assetDrop(StageView &v, const AssetCell &c, int mx, int my, std::string &why);

// A click on a cell: chooses it in the matching tool (the Pieces tool for pieces and objects, the Actor tool for a character, which is then placed with that look).
void assetChoose(const AssetCell &c);
// The look the Actor tool places, set by assetChoose on a character; null for the default one.
const CharacterLook *assetArmedLook();
// A new actor at (x, y) with `look` (null: the tool's default look): ONE edit, so a single undo removes it. Null with a reason when it cannot be placed.
std::unique_ptr<EditCommand> makePlaceActorCommand(StageView &v, int x, int y, const CharacterLook *look);

// W15f: "New piece..." (the dock's button): the modes where pieces show offer it, and it opens the stage picker of the selection editor (pieces_select_ui.h).
bool assetsOffersNewPiece(Mode m);
void assetsNewPiece();
// True when the filter is Mine (pieces group 4) with no search and no piece of your own yet: the dock then says how to make one instead of showing an empty grid.
bool assetsShowsMineEmptyState(const AssetFilter &f);
// After a piece was saved: the dock shows Pieces > Mine, the piece is the highlighted one (it is also the Pieces tool's choice) and a one-line notice says what to do with it.
void assetsShowMine(const std::string &pieceId, const std::string &name);
void assetsShowCategory(AssetCat c); // the screenshots: that chip on
void assetsShowGroup(int group);   // the screenshots: Pieces with that chip on
int assetsGroup();                  // the Pieces chip that is on: 0 all, 1 movement, 2 buildings, 3 props, 4 mine
std::string assetsLastNotice();     // the dock's last one-line notice

// W16d: "New material..." (the dock's button in Materials): opens the importer on the Material kind. The new material goes to the library; after "Write" the dock selects it (the brush's source).
bool assetsOffersNewMaterial(AssetCat c);
void assetsNewMaterial(const std::string &mod);
void assetsMaterialAdded(const std::string &ref);
// Right-click on a material: delete / rename (library only) / edit floor and category. assetsMaterialDeleteMessage names the stages that use it.
std::string assetsMaterialDeleteMessage(const AssetCell &c);
bool assetsDeleteMaterial(const AssetCell &c, std::string &why);
bool assetsRenameMaterial(const AssetCell &c, const std::string &name, std::string &why);
bool assetsEditMaterial(const AssetCell &c, int floor, const std::string &category, std::string &why);
// The category chip that is on in Materials (0 all, else 1 + the index in materialCategories()).
int assetsMaterialGroup();

// W15g: delete / rename a piece of Mine (the cell's right-click menu and the Delete key). The starter pieces refuse. Placed copies stay on their stages, as records only.
// assetsDeleteMessage is the confirmation text: names the piece and says how many placed copies there are in the open stage and in the mods' other stages.
std::string assetsDeleteMessage(const std::string &pieceId, const StageView *open);
bool assetsDeletePiece(const std::string &pieceId, std::string &why);
bool assetsRenamePiece(const std::string &pieceId, const std::string &name, std::string &why);

// The panel. `view` may be null (no stage open).
void drawAssetsPanel(StageView *view);
// Inside the Map window, right after the map's canvas button: makes the canvas a drop target for the cells; `mapPos` is the cursor in map pixels.
void assetsMapDropTarget(StageView &v, float mapX, float mapY);
// Frees nothing GPU-owned (the thumbnails belong to pieces_ui, thumbs and pickers).

#endif
