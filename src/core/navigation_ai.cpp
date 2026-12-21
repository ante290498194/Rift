#include "core/navigation_ai.h"
#include <cmath>

namespace af {

Vec3 NavAI::decide(double px, double py, double pz,
                   double tx, double tz,
                   const std::vector<const IAObstacle*>& obstacles,
                   long long now) {
    (void)px; (void)py; (void)pz;
    (void)tx; (void)tz;
    (void)obstacles; (void)now;

    // Simple default: move directly toward target
    double dx = tx - px;
    double dz = tz - pz;
    double dist = std::sqrt(dx * dx + dz * dz);
    if (dist > 0.001) {
        dx /= dist;
        dz /= dist;
    } else {
        dx = 0.0;
        dz = 0.0;
    }

    state_ = 0; // approaching
    return Vec3{dx, 0.0, dz};
}

void NavAI::reset() {
    state_ = 0;
}

} // namespace af
