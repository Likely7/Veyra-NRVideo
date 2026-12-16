// SPDX-License-Identifier: GPL-3.0-only
#include "../../src/ui/GameSubPaths.h"

#include <chrono>
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    namespace fs = std::filesystem;
    const auto root = fs::absolute(argv[1]) / ("paths-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    int checks = 0;
    const auto check = [&](bool ok) { ++checks; return ok; };
    const bool passed = [&] {
        const auto flat = root / "flat";
        if (!check(veyra::ui::gameSubRoot(flat) == flat / "GameSub")) return false;
        if (!check(veyra::ui::findGameSubHud(flat / "GameSub").empty() && !fs::exists(flat))) return false;
        const auto portable = root / "portable";
        const auto oldPlayer = portable / "versions" / "2.2.2";
        const auto newPlayer = portable / "versions" / "2.2.3-012345abcdef";
        fs::create_directories(oldPlayer);
        fs::create_directories(newPlayer);
        std::ofstream(portable / "portable-package.txt", std::ios::binary) << "VEYRA_PORTABLE_V1\nNVIDIA\n";
        if (!check(veyra::ui::gameSubRoot(oldPlayer) == portable / "GameSub")) return false;
        if (!check(veyra::ui::gameSubRoot(newPlayer) == portable / "GameSub")) return false;
        const auto ui = portable / "GameSub" / "ui";
        fs::create_directories(ui);
        std::ofstream(ui / "Hud.qml") << "import QtQuick\nItem {}\n";
        if (!check(veyra::ui::findGameSubHud(veyra::ui::gameSubRoot(oldPlayer)) == ui / "Hud.qml")) return false;
        if (!check(veyra::ui::findGameSubHud(veyra::ui::gameSubRoot(newPlayer)) == ui / "Hud.qml")) return false;
        const auto journal = ui.parent_path() / ".updates" / "transaction.json";
        fs::create_directories(journal.parent_path());
        std::ofstream(journal) << "{}";
        if (!check(veyra::ui::gameSubTransactionUnresolved(ui.parent_path())
                && veyra::ui::findGameSubHud(ui.parent_path()).empty())) return false;
        fs::remove(journal);
        if (!check(!veyra::ui::gameSubTransactionUnresolved(ui.parent_path())
                && veyra::ui::findGameSubHud(ui.parent_path()) == ui / "Hud.qml")) return false;
        const auto resourceWork = journal.parent_path() / "recognition-work";
        if (!check(!veyra::ui::gameSubRecognitionUnresolved(ui.parent_path()))) return false;
        fs::create_directory(resourceWork);
        if (!check(veyra::ui::gameSubRecognitionUnresolved(ui.parent_path())
                && veyra::ui::findGameSubHud(ui.parent_path()) == ui / "Hud.qml")) return false;
        fs::remove(resourceWork);
        std::ofstream(portable / "portable-package.txt", std::ios::trunc) << "invalid marker\n";
        if (!check(veyra::ui::gameSubRoot(oldPlayer) == oldPlayer / "GameSub")) return false;
        fs::create_directories(flat / "GameSub" / "ui" / "Hud.qml");
        return check(veyra::ui::findGameSubHud(flat / "GameSub").empty());
    }();
    std::error_code error;
    fs::remove_all(root, error);
    std::printf("GameSub add-on paths: %d checks, %s\n", checks, passed ? "passed" : "failed");
    return passed ? 0 : 1;
}
