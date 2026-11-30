// The sounds and movies a mod can replace; see audio_model.h.
#include "audio_model.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "i18n.h"
#include "records_model.h"

extern "C" {
#include "../core/json.h"
#include "../shim/audio_mod.h"
#include "../shim/video_export.h"
#include "../shim/video_mod.h"
void sndInit(void); // snd_internal.h: opens the audio device (the song tracks do it themselves; the PCM voices of a sample need it first)
}

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string readAll(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string audioDir() { return (fs::path(recordDataDir()) / "audio").string(); }

// The file of `dir` whose name equals `want` without regard to case ("" when none).
std::string findNoCase(const fs::path &dir, const std::string &want) {
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(dir, ec))
        if (lower(e.path().filename().string()) == lower(want)) return e.path().string();
    return "";
}

std::string seconds(double s) {
    char buf[32];
    std::snprintf(buf, sizeof buf, s < 10 ? "%.2f" : "%.1f", s);
    return buf;
}

bool copyFile(const std::string &from, const std::string &to, std::string &why) {
    std::error_code ec;
    fs::create_directories(fs::path(to).parent_path(), ec);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        why = trf("could not write %s", to.c_str());
        return false;
    }
    return true;
}

} // namespace

// ---- sounds ----

std::vector<std::string> soundBanks() {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(audioDir(), ec))
        if (e.is_directory(ec)) out.push_back(e.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<SoundItem> soundItems(const std::string &bank) {
    std::vector<SoundItem> out;
    const fs::path dir = fs::path(audioDir()) / bank;
    ExtJson root = ExtJson();
    std::string text = readAll(dir / "bank.json");
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) == 0) {
        const ExtJson *list = extJsonGet(&root, "samples");
        for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
            const ExtJson *vag = extJsonGet(&list->v[i], "vag"), *frames = extJsonGet(&list->v[i], "frames"), *end = extJsonGet(&list->v[i], "end");
            if (vag == nullptr || vag->t != 0 || frames == nullptr || frames->t != 0 || frames->num <= 0) continue; // a sample of size 0 has no file
            SoundItem it;
            it.vag = static_cast<int>(vag->num);
            char name[32];
            std::snprintf(name, sizeof name, "vag_%03d.wav", it.vag);
            it.file = name;
            it.title = trf("Sample %d", it.vag);
            it.seconds = frames->num / 44100.0;
            it.detail = trf("%s s", seconds(it.seconds).c_str()) + ", " + (end != nullptr && end->t == 1 && end->str != nullptr && std::strcmp(end->str, "loop") == 0 ? tr("loops") : tr("plays once"));
            out.push_back(it);
        }
        extJsonFree(&root);
    }
    text = readAll(dir / "sequences.json");
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) == 0) {
        const ExtJson *list = extJsonGet(&root, "sequences");
        for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
            const ExtJson *pkg = extJsonGet(&list->v[i], "package"), *rec = extJsonGet(&list->v[i], "record"), *events = extJsonGet(&list->v[i], "events"),
                          *len = extJsonGet(&list->v[i], "length_seconds"), *loop = extJsonGet(&list->v[i], "loop");
            if (pkg == nullptr || rec == nullptr || pkg->t != 0 || rec->t != 0) continue;
            if (events != nullptr && events->t == 0 && events->num <= 10) continue; // the empty filler records the game numbers but never plays (README 8.1c)
            SoundItem it;
            it.song = true;
            it.pkg = static_cast<int>(pkg->num);
            it.rec = static_cast<int>(rec->num);
            char name[40], title[40];
            std::snprintf(name, sizeof name, "seq_%d_%02d.wav", it.pkg, it.rec);
            std::snprintf(title, sizeof title, "%d/%02d", it.pkg, it.rec);
            it.file = name;
            it.title = trf("Song %s", title);
            it.seconds = len != nullptr && len->t == 0 ? len->num : 0;
            it.detail = trf("%s s", seconds(it.seconds).c_str()) + ", " + (loop != nullptr && loop->t == 2 ? tr("loops") : tr("plays once"));
            out.push_back(it);
        }
        extJsonFree(&root);
    }
    return out;
}

std::string soundModPath(const std::string &mod, const std::string &bank, const SoundItem &it) {
    const std::string dir = mod.empty() ? "" : recordModDir(mod);
    if (dir.empty()) return "";
    const fs::path bankDir = fs::path(dir) / "audio" / bank;
    std::error_code ec;
    if (!fs::is_directory(bankDir, ec)) return "";
    std::string p = findNoCase(bankDir, it.file);
    if (p.empty() && it.song) { // the record may be written without its zero: seq_0_2.wav
        char alt[40];
        std::snprintf(alt, sizeof alt, "seq_%d_%d.wav", it.pkg, it.rec);
        p = findNoCase(bankDir, alt);
    }
    return p;
}

std::string soundOriginalPath(const std::string &bank, const SoundItem &it) {
    if (it.song) return "";
    const std::string p = (fs::path(audioDir()) / bank / it.file).string();
    std::error_code ec;
    return fs::exists(p, ec) ? p : "";
}

int soundModCount(const std::string &mod, const std::string &bank) {
    const std::string dir = mod.empty() ? "" : recordModDir(mod);
    int n = 0;
    std::error_code ec;
    if (dir.empty()) return 0;
    for (const auto &e : fs::directory_iterator(fs::path(dir) / "audio" / bank, ec)) {
        const std::string name = lower(e.path().filename().string());
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".wav") == 0) n++;
    }
    return n;
}

SoundCheck soundCheck(const std::string &path, bool song) {
    SoundCheck c;
    AudioModWavCheck w;
    char why[240];
    if (!audioModCheckWav(path.c_str(), song ? 1 : 0, &w, why, sizeof why)) {
        c.why = why;
        return c;
    }
    c.ok = true;
    c.rate = w.rate;
    c.channels = w.channels;
    c.seconds = w.seconds;
    c.loops = w.hasLoop != 0;
    c.summary = std::string(w.channels == 2 ? tr("stereo") : tr("mono")) + ", " + trf("%d Hz", w.rate) + ", " + trf("%s s", seconds(w.seconds).c_str()) + ", " + (w.hasLoop ? tr("with a loop") : tr("no loop"));
    return c;
}

bool soundInstall(const std::string &mod, const std::string &bank, const SoundItem &it, const std::string &src, std::string &summary, std::string &why) {
    const std::string dir = mod.empty() ? "" : recordModDir(mod);
    if (dir.empty()) {
        why = tr("Select a mod in the Mods panel first: the sound is written into it.");
        return false;
    }
    const SoundCheck pre = soundCheck(src, it.song);
    if (!pre.ok) {
        why = pre.why;
        return false;
    }
    const std::string had = soundModPath(mod, bank, it);
    const std::string target = had.empty() ? (fs::path(dir) / "audio" / bank / it.file).string() : had;
    std::string backup;
    std::error_code ec;
    if (!had.empty()) { // keep the file that was there until the copy is checked
        backup = target + ".w6backup";
        fs::copy_file(target, backup, fs::copy_options::overwrite_existing, ec);
    }
    auto restore = [&]() {
        if (!backup.empty()) {
            fs::rename(backup, target, ec);
        } else {
            fs::remove(target, ec);
        }
    };
    if (!copyFile(src, target, why)) {
        restore();
        return false;
    }
    const SoundCheck post = soundCheck(target, it.song); // read the copy as the loader does
    if (!post.ok) {
        why = post.why;
        restore();
        return false;
    }
    if (!backup.empty()) fs::remove(backup, ec);
    summary = post.summary;
    return true;
}

bool soundRemove(const std::string &mod, const std::string &bank, const SoundItem &it, std::string &why) {
    const std::string p = soundModPath(mod, bank, it);
    if (p.empty()) return true;
    std::error_code ec;
    fs::remove(p, ec);
    if (ec) {
        why = trf("could not remove %s", p.c_str());
        return false;
    }
    const std::string side = p.substr(0, p.size() - 4) + ".json"; // the loop sidecar of a song goes with it
    if (it.song) fs::remove(side, ec);
    return true;
}

namespace {
int gTrack = 0;     // the song's track
int gVoice = -1;    // the sample's PCM voice
int gBuf = 0;
constexpr int kPreviewVoice = 23;
} // namespace

void soundPreviewStop() {
    if (gTrack > 0) audioModTrackStop(gTrack);
    gTrack = 0;
    if (gVoice >= 0) audioModPcmStop(gVoice);
    if (gBuf > 0) audioModPcmRelease(gBuf);
    gVoice = -1;
    gBuf = 0;
}

bool soundPreview(const std::string &bank, const SoundItem &it, std::string &why) {
    soundPreviewStop();
    static bool started = false;
    if (!started) { // the game sets the module up at boot; the Studio does it once, with no bank of its own
        static const AudioModIo io = {[](void *, int, char *, int) { return 0; }, nullptr};
        audioModSetup(&io);
        started = true;
    }
    if (it.song) {
        gTrack = audioModTrackStart(bank.c_str(), it.pkg, it.rec, 0, 1, 1000);
        if (gTrack <= 0) {
            gTrack = 0;
            why = tr("Nothing played: the mod is not active in the Mods list, or this machine has no audio output.");
            return false;
        }
        return true;
    }
    sndInit();
    AudioModVag v;
    std::memset(&v, 0, sizeof v);
    if (!audioModVagReplacement(bank.c_str(), it.vag, &v)) {
        why = tr("Nothing played: the mod is not active in the Mods list, or the loader refused the file.");
        return false;
    }
    gBuf = audioModPcmBuffer(v.adpcm, v.size, v.loops);
    std::free(v.adpcm);
    if (gBuf <= 0) {
        gBuf = 0;
        why = tr("Nothing played: this machine has no audio output.");
        return false;
    }
    audioModPcmPlay(kPreviewVoice, gBuf, 0, 0x1000, 0x3fff, 0x3fff);
    gVoice = kPreviewVoice;
    return true;
}

bool soundPreviewActive() {
    if (gTrack > 0) return audioModTrackActive(gTrack) != 0;
    if (gVoice >= 0) return audioModPcmActive(gVoice) != 0;
    return false;
}

void soundPreviewPump() {
    if (gTrack > 0) {
        audioModPump();
        if (!audioModTrackActive(gTrack)) gTrack = 0;
    }
}

// ---- movies ----

std::vector<MovieItem> movieItems() {
    std::vector<MovieItem> out;
    for (int i = 0; i < videoExportCount(); i++) {
        MovieItem m;
        m.name = videoExportName(i);
        std::error_code ec;
        const fs::path p = fs::path(recordDataDir()) / "video" / (m.name + ".avi");
        m.detail = fs::exists(p, ec) ? tr("exported") : tr("not exported");
        out.push_back(m);
    }
    return out;
}

std::string movieModPath(const std::string &mod, const std::string &name) {
    const std::string dir = mod.empty() ? "" : recordModDir(mod);
    if (dir.empty()) return "";
    std::error_code ec;
    if (!fs::is_directory(fs::path(dir) / "video", ec)) return "";
    return findNoCase(fs::path(dir) / "video", name + ".avi");
}

MovieCheck movieCheck(const std::string &path) {
    MovieCheck c;
    VideoModCheck v;
    char why[240];
    if (!videoModCheckAvi(path.c_str(), &v, why, sizeof why)) {
        c.why = why;
        return c;
    }
    c.ok = true;
    c.width = v.width;
    c.height = v.height;
    c.frames = v.frames;
    c.audio = v.hasAudio != 0;
    c.fps = v.scale > 0 ? static_cast<double>(v.rate) / static_cast<double>(v.scale) : 0;
    c.seconds = v.seconds;
    char fps[32];
    std::snprintf(fps, sizeof fps, "%.1f", c.fps);
    c.summary = trf("%dx%d", c.width, c.height) + ", " + trf("%s fps", fps) + ", " + trf("%ld frames", c.frames) + " (" + trf("%s s", seconds(c.seconds).c_str()) + "), " + (c.audio ? tr("with sound") : tr("no sound"));
    return c;
}

bool movieInstall(const std::string &mod, const std::string &name, const std::string &src, std::string &summary, std::string &why) {
    const std::string dir = mod.empty() ? "" : recordModDir(mod);
    if (dir.empty()) {
        why = tr("Select a mod in the Mods panel first: the movie is written into it.");
        return false;
    }
    const MovieCheck pre = movieCheck(src);
    if (!pre.ok) {
        why = pre.why;
        return false;
    }
    const std::string had = movieModPath(mod, name);
    const std::string target = had.empty() ? (fs::path(dir) / "video" / (name + ".avi")).string() : had;
    std::string backup;
    std::error_code ec;
    if (!had.empty()) {
        backup = target + ".w6backup";
        fs::copy_file(target, backup, fs::copy_options::overwrite_existing, ec);
    }
    auto restore = [&]() {
        if (!backup.empty()) fs::rename(backup, target, ec);
        else fs::remove(target, ec);
    };
    if (!copyFile(src, target, why)) {
        restore();
        return false;
    }
    const MovieCheck post = movieCheck(target);
    if (!post.ok) {
        why = post.why;
        restore();
        return false;
    }
    if (!backup.empty()) fs::remove(backup, ec);
    summary = post.summary;
    return true;
}

bool movieRemove(const std::string &mod, const std::string &name, std::string &why) {
    const std::string p = movieModPath(mod, name);
    if (p.empty()) return true;
    std::error_code ec;
    fs::remove(p, ec);
    if (ec) {
        why = trf("could not remove %s", p.c_str());
        return false;
    }
    return true;
}
