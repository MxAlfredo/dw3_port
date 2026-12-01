// The CPU side of the Studio's 3D model view (World Editor W7): a baked model (model_view.h) posed at a keyframe, turned by the camera and reduced to the
// triangles the view draws, back to front. No drawing and no GL here, so the proof can check what the view would show (how many triangles face the camera,
// whether the model fits its box). The default view is an orthographic orbit: a model is judged by its shape. "Battle camera" (SceneCamera::battle) draws the model
// as the game's own battle camera shows a fighter: the fighter's camera row, its place on the stage and the GTE's perspective (model_view.h, W21h).
#ifndef DW3_STUDIO_MODEL_SCENE_H
#define DW3_STUDIO_MODEL_SCENE_H

#include <cstdint>
#include <string>
#include <vector>

extern "C" {
#include "../shim/model_view.h"
}

// What the game's battle camera needs of one fighter (W21h): the camera it looks through and where it stands the fighter.
struct SceneBattleView {
    bool partner = false;
    int distance = 0, height = 0; // FighterInfo.distance / height: FIGHTSTG_faceModel
    int camera = 0;               // the row of the fighter's camera table the view comes from (informative)
    MvView view;                  // FIGHTSTG_getFighterView's view of that row
};
// The game's screen: 320 x 240 pixels from the centre (SetGeomOffset(0, 0)).
constexpr float kBattleScreenW = 320.f, kBattleScreenH = 240.f;

struct SceneCamera {
    float yaw = 0.0f; // seen this way the game's models show their face (a half turn shows their back, as the player sees the partner in battle)
    float pitch = 0.18f;
    float zoom = 1.0f;
    const SceneBattleView *battle = nullptr; // not null: the game's camera and perspective instead of the orbit (then `ppu` is the screen pixels of the view per game pixel)
};

// A pose of every bone (model_view.h modelViewPose): world matrices (9 per bone), positions (3) and the hidden bones.
struct ScenePose {
    std::vector<double> R, T;
    std::vector<uint8_t> vis;
};

struct SceneTri {
    float x[3], y[3], u[3], v[3], shade[3]; // screen space (pixels from the canvas centre, y down); u,v in 0..1; shade 0..1
    float depth;                            // larger = farther
    float nz;                               // the mean z of the three vertex normals in the view (negative: it looks at the viewer)
    bool facing;                            // the polygon's normal looks at the camera (the game's single-sided culling keeps these)
};

class ModelScene {
public:
    ModelScene() = default;
    ~ModelScene() { clear(); }
    ModelScene(const ModelScene &) = delete;
    ModelScene &operator=(const ModelScene &) = delete;

    // Reads a baked archive; false and a reason when it is damaged.
    bool load(const std::vector<uint8_t> &blob, std::string &why);
    void clear();
    bool isLoaded() const { return loaded_; }
    const ModelView &view() const { return mv_; }

    // The slots with a motion, the keyframes of a slot's ticks (see modelViewMotion), the frame the static pose shows (the first tick of slot 0).
    std::vector<int> slots() const;
    int ticks(int slot, std::vector<int> &frames, int &loopFrom) const;
    // The ticks as the game lays them out, blends included (modelViewTicks), and the pose at one of them (the game's blend) or at a keyframe.
    int ticks(int slot, std::vector<MvTick> &ticks, int &loopFrom) const;
    void poseTick(const std::vector<MvTick> &ticks, int i, ScenePose &out) const;
    void poseFrame(int frame, ScenePose &out) const;
    int restFrame() const { return rest_; }

    // The model's size in game units at the rest pose (height is y, which points down in the game) and its centre; the camera fits the canvas to it.
    float height() const { return height_; }
    float extent() const { return extent_; }

    // The triangles at `frame` seen through `cam` with `pixelsPerUnit` (the caller derives it from the canvas and cam.zoom), sorted far to near. With
    // bothSides the polygons that face away are kept too (shown dimmer by their shade).
    void triangles(int frame, const SceneCamera &cam, float pixelsPerUnit, bool bothSides, std::vector<SceneTri> &out) const;
    void triangles(const ScenePose &pose, const SceneCamera &cam, float pixelsPerUnit, bool bothSides, std::vector<SceneTri> &out) const;
    // The RGBA texture (MV_TEX x MV_TEX); empty when the model has none.
    const std::vector<uint8_t> &texture() const { return tex_; }

private:
    bool loaded_ = false;
    ModelView mv_{};
    std::vector<uint8_t> tex_;
    int rest_ = 0;
    float height_ = 1, extent_ = 1, cx_ = 0, cy_ = 0, cz_ = 0;
};

#endif
