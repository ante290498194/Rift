#include "core/boat_model.h"

#include <algorithm>
#include <cmath>

namespace af {

namespace {

// How far around the boat the map is collected, in studs. Wide enough that the
// rocks ahead are already known when the boat starts its dodge.
constexpr double kScanRadius = 2000.0;
constexpr int kMaxObstacles = 12000;
constexpr int kMaxQueue = 40000;
// Deep enough for Workspace > Map > Island > Rock > Part chains; parts are
// collected at any depth, only descending into Models/Folders is capped.
constexpr int kMaxDepth = 6;
// Long parts (dock walls, piers) are laid out as a chain of circles along their
// long axis so the boat can hug a wall instead of avoiding one huge blob.
constexpr int kMaxChain = 20;

bool is_part_class(const std::string& cls) {
    return cls == "Part" || cls == "MeshPart" || cls == "UnionOperation" ||
           cls == "TrussPart" || cls == "WedgePart" || cls == "CornerWedgePart" ||
           cls == "SpawnLocation" || cls == "Seat" || cls == "VehicleSeat" ||
           cls == "FlagStand" || cls == "Platform";
}

} // namespace

// ---------------------------------------------------------------- obstacle map

void ObstacleMap::reset() {
    items_.clear();
    pending_.clear();
    queue_.clear();
    cursor_ = 0;
    scanning_ = false;
    done_ = false;
    cx_ = 0.0;
    cz_ = 0.0;
    radius_ = 0.0;
    y_ref_ = 0.0;
}

void ObstacleMap::maybe_restart(double cx, double cz, double y_ref) {
    const double dx = cx - cx_;
    const double dz = cz - cz_;
    const double moved = std::sqrt(dx * dx + dz * dz);
    const bool fresh = queue_.empty() && items_.empty() && !done_;
    if (!fresh) {
        // Once the map is complete it stays valid until the boat leaves the
        // scanned area; a running pass only restarts if the boat drove away.
        const double limit = done_ ? kScanRadius * 0.5 : kScanRadius * 0.9;
        if (moved <= limit && std::fabs(y_ref - y_ref_) <= 12.0) return;
    }
    // A new pass starts: the old snapshot stays in items_ (so the queries keep
    // working) until the new one is complete, then it is replaced.
    pending_.clear();
    queue_.clear();
    cursor_ = 0;
    scanning_ = false;
    done_ = false;
    cx_ = cx;
    cz_ = cz;
    radius_ = kScanRadius;
    y_ref_ = y_ref;
}

bool ObstacleMap::step(Game& game, uint64_t character, uint64_t boat_model, int budget) {
    if (done_) return true;
    if (!game.workspace) return false;
    if (!scanning_) {
        scanning_ = true;
        for (uint64_t child : game.inst_children(game.workspace)) {
            queue_.push_back({child, 1});
        }
    }
    if (budget < 1) budget = 1;
    const double r2 = radius_ * radius_;
    for (int i = 0; i < budget; ++i) {
        if (cursor_ >= queue_.size()) {
            done_ = true;
            scanning_ = false;
            queue_.clear();
            cursor_ = 0;
            // The pass is complete: the fresh snapshot is merged into the one
            // the boat steers with, so nothing already known is lost.
            merge_snapshot();
            return true;
        }
        const Node node = queue_[cursor_++];
        // The character and the driven boat are not obstacles.
        if (!node.inst || node.inst == character || node.inst == boat_model) continue;
        const std::string cls = game.inst_class(node.inst);
        if (cls.empty()) continue;
        if (is_part_class(cls)) {
            if (static_cast<int>(pending_.size()) >= kMaxObstacles) continue;
            const auto pos = game.part_pos(node.inst);
            const auto size = game.part_size(node.inst);
            if (!pos || !size) continue;
            const double dx = pos->x - cx_;
            const double dz = pos->z - cz_;
            if (dx * dx + dz * dz > r2) continue;
            const double top = pos->y + size->y * 0.5;
            // Only the seabed and things clearly under the hull are dropped: a
            // low rock breaking the surface by a stud still stops the boat.
            if (top < y_ref_ - 2.5) continue;
            // Size.X runs along the part's RightVector, Size.Z along its
            // LookVector: the longer one is the wall direction.
            const auto axes = game.part_axes(node.inst);
            double ax = 0.0;
            double az = 0.0;
            double half_long = 0.0;
            double half_short = 0.0;
            if (axes) {
                const bool along_z = size->z >= size->x;
                ax = along_z ? axes->fx : axes->rx;
                az = along_z ? axes->fz : axes->rz;
                half_long = (along_z ? size->z : size->x) * 0.5;
                half_short = (along_z ? size->x : size->z) * 0.5;
            } else {
                // Rotation unreadable: fall back to one conservative circle.
                half_short = 0.5 * std::sqrt(size->x * size->x + size->z * size->z);
                half_long = 0.0;
            }
            if (half_short < 0.6 && half_long < 0.6) continue; // signs, decals
            // A part several hundred studs across is the sea, the ground or a
            // map wall: it cannot be steered around and would veto every
            // heading, so it is not an obstacle for the boat.
            if (half_long > 350.0 || half_short > 350.0) continue;
            int n = 1;
            if (half_long > half_short * 1.5) {
                // One disc every ~thickness so the chain stays convex.
                const double stride = std::max(1.6, 2.0 * half_short);
                n = static_cast<int>(std::ceil(2.0 * half_long / stride));
                n = std::max(1, std::min(kMaxChain, n));
            }
            const double step = n > 1 ? 2.0 * half_long / n : 0.0;
            const double rad = std::max(0.9, std::max(half_short, step * 0.5));
            for (int i = 0; i < n; ++i) {
                if (static_cast<int>(pending_.size()) >= kMaxObstacles) break;
                const double off = n > 1 ? -half_long + step * (i + 0.5) : 0.0;
                MapObstacle o;
                o.x = pos->x + ax * off;
                o.z = pos->z + az * off;
                o.r = rad;
                o.top = top;
                pending_.push_back(o);
            }
            continue;
        }
        // Only models and folders are searched: entering a part would be a
        // dead end and entering Terrain would collect the whole map as one box.
        if (cls != "Model" && cls != "Folder") continue;
        if (node.depth >= kMaxDepth) continue;
        if (static_cast<int>(queue_.size()) >= kMaxQueue) continue;
        for (uint64_t child : game.inst_children(node.inst)) {
            queue_.push_back({child, node.depth + 1});
        }
    }
    return false;
}

void ObstacleMap::merge_snapshot() {
    // Union of the old snapshot and the finished pass, pruned to the area
    // around the new centre so the list cannot grow without bound.
    const double r = radius_ + 500.0;
    const double r2 = r * r;
    std::vector<MapObstacle> merged;
    merged.reserve(items_.size() + pending_.size());
    for (const MapObstacle& o : items_) {
        const double dx = o.x - cx_;
        const double dz = o.z - cz_;
        if (dx * dx + dz * dz <= r2) merged.push_back(o);
    }
    merged.insert(merged.end(), pending_.begin(), pending_.end());
    if (static_cast<int>(merged.size()) > kMaxObstacles) {
        // Too many: the ones closest to the boat are the ones that matter.
        std::nth_element(merged.begin(), merged.begin() + kMaxObstacles, merged.end(),
                         [&](const MapObstacle& a, const MapObstacle& b) {
                             const double ax = a.x - cx_;
                             const double az = a.z - cz_;
                             const double bx = b.x - cx_;
                             const double bz = b.z - cz_;
                             return ax * ax + az * az < bx * bx + bz * bz;
                         });
        merged.resize(kMaxObstacles);
    }
    items_.swap(merged);
    pending_.clear();
}

double ObstacleMap::ray_clear(double x, double z, double dx, double dz, double len,
                              double radius) const {
    double best = len;
    const double len2 = dx * dx + dz * dz;
    if (len2 < 1.0e-6) return 0.0;
    const double il = 1.0 / std::sqrt(len2);
    dx *= il;
    dz *= il;
    for (const MapObstacle& o : items_) {
        const double ox = o.x - x;
        const double oz = o.z - z;
        const double t = ox * dx + oz * dz; // distance along the ray
        const double rr = radius + o.r;
        if (t < -rr || t > best + rr) continue;
        const double px = ox - dx * t;
        const double pz = oz - dz * t;
        const double d2 = px * px + pz * pz;
        if (d2 > rr * rr) continue;
        const double back = std::sqrt(std::max(0.0, rr * rr - d2));
        const double hit = t - back;
        if (hit < best) best = hit < 0.0 ? 0.0 : hit;
    }
    return best;
}

double ObstacleMap::hull_clear(double x, double z, double hx, double hz,
                               const HullShape& hull) const {
    if (items_.empty()) return 1.0e9;
    double best = 1.0e9;
    const std::vector<double>& discs =
        hull.discs.empty() ? std::vector<double>{0.0} : hull.discs;
    const double r = hull.discs.empty() ? 1.0 : hull.disc_radius;
    for (const MapObstacle& o : items_) {
        for (double d : discs) {
            const double cx = x + hx * d;
            const double cz = z + hz * d;
            const double dx = o.x - cx;
            const double dz = o.z - cz;
            const double gap = std::sqrt(dx * dx + dz * dz) - o.r - r;
            if (gap < best) best = gap;
        }
    }
    return best;
}

double ObstacleMap::nearest(double x, double z) const {
    double best = 1.0e9;
    for (const MapObstacle& o : items_) {
        const double dx = o.x - x;
        const double dz = o.z - z;
        const double gap = std::sqrt(dx * dx + dz * dz) - o.r;
        if (gap < best) best = gap;
    }
    return best;
}

const MapObstacle* ObstacleMap::nearest_item(double x, double z) const {
    const MapObstacle* pick = nullptr;
    double best = 1.0e9;
    for (const MapObstacle& o : items_) {
        const double dx = o.x - x;
        const double dz = o.z - z;
        const double gap = std::sqrt(dx * dx + dz * dz) - o.r;
        if (gap < best) {
            best = gap;
            pick = &o;
        }
    }
    return pick;
}

// ------------------------------------------------------------------ boat model

void BoatModel::reset() {
    hull_ = HullShape{};
    parts_.clear();
    dyn_ = BoatDynamics{};
    have_last_ = false;
    last_pos_ = Vec3{};
    last_hx_ = 0.0;
    last_hz_ = 0.0;
    last_speed_ = 0.0;
    last_t_ = 0;
}

bool BoatModel::bind(Game& game, uint64_t boat_model, uint64_t seat, const Vec3& seat_pos,
                     double hx, double hz) {
    hull_ = HullShape{};
    parts_.clear();
    if (!boat_model) return false;
    const double bl = std::sqrt(hx * hx + hz * hz);
    if (bl < 0.001) return false;
    hx /= bl;
    hz /= bl;
    const double rx = -hz; // starboard
    const double rz = hx;

    struct Node {
        uint64_t inst = 0;
        int depth = 0;
    };
    std::vector<Node> stack;
    stack.push_back({boat_model, 0});
    if (seat && boat_model == seat) stack.push_back({seat, 0});
    double front = -1.0e9;
    double back = 1.0e9;
    double half_wid = 0.0;
    double height = 0.0;
    int visited = 0;
    while (!stack.empty() && visited < 500) {
        const Node node = stack.back();
        stack.pop_back();
        ++visited;
        if (!node.inst) continue;
        const std::string cls = game.inst_class(node.inst);
        if (is_part_class(cls)) {
            const auto pos = game.part_pos(node.inst);
            const auto size = game.part_size(node.inst);
            if (!pos || !size) continue;
            BoatPart part;
            part.inst = node.inst;
            part.name = game.inst_name(node.inst);
            part.cls = cls;
            part.x = pos->x;
            part.y = pos->y;
            part.z = pos->z;
            part.sx = size->x;
            part.sy = size->y;
            part.sz = size->z;
            parts_.push_back(part);
            // Conservative footprint in the boat frame.
            const double rad = 0.5 * std::sqrt(size->x * size->x + size->z * size->z);
            if (rad < 0.2) continue;
            const double dx = pos->x - seat_pos.x;
            const double dz = pos->z - seat_pos.z;
            const double fwd = dx * hx + dz * hz;
            const double side = dx * rx + dz * rz;
            front = std::max(front, fwd + rad);
            back = std::min(back, fwd - rad);
            half_wid = std::max(half_wid, std::fabs(side) + rad);
            height = std::max(height, size->y);
            continue;
        }
        if (node.depth >= 3) continue;
        for (uint64_t child : game.inst_children(node.inst)) {
            stack.push_back({child, node.depth + 1});
        }
    }
    if (parts_.empty() || front <= back) return false;
    hull_.front = std::max(1.0, front);
    hull_.back = std::min(-1.0, back);
    hull_.half_wid = std::clamp(half_wid, 0.8, 10.0);
    hull_.height = height;
    hull_.parts = static_cast<int>(parts_.size());
    // Collision circles: enough of them to cover the hull without gaps.
    const double w = std::max(0.9, std::min(hull_.half_wid, 6.0));
    const double span = hull_.front - hull_.back;
    int n = static_cast<int>(std::ceil(span / (2.0 * w)));
    n = std::clamp(n, 1, 8);
    hull_.discs.clear();
    for (int i = 0; i < n; ++i) {
        hull_.discs.push_back(hull_.back + span * (i + 0.5) / n);
    }
    hull_.disc_radius = w;
    hull_.valid = true;
    return true;
}

void BoatModel::sample(long long now, const Vec3& seat, const std::optional<Vec3>& velocity,
                       bool have_bow, double hx, double hz, double throttle, double steer) {
    if (!have_last_) {
        have_last_ = true;
        last_pos_ = seat;
        last_hx_ = hx;
        last_hz_ = hz;
        last_t_ = now;
        dyn_.valid = true;
        return;
    }
    double dt = static_cast<double>(now - last_t_) / 1000.0;
    if (dt < 0.005) return;
    if (dt > 0.5) dt = 0.5;

    // Speed: the engine velocity is exact, but only trusted when it agrees with
    // the seat movement, so a wrong offset can never derail the planner.
    const double dvx = (seat.x - last_pos_.x) / dt;
    const double dvz = (seat.z - last_pos_.z) / dt;
    double vx = dvx;
    double vz = dvz;
    dyn_.velocity_from_memory = false;
    if (velocity) {
        const double mag = std::sqrt(velocity->x * velocity->x + velocity->z * velocity->z);
        const double dmag = std::sqrt(dvx * dvx + dvz * dvz);
        if (mag < 300.0 && std::fabs(mag - dmag) < 12.0) {
            vx = velocity->x;
            vz = velocity->z;
            dyn_.velocity_from_memory = true;
        }
    }
    // Light smoothing: the seat jitters a bit with the waves.
    dyn_.vx = dyn_.vx * 0.35 + vx * 0.65;
    dyn_.vz = dyn_.vz * 0.35 + vz * 0.65;
    dyn_.speed = std::sqrt(dyn_.vx * dyn_.vx + dyn_.vz * dyn_.vz);
    if (have_bow) {
        const double bl = std::sqrt(hx * hx + hz * hz);
        if (bl > 0.001) {
            hx /= bl;
            hz /= bl;
        }
        dyn_.speed_fwd = dyn_.vx * hx + dyn_.vz * hz;
        dyn_.speed_lat = dyn_.vx * (-hz) + dyn_.vz * hx;
    } else {
        dyn_.speed_fwd = dyn_.speed;
        dyn_.speed_lat = 0.0;
    }
    const double acc = (dyn_.speed_fwd - last_speed_) / dt;
    last_speed_ = dyn_.speed_fwd;
    dyn_.accel = dyn_.accel * 0.5 + acc * 0.5;

    if (have_bow) {
        // Signed heading change between samples: + = turning to starboard.
        const double cross = last_hx_ * hz - last_hz_ * hx;
        const double dot = last_hx_ * hx + last_hz_ * hz;
        const double yaw = std::atan2(cross, dot) / dt;
        dyn_.yaw_rate = dyn_.yaw_rate * 0.55 + yaw * 0.45;
        last_hx_ = hx;
        last_hz_ = hz;
    }

    // Envelopes: what this boat can do, measured while it is driven.
    const double fwd = std::fabs(dyn_.speed_fwd);
    if (fwd > dyn_.top_speed) dyn_.top_speed = fwd;
    if (throttle > 0.4 && dyn_.speed_fwd > 1.0 && dyn_.accel > dyn_.max_accel) {
        dyn_.max_accel = std::min(dyn_.accel, 20.0);
    } else if (throttle < -0.4 && dyn_.speed_fwd < -1.0 && dyn_.accel < -dyn_.max_accel) {
        dyn_.max_accel = std::min(std::fabs(dyn_.accel), 20.0);
    }
    if (dyn_.accel < -0.5) dyn_.max_decel = std::max(dyn_.max_decel, std::min(-dyn_.accel, 25.0));
    if (std::fabs(steer) > 0.3 && std::fabs(dyn_.yaw_rate) > 0.03) {
        dyn_.max_yaw = std::max(dyn_.max_yaw, std::min(std::fabs(dyn_.yaw_rate), 3.0));
        dyn_.turn_radius = dyn_.speed / std::fabs(dyn_.yaw_rate);
    }
    const double dec = std::max(2.0, dyn_.max_decel);
    dyn_.stop_distance = dyn_.speed * dyn_.speed / (2.0 * dec);

    last_pos_ = seat;
    last_t_ = now;
    dyn_.valid = true;
}

double BoatModel::turn_of(double hx, double hz, double ux, double uz) {
    // + = the direction is to starboard (steer D), same sign as yaw_rate.
    return std::atan2(hx * uz - hz * ux, hx * ux + hz * uz);
}

DriveCommand BoatModel::plan(const Vec3& seat, bool have_bow, double hx, double hz, double tx,
                             double tz, const ObstacleMap& map) const {
    DriveCommand cmd;
    double ux = tx - seat.x;
    double uz = tz - seat.z;
    const double dist = std::sqrt(ux * ux + uz * uz);
    if (dist < 0.5) return cmd;
    ux /= dist;
    uz /= dist;
    if (!have_bow) {
        // Heading unreadable: turn in place until the seat gives a heading.
        cmd.throttle = 0.5;
        cmd.steer = 1.0;
        return cmd;
    }
    const double bl = std::sqrt(hx * hx + hz * hz);
    if (bl > 0.001) {
        hx /= bl;
        hz /= bl;
    }
    const double err = turn_of(hx, hz, ux, uz);
    cmd.heading_err = err;

    const double speed = std::max(0.0, dyn_.speed_fwd);
    const double probe = hull_.valid ? std::max(1.2, hull_.disc_radius * 0.9) : 2.0;
    // Look further ahead when moving fast: it must see far enough to stop.
    const double reach = std::max(28.0, 8.0 + speed * 1.5 + std::min(dyn_.stop_distance, 70.0));

    // Fan of candidate headings around the bow (0 = straight). + is starboard.
    static const double kTurns[15] = {0.0,   0.26,  -0.26, 0.52,  -0.52, 0.78, -0.78, 1.05,
                                      -1.05, 1.31,  -1.31, 1.57,  -1.57, 1.83, -1.83};
    const double veto = probe + 1.5;
    double best = -1.0e9;
    double best_turn = 0.0;
    double best_clear = -1.0;
    for (double t : kTurns) {
        const double c = std::cos(t);
        const double s = std::sin(t);
        const double ax = hx * c - hz * s;
        const double az = hz * c + hx * s;
        const double clear = map.ray_clear(seat.x, seat.z, ax, az, reach, probe);
        const double align = std::cos(t - err);
        double score = 0.5 * (clear / reach) + 0.3 * align + 0.2 * (1.0 - std::fabs(t) / 3.2);
        if (clear < veto) score -= 1.5; // wall right in front of this heading
        if (clear > best_clear) best_clear = clear;
        if (score > best) {
            best = score;
            best_turn = t;
        }
    }

    const double ahead = map.ray_clear(seat.x, seat.z, hx, hz, reach, probe);
    cmd.clearance = ahead;
    if (best_clear < veto) {
        // No heading has free room (a slip walled in on every side, or the map
        // is not usable yet): plain goal steering with a soft throttle beats
        // sitting still, which is what the boat used to do.
        cmd.steer = std::fabs(err) < 0.12 ? 0.0 : (err > 0.0 ? 1.0 : -1.0);
        cmd.throttle = ahead > 2.0 ? 0.6 : 0.0;
        cmd.blocked = ahead <= 2.0;
        return cmd;
    }
    const double hull_len = hull_.valid ? hull_.length() : 6.0;
    const double stop = std::max(5.0, std::min(dyn_.stop_distance, 40.0));
    if (ahead >= hull_len * 0.5 + stop) {
        cmd.throttle = 1.0;
    } else if (ahead > hull_len * 0.5 + 1.5) {
        // Room to keep the rudder working, but slow enough to turn away.
        cmd.throttle = std::fabs(best_turn) > 0.6 ? 0.45 : 0.8;
    } else {
        // No room ahead: never push straight into the wall, but a boat needs
        // thrust to turn, so a small burst stays on while it is turning away.
        cmd.throttle = std::fabs(best_turn) > 0.5 ? 0.25 : 0.0;
        cmd.blocked = true;
    }
    // Note: a hull that merely brushes the dock is not "blocked" - the boat
    // starts the manoeuvre lying against it, so judging by touch made it
    // reverse on the first tick and never leave. Only a wall *ahead* with no
    // room left counts, and the caller also requires the hull to be still.
    // The keys are digital: decide which way to turn, not how much.
    cmd.steer = std::fabs(best_turn) < 0.12 ? 0.0 : (best_turn > 0.0 ? 1.0 : -1.0);
    return cmd;
}

} // namespace af
