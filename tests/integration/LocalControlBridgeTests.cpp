// Local control API at the bridge: what each command does to a
// real bridge (no source open), the extended /control/state, the presets list
// and that control stays off at launch. HTTP framing and schema are covered by
// veyra_local_control_server_tests.
// usage: veyra_local_control_bridge_tests <absolute scratch dir that does not exist>
#include "../../src/ui/QmlPlayerBridge_p.h"
#include "veyra/ui/PlaybackServer.h"

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>
#include <filesystem>
#include <memory>

namespace {
int assertions = 0, failures = 0;
void check(bool ok, const char* label) {
    ++assertions;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++failures;
}
QString lastNotice(QSignalSpy& spy) { return spy.isEmpty() ? QString() : spy.last().at(0).toString(); }
void pump(int ms) { QEventLoop loop; QTimer::singleShot(ms, &loop, &QEventLoop::quit); loop.exec(); }

QByteArray http(veyra::ui::PlaybackServer& server, const QByteArray& method, const QByteArray& path, const QByteArray& body = {}) {
    pump(330);  // past the read and write limiters
    QTcpSocket socket; QEventLoop loop; QByteArray reply;
    QByteArray bytes = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(server.serverPort()) +
                       "\r\nAuthorization: Bearer " + server.controlToken() + "\r\n";
    if (!body.isEmpty()) bytes += "Content-Type: application/json; charset=utf-8\r\n";
    bytes += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    QObject::connect(&socket, &QTcpSocket::connected, &loop, [&] { socket.write(bytes); });
    QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&] { reply += socket.readAll(); });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    socket.connectToHost("127.0.0.1", server.serverPort());
    loop.exec();
    return reply;
}
QJsonObject replyJson(const QByteArray& reply) { return QJsonDocument::fromJson(reply.mid(reply.indexOf("\r\n\r\n") + 4)).object(); }
}  // namespace

namespace veyra::ui {
struct LocalControlBridgeTest {
    using R = CaptureControlResult;
    static auto& state(QmlPlayerBridge& b) { return *b.impl_; }
    static ControlReply run(QmlPlayerBridge& b, ControlAction action, int value = 0, bool enabled = false, int index = -1,
                            const QString& name = {}) {
        ControlCommand c;
        c.action = action; c.value = value; c.enabled = enabled; c.index = index; c.name = name;
        return b.dispatchControlCommand(c);
    }
    static void allOff(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        for (uint32_t i = 0; i < s.chain.nodeCount; ++i) s.chain.nodes[i].enabled = false;
        s.revalidate(true);
    }

    static void stateKeys(QmlPlayerBridge& bridge) {
        const auto st = bridge.localCaptureControlState();
        bool original = true;
        for (const auto* k : {"recording", "recordingFailed", "replayEnabled", "replaySaving", "screenshotBusy", "screenshotSaved"})
            original &= st.value(QLatin1String(k)).isBool();
        check(original, "state keeps the 6 original boolean keys");
        bool added = true;
        for (const auto* k : {"preset", "fgEnabled", "fgMultiplier", "fgMultiplierChoices", "srEnabled", "nrEnabled", "compareMode",
                              "captureFps", "submitFps", "submitFpsSource"})
            added &= st.contains(QLatin1String(k));
        check(added && st.value("fgEnabled").isBool() && st.value("srEnabled").isBool() && st.value("nrEnabled").isBool() &&
                  st.value("fgMultiplier").isDouble() && st.value("compareMode").isDouble() && st.value("fgMultiplierChoices").isArray(),
              "state adds the enhancement keys with their types");
        bool ints = true;
        for (const auto& v : st.value("fgMultiplierChoices").toArray()) ints &= v.isDouble() && v.toInt() >= 2;
        check(ints, "fgMultiplierChoices are whole numbers from 2X");
        check(st.value("captureFps").isNull() && st.value("submitFps").isNull() && st.value("submitFpsSource").isNull(),
              "with nothing playing, captureFps and submitFps are null, not 0");
    }

    static void presets(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        allOff(bridge);
        const int chainOnly = int(engine::presetContentMask(engine::PresetContent::Chain));
        for (const auto* name : {"LC-1", "LC-2", "LC-3"}) bridge.savePresetAs(QString::fromLatin1(name), chainOnly, false);
        bridge.savePresetAs(QString::fromUtf8("节点预设"), chainOnly, true);
        const auto list = bridge.localControlPresets();
        const auto items = list.value("items").toArray();
        bool names = items.size() == 3;
        for (int i = 0; names && i < items.size(); ++i)
            names = items[i].toObject().value("name").toString() == QStringLiteral("LC-%1").arg(i + 1) &&
                    items[i].toObject().value("label").toString() == QStringLiteral("LC-%1").arg(i + 1) &&
                    items[i].toObject().value("index").isDouble();
        check(names && list.value("mode").toString() == "list", "presets lists only this mode's presets with index, name and label");
        if (items.size() != 3) return;
        const int second = items[1].toObject().value("index").toInt();

        auto reply = run(bridge, ControlAction::PresetSelect, 0, false, second);
        check(reply.result == R::Accepted && s.lastAppliedPresetName == L"LC-2" &&
                  reply.message == QmlPlayerBridge::tr("预设：%1").arg("LC-2"),
              "select by index applies it, with the toast text as message");
        check(bridge.localControlPresets().value("current").toString() == "LC-2" && bridge.localCaptureControlState().value("preset").toString() == "LC-2",
              "current preset shows in presets and state");
        reply = run(bridge, ControlAction::PresetSelect, 0, false, -1, "LC-3");
        check(reply.result == R::Accepted && s.lastAppliedPresetName == L"LC-3", "select by name applies it");
        reply = run(bridge, ControlAction::PresetSelect, 0, false, -1, "LC-3");
        check(reply.result == R::Accepted && s.lastAppliedPresetName == L"LC-3", "selecting the live preset applies it again (a reset, as in the list)");
        reply = run(bridge, ControlAction::PresetSelect, 0, false, -1, QString::fromUtf8("节点预设"));
        check(reply.result == R::Invalid && reply.message == QmlPlayerBridge::tr("当前模式下没有这个预设") && s.lastAppliedPresetName == L"LC-3",
              "a node-mode preset cannot be selected in list mode");
        reply = run(bridge, ControlAction::PresetSelect, 0, false, 99999);
        check(reply.result == R::Invalid, "an index past the end is invalid");
        reply = run(bridge, ControlAction::PresetSelect, 0, false, -1, "lc-3");
        check(reply.result == R::Invalid, "names match exactly (case-sensitive)");
        reply = run(bridge, ControlAction::PresetNext);
        check(reply.result == R::Accepted && s.lastAppliedPresetName == L"LC-1", "next wraps from the last preset to the first");
        reply = run(bridge, ControlAction::PresetPrev);
        check(reply.result == R::Accepted && s.lastAppliedPresetName == L"LC-3", "prev goes back");
        // The presets are left for the HTTP check below.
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

    static void frameGeneration(QmlPlayerBridge& bridge) {
        auto& s = state(bridge);
        QSignalSpy notices(&bridge, &QmlPlayerBridge::notice);
        allOff(bridge);
        if (!fgNode(bridge)) { check(false, "chain has a frame generation node"); return; }
        auto reply = run(bridge, ControlAction::FgMultiplierSet, 1);
        check(reply.result == R::Invalid && reply.message == QmlPlayerBridge::tr("当前补帧后端不提供 %1X").arg(1), "1X is never offered");
        reply = run(bridge, ControlAction::FgMultiplierSet, 16);
        check(reply.result == R::Invalid, "a multiplier the backend does not offer is invalid");
        const int offered = bridge.fgMultiplierChoices().value(0).toMap().value("id").toInt();
        reply = run(bridge, ControlAction::FgMultiplierSet, offered);
        check(reply.result == R::Refused && reply.message == QmlPlayerBridge::tr("补帧未开启") && !bridge.fgEnabled(),
              "setting the multiplier with FG off is refused and never turns FG on");
        reply = run(bridge, ControlAction::FgMultiplierNext);
        check(reply.result == R::Refused && !bridge.fgEnabled(), "multiplier next with FG off is refused");
        reply = run(bridge, ControlAction::FgSet, 0, false);
        check(reply.result == R::Unchanged && reply.message == QmlPlayerBridge::tr("补帧") + " · " + QmlPlayerBridge::tr("已关闭"),
              "fg off when off is unchanged");
        reply = run(bridge, ControlAction::FgSet, 0, true);
        if (reply.result == R::Accepted) {
            check(bridge.fgEnabled(), "fg on applies");
            const int current = int(s.chain.fgMultiplier);
            reply = run(bridge, ControlAction::FgMultiplierSet, current);
            check(reply.result == R::Unchanged, "the live multiplier is unchanged");
        } else {
            // No GPU runtime next to the test exe: the engine refuses FG on, with its reason.
            std::printf("  refusal (fg on): %s\n", reply.message.toUtf8().constData());
            check(reply.result == R::Refused && !reply.message.isEmpty() && !bridge.fgEnabled(),
                  "fg on refused on this machine: 409 with the reason, FG stays off");
        }
        allOff(bridge);
    }

    static void toggles(QmlPlayerBridge& bridge) {
        allOff(bridge);
        auto reply = run(bridge, ControlAction::SrSet, 0, false);
        check(reply.result == R::Unchanged && !bridge.srEnabled(), "sr off when off is unchanged");
        reply = run(bridge, ControlAction::NrSet, 0, false);
        check(reply.result == R::Unchanged && !bridge.nrAnyEnabled(), "nr off when off is unchanged");
        reply = run(bridge, ControlAction::SrSet, 0, true);
        check((reply.result == R::Accepted && bridge.srEnabled()) || (reply.result == R::Refused && !reply.message.isEmpty() && !bridge.srEnabled()),
              "sr on either applies or is refused with the reason");
        allOff(bridge);
        bridge.setCompareMode(0);
        reply = run(bridge, ControlAction::CompareSet, 0);
        check(reply.result == R::Unchanged, "compare off when off is unchanged");
        reply = run(bridge, ControlAction::CompareSet, 2);
        check(reply.result == R::Accepted && bridge.compareMode() == 2 && reply.message.contains(QmlPlayerBridge::tr("分屏")), "compare split applies");
        reply = run(bridge, ControlAction::CompareToggle);
        check(reply.result == R::Accepted && bridge.compareMode() == 0, "compare toggle turns it off");
        reply = run(bridge, ControlAction::CompareToggle);
        check(reply.result == R::Accepted && bridge.compareMode() == 2, "compare toggle brings back the last view");
        bridge.setCompareMode(0);
    }

    static void overHttp(QmlPlayerBridge& bridge, PlaybackServer& server) {
        check(server.setControlEnabled(true), "control enabled for the HTTP checks");
        auto reply = http(server, "GET", "/control/state");
        const auto st = replyJson(reply);
        check(reply.startsWith("HTTP/1.1 200 ") && st.value("ok").toBool() && st.contains("recording") && st.contains("fgMultiplierChoices"),
              "GET /control/state through the bridge has old and new keys");
        reply = http(server, "GET", "/control/presets");
        check(reply.startsWith("HTTP/1.1 200 ") && replyJson(reply).value("items").toArray().size() == 3, "GET /control/presets through the bridge");
        reply = http(server, "POST", "/control/preset", R"({"name":"LC-1"})");
        check(reply.startsWith("HTTP/1.1 202 ") && state(bridge).lastAppliedPresetName == L"LC-1", "POST /control/preset by name");
        reply = http(server, "POST", "/control/fg/multiplier", R"({"value":1})");
        check(reply.startsWith("HTTP/1.1 400 ") && replyJson(reply).value("error").toString() == "invalid" &&
                  !replyJson(reply).value("message").toString().isEmpty(),
              "an unoffered multiplier is 400 invalid with the reason");
        reply = http(server, "POST", "/control/compare", R"({"mode":1})");
        check(reply.startsWith("HTTP/1.1 202 ") && bridge.compareMode() == 1, "POST /control/compare");
        reply = http(server, "POST", "/control/compare/toggle", "{}");
        check(reply.startsWith("HTTP/1.1 202 ") && bridge.compareMode() == 0, "POST /control/compare/toggle with {}");
        reply = http(server, "POST", "/control/screenshot");
        check(reply.contains(R"({"ok":false,"error":"capture unavailable"})") || reply.contains(R"({"ok":false,"error":"capture busy"})") ||
                  reply.startsWith("HTTP/1.1 202 "),
              "a capture route still answers with its original literal");
        server.setControlEnabled(false);
    }
};
}  // namespace veyra::ui

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    char disableUpdate[] = "--portable-update-probe";
    char* appArgs[] = {argv[0], argv[1], disableUpdate, nullptr};
    int appArgCount = 3;
    QApplication app(appArgCount, appArgs);
    const auto root = QString::fromLocal8Bit(argv[1]);
    if (!QDir::isAbsolutePath(root) || QDir(root).exists() || !QDir().mkpath(root)) return 2;
    const QString profile = root + "/profile";
    QDir().mkpath(profile);
    const std::filesystem::path dataDir(profile.toStdWString());
    auto engine = std::make_unique<veyra::engine::EngineController>();
    using T = veyra::ui::LocalControlBridgeTest;
    using veyra::ui::QmlPlayerBridge;
    {
        veyra::ui::PlaybackServer server([](const QString&) {});
        QmlPlayerBridge bridge(*engine, dataDir);
        check(server.listen(0), "server listens");
        bridge.attachLocalCaptureControl(server);
        pump(10);
        check(!server.controlEnabled(), "control is off at launch by default");
        T::stateKeys(bridge);
        T::presets(bridge);
        T::frameGeneration(bridge);
        T::toggles(bridge);
        T::overHttp(bridge, server);
        // The credential lives in memory only: no file of the profile contains it.
        check(server.setControlEnabled(true) && !server.controlToken().isEmpty(), "control enabled with a token");
        int files = 0;
        bool leaked = false;
        QDirIterator it(profile, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile f(it.next());
            if (!f.open(QIODevice::ReadOnly)) continue;
            ++files;
            leaked |= f.readAll().contains(server.controlToken());
        }
        check(files > 0 && !leaked, "the credential is in no file of the data directory");
    }
    std::printf("%s local control bridge assertions=%d failures=%d\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
