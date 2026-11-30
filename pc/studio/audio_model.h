// The sounds and movies a mod can replace (World Editor W6, ADR-020): the model behind the Audio and Movies tabs of the Texts and sounds window.
//
// A mod replaces a sound effect with mods/<mod>/audio/<BANK>/vag_NNN.wav, a song with mods/<mod>/audio/<BANK>/seq_<package>_<record>.wav and a movie with
// mods/<mod>/video/<NAME>.avi (docs/modding/README.en.md 8.1d, 8.1b). The lists come from the game's own export (data/audio/<BANK>/bank.json and sequences.json,
// the 14 names of video_export.h); every check is the loader's: a WAV goes through audioModCheckWav (the code of audioModVagReplacement and the song track),
// a movie through videoModCheckAvi (the check videoModArm makes), so the Studio refuses a file with the words of the loader's "rejected:" line.
#ifndef DW3_STUDIO_AUDIO_MODEL_H
#define DW3_STUDIO_AUDIO_MODEL_H

#include <string>
#include <vector>

// ---- sounds ----

struct SoundItem {
    bool song = false;
    int vag = 0;           // a sample: its number in the bank (vag_NNN.wav)
    int pkg = 0, rec = 0;  // a song: the sequence's package and record (seq_P_RR.wav)
    std::string file;      // the name the loader reads: "vag_050.wav", "seq_0_00.wav"
    std::string title;     // "Sample 50", "Song 0/00"
    std::string detail;    // "0.05 s, plays once"
    double seconds = 0;
};

std::vector<std::string> soundBanks();                    // the folders of data/audio, by name
std::vector<SoundItem> soundItems(const std::string &bank); // the samples then the songs of a bank (empty filler tracks left out)
std::string soundModPath(const std::string &mod, const std::string &bank, const SoundItem &it);      // the mod's WAV, "" when it has none
std::string soundOriginalPath(const std::string &bank, const SoundItem &it);                          // the exported sample's WAV (a song has none: the export is MIDI), "" when missing
int soundModCount(const std::string &mod, const std::string &bank);                                   // WAVs of the bank the mod has

struct SoundCheck {
    bool ok = false;
    std::string why;      // the loader's reason when refused
    std::string summary;  // "mono, 22050 Hz, 0.02 s, with a loop"
    double seconds = 0;
    int rate = 0, channels = 0;
    bool loops = false;
};
SoundCheck soundCheck(const std::string &path, bool song);
// Checks `src`, copies it to <mod>/audio/<BANK>/<file> and checks the copy again (an earlier file of the mod is put back when anything fails). True with the summary, or false with a reason.
bool soundInstall(const std::string &mod, const std::string &bank, const SoundItem &it, const std::string &src, std::string &summary, std::string &why);
bool soundRemove(const std::string &mod, const std::string &bank, const SoundItem &it, std::string &why);

// Playing what the loader makes of the mod's file (audioModVagReplacement + the PCM output for a sample, audioModTrackStart for a song): the same code the game plays it with.
// False with a reason when nothing played (the mod is not active in the Mods list, or the machine has no audio output).
bool soundPreview(const std::string &bank, const SoundItem &it, std::string &why);
void soundPreviewStop();
bool soundPreviewActive();
void soundPreviewPump(); // every frame while it plays (the game's vsync hook does this in the game)

// ---- movies ----

struct MovieItem {
    std::string name;   // "MOVIEOPN"
    std::string detail;
};
std::vector<MovieItem> movieItems();                       // the 14 movies of the disc
std::string movieModPath(const std::string &mod, const std::string &name); // <mod>/video/<NAME>.avi (any case), "" when none
struct MovieCheck {
    bool ok = false;
    std::string why, summary; // "320x416, 15 fps, 120 frames (8.0 s), with audio"
    int width = 0, height = 0;
    double fps = 0, seconds = 0;
    long frames = 0;
    bool audio = false;
};
MovieCheck movieCheck(const std::string &path);
bool movieInstall(const std::string &mod, const std::string &name, const std::string &src, std::string &summary, std::string &why);
bool movieRemove(const std::string &mod, const std::string &name, std::string &why);

#endif
