#include "veyra/engine/ExportJobManager.h"
#include "veyra/engine/ExportOptions.h"
namespace veyra::engine {
int runExportWorker(HANDLE) { return 1; }
std::wstring reserveExportTemporaryFile(const std::wstring&, std::wstring& error) {
    error = L"export removed";
    return {};
}
bool removeExportTemporaryFile(const std::wstring&, std::wstring&) { return true; }
}
