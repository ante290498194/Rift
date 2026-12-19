#include "core/instances.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>

#include "core/game.h"
#include "core/memory.h"

namespace af {

namespace {

// Every client in the process list, lowest pid first so the rows keep their
// order between two refreshes.
std::vector<uint32_t> roblox_pids() {
    std::vector<uint32_t> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snap, &entry)) {
        do {
            std::string exe = to_utf8(std::wstring(entry.szExeFile));
            for (char& c : exe) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
            if (exe == "robloxplayerbeta.exe") pids.push_back(entry.th32ProcessID);
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    std::sort(pids.begin(), pids.end());
    return pids;
}

} // namespace

std::vector<RobloxInstance> list_instances(Offsets& offsets) {
    std::vector<RobloxInstance> out;
    for (const uint32_t pid : roblox_pids()) {
        RobloxInstance inst;
        inst.pid = pid;
        // Own read-only handle per client: the picker must be able to name a
        // window the macro is not attached to.
        Memory mem("RobloxPlayerBeta.exe");
        inst.opened = mem.attach(pid);
        if (inst.opened) {
            Game game(mem, offsets);
            if (game.resolve() && game.attached() && game.local_player) {
                inst.user = trim(game.inst_name(game.local_player));
                inst.resolved = !inst.user.empty();
            }
        }
        out.push_back(std::move(inst));
    }
    return out;
}

} // namespace af
