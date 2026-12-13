#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QTcpServer>
#include <functional>

#include <memory>

namespace veyra::ui {

// The four capture actions of the original local control routes. Kept for the
// capture-only handler signature (setControlHandlers); ControlCommand carries them too.
enum class CaptureControlAction { Screenshot, RecordStart, RecordStop, ReplaySave };
// Accepted 202, Unchanged 200, Busy/Unavailable/Refused 409, Invalid 400.
enum class CaptureControlResult { Accepted, Unchanged, Busy, Unavailable, Invalid, Refused };

// Every local control write, typed. Parameters are already checked against the
// route's schema (types, ranges, no unknown fields); the handler still checks
// them against the application state (preset exists, multiplier offered).
enum class ControlAction {
    Screenshot, RecordStart, RecordStop, ReplaySave,
    PresetSelect, PresetNext, PresetPrev,
    FgSet, FgMultiplierSet, FgMultiplierNext,
    SrSet, NrSet, CompareSet, CompareToggle
};
struct ControlCommand {
    ControlAction action = ControlAction::Screenshot;
    int index = -1;        // PresetSelect by index; -1 selects by name
    QString name;          // PresetSelect by name
    bool enabled = false;  // FgSet, SrSet, NrSet
    int value = 0;         // FgMultiplierSet multiplier, CompareSet mode
};
struct ControlReply {
    CaptureControlResult result = CaptureControlResult::Unavailable;
    QString message;       // what the application told the user, if anything
};

// Local HTTP endpoint the browser extension talks to.
//
//   GET  /ping          -> {"ok":true,"app":"veyra"}   (extension uses it to detect Veyra)
//   POST /play          -> {"ok":true}                  body: {"url":"https://..."}
//
// Loopback only, bounded HTTP framing, extension-origin/Host validation; queued
// handler receives only validated HTTP(S) playback requests. No wildcard CORS.
//
// /control/* (docs/LOCAL_CAPTURE_CONTROL.md) is off until enabled, needs the
// per-enable bearer token and refuses browser requests (Origin, Sec-Fetch-*).
class PlaybackServer : public QObject {
    Q_OBJECT
public:
    using PlayHandler=std::function<void(const QString&)>;
    using ControlHandler = std::function<CaptureControlResult(CaptureControlAction)>;
    using StateHandler = std::function<QJsonObject()>;
    using CommandHandler = std::function<ControlReply(const ControlCommand&)>;
    using ListHandler = std::function<QJsonObject()>;
    explicit PlaybackServer(PlayHandler handler, QObject* parent = nullptr);
    ~PlaybackServer() override;

    bool listen(quint16 port = 0);
    quint16 serverPort() const { return server_.serverPort(); }

    // Capture routes only (screenshot, record, replay); the other control routes answer 404.
    void setControlHandlers(ControlHandler control, StateHandler state);
    // Every control route. `presets` answers GET /control/presets.
    void setCommandHandlers(CommandHandler command, StateHandler state, ListHandler presets);
    bool setControlEnabled(bool enabled);
    bool controlAvailable() const { return server_.isListening() && command_ && state_; }
    bool controlEnabled() const { return !controlToken_.isEmpty(); }
    QByteArray controlToken() const { return controlToken_; }

signals:
    void controlChanged();

private:
    void onNewConnection();
    void handleRequest(QTcpSocket* socket, const QByteArray& request);
    void handleControl(QTcpSocket* socket, const QByteArray& method, const QByteArray& path,
                       const QByteArray& authorization, const QByteArray& contentType, const QByteArray& body);
    static void respond(QTcpSocket* socket, int status, const QByteArray& body, const QByteArray& origin={});

    PlayHandler handler_;
    QTcpServer server_;
    unsigned activeConnections_=0;
    CommandHandler command_;
    StateHandler state_;
    ListHandler presets_;
    bool captureOnly_ = false;
    QByteArray controlToken_;
    quint64 controlGeneration_ = 0;
    bool controlPending_ = false;
    QElapsedTimer lastControlRead_, lastControlWrite_;
};

} // namespace veyra::ui
