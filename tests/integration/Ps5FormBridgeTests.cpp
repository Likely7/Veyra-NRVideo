// Reopening the PS5 dialog must not discard form edits the user has not saved
// by connecting. ps5Load() only reads the saved pairings, so this is safe to run
// on a machine that has some.
#include "../../src/ui/QmlPlayerBridge_p.h"
#include <QApplication>
#include <filesystem>
#include <iostream>
#include <system_error>

namespace veyra::ui {
struct Ps5FormBridgeTest {
    static int run(QmlPlayerBridge& bridge) {
        auto& state = *bridge.impl_;
        auto check = [](bool ok, const char* message) {
            std::cout << (ok ? "PASS " : "FAIL ") << message << '\n';
            return ok;
        };
        auto differ = [](const QVariant& v) { return v.toInt() == 7 ? 6 : 7; };

        bridge.ps5Load();
        const auto loaded = state.ps5Form;
        const int edited = differ(loaded["bitrate"]);
        bool ok = check(bridge.ps5Set("bitrate", edited) && bridge.ps5Set("host", "192.0.2.9"), "form edits are accepted");
        bridge.ps5Load();
        ok &= check(state.ps5Form["bitrate"].toInt() == edited && state.ps5Form["host"].toString() == "192.0.2.9",
                    "reopening the dialog keeps unsaved edits");
        // Another pairing was selected: the form takes that pairing's values.
        state.ps5FormProfile = L"another-pairing.dat";
        bridge.ps5Load();
        ok &= check(state.ps5Form == loaded, "a changed pairing reloads the form");
        // As after a new pairing was saved over the same file.
        bridge.ps5Set("bitrate", edited);
        state.ps5FormProfile.reset();
        bridge.ps5Load();
        ok &= check(state.ps5Form == loaded, "a newly saved pairing reloads the form");
        return ok ? 0 : 1;
    }
};
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().size() != 2) return 2;
    const std::filesystem::path profile(app.arguments().at(1).toStdWString());
    std::error_code error;
    if (!profile.is_absolute() || !std::filesystem::create_directory(profile, error)) return 2;
    auto engine = std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*engine, profile);
    return veyra::ui::Ps5FormBridgeTest::run(bridge);
}
