// Stand-in for veyra_qml_ui.exe in launcher layout tests: records which directory ran
// (version-tag.txt next to it) into <root>/player-runs.txt and exits with exit-code.txt.
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
namespace fs = std::filesystem;
static std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}
int wmain(int argc, wchar_t** argv) {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path dir = fs::path(self).parent_path();
    fs::path root = dir;
    for (int i = 0; i < 4 && !fs::exists(root / L"portable-package.txt"); ++i) root = root.parent_path();
    std::string args;
    for (int i = 1; i < argc; ++i) {
        char buf[512]{};
        WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, buf, sizeof(buf), nullptr, nullptr);
        args += std::string(i > 1 ? " " : "") + buf;
    }
    std::ofstream log(root / L"player-runs.txt", std::ios::app | std::ios::binary);
    log << readFile(dir / L"version-tag.txt") << "|" << dir.filename().string() << "|" << args << "\n";
    log.close();
    const auto code = readFile(dir / L"exit-code.txt");
    return code.empty() ? 0 : std::atoi(code.c_str());
}
