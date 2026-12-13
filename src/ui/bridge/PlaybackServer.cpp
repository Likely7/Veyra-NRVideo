#include "veyra/ui/PlaybackServer.h"
#include "veyra/Log.h"
#include <QHostAddress>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <utility>

namespace veyra::ui {
namespace {
constexpr qsizetype maxHeaders=8192,maxBody=65536;
bool extensionOrigin(const QByteArray& origin){
    constexpr auto prefix="chrome-extension://";
    if(!origin.startsWith(prefix))return false;
    const auto id=origin.mid(qsizetype(sizeof("chrome-extension://")-1));
    return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return c>='a'&&c<='p';});
}
struct Pending{QByteArray bytes;qsizetype expected=-1;bool finished=false;};

bool validBearer(QByteArrayView authorization, QByteArrayView token) {
    constexpr QByteArrayView prefix("Bearer ");
    if (authorization.size() != prefix.size() + token.size() ||
        authorization.first(prefix.size()).compare(prefix, Qt::CaseInsensitive) != 0) return false;
    unsigned difference = 0;
    for (qsizetype i = 0; i < token.size(); ++i)
        difference |= static_cast<unsigned char>(authorization[i + prefix.size()] ^ token[i]);
    return difference == 0;
}

bool validHeaderName(const QByteArray& name) {
    constexpr QByteArrayView punctuation("!#$%&'*+-.^_`|~");
    return std::all_of(name.begin(), name.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || punctuation.contains(c);
    });
}

// Each control write route and the only body it accepts. The capture routes keep
// their original 128-byte limit and replies; the other routes allow 512 bytes
// (a preset name of up to 256 characters, as long as the UTF-8 body fits).
enum class Schema { Empty, Preset, Enabled, Multiplier, Mode };
struct ControlRoute {
    const char* path;
    ControlAction action;
    Schema schema;
    bool capture;
};
constexpr qsizetype captureControlBody = 128, controlBody = 512, presetNameLimit = 256;
constexpr ControlRoute controlRoutes[] = {
    {"/control/screenshot", ControlAction::Screenshot, Schema::Empty, true},
    {"/control/record/start", ControlAction::RecordStart, Schema::Empty, true},
    {"/control/record/stop", ControlAction::RecordStop, Schema::Empty, true},
    {"/control/replay/save", ControlAction::ReplaySave, Schema::Empty, true},
    {"/control/preset", ControlAction::PresetSelect, Schema::Preset, false},
    {"/control/preset/next", ControlAction::PresetNext, Schema::Empty, false},
    {"/control/preset/prev", ControlAction::PresetPrev, Schema::Empty, false},
    {"/control/fg", ControlAction::FgSet, Schema::Enabled, false},
    {"/control/fg/multiplier", ControlAction::FgMultiplierSet, Schema::Multiplier, false},
    {"/control/fg/multiplier/next", ControlAction::FgMultiplierNext, Schema::Empty, false},
    {"/control/sr", ControlAction::SrSet, Schema::Enabled, false},
    {"/control/nr", ControlAction::NrSet, Schema::Enabled, false},
    {"/control/compare", ControlAction::CompareSet, Schema::Mode, false},
    {"/control/compare/toggle", ControlAction::CompareToggle, Schema::Empty, false},
};

// A JSON number that is a whole number in [low, high]; true, "1" and 1.5 are not.
bool wholeNumber(const QJsonValue& value, int low, int high, int& out) {
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::trunc(number) != number || number < low || number > high) return false;
    out = int(number);
    return true;
}

// The object has exactly these keys: unknown fields are refused, not ignored.
bool onlyKeys(const QJsonObject& object, std::initializer_list<QLatin1String> keys) {
    if (object.size() != qsizetype(keys.size())) return false;
    return std::all_of(keys.begin(), keys.end(), [&](QLatin1String key) { return object.contains(key); });
}

// Fills the command from the body; returns why the body does not fit the route, or nullptr.
const char* parseParameters(Schema schema, const QJsonObject& body, ControlCommand& command) {
    switch (schema) {
    case Schema::Empty:
        return body.isEmpty() ? nullptr : "control does not take parameters";
    case Schema::Preset:
        if (onlyKeys(body, {QLatin1String("index")}))
            return wholeNumber(body.value(QLatin1String("index")), 0, 100000, command.index) ? nullptr : "index must be a whole number";
        if (onlyKeys(body, {QLatin1String("name")})) {
            const auto value = body.value(QLatin1String("name"));
            if (!value.isString()) return "name must be a string";
            const auto name = value.toString();  // as saved: not trimmed
            const bool control = std::any_of(name.begin(), name.end(), [](QChar c) { return c.unicode() < 0x20 || c.unicode() == 0x7f; });
            if (name.isEmpty() || name.size() > presetNameLimit || control) return "invalid preset name";
            command.index = -1;
            command.name = name;
            return nullptr;
        }
        return "expected exactly one of index or name";
    case Schema::Enabled:
        if (!onlyKeys(body, {QLatin1String("enabled")}) || !body.value(QLatin1String("enabled")).isBool())
            return "expected {\"enabled\":true|false}";
        command.enabled = body.value(QLatin1String("enabled")).toBool();
        return nullptr;
    case Schema::Multiplier:
        if (!onlyKeys(body, {QLatin1String("value")}) || !wholeNumber(body.value(QLatin1String("value")), 1, 16, command.value))
            return "expected {\"value\":<whole number>}";
        return nullptr;
    case Schema::Mode:
        if (!onlyKeys(body, {QLatin1String("mode")}) || !wholeNumber(body.value(QLatin1String("mode")), 0, 2, command.value))
            return "expected {\"mode\":0|1|2}";
        return nullptr;
    }
    return "invalid parameters";
}

// Replies of the routes added after the capture routes: `error` is one of a closed
// set of codes (docs/LOCAL_CAPTURE_CONTROL.md); `message` is for people only.
constexpr qsizetype messageLimit = 512;
QByteArray errorBody(const char* error, const QString& message = {}) {
    QJsonObject body{{"ok", false}, {"error", QString::fromLatin1(error)}};
    if (!message.isEmpty()) body.insert("message", message.left(messageLimit));
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}
}
PlaybackServer::PlaybackServer(PlayHandler handler,QObject* parent)
    :QObject(parent),handler_(std::move(handler)){
    server_.setMaxPendingConnections(32);
    connect(&server_,&QTcpServer::newConnection,this,&PlaybackServer::onNewConnection);
}
PlaybackServer::~PlaybackServer(){server_.close();}

void PlaybackServer::setControlHandlers(ControlHandler control, StateHandler state) {
    setControlEnabled(false);
    command_ = nullptr;
    if (control) command_ = [control = std::move(control)](const ControlCommand& command) -> ControlReply {
        switch (command.action) {
        case ControlAction::Screenshot: return {control(CaptureControlAction::Screenshot), {}};
        case ControlAction::RecordStart: return {control(CaptureControlAction::RecordStart), {}};
        case ControlAction::RecordStop: return {control(CaptureControlAction::RecordStop), {}};
        case ControlAction::ReplaySave: return {control(CaptureControlAction::ReplaySave), {}};
        default: return {CaptureControlResult::Unavailable, {}};
        }
    };
    state_ = std::move(state);
    presets_ = nullptr;
    captureOnly_ = true;
    emit controlChanged();
}

void PlaybackServer::setCommandHandlers(CommandHandler command, StateHandler state, ListHandler presets) {
    setControlEnabled(false);
    command_ = std::move(command);
    state_ = std::move(state);
    presets_ = std::move(presets);
    captureOnly_ = false;
    emit controlChanged();
}

bool PlaybackServer::setControlEnabled(bool enabled) {
    if (enabled == controlEnabled()) return true;
    if (enabled && !controlAvailable()) return false;
    ++controlGeneration_;
    controlPending_ = false;
    lastControlRead_.invalidate();
    lastControlWrite_.invalidate();
    if (enabled) {
        std::array<quint32, 8> random;
        QRandomGenerator::system()->fillRange(random.data(), random.size());
        controlToken_ = QByteArray(reinterpret_cast<const char*>(random.data()), sizeof(random)).toHex();
    } else {
        controlToken_.clear();
    }
    emit controlChanged();
    return true;
}

bool PlaybackServer::listen(quint16 port){
    if(!server_.listen(QHostAddress::LocalHost,port)){
        log::warn("playback-server",std::format("loopback listen failed: {}",server_.errorString().toStdString()));return false;
    }
    log::info("playback-server",std::format("listening on 127.0.0.1:{}",server_.serverPort()));
    emit controlChanged();
    return true;
}
void PlaybackServer::respond(QTcpSocket* socket,int status,const QByteArray& body,const QByteArray& origin){
    const char* reason=status==200?"OK":status==202?"Accepted":status==400?"Bad Request":status==403?"Forbidden":
        status==404?"Not Found":status==408?"Request Timeout":status==409?"Conflict":status==411?"Length Required":
        status==413?"Content Too Large":status==415?"Unsupported Media Type":status==429?"Too Many Requests":"Service Unavailable";
    QByteArray head=QByteArray::fromStdString(std::format("HTTP/1.1 {} {}\r\n",status,reason));
    head+="Content-Type: application/json; charset=utf-8\r\n";
    head+="Content-Length: "+QByteArray::number(body.size())+"\r\nCache-Control: no-store\r\nConnection: close\r\n";
    if(extensionOrigin(origin)){
        head+="Access-Control-Allow-Origin: "+origin+"\r\nVary: Origin\r\n";
        head+="Access-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type\r\n";
    }
    socket->write(head+"\r\n"+body);socket->disconnectFromHost();
}
void PlaybackServer::handleRequest(QTcpSocket* socket,const QByteArray& request){
    const auto end=request.indexOf("\r\n\r\n");
    if(end<0){respond(socket,400,R"({"ok":false,"error":"invalid headers"})");return;}
    const auto lines=request.left(end).split('\n');
    const auto start=lines.value(0).trimmed().split(' ');
    QHash<QByteArray,QByteArray> headers;
    for(qsizetype i=1;i<lines.size();++i){
        const auto line=lines[i].trimmed();const auto colon=line.indexOf(':');
        if(colon<=0){respond(socket,400,R"({"ok":false,"error":"invalid header"})");return;}
        const auto name=line.left(colon).toLower(),value=line.mid(colon+1).trimmed();
        if(!validHeaderName(name)){respond(socket,400,R"({"ok":false,"error":"invalid header name"})");return;}
        if(headers.contains(name)){respond(socket,400,R"({"ok":false,"error":"duplicate header"})");return;}
        headers.insert(name,value);
    }
    const auto origin=headers.value("origin"),host=headers.value("host").toLower();
    const auto port=QByteArray::number(server_.serverPort());
    if((!origin.isEmpty()&&!extensionOrigin(origin))||
       (host!="127.0.0.1:"+port&&host!="localhost:"+port)){
        respond(socket,403,R"({"ok":false,"error":"untrusted request origin or host"})");return;
    }
    if(start.size()!=3||(start[2]!="HTTP/1.1"&&start[2]!="HTTP/1.0")||headers.contains("transfer-encoding")){
        respond(socket,400,R"({"ok":false,"error":"invalid request framing"})",origin);return;
    }
    const auto& method=start[0];const auto& path=start[1];
    if (path.startsWith("/control/")) {
        if (headers.contains("origin") || headers.contains("sec-fetch-site") || headers.contains("sec-fetch-mode") ||
            headers.contains("sec-fetch-dest") || headers.contains("sec-fetch-user")) {
            respond(socket, 403, R"({"ok":false,"error":"native clients only"})");
            return;
        }
        handleControl(socket, method, path, headers.value("authorization"), headers.value("content-type"), request.mid(end + 4));
        return;
    }
    if(method=="OPTIONS"&&(path=="/play"||path=="/ping")){respond(socket,200,"{}",origin);return;}
    if(method=="GET"&&path=="/ping"){respond(socket,200,R"({"ok":true,"app":"veyra"})",origin);return;}
    if(method!="POST"||path!="/play"){respond(socket,404,R"({"ok":false,"error":"not found"})",origin);return;}
    if(headers.value("content-type").split(';').first().trimmed().toLower()!="application/json"){
        respond(socket,415,R"({"ok":false,"error":"expected application/json"})",origin);return;
    }
    QJsonParseError error;
    const auto doc=QJsonDocument::fromJson(request.mid(end+4),&error);
    const auto object=doc.object();
    const auto url=object.value("url").toString().trimmed();
    const auto legacyCookie=object.value("cookie");
    const QUrl parsed(url,QUrl::StrictMode);
    if(error.error!=QJsonParseError::NoError||!doc.isObject()||!parsed.isValid()||
       (parsed.scheme()!="http"&&parsed.scheme()!="https")||parsed.host().isEmpty()||
       !parsed.userInfo().isEmpty()||url.size()>8192||
       (!legacyCookie.isUndefined() && legacyCookie != QJsonValue(QString()))){
        respond(socket,400,R"({"ok":false,"error":"invalid playback request"})",origin);return;
    }
    QMetaObject::invokeMethod(this,[handler=handler_,url]{if(handler)handler(url);},Qt::QueuedConnection);
    log::info("playback-server",std::format("play requested: host={}",parsed.host().toStdString()));
    respond(socket,200,R"({"ok":true})",origin);
}

void PlaybackServer::handleControl(QTcpSocket* socket, const QByteArray& method, const QByteArray& path,
                                   const QByteArray& authorization, const QByteArray& contentType,
                                   const QByteArray& body) {
    if (!controlEnabled()) { respond(socket, 404, R"({"ok":false,"error":"not found"})"); return; }
    if (!validBearer(authorization, controlToken_)) {
        respond(socket, 403, R"({"ok":false,"error":"control token required"})");
        return;
    }

    // Reads: the state, and the presets of the current mode. One limiter for both.
    const bool presetsRead = path == "/control/presets" && !captureOnly_ && presets_;
    if (method == "GET" && (path == "/control/state" || presetsRead)) {
        if (!body.isEmpty()) { respond(socket, 400, R"({"ok":false,"error":"unexpected body"})"); return; }
        if (lastControlRead_.isValid() && lastControlRead_.elapsed() < 250) {
            respond(socket, 429, R"({"ok":false,"error":"state rate limit"})");
            return;
        }
        lastControlRead_.start();
        auto state = presetsRead ? presets_() : state_();
        state.insert("ok", true);
        respond(socket, 200, QJsonDocument(state).toJson(QJsonDocument::Compact));
        return;
    }

    const auto route = std::find_if(std::begin(controlRoutes), std::end(controlRoutes), [&](const ControlRoute& entry) {
        return path == entry.path && (entry.capture || !captureOnly_);
    });
    if (method != "POST" || route == std::end(controlRoutes)) { respond(socket, 404, R"({"ok":false,"error":"not found"})"); return; }
    // The capture routes run the same checks as before, with their original replies.
    const bool capture = route->capture;
    if (body.size() > (capture ? captureControlBody : controlBody)) {
        respond(socket, 413, capture ? QByteArray(R"({"ok":false,"error":"control body too large"})") : errorBody("too_large"));
        return;
    }
    ControlCommand command;
    command.action = route->action;
    if (!body.isEmpty()) {
        if (contentType.split(';').first().trimmed().toLower() != "application/json") {
            respond(socket, 415, capture ? QByteArray(R"({"ok":false,"error":"expected application/json"})")
                                         : errorBody("unsupported_media_type", QStringLiteral("expected application/json")));
            return;
        }
        QJsonParseError parse;
        const auto doc = QJsonDocument::fromJson(body, &parse);
        if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
            respond(socket, 400, capture ? QByteArray(R"({"ok":false,"error":"control does not take parameters"})")
                                         : errorBody("bad_json", QStringLiteral("expected a JSON object")));
            return;
        }
        if (const char* error = parseParameters(route->schema, doc.object(), command)) {
            respond(socket, 400, capture ? QByteArray(R"({"ok":false,"error":"control does not take parameters"})")
                                         : errorBody("invalid_parameters", QString::fromLatin1(error)));
            return;
        }
    } else if (route->schema != Schema::Empty) {
        respond(socket, 400, errorBody("missing_parameters"));
        return;
    }
    if (controlPending_ || (lastControlWrite_.isValid() && lastControlWrite_.elapsed() < 300)) {
        respond(socket, 429, capture ? QByteArray(R"({"ok":false,"error":"control rate limit"})") : errorBody("rate_limited"));
        return;
    }

    lastControlWrite_.start();
    controlPending_ = true;
    const auto generation = controlGeneration_;
    QMetaObject::invokeMethod(this, [this, reply = QPointer<QTcpSocket>(socket), command, capture,
                                     routePath = QByteArray(route->path), generation] {
        if (generation != controlGeneration_) {
            if (reply) respond(reply, 403, R"({"ok":false,"error":"control authorization revoked"})");
            return;
        }
        if (!reply || reply->state() != QAbstractSocket::ConnectedState) {
            controlPending_ = false;
            return;
        }
        const auto outcome = command_(command);
        if (generation == controlGeneration_) controlPending_ = false;
        int status = 409;
        QByteArray answer;
        if (capture) {
            // The original routes answer exactly as before.
            switch (outcome.result) {
            case CaptureControlResult::Accepted: status = 202; answer = R"({"ok":true,"result":"accepted"})"; break;
            case CaptureControlResult::Unchanged: status = 200; answer = R"({"ok":true,"result":"unchanged"})"; break;
            case CaptureControlResult::Busy: answer = R"({"ok":false,"error":"capture busy"})"; break;
            case CaptureControlResult::Unavailable:
            case CaptureControlResult::Refused: answer = R"({"ok":false,"error":"capture unavailable"})"; break;
            case CaptureControlResult::Invalid: status = 400; answer = R"({"ok":false,"error":"invalid parameters"})"; break;
            }
        } else {
            switch (outcome.result) {
            case CaptureControlResult::Accepted:
            case CaptureControlResult::Unchanged: {
                const bool accepted = outcome.result == CaptureControlResult::Accepted;
                status = accepted ? 202 : 200;
                QJsonObject object{{"ok", true}, {"result", accepted ? "accepted" : "unchanged"}};
                if (!outcome.message.isEmpty()) object.insert("message", outcome.message.left(messageLimit));
                answer = QJsonDocument(object).toJson(QJsonDocument::Compact);
                break;
            }
            case CaptureControlResult::Busy: answer = errorBody("busy", outcome.message); break;
            case CaptureControlResult::Unavailable: answer = errorBody("unavailable", outcome.message); break;
            case CaptureControlResult::Refused: answer = errorBody("refused", outcome.message); break;
            case CaptureControlResult::Invalid: status = 400; answer = errorBody("invalid", outcome.message); break;
            }
        }
        log::info("local-control", std::format("{} -> {}", routePath.toStdString(), status));
        if (reply) respond(reply, status, answer);
    }, Qt::QueuedConnection);
}

void PlaybackServer::onNewConnection(){
    while(auto* socket=server_.nextPendingConnection()){
        if(activeConnections_>=32){
            connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            respond(socket,503,R"({"ok":false,"error":"busy"})");continue;
        }
        ++activeConnections_;socket->setReadBufferSize(maxHeaders+maxBody+5);
        auto pending=std::make_shared<Pending>();
        connect(socket,&QTcpSocket::disconnected,this,[this,socket]{--activeConnections_;socket->deleteLater();});
        QTimer::singleShot(8000,socket,[this,socket,pending]{
            if(!pending->finished){pending->finished=true;respond(socket,408,R"({"ok":false,"error":"request timeout"})");}
        });
        connect(socket,&QTcpSocket::readyRead,this,[this,socket,pending]{
            if(pending->finished)return;
            pending->bytes+=socket->readAll();
            const auto end=pending->bytes.indexOf("\r\n\r\n");
            auto reject=[&](int code,const char* body){pending->finished=true;respond(socket,code,body);};
            if((end<0&&pending->bytes.size()>maxHeaders)||end>maxHeaders||pending->bytes.size()>maxHeaders+maxBody+4){
                reject(413,R"({"ok":false,"error":"request too large"})");return;
            }
            if(end<0)return;
            if(pending->expected<0){
                qint64 length=0;bool seen=false;
                for(const auto& raw:pending->bytes.left(end).split('\n')){
                    const auto line=raw.trimmed();const auto at=line.indexOf(':');
                    if(at>0&&line.left(at).toLower()=="content-length"){
                        const auto value=line.mid(at+1).trimmed();bool ok=false;
                        if(seen||value.isEmpty()||!std::all_of(value.begin(),value.end(),[](char c){return c>='0'&&c<='9';})){
                            reject(400,R"({"ok":false,"error":"invalid content length"})");return;
                        }
                        length=value.toLongLong(&ok);seen=true;
                        if(!ok||length>maxBody){reject(413,R"({"ok":false,"error":"request too large"})");return;}
                    }
                }
                if(pending->bytes.startsWith("POST ")&&!seen){reject(411,R"({"ok":false,"error":"content length required"})");return;}
                pending->expected=end+4+qsizetype(length);
            }
            if(pending->bytes.size()<pending->expected)return;
            pending->finished=true;
            if(pending->bytes.size()!=pending->expected){respond(socket,400,R"({"ok":false,"error":"unexpected request data"})");return;}
            handleRequest(socket,pending->bytes);
        });
    }
}
}
