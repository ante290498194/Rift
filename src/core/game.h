#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/memory.h"
#include "core/offsets.h"
#include "core/vec3.h"

namespace af {

struct CamBasis {
    double fx = 0.0;
    double fz = 0.0;
    double rx = 0.0;
    double rz = 0.0;
};

struct Enemy {
    uint64_t inst = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    float hp = -1.0f;
    float maxhp = -1.0f;
};

// Seat found in the Workspace: boats are driven from a Seat / VehicleSeat, so
// reading every seat near the player is enough to find the purchased boat
// whatever its model is called.
struct BoatSeat {
    uint64_t seat = 0;
    uint64_t model = 0;
    std::string model_name;
    std::string seat_name;
    std::string seat_class;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double dist = 0.0;
};

// Bow (LookVector) and starboard (RightVector) of a part, XZ plane only.
struct PartAxes {
    double fx = 0.0;
    double fz = 0.0;
    double rx = 0.0;
    double rz = 0.0;
};

class Game {
public:
    Game(Memory& memory, Offsets& offsets);

    bool resolve();
    bool attached() const { return attached_; }
    // True when the values compiled into this exe are the ones that resolve:
    // the downloaded dump belongs to the client build its author ran, so it is
    // useless (every pointer in it reads zero) on a different Roblox version.
    bool builtin_offsets() const { return builtin_; }

    std::string inst_name(uint64_t inst) const;
    std::string inst_class(uint64_t inst) const;
    std::vector<uint64_t> inst_children(uint64_t inst) const;
    uint64_t find_child_by_name(uint64_t inst, const std::string& name) const;
    uint64_t find_child_by_class(uint64_t inst, const std::string& cls) const;

    uint64_t character() const;
    uint64_t root_prim() const;
    void calibrate_size();
    uint64_t humanoid() const;
    float health(uint64_t hum) const;
    float max_health(uint64_t hum) const;
    std::string job_id() const;
    std::optional<Vec3> player_pos() const;
    std::optional<CamBasis> cam_basis() const;
    std::optional<Vec3> part_pos(uint64_t part) const;
    // Size of the part primitive (studs, one 12-byte read).
    std::optional<Vec3> part_size(uint64_t part) const;
    // AssemblyLinearVelocity of the part primitive (studs/s, world space).
    std::optional<Vec3> part_velocity(uint64_t part) const;
    // LookVector and RightVector of the part (unit, XZ), used to lay a wall out
    // in the right direction instead of treating it as a blob.
    std::optional<PartAxes> part_axes(uint64_t part) const;
    // LookVector of the part (the direction its front faces). Seats are
    // oriented with the boat, so this gives bow / stern / sides.
    std::optional<Vec3> part_look(uint64_t part) const;
    // True while the character sits on a Seat / VehicleSeat (Roblox creates a
    // "SeatWeld" inside the character when that happens).
    bool seated() const;
    // Every Seat / VehicleSeat around the player, boat seats first.
    std::vector<BoatSeat> boat_seats(double px, double pz, double max_dist) const;
    std::vector<Enemy> demonic_souls(const std::string& npc_name) const;
    bool focused() const;
    // Brings the Roblox window to the front: the keys only reach the game when
    // it is the foreground window, and the macro page is a window of its own,
    // so starting from the menu sent every key to the wrong place.
    bool focus_window() const;

    Memory& m;
    Offsets& off;
    uint64_t data_model = 0;
    uint64_t workspace = 0;
    uint64_t camera = 0;
    uint64_t players = 0;
    uint64_t local_player = 0;
    bool attached_ = false;
    bool builtin_ = false;
    double size_scale = 0.5;

private:
    bool try_dm(uint64_t dm);
    // Walks the three DataModel chains with whatever is in `off` right now.
    bool resolve_chains();
};

} // namespace af
