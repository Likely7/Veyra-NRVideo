// Targeted face swap, pure CPU pieces: pack loading, identity gate, pose
// picking, the crop affine, and the beauty settings v35 round-trip.
#include "veyra/beauty/FaceSwapGate.h"
#include "veyra/beauty/FaceSwapPack.h"
#include "veyra/engine/BeautySettings.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;
using namespace veyra::beauty;

static int failures = 0;
static int checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void writeBytes(const fs::path& path, const std::vector<uint8_t>& data) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
}

static fs::path makePack(const fs::path& dir, const std::string& manifest, uint32_t cropSize = 128,
                         bool shortCrop = false) {
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const std::vector<uint8_t> crop(shortCrop ? 16 : size_t(cropSize) * cropSize * 4, 200);
    writeBytes(dir / "e0_target.rgba", crop);
    writeBytes(dir / "e0_source.rgba", crop);
    std::ofstream out(dir / "pack.txt");
    out << manifest;
    return dir;
}

static std::string embeddingText(float first) {
    std::ostringstream out;
    out << first;
    for (int i = 1; i < 512; ++i) out << " 0";
    return out.str();
}

static void testPackLoad() {
    const fs::path root = fs::temp_directory_path() / "veyra-face-swap-tests";
    FaceSwapPack pack;
    std::string error;
    const std::string lm = "0.35 0.40 0.65 0.40 0.50 0.55 0.40 0.75 0.60 0.75";
    std::string pts;
    for (int i = 0; i < 936; ++i) pts += (i ? " 0.25" : "0.25");
    const std::string tris = " 1 0 1 2";
    const std::string good = "VEYRA_FACE_SWAP_PACK 6 128 0.5 1\nfront 0.01 -0.02 1 0 e0_target.rgba e0_source.rgba " + lm + " " + pts + tris + " " +
                             embeddingText(1.0f) + " -\n";
    CHECK(loadFaceSwapPack(makePack(root / "good", good), pack, error));
    CHECK(pack.size == 128 && pack.entries.size() == 1 && pack.hasEmbeddings());
    CHECK(pack.entries[0].hasLandmarks && near(pack.entries[0].sourceLandmarks[4], 0.50f));
    CHECK(pack.entries[0].points.size() == 468 && pack.entries[0].triangles.size() == 1 &&
          pack.entries[0].triangles[0][2] == 2);
    CHECK(near(pack.entries[0].embedding[0], 1.0f, 1e-5f));
    CHECK(pack.entries[0].targetRgba.size() == 128u * 128u * 4u);

    FaceSwapPack bad;
    CHECK(!loadFaceSwapPack(makePack(root / "badmagic", "NOPE 3 128 0.5 1\n"), bad, error));
    CHECK(!loadFaceSwapPack(makePack(root / "short", good, 128, true), bad, error));
    const std::string escape = "VEYRA_FACE_SWAP_PACK 6 128 0.5 1\nfront 0 0 0 0 ../e0_target.rgba e0_source.rgba 0 0 0 0 0 0 0 0 0 0 " + pts + tris + " -\n";
    CHECK(!loadFaceSwapPack(makePack(root / "escape", escape), bad, error));
    const std::string zeroEmb = "VEYRA_FACE_SWAP_PACK 6 128 0.5 1\nfront 0 0 1 0 e0_target.rgba e0_source.rgba 0 0 0 0 0 0 0 0 0 0 " + pts + tris + " " +
                                embeddingText(0.0f) + " -\n";
    CHECK(!loadFaceSwapPack(makePack(root / "zeroemb", zeroEmb), bad, error));
    const std::string noEmb = "VEYRA_FACE_SWAP_PACK 6 128 0.5 1\nfront 0.1 0.2 0 0 e0_target.rgba e0_source.rgba 0 0 0 0 0 0 0 0 0 0 " + pts + tris + " -\n";
    CHECK(loadFaceSwapPack(makePack(root / "noemb", noEmb), pack, error));
    CHECK(!pack.hasEmbeddings());
    std::error_code ec;
    fs::remove_all(root, ec);
}

static FaceSwapTrack track(uint32_t id, float identity = -1.0f, float area = 0.01f) {
    FaceSwapTrack t;
    t.id = id;
    t.cx = 0.5f; t.cy = 0.5f;
    t.hw = std::sqrt(area) / 2.0f; t.hh = t.hw;
    t.score = 0.9f;
    t.presence = 1.0f;
    t.identity = identity;
    t.identityKnown = identity >= 0.0f;
    return t;
}

static void testGate() {
    FaceSwapGate gate;
    gate.configure(0.5f, true);
    const std::vector<FaceSwapTrack> lucia{track(7, 0.8f)};
    CHECK(gate.update(lucia, 0.6f).slot == -1);            // first hit only counts
    const auto locked = gate.update(lucia, 0.6f);
    CHECK(locked.slot == 0 && locked.id == 7);             // second consecutive hit locks
    CHECK(gate.update({track(7, 0.45f)}, 0.6f).slot == 0); // hysteresis dip (0.5 - 0.12) keeps the lock
    CHECK(gate.update({track(7, 0.2f)}, 0.6f).slot == -1); // contradiction drops it this evaluation
    CHECK(gate.update({track(7, 0.2f)}, 0.6f).slot == -1);
    CHECK(gate.update({track(7, 0.2f)}, 0.6f).slot == -1); // third miss unlocks
    CHECK(!gate.locked());
    // A different face never locks in embedding mode, however large.
    FaceSwapGate other;
    other.configure(0.5f, true);
    for (int i = 0; i < 4; ++i) CHECK(other.update({track(9, 0.1f, 0.2f)}, 0.6f).slot == -1);
    // Delayed identity (the ROI scores a few evaluations late) still locks:
    // unknown evaluations while searching must not reset the hit count.
    FaceSwapGate delayed;
    delayed.configure(0.5f, true);
    CHECK(delayed.update({track(4)}, 0.6f).slot == -1);
    CHECK(delayed.update({track(4)}, 0.6f).slot == -1);
    CHECK(delayed.update({track(4)}, 0.6f).slot == -1);
    CHECK(delayed.update({track(4, 0.9f)}, 0.6f).slot == -1);
    CHECK(delayed.update({track(4, 0.9f)}, 0.6f).slot == 0);
    // Low presence never locks.
    FaceSwapGate faint;
    faint.configure(0.5f, true);
    auto ghost = track(3, 0.9f);
    ghost.presence = 0.2f;
    for (int i = 0; i < 3; ++i) CHECK(faint.update({ghost}, 0.6f).slot == -1);
}

static void testGateFallback() {
    FaceSwapGate gate;
    gate.configure(0.5f, false);
    const std::vector<FaceSwapTrack> two{track(1, -1, 0.01f), track(2, -1, 0.09f)};
    CHECK(gate.update(two, 0.6f).slot == -1);
    const auto decision = gate.update(two, 0.6f);
    CHECK(decision.slot == 1 && decision.id == 2);   // the largest face
}

static void testPosePick() {
    FaceSwapPack pack;
    pack.entries.resize(3);
    pack.entries[0].yaw = 0.0f; pack.entries[0].pitch = 0.0f;
    pack.entries[1].yaw = 0.3f; pack.entries[1].pitch = 0.1f;
    pack.entries[2].yaw = -0.3f; pack.entries[2].pitch = -0.2f;
    float distance = -1;
    CHECK(pickFaceSwapEntry(pack, 0.28f, 0.09f, distance) == 1);
    CHECK(near(distance, std::sqrt(0.02f * 0.02f + 0.01f * 0.01f), 1e-5f));
    CHECK(pickFaceSwapEntry(pack, -0.29f, -0.19f, distance) == 2);
    CHECK(near(faceSwapPoseFade(0.0f, 0.6f), 1.0f));
    CHECK(near(faceSwapPoseFade(0.3f, 0.6f), 0.5f));
    CHECK(near(faceSwapPoseFade(0.9f, 0.6f), 0.0f));
    CHECK(near(faceSwapPoseFade(0.1f, 0.0f), 0.0f));
}

static void testAffine() {
    // Level face, square node: centre maps to the crop centre, a point one crop
    // side to the right of centre maps one full crop width right in UV.
    const auto m = faceSwapAffine(0.5f, 0.5f, 0.1f, 0.1f, 1.0f, 0.0f, 1920.0f, 1080.0f);
    const auto uv = [&](float x, float y) { return std::pair{m[0] * x + m[1] * y + m[4], m[2] * x + m[3] * y + m[5]}; };
    const auto centre = uv(0.5f * 1920.0f, 0.5f * 1080.0f);
    CHECK(near(centre.first, 0.5f, 1e-5f) && near(centre.second, 0.5f, 1e-5f));
    const float side = 2.0f * 0.1f * 1920.0f * kFaceSwapCropScale;   // long side is the width in pixels
    const auto right = uv(0.5f * 1920.0f + side, 0.5f * 1080.0f);
    CHECK(near(right.first, 1.5f, 1e-5f) && near(right.second, 0.5f, 1e-5f));
    // Rolled 90 degrees: the face's right direction is image-down.
    const auto r = faceSwapAffine(0.5f, 0.5f, 0.1f, 0.1f, 0.0f, 1.0f, 1000.0f, 1000.0f);
    const auto mapped = std::pair{r[0] * 500.0f + r[1] * 600.0f + r[4], r[2] * 500.0f + r[3] * 600.0f + r[5]};
    CHECK(near(mapped.first, 0.5f + 100.0f / (200.0f * kFaceSwapCropScale), 1e-5f));
    CHECK(near(mapped.second, 0.5f, 1e-5f));
    // Cosine helper.
    std::array<float, 512> a{}, b{};
    a[0] = 1.0f; b[1] = 1.0f;
    CHECK(near(faceSwapCosine(a, b), 0.0f, 1e-6f));
    CHECK(near(faceSwapCosine(a, a), 1.0f, 1e-6f));
    // Landmark affine recovers a known transform (scale 0.002, shear, offset).
    const std::array<std::array<float, 2>, 3> src{{{0.35f, 0.40f}, {0.65f, 0.40f}, {0.50f, 0.75f}}};
    const float km[6] = {0.002f, 0.0003f, -0.0002f, 0.0021f, 0.12f, 0.05f};
    std::array<std::array<float, 2>, 3> live;
    for (int i = 0; i < 3; ++i) {
        // Invert uv = M*p + t for the live points (the solver maps live -> uv).
        const float u = src[size_t(i)][0] - km[4], v = src[size_t(i)][1] - km[5];
        const float det = km[0] * km[3] - km[1] * km[2];
        live[size_t(i)] = {(km[3] * u - km[1] * v) / det, (-km[2] * u + km[0] * v) / det};
    }
    std::array<float, 6> fitted{};
    CHECK(faceSwapLandmarkAffine(live, src, fitted));
    for (int i = 0; i < 3; ++i) {
        const float u = fitted[0] * live[size_t(i)][0] + fitted[1] * live[size_t(i)][1] + fitted[4];
        const float v = fitted[2] * live[size_t(i)][0] + fitted[3] * live[size_t(i)][1] + fitted[5];
        CHECK(near(u, src[size_t(i)][0], 1e-4f) && near(v, src[size_t(i)][1], 1e-4f));
    }
    // Collinear live points are rejected.
    const std::array<std::array<float, 2>, 3> flat{{{0.0f, 0.0f}, {1.0f, 1.0f}, {2.0f, 2.0f}}};
    std::array<float, 6> unused{};
    CHECK(!faceSwapLandmarkAffine(flat, src, unused));
    // Least-squares fit over many noisy correspondences recovers the transform.
    {
        std::vector<std::array<float, 2>> livePts, dstPts;
        for (int i = 0; i < 40; ++i) {
            const float x = 80.0f + float((i * 37) % 200), y = 60.0f + float((i * 53) % 180);
            livePts.push_back({x, y});
            dstPts.push_back({km[0] * x + km[1] * y + km[4], km[2] * x + km[3] * y + km[5]});
        }
        std::array<float, 6> lsq{};
        CHECK(faceSwapFitAffine(livePts, dstPts, lsq));
        for (int i = 0; i < 3; ++i) {
            const float u = lsq[0] * livePts[size_t(i)][0] + lsq[1] * livePts[size_t(i)][1] + lsq[4];
            const float v = lsq[2] * livePts[size_t(i)][0] + lsq[3] * livePts[size_t(i)][1] + lsq[5];
            CHECK(near(u, dstPts[size_t(i)][0], 1e-3f) && near(v, dstPts[size_t(i)][1], 1e-3f));
        }
        std::vector<std::array<float, 2>> few{{0.0f, 0.0f}, {1.0f, 1.0f}};
        CHECK(!faceSwapFitAffine(few, few, lsq));
    }
    // Similarity from the eyes: a pure scale+rotate maps both eyes exactly.
    std::array<float, 6> sim{};
    CHECK(faceSwapSimilarityAffine({100.0f, 200.0f}, {300.0f, 210.0f}, {0.35f, 0.40f}, {0.65f, 0.40f}, sim));
    const float su = sim[0] * 100.0f + sim[1] * 200.0f + sim[4];
    const float sv = sim[2] * 100.0f + sim[3] * 200.0f + sim[5];
    const float su2 = sim[0] * 300.0f + sim[1] * 210.0f + sim[4];
    const float sv2 = sim[2] * 300.0f + sim[3] * 210.0f + sim[5];
    CHECK(near(su, 0.35f, 1e-4f) && near(sv, 0.40f, 1e-4f));
    CHECK(near(su2, 0.65f, 1e-4f) && near(sv2, 0.40f, 1e-4f));
    // Uniform scale: |m00| == |m11| and no shear (m01 == -m10 for a rotation).
    CHECK(near(std::fabs(sim[0]), std::fabs(sim[3]), 1e-6f));
    CHECK(near(sim[1], -sim[2], 1e-6f));
    // Ellipse from the same landmarks: centred between eyes and mouth, wider than tall-ish.
    const std::array<float, 10> lmArr{0.35f, 0.40f, 0.65f, 0.40f, 0.50f, 0.55f, 0.40f, 0.75f, 0.60f, 0.75f};
    const auto ellipse = faceSwapEllipse(lmArr);
    CHECK(near(ellipse[0], 0.50f) && ellipse[2] > 0.15f && ellipse[3] > 0.25f);
    // Template scaling: 128 keeps the 112 pixel size, x shifted by +8 (InsightFace estimate_norm).
    const auto tpl128 = faceSwapTemplate(128.0f);
    CHECK(near(tpl128[0][0], 38.2946f + 8.0f, 1e-3f));
    CHECK(near(tpl128[2][1], 71.7366f, 1e-3f));
    // Similarity fit recovers a known rotation+scale+translation exactly.
    {
        const float c = std::cos(0.2f), s = std::sin(0.2f), sc = 1.7f;
        const float mm[6] = {sc * c, -sc * s, sc * s, sc * c, 13.0f, -7.0f};
        std::vector<std::array<float, 2>> live5, dst5;
        for (int i = 0; i < 5; ++i) {
            const float x = 50.0f + 37.0f * float(i), y = 80.0f + 29.0f * float(i * i % 7);
            live5.push_back({x, y});
            dst5.push_back({mm[0] * x + mm[1] * y + mm[4], mm[2] * x + mm[3] * y + mm[5]});
        }
        std::array<float, 6> fit{};
        CHECK(faceSwapFitSimilarity(live5, dst5, fit));
        for (int i = 0; i < 6; ++i) CHECK(near(fit[size_t(i)], mm[i], 1e-4f));
    }
}

static void testSettingsRoundTrip() {
    using namespace veyra::engine;
    BeautySettings in;
    in.enabled = true;
    in.swap = true;
    in.swapStrength = 0.75f;
    in.swapMatch = 0.55f;
    in.swapMaxPose = 0.8f;
    in.onlyTarget = true;
    std::ostringstream out;
    writeBeauty(out, in, true);
    std::istringstream back(out.str());
    BeautySettings restored;
    CHECK(readBeauty(back, restored, true));
    CHECK(restored == in);
    CHECK(restored.swapActive());
    // Without the v35 tokens the swap fields stay at their defaults.
    std::ostringstream plain;
    writeBeauty(plain, in, false);
    std::istringstream backPlain(plain.str());
    BeautySettings legacy;
    CHECK(readBeauty(backPlain, legacy, false));
    CHECK(!legacy.swap && near(legacy.swapMatch, 0.45f));
    // Detection pack name round-trips; an invalid name fails validation.
    BeautyDetection detection;
    detection.setSwapPackName("lucia-default");
    std::ostringstream dout;
    writeBeautyDetection(dout, detection, true);
    std::istringstream dback(dout.str());
    BeautyDetection drestored;
    CHECK(readBeautyDetection(dback, drestored, true));
    CHECK(drestored.swapPackName() == "lucia-default");
    BeautyDetection invalid;
    invalid.setSwapPackName("bad/name");
    CHECK(!invalid.validate().empty());
    BeautySettings outOfRange;
    outOfRange.swapMatch = 1.5f;
    CHECK(!outOfRange.validate().empty());
}

int main() {
    testPackLoad();
    testGate();
    testGateFallback();
    testPosePick();
    testAffine();
    testSettingsRoundTrip();
    std::printf("face swap: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
