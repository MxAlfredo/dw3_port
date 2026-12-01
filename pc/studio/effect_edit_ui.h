// W37f: the Effects tab's editor for a mod's own 2D effects: the list of the mods' effects with "New effect...", and, when one is picked, its preview and frame strip in the tab (the
// big view) and the selected frame's properties in the Inspector. The document is effect_doc.h's.
#ifndef DW3_STUDIO_EFFECT_EDIT_UI_H
#define DW3_STUDIO_EFFECT_EDIT_UI_H

#include <string>

#include "effect_doc.h"

// The section of the Effects list that holds the mods' effects (and the button that makes one). `picked` runs when the user picks one (the tab then shows the editor).
void effectEditorList();
// A mod effect is open in the tab.
bool effectEditorActive();
// The editor's body (preview, play bar, frame strip), in the space the tab's main area has.
void effectEditorMain();
// A game effect was picked: the editor lets go (it asks nothing: an unsaved effect keeps its folder, and its frames).
void effectEditorLeave();
// Opens the effect <mod>:<name>, or makes it (a folder with no frame yet). The tab shows it.
bool effectEditorOpen(const std::string &mod, const std::string &name, std::string &why);
bool effectEditorNew(const std::string &mod, const std::string &name, std::string &why);
void effectEditorSelectFrame(int i); // for the screenshots
EffectDoc &effectEditorDoc();
// Shows an effect model in the tab: "<mod>:<name>" of a mod's (removable) or "dw3:<id>" of the game's (read only).
void effectEditorShowModel(const std::string &sel);
// W38c: the "+" menu: asks for the "New effect" (or, with `model`, the "Import an effect model") dialog the panel draws next frame.
void effectEditorAskNew(bool model);
// Frees the textures (the tab closed).
void effectEditorFree();

#endif
