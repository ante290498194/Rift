#pragma once

#include <string>

namespace af {
namespace sound {

// Plays a short UI sound ("tab", "on", "off"). Falls back to a generated wav
// when the assets/sounds folder is missing.
void play(const std::string& name);

} // namespace sound
} // namespace af
