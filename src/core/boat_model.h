#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/game.h"
#include "core/vec3.h"

namespace af {

// One physical part the boat is made of (hull, seat, mast, ...).
struct BoatPart {
    uint64_t inst = 0;
    std::string name;
    std::string cls;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double sx = 0.0;
    double sy = 0.0;
    double sz = 0.0;
};

// Hull box measured around the driver seat, which is the point the drive code
// tracks. `front` / `back` are studs along the bow axis, `half_wid` across it.
struct HullShape {
    bool valid = false;
    int parts = 0;
    double front = 0.0;
    double back = 0.0;
    double half_wid = 0.0;
    double height = 0.0;
    // Collision circles along the bow axis (offset from the seat, studs).
    std::vector<double> discs;
    double disc_radius = 1.0;
    double length() const { return front - back; }
};

// How the boat actually moves: measured velocity plus the envelopes learned
// while driving, so the planner can predict acceleration and turning.
struct BoatDynamics {
    bool valid = false;
    bool velocity_from_memory = false;
    double vx = 0.0;
    double vz = 0.0;
    double speed = 0.0;
    double speed_fwd = 0.0;
    double speed_lat = 0.0;
    double accel = 0.0;      // d(speed_fwd)/dt, studs/s^2
    double yaw_rate = 0.0;   // rad/s, + = turning to starboard (D)
    double top_speed = 0.0;
    double max_accel = 0.0;
    double max_decel = 0.0;
    double max_yaw = 0.0;
    double turn_radius = 0.0;
    double stop_distance = 0.0;
};

// A circle in the XZ plane the hull must not overlap.
struct MapObstacle {
    double x = 0.0;
    double z = 0.0;
    double r = 0.0;
    double top = 0.0;
    bool other_boat = false;
};

// Map geometry around the boat. The Workspace walk is spread over several ticks
// (budgeted) so the bot thread never stalls, and the result is cached because
// docks, rocks and islands do not move.
class ObstacleMap {
public:
    void reset();
    bool scanned() const { return done_; }
    bool active() const { return scanning_; }
    int size() const { return static_cast<int>(items_.size()); }
    const std::vector<MapObstacle>& items() const { return items_; }
    // Starts a new pass when asked to scan or when the boat left the old area.
    void maybe_restart(double cx, double cz, double y_ref);
    // Reads up to `budget` instances of the current pass.
    bool step(Game& game, uint64_t character, uint64_t boat_model, int budget);
    // Free distance along a ray before it touches an obstacle (<= len).
    double ray_clear(double x, double z, double dx, double dz, double len, double radius) const;
    // Smallest gap between the hull circles placed at (x,z) facing (hx,hz) and
    // any obstacle. Negative means the hull is already touching something.
    double hull_clear(double x, double z, double hx, double hz, const HullShape& hull) const;
    // Distance to the nearest obstacle edge, ignoring the hull.
    double nearest(double x, double z) const;
    // The nearest obstacle itself, or nullptr when the map is empty: the boat
    // has to know on which side the thing that stopped it is.
    const MapObstacle* nearest_item(double x, double z) const;

private:
    // Union of the finished pass with the old snapshot, pruned to the area
    // around the new centre: the rocks do not move, so dropping them would
    // blind the boat wherever the pass has not reached yet.
    void merge_snapshot();

    struct Node {
        uint64_t inst = 0;
        int depth = 1;
    };
    // What the boat must not hit. It is only replaced when a new pass finishes,
    // so the queries keep answering with the previous snapshot while the map is
    // being rescanned (the boat sails on and the rocks are refreshed around it).
    std::vector<MapObstacle> items_;
    std::vector<MapObstacle> pending_;
    std::vector<Node> queue_;
    size_t cursor_ = 0;
    bool scanning_ = false;
    bool done_ = false;
    double cx_ = 0.0;
    double cz_ = 0.0;
    double radius_ = 0.0;
    double y_ref_ = 0.0;
};

struct DriveCommand {
    double throttle = 0.0;   // +1 W, -1 S
    double steer = 0.0;      // +1 D, -1 A
    double clearance = 0.0;  // free studs ahead of the bow
    double heading_err = 0.0; // radians to the target, + = to starboard
    bool blocked = false;    // no room ahead and the hull is not moving
};

// What the bot knows about the boat it is driving: composition, dynamics and
// where it may go. Fed from the read-only memory backend every tick.
class BoatModel {
public:
    void reset();
    // Reads every part of the boat model once (hull box, discs, part list).
    bool bind(Game& game, uint64_t boat_model, uint64_t seat, const Vec3& seat_pos, double hx,
              double hz);
    bool bound() const { return hull_.valid; }
    const HullShape& hull() const { return hull_; }
    const std::vector<BoatPart>& parts() const { return parts_; }
    const BoatDynamics& dyn() const { return dyn_; }

    // One measurement per tick. `velocity` is the engine velocity when it could
    // be read; `throttle` / `steer` are the keys used since the previous
    // sample, so acceleration and yaw are attributed correctly.
    void sample(long long now, const Vec3& seat, const std::optional<Vec3>& velocity,
                bool have_bow, double hx, double hz, double throttle, double steer);

    // Signed turn from the bow (hx,hz) to the direction (ux,uz): + = right.
    static double turn_of(double hx, double hz, double ux, double uz);

    // Chooses the throttle and wheel that reach (tx,tz) without hitting the
    // obstacles: direct line first, then a fan of detours scored by free room,
    // alignment with the target and how much the boat has to turn.
    DriveCommand plan(const Vec3& seat, bool have_bow, double hx, double hz, double tx,
                      double tz, const ObstacleMap& map) const;

private:
    HullShape hull_;
    std::vector<BoatPart> parts_;
    BoatDynamics dyn_;
    bool have_last_ = false;
    Vec3 last_pos_;
    double last_hx_ = 0.0;
    double last_hz_ = 0.0;
    double last_speed_ = 0.0;
    long long last_t_ = 0;
};

} // namespace af
