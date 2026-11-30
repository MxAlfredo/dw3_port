// The Texts and sounds window of the World Editor (W6, ADR-020): one dialog with three tabs. "Texts" browses every line of the game's 50 text files a mod can
// override, with the original beside the mod's line in the chosen language, the control codes as chips and the check of the box (game_texts.h); "Audio" lists the
// sound effects and songs a mod can replace, checks a WAV of yours with the loader's own reader and writes it where the loader reads it, and plays what the loader
// makes of it; "Movies" does the same for the 14 movies (audio_model.h).
#ifndef DW3_STUDIO_MEDIA_UI_H
#define DW3_STUDIO_MEDIA_UI_H

#include <string>

struct StageBrowser;

enum class MediaTab { Texts = 0, Audio = 1, Movies = 2 };

// Asks for the window on `tab` for `mod` (the Mods panel's "New text...", "New sound..." and the entries' buttons). Drawn by the next drawMediaEditor.
void mediaEditorRequest(const std::string &mod, MediaTab tab);
// The Texts tab on a file ("ITMINF", any case) of a language index (0 eng, 1 fra, 2 ita, 3 ger, 4 spa) with an entry selected (-1: none); for the shots and the proof.
void mediaEditorShowText(const std::string &mod, int lang, const std::string &file, int entry);
// The Audio tab on a bank, with the sound `item` ("vag_050.wav", "seq_0_00.wav", "" for none) selected; the Movies tab.
void mediaEditorShowAudio(const std::string &mod, const std::string &bank, const std::string &item);
void mediaEditorShowMovies(const std::string &mod, const std::string &movie);
void drawMediaEditor(const StageBrowser &b); // call it every frame from a window (the Inspector)
bool mediaEditorIsOpen();

#endif
