#include "core/obstacle_ia.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "core/navigator.h"

namespace af {

namespace {

constexpr double kGroupDist = 6.0;     // max distance to group obstacles into a wall
constexpr double kGroupLen = 12.0;     // max length of a wall segment
constexpr double kCharHeight = 5.0;    // character height for Y filtering

// Shape classification thresholds.
constexpr double kFloorMaxHeight = 3.0;     // thin in Y → floor/ceiling
constexpr double kPillarMaxWidth = 4.0;     // narrow in X and Z → pillar
constexpr double kRampMinHeight = 4.0;      // tall enough to be a ramp/wall
constexpr double kRampAspectMin = 1.5;      // width/height or height/width ratio

double cross_product(double ox, double oz, double ax, double az,
                     double bx, double bz) {
    return (ax - ox) * (bz - oz) - (az - oz) * (bx - ox);
}

} // namespace

ObstacleIA::ObstacleIA() = default;

ObstacleShape ObstacleIA::classify_shape(const Obstacle& o) {
    const double width_x = o.hx * 2.0;
    const double width_z = o.hz * 2.0;
    const double height_y = o.y1 - o.y0;
    const double max_w = std::max(width_x, width_z);
    const double min_w = std::min(width_x, width_z);

    // Very thin in Y → floor or ceiling
    if (height_y <= kFloorMaxHeight && max_w > 4.0) {
        if (o.y0 > 20.0) return ObstacleShape::Ceiling;
        return ObstacleShape::Floor;
    }

    // Narrow in X and Z, tall in Y → pillar
    if (min_w <= kPillarMaxWidth && height_y > kRampMinHeight) {
        return ObstacleShape::Pillar;
    }

    // Tall in Y, wide in at least one horizontal axis → wall or ramp
    if (height_y > kRampMinHeight && max_w > kRampAspectMin) {
        if (max_w > 2.0 * min_w && min_w > 0.5) {
            return ObstacleShape::Ramp;
        }
        return ObstacleShape::Wall;
    }

    return ObstacleShape::Unknown;
}

bool ObstacleIA::generate(const std::vector<Obstacle>& raw_obstacles,
                          ObstacleUpdateMode mode,
                          double player_px, double player_py, double player_pz,
                          double max_range, double cache_distance_threshold) {
    mode_ = mode;
    cache_distance_threshold_ = cache_distance_threshold;
    max_range_ = max_range;

    // Cached mode: skip regeneration if player hasn't moved past threshold.
    if (mode_ == ObstacleUpdateMode::Cached && !ia_obstacles_.empty()) {
        const double d = dist3d(player_px, player_py, player_pz,
                                last_gen_px_, last_gen_py_, last_gen_pz_);
        if (d <= cache_distance_threshold_) {
            return false;  // no change
        }
    }

    ia_obstacles_.clear();
    if (raw_obstacles.empty()) {
        last_gen_px_ = player_px;
        last_gen_py_ = player_py;
        last_gen_pz_ = player_pz;
        last_gen_t_ = 0;
        return true;
    }

    // Filter by distance from player (max_range) and Y-overlap with character.
    const double char_bottom = player_py;
    const double char_top = player_py + kCharHeight;
    std::vector<Obstacle> filtered;
    filtered.reserve(raw_obstacles.size());
    for (const auto& o : raw_obstacles) {
        // Distance check using center point.
        const double d = dist3d(o.x, o.y0, o.z, player_px, player_py, player_pz);
        if (d > max_range_) continue;

        // Y-overlap: obstacle must intersect the character's vertical range.
        if (o.y1 <= char_bottom || o.y0 >= char_top) continue;

        filtered.push_back(o);
    }

    // Group nearby aligned obstacles into wall segments.
    const auto groups = group_walls(filtered);

    for (const auto& group : groups) {
        if (group.size() == 1) {
            // Single obstacle → square footprint from its 3D bounds.
            const auto& o = group[0];
            IAObstacle obs;
            obs.shape = classify_shape(o);
            obs.min_x = o.x - o.hx; obs.max_x = o.x + o.hx;
            obs.min_y = o.y0; obs.max_y = o.y1;
            obs.min_z = o.z - o.hz; obs.max_z = o.z + o.hz;
            obs.cx = o.x; obs.cy = (o.y0 + o.y1) * 0.5; obs.cz = o.z;
            obs.hx = o.hx; obs.hz = o.hz;
            obs.points = {
                {o.x - o.hx, o.z - o.hz},
                {o.x + o.hx, o.z + o.hz},
            };
            ia_obstacles_.push_back(obs);
        } else {
            // Multiple obstacles → convex polygon hull of their XZ footprints.
            const auto hull = convex_hull(group);
            if (hull.size() < 3) {
                // Fall back to bounding square of the group.
                double min_x = group[0].x - group[0].hx;
                double max_x = group[0].x + group[0].hx;
                double min_y = group[0].y0, max_y = group[0].y1;
                double min_z = group[0].z - group[0].hz;
                double max_z = group[0].z + group[0].hz;
                double cx = 0.0, cy = 0.0, cz = 0.0;
                double hx = 0.0, hz = 0.0;
                for (const auto& o : group) {
                    min_x = std::min(min_x, o.x - o.hx);
                    max_x = std::max(max_x, o.x + o.hx);
                    min_y = std::min(min_y, o.y0);
                    max_y = std::max(max_y, o.y1);
                    min_z = std::min(min_z, o.z - o.hz);
                    max_z = std::max(max_z, o.z + o.hz);
                    cx += o.x; cy += (o.y0 + o.y1) * 0.5; cz += o.z;
                    hx = std::max(hx, o.hx);
                    hz = std::max(hz, o.hz);
                }
                const size_t n = group.size();
                cx /= static_cast<double>(n);
                cy /= static_cast<double>(n);
                cz /= static_cast<double>(n);

                IAObstacle obs;
                obs.shape = classify_shape(group[0]);
                obs.min_x = min_x; obs.max_x = max_x;
                obs.min_y = min_y; obs.max_y = max_y;
                obs.min_z = min_z; obs.max_z = max_z;
                obs.cx = cx; obs.cy = cy; obs.cz = cz;
                obs.hx = hx; obs.hz = hz;
                obs.points = {{min_x, min_z}, {max_x, max_z}};
                ia_obstacles_.push_back(obs);
            } else {
                IAObstacle obs;
                obs.shape = classify_shape(group[0]);
                obs.points = hull;

                // Compute 3D bounds from the group.
                double min_x = hull[0].first, max_x = hull[0].first;
                double min_z = hull[0].second, max_z = hull[0].second;
                double min_y = group[0].y0, max_y = group[0].y1;
                double cx = 0.0, cy = 0.0, cz = 0.0;
                double hx = 0.0, hz = 0.0;
                for (const auto& o : group) {
                    min_x = std::min(min_x, o.x - o.hx);
                    max_x = std::max(max_x, o.x + o.hx);
                    min_y = std::min(min_y, o.y0);
                    max_y = std::max(max_y, o.y1);
                    min_z = std::min(min_z, o.z - o.hz);
                    max_z = std::max(max_z, o.z + o.hz);
                    cx += o.x; cy += (o.y0 + o.y1) * 0.5; cz += o.z;
                    hx = std::max(hx, o.hx);
                    hz = std::max(hz, o.hz);
                }
                const size_t n = group.size();
                cx /= static_cast<double>(n);
                cy /= static_cast<double>(n);
                cz /= static_cast<double>(n);

                obs.min_x = min_x; obs.max_x = max_x;
                obs.min_y = min_y; obs.max_y = max_y;
                obs.min_z = min_z; obs.max_z = max_z;
                obs.cx = cx; obs.cy = cy; obs.cz = cz;
                obs.hx = hx; obs.hz = hz;
                ia_obstacles_.push_back(obs);
            }
        }
    }

    last_gen_px_ = player_px;
    last_gen_py_ = player_py;
    last_gen_pz_ = player_pz;
    last_gen_t_ = 0;
    return true;
}

std::vector<std::pair<double, double>> ObstacleIA::convex_hull(
    const std::vector<Obstacle>& group) {
    // Collect all corner points of all obstacles in the group.
    std::vector<std::pair<double, double>> pts;
    pts.reserve(group.size() * 4);
    for (const auto& o : group) {
        pts.emplace_back(o.x - o.hx, o.z - o.hz);
        pts.emplace_back(o.x + o.hx, o.z - o.hz);
        pts.emplace_back(o.x - o.hx, o.z + o.hz);
        pts.emplace_back(o.x + o.hx, o.z + o.hz);
    }
    if (pts.size() < 3) return pts;

    // Monotone chain convex hull.
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());

    std::vector<std::pair<double, double>> hull;
    hull.reserve(pts.size() + 1);

    // Lower hull
    for (size_t i = 0; i < pts.size(); ++i) {
        while (hull.size() >= 2 &&
               cross_product(hull[hull.size() - 2].first, hull[hull.size() - 2].second,
                             hull[hull.size() - 1].first, hull[hull.size() - 1].second,
                             pts[i].first, pts[i].second) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(pts[i]);
    }

    // Upper hull
    const size_t lower_size = hull.size() + 1;
    for (int i = static_cast<int>(pts.size()) - 2; i >= 0; --i) {
        while (hull.size() >= lower_size &&
               cross_product(hull[hull.size() - 2].first, hull[hull.size() - 2].second,
                             hull[hull.size() - 1].first, hull[hull.size() - 1].second,
                             pts[i].first, pts[i].second) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(pts[i]);
    }

    hull.pop_back();  // last point repeats first
    return hull;
}

std::vector<std::vector<Obstacle>> ObstacleIA::group_walls(
    const std::vector<Obstacle>& raw) {
    std::vector<std::vector<Obstacle>> groups;
    std::vector<bool> used(raw.size(), false);

    // Sort by X then Z for deterministic grouping.
    std::vector<size_t> order(raw.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (raw[a].x != raw[b].x) return raw[a].x < raw[b].x;
        return raw[a].z < raw[b].z;
    });

    for (size_t i : order) {
        if (used[i]) continue;
        used[i] = true;
        std::vector<Obstacle> group;
        group.push_back(raw[i]);

        // Try to extend the group with nearby aligned obstacles.
        bool extended = true;
        while (extended) {
            extended = false;
            const auto& last = group.back();
            for (size_t j = 0; j < raw.size(); ++j) {
                if (used[j]) continue;
                const auto& o = raw[j];
                const double dx = o.x - last.x;
                const double dz = o.z - last.z;
                const double d = std::sqrt(dx * dx + dz * dz);
                if (d > kGroupDist) continue;

                // Check alignment: obstacles must be roughly on the same line
                // as the group's dominant axis.
                bool aligned = false;
                if (group.size() == 1) {
                    aligned = true;
                } else {
                    const auto& prev = group[group.size() - 2];
                    const double gdx = last.x - prev.x;
                    const double gdz = last.z - prev.z;
                    const double gdist = std::sqrt(gdx * gdx + gdz * gdz);
                    if (gdist > 0.0) {
                        const double ux = gdx / gdist;
                        const double uz = gdz / gdist;
                        const double along = dx * ux + dz * uz;
                        const double cross = std::fabs(dx * uz - dz * ux);
                        if (along > 0.0 && along < kGroupLen && cross < 2.0) {
                            aligned = true;
                        }
                    }
                }
                if (aligned) {
                    used[j] = true;
                    group.push_back(o);
                    extended = true;
                }
            }
        }

        if (group.size() >= 2) {
            groups.push_back(group);
        } else {
            std::vector<Obstacle> single;
            single.push_back(raw[i]);
            groups.push_back(single);
        }
    }

    return groups;
}

double ObstacleIA::dist3d(double x1, double y1, double z1, double x2, double y2, double z2) const {
    const double dx = x1 - x2;
    const double dy = y1 - y2;
    const double dz = z1 - z2;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double ObstacleIA::dist2d(double x1, double z1, double x2, double z2) const {
    const double dx = x1 - x2;
    const double dz = z1 - z2;
    return std::sqrt(dx * dx + dz * dz);
}

} // namespace af
