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
    if (!(in >> magic >> version >> size >> defaultMatch >> count) || magic != "VEYRA_FACE_SWAP_PACK" || version != 1) {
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
        int hasEmbedding = 0;
        std::string targetFile, sourceFile;
        if (!(in >> entry.name >> entry.yaw >> entry.pitch >> hasEmbedding >> targetFile >> sourceFile) || (hasEmbedding != 0 && hasEmbedding != 1) ||
            entry.name.empty() ||
            !std::isfinite(entry.yaw) || !std::isfinite(entry.pitch) || targetFile.empty() || sourceFile.empty()) {
            error = "face-swap pack entry invalid";
            return false;
        }
        entry.hasEmbedding = hasEmbedding != 0;
        if (entry.hasEmbedding) {
            float norm = 0.0f;
            for (float& v : entry.embedding) {
                if (!(in >> v) || !std::isfinite(v)) {
                    error = "face-swap pack embedding invalid";
                    return false;
                }
                norm += v * v;
            }
            if (!(norm > 0.25f && norm < 4.0f)) {
                error = "face-swap pack embedding not normalized";
                return false;
            }
            const float scale = 1.0f / std::sqrt(norm);
            for (float& v : entry.embedding) v *= scale;
        }
        // Entry files must stay inside the pack directory.
        const auto inside = [&](const std::string& name) {
            return name.find('/') == std::string::npos && name.find('\\') == std::string::npos && name != "." && name != "..";
        };
        if (!inside(targetFile) || !inside(sourceFile)) {
            error = "face-swap pack entry file escapes the pack";
            return false;
        }
        if (!readFileBytes(directory / targetFile, entry.targetRgba) || entry.targetRgba.size() != cropBytes ||
            !readFileBytes(directory / sourceFile, entry.sourceRgba) || entry.sourceRgba.size() != cropBytes) {
            error = "face-swap pack crop missing or wrong size: " + targetFile;
            return false;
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
