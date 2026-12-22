#include "veyra/ReplyOutput.h"
#include <cstring>
#include <iostream>
#include <string>

namespace {
constexpr char reply[] = "VCQ1\0\n\r\x1a reply";

void print(const char* text) {
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, DWORD(std::strlen(text)), &written, nullptr);
    std::printf("%s", text);
    std::fflush(stdout);
    std::cout << text << std::flush;
    _write(1, text, unsigned(std::strlen(text)));
}

int child(bool isolated) {
    const HANDLE output = isolated ? veyra::takeReplyOutput() : GetStdHandle(STD_OUTPUT_HANDLE);
    if (!output) return 1;
    print("[driver] loaded\n");
    // More than a pipe buffer: discarded output must not block the helper either.
    if (isolated) for (int i = 0; i < 2000; ++i) print("[driver] a chatty third-party log line\n");
    DWORD written = 0;
    const bool ok = WriteFile(output, reply, sizeof(reply), &written, nullptr) && written == sizeof(reply);
    print("[driver] unloaded\n");
    return ok ? 0 : 1;
}

std::string run(const wchar_t* mode, DWORD& exitCode) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" " + mode;
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 0)) return {};
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = write;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(exe, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, nullptr, &startup, &process);
    CloseHandle(write);
    std::string output;
    if (started) {
        char buffer[4096];
        DWORD n = 0;
        while (ReadFile(read, buffer, sizeof(buffer), &n, nullptr) && n) output.append(buffer, n);
        WaitForSingleObject(process.hProcess, INFINITE);
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(read);
    return output;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1) return child(std::strcmp(argv[1], "isolated") == 0);
    const std::string expected(reply, sizeof(reply));
    DWORD exitCode = 1;
    const auto plain = run(L"plain", exitCode);
    const bool reproduced = exitCode == 0 && plain != expected && plain.find(expected) != std::string::npos;
    exitCode = 1;
    const bool isolated = run(L"isolated", exitCode) == expected && exitCode == 0;
    std::cout << (reproduced ? "PASS " : "FAIL ") << "third-party output corrupts a shared stdout\n"
              << (isolated ? "PASS " : "FAIL ") << "the reply arrives byte for byte on its own handle\n";
    return reproduced && isolated ? 0 : 1;
}
