// QML bridge: the local control API (docs/LOCAL_CAPTURE_CONTROL.md) beyond the
// capture routes. Every write goes through the bridge action a hotkey or the
// interface uses (Hotkeys.cpp, applyPresetIndex, setFgMultiplier, setCompareMode),
// so the API can never set what the interface would refuse. The server has
// already checked the body against the route's schema; this checks it against
// the application state (preset exists in this mode, multiplier offered).
//
// Like the capture routes, these act whatever the interface shows: an open
// dialog, crop editing or the Ctrl+L lock do not block them (documented).
#include "../QmlPlayerBridge_p.h"
#include "veyra/ui/PlaybackServer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>

#include <aclapi.h>
#include <filesystem>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include <windows.h>
#include <sddl.h>

namespace veyra::ui {
namespace {
QString onOff(bool on) { return on ? QmlPlayerBridge::tr("已开启") : QmlPlayerBridge::tr("已关闭"); }

std::filesystem::path controlFile(const std::filesystem::path& dataDir) { return dataDir / L"control.json"; }
constexpr DWORD controlFileLimit = 4096;

// The TOKEN_USER of this process: the user's SID, whether or not it runs elevated.
std::vector<unsigned char> tokenUser() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<unsigned char> buffer(size);
    if (!size || !GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) buffer.clear();
    CloseHandle(token);
    return buffer;
}

PSID userSid(const std::vector<unsigned char>& user) {
    return user.empty() ? nullptr : reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid;
}

// The descriptor on `file` is what writeOwnerOnly asked for: owned by the user,
// a protected DACL whose only entries are the user and SYSTEM.
bool ownerOnly(HANDLE file, PSID user) {
    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr,
                        &dacl, nullptr, &descriptor) != ERROR_SUCCESS)
        return false;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    bool ok = owner && dacl && EqualSid(owner, user) && GetSecurityDescriptorControl(descriptor, &control, &revision) &&
              (control & SE_DACL_PROTECTED);
    PSID system = nullptr;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    ok = ok && AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &system);
    for (DWORD i = 0; ok && i < dacl->AceCount; ++i) {
        void* ace = nullptr;
        ok = GetAce(dacl, i, &ace) && static_cast<ACE_HEADER*>(ace)->AceType == ACCESS_ALLOWED_ACE_TYPE;
        if (ok) {
            const PSID sid = &static_cast<ACCESS_ALLOWED_ACE*>(ace)->SidStart;
            ok = EqualSid(sid, user) || EqualSid(sid, system);
        }
    }
    if (system) FreeSid(system);
    LocalFree(descriptor);
    return ok;
}

bool discardOpenFile(HANDLE file) {
    FILE_DISPOSITION_INFO dispose{TRUE};
    const bool ok = SetFileInformationByHandle(file, FileDispositionInfo, &dispose, sizeof(dispose));
    CloseHandle(file);
    return ok;
}

bool transient(DWORD error) { return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED || error == ERROR_LOCK_VIOLATION; }

// Writes `bytes` to `target` readable only by this user (and SYSTEM): explicit
// owner, protected DACL, so nothing is inherited from a shared parent such as
// C:\dev (where every signed-in account may create files). The temporary file
// has a random name and is created with CREATE_NEW, so a file planted under that
// name is never reused; its descriptor is read back before the token is
// written. The rename goes through the same handle, so a reader sees the old
// file or the new one, never half of one, and never someone else's file.
bool writeOwnerOnly(const std::filesystem::path& target, const QByteArray& bytes) {
    const auto user = tokenUser();
    const PSID sid = userSid(user);
    LPWSTR sidText = nullptr;
    if (!sid || !ConvertSidToStringSidW(sid, &sidText)) return false;
    const std::wstring text = sidText;
    LocalFree(sidText);
    const std::wstring sddl = L"O:" + text + L"D:P(A;;FA;;;" + text + L")(A;;FA;;;SY)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) return false;
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
    const auto random = QRandomGenerator::system()->generate64();
    const auto temporary = target.parent_path() /
        std::format(L"control.{}.{:016x}.tmp", GetCurrentProcessId(), random);
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE | DELETE | READ_CONTROL, 0, &attributes, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    LocalFree(descriptor);
    if (file == INVALID_HANDLE_VALUE) return false;
    if (!ownerOnly(file, sid)) {
        discardOpenFile(file);
        SetLastError(ERROR_INVALID_SECURITY_DESCR);
        return false;
    }
    DWORD written = 0;
    if (!WriteFile(file, bytes.constData(), DWORD(bytes.size()), &written, nullptr) || written != DWORD(bytes.size()) ||
        !FlushFileBuffers(file)) {
        const auto error = GetLastError();
        discardOpenFile(file);
        SetLastError(error);
        return false;
    }
    // FILE_RENAME_INFO ends in a variable-length name.
    const std::wstring name = target.wstring();
    std::vector<unsigned char> buffer(sizeof(FILE_RENAME_INFO) + name.size() * sizeof(wchar_t));
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    rename->ReplaceIfExists = TRUE;
    rename->RootDirectory = nullptr;
    rename->FileNameLength = DWORD(name.size() * sizeof(wchar_t));
    std::copy(name.begin(), name.end(), rename->FileName);
    // A reader that opened control.json without FILE_SHARE_DELETE blocks the
    // replace for a moment: retry briefly (at most ~200 ms, on enable/disable only).
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (SetFileInformationByHandle(file, FileRenameInfo, rename, DWORD(buffer.size()))) {
            CloseHandle(file);
            return true;
        }
        if (!transient(GetLastError())) break;
        Sleep(40);
    }
    const auto error = GetLastError();
    discardOpenFile(file);
    SetLastError(error);
    return false;
}

// Deletes `path` through one handle if `remove` says its content may go: the
// bytes checked are the bytes deleted, so a file another run has just written
// in its place is never removed. False when it stays or could not be removed.
bool deleteIf(const std::filesystem::path& path, const std::function<bool(const QByteArray&)>& remove) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        const HANDLE file = CreateFileW(path.c_str(), DELETE | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            if (!transient(GetLastError())) return false;
            Sleep(40);
            continue;
        }
        QByteArray content(controlFileLimit + 1, Qt::Uninitialized);
        DWORD read = 0;
        const bool readOk = ReadFile(file, content.data(), DWORD(content.size()), &read, nullptr);
        content.truncate(read);
        if (!readOk || !remove(content)) {
            CloseHandle(file);
            return false;
        }
        return discardOpenFile(file);
    }
    return false;
}

quint64 creationTime(HANDLE process) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return 0;
    return (quint64(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}

// The process that wrote a control.json is still this same run: same pid and
// same start time, so a reused pid does not count. A process that cannot be
// opened (another account's) counts as alive: its file is not ours to remove.
bool writerAlive(qint64 pid, quint64 started) {
    if (pid <= 0 || pid > 0xffffffffLL) return false;
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!process) return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE && creationTime(process) == started;
    CloseHandle(process);
    return alive;
}
}  // namespace

ControlReply QmlPlayerBridge::dispatchControlCommand(const ControlCommand& command) {
    using Result = CaptureControlResult;
    switch (command.action) {
    case ControlAction::Screenshot: return {dispatchLocalCaptureControl(CaptureControlAction::Screenshot), {}};
    case ControlAction::RecordStart: return {dispatchLocalCaptureControl(CaptureControlAction::RecordStart), {}};
    case ControlAction::RecordStop: return {dispatchLocalCaptureControl(CaptureControlAction::RecordStop), {}};
    case ControlAction::ReplaySave: return {dispatchLocalCaptureControl(CaptureControlAction::ReplaySave), {}};
    default: break;
    }
    // No source-opening gate, as with the hotkeys: the setters validate themselves.

    // The reply carries what the toast showed during this action, so a script can
    // print why something was refused: for a refusal the last error notice, else
    // the last notice. Notices are emitted synchronously on this thread.
    QString message, errorMessage;
    const auto heard = connect(this, &QmlPlayerBridge::notice, this, [&](const QString& text, bool isError) {
        message = text;
        if (isError) errorMessage = text;
    });
    const auto finish = [&](Result result) {
        disconnect(heard);
        const bool refusal = result == Result::Refused || result == Result::Invalid;
        return ControlReply{result, refusal && !errorMessage.isEmpty() ? errorMessage : message};
    };
    auto& chain = impl_->chain;
    switch (command.action) {
    case ControlAction::PresetSelect: {
        const auto& entries = impl_->facade.presets().entries();
        int index = -1;
        if (command.index >= 0) {
            if (size_t(command.index) < entries.size() && entries[size_t(command.index)].kind == chain.mode) index = command.index;
        } else {
            // The name as saved; failing that, the name the interface shows (均衡 → Balanced),
            // if exactly one preset of this mode shows it.
            for (size_t i = 0; i < entries.size() && index < 0; ++i)
                if (entries[i].kind == chain.mode && utf8Of(entries[i].name) == command.name) index = int(i);
            if (index < 0) {
                std::vector<int> shown;
                for (size_t i = 0; i < entries.size(); ++i)
                    if (entries[i].kind == chain.mode && uiText(entries[i].name) == command.name) shown.push_back(int(i));
                if (shown.size() == 1) index = shown.front();
            }
        }
        if (index < 0) { message = tr("当前模式下没有这个预设"); errorMessage.clear(); return finish(Result::Invalid); }
        // Selecting the live preset applies it again, as a click in the list does:
        // that resets what was changed since (audio offset, FG backend…).
        const std::wstring name = entries[size_t(index)].name;  // the library may reload during apply
        if (!applyPresetIndex(index)) return finish(Result::Refused);
        impl_->hotkeyFailedPreset.clear(); impl_->hotkeyFailedAnchor.clear();
        veyra::log::info("local-control", std::format("preset index={}", index));
        emit notice(tr("预设：%1").arg(uiText(name)), false);
        return finish(Result::Accepted);
    }
    case ControlAction::PresetNext:
    case ControlAction::PresetPrev:
        return finish(cyclePreset(command.action == ControlAction::PresetNext ? 1 : -1) ? Result::Accepted : Result::Refused);
    case ControlAction::FgSet:
        if (fgEnabled() == command.enabled) { message = tr("补帧") + QStringLiteral(" · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleFgHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::SrSet:
        if (srEnabled() == command.enabled) { message = tr("超分") + QStringLiteral(" · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleSrHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::NrSet:
        if (nrAnyEnabled() == command.enabled) { message = QStringLiteral("NR · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleNrHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::FgMultiplierSet: {
        // Choices start at 2X: 1 passes the schema and is refused here.
        bool offered = false;
        for (const auto& choice : fgMultiplierChoices()) offered |= choice.toMap().value("id").toInt() == command.value;
        if (!offered) { message = tr("当前补帧后端不提供 %1X").arg(command.value); return finish(Result::Invalid); }
        const auto* node = chain.firstOf(engine::EffectType::FrameGeneration);
        if (!node) { emit notice(tr("请先添加补帧节点"), true); return finish(Result::Refused); }
        // Like the multiplier hotkey: setting the rate never switches frame generation on.
        if (!node->enabled) { emit notice(tr("补帧未开启"), false); return finish(Result::Refused); }
        if (int(chain.fgMultiplier) == command.value) { message = fgRateNotice(command.value); return finish(Result::Unchanged); }
        const int before = int(chain.fgMultiplier);
        setFgMultiplier(command.value);
        if (int(chain.fgMultiplier) != command.value) return finish(Result::Refused);  // the setter said why
        impl_->hotkeyFailedMultiplier = 0;
        veyra::log::info("local-control", std::format("fg multiplier {}->{}", before, command.value));
        emit notice(fgRateNotice(command.value), false);
        return finish(Result::Accepted);
    }
    case ControlAction::FgMultiplierNext: {
        // True with no change: the backend offers a single multiplier.
        const auto before = chain.fgMultiplier;
        if (!cycleFgMultiplier()) return finish(Result::Refused);
        return finish(chain.fgMultiplier == before ? Result::Unchanged : Result::Accepted);
    }
    case ControlAction::CompareSet: {
        const int target = command.value;
        const QString label = tr("对比") + QStringLiteral(" · ") + (target == 1 ? tr("只看原画") : target == 2 ? tr("分屏") : tr("已关闭"));
        if (compareMode() == target) { message = label; return finish(Result::Unchanged); }
        // Shown first, as with the hotkey: setCompareMode's "FG paused" notice may follow.
        emit notice(label, false);
        setCompareMode(target);
        veyra::log::info("local-control", std::format("compare {}", target));
        return finish(compareMode() == target ? Result::Accepted : Result::Refused);
    }
    case ControlAction::CompareToggle:
        return finish(toggleCompare() ? Result::Accepted : Result::Refused);
    default:
        return finish(Result::Unavailable);
    }
}

QJsonObject QmlPlayerBridge::localControlPresets() const {
    const auto& entries = impl_->facade.presets().entries();
    QJsonArray items;
    // index: the position in the library for this run (it shifts when presets are
    // added or removed); name: as saved, the stable selector; label: as shown.
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].kind != impl_->chain.mode) continue;
        items.append(QJsonObject{{"index", int(i)}, {"name", utf8Of(entries[i].name)}, {"label", uiText(entries[i].name)}});
    }
    const auto current = matchedPresetName();
    return {{"current", current.isEmpty() ? QJsonValue() : QJsonValue(current)},
            {"mode", impl_->chain.mode == engine::ChainMode::Node ? "node" : "list"},
            {"items", items}};
}

void QmlPlayerBridge::syncLocalControlFile() {
    auto& i = *impl_;
    const auto* server = i.localCaptureServer.data();
    const QByteArray token = server && server->controlEnabled() ? server->controlToken() : QByteArray();
    if (token == i.localControlFileToken) return;
    removeLocalControlFile();
    if (token.isEmpty()) return;
    const QJsonObject content{
        {"endpoint", QStringLiteral("http://127.0.0.1:%1/control/").arg(server->serverPort())},
        {"token", QString::fromLatin1(token)},
        {"pid", qint64(GetCurrentProcessId())},
        // Process start time (FILETIME, decimal): a reused pid is not this run.
        {"started", QString::number(creationTime(GetCurrentProcess()))},
        {"version", 1}};
    const auto bytes = QJsonDocument(content).toJson(QJsonDocument::Compact);
    std::error_code ec;
    std::filesystem::create_directories(i.dataDir, ec);
    if (!writeOwnerOnly(controlFile(i.dataDir), bytes)) {
        veyra::log::warn("local-control", std::format("control.json not written (error {})", GetLastError()));
        emit notice(tr("无法写入本机控制连接文件，仍可用“复制连接信息”"), true);
        return;
    }
    i.localControlFileToken = token;
    i.localControlFileBytes = bytes;
    veyra::log::info("local-control", "control.json written");
}

// Removes control.json only if it still holds exactly what this run wrote.
// Needs nothing but impl_: at bridge destruction the server is already gone.
void QmlPlayerBridge::removeLocalControlFile() {
    auto& i = *impl_;
    if (i.localControlFileBytes.isEmpty()) { i.localControlFileToken.clear(); return; }
    const auto written = i.localControlFileBytes;
    if (deleteIf(controlFile(i.dataDir), [&](const QByteArray& content) { return content == written; }))
        veyra::log::info("local-control", "control.json removed");
    i.localControlFileToken.clear();
    i.localControlFileBytes.clear();
}

// At attach (never in the update probe, which does not attach): a control.json
// whose writer is no longer running holds a dead token; remove it. One from a
// live run (another Veyra on another port cannot exist: the port is fixed) stays.
void QmlPlayerBridge::removeStaleLocalControlFile() {
    const auto path = controlFile(impl_->dataDir);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
    if (deleteIf(path, [](const QByteArray& content) {
            const auto object = QJsonDocument::fromJson(content).object();
            const qint64 pid = object.value("pid").toInteger();
            const quint64 started = object.value("started").toString().toULongLong();
            return !writerAlive(pid, started);
        }))
        veyra::log::info("local-control", "stale control.json removed");
}
}  // namespace veyra::ui
