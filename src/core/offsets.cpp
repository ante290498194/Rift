#include "core/offsets.h"

namespace af {

std::mutex g_offsets_lock;

void Offsets::apply_json(const std::string& /*json*/) {
    // Offsets now come from offsets/verifiedoffsets.hpp; remote JSON loading removed.
}

} // namespace af
