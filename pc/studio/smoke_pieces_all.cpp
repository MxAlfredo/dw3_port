// The headless proof of all the starter pieces on one stage; see smoke_pieces_all.h.
#include "smoke_pieces_all.h"

#include <chrono>
#include <cstdio>
#include <sstream>
#include <thread>

#include "edit_commands.h"
#include "pieces.h"
#include "stage_view.h"
#include "process_launch.h"
#include "session_copy.h"
#include "smoke_edit.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// Runs the command line with the headless environment; returns its exit code and output.
bool runChild(const std::vector<std::string> &args, int seconds, int &code, std::string &out, std::string &err) {
    ChildProcess child;
    std::string why;
    if (!child.start(args, {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}, {"DW3_LOG", "mods"}}, why)) return fail(err, "the process did not start: " + why);
    const auto t0 = std::chrono::steady_clock::now();
    while (child.poll(out)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(seconds)) {
            child.cancel();
            return fail(err, "the process did not finish in " + std::to_string(seconds) + " s");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    code = child.exitCode();
    return true;
}

// The lines of `out` that contain `what`, one a line, for the proof's report.
std::vector<std::string> linesWith(const std::string &out, const char *what) {
    std::vector<std::string> r;
    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line))
        if (line.find(what) != std::string::npos) r.push_back(line);
    return r;
}

// Saves the stage, reloads it and runs the game's validator and the game itself (the Test button's command). `code` and `out` are the game's.
bool saveAndRun(std::unique_ptr<StageView> &pv, const std::function<bool(int, std::vector<std::string> &, std::string &)> &buildCommand, int &validateCode, int &code, std::string &out, std::string &err) {
    StageView *v = pv.get();
    const std::string mod = v->mod;
    std::string reason;
    if (!sessionSaveStage(*v, reason)) return fail(err, "saving: " + reason);
    v->history.markClean();
    if (!smokeReopen(pv, err)) return false;
    std::vector<std::string> args;
    if (!buildCommand(120, args, reason)) return fail(err, "the game's command: " + reason);
    std::string vout;
    if (!runChild({args[0], args[1], "--validate-mod", mod}, 120, validateCode, vout, err)) return false;
    out.clear();
    return runChild(args, 180, code, out, err);
}

} // namespace

bool runPiecesAllTest(std::unique_ptr<StageView> &pv, const std::function<bool(int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-pieces-all needs a mod stage");
    const std::string mod = v->mod, name = v->name;
    // 1. every starter piece, on a grid of the blank stage (one edit each, as the Pieces tool places them)
    int placed = 0, builtin = 0;
    const int cellW = 84, cellH = 80, cols = std::max(1, (v->mapW - 20) / cellW);
    for (const PieceDef &p : pieceCatalogue()) {
        if (!p.builtin) continue;
        builtin++;
        const int x = 10 + (placed % cols) * cellW, y = 10 + (placed / cols) * cellH;
        int ox, oy;
        std::string why;
        pieceFitOrigin(*v, p, x, y, &ox, &oy);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, p, ox, oy, why);
        if (c == nullptr) return fail(err, "placing " + p.id + ": " + why);
        v->history.run(*v, std::move(c));
        placed++;
    }
    std::printf("studio: pieces-all 1: %d of %d starter pieces placed: %d objects from %d sheets, %d hidden spots, %zu piece records\n", placed, builtin, v->stage.objects.n,
                coreStageSheets(&v->stage, std::vector<int>(80).data(), 80), v->stage.hiddenSpots.n, pieceRecords(*v).size());
    // 2. what the Studio says: the limit of the merged sheet is a problem of the stage, before Save and Test
    revalidateStage(*v);
    std::string said;
    for (int i = 0; i < v->problems.n; i++) {
        const std::string m = v->problems.v[i].message;
        if (std::string(v->problems.v[i].path) != "/objects" || v->problems.v[i].warning) continue;
        said = m;
        std::printf("studio: pieces-all problem error %s: %s\n", v->problems.v[i].path, m.c_str());
    }
    std::printf("studio: pieces-all 2: the Problems panel holds %d entries, %d error(s); the limit it names: %s\n", v->problems.n, v->errors, said.empty() ? "(none)" : said.c_str());
    if (said.empty() || v->errors == 0) return fail(err, "the stage with every starter piece passes the limits of its merged object sheet: expected the Studio to name the one it breaks");
    // 3. the game on it: it refuses the stage with the same words and exits cleanly (no crash)
    int vcode = -1, code = -1;
    std::string out, reason;
    if (!saveAndRun(pv, buildCommand, vcode, code, out, err)) return false;
    v = pv.get();
    const std::vector<std::string> refused = linesWith(out, "rejected:");
    for (const std::string &l : refused) std::printf("studio: pieces-all game said: %s\n", l.c_str());
    std::printf("studio: pieces-all 3: --validate-mod exited with %d; the game on all %d pieces exited with %d after %zu rejection line(s)\n", vcode, builtin, code, refused.size());
    if (vcode == 0 || refused.empty() || code != 2 || linesWith(out, "the run ended after 0 presented frame").empty()) {
        std::printf("%s", out.c_str());
        return fail(err, "the game must refuse the stage that breaks the sheet's limits with a log line and a clean exit (2): validate " + std::to_string(vcode) + ", game " + std::to_string(code));
    }
    // 4. the pieces that do fit: take the last piece away until the Studio has no error, save, and the game runs (exit 0) and logs its merged sheet
    revalidateStage(*v);
    int kept = builtin;
    std::vector<PieceRecord> recs = pieceRecords(*v);
    while (v->errors > 0 && !recs.empty()) {
        std::string why;
        std::unique_ptr<EditCommand> c = makeRemovePieceCommand(*v, recs.back().id, why);
        if (c == nullptr) return fail(err, "removing " + recs.back().id + ": " + why);
        v->history.run(*v, std::move(c));
        revalidateStage(*v);
        recs = pieceRecords(*v);
        kept--;
    }
    std::printf("studio: pieces-all 4: the first %d of %d starter pieces fit one stage (%d objects); the Problems panel holds %d error(s)\n", kept, builtin, v->stage.objects.n, v->errors);
    if (v->errors != 0) return fail(err, "the stage still has errors with no piece left");
    if (!saveAndRun(pv, buildCommand, vcode, code, out, err)) return false;
    v = pv.get();
    const std::vector<std::string> merged = linesWith(out, (std::string("stages/") + name + ": merged object sheets:").c_str());
    for (const std::string &l : merged) std::printf("studio: pieces-all game said: %s\n", l.c_str());
    std::printf("studio: pieces-all 5: --validate-mod exited with %d; the game started on %s:%s and exited with %d\n", vcode, mod.c_str(), name.c_str(), code);
    if (vcode != 0 || code != 0 || merged.empty() || !linesWith(out, "rejected").empty()) {
        std::printf("%s", out.c_str());
        return fail(err, "the game did not run the stage with the pieces that fit");
    }
    std::printf("studio: pieces-all ok\n");
    return true;
}
