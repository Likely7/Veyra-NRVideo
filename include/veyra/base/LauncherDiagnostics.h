#pragma once

namespace veyra::portable::launcherText {
// Native launcher dialogs stay bilingual even when the player or Qt is missing.
// The Chinese strings are also the source keys for the translation catalog.
inline constexpr wchar_t missing[] = L"Main program file not found. Repair Veyra with the official installer or check Protection history in Windows Security.";
inline constexpr wchar_t redirected[] = L"The program path contains a link or cloud placeholder. Put Veyra in a regular local folder.";
inline constexpr wchar_t wrongType[] = L"The program path has an unexpected file type. Repair Veyra with the official installer.";
inline constexpr wchar_t inspect[] = L"Windows could not read the program path.";
inline constexpr wchar_t start[] = L"Windows could not start the program.";
inline constexpr wchar_t wait[] = L"Windows could not wait for the program to exit.";
inline constexpr wchar_t exitCode[] = L"Windows could not read the program's exit code.";
inline constexpr wchar_t denied[] = L"Check access to the installation folder, system policy and your security software's protection history.";
inline constexpr wchar_t damaged[] = L"The file may be damaged or incompatible with this Windows system. Repair Veyra with the official installer.";
inline constexpr wchar_t blocked[] = L"Windows reports that security software blocked or removed the file. Check Protection history.";
inline constexpr wchar_t lock[] = L"Windows could not acquire the installation lock. Check access to the Veyra folder.";
inline constexpr wchar_t dependency[] = L"The program is missing runtime components. Repair Veyra with the official installer.";
inline constexpr wchar_t windowsError[] = L"Windows error {}";
inline constexpr wchar_t logPath[] = L"Diagnostic log";
}
