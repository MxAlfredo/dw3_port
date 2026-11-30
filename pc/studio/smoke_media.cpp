// The headless proofs of W6; see smoke_media.h.
#include "smoke_media.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "audio_model.h"
#include "content_index.h"
#include "game_texts.h"
#include "i18n.h"
#include "media_ui.h"
#include "records_model.h"

extern "C" {
#include "../shim/audio_mod.h"
#include "../shim/avi_write.h"
#include "../shim/jpeg_write.h"
#include "../shim/video_mod.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

std::string slurp(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct EnglishScope {
    StudioLang before = i18nLanguage();
    EnglishScope() { i18nSetLanguage(StudioLang::English); }
    ~EnglishScope() { i18nSetLanguage(before); }
};

// The first entry of the file that has a text (an index with words in it).
int firstWithWords(const GameTexts &d, int from = 0) {
    for (int i = from; i < d.count(); i++)
        if (d.at(i).original.size() > 8) return i;
    return -1;
}

std::string words(int n, const char *w) {
    std::string s;
    for (int i = 0; i < n; i++) s += std::string(i ? " " : "") + w;
    return s;
}

// A 16-bit PCM WAV the test makes (a sine; not game audio).
std::string wavFile(int rate, int channels, int bits, int frames) {
    const int bytes = frames * channels * (bits / 8);
    std::string out;
    auto u32 = [&](unsigned v) { for (int i = 0; i < 4; i++) out += static_cast<char>((v >> (8 * i)) & 255); };
    auto u16 = [&](unsigned v) { for (int i = 0; i < 2; i++) out += static_cast<char>((v >> (8 * i)) & 255); };
    out += "RIFF";
    u32(36 + bytes);
    out += "WAVEfmt ";
    u32(16);
    u16(1);
    u16(channels);
    u32(rate);
    u32(rate * channels * bits / 8);
    u16(channels * bits / 8);
    u16(bits);
    out += "data";
    u32(bytes);
    for (int i = 0; i < frames; i++)
        for (int c = 0; c < channels; c++) {
            const int v = static_cast<int>(12000 * std::sin(i * 0.1));
            if (bits == 16) u16(static_cast<unsigned>(v) & 0xFFFF);
            else out += static_cast<char>(128 + v / 256);
        }
    return out;
}

void writeBytes(const std::string &path, const std::string &data) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << data;
}

// A 4-frame MJPEG AVI of 64x48 with 16-bit stereo sound the test makes.
bool makeAvi(const std::string &path) {
    AviParams p;
    std::memset(&p, 0, sizeof p);
    p.width = 64;
    p.height = 48;
    p.fps = 15;
    p.channels = 2;
    p.sampleRate = 22050;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    AviWriter *w = aviOpen(path.c_str(), &p);
    if (w == nullptr) return false;
    std::vector<uint8_t> rgb(64 * 48 * 3), jpg(jpegMaxSize(64, 48));
    std::vector<int16_t> pcm(1470 * 2);
    for (int k = 0; k < 4; k++) {
        for (size_t i = 0; i < rgb.size(); i++) rgb[i] = static_cast<uint8_t>((i * 3 + k * 40) & 255);
        const size_t len = jpegEncodeRgb24(rgb.data(), 64, 48, 85, jpg.data(), jpg.size());
        for (size_t i = 0; i < pcm.size(); i++) pcm[i] = static_cast<int16_t>(6000 * std::sin(static_cast<double>(i) * 0.05));
        if (aviAddAudio(w, pcm.data(), 1470) != 0 || aviAddVideo(w, jpg.data(), len) != 0) {
            aviAbort(w);
            return false;
        }
    }
    return aviClose(w) == 0;
}

std::string gValidateDir, gValidateName;
void runValidate() {
    audioModValidate(gValidateDir.c_str(), gValidateName.c_str());
    videoModValidate(gValidateDir.c_str(), gValidateName.c_str());
}

} // namespace

bool runTextsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const EnglishScope english;
    (void)b;
    rescan();
    const std::string mod = "training-field";
    const std::string dir = recordModDir(mod);
    if (dir.empty()) return fail(err, "the scratch folder has no training-field mod");
    std::error_code ec;
    fs::remove_all(fs::path(dir) / "text", ec);
    if (gameTextFiles() != 50 || gameTextBase(14) != "ITMINF" || gameTextFileOf("itminf") != 14 || gameTextFileOf("nofile") != -1) return fail(err, "the 50 files are not the loader's");
    if (gameTextRel(4, 14) != "text/spa/ssitminf.json" || gameTextRel(0, 14) != "text/eng/esitminf.json") return fail(err, "the file names are not the game's: " + gameTextRel(4, 14));
    if (kGameTextLangs != 5 || std::string(gameTextLangCode(4)) != "spa") return fail(err, "the mod languages are not the loader's five");

    // 1. the chips of a line with every kind of code
    {
        const std::vector<TextChip> c = textChips("{hablante}Someone{hablante}Hi\n{pagina}Bye{fin} {0202}");
        std::string shape;
        for (const TextChip &x : c) shape += x.code ? "[" + x.text + "]" : x.text;
        if (shape != "[speaker]Someone[speaker]Hi[\\n][page]Bye[end] [{0202}]") return fail(err, "the chips of a line read: " + shape);
        for (const TextChip &x : c)
            if (x.code && x.tip.empty()) return fail(err, "a chip has no explanation");
        std::printf("texts: chips: %s\n", shape.c_str());
    }

    // 2. a file of the export: its lines, in the chosen language, and the mod's changes written and read back
    GameTexts d;
    std::string why;
    if (!d.open(mod, 0, 14, why)) return fail(err, "open ITMINF: " + why);
    if (d.count() < 100 || firstWithWords(d) < 0) return fail(err, "ITMINF has no lines");
    const int a = firstWithWords(d), c2 = firstWithWords(d, a + 1);
    const std::string untouched = d.at(c2).original;
    if (d.overrides() != 0 || d.changed()) return fail(err, "a mod with no file shows changes");
    d.set(a, "A synthetic line for the proof.");
    if (!d.changed() || d.overrides() != 1 || !d.at(a).has) return fail(err, "setting a line did not mark it");
    d.set(a, d.at(a).original); // equal to the original: no change
    if (d.overrides() != 0) return fail(err, "a line equal to the original still counts as the mod's");
    d.set(a, "A synthetic line for the proof.");
    if (!d.save(why)) return fail(err, "save: " + why);
    const std::string file = dir + "/text/eng/esitminf.json";
    const std::string written = slurp(file);
    if (written.empty() || !contains(written, "\"overlay-v1\"") || !contains(written, "A synthetic line for the proof.")) return fail(err, "the saved file is not an overlay-v1 with the line: " + written.substr(0, 200));
    if (contains(written, untouched) || written.size() > 600) return fail(err, "the saved file holds more than the changed line (" + std::to_string(written.size()) + " bytes)");
    if (!d.verified() || !d.problems().empty()) return fail(err, "the loader's reader had problems with a good file: " + (d.problems().empty() ? std::string("not verified") : d.problems()[0]));
    GameTexts again;
    if (!again.open(mod, 0, 14, why) || again.overrides() != 1 || !again.at(a).has || again.at(a).mod != "A synthetic line for the proof." || again.at(c2).has) return fail(err, "the saved line did not come back as written");
    std::printf("texts: ITMINF %d lines, 1 written as overlay-v1 (%zu bytes, no other line), read back through tcJsonParse + tcEncode with no problems\n", d.count(), written.size());

    // 3. the box check, by kind: ITMINF is a one-line box of 280 px (layout.json)
    {
        d.set(a, "Short.");
        TextFit f = d.fit(a);
        if (!f.measured) return fail(err, "the text layer's measures are not available: " + f.note);
        if (f.kind != TextFit::OneLine || f.budget != 280 || !f.ok || f.px <= 0) return fail(err, "a short description is not a good fit of a 280 px box: kind " + std::to_string(f.kind) + " budget " + std::to_string(f.budget) + " " + f.note);
        d.set(a, words(40, "wordy"));
        f = d.fit(a);
        if (f.ok || f.px <= 280 || !contains(f.note, "Too wide")) return fail(err, "a long description fits the one-line box: " + f.note);
        std::printf("texts: ITMINF one-line box %d px: \"%s\"\n", f.budget, f.note.c_str());
    }
    // a box the layout does not describe is measured for information
    {
        GameTexts sys;
        if (!sys.open(mod, 0, gameTextFileOf("SYSTEM"), why)) return fail(err, "open SYSTEM: " + why);
        const int i = firstWithWords(sys);
        const TextFit f = sys.fit(i < 0 ? 0 : i);
        if (f.kind != TextFit::Info || !f.ok || !contains(f.note, "not proven")) return fail(err, "SYSTEM has no known box but the check says: " + f.note);
        std::printf("texts: SYSTEM: \"%s\"\n", f.note.c_str());
    }
    // the talk boxes: the game wraps; a word wider than the box cannot be wrapped
    {
        GameTexts talk;
        if (!talk.open(mod, 0, gameTextFileOf("TALK00"), why)) return fail(err, "open TALK00: " + why);
        int tight = -1, wide = -1;
        for (int i = 0; i < talk.count() && (tight < 0 || wide < 0); i++) {
            if (talk.at(i).original.size() < 6) continue;
            const TextFit f = talk.fit(i);
            if (f.kind == TextFit::TalkBox && tight < 0) tight = i;
            if (f.kind == TextFit::MessageBox && wide < 0) wide = i;
        }
        if (tight < 0) return fail(err, "TALK00 has no line of the talk box kind");
        if (talk.fit(tight).budget != 139) return fail(err, "the talk box is not 139 px");
        talk.set(tight, words(30, "hello"));
        TextFit f = talk.fit(tight);
        if (!f.ok || !contains(f.note, "wraps")) return fail(err, "a long talk line the game can wrap says: " + f.note);
        talk.set(tight, std::string(60, 'W'));
        f = talk.fit(tight);
        if (f.ok || !contains(f.note, "word is wider")) return fail(err, "a word wider than the box says: " + f.note);
        std::printf("texts: TALK00 talk box %d px: \"%s\"; %s\n", talk.fit(tight).budget, talk.fit(tight).note.c_str(), wide >= 0 ? "a message-box line found too" : "no message-box line in the first file");
    }

    // 4. a character the game cannot write: the loader's encoder says so, on the fit and after the file is written
    {
        d.set(a, "\xE4\xB8\xAD");
        if (d.fit(a).ok || !contains(d.fit(a).note, "U+4E2D")) return fail(err, "an unencodable character passes the fit: " + d.fit(a).note);
        if (!d.save(why)) return fail(err, "save of the bad character: " + why);
        if (d.verified() || d.problems().empty() || !contains(d.problems()[0], "U+4E2D")) return fail(err, "the read-back did not refuse the character");
        std::printf("texts: unencodable character -> \"%s\"\n", d.problems()[0].c_str());
    }

    // 5. a whole text-v1 file written by hand counts only the lines that differ; a file of another language; revert and an empty save remove the file
    {
        std::string orig = slurp(gameTextOriginalPath(0, 14));
        const size_t at = orig.find("\"text\":", orig.find("\"index\": 3"));
        if (at == std::string::npos) return fail(err, "cannot build the whole-file fixture");
        const size_t q = orig.find('"', at + 7);
        orig.insert(q + 1, "Edited by hand. ");
        writeBytes(file, orig);
        GameTexts whole;
        if (!whole.open(mod, 0, 14, why) || whole.overrides() != 1) return fail(err, "a text-v1 file that changes one line counts " + std::to_string(whole.overrides()) + " lines: " + why);
        whole.revert(a);
        if (!whole.save(why) || slurp(file).find("Edited by hand.") == std::string::npos || slurp(file).find("overlay-v1") == std::string::npos) return fail(err, "saving over a whole file did not leave an overlay: " + why);
        GameTexts es;
        if (!es.open(mod, 4, 14, why)) return fail(err, "open ITMINF in spa: " + why);
        if (es.overrides() != 0) return fail(err, "the Spanish file has the English lines");
        const int e = firstWithWords(es);
        es.set(e, "Una linea de prueba.");
        if (!es.save(why) || !fs::exists(dir + "/text/spa/ssitminf.json")) return fail(err, "the Spanish file was not written as text/spa/ssitminf.json: " + why);
        es.revert(e);
        if (!es.save(why) || fs::exists(dir + "/text/spa/ssitminf.json")) return fail(err, "an empty save did not remove the file");
        std::printf("texts: whole file -> overlay (1 line kept), spa file written as text/spa/ssitminf.json and removed when empty\n");
    }

    // 6. the search finds by words of the original or of the mod's line
    {
        GameTexts s;
        if (!s.open(mod, 0, 14, why)) return fail(err, why);
        const int e = firstWithWords(s);
        std::string w = s.at(e).original.substr(0, 4);
        if (!s.matches(e, w) || s.matches(e, "zzzzqqqq") || !s.matches(e, "")) return fail(err, "the search did not match as words");
        std::printf("texts: search ok\n");
    }
    // 7. the browser
    if (!contentNewReason(ContentType::Text).empty() || !contentNewReason(ContentType::Audio).empty()) return fail(err, "New text / New audio are still off: " + contentNewReason(ContentType::Text));
    fs::remove_all(fs::path(dir) / "text", ec);
    std::printf("studio: texts script ok\n");
    return true;
}

bool runAudioTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const EnglishScope english;
    (void)b;
    rescan();
    const std::string mod = "training-field";
    const std::string dir = recordModDir(mod);
    if (dir.empty()) return fail(err, "the scratch folder has no training-field mod");
    std::error_code ec;
    fs::remove_all(fs::path(dir) / "audio", ec);
    fs::remove_all(fs::path(dir) / "video", ec);
    const std::string tmp = dir + "/../w6-audio-proof";
    fs::create_directories(tmp, ec);

    // 1. the lists come from the export
    const std::vector<std::string> banks = soundBanks();
    if (banks.size() < 10) return fail(err, "the export has " + std::to_string(banks.size()) + " sound banks");
    const std::vector<SoundItem> common = soundItems("COMMON"), title = soundItems("TTLBGM");
    int samples = 0, songs = 0;
    for (const SoundItem &i : common) (i.song ? songs : samples)++;
    if (samples < 50) return fail(err, "COMMON lists " + std::to_string(samples) + " samples");
    int tsongs = 0;
    for (const SoundItem &i : title) tsongs += i.song ? 1 : 0;
    if (tsongs < 1 || tsongs > 10) return fail(err, "TTLBGM lists " + std::to_string(tsongs) + " songs (the empty filler records are not listed)");
    std::printf("audio: %zu banks; COMMON %d samples %d songs; TTLBGM %d song(s) (first: %s, %s)\n", banks.size(), samples, songs, tsongs, title.back().title.c_str(), title.back().detail.c_str());

    // 2. a sample of the test's own: checked, written, read back
    const SoundItem *vag = nullptr;
    for (const SoundItem &i : common)
        if (!i.song && i.vag == 1) vag = &i;
    if (vag == nullptr) return fail(err, "COMMON has no sample 1");
    writeBytes(tmp + "/good.wav", wavFile(22050, 1, 16, 2205));
    SoundCheck ck = soundCheck(tmp + "/good.wav", false);
    if (!ck.ok || ck.rate != 22050 || ck.channels != 1 || !contains(ck.summary, "mono, 22050 Hz, 0.10 s")) return fail(err, "a good WAV was not accepted as such: " + ck.why + " / " + ck.summary);
    std::string summary, why;
    if (!soundInstall(mod, "COMMON", *vag, tmp + "/good.wav", summary, why)) return fail(err, "install: " + why);
    const std::string placed = soundModPath(mod, "COMMON", *vag);
    if (placed.empty() || !contains(placed, "/audio/COMMON/vag_001.wav") || slurp(placed) != slurp(tmp + "/good.wav")) return fail(err, "the sample was not written where the loader reads it: " + placed);
    std::printf("audio: sample 1 written to %s (%s)\n", "<mod>/audio/COMMON/vag_001.wav", summary.c_str());

    // 3. the loader's refusals, with its words; the file that was there stays
    {
        const std::string before = slurp(placed);
        writeBytes(tmp + "/eight.wav", wavFile(22050, 1, 8, 2205));
        writeBytes(tmp + "/rate.wav", wavFile(500, 1, 16, 2205));
        writeBytes(tmp + "/text.wav", "this is not a wave file at all");
        const struct { const char *file, *want; } bad[] = {{"eight.wav", "not 16-bit PCM"}, {"rate.wav", "out of range"}, {"text.wav", "not a WAV file"}};
        for (const auto &x : bad) {
            if (soundInstall(mod, "COMMON", *vag, tmp + "/" + x.file, summary, why) || !contains(why, x.want)) return fail(err, std::string(x.file) + " said: " + why);
            if (slurp(placed) != before) return fail(err, std::string("a refused ") + x.file + " changed the file that was there");
            std::printf("audio: %s refused: \"%s\"\n", x.file, why.c_str());
        }
    }
    // a song: the name the loader reads for the record, a stereo file at another rate
    {
        const SoundItem &song = title.back();
        writeBytes(tmp + "/song.wav", wavFile(44100, 2, 16, 44100));
        if (!soundInstall(mod, "TTLBGM", song, tmp + "/song.wav", summary, why)) return fail(err, "install song: " + why);
        if (!contains(soundModPath(mod, "TTLBGM", song), "/audio/TTLBGM/" + song.file) || !contains(summary, "stereo, 44100 Hz, 1.00 s")) return fail(err, "the song was not written as the loader names it: " + summary);
        std::printf("audio: song %s written as %s (%s)\n", song.title.c_str(), song.file.c_str(), summary.c_str());
        if (soundModCount(mod, "TTLBGM") != 1 || soundModCount(mod, "COMMON") != 1) return fail(err, "the bank counts of the mod are wrong");
    }
    // the whole mod through the loaders as --validate-mod runs them: nothing is rejected
    {
        gValidateDir = dir;
        gValidateName = mod;
        const std::string log = recordCaptureStderr(runValidate);
        if (contains(log, "rejected")) return fail(err, "--validate-mod's loaders reject the written files: " + log);
        std::printf("audio: the loaders' own validation of the mod: no refusal%s\n", log.empty() ? "" : (" (" + log.substr(0, 120) + ")").c_str());
    }
    // 4. playing what the loader makes of the file (or the reason it could not)
    {
        const bool ok = soundPreview("COMMON", *vag, why);
        std::printf("audio: preview of sample 1: %s\n", ok ? "playing" : why.c_str());
        soundPreviewStop();
        if (ok && soundPreviewActive()) return fail(err, "the preview did not stop");
    }
    {
        const SoundItem &song = title.back();
        const bool ok = soundPreview("TTLBGM", song, why);
        std::printf("audio: preview of %s: %s\n", song.title.c_str(), ok ? "playing" : why.c_str());
        for (int i = 0; ok && i < 3; i++) soundPreviewPump();
        soundPreviewStop();
        if (soundPreviewActive()) return fail(err, "the song preview did not stop");
    }
    // remove
    {
        if (!soundRemove(mod, "COMMON", *vag, why) || !soundModPath(mod, "COMMON", *vag).empty()) return fail(err, "remove: " + why);
    }

    // 5. a movie of the test's own
    {
        const std::vector<MovieItem> movies = movieItems();
        if (movies.size() != 14 || movies.front().name != "MOVIED01" || movies.back().name != "MOVIEOPN") return fail(err, "the movie list is not the disc's 14");
        if (!makeAvi(tmp + "/ok.avi")) return fail(err, "could not make the test's AVI");
        writeBytes(tmp + "/bad.avi", "this is not an avi file at all, not even a riff");
        MovieCheck m = movieCheck(tmp + "/ok.avi");
        if (!m.ok || m.frames != 4 || !m.audio || m.width != 64 || !contains(m.summary, "64x48, 15.0 fps, 4 frames")) return fail(err, "a good AVI was not read as such: " + m.why + " / " + m.summary);
        if (!movieInstall(mod, "MOVIEOPN", tmp + "/ok.avi", summary, why) || !contains(movieModPath(mod, "MOVIEOPN"), "/video/MOVIEOPN.avi")) return fail(err, "install movie: " + why);
        const std::string before = slurp(movieModPath(mod, "MOVIEOPN"));
        if (movieInstall(mod, "MOVIEOPN", tmp + "/bad.avi", summary, why) || !contains(why, "not an AVI") || slurp(movieModPath(mod, "MOVIEOPN")) != before) return fail(err, "a bad AVI said: " + why);
        std::printf("audio: movie written to <mod>/video/MOVIEOPN.avi (%s); a bad AVI refused: \"%s\"\n", m.summary.c_str(), why.c_str());
        gValidateDir = dir;
        const std::string log = recordCaptureStderr(runValidate);
        if (contains(log, "rejected")) return fail(err, "the loaders reject the movie: " + log);
        if (!movieRemove(mod, "MOVIEOPN", why) || !movieModPath(mod, "MOVIEOPN").empty()) return fail(err, "remove movie: " + why);
    }
    fs::remove_all(fs::path(dir) / "audio", ec);
    fs::remove_all(fs::path(dir) / "video", ec);
    std::printf("studio: audio script ok\n");
    return true;
}
