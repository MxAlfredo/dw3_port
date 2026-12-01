// The headless proof of the workspaces (--studio-test-workspaces, W38a): it drives the Studio's own frame loop, a step after each frame. Each workspace has its own panel set (Battle has no Scene,
// Assets, Flags, Problems or Map; Field has them), switching gives back each workspace's own saved layout (a change made in Field survives a visit to Battle), turning on a panel the layout has
// no place for docks it beside the Inspector, opening a 3D model opens Battle and the model stays open while another workspace shows, the Test and browser workspaces have their presets, and the
// workspace and its panels are in studio.ini. Prints one line per step and "studio: workspaces ok". Run it on a scratch copy of training-field:lower.
#ifndef DW3_STUDIO_SMOKE_WORKSPACES_H
#define DW3_STUDIO_SMOKE_WORKSPACES_H

#include <string>

#include "stage_browser.h"

// W38b: Battle's browser lists each kind of content with its count, opening an item opens the right document, its Inspector never shows the field's stage, and the Slots / Techniques / Model / Stage docks are Battle's own.
// Call after every rendered frame. Returns false with `err` set when a step fails; `done` is set once the last step passed.
bool workspacesTestStep(StageBrowser &browser, std::string &err, bool &done);

#endif
