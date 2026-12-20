#include "core/process.h"

#include <windows.h>

namespace af {

bool relaunch(const std::string& extra_args) {
    wchar_t exe[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (len == 0) return false;

    std::wstring cmd = L"\"" + std::wstring(exe, len) + L"\"";
    if (!extra_args.empty()) {
        cmd += L" ";
        cmd.append(extra_args.begin(), extra_args.end());
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring mutable_cmd = cmd;
    const BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                                   CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi);
    if (!ok) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

} // namespace af
