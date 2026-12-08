#include "veyra/beauty/FaceSwapPack.h"

#include <cmath>
#include <fstream>
#include <sstream>

namespace veyra::beauty {
namespace {

bool readFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& out) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streamoff size = file.tellg();
    if (size <= 0) return false;
    out.resize(size_t(size));
    file.seekg(0);
    return bool(file.read(reinterpret_cast<char*>(out.data()), size));
}

} // namespace

float faceSwapCosine(const std::array<float, 512>& a, const std::array<float, 512>& b) {
    float dot = 0.0f;
    for (size_t i = 0; i < a.size(); ++i) dot += a[i] * b[i];
    return dot < -1.0f ? -1.0f : dot > 1.0f ? 1.0f : dot;
}

bool loadFaceSwapPack(const std::filesystem::path& directory, FaceSwapPack& out, std::string& error) {
    out = {};
    const auto manifestPath = directory / "pack.txt";
    std::vector<uint8_t> manifestBytes;
    if (!readFileBytes(manifestPath, manifestBytes)) {
        error = "face-swap pack not found: " + manifestPath.string();
        return false;
    }
    std::istringstream in(std::string(manifestBytes.begin(), manifestBytes.end()));
    std::string magic;
    int version = 0;
    uint32_t size = 0;
    float defaultMatch = 0.0f;
    uint32_t count = 0;
    if (!(in >> magic >> version >> size >> defaultMatch >> count) || magic != "VEYRA_FACE_SWAP_PACK" || (version != 5 && version != 6)) {
        error = "face-swap pack manifest invalid: " + manifestPath.string();
        return false;
    }
    if ((size != 128 && size != 256 && size != 512) || !(defaultMatch >= 0.05f && defaultMatch <= 0.95f) || count < 1 || count > 16) {
        error = "face-swap pack manifest values out of range";
        return false;
    }
    out.size = size;
    out.defaultMatch = defaultMatch;
    const size_t cropBytes = size_t(size) * size * 4;
    for (uint32_t i = 0; i < count; ++i) {
        FaceSwapEntry entry;
        int hasEmbedding = 0, hasSourceEmbedding = 0;
        std::string targetFile, sourceFile;
        if (!(in >> entry.name >> entry.yaw >> entry.pitch >> hasEmbedding >> hasSourceEmbedding >> targetFile >> sourceFile) ||
            (hasEmbedding != 0 && hasEmbedding != 1) || (hasSourceEmbedding != 0 && hasSourceEmbedding != 1) ||
            entry.name.empty() ||
            !std::isfinite(entry.yaw) || !std::isfinite(entry.pitch) || targetFile.empty() || sourceFile.empty()) {
            error = "face-swap pack entry invalid";
            return false;
        }
        entry.hasEmbedding = hasEmbedding != 0;
        entry.hasSourceEmbedding = hasSourceEmbedding != 0;
        for (float& v : entry.sourceLandmarks) {
            if (!(in >> v) || !std::isfinite(v)) {
                error = "face-swap pack landmarks invalid";
                return false;
            }
        }
        entry.hasLandmarks = entry.sourceLandmarks[0] != 0.0f || entry.sourceLandmarks[2] != 0.0f;
        entry.points.resize(468);
        for (auto& pt : entry.points) {
            if (!(in >> pt[0] >> pt[1]) || !std::isfinite(pt[0]) || !std::isfinite(pt[1]) ||
                pt[0] < -0.5f || pt[0] > 1.5f || pt[1] < -0.5f || pt[1] > 1.5f) {
                error = "face-swap pack points invalid";
                return false;
            }
        }
        uint32_t triCount = 0;
        if (!(in >> triCount) || triCount > 1024) {
            error = "face-swap pack triangle count invalid";
            return false;
        }
        entry.triangles.resize(triCount);
        for (auto& tri : entry.triangles) {
            if (!(in >> tri[0] >> tri[1] >> tri[2]) || tri[0] >= 468 || tri[1] >= 468 || tri[2] >= 468) {
                error = "face-swap pack triangle index invalid";
                return false;
            }
        }
        const auto readEmbedding = [&](std::array<float, 512>& emb) {
            float norm = 0.0f;
            for (float& v : emb) {
                if (!(in >> v) || !std::isfinite(v)) return false;
                norm += v * v;
            }
            if (!(norm > 0.25f && norm < 4.0f)) return false;
            const float scale = 1.0f / std::sqrt(norm);
            for (float& v : emb) v *= scale;
            return true;
        };
        if (entry.hasEmbedding && !readEmbedding(entry.embedding)) {
            error = "face-swap pack embedding invalid";
            return false;
        }
        if (entry.hasSourceEmbedding && !readEmbedding(entry.sourceEmbedding)) {
            error = "face-swap pack source embedding invalid";
            return false;
        }
        // v6 appends the FFHQ-aligned source frame file (or "-" when absent).
        std::string ffhqFile;
        if (version == 6 && !(in >> ffhqFile)) {
            error = "face-swap pack ffhq entry invalid";
            return false;
        }
        // Entry files must stay inside the pack directory.
        const auto inside = [&](const std::string& name) {
            return name.find('/') == std::string::npos && name.find('\\') == std::string::npos && name != "." && name != "..";
        };
        if (!inside(targetFile) || !inside(sourceFile) || (version == 6 && ffhqFile != "-" && !inside(ffhqFile))) {
            error = "face-swap pack entry file escapes the pack";
            return false;
        }
        if (!readFileBytes(directory / targetFile, entry.targetRgba) || entry.targetRgba.size() != cropBytes ||
            !readFileBytes(directory / sourceFile, entry.sourceRgba) || entry.sourceRgba.size() != cropBytes) {
            error = "face-swap pack crop missing or wrong size: " + targetFile;
            return false;
        }
        if (version == 6 && ffhqFile != "-") {
            if (!readFileBytes(directory / ffhqFile, entry.sourceFfhqRgba) || entry.sourceFfhqRgba.size() != size_t(256) * 256 * 4) {
                error = "face-swap pack ffhq crop missing or wrong size: " + ffhqFile;
                return false;
            }
            entry.hasSourceFfhq = true;
        }
        // Centre-ellipse mean of the (already colour-matched) source crop in
        // linear light; the runtime divides the live face mean by this.
        {
            double sum[3] = {}, count = 0;
            for (uint32_t yy = 0; yy < size; ++yy) {
                for (uint32_t xx = 0; xx < size; ++xx) {
                    const double ex = (double(xx) - size * 0.5) / (0.36 * size);
                    const double ey = (double(yy) - size * 0.5) / (0.38 * size);
                    if (ex * ex + ey * ey > 1.0) continue;
                    const uint8_t* px = entry.sourceRgba.data() + (size_t(yy) * size + xx) * 4;
                    for (int c = 0; c < 3; ++c) {
                        const double s = px[c] / 255.0;
                        sum[c] += s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
                    }
                    ++count;
                }
            }
            if (count > 0)
                for (int c = 0; c < 3; ++c) entry.sourceMeanLinear[size_t(c)] = float(sum[c] / count);
        }
        out.entries.push_back(std::move(entry));
    }
    if (out.entries.empty()) {
        error = "face-swap pack has no entries";
        return false;
    }
    return true;
}

} // namespace veyra::beauty
