// The sprite.json and training.json model; see anim_model.h.
#include "anim_model.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

#include "i18n.h"

extern "C" {
#include "../core/png_read.h"
#include "../shim/partner_train.h"
#include "../shim/sprite_data.h"
}

namespace fs = std::filesystem;

namespace {

constexpr int kTrainAnims = PT_ANIMS; // 6: the set's animations, the ones the game asks for by number (docs/formats.md 4.12)

bool readAll(const std::string &path, std::vector<uint8_t> &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return true;
}

int whole(const ExtJson *o, const char *key, int fallback) {
    const ExtJson *v = extJsonGet(o, key);
    return v != nullptr && v->t == 0 ? static_cast<int>(v->num) : fallback;
}

int readPt(void *ud, const char *name, uint8_t **bytes, size_t *len) {
    std::vector<uint8_t> b;
    if (!readAll((fs::path(*static_cast<std::string *>(ud)) / name).string(), b)) return -1;
    *bytes = static_cast<uint8_t *>(std::malloc(b.empty() ? 1 : b.size()));
    if (*bytes == nullptr) return -1;
    std::memcpy(*bytes, b.data(), b.size());
    *len = b.size();
    return 0;
}

} // namespace

std::string AnimDoc::file() const { return (fs::path(folder_) / (format_ == AnimFormat::Sprite ? "sprite.json" : "training.json")).string(); }

void AnimDoc::close() {
    extJsonFree(&root_);
    root_ = ExtJson();
    root_.t = 2;
    open_ = changed_ = loaderChecked_ = false;
    frames.clear();
    clips.clear();
    loaderNote_.clear();
}

bool AnimDoc::open(AnimFormat format, const std::string &folder, std::string &why) {
    close();
    format_ = format;
    folder_ = folder;
    std::vector<uint8_t> bytes;
    if (!readAll(file(), bytes)) {
        why = trf("could not read %s", file().c_str());
        return false;
    }
    if (extJsonParse(bytes.data(), bytes.size(), &root_) != 0) {
        root_ = ExtJson();
        root_.t = 2;
        why = trf("%s is not a JSON object.", file().c_str());
        return false;
    }
    const ExtJson *fr = extJsonGet(&root_, "frames"), *an = extJsonGet(&root_, "animations");
    if (fr == nullptr || fr->t != 4) {
        why = tr("\"frames\" must be a list.");
        close();
        return false;
    }
    int auto_id = 0;
    for (int i = 0; i < fr->n; i++) {
        const ExtJson &f = fr->v[i];
        AnimFrameRef r;
        r.id = whole(&f, "id", auto_id);
        r.orig = i;
        auto_id = r.id + 1;
        const ExtJson *img = extJsonGet(&f, "image");
        r.image = img != nullptr && img->t == 1 ? img->str : "";
        const ExtJson *org = extJsonGet(&f, "origin");
        if (org != nullptr && org->t == 4 && org->n == 2) {
            r.hasOrigin = true;
            r.ox = static_cast<int>(org->v[0].num);
            r.oy = static_cast<int>(org->v[1].num);
        }
        frames.push_back(r);
    }
    if (an != nullptr && an->t == 4) {
        for (int i = 0; i < an->n; i++) {
            const ExtJson &a = an->v[i];
            AnimClip c;
            c.orig = i;
            c.id = whole(&a, "id", i);
            const ExtJson *lp = extJsonGet(&a, "loop");
            c.loop = lp == nullptr || lp->t != 3 || lp->num != 0;
            const ExtJson *st = extJsonGet(&a, "steps");
            for (int k = 0; st != nullptr && st->t == 4 && k < st->n; k++) {
                AnimStep s;
                s.frame = whole(&st->v[k], "frame", 0);
                s.time = whole(&st->v[k], "time", 1);
                s.x = whole(&st->v[k], "x", 0);
                s.y = whole(&st->v[k], "y", 0);
                c.steps.push_back(s);
            }
            clips.push_back(c);
        }
    }
    open_ = true;
    return true;
}

std::string AnimDoc::stepProblem(const AnimStep &s) const {
    if (format_ == AnimFormat::Sprite) {
        if (s.time < 1 || s.time > 0x7FFFFF) return tr("The time is 1 or more (up to 8388607).");
        if (s.x < -32768 || s.x > 32767 || s.y < -32768 || s.y > 32767) return tr("x and y are between -32768 and 32767.");
    } else {
        if (s.time < 0 || s.time > 255) return tr("The time is 0 to 255 ticks.");
        if (s.x < -30000 || s.x > 30000 || s.y < -30000 || s.y > 30000) return tr("x and y are between -30000 and 30000.");
    }
    if (frameIndex(s.frame) < 0) return trf("The frame %d is not in the frame list.", s.frame);
    return "";
}

std::vector<std::string> AnimDoc::problems() const {
    std::vector<std::string> out;
    std::set<int> seen;
    for (const AnimClip &c : clips) {
        if (format_ == AnimFormat::Training && (c.id < 0 || c.id >= kTrainAnims)) out.push_back(trf("Animation %d: the id is 0 to %d.", c.id, kTrainAnims - 1));
        if (!seen.insert(c.id).second) out.push_back(trf("Animation id %d is used twice.", c.id));
        if (c.steps.empty()) out.push_back(trf("Animation %d has no steps.", c.id));
        if (c.steps.size() > 4096) out.push_back(trf("Animation %d has more than 4096 steps.", c.id));
        for (size_t i = 0; i < c.steps.size(); i++) {
            const std::string p = stepProblem(c.steps[i]);
            if (!p.empty()) out.push_back(trf("Animation %d, step %d: %s", c.id, static_cast<int>(i) + 1, p.c_str()));
        }
    }
    std::set<int> frameIds;
    for (const AnimFrameRef &f : frames) {
        if (!frameIds.insert(f.id).second) out.push_back(trf("Frame id %d is listed twice.", f.id));
        std::error_code ec;
        if (f.image.empty() && format_ == AnimFormat::Sprite) out.push_back(trf("Frame %d needs a picture.", f.id));
        else if (!f.image.empty() && !fs::exists(fs::path(folder_) / f.image, ec)) out.push_back(trf("Frame %d: %s is not in the folder.", f.id, f.image.c_str()));
    }
    if (format_ == AnimFormat::Sprite) {
        std::set<int> ids;
        for (const AnimFrameRef &f : frames) ids.insert(f.id);
        for (const AnimClip &c : clips)
            if (ids.count(c.id) != 0) out.push_back(trf("Animation id %d is also a frame id (they share one list).", c.id));
    }
    return out;
}

int AnimDoc::ticks(const AnimClip &c) const {
    int n = 0;
    for (const AnimStep &s : c.steps) n += s.time;
    return n;
}

int AnimDoc::frameIndex(int id) const {
    for (size_t i = 0; i < frames.size(); i++)
        if (frames[i].id == id) return static_cast<int>(i);
    return -1;
}

int AnimDoc::nextClipId() const {
    if (format_ == AnimFormat::Training) {
        for (int id = 0; id < kTrainAnims; id++) {
            bool used = false;
            for (const AnimClip &c : clips) used = used || c.id == id;
            if (!used) return id;
        }
        return kTrainAnims; // the problem list says there is no room
    }
    int top = 0;
    for (const AnimClip &c : clips) top = std::max(top, c.id + 1);
    for (const AnimFrameRef &f : frames) top = std::max(top, f.id + 1);
    return top;
}

int AnimDoc::nextFrameId() const {
    int top = 0;
    for (const AnimFrameRef &f : frames) top = std::max(top, f.id + 1);
    if (format_ == AnimFormat::Sprite)
        for (const AnimClip &c : clips) top = std::max(top, c.id + 1);
    return top;
}

std::vector<std::string> AnimDoc::pictures() const {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(folder_, ec)) {
        const std::string n = e.path().filename().string();
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".png") == 0) out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool AnimDoc::save(std::string &why) {
    const std::vector<std::string> bad = problems();
    if (!bad.empty()) {
        why = bad.front();
        return false;
    }
    const ExtJson *oldAn = extJsonGet(&root_, "animations");
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true, wroteAn = false;
    auto putAnims = [&]() {
        extJsonPutKey(&b, 1, first, "animations");
        first = false;
        wroteAn = true;
        extJsonBufPut(&b, "[");
        for (size_t i = 0; i < clips.size(); i++) {
            const AnimClip &c = clips[i];
            extJsonPutSep(&b, 2, i == 0);
            extJsonBufPut(&b, "{");
            bool f2 = true;
            const ExtJson *orig = c.orig >= 0 && oldAn != nullptr && oldAn->t == 4 && c.orig < oldAn->n ? &oldAn->v[c.orig] : nullptr;
            auto putSteps = [&]() {
                extJsonPutKey(&b, 3, f2, "steps");
                f2 = false;
                extJsonBufPut(&b, "[");
                for (size_t k = 0; k < c.steps.size(); k++) {
                    extJsonPutSep(&b, 4, k == 0);
                    extJsonBufPut(&b, "{");
                    extJsonPutKey(&b, 5, true, "frame");
                    extJsonPutNumber(&b, c.steps[k].frame);
                    extJsonPutKey(&b, 5, false, "time");
                    extJsonPutNumber(&b, c.steps[k].time);
                    extJsonPutKey(&b, 5, false, "x");
                    extJsonPutNumber(&b, c.steps[k].x);
                    extJsonPutKey(&b, 5, false, "y");
                    extJsonPutNumber(&b, c.steps[k].y);
                    extJsonPutClose(&b, 4, 1, '}');
                }
                extJsonPutClose(&b, 3, !c.steps.empty(), ']');
            };
            auto putLoop = [&]() {
                extJsonPutKey(&b, 3, f2, "loop");
                f2 = false;
                extJsonBufPut(&b, c.loop ? "true" : "false");
            };
            bool didId = false, didSteps = false, didLoop = false;
            if (orig != nullptr) {
                for (int m = 0; m < orig->n; m++) {
                    const char *key = orig->keys[m];
                    if (std::strcmp(key, "id") == 0) {
                        extJsonPutKey(&b, 3, f2, "id");
                        f2 = false;
                        extJsonPutNumber(&b, c.id);
                        didId = true;
                    } else if (std::strcmp(key, "steps") == 0) {
                        putSteps();
                        didSteps = true;
                    } else if (std::strcmp(key, "ticks") == 0 && format_ == AnimFormat::Sprite) { // the exporter's informative total
                        extJsonPutKey(&b, 3, f2, "ticks");
                        f2 = false;
                        extJsonPutNumber(&b, ticks(c));
                    } else if (std::strcmp(key, "loop") == 0 && format_ == AnimFormat::Sprite) {
                        putLoop();
                        didLoop = true;
                    } else {
                        extJsonPutKey(&b, 3, f2, key);
                        f2 = false;
                        extJsonPutValue(&b, &orig->v[m], 3);
                    }
                }
            }
            if (!didId) {
                extJsonPutKey(&b, 3, f2, "id");
                f2 = false;
                extJsonPutNumber(&b, c.id);
            }
            if (!didSteps) putSteps();
            if (!didLoop && format_ == AnimFormat::Sprite && !c.loop) putLoop();
            extJsonPutClose(&b, 2, 1, '}');
        }
        extJsonPutClose(&b, 1, !clips.empty(), ']');
    };
    const ExtJson *oldFr = extJsonGet(&root_, "frames");
    auto putFrames = [&]() {
        extJsonPutKey(&b, 1, first, "frames");
        first = false;
        extJsonBufPut(&b, "[");
        for (size_t i = 0; i < frames.size(); i++) {
            const AnimFrameRef &f = frames[i];
            extJsonPutSep(&b, 2, i == 0);
            extJsonBufPut(&b, "{");
            bool f2 = true, didId = false, didImg = false, didOrg = false;
            const ExtJson *orig = f.orig >= 0 && oldFr != nullptr && oldFr->t == 4 && f.orig < oldFr->n ? &oldFr->v[f.orig] : nullptr;
            auto putImg = [&]() {
                extJsonPutKey(&b, 3, f2, "image");
                f2 = false;
                if (f.image.empty()) extJsonBufPut(&b, "null");
                else extJsonPutString(&b, f.image.c_str());
            };
            auto putOrg = [&]() {
                extJsonPutKey(&b, 3, f2, "origin");
                f2 = false;
                extJsonBufPut(&b, "[");
                extJsonPutNumber(&b, f.ox);
                extJsonBufPut(&b, ", ");
                extJsonPutNumber(&b, f.oy);
                extJsonBufPut(&b, "]");
            };
            for (int m = 0; orig != nullptr && m < orig->n; m++) {
                const char *key = orig->keys[m];
                if (std::strcmp(key, "id") == 0) {
                    extJsonPutKey(&b, 3, f2, "id");
                    f2 = false;
                    extJsonPutNumber(&b, f.id);
                    didId = true;
                } else if (std::strcmp(key, "image") == 0) {
                    putImg();
                    didImg = true;
                } else if (std::strcmp(key, "origin") == 0 && format_ == AnimFormat::Training) {
                    putOrg();
                    didOrg = true;
                } else {
                    extJsonPutKey(&b, 3, f2, key);
                    f2 = false;
                    extJsonPutValue(&b, &orig->v[m], 3);
                }
            }
            if (!didId) {
                extJsonPutKey(&b, 3, f2, "id");
                f2 = false;
                extJsonPutNumber(&b, f.id);
            }
            if (!didImg) putImg();
            if (!didOrg && format_ == AnimFormat::Training) putOrg();
            extJsonPutClose(&b, 2, 1, '}');
        }
        extJsonPutClose(&b, 1, !frames.empty(), ']');
    };
    for (int m = 0; m < root_.n; m++) {
        if (std::strcmp(root_.keys[m], "frames") == 0) {
            putFrames();
            continue;
        }
        if (std::strcmp(root_.keys[m], "animations") == 0) {
            putAnims();
            continue;
        }
        extJsonPutKey(&b, 1, first, root_.keys[m]);
        first = false;
        extJsonPutValue(&b, &root_.v[m], 1);
    }
    if (!wroteAn) putAnims();
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    if (b.failed) {
        extJsonBufFree(&b);
        why = tr("out of memory");
        return false;
    }
    {
        std::ofstream f(file(), std::ios::binary | std::ios::trunc);
        if (!f) {
            extJsonBufFree(&b);
            why = trf("could not write %s", file().c_str());
            return false;
        }
        f.write(b.data, static_cast<std::streamsize>(b.len));
    }
    extJsonBufFree(&b);
    // read the file back into the model (the loader's view of it, and the kept members up to date) and ask the game's parser
    const AnimFormat fmt = format_;
    const std::string folder = folder_;
    std::string reopenWhy;
    if (!open(fmt, folder, reopenWhy)) {
        why = reopenWhy;
        return false;
    }
    runLoader();
    return true;
}

void AnimDoc::runLoader() {
    char w[240] = "";
    loaderChecked_ = true;
    loaderNote_.clear();
    if (format_ == AnimFormat::Sprite) {
        SprBank *bank = sprBankNew();
        SprInfo info{};
        if (bank == nullptr || sprBankAddDir(bank, folder_.c_str(), &info, w, sizeof w) != 0) loaderNote_ = w[0] != 0 ? w : tr("out of memory");
        sprBankFree(bank);
        return;
    }
    PtSource src{};
    std::string dir = folder_;
    if (ptParse(readPt, &dir, 1, &src, w, sizeof w) != 0) {
        loaderNote_ = w;
        return;
    }
    PtSet set{};
    if (ptBuild(&src, &set, w, sizeof w) != 0) loaderNote_ = w;
    else ptSetFree(&set);
    ptSourceFree(&src);
}

namespace {

// The PNGs of a folder, file names, in the order the frames get (the loader's own name rule: sprite_data.c validPngName).
std::vector<std::string> folderPngs(const std::string &folder) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(folder, ec)) {
        const std::string n = e.path().filename().string();
        if (e.is_regular_file(ec) && n.size() > 4 && n.size() < 100 && n[0] != '.' && n.compare(n.size() - 4, 4, ".png") == 0) out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// "007.png" -> 7 when the name is only digits (the exporter names a frame by its id), else -1.
int numberOf(const std::string &png) {
    const std::string stem = png.substr(0, png.size() - 4);
    if (stem.empty() || stem.size() > 5) return -1;
    for (char ch : stem)
        if (ch < '0' || ch > '9') return -1;
    const int v = std::atoi(stem.c_str());
    return v <= 65535 ? v : -1;
}

} // namespace

bool animNewSprite(const std::string &folder, std::string &why) {
    std::error_code ec;
    const fs::path dir(folder);
    if (!fs::is_directory(dir, ec)) {
        why = trf("The folder %s does not exist: import the frames first (Import image > Field sprite frame).", folder.c_str());
        return false;
    }
    if (fs::exists(dir / "sprite.json", ec)) {
        why = tr("This folder already has a sprite.json: open it in the list to edit it.");
        return false;
    }
    const std::vector<std::string> pngs = folderPngs(folder);
    if (pngs.empty()) {
        why = tr("The folder has no pictures yet: import the frames first (Import image > Field sprite frame).");
        return false;
    }
    if (pngs.size() > 2000) {
        why = tr("A sprite holds at most 2048 frames and animations.");
        return false;
    }
    // frame ids: the file's own number when it is named like the exporter's (NNN.png), else the next free one
    std::vector<int> ids(pngs.size(), -1);
    std::set<int> used;
    for (size_t i = 0; i < pngs.size(); i++) {
        const int n = numberOf(pngs[i]);
        if (n >= 0 && used.insert(n).second) ids[i] = n;
    }
    int next = used.empty() ? 0 : *used.rbegin() + 1;
    for (size_t i = 0; i < pngs.size(); i++)
        if (ids[i] < 0) {
            ids[i] = next;
            used.insert(next++);
        }
    const int animId = *used.rbegin() + 1;
    if (animId > 65535) {
        why = tr("The frames' numbers leave no free id for the animation (ids go up to 65535).");
        return false;
    }
    struct Size {
        int w = 0, h = 0;
    };
    std::vector<Size> sizes(pngs.size());
    for (size_t i = 0; i < pngs.size(); i++) {
        std::vector<uint8_t> bytes;
        PngImage pi{};
        char w[160] = "";
        if (!readAll((dir / pngs[i]).string(), bytes) || pngReadIndexed(bytes.data(), bytes.size(), &pi, w, sizeof w) != 0) {
            why = trf("%s cannot be read: %s", pngs[i].c_str(), w[0] != 0 ? w : tr("the file is not there"));
            return false;
        }
        sizes[i].w = pi.w;
        sizes[i].h = pi.h;
        pngImageFree(&pi);
    }
    const int kTime = 8; // the time a step gets, as the editor's "New animation" gives it
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 1, true, "format");
    extJsonPutString(&b, "sprites-sprite-v1");
    extJsonPutKey(&b, 1, false, "frames");
    extJsonBufPut(&b, "[");
    for (size_t i = 0; i < pngs.size(); i++) {
        extJsonPutSep(&b, 2, i == 0);
        extJsonBufPut(&b, "{");
        extJsonPutKey(&b, 3, true, "id");
        extJsonPutNumber(&b, ids[i]);
        extJsonPutKey(&b, 3, false, "image");
        extJsonPutString(&b, pngs[i].c_str());
        extJsonPutKey(&b, 3, false, "w");
        extJsonPutNumber(&b, sizes[i].w);
        extJsonPutKey(&b, 3, false, "h");
        extJsonPutNumber(&b, sizes[i].h);
        extJsonPutClose(&b, 2, 1, '}');
    }
    extJsonPutClose(&b, 1, 1, ']');
    extJsonPutKey(&b, 1, false, "animations");
    extJsonBufPut(&b, "[");
    extJsonPutSep(&b, 2, true);
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 3, true, "id");
    extJsonPutNumber(&b, animId);
    extJsonPutKey(&b, 3, false, "loop");
    extJsonBufPut(&b, "true");
    extJsonPutKey(&b, 3, false, "ticks");
    extJsonPutNumber(&b, kTime * static_cast<int>(pngs.size()));
    extJsonPutKey(&b, 3, false, "steps");
    extJsonBufPut(&b, "[");
    for (size_t i = 0; i < pngs.size(); i++) {
        extJsonPutSep(&b, 4, i == 0);
        extJsonBufPut(&b, "{");
        extJsonPutKey(&b, 5, true, "frame");
        extJsonPutNumber(&b, ids[i]);
        extJsonPutKey(&b, 5, false, "time");
        extJsonPutNumber(&b, kTime);
        extJsonPutKey(&b, 5, false, "x");
        extJsonPutNumber(&b, -(sizes[i].w / 2)); // the feet at the actor's tile position: the picture's bottom middle
        extJsonPutKey(&b, 5, false, "y");
        extJsonPutNumber(&b, -sizes[i].h);
        extJsonPutClose(&b, 4, 1, '}');
    }
    extJsonPutClose(&b, 3, 1, ']');
    extJsonPutClose(&b, 2, 1, '}');
    extJsonPutClose(&b, 1, 1, ']');
    extJsonPutKey(&b, 1, false, "sets");
    extJsonBufPut(&b, "[");
    static const struct {
        int id;
        const char *name;
    } kPoses[] = {{1, "STAND"}, {4, "WALK"}, {5, "RUN"}, {6, "STOP"}}; // sprite_data.c kSetNames: the poses an actor asks for first; all show this one animation
    for (size_t i = 0; i < sizeof kPoses / sizeof *kPoses; i++) {
        extJsonPutSep(&b, 2, i == 0);
        extJsonBufPut(&b, "{");
        extJsonPutKey(&b, 3, true, "id");
        extJsonPutNumber(&b, kPoses[i].id);
        extJsonPutKey(&b, 3, false, "name");
        extJsonPutString(&b, kPoses[i].name);
        extJsonPutKey(&b, 3, false, "animations");
        extJsonBufPut(&b, "[");
        extJsonPutNumber(&b, animId);
        extJsonBufPut(&b, "]");
        extJsonPutClose(&b, 2, 1, '}');
    }
    extJsonPutClose(&b, 1, 1, ']');
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    if (b.failed) {
        extJsonBufFree(&b);
        why = tr("out of memory");
        return false;
    }
    const std::string file = (dir / "sprite.json").string();
    {
        std::ofstream f(file, std::ios::binary | std::ios::trunc);
        if (!f) {
            extJsonBufFree(&b);
            why = trf("could not write %s", file.c_str());
            return false;
        }
        f.write(b.data, static_cast<std::streamsize>(b.len));
    }
    extJsonBufFree(&b);
    // the game's own parser reads the folder; when it refuses, no half-made file stays behind
    char w[240] = "";
    SprBank *bank = sprBankNew();
    SprInfo info{};
    const bool ok = bank != nullptr && sprBankAddDir(bank, folder.c_str(), &info, w, sizeof w) == 0;
    sprBankFree(bank);
    if (!ok) {
        fs::remove(file, ec);
        why = w[0] != 0 ? w : tr("out of memory");
        return false;
    }
    return true;
}

std::vector<std::string> animSpriteCandidates(const std::string &modDir) {
    std::vector<std::string> out;
    std::error_code ec;
    if (modDir.empty()) return out;
    for (const auto &e : fs::directory_iterator(fs::path(modDir) / "sprites", ec)) {
        if (!e.is_directory(ec) || fs::exists(e.path() / "sprite.json", ec)) continue;
        if (!folderPngs(e.path().string()).empty()) out.push_back(e.path().filename().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}
