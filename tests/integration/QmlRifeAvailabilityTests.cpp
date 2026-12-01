#include "../../src/ui/QmlPlayerBridge_p.h"

#include <QApplication>
#include <QDir>
#include <QSignalSpy>
#include <filesystem>
#include <iostream>
#include <memory>

namespace veyra::ui {
struct RifeAvailabilityBridgeTest {
    static int run(QmlPlayerBridge& bridge) {
        const auto rife = QStringLiteral("rife");
        const auto capability = [&] { return bridge.effectCapabilities().value(rife).toMap(); };
        const auto baseline = capability();
        const auto check = [](bool ok, const char* label) {
            std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
            return ok;
        };
        auto& state = *bridge.impl_;
        state.snapshot.running = true;
        state.displayHdr = 1;
        bool ok = check(capability() == baseline, "SDR file remains eligible on an HDR display");

        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        QSignalSpy capabilityUpdates(&bridge, &QmlPlayerBridge::effectCapabilitiesChanged);
        const auto rejected = [&notices](const QString& reason) {
            if (notices.isEmpty()) return false;
            return notices.takeLast().at(0).toString() == reason;
        };
        state.snapshot.sourceHdr = true;
        emit bridge.mediaStateChanged();
        const auto blocked = capability();
        const auto reason = blocked.value("reason").toString();
        ok &= check(blocked.value("hdrBlocked").toBool() && !blocked.value("available").toBool() &&
                    !blocked.value("downloadable").toBool() && reason.contains(QStringLiteral("SDR")) &&
                    capabilityUpdates.size() == 1,
                    "HDR file disables RIFE selection and download with a reason");
        const auto previous = bridge.fgBackendName();
        bridge.setFgBackendName(rife);
        ok &= check(bridge.fgBackendName() == previous && rejected(reason), "provider dropdown preserves the previous backend");
        ok &= check(bridge.addEffect(QStringLiteral("rife-fg")) < 0 && rejected(reason),
                    "adding a RIFE node cannot start a download on HDR output");
        bridge.downloadRife();
        ok &= check(!state.rifeInstaller && rejected(reason), "component action does not create a download on HDR output");

        state.snapshot.capture = true;
        ok &= check(capability() == blocked, "HDR capture uses the same restriction");
        state.options.settings.forceSdrPreview = true;
        emit bridge.settingsChanged();
        ok &= check(capability() == baseline && capabilityUpdates.size() == 2, "forcing SDR preview restores RIFE eligibility");

        state.options.settings.forceSdrPreview = false;
        state.displayHdr = 0;
        ok &= check(capability() == baseline, "HDR input to an SDR display stays eligible");
        state.displayHdr = 1;
        state.snapshot.sourceHdr = false;
        state.options.settings.videoHdr.enabled = true;
        ok &= check(capability() == blocked, "RTX Video HDR output also blocks RIFE");

        state.snapshot.sourceHdr = true;
        auto pending = bridge.settings();
        pending.frameGenerationBackend = engine::FrameGenerationBackend::Rife;
        pending.videoHdr.enabled = false;
        pending.multiplier = 1;
        state.facade.setPending(pending);
        state.options.settings = pending;
        auto* fg = state.chain.firstOf(engine::EffectType::FrameGeneration);
        if (!fg) {
            fg = &state.chain.nodes[state.chain.nodeCount++];
            *fg = {};
            fg->type = engine::EffectType::FrameGeneration;
        }
        fg->enabled = false;
        state.chain.fgMultiplier = 2;
        bridge.setFgEnabled(true);
        ok &= check(!bridge.fgEnabled() && rejected(reason), "existing RIFE switch stays off when HDR is active");
        bridge.setFgMultiplier(2);
        ok &= check(!bridge.fgEnabled() && rejected(reason), "multiplier selection cannot re-enable RIFE in HDR");
        return ok ? 0 : 1;
    }
};
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().size() != 2) return 2;
    const auto profile = app.arguments().at(1);
    if (!QDir::isAbsolutePath(profile) || QDir(profile).exists() || !QDir().mkpath(profile)) return 2;

    auto engine = std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*engine, std::filesystem::path(profile.toStdWString()));
    return veyra::ui::RifeAvailabilityBridgeTest::run(bridge);
}
