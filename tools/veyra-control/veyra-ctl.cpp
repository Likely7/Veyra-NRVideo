// veyra-ctl: native companion for Veyra's local control API (docs/LOCAL_CAPTURE_CONTROL.md).
// Native, so a Stream Deck key acts as fast as the API does (no script host to
// start). Two builds of this file:
//   veyra-ctl.exe   console program, for terminals and scripts;
//   veyra-ctlw.exe  windowless (VEYRA_CTL_WINDOWLESS), for Stream Deck: no console
//                   flashes; output goes to the parent console if there is one.
// It reads control.json (written owner-only by Veyra while local control is on),
// trusts it only if owned by the current account, sends the bearer token only to
// http://127.0.0.1:<port>/control/, never sends an Origin header and never prints
// the token. Exit codes: 0 done or already so, 1 refused or invalid, 2 Veyra not
// reachable / control off, 3 usage error.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
// --- output -------------------------------------------------------------------
HANDLE outputHandle(DWORD which) {
    HANDLE h = GetStdHandle(which);
    if (h && h != INVALID_HANDLE_VALUE) return h;
#ifdef VEYRA_CTL_WINDOWLESS
    // A windowless program has no standard handles unless a console started it.
    static bool attached = AttachConsole(ATTACH_PARENT_PROCESS) != FALSE;
    if (attached) {
        // Read access too: GetConsoleMode needs it, and without it write() would send
        // UTF-8 bytes that the console decodes with its code page.
        static HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                            nullptr, OPEN_EXISTING, 0, nullptr);
        if (console != INVALID_HANDLE_VALUE) return console;
    }
#endif
    return nullptr;
}

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring out(size_t(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), size);
    return out;
}

void write(DWORD which, const std::wstring& line) {
    const HANDLE h = outputHandle(which);
    if (!h) return;
    // Text from Veyra (messages, preset names) is printed as text only: control
    // characters, which a terminal could act on, become '?'.
    std::wstring text = line;
    for (auto& c : text)
        if ((c < 0x20 && c != L'\t' && c != L'\r' && c != L'\n') || (c >= 0x7f && c <= 0x9f)) c = L'?';
    text += L"\r\n";
    DWORD mode = 0, done = 0;
    if (GetConsoleMode(h, &mode)) {
        WriteConsoleW(h, text.data(), DWORD(text.size()), &done, nullptr);
    } else {
        const auto bytes = utf8(text);
        WriteFile(h, bytes.data(), DWORD(bytes.size()), &done, nullptr);
    }
}
void say(const std::wstring& line) { write(STD_OUTPUT_HANDLE, line); }

[[noreturn]] void finish(int code, const std::wstring& message = {}) {
    if (!message.empty()) write(STD_ERROR_HANDLE, message);
    ExitProcess(UINT(code));
}

const wchar_t* const usage =
    L"Usage: veyra-ctl <command> [argument] [-ControlFile <path>] [-Json]\r\n\r\n"
    L"  state                       show playback, enhancement and capture state\r\n"
    L"  presets                     list presets of the current mode (index, name, label)\r\n"
    L"  preset next | prev          switch to the next / previous preset\r\n"
    L"  preset <index> | <name>     apply a preset by index (digits) or its name as saved or shown\r\n"
    L"  preset -Index <n>           apply by index (indexes shift when presets are added or removed)\r\n"
    L"  preset -Name <name>         apply by exactly this name, even one that is only digits\r\n"
    L"  fg on | off                 frame generation on / off\r\n"
    L"  fg cycle                    next frame generation multiplier\r\n"
    L"  fg <n>                      set the multiplier (must be offered by the current backend)\r\n"
    L"  sr on | off                 super resolution on / off\r\n"
    L"  nr on | off                 NR master switch, as the hotkey\r\n"
    L"  compare toggle              compare on (last mode) / off\r\n"
    L"  compare off | original | split | 0 | 1 | 2\r\n"
    L"  screenshot                  save a screenshot\r\n"
    L"  record start | stop         start / stop recording\r\n"
    L"  replay save                 save the instant replay buffer";

// --- JSON (only what control.json and the replies need) ------------------------
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolean = false;
    double number = 0;
    std::wstring text;  // String; for Number, the literal as written
    std::vector<Json> items;
    std::vector<std::pair<std::wstring, Json>> members;
    const Json* get(const wchar_t* key) const {
        for (const auto& [k, v] : members) if (k == key) return &v;
        return nullptr;
    }
    std::wstring str(const wchar_t* key) const {
        const auto* v = get(key);
        return v && v->type == String ? v->text : std::wstring();
    }
};

class Parser {
public:
    explicit Parser(const std::wstring& s) : s_(s) {}
    std::optional<Json> document() {
        auto v = value(0);
        space();
        if (!v || i_ != s_.size()) return std::nullopt;
        return v;
    }

private:
    const std::wstring& s_;
    size_t i_ = 0;
    void space() { while (i_ < s_.size() && (s_[i_] == L' ' || s_[i_] == L'\t' || s_[i_] == L'\r' || s_[i_] == L'\n')) ++i_; }
    bool literal(const wchar_t* word) {
        const size_t n = wcslen(word);
        if (s_.compare(i_, n, word) != 0) return false;
        i_ += n;
        return true;
    }
    std::optional<std::wstring> string() {
        if (i_ >= s_.size() || s_[i_] != L'"') return std::nullopt;
        ++i_;
        std::wstring out;
        while (i_ < s_.size()) {
            const wchar_t c = s_[i_++];
            if (c == L'"') return out;
            if (c < 0x20) return std::nullopt;
            if (c != L'\\') { out += c; continue; }
            if (i_ >= s_.size()) return std::nullopt;
            const wchar_t e = s_[i_++];
            switch (e) {
            case L'"': out += L'"'; break;
            case L'\\': out += L'\\'; break;
            case L'/': out += L'/'; break;
            case L'b': out += L'\b'; break;
            case L'f': out += L'\f'; break;
            case L'n': out += L'\n'; break;
            case L'r': out += L'\r'; break;
            case L't': out += L'\t'; break;
            case L'u': {
                if (i_ + 4 > s_.size()) return std::nullopt;
                unsigned code = 0;
                for (int k = 0; k < 4; ++k) {
                    const wchar_t h = s_[i_++];
                    code <<= 4;
                    if (h >= L'0' && h <= L'9') code |= unsigned(h - L'0');
                    else if (h >= L'a' && h <= L'f') code |= unsigned(h - L'a' + 10);
                    else if (h >= L'A' && h <= L'F') code |= unsigned(h - L'A' + 10);
                    else return std::nullopt;
                }
                out += wchar_t(code);  // UTF-16 code unit; surrogate pairs arrive as two escapes
                break;
            }
            default: return std::nullopt;
            }
        }
        return std::nullopt;
    }
    std::optional<Json> value(int depth) {
        if (depth > 16) return std::nullopt;
        space();
        if (i_ >= s_.size()) return std::nullopt;
        Json v;
        const wchar_t c = s_[i_];
        if (c == L'"') {
            auto text = string();
            if (!text) return std::nullopt;
            v.type = Json::String;
            v.text = std::move(*text);
        } else if (c == L'{') {
            ++i_;
            v.type = Json::Object;
            space();
            if (i_ < s_.size() && s_[i_] == L'}') { ++i_; return v; }
            for (;;) {
                space();
                auto key = string();
                space();
                if (!key || i_ >= s_.size() || s_[i_] != L':') return std::nullopt;
                ++i_;
                auto member = value(depth + 1);
                if (!member) return std::nullopt;
                v.members.emplace_back(std::move(*key), std::move(*member));
                space();
                if (i_ < s_.size() && s_[i_] == L',') { ++i_; continue; }
                if (i_ < s_.size() && s_[i_] == L'}') { ++i_; return v; }
                return std::nullopt;
            }
        } else if (c == L'[') {
            ++i_;
            v.type = Json::Array;
            space();
            if (i_ < s_.size() && s_[i_] == L']') { ++i_; return v; }
            for (;;) {
                auto item = value(depth + 1);
                if (!item) return std::nullopt;
                v.items.push_back(std::move(*item));
                space();
                if (i_ < s_.size() && s_[i_] == L',') { ++i_; continue; }
                if (i_ < s_.size() && s_[i_] == L']') { ++i_; return v; }
                return std::nullopt;
            }
        } else if (literal(L"true")) {
            v.type = Json::Bool; v.boolean = true;
        } else if (literal(L"false")) {
            v.type = Json::Bool;
        } else if (literal(L"null")) {
            v.type = Json::Null;
        } else {
            const size_t start = i_;
            while (i_ < s_.size() && wcschr(L"+-0123456789.eE", s_[i_])) ++i_;
            if (i_ == start) return std::nullopt;
            v.type = Json::Number;
            v.text = s_.substr(start, i_ - start);
            v.number = wcstod(v.text.c_str(), nullptr);
        }
        return v;
    }
};

std::wstring quote(const std::wstring& text) {
    std::wstring out = L"\"";
    for (const wchar_t c : text) {
        if (c == L'"') out += L"\\\"";
        else if (c == L'\\') out += L"\\\\";
        else if (c < 0x20 || c == 0x7f) {
            wchar_t buffer[8];
            swprintf(buffer, 8, L"\\u%04x", unsigned(c));
            out += buffer;
        } else out += c;
    }
    return out + L"\"";
}

std::wstring show(const Json& v) {
    switch (v.type) {
    case Json::Null: return L"";
    case Json::Bool: return v.boolean ? L"True" : L"False";
    case Json::Number: return v.text;
    case Json::String: return v.text;
    case Json::Array: {
        std::wstring out = L"{";
        for (size_t k = 0; k < v.items.size(); ++k) out += (k ? L", " : L"") + show(v.items[k]);
        return out + L"}";
    }
    case Json::Object: return L"{...}";
    }
    return {};
}

// --- control.json ----------------------------------------------------------------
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

// Veyra writes control.json owned by the account it runs as: any other owner means
// another account put it there.
bool ownedByMe(HANDLE file) {
    static const auto user = tokenUser();
    if (user.empty()) return false;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &descriptor) !=
        ERROR_SUCCESS)
        return false;
    const bool mine = owner && EqualSid(owner, reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid);
    LocalFree(descriptor);
    return mine;
}

struct ControlFile {
    bool opened = false, mine = false;
    std::optional<std::string> bytes;
};

// The owner is checked on the handle the bytes are read from, so the file that is
// trusted is the file that is parsed. Opened sharing read, write and delete: Veyra
// replaces or deletes the file at any time.
ControlFile readControlFile(const fs::path& path) {
    ControlFile result;
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return result;
    result.opened = true;
    result.mine = ownedByMe(file);
    std::string bytes(4097, '\0');
    DWORD read = 0;
    if (result.mine && ReadFile(file, bytes.data(), DWORD(bytes.size()), &read, nullptr) && read <= 4096) {
        bytes.resize(read);
        if (bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) bytes.erase(0, 3);
        result.bytes = std::move(bytes);
    }
    CloseHandle(file);
    return result;
}

std::optional<fs::path> findControlFile() {
    std::vector<fs::path> roots;
    wchar_t buffer[32768];
    if (const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, 32768); n && n < 32768) {
        std::error_code ec;
        for (const auto& app : fs::directory_iterator(fs::path(buffer) / L"Programs", ec))
            roots.push_back(app.path() / L"runtime_local");
    }
    if (const DWORD n = GetModuleFileNameW(nullptr, buffer, 32768); n && n < 32768)
        roots.push_back(fs::path(buffer).parent_path().parent_path().parent_path() / L"runtime_local");
    std::optional<fs::path> newest;
    fs::file_time_type newestTime{};
    for (const auto& root : roots) {
        std::error_code ec;
        for (const auto& data : fs::directory_iterator(root, ec)) {
            if (data.path().filename().wstring().rfind(L"user-data-", 0) != 0) continue;
            const auto candidate = data.path() / L"control.json";
            std::error_code ec2;
            if (!fs::is_regular_file(candidate, ec2) || !readControlFile(candidate).mine) continue;
            const auto time = fs::last_write_time(candidate, ec2);
            if (!ec2 && (!newest || time > newestTime)) { newest = candidate; newestTime = time; }
        }
    }
    return newest;
}

struct Connection {
    INTERNET_PORT port = 0;
    std::wstring token;
};

Connection readConnection(const std::wstring& explicitPath) {
    std::optional<fs::path> path;
    if (!explicitPath.empty()) path = fs::path(explicitPath);
    else {
        wchar_t buffer[32768];
        if (const DWORD n = GetEnvironmentVariableW(L"VEYRA_CONTROL_FILE", buffer, 32768); n && n < 32768) path = fs::path(buffer);
        else path = findControlFile();
    }
    std::error_code ec;
    if (!path || !fs::is_regular_file(*path, ec))
        finish(2, L"Veyra is not running, or local control is off. Turn on \"Allow local tools to control Veyra\" in Settings -> Recording & Camera (or pass -ControlFile).");
    const auto file = readControlFile(*path);
    if (file.opened && !file.mine)
        finish(2, L"The Veyra control file is not owned by your account; refusing to use it (" + path->wstring() + L").");
    const auto json = file.bytes ? Parser(wide(*file.bytes)).document() : std::nullopt;
    if (!json || json->type != Json::Object) finish(2, L"Cannot read the Veyra control file (" + path->wstring() + L").");
    Connection connection;
    connection.token = json->str(L"token");
    const auto endpoint = json->str(L"endpoint");
    if (connection.token.empty()) finish(2, L"The Veyra control file has no token (" + path->wstring() + L").");
    // The token only ever goes to the loopback endpoint Veyra listens on.
    const std::wstring prefix = L"http://127.0.0.1:", suffix = L"/control/";
    bool valid = endpoint.size() > prefix.size() + suffix.size() && endpoint.compare(0, prefix.size(), prefix) == 0 &&
                 endpoint.compare(endpoint.size() - suffix.size(), suffix.size(), suffix) == 0;
    if (valid) {
        const auto digits = endpoint.substr(prefix.size(), endpoint.size() - prefix.size() - suffix.size());
        valid = !digits.empty() && digits.size() <= 5 && digits.find_first_not_of(L"0123456789") == std::wstring::npos;
        const unsigned long port = valid ? wcstoul(digits.c_str(), nullptr, 10) : 0;
        valid = valid && port >= 1 && port <= 65535;
        connection.port = INTERNET_PORT(port);
    }
    if (!valid) finish(2, L"The Veyra control file names an unexpected endpoint; refusing to send the token there.");
    // The writer is still running: same pid and, when recorded, the same start time
    // (a reused pid is another program).
    const wchar_t* left = L"Veyra is not running (the control file is left over from an earlier run).";
    if (const auto* pid = json->get(L"pid"); pid && pid->type == Json::Number) {
        if (pid->number < 1 || pid->number > 2147483647.0) finish(2, left);
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid->number));
        // A pid we may not query is not trusted: it is another account's process (the
        // pid was reused), or a Veyra running elevated, which the helper does not support.
        if (!process) finish(2, left);
        {
            DWORD code = 0;
            FILETIME created{}, exited{}, kernel{}, user{};
            bool alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
            const auto started = json->str(L"started");
            if (alive && !started.empty() && GetProcessTimes(process, &created, &exited, &kernel, &user)) {
                const auto time = (std::uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
                alive = time == std::wcstoull(started.c_str(), nullptr, 10);
            }
            CloseHandle(process);
            if (!alive) finish(2, left);
        }
    }
    return connection;
}

// --- HTTP ------------------------------------------------------------------------
struct Reply {
    DWORD status = 0;
    std::string body;
};

std::optional<Reply> request(const Connection& c, const wchar_t* method, const std::wstring& route, const std::string& body) {
    std::optional<Reply> out;
    // No proxy: the request must stay on loopback.
    const HINTERNET session = WinHttpOpen(L"veyra-ctl/1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    const HINTERNET connect = session ? WinHttpConnect(session, L"127.0.0.1", c.port, 0) : nullptr;
    const std::wstring path = L"/control/" + route;
    const HINTERNET req = connect ? WinHttpOpenRequest(connect, method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                       WINHTTP_DEFAULT_ACCEPT_TYPES, 0)
                                  : nullptr;
    if (req) {
        WinHttpSetTimeouts(req, 2000, 2000, 5000, 5000);
        // Never follow a redirect: it would resend the bearer token to wherever it points.
        DWORD noRedirects = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &noRedirects, sizeof(noRedirects));
        std::wstring headers = L"Authorization: Bearer " + c.token + L"\r\n";
        if (std::wcscmp(method, L"POST") == 0) headers += L"Content-Type: application/json; charset=utf-8\r\n";
        if (WinHttpSendRequest(req, headers.c_str(), DWORD(headers.size()), const_cast<char*>(body.data()), DWORD(body.size()),
                               DWORD(body.size()), 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            Reply reply;
            DWORD size = sizeof(reply.status);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &reply.status, &size, WINHTTP_NO_HEADER_INDEX);
            for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(req, &available) || available == 0 || reply.body.size() > 1 << 20) break;
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(req, chunk.data(), available, &read) || read == 0) break;
                reply.body.append(chunk.data(), read);
            }
            out = std::move(reply);
        }
        WinHttpCloseHandle(req);
    }
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    return out;
}

bool asJson = false;

Json call(const Connection& c, const wchar_t* method, const std::wstring& route, const std::wstring& body = {}) {
    // Every POST carries a body: Veyra needs Content-Length, and {} is what routes
    // without parameters accept.
    const std::string bytes = std::wcscmp(method, L"POST") == 0 ? utf8(body.empty() ? L"{}" : body) : std::string();
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto reply = request(c, method, route, bytes);
        if (!reply || reply->status == 0) finish(2, L"Veyra is not reachable. It may have closed, or local control was turned off.");
        const auto parsed = Parser(wide(reply->body)).document();
        const Json json = parsed ? *parsed : Json();
        if (reply->status >= 200 && reply->status < 300) {
            if (asJson) say(wide(reply->body));
            return json;
        }
        // Writes are limited to one every 300 ms, reads to one every 250 ms: wait once and retry.
        if (reply->status == 429 && attempt == 0) { Sleep(350); continue; }
        if (reply->status == 404 && json.str(L"error") == L"not found")
            finish(2, L"Local control is off in Veyra, or this Veyra version does not support that command.");
        if (reply->status == 403) finish(2, L"Veyra refused the credentials (control was turned off and on again?). Re-run the command.");
        if (asJson) say(wide(reply->body));
        auto text = json.str(L"message");
        if (text.empty()) text = json.str(L"error");
        if (text.empty()) text = L"HTTP " + std::to_wstring(reply->status);
        finish(1, L"Refused (" + std::to_wstring(reply->status) + L"): " + text);
    }
    finish(1, L"Refused (429): rate limited");
}

void result(const Json& reply) {
    if (asJson) return;
    const auto message = reply.str(L"message");
    say(reply.str(L"result") + (message.empty() ? L"" : L": " + message));
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = wchar_t(towlower(c));
    return s;
}

bool switchValue(const std::wstring& value) {
    const auto v = lower(value);
    if (v == L"on" || v == L"true" || v == L"1" || v == L"enable" || v == L"enabled") return true;
    if (v == L"off" || v == L"false" || v == L"0" || v == L"disable" || v == L"disabled") return false;
    finish(3, L"Expected on or off, got '" + value + L"'.\r\n" + usage);
}

bool allDigits(const std::wstring& s, size_t most) {
    return !s.empty() && s.size() <= most && s.find_first_not_of(L"0123456789") == std::wstring::npos;
}

int run(const std::vector<std::wstring>& args) {
    std::wstring command, controlFile, name;
    bool haveName = false;
    long index = -1;
    std::vector<std::wstring> rest;
    for (size_t k = 0; k < args.size(); ++k) {
        const auto option = lower(args[k]);
        const bool hasValue = k + 1 < args.size();
        if (option == L"-controlfile" && hasValue) controlFile = args[++k];
        else if (option == L"-json") asJson = true;
        else if (option == L"-name" && hasValue) { name = args[++k]; haveName = true; }
        else if (option == L"-index" && hasValue) {
            if (!allDigits(args[k + 1], 6)) finish(3, usage);
            index = wcstol(args[++k].c_str(), nullptr, 10);
        } else if (command.empty()) command = lower(args[k]);
        else rest.push_back(args[k]);
    }
    std::wstring argument;
    for (const auto& part : rest) argument += (argument.empty() ? L"" : L" ") + part;
    // Blanks around the argument (e.g. inside quotes in a Stream Deck field) are not
    // part of it. -Name keeps its value exactly.
    const auto first = argument.find_first_not_of(L" \t");
    argument = first == std::wstring::npos ? std::wstring()
                                           : argument.substr(first, argument.find_last_not_of(L" \t") - first + 1);
    const auto key = lower(argument);
    if (command.empty()) finish(3, usage);

    if (command == L"state") {
        const auto c = readConnection(controlFile);
        const auto reply = call(c, L"GET", L"state");
        if (!asJson)
            for (const auto& [k, v] : reply.members) {
                std::wstring padded = k;
                padded.resize(std::max<size_t>(padded.size(), 20), L' ');
                say(padded + L": " + show(v));
            }
        return 0;
    }
    if (command == L"presets") {
        const auto c = readConnection(controlFile);
        const auto reply = call(c, L"GET", L"presets");
        if (asJson) return 0;
        const auto current = reply.str(L"current");
        say(L"Mode: " + reply.str(L"mode") + L"   Current: " + (current.empty() ? L"(custom)" : current));
        if (const auto* items = reply.get(L"items"))
            for (const auto& item : items->items) {
                const auto n = item.str(L"name"), label = item.str(L"label");
                std::wstring position = item.get(L"index") ? show(*item.get(L"index")) : L"";
                position.insert(0, position.size() < 4 ? 4 - position.size() : 0, L' ');
                say((n == current ? L"*" : L" ") + position + L"  " + n + (!label.empty() && label != n ? L"  (" + label + L")" : L""));
            }
        return 0;
    }
    std::wstring route, body;
    if (command == L"preset") {
        if (haveName) {
            if (!argument.empty()) finish(3, usage);
            route = L"preset"; body = L"{\"name\":" + quote(name) + L"}";
        } else if (index >= 0) {
            if (!argument.empty()) finish(3, usage);
            route = L"preset"; body = L"{\"index\":" + std::to_wstring(index) + L"}";
        } else if (argument.empty()) finish(3, usage);
        else if (key == L"next" || key == L"prev") route = L"preset/" + key;
        else if (allDigits(argument, 6)) {
            route = L"preset";
            body = L"{\"index\":" + std::to_wstring(wcstol(argument.c_str(), nullptr, 10)) + L"}";  // 007 -> 7
        }
        else { route = L"preset"; body = L"{\"name\":" + quote(argument) + L"}"; }
    } else if (command == L"fg") {
        std::wstring digits = key;
        if (!digits.empty() && digits.back() == L'x') digits.pop_back();
        if (key == L"cycle" || key == L"next") route = L"fg/multiplier/next";
        else if (allDigits(digits, 2)) { route = L"fg/multiplier"; body = L"{\"value\":" + std::to_wstring(wcstol(digits.c_str(), nullptr, 10)) + L"}"; }
        else { route = L"fg"; body = std::wstring(L"{\"enabled\":") + (switchValue(argument) ? L"true" : L"false") + L"}"; }
    } else if (command == L"sr" || command == L"nr") {
        route = command; body = std::wstring(L"{\"enabled\":") + (switchValue(argument) ? L"true" : L"false") + L"}";
    } else if (command == L"compare") {
        int mode = -1;
        if (key == L"off" || key == L"0") mode = 0;
        else if (key == L"original" || key == L"1") mode = 1;
        else if (key == L"split" || key == L"2") mode = 2;
        if (key == L"toggle") route = L"compare/toggle";
        else if (mode >= 0) { route = L"compare"; body = L"{\"mode\":" + std::to_wstring(mode) + L"}"; }
        else finish(3, usage);
    } else if (command == L"screenshot" && argument.empty()) {
        route = L"screenshot";
    } else if (command == L"record" && (key == L"start" || key == L"stop")) {
        route = L"record/" + key;
    } else if (command == L"replay" && key == L"save") {
        route = L"replay/save";
    } else {
        finish(3, usage);
    }
    const auto c = readConnection(controlFile);
    result(call(c, L"POST", route, body));
    return 0;
}

std::vector<std::wstring> arguments() {
    int count = 0;
    LPWSTR* list = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> args;
    for (int k = 1; list && k < count; ++k) args.emplace_back(list[k]);
    if (list) LocalFree(list);
    return args;
}
}  // namespace

#ifdef VEYRA_CTL_WINDOWLESS
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return run(arguments()); }
#else
int wmain() { return run(arguments()); }
#endif
