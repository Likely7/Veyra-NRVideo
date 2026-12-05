#include "veyra/ui/LocalIpcServer.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <iostream>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int failed = 0;
    int checks = 0;
    auto check = [&](bool ok, const char* name) {
        ++checks;
        if (!ok) {
            ++failed;
            std::cerr << "FAIL: " << name << "\n";
        }
    };

    // 1. resolvePipeName precedence: CLI > VEYRA_IPC_NAME > default
    qunsetenv("VEYRA_IPC_NAME");
    check(veyra::ui::LocalIpcServer::resolvePipeName() == QLatin1String("veyra-qml-ipc"), "default pipe name");
    qputenv("VEYRA_IPC_NAME", "env-pipe");
    check(veyra::ui::LocalIpcServer::resolvePipeName() == QLatin1String("env-pipe"), "env pipe name");
    check(veyra::ui::LocalIpcServer::resolvePipeName(QStringLiteral("cli-pipe")) == QLatin1String("cli-pipe"),
          "cli overrides env");
    qunsetenv("VEYRA_IPC_NAME");

    const QString pipeName =
        QStringLiteral("veyra-ipc-unit-test-%1").arg(QCoreApplication::applicationPid());

    // 2. tryForwardOpen returns false when no server is listening
    check(!veyra::ui::LocalIpcServer::tryForwardOpen(pipeName, QStringLiteral("Z:\\movie.mkv"), 12.5, {}, 200),
          "tryForwardOpen returns false without server");

    // 3. Start LocalIpcServer with a command handler
    QJsonObject lastOpen;
    int commandCount = 0;
    veyra::ui::LocalIpcServer server([&](const QJsonObject& req) -> QJsonObject {
        ++commandCount;
        const QString cmd = req.value(QStringLiteral("cmd")).toString();
        if (cmd == QLatin1String("ping")) {
            return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("cmd"), QStringLiteral("ping")}};
        }
        if (cmd == QLatin1String("open")) {
            lastOpen = req;
            return QJsonObject{
                {QStringLiteral("ok"), true},
                {QStringLiteral("cmd"), QStringLiteral("open")},
                {QStringLiteral("path"), req.value(QStringLiteral("path"))},
            };
        }
        if (cmd == QLatin1String("status")) {
            return QJsonObject{
                {QStringLiteral("ok"), true},
                {QStringLiteral("state"), QStringLiteral("playing")},
                {QStringLiteral("positionSec"), 42.5},
                {QStringLiteral("durationSec"), 120.0},
                {QStringLiteral("paused"), false},
            };
        }
        return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("unknown")}};
    });
    check(server.listen(pipeName) && server.isListening(), "server listen");

    auto sendRaw = [&](const QByteArray& bytes, bool fragmented = false) -> QByteArray {
        QLocalSocket sock;
        QEventLoop loop;
        QByteArray reply;
        QObject::connect(&sock, &QLocalSocket::connected, &loop, [&] {
            if (fragmented) {
                sock.write(bytes.left(7));
                QTimer::singleShot(10, &sock, [&] { sock.write(bytes.mid(7)); });
            } else {
                sock.write(bytes);
            }
        });
        QObject::connect(&sock, &QLocalSocket::readyRead, &loop, [&] {
            reply += sock.readAll();
            if (reply.contains('\n')) loop.quit();
        });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        sock.connectToServer(pipeName);
        loop.exec();
        sock.disconnectFromServer();
        app.processEvents();
        return reply;
    };

    // 4. Fragmented NDJSON ping
    {
        const QByteArray r = sendRaw("{\"cmd\":\"ping\"}\n", true);
        const QJsonObject obj = QJsonDocument::fromJson(r.trimmed()).object();
        check(obj.value(QStringLiteral("ok")).toBool() && obj.value(QStringLiteral("cmd")) == QLatin1String("ping"),
              "fragmented ping");
    }

    // 5. Status query
    {
        const QByteArray r = sendRaw("{\"cmd\":\"status\"}\n");
        const QJsonObject obj = QJsonDocument::fromJson(r.trimmed()).object();
        check(obj.value(QStringLiteral("ok")).toBool() &&
                  obj.value(QStringLiteral("state")) == QLatin1String("playing") &&
                  obj.value(QStringLiteral("positionSec")).toDouble() == 42.5,
              "status response");
    }

    // 6. Invalid JSON is rejected without reaching handler
    {
        const int before = commandCount;
        const QByteArray r = sendRaw("{not-json\n");
        const QJsonObject obj = QJsonDocument::fromJson(r.trimmed()).object();
        check(!obj.value(QStringLiteral("ok")).toBool() && commandCount == before, "invalid json rejected");
    }

    // 7. tryForwardOpen from a worker thread while server event loop runs
    {
        std::atomic<bool> forwarded{false};
        QEventLoop loop;
        QThread* worker = QThread::create([&] {
            forwarded.store(veyra::ui::LocalIpcServer::tryForwardOpen(
                pipeName, QStringLiteral("Z:\\Show\\S01E01.mkv"), 33.5, QStringLiteral("Z:\\Show\\S01E01.srt"), 2000));
        });
        QObject::connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        worker->start();
        loop.exec();
        worker->wait();
        delete worker;

        check(forwarded.load(), "tryForwardOpen succeeded");
        check(lastOpen.value(QStringLiteral("path")) == QLatin1String("Z:\\Show\\S01E01.mkv"), "forwarded path");
        check(lastOpen.value(QStringLiteral("startPositionSec")).toDouble() == 33.5, "forwarded startPositionSec");
        check(lastOpen.value(QStringLiteral("subtitlePath")) == QLatin1String("Z:\\Show\\S01E01.srt"),
              "forwarded subtitlePath");
        check(lastOpen.value(QStringLiteral("activate")).toBool(), "forwarded activate");
    }

    server.close();
    check(!server.isListening(), "server close");

    std::cout << "LocalIpcServerTests: " << (checks - failed) << "/" << checks << " passed\n";
    return failed == 0 ? 0 : 1;
}
