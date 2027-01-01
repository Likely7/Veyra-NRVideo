// Enhancement hotkeys: bridge actions with a real EngineController
// (no source open), shortcut persistence across a restart, and the production
// Main.qml shell: key routing, text-field focus, fullscreen lock and rebinding.
// usage: veyra_enhancement_hotkey_tests <absolute scratch dir that does not exist>
#include "../../src/ui/QmlPlayerBridge_p.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>

namespace {
int assertions = 0, failures = 0, skips = 0;
QStringList warnings;
void messages(QtMsgType type, const QMessageLogContext&, const QString& message) {
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) warnings << message;
    std::fprintf(stderr, "%s\n", message.toUtf8().constData());
}
void check(bool ok, const char* label) {
    ++assertions;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++failures;
}
void skip(const char* label) { ++skips; std::printf("SKIP %s\n", label); }
const QStringList kIds{"presetNext", "presetPrev", "fgMultiplierCycle", "fgToggle", "srToggle", "nrToggle", "compareToggle"};
const QStringList kKeys{"Ctrl+Alt+PgDown", "Ctrl+Alt+PgUp", "Ctrl+Alt+G", "Ctrl+Alt+F", "Ctrl+Alt+S", "Ctrl+Alt+N", "Ctrl+Alt+C"};
bool writeFile(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(bytes) == bytes.size();
}
QString lastNotice(QSignalSpy& spy) { return spy.isEmpty() ? QString() : spy.last().at(0).toString(); }
}

namespace veyra::ui {
struct EnhancementHotkeyBridgeTest {
    static auto& state(QmlPlayerBridge& b) { return *b.impl_; }

    static void vfgPresetRestart(engine::EngineController& controller, const QString& folder) {
        // Keep FG off so this exercises preference precedence even without the GPU pack.
        const std::filesystem::path dir(folder.toStdWString());
        QDir().mkpath(folder);
        check(writeFile(folder + "/qml-preferences.v1.json",
                        R"({"vfgFlowResolution":1080,"vfgHighFlowResolution":480,"vfgPerfOptimized":true})"),
              "seed the legacy manual VFG choices");
        engine::PresetLibrary library(dir / L"presets.v1");
        library.setIncludeBuiltins(false);
        engine::PresetEntry entry;
        entry.name = L"VFG A";
        entry.contents = engine::presetContentMask(engine::PresetContent::FrameGeneration);
        entry.fg.backend = engine::FrameGenerationBackend::Vfg;
        auto& g = entry.globals.emplace();
        g.fgBackend = entry.fg.backend;
        g.vfgFlowResolution = 864; g.vfgHighFlowResolution = 448; g.vfgPerfOptimized = false;
        check(library.load() && library.put(entry) && library.setDefault(0), "save VFG startup preset");
        entry.name = L"VFG B";
        g.vfgFlowResolution = 720; g.vfgHighFlowResolution = 416; g.vfgPerfOptimized = true;
        check(library.put(entry), "save a second VFG preset");
        {
            QmlPlayerBridge bridge(controller, dir);
            check(bridge.vfgFlowResolution() == 864 && bridge.vfgHighFlowResolution() == 448 &&
                  bridge.vfgPerfOptimized() == bridge.vfgPerfOptimizedLocked(),
                  "startup preset wins over legacy VFG preferences");
            check(bridge.setDefaultPreset(-1) && bridge.applyPresetIndex(0) && bridge.cyclePreset(1) &&
                  bridge.vfgFlowResolution() == 720 && bridge.vfgHighFlowResolution() == 416 && bridge.vfgPerfOptimized(),
                  "cycling to a frame-generation preset applies both resolutions and the switch");
        }
        QmlPlayerBridge restarted(controller, dir);
        check(restarted.vfgFlowResolution() == 720 && restarted.vfgHighFlowResolution() == 416 &&
              restarted.vfgPerfOptimized(), "the cycled VFG settings survive a restart without a default preset");
    }

    // The resolution stated for a file belongs to that file (names stand for paths, nothing is opened).
    static void srSources(QmlPlayerBridge& b) {
        auto& i = state(b);
        check(b.srSourceHeight() == 0, "SR source: nothing is stated by default");
        b.setSrSourceHeight(1080);
        check(b.srSourceHeight() == 0, "SR source: nothing can be stated without an open file");
        i.rememberSrSource("a.mkv", 720, 1);
        check(i.srSourceFor("a.mkv") == 720 && i.srSourceFor("b.mkv") == 0 && i.srSourceFor({}) == 0, "SR source: it belongs to one file");
        check(i.selectSrSource("a.mkv") && b.srSourceHeight() == 720 && i.options.settings.srSourceHeight == 720 && !i.selectSrSource("a.mkv"),
              "SR source: opening the file takes it");
        check(i.selectSrSource("b.mkv") && b.srSourceHeight() == 0 && i.options.settings.srSourceHeight == 0, "SR source: the next file does not");
        check(i.selectSrSource("a.mkv") && b.srSourceHeight() == 720 && i.selectSrSource({}) && b.srSourceHeight() == 0,
              "SR source: the first file gets it back, a stream does not");
        i.sourceLabel = L"a.mkv"; i.selectSrSource("a.mkv");
        b.setSrSourceHeight(0);
        check(b.srSourceHeight() == 0 && i.srSourceFor("a.mkv") == 0, "SR source: taken back after the file was stopped it is forgotten as well");
        i.sourceLabel.clear(); i.rememberSrSource("a.mkv", 720, 1);
        i.rememberSrSource({}, 1080, 2);
        check(i.srSourceFor({}) == 0, "SR source: what is stated for a stream is not kept");
        i.rememberSrSource("a.mkv", 0, 3);
        check(i.srSourceFor("a.mkv") == 0, "SR source: taking it back forgets the file");
        for (int n = 0; n < 41; ++n) i.rememberSrSource(QString("film %1").arg(n), 540, 10 + n);
        check(i.srSourceFor("film 0") == 0 && i.srSourceFor("film 1") == 540 && i.srSourceFor("film 40") == 540 &&
              i.prefs.value("srSourceHeights").toMap().size() == 40, "SR source: the last 40 files are remembered");
        check(b.srSourceHeights().size() == qsizetype(pipeline::kSrSourceHeights.size()), "SR source: every height is offered without a file");
        const auto idle = i.snapshot;
        i.snapshot.running = true; i.snapshot.capture = i.snapshot.image = false; i.snapshot.sourceWidth = 1920; i.snapshot.sourceHeight = 800;
        check(b.srSourceHeights() == QVariantList({240, 360, 480, 540, 720, 900}), "SR source: only heights below the file's own are offered");
        i.snapshot.sourceWidth = 720; i.snapshot.sourceHeight = 480;
        check(b.srSourceHeights() == QVariantList({240, 360}), "SR source: 240 and 360 lines for a 480-line file");
        i.snapshot.sourceWidth = 512; i.snapshot.sourceHeight = 288;
        const auto kept = i.facade.pendingSettings();
        const auto draft = i.draftGlobals;  // node mode shows the draft's target
        auto target = kept; target.srTarget = i.draftGlobals.srTarget = pipeline::SrTarget::Uhd4K; i.facade.setPending(target);
        check(b.srSourceHeights().isEmpty(), "SR source: 240 of 288 lines falls short of 4K in two passes and is not offered");
        target.srTarget = i.draftGlobals.srTarget = pipeline::SrTarget::Qhd; i.facade.setPending(target);
        check(b.srSourceHeights() == QVariantList{240}, "SR source: it is offered for 1440p");
        i.facade.setPending(kept); i.draftGlobals = draft;
        i.snapshot.sourceWidth = 720; i.snapshot.sourceHeight = 480;
        auto& a = i.snapshot.applied;
        a.sr = true; a.videoSrQuality = 4; a.dualSrEnabled = false; a.srTarget = pipeline::SrTarget::Uhd4K; i.snapshot.srActive = true;
        check(b.srSourceStatus().isEmpty(), "SR source: no status line when nothing is stated");
        a.srSourceHeight = 360;
        check(b.srSourceStatus() == QmlPlayerBridge::tr("按指定的 %1p 还原到 %2x%3，再分两次超分").arg(360).arg(540).arg(360), "SR source: the status names the size and the two passes");
        a.srTarget = pipeline::SrTarget::Qhd;
        check(b.srSourceStatus() == QmlPlayerBridge::tr("按指定的 %1p 还原到 %2x%3 后超分").arg(360).arg(540).arg(360), "SR source: one pass up to four times the size");
        a.srSourceHeight = 720;
        check(b.srSourceStatus() == QmlPlayerBridge::tr("指定的 %1p 不适用于当前片源和超分目标，按原画面处理。").arg(720), "SR source: a height above the file's own is named as unusable");
        i.snapshot = idle;
        (void)i.savePrefs();
    }

    static void preferenceRestart(engine::EngineController& controller, const QString& folder) {
        const std::filesystem::path dir(folder.toStdWString());
        QDir().mkpath(folder);
        writeFile(folder + "/qml-preferences.v1.json", R"({"vsrStrength":67,"nisSharpness":46})");
        const auto matches = [](const QmlPlayerBridge& b) {
            return b.vsrStrength() == 67 && b.nisSharpness() == 46 && b.nrReuseMode() == 2 &&
                b.fgStrict() && b.edgeRepair() && b.fgSmooth() && b.amdFlowPyramid() &&
                b.audioSyncMode() == 1 && b.audioOffsetMs() == 93;
        };
        const auto change = [](QmlPlayerBridge& b) {
            b.setVsrStrength(100); b.setNisSharpness(25); b.setNrReuseMode(0);
            b.setFgStrict(false); b.setEdgeRepair(false); b.setContentRate(0); b.setAmdFlowPyramid(false);
            b.setAudioSyncMode(2); b.setAudioOffsetMs(-81);
        };
        {
            QmlPlayerBridge b(controller, dir);
            b.setNrReuseMode(2); b.setFgStrict(true); b.setEdgeRepair(true); b.setFgSmooth(true);
            b.setAmdFlowPyramid(true); b.setAudioSyncMode(1); b.setAudioOffsetMs(93);
            check(matches(b) && b.savePresetAs("full", engine::kPresetAllContent, false) &&
                  b.savePresetAs("FG", engine::presetContentMask(engine::PresetContent::FrameGeneration), false),
                  "legacy manual SR choices seed the first saved presets");
            change(b);
            b.setExportContainer(1); b.setExportHevc(true); b.setExportRateControl(0);
            b.setExportSrTargetIndex(0); b.setExportBitrateMbps(29);
        }
        {
            QmlPlayerBridge b(controller, dir);
            check(b.exportContainer() == 1 && b.exportHevc() && b.exportRateControl() == 0 &&
                  b.exportSrTargetIndex() == 0 && b.exportBitrateMbps() == 29, "export options survive immediate exit");
            check(b.applyPresetIndex(1) && b.fgStrict() && b.edgeRepair() && !b.fgSmooth() &&
                  b.contentRate() == 0 && !b.amdFlowPyramid() && b.audioOffsetMs() == -81 && b.vsrStrength() == 100,
                  "FG preset does not replace audio, SR or the source cadence");
            check(b.applyPresetIndex(0) && matches(b), "manual preset restores rendering, flow, FG and audio");
            srSources(b);
        }
        {
            QmlPlayerBridge b(controller, dir);
            check(matches(b), "manual preset survives restarting without a default");
            change(b);
            check(b.setDefaultPreset(0), "set full startup preset");
        }
        {
            QmlPlayerBridge b(controller, dir);
            check(matches(b), "default preset wins over conflicting shell preferences");
            check(b.srSourceHeight() == 0 && state(b).srSourceFor("film 3") == 540 && state(b).srSourceFor("film 0") == 0,
                  "SR source: what is stated for files survives a restart and starts no file");
            check(b.setDefaultPreset(-1), "clear startup preset before testing a detached node");
            b.setNodeMode(1);
            b.setVsrStrength(13); b.setNisSharpness(39);
            b.setAudioOffsetMs(45);
        }
        QmlPlayerBridge b(controller, dir);
        check(b.nodeMode() == 1 && b.audioOffsetMs() == 45 && b.vsrStrength() == 13 && b.nisSharpness() == 39,
              "global preference restore preserves detached node tuning");
        b.setNodeMode(0);
        check(b.vsrStrength() == 67 && b.nisSharpness() == 46, "switching back keeps independent list tuning");
    }

    static void defaults(QmlPlayerBridge& bridge) {
        const auto keys = bridge.shortcuts();
        check(keys.size() == 35, "35 rebindable actions (28 upstream + 7 enhancement)");
        bool all = true;
        for (int i = 0; i < kIds.size(); ++i) all &= keys.value(kIds[i]).toString() == kKeys[i];
        check(all, "the 7 enhancement actions have their Ctrl+Alt defaults");
        bool parsed = true;
        for (const auto& k : kKeys)
            parsed &= QKeySequence(k, QKeySequence::PortableText).toString(QKeySequence::PortableText) == k;
        check(parsed, "every default round-trips through PortableText unchanged");
    }

    static void rejections(QmlPlayerBridge& bridge) {
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        check(!bridge.setShortcut("srToggle", "Ctrl+Alt+N") && lastNotice(notices) == QmlPlayerBridge::tr("%1 已用于其他操作").arg("Ctrl+Alt+N"),
              "a key already used by another enhancement action is refused");
        check(!bridge.setShortcut("presetNext", "PgDown") && bridge.shortcuts().value("presetNext").toString() == "Ctrl+Alt+PgDown",
              "a key used by an upstream action (next track) is refused");
        check(!bridge.setShortcut("nrToggle", "F11") && lastNotice(notices) == QmlPlayerBridge::tr("%1 已被固定功能占用").arg("F11"),
              "a reserved key is refused");
        bool fixedChords = true;
        for (const auto* k : {"Ctrl+Alt+F1", "Ctrl+Alt+M", "Ctrl+Alt+Shift+S", "Ctrl+Alt+Shift+M", "Alt+Enter"})
            fixedChords &= !bridge.setShortcut("compareToggle", QString::fromLatin1(k)) &&
                           lastNotice(notices) == QmlPlayerBridge::tr("%1 已被固定功能占用").arg(QString::fromLatin1(k));
        check(fixedChords && bridge.shortcuts().value("compareToggle").toString() == "Ctrl+Alt+C",
              "the shell's fixed Ctrl+Alt chords and Alt+Enter cannot be bound");
        check(!bridge.setShortcut("nrToggle", "") && bridge.shortcuts().value("nrToggle").toString() == "Ctrl+Alt+N",
              "an empty key is refused (actions can be rebound, not unbound)");
    }

    // The test exe has none of the GPU runtimes next to it, so the engine refuses
    // to switch any effect ON (unavailableEffects). Start from an all-off chain:
    // turning things off always applies, and each "on" is checked both ways.
    static void allOff(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        for (uint32_t i = 0; i < s.chain.nodeCount; ++i) s.chain.nodes[i].enabled = false;
        check(s.revalidate(true), "an all-off chain is accepted");
    }
    // Marks a stage on as if it had been accepted earlier (pending only, no engine gate).
    static void arm(QmlPlayerBridge& bridge, engine::EffectType type, bool on = true) {
        auto& s = state(bridge);
        for (uint32_t i = 0; i < s.chain.nodeCount; ++i) if (s.chain.nodes[i].type == type) s.chain.nodes[i].enabled = on;
        s.revalidate();
    }
    static std::wstring lastPreset(QmlPlayerBridge& bridge) { return state(bridge).lastAppliedPresetName; }
    static std::vector<std::wstring> listPresets(QmlPlayerBridge& bridge) {
        std::vector<std::wstring> list;
        for (const auto& e : state(bridge).facade.presets().entries()) if (e.kind == engine::ChainMode::List) list.push_back(e.name);
        return list;
    }
    static bool lastWasError(QSignalSpy& spy) { return !spy.isEmpty() && spy.last().at(1).toBool(); }

    static void presets(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        // The product never shows built-in presets (PlayerUiFacade sets includeBuiltins
        // false): a fresh profile has none, and the key says so.
        check(s.facade.presets().entries().empty() && !bridge.cyclePreset(1) &&
              lastNotice(notices) == QmlPlayerBridge::tr("没有可切换的预设"),
              "with no saved presets the key reports that nothing can be switched");
        allOff(bridge);
        const int chainOnly = int(engine::presetContentMask(engine::PresetContent::Chain));
        for (const auto* name : {"HK-1", "HK-2", "HK-3", "HK-4"}) bridge.savePresetAs(QString::fromLatin1(name), chainOnly, false);
        const auto list = listPresets(bridge);
        check(list.size() == 4, "four list-mode presets saved for the cycle test");
        if (list.size() != 4) return;
        // Anchor on the last preset so the first "next" wraps to the first one.
        s.lastAppliedPresetName = list.back();
        s.hotkeyFailedPreset.clear();
        std::vector<std::wstring> visited;
        bool allApplied = true;
        for (size_t i = 0; i <= list.size(); ++i) {
            allApplied &= bridge.cyclePreset(1);
            visited.push_back(s.lastAppliedPresetName);
        }
        if (!allApplied) std::printf("  refusal: %s | %s\n", s.validation.message, lastNotice(notices).toUtf8().constData());
        check(allApplied, "saved presets apply through the hotkey");
        bool order = visited.size() == 5;
        for (size_t i = 0; order && i < 5; ++i) order &= visited[i] == list[i % 4];
        check(order, "next visits every list preset in library order and wraps from the last to the first");
        check(lastNotice(notices) == QmlPlayerBridge::tr("预设：%1").arg(utf8Of(list[0])) && !lastWasError(notices),
              "each change is confirmed with the preset name");
        check(bridge.cyclePreset(-1) && s.lastAppliedPresetName == list[3], "previous from the first wraps to the last");
        check(bridge.cyclePreset(-1) && s.lastAppliedPresetName == list[2], "previous steps back one preset");
        // A refused "next" (HK-4 after HK-3) is stepped past on the next "next".
        s.hotkeyFailedPreset = list[3]; s.hotkeyFailedAnchor = list[2]; s.hotkeyFailedStep = 1;
        check(bridge.cyclePreset(1) && s.lastAppliedPresetName == list[0] && s.hotkeyFailedPreset.empty(),
              "after a refused preset the next press targets the one after it");
        // The other direction ignores that cursor and starts from the live preset.
        s.hotkeyFailedPreset = list[1]; s.hotkeyFailedAnchor = list[0]; s.hotkeyFailedStep = 1;
        check(bridge.cyclePreset(-1) && s.lastAppliedPresetName == list[3], "previous after a refused next starts from the live preset");
        // Going round past refusals back to the live preset is not reported as a switch.
        s.hotkeyFailedPreset = list[2]; s.hotkeyFailedAnchor = list[3]; s.hotkeyFailedStep = 1;
        check(!bridge.cyclePreset(1) && s.lastAppliedPresetName == list[3] && lastNotice(notices) == QmlPlayerBridge::tr("没有可切换的预设"),
              "when every other preset was refused the live one is not re-applied");
        // Node mode: only node presets count, and there are none.
        const auto mode = s.chain.mode;
        s.chain.mode = engine::ChainMode::Node;
        check(!bridge.cyclePreset(1) && lastNotice(notices) == QmlPlayerBridge::tr("没有可切换的预设"),
              "node mode does not offer list presets");
        s.chain.mode = mode;
        check(!bridge.cyclePreset(0), "a zero step does nothing");
        // With a single preset in the mode, the live one is never re-applied.
        const auto& entries = s.facade.presets().entries();
        for (int i = int(entries.size()) - 1; i >= 0 && listPresets(bridge).size() > 1; --i)
            if (entries[size_t(i)].kind == engine::ChainMode::List && entries[size_t(i)].name != list[0]) bridge.deletePreset(i);
        const auto one = listPresets(bridge);
        check(one.size() == 1 && one[0] == list[0], "three presets deleted, one left");
        s.lastAppliedPresetName = list[0];
        s.hotkeyFailedPreset.clear();
        const auto before = notices.size();
        check(!bridge.cyclePreset(1) && !bridge.cyclePreset(-1) && s.lastAppliedPresetName == list[0] &&
              notices.size() == before + 2 && lastNotice(notices) == QmlPlayerBridge::tr("没有可切换的预设"),
              "with one preset the live preset is not re-applied in either direction");
        for (size_t i = 1; i < list.size(); ++i) bridge.savePresetAs(QString::fromStdWString(list[i]), chainOnly, false);
        check(listPresets(bridge).size() == 4, "the deleted presets are saved again for the restart checks");
    }

    static engine::ChainNode* fgNode(QmlPlayerBridge& bridge) {
        auto& c = state(bridge).chain;
        auto* fg = c.firstOf(engine::EffectType::FrameGeneration);
        if (!fg && c.nodeCount < c.nodes.size()) {
            fg = &c.nodes[c.nodeCount++];
            *fg = {};
            fg->type = engine::EffectType::FrameGeneration;
        }
        return fg;
    }

    static void multiplier(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        // Backend changes below are test-only: put the profile back afterwards.
        const auto savedSettings = bridge.settings();
        const auto savedChain = s.chain;
        check(fgNode(bridge) != nullptr, "chain has a frame generation node");
        arm(bridge, engine::EffectType::FrameGeneration, false);
        check(!bridge.cycleFgMultiplier() && !bridge.fgEnabled() && lastNotice(notices) == QmlPlayerBridge::tr("补帧未开启"),
              "multiplier key with FG off leaves FG off and says so");
        // The fullscreen bar's multiplier segments: a pick never switches FG on.
        {
            const auto before = s.chain.fgMultiplier;
            notices.clear();
            check(!bridge.pickFgMultiplier(3) && !bridge.fgEnabled() && s.chain.fgMultiplier == before &&
                  lastNotice(notices) == QmlPlayerBridge::tr("补帧未开启"),
                  "a bar multiplier pick with FG off leaves FG and the multiplier alone and says so");
            const auto withNode = s.chain;
            s.chain.nodeCount = 0;
            check(!bridge.pickFgMultiplier(3) && lastNotice(notices) == QmlPlayerBridge::tr("请先添加补帧节点"),
                  "a bar multiplier pick without an FG node asks for one");
            s.chain = withNode;
        }
        // A ceiling-limited backend (XeSS, deterministic through the native-cap path).
        auto pending = bridge.settings();
        pending.frameGenerationBackend = engine::FrameGenerationBackend::XeSS;
        s.facade.setPending(pending);
        s.options.settings = pending;
        s.snapshot.xessIntelNative = true;
        s.snapshot.xessMaxInterpolatedFrames = 5;  // provider says 6X; XeSS still stops at 4X
        QStringList ids;
        for (const auto& c : bridge.fgMultiplierChoices()) ids << c.toMap().value("id").toString();
        check(ids == QStringList({"2", "3", "4"}), "XeSS offers exactly 2X/3X/4X");
        s.chain.fgMultiplier = 4;
        arm(bridge, engine::EffectType::FrameGeneration);
        const auto backend = bridge.settings().frameGenerationBackend;
        check(!bridge.pickFgMultiplier(6) && s.chain.fgMultiplier == 4 && bridge.fgEnabled() &&
              lastNotice(notices) == QmlPlayerBridge::tr("补帧倍率超出当前后端范围"),
              "a bar pick the backend does not offer (6X on XeSS) is refused and changes nothing");
        check(bridge.pickFgMultiplier(4) && s.chain.fgMultiplier == 4, "picking the live multiplier is a no-op success");
        if (bridge.cycleFgMultiplier()) {
            check(s.chain.fgMultiplier == 2 && lastNotice(notices) == QmlPlayerBridge::tr("补帧 %1X").arg(2), "XeSS 4X wraps to 2X with a notice");
            check(bridge.cycleFgMultiplier() && s.chain.fgMultiplier == 3, "2X steps to 3X");
            check(bridge.pickFgMultiplier(4) && s.chain.fgMultiplier == 4 && bridge.fgEnabled() &&
                  lastNotice(notices) == QmlPlayerBridge::tr("补帧 %1X").arg(4),
                  "a bar pick sets an offered multiplier, keeps FG on and confirms it");
            s.chain.fgMultiplier = 4;
            skip("multiplier refusal path not exercised: the engine accepted XeSS here");
        } else {
            skip("multiplier success path (wrap 4X->2X, 2X->3X, bar pick) not exercised: the engine refused XeSS here");
            // This machine cannot run XeSS: every step is refused and remembered.
            check(s.chain.fgMultiplier == 4 && s.hotkeyFailedMultiplier == 2 && lastWasError(notices),
                  "a refused multiplier keeps the old one, is remembered and the setter's error is shown");
            notices.clear();
            check(!bridge.pickFgMultiplier(3) && s.chain.fgMultiplier == 4 && bridge.fgEnabled() && s.hotkeyFailedMultiplier == 2 &&
                  lastWasError(notices),
                  "a bar pick the engine refuses keeps the old multiplier, shows the setter's error and leaves the key's cycle alone");
            check(!bridge.cycleFgMultiplier() && s.chain.fgMultiplier == 4 && s.hotkeyFailedMultiplier == 3,
                  "the next press steps past the refused multiplier (3X)");
            check(!bridge.cycleFgMultiplier() && s.chain.fgMultiplier == 4 && s.hotkeyFailedMultiplier == 0 &&
                  lastNotice(notices) == QmlPlayerBridge::tr("补帧 %1X").arg(4),
                  "coming round to the live multiplier is not reported as the backend maximum");
        }
        check(bridge.settings().frameGenerationBackend == backend, "the multiplier key never changes the FG backend");
        // A refusal remembered on another backend is not stepped past: 2X goes to 3X (or 3X is refused), never 4X.
        s.chain.fgMultiplier = 2;
        s.hotkeyFailedMultiplier = 3; s.hotkeyFailedFrom = 2; s.hotkeyFailedBackend = QStringLiteral("another-backend");
        bridge.cycleFgMultiplier();
        check(s.chain.fgMultiplier == 3 || (s.chain.fgMultiplier == 2 && s.hotkeyFailedMultiplier == 3 && s.hotkeyFailedBackend == bridge.fgBackendName()),
              "a refusal remembered on another FG backend is ignored");
        // A single-choice backend: the key reports the limit instead of changing anything.
        pending = bridge.settings();
        pending.frameGenerationBackend = engine::FrameGenerationBackend::Fsr;
        s.facade.setPending(pending);
        s.options.settings = pending;
        s.chain.fgMultiplier = 2;
        s.hotkeyFailedMultiplier = 0;
        check(bridge.cycleFgMultiplier() && s.chain.fgMultiplier == 2 &&
              lastNotice(notices) == QmlPlayerBridge::tr("补帧 %1X（当前后端上限）").arg(2),
              "FSR stays at 2X and reports the backend maximum");
        // The confirmation says what will really run.
        s.compareMode = 1;
        check(bridge.fgRateNotice(3) == QmlPlayerBridge::tr("对比模式下补帧暂停（对比只能用真实帧），关闭对比后自动恢复"),
              "with compare on, the FG confirmation says FG is paused");
        s.compareMode = 0; s.snapshot.image = true;
        check(bridge.fgRateNotice(3) == QmlPlayerBridge::tr("补帧 %1X（图片来源不补帧）").arg(3), "for a still image it says images are not interpolated");
        s.snapshot.image = false;
        check(bridge.fgRateNotice(3) == QmlPlayerBridge::tr("补帧 %1X").arg(3), "otherwise it names the multiplier");
        s.snapshot.xessIntelNative = false;
        s.snapshot.xessMaxInterpolatedFrames = 0;
        s.chain = savedChain;
        s.facade.setPending(savedSettings);
        s.options.settings = savedSettings;
        check(s.revalidate(true), "profile settings restored after the backend checks");
        s.hotkeyFailedMultiplier = 0;
    }

    static void compare(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        bridge.setCompareMode(0);
        s.lastCompareMode = 1;
        check(bridge.toggleCompare() && bridge.compareMode() == 1, "compare key turns on 'original only' by default");
        check(lastNotice(notices) == QmlPlayerBridge::tr("对比") + " · " + QmlPlayerBridge::tr("只看原画"), "compare on is confirmed");
        check(bridge.toggleCompare() && bridge.compareMode() == 0 &&
              lastNotice(notices) == QmlPlayerBridge::tr("对比") + " · " + QmlPlayerBridge::tr("已关闭"), "compare key turns compare off");
        bridge.setCompareMode(2);
        check(bridge.toggleCompare() && bridge.compareMode() == 0, "compare key turns split view off");
        check(bridge.toggleCompare() && bridge.compareMode() == 2, "compare key brings back the last view (split)");
        bridge.setCompareMode(0);
    }

    // On always applies; off->on either applies with a confirmation or is refused
    // with the setter's own error and no confirmation.
    static void flip(QmlPlayerBridge& bridge, engine::EffectType type, bool (QmlPlayerBridge::*press)(),
                     const std::function<bool()>& isOn, const QString& onText, const QString& offText, const char* name) {
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        arm(bridge, type);
        const QByteArray label(name);
        check(isOn() && (bridge.*press)() && !isOn() && lastNotice(notices) == offText && !lastWasError(notices),
              (label + " key turns it off with a confirmation").constData());
        const bool on = (bridge.*press)();
        if (on) {
            check(isOn() && lastNotice(notices) == onText && !lastWasError(notices), (label + " key turns it back on with a confirmation").constData());
            skip((label + " on refusal path not exercised: the engine accepted it here").constData());
        } else {
            skip((label + " on success path (confirmation text) not exercised: the engine refused it here").constData());
            std::printf("  refusal (%s on): %s\n", name, lastNotice(notices).toUtf8().constData());
            check(!isOn() && lastWasError(notices) && lastNotice(notices) != onText,
                  (label + " on refused on this machine: stays off and shows the reason, no confirmation").constData());
        }
        arm(bridge, type, false);
    }

    static void toggles(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        allOff(bridge);
        const auto withoutType = [&](engine::EffectType type) {
            engine::EffectChain c = s.chain;
            uint32_t w = 0;
            for (uint32_t i = 0; i < c.nodeCount; ++i) if (c.nodes[i].type != type) c.nodes[w++] = c.nodes[i];
            c.nodeCount = w;
            return c;
        };
        const auto original = s.chain;
        s.chain = withoutType(engine::EffectType::NrEnhance);
        check(!bridge.toggleNrHotkey() && lastNotice(notices) == QmlPlayerBridge::tr("未添加 NR 层"), "NR key without layers reports it");
        s.chain = withoutType(engine::EffectType::SuperResolution);
        check(!bridge.toggleSrHotkey() && lastNotice(notices) == QmlPlayerBridge::tr("请先添加超分节点"), "SR key without an SR node asks for one");
        s.chain = withoutType(engine::EffectType::FrameGeneration);
        check(!bridge.toggleFgHotkey() && lastNotice(notices) == QmlPlayerBridge::tr("请先添加补帧节点"), "FG key without an FG node asks for one");
        s.chain = original;
        s.revalidate();
        const auto on = QmlPlayerBridge::tr("已开启"), off = QmlPlayerBridge::tr("已关闭");
        check(s.chain.firstOf(engine::EffectType::NrEnhance) && s.chain.firstOf(engine::EffectType::SuperResolution),
              "the profile chain has NR and SR stages");
        flip(bridge, engine::EffectType::NrEnhance, &QmlPlayerBridge::toggleNrHotkey, [&] { return bridge.nrAnyEnabled(); },
             "NR · " + on, "NR · " + off, "NR");
        flip(bridge, engine::EffectType::SuperResolution, &QmlPlayerBridge::toggleSrHotkey, [&] { return bridge.srEnabled(); },
             QmlPlayerBridge::tr("超分") + " · " + on, QmlPlayerBridge::tr("超分") + " · " + off, "SR");
        // FG keeps its multiplier and backend across off/on.
        fgNode(bridge);
        s.chain.fgMultiplier = 3;
        const auto backend = bridge.settings().frameGenerationBackend;
        flip(bridge, engine::EffectType::FrameGeneration, &QmlPlayerBridge::toggleFgHotkey, [&] { return bridge.fgEnabled(); },
             QmlPlayerBridge::tr("补帧") + " · " + on + " · 3X", QmlPlayerBridge::tr("补帧") + " · " + off, "FG");
        check(s.chain.fgMultiplier == 3 && bridge.settings().frameGenerationBackend == backend, "the FG key keeps the multiplier and backend");
    }
};
}  // namespace veyra::ui

namespace {
using veyra::ui::QmlPlayerBridge;
QQuickItem* find(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (auto* child : item->childItems()) if (auto* f = find(child, name)) return f;
    return nullptr;
}

int shell(QmlPlayerBridge& bridge) {
    QQmlEngine engine;
    engine.addImportPath(QString::fromUtf8(VEYRA_QML_DIR));
    bridge.setInitialPage("pro");
    engine.rootContext()->setContextProperty("veyra", &bridge);
    warnings.clear();
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromUtf8(VEYRA_QML_DIR) + "/Veyra/Main.qml"));
    std::unique_ptr<QObject> object(component.create());
    if (!object) { std::fprintf(stderr, "%s\n", component.errorString().toUtf8().constData()); return 1; }
    auto* win = qobject_cast<QQuickWindow*>(object.get());
    if (!win) return 1;
    win->resize(1280, 800);
    win->show();
    win->requestActivate();
    check(QTest::qWaitFor([&] { return win->isActive(); }), "shell window is active");
    bool all = true;
    for (int i = 0; i < kIds.size(); ++i) {
        auto* s = object->findChild<QObject*>("hotkey-" + kIds[i]);
        all &= s && s->property("sequence").toString() == kKeys[i] && !s->property("autoRepeat").toBool();
    }
    check(all, "Main.qml binds all 7 enhancement shortcuts with their defaults and no auto-repeat");
    auto* compare = object->findChild<QObject*>("hotkey-compareToggle");
    check(compare && compare->property("enabled").toBool(), "enhancement shortcuts are enabled in the idle shell");

    bridge.setCompareMode(0);
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    check(QTest::qWaitFor([&] { return bridge.compareMode() == 1; }, 1000), "Ctrl+Alt+C in the shell toggles compare on");
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    check(QTest::qWaitFor([&] { return bridge.compareMode() == 0; }, 1000), "Ctrl+Alt+C again toggles compare off");

    // A focused text field keeps its keys (AltGr letters are Ctrl+Alt chords).
    QQmlComponent fieldComponent(&engine);
    fieldComponent.setData("import QtQuick\nTextInput { objectName: \"test-field\"; width: 200; height: 24 }", QUrl());
    std::unique_ptr<QObject> fieldObject(fieldComponent.create(engine.rootContext()));
    auto* field = qobject_cast<QQuickItem*>(fieldObject.get());
    if (field) {
        field->setParentItem(win->contentItem());
        field->forceActiveFocus();
    }
    check(field && QTest::qWaitFor([&] { return bridge.textInputFocused(); }, 1000), "bridge reports a focused text field");
    bool allOff = true;
    for (const auto& id : kIds) {
        auto* s = object->findChild<QObject*>("hotkey-" + id);
        allOff &= s && !s->property("enabled").toBool();
    }
    check(allOff, "every enhancement shortcut is disabled while a text field has focus");
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QTest::qWait(100);
    check(bridge.compareMode() == 0, "Ctrl+Alt+C in a text field does not toggle compare");
    if (field) { field->setFocus(false); fieldObject.reset(); }
    win->contentItem()->forceActiveFocus();
    check(QTest::qWaitFor([&] { return !bridge.textInputFocused() && compare->property("enabled").toBool(); }, 1000),
          "shortcuts come back when the text field loses focus");

    // A text field in another Veyra window (a dialog or panel window) also keeps its keys.
    QQmlComponent windowComponent(&engine);
    windowComponent.setData("import QtQuick\nWindow { width: 240; height: 60; visible: true\n"
                            "  TextInput { objectName: \"other-window-field\"; anchors.fill: parent; focus: true } }", QUrl());
    std::unique_ptr<QObject> otherObject(windowComponent.create(engine.rootContext()));
    auto* other = qobject_cast<QQuickWindow*>(otherObject.get());
    if (other) {
        other->setTransientParent(win);
        other->requestActivate();
        if (auto* f = find(other->contentItem(), "other-window-field")) f->forceActiveFocus();
    }
    check(other && QTest::qWaitFor([&] { return other->isActive() && bridge.textInputFocused(); }, 2000),
          "bridge reports a focused text field in another window");
    check(compare && !compare->property("enabled").toBool(), "enhancement shortcuts are disabled while another window's text field has focus");
    QTest::keyClick(other, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QTest::qWait(100);
    check(bridge.compareMode() == 0, "Ctrl+Alt+C typed into the other window's text field does not toggle compare");
    otherObject.reset();
    win->requestActivate();
    win->contentItem()->forceActiveFocus();
    check(QTest::qWaitFor([&] { return win->isActive() && !bridge.textInputFocused() && compare->property("enabled").toBool(); }, 2000),
          "shortcuts come back when the other window closes");

    // Fullscreen control lock blocks them like the playlist key.
    win->setProperty("fullLocked", true);
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QTest::qWait(100);
    check(!compare->property("enabled").toBool() && bridge.compareMode() == 0, "fullscreen control lock blocks enhancement shortcuts");
    win->setProperty("fullLocked", false);

    // Rebinding: the old key stops, the new key works.
    check(bridge.setShortcut("compareToggle", "Ctrl+Alt+Shift+C"), "compare shortcut is rebindable");
    QTest::qWait(50);
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QTest::qWait(100);
    check(bridge.compareMode() == 0, "old compare key is inactive after rebinding");
    QTest::keyClick(win, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    check(QTest::qWaitFor([&] { return bridge.compareMode() == 1; }, 1000), "rebound compare key toggles compare");
    bridge.setCompareMode(0);

    // Every id reaches its own bridge action (dispatch through Main.qml's runEnhanceHotkey).
    using T = veyra::ui::EnhancementHotkeyBridgeTest;
    QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
    const auto run = [&](const char* id) {
        return QMetaObject::invokeMethod(object.get(), "runEnhanceHotkey", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
    };
    // One stage on at a time: the test exe cannot run any of them, and the engine
    // refuses an edit while another enabled stage is unavailable.
    T::allOff(bridge);
    T::arm(bridge, veyra::engine::EffectType::SuperResolution);
    check(run("srToggle") && !bridge.srEnabled(), "srToggle dispatches to the SR switch");
    T::arm(bridge, veyra::engine::EffectType::NrEnhance);
    check(run("nrToggle") && !bridge.nrAnyEnabled(), "nrToggle dispatches to the NR master switch");
    T::fgNode(bridge);
    T::arm(bridge, veyra::engine::EffectType::FrameGeneration);
    check(run("fgToggle") && !bridge.fgEnabled(), "fgToggle dispatches to the FG switch");
    check(run("fgMultiplierCycle") && lastNotice(notices) == QmlPlayerBridge::tr("补帧未开启"), "fgMultiplierCycle dispatches to the multiplier cycle");
    const auto list = T::listPresets(bridge);
    check(list.size() == 4, "saved presets survive the restart");
    if (list.size() == 4) {
        check(run("presetNext") && T::lastPreset(bridge) != std::wstring() && lastNotice(notices).startsWith(QmlPlayerBridge::tr("预设：%1").arg("")),
              "presetNext dispatches to the preset cycle");
        const auto after = T::lastPreset(bridge);
        int pos = -1;
        for (int i = 0; i < 4; ++i) if (list[size_t(i)] == after) pos = i;
        check(run("presetPrev") && pos >= 0 && T::lastPreset(bridge) == list[size_t((pos + 3) % 4)], "presetPrev steps back one preset");
    }
    check(run("compareToggle") && bridge.compareMode() == 1, "compareToggle dispatches to compare");
    bridge.setCompareMode(0);
    win->close();
    QTest::qWait(50);
    check(warnings.isEmpty(), "production shell has no QML warnings");
    for (const auto& w : warnings) std::fprintf(stderr, "warning: %s\n", w.toUtf8().constData());
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    char disableUpdate[] = "--portable-update-probe";
    char* appArgs[] = {argv[0], argv[1], disableUpdate, nullptr};
    int appArgCount = 3;
    QApplication app(appArgCount, appArgs);
    qInstallMessageHandler(messages);
    const auto root = QString::fromLocal8Bit(argv[1]);
    if (!QDir::isAbsolutePath(root) || QDir(root).exists() || !QDir().mkpath(root)) return 2;
    const QString profile = root + "/profile";
    QDir().mkpath(profile);
    const std::filesystem::path dataDir(profile.toStdWString());
    auto engine = std::make_unique<veyra::engine::EngineController>();
    using T = veyra::ui::EnhancementHotkeyBridgeTest;
    {
        QmlPlayerBridge bridge(*engine, dataDir);
        T::defaults(bridge);
        T::rejections(bridge);
        check(bridge.setShortcut("fgToggle", "Ctrl+Alt+Shift+F"), "fgToggle can be rebound");
        T::presets(bridge);
        T::multiplier(bridge);
        T::compare(bridge);
        T::toggles(bridge);
    }
    {
        // Restart on the same data directory: the binding survives in the unchanged format.
        QmlPlayerBridge bridge(*engine, dataDir);
        check(bridge.shortcuts().value("fgToggle").toString() == "Ctrl+Alt+Shift+F", "a rebound enhancement key survives a restart");
        QFile f(profile + "/qml-preferences.v1.json");
        const bool opened = f.open(QIODevice::ReadOnly);
        const auto saved = opened ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        check(saved.value("shortcuts").toObject().value("fgToggle").toString() == "Ctrl+Alt+Shift+F",
              "preferences keep the existing \"shortcuts\" object format");
        f.close();
        bridge.resetShortcuts();
        check(bridge.shortcuts().value("fgToggle").toString() == "Ctrl+Alt+F", "reset restores the enhancement defaults");
        if (shell(bridge) != 0) check(false, "production shell loads");
    }
    {
        // A key the user already gave an upstream action keeps it; the new action starts unbound.
        const QString other = root + "/collide";
        QDir().mkpath(other);
        writeFile(other + "/qml-preferences.v1.json", R"({"shortcuts":{"playlist":"Ctrl+Alt+G","futureAction":"F12"}})");
        QmlPlayerBridge bridge(*engine, std::filesystem::path(other.toStdWString()));
        const auto keys = bridge.shortcuts();
        check(keys.value("playlist").toString() == "Ctrl+Alt+G" && keys.value("fgMultiplierCycle").toString().isEmpty(),
              "a saved binding wins over a new default, which stays unbound");
        check(!keys.contains("futureAction"), "an unknown saved id is ignored");
        check(bridge.setShortcut("fgMultiplierCycle", "Ctrl+Alt+H"), "the unbound action can be given a free key");
        QFile f(other + "/qml-preferences.v1.json");
        f.open(QIODevice::ReadOnly);
        const auto saved = QJsonDocument::fromJson(f.readAll()).object().value("shortcuts").toObject();
        check(saved.value("futureAction").toString() == "F12" && saved.value("playlist").toString() == "Ctrl+Alt+G",
              "unknown ids survive a save (downgrade and upgrade keep them)");
    }
    {
        // Damaged preferences: saving is disabled and the user is told.
        const QString broken = root + "/broken";
        QDir().mkpath(broken);
        writeFile(broken + "/qml-preferences.v1.json", "{ this is not json");
        QmlPlayerBridge bridge(*engine, std::filesystem::path(broken.toStdWString()));
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        check(!bridge.setShortcut("srToggle", "Ctrl+Alt+Shift+K") && lastNotice(notices) == QmlPlayerBridge::tr("快捷键保存失败") &&
              bridge.shortcuts().value("srToggle").toString() == "Ctrl+Alt+S",
              "with unreadable preferences a rebind fails, says so and keeps the old key");
    }
    T::vfgPresetRestart(*engine, root + "/vfg");
    T::preferenceRestart(*engine, root + "/restore");
    std::printf("%s enhancement hotkey assertions=%d failures=%d skips=%d\n", failures ? "FAIL" : "PASS", assertions, failures, skips);
    return failures ? 1 : 0;
}
