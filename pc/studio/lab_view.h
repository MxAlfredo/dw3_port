// The Digimon Lab in the Studio (World Editor W34j, L234-L236): the lab picture of a form (a 32x32 PNG a mod brings, the lab draws it in its chart) and the
// chart view, the partner's "Digivolve Chart" drawn like the game's own third screen of the lab.
//
// The lab picture's requirements (decoded from the game, shim/lab_sheet.h and docs/formats.md 4.12b): the lab draws every Digimon of its chart as one 32x32
// picture in a frame of 40x46 pixels, and a partner's first form again as the big picture beside the chart. The original pictures are 8 bits with a palette of
// 256 colours each; a mod's is 4 bits (at most 16 colours, colour 0 transparent), like the partner's portrait, kept in the port's own VRAM band
// (shim/partner_art_vram.c), so it never touches the game's pages.
//
// Self-contained: the partner editor and the Digimon editor call labPictureSlot / labChartView where they want them; nothing here knows their layout.
#ifndef DW3_STUDIO_LAB_VIEW_H
#define DW3_STUDIO_LAB_VIEW_H

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// A form's lab picture as the chart will draw it.
struct LabPicture {
    enum Source { Missing, Original, Mod, Portrait } source = Missing; // Original: the game's own sheet (from the player's disc); Portrait: the partner's portrait stands in
    std::vector<uint8_t> rgba;                                          // 32x32x4 when source != Missing
};
constexpr int kLabSide = 32;

// What the loader says about a lab.png file: present, taken as it is, or refused/reduced in words.
struct LabPictureFile {
    bool present = false;
    bool ok = false;          // the game takes it (a picture with too many colours is taken too, reduced: `reducedFrom` says from how many)
    int reducedFrom = 0;
    int w = 0, h = 0;
    std::string why;          // when present && !ok: the loader's own words
};
LabPictureFile labPictureCheck(const std::string &path);

// The picture of a form reference ("dw3:digimon/<id>" from the disc's sheet when the disc is readable, "<mod>:<key>" from <mod>/digimon/<key>/lab.png); Missing for neither.
// With `mod`, an original form first takes that mod's own patch, <mod>/digimon/d<nnn>/lab.png (W35b), as the game does.
LabPicture labPictureOf(const std::string &formRef, const std::string &mod = "");
// The folder the lab picture of a form reference goes to inside `mod` ("betamon", "d004"), "" when the form cannot have one there: another mod's form, or an original the lab's chart does not draw.
std::string labFormKeyOf(const std::string &formRef, const std::string &mod);
// The first 32x32 cell of a partner's portrait PNG (the stand-in of a first form without a lab picture); Missing when the file is not a portrait.
LabPicture labPictureFromPortrait(const std::string &portraitPath);
// Forgets the cached pictures and textures (a file changed).
void labViewInvalidate();
// The disc's lab sheet: how many of its 52 frames could be decoded (0 without a disc). For the proof.
int labViewSheetFrames();

// The "Digimon Lab picture" slot of the form `formKey` (its folder name) of `mod`: the requirements in words, the current picture, how it will look in the lab's
// frame, what the loader says about the file, and the buttons that import a picture (the Art window's lab kind) or open it.
void labPictureSlot(const std::string &mod, const std::string &formKey);

// One line of forms of the chart: up to 5 form references ("" = an empty column).
struct LabViewRecipe {
    std::string forms[5];
    int needed = 0;
};
// The partner's chart as the game's third screen draws it: its title, the page n/4, four lines a page with the connectors, each form with its lab picture ("?" for
// a form with none), the big picture of the first form at the left, and arrows to turn the page. `titleOf` names a form for the tooltip. `firstForm` is the
// partner's first form; `portraitPath` its portrait (the big picture's stand-in). `chart` holds the 16 recipes in order (4 a page). With `mod` (a mod that can be
// written to) a click on a form, or on the big picture, opens the Art window's picture import for that form in the mod; "" makes the view read-only.
void labChartView(const std::string &partnerName, const std::vector<LabViewRecipe> &chart, const std::string &firstForm, const std::string &portraitPath,
                  const std::function<std::string(const std::string &)> &titleOf, const std::string &mod = "");
// The page the view shows (0..3) and a way to set it, for the proof.
int labChartViewPage();
void labChartViewSetPage(int page);

#endif
