// DW3 Mod Studio (ADR-017): the window, the dock layout and the main loop.
//
// The layout follows ADR-017 §3: Mods and the Scene tree on the left, the Map in the centre, the Inspector on the right and the
// Problems at the bottom. Each panel lives in its own file (stage_browser, scene_tree, map_view, inspector,
// problems_panel); this file owns the window, the menu actions (save, revert, close, quit with the "unsaved changes"
// question), the layout that is remembered between runs, the open stage and the loop.
#include "studio.h"
#include "dna_ui.h"

#include <SDL.h>
#include <SDL_opengl.h> // glViewport, glClear: OpenGL 1.1, present everywhere
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "kick_tree.h"
#include "file_dialog.h"
#include "imgui.h"
#include "imgui_internal.h" // DockBuilder: the first layout
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include "behaviour_ui.h"
#include "catalogue.h"
#include "copy_dialog.h"
#include "edit_commands.h"
#include "first_open.h"
#include "flags_panel.h"
#include "inspector.h"
#include "scene_tree.h"
#include "asset_grid.h"
#include "map_view.h"
#include "menu_bar.h"
#include "mod_texts.h"
#include "panels.h"
#include "pickers.h"
#include "problems_panel.h"
#include "process_launch.h"
#include "screenshot.h"
#include "manage_ui.h"
#include "mod_manage.h"
#include "smoke_behaviour.h"
#include "emotes.h"
#include "smoke_patch.h"
#include "smoke_manage.h"
#include "smoke_zip.h"
#include "smoke_browser.h"
#include "records_model.h"
#include "smoke_digimon.h"
#include "smoke_new_digimon.h"
#include "smoke_partners.h"
#include "smoke_dna.h"
#include "partner_editor.h"
#include "smoke_item_groups.h"
#include "smoke_records.h"
#include "smoke_art_import.h"
#include "smoke_defaults.h"
#include "smoke_pieces_all.h"
#include "smoke_materials.h"
#include "art_ui.h"
#include "model_ui.h"
#include "smoke_models.h"
#include "game_texts.h"
#include "media_ui.h"
#include "smoke_media.h"
#include "record_editor.h"
#include "smoke_tables.h"
#include "table_editor.h"
#include "content_browser.h"
#include "smoke_edit.h"
#include "smoke_play_pieces.h"
#include "smoke_pieces.h"
#include "smoke_floor_parts.h"
#include "smoke_piece_capture.h"
#include "smoke_piece_stretch.h"
#include "connections.h"
#include "smoke_connections.h"
#include "smoke_scene_tree.h"
#include "smoke_assets.h"
#include "smoke_asset_library.h"
#include "smoke_modes.h"
#include "smoke_patch_tools.h"
#include "modes.h"
#include "pieces_select_ui.h"
#include "pieces_ui.h"
#include "session_copy.h"
#include "smoke_texture.h"
#include "smoke_undo.h"
#include "tool_texture.h"
#include "smoke_export.h"
#include "smoke_pickers.h"
#include "stage_browser.h"
#include "stage_copy.h"
#include "stage_view.h"
#include "test_profile.h"
#include "smoke_profile.h"
#include "smoke_story.h"
#include "story_guide.h"
#include "mechanics.h"
#include "smoke_character.h"
#include "smoke_mechanics.h"
#include "theme.h"
#include "thumbs.h"
#include "previews.h"
#include "smoke_previews.h"
#include "tools.h"
#include "ui_scale.h"
#include "i18n.h"
#include <fstream>
#include <sstream>
#include "help_menu.h"
#include "smoke_menus.h"

extern "C" {
int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c: the disc the command line names, else the one the game remembers
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace {

struct Studio {
    SDL_Window *window = nullptr;
    int width = 1440, height = 900; // the window's size (--studio-window)
    SDL_GLContext gl = nullptr;
    StageBrowser browser;
    std::unique_ptr<StageView> stage; // the open stage, null for none
    std::string openError;            // why the last stage could not be opened
    bool resetLayout = false; // View > Reset layout
    bool layoutReady = false; // the dock layout exists (read from the ini or built); false asks for the default one
    bool quit = false;
    std::string title;        // the window title as last set

    // Something the user asked for that throws the open stage away; it waits here while the "unsaved changes" question is up.
    enum class Then { None, Open, Close, Revert, Quit } then = Then::None;
    std::string thenMod, thenStage, thenEvent; // thenEvent: the event to select once the stage is open (a link of the Main character section)
    bool askOpen = false;     // the question must be opened this frame
    CopyDialog copyDialog;    // "Copy as new stage"
    FirstOpen firstOpen;      // the export of the game's data (first open, File > Export the game's data...)
    ManageUi manage;          // the Mods panel's dialogs (new mod, rename, delete...)
    HelpUi help;              // the Help menu's windows (keyboard shortcuts, About)
    std::function<void()> afterClose; // what to do once the open stage is closed (a delete or rename of the mod it belongs to)
    int menuFrames = 0;       // frames drawn with the screenshot's context menu open
    int deleteFrames = 0;     // --studio-test-delete-ui: frames drawn; the delete is confirmed at frame 3, the run ends at frame 8
    const StudioOptions *opt = nullptr;
    long long testGame = 0;   // the game the last Test started (process_launch.h handle), 0 when none runs
    bool askTest = false;     // "Test anyway?" must be opened this frame (the stage has validation errors)
    bool askSaveTest = false; // "Test saves the stage first" must be opened this frame (the stage has unsaved changes)
    bool askRestore = false;  // "Restore the version before this session?" must be opened this frame
    std::string notice;       // a message for a dialog (Test could not start); empty for none
    bool noticeOpen = false;
    bool noticeRestore = false; // the notice is about Restore (its dialog is titled so), not about Test
    // A click in the Flags panel on a place of another stage: that stage opens and then this item (and talk) is selected.
    bool pendingSelect = false;
    std::string pendingStage;
    ItemRef pendingItem;
    int pendingTalk = -1;
    int pendingEvent = -1; // a click in the Story guide: select the event with this id once the stage is open
};

// The default layout. It is built when the ini file has none (first run) or when the user picks View > Reset layout.
void buildLayout(ImGuiID dock) {
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
    // The shares are for a big window; a smaller one (1280x720 laptops) gives the Map more room: narrower side columns and a shorter bottom dock.
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    const bool narrow = work.x < 1500.0f, short_ = work.y < 800.0f;
    ImGuiID centre = dock;
    ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, narrow ? 0.235f : 0.28f, nullptr, &centre);
    ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, short_ ? 0.34f : 0.42f, nullptr, &left); // the Scene tree under Mods (the content browser wants the room)
    ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, narrow ? 0.27f : 0.34f, nullptr, &centre);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, short_ ? 0.235f : 0.30f, nullptr, &centre);
    ImGuiID bottomRight = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, narrow ? 0.38f : 0.42f, nullptr, &bottom); // the Assets browser takes the bottom's left (only in modes that place something), Flags and Problems its right
    ImGui::DockBuilderDockWindow(winId(kTreeWindow), left);
    ImGui::DockBuilderDockWindow(winId(kSceneWindow), leftBottom);
    ImGui::DockBuilderDockWindow(winId(kInspectorWindow), right);
    ImGui::DockBuilderDockWindow(winId(kStoryWindow), right); // a tab beside the Inspector, once the View menu opens it
    ImGui::DockBuilderDockWindow(winId(kMechanicsWindow), right); // the same for the Mechanics guide
    ImGui::DockBuilderDockWindow(winId(kModelWindow), right); // and the 3D model (W21g), which opens when a Digimon asks for it
    ImGui::DockBuilderDockWindow(winId(kAssetsWindow), bottom);
    ImGui::DockBuilderDockWindow(winId(kFlagsWindow), bottomRight); // a tab beside Problems
    ImGui::DockBuilderDockWindow(winId(kProblemsWindow), bottomRight);
    ImGui::DockBuilderDockWindow(winId(kMapWindow), centre);
    ImGui::DockBuilderFinish(dock);
}

// Opens <mod>:<name>; on failure the reason goes to openError (the Problems panel shows it).
bool openStage(Studio &s, const std::string &mod, const std::string &name) {
    if (mod == kOriginalMod) { // an original stage of the game: the exported stage-v1 folder, read-only
        std::string dir = originalStageFolder(name), err;
        std::unique_ptr<StageView> v = dir.empty() ? nullptr : openOriginalStageView(name, dir, err);
        if (v == nullptr) {
            s.openError = mod + ":" + name + ": " + (dir.empty() ? std::string(tr("the data folder is unknown")) : err) + " " +
                          tr("(export the game's data: File > Export the game's data...)");
            return false;
        }
        s.openError.clear();
        s.stage = std::move(v);
        return true;
    }
    std::string dir = stageFolder(mod, name), err;
    if (dir.empty()) {
        s.openError = trf("there is no mod named %s", mod.c_str());
        return false;
    }
    std::unique_ptr<StageView> v;
    if (isOriginalStageName(name.c_str())) { // a patch of an original stage: needs the exported original under it
        v = openPatchStageView(mod, name, dir, err);
        if (v == nullptr) {
            s.openError = mod + ":" + name + ": " + err + " " + tr("(the patch needs the game's exported data: File > Export the game's data...)");
            return false;
        }
    } else {
        v = openStageView(mod, name, dir, err);
    }
    if (v == nullptr) {
        s.openError = mod + ":" + name + ": " + err;
        return false;
    }
    s.openError.clear();
    s.stage = std::move(v); // the old stage's textures are freed with it
    return true;
}

// "<mod>:<stage>" as given on the command line.
bool openFromArgument(Studio &s, const char *arg) {
    const char *colon = std::strchr(arg, ':');
    if (colon == nullptr || colon == arg || colon[1] == '\0') {
        s.openError = std::string("--studio-open wants <mod>:<stage>, got ") + arg;
        return false;
    }
    return openStage(s, std::string(arg, colon), colon + 1);
}

// An interactive Studio opens maximized (the owner asked: a small window first looks bad); headless proofs and shots keep s.width x s.height.
bool openWindow(Studio &s, bool maximized) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "studio: SDL could not start: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    s.window = SDL_CreateWindow("DW3 Mod Studio", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, s.width, s.height,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (maximized ? SDL_WINDOW_MAXIMIZED : 0));
    if (s.window == nullptr) {
        std::fprintf(stderr, "studio: the window could not open: %s\n", SDL_GetError());
        return false;
    }
    s.gl = SDL_GL_CreateContext(s.window);
    if (s.gl == nullptr) {
        std::fprintf(stderr, "studio: OpenGL 3.3 is not available: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_MakeCurrent(s.window, s.gl);
    SDL_GL_SetSwapInterval(1);
    return true;
}

void closeWindow(Studio &s) {
    connectionsFree(); // the picker's second stage view owns textures of this GL context
    if (s.gl) SDL_GL_DeleteContext(s.gl);
    if (s.window) SDL_DestroyWindow(s.window);
    SDL_Quit();
}

// ---- the stage: save, revert, close, and the question before something is lost ---------------------------------------

bool dirty(const Studio &s) { return s.stage != nullptr && s.stage->history.dirty(); }

// Writes the stage into its own folder, then validates it again. False with a reason in openError.
bool saveStage(Studio &s) {
    if (s.stage == nullptr || s.stage->readOnly) return true; // an original stage is never written
    std::string why;
    if (!sessionSaveStage(*s.stage, why)) { // the first Save of a stage keeps its old version first (session_copy.h)
        s.openError = trf("could not save %s:%s: %s", s.stage->mod.c_str(), s.stage->name.c_str(), why.c_str());
        return false;
    }
    s.openError.clear();
    s.stage->history.markClean();
    revalidateStage(*s.stage);
    waysInInvalidate(); // its exits are on disk now
    return true;
}

void doThen(Studio &s) {
    switch (s.then) {
    case Studio::Then::Open:
        if (openStage(s, s.thenMod, s.thenStage) && s.stage != nullptr) connectionsAfterOpen(*s.stage); // the Connections buttons: centre the arrival, add the way back
        if (s.openError.empty() && s.stage != nullptr && !s.thenEvent.empty())
            for (int i = 0; i < s.stage->stage.events.n; i++)
                if (s.thenEvent == s.stage->stage.events.v[i].id) s.stage->selected = ItemRef{ItemKind::Event, i};
        s.thenEvent.clear();
        break;
    case Studio::Then::Close:
        s.stage.reset();
        s.openError.clear();
        if (s.afterClose) {
            std::function<void()> go = std::move(s.afterClose);
            s.afterClose = nullptr;
            go();
        }
        break;
    case Studio::Then::Revert:
        if (s.stage != nullptr) {
            std::string mod = s.stage->mod, name = s.stage->name;
            openStage(s, mod, name); // loads the folder again: the edits and the undo stack are gone
        }
        break;
    case Studio::Then::Quit: s.quit = true; break;
    case Studio::Then::None: break;
    }
    s.then = Studio::Then::None;
}

// Asks to do something that throws the open stage away: straight away when nothing is unsaved, else through the question.
void requestThen(Studio &s, Studio::Then what, const std::string &mod = "", const std::string &stage = "") {
    s.then = what;
    s.thenMod = mod;
    s.thenStage = stage;
    if (dirty(s)) s.askOpen = true;
    else doThen(s);
}

// Presses, typing and the wheel: what the Studio ignores while the file picker is open. Releases still go through (the click that opened
// the picker must not stay held), and so do window and quit events.
bool isUserInput(const SDL_Event &e) {
    switch (e.type) {
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEWHEEL: case SDL_KEYDOWN: case SDL_TEXTINPUT: case SDL_TEXTEDITING:
    case SDL_CONTROLLERBUTTONDOWN: return true;
    default: return false;
    }
}

void drawUnsavedQuestion(Studio &s) {
    if (s.askOpen) {
        ImGui::OpenPopup(trId("Unsaved changes"));
        s.askOpen = false;
    }
    ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(trId("Unsaved changes"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (s.stage != nullptr) ImGui::Text(tr("%s:%s has changes that are not saved."), s.stage->mod.c_str(), s.stage->name.c_str());
    bool revert = s.then == Studio::Then::Revert;
    ImGui::TextUnformatted(revert ? tr("Revert goes back to the last saved version.") : tr("What should happen to them?"));
    ImGui::Spacing();
    if (!revert && ImGui::Button(trId("Save"))) {
        if (saveStage(s)) doThen(s);
        else {
            s.then = Studio::Then::None;
            s.afterClose = nullptr;
        }
        ImGui::CloseCurrentPopup();
    }
    if (!revert) ImGui::SameLine();
    if (ImGui::Button(revert ? trId("Revert") : trId("Discard"))) {
        doThen(s);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        s.then = Studio::Then::None;
        s.afterClose = nullptr; // a delete or rename that waited for the close is dropped
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---- Test: the game in a new process, straight into the open stage ------------------------------------------------------------------

// The command line the Test button runs: this executable, the disc, and --start-stage <mod>:<stage>[@<spawn>] (the game's own argument, pc/boot.c).
// frames > 0 puts a frame count before it (the headless proof); the button gives none, so the game runs until its window is closed.
// False with a reason in why (the text of the dialog) when there is no disc to give it.
bool buildTestCommandFor(const Studio &s, const StageView &v, int frames, std::vector<std::string> &args, std::string &why) {
    char bin[1024] = "";
    if (!dpToolDisc(s.opt != nullptr ? s.opt->disc : nullptr, bin, sizeof bin)) {
        why = tr("The game does not know your disc yet, so it cannot be started from here.\n"
                 "Start the game once with your disc (run the game and pick the .bin or .cue when it asks), or start the Studio as\n"
                 "  boot \"<your disc>.bin\" --studio\n"
                 "and press Test again.");
        return false;
    }
    std::string exe = currentExecutable();
    if (exe.empty()) {
        why = tr("The Studio could not find its own program to start the game with.");
        return false;
    }
    std::string stage = v.patch ? std::string(kOriginalMod) + ":" + v.name : v.mod + ":" + v.name; // a patch is tested on its original stage, mods on
    if (!v.readOnly && !v.patch && v.selected.kind == ItemKind::Spawn && v.selected.index >= 0 && v.selected.index < v.stage.spawns.n)
        stage += std::string("@") + v.stage.spawns.v[v.selected.index].id;
    args = {exe, bin};
    if (frames > 0) args.push_back(std::to_string(frames));
    args.push_back("--start-stage");
    args.push_back(stage);
    // the stage's test profile: its saved file, or the shown one (suggested or edited) written to the cache folder, so a test always runs with what the section shows
    std::string profilePath, note, perr;
    if (!profileForTest(v, profilePath, note, perr)) {
        why = trf("The test profile could not be prepared: %s", perr.c_str());
        return false;
    }
    args.push_back("--test-profile");
    args.push_back(profilePath);
    return true;
}

bool buildTestCommand(const Studio &s, int frames, std::vector<std::string> &args, std::string &why) {
    if (s.stage == nullptr) {
        why = tr("Open a stage first.");
        return false;
    }
    return buildTestCommandFor(s, *s.stage, frames, args, why);
}

void showNotice(Studio &s, const std::string &text, bool restore = false) {
    s.noticeRestore = restore;
    s.notice = text;
    s.noticeOpen = true;
}

void runTest(Studio &s) {
    std::vector<std::string> args;
    std::string why;
    if (!buildTestCommand(s, 0, args, why)) {
        showNotice(s, why);
        return;
    }
    if (!launchProcess(args, {}, false, nullptr, why, &s.testGame)) {
        showNotice(s, trf("The game could not be started: %s", why.c_str()));
        return;
    }
    showNotice(s, tr("Starting the game... Test is off until you close it."));
    std::printf("studio: test: %s\n", commandLineText(args).c_str());
    std::printf("studio: test used %s\n", profileLastTestNote().c_str());
}

// Puts the session copy of the open stage back (File > Restore the version before this session...) and opens the stage again: the edits and the undo stack are gone.
void restoreSession(Studio &s) {
    if (s.stage == nullptr) return;
    const std::string mod = s.stage->mod, name = s.stage->name;
    std::string current, why;
    if (!sessionRestoreStage(*s.stage, current, why)) {
        if (current.empty()) showNotice(s, trf("The version before this session could not be restored: %s", why.c_str()), true);
        else showNotice(s, trf("The version before this session could not be restored: %s. The files that were there are kept in %s", why.c_str(), current.c_str()), true);
        return;
    }
    openStage(s, mod, name);
    showNotice(s, trf("The stage is back as it was before this session. What was there is kept in %s", current.c_str()), true);
}

// Test: with unsaved changes it asks first (the game reads the stage from disk); asks "Test anyway?" when the saved stage still has errors.
void continueTest(Studio &s) {
    if (s.stage == nullptr) return;
    if (!s.stage->readOnly && s.stage->errors > 0) s.askTest = true;
    else runTest(s);
}

void requestTest(Studio &s) {
    if (s.stage == nullptr) return;
    if (processRunning(s.testGame)) { // one game at a time: a second press while it loads used to start another one
        showNotice(s, tr("The game from the last Test is still open: close it to test again."));
        return;
    }
    s.testGame = 0;
    if (testAsksBeforeSaving(*s.stage)) s.askSaveTest = true;
    else continueTest(s);
}

void drawTestDialogs(Studio &s) {
    ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    if (s.askSaveTest) {
        ImGui::OpenPopup(trId("Save and test?"));
        s.askSaveTest = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Save and test?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("Test saves the stage first: the game reads it from disk."));
        ImGui::TextDisabled("%s", tr("The version from before this session stays available in File > Restore the version before this session..."));
        ImGui::Spacing();
        if (ImGui::Button(trId("Save and test"))) {
            ImGui::CloseCurrentPopup();
            if (saveStage(s)) continueTest(s); // else the reason is in the Problems panel
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (s.askRestore) {
        ImGui::OpenPopup(trId("Restore the version before this session?"));
        s.askRestore = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Restore the version before this session?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string copy = s.stage != nullptr ? sessionCopyOf(s.stage->dir) : std::string();
        ImGui::TextUnformatted(tr("The stage and its mod's texts go back to how they were before the first Save of this session."));
        ImGui::TextUnformatted(tr("What is there now (saved or not) is kept as a copy in the .trash folder next to your mods, named ...-replaced-<date>."));
        ImGui::TextDisabled("%s", copy.c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("Restore"))) {
            ImGui::CloseCurrentPopup();
            restoreSession(s);
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (s.askTest) {
        ImGui::OpenPopup(trId("Test anyway?"));
        s.askTest = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(trId("Test anyway?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(tr("%d problem(s) with errors are listed for this stage. The game may refuse it or run it wrong."), s.stage != nullptr ? s.stage->errors : 0);
        if (ImGui::Button(trId("Test anyway"))) {
            runTest(s);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (s.noticeOpen) {
        ImGui::OpenPopup(s.noticeRestore ? trId("Restore the version") : trId("Test"));
        s.noticeOpen = false;
    }
    ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(s.noticeRestore ? trId("Restore the version") : trId("Test"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(s.notice.c_str());
        ImGui::Spacing();
        if (ImGui::Button(trId("OK")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// The headless proof of the Test button (--studio-test-launch): the command it runs, and the same with a frame count and a headless
// environment, run to the end. Returns the game's exit code (1 when it could not start).
int runTestLaunchSmoke(Studio &s) {
    std::vector<std::string> args, headless;
    std::string why;
    if (!buildTestCommand(s, 0, args, why) || !buildTestCommand(s, 120, headless, why)) {
        std::fprintf(stderr, "studio: test: %s\n", why.c_str());
        return 1;
    }
    std::printf("studio: test command: %s\n", commandLineText(args).c_str());
    std::printf("studio: test smoke command: %s\n", commandLineText(headless).c_str());
    int code = 1;
    // only this proof sets the child's environment: the game has no window to show here
    if (!launchProcess(headless, {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}}, true, &code, why)) {
        std::fprintf(stderr, "studio: test: %s\n", why.c_str());
        return 1;
    }
    std::printf("studio: test child exit code %d\n", code);
    return code;
}

void handleBrowserAction(Studio &s, const StudioOptions &opt, const BrowserAction &a);

void doMenuAction(Studio &s, MenuAction a) {
    const MenuAction act = a;
    switch (a) {
    case MenuAction::Save: saveStage(s); break;
    case MenuAction::Revert: requestThen(s, Studio::Then::Revert); break;
    case MenuAction::Close: requestThen(s, Studio::Then::Close); break;
    case MenuAction::Quit: requestThen(s, Studio::Then::Quit); break;
    case MenuAction::Undo:
        if (s.stage != nullptr) s.stage->history.undo(*s.stage);
        break;
    case MenuAction::Redo:
        if (s.stage != nullptr) s.stage->history.redo(*s.stage);
        break;
    case MenuAction::CopyAsNew:
        if (s.stage != nullptr && s.stage->readOnly) openCopyDialog(s.copyDialog, *s.stage);
        break;
    case MenuAction::CreatePatch:
        if (s.stage != nullptr && s.stage->readOnly) openCopyDialog(s.copyDialog, *s.stage, true);
        break;
    case MenuAction::Test: requestTest(s); break;
    case MenuAction::RestoreSession: s.askRestore = true; break;
    case MenuAction::ExportData: firstOpenRequest(s.firstOpen, *s.opt); break;
    case MenuAction::ResetLayout:
        s.layoutReady = false;
        s.resetLayout = true;
        break;
    case MenuAction::NewMod:
    case MenuAction::InstallMod:
    case MenuAction::ExportMod:
    case MenuAction::OpenModFolder: {
        BrowserAction a;
        a.act = act == MenuAction::NewMod ? BrowserAct::NewMod : act == MenuAction::InstallMod ? BrowserAct::InstallZip : act == MenuAction::ExportMod ? BrowserAct::ExportZip : BrowserAct::OpenFolder;
        if (s.browser.selectedMod >= 0 && s.browser.selectedMod < modsReportCount()) a.mod = modsReportAt(s.browser.selectedMod)->name;
        if ((a.act == BrowserAct::ExportZip || a.act == BrowserAct::OpenFolder) && a.mod.empty()) break; // they act on the mod picked in the Mods panel
        handleBrowserAction(s, *s.opt, a);
        break;
    }
    case MenuAction::Duplicate:
        if (s.stage != nullptr) toolsDuplicateSelected(*s.stage);
        break;
    case MenuAction::Delete:
        if (s.stage != nullptr) toolsDeleteSelected(*s.stage);
        break;
    case MenuAction::ShowShortcuts: s.help.shortcutsRequested = true; break;
    case MenuAction::ShowAbout: s.help.aboutRequested = true; break;
    case MenuAction::OpenGuide: {
        const char *exe = portPathsExeDir();
        const std::string file = helpGuideFile(i18nLanguage(), exe != nullptr ? exe : "");
        std::string err;
        if (file.empty() || !openInFileManager(file, err)) {
            ManageResult r;
            r.error = file.empty() ? trf("The guide is not in this install. It is the file docs/modding/%s of the project.", i18nLanguage() == StudioLang::Spanish ? "README.md" : "README.en.md") : err;
            manageShowResult(s.manage, TR_NOOP("Modding guide"), r);
        }
        break;
    }
    case MenuAction::None: break;
    }
}

MenuState menuStateOf(const Studio &s) {
    MenuState m;
    m.hasMod = s.browser.selectedMod >= 0 && s.browser.selectedMod < modsReportCount();
    if (s.stage == nullptr) return m;
    m.canDuplicate = toolsCanDuplicate(*s.stage);
    m.canDelete = toolsCanDelete(*s.stage);
    const EditHistory &h = s.stage->history;
    m.hasStage = true;
    m.canCopy = s.stage->readOnly;
    m.canRestore = !s.stage->readOnly && !sessionCopyOf(s.stage->dir).empty();
    m.canPlace = !s.stage->readOnly;
    m.dirty = h.dirty() && !s.stage->readOnly;
    m.canUndo = h.canUndo();
    m.testRunning = processRunning(s.testGame);
    m.canRedo = h.canRedo();
    m.undoLabel = h.undoLabel();
    m.redoLabel = h.redoLabel();
    return m;
}

// "DW3 Mod Studio — <mod>:<stage>", with a * when there are unsaved changes.
void updateTitle(Studio &s) {
    std::string t = "DW3 Mod Studio";
    if (s.stage != nullptr && s.stage->readOnly)
        t += " \xE2\x80\x94 " + s.stage->name + (s.stage->originalName.empty() ? "" : " " + s.stage->originalName) + " (" + tr("read-only") + ")";
    else if (s.stage != nullptr) t += " \xE2\x80\x94 " + s.stage->mod + ":" + s.stage->name + (dirty(s) ? " *" : "");
    if (t == s.title) return;
    s.title = t;
    SDL_SetWindowTitle(s.window, t.c_str());
}

// ---- Copy as new stage --------------------------------------------------------------------------------------------

bool modInReport(const std::string &mod) {
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) return true;
    return false;
}

// Reads the mods folder again after a mod was made, and the Mods panel's lists.
void rescanAfterCopy(Studio &s, const StudioOptions &opt) {
    if (opt.rescanMods != nullptr) opt.rescanMods();
    else if (opt.modsDir != nullptr) modsInit(opt.modsDir, nullptr);
    emotesReload(); // the mods' own balloons (emote-v1) are read again with the mods
    scanStages(s.browser);
    waysInInvalidate(); // the Ways in index names what the stage files say now
}

// The game's data was exported: everything that read it reads it again.
void rescanData(Studio &s, const StudioOptions &opt) {
    catalogueReload();
    refEntriesReload();
    rescanAfterCopy(s, opt);
}

// ---- Managing mods: the Mods panel's menus (T5k) ---------------------------------------------------------------------

std::string modsDirOf(const StudioOptions &opt) { return opt.modsDir != nullptr ? opt.modsDir : ""; }

// Does the action change the files of the open stage (so it is closed first)? A delete takes the stage or the mod it belongs to; a rename of a mod
// or a stage rewrites the references in every stage of the mod, so the open copy would write the old ones back.
bool affectsOpenStage(const Studio &s, const ManageRequest &req) {
    if (s.stage == nullptr || s.stage->readOnly || s.stage->mod != req.mod) return false;
    switch (req.kind) {
    case ManageKind::DeleteMod:
    case ManageKind::RenameMod:
    case ManageKind::RenameStage: return true;
    case ManageKind::DeleteStage: return s.stage->name == req.stage;
    default: return false;
    }
}

// Does the action and reads the mods and the stage lists again; the result goes to the dialog. `reopenMod`/`reopenStage` name a stage to open again.
bool applyManage(Studio &s, const StudioOptions &opt, const ManageRequest &req, const std::string &reopenMod, const std::string &reopenStage, bool report) {
    ManageResult r;
    performManage(req, modsDirOf(opt), r);
    rescanAfterCopy(s, opt);
    if (s.browser.selectedMod >= modsReportCount()) s.browser.selectedMod = -1;
    if (r.ok && !reopenStage.empty()) openStage(s, reopenMod, reopenStage);
    if (report || !r.ok) manageShowResult(s.manage, TR_NOOP("Mods"), r);
    return r.ok;
}

void runManage(Studio &s, const StudioOptions &opt, const ManageRequest &req) {
    std::string reopenMod, reopenStage;
    if (affectsOpenStage(s, req) && (req.kind == ManageKind::RenameMod || req.kind == ManageKind::RenameStage)) {
        reopenMod = req.kind == ManageKind::RenameMod ? req.newName : s.stage->mod;
        reopenStage = req.kind == ManageKind::RenameStage && s.stage->name == req.stage ? req.newName : s.stage->name;
    }
    if (affectsOpenStage(s, req)) {
        s.afterClose = [&s, &opt, req, reopenMod, reopenStage]() { applyManage(s, opt, req, reopenMod, reopenStage, true); };
        requestThen(s, Studio::Then::Close);
        return;
    }
    applyManage(s, opt, req, "", "", req.kind != ManageKind::SetEnabled);
}

// What a click in the Inspector asked for (inspector.h).
void handleInspectorRequest(Studio &s, const InspectorRequest &asked) {
    if (asked.createPatch) doMenuAction(s, MenuAction::CreatePatch);
    if (asked.test) doMenuAction(s, MenuAction::Test);
    if (!asked.setEnabledMod.empty()) {
        ManageRequest req;
        req.kind = ManageKind::SetEnabled;
        req.mod = asked.setEnabledMod;
        req.enable = asked.enable;
        runManage(s, *s.opt, req);
    }
    if (!asked.openStage.empty()) {
        s.thenEvent = asked.openEvent; // before requestThen: it may open the stage at once
        requestThen(s, Studio::Then::Open, asked.openMod, asked.openStage);
    }
}

// The part of the menus proof (W31b) that needs the Studio: the menu actions reach the right functions, Duplicate and Delete of the Edit menu act on the selected item, and the
// Inspector's "Turn the mod on / off" writes the [mods] line and the mod reads as off, then on.
bool runMenusStudio(Studio &s, const StudioOptions &opt, std::string &err) {
    auto fail = [&err](const std::string &why) { err = why; return false; };
    const MenuState none = menuStateOf(s);
    // 10. File > New mod... opens the dialog of a new mod; Help > Keyboard shortcuts / About ask for their windows; Export and Open folder need a mod picked
    s.browser.selectedMod = -1;
    if (menuStateOf(s).hasMod) return fail("hasMod is true with no mod picked");
    doMenuAction(s, MenuAction::ExportMod);
    if (s.manage.openRequested) return fail("Export mod ran with no mod picked");
    doMenuAction(s, MenuAction::NewMod);
    if (!s.manage.openRequested || s.manage.pending.kind != ManageKind::NewMod) return fail("File > New mod... did not open the new mod dialog");
    s.manage.openRequested = false;
    doMenuAction(s, MenuAction::ShowShortcuts);
    doMenuAction(s, MenuAction::ShowAbout);
    if (!s.help.shortcutsRequested || !s.help.aboutRequested) return fail("the Help menu did not ask for its windows");
    std::printf("studio: menus: File > New mod opens its dialog; Export mod needs a mod picked; Help asks for shortcuts and About\n");
    // 10. Edit > Duplicate / Delete on the selected item (the same functions as the Map's buttons)
    StageView &v = *s.stage;
    if (v.readOnly || v.stage.actors.n < 1) return fail("--studio-test-menus needs an editable stage with an actor (training-field:lower)");
    v.selected = ItemRef{ItemKind::None, 0};
    doMenuAction(s, MenuAction::Duplicate);
    if (menuStateOf(s).canDuplicate || menuStateOf(s).canDelete) return fail("Duplicate or Delete is enabled with nothing selected");
    const int actors = v.stage.actors.n;
    v.selected = ItemRef{ItemKind::Actor, 0};
    if (!menuStateOf(s).canDuplicate || !menuStateOf(s).canDelete) return fail("Duplicate or Delete is off with an actor selected");
    doMenuAction(s, MenuAction::Duplicate);
    if (v.stage.actors.n != actors + 1) return fail("Edit > Duplicate did not add an actor");
    v.selected = ItemRef{ItemKind::Actor, actors};
    doMenuAction(s, MenuAction::Delete);
    if (v.stage.actors.n != actors) return fail("Edit > Delete did not remove the copy");
    v.history.undo(v);
    v.history.undo(v);
    if (v.stage.actors.n != actors) return fail("undoing Delete and Duplicate did not restore the actors");
    std::printf("studio: menus: Edit > Duplicate +1 actor, Delete -1, both off with no selection (%d actors)\n", actors);
    (void)none;
    // 12. Turn the mod off and on from the Inspector's request
    int idx = -1;
    for (int i = 0; i < modsReportCount(); i++)
        if (std::strcmp(modsReportAt(i)->name, v.mod.c_str()) == 0) idx = i;
    if (idx < 0) return fail("the stage's mod is not listed");
    const std::string mod = v.mod;
    s.browser.selectedMod = idx;
    if (!menuStateOf(s).hasMod) return fail("hasMod is false with a mod picked");
    for (int pass = 0; pass < 2; pass++) {
        const bool enable = pass == 1;
        inspectorRequestSetEnabled(mod, enable);
        handleInspectorRequest(s, inspectorTakeRequest());
        for (int i = 0; i < modsReportCount(); i++) {
            const ModsReport *r = modsReportAt(i);
            if (mod != r->name) continue;
            if (enable ? r->status != MODS_REP_ACTIVE : (r->status != MODS_REP_DISABLED || !r->byUser)) return fail(std::string("the mod does not read as ") + (enable ? "on" : "off") + " after the Inspector's button");
        }
        char settings[1100] = "";
        portPath(PP_SETTINGS, settings, sizeof settings);
        std::ifstream f(settings);
        std::stringstream ss;
        ss << f.rdbuf();
        const bool line = ss.str().find("disabled = " + mod) != std::string::npos || ss.str().find("disabled=" + mod) != std::string::npos;
        if (line == enable) return fail(std::string("settings.ini ") + (line ? "still has" : "lacks") + " the disabled line after turning the mod " + (enable ? "on" : "off"));
    }
    (void)opt;
    std::printf("studio: menus: Inspector Turn the mod off -> settings.ini 'disabled' line, reads as off; Turn on -> active, line gone\n");
    return true;
}

void handleBrowserAction(Studio &s, const StudioOptions &opt, const BrowserAction &a) {
    std::string modsDir = modsDirOf(opt);
    switch (a.act) {
    case BrowserAct::None: break;
    case BrowserAct::NewStage:
        openNewStageDialog(s.copyDialog, s.stage.get(), a.mod);
        break;
    case BrowserAct::NewMod: manageBegin(s.manage, ManageKind::NewMod, "", "", modsDir, s.stage.get()); break;
    case BrowserAct::ToggleEnabled: {
        ManageRequest req;
        req.kind = ManageKind::SetEnabled;
        req.mod = a.mod;
        req.enable = a.enable;
        runManage(s, opt, req);
        break;
    }
    case BrowserAct::OpenFolder: {
        std::string err;
        if (!openInFileManager(modsDir + "/" + a.mod, err)) {
            ManageResult r;
            r.error = err;
            manageShowResult(s.manage, TR_NOOP("Open folder"), r);
        }
        break;
    }
    case BrowserAct::RenameMod: manageBegin(s.manage, ManageKind::RenameMod, a.mod, "", modsDir, s.stage.get()); break;
    case BrowserAct::ExportZip: manageExportZip(s.manage, a.mod, modsDir); break;
    case BrowserAct::InstallZip:
        manageInstallPick(s.manage, modsDir, [&s, o = &opt]() { rescanAfterCopy(s, *o); });
        break;
    case BrowserAct::DeleteMod: manageBegin(s.manage, ManageKind::DeleteMod, a.mod, "", modsDir, s.stage.get()); break;
    case BrowserAct::RenameStage: manageBegin(s.manage, ManageKind::RenameStage, a.mod, a.stage, modsDir, s.stage.get()); break;
    case BrowserAct::DuplicateStage: manageBegin(s.manage, ManageKind::DuplicateStage, a.mod, a.stage, modsDir, s.stage.get()); break;
    case BrowserAct::DeleteStage: manageBegin(s.manage, ManageKind::DeleteStage, a.mod, a.stage, modsDir, s.stage.get()); break;
    }
}

// Makes the copy and opens it, editable. A failure goes to openError (the Problems panel).
bool doCopy(Studio &s, const StudioOptions &opt, const CopyRequest &req, CopyResult &result) {
    if (req.blank) { // "New stage > Blank": made, then opened
        if (!createBlankStage(req.mod, req.createMod, req.name, req.tilesW, req.tilesH, req.ground, modsDirOf(opt), result)) {
            s.openError = trf("New stage: %s", result.error.c_str());
            return false;
        }
        rescanAfterCopy(s, opt);
        requestThen(s, Studio::Then::Open, req.mod, req.name); // asks first when the open stage has unsaved changes
        return true;
    }
    if (s.stage == nullptr) return false;
    if (req.patch) { // "Create patch": the smallest patch of the original in the mod, then it opens
        if (!createPatchOfOriginal(*s.stage, req.mod, req.createMod, opt.modsDir != nullptr ? opt.modsDir : "", result)) {
            s.openError = trf("Create patch: %s", result.error.c_str());
            return false;
        }
        rescanAfterCopy(s, opt);
        return openStage(s, req.mod, req.name);
    }
    if (!copyOriginalAsNew(*s.stage, req.mod, req.createMod, req.name, opt.modsDir != nullptr ? opt.modsDir : "", result)) {
        s.openError = trf("Copy as new stage: %s", result.error.c_str());
        return false;
    }
    rescanAfterCopy(s, opt);
    return openStage(s, req.mod, req.name);
}

// The headless proof of Copy as new stage (--studio-copy-original <sNNN> <mod>:<name>): copies the original, opens the copy, moves one of its objects
// through the command path, saves, loads the folder again and validates it. One line with the counts and one for each member that did not convert.
bool runCopyTest(Studio &s, const StudioOptions &opt, std::string &why) {
    const char *colon = opt.copyTarget != nullptr ? std::strchr(opt.copyTarget, ':') : nullptr;
    if (colon == nullptr || colon == opt.copyTarget || colon[1] == '\0') {
        why = "--studio-copy-original wants <sNNN> <mod>:<name>";
        return false;
    }
    std::string mod(opt.copyTarget, colon), name = colon + 1;
    if (!openStage(s, kOriginalMod, opt.copyOriginal)) {
        why = s.openError;
        return false;
    }
    CopyRequest req;
    req.mod = mod;
    req.name = name;
    req.createMod = !modInReport(mod);
    CopyResult r;
    if (!doCopy(s, opt, req, r)) {
        why = s.openError;
        return false;
    }
    StageView &v = *s.stage;
    if (v.readOnly || v.mod != mod || v.name != name) {
        why = "the copy was not opened as an editable stage";
        return false;
    }
    ItemRef obj{ItemKind::Object, 0};
    const CoreItem *it = itemOf(v, obj);
    if (it == nullptr || !it->hasX || !it->hasY) {
        why = "the copy has no object to move";
        return false;
    }
    int x0 = it->x, y0 = it->y;
    std::unique_ptr<EditCommand> move = makeMoveItemCommand(v, obj, x0 + 8, y0 + 8);
    if (move == nullptr) {
        why = "the move command could not be made";
        return false;
    }
    v.history.run(v, std::move(move));
    it = itemOf(v, obj);
    if (it == nullptr || it->x != x0 + 8 || it->y != y0 + 8 || !v.history.dirty()) {
        why = "the object did not move";
        return false;
    }
    if (!saveStage(s)) {
        why = s.openError;
        return false;
    }
    CoreStage fresh;
    char err[256] = "";
    if (coreStageLoad(&fresh, v.dir.c_str(), err, sizeof err) != 0) {
        why = std::string("reload failed: ") + err;
        return false;
    }
    CoreProblems problems = {};
    int errors = coreStageValidate(&fresh, &problems);
    bool moved = fresh.objects.n > 0 && fresh.objects.v[0].x == x0 + 8 && fresh.objects.v[0].y == y0 + 8;
    std::printf("studio: copy %s -> %s:%s: %d objects, %d slots, %d actors, %d events, %d battles, %d spawns, background of stage %d, sheet of stage %d; object %s moved to %d,%d and saved; %d errors; %d dropped\n",
                opt.copyOriginal, mod.c_str(), name.c_str(), fresh.objects.n, fresh.slots.n, fresh.actors.n, fresh.events.n, fresh.battles.n, fresh.spawns.n,
                coreStageBackgroundStage(&fresh), coreStageObjectSheet(&fresh), fresh.objects.n > 0 ? fresh.objects.v[0].id : "?", x0 + 8, y0 + 8, errors,
                static_cast<int>(r.dropped.size()));
    for (const std::string &line : r.dropped) std::printf("studio: dropped: %s\n", line.c_str());
    for (int i = 0; i < problems.n; i++) std::printf("studio: problem %s: %s\n", problems.v[i].path, problems.v[i].message);
    coreProblemsFree(&problems);
    coreStageFree(&fresh);
    if (!moved) {
        why = "the saved copy does not hold the moved object";
        return false;
    }
    return errors == 0;
}

// The headless proof of New stage > Blank (--studio-new-blank <mod>:<name>): the dialog opened with no original stage offers only Blank on that mod;
// the stage is made (8 x 5 tiles, grass), opens editable, its start moves through the command path, saves, loads again and validates.
bool runBlankTest(Studio &s, const StudioOptions &opt, std::string &why) {
    const char *colon = std::strchr(opt.newBlank, ':');
    if (colon == nullptr || colon == opt.newBlank || colon[1] == '\0') {
        why = "--studio-new-blank wants <mod>:<name>";
        return false;
    }
    std::string mod(opt.newBlank, colon), name = colon + 1;
    openNewStageDialog(s.copyDialog, nullptr, mod);
    const bool known = modInReport(mod);
    if (!s.copyDialog.blank || s.copyDialog.canCopy) {
        why = "with no original stage open, New stage... must offer only Blank";
        return false;
    }
    CopyRequest req;
    req.mod = mod;
    req.name = name;
    req.createMod = !known;
    req.blank = true;
    req.tilesW = 8;
    req.tilesH = 5;
    req.ground = 0;
    CopyResult r;
    if (!doCopy(s, opt, req, r) || s.stage == nullptr) {
        why = s.openError.empty() ? "the blank stage was not made" : s.openError;
        return false;
    }
    StageView &v = *s.stage;
    if (v.readOnly || v.patch || v.mod != mod || v.name != name || v.stage.floor.w != 1024 || v.stage.floor.h != 640) {
        why = "the blank stage was not opened as an editable 1024 x 640 stage";
        return false;
    }
    CopyResult again;
    if (doCopy(s, opt, req, again) || again.error != trf("%s:%s already exists; pick another name", mod.c_str(), name.c_str())) {
        why = "a second blank stage with the same name must be refused";
        return false;
    }
    // "+ new area": the area brush's first stroke paints the empty areas plane and adds the battle entry (the same commands as the brush)
    if (v.stage.areas.px == nullptr || v.stage.triggers.px == nullptr) {
        why = "the blank stage has no areas or triggers plane: the area brush and the exits would have nothing to paint on";
        return false;
    }
    v.history.run(v, makePaintAreaCommand(v, makePaintRectCommand(v, LAYER_AREAS, 400, 300, 32, 32, 1), 1));
    if (v.stage.battles.n != 1 || v.stage.areas.px[static_cast<size_t>(310) * v.stage.areas.w + 410] != 1) {
        why = "the area brush did not paint a new area with its battle";
        return false;
    }
    ItemRef start{ItemKind::Spawn, 0};
    std::unique_ptr<EditCommand> move = makeMoveItemCommand(v, start, 300, 200);
    if (move == nullptr) {
        why = "the move command could not be made";
        return false;
    }
    v.history.run(v, std::move(move));
    if (!saveStage(s)) {
        why = s.openError;
        return false;
    }
    CoreStage fresh;
    char err[256] = "";
    if (coreStageLoad(&fresh, v.dir.c_str(), err, sizeof err) != 0) {
        why = std::string("reload failed: ") + err;
        return false;
    }
    CoreProblems problems = {};
    int errors = coreStageValidate(&fresh, &problems);
    const std::vector<CoreBackgroundPart> parts = backgroundParts(fresh);
    const int nParts = static_cast<int>(parts.size());
    bool moved = fresh.spawns.n == 1 && fresh.spawns.v[0].x == 300 && fresh.spawns.v[0].y == 200;
    const bool area = fresh.battles.n == 1 && fresh.areas.px != nullptr && fresh.areas.px[static_cast<size_t>(310) * fresh.areas.w + 410] == 1;
    std::printf("studio: blank %s:%s: %d x %d px, %d spawn at %d,%d after the move, %d background part (stage %d, repeat %d x %d), background.png %s, new area %s; %d errors\n", mod.c_str(),
                name.c_str(), fresh.floor.w, fresh.floor.h, fresh.spawns.n, moved ? 300 : -1, moved ? 200 : -1, nParts, nParts > 0 ? parts[0].stage : 0, nParts > 0 ? parts[0].rx : 0,
                nParts > 0 ? parts[0].ry : 0, fresh.background.px != nullptr ? "written" : "missing", area ? "saved with its battle" : "missing", errors);
    for (int i = 0; i < problems.n; i++) std::printf("studio: problem %s: %s\n", problems.v[i].path, problems.v[i].message);
    coreProblemsFree(&problems);
    const bool ok = moved && area && nParts == 1 && parts[0].stage == 330 && fresh.background.px != nullptr && errors == 0;
    coreStageFree(&fresh);
    if (!ok) why = "the saved blank stage is not what was asked";
    return ok;
}

// The headless proof of Materials (--studio-test-materials <mod>:<name>): a blank stage as New stage > Blank makes it, then smoke_materials.cpp does the rest on the opened stage.
bool runMaterialsFlag(Studio &s, const StudioOptions &opt, std::string &why) {
    const char *colon = std::strchr(opt.testMaterials, ':');
    if (colon == nullptr || colon == opt.testMaterials || colon[1] == '\0') {
        why = "--studio-test-materials wants <mod>:<name>";
        return false;
    }
    const std::string mod(opt.testMaterials, colon), name = colon + 1;
    openNewStageDialog(s.copyDialog, nullptr, mod);
    CopyRequest req;
    req.mod = mod;
    req.name = name;
    req.createMod = !modInReport(mod);
    req.blank = true;
    req.tilesW = 8;
    req.tilesH = 5;
    req.ground = 0;
    CopyResult r;
    if (!doCopy(s, opt, req, r) || s.stage == nullptr) {
        why = s.openError.empty() ? "the blank stage was not made" : s.openError;
        return false;
    }
    if (!runMaterialsTest(s.stage, mod, why)) return false;
    // W16d: a stage of ANOTHER mod paints with the same library
    CopyRequest other = req;
    other.mod = mod + "-b";
    other.createMod = !modInReport(other.mod);
    if (!doCopy(s, opt, other, r) || s.stage == nullptr) {
        why = s.openError.empty() ? "the blank stage of the second mod was not made" : s.openError;
        return false;
    }
    return runMaterialsSecondModTest(s.stage, other.mod, why);
}

// The headless proof of the Studio's defaults (--studio-test-defaults <mod>:<name>): a blank stage as New stage > Blank makes it, then smoke_defaults.cpp does the rest.
bool runDefaultsFlag(Studio &s, const StudioOptions &opt, std::string &why) {
    const char *colon = std::strchr(opt.testDefaults, ':');
    if (colon == nullptr || colon == opt.testDefaults || colon[1] == '\0') {
        why = "--studio-test-defaults wants <mod>:<name>";
        return false;
    }
    const std::string mod(opt.testDefaults, colon), name = colon + 1;
    openNewStageDialog(s.copyDialog, nullptr, mod);
    CopyRequest req;
    req.mod = mod;
    req.name = name;
    req.createMod = !modInReport(mod);
    req.blank = true;
    req.tilesW = 8;
    req.tilesH = 5;
    req.ground = 0;
    CopyResult r;
    if (!doCopy(s, opt, req, r) || s.stage == nullptr) {
        why = s.openError.empty() ? "the blank stage was not made" : s.openError;
        return false;
    }
    return runDefaultsTest(s.stage, [&s](int frames, std::vector<std::string> &args, std::string &w) { return buildTestCommand(s, frames, args, w); }, why);
}

// The headless proof of every starter piece on one stage (--studio-test-pieces-all <mod>:<name>): a blank stage as New stage > Blank makes it, then smoke_pieces_all.cpp does the rest.
bool runPiecesAllFlag(Studio &s, const StudioOptions &opt, std::string &why) {
    const char *colon = std::strchr(opt.testPiecesAll, ':');
    if (colon == nullptr || colon == opt.testPiecesAll || colon[1] == '\0') {
        why = "--studio-test-pieces-all wants <mod>:<name>";
        return false;
    }
    const std::string mod(opt.testPiecesAll, colon), name = colon + 1;
    openNewStageDialog(s.copyDialog, nullptr, mod);
    CopyRequest req;
    req.mod = mod;
    req.name = name;
    req.createMod = !modInReport(mod);
    req.blank = true;
    req.tilesW = 8;
    req.tilesH = 5;
    req.ground = 0;
    CopyResult r;
    if (!doCopy(s, opt, req, r) || s.stage == nullptr) {
        why = s.openError.empty() ? "the blank stage was not made" : s.openError;
        return false;
    }
    return runPiecesAllTest(s.stage, [&s](int frames, std::vector<std::string> &args, std::string &w) { return buildTestCommand(s, frames, args, w); }, why);
}

// The headless proof that the file picker never blocks the window (--studio-test-file-dialog <expected path>): opens the picker, keeps
// polling events and pumping answers like the main loop, and counts the frames that ran while the picker was open. Run it with a fake
// zenity first in PATH that waits a moment and prints <expected path>.
bool runFileDialogTest(const StudioOptions &opt, std::string &why) {
    FileDialogRequest req;
    req.title = "file dialog test";
    req.patterns = {"*.png"};
    std::string got;
    bool answered = false;
    if (!fileDialogOpen(req, [&](const std::string &path) { got = path, answered = true; })) {
        why = "the picker could not start";
        return false;
    }
    if (fileDialogOpen(req, [](const std::string &) {})) {
        why = "a second picker opened while the first one was open";
        return false;
    }
    int frames = 0;
    const Uint32 start = SDL_GetTicks();
    while (fileDialogBusy() && SDL_GetTicks() - start < 20000) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}
        fileDialogPump();
        frames++;
        SDL_Delay(16);
    }
    std::printf("studio: file dialog: %d frames ran while the picker was open (%u ms); answer \"%s\"\n", frames, SDL_GetTicks() - start, got.c_str());
    if (!answered || got != opt.fileDialogExpect) why = "the picker's answer did not reach the caller";
    else if (frames < 10) why = "the main loop did not run while the picker was open";
    return why.empty();
}

// ---- the ini file: the layout and the text size are remembered between runs -------------------------------------------

// <cache>/studio.ini. The cache folder is the one the port may always write (it is rebuilt if it is deleted); a lost
// layout only costs the default one. Empty when there is no folder.
std::string iniPath() {
    char dir[PP_CAP];
    if (!portPath(PP_CACHE, dir, sizeof dir)) return "";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return std::string(dir) + "/studio.ini";
}

} // namespace

extern "C" int studioTakeArgs(int *argc, char **argv, StudioOptions *opt) {
    int found = 0, out = 1;
    opt->modsDir = nullptr;
    opt->smoke = 0;
    opt->openStage = nullptr;
    opt->shotPath = nullptr;
    opt->testMoveId = nullptr;
    opt->testMoveDx = opt->testMoveDy = 0;
    opt->testEdit = 0;
    opt->testEdit2 = 0;
    opt->testHidden = 0;
    opt->testArt = 0;
    opt->testItemGroups = 0;
    opt->testPieces = 0;
    opt->testPieceCapture = 0;
    opt->testFloorParts = 0;
    opt->testPieceStretch = 0;
    opt->testPlayPieces = 0;
    opt->testUndo = 0;
    opt->testSceneTree = 0;
    opt->testMenus = 0;
    opt->testConnections = 0;
    opt->testAssets = 0;
    opt->testAssetLibrary = 0;
    opt->testModes = 0;
    opt->testPatchTools = 0;
    opt->testTexture = 0;
    opt->shotTexture = nullptr;
    opt->shotPieces = nullptr;
    opt->testPlaces = 0;
    opt->copyOriginal = nullptr;
    opt->newBlank = nullptr;
    opt->testMaterials = nullptr;
    opt->testDefaults = nullptr;
    opt->testPiecesAll = nullptr;
    opt->fileDialogExpect = nullptr;
    opt->copyTarget = nullptr;
    opt->disc = nullptr;
    opt->testLaunch = 0;
    opt->checkStrings = 0;
    opt->testPickers = 0;
    opt->testStory = 0;
    opt->testBrowser = 0;
    opt->testTables = 0;
    opt->shotTable = nullptr;
    opt->testRecords = 0;
    opt->testCards = 0;
    opt->testArtImport = 0;
    opt->testModels = 0;
    opt->shotModel = nullptr;
    opt->shotArt = nullptr;
    opt->testTexts = 0;
    opt->testAudio = 0;
    opt->shotMedia = nullptr;
    opt->testDigimon = 0;
    opt->testPartners = 0;
    opt->testDna = 0;
    opt->testNewDigimon = 0;
    opt->testPreviews = 0;
    opt->shotWizard = nullptr;
    opt->shotNew = nullptr;
    opt->shotRecord = nullptr;
    opt->shotPartnerTab = -1;
    opt->shotBrowser = nullptr;
    opt->shotPicker = nullptr;
    opt->testEmotes = 0;
    opt->testBehaviour = 0;
    opt->shotBehaviour = nullptr;
    opt->shotDialog = nullptr;
    opt->shotDialogTalk = 0;
    opt->shotSelect = nullptr;
    opt->startMode = nullptr;
    opt->shotMod = nullptr;
    opt->shotHover = 0;
    opt->shotPlace = 0;
    opt->shotPalette = 0;
    opt->windowW = 1440;
    opt->windowH = 900;
    opt->shotHoverX = opt->shotHoverY = 0;
    opt->characterSprite = nullptr;
    opt->rescanMods = nullptr;
    opt->testManage = 0;
    opt->testExport = 0;
    opt->shotFirstOpen = 0;
    opt->dataCurrent = nullptr;
    opt->testZip = 0;
    opt->testPatch = 0;
    opt->testProfile = 0;
    opt->shotProfile = 0;
    opt->shotFlags = 0;
    opt->shotStory = 0;
    opt->shotMechanics = 0;
    opt->testMechanics = 0;
    opt->testMainCharacter = 0;
    opt->shotModal = nullptr;
    opt->shotDna = nullptr;
    opt->shotMenu = nullptr;
    opt->deleteUi = nullptr;
    opt->placeLookup = nullptr;
    opt->digimonBase = nullptr;
    opt->characterOk = nullptr;
    for (int i = 1; i < *argc; i++) {
        if (std::strcmp(argv[i], "--studio") == 0) {
            found = 1;
        } else if (std::strcmp(argv[i], "--studio-smoke") == 0) {
            found = 1;
            opt->smoke = 1;
        } else if (std::strcmp(argv[i], "--studio-open") == 0 && i + 1 < *argc) {
            found = 1;
            opt->openStage = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotPath = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-move") == 0 && i + 3 < *argc) {
            found = 1;
            opt->testMoveId = argv[i + 1];
            opt->testMoveDx = std::atoi(argv[i + 2]);
            opt->testMoveDy = std::atoi(argv[i + 3]);
            i += 3;
        } else if (std::strcmp(argv[i], "--studio-test-edit") == 0) {
            found = 1;
            opt->testEdit = 1;
        } else if (std::strcmp(argv[i], "--studio-test-edit2") == 0) {
            found = 1;
            opt->testEdit2 = 1;
        } else if (std::strcmp(argv[i], "--studio-test-places") == 0) {
            found = 1;
            opt->testPlaces = 1;
        } else if (std::strcmp(argv[i], "--studio-test-item-groups") == 0) {
            found = 1;
            opt->testItemGroups = 1;
        } else if (std::strcmp(argv[i], "--studio-test-pieces") == 0) {
            found = 1;
            opt->testPieces = 1;
        } else if (std::strcmp(argv[i], "--studio-test-floor-parts") == 0) {
            found = 1;
            opt->testFloorParts = 1;
        } else if (std::strcmp(argv[i], "--studio-test-piece-capture") == 0) {
            found = 1;
            opt->testPieceCapture = 1;
        } else if (std::strcmp(argv[i], "--studio-test-play-pieces") == 0) {
            found = 1;
            opt->testPlayPieces = 1;
        } else if (std::strcmp(argv[i], "--studio-test-piece-stretch") == 0) {
            found = 1;
            opt->testPieceStretch = 1;
        } else if (std::strcmp(argv[i], "--studio-test-patch-tools") == 0) {
            found = 1;
            opt->testPatchTools = 1;
        } else if (std::strcmp(argv[i], "--studio-test-modes") == 0) {
            found = 1;
            opt->testModes = 1;
        } else if (std::strcmp(argv[i], "--studio-test-connections") == 0) {
            found = 1;
            opt->testConnections = 1;
        } else if (std::strcmp(argv[i], "--studio-test-menus") == 0) {
            found = 1;
            opt->testMenus = 1;
        } else if (std::strcmp(argv[i], "--studio-test-scene-tree") == 0) {
            found = 1;
            opt->testSceneTree = 1;
        } else if (std::strcmp(argv[i], "--studio-test-asset-library") == 0) {
            found = 1;
            opt->testAssetLibrary = 1;
        } else if (std::strcmp(argv[i], "--studio-test-assets") == 0) {
            found = 1;
            opt->testAssets = 1;
        } else if (std::strcmp(argv[i], "--studio-test-undo-anything") == 0) {
            found = 1;
            opt->testUndo = 1;
        } else if (std::strcmp(argv[i], "--studio-test-texture-brush") == 0) {
            found = 1;
            opt->testTexture = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-texture") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotTexture = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-pieces") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotPieces = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-art") == 0) {
            found = 1;
            opt->testArt = 1;
        } else if (std::strcmp(argv[i], "--studio-test-hidden") == 0) {
            found = 1;
            opt->testHidden = 1;
        } else if (std::strcmp(argv[i], "--studio-test-file-dialog") == 0 && i + 1 < *argc) {
            found = 1;
            opt->fileDialogExpect = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-materials") == 0 && i + 1 < *argc) {
            found = 1;
            opt->testMaterials = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-defaults") == 0 && i + 1 < *argc) {
            found = 1;
            opt->testDefaults = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-pieces-all") == 0 && i + 1 < *argc) {
            found = 1;
            opt->testPiecesAll = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-new-blank") == 0 && i + 1 < *argc) {
            found = 1;
            opt->newBlank = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-copy-original") == 0 && i + 2 < *argc) {
            found = 1;
            opt->copyOriginal = argv[i + 1];
            opt->copyTarget = argv[i + 2];
            i += 2;
        } else if (std::strcmp(argv[i], "--studio-test-story") == 0) {
            found = 1;
            opt->testStory = 1;
        } else if (std::strcmp(argv[i], "--studio-test-pickers") == 0) {
            found = 1;
            opt->testPickers = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-picker") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotPicker = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-emotes") == 0) {
            found = 1;
            opt->testEmotes = 1;
        } else if (std::strcmp(argv[i], "--studio-test-behaviour") == 0) {
            found = 1;
            opt->testBehaviour = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-behaviour") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotBehaviour = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-dialog") == 0 && i + 2 < *argc) {
            found = 1;
            opt->shotDialog = argv[++i];
            opt->shotDialogTalk = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--studio-shot-select") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotSelect = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-mode") == 0 && i + 1 < *argc) {
            found = 1;
            opt->startMode = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-tables") == 0) {
            found = 1;
            opt->testTables = 1;
        } else if (std::strcmp(argv[i], "--studio-test-records") == 0) {
            found = 1;
            opt->testRecords = 1;
        } else if (std::strcmp(argv[i], "--studio-test-digimon") == 0) {
            found = 1;
            opt->testDigimon = 1;
        } else if (std::strcmp(argv[i], "--studio-test-dna") == 0) {
            found = 1;
            opt->testDna = 1;
        } else if (std::strcmp(argv[i], "--studio-test-partners") == 0) {
            found = 1;
            opt->testPartners = 1;
        } else if (std::strcmp(argv[i], "--studio-test-previews") == 0) {
            found = 1;
            opt->testPreviews = 1;
        } else if (std::strcmp(argv[i], "--studio-test-new-digimon") == 0) {
            found = 1;
            opt->testNewDigimon = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-wizard") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotWizard = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-art-import") == 0) {
            found = 1;
            opt->testArtImport = 1;
        } else if (std::strcmp(argv[i], "--studio-test-models") == 0) {
            found = 1;
            opt->testModels = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-model") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotModel = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-texts") == 0) {
            found = 1;
            opt->testTexts = 1;
        } else if (std::strcmp(argv[i], "--studio-test-audio") == 0) {
            found = 1;
            opt->testAudio = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-media") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotMedia = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-art") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotArt = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-cards") == 0) {
            found = 1;
            opt->testCards = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-new") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotNew = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-partner-tab") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotPartnerTab = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--studio-shot-record") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotRecord = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-table") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotTable = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-test-browser") == 0) {
            found = 1;
            opt->testBrowser = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-browser") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotBrowser = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-dna") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotDna = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-mod") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotMod = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-hover") == 0 && i + 2 < *argc) {
            found = 1;
            opt->shotHover = 1;
            opt->shotHoverX = std::atoi(argv[++i]);
            opt->shotHoverY = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--studio-shot-palette") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotPalette = std::strcmp(argv[++i], "areas") == 0 ? 2 : 1;
        } else if (std::strcmp(argv[i], "--studio-shot-place") == 0) {
            found = 1;
            opt->shotPlace = 1;
        } else if (std::strcmp(argv[i], "--studio-window") == 0 && i + 1 < *argc) {
            found = 1;
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 640 && h >= 480) { opt->windowW = w; opt->windowH = h; }
        } else if (std::strcmp(argv[i], "--studio-test-patch") == 0) {
            found = 1;
            opt->testPatch = 1;
        } else if (std::strcmp(argv[i], "--studio-test-profile") == 0) {
            found = 1;
            opt->testProfile = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-modal") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotModal = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-profile") == 0) {
            found = 1;
            opt->shotProfile = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-flags") == 0) {
            found = 1;
            opt->shotProfile = 1;
            opt->shotFlags = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-progress") == 0) {
            found = 1;
            opt->shotProfile = 1;
            opt->shotFlags = 2;
        } else if (std::strcmp(argv[i], "--studio-shot-mechanics") == 0) {
            found = 1;
            opt->shotMechanics = 1; // an optional word after it picks the section that opens
            if (i + 1 < *argc && std::strcmp(argv[i + 1], "digivolutions") == 0) opt->shotMechanics = 2, i++;
            else if (i + 1 < *argc && std::strcmp(argv[i + 1], "gyms") == 0) opt->shotMechanics = 3, i++;
            else if (i + 1 < *argc && std::strcmp(argv[i + 1], "attributes") == 0) i++;
        } else if (std::strcmp(argv[i], "--studio-test-main-character") == 0) {
            found = 1;
            opt->testMainCharacter = 1;
        } else if (std::strcmp(argv[i], "--studio-test-mechanics") == 0) {
            found = 1;
            opt->testMechanics = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-story") == 0) {
            found = 1;
            opt->shotStory = 1;
        } else if (std::strcmp(argv[i], "--studio-test-export") == 0) {
            found = 1;
            opt->testExport = 1;
        } else if (std::strcmp(argv[i], "--studio-shot-first-open") == 0) {
            found = 1;
            opt->shotFirstOpen = 1;
        } else if (std::strcmp(argv[i], "--studio-test-manage") == 0) {
            found = 1;
            opt->testManage = 1;
        } else if (std::strcmp(argv[i], "--studio-test-zip") == 0) {
            found = 1;
            opt->testZip = 1;
        } else if (std::strcmp(argv[i], "--studio-test-delete-ui") == 0 && i + 1 < *argc) {
            found = 1;
            opt->smoke = 1;
            opt->deleteUi = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-shot-menu") == 0 && i + 1 < *argc) {
            found = 1;
            opt->shotMenu = argv[++i];
        } else if (std::strcmp(argv[i], "--studio-lang") == 0 && i + 1 < *argc) {
            found = 1;
            StudioLang lang = StudioLang::English;
            if (i18nParseLanguage(argv[++i], lang)) {
                i18nSetLanguage(lang);
                i18nLockLanguage(true);
            } else {
                std::fprintf(stderr, "studio: --studio-lang wants en or es, got %s\n", argv[i]);
            }
        } else if (std::strcmp(argv[i], "--studio-check-strings") == 0) {
            found = 1;
            opt->checkStrings = 1;
        } else if (std::strcmp(argv[i], "--studio-test-launch") == 0) {
            found = 1;
            opt->testLaunch = 1;
        } else {
            argv[out++] = argv[i];
        }
    }
    *argc = out;
    argv[out] = nullptr;
    return found;
}

static const char *gStudioDisc = nullptr;
extern "C" const char *studioDiscArg(void) { return gStudioDisc; }

extern "C" int studioRun(const StudioOptions *opt) {
    gStudioDisc = opt->disc;
    if (!i18nLanguageLocked()) i18nSetLanguage(i18nDetectLanguage()); // studio.ini may change it once it is read
    if (opt->checkStrings) return i18nCheckTable();
    Studio s;
    s.opt = opt;
    s.width = opt->windowW;
    s.height = opt->windowH;
    if (!openWindow(s, !opt->smoke && opt->shotPath == nullptr)) {
        closeWindow(s);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    static std::string ini = iniPath(); // ImGui keeps the pointer
    io.IniFilename = ini.empty() ? nullptr : ini.c_str();
    applyTheme();
    uiScaleInit(s.window); // after the theme: it scales the sizes the theme set
    ImGui_ImplSDL2_InitForOpenGL(s.window, s.gl);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    setPlaceLookup(opt->placeLookup);
    recordSetDiscHook(opt->digimonBase, opt->disc);
    setCopyCharacterCheck(opt->characterOk);
    catalogueSetHooks(opt->characterOk, opt->characterSprite);
    emotesReload();
    scanStages(s.browser);
    if (!opt->testExport) {
        firstOpenCheck(s.firstOpen, *opt);
        if (opt->smoke) std::printf("studio: game data %s\n", s.firstOpen.needed ? "missing or old" : "current");
        if (opt->smoke && !opt->shotFirstOpen) s.firstOpen.openNow = false; // a headless run never waits on the panel
        if (opt->shotFirstOpen) s.firstOpen.openNow = true;                 // the shot flag forces the panel even with current data, so the run ends by state
    }
    bool openFailed = false;
    if (opt->openStage != nullptr && !openFromArgument(s, opt->openStage)) {
        std::fprintf(stderr, "studio: %s\n", s.openError.c_str());
        openFailed = true;
    }

    if (opt->shotPicker != nullptr && s.stage != nullptr) { // the screenshot shows a picker open on the first actor or battle
        bool encounter = std::strncmp(opt->shotPicker, "encounter", 9) == 0;
        ItemKind kind = encounter ? ItemKind::Battle : ItemKind::Actor;
        if (itemCount(*s.stage, kind) > 0) {
            s.stage->selected = ItemRef{kind, 0};
            pickersRequestShot(opt->shotPicker);
            if (encounter && opt->shotModal == nullptr) inspectorRequestModal("fights"); // a zone's encounter field lives in its Fights dialog
        }
    }

    if ((opt->shotBehaviour != nullptr || opt->shotDialog != nullptr) && s.stage != nullptr) { // the screenshot shows this actor's behaviour
        const char *want = opt->shotDialog != nullptr ? opt->shotDialog : opt->shotBehaviour;
        // an actor, a slot or an event by its id (the three kinds that have a behaviour)
        const CoreStage &st0 = s.stage->stage;
        const struct { ItemKind kind; const CoreItemList *list; } withBehaviour[] = {{ItemKind::Actor, &st0.actors}, {ItemKind::Slot, &st0.slots}, {ItemKind::Event, &st0.events}};
        for (const auto &l : withBehaviour)
            for (int i = 0; i < l.list->n; i++)
                if (l.list->v[i].id != nullptr && std::strcmp(l.list->v[i].id, want) == 0) s.stage->selected = ItemRef{l.kind, i};
        if (opt->shotDialog != nullptr) behaviourOpenDialog(opt->shotDialogTalk - 1);
    }
    if (opt->startMode != nullptr) {
        const char *const modeNames[] = {"terrain", "objects", "events", "story", "test"};
        for (int m = 0; m < 5; m++)
            if (std::strcmp(opt->startMode, modeNames[m]) == 0) setMode(static_cast<Mode>(m), true);
    }
    if (opt->shotSelect != nullptr && s.stage != nullptr) { // the screenshot shows this item (of any kind) in the Inspector
        const CoreStage &st = s.stage->stage;
        const struct { ItemKind kind; const CoreItemList *list; } lists[] = {{ItemKind::Spawn, &st.spawns}, {ItemKind::Slot, &st.slots}, {ItemKind::Actor, &st.actors},
                                                                              {ItemKind::Event, &st.events}, {ItemKind::Battle, &st.battles}, {ItemKind::Object, &st.objects}};
        for (const auto &l : lists)
            for (int i = 0; i < l.list->n; i++)
                if (l.list->v[i].id != nullptr && std::strcmp(l.list->v[i].id, opt->shotSelect) == 0) s.stage->selected = ItemRef{l.kind, i};
        int spot = 0; // a hidden spot has no id: "hidden-spot-3" is the third one
        if (std::sscanf(opt->shotSelect, "hidden-spot-%d", &spot) == 1 && spot >= 1 && spot <= st.hiddenSpots.n) s.stage->selected = ItemRef{ItemKind::HiddenSpot, spot - 1};
    }

    if (opt->shotMod != nullptr) { // the screenshot shows this mod in the Inspector
        for (int i = 0; i < modsReportCount(); i++)
            if (std::strcmp(modsReportAt(i)->name, opt->shotMod) == 0) s.browser.selectedMod = i;
    }
    if (opt->shotBrowser != nullptr) { // "<mod or ->:<type number>:<key>": that entry picked, and its mod and kind opened
        std::string spec = opt->shotBrowser;
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const std::string source = spec.substr(0, c1) == "-" ? "" : spec.substr(0, c1);
            const int type = std::atoi(spec.substr(c1 + 1, c2 - c1 - 1).c_str());
            s.browser.openNodeOf = source + "\n" + std::to_string(type);
            s.browser.sel.active = true;
            s.browser.sel.type = static_cast<ContentType>(type);
            s.browser.sel.source = source;
            s.browser.sel.key = spec.substr(c2 + 1);
            for (int i = 0; i < modsReportCount(); i++)
                if (source == modsReportAt(i)->name) s.browser.selectedMod = i;
        }
    }
    if (opt->shotNew != nullptr) { // "<mod>:<item|tech|card|digimon>": that mod's New dialog ("Start from...") open
        const std::string spec = opt->shotNew;
        const size_t c = spec.find(':');
        if (c != std::string::npos) {
            const std::string word = spec.substr(c + 1);
            recordNewRequest(spec.substr(0, c), word == "tech" ? ContentType::Tech : word == "card" ? ContentType::Card : word == "digimon" ? ContentType::Digimon : ContentType::Item);
        }
    }
    if (opt->shotRecord != nullptr) { // "<mod or ->:<item|tech|card>:<key>[|<png>]": that record open in its form (a card: with the png loaded into its face import)
        const std::string spec = opt->shotRecord;
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const std::string source = spec.substr(0, c1) == "-" ? "" : spec.substr(0, c1);
            const std::string typeWord = spec.substr(c1 + 1, c2 - c1 - 1);
            const bool isTeam = typeWord == "team";
            const ContentType type = typeWord == "tech" ? ContentType::Tech : typeWord == "card" ? ContentType::Card : typeWord == "digimon" ? ContentType::Digimon : (typeWord == "partner" || isTeam) ? ContentType::Partner : ContentType::Item;
            const size_t c3 = spec.find('|', c2 + 1); // an optional last part after "|": a PNG to load into the card face import area
            const std::string key = spec.substr(c2 + 1, c3 == std::string::npos ? std::string::npos : c3 - c2 - 1);
            s.browser.openNodeOf = source + "\n" + std::to_string(static_cast<int>(type));
            s.browser.sel.active = true;
            s.browser.sel.type = type;
            s.browser.sel.source = source;
            s.browser.sel.key = key;
            for (int i = 0; i < modsReportCount(); i++)
                if (source == modsReportAt(i)->name || (source.empty() && opt->shotMod != nullptr && std::strcmp(opt->shotMod, modsReportAt(i)->name) == 0)) s.browser.selectedMod = i; // an original's form saves into the mod picked with --studio-shot-mod
            if (type == ContentType::Partner) {
                partnerEditorRequest(source, source.empty() ? key : key, isTeam);
                if (opt->shotPartnerTab >= 0) partnerEditorShowTab(opt->shotPartnerTab);
            } else recordEditorRequest(source, type, key);
            if (c3 != std::string::npos) recordEditorLoadFace(spec.substr(c3 + 1));
        }
    }
    if (opt->shotWizard != nullptr) { // "<mod>:partner|enemy:<key>[:<team>]": that wizard open on the checklist of what it made
        const std::string spec = opt->shotWizard;
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const size_t c3 = spec.find(':', c2 + 1);
            const std::string mod = spec.substr(0, c1), word = spec.substr(c1 + 1, c2 - c1 - 1);
            partnerWizardShow(mod, word == "enemy" ? 1 : 0, spec.substr(c2 + 1, c3 == std::string::npos ? std::string::npos : c3 - c2 - 1), c3 == std::string::npos ? "" : spec.substr(c3 + 1));
            for (int i = 0; i < modsReportCount(); i++)
                if (mod == modsReportAt(i)->name) s.browser.selectedMod = i;
        }
    }
    if (opt->shotArt != nullptr) { // "<mod>:import:<kind>[:<png>[:<key>[:<sub>]]]" | "<mod>:sprite:<name>" | "<mod>:training:<partner>/<training>": the Art window on that
        const std::string spec = opt->shotArt;
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const std::string mod = spec.substr(0, c1), tab = spec.substr(c1 + 1, c2 - c1 - 1), rest = spec.substr(c2 + 1);
            if (tab == "import") {
                std::vector<std::string> f; // <kind>[:<png>[:<key>[:<sub>]]]
                for (size_t at = 0, e; at <= rest.size(); at = e + 1) {
                    e = rest.find(':', at);
                    if (e == std::string::npos) e = rest.size();
                    f.push_back(rest.substr(at, e - at));
                }
                ArtKind kind = ArtKind::Portrait;
                artKindFromId(f[0], kind);
                artEditorShowImport(mod, kind, f.size() > 1 ? f[1] : "", f.size() > 2 ? f[2] : "", f.size() > 3 ? f[3] : "");
            } else {
                artEditorShowAnim(mod, tab == "sprite" ? ArtTab::Sprite : ArtTab::Training, rest);
            }
            for (int i = 0; i < modsReportCount(); i++)
                if (mod == modsReportAt(i)->name) s.browser.selectedMod = i;
        }
    }
    if (opt->shotModel != nullptr) { // "<mod>:<key>[:<slot>]": the 3D model window on that model
        std::string spec = opt->shotModel;
        const bool battle = spec.size() > 7 && spec.compare(spec.size() - 7, 7, ":battle") == 0; // W21h: "...:battle" shows the game's battle camera
        if (battle) spec.resize(spec.size() - 7);
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c1 != std::string::npos) {
            const std::string mod = spec.substr(0, c1), key = spec.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
            if (mod == "dw3") { // "dw3:<fighter>[:<slot>][:battle]": the read-only view of an original fighter
                modelEditorShowOriginal(std::atoi(key.c_str()), c2 == std::string::npos ? -1 : std::atoi(spec.c_str() + c2 + 1), battle);
            } else {
                const std::string rest = c2 == std::string::npos ? "" : spec.substr(c2 + 1); // <slot>, "slots", "techs" or "model", then ":end"
                const int tab = rest.rfind("slots", 0) == 0 ? 0 : rest.rfind("techs", 0) == 0 ? 1 : rest.rfind("model", 0) == 0 ? 2 : -1;
                modelEditorShow(mod, key, c2 == std::string::npos || tab >= 0 ? -1 : std::atoi(rest.c_str()), spec.size() > 4 && spec.compare(spec.size() - 4, 4, ":end") == 0, tab, battle);
                for (int i = 0; i < modsReportCount(); i++)
                    if (mod == modsReportAt(i)->name) s.browser.selectedMod = i;
            }
        }
    }
    if (opt->shotMedia != nullptr) { // "<mod>:texts:<lang>:<FILE>:<entry>" | "<mod>:audio:<BANK>[:<file>]" | "<mod>:movies[:<NAME>]": the Texts and sounds window on that
        std::vector<std::string> part;
        const std::string spec = opt->shotMedia;
        for (size_t at = 0, e; at <= spec.size(); at = e + 1) {
            e = spec.find(':', at);
            if (e == std::string::npos) e = spec.size();
            part.push_back(spec.substr(at, e - at));
        }
        if (part.size() >= 2) {
            const std::string &mod = part[0];
            if (part[1] == "texts") {
                int lang = 0;
                if (part.size() > 2)
                    for (int l = 0; l < kGameTextLangs; l++)
                        if (part[2] == gameTextLangCode(l)) lang = l;
                mediaEditorShowText(mod, lang, part.size() > 3 ? part[3] : "", part.size() > 4 ? std::atoi(part[4].c_str()) : -1);
            } else if (part[1] == "audio") {
                mediaEditorShowAudio(mod, part.size() > 2 ? part[2] : "", part.size() > 3 ? part[3] : "");
            } else {
                mediaEditorShowMovies(mod, part.size() > 2 ? part[2] : "");
            }
            for (int i = 0; i < modsReportCount(); i++)
                if (mod == modsReportAt(i)->name) s.browser.selectedMod = i;
        }
    }
    if (opt->shotTable != nullptr) { // "<mod or ->:<table>[:<row key>]": that table open in the table editor
        const std::string spec = opt->shotTable;
        const size_t c1 = spec.find(':'), c2 = c1 == std::string::npos ? c1 : spec.find(':', c1 + 1);
        if (c1 != std::string::npos) {
            const std::string source = spec.substr(0, c1) == "-" ? "" : spec.substr(0, c1);
            const std::string table = spec.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
            s.browser.openNodeOf = source + "\n" + std::to_string(static_cast<int>(ContentType::Table));
            s.browser.sel.active = true;
            s.browser.sel.type = ContentType::Table;
            s.browser.sel.source = source;
            s.browser.sel.key = table;
            for (int i = 0; i < modsReportCount(); i++)
                if (source == modsReportAt(i)->name) s.browser.selectedMod = i;
            tableEditorRequest(source, table, c2 == std::string::npos ? "" : spec.substr(c2 + 1));
        }
    }
    if (opt->shotProfile) profileRequestShot(opt->shotFlags == 1, opt->shotFlags == 2);
    if (opt->shotStory) storyGuideRequestShot();
    if (opt->shotMechanics) mechanicsRequestShot(opt->shotMechanics - 1);
    if (opt->shotModal != nullptr) inspectorRequestModal(opt->shotModal);
    if (opt->shotDna != nullptr) { // "<mod>:<record key>"
        const std::string spec = opt->shotDna;
        const size_t c = spec.find(':');
        if (c != std::string::npos) dnaShotRequest(spec.substr(0, c), spec.substr(c + 1));
    }
    if (opt->shotPlace) toolsShotPlace();
    if (opt->shotPieces != nullptr) piecesShotRequest(opt->shotPieces);
    if (opt->shotTexture != nullptr) { // <stage>[:x,y][:map|:erase|:dock]
        int st = 0, x = 0, y = 0;
        std::sscanf(opt->shotTexture, "%d:%d,%d", &st, &x, &y);
        if (std::strstr(opt->shotTexture, ":dock") != nullptr) assetsShowCategory(AssetCat::GameTextures); // the Assets dock on its Game textures chip
        textureToolShotRequest(st, x, y, std::strstr(opt->shotTexture, ":map") != nullptr || std::strstr(opt->shotTexture, ":erase") != nullptr, std::strstr(opt->shotTexture, ":erase") != nullptr);
    }
    if (opt->shotPalette) toolsShotPalette(opt->shotPalette);
    if (opt->shotHover) mapViewForceHover(opt->shotHoverX, opt->shotHoverY);

    int exitCode = openFailed && opt->smoke ? 1 : 0;
    bool running = !(openFailed && opt->smoke);
    if (running && opt->testMoveId != nullptr) { // the headless proof of the edit path, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-move needs --studio-open";
        if (why.empty() && !runMoveTest(*s.stage, opt->testMoveId, opt->testMoveDx, opt->testMoveDy, why)) {
            if (why.empty()) why = "failed";
        }
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testEdit) { // the headless proof of the editing tools, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-edit needs --studio-open";
        else if (!runEditTest(*s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testEdit2) { // the headless proof of deleting, battles, targets and duplicating, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-edit2 needs --studio-open";
        else if (!runEditTest2(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPlaces) { // the headless proof of the place flow, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-places needs --studio-open";
        else if (!runPlacesTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testUndo) { // the headless proof of undoing anything placed on a stage, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-undo-anything needs --studio-open";
        else if (!runUndoAnythingTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testTexture) { // the headless proof of the texture brush, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-texture-brush needs --studio-open";
        else if (!runTextureTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPatchTools) { // the headless proof of the patch tools: it makes its own patch in the scratch mods folder
        std::string why;
        if (!runPatchToolsTest(modsDirOf(*opt), [&s](const StageView &v, int frames, std::vector<std::string> &args, std::string &w) { return buildTestCommandFor(s, v, frames, args, w); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testModes) { // the headless proof of the modes and the original / patch states, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-modes needs --studio-open";
        else if (!runModesTest(s.stage, modsDirOf(*opt), why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testAssetLibrary) { // the headless proof of the asset library recognised from the originals (W10b)
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-asset-library needs --studio-open";
        else if (!runAssetLibraryTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testAssets) { // the headless proof of the Assets browser, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-assets needs --studio-open";
        else if (!runAssetsTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testConnections) { // the headless proof of the connections between stages, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-connections needs --studio-open";
        else if (!runConnectionsTest(s.stage, s.browser, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testMenus) { // the headless proof of the menu and Problems fixes (W31b) (smoke_menus.h), plus what needs the Studio's own state
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-menus needs --studio-open <mod>:<stage>";
        else if (!runMenusTest(why) && why.empty()) why = "failed";
        if (why.empty() && !runMenusStudio(s, *opt, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
        } else {
            std::printf("studio: menus ok\n");
        }
        running = false;
    }
    if (running && opt->testSceneTree) { // the headless proof of the Scene tree, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-scene-tree needs --studio-open";
        else if (!runSceneTreeTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPieces) { // the headless proof of the piece library, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-pieces needs --studio-open";
        else if (!runPiecesTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testFloorParts) { // the headless proof of floor by reference, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-floor-parts needs --studio-open";
        else if (!runFloorPartsTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPieceCapture) { // the headless proof of select pixels -> new piece, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-piece-capture needs --studio-open";
        else if (!runPieceCaptureTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPlayPieces) { // the headless proof that the game starts on a stage with placed pieces (W15g)
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-play-pieces needs --studio-open";
        else if (!runPlayPiecesTest(s.stage, [&s](std::vector<std::string> &args, std::string &w) { return buildTestCommand(s, 120, args, w); }, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testPieceStretch) { // the headless proof of the resizable movement pieces, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-piece-stretch needs --studio-open";
        else if (!runPieceStretchTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testArt) { // the headless proof of art by reference, on the opened mod stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-art needs --studio-open";
        else if (!runArtTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testHidden) { // the headless proof of the hidden spots, on the opened stage or patch
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-hidden needs --studio-open";
        else if (!runHiddenTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        }
    }
    if (running && opt->testStory) { // the headless proof of the story guide (needs no stage)
        std::string why;
        if (!runStoryTest(why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testPickers) { // the headless proof of the pickers, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-pickers needs --studio-open";
        else if (!runPickersTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        } else if (opt->shotPicker == nullptr) {
            running = false;
        }
    }
    if (running && opt->testEmotes) { // the headless proof of the named balloon and item-signal rows, on the opened (original) stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-emotes needs --studio-open original:s210";
        else if (!runEmotesTest(*s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testBehaviour) { // the headless proof of the behaviour editor, on the opened stage
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-behaviour needs --studio-open";
        else if (!runBehaviourTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
            running = false;
        } else if (opt->shotBehaviour == nullptr) {
            running = false;
        }
    }
    if (running && opt->testPatch) { // the headless proof of the patch editor, on the opened patch
        std::string why;
        if (s.stage == nullptr) why = "--studio-test-patch needs --studio-open <mod>:sNNN";
        else if (!runPatchTest(s.stage, why) && why.empty()) why = "failed";
        if (!why.empty()) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testProfile) { // the headless proof of the test profile (run it on a scratch user folder: it writes tests/ files)
        std::string why;
        auto command = [&s](const StageView &v, std::vector<std::string> &args, std::string &w) { return buildTestCommandFor(s, v, 0, args, w); };
        if (!runProfileTest(s.stage, command, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testExport) { // the headless proof of the first-open flow (run it on a scratch user folder with no data)
        std::string why;
        if (!runExportTest(*opt, s.browser, [&s, opt]() { rescanData(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testManage) { // the headless proof of the Mods panel's management actions (run it on a scratch user folder)
        std::string why;
        if (!runManageTest(*opt, s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testBrowser) { // the headless proof of the content browser's index, search, filters and New... (run it on a scratch user folder)
        std::string why;
        if (!runBrowserTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testItemGroups) { // the headless proof of the items grouped by kind and type (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runItemGroupsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testMainCharacter) { // the headless proof of the Main character section (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runMainCharacterTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testMechanics) { // the headless proof of the Mechanics guide and the Digimon form's summary (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runMechanicsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testRecords) { // the headless proof of the item and technique forms (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runRecordsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testDigimon) { // the headless proof of the Digimon form (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runDigimonTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testDna) { // the headless proof of the Pair / DNA panel's model (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runDnaTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testPartners) { // the headless proof of the partner form and the wizards (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runPartnersTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testPreviews) { // the headless proof of the previews (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runPreviewsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testNewDigimon) { // the headless proof of the New Digimon template (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runNewDigimonTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testArtImport) { // the headless proof of the art import and the animation editors (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runArtImportTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testModels) { // the headless proof of the 3D model editor (run it on a scratch user folder with a copy of pc/test_fixtures/studio_models/model-fixture)
        std::string why;
        if (!runModelsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testTexts) { // the headless proof of the game's texts (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runTextsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testAudio) { // the headless proof of the sounds and movies (same scratch folder)
        std::string why;
        if (!runAudioTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testCards) { // the headless proof of the card form (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runCardsTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testTables) { // the headless proof of the table editor (run it on a scratch user folder with a copy of the mods)
        std::string why;
        if (!runTablesTest(s.browser, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testZip) { // the headless proof of the .zip export and install (run it on a scratch user folder)
        std::string why;
        if (!runZipTest(*opt, [&s, opt]() { rescanAfterCopy(s, *opt); }, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testLaunch) { // the headless proof of the Test button, on the opened stage
        if (s.stage == nullptr) {
            std::fprintf(stderr, "studio: --studio-test-launch needs --studio-open\n");
            exitCode = 1;
        } else {
            exitCode = runTestLaunchSmoke(s);
        }
        running = false;
    }
    if (running && opt->fileDialogExpect != nullptr) { // the headless proof that the file picker never blocks the window
        std::string why;
        if (!runFileDialogTest(*opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testMaterials != nullptr) { // the headless proof of Materials
        std::string why;
        if (!runMaterialsFlag(s, *opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testDefaults != nullptr) { // the headless proof of the Studio's defaults
        std::string why;
        if (!runDefaultsFlag(s, *opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->testPiecesAll != nullptr) { // the headless proof of every starter piece on one stage
        std::string why;
        if (!runPiecesAllFlag(s, *opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->newBlank != nullptr) { // the headless proof of New stage > Blank
        std::string why;
        if (!runBlankTest(s, *opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    if (running && opt->copyOriginal != nullptr) { // the headless proof of Copy as new stage
        std::string why;
        if (!runCopyTest(s, *opt, why)) {
            std::fprintf(stderr, "studio: %s\n", why.empty() ? "failed" : why.c_str());
            exitCode = 1;
        }
        running = false;
    }
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (fileDialogBusy() && isUserInput(e)) continue; // the picker is the user's window now; the loop still answers the desktop
            ImGui_ImplSDL2_ProcessEvent(&e);
            if (e.type == SDL_QUIT && !fileDialogBusy()) requestThen(s, Studio::Then::Quit);
            if (e.type == SDL_DROPFILE) { // a .zip dropped on the window installs the mod in it
                if (manageInstallDropped(s.manage, e.drop.file, modsDirOf(*opt))) rescanAfterCopy(s, *opt);
                SDL_free(e.drop.file);
            }
            if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE &&
                e.window.windowID == SDL_GetWindowID(s.window))
                requestThen(s, Studio::Then::Quit);
        }
        if (s.quit) break;

        if (s.stage != nullptr && !s.stage->texturesUploaded) uploadStageTextures(*s.stage); // the GL context is current here

        fileDialogPump(); // a picker that answered hands its path over here, on the main thread
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        if (opt->smoke) ImGui::GetIO().DeltaTime = 1.0f / 30.0f; // a headless run draws frames as fast as it can: time-based fades (a dialog's dimmed backdrop) would never show in its shots
        ImGui::NewFrame();
        uiScaleHandleKeys();
        toolsSetStage(s.stage != nullptr && s.stage->readOnly, s.stage != nullptr && s.stage->patch);
        toolHandleShortcuts();
        MenuState menu = menuStateOf(s);
        doMenuAction(s, pollShortcuts(menu));
        doMenuAction(s, drawMenuBar(menu));
        drawHelpWindows(s.help);
        doMenuAction(s, drawModeBar(menu));
        const int modeFocus = modeTakeFocus();
        if (modeFocus == 2) panelOpen(PANEL_STORY) = true; // the Story mode: the guide opens beside the Inspector
        updateTitle(s);

        ImGuiID dock = ImGui::GetID("StudioDock");
        if (!s.layoutReady) {
            // The ini file may already hold the layout: build the default only when no dock space was loaded or the user asked.
            if (s.resetLayout || uiLayoutStale() || ImGui::DockBuilderGetNode(dock) == nullptr) {
                showAllPanels();
                buildLayout(dock);
            }
            else if (ImGui::FindWindowSettingsByID(ImHashStr(winId(kFlagsWindow))) == nullptr) {
                // an ini written before the Flags panel existed: it joins the Problems tab instead of floating
                ImGuiWindowSettings *problems = ImGui::FindWindowSettingsByID(ImHashStr(winId(kProblemsWindow)));
                if (problems != nullptr && problems->DockId != 0) ImGui::DockBuilderDockWindow(winId(kFlagsWindow), problems->DockId);
            }
            s.resetLayout = false;
            s.layoutReady = true;
        }
        ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
        std::string askMod, askStage;
        if (opt->shotMenu != nullptr && s.menuFrames == 3) s.browser.openMenuOf = opt->shotMenu; // the screenshot shows this mod's (or stage's) context menu
        modelInlineBeginFrame();
        previewBeginFrame(); // frees the live 3D preview of a form that closed, and the static ones nobody draws
        if (drawStageBrowser(s.browser, opt->modsDir, s.stage.get(), askMod, askStage))
            requestThen(s, Studio::Then::Open, askMod, askStage);
        if (s.browser.action.act != BrowserAct::None) {
            BrowserAction act = s.browser.action;
            s.browser.action = BrowserAction();
            handleBrowserAction(s, *opt, act);
        }
        drawScenePanel(s.stage.get());
        connectionsSetBrowser(&s.browser);
        drawMapView(s.stage.get());
        drawAssetsPanel(s.stage.get());
        drawInspector(s.browser.selectedMod, s.stage.get(), &s.browser);
        FlagsRequest flagsRequest;
        flagsPanelShowTab(opt->shotBehaviour != nullptr); // (not with the dialog: focusing a tab closes a modal) // the screenshot shows the Flags tab
        drawFlagsPanel(s.stage.get(), flagsRequest);
        if (flagsRequest.open) {
            s.pendingSelect = true;
            s.pendingStage = flagsRequest.stage;
            s.pendingItem = flagsRequest.item;
            s.pendingTalk = flagsRequest.talk;
            if (s.stage == nullptr || s.stage->name != flagsRequest.stage) requestThen(s, Studio::Then::Open, s.stage != nullptr ? s.stage->mod : "", flagsRequest.stage);
        }
        if (s.pendingSelect && s.stage != nullptr && s.stage->name == s.pendingStage) { // a click in the Flags panel: go to the place
            if (s.pendingEvent >= 0) { // the Story guide names the event by its id
                const CoreItemList &events = s.stage->stage.events;
                for (int i = 0; i < events.n; i++)
                    if (events.v[i].id != nullptr && std::to_string(s.pendingEvent) == events.v[i].id) s.pendingItem = ItemRef{ItemKind::Event, i};
                s.pendingEvent = -1;
            }
            s.stage->selected = s.pendingItem;
            float cx = 0, cy = 0;
            if (itemCentre(*s.stage, s.pendingItem, &cx, &cy)) {
                s.stage->centrePending = true;
                s.stage->centreX = cx;
                s.stage->centreY = cy;
            }
            if (s.pendingTalk >= 0) behaviourFocusTalk(s.pendingTalk);
            s.pendingSelect = false;
        } else if (s.pendingSelect && s.then == Studio::Then::None && !s.askOpen && (s.stage == nullptr || s.stage->name != s.pendingStage) && !flagsRequest.open) {
            s.pendingSelect = false; // the question was cancelled: the click is forgotten
        }
        StoryRequest storyRequest;
        drawStoryGuide(&s.browser, storyRequest);
        drawMechanicsGuide(&s.browser);
        drawModelEditor(s.browser);
        if (storyRequest.open) { // a click in the Story guide: open the original stage and select the event that moves the story on
            s.pendingSelect = true;
            s.pendingStage = storyRequest.stage;
            s.pendingItem = ItemRef();
            s.pendingTalk = -1;
            s.pendingEvent = storyRequest.eventId;
            if (s.stage == nullptr || s.stage->name != storyRequest.stage || s.stage->mod != kOriginalMod) requestThen(s, Studio::Then::Open, kOriginalMod, storyRequest.stage);
        }
        if (modeFocus != 0) ImGui::SetWindowFocus(winId(modeFocus == 2 ? kStoryWindow : kInspectorWindow)); // the mode brings its panel forward
        {   // A new selection (the Mods tree, the Scene tree or the map) brings the Inspector's tab to the front of its dock, so what was picked shows at
            // once even when the Mechanics guide or the 3D panel was on top. Only the tab is selected: the keyboard focus stays where it was (the map's
            // arrows keep nudging the item).
            static std::string lastSelection;
            std::string key = std::to_string(s.browser.selectedMod) + "|" + (s.browser.sel.active ? std::to_string(static_cast<int>(s.browser.sel.type)) + ":" + s.browser.sel.source + ":" + s.browser.sel.key : std::string("-"));
            if (s.stage != nullptr)
                key += "|" + s.stage->mod + ":" + s.stage->name + "|" + std::to_string(static_cast<int>(s.stage->selected.kind)) + ":" + std::to_string(s.stage->selected.index) +
                       (s.stage->pieceSelected ? ":" + s.stage->pieceSelId : std::string());
            if (key != lastSelection) {
                lastSelection = key;
                panelOpen(PANEL_INSPECTOR) = true;
                ImGuiWindow *inspector = ImGui::FindWindowByName(winId(kInspectorWindow));
                if (inspector != nullptr && inspector->DockNode != nullptr && inspector->DockNode->TabBar != nullptr) inspector->DockNode->TabBar->NextSelectedTabId = inspector->TabId;
            }
        }
        drawProblems(s.stage.get(), s.openError.c_str());
        handleInspectorRequest(s, inspectorTakeRequest()); // the Inspector's buttons: Create patch, Test, Turn the mod on/off, a link to a stage
        drawUnsavedQuestion(s);
        drawTestDialogs(s);
        pieceEditorDraw(s.stage.get());
        connectionsDrawModals(s.stage.get());
        if (drawFirstOpen(s.firstOpen, *opt)) rescanData(s, *opt);
        {
            ManageRequest confirmed;
            if (drawManageDialogs(s.manage, confirmed)) runManage(s, *opt, confirmed);
            if (opt->deleteUi != nullptr && ++s.deleteFrames == 3) { // the headless proof: the request the confirmed delete dialog hands over
                std::string target = opt->deleteUi;
                size_t colon = target.find(':');
                ManageRequest req;
                req.kind = colon == std::string::npos ? ManageKind::DeleteMod : ManageKind::DeleteStage;
                req.mod = target.substr(0, colon);
                if (colon != std::string::npos) req.stage = target.substr(colon + 1);
                runManage(s, *opt, req);
                std::printf("studio: delete-ui: %s %s\n", target.c_str(), s.manage.result.ok ? "moved to the trash" : s.manage.result.error.c_str());
            }
        }
        reapChildren();
        {
            CopyRequest req;
            CopyResult result;
            if (drawCopyDialog(s.copyDialog, req)) doCopy(s, *opt, req, result);
        }

        fileDialogDrawVeil();
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(s.window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.10f, 0.10f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        // The smoke test ends on state, never on a timer. With a stage to open: it is loaded, its textures are up and the
        // map has been drawn twice since (the first frame of a docked window can still be settling).
        if (opt->smoke && opt->openStage != nullptr && opt->deleteUi == nullptr) {
            if (s.stage != nullptr && s.stage->framesDrawn >= (opt->shotDialog != nullptr ? 8 : opt->shotBehaviour != nullptr || opt->shotSelect != nullptr || opt->shotHover || opt->shotPlace || opt->shotPieces != nullptr || opt->shotTexture != nullptr || opt->shotPalette || opt->shotProfile || opt->shotStory || opt->shotMechanics || opt->shotModal != nullptr ? 8 : 2) && pickersShotReady()) {
                if (opt->shotPath != nullptr && !saveFramebufferPng(opt->shotPath, w, h)) {
                    std::fprintf(stderr, "studio: could not save %s\n", opt->shotPath);
                    exitCode = 1;
                } else {
                    const StageView &v = *s.stage;
                    std::printf("studio: stage %s:%s shown (%dx%d px, %d spawns, %d slots, %d actors, %d objects, %d kick trees, %d problems)\n", v.mod.c_str(),
                                v.name.c_str(), v.mapW, v.mapH, v.stage.spawns.n, v.stage.slots.n, v.stage.actors.n, plainObjectCount(v), kickTreeCount(v), v.problems.n);
                }
                running = false;
            }
        } else if (opt->smoke && s.layoutReady && s.browser.drawn && ((opt->shotMenu == nullptr && opt->shotMod == nullptr && opt->shotBrowser == nullptr && opt->shotTable == nullptr && opt->shotNew == nullptr && opt->shotRecord == nullptr && opt->shotWizard == nullptr && opt->shotArt == nullptr && opt->shotModel == nullptr && opt->shotMedia == nullptr && !opt->shotFirstOpen && opt->shotDna == nullptr) || (++s.menuFrames >= 9 && (opt->shotDna == nullptr || dnaShotReady()) && (!opt->shotFirstOpen || s.firstOpen.shown))) && (opt->deleteUi == nullptr || s.deleteFrames >= 8)) {
            if (opt->shotPath != nullptr && !saveFramebufferPng(opt->shotPath, w, h)) {
                std::fprintf(stderr, "studio: could not save %s\n", opt->shotPath);
                exitCode = 1;
            }
            std::printf("studio: ready (%d mods)\n", modsReportCount());
            running = false;
        }
        if (opt->smoke && running && pickersShotStuck()) {
            std::fprintf(stderr, "studio: --studio-shot-picker %s: the picker never opened (is its field on screen?)\n", opt->shotPicker);
            exitCode = 1;
            running = false;
        }
        SDL_GL_SwapWindow(s.window);
    }

    previewFreeAll();
    thumbsFree();
    kickTreeFree();
    piecesFree();
    textureToolFree();
    s.stage.reset(); // frees its textures while the GL context is still alive
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    closeWindow(s);
    return exitCode;
}
