#pragma once

#include <string>

namespace af {

// Restarts the macro (helper used by the overlay).
bool relaunch(const std::string& extra_args = "");

} // namespace af
