// The headless proof of Materials (--studio-test-materials <mod>:<stage>, W16c, W16d, S10, S12, S13), on the blank stage the flag has just made in <mod>. W16d: two imports of the same file
// make two library materials (wood-test, wood-test-2), the library is shared by every mod, Terrain's dock lists them (Materials, with category filter and search) and the originals'
// textures, a click arms the brush, painting copies the material into the stage's mod (a clash gets a new name), rename / edit / delete with where-used; then the same stage-side
// check on a second mod's stage (runMaterialsSecondModTest). W16c: it imports a generated 32x32 tile as a
// material through the art importer (floor value 16), checks the importer's targets (a stage list with only real stages, the size rule), paints a stroke of the texture brush
// with the material (parts with "material" and a repeat, the floor value under every cell, the picture the map shows), undoes and redoes it (equal), erases one square (the
// pieces keep the material), saves, reopens and validates (0 errors). Prints one line per step and "studio: materials script ok".
#ifndef DW3_STUDIO_SMOKE_MATERIALS_H
#define DW3_STUDIO_SMOKE_MATERIALS_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runMaterialsTest(std::unique_ptr<StageView> &pv, const std::string &mod, std::string &err);
// On a blank stage of ANOTHER mod, after runMaterialsTest: the library's material is listed for this mod too, painting copies it into this mod's materials/ (same bytes), the stage
// saves, reopens and validates with 0 errors, undo takes the paint away.
bool runMaterialsSecondModTest(std::unique_ptr<StageView> &pv, const std::string &mod, std::string &err);

#endif
