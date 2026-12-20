#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/game.h"
#include "core/obstacle_ia.h"

namespace af {

struct Obstacle {
    double x = 0.0;
    double z = 0.0;
    double hx = 0.0;
    double hz = 0.0;
    double y0 = 0.0;
    double y1 = 0.0;
};

struct EscapeDir {
    double x = 0.0;
    double z = 0.0;
    bool flip = false;
};

class Navigator {
public:
    explicit Navigator(Game& game);

    void reset();
    void reset_scan();

    // Feed IA-generated obstacle geometry (from ObstacleIA). Navigator will use
    // these instead of raw memory obstacles for steering and collision checks.
    void set_ia_obstacles(const std::vector<IAObstacle>& obs);

    bool start_scan(double px, double pz, long long now);
    bool scan_step();

    bool path_blocked(double px, double py, double pz, double tx, double tz) const;
    std::pair<double, double> steer_dir(double px, double py, double pz, double dx, double dz,
                                        double tx, double tz, double dist,
                                        const std::string& state);
    EscapeDir choose_wall_escape(double px, double py, double pz, double tx, double tz, int side);
    std::pair<double, double> choose_escape_dir(double px, double py, double pz, double tx,
                                                double tz, double dist, const std::string& state);

    bool in_region(double x, double z) const;
    std::pair<double, double> snap_free(double x, double z) const;
    std::optional<std::pair<double, double>> path_step(double sx, double sz, double tx,
                                                        double tz, long long now);

    Game& game;

    std::vector<Obstacle> obstacles;
    std::vector<IAObstacle> ia_obstacles;  // IA-generated geometry from memory reads
    bool obs_built = false;
    long long obs_built_t = 0;
    bool scan_active = false;
    int scan_idx = 0;
    int scan_count = 0;
    uint64_t scan_begin = 0;
    int scan_stride = 0x10;
    double scan_cx = 0.0;
    double scan_cz = 0.0;
    long long scan_retry_t = 0;
    double size_scale = 0.5;

    bool detour_active = false;
    double detour_x = 0.0;
    double detour_z = 0.0;
    long long detour_t0 = 0;
    int detour_attempt = 0;

private:
    static bool fin(double x) { return x > -1.0e30 && x < 1.0e30; }
    bool prim_valid(uint64_t prim) const;
    bool check_array(uint64_t bx, int stride, long long cnt) const;
    bool probe_primitives();

    double seg_hit(double x0, double z0, double x1, double z1, double minx, double minz,
                   double maxx, double maxz, bool& hit) const;
    std::vector<Obstacle> near_walls(double px, double py, double pz) const;
    std::vector<Obstacle> near_walls_grouped(double px, double py, double pz) const;
    double ray_clearance(double px, double py, double pz, double ux, double uz,
                         const std::vector<Obstacle>& walls, double maxd) const;
    double grid_clearance(double px, double pz, double ux, double uz, double maxd) const;
    double clearance(double px, double py, double pz, double ux, double uz) const;

    std::optional<std::pair<int, int>> nearest_free(int i, int j) const;
    std::optional<std::vector<std::pair<int, int>>> astar(int si, int sj, int ti, int tj) const;
    bool clear_line(double x0, double z0, double x1, double z1) const;
    std::optional<std::vector<std::pair<double, double>>> get_path(double sx, double sz,
                                                                    double tx, double tz,
                                                                    long long now);

    int avoid_side_ = 1;
    std::optional<std::vector<std::pair<double, double>>> g_path_;
    double g_path_tx_ = 0.0;
    double g_path_tz_ = 0.0;
    long long g_path_t_ = -1;
};

} // namespace af
