// The text, sound and movie documents of the World Editor (W6, ADR-020; one tab per item since W38e). A text document edits one of the 50 text files a mod can
// override: every line with the original beside the mod's in the chosen language, the control codes as chips and the check of the box (game_texts.h). A sound
// document replaces one sound effect or song of a bank: it checks a WAV of yours with the loader's own reader, writes it where the loader reads it, and plays what
// the loader makes of it; a movie document does the same for one of the 14 movies (audio_model.h). Opening what is already open brings its tab forward; "New text",
// "New sound" and "New movie" open a picker (the list of files, sounds or movies) that hands over to the item's document and closes.
#ifndef DW3_STUDIO_MEDIA_UI_H
#define DW3_STUDIO_MEDIA_UI_H

#include <string>
#include <vector>

struct StageBrowser;

enum class MediaTab { Texts = 0, Audio = 1, Movies = 2 };

// Asks for the picker of `tab` for `mod` (the "+" menu's New text, New sound and New movie). Drawn by the next drawMediaEditor.
void mediaEditorRequest(const std::string &mod, MediaTab tab);
// The Texts tab on a file ("ITMINF", any case) of a language index (0 eng, 1 fra, 2 ita, 3 ger, 4 spa) with an entry selected (-1: none); for the shots and the proof.
void mediaEditorShowText(const std::string &mod, int lang, const std::string &file, int entry);
// The Audio tab on a bank, with the sound `item` ("vag_050.wav", "seq_0_00.wav", "" for none) selected; the Movies tab.
void mediaEditorShowAudio(const std::string &mod, const std::string &bank, const std::string &item);
void mediaEditorShowMovies(const std::string &mod, const std::string &movie);
// The document ids (documents.h) of a text file, a sound ("" item: the bank's picker) and a movie of `mod`, and of every media document that is open: for the proof.
std::string mediaEditorTextId(const std::string &mod, const std::string &file);
std::string mediaEditorSoundId(const std::string &mod, const std::string &bank, const std::string &item);
std::string mediaEditorMovieId(const std::string &mod, const std::string &movie);
std::vector<std::string> mediaEditorOpenIds();
// Every open media document (tabs of Data and Media); call it once a frame from the main loop.
void drawMediaEditor(const StageBrowser &b);
bool mediaEditorIsOpen();

#endif
