// The kick tree picture; see kick_tree.h.
#include "kick_tree.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#include "catalogue.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_read.h"
}

namespace {

const int kFrame = 56; // FIELD_SPRITES_FILE frame the game draws for a map object with anim 0xFF (src/field/field_mode/map_objects.c)

std::string readFile(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// A PS1 15-bit colour; 0 is transparent (the exporter's imgColor).
void putColour(uint8_t *o, unsigned c) {
    unsigned r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    o[0] = static_cast<uint8_t>((r << 3) | (r >> 2));
    o[1] = static_cast<uint8_t>((g << 3) | (g >> 2));
    o[2] = static_cast<uint8_t>((b << 3) | (b >> 2));
    o[3] = c == 0 ? 0 : 255;
}

// The picture of a frame the game draws blended with what is behind it (the exporter's "blend": average, add, subtract or quarter; src/engine/gfx/sprite_drawer.c
// sets the GPU's semi-transparency from the frame's rate, and every colour of an exported piece has the blend flag). A blend cannot be a plain RGBA picture, so each
// pixel becomes the closest one: the colours the blend would add (a black ground adds nothing) turn into alpha, so that black drops out as it does in the game.
//   add:      behind + colour             -> the colour at full strength, alpha = its brightest channel
//   quarter:  behind + colour / 4         -> as "add": the game adds only a quarter of the colour (a halo of grey 66 adds 16), which would be invisible in a thumbnail, so the
//                                            picture shows it at four times that strength; what drops out (black) is the same
//   subtract: behind - colour             -> black, alpha = the brightest channel of the colour
//   average:  (behind + colour) / 2       -> the colour at half alpha
void bakeBlend(uint8_t *px, const std::string &blend) {
    const int m = std::max(px[0], std::max(px[1], px[2]));
    if (px[3] == 0 || (blend != "average" && blend != "add" && blend != "subtract" && blend != "quarter")) return; // "none" and anything unknown draw as they are
    if (blend == "average") {
        px[3] = 128;
        return;
    }
    if (blend == "subtract") {
        px[0] = px[1] = px[2] = 0;
        px[3] = static_cast<uint8_t>(m);
        return;
    }
    const int strength = m; // the brightest channel of what is added (shown at full strength, also for "quarter")
    if (strength == 0) {
        px[3] = 0;
        return;
    }
    for (int c = 0; c < 3; c++) px[c] = static_cast<uint8_t>(std::min(255, px[c] * 255 / std::max(m, 1)));
    px[3] = static_cast<uint8_t>(strength);
}

KickTree gTree;
bool gHave = false;
int gRetry = 0;

} // namespace

// The shared composer: pieces of RGBA placed at (dx, dy) from the picture's point, in order (a later piece over an earlier), into one picture with a bounding box.
void composePieces(const std::vector<PlacedPiece> &list, KickTreeImage &out) {
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20);
    for (const PlacedPiece &q : list) {
        x0 = std::min(x0, q.dx); y0 = std::min(y0, q.dy);
        x1 = std::max(x1, q.dx + q.w); y1 = std::max(y1, q.dy + q.h);
    }
    out = KickTreeImage();
    out.w = x1 - x0; out.h = y1 - y0; out.originX = -x0; out.originY = -y0;
    out.rgba.assign(static_cast<size_t>(out.w) * out.h * 4, 0);
    for (const PlacedPiece &q : list) {
        for (int y = 0; y < q.h; y++)
            for (int x = 0; x < q.w; x++) {
                const uint8_t *src = &q.rgba[(static_cast<size_t>(y) * q.w + x) * 4];
                if (src[3] == 0) continue;
                std::memcpy(&out.rgba[(static_cast<size_t>(q.dy - y0 + y) * out.w + (q.dx - x0 + x)) * 4], src, 4);
            }
        out.pieces++;
    }
}

// A frame of a stage's object sheet from the player's exported pieces (<data>/stages/s<nnn>/objects/objects.json and its PNGs, stages-objects-v1): every piece the frame
// uses, drawn from its highest slot to slot 0 (the game draws the parts last to first), each with its own palette.
bool stageFrameCompose(const std::string &dataDir, int sheet, int frame, KickTreeImage &out, std::string &why) {
    char dir[1200];
    std::snprintf(dir, sizeof dir, "%s/stages/s%03d/objects", dataDir.c_str(), sheet);
    const std::string json = readFile(std::string(dir) + "/objects.json");
    if (json.empty()) {
        why = "the export has no stages/s" + std::to_string(sheet) + "/objects/objects.json";
        return false;
    }
    ExtJson root{};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(json.data()), json.size(), &root) != 0) {
        why = "objects.json is not JSON";
        return false;
    }
    struct Use { int slot, x, y; const ExtJson *piece; std::string blend; };
    std::vector<Use> uses;
    const ExtJson *pieces = extJsonGet(&root, "pieces");
    if (pieces != nullptr && pieces->t == 4) {
        for (int i = 0; i < pieces->n; i++) {
            const ExtJson &p = pieces->v[i];
            const ExtJson *file = extJsonGet(&p, "file"), *fl = extJsonGet(&p, "frames");
            if (file == nullptr || file->t != 1 || fl == nullptr || fl->t != 4) continue; // an unexported piece
            for (int k = 0; k < fl->n; k++) {
                const ExtJson &u = fl->v[k];
                const ExtJson *fr = extJsonGet(&u, "frame"), *sl = extJsonGet(&u, "slot"), *at = extJsonGet(&u, "at"), *bl = extJsonGet(&u, "blend");
                if (fr == nullptr || fr->t != 0 || static_cast<int>(fr->num) != frame || sl == nullptr || at == nullptr || at->t != 4 || at->n != 2) continue;
                uses.push_back({static_cast<int>(sl->num), static_cast<int>(at->v[0].num), static_cast<int>(at->v[1].num), &p, bl != nullptr && bl->t == 1 && bl->str != nullptr ? bl->str : ""});
            }
        }
    }
    std::sort(uses.begin(), uses.end(), [](const Use &a, const Use &b) { return a.slot > b.slot; });
    std::vector<PlacedPiece> list;
    bool ok = true;
    for (const Use &u : uses) {
        const std::string png = readFile(std::string(dir) + "/" + extJsonGet(u.piece, "file")->str);
        PngImage img{};
        char pw[64];
        if (png.empty() || pngReadIndexed(reinterpret_cast<const uint8_t *>(png.data()), png.size(), &img, pw, sizeof pw) != 0) {
            pngImageFree(&img);
            why = "a piece PNG of stage " + std::to_string(sheet) + " cannot be read";
            ok = false;
            break;
        }
        PlacedPiece pp;
        pp.w = img.w; pp.h = img.h; pp.dx = u.x; pp.dy = u.y;
        pp.rgba.assign(static_cast<size_t>(img.w) * img.h * 4, 0);
        for (size_t i = 0; i < static_cast<size_t>(img.w) * img.h; i++) {
            const int c = img.px[i];
            uint8_t *o = &pp.rgba[i * 4];
            o[0] = img.rgb[c * 3]; o[1] = img.rgb[c * 3 + 1]; o[2] = img.rgb[c * 3 + 2];
            o[3] = (c < img.nAlpha && img.alpha[c] == 0) ? 0 : 255;
            bakeBlend(o, u.blend);
        }
        pngImageFree(&img);
        list.push_back(std::move(pp));
    }
    if (ok && list.empty()) {
        why = "frame " + std::to_string(frame) + " of the sheet " + std::to_string(sheet) + " has no piece in the export";
        ok = false;
    }
    if (ok) composePieces(list, out);
    extJsonFree(&root);
    return ok;
}

bool kickTreeCompose(const std::string &dataDir, KickTreeImage &out, std::string &why) { return fieldComFrameCompose(dataDir, kFrame, out, why); }

// A frame of the field's common sprite sheet from the atlas of 02_00: a piece belongs to the frame when the frame is in its "frames" list (a piece of the atlas
// can serve several frames; "frame" alone when the list is missing). Pieces keep the atlas order (a later piece over an earlier).
bool fieldComFrameCompose(const std::string &dataDir, int frame, KickTreeImage &out, std::string &why) {
    const std::string base = dataDir + "/images/field/fieldcom/02_00";
    const std::string json = readFile(base + ".json"), png = readFile(base + ".png");
    if (json.empty() || png.empty()) {
        why = "the export has no images/field/fieldcom/02_00";
        return false;
    }
    ExtJson root{};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(json.data()), json.size(), &root) != 0) {
        why = "02_00.json is not JSON";
        return false;
    }
    PngImage img{};
    char pw[64];
    bool ok = true;
    const ExtJson *mode = extJsonGet(&root, "mode"), *pieces = extJsonGet(&root, "pieces");
    if (mode == nullptr || mode->t != 1 || std::strcmp(mode->str, "4bit") != 0 || pieces == nullptr || pieces->t != 4) {
        why = "02_00.json is not a 4-bit atlas";
        ok = false;
    } else if (pngReadIndexed(reinterpret_cast<const uint8_t *>(png.data()), png.size(), &img, pw, sizeof pw) != 0 || img.depth != 4) {
        why = "02_00.png is not a 4-bit indexed PNG";
        ok = false;
    }
    struct Placed { int x, y, w, h, dx, dy, col, row; };
    std::vector<Placed> placed;
    if (ok) {
        for (int i = 0; i < pieces->n; i++) {
            const ExtJson &p = pieces->v[i];
            const ExtJson *fr = extJsonGet(&p, "frame"), *x = extJsonGet(&p, "x"), *y = extJsonGet(&p, "y"), *w = extJsonGet(&p, "w"),
                          *h = extJsonGet(&p, "h"), *pal = extJsonGet(&p, "palette"), *da = extJsonGet(&p, "draw_at");
            if (fr == nullptr || fr->t != 0) continue;
            const ExtJson *fl = extJsonGet(&p, "frames");
            bool uses = static_cast<int>(fr->num) == frame && fl == nullptr;
            if (fl != nullptr && fl->t == 4)
                for (int k = 0; k < fl->n; k++)
                    if (fl->v[k].t == 0 && static_cast<int>(fl->v[k].num) == frame) uses = true;
            if (!uses) continue;
            Placed q{};
            if (x == nullptr || y == nullptr || w == nullptr || h == nullptr || pal == nullptr || pal->t != 1 || da == nullptr || da->t != 4 ||
                da->n != 2 || std::sscanf(pal->str, "%d,%d", &q.col, &q.row) != 2 || extJsonGet(&p, "read_as") != nullptr) {
                why = "a piece of the frame is not in the expected shape";
                ok = false;
                break;
            }
            q.x = static_cast<int>(x->num); q.y = static_cast<int>(y->num); q.w = static_cast<int>(w->num); q.h = static_cast<int>(h->num);
            q.dx = static_cast<int>(da->v[0].num); q.dy = static_cast<int>(da->v[1].num);
            // the 16 colours of the piece are halfwords of the page: 4 pixels each, row `row`, from halfword `col`
            if (q.x < 0 || q.y < 0 || q.x + q.w > img.w || q.y + q.h > img.h || q.col < 0 || (q.col + 16) * 4 > img.w || q.row < 0 || q.row >= img.h) {
                why = "a piece of the frame lies outside the picture";
                ok = false;
                break;
            }
            placed.push_back(q);
        }
        if (ok && placed.empty()) {
            why = "02_00.json has no piece of frame " + std::to_string(frame);
            ok = false;
        }
    }
    if (ok) {
        std::vector<PlacedPiece> list; // in the sheet's order: the later piece (the crown) over the earlier
        for (const Placed &q : placed) {
            PlacedPiece pp;
            pp.w = q.w; pp.h = q.h; pp.dx = q.dx; pp.dy = q.dy;
            pp.rgba.assign(static_cast<size_t>(q.w) * q.h * 4, 0);
            unsigned pal[16];
            for (int k = 0; k < 16; k++) {
                pal[k] = 0;
                for (int n = 0; n < 4; n++) pal[k] |= static_cast<unsigned>(img.px[static_cast<size_t>(q.row) * img.w + (q.col + k) * 4 + n]) << (4 * n);
            }
            for (int y = 0; y < q.h; y++)
                for (int x = 0; x < q.w; x++) {
                    unsigned c = pal[img.px[static_cast<size_t>(q.y + y) * img.w + q.x + x] & 15];
                    putColour(&pp.rgba[(static_cast<size_t>(y) * q.w + x) * 4], c); // colour 0 is transparent
                }
            list.push_back(std::move(pp));
        }
        composePieces(list, out);
    }
    pngImageFree(&img);
    extJsonFree(&root);
    return ok;
}

const KickTree *kickTree() {
    if (gHave) return &gTree;
    if (gRetry > 0) { // the export may arrive later (first-open): look again now and then, not every frame
        gRetry--;
        return nullptr;
    }
    KickTreeImage im;
    std::string why;
    if (!kickTreeCompose(catalogue().dataDir, im, why)) {
        gRetry = 120;
        return nullptr;
    }
    glGenTextures(1, &gTree.tex);
    glBindTexture(GL_TEXTURE_2D, gTree.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data());
    gTree.w = im.w; gTree.h = im.h; gTree.originX = im.originX; gTree.originY = im.originY;
    gHave = true;
    return &gTree;
}

namespace {
struct FrameSlot { KickTree tex; bool have = false; int retry = 0; };
std::map<long, FrameSlot> gFrames;
} // namespace

const KickTree *stageFrameTexture(int sheet, int frame) {
    FrameSlot &f = gFrames[static_cast<long>(sheet) * 1000 + frame];
    if (f.have) return &f.tex;
    if (f.retry > 0) { // the export may arrive later: look again now and then, not every frame
        f.retry--;
        return nullptr;
    }
    KickTreeImage im;
    std::string why;
    if (!stageFrameCompose(catalogue().dataDir, sheet, frame, im, why)) {
        f.retry = 240;
        return nullptr;
    }
    glGenTextures(1, &f.tex.tex);
    glBindTexture(GL_TEXTURE_2D, f.tex.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data());
    f.tex.w = im.w; f.tex.h = im.h; f.tex.originX = im.originX; f.tex.originY = im.originY;
    f.have = true;
    return &f.tex;
}

const KickTree *fieldComFrameTexture(int frame) {
    FrameSlot &f = gFrames[-1L - frame]; // a key no stage sheet has (those are sheet * 1000 + frame, never negative)
    if (f.have) return &f.tex;
    if (f.retry > 0) {
        f.retry--;
        return nullptr;
    }
    KickTreeImage im;
    std::string why;
    if (!fieldComFrameCompose(catalogue().dataDir, frame, im, why)) {
        f.retry = 240;
        return nullptr;
    }
    glGenTextures(1, &f.tex.tex);
    glBindTexture(GL_TEXTURE_2D, f.tex.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data());
    f.tex.w = im.w; f.tex.h = im.h; f.tex.originX = im.originX; f.tex.originY = im.originY;
    f.have = true;
    return &f.tex;
}

void kickTreeFree() {
    for (auto &kv : gFrames)
        if (kv.second.have) glDeleteTextures(1, &kv.second.tex.tex);
    gFrames.clear();
    if (gHave) glDeleteTextures(1, &gTree.tex);
    gHave = false;
    gRetry = 0;
}
