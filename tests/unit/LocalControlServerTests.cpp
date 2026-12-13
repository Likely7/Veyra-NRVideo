// The local control routes beyond capture (presets, frame generation, SR, NR,
// compare) at the HTTP layer: schema, status codes, auth, revocation, limits.
// PlaybackServerTests.cpp keeps covering the original routes, unchanged.
#include "veyra/ui/PlaybackServer.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QTcpSocket>
#include <QTimer>
#include <iostream>

using veyra::ui::CaptureControlAction;
using veyra::ui::CaptureControlResult;
using veyra::ui::ControlAction;
using veyra::ui::ControlCommand;
using veyra::ui::ControlReply;
using veyra::ui::PlaybackServer;

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int failed = 0, checks = 0;
    auto check = [&](bool ok, const char* name) { ++checks; if (!ok) { ++failed; std::cerr << "FAIL " << name << "\n"; } };

    QList<ControlCommand> commands;
    CaptureControlResult next = CaptureControlResult::Accepted;
    QString nextMessage;
    int stateReads = 0, presetReads = 0;
    PlaybackServer server([](const QString&) {});
    if (!server.listen(0)) return 1;
    server.setCommandHandlers([&](const ControlCommand& command) {
        commands.append(command);
        return ControlReply{next, nextMessage};
    }, [&] { ++stateReads; return QJsonObject{{"recording", false}, {"fgMultiplier", 2}}; },
       [&] { ++presetReads; return QJsonObject{{"current", "A"}, {"mode", "list"},
                                                {"items", QJsonArray{QJsonObject{{"index", 0}, {"name", "A"}}}}}; });

    const QByteArray host = "127.0.0.1:" + QByteArray::number(server.serverPort());
    const auto request = [&](const QByteArray& bytes) {
        QTcpSocket socket; QEventLoop loop; QByteArray reply;
        QObject::connect(&socket, &QTcpSocket::connected, &loop, [&] { socket.write(bytes); });
        QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&] { reply += socket.readAll(); });
        QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        socket.connectToHost("127.0.0.1", server.serverPort()); loop.exec();
        app.processEvents(); return reply;
    };
    const auto wait = [](int ms) { QEventLoop loop; QTimer::singleShot(ms, &loop, &QEventLoop::quit); loop.exec(); };
    QByteArray bearer;
    // A write with the current token after the write limit has passed.
    const auto call = [&](const QByteArray& method, const QByteArray& path, const QByteArray& body = {},
                          const QByteArray& extra = {}, bool json = true) {
        wait(330);
        QByteArray head = method + " " + path + " HTTP/1.1\r\nHost: " + host + "\r\n" + bearer + extra;
        if (!body.isEmpty() && json) head += "Content-Type: application/json\r\n";
        return request(head + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    };
    const auto status = [](const QByteArray& reply, int code) { return reply.startsWith("HTTP/1.1 " + QByteArray::number(code) + " "); };

    // Off until enabled; the token is required.
    check(status(call("POST", "/control/preset/next"), 404) && commands.isEmpty(), "disabled: new routes are not found");
    check(status(call("GET", "/control/presets"), 404) && presetReads == 0, "disabled: presets are not found");
    check(server.setControlEnabled(true), "enable");
    check(status(call("POST", "/control/preset/next"), 403) && commands.isEmpty(), "no token: refused");
    bearer = "Authorization: Bearer wrong\r\n";
    check(status(call("POST", "/control/fg", R"({"enabled":true})"), 403) && commands.isEmpty(), "wrong token: refused");
    bearer = "Authorization: Bearer " + server.controlToken() + "\r\n";
    check(status(call("POST", "/control/sr", R"({"enabled":true})", "Origin: https://example.invalid\r\n"), 403), "browser origin refused");
    check(status(call("POST", "/control/sr", R"({"enabled":true})", "Sec-Fetch-Mode: cors\r\n"), 403), "fetch metadata refused");
    check(commands.isEmpty(), "security rejections never dispatch");

    // Every route reaches the handler with its typed parameters.
    struct Case { QByteArray path, body; ControlAction action; int index; QString name; bool enabled; int value; };
    const QList<Case> cases{
        {"/control/preset", R"({"index":3})", ControlAction::PresetSelect, 3, {}, false, 0},
        {"/control/preset", R"({"name":"  Night gaming "})", ControlAction::PresetSelect, -1, "  Night gaming ", false, 0},
        {"/control/preset", R"({"name":"夜间游戏"})", ControlAction::PresetSelect, -1, QString::fromUtf8("夜间游戏"), false, 0},
        {"/control/preset/next", {}, ControlAction::PresetNext, -1, {}, false, 0},
        {"/control/preset/prev", "{}", ControlAction::PresetPrev, -1, {}, false, 0},
        {"/control/fg", R"({"enabled":true})", ControlAction::FgSet, -1, {}, true, 0},
        {"/control/fg", R"({"enabled":false})", ControlAction::FgSet, -1, {}, false, 0},
        {"/control/fg/multiplier", R"({"value":3})", ControlAction::FgMultiplierSet, -1, {}, false, 3},
        {"/control/fg/multiplier/next", {}, ControlAction::FgMultiplierNext, -1, {}, false, 0},
        {"/control/sr", R"({"enabled":true})", ControlAction::SrSet, -1, {}, true, 0},
        {"/control/nr", R"({"enabled":false})", ControlAction::NrSet, -1, {}, false, 0},
        {"/control/compare", R"({"mode":2})", ControlAction::CompareSet, -1, {}, false, 2},
        {"/control/compare", R"({"mode":0})", ControlAction::CompareSet, -1, {}, false, 0},
        {"/control/compare/toggle", {}, ControlAction::CompareToggle, -1, {}, false, 0},
    };
    for (const auto& c : cases) {
        commands.clear();
        const auto reply = call("POST", c.path, c.body);
        const bool typed = commands.size() == 1 && commands[0].action == c.action && commands[0].index == c.index &&
                           commands[0].name == c.name && commands[0].enabled == c.enabled && commands[0].value == c.value;
        check(status(reply, 202) && reply.contains(R"("result":"accepted")") && typed, ("route " + c.path + " " + c.body).constData());
    }

    // Results map onto the existing status codes and carry the notice text.
    commands.clear();
    next = CaptureControlResult::Unchanged; nextMessage = "FG · On";
    auto reply = call("POST", "/control/fg", R"({"enabled":true})");
    check(status(reply, 200) && reply.contains(R"("result":"unchanged")") && reply.contains(R"("message":"FG · On")"), "unchanged is 200 with message");
    next = CaptureControlResult::Refused; nextMessage = "Frame Gen is off";
    reply = call("POST", "/control/fg/multiplier", R"({"value":4})");
    check(status(reply, 409) && reply.contains(R"("error":"refused")") && reply.contains("Frame Gen is off"), "refused is 409 with reason");
    next = CaptureControlResult::Invalid; nextMessage = "not offered";
    reply = call("POST", "/control/fg/multiplier", R"({"value":7})");
    check(status(reply, 400) && reply.contains(R"("error":"invalid")") && reply.contains("not offered"), "application-level invalid is 400");
    next = CaptureControlResult::Refused; nextMessage = QString(600, QChar(u'x'));
    reply = call("POST", "/control/fg/multiplier/next");
    check(status(reply, 409) && reply.contains(QByteArray(512, 'x') + "\"") && !reply.contains(QByteArray(513, 'x')), "messages are capped at 512 characters");
    next = CaptureControlResult::Unavailable; nextMessage.clear();
    check(call("POST", "/control/compare/toggle").contains(R"("error":"unavailable")"), "unavailable is 409 with its code");
    next = CaptureControlResult::Busy; nextMessage.clear();
    check(status(call("POST", "/control/preset/next"), 409) && call("POST", "/control/preset/next").contains(R"("error":"busy")"), "busy is 409");
    next = CaptureControlResult::Accepted;
    reply = call("POST", "/control/screenshot");
    check(status(reply, 202) && reply.contains(R"({"ok":true,"result":"accepted"})"), "capture route through the command handler keeps its reply");
    check(commands.last().action == ControlAction::Screenshot, "capture route dispatches as a typed command");

    // Strict schema: unknown fields, wrong types, both or neither selector, bad JSON.
    commands.clear();
    const QList<std::pair<QByteArray, QByteArray>> invalid{
        {"/control/preset", R"({"index":1,"name":"A"})"},
        {"/control/preset", R"({"index":"1"})"},
        {"/control/preset", R"({"index":1.5})"},
        {"/control/preset", R"({"index":-1})"},
        {"/control/preset", R"({"name":""})"},
        {"/control/preset", R"({"name":"a\u0007b"})"},
        {"/control/preset", R"({"name":7})"},
        {"/control/preset", R"({"slot":1})"},
        {"/control/preset", "{}"},
        {"/control/preset", R"(["index",1])"},
        {"/control/preset", "{bad"},
        {"/control/fg", R"({"enabled":1})"},
        {"/control/fg", R"({"enabled":"true"})"},
        {"/control/fg", R"({"enabled":true,"extra":1})"},
        {"/control/sr", R"({"on":true})"},
        {"/control/nr", "null"},
        {"/control/fg/multiplier", R"({"value":"3"})"},
        {"/control/fg/multiplier", R"({"value":2.5})"},
        {"/control/fg/multiplier", R"({"value":0})"},
        {"/control/fg/multiplier", R"({"value":17})"},
        {"/control/fg/multiplier", R"({"multiplier":3})"},
        {"/control/compare", R"({"mode":3})"},
        {"/control/compare", R"({"mode":-1})"},
        {"/control/compare", R"({"mode":true})"},
        {"/control/preset/next", R"({"step":2})"},
        {"/control/compare/toggle", R"({"mode":1})"},
    };
    for (const auto& [path, body] : invalid)
        check(status(call("POST", path, body), 400), ("schema rejects " + path + " " + body).constData());
    check(status(call("POST", "/control/preset"), 400), "a route with parameters refuses an empty body");
    check(status(call("POST", "/control/fg"), 400), "fg refuses an empty body");
    check(status(call("POST", "/control/fg", R"({"enabled":true})", {}, false), 415), "a body needs application/json");
    check(status(call("POST", "/control/preset", R"({"name":")" + QByteArray(257, 'a') + R"("})"), 400), "preset names are bounded");
    check(status(call("POST", "/control/preset", R"({"name":")" + QByteArray(256, 'a') + R"("})"), 202), "a 256-character name fits");
    check(status(call("POST", "/control/preset", R"({"name":")" + QByteArray(520, 'a') + R"("})"), 413), "body over 512 bytes is too large");
    check(status(call("POST", "/control/screenshot", QByteArray(129, ' ')), 413), "capture routes keep the 128-byte limit");
    check(status(call("POST", "/control/fg/toggle"), 404) && status(call("GET", "/control/fg"), 404), "unknown routes and methods are not found");
    // Names count in UTF-8 bytes against the 512-byte body: 160 CJK characters fit, 170 do not.
    const QByteArray cjk = QString(160, QChar(0x5747)).toUtf8(), longer = QString(170, QChar(0x5747)).toUtf8();
    check(status(call("POST", "/control/preset", R"({"name":")" + cjk + R"("})"), 202) && commands.last().name.size() == 160, "a 160-character CJK name fits");
    check(status(call("POST", "/control/preset", R"({"name":")" + longer + R"("})"), 413), "a CJK name over the body limit is too large");
    check(commands.size() == 2, "rejections never dispatch");

    // Error codes of the new routes come from a closed set; the capture routes keep their text.
    check(call("POST", "/control/fg", "{bad").contains(R"("error":"bad_json")"), "code: bad_json");
    check(call("POST", "/control/fg", R"({"enabled":1})").contains(R"("error":"invalid_parameters")"), "code: invalid_parameters");
    check(call("POST", "/control/fg").contains(R"("error":"missing_parameters")"), "code: missing_parameters");
    check(call("POST", "/control/fg", R"({"enabled":true})", {}, false).contains(R"("error":"unsupported_media_type")"), "code: unsupported_media_type");
    check(call("POST", "/control/fg", QByteArray(513, ' ')).contains(R"("error":"too_large")"), "code: too_large");
    check(call("POST", "/control/screenshot", "{bad").contains(R"({"ok":false,"error":"control does not take parameters"})"), "capture: bad JSON keeps its text");
    check(call("POST", "/control/screenshot", "{}", {}, false).contains(R"({"ok":false,"error":"expected application/json"})"), "capture: 415 keeps its text");
    check(call("POST", "/control/screenshot", QByteArray(129, ' ')).contains(R"({"ok":false,"error":"control body too large"})"), "capture: 413 keeps its text");
    check(commands.size() == 2, "error replies never dispatch");

    // Reads: presets, the extended state, one shared read limiter.
    wait(300);
    reply = call("GET", "/control/presets");
    check(status(reply, 200) && reply.contains(R"("items":[{"index":0,"name":"A"}])") && reply.contains(R"("ok":true)") && presetReads == 1, "presets listing");
    check(status(call("GET", "/control/state", {}, {}, true), 200) && stateReads == 1, "state after the read interval");
    {
        QByteArray head = "GET /control/presets HTTP/1.1\r\nHost: " + host + "\r\n" + bearer + "Content-Length: 0\r\n\r\n";
        check(status(request(head), 429), "presets share the 250 ms read limit with state");
    }
    check(status(call("GET", "/control/presets", "{}"), 400), "reads take no body");
    check(call("GET", "/control/state", "{}").contains(R"({"ok":false,"error":"unexpected body"})"), "state with a body keeps its 400");

    // Writes: one every 300 ms, one in flight.
    {
        commands.clear();
        const QByteArray head = "POST /control/preset/next HTTP/1.1\r\nHost: " + host + "\r\n" + bearer + "Content-Length: 0\r\n\r\n";
        wait(330);
        const auto first = request(head), second = request(head);
        check(status(first, 202) && status(second, 429) && commands.size() == 1, "write burst is limited");
        check(second.contains(R"("error":"rate_limited")"), "code: rate_limited");
    }

    // Disable revokes; re-enable rotates; the old token stops working.
    const auto old = bearer;
    check(server.setControlEnabled(false) && server.controlToken().isEmpty(), "disable clears the token");
    check(status(call("POST", "/control/sr", R"({"enabled":true})"), 404), "disabled after enable: not found");
    check(server.setControlEnabled(true), "re-enable");
    check(status(call("POST", "/control/sr", R"({"enabled":true})"), 403), "revoked token refused");
    bearer = "Authorization: Bearer " + server.controlToken() + "\r\n";
    check(status(call("POST", "/control/sr", R"({"enabled":true})"), 202) && old != bearer, "the new token works");

    // A token revoked while a command waits for the UI thread: answered 403, never dispatched.
    // The filter sees the queued dispatch (a meta-call event to the server) before it runs.
    {
        struct Revoker : QObject {
            PlaybackServer* target = nullptr;
            bool armed = false;
            bool eventFilter(QObject*, QEvent* event) override {
                if (armed && event->type() == QEvent::MetaCall) { armed = false; target->setControlEnabled(false); }
                return false;
            }
        } revoker;
        revoker.target = &server;
        server.installEventFilter(&revoker);
        commands.clear();
        revoker.armed = true;
        const auto answer = call("POST", "/control/preset/next");
        server.removeEventFilter(&revoker);
        check(status(answer, 403) && answer.contains("control authorization revoked") && commands.isEmpty(),
              "a command queued before revocation is refused, not run");
        check(!server.controlEnabled(), "revocation took effect");
    }

    // A capture-only handler (the original API) still answers 404 on the new routes.
    PlaybackServer legacy([](const QString&) {});
    if (!legacy.listen(0)) return 1;
    int legacyCalls = 0;
    legacy.setControlHandlers([&](CaptureControlAction) { ++legacyCalls; return CaptureControlResult::Accepted; },
                              [] { return QJsonObject{{"recording", false}}; });
    legacy.setControlEnabled(true);
    const QByteArray legacyHost = "127.0.0.1:" + QByteArray::number(legacy.serverPort());
    const auto legacyCall = [&](const QByteArray& method, const QByteArray& path) {
        wait(330);
        QTcpSocket socket; QEventLoop loop; QByteArray answer;
        const QByteArray bytes = method + " " + path + " HTTP/1.1\r\nHost: " + legacyHost + "\r\nAuthorization: Bearer " +
                                 legacy.controlToken() + "\r\nContent-Length: 0\r\n\r\n";
        QObject::connect(&socket, &QTcpSocket::connected, &loop, [&] { socket.write(bytes); });
        QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&] { answer += socket.readAll(); });
        QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        socket.connectToHost("127.0.0.1", legacy.serverPort()); loop.exec();
        return answer;
    };
    check(status(legacyCall("POST", "/control/preset/next"), 404) && legacyCalls == 0, "capture-only handler: new write routes 404");
    check(status(legacyCall("GET", "/control/presets"), 404), "capture-only handler: presets 404");
    check(status(legacyCall("POST", "/control/screenshot"), 202) && legacyCalls == 1, "capture-only handler: capture routes work");

    std::cout << checks << " checks, " << failed << " failures\n";
    return failed ? 1 : 0;
}
