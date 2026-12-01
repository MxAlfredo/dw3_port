// The "Pair / DNA" panel and window; see dna_ui.h.
#include "dna_ui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

#include "card_face.h"
#include "art_image.h"
#include "dna_model.h"
#include "dna_shots.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "partner_model.h"
#include "process_launch.h"
#include "studio.h"
extern "C" int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c: the disc the command line names, else the one the game remembers
#include "previews.h"
#include "records_model.h"
extern "C" {
#include "../shim/port_paths.h"
}
#include "theme.h"
#include "ui_widgets.h"

namespace {

// The reference pictures of one record: the two runs of the game that make them (one at a time, in the background) and what is on show.
struct Shots {
    bool open = false;       // the pictures are shown (asked for)
    bool wantRun = false;    // make what is missing (set by opening them and by "Update pictures"; cleared when the run ends)
    int stage = 0;           // 0 nothing runs, 1 the original pair's run, 2 the record's
    ChildProcess child;
    std::string log, why;    // the tail of what the game said / why the last run failed
    std::string q, qTech;    // the form the new one replaces and the game's own pair technique with the form that stays
    std::string sig;         // the mod's files (hash), looked at every couple of seconds
    double sigAt = -100;
    std::string shownMine;   // the last picture of the new model that exists (shown, marked old when it is not the framing asked)
    int shownUp = 0, shownBack = 0;
    DnaShotPlan plan;
};

struct Panel {
    DnaView view;
    std::map<std::string, FramingDraft> drafts; // by record key
    std::map<std::string, Shots> shots;         // by record key
    std::string viewSig;          // what the view was made for
    int generation = 0;           // bumped by every save: the view is made again
    int viewGeneration = -1;
    std::string form;             // the form whose pairs are shown
    DnaDoc doc;
    std::string docMod;
    bool editing = false;
    bool isNew = false;
    DnaDoc::Rec edit;
    std::string error, message, blastFor;
    bool messageOk = true;
    std::array<std::string, 5> blast;
    char key[64] = "";
    std::string basePair;         // the editor: the game's pair the record builds on (its first form's reference)
    bool replaceFirst = false;    // ... and whether the new form replaces that pair's first form (else its second)
    bool otherResult = false;     // ... and whether the record names a result of its own (else the pair's own comes out)
    int speed = 0; // the speed "Test this DNA" plays at (0 normal, 1 x1.5, 2 x2, 3 x3): this test only, never the player's setting
    long long game = 0; // the game "Test this DNA" started (process_launch.h), 0 when none runs
};

std::map<std::string, Panel> gPanels;

std::string lastPart(const std::string &ref) {
    const size_t c = ref.find(':');
    return c == std::string::npos ? ref : ref.substr(c + 1);
}

// "dw3:digimon/259" -> the name a person reads (the index's own title), else the reference
std::string digimonTitle(const ContentIndex &ix, const std::string &ref) {
    if (ref.empty()) return tr("(the game's own script decides)");
    return partnerFormTitle(ix, ref);
}

std::string techTitle(const ContentIndex &ix, const std::string &ref) {
    const ContentEntry *e = contentAt(ix, ContentType::Tech, ref.rfind("dw3:", 0) == 0 ? "" : ref.substr(0, ref.find(':')), ref);
    return e != nullptr && !e->title.empty() ? e->title : ref;
}

bool isPartnerRef(const ContentIndex &ix, const std::string &ref) {
    for (const PartnerChoice &c : partnerFormChoices(ix, ""))
        if (c.ref == ref) return true;
    return false;
}

// a button that opens a searchable list; true in the frame one was picked
bool pick(const char *id, const std::string &shown, float width, const std::function<std::vector<PartnerChoice>(const std::string &)> &list, std::string &picked) {
    ImGui::PushID(id);
    bool done = false;
    if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###pick").c_str(), ImVec2(width, 0))) ImGui::OpenPopup("##dnapop");
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::BeginPopup("##dnapop")) {
        static char search[96] = "";
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##search", (std::string(ICON_SEARCH "  ") + tr("Search by name")).c_str(), search, sizeof search);
        ImGui::BeginChild("##list", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 12), ImGuiChildFlags_Borders);
        for (const PartnerChoice &c : list(search))
            if (ImGui::Selectable((c.title + (c.detail.empty() ? "" : "  (" + c.detail + ")") + "##" + c.ref).c_str())) {
                picked = c.ref;
                done = true;
            }
        ImGui::EndChild();
        if (done) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return done;
}

bool has(const std::string &hay, const std::string &q) {
    if (q.empty()) return true;
    std::string a = hay, b = q;
    for (char &c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char &c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}

// The techniques that can be a pair technique: the game's with the pair animation (script 12) and the mod's own.
std::vector<PartnerChoice> techChoices(const ContentIndex &ix, const std::string &q) {
    std::vector<PartnerChoice> out;
    for (const ContentEntry &e : ix.entries) {
        if (e.type != ContentType::Tech) continue;
        if (e.source.empty() && e.detail.find("12") == std::string::npos && !has(e.search, "pair")) {
            // the original techniques with script 12 are the pair ones: the index keeps no script, so the reference's own record says
        }
        if (!has(e.title + " " + e.key, q)) continue;
        out.push_back({e.key, e.title, e.source.empty() ? tr("original technique") : trf("a technique of %s", e.source.c_str())});
    }
    return out;
}

// The Digimon that can come out: partner forms with the motions 12 and 56 the animation plays on them (the others are left out; unknown without a disc stays in).
std::vector<PartnerChoice> resultChoices(const ContentIndex &ix, const DnaView &view, const std::string &q) {
    std::vector<PartnerChoice> out;
    for (const PartnerChoice &c : partnerFormChoices(ix, q)) {
        const auto it = view.animates.find(c.ref);
        if (it != view.animates.end() && it->second == 0) continue;
        out.push_back(c);
    }
    return out;
}

void refresh(Panel &p, const std::string &sig, const std::vector<std::string> &forms) {
    if (p.viewSig == sig && p.viewGeneration == p.generation) return;
    p.view = dnaView(forms);
    p.viewSig = sig;
    p.viewGeneration = p.generation;
    p.blastFor.clear();
}

void drawModel(const ContentIndex &ix, const std::string &ref, const std::string &mod, float size, const char *caption) {
    ImGui::BeginGroup();
    // previewStatic draws its own box (one box either way); a Digimon with no model of its own in the data shows a word in it
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool shown = !ref.empty() && previewStatic(ref, mod, isPartnerRef(ix, ref), size);
    if (ref.empty()) ImGui::Dummy(ImVec2(size, size));
    else if (!shown && previewStaticTriangles(ref, mod, isPartnerRef(ix, ref)) == 0) {
        const char *word = tr("Only in the DNA animation");
        ImGui::GetWindowDrawList()->AddText(nullptr, 0.f, ImVec2(at.x + 4, at.y + 4), ImGui::GetColorU32(themeTextMuted()), word, nullptr, size - 8);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The game keeps this Digimon's model only inside the pair animation's files, not as a Digimon of its own: there is no picture to show here. In battle it comes out normally."));
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size);
    ImGui::TextColored(themeTextMuted(), "%s", caption);
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
}

// ---- the reference pictures ----

struct ShotTex {
    unsigned tex = 0;
    int w = 0, h = 0;
    double retryAt = 0; // a file the game is still writing reads as nothing: asked again a moment later
};
std::map<std::string, ShotTex> gShotTex; // by file path
Shots *gShotsRunning = nullptr;          // only one run of the game at a time, whoever asks: a game run is heavy

void shotsForget(const std::string &path) {
    const auto it = gShotTex.find(path);
    if (it == gShotTex.end()) return;
    cardFaceFreeTexture(it->second.tex);
    gShotTex.erase(it);
}

bool fileThere(const std::string &path) {
    std::error_code ec;
    return !path.empty() && std::filesystem::exists(path, ec);
}

// The picture as a texture, loaded the first time it is asked for; nullptr when the file is not there (yet), is still being written or is no picture.
const ShotTex *shotTexture(const std::string &path) {
    if (!fileThere(path)) return nullptr;
    ShotTex &t = gShotTex[path];
    if (t.tex == 0 && ImGui::GetTime() >= t.retryAt) {
        const std::string body = recordReadFile(path);
        FaceSource src;
        std::string why;
        if (!body.empty() && cardFaceReadPng(std::vector<uint8_t>(body.begin(), body.end()), src, why)) {
            t.tex = cardFaceTexture(0, src.rgba.data(), src.w, src.h);
            t.w = src.w;
            t.h = src.h;
        } else {
            t.retryAt = ImGui::GetTime() + 0.5;
        }
    }
    return t.tex != 0 ? &t : nullptr;
}

// A turning arc: something is being made.
void spinner(float radius) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 c(at.x + radius, at.y + radius);
    const float t = static_cast<float>(ImGui::GetTime()) * 6.0f;
    dl->PathClear();
    for (int i = 0; i <= 14; i++) {
        const float a = t + static_cast<float>(i) * 0.2f;
        dl->PathLineTo(ImVec2(c.x + std::cos(a) * radius, c.y + std::sin(a) * radius));
    }
    dl->PathStroke(ImGui::GetColorU32(ImGuiCol_PlotLines), 0, 2.0f);
    ImGui::Dummy(ImVec2(radius * 2, radius * 2));
}

void shotCell(const std::string &path, float w, const std::string &caption, bool making, const char *note = nullptr) {
    ImGui::BeginGroup();
    const ShotTex *t = shotTexture(path);
    const float h = w * 0.625f; // the game's picture is 16:10
    if (t != nullptr) {
        ImGui::Image(static_cast<ImTextureID>(t->tex), ImVec2(w, h));
    } else {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRect(at, ImVec2(at.x + w, at.y + h), ImGui::GetColorU32(ImGuiCol_Border));
        ImGui::Dummy(ImVec2(w, h));
        if (making) {
            const float r = ImGui::GetFontSize();
            ImGui::SetCursorScreenPos(ImVec2(at.x + w * 0.5f - r, at.y + h * 0.5f - r));
            spinner(r);
        }
    }
    ImGui::TextColored(themeTextMuted(), "%s", caption.c_str());
    if (note != nullptr) ImGui::TextColored(themeTextMuted(), "%s", note);
    ImGui::EndGroup();
}

// Reads what the running game wrote and, once it ended, closes the run.
void shotsPoll(Shots &s) {
    if (s.stage == 0) return;
    std::string out;
    const bool more = s.child.poll(out);
    if (!out.empty()) {
        s.log += out;
        if (s.log.size() > 4000) s.log.erase(0, s.log.size() - 4000);
    }
    if (more) return;
    const DnaShotRun &run = s.stage == 1 ? s.plan.original : s.plan.mine;
    bool all = true;
    for (const std::string &f : run.files) all = all && fileThere(f);
    if (s.child.exitCode() != 0 || !all) {
        std::string tail = s.log;
        while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r')) tail.pop_back();
        const size_t nl = tail.find_last_of('\n');
        s.why = trf("The game ended without the pictures (exit code %d).", s.child.exitCode()) + (tail.empty() ? "" : "\n" + tail.substr(nl == std::string::npos ? 0 : nl + 1));
        s.wantRun = false;
    }
    s.stage = 0;
    if (gShotsRunning == &s) gShotsRunning = nullptr;
}

// Stops what runs (the window closed: nobody is waiting for the pictures).
void shotsStopAll(Panel &p) {
    for (auto &kv : p.shots) {
        Shots &s = kv.second;
        if (s.stage != 0) {
            s.child.cancel();
            s.stage = 0;
            s.wantRun = false;
            if (gShotsRunning == &s) gShotsRunning = nullptr;
        }
    }
}

// The close-ups of one record: the original form's where its shot holds, the new model's at the same frame with `up` / `back`, and the form that stays. Made by the game itself
// from the player's disc, in the background, one run at a time; cached by the pair, the framing and the mod's files.
void drawShots(Panel &p, const ContentIndex &ix, const std::string &mod, const DnaDoc::Rec &rec, int up, int back) {
    Shots &s = p.shots[rec.key];
    const float em = ImGui::GetFontSize();
    shotsPoll(s);
    if (!s.open) {
        if (ImGui::Button((std::string(ICON_EYE "  ") + tr("Reference pictures") + "###shotsopen").c_str())) {
            s.open = true;
            s.wantRun = true;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Shows the close-up where the original form's shot holds next to the new model's, so you can compare the framing. The game makes them from your disc in the background."));
        return;
    }
    if (s.q.empty()) { // the form the new one replaces: the partner of the form that stays in the game's pair
        if (const DnaScene *sc = dnaPairOf(p.view, rec.b)) s.q = sc->a == rec.b ? sc->b : sc->a;
        if (!s.q.empty()) s.qTech = dnaOriginalTech(s.q, rec.b);
    }
    if (ImGui::GetTime() - s.sigAt > 2.0) {
        s.sig = dnaModSignature(mod);
        s.sigAt = ImGui::GetTime();
    }
    std::string why;
    char bin[1024] = "", cache[1024] = "";
    const bool disc = dpToolDisc(studioDiscArg(), bin, sizeof bin) != 0;
    const bool haveCache = portPath(PP_CACHE, cache, sizeof cache) != 0;
    DnaShotPlan plan;
    const bool ok = dnaShotPlan(mod, rec, s.q, s.qTech, up, back, currentExecutable(), disc ? bin : "", haveCache ? cache : "", s.sig, plan, why);
    if (!ok) {
        ImGui::TextColored(themeError(), "%s", why.c_str());
        if (ImGui::Button((std::string(tr("Hide pictures")) + "###shotshide").c_str())) s.open = false;
        return;
    }
    if (s.stage == 0) s.plan = plan; // what a run in progress makes does not change under it
    bool needOrig = false;
    for (const std::string &f : plan.original.files) needOrig = needOrig || !fileThere(f);
    const std::string mineFile = plan.mine.file(kDnaHoldCaster);
    const bool needMine = !fileThere(mineFile);
    if (!needMine) {
        s.shownMine = mineFile;
        s.shownUp = up;
        s.shownBack = back;
    }
    if (s.stage == 0 && s.wantRun && (needOrig || needMine) && s.why.empty() && (gShotsRunning == nullptr || gShotsRunning == &s)) {
        std::error_code ec;
        std::filesystem::create_directories(plan.dir, ec);
        const DnaShotRun &run = needOrig ? plan.original : plan.mine;
        std::string err;
        s.log.clear();
        if (s.child.start(run.args, run.env, err)) {
            s.stage = needOrig ? 1 : 2;
            s.plan = plan;
            gShotsRunning = &s;
        } else {
            s.why = trf("The game could not be started: %s", err.c_str());
            s.wantRun = false;
        }
    }
    if (s.stage == 0 && s.wantRun && !needOrig && !needMine) s.wantRun = false;
    const bool making = s.stage != 0;
    const bool queued = s.wantRun && s.stage == 0 && s.why.empty() && (needOrig || needMine);
    const float w = std::min(em * 15.0f, std::max(em * 8.0f, (ImGui::GetContentRegionAvail().x - em * 2) / 3.0f));
    const bool old = needMine && !s.shownMine.empty();
    shotCell(plan.original.file(kDnaHoldCaster), w, trf("Original: %s", partnerFormTitle(ix, s.q).c_str()), making || queued);
    ImGui::SameLine();
    const std::string note = old ? trf("Framing %d%% / %d%% (an old picture: press Update pictures)", s.shownUp, s.shownBack) : std::string();
    shotCell(needMine ? s.shownMine : mineFile, w, trf("Yours: %s", partnerFormTitle(ix, rec.a).c_str()), making || queued, old ? note.c_str() : nullptr);
    ImGui::SameLine();
    shotCell(plan.original.file(kDnaHoldIncoming), w, trf("Stays: %s", partnerFormTitle(ix, rec.b).c_str()), making || queued);
    if (making) {
        spinner(em * 0.6f);
        ImGui::SameLine();
        ImGui::TextUnformatted(s.stage == 1 ? tr("Generating... (the original pair)") : tr("Generating... (your model)"));
    } else if (queued) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Waiting for another picture to finish..."));
    }
    ImGui::BeginDisabled(making);
    if (ImGui::Button((std::string(tr("Update pictures")) + "###shotsupdate").c_str())) {
        for (const std::string &f : plan.mine.files) {
            shotsForget(f);
            std::error_code ec;
            std::filesystem::remove(f, ec);
        }
        s.why.clear();
        s.wantRun = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Makes the new model's picture again with the framing now on the sliders (the original pair's pictures are kept: they do not change). It takes about a minute."));
    ImGui::SameLine();
    if (ImGui::Button((std::string(tr("Hide pictures")) + "###shotshide").c_str())) {
        s.open = false;
        shotsStopAll(p);
    }
    if (!s.why.empty()) ImGui::TextColored(themeError(), "%s", s.why.c_str());
}

// The two sliders of a record's framing: they move the NEW model only, on top of the automatic placement. 0 is automatic.
void drawFramingSliders(int &up, int &back) {
    const float w = ImGui::GetFontSize() * 9;
    ImGui::SetNextItemWidth(w);
    ImGui::SliderInt(tr("Up / down"), &up, -100, 100, "%d%%");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Moves the new model up (or down) by a percentage of its own height. 0: automatic. The original models never move."));
    ImGui::SetNextItemWidth(w);
    ImGui::SliderInt(tr("Closer / farther"), &back, -50, 300, "%d%%");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Moves the new model closer to the camera (negative) or farther (positive), as a percentage of the automatic distance; its head stays where it is on the screen. 0: automatic."));
}

// The framing of a record already in the file: the numbers are read only until "Edit framing"; the sliders move a draft that reaches the file only with Save.
void drawFramingOfRecord(Panel &p, const ContentIndex &ix, const std::string &mod, const std::string &record) {
    for (const DnaDoc::Rec &r : p.doc.records()) {
        if (mod + ":" + r.key != record) continue;
        FramingDraft &d = p.drafts[r.key];
        if (!d.editing) {
            ImGui::TextColored(themeTextMuted(), "%s", trf("Where the new model sits: up / down %d%%, closer / farther %d%% (0: automatic)", r.up, r.back).c_str());
            if (ImGui::Button((std::string(ICON_PENCIL "  ") + tr("Edit framing") + "###framingedit").c_str())) {
                d.begin(p.doc, r.key);
                p.shots[r.key].open = true;
                p.shots[r.key].wantRun = true;
            }
        } else {
            ImGui::TextColored(themeTextMuted(), "%s", tr("Where the new model sits (the original ones never move):"));
            drawFramingSliders(d.up, d.back);
            if (ImGui::Button((std::string(tr("Recommended")) + "###framingrec").c_str())) d.recommended();
            if (ImGui::IsItemHovered()) uiTooltipText(trf("What this pair had when it was opened: up / down %d%%, closer / farther %d%%.", d.shippedUp, d.shippedBack).c_str());
            ImGui::SameLine();
            if (ImGui::Button((std::string(tr("Automatic")) + "###frameauto").c_str())) d.automatic();
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###framingsave").c_str())) {
                std::string why;
                p.messageOk = d.save(p.doc, r.key, why);
                p.message = p.messageOk ? trf("Saved %s", p.doc.file().c_str()) : why;
                if (p.messageOk) p.generation++;
            }
            ImGui::SameLine();
            if (ImGui::Button((std::string(tr("Cancel")) + "###framingcancel").c_str())) d.cancel();
            if (d.dirty()) ImGui::TextColored(themeTextMuted(), "%s", tr("Not saved yet: the file keeps the old values until you press Save."));
        }
        drawShots(p, ix, mod, r, d.editing ? d.up : r.up, d.editing ? d.back : r.back);
        return;
    }
}

void drawPairRow(Panel &p, const ContentIndex &ix, const std::string &mod, const DnaPair &pr, const std::string &form, int idx, bool canEdit) {
    const float em = ImGui::GetFontSize();
    ImGui::PushID(idx);
    ImGui::Separator();
    drawModel(ix, form, mod, em * 5, partnerFormTitle(ix, form).c_str());
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("+");
    ImGui::SameLine();
    drawModel(ix, pr.other, mod, em * 5, partnerFormTitle(ix, pr.other).c_str());
    ImGui::SameLine();
    ImGui::TextUnformatted("=");
    ImGui::SameLine();
    drawModel(ix, pr.digimon, mod, em * 5, digimonTitle(ix, pr.digimon).c_str());
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextUnformatted(techTitle(ix, pr.tech).c_str());
    ImGui::TextColored(themeTextMuted(), "%s", trf("MP %d each", pr.mp).c_str());
    if (pr.original) ImGui::TextColored(themeTextMuted(), "%s", pr.replaced ? tr("The game's own pair (a record of a mod replaces it)") : tr("The game's own pair (read only)"));
    else ImGui::TextColored(themeTextMuted(), "%s", trf("Record %s", pr.record.c_str()).c_str());
    if (!pr.original && !pr.takes.empty()) ImGui::TextColored(themeTextMuted(), "%s", trf("Takes the place of %s in the game's pair", partnerFormTitle(ix, pr.takes).c_str()).c_str());
    if (!pr.original && canEdit) drawFramingOfRecord(p, ix, mod, pr.record);
    {   // "Test this DNA": the game's battle test plays the pair animation (script 12) of the first form with the second as its pair
        DnaPlay play;
        std::string why;
        char bin[1024] = "";
        const bool disc = dpToolDisc(studioDiscArg(), bin, sizeof bin) != 0;
        const bool running = processRunning(p.game);
        if (!running) p.game = 0;
        const bool ok = dnaPlayCommand(form, pr.other, pr.tech, currentExecutable(), disc ? bin : "", play, why, p.speed);
        if (ok && running) why = tr("The game from the last preview is still open: close it to play another.");
        {
            const char *names[] = {tr("Normal"), "x1.5", "x2", "x3"};
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
            ImGui::Combo("###testdnaspeed", &p.speed, names, 4);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("The speed this test plays at. It only affects the test, not your Battle speed setting."));
        }
        ImGui::BeginDisabled(!ok || running);
        if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Test this DNA") + "###testdna").c_str())) {
            std::string err;
            if (!launchProcess(play.args, play.env, false, nullptr, err, &p.game)) {
                p.message = trf("The game could not be started: %s", err.c_str());
                p.messageOk = false;
            } else {
                p.message = tr("Starting the game... the two forms come in and the Digimon comes out, again and again; close its window (or press Esc) to end it.");
                p.messageOk = true;
            }
        }
        ImGui::EndDisabled();
        if ((!ok || running) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(why.c_str());
        else if (ok && ImGui::IsItemHovered()) uiTooltipText(tr("Starts the game in its battle test and plays this pair's DNA animation with the game's own code: the models, effects, camera and sound. Esc or the window's close button ends it."));
    }
    if (!pr.original && canEdit) {
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + tr("Edit") + "###edit").c_str())) {
            for (const DnaDoc::Rec &r : p.doc.records())
                if (mod + ":" + r.key == pr.record) {
                    p.edit = r;
                    p.editing = true;
                    p.isNew = false;
                    p.error.clear();
                    p.basePair.clear();
                    p.replaceFirst = false;
                    if (const DnaScene *sc = dnaPairOf(p.view, r.b)) {
                        p.basePair = sc->a;
                        p.replaceFirst = sc->b == r.b; // `b` stays, so the first form is the replaced one
                    }
                    p.otherResult = !r.digimon.empty();
                }
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove") + "###remove").c_str())) {
            p.doc.remove(pr.record.substr(mod.size() + 1));
            std::string why;
            p.messageOk = p.doc.save(why);
            p.message = p.messageOk ? tr("Removed the pair from content/dna.json") : why;
            p.generation++;
        }
    }
    ImGui::EndGroup();
    ImGui::PopID();
}

// A record swaps ONE form of one of the game's pairs for another form, so the editor starts from the game's pair and asks which of its two forms the new one replaces: an
// original can never sit in a foreign slot, and the result is the pair's own (never moved) unless the record names another.
void drawEditor(Panel &p, const ContentIndex &ix, const std::string &mod, const std::string &form, bool allowFormPick) {
    const float em = ImGui::GetFontSize();
    (void)form;
    (void)allowFormPick;
    ImGui::Separator();
    ImGui::TextUnformatted(p.isNew ? tr("New DNA pair") : tr("Edit the DNA pair"));
    if (p.isNew) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Key"));
        ImGui::SameLine(em * 10);
        ImGui::SetNextItemWidth(em * 16);
        ImGui::InputText("##dnakey", p.key, sizeof p.key);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Names the pair inside the mod: lower case letters, digits, - and _."));
    }
    std::string picked;
    const DnaScene *base = nullptr;
    for (const DnaScene &sc : p.view.scenes)
        if (sc.a == p.basePair) base = &sc;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Build on the pair"));
    ImGui::SameLine(em * 10);
    {
        std::vector<PartnerChoice> pairs;
        for (const DnaScene &sc : p.view.scenes)
            pairs.push_back({sc.a, partnerFormTitle(ix, sc.a) + " + " + partnerFormTitle(ix, sc.b),
                             trf("sizes %d + %d, comes out %s", sc.heightA, sc.heightB, sc.result.empty() ? "?" : partnerFormTitle(ix, sc.result).c_str())});
        if (pick("pair", base != nullptr ? partnerFormTitle(ix, base->a) + " + " + partnerFormTitle(ix, base->b) : std::string(tr("pick one of the game's pairs")), em * 14, [&](const std::string &q) {
                std::vector<PartnerChoice> out;
                for (const PartnerChoice &c : pairs) if (has(c.title + " " + c.detail, q)) out.push_back(c);
                return out; }, picked)) {
            p.basePair = picked;
            base = nullptr;
            for (const DnaScene &sc : p.view.scenes)
                if (sc.a == p.basePair) base = &sc;
        }
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", tr("The animation is this pair's own: its models, camera and effects play as in the game."));
    }
    if (base != nullptr) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Replace"));
        ImGui::SameLine(em * 10);
        if (ImGui::RadioButton((partnerFormTitle(ix, base->a) + "###repfirst").c_str(), p.replaceFirst)) p.replaceFirst = true;
        ImGui::SameLine();
        if (ImGui::RadioButton((partnerFormTitle(ix, base->b) + "###repsecond").c_str(), !p.replaceFirst)) p.replaceFirst = false;
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", trf("%s stays as in the game, in its own slot.", partnerFormTitle(ix, p.replaceFirst ? base->b : base->a).c_str()).c_str());
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("New form"));
    ImGui::SameLine(em * 10);
    if (pick("new", p.edit.a.empty() ? tr("pick a form") : partnerFormTitle(ix, p.edit.a), em * 14, [&](const std::string &q) {
            std::vector<PartnerChoice> out; // the forms of the game's pairs are left out: an original cannot sit in another one's place
            for (const PartnerChoice &c : partnerFormChoices(ix, q))
                if (dnaPairOf(p.view, c.ref) == nullptr) out.push_back(c);
            return out; }, picked)) p.edit.a = picked;
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Takes the place of the form you replace: its slot in the animation. It keeps its own size; the Studio only places it so it is framed like the replaced one."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Pair technique"));
    ImGui::SameLine(em * 10);
    if (pick("tech", p.edit.tech.empty() ? tr("pick a technique") : techTitle(ix, p.edit.tech), em * 14, [&](const std::string &q) { return techChoices(ix, q); }, picked)) p.edit.tech = picked;
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Its MP is what both partners pay. It must play script 12, the pair animation."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Comes out"));
    ImGui::SameLine(em * 10);
    if (!p.otherResult) {
        ImGui::TextUnformatted(base != nullptr && !base->result.empty() ? partnerFormTitle(ix, base->result).c_str() : tr("the pair's own"));
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", tr("(the pair's own; it is never moved)"));
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(tr("Bring out another Digimon")) + "###otherresult").c_str())) p.otherResult = true;
    } else {
        if (pick("digimon", p.edit.digimon.empty() ? tr("pick a Digimon") : partnerFormTitle(ix, p.edit.digimon), em * 14, [&](const std::string &q) { return resultChoices(ix, p.view, q); }, picked)) p.edit.digimon = picked;
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(tr("Use the pair's own")) + "###ownresult").c_str())) {
            p.otherResult = false;
            p.edit.digimon.clear();
        }
    }
    ImGui::TextColored(themeTextMuted(), "%s", trf("Where the new model sits: up / down %d%%, closer / farther %d%% (0: automatic). Change it on the pair's row (Edit framing), where the reference pictures are.", p.edit.up, p.edit.back).c_str());
    if (base != nullptr && !p.edit.a.empty()) {
        const std::string kept = p.replaceFirst ? base->b : base->a;
        const std::string out = p.otherResult && !p.edit.digimon.empty() ? p.edit.digimon : base->result;
        drawModel(ix, p.edit.a, mod, em * 5, partnerFormTitle(ix, p.edit.a).c_str());
        ImGui::SameLine();
        ImGui::TextUnformatted("+");
        ImGui::SameLine();
        drawModel(ix, kept, mod, em * 5, partnerFormTitle(ix, kept).c_str());
        ImGui::SameLine();
        ImGui::TextUnformatted("=");
        ImGui::SameLine();
        drawModel(ix, out, mod, em * 5, digimonTitle(ix, out).c_str());
    }
    if (ImGui::Button((std::string(ICON_PLUS "  ") + (p.isNew ? tr("Add the pair") : tr("Update the pair")) + "###dnaok").c_str())) {
        if (p.isNew) p.edit.key = p.key;
        else
            for (const DnaDoc::Rec &x : p.doc.records())
                if (x.key == p.edit.key) { // the framing is edited on the row: what the file holds now stays
                    p.edit.up = x.up;
                    p.edit.back = x.back;
                }
        std::string why;
        DnaDoc::Rec r = p.edit;
        if (!p.otherResult) r.digimon.clear();
        if (dnaRecordFor(p.view, p.basePair, p.replaceFirst, p.edit.a, r, why)) why = p.doc.check(r);
        if (why.empty() && !p.doc.set(r, why)) {
        }
        if (why.empty()) {
            p.messageOk = p.doc.save(why);
            p.message = p.messageOk ? trf("Saved %s", p.doc.file().c_str()) : why;
            if (p.messageOk) {
                p.editing = false;
                p.generation++;
            } else {
                p.error = why;
            }
        } else {
            p.error = why;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button((std::string(tr("Cancel")) + "###dnacancel").c_str())) {
        p.editing = false;
        p.error.clear();
    }
    if (!p.error.empty()) ImGui::TextColored(themeError(), "%s", p.error.c_str());
}

void drawBlast(Panel &p, const ContentIndex &ix, const std::string &mod, const std::string &form, bool canEdit) {
    const float em = ImGui::GetFontSize();
    const auto it = p.view.blast.find(form);
    if (it == p.view.blast.end()) return;
    if (p.blastFor != form) {
        p.blastFor = form;
        p.blast = it->second;
    }
    ImGui::TextUnformatted(tr("Blast forms"));
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", tr("What a blast turns this form into, by the partner's level."));
    for (int t = 0; t < 5; t++) {
        ImGui::PushID(t);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", dnaBlastTierWord(t).c_str());
        ImGui::SameLine(em * 10);
        std::string picked;
        ImGui::BeginDisabled(!canEdit);
        if (pick("blast", p.blast[static_cast<size_t>(t)].empty() ? tr("none") : partnerFormTitle(ix, p.blast[static_cast<size_t>(t)]), em * 14, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) p.blast[static_cast<size_t>(t)] = picked;
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    if (canEdit) {
        const bool differs = p.blast != it->second;
        ImGui::BeginDisabled(!differs);
        if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save the blast forms") + "###saveblast").c_str())) {
            std::string why;
            p.messageOk = dnaSetBlast(mod, lastPart(form), p.blast, why);
            p.message = p.messageOk ? trf("Saved the blast forms of %s", form.c_str()) : why;
            if (p.messageOk) p.generation++;
        }
        ImGui::EndDisabled();
    } else {
        ImGui::TextColored(themeTextMuted(), "%s", tr("The game's own forms have fixed blast forms (they live in the game's tables); a form of your mod can set its own."));
    }
}

} // namespace

void drawDnaPanel(const char *id, const std::string &mod, const std::vector<std::string> &forms, const ContentIndex &ix) {
    Panel &p = gPanels[id];
    if (forms.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("No forms yet: pick the form it starts as."));
        return;
    }
    if (std::find(forms.begin(), forms.end(), p.form) == forms.end()) {
        p.form = forms.front();
        p.editing = false;
    }
    std::string sig = mod;
    for (const std::string &f : forms) sig += "|" + f;
    refresh(p, sig, forms);
    if (!mod.empty() && p.docMod != mod) {
        std::string why;
        p.doc.open(mod, why);
        p.docMod = mod;
    }
    const float em = ImGui::GetFontSize();
    const bool canEdit = !mod.empty() && p.doc.isOpen();
    ImGui::TextWrapped("%s", tr("In battle the switch card offers \"DV ADN\" when the incoming partner is the active one's pair: the two forms combine, a third Digimon comes out and does its special technique. A pair works with either form active."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Form"));
    ImGui::SameLine(em * 10);
    std::string picked;
    if (pick("form", partnerFormTitle(ix, p.form), em * 14, [&](const std::string &q) {
            std::vector<PartnerChoice> out;
            for (const std::string &f : forms)
                if (has(partnerFormTitle(ix, f) + " " + f, q)) out.push_back({f, partnerFormTitle(ix, f), ""});
            return out;
        }, picked)) {
        p.form = picked;
        p.editing = false;
        p.blastFor.clear();
    }
    const auto it = p.view.pairs.find(p.form);
    if (it == p.view.pairs.end() || it->second.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("This form pairs with no other form."));
    else
        for (size_t i = 0; i < it->second.size(); i++) drawPairRow(p, ix, mod, it->second[i], p.form, static_cast<int>(i), canEdit);
    ImGui::Spacing();
    if (canEdit && !p.editing) {
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add a DNA pair...") + "###adddna").c_str())) {
            p.editing = true;
            p.isNew = true;
            p.edit = DnaDoc::Rec();
            p.basePair.clear();
            p.replaceFirst = false;
            p.otherResult = false;
            if (const DnaScene *sc = dnaPairOf(p.view, p.form)) { // started from a form of a game pair: it stays, the new form is picked
                p.basePair = sc->a;
                p.replaceFirst = sc->b == p.form;
            } else {
                p.edit.a = p.form; // started from a form of the mod: it is the new one
            }
            p.key[0] = '\0';
            p.error.clear();
        }
    } else if (!canEdit) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Pairs are written in a mod's content/dna.json: open a form of your mod to add one."));
    }
    if (p.editing) drawEditor(p, ix, mod, p.form, false);
    for (const std::string &line : p.view.problems) ImGui::TextColored(themeError(), "%s", line.c_str());
    ImGui::Spacing();
    ImGui::Separator();
    const bool own = !mod.empty() && p.form.rfind(mod + ":", 0) == 0;
    drawBlast(p, ix, mod, p.form, own);
    if (!p.message.empty()) ImGui::TextColored(p.messageOk ? themeOk() : themeError(), "%s", p.message.c_str());
}

// ---- the window of a mod's DNA pairs ----

namespace {
struct Window {
    bool want = false, open = false;
    std::string mod, key;
};
Window W;
} // namespace

namespace {
struct ShotAsk {
    bool pending = false;
    std::string mod, record;
    int frames = 0;
};
ShotAsk gShotAsk;
} // namespace

void dnaShotRequest(const std::string &mod, const std::string &record) {
    dnaWindowRequest(mod, record);
    gShotAsk.pending = true;
    gShotAsk.mod = mod;
    gShotAsk.record = record;
    gShotAsk.frames = 0;
}

bool dnaShotReady() {
    if (gShotAsk.pending) return false;
    const auto it = gPanels.find("window:" + gShotAsk.mod);
    if (it == gPanels.end()) return false;
    const auto sh = it->second.shots.find(gShotAsk.record);
    if (sh == it->second.shots.end() || !sh->second.open) return false;
    if (sh->second.stage != 0 || (sh->second.wantRun && sh->second.why.empty())) return false;
    return ++gShotAsk.frames > 6; // the textures are loaded and drawn
}

void dnaWindowRequest(const std::string &mod, const std::string &key) {
    const auto old = gPanels.find("window:" + mod);
    if (old != gPanels.end()) { // a new session of the window: the framing "Recommended" goes back to is what the file holds now
        shotsStopAll(old->second);
        gPanels.erase(old);
    }
    W.want = true;
    W.mod = mod;
    W.key = key;
}

bool dnaWindowIsOpen() { return W.open; }

namespace {
bool framingUnsaved(const std::string &mod) {
    const auto it = gPanels.find("window:" + mod);
    if (it == gPanels.end()) return false;
    for (const auto &kv : it->second.drafts)
        if (kv.second.dirty()) return true;
    return false;
}
} // namespace

void drawDnaWindow(const ContentIndex &ix) {
    for (auto &kv : gPanels) // a game making pictures is read even while no panel is drawn: its output must not fill the pipe
        for (auto &sh : kv.second.shots) shotsPoll(sh.second);
    if (W.want) {
        W.want = false;
        W.open = true;
        ImGui::OpenPopup("###dnawindow");
    }
    if (!W.open) return;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 58, vp->Size.y * 0.8f), ImGuiCond_Appearing);
    const std::string title = trf("DNA pairs of %s", W.mod.c_str()) + "###dnawindow";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        W.open = false;
        return;
    }
    DnaDoc doc;
    std::string why;
    std::vector<std::string> forms;
    if (doc.open(W.mod, why))
        for (const DnaDoc::Rec &r : doc.records())
            for (const std::string &f : {r.a, r.b})
                if (std::find(forms.begin(), forms.end(), f) == forms.end()) forms.push_back(f);
    if (forms.empty())
        for (const PartnerChoice &c : partnerFormChoices(ix, "")) forms.push_back(c.ref);
    ImGui::BeginChild("##dnabody", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()));
    drawDnaPanel(("window:" + W.mod).c_str(), W.mod, forms, ix);
    if (gShotAsk.pending && gShotAsk.mod == W.mod) {
        const auto it = gPanels.find("window:" + W.mod);
        if (it != gPanels.end() && it->second.doc.isOpen()) {
            Panel &p = it->second;
            p.drafts[gShotAsk.record].begin(p.doc, gShotAsk.record);
            p.shots[gShotAsk.record].open = true;
            p.shots[gShotAsk.record].wantRun = true;
            gShotAsk.pending = false;
        }
    }
    ImGui::EndChild();
    const auto closeWindow = [&]() {
        const auto it = gPanels.find("window:" + W.mod);
        if (it != gPanels.end()) {
            for (auto &kv : it->second.drafts) kv.second.cancel();
            shotsStopAll(it->second);
        }
        W.open = false;
        ImGui::CloseCurrentPopup();
    };
    bool closeNow = false;
    if (ImGui::Button(trId("Close"))) {
        if (framingUnsaved(W.mod)) ImGui::OpenPopup("###framingunsaved");
        else closeNow = true;
    }
    if (ImGui::BeginPopupModal((std::string(tr("Save the framing?")) + "###framingunsaved").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(tr("The framing of a pair has changes that are not saved."));
        const auto it = gPanels.find("window:" + W.mod);
        if (ImGui::Button((std::string(tr("Save")) + "###unsavedsave").c_str()) && it != gPanels.end()) {
            std::string err;
            bool all = true;
            for (auto &kv : it->second.drafts)
                if (kv.second.dirty() && !kv.second.save(it->second.doc, kv.first, err)) {
                    all = false;
                    it->second.message = err;
                    it->second.messageOk = false;
                }
            ImGui::CloseCurrentPopup();
            closeNow = all;
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(tr("Discard")) + "###unsaveddiscard").c_str())) {
            ImGui::CloseCurrentPopup();
            closeNow = true;
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(tr("Keep editing")) + "###unsavedkeep").c_str())) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (closeNow) closeWindow();
    ImGui::EndPopup();
}
