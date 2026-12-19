#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <optional>

#include "core/game.h"
#include "core/obstacle_ia.h"
#include "core/vec3.h"

namespace af {

class NavAI {
public:
    NavAI() = default;

    // Decide next movement direction based on current state and obstacles
    // Returns a direction vector (dx, dz) normalized to length 1
    Vec3 decide(double px, double py, double pz,
                double tx, double tz,
                const std::vector<const IAObstacle*>& obstacles,
                long long now);

    // Reset AI state (call when starting a new target/farm session)
    void reset();

    // Get current state for debugging
    int state() const { return static_cast<int>(state_); }

private:
    int state_ = 0; // 0 = approaching, 1 = avoiding, 2 = stuck, 3 = recovering
};

} // namespace af
