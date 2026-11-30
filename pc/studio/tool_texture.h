// The Texture brush tool of the Map panel (W5c): a drag paints squares of the chosen texture and the floor under them as ONE edit. The texture is chosen in the Assets dock of the
// Terrain mode (W16d, one place): "Materials" (material_library.h) and "Game textures" (the originals' squares). See texture_brush.h for what a stroke writes.
#ifndef DW3_STUDIO_TOOL_TEXTURE_H
#define DW3_STUDIO_TOOL_TEXTURE_H

#include <string>

#include "stage_view.h"
#include "tool_input.h"

// The options bar of the tool: the chosen texture (named, not a picker), the square size, "Paint floor too" and its value, the hint and the last notice.
void textureToolOptions(StageView &v);
void textureToolInput(StageView &v, const MapMouse &m);
// The ghost of the squares a click or the stroke would paint.
void textureToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m);
// --studio-shot-texture <stage>[:x,y][:map|:erase]: chooses the tool and the texture (stage, source point); ":map" and ":erase" also paint a block (and erase part of it), for the screenshot.
void textureToolShotRequest(int stage, int x, int y, bool paint, bool erase = false);
// The Assets dock's "Game textures": the stage list and the picture of the chosen stage; a click on a square chooses it and arms the brush. Fills the room it is given.
void textureToolChoosePicker(float em);
// A click on a material of the dock: it becomes the brush's source (`ref` is "<mod>:<name>", a mod's or the library's). `activate` also chooses the Texture tool. False when it cannot tile.
bool textureToolChooseMaterial(const std::string &ref, bool activate);
// The reference of the material the brush has chosen ("" for an original's square or nothing).
std::string textureToolChosenMaterial();
// With the GL context still current.
void textureToolFree();

#endif
