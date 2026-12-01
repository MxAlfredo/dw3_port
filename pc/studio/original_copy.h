// "Copy to my mod as a base" (W27, S21): the art of one of the game's own sprites or partners copied into a mod's folder, where the loader already reads a mod's recolour or
// replacement (mods/<mod>/sprites/<name>/, mods/<mod>/partners/<key>/). Nothing is ever overwritten, and nothing of the game's data is touched.
#ifndef DW3_STUDIO_ORIGINAL_COPY_H
#define DW3_STUDIO_ORIGINAL_COPY_H

#include <string>

// data/sprites/<name>/ -> <modDir>/sprites/<name>/. False with a reason in `why` when the sprite does not exist, the mod folder is missing or the destination already exists.
bool copyOriginalSprite(const std::string &dataDir, const std::string &name, const std::string &modDir, std::string &why);

// data/partners/<name>/{portrait.png, icon.png, field/, training/} -> <modDir>/partners/<name>/. Only when the mod already has that partner's folder (a partner of the mod,
// or the art it replaces); False with a reason when it has not, when the original has none of those files, or when any destination file already exists (nothing is written then).
bool copyOriginalPartnerArt(const std::string &dataDir, const std::string &name, const std::string &modDir, std::string &why);
// W29: the same art copied into the folder of ANOTHER partner of the mod, partners/<dest>/ (a new partner that starts from the original `name`). With `onlyMissing` a file the
// folder already has is kept and skipped (never overwritten), and it is not an error: the wizard's checklist fills what is missing; `copied` counts the files written.
// Without it any existing destination file refuses the copy, as copyOriginalPartnerArt does.
bool copyOriginalPartnerArtTo(const std::string &dataDir, const std::string &name, const std::string &modDir, const std::string &dest, bool onlyMissing, int &copied, std::string &why);
// True when `modDir` has partners/<name>/ (what copyOriginalPartnerArt needs), for the button's enabled state.
bool modHasPartnerFolder(const std::string &modDir, const std::string &name);

#endif
