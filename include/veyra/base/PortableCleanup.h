#pragma once

#include "veyra/base/PortableFiles.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace veyra::portable {

struct ManifestAllowlist {
    std::string version;
    std::string gpuPackage;
    std::unordered_set<std::wstring> allowedRelPaths; // lowercased, '/' separated
    std::optional<uint64_t> playerSize;
};

struct ResidueCleanupReport {
    bool ran = false;
    bool migratedRollbackGameSub = false;
    size_t removedAppFiles = 0;
    size_t removedAppDirs = 0;
    size_t removedStaleVersions = 0;
    bool removedRootD3dCompiler = false;
    size_t failedRemovals = 0;
    std::vector<std::string> sampleRemoved;
};

namespace detail {

inline std::wstring utf8ToLowerWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                      static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                            static_cast<int>(utf8.size()), out.data(), n) != n)
        return {};
    for (wchar_t& ch : out) {
        if (ch == L'\\') ch = L'/';
    }
    CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
    return out;
}

inline std::wstring toLowerForwardWide(std::wstring s) {
    for (wchar_t& ch : s) {
        if (ch == L'\\') ch = L'/';
    }
    if (!s.empty()) CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

inline std::string wideToUtf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// Minimal strict JSON scanner for package-manifest.json (zero external dependencies in Launcher.exe).
struct JsonCursor {
    std::string_view text;
    size_t pos = 0;

    void skipWs() {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
            ++pos;
    }

    bool consume(char c) {
        skipWs();
        if (pos < text.size() && text[pos] == c) {
            ++pos;
            return true;
        }
        return false;
    }

    bool peek(char c) {
        skipWs();
        return pos < text.size() && text[pos] == c;
    }

    bool parseString(std::string& out) {
        skipWs();
        if (pos >= text.size() || text[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < text.size()) {
            const char c = text[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos >= text.size()) return false;
            const char esc = text[pos++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (pos + 4 > text.size()) return false;
                uint32_t cp = 0;
                for (int i = 0; i < 4; ++i) {
                    const char h = text[pos++];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= uint32_t(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= uint32_t(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= uint32_t(h - 'A' + 10);
                    else return false;
                }
                // Handle UTF-16 surrogate pairs if present.
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size()
                    && text[pos] == '\\' && text[pos + 1] == 'u') {
                    uint32_t low = 0;
                    bool ok = true;
                    for (int i = 0; i < 4; ++i) {
                        const char h = text[pos + 2 + i];
                        low <<= 4;
                        if (h >= '0' && h <= '9') low |= uint32_t(h - '0');
                        else if (h >= 'a' && h <= 'f') low |= uint32_t(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') low |= uint32_t(h - 'A' + 10);
                        else ok = false;
                    }
                    if (ok && low >= 0xDC00 && low <= 0xDFFF) {
                        pos += 6;
                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                    }
                }
                if (cp < 0x80u) {
                    out.push_back(static_cast<char>(cp));
                } else if (cp < 0x800u) {
                    out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else if (cp < 0x10000u) {
                    out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else {
                    out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                    out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parseUint64(uint64_t& out) {
        skipWs();
        if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) return false;
        uint64_t v = 0;
        while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
            const uint64_t d = static_cast<uint64_t>(text[pos++] - '0');
            if (v > (UINT64_MAX - d) / 10) return false;
            v = v * 10 + d;
        }
        out = v;
        return true;
    }

    bool skipValue(int depth = 0) {
        if (depth > 32) return false;
        skipWs();
        if (pos >= text.size()) return false;
        const char c = text[pos];
        if (c == '"') {
            std::string dummy;
            return parseString(dummy);
        }
        if (c == '{') {
            ++pos;
            if (consume('}')) return true;
            for (;;) {
                std::string k;
                if (!parseString(k) || !consume(':') || !skipValue(depth + 1)) return false;
                if (consume('}')) return true;
                if (!consume(',')) return false;
            }
        }
        if (c == '[') {
            ++pos;
            if (consume(']')) return true;
            for (;;) {
                if (!skipValue(depth + 1)) return false;
                if (consume(']')) return true;
                if (!consume(',')) return false;
            }
        }
        if (text.substr(pos).starts_with("true")) { pos += 4; return true; }
        if (text.substr(pos).starts_with("false")) { pos += 5; return true; }
        if (text.substr(pos).starts_with("null")) { pos += 4; return true; }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            if (c == '-') ++pos;
            if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) return false;
            while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) ++pos;
            if (pos < text.size() && text[pos] == '.') {
                ++pos;
                if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) return false;
                while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) ++pos;
            }
            if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
                ++pos;
                if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
                if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) return false;
                while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) ++pos;
            }
            return true;
        }
        return false;
    }
};

inline bool isProtectedAppSubtree(std::wstring_view relLower) {
    return relLower == L"runtime_local" || relLower.starts_with(L"runtime_local/")
        || relLower == L"logs" || relLower.starts_with(L"logs/")
        || relLower == L"gamesub" || relLower.starts_with(L"gamesub/");
}

inline void appendCleanupLog(const std::filesystem::path& root, const ResidueCleanupReport& r) {
    if (!r.migratedRollbackGameSub && r.removedAppFiles == 0 && r.removedAppDirs == 0
        && r.removedStaleVersions == 0 && !r.removedRootD3dCompiler && r.failedRemovals == 0)
        return;
    std::error_code ec;
    const auto logsDir = root / L"logs";
    std::filesystem::create_directories(logsDir, ec);
    if (ec) return;
    SYSTEMTIME st{};
    GetSystemTime(&st);
    std::ofstream out(logsDir / L"launcher-cleanup.log", std::ios::binary | std::ios::app);
    if (!out) return;
    out << std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z "
                       "ran={} migratedRollbackGameSub={} removedAppFiles={} removedAppDirs={} "
                       "removedStaleVersions={} removedRootD3dCompiler={} failed={}",
                       st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                       r.ran ? 1 : 0, r.migratedRollbackGameSub ? 1 : 0,
                       r.removedAppFiles, r.removedAppDirs, r.removedStaleVersions,
                       r.removedRootD3dCompiler ? 1 : 0, r.failedRemovals);
    if (!r.sampleRemoved.empty()) {
        out << " samples=[";
        for (size_t i = 0; i < r.sampleRemoved.size(); ++i) {
            if (i) out << ", ";
            out << r.sampleRemoved[i];
        }
        out << "]";
    }
    out << "\n";
}

} // namespace detail

inline std::optional<ManifestAllowlist> parsePackageManifestAllowlist(const std::filesystem::path& manifestPath,
                                                                      size_t minFileCount = 50) {
    if (!plainPath(manifestPath, false)) return {};
    constexpr size_t kMaxBytes = 16 * 1024 * 1024;
    const std::string raw = readSmallFile(manifestPath, kMaxBytes);
    if (raw.empty()) return {};

    std::string_view view(raw);
    if (view.size() >= 3 && static_cast<unsigned char>(view[0]) == 0xEF
        && static_cast<unsigned char>(view[1]) == 0xBB
        && static_cast<unsigned char>(view[2]) == 0xBF) {
        view.remove_prefix(3);
    }

    detail::JsonCursor cur{view, 0};
    if (!cur.consume('{')) return {};

    ManifestAllowlist result;
    bool sawFiles = false;
    if (!cur.peek('}')) {
        for (;;) {
            std::string key;
            if (!cur.parseString(key) || !cur.consume(':')) return {};
            if (key == "version") {
                if (!cur.parseString(result.version)) return {};
            } else if (key == "gpuPackage") {
                if (!cur.parseString(result.gpuPackage)) return {};
            } else if (key == "files") {
                if (!cur.consume('[')) return {};
                sawFiles = true;
                if (!cur.peek(']')) {
                    for (;;) {
                        if (!cur.consume('{')) return {};
                        std::string relPath;
                        std::optional<uint64_t> fileSize;
                        if (!cur.peek('}')) {
                            for (;;) {
                                std::string fk;
                                if (!cur.parseString(fk) || !cur.consume(':')) return {};
                                if (fk == "path") {
                                    if (!cur.parseString(relPath)) return {};
                                } else if (fk == "size") {
                                    uint64_t sz = 0;
                                    if (!cur.parseUint64(sz)) return {};
                                    fileSize = sz;
                                } else {
                                    if (!cur.skipValue()) return {};
                                }
                                if (cur.consume('}')) break;
                                if (!cur.consume(',')) return {};
                            }
                        } else {
                            cur.consume('}');
                        }
                        if (!relPath.empty()) {
                            std::wstring lower = detail::utf8ToLowerWide(relPath);
                            if (lower.empty()) return {};
                            if (lower == L"veyra_qml_ui.exe" && fileSize) result.playerSize = *fileSize;
                            result.allowedRelPaths.insert(std::move(lower));
                        }
                        if (cur.consume(']')) break;
                        if (!cur.consume(',')) return {};
                    }
                } else {
                    cur.consume(']');
                }
            } else {
                if (!cur.skipValue()) return {};
            }
            if (cur.consume('}')) break;
            if (!cur.consume(',')) return {};
        }
    } else {
        cur.consume('}');
    }
    cur.skipWs();
    if (cur.pos != cur.text.size()) return {};
    if (!sawFiles || result.version.empty() || result.gpuPackage.empty()) return {};
    if (result.allowedRelPaths.size() < minFileCount || !result.playerSize) return {};
    return result;
}

// Preserves a user's GameSub directory when an older 2.2.4 install (which bundled GameSub
// under app\GameSub) updates in-app to a Standard 2.2.5+ package (which swaps app -> rollback).
inline bool migrateRollbackGameSub(const std::filesystem::path& root) {
    const auto persistent = root / L"GameSub";
    const auto bundled = root / activeFolder / L"GameSub";
    const auto rollbackGs = root / rollbackFolder / L"GameSub";
    std::error_code ec;
    if (std::filesystem::exists(persistent, ec) || ec) return false;
    if (std::filesystem::exists(bundled, ec) || ec) return false;
    if (!plainPath(rollbackGs, true)) return false;
    return MoveFileExW(rollbackGs.c_str(), persistent.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
}

// Cleans stale GameSub Python/Numba bytecode caches when resources are about to be prepared.
inline size_t cleanGameSubPyCaches(const std::filesystem::path& gameSubRoot) {
    if (!plainPath(gameSubRoot, true)) return 0;
    const auto appDir = gameSubRoot / L"app" / L"gamesub";
    if (!plainPath(appDir, true)) return 0;
    std::vector<std::filesystem::path> pycaches;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(
             appDir, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        const auto p = it->path();
        if (!plainPath(p, true)) {
            if (it->is_symlink(ec)) it.disable_recursion_pending();
            continue;
        }
        const auto name = detail::toLowerForwardWide(p.filename().wstring());
        if (name == L"__pycache__") {
            pycaches.push_back(p);
            it.disable_recursion_pending();
        }
    }
    size_t removed = 0;
    for (const auto& dir : pycaches) {
        if (removeDirectoryTree(dir)) ++removed;
    }
    return removed;
}

// Safely removes overwrite-install residue inside <root>\app\ using app\package-manifest.json
// as an exact allowlist, plus stale Layout v1 versions\ directories and root d3dcompiler_47.dll.
// Never touches runtime_local\, logs\, GameSub\, rollback\, or non-manifest dev folders.
inline ResidueCleanupReport cleanOverwriteResidue(const std::filesystem::path& root,
                                                  const std::filesystem::path& activeDir,
                                                  const InstalledVersions& state,
                                                  size_t minManifestFiles = 50) {
    ResidueCleanupReport report;
    report.migratedRollbackGameSub = migrateRollbackGameSub(root);

    const auto stableDir = root / activeFolder;
    if (activeDir != stableDir || !plainPath(stableDir, true)) {
        detail::appendCleanupLog(root, report);
        return report;
    }

    const auto flavor = packageFlavor(root);
    const auto manifestPath = stableDir / L"package-manifest.json";
    const auto manifest = parsePackageManifestAllowlist(manifestPath, minManifestFiles);
    if (!manifest) {
        detail::appendCleanupLog(root, report);
        return report;
    }

    // Strict ownership guards: manifest must match flavor, current version, AND exact player EXE size.
    if (manifest->gpuPackage != flavor) {
        detail::appendCleanupLog(root, report);
        return report;
    }
    if (versionFromDirectory(state.current) != manifest->version) {
        detail::appendCleanupLog(root, report);
        return report;
    }
    std::error_code ec;
    const auto playerPath = stableDir / playerName;
    if (!plainPath(playerPath, false)) {
        detail::appendCleanupLog(root, report);
        return report;
    }
    const auto actualPlayerSize = std::filesystem::file_size(playerPath, ec);
    if (ec || actualPlayerSize != *manifest->playerSize) {
        detail::appendCleanupLog(root, report);
        return report;
    }

    report.ran = true;

    // Walk <root>\app\ without following reparse points; collect extraneous regular files and subdirs.
    std::vector<std::filesystem::path> extraFiles;
    std::vector<std::filesystem::path> allDirs;
    ec.clear();
    for (auto it = std::filesystem::recursive_directory_iterator(
             stableDir, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        const auto full = it->path();
        const DWORD attrs = GetFileAttributesW(full.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) continue;
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) it.disable_recursion_pending();
            continue;
        }
        std::error_code relEc;
        const auto rel = std::filesystem::relative(full, stableDir, relEc);
        if (relEc) continue;
        const std::wstring relLower = detail::toLowerForwardWide(rel.wstring());
        if (detail::isProtectedAppSubtree(relLower)) {
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) it.disable_recursion_pending();
            continue;
        }
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            allDirs.push_back(full);
            continue;
        }
        if (relLower == L"package-manifest.json" || relLower == L"veyra_update_worker.exe") continue;
        if (manifest->allowedRelPaths.contains(relLower)) continue;
        extraFiles.push_back(full);
    }

    for (const auto& file : extraFiles) {
        const auto ext = extendedPath(file);
        SetFileAttributesW(ext.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(ext.c_str())) {
            ++report.removedAppFiles;
            if (report.sampleRemoved.size() < 12) {
                std::error_code relEc;
                const auto rel = std::filesystem::relative(file, stableDir, relEc);
                report.sampleRemoved.push_back(detail::wideToUtf8(relEc ? file.filename().wstring() : rel.wstring()));
            }
        } else {
            ++report.failedRemovals;
        }
    }

    // Prune now-empty leftover subdirectories bottom-up (deepest paths first).
    std::sort(allDirs.begin(), allDirs.end(), [](const auto& a, const auto& b) {
        return a.native().size() > b.native().size();
    });
    for (const auto& dir : allDirs) {
        std::error_code emptyEc;
        if (std::filesystem::is_empty(extendedPath(dir), emptyEc) && !emptyEc) {
            if (RemoveDirectoryW(extendedPath(dir).c_str())) {
                ++report.removedAppDirs;
            }
        }
    }

    // Remove stale Layout v1 versions\* dirs when app\ is active and no prepared update is staged.
    const bool hasPreparedUpdate = plainPath(root / updateFolder / preparedState, false);
    const auto versionsDir = root / versionsFolder;
    if (!hasPreparedUpdate && plainPath(versionsDir, true)) {
        const bool hasRollback = plainPath(root / rollbackFolder, true);
        std::error_code verEc;
        for (const auto& entry : std::filesystem::directory_iterator(versionsDir, verEc)) {
            if (verEc) break;
            if (!plainPath(entry.path(), true)) continue;
            const std::string name = entry.path().filename().string();
            // Keep state.previous in versions\ only if rollback\ doesn't exist yet (2.2.3 -> 2.2.5 edge).
            if (!hasRollback && !state.previous.empty() && name == state.previous) continue;
            if (removeDirectoryTree(entry.path())) {
                ++report.removedStaleVersions;
                if (report.sampleRemoved.size() < 12) report.sampleRemoved.push_back("versions/" + name);
            } else {
                ++report.failedRemovals;
            }
        }
        std::error_code emptyEc;
        if (std::filesystem::is_empty(extendedPath(versionsDir), emptyEc) && !emptyEc) {
            RemoveDirectoryW(extendedPath(versionsDir).c_str());
        }
    }

    // Remove known toxic leftover root d3dcompiler_47.dll (2.1.9 overwrite onto 2.2.5).
    const auto rootD3d = root / L"d3dcompiler_47.dll";
    if (plainPath(rootD3d, false)) {
        SetFileAttributesW(rootD3d.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(rootD3d.c_str())) {
            report.removedRootD3dCompiler = true;
            if (report.sampleRemoved.size() < 12) report.sampleRemoved.push_back("d3dcompiler_47.dll");
        } else {
            ++report.failedRemovals;
        }
    }

    detail::appendCleanupLog(root, report);
    return report;
}

} // namespace veyra::portable
