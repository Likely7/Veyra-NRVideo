#include "../../src/ui/QmlPlayerBridge_p.h"
#include <QApplication>
#include <QThread>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <system_error>

namespace veyra::ui {
struct CaptureQueryBridgeTest {
    static int run(QmlPlayerBridge& bridge) {
        auto& state = *bridge.impl_;
        int updates = 0;
        int warnings = 0;
        const auto captureChange = QObject::connect(&bridge, &QmlPlayerBridge::captureChanged,
                                                    &bridge, [&] { ++updates; });
        const auto captureNotice = QObject::connect(&bridge, &QmlPlayerBridge::notice, &bridge,
                                                    [&](const QString&, bool warning) { if (warning) ++warnings; });
        auto check = [](bool ok, const char* message) {
            std::cout << (ok ? "PASS " : "FAIL ") << message << '\n';
            return ok;
        };

        std::promise<QmlPlayerBridge::Impl::CaptureQuery> driver;
        state.captureQuery = driver.get_future();
        state.captureBusy = true;
        state.captureQueryKind = 2;
        state.captureQueryStarted = std::chrono::steady_clock::now();
        bridge.tickCapture();
        bool ok = check(bridge.captureQueryBusy() && !bridge.captureQueryTimedOut() && updates == 0,
                        "ordinary pending driver calls continue quietly");

        state.captureQueryStarted -= std::chrono::seconds(13);
        bridge.tickCapture();
        bridge.tickCapture();
        ok &= check(bridge.captureQueryBusy() && bridge.captureQueryTimedOut() && updates == 1 &&
                    !bridge.captureStatus().isEmpty(), "a stuck driver publishes one terminal wait status");
        ok &= check(!bridge.startCaptureSession() && warnings == 1, "connect reports the driver timeout");

        QmlPlayerBridge::Impl::CaptureQuery late;
        late.kind = 2;
        driver.set_value(std::move(late));
        bridge.tickCapture();
        ok &= check(!bridge.captureQueryBusy() && !bridge.captureQueryTimedOut() && updates == 2 &&
                    warnings == 1, "late resume reply clears the wait without starting a session");
        QObject::disconnect(captureChange);
        QObject::disconnect(captureNotice);
        const auto fault = runCaptureProbe(QCoreApplication::applicationFilePath(), 0, {});
        ok &= check(uint32_t(fault.info.code) == 0xc0000005u && fault.formats.empty() && fault.exitCode == int(0xc0000005u),
                    "a driver access violation ends only the probe process");

        // #695/#721/#725: noisy DirectShow DLL stdout + 800 capture formats (>100 KB) must
        // transfer cleanly via --out temp file without pipe deadlock or header corruption.
        const auto large = runCaptureProbe(QCoreApplication::applicationFilePath(), 1, L"noisy-large");
        ok &= check(large.info.code == S_OK && large.exitCode == 0 && large.formats.size() == 800 &&
                    large.video.size() == 2 && large.formats.back().key == L"fmt-799",
                    "noisy stdout and 800 capture formats transfer cleanly over temp-file IPC");

        using Reply = QmlPlayerBridge::Impl::CaptureQuery;
        const source::CaptureFormat nv{.index=2, .width=3840, .height=2160, .fps=60,
            .label=L"4K60 NV12", .key=L"nv12-4k", .pixel=L"NV12"};
        const source::CaptureFormat pq{.index=1, .width=3840, .height=2160, .fps=60,
            .label=L"4K60 P010", .key=L"p010-4k", .pixel=L"P010"};
        const source::CaptureDevice audio{L"Mic", L"audio-A", false, false};
        const source::CaptureDevice other{L"Mic", L"audio-B", false, true};
        state.captureVideo = {{L"Device", L"video-A"}, {L"Device", L"video-B"}};
        state.captureAudio = {audio, other};
        const auto choose = [&](int index, const source::CaptureFormat& f, unsigned color) {
            state.captureDevice = state.captureVideo[index].path;
            state.captureFormatList = {f};
            state.captureResolutionChoice = source::captureResolutionId(f);
            state.captureRateChoice = source::captureFrameRateGroupId(f);
            state.captureFormatKey = f.key;
            state.captureColor = color;
            state.captureFps = 60.0;
            state.captureAudioChoice = index;
            state.captureAudioChannels = index ? 0 : 6;
        };
        choose(0, nv, 3); // Switch, SDR Rec.709
        bridge.setCaptureForceSdr(true);
        ok &= check(!bridge.saveCaptureProfile("  ") && bridge.saveCaptureProfile(" Switch ") &&
                    bridge.saveCaptureProfile("Switch"), "same trimmed name updates one profile");
        choose(1, pq, 1); // PS5, HDR10 PQ
        bridge.setCaptureForceSdr(false);
        ok &= check(bridge.saveCaptureProfile("PS5"), "save a second card with P010 and a different endpoint");
        state.prefs.clear();
        state.loadPrefs();
        ok &= check(bridge.captureProfiles().size() == 2, "both profiles reload from disk");
        const auto reply = [&](QString name, Reply q) {
            std::promise<Reply> next;
            state.captureQuery = next.get_future();
            state.captureBusy = true;
            state.captureQueryKind = 5;
            state.loadingCaptureProfile = name;
            q.kind = 5;
            next.set_value(std::move(q));
            bridge.tickCapture();
        };
        Reply q;
        q.device = L"video-A";
        q.video = {state.captureVideo[1], state.captureVideo[0]};
        q.audio = {other, audio};
        q.formats.assign(651, pq);
        q.formats.push_back(nv);
        reply("Switch", q);
        ok &= check(state.captureDevice == L"video-A" && state.captureFormatKey == nv.key &&
                    state.captureAudioChoice == 1 && state.captureColor == 3 && bridge.captureForceSdr() &&
                    state.captureFps == 60 &&
                    state.captureAudioChannels == 6, "reordered duplicate names and 652 modes resolve by saved keys");
        q.device = L"video-B";
        q.audio = {audio};
        reply("PS5", q);
        ok &= check(state.captureDevice == L"video-A" && state.captureFormatKey == nv.key,
                    "missing audio does not silently select another device");
        q.audio = {other, audio};
        q.formats = {nv};
        reply("PS5", q);
        ok &= check(state.captureDevice == L"video-A" && state.captureColor == 3 && bridge.captureForceSdr(),
                    "missing P010 mode leaves previous selection intact");
        q.formats = {pq};
        reply("PS5", q);
        ok &= check(state.captureDevice == L"video-B" && state.captureFormatKey == pq.key &&
                    state.captureAudioChoice == 0 && state.captureColor == 1 && !bridge.captureForceSdr(),
                    "second profile restores P010, HDR10 PQ and matching audio");
        ok &= check(bridge.removeCaptureProfile("PS5") && !bridge.loadCaptureProfile("PS5") &&
                    bridge.captureProfiles().size() == 1, "removing a profile preserves the other");
        if (qEnvironmentVariableIsSet("VEYRA_TEST_CAPTURE_PROFILE_REAL")) {
            const auto wait = [&] {
                for (int i = 0; i < 3000 && bridge.captureQueryBusy(); ++i) {
                    bridge.tickCapture();
                    QThread::msleep(5);
                }
                return !bridge.captureQueryBusy();
            };
            bridge.refreshCaptureDevices();
            if (!wait() || state.captureVideo.empty()) return 2;
            bridge.setCaptureDeviceId(QString::fromStdWString(state.captureVideo.front().path));
            if (!wait()) return 2;
            const auto it = std::ranges::find_if(state.captureFormatList, [](const auto& f) {
                return f.supported && f.pixel == L"NV12" && f.width == 2560 && f.height == 1440 && f.fps >= 59;
            });
            std::cout << "real formats=" << state.captureFormatList.size() << '\n';
            if (it == state.captureFormatList.end()) return 2;
            const auto device = state.captureDevice;
            const auto key = it->key;
            state.captureAudioChoice = source::kCaptureAudioDisabled;
            state.captureAudioMissing = false;
            bridge.setCaptureFormatKey(QString::fromStdWString(key));
            ok &= check(bridge.saveCaptureProfile("Real"), "save real 1440p60 NV12");
            for (int i = 0; i < 10 && ok; ++i) {
                state.captureFormatKey.clear();
                state.loadPrefs();
                ok &= check(bridge.loadCaptureProfile("Real") && wait() && state.captureDevice == device &&
                            state.captureFormatKey == key, "reload real profile using fresh device enumeration");
            }
        }
        return ok ? 0 : 1;
    }
};
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--capture-query-worker")) {
        if (argc == 8 && !std::strcmp(argv[3], "noisy-large") && !std::strcmp(argv[6], "--out")) {
            // Simulate a noisy DirectShow driver writing > 32 KB to stdout/stderr
            // alongside an 800-format (> 100 KB) capture query payload.
            const std::string noise(4096, 'X');
            for (int n = 0; n < 10; ++n) {
                std::fwrite(noise.data(), 1, noise.size(), stdout);
                std::fwrite(noise.data(), 1, noise.size(), stderr);
            }
            std::fflush(stdout);
            std::fflush(stderr);
            veyra::ui::CaptureProbeResult r;
            r.info.code = S_OK;
            r.info.stage = L"noisy-large-ok";
            r.video = {{L"Card A", L"dev-a"}, {L"Card B", L"dev-b"}};
            r.formats.reserve(800);
            for (int idx = 0; idx < 800; ++idx) {
                veyra::source::CaptureFormat f;
                f.index = idx;
                f.width = 3840;
                f.height = 2160;
                f.fps = 60.0;
                f.label = L"4K60 NV12 format entry " + std::to_wstring(idx);
                f.key = L"fmt-" + std::to_wstring(idx);
                f.pixel = L"NV12";
                f.supported = true;
                r.formats.push_back(std::move(f));
            }
            return veyra::ui::writeCaptureProbeFile(QString::fromLocal8Bit(argv[7]), r) ? 0 : 5;
        }
        ExitProcess(0xc0000005u);
    }
    QApplication app(argc, argv);
    if (app.arguments().size() != 2) return 2;
    const std::filesystem::path profile(app.arguments().at(1).toStdWString());
    std::error_code error;
    if (!profile.is_absolute() || !std::filesystem::create_directory(profile, error)) return 2;
    auto engine = std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*engine, profile);
    return veyra::ui::CaptureQueryBridgeTest::run(bridge);
}
