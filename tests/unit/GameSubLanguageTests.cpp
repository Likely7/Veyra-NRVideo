// SPDX-License-Identifier: GPL-3.0-only
#include "../../src/ui/GameSubDatabase.h"

#include <chrono>
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    namespace fs = std::filesystem;
    using namespace veyra::ui;
    const auto root = fs::absolute(argv[1]) / ("languages-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto bundled = root / "version" / "GameSub";
    const auto user = root / "GameSub";
    const auto file = [](const fs::path& path, std::string_view data = {}) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << data;
    };
    int checked = 0, failed = 0;
    const auto check = [&](bool ok, std::string_view what) {
        ++checked;
        if (!ok) {
            ++failed;
            std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(what.size()), what.data());
        }
    };
    for (const auto valid : {"zh-Hans", "zh-Hant", "es-419", "ja", "pt-BR", "abc-DE-1990-abcd"})
        check(isValidGameSubLocale(valid), valid);
    for (const auto invalid : {"", "e", "abcd", "es-", "es-x", "es..", "../es", "es/419", "es\\419", "es_419",
                               "es\n", " es", "es-123456789", "es-ab-cd-ef-gh", "19", "es-\xc3\xa9\xc3\xa9"})
        check(!isValidGameSubLocale(invalid), invalid);

    check(scanGameSubLanguages(user, bundled).empty(), "missing roots yield no languages");
    file(bundled / "resources.json", R"({"version":1,"resources":[
        {"id":"radio","subtitles":{"default":"fallback.sqlite","zh-Hant":"trad.sqlite","FR":"fr.sqlite"}},
        {"id":"npc","enabled":false,"subtitles":{"de":"de.sqlite"}}]})");
    file(bundled / "languages" / "es-419" / "radio.sqlite");
    file(bundled / "languages" / "es-419" / "pack.json", R"({"native_name":"Bundled"})");
    file(user / "languages" / "ES-419" / "npc.sqlite");
    file(user / "languages" / "ES-419" / "pack.json", R"({"native_name":"  Espa\u00f1ol  latino  "})");
    file(user / "languages" / "ja" / "music.sqlite");
    file(user / "languages" / "ja" / "pack.json", "broken JSON");
    file(user / "languages" / "ko" / "pack.json", R"({"native_name":"No database"})");
    file(user / "languages" / "bad_tag" / "radio.sqlite");
    file(user / "languages" / "ru" / "preview.txt");
    file(user / "Radio_library_CHS.sqlite");

    const auto result = scanGameSubLanguages(user, bundled);
    std::vector<std::string> ids;
    for (const auto& info : result) ids.push_back(info.id);
    check(ids == std::vector<std::string>{"ES-419", "FR", "ja", "zh-Hans", "zh-Hant"},
          "stable ordering, case-insensitive de-duplication, and invalid entries excluded");
    if (result.size() == 5) {
        check(result[0].label == "Espa\xc3\xb1ol latino (ES-419)", "user pack label wins and keeps UTF-8");
        check(result[2].label == "ja", "malformed optional metadata falls back to locale ID");
        check(result[3].label != result[3].id && result[4].label != result[4].id, "built-in Chinese labels");
    }
    const auto bundledOnly = scanGameSubLanguages({}, bundled);
    check(!bundledOnly.empty() && bundledOnly[0].label == "Bundled (es-419)", "bundled pack is usable without a portable copy");

    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf("GameSub languages: %d checks, %d failed\n", checked, failed);
    return failed ? 1 : 0;
}
