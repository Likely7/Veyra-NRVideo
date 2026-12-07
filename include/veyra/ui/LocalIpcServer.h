#pragma once

#include <QJsonObject>
#include <QLocalServer>
#include <QObject>
#include <QString>

#include <functional>

class QLocalSocket;

namespace veyra::ui {

// Lightweight local IPC server (Qt QLocalServer / Windows named pipe) speaking
// newline-delimited JSON (NDJSON) for single-instance handoff and external
// playback control (open, pause, resume, toggle_pause, stop, seek, status).
class LocalIpcServer : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kDefaultPipeName = "veyra-qml-ipc";

    using CommandHandler = std::function<QJsonObject(const QJsonObject& request)>;

    explicit LocalIpcServer(CommandHandler handler, QObject* parent = nullptr);
    ~LocalIpcServer() override;

    bool listen(const QString& pipeName = QString::fromLatin1(kDefaultPipeName));
    void close();
    bool isListening() const { return server_.isListening(); }
    QString pipeName() const { return pipeName_; }

    // Resolve IPC pipe name with precedence: CLI --ipc-name > VEYRA_IPC_NAME > default.
    static QString resolvePipeName(const QString& cliOverride = {});

    // Attempt to forward an "open" command to an already-running Veyra instance.
    // Returns true if the remote instance accepted the request ({"ok":true}).
    static bool tryForwardOpen(const QString& pipeName,
                               const QString& path,
                               double startPositionSec = -1.0,
                               const QString& subtitlePath = {},
                               int timeoutMs = 1500);

private:
    void onNewConnection();
    void handleLine(QLocalSocket* socket, const QByteArray& line);

    CommandHandler handler_;
    QLocalServer server_;
    QString pipeName_;
};

} // namespace veyra::ui
