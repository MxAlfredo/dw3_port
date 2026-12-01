// The headless proof of "a modder can always undo what they put on a stage"; see smoke_undo.h.
#include "smoke_undo.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

#include "edit_commands.h"
#include "pieces.h"
#include "smoke_pieces.h"
#include "session_copy.h"
#include "smoke_edit.h"
#include "texture_brush.h"

namespace fs = std::filesystem;

namespace {

struct Snap {
    std::vector<CoreBackgroundPart> parts;
    int partCount = 0;
    std::vector<uint8_t> floor, picture;
    int slots = 0, objects = 0, errors = 0;
};

Snap snap(const StageView &v) {
    Snap s;
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    s.partCount = static_cast<int>(parts.size());
    s.parts = parts;
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f != nullptr) s.floor.assign(f->px, f->px + static_cast<size_t>(f->w) * f->h);
    if (v.borrowedBackground.rgbPx != nullptr) s.picture.assign(v.borrowedBackground.rgbPx, v.borrowedBackground.rgbPx + static_cast<size_t>(v.borrowedBackground.w) * v.borrowedBackground.h * 3);
    s.slots = v.stage.slots.n;
    s.objects = v.stage.objects.n;
    s.errors = v.errors;
    return s;
}

bool same(const Snap &a, const Snap &b) {
    return a.partCount == b.partCount && a.parts.size() == b.parts.size() && (a.parts.empty() || std::memcmp(a.parts.data(), b.parts.data(), a.parts.size() * sizeof(CoreBackgroundPart)) == 0) &&
           a.floor == b.floor && a.picture == b.picture && a.slots == b.slots && a.objects == b.objects;
}

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// Every file under `root` (relative path -> bytes); empty for a folder that does not exist.
std::map<std::string, std::string> readTree(const fs::path &root) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return out;
    for (const fs::directory_entry &e : fs::recursive_directory_iterator(root, ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::ifstream f(e.path(), std::ios::binary);
        out[fs::relative(e.path(), root, ec).string()] = std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    return out;
}

// The pixel the map shows with no part over it: the stage's own picture through its palette.
bool basePixel(const StageView &v, int x, int y, uint8_t *rgb) {
    const PngImage &b = v.stage.background;
    if (b.px == nullptr || x >= b.w || y >= b.h) return false;
    const int c = b.px[static_cast<size_t>(y) * b.w + x] < b.nPal ? b.px[static_cast<size_t>(y) * b.w + x] : 0;
    std::memcpy(rgb, &b.rgb[c * 3], 3);
    return true;
}

const uint8_t *shown(const StageView &v, int x, int y) { return &v.borrowedBackground.rgbPx[(static_cast<size_t>(y) * v.borrowedBackground.w + x) * 3]; }

// True when every pixel of the square (x, y, size) shows what `want` says.
template <class F> bool squareIs(const StageView &v, int x, int y, int size, F want) {
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++)
            if (std::memcmp(shown(v, x + i, y + j), want(x + i, y + j), 3) != 0) return false;
    return true;
}

int numberOfParts(const StageView &v) { return static_cast<int>(backgroundParts(v.stage).size()); }

} // namespace

bool runUndoAnythingTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-undo-anything needs a mod stage (run it on a scratch copy of training-field:lower)");
    const std::string stageDir = v->dir, modDir = sessionModDirOf(stageDir);
    const std::map<std::string, std::string> origStage = readTree(stageDir), origText = readTree(fs::path(modDir) / "text");
    if (origStage.empty()) return fail(err, "the stage folder is empty");
    std::string why;

    // ---- stairs: place, first Save (the session copy), reload as after a restart ----
    if (!smokeRegisterArtPieces(err)) return false;
    const PieceDef *stairs = pieceFind("stairs-48");
    if (stairs == nullptr) return fail(err, "the art fixtures lack stairs-48");
    const Snap start = snap(*v);
    int ox, oy;
    pieceFitOrigin(*v, *stairs, 700, 380, &ox, &oy);
    std::unique_ptr<EditCommand> cmd = makePlacePieceCommand(*v, *stairs, ox, oy, why);
    if (cmd == nullptr) return fail(err, "placing stairs-48 gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    const Snap placed = snap(*v);
    if (placed.partCount != start.partCount + 1 || placed.slots != start.slots) return fail(err, "the stairs did not add exactly a background part (they have no strips)");
    if (!sessionCopyOf(stageDir).empty()) return fail(err, "a session copy exists before the first Save");
    if (!testAsksBeforeSaving(*v)) return fail(err, "a dirty stage: Test does not ask before saving");
    if (!sessionSaveStage(*v, err)) return false;
    v->history.markClean();
    const std::string copy = sessionCopyOf(stageDir);
    if (copy.empty()) return fail(err, "the first Save made no session copy");
    if (readTree(fs::path(copy) / "stage") != origStage || readTree(fs::path(copy) / "text") != origText) return fail(err, "the session copy is not the stage as it was first opened (stage folder and text folder, byte for byte)");
    if (readTree(stageDir) == origStage) return fail(err, "the Save did not write the stairs");
    if (testAsksBeforeSaving(*v)) return fail(err, "a clean stage: Test asks to save");
    std::printf("studio: undo-anything: stairs-48 placed at (%d,%d) and saved; the session copy %s equals the stage as first opened (%zu files); Test asked before saving a dirty stage and not a clean one\n", ox, oy, copy.c_str(),
                origStage.size());
    if (!smokeReopen(pv, err)) return false; // the Studio closed and opened again: only the files remain
    v = pv.get();
    if (!same(snap(*v), placed)) return fail(err, "the stairs are not the same after reopening the stage");

    // ---- pick it with the Select tool's hit test and remove it ----
    const PRect ab = pieceBounds(*stairs);
    const int cx = ox + stairs->art.w / 2, cy = oy + stairs->art.h / 2;
    (void)ab;
    if (!pieceSelectAt(*v, cx, cy, ItemRef())) return fail(err, "a click on the stairs did not select the piece");
    PieceRecord selRec;
    if (pieceSelection(*v, &selRec) < 0 || selRec.part.tx != ox || selRec.part.ty != oy || selRec.part.fw != stairs->art.w || selRec.part.fh != stairs->art.h) return fail(err, "the selected piece is not the stairs at their place");
    const PRect box = {selRec.part.tx, selRec.part.ty, selRec.part.fw, selRec.part.fh};
    if (pieceRecordTitle(selRec).empty()) return fail(err, "the selected piece has no name for the Inspector");
    { // a piece with strips: a click on one of its strips picks the piece (the strips cover most of it)
        const PieceDef *drop = pieceFind("cliff-drop-22");
        const Snap before = snap(*v);
        cmd = makePlacePieceCommand(*v, *drop, 400, 40, why);
        if (cmd == nullptr) return fail(err, "placing the drop piece gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        int slotIdx = -1;
        for (int i = 0; i < v->stage.slots.n; i++)
            if (v->stage.slots.v[i].id != nullptr && std::strncmp(v->stage.slots.v[i].id, "cliff-drop-22-", 14) == 0) slotIdx = i;
        PieceRecord drec;
        if (slotIdx < 0 || !pieceSelectAt(*v, v->stage.slots.v[slotIdx].area.x + 4, v->stage.slots.v[slotIdx].area.y + 4, ItemRef{ItemKind::Slot, slotIdx}) || pieceSelection(*v, &drec) < 0 || drec.x != 400 || drec.y != 40)
            return fail(err, "a click on a strip the drop piece placed did not select the piece");
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undoing the drop piece did not leave the stage as before");
    }
    if (pieceSelectAt(*v, 4, 4, ItemRef()) || pieceSelection(*v, nullptr) >= 0) return fail(err, "a click on empty ground kept the piece selected");
    if (!pieceSelectAt(*v, cx, cy, ItemRef())) return fail(err, "the piece could not be selected again");
    const int depth = v->history.undoDepth();
    if (!pieceRemoveSelected(*v, why)) return fail(err, "Remove piece failed: " + why);
    if (v->history.undoDepth() != depth + 1) return fail(err, "removing the piece is not ONE undo step");
    const Snap removed = snap(*v);
    if (removed.partCount != start.partCount || removed.slots != start.slots || removed.objects != start.objects) return fail(err, "after Remove piece the part or the strips are still there");
    if (removed.floor != start.floor) return fail(err, "after Remove piece the floor is not what it was before the piece (byte for byte)");
    if (pieceSelection(*v, nullptr) >= 0) return fail(err, "the removed piece is still selected");
    v->history.undo(*v);
    if (!same(snap(*v), placed)) return fail(err, "one undo of Remove piece did not bring the stairs back");
    const std::string menuId = pieceRecordAt(*v, cx, cy);
    if (menuId.empty()) return fail(err, "the stairs are not found after the undo");
    cmd = makeRemovePieceCommand(*v, menuId, why); // the right-click menu's route
    if (cmd == nullptr) return fail(err, "Remove piece from the menu gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (!same(snap(*v), removed)) return fail(err, "Remove piece from the menu is not the same edit as the Inspector's");
    std::printf("studio: undo-anything: after the reload a click selected the stairs (%d x %d at %d,%d; a click on their strip too), Remove piece = one edit (parts %d -> %d, strips %d -> %d), undo brings them back, the menu route is the same edit\n",
                box.w, box.h, box.x, box.y, placed.partCount, removed.partCount, placed.slots, removed.slots);

    // ---- the texture brush's eraser ----
    PngImage probe = {};
    const bool exported = stageReadOriginalBackground(330, probe);
    pngImageFree(&probe);
    if (!exported) {
        std::printf("studio: undo-anything: texture eraser skipped: stage 330 is not exported in this data folder (run with the exported data)\n");
    } else {
        const int C = 32;
        PngImage bg = {};
        stageReadOriginalBackground(330, bg);
        TextureSource src;
        if (!textureSourceAt(330, 96, 64, C, src)) return fail(err, "no source cell in stage 330");
        auto source = [&](int x, int y) { return &bg.rgbPx[(static_cast<size_t>(src.fy + (y % C)) * bg.w + src.fx + (x % C)) * 3]; };
        // The example stage can hold nearly all of 255 parts, and an erase also cuts the stage's own parts under it. Start the eraser
        // proofs from the ground part alone (one undo step, taken back at the end) so they have room to cut; the many-parts proof below is relative to it.
        const Snap beforeTrim = snap(*v);
        bool trimmed = false;
        if (beforeTrim.partCount > 8) {
            std::vector<int> dropAll;
            for (int i = 1; i < beforeTrim.partCount; i++) dropAll.push_back(i);
            cmd = makeBackgroundPartsCommand(*v, dropAll, {}, "keep the ground part only");
            if (cmd == nullptr) return fail(err, "trimming the stage's parts for the eraser proofs gave no command");
            v->history.run(*v, std::move(cmd));
            trimmed = true;
        }
        const Snap s0 = snap(*v);
        TextureStroke st;
        st.src = src;
        for (int cy2 = 3; cy2 <= 4; cy2++)
            for (int cx2 = 2; cx2 <= 4; cx2++) st.cells.emplace_back(cx2, cy2);
        const int fv = textureFloorOf(src);
        cmd = makeTextureStrokeCommand(*v, st, fv, why);
        if (cmd == nullptr) return fail(err, "the 3 x 2 block gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        const Snap block = snap(*v);
        if (block.partCount != s0.partCount + 1) return fail(err, "the 3 x 2 block is not one part");
        // erase the middle column (column 3, rows 3 and 4)
        const int d1 = v->history.undoDepth();
        cmd = makeTextureEraseCommand(*v, {{3, 3}, {3, 4}}, C, why);
        if (cmd == nullptr) return fail(err, "erasing the middle column gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        if (v->history.undoDepth() != d1 + 1) return fail(err, "an erase is not ONE undo step");
        const Snap cut = snap(*v);
        // The erase cuts every part under the column, the stage's own ones too, so the total depends on the example stage; the block's own pieces are
        // what this proves: the parts that draw the painted square (a piece of its source cell, inside the block) go from one to two.
        auto blockPieces = [&](const CoreBackgroundPart *all, int n) {
            int count = 0;
            for (int i = 0; i < n; i++)
                if (all[i].fx >= src.fx && all[i].fx < src.fx + C && all[i].fy >= src.fy && all[i].fy < src.fy + C && all[i].tx >= 2 * C && all[i].tx < 5 * C && all[i].ty >= 3 * C && all[i].ty < 5 * C) count++;
            return count;
        };
        const std::vector<CoreBackgroundPart> parts = backgroundParts(v->stage);
        const int cutN = static_cast<int>(parts.size());
        if (cutN != cut.partCount) return fail(err, "the part count of the snapshot and of the stage differ after the erase");
        if (blockPieces(parts.data(), cutN) != 2) return fail(err, "erasing the middle column left " + std::to_string(blockPieces(parts.data(), cutN)) + " pieces of the painted block, expected it split in two");
        if (cut.partCount < block.partCount + 1) return fail(err, "erasing the middle column did not add a part (" + std::to_string(cut.partCount) + " parts after " + std::to_string(block.partCount) + ")");
        const CoreBackgroundPart &l = parts[cut.partCount - 2], &r = parts[cut.partCount - 1];
        if (l.tx != 2 * C || l.ty != 3 * C || l.rx != 1 || l.ry != 2 || l.fx != src.fx || l.fw != C || r.tx != 4 * C || r.ty != 3 * C || r.rx != 1 || r.ry != 2 || r.fy != src.fy)
            return fail(err, "the halves are not the left and the right column with repeat [1,2]");
        if (!squareIs(*v, 2 * C, 3 * C, C, source) || !squareIs(*v, 2 * C, 4 * C, C, source) || !squareIs(*v, 4 * C, 3 * C, C, source) || !squareIs(*v, 4 * C, 4 * C, C, source))
            return fail(err, "the two columns that stay do not show the original's square");
        bool basePic = v->stage.background.px != nullptr;
        if (basePic) {
            auto base = [&](int x, int y) {
                static uint8_t px[3];
                basePixel(*v, x, y, px);
                return px;
            };
            if (!squareIs(*v, 3 * C, 3 * C, C, base) || !squareIs(*v, 3 * C, 4 * C, C, base)) return fail(err, "the erased column does not show the stage's own picture again");
        }
        if (cut.floor != block.floor) return fail(err, "erasing touched the floor");
        if (v->errors != s0.errors) return fail(err, "the erase made the stage invalid");
        std::printf("studio: undo-anything: 3 x 2 block painted, its middle column erased: 1 part -> 2 ([%d,%d] repeat [1,2] at (%d,%d) and at (%d,%d)), the columns show the original's square, the middle shows the stage's own picture %s, the floor under it is untouched (%d)\n",
                    l.fx, l.fy, l.tx, l.ty, r.tx, r.ty, basePic ? "again" : "(not checked)", fv);
        v->history.undo(*v);
        if (!same(snap(*v), block)) return fail(err, "one undo of the erase did not bring the middle column back");
        v->history.redo(*v);
        if (!same(snap(*v), cut)) return fail(err, "redo of the erase differs");
        // a corner of a block: a 16 px square of the left column's first block
        cmd = makeTextureEraseCommand(*v, {{4, 6}}, 16, why);
        if (cmd == nullptr) return fail(err, "erasing a 16 px corner gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        const Snap corner = snap(*v);
        const std::vector<CoreBackgroundPart> cornerParts = backgroundParts(v->stage);
        const int cornerN = static_cast<int>(cornerParts.size());
        if (blockPieces(cornerParts.data(), cornerN) != blockPieces(parts.data(), cutN) + 2) return fail(err, "a 16 px corner of a 32 px block left " + std::to_string(blockPieces(cornerParts.data(), cornerN)) + " pieces of the painted block, expected the untouched block plus an L of two rectangles");
        if (!squareIs(*v, 2 * C + 16, 3 * C, 16, source) || !squareIs(*v, 2 * C, 3 * C + 16, 16, source) || !squareIs(*v, 2 * C + 16, 3 * C + 16, 16, source) || !squareIs(*v, 2 * C, 4 * C, C, source))
            return fail(err, "after erasing a corner the rest of the block is not the original's square pixel for pixel");
        if (basePic) {
            auto base = [&](int x, int y) {
                static uint8_t px[3];
                basePixel(*v, x, y, px);
                return px;
            };
            if (!squareIs(*v, 2 * C, 3 * C, 16, base)) return fail(err, "the erased corner does not show the stage's own picture");
        }
        std::printf("studio: undo-anything: a 16 px corner erased from a 32 px block: the rest keeps the source of its own place (L = 2 parts + the untouched block), picture checked pixel for pixel\n");
        v->history.undo(*v);
        v->history.undo(*v);
        v->history.undo(*v);
        if (!same(snap(*v), s0)) return fail(err, "undoing the corner, the erase and the block did not leave the stage as before");
        // no limit: a split that takes the stage past 256 parts works and undoes
        const int n0 = numberOfParts(*v);
        TextureStroke many;
        textureSourceAt(330, src.fx, src.fy, 16, many.src);
        const int singles = 254 - n0;
        for (int i = 0; i < singles; i++) many.cells.emplace_back((i % 32) * 2, (i / 32) * 2); // 16 px cells, one in every two: none touch
        cmd = makeTextureStrokeCommand(*v, many, -1, why);
        if (cmd == nullptr) return fail(err, "the many single cells gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        TextureStroke two;
        two.src = src;
        two.cells = {{2, 12}, {3, 12}}; // two touching 32 px cells (they merge into one part), below the rows of the single cells
        cmd = makeTextureStrokeCommand(*v, two, -1, why);
        if (cmd == nullptr) return fail(err, "the pair of cells gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        if (numberOfParts(*v) != 255) return fail(err, "the stage has " + std::to_string(numberOfParts(*v)) + " parts, expected 255 before the refused erase");
        const Snap full = snap(*v);
        cmd = makeTextureEraseCommand(*v, {{5, 24}}, 16, why); // a 16 px hole inside the pair's top edge: it splits that part in three
        if (cmd == nullptr) return fail(err, "an erase that takes the stage past 256 parts was refused: " + why);
        v->history.run(*v, std::move(cmd));
        const int past = numberOfParts(*v);
        if (past <= 256) return fail(err, "the stage has " + std::to_string(past) + " parts after the erase, expected more than 256 (a stage has no limit)");
        v->history.undo(*v);
        if (!same(snap(*v), full)) return fail(err, "undo of the erase past 256 parts did not bring the stage back");
        std::printf("studio: undo-anything: an erase that takes the stage to %d parts works (a stage has no limit), undo brings it back\n", past);
        v->history.undo(*v);
        v->history.undo(*v);
        if (!same(snap(*v), s0)) return fail(err, "undoing the limit test did not leave the stage as before");
        if (trimmed) {
            v->history.undo(*v);
            if (!same(snap(*v), beforeTrim)) return fail(err, "undoing the trim of the parts did not bring the stage's own parts back");
        }
        pngImageFree(&bg);
    }

    // ---- save again (no second copy), then restore the version before the session ----
    if (!testAsksBeforeSaving(*v)) return fail(err, "the edits of the proof are not unsaved changes for Test");
    if (!sessionSaveStage(*v, err)) return false;
    v->history.markClean();
    if (sessionCopyOf(stageDir) != copy) return fail(err, "a second Save made another session copy");
    if (readTree(fs::path(copy) / "stage") != origStage) return fail(err, "the session copy changed after the second Save");
    const std::map<std::string, std::string> beforeRestore = readTree(stageDir);
    if (beforeRestore == origStage) return fail(err, "the stage folder equals the original before the restore: nothing to prove (the stairs' floor was not written?)");
    std::string current;
    if (!sessionRestoreStage(*v, current, why)) return fail(err, "restore failed: " + why);
    if (readTree(stageDir) != origStage) return fail(err, "after the restore the stage folder is not byte-equal to the original");
    if (readTree(fs::path(modDir) / "text") != origText) return fail(err, "after the restore the mod's text folder is not byte-equal to the original");
    if (readTree(fs::path(current) / "stage") != beforeRestore) return fail(err, "the files the restore replaced are not kept in " + current);
    if (!smokeReopen(pv, err)) return false;
    v = pv.get();
    if (!same(snap(*v), start)) return fail(err, "the reopened restored stage is not the stage as first opened");
    std::printf("studio: undo-anything: restored the version before the session: the stage folder is byte-equal to the original (%zu files), the replaced files are kept in %s, the reopened stage equals the start\n", origStage.size(), current.c_str());
    {   // the W5d verifier's probes: only a real <mod>/stages/<name> folder is kept or restored
        if (sessionModDirOf(stageDir + "/") != modDir) return fail(err, "a trailing separator changes the mod folder: " + sessionModDirOf(stageDir + "/"));
        const fs::path odd = fs::path(modDir) / "odd-stage", link = fs::path(modDir) / "stages" / "linked-stage";
        std::error_code ec;
        fs::create_directories(odd, ec);
        std::ofstream(odd / "stage.json") << "{}";
        std::string c;
        if (sessionCopyMake(odd.string(), modDir, c, why) || why.find("stages") == std::string::npos) return fail(err, "a stage folder outside stages/ was copied: " + why);
        fs::create_directory_symlink(odd, link, ec);
        if (ec) return fail(err, "could not make the symlink probe: " + ec.message());
        if (sessionCopyMake(link.string(), modDir, c, why) || why.find("link") == std::string::npos) return fail(err, "a symlinked stage folder was copied: " + why);
        if (sessionCopyRestore(current, link.string(), modDir, c, why) || !fs::exists(odd / "stage.json")) return fail(err, "a symlinked stage folder was restored over its target");
        fs::remove(link, ec);
        fs::remove_all(odd, ec);
        std::printf("studio: undo-anything: a stage folder outside stages/ and a symlinked one are refused; a trailing separator keeps the mod folder\n");
    }
    std::printf("studio: undo-anything script ok\n");
    return true;
}
