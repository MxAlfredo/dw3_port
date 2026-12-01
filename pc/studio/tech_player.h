// W37c: "Play technique": a technique's battle script played on one clock in the Studio's 3D view. The caster moves, jumps and plays its motions as the script says,
// the sprite effects (2D) are drawn where the script puts them (projected through the camera), the effect models (projectiles, rings: effect_models.h) fly by, and the
// camera is the one the script picks (a fighter's shot or a view of its own) or the free orbit. The clock (60 Hz, play / pause / scrub, speed) and the script rows are in
// the timeline under the picture. The other side is a stand-in (a box at its place): the game plays the target's own reaction, which is not in the technique's script.
//
// TechPlayData is the headless half (what the script does tick by tick: shim/tech_play.h with the camera rows, the places and the effects' lengths filled in), TechPlayer
// the panel's half (the clock and the drawing). The Studio's proof builds the data for every technique of the game without a window.
#ifndef DW3_STUDIO_TECH_PLAYER_H
#define DW3_STUDIO_TECH_PLAYER_H

#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "model_doc.h"
#include "model_scene.h"
#include "model_techs.h"
#include "tech_script.h"

extern "C" {
#include "../shim/tech_play.h"
}

// What the panel gives to play a technique.
struct TechPlayHost {
    const ModelScene *caster = nullptr; // the model the Digimon plays with (the effective model); null: headless
    unsigned casterTex = 0;             // its GL texture, 0 for none
    std::shared_ptr<const void> hold;   // keeps the caster's scene and texture alive while the player draws with them (TechCaster::hold)
    TechRow row;                        // the technique
    TechScript script;                  // its decoded script (techScriptDecode with the effective model's motion lengths)
    bool partner = true;                // the caster stands on the partner side (its models are 0..2), else on the enemy's
    int cameraFighter = -1;             // the original fighter whose camera table (and place) the Digimon gets, -1 for none
    std::string modDir, key;            // the Digimon's own place and distance (modelPlaceOf), "" for an original
    std::string title;                  // shown over the picture
    // W37e: who stands on the other side. An original fighter (its model, its camera table and place), or a Digimon of a mod (its effective model; its camera donor's table and its
    // own place); neither: the generic stand-in, the first original of that side.
    int targetFighter = -1;
    std::string targetMod, targetKey;
};

// The script played, with what the game's tables and the fighters' camera tables say. The effects' lengths are the game's (effects_ui.h effectTicksOf, effect_models.h).
class TechPlayData {
public:
    TechPlayData() = default;
    ~TechPlayData();
    TechPlayData(const TechPlayData &) = delete;
    TechPlayData &operator=(const TechPlayData &) = delete;

    // Plays `h.script`; false and a reason when it cannot (no script, no cameras exported, ...). A missing camera table is not fatal: the script plays with the view it has.
    bool build(const TechPlayHost &h, std::string &why);
    bool built() const { return built_; }
    const TechTimeline &play() const { return play_; }
    int standIn() const { return standIn_; }          // the fighter whose camera table and place the other side has (the chosen target's, else the generic stand-in), -1 when none was found
    bool casterCameras() const { return casterOk_; }  // the caster's own camera table was read
    const std::string &note() const { return note_; } // what was not available (cameras)
    bool partner() const { return partner_; }
    const double *home(int slot) const { return ctx_.home[slot]; }
    // The view of camera row `row` of the fighter on the partner side (0) or the enemy side (1), as the script's shots take them; false when that fighter has no such row.
    bool cameraView(int side, int row, MvView *out) const;
    int homeYaw(int slot) const { return ctx_.homeYaw[slot]; }

private:
    friend class TechPlayer;
    bool built_ = false, partner_ = true, casterOk_ = false;
    TechTimeline play_{};
    TechPlayCtx ctx_{};
    ModelCameras casterCams_, standCams_;
    int standIn_ = -1;
    std::string note_;
};

// The original fighter that stands for the side opposite to the caster (the other side's camera table and place): the first original of that side whose cameras the
// export has. -1 when the data folder has none.
int techPlayStandIn(bool partnerSide);

// W37e: does original fighter `fighter`'s exported model load (the models the player draws for the target and for the fighters a script adds)? The proof asks it of every one; techPlayFreeModels
// lets go of what it loaded.
bool techPlayFighterModel(int fighter, std::string *why = nullptr);
void techPlayFreeModels();

// W37f: a model that casts a script, for a player that is not the model panel (the DNA animation of a pair: the first form's fighter plays script 12). The scene and the texture
// are shared with the player's cache (`hold` keeps them alive; techPlayFreeModels only drops the cache's share); `view` is the model's motions, parsed for the lengths a script waits for (free it with modelViewFree when
// hasView). False and a reason when the model cannot be loaded.
struct TechCaster {
    const ModelScene *scene = nullptr;
    unsigned tex = 0;
    std::shared_ptr<const void> hold; // the cache's entry the scene and texture are in: the caster owns a share of it, so another player stopping (which drops the cache's) never frees it
    ModelView view{};
    bool hasView = false;
};
// Whether a caster's scene is safe to draw: it holds its own share of what it points to (the proof checks it after other players stopped and freed the caches).
bool techPlayCasterLive(const TechCaster &c);
bool techPlayOriginalCaster(int fighter, TechCaster &out, std::string &why);
bool techPlayModCaster(const std::string &mod, const std::string &key, bool partner, TechCaster &out, std::string &why);

class TechPlayer {
public:
    // (no stop() here: the players are members of statics, destroyed at exit after the shared caches stop() empties; the panels stop the player when they close)
    ~TechPlayer() = default;
    // Starts playing; false and a reason when the script cannot be played. The host's `hold` keeps its scene and texture alive for as long as the player has the host.
    bool start(const TechPlayHost &h, std::string &why);
    void stop();
    bool active() const { return active_; }
    // W37g: the battle's own stage behind the picture (-1: none); the picker in the player does the same.
    void setStage(int stage);
    int stage() const { return stage_; }
    // Whether the script's own stage commands change the stage at their ticks (the Stage dock's checkbox).
    bool followScript() const { return followScript_; }
    void setFollowScript(bool on) { followScript_ = on; }
    // Pauses at `tick` (the screenshots and the proof).
    void seek(int tick) {
        tick_ = tick;
        playing_ = false;
    }
    // The clock's tick, and a jump to one that leaves it playing or paused as it was (the editor restarts the player on every edit and goes back to where it was).
    double tick() const { return tick_; }
    void jump(double tick) { tick_ = tick; }
    // The player's controls, picture and timeline in `size`; call every frame while active. True while it is active (it has no Close button: it plays while the section or window that shows it is shown).
    bool draw(ImVec2 size);
    const TechPlayData &data() const { return data_; }
    const TechPlayHost &host() const { return host_; }

private:
    bool active_ = false;
    TechPlayHost host_;
    TechPlayData data_;
    double tick_ = 0;
    bool playing_ = true, loop_ = true, game_ = true, both_ = false;
    int speedIdx_ = 2;
    // W37g: the battle stage behind the picture. stage_ is the battle's own (the picker: -1 draws none), followScript_ lets the script's stage commands change it at their ticks.
    int stage_ = 1;
    bool followScript_ = true;
    int lastInspected_ = -2;
    SceneCamera orbit_;
    unsigned fxTex_ = 0;
    std::vector<uint8_t> fxRgba_, fxTmp_;
};

#endif
