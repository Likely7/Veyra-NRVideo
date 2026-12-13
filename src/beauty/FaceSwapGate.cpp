#include "veyra/beauty/FaceSwapGate.h"

#include <algorithm>
#include <cmath>

namespace veyra::beauty {
namespace {
constexpr float kLockHysteresis = 0.12f;   // identity may dip this far below the threshold while locked
constexpr int kLockHits = 2;               // consecutive candidate evaluations to lock
constexpr int kLockMisses = 3;             // consecutive non-candidate evaluations to unlock
}

bool FaceSwapGate::eligible(const FaceSwapTrack& track, float minConfidence) {
    return track.presence >= 0.5f && track.score >= minConfidence && track.hw > 0.004f && track.hh > 0.004f &&
           track.hw < 0.6f && track.hh < 0.6f && std::isfinite(track.cx) && std::isfinite(track.cy);
}

bool FaceSwapGate::candidate(const FaceSwapTrack& track, float minConfidence) const {
    if (!eligible(track, minConfidence)) return false;
    // With embeddings the identity decides. An unknown score never starts a
    // lock in embedding mode (the face may simply not be measurable yet).
    return !embeddings_ || (track.identityKnown && track.identity >= threshold_);
}

FaceSwapDecision FaceSwapGate::update(const std::vector<FaceSwapTrack>& tracks, float minConfidence) {
    FaceSwapDecision decision;
    // The locked track keeps its lock while present and not contradicted.
    int lockedIndex = -1;
    if (lockedSlot_ >= 0) {
        for (int i = 0; i < int(tracks.size()); ++i) {
            const FaceSwapTrack& track = tracks[size_t(i)];
            if (track.id != lockedId_) continue;
            const bool contradicted = embeddings_ && track.identityKnown && track.identity < threshold_ - kLockHysteresis;
            if (eligible(track, minConfidence) && !contradicted) {
                lockedIndex = i;
                if (track.identityKnown) lockedIdentity_ = track.identity;
            }
            break;
        }
    }
    if (lockedIndex >= 0) {
        misses_ = 0;
        lockedSlot_ = lockedIndex;
    } else {
        // Misses only count against a lock that was held; while searching they
        // must not reset the candidate hit count below.
        lockedSlot_ = -1;
        if (lockedId_ != 0 && ++misses_ >= kLockMisses) {
            lockedId_ = 0;
            candidateId_ = 0;
            candidateHits_ = 0;
            lockedIdentity_ = -1.0f;
        }
    }
    if (lockedSlot_ < 0) {
        // Pick this evaluation's candidate: identity mode takes the best score,
        // fallback mode the largest face.
        int best = -1;
        float bestRank = -1.0f;
        for (int i = 0; i < int(tracks.size()); ++i) {
            const FaceSwapTrack& track = tracks[size_t(i)];
            if (!candidate(track, minConfidence)) continue;
            const float rank = embeddings_ ? track.identity : track.hw * track.hh;
            if (rank > bestRank) { bestRank = rank; best = i; }
        }
        if (best >= 0) {
            const uint32_t id = tracks[size_t(best)].id;
            if (id == candidateId_) ++candidateHits_;
            else { candidateId_ = id; candidateHits_ = 1; }
            if (candidateHits_ >= kLockHits) {
                lockedId_ = id;
                lockedSlot_ = best;
                misses_ = 0;
                lockedIdentity_ = tracks[size_t(best)].identityKnown ? tracks[size_t(best)].identity : -1.0f;
                candidateId_ = 0;
                candidateHits_ = 0;
            }
        } else {
            candidateId_ = 0;
            candidateHits_ = 0;
        }
    }
    decision.slot = lockedSlot_;
    decision.id = lockedId_;
    decision.identity = lockedIdentity_;
    return decision;
}

int pickFaceSwapEntry(const FaceSwapPack& pack, float yaw, float pitch, float& distanceOut) {
    int best = -1;
    float bestDistance = 1e30f;
    for (int i = 0; i < int(pack.entries.size()); ++i) {
        const float dy = pack.entries[size_t(i)].yaw - yaw;
        const float dp = pack.entries[size_t(i)].pitch - pitch;
        const float distance = std::sqrt(dy * dy + dp * dp);
        if (distance < bestDistance) { bestDistance = distance; best = i; }
    }
    distanceOut = bestDistance;
    return best;
}

float faceSwapPoseFade(float distance, float maxPose) {
    if (!(maxPose > 0.0f)) return 0.0f;
    const float t = 1.0f - distance / maxPose;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

std::array<float, 6> faceSwapAffine(float cx, float cy, float hw, float hh, float cosRoll, float sinRoll,
                                    float nodeWidth, float nodeHeight) {
    const float centreX = cx * nodeWidth, centreY = cy * nodeHeight;
    const float side = std::max(2.0f * hw * nodeWidth, 2.0f * hh * nodeHeight) * kFaceSwapCropScale;
    const float m00 = cosRoll / side, m01 = sinRoll / side;
    const float m10 = -sinRoll / side, m11 = cosRoll / side;
    return {m00, m01, m10, m11, 0.5f - (m00 * centreX + m01 * centreY), 0.5f - (m10 * centreX + m11 * centreY)};
}

bool faceSwapLandmarkAffine(const std::array<std::array<float, 2>, 3>& livePx,
                            const std::array<std::array<float, 2>, 3>& srcUv,
                            std::array<float, 6>& out) {
    // Rows [x y 1] for the three live points; Cramer's rule per output axis.
    const double x0 = livePx[0][0], y0 = livePx[0][1];
    const double x1 = livePx[1][0], y1 = livePx[1][1];
    const double x2 = livePx[2][0], y2 = livePx[2][1];
    const double det = x0 * (y1 - y2) + x1 * (y2 - y0) + x2 * (y0 - y1);
    if (std::fabs(det) < 1e-6) return false;
    const auto solveAxis = [&](int axis, double& a, double& b, double& c) {
        const double u0 = srcUv[0][axis], u1 = srcUv[1][axis], u2 = srcUv[2][axis];
        a = (u0 * (y1 - y2) + u1 * (y2 - y0) + u2 * (y0 - y1)) / det;
        b = (x0 * (u1 - u2) + x1 * (u2 - u0) + x2 * (u0 - u1)) / det;
        c = (x0 * (y1 * u2 - y2 * u1) + x1 * (y2 * u0 - y0 * u2) + x2 * (y0 * u1 - y1 * u0)) / det;
    };
    double m00, m01, tx, m10, m11, ty;
    solveAxis(0, m00, m01, tx);
    solveAxis(1, m10, m11, ty);
    out = {float(m00), float(m01), float(m10), float(m11), float(tx), float(ty)};
    return std::isfinite(m00) && std::isfinite(m01) && std::isfinite(m10) && std::isfinite(m11) &&
           std::isfinite(tx) && std::isfinite(ty);
}

bool faceSwapSimilarityAffine(const std::array<float, 2>& liveLeft, const std::array<float, 2>& liveRight,
                              const std::array<float, 2>& srcLeft, const std::array<float, 2>& srcRight,
                              std::array<float, 6>& out) {
    const double lvx = double(liveRight[0]) - liveLeft[0], lvy = double(liveRight[1]) - liveLeft[1];
    const double svx = double(srcRight[0]) - srcLeft[0], svy = double(srcRight[1]) - srcLeft[1];
    const double llen = std::hypot(lvx, lvy), slen = std::hypot(svx, svy);
    if (!(llen > 1e-6) || !(slen > 1e-9)) return false;
    const double scale = slen / llen;
    const double cosA = (lvx * svx + lvy * svy) / (llen * slen);
    const double sinA = (lvx * svy - lvy * svx) / (llen * slen);
    const double m00 = scale * cosA, m01 = -scale * sinA, m10 = scale * sinA, m11 = scale * cosA;
    const double lmx = (double(liveLeft[0]) + liveRight[0]) * 0.5, lmy = (double(liveLeft[1]) + liveRight[1]) * 0.5;
    const double smx = (double(srcLeft[0]) + srcRight[0]) * 0.5, smy = (double(srcLeft[1]) + srcRight[1]) * 0.5;
    out = {float(m00), float(m01), float(m10), float(m11), float(smx - (m00 * lmx + m01 * lmy)), float(smy - (m10 * lmx + m11 * lmy))};
    return std::isfinite(m00) && std::isfinite(m01) && std::isfinite(m10) && std::isfinite(m11);
}

std::array<float, 4> faceSwapEllipse(const std::array<float, 10>& lm) {
    const float ex = (lm[0] + lm[2]) * 0.5f, ey = (lm[1] + lm[3]) * 0.5f;
    const float my = (lm[7] + lm[9]) * 0.5f;
    // Radii wide enough that brows and eye corners sit well inside (mask 1
    // there); the falloff then lands on the temples/cheeks, between the
    // source sides and the target contour, where both faces are skin.
    // (Measured: the old 0.85/1.35 radii put the falloff right through the
    // brow tails, so the target's brows showed through the blend.)
    const float rx = std::max(std::fabs(lm[2] - lm[0]) * 1.06f, 0.05f);
    const float ry = std::max((my - ey) * 1.82f, rx * 0.55f);
    return {ex, ey + (my - ey) * 0.42f, rx, ry};
}

bool faceSwapFitAffine(const std::vector<std::array<float, 2>>& livePx,
                       const std::vector<std::array<float, 2>>& srcUv,
                       std::array<float, 6>& out) {
    if (livePx.size() != srcUv.size() || livePx.size() < 6) return false;
    // Normal equations for [x y 1] coefficients per output axis, solved by Cramer.
    double sxx = 0, sxy = 0, sx = 0, syy = 0, sy = 0, sn = 0;
    double sxu = 0, syu = 0, su = 0, sxv = 0, syv = 0, sv = 0;
    for (size_t i = 0; i < livePx.size(); ++i) {
        const double x = livePx[i][0], y = livePx[i][1], u = srcUv[i][0], v = srcUv[i][1];
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(u) || !std::isfinite(v)) return false;
        sxx += x * x; sxy += x * y; sx += x; syy += y * y; sy += y; sn += 1.0;
        sxu += x * u; syu += y * u; su += u;
        sxv += x * v; syv += y * v; sv += v;
    }
    const double a11 = sxx, a12 = sxy, a13 = sx, a22 = syy, a23 = sy;
    const double det = a11 * (a22 * sn - a23 * a23) - a12 * (a12 * sn - a23 * sx) + a13 * (a12 * sy - a22 * sx);
    if (std::fabs(det) < 1e-9) return false;
    const auto solve = [&](double b1, double b2, double b3, double& c0, double& c1, double& c2) {
        c0 = (b1 * (a22 * sn - a23 * a23) - a12 * (b2 * sn - a23 * b3) + a13 * (b2 * sy - a22 * b3)) / det;
        c1 = (a11 * (b2 * sn - a23 * b3) - b1 * (a12 * sn - a23 * sx) + a13 * (a12 * b3 - b2 * sx)) / det;
        c2 = (a11 * (a22 * b3 - b2 * a23) - a12 * (a12 * b3 - b2 * sx) + b1 * (a12 * sy - a22 * sx)) / det;
    };
    double m00, m01, tx, m10, m11, ty;
    solve(sxu, syu, su, m00, m01, tx);
    solve(sxv, syv, sv, m10, m11, ty);
    out = {float(m00), float(m01), float(m10), float(m11), float(tx), float(ty)};
    return std::isfinite(m00) && std::isfinite(m01) && std::isfinite(m10) && std::isfinite(m11) &&
           std::isfinite(tx) && std::isfinite(ty);
}

std::array<std::array<float, 2>, 5> faceSwapTemplate(float size) {
    constexpr std::array<std::array<float, 2>, 5> kTpl112{{
        {38.2946f, 51.6963f}, {73.5318f, 51.5014f}, {56.0252f, 71.7366f}, {41.5493f, 92.3655f}, {70.7299f, 92.2041f}}};
    // InsightFace estimate_norm: multiples of 112 scale the template directly;
    // 128 keeps the 112 pixel size and shifts x by +8 (margins all round).
    float ratio = size / 112.0f;
    float diffX = 0.0f;
    if (std::fmod(size, 112.0f) != 0.0f) {
        ratio = size / 128.0f;
        diffX = 8.0f * ratio;
    }
    std::array<std::array<float, 2>, 5> out;
    for (size_t i = 0; i < 5; ++i) out[i] = {kTpl112[i][0] * ratio + diffX, kTpl112[i][1] * ratio};
    return out;
}

std::array<std::array<float, 2>, 5> faceSwapFfhqTemplate(float size) {
    // FaceFusion ffhq_512 template points (normalized fractions).
    constexpr std::array<std::array<float, 2>, 5> kFfhq{{
        {0.37691676f, 0.46864664f}, {0.62285697f, 0.46912813f}, {0.50123859f, 0.61331904f},
        {0.39308822f, 0.72541100f}, {0.61150205f, 0.72490465f}}};
    std::array<std::array<float, 2>, 5> out;
    for (size_t i = 0; i < 5; ++i) out[i] = {kFfhq[i][0] * size, kFfhq[i][1] * size};
    return out;
}

bool faceSwapFitSimilarity(const std::vector<std::array<float, 2>>& livePx,
                           const std::vector<std::array<float, 2>>& dstPx,
                           std::array<float, 6>& out) {
    if (livePx.size() != dstPx.size() || livePx.size() < 2) return false;
    const double n = double(livePx.size());
    double csx = 0, csy = 0, cdx = 0, cdy = 0;
    for (size_t i = 0; i < livePx.size(); ++i) {
        if (!std::isfinite(livePx[i][0]) || !std::isfinite(livePx[i][1]) || !std::isfinite(dstPx[i][0]) || !std::isfinite(dstPx[i][1])) return false;
        csx += livePx[i][0]; csy += livePx[i][1]; cdx += dstPx[i][0]; cdy += dstPx[i][1];
    }
    csx /= n; csy /= n; cdx /= n; cdy /= n;
    double numRe = 0, numIm = 0, den = 0;
    for (size_t i = 0; i < livePx.size(); ++i) {
        const double sx = livePx[i][0] - csx, sy = livePx[i][1] - csy;
        const double dx = dstPx[i][0] - cdx, dy = dstPx[i][1] - cdy;
        numRe += dx * sx + dy * sy;
        numIm += dy * sx - dx * sy;
        den += sx * sx + sy * sy;
    }
    if (!(den > 1e-9)) return false;
    const double ar = numRe / den, ai = numIm / den;
    if (!std::isfinite(ar) || !std::isfinite(ai) || (ar * ar + ai * ai) < 1e-18) return false;
    out = {float(ar), float(-ai), float(ai), float(ar), float(cdx - (ar * csx - ai * csy)), float(cdy - (ai * csx + ar * csy))};
    return true;
}

bool faceSwapLiveFive(const std::vector<std::array<float, 2>>& lm, float nodeWidth, float nodeHeight,
                      std::array<std::array<float, 2>, 5>& out) {
    if (lm.size() < 468 || !(nodeWidth > 0) || !(nodeHeight > 0)) return false;
    const auto eyeCentre = [&](uint32_t begin, uint32_t end) {
        float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
        for (uint32_t i = begin; i < end; ++i) {
            const auto& p = lm[kFaceSwapOutline[i]];
            minX = std::min(minX, p[0]); maxX = std::max(maxX, p[0]);
            minY = std::min(minY, p[1]); maxY = std::max(maxY, p[1]);
        }
        return std::pair{(minX + maxX) * 0.5f * nodeWidth, (minY + maxY) * 0.5f * nodeHeight};
    };
    // Outline order: contour 0..35, lips 36..55, subject-left eye 56..71, subject-right eye 72..87.
    const auto imgLeft = eyeCentre(72, 88), imgRight = eyeCentre(56, 72);
    out = {{
        {imgLeft.first, imgLeft.second},
        {imgRight.first, imgRight.second},
        {lm[1][0] * nodeWidth, lm[1][1] * nodeHeight},
        {lm[61][0] * nodeWidth, lm[61][1] * nodeHeight},
        {lm[291][0] * nodeWidth, lm[291][1] * nodeHeight},
    }};
    for (const auto& p : out)
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return false;
    return true;
}

} // namespace veyra::beauty
