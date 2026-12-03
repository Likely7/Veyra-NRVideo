#include "veyra/ui/LocalIpcServer.h"

#include "veyra/Log.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocalSocket>

#include <algorithm>
#include <format>
#include <memory>

namespace veyra::ui {

namespace {
constexpr qsizetype kMaxLineBytes = 64 * 1024;
constexpr unsigned kMaxActiveClients = 16;

QByteArray encodeJsonLine(const QJsonObject& obj) {
    QByteArray out = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    out.append('\n');
    return out;
}

QJsonObject errorResponse(const QString& message) {
    return QJsonObject{
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), message},
    };
}
} // namespace

LocalIpcServer::LocalIpcServer(CommandHandler handler, QObject* parent)
    : QObject(parent), handler_(std::move(handler)) {
    connect(&server_, &QLocalServer::newConnection, this, &LocalIpcServer::onNewConnection);
}

LocalIpcServer::~LocalIpcServer() {
    close();
}

QString LocalIpcServer::resolvePipeName(const QString& cliOverride) {
    const QString trimmedCli = cliOverride.trimmed();
    if (!trimmedCli.isEmpty()) return trimmedCli;
    const QString env = qEnvironmentVariable("VEYRA_IPC_NAME").trimmed();
    if (!env.isEmpty()) return env;
    return QString::fromLatin1(kDefaultPipeName);
}

bool LocalIpcServer::listen(const QString& pipeName) {
    const QString name = pipeName.trimmed().isEmpty()
        ? QString::fromLatin1(kDefaultPipeName)
        : pipeName.trimmed();
    close();
    server_.setSocketOptions(QLocalServer::UserAccessOption);

    if (!server_.listen(name)) {
        if (server_.serverError() == QAbstractSocket::AddressInUseError) {
            // Probe whether a live server is actually accepting connections.
            QLocalSocket probe;
            probe.connectToServer(name);
            if (probe.waitForConnected(150)) {
                probe.disconnectFromServer();
                veyra::log::warn("local-ipc", std::format(
                    "pipe '{}' is already active in another instance", name.toStdString()));
                return false;
            }
            QLocalServer::removeServer(name);
            if (!server_.listen(name)) {
                veyra::log::warn("local-ipc", std::format(
                    "failed to listen on pipe '{}' after stale cleanup: {}",
                    name.toStdString(), server_.errorString().toStdString()));
                return false;
            }
        } else {
            veyra::log::warn("local-ipc", std::format(
                "failed to listen on pipe '{}': {}",
                name.toStdString(), server_.errorString().toStdString()));
            return false;
        }
    }

    pipeName_ = name;
    veyra::log::info("local-ipc", std::format("listening on pipe '{}'", pipeName_.toStdString()));
    return true;
}

void LocalIpcServer::close() {
    if (server_.isListening()) {
        server_.close();
        if (!pipeName_.isEmpty()) {
            QLocalServer::removeServer(pipeName_);
        }
    }
    pipeName_.clear();
}

void LocalIpcServer::onNewConnection() {
    while (QLocalSocket* socket = server_.nextPendingConnection()) {
        if (server_.findChildren<QLocalSocket*>().size() > int(kMaxActiveClients)) {
            socket->write(encodeJsonLine(errorResponse(QStringLiteral("too many IPC clients"))));
            socket->flush();
            socket->disconnectFromServer();
            socket->deleteLater();
            continue;
        }
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QLocalSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            if (buffer->size() > kMaxLineBytes && !buffer->contains('\n')) {
                socket->write(encodeJsonLine(errorResponse(QStringLiteral("request line too large"))));
                socket->flush();
                socket->disconnectFromServer();
                buffer->clear();
                return;
            }
            while (true) {
                const qsizetype newline = buffer->indexOf('\n');
                if (newline < 0) break;
                QByteArray line = buffer->left(newline);
                buffer->remove(0, newline + 1);
                if (line.endsWith('\r')) line.chop(1);
                line = line.trimmed();
                if (line.isEmpty()) continue;
                handleLine(socket, line);
            }
        });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void LocalIpcServer::handleLine(QLocalSocket* socket, const QByteArray& line) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        socket->write(encodeJsonLine(errorResponse(
            QStringLiteral("invalid json: ") + err.errorString())));
        socket->flush();
        return;
    }
    QJsonObject response;
    if (handler_) {
        response = handler_(doc.object());
    } else {
        response = errorResponse(QStringLiteral("no IPC handler attached"));
    }
    socket->write(encodeJsonLine(response));
    socket->flush();
}

bool LocalIpcServer::tryForwardOpen(const QString& pipeName,
                                    const QString& path,
                                    double startPositionSec,
                                    const QString& subtitlePath,
                                    int timeoutMs) {
    if (pipeName.trimmed().isEmpty() || path.trimmed().isEmpty()) return false;

    int dummyArgc = 0;
    std::unique_ptr<QCoreApplication> tempApp;
    if (!QCoreApplication::instance()) {
        tempApp = std::make_unique<QCoreApplication>(dummyArgc, nullptr);
    }

    QLocalSocket socket;
    socket.connectToServer(pipeName.trimmed());
    if (!socket.waitForConnected(std::min(timeoutMs, 500))) {
        return false;
    }

    QJsonObject req{
        {QStringLiteral("cmd"), QStringLiteral("open")},
        {QStringLiteral("path"), path},
        {QStringLiteral("activate"), true},
    };
    if (startPositionSec >= 0.0) {
        req.insert(QStringLiteral("startPositionSec"), startPositionSec);
    }
    if (!subtitlePath.trimmed().isEmpty()) {
        req.insert(QStringLiteral("subtitlePath"), subtitlePath.trimmed());
    }

    socket.write(encodeJsonLine(req));
    if (!socket.waitForBytesWritten(timeoutMs)) {
        return false;
    }

    QByteArray reply;
    while (!reply.contains('\n')) {
        if (!socket.waitForReadyRead(timeoutMs)) break;
        reply.append(socket.readAll());
        if (reply.size() > kMaxLineBytes) break;
    }
    socket.disconnectFromServer();

    const qsizetype nl = reply.indexOf('\n');
    const QByteArray line = (nl >= 0 ? reply.left(nl) : reply).trimmed();
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    return doc.isObject() && doc.object().value(QStringLiteral("ok")).toBool(false);
}

} // namespace veyra::ui
