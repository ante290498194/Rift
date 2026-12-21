#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/offsets.h"

namespace af {

// One Roblox client found in the process list, as listed by the instance
// picker. `user` is the DisplayName of its LocalPlayer, empty while the client
// is still loading or when the handle was refused (macro not as admin).
struct RobloxInstance {
    uint32_t pid = 0;
    std::string user;
    bool opened = false;   // handle opened read-only
    bool resolved = false; // DataModel + LocalPlayer found
};

// Read-only scan of every RobloxPlayerBeta.exe: each one is opened with
// PROCESS_VM_READ only, so the picker never touches the game.
std::vector<RobloxInstance> list_instances(Offsets& offsets);

} // namespace af
