// The CPU side of the 3D model view; see model_scene.h.
#include "model_scene.h"

#include <algorithm>
#include <cmath>

void ModelScene::clear() {
    modelViewFree(&mv_);
    loaded_ = false;
    tex_.clear();
}

bool ModelScene::load(const std::vector<uint8_t> &blob, std::string &why) { return loadEntries(blob, 1, 0, why); }

bool ModelScene::loadEntries(const std::vector<uint8_t> &blob, int modelEntry, int motionsEntry, std::string &why) {
    clear();
    char err[320] = "";
    if (modelViewParseAt(blob.data(), blob.size(), modelEntry, motionsEntry, &mv_, err, sizeof err) != 0) {
        why = err;
        return false;
    }
    loaded_ = true;
    if (mv_.hasTexture) {
        tex_.assign(static_cast<size_t>(textureWidth()) * MV_TEX * 4, 0);
        modelViewTexture(&mv_, tex_.data());
    }
    std::vector<int> frames(4000);
    int loop = -1;
    const int n = modelViewMotion(&mv_, 0, frames.data(), 4000, &loop);
    rest_ = n > 0 ? frames[0] : 0;
    // the size at the rest pose
    std::vector<double> R(static_cast<size_t>(mv_.nbones) * 9), T(static_cast<size_t>(mv_.nbones) * 3);
    std::vector<uint8_t> vis(static_cast<size_t>(mv_.nbones));
    modelViewPose(&mv_, rest_, reinterpret_cast<double(*)[9]>(R.data()), reinterpret_cast<double(*)[3]>(T.data()), vis.data());
    double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
    for (int i = 1; i < mv_.nbones; i++) {
        if (!vis[i]) continue;
        for (int v = 0; v < mv_.bones[i].nv; v++)
            for (int a = 0; a < 3; a++) {
                const double *r = &R[static_cast<size_t>(i) * 9 + a * 3];
                const double w = r[0] * mv_.bones[i].v[v][0] + r[1] * mv_.bones[i].v[v][1] + r[2] * mv_.bones[i].v[v][2] + T[static_cast<size_t>(i) * 3 + a];
                lo[a] = std::min(lo[a], w);
                hi[a] = std::max(hi[a], w);
            }
    }
    if (lo[0] > hi[0]) {
        lo[0] = lo[1] = lo[2] = -1;
        hi[0] = hi[1] = hi[2] = 1;
    }
    cx_ = static_cast<float>((lo[0] + hi[0]) / 2);
    cy_ = static_cast<float>((lo[1] + hi[1]) / 2);
    cz_ = static_cast<float>((lo[2] + hi[2]) / 2);
    height_ = static_cast<float>(hi[1] - lo[1]);
    extent_ = static_cast<float>(std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1.0}));
    return true;
}

std::vector<int> ModelScene::slots() const {
    std::vector<int> out;
    if (!loaded_) return out;
    for (int s = 0; s < MV_SLOTS; s++)
        if (mv_.nsteps[s] > 0) out.push_back(s);
    return out;
}

int ModelScene::ticks(int slot, std::vector<int> &frames, int &loopFrom) const {
    frames.assign(4000, 0);
    const int n = loaded_ ? modelViewMotion(&mv_, slot, frames.data(), 4000, &loopFrom) : 0;
    frames.resize(static_cast<size_t>(n));
    return n;
}

int ModelScene::ticks(int slot, std::vector<MvTick> &t, int &loopFrom) const {
    t.assign(4000, MvTick());
    const int n = loaded_ ? modelViewTicks(&mv_, slot, t.data(), 4000, &loopFrom) : 0;
    t.resize(static_cast<size_t>(n));
    return n;
}

void ModelScene::poseFrame(int frame, ScenePose &out) const {
    out.R.assign(static_cast<size_t>(mv_.nbones) * 9, 0.0);
    out.T.assign(static_cast<size_t>(mv_.nbones) * 3, 0.0);
    out.vis.assign(static_cast<size_t>(mv_.nbones), 0);
    if (loaded_) modelViewPose(&mv_, frame, reinterpret_cast<double(*)[9]>(out.R.data()), reinterpret_cast<double(*)[3]>(out.T.data()), out.vis.data());
}

void ModelScene::poseTick(const std::vector<MvTick> &t, int i, ScenePose &out) const {
    out.R.assign(static_cast<size_t>(mv_.nbones) * 9, 0.0);
    out.T.assign(static_cast<size_t>(mv_.nbones) * 3, 0.0);
    out.vis.assign(static_cast<size_t>(mv_.nbones), 0);
    if (loaded_ && !t.empty()) modelViewPoseTick(&mv_, t.data(), static_cast<int>(t.size()), i, reinterpret_cast<double(*)[9]>(out.R.data()), reinterpret_cast<double(*)[3]>(out.T.data()), out.vis.data());
}

void ModelScene::triangles(int frame, const SceneCamera &cam, float ppu, bool bothSides, std::vector<SceneTri> &out) const {
    ScenePose pose;
    poseFrame(frame, pose);
    triangles(pose, cam, ppu, bothSides, out);
}

namespace {

// RotMatrixZYX of three angles (4096 a turn): the matrix the game builds a bone's turn with (model_mesh.c), as shim/model_export.c's rotzyx.
void rotzyx(const int r[3], double m[9]) {
    double s[3], c[3];
    for (int i = 0; i < 3; i++) {
        const double a = 2.0 * 3.14159265358979323846 * r[i] / 4096.0;
        s[i] = std::sin(a);
        c[i] = std::cos(a);
    }
    m[0] = c[2] * c[1];
    m[1] = c[2] * s[1] * s[0] - c[0] * s[2];
    m[2] = c[2] * s[1] * c[0] + s[0] * s[2];
    m[3] = s[2] * c[1];
    m[4] = s[2] * s[1] * s[0] + c[0] * c[2];
    m[5] = s[2] * s[1] * c[0] - s[0] * c[2];
    m[6] = -s[1];
    m[7] = c[1] * s[0];
    m[8] = c[1] * c[0];
}

} // namespace

void ModelScene::triangles(const ScenePose &pose, const SceneCamera &cam, float ppu, bool bothSides, std::vector<SceneTri> &out) const {
    out.clear();
    if (!loaded_) return;
    const std::vector<double> &R = pose.R, &T = pose.T;
    const std::vector<uint8_t> &vis = pose.vis;
    const float cyaw = std::cos(cam.yaw), syaw = std::sin(cam.yaw), cp = std::cos(cam.pitch), sp = std::sin(cam.pitch);
    // the world -> view turn: about the vertical axis (yaw), then about the horizontal one (pitch); y stays down
    auto turn = [&](float x, float y, float z, float o[3]) {
        const float x1 = x * cyaw + z * syaw, z1 = -x * syaw + z * cyaw;
        o[0] = x1;
        o[1] = y * cp - z1 * sp;
        o[2] = y * sp + z1 * cp;
    };
    // the game's camera: the fighter stood where FIGHTSTG_faceModel puts it (turned about y), seen through GsSetRefView2's matrix
    const SceneBattleView *bv = cam.battle;
    double ws[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, wt[3] = {0, 0, 0}, place[3] = {0, 0, 0};
    double rr[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; // the root's turn (RotMatrixZYX of the model's rot), and `place` its position
    if (cam.place.on) {
        // W37c: a model of a technique's script: the script gives where it stands and how it is turned; the orbit turns about `focus`
        rotzyx(cam.place.rot, rr);
        for (int a = 0; a < 3; a++) place[a] = cam.place.pos[a] - (bv == nullptr ? cam.place.focus[a] : 0.0);
        if (bv != nullptr) modelViewMatrix(&bv->view, ws, wt);
    } else if (bv != nullptr) {
        int yaw = 0;
        modelViewMatrix(&bv->view, ws, wt);
        modelViewPlace(bv->partner ? 1 : 0, bv->distance, bv->height, place, &yaw);
        const int turn[3] = {0, yaw, 0};
        rotzyx(turn, rr);
    } else {
        place[0] = -cx_;
        place[1] = -cy_;
        place[2] = -cz_;
    }
    const double proj = bv != nullptr ? bv->view.proj : 0.0;
    auto toView = [&](double x, double y, double z, bool point, float o[3]) {
        // the root's turn, then its place (a direction takes only the turn)
        const double wx = rr[0] * x + rr[1] * y + rr[2] * z + (point ? place[0] : 0), wy = rr[3] * x + rr[4] * y + rr[5] * z + (point ? place[1] : 0),
                     wz = rr[6] * x + rr[7] * y + rr[8] * z + (point ? place[2] : 0);
        if (bv == nullptr) {
            turn(static_cast<float>(wx), static_cast<float>(wy), static_cast<float>(wz), o);
            return;
        }
        o[0] = static_cast<float>(ws[0] * wx + ws[1] * wy + ws[2] * wz + (point ? wt[0] : 0));
        o[1] = static_cast<float>(ws[3] * wx + ws[4] * wy + ws[5] * wz + (point ? wt[1] : 0));
        o[2] = static_cast<float>(ws[6] * wx + ws[7] * wy + ws[8] * wz + (point ? wt[2] : 0));
    };
    const float light[3] = {-0.35f, -0.5f, -0.79f}; // toward the viewer, from the upper left (the view looks along +z)
    for (int b = 1; b < mv_.nbones; b++) {
        if (!vis[b]) continue;
        const MvBone &bone = mv_.bones[b];
        const double *r = &R[static_cast<size_t>(b) * 9];
        const double *t = &T[static_cast<size_t>(b) * 3];
        std::vector<float> vp(static_cast<size_t>(bone.nv) * 3), np(static_cast<size_t>(bone.nn) * 3), nw(cam.lights != nullptr ? static_cast<size_t>(bone.nn) * 3 : 0);
        for (int i = 0; i < bone.nv; i++) {
            const double x = r[0] * bone.v[i][0] + r[1] * bone.v[i][1] + r[2] * bone.v[i][2] + t[0];
            const double y = r[3] * bone.v[i][0] + r[4] * bone.v[i][1] + r[5] * bone.v[i][2] + t[1];
            const double z = r[6] * bone.v[i][0] + r[7] * bone.v[i][1] + r[8] * bone.v[i][2] + t[2];
            toView(x, y, z, true, &vp[static_cast<size_t>(i) * 3]);
        }
        for (int i = 0; i < bone.nn; i++) {
            const double nx = r[0] * bone.n[i][0] + r[1] * bone.n[i][1] + r[2] * bone.n[i][2];
            const double ny = r[3] * bone.n[i][0] + r[4] * bone.n[i][1] + r[5] * bone.n[i][2];
            const double nz = r[6] * bone.n[i][0] + r[7] * bone.n[i][1] + r[8] * bone.n[i][2];
            const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
            const double k = len > 1e-9 ? 1.0 / len : 0.0;
            toView(nx * k, ny * k, nz * k, false, &np[static_cast<size_t>(i) * 3]);
            if (cam.lights != nullptr) { // the normal in the stage's coordinates, where the lights are
                nw[static_cast<size_t>(i) * 3] = static_cast<float>((rr[0] * nx + rr[1] * ny + rr[2] * nz) * k);
                nw[static_cast<size_t>(i) * 3 + 1] = static_cast<float>((rr[3] * nx + rr[4] * ny + rr[5] * nz) * k);
                nw[static_cast<size_t>(i) * 3 + 2] = static_cast<float>((rr[6] * nx + rr[7] * ny + rr[8] * nz) * k);
            }
        }
        for (int i = 0; i < bone.np; i++) {
            const MvPoly &p = bone.p[i];
            SceneTri tri;
            tri.abr = p.abr;
            tri.textured = p.textured != 0;
            float zsum = 0;
            bool behind = false;
            for (int k = 0; k < 3; k++) {
                const float *v = &vp[static_cast<size_t>(p.idx[k]) * 3];
                if (bv != nullptr) {
                    if (v[2] < 1.f) behind = true; // at or behind the eye: the GTE has no point to draw
                    const float inv = v[2] >= 1.f ? static_cast<float>(proj) / v[2] : 0.f;
                    tri.x[k] = v[0] * inv * ppu;
                    tri.y[k] = v[1] * inv * ppu;
                } else {
                    tri.x[k] = v[0] * ppu;
                    tri.y[k] = v[1] * ppu;
                }
                zsum += v[2];
                tri.u[k] = (static_cast<float>(p.page) * MV_TEX + static_cast<float>(p.uv[k][0]) + 0.5f) / static_cast<float>(textureWidth());
                tri.v[k] = (static_cast<float>(p.uv[k][1]) + 0.5f) / MV_TEX;
                if (cam.lights != nullptr) { // the stage's lights: the GTE's NCS, ambient + sum of colour * max(0, row . normal)
                    for (int ch = 0; ch < 3; ch++) {
                        float c = cam.lights->ambient[ch];
                        if (p.nrm[k] < bone.nn) {
                            const float *n3 = &nw[static_cast<size_t>(p.nrm[k]) * 3];
                            for (int li = 0; li < 3; li++) {
                                const double d = cam.lights->row[li][0] * n3[0] + cam.lights->row[li][1] * n3[1] + cam.lights->row[li][2] * n3[2];
                                c += cam.lights->colour[li][ch] * static_cast<float>(std::max(0.0, d));
                            }
                        } else {
                            c = 1.f; // an unlit polygon (no normals): its own colour
                        }
                        tri.tint[k][ch] = std::min(1.f, c);
                    }
                    tri.tinted = true;
                    tri.shade[k] = (tri.tint[k][0] + tri.tint[k][1] + tri.tint[k][2]) / 3;
                    continue;
                }
                if (p.nrm[k] >= bone.nn) { // a polygon with no normal (an unlit one: some effect models): full brightness
                    tri.shade[k] = 1.f;
                    continue;
                }
                const float *n = &np[static_cast<size_t>(p.nrm[k]) * 3];
                const float d = -(n[0] * light[0] + n[1] * light[1] + n[2] * light[2]); // n.L with L pointing at the viewer
                tri.shade[k] = std::min(1.f, 0.42f + 0.7f * std::max(0.f, d));
            }
            if (behind) continue;
            // the game's own rule (NCLIP over the first three screen points): single sided
            const float nclip = (tri.x[1] - tri.x[0]) * (tri.y[2] - tri.y[0]) - (tri.x[2] - tri.x[0]) * (tri.y[1] - tri.y[0]);
            tri.nz = 0;
            for (int k = 0; k < 3; k++)
                if (p.nrm[k] < bone.nn) tri.nz += np[static_cast<size_t>(p.nrm[k]) * 3 + 2] / 3;
            tri.facing = nclip > 0;
            if (!tri.facing && !bothSides) continue;
            if (!tri.facing)
                for (int k = 0; k < 3; k++) {
                    tri.shade[k] *= 0.5f;
                    for (int ch = 0; ch < 3; ch++) tri.tint[k][ch] *= 0.5f;
                }
            tri.depth = zsum / 3;
            out.push_back(tri);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const SceneTri &a, const SceneTri &b) { return a.depth > b.depth; });
}
