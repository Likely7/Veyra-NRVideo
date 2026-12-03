#include "veyra/beauty/BeautyFaceIdStore.h"

#include "veyra/RuntimePaths.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <mutex>
#include <sstream>

namespace veyra::beauty {
namespace {

std::mutex gStoreMutex;
std::atomic<uint64_t> gRevision{1};
bool gLoaded = false;
FaceIdReferenceConfig gCached{};

std::filesystem::path storePath() {
    return runtime::userDataDirectory() / L"beauty-faceid.json";
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(size_t(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(size_t(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), needed);
    return out;
}

std::string escapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(char(c));
    }
    return out;
}

std::string extractJsonString(const std::string& json, const std::string& key) {
    const std::string pattern = "\"" + key + "\"";
    const size_t keyPos = json.find(pattern);
    if (keyPos == std::string::npos) return {};
    const size_t colon = json.find(':', keyPos + pattern.size());
    if (colon == std::string::npos) return {};
    const size_t openQuote = json.find('"', colon + 1);
    if (openQuote == std::string::npos) return {};
    std::string val;
    for (size_t i = openQuote + 1; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '\\' && i + 1 < json.size()) {
            const char next = json[++i];
            if (next == 'n') val.push_back('\n');
            else if (next == 'r') val.push_back('\r');
            else if (next == 't') val.push_back('\t');
            else val.push_back(next);
            continue;
        }
        if (c == '"') return val;
        val.push_back(c);
    }
    return {};
}

bool isImageExtension(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    for (auto& ch : ext) ch = wchar_t(towlower(ch));
    return ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".webp" || ext == L".bmp";
}

} // namespace

FaceIdReferenceConfig BeautyFaceIdStore::load() {
    std::lock_guard lock(gStoreMutex);
    if (gLoaded) return gCached;
    FaceIdReferenceConfig cfg;
    std::error_code ec;
    const auto path = storePath();
    if (std::filesystem::is_regular_file(path, ec)) {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            std::ostringstream ss;
            ss << in.rdbuf();
            const std::string text = ss.str();
            const std::string pos = extractJsonString(text, "positiveDir");
            const std::string exc = extractJsonString(text, "excludeDir");
            const std::string swapSrc = extractJsonString(text, "swapSourceImage");
            if (!pos.empty()) cfg.positiveDir = std::filesystem::path(utf8ToWide(pos));
            if (!exc.empty()) cfg.excludeDir = std::filesystem::path(utf8ToWide(exc));
            if (!swapSrc.empty()) cfg.swapSourceImage = std::filesystem::path(utf8ToWide(swapSrc));
        }
    }
    gCached = cfg;
    gLoaded = true;
    return gCached;
}

bool BeautyFaceIdStore::save(const FaceIdReferenceConfig& config) {
    const auto path = storePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    const auto temp = path.wstring() + L".new";
    {
        std::ofstream out(std::filesystem::path(temp), std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "{\n"
            << "  \"positiveDir\": \"" << escapeJson(wideToUtf8(config.positiveDir.wstring())) << "\",\n"
            << "  \"excludeDir\": \"" << escapeJson(wideToUtf8(config.excludeDir.wstring())) << "\",\n"
            << "  \"swapSourceImage\": \"" << escapeJson(wideToUtf8(config.swapSourceImage.wstring())) << "\"\n"
            << "}\n";
        if (!out.good()) return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(std::filesystem::path(temp), ec);
        return false;
    }
    return true;
}

void BeautyFaceIdStore::setConfig(const FaceIdReferenceConfig& config) {
    {
        std::lock_guard lock(gStoreMutex);
        gCached = config;
        gLoaded = true;
    }
    save(config);
    gRevision.fetch_add(1, std::memory_order_release);
}

void BeautyFaceIdStore::bumpRevision() {
    gRevision.fetch_add(1, std::memory_order_release);
}

uint64_t BeautyFaceIdStore::revision() {
    return gRevision.load(std::memory_order_acquire);
}

std::vector<std::filesystem::path> BeautyFaceIdStore::listImages(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> out;
    if (folder.empty()) return out;
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) return out;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        if (entry.is_regular_file(ec) && isImageExtension(entry.path())) {
            out.push_back(entry.path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::filesystem::path BeautyFaceIdStore::effectiveExcludeDir(const FaceIdReferenceConfig& config) {
    if (!config.excludeDir.empty()) return config.excludeDir;
    if (config.positiveDir.empty()) return {};
    const auto candidate = config.positiveDir / L"exclude_refs";
    std::error_code ec;
    if (std::filesystem::is_directory(candidate, ec)) return candidate;
    return {};
}

} // namespace veyra::beauty
