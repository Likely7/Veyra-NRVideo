#pragma once
#include <windows.h>
#include <cstdio>
#include <io.h>

namespace veyra {

// Call once in a helper process, before it loads any third-party code. Drivers,
// virtual cameras and speech runtimes may print to stdout, which would corrupt the
// reply the player reads. The returned private handle carries the reply; anything
// else written to stdout goes to NUL. Null on failure.
inline HANDLE takeReplyOutput() {
    const HANDLE self = GetCurrentProcess(), original = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE reply = nullptr;
    if (!original || original == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(self, original, self, &reply, 0, FALSE, DUPLICATE_SAME_ACCESS)) return nullptr;
    // Modules sharing this C runtime use its stdout; the rest ask Windows for the handle.
    FILE* sink = nullptr;
    const bool redirected = freopen_s(&sink, "NUL", "w", stdout) == 0 && sink;
    SetStdHandle(STD_OUTPUT_HANDLE, redirected ? reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(sink))) : nullptr);
    return reply;
}

} // namespace veyra
