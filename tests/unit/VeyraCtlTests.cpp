// veyra-ctl.exe (tools/veyra-control/veyra-ctl.cpp) against a real PlaybackServer:
// each command reaches the right route with the right parameters, exit codes
// follow the documented contract, and control.json is trusted only when valid.
#include "veyra/ui/PlaybackServer.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <vector>

#include <windows.h>

using veyra::ui::CaptureControlResult;
using veyra::ui::ControlAction;
using veyra::ui::ControlCommand;
using veyra::ui::ControlReply;
using veyra::ui::PlaybackServer;

namespace {
struct Run {
    int code = -1;
    QString out, err;
};

// New files belong to this user even when the test runs elevated (the default owner
// is then Administrators, which the helper rightly refuses).
bool ownNewFiles() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_DEFAULT, &token)) return false;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<unsigned char> user(size);
    bool ok = size && GetTokenInformation(token, TokenUser, user.data(), size, &size);
    if (ok) {
        TOKEN_OWNER owner{reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid};
        ok = SetTokenInformation(token, TokenOwner, &owner, sizeof(owner));
    }
    CloseHandle(token);
    return ok;
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int failed = 0, checks = 0;
    auto check = [&](bool ok, const QString& name) {
        ++checks;
        if (!ok) { ++failed; std::cerr << "FAIL " << name.toStdString() << "\n"; }
    };
    const QString exe = QCoreApplication::applicationDirPath() + "/veyra-ctl.exe";
    const QString exeW = QCoreApplication::applicationDirPath() + "/veyra-ctlw.exe";
    if (!QFile::exists(exe) || !QFile::exists(exeW)) { std::cerr << "veyra-ctl.exe / veyra-ctlw.exe not next to the test\n"; return 1; }

    check(ownNewFiles(), "new files are owned by this user");

    QList<ControlCommand> commands;
    CaptureControlResult next = CaptureControlResult::Accepted;
    QString nextMessage;
    PlaybackServer server([](const QString&) {});
    if (!server.listen(0)) return 1;
    server.setCommandHandlers([&](const ControlCommand& c) { commands.append(c); return ControlReply{next, nextMessage}; },
                              [] { return QJsonObject{{"recording", false}, {"fgMultiplier", 3}, {"preset", QString::fromUtf8("均衡")}}; },
                              [] {
                                  return QJsonObject{{"current", "A"}, {"mode", "list"},
                                                     {"items", QJsonArray{QJsonObject{{"index", 0}, {"name", "A"}, {"label", "A"}}}}};
                              });

    QTemporaryDir dir;
    const QString file = dir.filePath("control.json");
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const QString started = QString::number((quint64(created.dwHighDateTime) << 32) | created.dwLowDateTime);
    const auto writeControl = [&](const QString& endpoint, const QByteArray& token, qint64 pid, const QString& start) {
        QFile f(file);
        f.open(QIODevice::WriteOnly | QIODevice::Truncate);
        f.write(QStringLiteral(R"({"endpoint":"%1","token":"%2","pid":%3,"started":"%4","version":1})")
                    .arg(endpoint, QString::fromLatin1(token)).arg(pid).arg(start).toUtf8());
    };
    const QString endpoint = QStringLiteral("http://127.0.0.1:%1/control/").arg(server.serverPort());

    // Runs the exe while this thread keeps serving (the server lives on this event loop).
    const auto ctl = [&](QStringList args, bool withFile = true, const QString& program = {}) {
        QEventLoop wait; QTimer::singleShot(330, &wait, &QEventLoop::quit); wait.exec();  // past the write limit
        if (withFile) args << "-ControlFile" << file;
        QProcess p;
        QEventLoop loop;
        QObject::connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&p, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        p.start(program.isEmpty() ? exe : program, args);
        loop.exec();
        Run r;
        r.code = p.state() == QProcess::NotRunning && p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
        r.out = QString::fromUtf8(p.readAllStandardOutput());
        r.err = QString::fromUtf8(p.readAllStandardError());
        return r;
    };

    check(ctl({"bogus"}).code == 3, "unknown command: usage, exit 3");
    check(ctl({"sr", "maybe"}).code == 3, "bad on/off: exit 3");
    writeControl(endpoint, "x", qint64(GetCurrentProcessId()), started);
    check(ctl({"preset", "next"}).code == 2, "control off: exit 2");
    check(server.setControlEnabled(true), "enable");
    writeControl(endpoint, "wrong", qint64(GetCurrentProcessId()), started);
    check(ctl({"preset", "next"}).code == 2 && commands.isEmpty(), "wrong token: exit 2, nothing dispatched");
    writeControl(endpoint, server.controlToken(), qint64(GetCurrentProcessId()), started);

    struct Case { QStringList args; ControlAction action; int index; QString name; bool enabled; int value; };
    const QList<Case> cases{
        {{"preset", "next"}, ControlAction::PresetNext, -1, {}, false, 0},
        {{"PRESET", "Prev"}, ControlAction::PresetPrev, -1, {}, false, 0},
        {{"preset", "3"}, ControlAction::PresetSelect, 3, {}, false, 0},
        {{"preset", "007"}, ControlAction::PresetSelect, 7, {}, false, 0},
        {{"preset", " Night gaming "}, ControlAction::PresetSelect, -1, "Night gaming", false, 0},
        {{"preset", "Night", "gaming"}, ControlAction::PresetSelect, -1, "Night gaming", false, 0},
        {{"preset", "-Name", QString::fromUtf8("均衡")}, ControlAction::PresetSelect, -1, QString::fromUtf8("均衡"), false, 0},
        {{"preset", "-Name", " 1080 "}, ControlAction::PresetSelect, -1, " 1080 ", false, 0},
        {{"preset", "-Index", "2"}, ControlAction::PresetSelect, 2, {}, false, 0},
        {{"preset", "-Name", "say \"hi\"\\"}, ControlAction::PresetSelect, -1, "say \"hi\"\\", false, 0},
        {{"fg", "on"}, ControlAction::FgSet, -1, {}, true, 0},
        {{"fg", "off"}, ControlAction::FgSet, -1, {}, false, 0},
        {{"fg", "cycle"}, ControlAction::FgMultiplierNext, -1, {}, false, 0},
        {{"fg", "3"}, ControlAction::FgMultiplierSet, -1, {}, false, 3},
        {{"fg", "4x"}, ControlAction::FgMultiplierSet, -1, {}, false, 4},
        {{"sr", "on"}, ControlAction::SrSet, -1, {}, true, 0},
        {{"nr", "off"}, ControlAction::NrSet, -1, {}, false, 0},
        {{"compare", "toggle"}, ControlAction::CompareToggle, -1, {}, false, 0},
        {{"compare", "split"}, ControlAction::CompareSet, -1, {}, false, 2},
        {{"compare", "1"}, ControlAction::CompareSet, -1, {}, false, 1},
        {{"screenshot"}, ControlAction::Screenshot, -1, {}, false, 0},
        {{"record", "start"}, ControlAction::RecordStart, -1, {}, false, 0},
        {{"replay", "save"}, ControlAction::ReplaySave, -1, {}, false, 0},
    };
    nextMessage = "done";
    for (const auto& c : cases) {
        commands.clear();
        const auto r = ctl(c.args);
        const bool typed = commands.size() == 1 && commands[0].action == c.action && commands[0].index == c.index &&
                           commands[0].name == c.name && commands[0].enabled == c.enabled && commands[0].value == c.value;
        check(r.code == 0 && typed && r.out.startsWith("accepted"), "command " + c.args.join(' ') + " (exit " + QString::number(r.code) + ", " + r.err.trimmed() + ")");
    }

    next = CaptureControlResult::Unchanged; nextMessage = QString::fromUtf8("补帧 3X");
    auto r = ctl({"fg", "3"});
    check(r.code == 0 && r.out.trimmed() == QString::fromUtf8("unchanged: 补帧 3X"), "unchanged: exit 0 with the message (UTF-8)");
    next = CaptureControlResult::Refused; nextMessage = "Frame Gen is off";
    r = ctl({"fg", "cycle"});
    check(r.code == 1 && r.err.contains("Refused (409): Frame Gen is off"), "refused: exit 1 with the reason");
    next = CaptureControlResult::Invalid; nextMessage = "not offered";
    r = ctl({"fg", "9"});
    check(r.code == 1 && r.err.contains("Refused (400): not offered"), "invalid: exit 1 with the reason");
    // The windowless build prints the same reply (here to a pipe, as UTF-8).
    next = CaptureControlResult::Unchanged; nextMessage = QString::fromUtf8("补帧 3X");
    r = ctl({"fg", "3"}, true, exeW);
    check(r.code == 0 && r.out.trimmed() == QString::fromUtf8("unchanged: 补帧 3X"), "veyra-ctlw: same reply and exit code");
    // Text from Veyra is printed as text: control characters become '?'.
    next = CaptureControlResult::Accepted; nextMessage = QString::fromUtf8("a\x1b[31mb\x07" "c");
    r = ctl({"compare", "toggle"});
    check(r.code == 0 && r.out.trimmed() == "accepted: a?[31mb?c", "control characters in a reply are not printed raw");
    check(ctl({"screenshot", "now"}).code == 3, "screenshot takes no argument: exit 3");
    next = CaptureControlResult::Accepted; nextMessage.clear();
    r = ctl({"fg", "3", "-Json"});
    check(r.code == 0 && r.out.contains(R"("result":"accepted")"), "-Json prints the reply");

    r = ctl({"state"});
    check(r.code == 0 && r.out.contains("fgMultiplier") && r.out.contains(QString::fromUtf8("均衡")), "state prints the fields");
    r = ctl({"presets"});
    check(r.code == 0 && r.out.contains("Current: A") && r.out.contains("   0  A"), "presets lists index and name");

    // Untrusted or stale files: exit 2 and nothing sent.
    commands.clear();
    writeControl("http://evil.example:80/control/", server.controlToken(), qint64(GetCurrentProcessId()), started);
    check(ctl({"preset", "next"}).code == 2, "a non-loopback endpoint is refused");
    // Spellings that would reach this very server if accepted: refused before sending.
    for (const QString& other : {QStringLiteral("http://localhost:%1/control/"), QStringLiteral("http://127.0.0.1:%1/control/x/"),
                                 QStringLiteral("http://127.0.0.1:%1/control"), QStringLiteral("HTTP://127.0.0.1:%1/control/")}) {
        writeControl(other.arg(server.serverPort()), server.controlToken(), qint64(GetCurrentProcessId()), started);
        r = ctl({"preset", "next"});
        check(r.code == 2 && r.err.contains("unexpected endpoint"), "endpoint refused: " + other);
    }
    // A pid of another account (System) cannot be queried: treated as left over.
    writeControl(endpoint, server.controlToken(), 4, started);
    check(ctl({"preset", "next"}).code == 2, "a pid that cannot be queried is a left-over file");
    writeControl(endpoint, server.controlToken(), 4294967290LL, started);
    check(ctl({"preset", "next"}).code == 2, "an impossible pid is a left-over file");
    writeControl(endpoint, server.controlToken(), qint64(GetCurrentProcessId()), "1");
    check(ctl({"preset", "next"}).code == 2, "a reused pid (other start time) is a left-over file");
    check(ctl({"preset", "next", "-ControlFile", dir.filePath("missing.json")}, false).code == 2, "a missing file: exit 2");
    // A Windows file, owned by the system: refused for its owner, before it is parsed.
    r = ctl({"preset", "next", "-ControlFile", qEnvironmentVariable("SystemRoot") + "/win.ini"}, false);
    check(r.code == 2 && r.err.contains("not owned by your account"), "a file another account owns is refused");
    check(commands.isEmpty(), "nothing was sent for untrusted files");

    // A burst within the write limit: the second call retries once and succeeds.
    writeControl(endpoint, server.controlToken(), qint64(GetCurrentProcessId()), started);
    commands.clear();
    {
        QProcess a, b;
        QEventLoop loop;
        int done = 0;
        for (auto* p : {&a, &b}) QObject::connect(p, &QProcess::finished, &loop, [&] { if (++done == 2) loop.quit(); });
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        QEventLoop gap; QTimer::singleShot(330, &gap, &QEventLoop::quit); gap.exec();
        a.start(exe, {"preset", "next", "-ControlFile", file});
        b.start(exe, {"preset", "prev", "-ControlFile", file});
        loop.exec();
        check(a.exitCode() == 0 && b.exitCode() == 0 && commands.size() == 2, "a burst of two presses both land (one retry after 429)");
    }

    std::cout << checks << " checks, " << failed << " failures\n";
    return failed ? 1 : 0;
}
