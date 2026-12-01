// The named frames of the field's common sprite sheet; see emotes.h.
//
// EVIDENCE. Every frame below was composed from the player's export (images/field/fieldcom/02_00.png + .json) with its TRUE palette: the piece's "palette" field "col,row"
// says the 16 colours are the halfwords of PNG row `row` starting at halfword `col` (15-bit, 0 = transparent), the same decoding kickTreeCompose has always used; the
// pieces drawn for a frame are the ones whose "frames" list holds it. The names are what the composed pictures show, plus how the code uses them:
//
//   FIELDSTG_triggerAnims (data/fieldstg.c) rows = balloon animations; FIELDSTG_createBalloon(kind, anim, id) (balloon.c) starts one, and the script commands 803..806
//   (FIELDSTG_balloonCommand) reach only anims 0 (command 0x325, 805) and 1 (0x327, 807); 0x326 (806) closes. The port's own balloon (pc/field/balloon.c) also reads
//   the command 1024 + n as anim n (W9 U4), so a script can show every row below. The pop frames 50-55 are plain white shapes (a dot, a
//   tall and a wide rounded rectangle and a speech bubble): the bubble opens before the picture shows.
//   row 0  frame 0      a red exclamation mark                                   (anim 0: what a script's style 0 shows)
//   row 1  frames 1, 2  a grey scribble, two frames, dark outline                (anim 1: style 1; the owner's "black thing when confused")
//   row 2  frames 3, 4  a ladder with arrows                                     (the climb prompt)
//   row 3  frames 5-7   blue squiggles that fade, then pop frame 0x35 (53)       (no stage creates it)
//   row 4  frames 8, 9  an orange block with a handle                            (the drop prompt)
//   row 5  frames 10-11 a blue dotted arc with an arrow head                     (the gauge prompt)
//   rows 6-9 frames 16/17, 14/15, 12/13, 18/19: a red arrow in perspective, four diagonal facings (the exit arrows)
//   row 10 frames 0x45, 0x46 (69, 70): a red arrow pointing up                   (the exit up arrow)
//   frames 20-34: yellow-green rings (3 facings x 5 phases); not explored.
//
//   The player's icon (the "satellite": actor_icon.c FIELDSTG_updateActorIcon, FIELDSTG_iconAnims) uses frames 35-49 (0x23-0x31), 16x16, palette row 252. Substate 0
//   loops 35-38, a small four-colour spark; the flashes are 39-49 (a bright star burst that grows and fades). Substates 1 and 3 play SOUND_ITEM_GET: 1 flashes and
//   keeps flickering, 3 flashes and goes back to the idle spark, 2 is a silent settle back to idle. The field commands 813 + 824/825/842 (FIELD_COMMAND_ICON1/2/3 =
//   0x338/0x339/0x34A) set the substate 1/2/3.
//
//   Character 287 (p174piyo) is not part of this sheet: its own sprite shows three yellow chicks circling (a 24x24 animation, 33 px over the feet) and the scripts play
//   SOUND_PIYOPIYO with it (actor_kinds.cpp).
#include "emotes.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <SDL_opengl.h>

#include <map>

#include "art_image.h"
#include "art_import.h"
#include "card_face.h"
#include "catalogue.h"
#include "i18n.h"
#include "kick_tree.h"
#include "stage_view.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_write.h"
#include "../core/stage_codes.h"
#include "../core/stage_vocab.h"
#include "../core/image_read.h"
#include "../shim/emote_mods.h"
#include "../shim/jpeg_read.h"
#include "../shim/mods.h"
}
#include "behaviour.h"

const std::vector<BalloonRow> &balloonRows() {
    static const std::vector<BalloonRow> rows = {
        {0, {0, -1, -1, -1}, TR_NOOP("Red exclamation mark"), 0},
        {1, {1, 2, -1, -1}, TR_NOOP("Grey scribble (confusion)"), 1},
        {2, {3, 4, -1, -1}, TR_NOOP("Ladder prompt"), 2},
        {3, {5, 6, 7, -1}, TR_NOOP("Blue squiggles (no stage uses them)"), 3},
        {4, {8, 9, -1, -1}, TR_NOOP("Drop prompt (orange block)"), 4},
        {5, {10, 11, -1, -1}, TR_NOOP("Gauge prompt (blue dotted arc)"), 5},
        {6, {16, 17, -1, -1}, TR_NOOP("Red exit arrow, facing 1"), 6},
        {7, {14, 15, -1, -1}, TR_NOOP("Red exit arrow, facing 2"), 7},
        {8, {12, 13, -1, -1}, TR_NOOP("Red exit arrow, facing 3"), 8},
        {9, {18, 19, -1, -1}, TR_NOOP("Red exit arrow, facing 4"), 9},
        {10, {69, 70, -1, -1}, TR_NOOP("Red up arrow"), 10},
    };
    return rows;
}

const std::vector<ScriptedEffect> &scriptedEffects() {
    // The same sentence for every balloon: the picture is the "style" of the row.
    static const char *balloonUse = TR_NOOP("In an event script add a \"balloon\" row: character = who it floats over, style = this picture. Close it with \"balloon-close\".");
    static const std::vector<ScriptedEffect> list = {
        {TR_NOOP("Balloon: red exclamation mark"), balloonUse, 0, true, 0},
        {TR_NOOP("Balloon: grey scribble (confusion)"), balloonUse, 1, true, 1},
        {TR_NOOP("Balloon: ladder prompt"), balloonUse, 3, true, 2},
        {TR_NOOP("Balloon: blue squiggles"), balloonUse, 5, true, 3},
        {TR_NOOP("Balloon: drop prompt (orange block)"), balloonUse, 8, true, 4},
        {TR_NOOP("Balloon: gauge prompt (blue dotted arc)"), balloonUse, 10, true, 5},
        {TR_NOOP("Balloon: red exit arrow, facing 1"), balloonUse, 16, true, 6},
        {TR_NOOP("Balloon: red exit arrow, facing 2"), balloonUse, 14, true, 7},
        {TR_NOOP("Balloon: red exit arrow, facing 3"), balloonUse, 12, true, 8},
        {TR_NOOP("Balloon: red exit arrow, facing 4"), balloonUse, 18, true, 9},
        {TR_NOOP("Balloon: red up arrow"), balloonUse, 69, true, 10},
        {TR_NOOP("The satellite: idle spark"), TR_NOOP("It follows the player by itself in the stages before the new-game start; nothing to place."), 35, false, -1},
        {TR_NOOP("The satellite: item flash"), TR_NOOP("In an event script add an \"item-signal\" row; in a talk's actions use the special action that shows the item-received icon. It exists only in stages before the new-game start."), 46, true, -1},
    };
    return list;
}

// The names core/stage_vocab.c gives the field commands, listed here so the strings check reads them (presetChoiceName translates them).
const char *const kFieldCommandNames[] = {
    TR_NOOP("Halt the partners (they stop following)"),
    TR_NOOP("Hide the map elements of group 0"),
    TR_NOOP("Hide the map elements of group 1"),
    TR_NOOP("Hide the map elements of group 2"),
    TR_NOOP("Hide the map elements of group 3"),
    TR_NOOP("Hide the map elements of group 4"),
    TR_NOOP("Hide the map elements of group 5"),
    TR_NOOP("Show the map elements of group 0"),
    TR_NOOP("Show the map elements of group 1"),
    TR_NOOP("Show the map elements of group 2"),
    TR_NOOP("Show the map elements of group 3"),
    TR_NOOP("Show the map elements of group 4"),
    TR_NOOP("Show the map elements of group 5"),
    TR_NOOP("Shake the camera"),
    TR_NOOP("Stop shaking the camera"),
    TR_NOOP("Search the event spot"),
    TR_NOOP("Sound INFO_SIG"),
    TR_NOOP("Sound WEAR_OFF"),
    TR_NOOP("Sound DEMO_BGM"),
    TR_NOOP("Sound SE000002"),
    TR_NOOP("Sound BEAM_SHT"),
    TR_NOOP("Sound SWITCH02"),
    TR_NOOP("Sound MASK_SET"),
    TR_NOOP("Sound BM_ERASE"),
    TR_NOOP("Sound LD_ERASE"),
    TR_NOOP("Sound TRAP_OFF"),
    TR_NOOP("Sound SAVEDEMO"),
    TR_NOOP("Sound SWITCH03"),
    TR_NOOP("Sound SN_ENTRY"),
    TR_NOOP("Sound SN_ERASE"),
    TR_NOOP("Sound TELEPORT"),
    TR_NOOP("Sound BULB_003"),
    TR_NOOP("Sound GONDRA_S"),
    TR_NOOP("Sound PIYOPIYO"),
    TR_NOOP("Sound COMCD103"),
    TR_NOOP("Sound COMCD201"),
    TR_NOOP("Sound COMCD111"),
    TR_NOOP("Sound SWITCH01"),
    TR_NOOP("Sound GAYALOOP (continuous)"),
    TR_NOOP("Stop sound GAYALOOP"),
    TR_NOOP("Sound PLAYER11 (continuous)"),
    TR_NOOP("Stop sound PLAYER11"),
    TR_NOOP("Sound BEAM_HIT (continuous)"),
    TR_NOOP("Stop sound BEAM_HIT"),
    TR_NOOP("Sound COMCD115 (continuous)"),
    TR_NOOP("Stop sound COMCD115"),
    nullptr,
};

std::string presetChoiceName(const char *label, long value) {
    (void)kFieldCommandNames;
    const std::string l = label != nullptr ? label : "";
    if (l == "style") {
        if (value == 0) return tr("red exclamation mark");
        if (value == 1) return tr("grey scribble");
        const std::vector<BalloonRow> &rows = balloonRows();
        if (value >= 2 && value < static_cast<long>(rows.size())) return tr(rows[static_cast<size_t>(value)].name);
        if (emoteOfStyle(value) >= 0) return emoteDisplayName(emoteOfStyle(value));
        return std::to_string(value);
    }
    if (l == "balloon") return trf("balloon %ld", value - 802);
    if (l == "field command") return scvFieldCommandName(static_cast<int>(value)) != nullptr ? tr(scvFieldCommandName(static_cast<int>(value))) : std::to_string(value);
    if (l == "direction") return value == 0 ? tr("the lift goes up") : value == 1 ? tr("the lift goes down") : std::to_string(value);
    if (l == "signal") {
        if (value == 1) return tr("flash with the item sound, keeps flickering");
        if (value == 2) return tr("silent settle back to idle");
        if (value == 3) return tr("flash with the item sound, then idle");
    }
    return std::to_string(value);
}

namespace {

struct UseScan {
    std::vector<EmoteUse> *out;
    std::string stage;
};

bool isWord(const ExtJson &j, const char *w) { return j.t == 1 && j.str != nullptr && std::strcmp(j.str, w) == 0; }

// Looks for the rows in `j`; `top` is the member of the stage's root the walk is in, `owner` the nearest enclosing object's id and `pos` the place in the list.
void scanUses(const ExtJson &j, const std::string &top, const std::string &owner, int pos, UseScan &sc) {
    if (j.t == 4) {
        // a mod's own balloon: ["command", 803, "<mod>:<name>", <character>]
        if (j.n == 4 && isWord(j.v[0], "command") && j.v[1].t == 0 && j.v[2].t == 1 && j.v[2].str != nullptr && j.v[3].t == 0) {
            const int idx = emModsFind(j.v[2].str);
            if (idx >= 0) {
                EmoteUse u;
                u.stage = sc.stage;
                u.row = pos;
                if (top == "events") u.event = owner;
                else u.actor = owner;
                u.kind = 0;
                u.character = static_cast<long>(j.v[3].num);
                u.style = static_cast<int>(kEmoteStyleFirst) + idx;
                sc.out->push_back(u);
            }
            return;
        }
        if (j.n == 4 && isWord(j.v[0], "command") && j.v[1].t == 0 && j.v[2].t == 0 && j.v[3].t == 0) {
            long args[3];
            const char *name = scvPresetFromRaw(static_cast<long>(j.v[1].num), static_cast<long>(j.v[2].num), static_cast<long>(j.v[3].num), args);
            if (name != nullptr) {
                EmoteUse u;
                u.stage = sc.stage;
                u.row = pos;
                if (top == "events") u.event = owner;
                else u.actor = owner;
                const std::string n = name;
                if (n == SCV_PRESET_BALLOON) u.kind = 0, u.character = args[0], u.style = static_cast<int>(args[1]);
                else if (n == SCV_PRESET_BALLOON_CLOSE) u.kind = 1, u.character = args[0];
                else if (n == SCV_PRESET_ITEM_SIGNAL) u.kind = 2;
                else return; // the field, lift and stage commands show no emote
                sc.out->push_back(u);
            }
            return;
        }
        if (j.n >= 2 && isWord(j.v[0], "special") && (isWord(j.v[1], "0x13") || isWord(j.v[1], "0X13") || (j.v[1].t == 0 && j.v[1].num == 19))) {
            EmoteUse u;
            u.stage = sc.stage;
            u.row = pos;
            u.kind = 3;
            if (top == "events") u.event = owner;
            else u.actor = owner;
            sc.out->push_back(u);
            return;
        }
        for (int i = 0; i < j.n; i++) scanUses(j.v[i], top, owner, i + 1, sc);
        return;
    }
    if (j.t != 2) return;
    std::string id = owner;
    const ExtJson *own = extJsonGet(&j, "id");
    if (own != nullptr && own->t == 1 && own->str != nullptr) id = own->str;
    else if (own != nullptr && own->t == 0) id = std::to_string(static_cast<long>(own->num));
    for (int i = 0; i < j.n; i++) {
        // a member of the root names where the walk is; deeper objects keep it ("events": {"add": [...]} of a patch)
        scanUses(j.v[i], top.empty() ? std::string(j.keys[i]) : top, id, 0, sc);
    }
}

} // namespace

std::vector<EmoteUse> emoteUsesInJson(const std::string &json, const std::string &stage) {
    std::vector<EmoteUse> out;
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(json.data()), json.size(), &j) != 0) return out;
    UseScan sc{&out, stage};
    scanUses(j, "", "", 0, sc);
    extJsonFree(&j);
    return out;
}

std::vector<EmoteUse> emoteUsesOfMod(const std::string &modDir) {
    namespace fs = std::filesystem;
    std::vector<EmoteUse> out;
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(modDir) / "stages", ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) names.push_back(it->path().filename().string());
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        std::ifstream f(fs::path(modDir) / "stages" / n / "stage.json", std::ios::binary);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        const std::vector<EmoteUse> part = emoteUsesInJson(ss.str(), n);
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

std::string emoteUseText(const EmoteUse &u) {
    switch (u.kind) {
    case 0: return trf("Balloon \"%s\" over character %ld", presetChoiceName("style", u.style).c_str(), u.character);
    case 1: return trf("Closes the balloon over character %ld", u.character);
    case 2: return tr("The satellite flashes (item signal)");
    default: return tr("The satellite flashes (the got-it icon of a talk)");
    }
}

int emoteUseCount(const std::vector<EmoteUse> &uses, const ScriptedEffect &e) {
    int n = 0;
    for (const EmoteUse &u : uses) {
        if (e.style >= 0) n += u.kind == 0 && u.style == e.style;
        else if (std::strcmp(e.name, "The satellite: item flash") == 0) n += u.kind == 2 || u.kind == 3;
    }
    return n;
}

int emoteModUseCount(const std::vector<EmoteUse> &uses, int index) {
    int n = 0;
    for (const EmoteUse &u : uses) n += u.kind == 0 && u.style == static_cast<int>(kEmoteStyleFirst) + index;
    return n;
}

namespace {
int gEmoteGeneration = 0; // counts the reads of the registry: a texture made from an older one is stale
}

void emotesReload() {
    emModsLoad();
    gEmoteGeneration++;
}

long emoteStyleCount() {
    return kEmoteStyleFirst + emModsCount();
}

int emoteOfStyle(long style) {
    return style >= kEmoteStyleFirst && style < kEmoteStyleFirst + emModsCount() ? static_cast<int>(style - kEmoteStyleFirst) : -1;
}

std::string emoteDisplayName(int index) {
    const EmEmote *e = emModsAt(index);
    if (e == nullptr) return std::to_string(kEmoteStyleFirst + index);
    const char *label = i18nLanguage() == StudioLang::Spanish && e->label[1][0] != '\0' ? e->label[1] : e->label[0];
    return std::string(label) + " (" + e->mod + ")";
}

bool emoteFrameRgba(int index, int frame, int &w, int &h, std::vector<uint8_t> &rgba) {
    const EmEmote *e = emModsAt(index);
    if (e == nullptr || frame < 0 || frame >= e->nframes) return false;
    const PaArt &a = e->art[frame];
    w = a.w;
    h = a.h;
    rgba.assign(static_cast<size_t>(w) * h * 4, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const unsigned nib = (a.img[static_cast<size_t>(y) * a.rowHw + x / 4] >> ((x & 3) * 4)) & 0xF;
            const unsigned c = a.pal[nib];
            uint8_t *o = &rgba[(static_cast<size_t>(y) * w + x) * 4];
            if (nib == 0 || c == 0) continue; // index 0 and a 0 colour are the clear one (an opaque black is 0x8000)
            o[0] = static_cast<uint8_t>((c & 31) * 255 / 31);
            o[1] = static_cast<uint8_t>(((c >> 5) & 31) * 255 / 31);
            o[2] = static_cast<uint8_t>(((c >> 10) & 31) * 255 / 31);
            o[3] = 255;
        }
    return true;
}

namespace {
std::map<long, unsigned> gEmoteTextures; // index * 100 + frame
int gEmoteTexturesGeneration = -1;
} // namespace

unsigned emoteFrameTexture(int index, int frame, int &w, int &h) {
    const EmEmote *e = emModsAt(index);
    if (e == nullptr) return 0;
    if (gEmoteTexturesGeneration != gEmoteGeneration) { // the registry was read again: the old pictures are gone
        for (const auto &kv : gEmoteTextures) glDeleteTextures(1, &kv.second);
        gEmoteTextures.clear();
        gEmoteTexturesGeneration = gEmoteGeneration;
    }
    const long key = static_cast<long>(index) * 100 + frame;
    std::vector<uint8_t> rgba;
    if (!emoteFrameRgba(index, frame, w, h, rgba)) return 0;
    auto it = gEmoteTextures.find(key);
    if (it != gEmoteTextures.end()) return it->second;
    unsigned tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    gEmoteTextures[key] = tex;
    return tex;
}

namespace {
bool readFileBytes(const std::string &path, std::vector<uint8_t> &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return true;
}
} // namespace

bool emoteSourceLoad(const std::string &path, EmoteSource &out, std::string &why) {
    out = EmoteSource();
    std::vector<uint8_t> bytes;
    if (!readFileBytes(path, bytes) || bytes.size() < 8) { why = trf("could not read %s", path.c_str()); return false; }
    char e[160] = "";
    if (bytes[0] == 'G' && bytes[1] == 'I' && bytes[2] == 'F') {
        ImgFrame *fr = nullptr;
        int n = 0;
        if (imgDecodeGif(bytes.data(), bytes.size(), &fr, &n, e, sizeof e) != 0) { why = std::string(tr("This GIF cannot be read:")) + " " + e; return false; }
        const int keep = n > EM_FRAMES_MAX ? EM_FRAMES_MAX : n;
        for (int k = 0; k < keep; k++) {
            const int at = keep == n ? k : static_cast<int>((static_cast<long>(k) * n) / keep); // evenly spread frames when the GIF has too many
            FaceSource f;
            f.w = fr[at].w;
            f.h = fr[at].h;
            f.rgba.assign(fr[at].rgba, fr[at].rgba + static_cast<size_t>(f.w) * f.h * 4);
            out.frames.push_back(std::move(f));
            // the time a frame stays: its own delay, plus the delays of the frames dropped after it, converted at 60 ticks a second
            const int next = keep == n ? at + 1 : static_cast<int>((static_cast<long>(k + 1) * n) / keep);
            int cs = 0;
            for (int j = at; j < next && j < n; j++) cs += fr[j].delayCs > 0 ? fr[j].delayCs : 10;
            out.time.push_back(std::clamp((cs * 60 + 50) / 100, 1, 255));
        }
        if (keep != n) out.note = trf("The GIF has %d frames: %d evenly spread ones were kept.", n, keep);
        imgFramesFree(fr, n);
        return true;
    }
    FaceSource one;
    if (bytes[0] == 0xFF && bytes[1] == 0xD8) {
        uint8_t *rgb = nullptr;
        int w = 0, h = 0;
        if (jpegDecodeRgb24(bytes.data(), bytes.size(), &rgb, &w, &h, e, sizeof e) != 0) { why = std::string(tr("This JPEG cannot be read:")) + " " + e; return false; }
        one.w = w;
        one.h = h;
        one.rgba.assign(static_cast<size_t>(w) * h * 4, 255);
        for (size_t i = 0; i < static_cast<size_t>(w) * h; i++) std::memcpy(&one.rgba[i * 4], rgb + i * 3, 3);
        std::free(rgb);
    } else if (bytes[0] == 'B' && bytes[1] == 'M') {
        ImgFrame f;
        if (imgDecodeBmp(bytes.data(), bytes.size(), &f, e, sizeof e) != 0) { why = std::string(tr("This BMP cannot be read:")) + " " + e; return false; }
        one.w = f.w;
        one.h = f.h;
        one.rgba.assign(f.rgba, f.rgba + static_cast<size_t>(f.w) * f.h * 4);
        std::free(f.rgba);
    } else if (!cardFaceReadPng(bytes, one, why)) {
        return false;
    }
    out.frames.push_back(std::move(one));
    out.time.push_back(20);
    return true;
}

bool emoteFitFrame(const FaceSource &src, bool fit, FaceSource &out, std::string &why) {
    if (src.w < 1 || src.h < 1) { why = tr("The picture is empty."); return false; }
    if (src.w != EM_W || src.h != EM_H) {
        if (!fit) { why = trf("The picture must be exactly %dx%d pixels (the size of the game's balloon pictures), not %dx%d.", EM_W, EM_H, src.w, src.h); return false; }
    }
    out.w = EM_W;
    out.h = EM_H;
    out.rgba.assign(static_cast<size_t>(EM_W) * EM_H * 4, 0);
    if (src.w == EM_W && src.h == EM_H) {
        out.rgba = src.rgba;
    } else {
        // the size inside the canvas: the aspect kept; a smaller picture grows by a whole factor (crisp), a bigger one is averaged down
        const double k = std::min(static_cast<double>(EM_SAFE_W) / src.w, static_cast<double>(EM_SAFE_H) / src.h); // into the safe ink area, so the bubble's rim stays visible
        int dw, dh;
        if (k >= 1.0) {
            const int f = static_cast<int>(k);
            dw = src.w * f;
            dh = src.h * f;
        } else {
            dw = std::max(1, static_cast<int>(src.w * k + 0.5));
            dh = std::max(1, static_cast<int>(src.h * k + 0.5));
        }
        const int ox = EM_SAFE_X + (EM_SAFE_W - dw) / 2, oy = EM_SAFE_Y + (EM_SAFE_H - dh) / 2;
        for (int y = 0; y < dh; y++)
            for (int x = 0; x < dw; x++) {
                // the source rectangle this pixel covers (a pixel of an enlargement covers part of one: nearest)
                const double x0 = static_cast<double>(x) * src.w / dw, x1 = static_cast<double>(x + 1) * src.w / dw, y0 = static_cast<double>(y) * src.h / dh, y1 = static_cast<double>(y + 1) * src.h / dh;
                double r = 0, g = 0, b = 0, a = 0, wsum = 0;
                for (int sy = static_cast<int>(y0); sy < std::min(src.h, static_cast<int>(std::ceil(y1))); sy++)
                    for (int sx = static_cast<int>(x0); sx < std::min(src.w, static_cast<int>(std::ceil(x1))); sx++) {
                        const double wx = std::min<double>(sx + 1, x1) - std::max<double>(sx, x0), wy = std::min<double>(sy + 1, y1) - std::max<double>(sy, y0), wt = wx * wy;
                        const uint8_t *p = &src.rgba[(static_cast<size_t>(sy) * src.w + sx) * 4];
                        r += p[0] * p[3] * wt; // colours are weighted by alpha so a clear edge does not darken the icon
                        g += p[1] * p[3] * wt;
                        b += p[2] * p[3] * wt;
                        a += p[3] * wt;
                        wsum += wt;
                    }
                uint8_t *o = &out.rgba[(static_cast<size_t>(oy + y) * EM_W + ox + x) * 4];
                if (wsum <= 0 || a <= 0) continue;
                o[0] = static_cast<uint8_t>(r / a + 0.5);
                o[1] = static_cast<uint8_t>(g / a + 0.5);
                o[2] = static_cast<uint8_t>(b / a + 0.5);
                o[3] = static_cast<uint8_t>(a / wsum);
            }
    }
    for (size_t i = 3; i < out.rgba.size(); i += 4) out.rgba[i] = out.rgba[i] >= 128 ? 255 : 0; // clear or opaque: a palette has no partial alpha
    return true;
}

int emoteInkOutsideSafe(const std::vector<uint8_t> &rgba) {
    int n = 0;
    for (int y = 0; y < EM_H; y++)
        for (int x = 0; x < EM_W; x++)
            if (rgba[(static_cast<size_t>(y) * EM_W + x) * 4 + 3] != 0 && (x < EM_SAFE_X || x >= EM_SAFE_X + EM_SAFE_W || y < EM_SAFE_Y || y >= EM_SAFE_Y + EM_SAFE_H)) n++;
    return n;
}

unsigned emoteRgbaTexture(const std::vector<uint8_t> &rgba, int w, int h) {
    unsigned tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return tex;
}

bool emoteCreate(const std::string &mod, const std::string &key, const std::string &eng, const std::string &es, const std::vector<FaceSource> &frames, const std::vector<int> &times, bool fit,
                 std::string &err) {
    namespace fs = std::filesystem;
    if (!extValidKey(key.c_str())) { err = tr("The name is 1 to 48 characters of a-z, 0-9, - and _."); return false; }
    if (eng.empty() || eng.size() > 90 || es.size() > 90) { err = tr("The English name is needed (up to 90 bytes); the Spanish one is optional."); return false; }
    if (frames.empty() || frames.size() > EM_FRAMES_MAX || times.size() != frames.size()) { err = trf("An emote has 1 to %d pictures.", EM_FRAMES_MAX); return false; }
    const std::string modDir = artModDir(mod);
    if (modDir.empty()) { err = tr("The Studio does not know that mod."); return false; }
    const fs::path dir = fs::path(modDir) / "emotes" / key;
    std::error_code ec;
    if (fs::exists(dir, ec)) { err = trf("The mod already has an emote called %s.", key.c_str()); return false; }
    // 1. every picture is fitted and reduced before anything is written
    std::vector<std::vector<uint8_t>> pngs;
    for (size_t i = 0; i < frames.size(); i++) {
        if (times[i] < 1 || times[i] > 255) { err = trf("Picture %d: the time is 1 to 255.", static_cast<int>(i) + 1); return false; }
        FaceSource src;
        std::string why;
        if (!emoteFitFrame(frames[i], fit, src, why)) { err = trf("Picture %d: %s", static_cast<int>(i) + 1, why.c_str()); return false; }
        ArtTarget t;
        t.w = EM_W;
        t.h = EM_H;
        t.maxColours = EM_COLOURS; // the game's icons are 16 colours with index 0 clear
        t.reserveClear = true;
        t.crop = false;
        ArtImage img;
        std::vector<uint8_t> png;
        if (!artReduce(src, t, img, why) || !artEncodePng(img, 4, png, why)) { err = trf("Picture %d: %s", static_cast<int>(i) + 1, why.c_str()); return false; }
        pngs.push_back(std::move(png));
    }
    // 2. the folder
    fs::create_directories(dir, ec);
    if (ec) { err = trf("Could not make %s", dir.string().c_str()); return false; }
    ExtJsonBuf b = ExtJsonBuf();
    extJsonBufPut(&b, "{\n  \"format\": \"emote-v1\",\n  \"name\": {\n    \"eng\": ");
    extJsonPutString(&b, eng.c_str());
    if (!es.empty()) {
        extJsonBufPut(&b, ",\n    \"es-419\": ");
        extJsonPutString(&b, es.c_str());
    }
    extJsonBufPut(&b, "\n  },\n  \"frames\": [");
    for (size_t i = 0; i < frames.size(); i++) {
        const std::string file = std::to_string(i) + ".png";
        extJsonBufPut(&b, i ? ", " : "");
        extJsonPutString(&b, file.c_str());
        std::ofstream out(dir / file, std::ios::binary);
        out.write(reinterpret_cast<const char *>(pngs[i].data()), static_cast<std::streamsize>(pngs[i].size()));
        if (!out) { err = trf("Could not write %s", file.c_str()); extJsonBufFree(&b); fs::remove_all(dir, ec); return false; }
    }
    extJsonBufPut(&b, "],\n  \"time\": [");
    for (size_t i = 0; i < frames.size(); i++) {
        extJsonBufPut(&b, i ? ", " : "");
        extJsonPutNumber(&b, times[i]);
    }
    extJsonBufPut(&b, "]\n}\n");
    {
        std::ofstream out(dir / "emote.json", std::ios::binary);
        if (b.failed || b.data == nullptr) { err = tr("Out of memory."); extJsonBufFree(&b); fs::remove_all(dir, ec); return false; }
        out.write(b.data, static_cast<std::streamsize>(b.len));
    }
    extJsonBufFree(&b);
    // 3. the loader's own check: the emote must be in the registry
    emotesReload();
    if (emModsFind((mod + ":" + key).c_str()) < 0) {
        err = tr("The game's loader did not accept the new emote (validate the mod to see the reason).");
        fs::remove_all(dir, ec);
        emotesReload();
        return false;
    }
    return true;
}

namespace {

void putRgb(std::vector<unsigned char> &img, int w, int x, int y, const unsigned char *c) {
    unsigned char *o = &img[(static_cast<size_t>(y) * w + x) * 3];
    o[0] = c[0]; o[1] = c[1]; o[2] = c[2];
}

} // namespace

bool emoteSheetWrite(const std::string &dataDir, const std::string &pngPath, std::string &why) {
    std::vector<int> frames;
    for (int f = 0; f <= 55; f++) frames.push_back(f);
    for (int f = 65; f <= 70; f++) frames.push_back(f);
    const int cols = 12, cw = 48, ch = 56, scale = 3; // a cell: 48 x 56 source pixels around the frame's point (24, 44), shown 3 times as large
    const int rows = (static_cast<int>(frames.size()) + cols - 1) / cols, W = cols * cw * scale, H = rows * ch * scale;
    std::vector<unsigned char> img(static_cast<size_t>(W) * H * 3);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const unsigned char bg[3] = {static_cast<unsigned char>(((x / (cw * scale) + y / (ch * scale)) & 1) ? 52 : 60), 58, 70};
            putRgb(img, W, x, y, bg);
        }
    int placed = 0;
    for (size_t i = 0; i < frames.size(); i++) {
        KickTreeImage im;
        std::string r;
        if (!fieldComFrameCompose(dataDir, frames[i], im, r)) {
            if (placed == 0 && i + 1 == frames.size()) { why = r; return false; }
            continue;
        }
        placed++;
        const int cx = static_cast<int>(i % cols) * cw + 24, cy = static_cast<int>(i / cols) * ch + 44;
        for (int y = 0; y < im.h; y++)
            for (int x = 0; x < im.w; x++) {
                const unsigned char *p = &im.rgba[(static_cast<size_t>(y) * im.w + x) * 4];
                if (p[3] == 0) continue;
                const int sx = (cx + x - im.originX) * scale, sy = (cy + y - im.originY) * scale;
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++)
                        if (sx + dx >= 0 && sx + dx < W && sy + dy >= 0 && sy + dy < H) putRgb(img, W, sx + dx, sy + dy, p);
            }
    }
    if (placed == 0) { why = "the export has no common sprite sheet"; return false; }
    uint8_t *png = nullptr;
    size_t len = 0;
    if (pngWriteRgb(img.data(), W, H, &png, &len) != 0) { why = "the sheet could not be encoded"; return false; }
    FILE *f = std::fopen(pngPath.c_str(), "wb");
    const bool ok = f != nullptr && std::fwrite(png, 1, len, f) == len;
    if (f != nullptr) std::fclose(f);
    std::free(png);
    if (!ok) why = "cannot write " + pngPath;
    return ok;
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// The share of the opaque pixels of a composed frame that are "mostly red" (r high, g and b low): the red "!" and the exit arrows.
int redPixels(const KickTreeImage &im) {
    int n = 0;
    for (size_t i = 0; i + 3 < im.rgba.size(); i += 4)
        if (im.rgba[i + 3] != 0 && im.rgba[i] > 150 && im.rgba[i + 1] < 70 && im.rgba[i + 2] < 70) n++;
    return n;
}

} // namespace

bool runEmotesTest(StageView &v, std::string &err) {
    // 1. An original stage's rows: every raw balloon / icon row shows with its preset name, and compiles back to the very same raw row.
    int balloons[2] = {0, 0}, closes = 0, signals = 0, raws = 0, events = 0, named = 0;
    for (int e = 0; e < v.stage.events.n; e++) {
        const CoreItem &ev = v.stage.events.v[e];
        const ExtJson *list = extJsonGet(&ev.rest, "script");
        if (list == nullptr || list->t != 4) continue;
        events++;
        const EventScript es = scriptOf(ev);
        if (es.rows.size() + 1 != static_cast<size_t>(list->n)) return fail(err, std::string("event ") + ev.id + ": the script lost or gained rows");
        for (int i = 0; i + 1 < list->n; i++) {
            const ExtJson &raw = list->v[i];
            const Row &shown = es.rows[static_cast<size_t>(i)];
            long w[3] = {0, 0, 0}, a[3];
            const bool command = raw.t == 4 && raw.n == 4 && raw.v[0].t == 1 && std::string(raw.v[0].str) == "command";
            for (int k = 1; command && k < 4; k++) w[k - 1] = static_cast<long>(raw.v[k].num);
            const char *name = command ? scvPresetFromRaw(w[0], w[1], w[2], a) : nullptr;
            if (name == nullptr) {
                if (shown.kind() == SCV_PRESET_BALLOON || shown.kind() == SCV_PRESET_BALLOON_CLOSE || shown.kind() == SCV_PRESET_ITEM_SIGNAL || shown.kind() == SCV_PRESET_FIELD_COMMAND || shown.kind() == SCV_PRESET_LIFT || shown.kind() == SCV_PRESET_STAGE_COMMAND)
                    return fail(err, std::string("event ") + ev.id + ": row " + std::to_string(i) + " got a preset name without matching one");
                if (command && w[0] >= 803 && w[0] <= 806) raws++; // a balloon row that is not a preset stays raw
                if (command && w[0] == 813 && shown.kind() != "command") return fail(err, "a command 813 row that is no field command lost its raw form");
                continue;
            }
            if (shown.kind() != name) return fail(err, std::string("event ") + ev.id + ": row " + std::to_string(i) + " is not shown as " + name + " but as " + shown.kind());
            const Row back = scriptRowToRaw(shown);
            if (rowJson(back) != rowJson(scriptRowToRaw(scriptRowFromRaw(back)))) return fail(err, "the named row does not compile to a stable raw row");
            char want[120];
            std::snprintf(want, sizeof want, "[\"command\", %ld, %ld, %ld]", w[0], w[1], w[2]);
            if (rowJson(back) != want) return fail(err, std::string("event ") + ev.id + ": " + name + " compiles to " + rowJson(back) + ", not " + want);
            if (std::string(name) == SCV_PRESET_BALLOON) balloons[a[1] ? 1 : 0]++;
            else if (std::string(name) == SCV_PRESET_BALLOON_CLOSE) closes++;
            else if (std::string(name) == SCV_PRESET_ITEM_SIGNAL) signals++;
            else named++;
        }
    }
    if (events == 0) return fail(err, "the opened stage has no event script (open original:s210)");
    std::printf("studio: emotes: %d events: %d balloons (style 0) + %d (style 1), %d closes, %d item signals and %d field, lift or stage commands shown by name, every one compiles to its raw row; %d balloon rows stay raw\n", events,
                balloons[0], balloons[1], closes, signals, named, raws);
    if (balloons[0] + balloons[1] + closes + signals == 0) return fail(err, "no balloon or item-signal row in the opened stage");

    // 2. The named frames compose with the true palette: the red "!" is red, the satellite's frames exist, every balloon row has its frames.
    const std::string dataDir = catalogue().dataDir;
    int composed = 0;
    for (const BalloonRow &r : balloonRows())
        for (int k = 0; k < 4 && r.frames[k] >= 0; k++) {
            KickTreeImage im;
            std::string why;
            if (!fieldComFrameCompose(dataDir, r.frames[k], im, why)) return fail(err, "balloon row " + std::to_string(r.row) + " frame " + std::to_string(r.frames[k]) + ": " + why);
            if (im.w <= 0 || im.pieces < 1) return fail(err, "balloon frame " + std::to_string(r.frames[k]) + " is empty");
            composed++;
        }
    for (int f = 35; f <= 49; f++) {
        KickTreeImage im;
        std::string why;
        if (!fieldComFrameCompose(dataDir, f, im, why)) return fail(err, "satellite frame " + std::to_string(f) + ": " + why);
        composed++;
    }
    KickTreeImage bang, tree;
    std::string why;
    if (!fieldComFrameCompose(dataDir, 0, bang, why) || redPixels(bang) < 20) return fail(err, "frame 0 is not the red exclamation mark (true palette row 255)");
    if (!kickTreeCompose(dataDir, tree, why) || tree.pieces < 2) return fail(err, "the kick tree no longer composes the same way: " + why);
    std::printf("studio: emotes: %d frames composed with their palette rows; frame 0 has %d red pixels; the kick tree still has %d pieces\n", composed, redPixels(bang), tree.pieces);

    // 3. The words: every effect and choice has a name and a line.
    for (const ScriptedEffect &e : scriptedEffects())
        if (e.name[0] == 0 || e.use[0] == 0) return fail(err, "a scripted effect without a name or a use line");
    if (presetChoiceName("style", 0) == "0" || presetChoiceName("balloon", 803) == "803" || presetChoiceName("signal", 3) == "3") return fail(err, "a preset choice has no name");
    for (int i = 0; i < scvFieldCommandCount(); i++)
        if (presetChoiceName("field command", i) == std::to_string(i) || presetChoiceName("field command", i).find("0x") != std::string::npos) return fail(err, "field command " + std::to_string(i) + " has no readable name");

    // 4. The sheet, for looking at it: DW3_EMOTE_SHEET=<path.png> writes it.
    if (const char *path = std::getenv("DW3_EMOTE_SHEET")) {
        if (!emoteSheetWrite(dataDir, path, why)) return fail(err, why);
        std::printf("studio: emotes: frame sheet written to %s\n", path);
    }
    std::printf("studio: emotes script ok\n");
    return true;
}
