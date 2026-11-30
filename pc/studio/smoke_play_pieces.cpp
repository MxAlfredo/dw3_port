// The headless proof that the game starts on a stage with placed pieces; see smoke_play_pieces.h.
#include "smoke_play_pieces.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <thread>

#include "edit_commands.h"
#include "pieces.h"
#include "pieces_select.h"
#include "process_launch.h"
#include "smoke_edit.h"
#include "stage_browser.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// A starter sprite piece (objects of a sheet, no picture, no stretch) that the stage takes at (x, y).
const PieceDef *starterThatFits(StageView &v, int x, int y, std::string &why) {
    for (const PieceDef &p : pieceCatalogue()) {
        if (!p.builtin || p.hasArt || p.objects.empty() || p.stretch.on) continue; // the starter pieces are sprites (objects of a sheet), not a part of a picture
        int ox, oy;
        pieceFitOrigin(v, p, x, y, &ox, &oy);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(v, p, ox, oy, why);
        if (c == nullptr) continue;
        v.history.run(v, std::move(c));
        return &p;
    }
    return nullptr;
}

} // namespace

bool runPlayPiecesTest(std::unique_ptr<StageView> &pv, const std::function<bool(std::vector<std::string> &, std::string &)> &buildCommand, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-play-pieces needs a mod stage (run it on a scratch copy of training-field:lower)");
    const char *user = std::getenv("DW3_USER_DIR");
    if (user == nullptr || user[0] != '/') return fail(err, "--studio-test-play-pieces needs DW3_USER_DIR set to a scratch folder: saving a piece writes the user's piece file");
    const std::string folder = originalStageFolder("s330");
    if (folder.empty()) {
        std::printf("studio: play pieces skipped: stage 330 is not exported in this data folder\n");
        return true;
    }
    std::string why;
    std::unique_ptr<StageView> orig = openOriginalStageView("s330", folder, why);
    if (orig == nullptr) return fail(err, "cannot open the original stage 330: " + why);
    // a piece of your own with a cut-out: a triangle of the arena, with the floor, slots and objects under it
    const int RX = 690, RY = 170, RW = 290, RH = 250;
    PixelSelection sel;
    sel.reset(RW, RH);
    sel.polygon({{30, 200}, {150, 20}, {270, 200}}, SelMode::Replace);
    PieceDef def;
    CaptureSummary sum;
    if (!pieceCapture(*orig, RX, RY, sel, "Play proof", "buildings", CaptureKinds(), def, sum, why)) return fail(err, "capture failed: " + why);
    if (def.maskRows.empty()) return fail(err, "the captured piece has no mask rows");
    if (!pieceSaveUser(def, why)) return fail(err, "saving the piece failed: " + why);
    const PieceDef *mine = pieceFind(def.id);
    if (mine == nullptr || mine->builtin) return fail(err, "the captured piece is not in Mine");
    int ox, oy;
    pieceFitOrigin(*v, *mine, 40, 40, &ox, &oy);
    std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *mine, ox, oy, why);
    if (c == nullptr) return fail(err, "placing the captured piece: " + why);
    v->history.run(*v, std::move(c));
    const PieceDef *starter = starterThatFits(*v, v->mapW * 2 / 3, v->mapH / 2, why);
    if (starter == nullptr) return fail(err, "no starter sprite piece could be placed: " + why);
    const size_t records = pieceRecords(*v).size();
    if (records != 2) return fail(err, "the stage holds " + std::to_string(records) + " piece records, expected 2");
    std::string e2;
    if (!smokeSaveView(*v, e2)) return fail(err, "saving the stage: " + e2);
    std::printf("studio: play pieces: stage %s:%s saved with the starter piece \"%s\" and your own \"%s\" (cut-out of %zu rows)\n", v->mod.c_str(), v->name.c_str(), starter->id.c_str(), mine->id.c_str(), mine->maskRows.size());

    std::vector<std::string> args;
    if (!buildCommand(args, why)) return fail(err, "the game's command: " + why);
    std::printf("studio: play pieces command: %s\n", commandLineText(args).c_str());
    ChildProcess child;
    if (!child.start(args, {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}}, why)) return fail(err, "the game did not start: " + why);
    std::string out;
    const auto t0 = std::chrono::steady_clock::now();
    while (child.poll(out)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(180)) {
            child.cancel();
            return fail(err, "the game did not finish in 180 s");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const int code = child.exitCode();
    int lines = 0, bad = 0;
    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line)) {
        lines++;
        if (line.find("rejected") != std::string::npos || line.find("unknown key") != std::string::npos) {
            std::printf("studio: play pieces game output: %s\n", line.c_str());
            bad++;
        }
    }
    std::printf("studio: play pieces: the game exited with code %d after %d lines of output, %d of them rejecting something\n", code, lines, bad);
    if (bad > 0) return fail(err, "the game rejected the stage with the placed pieces");
    if (code != 0) {
        std::printf("%s", out.c_str());
        return fail(err, "the game exited with code " + std::to_string(code) + " on the stage with the placed pieces");
    }
    std::printf("studio: play pieces ok\n");
    return true;
}
