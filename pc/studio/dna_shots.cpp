// The reference pictures of a DNA record; see dna_shots.h.
#include "dna_shots.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <system_error>

extern "C" {
#include "../shim/preview_args.h"
}
#include "i18n.h"
#include "records_model.h"

namespace fs = std::filesystem;

namespace {

uint64_t fnv(uint64_t h, const std::string &s) {
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    h ^= 0xff; // a separator, so "ab" + "c" differs from "a" + "bc"
    h *= 1099511628211ull;
    return h;
}

std::string hex(uint64_t h) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
    return b;
}

std::string safeName(const std::string &s) {
    std::string out;
    for (char c : s) out += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') ? c : '_';
    return out;
}

void fillRun(DnaShotRun &run, const std::string &dir, const std::string &name, const std::vector<int> &frames, const std::string &exe, const std::string &disc,
             const std::string &settings, const std::vector<std::pair<std::string, std::string>> &game) {
    run.frames = frames;
    run.stem = (fs::path(dir) / (name + ".png")).string();
    for (int f : frames) run.files.push_back((fs::path(dir) / (name + "_f" + std::to_string(f) + ".png")).string());
    // headless: no window, no sound, the game's defaults (never the player's settings), normal speed
    run.env = {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}, {"DW3_SETTINGS", settings}, {"DW3_WINDOW", "1280x800"}};
    for (const auto &e : game) run.env.push_back(e);
    run.env.push_back({"DW3_PREVIEW_SPEED", "normal"});
    std::string list;
    for (int f : frames) list += (list.empty() ? "" : ",") + std::to_string(f);
    run.args = {exe, disc, "--preview-technique", std::to_string(dnaShotBudget(frames)), run.stem, "0", "", list};
}

} // namespace

std::string DnaShotRun::file(int frame) const {
    for (size_t i = 0; i < frames.size(); i++)
        if (frames[i] == frame) return files[i];
    return "";
}

std::vector<int> dnaShotFrames(bool original) {
    if (original) return {kDnaHoldCaster, kDnaHoldIncoming};
    return {kDnaHoldCaster};
}

int dnaShotBudget(const std::vector<int> &frames) {
    int last = 0;
    for (int f : frames) last = std::max(last, f);
    return last + 20;
}

std::string dnaModSignature(const std::string &mod) {
    const std::string dir = recordModDir(mod);
    uint64_t h = 1469598103934665603ull;
    if (dir.empty()) return hex(h);
    std::vector<std::string> rows;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        const auto size = it->file_size(e2);
        const auto when = fs::last_write_time(it->path(), e2).time_since_epoch().count();
        rows.push_back(fs::relative(it->path(), dir, e2).generic_string() + "|" + std::to_string(size) + "|" + std::to_string(when));
    }
    std::sort(rows.begin(), rows.end());
    for (const std::string &r : rows) h = fnv(h, r);
    return hex(h);
}

std::string dnaOriginalTech(const std::string &q, const std::string &p) {
    const DnaView v = dnaView({q});
    const auto it = v.pairs.find(q);
    if (it == v.pairs.end()) return "";
    for (const DnaPair &pr : it->second)
        if (pr.original && pr.other == p) return pr.tech;
    return "";
}

bool dnaShotPlan(const std::string &mod, const DnaDoc::Rec &rec, const std::string &q, const std::string &qTech, int up, int back, const std::string &exe, const std::string &disc,
                 const std::string &cacheDir, const std::string &modSig, DnaShotPlan &out, std::string &why) {
    out = DnaShotPlan();
    if (rec.a.empty() || rec.b.empty() || rec.tech.empty() || q.empty() || qTech.empty()) {
        why = tr("This pair has no form or technique to show.");
        return false;
    }
    if (exe.empty()) {
        why = tr("The Studio could not find its own program to start the game with.");
        return false;
    }
    if (disc.empty()) {
        why = tr("The game does not know your disc yet, so it cannot be started from here.\nStart the game once with your disc (run the game and pick the .bin or .cue when it asks), or start the Studio as\n  boot \"<your disc>.bin\" --studio\nand try again.");
        return false;
    }
    if (cacheDir.empty()) {
        why = tr("The Studio has no cache folder to keep the pictures in.");
        return false;
    }
    out.m = rec.a;
    out.p = rec.b;
    out.q = q;
    out.dir = (fs::path(cacheDir) / "dna-shots" / safeName(mod + "-" + rec.key)).string();
    const std::string settings = (fs::path(cacheDir) / "dna-shots" / "settings.ini").string(); // a file the game makes with its defaults: the player's is never read
    std::string frames;
    for (int f : dnaShotFrames(true)) frames += std::to_string(f) + ",";
    // the original pair: Q casts (its close-up), P comes in; cached once per pair
    {
        const std::string name = "orig-" + hex(fnv(fnv(fnv(fnv(1469598103934665603ull, q), rec.b), qTech), frames));
        char names[6][32], values[6][96];
        const int n = previewEnv(q.c_str(), -1, qTech.c_str(), 0, nullptr, names, values, 6);
        std::vector<std::pair<std::string, std::string>> game;
        for (int i = 0; i < n; i++) game.push_back({names[i], values[i]});
        game.push_back({"DW3_PREVIEW_DNA", rec.b});
        fillRun(out.original, out.dir, name, dnaShotFrames(true), exe, disc, settings, game);
    }
    // the record: the new model casts in Q's place with the framing; P comes in
    {
        uint64_t h = 1469598103934665603ull;
        for (const std::string &s : {rec.a, rec.b, rec.tech, std::to_string(up), std::to_string(back), modSig, std::string("mine")}) h = fnv(h, s);
        char names[6][32], values[6][96];
        const int n = previewEnv(rec.a.c_str(), -1, rec.tech.c_str(), 0, nullptr, names, values, 6);
        std::vector<std::pair<std::string, std::string>> game;
        for (int i = 0; i < n; i++) game.push_back({names[i], values[i]});
        game.push_back({"DW3_PREVIEW_DNA", rec.b});
        game.push_back({"DW3_PREVIEW_FRAMING", std::to_string(up) + "," + std::to_string(back)});
        fillRun(out.mine, out.dir, "mine-" + hex(h), dnaShotFrames(false), exe, disc, settings, game);
    }
    return true;
}
