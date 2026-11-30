// The headless proof of the 3D model editor (--studio-test-models, World Editor W7): the content browser lists the originals' models and the mod's, the model.json
// form reads the fixture partner's template, donor, motion map (names, copies, an object entry) and fill, Save keeps every member the form does not edit and the
// baker's lines come back after it, a bad form is refused with a reason, "New model" makes a model by reference, the baked archive is posed and drawn into
// triangles (the polygons the game keeps face the camera, the model is the height its model.json asks for, a motion plays), and the importer's command line is
// run through the Studio's process launcher. Run it on a scratch user folder with a copy of the mods (pc/test_fixtures/studio_models/model-fixture) and the exported data.
#ifndef DW3_STUDIO_SMOKE_MODELS_H
#define DW3_STUDIO_SMOKE_MODELS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: models script ok". False with a reason in err.
bool runModelsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
