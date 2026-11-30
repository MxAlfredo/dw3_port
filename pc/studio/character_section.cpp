// The Main character section (see character_section.h). Evidence for what it says is in emotes.cpp (the frames, composed with their true palette, and the code that
// shows them) and in include/field/field_map.h (FIELD_CHARACTER_PLAYER: the characters 1, 0x6A, 0x146 and 0x147 are the player's other characters that can lead).
#include "actor_kinds.h"
#include "character_section.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include <SDL_opengl.h>

#include "art_image.h"
#include "art_ui.h"
#include "file_dialog.h"
#include "i18n.h"
#include "icons.h"
#include "inspector.h"
#include "kick_tree.h"
#include "process_launch.h"
#include "theme.h"
#include "ui_widgets.h"

extern "C" {
#include "../core/json.h"
#include "../shim/emote_mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

std::vector<PlayerSprite> playerSprites(const std::string &dataDir, const std::string &modDir) {
    std::vector<PlayerSprite> out;
    std::ifstream f(fs::path(dataDir) / "sprites" / "characters.json", std::ios::binary);
    if (!f) return out;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return out;
    const ExtJson *chars = extJsonGet(&j, "characters");
    for (int id : {1, 2, 0x6A, 0x146, 0x147}) {
        const ExtJson *c = chars != nullptr ? extJsonGet(chars, std::to_string(id).c_str()) : nullptr;
        const ExtJson *sp = c != nullptr ? extJsonGet(c, "sprite") : nullptr;
        if (sp == nullptr || sp->t != 1 || sp->str == nullptr) continue;
        PlayerSprite p;
        p.character = id;
        p.folder = sp->str;
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(dataDir) / "sprites" / p.folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".png") p.frames++;
        p.mods = !modDir.empty() && fs::is_directory(fs::path(modDir) / "sprites" / p.folder, ec);
        out.push_back(p);
    }
    extJsonFree(&j);
    return out;
}

namespace {

// The uses of the mod of the entry, read again now and then (the files change when the stage is saved) and not every frame.
const std::vector<EmoteUse> &usesOf(const ContentEntry &e) {
    static std::string source;
    static int atFrame = -1000;
    static std::vector<EmoteUse> uses;
    const int frame = ImGui::GetFrameCount();
    if (source != e.source || frame - atFrame > 90 || frame < atFrame) {
        source = e.source;
        atFrame = frame;
        uses = e.source.empty() ? std::vector<EmoteUse>() : emoteUsesOfMod(e.path);
    }
    return uses;
}

// A frame of the common sheet in a square, the way the picker draws it.
void drawFrame(int frame, float box) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(box, box));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + box, pos.y + box), IM_COL32(48, 52, 64, 255));
    const KickTree *tex = fieldComFrameTexture(frame);
    if (tex != nullptr && tex->w > 0 && tex->h > 0) {
        float zoom = std::min((box - 4) / tex->w, (box - 4) / tex->h);
        if (zoom >= 1.0f) zoom = std::floor(zoom);
        const ImVec2 sz(tex->w * zoom, tex->h * zoom), a(pos.x + (box - sz.x) * 0.5f, pos.y + (box - sz.y) * 0.5f);
        dl->AddImage(static_cast<ImTextureID>(tex->tex), a, ImVec2(a.x + sz.x, a.y + sz.y));
    }
}

// Where the mod's scripts use something: one line per use, a click opens the stage (and selects the event).
void drawUses(const ContentEntry &e, const std::vector<const EmoteUse *> &list) {
    ImGui::PushID("uses");
    int n = 0;
    for (const EmoteUse *u : list) {
        ImGui::PushID(n++);
        const std::string where = !u->event.empty() ? trf("%s, event %s, row %d", u->stage.c_str(), u->event.c_str(), u->row) : trf("%s, a talk of actor %s", u->stage.c_str(), u->actor.c_str());
        if (ImGui::Selectable(where.c_str())) inspectorRequestOpenStage(e.source, u->stage, u->event);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the stage; its event is selected when it is one."));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", emoteUseText(*u).c_str());
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::PopID();
}

void drawEffects(const ContentEntry &e, bool satellite) {
    const std::vector<EmoteUse> &uses = usesOf(e);
    const float em = ImGui::GetFontSize(), box = em * 3.2f;
    int k = 0;
    for (const ScriptedEffect &fx : scriptedEffects()) {
        if ((fx.style < 0) != satellite) continue;
        ImGui::PushID(k++);
        drawFrame(fx.frame, box);
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextUnformatted(tr(fx.name));
        if (fx.style < 0) { // the balloons share one line (shown once above the list); the satellite's parts say their own
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(tr(fx.use));
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        if (!e.source.empty() && fx.scripted) {
            const int n = emoteUseCount(uses, fx);
            ImGui::TextColored(n > 0 ? themeOk() : themeTextMuted(), "%s", n == 0 ? tr("not used in this mod yet") : n == 1 ? tr("used 1 time in this mod") : trf("used %d times in this mod", n).c_str());
        }
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::PopID();
    }
}

void drawUsesBlock(const ContentEntry &e, bool satellite) {
    if (e.source.empty()) return;
    std::vector<const EmoteUse *> list;
    for (const EmoteUse &u : usesOf(e))
        if ((u.kind >= 2) == satellite) list.push_back(&u);
    ImGui::SeparatorText(tr("Where this mod uses it"));
    if (list.empty()) {
        ImGui::TextDisabled("%s", satellite ? tr("No script of this mod flashes the satellite yet.") : tr("No script of this mod shows a balloon yet. Add a \"balloon\" row to an event's script (Events mode) and pick the picture."));
        return;
    }
    drawUses(e, list);
}

void drawSprites(const ContentEntry &e) {
    char dataBuf[PP_CAP];
    const bool haveData = portPath(PP_DATA, dataBuf, sizeof dataBuf) != 0;
    const std::vector<PlayerSprite> sprites = haveData ? playerSprites(dataBuf, e.source.empty() ? std::string() : e.path) : std::vector<PlayerSprite>();
    ImGui::TextWrapped("%s", tr("The game draws the player with the sprite of its character. These are the player's characters: character 2 is the usual one, and a stage can list one of the others to lead the party instead."));
    ImGui::Spacing();
    if (sprites.empty()) {
        ImGui::TextDisabled("%s", tr("Export the game's data first: File > Export the game's data..."));
        return;
    }
    if (uiGridBegin("##playersprites")) {
        for (const PlayerSprite &p : sprites) {
            uiGridRow(playerLookName(p.character) != nullptr ? playerLookName(p.character) : trf("character %d", p.character).c_str());
            const std::string line = p.folder + ", " + trf("%d frames", p.frames) + (p.mods ? std::string(", ") + tr("replaced by this mod") : std::string());
            uiTextEllipsis(line.c_str());
        }
        uiGridEnd();
    }
    ImGui::Spacing();
    if (e.source.empty()) {
        ImGui::TextWrapped("%s", tr("To change one, open a mod of yours: its Main character > The player's sprite lists the same sprites with the tools that replace them."));
        return;
    }
    ImGui::TextWrapped("%s", tr("Replace a sprite with Import image...: pick \"Field sprite frame\" and the folder name above; the frames you leave out stay the game's. The animation of a sprite the mod has is edited with Edit animation..."));
    ImGui::Spacing();
    for (const PlayerSprite &p : sprites) {
        ImGui::PushID(p.character);
        if (ImGui::Button((std::string(ICON_BRUSH "  ") + trf("Replace %s...", p.folder.c_str()) + "###replace").c_str())) artEditorShowImport(e.source, ArtKind::FieldSprite, "", p.folder);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the import window for this sprite: pick a PNG, see it checked against the loader's rule and reduced to the palette, and write it into the mod."));
        if (p.mods) {
            std::error_code ec;
            if (fs::exists(fs::path(e.path) / "sprites" / p.folder / "sprite.json", ec)) {
                ImGui::SameLine();
                if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Edit animation...") + "###anim").c_str())) artEditorShowAnim(e.source, ArtTab::Sprite, p.folder);
            }
        }
        ImGui::PopID();
    }
}

// ---- the mod's own balloons (emote-v1): the list and the "New emote..." window ----

// One picture of the new emote: what the person gave, what the game will draw (fitted to the icon size and reduced to 16 colours) and their textures.
struct NewFrame {
    FaceSource source;
    std::vector<uint8_t> shown; // EM_W x EM_H RGBA after the fit and the palette
    unsigned srcTex = 0, shownTex = 0;
    int time = 20;
    std::string problem; // why it cannot be fitted (fit off and another size)
};
struct NewEmote {
    bool open = false, wantOpen = false, fit = true;
    char key[64] = "", eng[96] = "", es[96] = "";
    std::vector<NewFrame> frames;
    std::string error, note;
};
NewEmote gNew;

void newFramesFree() {
    for (NewFrame &f : gNew.frames) {
        if (f.srcTex != 0) glDeleteTextures(1, &f.srcTex);
        if (f.shownTex != 0) glDeleteTextures(1, &f.shownTex);
    }
}

void newEmoteReset() {
    newFramesFree();
    gNew = NewEmote();
}

// Fits the frame the way emoteCreate will and keeps what the game will draw.
void newFrameBuild(NewFrame &f, bool fit) {
    if (f.shownTex != 0) glDeleteTextures(1, &f.shownTex);
    f.shownTex = 0;
    f.shown.clear();
    f.problem.clear();
    FaceSource fitted;
    std::string why;
    if (!emoteFitFrame(f.source, fit, fitted, why)) { f.problem = why; return; }
    ArtTarget t;
    t.w = EM_W;
    t.h = EM_H;
    t.maxColours = EM_COLOURS;
    t.reserveClear = true;
    t.crop = false;
    ArtImage img;
    if (!artReduce(fitted, t, img, why)) { f.problem = why; return; }
    f.shown = artRgba(img);
    f.shownTex = emoteRgbaTexture(f.shown, EM_W, EM_H);
}

void newAddPicture(const std::string &path) {
    EmoteSource src;
    std::string why;
    if (!emoteSourceLoad(path, src, why)) { gNew.error = why; return; }
    gNew.error.clear();
    gNew.note = src.note;
    for (size_t i = 0; i < src.frames.size() && gNew.frames.size() < EM_FRAMES_MAX; i++) {
        NewFrame f;
        f.source = std::move(src.frames[i]);
        f.time = src.time[i];
        f.srcTex = emoteRgbaTexture(f.source.rgba, f.source.w, f.source.h);
        newFrameBuild(f, gNew.fit);
        gNew.frames.push_back(std::move(f));
    }
    if (src.frames.size() + 0 > 0 && gNew.frames.size() >= EM_FRAMES_MAX) gNew.note += (gNew.note.empty() ? "" : " ") + trf("An emote holds at most %d pictures.", EM_FRAMES_MAX);
}

// The game's open pop-up bubble (frame 53 of the common sheet) with an icon of EM_W x EM_H at the game's offset from the balloon's point, `zoom` times as large.
void drawInBubble(unsigned iconTex, float zoom) {
    const KickTree *bub = fieldComFrameTexture(53);
    const ImVec2 box(40.0f * zoom, 40.0f * zoom), pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(box);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + box.x, pos.y + box.y), IM_COL32(150, 130, 100, 255));
    const ImVec2 anchor(pos.x + 20.0f * zoom, pos.y + 36.0f * zoom); // the balloon's point inside the box
    if (bub != nullptr && bub->tex != 0)
        dl->AddImage(static_cast<ImTextureID>(bub->tex), ImVec2(anchor.x - bub->originX * zoom, anchor.y - bub->originY * zoom), ImVec2(anchor.x + (bub->w - bub->originX) * zoom, anchor.y + (bub->h - bub->originY) * zoom));
    if (iconTex != 0) dl->AddImage(static_cast<ImTextureID>(iconTex), ImVec2(anchor.x + EM_DRAW_X * zoom, anchor.y + EM_DRAW_Y * zoom), ImVec2(anchor.x + (EM_DRAW_X + EM_W) * zoom, anchor.y + (EM_DRAW_Y + EM_H) * zoom));
}

void drawNewEmote(const ContentEntry &e) {
    if (gNew.wantOpen) {
        newEmoteReset();
        ImGui::OpenPopup("###newemote");
        gNew.wantOpen = false;
        gNew.open = true;
    }
    if (!gNew.open) return;
    const std::string title = std::string(tr("New emote")) + "###newemote";
    if (!ImGui::BeginPopupModal(title.c_str(), &gNew.open, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize();
    ImGui::PushTextWrapPos(em * 42);
    ImGui::TextWrapped("%s", trf("A balloon of your own: its pictures are shown in turn inside the pop-up bubble while a script keeps it open. The game draws each one as a %dx%d icon with up to 16 colours; the Studio fits any picture you give it (PNG, JPEG, BMP or a GIF, animated or not) to that size.", EM_W, EM_H).c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::SetNextItemWidth(em * 16);
    ImGui::InputText(tr("Name (a-z, 0-9, - and _)"), gNew.key, sizeof gNew.key);
    ImGui::SetNextItemWidth(em * 16);
    ImGui::InputText(tr("English name"), gNew.eng, sizeof gNew.eng);
    ImGui::SetNextItemWidth(em * 16);
    ImGui::InputText(tr("Spanish name (optional)"), gNew.es, sizeof gNew.es);
    ImGui::SeparatorText(tr("Pictures"));
    if (ImGui::Checkbox(tr("Fit pictures to the icon size"), &gNew.fit))
        for (NewFrame &f : gNew.frames) newFrameBuild(f, gNew.fit);
    if (ImGui::IsItemHovered()) uiTooltipText(trf("On: each picture is scaled to fit %dx%d keeping its shape and centred (nearest for enlarging, averaging for shrinking). Off: only pictures that are exactly %dx%d are accepted.", EM_W, EM_H, EM_W, EM_H).c_str());
    if (ImGui::Button(tr("Add a picture or GIF...")) && gNew.frames.size() < EM_FRAMES_MAX) {
        FileDialogRequest req;
        req.title = tr("Pick a picture");
        req.patterns = {"*.png", "*.jpg", "*.jpeg", "*.bmp", "*.gif"};
        req.description = tr("Pictures (PNG, JPEG, BMP, GIF)");
        fileDialogOpen(req, [](const std::string &path) { newAddPicture(path); });
    }
    if (!gNew.note.empty()) ImGui::TextColored(themeWarn(), "%s", gNew.note.c_str());
    int remove = -1;
    for (size_t i = 0; i < gNew.frames.size(); i++) {
        NewFrame &f = gNew.frames[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Image(static_cast<ImTextureID>(f.srcTex), ImVec2(std::min<float>(f.source.w, 48.0f) * (f.source.w >= f.source.h ? 1.0f : static_cast<float>(f.source.w) / f.source.h), std::min<float>(f.source.h, 48.0f) * (f.source.h >= f.source.w ? 1.0f : static_cast<float>(f.source.h) / f.source.w)));
        ImGui::SameLine();
        if (f.shownTex != 0) {
            ImGui::Image(static_cast<ImTextureID>(f.shownTex), ImVec2(EM_W * 2.0f, EM_H * 2.0f));
            const int out = emoteInkOutsideSafe(f.shown);
            if (out > 0) {
                ImGui::SameLine();
                ImGui::TextColored(themeWarn(), "%s", trf("%d pixels cover the bubble's rim", out).c_str());
                if (ImGui::IsItemHovered()) uiTooltipText(trf("Keep the picture inside columns %d-%d and rows %d-%d of the %dx%d icon (the game's own pictures do) so the bubble's white rim stays visible. It still works.", EM_SAFE_X, EM_SAFE_X + EM_SAFE_W - 1, EM_SAFE_Y, EM_SAFE_Y + EM_SAFE_H - 1, EM_W, EM_H).c_str());
            }
        } else {
            ImGui::TextColored(themeWarn(), "%s", f.problem.c_str());
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 7);
        ImGui::DragInt(tr("time"), &f.time, 0.5f, 1, 255);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("How long the picture stays, in the game's frame time (about 60 a second; 22 is the usual half beat)."));
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("Remove"))) remove = static_cast<int>(i);
        ImGui::PopID();
    }
    if (remove >= 0) {
        if (gNew.frames[static_cast<size_t>(remove)].srcTex != 0) glDeleteTextures(1, &gNew.frames[static_cast<size_t>(remove)].srcTex);
        if (gNew.frames[static_cast<size_t>(remove)].shownTex != 0) glDeleteTextures(1, &gNew.frames[static_cast<size_t>(remove)].shownTex);
        gNew.frames.erase(gNew.frames.begin() + remove);
    }
    if (!gNew.frames.empty()) { // the animation, inside the game's bubble, as it will look
        int total = 0;
        for (const NewFrame &f : gNew.frames) total += f.time;
        int at = 0, t = static_cast<int>(ImGui::GetTime() * 60.0) % (total > 0 ? total : 1);
        while (at + 1 < static_cast<int>(gNew.frames.size()) && t >= gNew.frames[static_cast<size_t>(at)].time) t -= gNew.frames[static_cast<size_t>(at++)].time;
        ImGui::SeparatorText(tr("In the game's bubble"));
        drawInBubble(gNew.frames[static_cast<size_t>(at)].shownTex, 4.0f);
    }
    if (!gNew.error.empty()) ImGui::TextColored(themeWarn(), "%s", gNew.error.c_str());
    ImGui::Spacing();
    if (ImGui::Button(tr("Create"))) {
        std::vector<FaceSource> pics;
        std::vector<int> times;
        for (const NewFrame &f : gNew.frames) {
            pics.push_back(f.source);
            times.push_back(f.time);
        }
        std::string err;
        if (emoteCreate(e.source, gNew.key, gNew.eng, gNew.es, pics, times, gNew.fit, err)) {
            newEmoteReset();
            ImGui::CloseCurrentPopup();
        } else {
            gNew.error = err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"))) {
        newEmoteReset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// The mod's own balloons: each animated in a square, its name, how many times the mod's scripts use it and where.
void drawModEmotes(const ContentEntry &e) {
    const std::vector<EmoteUse> &uses = usesOf(e);
    const float em = ImGui::GetFontSize(), box = em * 3.2f;
    int shown = 0;
    for (int i = 0; i < emModsCount(); i++) {
        const EmEmote *m = emModsAt(i);
        if (e.source != m->mod) continue;
        ImGui::PushID(i);
        // the pictures in turn, by their times (the game's frame time is about 1/30 s)
        int total = 0;
        for (int f = 0; f < m->nframes; f++) total += m->time[f];
        int at = 0, t = static_cast<int>(ImGui::GetTime() * 30.0) % (total > 0 ? total : 1);
        while (at + 1 < m->nframes && t >= m->time[at]) t -= m->time[at++];
        int w = 0, h = 0;
        drawInBubble(emoteFrameTexture(i, at, w, h), std::max(1.0f, std::floor(box / 20.0f)));
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextUnformatted(emoteDisplayName(i).c_str());
        ImGui::TextDisabled("%s", trf("%d pictures, %s", m->nframes, m->name).c_str());
        const int n = emoteModUseCount(uses, i);
        ImGui::TextColored(n > 0 ? themeOk() : themeTextMuted(), "%s", n == 0 ? tr("not used in this mod yet") : n == 1 ? tr("used 1 time in this mod") : trf("used %d times in this mod", n).c_str());
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::PopID();
        shown++;
    }
    if (shown == 0) ImGui::TextDisabled("%s", tr("This mod has no balloon of its own yet."));
}

} // namespace

void drawCharacterPart(const ContentEntry &e) {
    ImGui::AlignTextToFramePadding();
    uiBadge(contentTypeName(e.type), contentTypeColour(e.type));
    ImGui::SameLine();
    uiBadge(e.source.empty() ? tr("Original") : tr("Own"), e.source.empty() ? themeTextMuted() : themeOk());
    ImGui::SameLine();
    uiTextEllipsis(e.title.c_str());
    ImGui::Spacing();
    if (e.key == "emotes") {
        ImGui::TextWrapped("%s", tr("The balloons that float over a head. A script shows one over any character and closes it; the game also shows some by itself (a ladder, a drop, an exit). The pictures are frames of the game's common sprite sheet."));
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", tr(scriptedEffects().front().use)); // the first effect is a balloon: its line is the same for all of them
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::SeparatorText(tr("Where emotes go and how to add one"));
        ImGui::TextWrapped("%s", tr("Where: in an event's script (Events mode), as a Balloon row: pick the character, the picture and open it, then add a Wait and a Close balloon row. A talk has no emote action of its own: to show one when someone talks, give the talk the action Run event and let that event show the balloon."));
        ImGui::Spacing();
        ImGui::TextWrapped("%s", trf("A new one: open a mod of yours, Main character > Emotes > New emote..., and it joins the picture list of every Balloon row. Size: each picture is %dx%d pixels with up to 16 colours (the Studio fits any picture to that), up to %d pictures.", EM_W, EM_H, EM_FRAMES_MAX).c_str());
        ImGui::Spacing();
        drawEffects(e, false);
        drawUsesBlock(e, false);
        if (!e.source.empty()) {
            ImGui::SeparatorText(tr("Your own balloons"));
            ImGui::TextWrapped("%s", tr("A mod can add balloons with their own pictures: they join the style list of a \"balloon\" row after the game's. The whole game sheet can also be replaced by a PNG in images/field/fieldcom of the mod (the frames keep their numbers)."));
            ImGui::Spacing();
            drawModEmotes(e);
            if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New emote...") + "###newemotebtn").c_str())) gNew.wantOpen = true;
            drawNewEmote(e);
        } else {
            ImGui::SeparatorText(tr("Balloons of mods"));
            ImGui::TextWrapped("%s", tr("A mod adds its own balloons with their own pictures: open a mod of yours and its Main character > Emotes."));
        }
    } else if (e.key == "satellite") {
        ImGui::TextWrapped("%s", tr("The spark that follows the player and shines when an item is handed over. The game draws it from the same sheet; scripts only make it flash."));
        ImGui::Spacing();
        drawEffects(e, true);
        drawUsesBlock(e, true);
    } else if (e.key == "player-sprite") {
        drawSprites(e);
    }
    ImGui::Spacing();
    if (!e.path.empty()) {
        if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Open folder") + "###openentry").c_str())) {
            // the mod's folder: the files of these parts live inside it (images/, sprites/, stages/)
            std::string err;
            openInFileManager(e.path, err);
        }
    }
}
