#include "core/navigator.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <queue>
#include <set>
#include <tuple>

#include "core/obstacle_map.h"

namespace af {

namespace {

constexpr double kPathLookahead = 13.0;
constexpr long long kPathRefreshMs = 350;
constexpr int kPathMaxNodes = 8000;

struct Move { int di; int dj; double cost; };
constexpr Move kMoves[] = {
    {1, 0, 1.0}, {-1, 0, 1.0}, {0, 1, 1.0}, {0, -1, 1.0},
    {1, 1, 1.41421356}, {1, -1, 1.41421356},
    {-1, 1, 1.41421356}, {-1, -1, 1.41421356},
};

constexpr double kWallMin = 4.0;
constexpr double kEscapeProbe = 90.0;
constexpr double kScanRegion = 1000.0;  // read all primitives within 1000 studs
constexpr double kLookahead = 9.0;
constexpr double kBlockMargin = 0.8;
constexpr double kBlockMin = 2.5;
constexpr double kEscapeBias = 25.0;
constexpr double kWallBack = 0.6;
constexpr double kAvoidProbe = 13.0;
constexpr double kAvoidReach = 5.0;
constexpr double kSteerRadius = 35.0;
constexpr double kCharHeight = 5.0;   // altura del personaje en studs
constexpr int kSteerStep = 20;
constexpr int kSteerMaxDeg = 140;

double dist2d(double dx, double dz) { return std::sqrt(dx * dx + dz * dz); }

} // namespace

Navigator::Navigator(Game& g) : game(g) { reset(); }

void Navigator::reset() {
    obstacles.clear();
    ia_obstacles.clear();
    obs_built = false;
    obs_built_t = 0;
    scan_active = false;
    scan_idx = 0;
    scan_count = 0;
    scan_begin = 0;
    scan_stride = 0x10;
    scan_cx = 0.0;
    scan_cz = 0.0;
    scan_retry_t = 0;
    size_scale = 0.5;
    avoid_side_ = 1;
    detour_active = false;
    detour_x = 0.0;
    detour_z = 0.0;
    detour_t0 = 0;
    detour_attempt = 0;
    g_path_.reset();
    g_path_tx_ = 0.0;
    g_path_tz_ = 0.0;
    g_path_t_ = -1;
}

void Navigator::reset_scan() {
    obstacles.clear();
    ia_obstacles.clear();
    scan_active = false;
    obs_built = false;
    g_path_.reset();
}

void Navigator::set_ia_obstacles(const std::vector<IAObstacle>& obs) {
    ia_obstacles = obs;
}

bool Navigator::prim_valid(uint64_t prim) const {
    if (prim < 0x10000) return false;
    const uint64_t off = game.off.primitive_size;
    const double sx = game.m.f32(prim + off);
    const double sy = game.m.f32(prim + off + 4);
    const double sz = game.m.f32(prim + off + 8);
    if (!(fin(sx) && fin(sy) && fin(sz))) return false;
    return std::fabs(sx) < 1.0e6 && std::fabs(sy) < 1.0e6 && std::fabs(sz) < 1.0e6 &&
           (sx != 0 || sy != 0 || sz != 0);
}

bool Navigator::check_array(uint64_t bx, int stride, long long cnt) const {
    const int limit = static_cast<int>(std::min<long long>(cnt, 24));
    if (limit < 8) return false;
    int ok = 0;
    for (int i = 0; i < limit; ++i) {
        if (prim_valid(game.m.u64(bx + static_cast<uint64_t>(i) * stride))) ++ok;
    }
    if (ok < static_cast<int>(limit * 0.9)) return false;
    if (stride == 0x8) return true;
    int probe = 0;
    int bad = 0;
    for (int i = 0; i < limit - 1; ++i) {
        ++probe;
        if (!prim_valid(game.m.u64(bx + static_cast<uint64_t>(i) * stride + 8))) ++bad;
    }
    return probe > 0 && bad >= static_cast<int>(probe * 0.7);
}

bool Navigator::probe_primitives() {
    const uint64_t world = game.m.u64(game.workspace + game.off.world);
    if (!world) return false;
    const uint64_t base = world + game.off.world_primitives;
    for (int mode = 0; mode < 2; ++mode) {
        const uint64_t arr_base = (mode == 0) ? base : game.m.u64(base);
        if (!arr_base) continue;
        const uint64_t bx = game.m.u64(arr_base);
        const uint64_t ex = game.m.u64(arr_base + 8);
        if (bx < 0x10000 || ex <= bx) continue;
        for (int stride : {0x8, 0x10}) {
            const long long count = static_cast<long long>((ex - bx) / stride);
            if (count < 200 || count > 4000000) continue;
            if (check_array(bx, stride, count)) {
                scan_begin = bx;
                scan_count = static_cast<int>(count);
                scan_stride = stride;
                return true;
            }
        }
    }
    return false;
}

bool Navigator::start_scan(double px, double pz, long long now) {
    obstacles.clear();
    scan_idx = 0;
    scan_cx = px;
    scan_cz = pz;
    game.calibrate_size();
    size_scale = game.size_scale;
    if (!probe_primitives()) {
        scan_active = false;
        obs_built = false;
        scan_retry_t = now;
        return false;
    }
    scan_active = true;
    return true;
}

bool Navigator::scan_step() {
    const uint64_t off = game.off.primitive_position;
    const uint64_t size_off = game.off.primitive_size;
    const int budget = 1500;
    int done = 0;
    while (scan_idx < scan_count && done < budget) {
        const uint64_t prim = game.m.u64(scan_begin + static_cast<uint64_t>(scan_idx) * scan_stride);
        ++scan_idx;
        ++done;
        if (!prim) continue;
        const double px = game.m.f32(prim + off);
        const double py = game.m.f32(prim + off + 4);
        const double pz = game.m.f32(prim + off + 8);
        // Read ALL primitives within 1000 studs (relaxed flag filter).
        if (std::fabs(px - scan_cx) > kScanRegion || std::fabs(pz - scan_cz) > kScanRegion) continue;
        const uint8_t flags = game.m.u8(prim + game.off.primitive_flags);
        // Only skip primitives that are clearly not physical (no collision flag at all).
        // Keep flags 2 (collision) and 8 (can collide) but also accept others.
        if ((flags & 0xA) == 0) continue;  // neither collision nor can-collide
        const double sx = game.m.f32(prim + size_off);
        const double sy = game.m.f32(prim + size_off + 4);
        const double sz = game.m.f32(prim + size_off + 8);
        if (!(fin(sx) && fin(sy) && fin(sz))) continue;
        Obstacle o;
        const double hx = std::fabs(sx) * size_scale;
        const double hz = std::fabs(sz) * size_scale;
        const double hy = std::fabs(sy) * size_scale;
        o.x = px;
        o.z = pz;
        o.hx = hx;
        o.hz = hz;
        o.y0 = py - hy;
        o.y1 = py + hy;
        obstacles.push_back(o);
    }
    if (scan_idx >= scan_count) {
        scan_active = false;
        obs_built = true;
        obs_built_t = 0;
        return true;
    }
    return false;
}

double Navigator::seg_hit(double x0, double z0, double x1, double z1, double minx, double minz,
                          double maxx, double maxz, bool& hit) const {
    hit = false;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    double t0 = 0.0;
    double t1 = 1.0;
    const double ps[2] = {x0, z0};
    const double ds[2] = {dx, dz};
    const double mns[2] = {minx, minz};
    const double mxs[2] = {maxx, maxz};
    for (int k = 0; k < 2; ++k) {
        const double p = ps[k];
        const double d = ds[k];
        const double mn = mns[k];
        const double mx = mxs[k];
        if (std::fabs(d) < 1e-9) {
            if (p < mn || p > mx) return 0.0;
        } else {
            double ta = (mn - p) / d;
            double tb = (mx - p) / d;
            if (ta > tb) std::swap(ta, tb);
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            if (t0 > t1) return 0.0;
        }
    }
    hit = true;
    return t0;
}

bool Navigator::path_blocked(double px, double py, double pz, double tx, double tz) const {
    const double dx = tx - px;
    const double dz = tz - pz;
    const double length = dist2d(dx, dz);
    if (length < 1.0) return false;
    const double ux = dx / length;
    const double uz = dz / length;
    const double look = std::min(length, kLookahead);
    const double ex = px + ux * look;
    const double ez = pz + uz * look;
    const double feet_y = py - 3.0;
    const double head_y = py + 2.5;
    const auto walls = near_walls_grouped(px, py, pz);
    for (const auto& o : walls) {
        if (o.y1 <= feet_y + kWallMin || o.y0 >= head_y) continue;
        bool hit = false;
        const double t = seg_hit(px, pz, ex, ez,
                                 o.x - o.hx - kBlockMargin, o.z - o.hz - kBlockMargin,
                                 o.x + o.hx + kBlockMargin, o.z + o.hz + kBlockMargin, hit);
        if (hit && t * look > kBlockMin) return true;
    }
    return false;
}

std::vector<Obstacle> Navigator::near_walls(double px, double py, double pz) const {
    std::vector<Obstacle> out;
    if (ia_obstacles.empty()) return out;
    const double r = kSteerRadius;
    const double char_bottom = py;
    const double char_top = py + kCharHeight;
    for (const auto& o : ia_obstacles) {
        // Y-overlap: only obstacles at character height block movement.
        if (o.max_y <= char_bottom || o.min_y >= char_top) continue;
        const double dx = o.cx - px;
        const double dz = o.cz - pz;
        const double rr = r + o.hx + o.hz;
        if (dx * dx + dz * dz <= rr * rr) {
            Obstacle obs;
            obs.x = o.cx;
            obs.z = o.cz;
            obs.hx = o.hx;
            obs.hz = o.hz;
            obs.y0 = o.min_y;
            obs.y1 = o.max_y;
            out.push_back(obs);
        }
    }
    return out;
}

// Agrupa obstáculos cercanos en "paredes" (segmentos de línea).
// Si hay varios puntos alineados a menos de kWallGroupDist studs,
// los trata como una pared continua para esquivado mas robusto.
std::vector<Obstacle> Navigator::near_walls_grouped(double px, double py, double pz) const {
    std::vector<Obstacle> raw = near_walls(px, py, pz);
    if (raw.empty()) return raw;

    constexpr double kWallGroupDist = 6.0;   // distancia maxima para agrupar en pared
    constexpr double kWallGroupLen = 12.0;   // longitud minima para considerar pared

    // Ordenar por distancia al jugador para priorizar cercanos
    std::sort(raw.begin(), raw.end(), [&](const Obstacle& a, const Obstacle& b) {
        double da = (a.x - px) * (a.x - px) + (a.z - pz) * (a.z - pz);
        double db = (b.x - px) * (b.x - px) + (b.z - pz) * (b.z - pz);
        return da < db;
    });

    std::vector<Obstacle> grouped;
    std::vector<bool> used(raw.size(), false);

    for (size_t i = 0; i < raw.size(); ++i) {
        if (used[i]) continue;
        const Obstacle& base = raw[i];
        used[i] = true;

        // Buscar puntos alineados para formar una pared
        double dir_x = 0.0, dir_z = 0.0;
        int count = 1;
        double min_x = base.x, max_x = base.x;
        double min_z = base.z, max_z = base.z;

        for (size_t j = i + 1; j < raw.size(); ++j) {
            if (used[j]) continue;
            const Obstacle& o = raw[j];
            double dx = o.x - base.x;
            double dz = o.z - base.z;
            double d = std::sqrt(dx * dx + dz * dz);
            if (d > kWallGroupDist) continue;

            // Determinar direccion de la pared (X o Z dominante)
            if (count == 1) {
                if (std::fabs(dx) > std::fabs(dz)) { dir_x = (dx > 0 ? 1.0 : -1.0); dir_z = 0.0; }
                else { dir_x = 0.0; dir_z = (dz > 0 ? 1.0 : -1.0); }
            }

            // Verificar que esta aproximadamente en la misma linea
            double along = dx * dir_x + dz * dir_z;
            double cross = std::fabs(dx * dir_z - dz * dir_x);
            if (along > 0 && along < kWallGroupLen && cross < 2.0) {
                used[j] = true;
                count++;
                min_x = std::min(min_x, o.x);
                max_x = std::max(max_x, o.x);
                min_z = std::min(min_z, o.z);
                max_z = std::max(max_z, o.z);
            }
        }

        if (count >= 2) {
            // Crear una pared extendida que cubra el rango
            Obstacle wall;
            wall.x = (min_x + max_x) * 0.5;
            wall.z = (min_z + max_z) * 0.5;
            wall.hx = (max_x - min_x) * 0.5 + 1.5;
            wall.hz = (max_z - min_z) * 0.5 + 1.5;
            wall.y0 = base.y0;
            wall.y1 = base.y1;
            grouped.push_back(wall);
        } else {
            grouped.push_back(base);
        }
    }
    return grouped;
}

double Navigator::ray_clearance(double px, double py, double pz, double ux, double uz,
                                const std::vector<Obstacle>& walls, double maxd) const {
    const double feet_y = py - 3.0;
    const double head_y = py + 2.5;
    double t = 0.0;
    while (t <= maxd) {
        const double sx = px + ux * t;
        const double sz = pz + uz * t;
        for (const auto& o : walls) {
            if (o.y1 <= feet_y + kWallMin || o.y0 >= head_y) continue;
            if (o.x - o.hx - 0.4 <= sx && sx <= o.x + o.hx + 0.4 &&
                o.z - o.hz - 0.4 <= sz && sz <= o.z + o.hz + 0.4) {
                return t;
            }
        }
        t += 1.5;
    }
    return maxd;
}

double Navigator::grid_clearance(double px, double pz, double ux, double uz, double maxd) const {
    double t = 0.0;
    while (t <= maxd) {
        if (om::is_blocked(px + ux * t, pz + uz * t)) return t;
        t += 1.5;
    }
    return maxd;
}

std::pair<double, double> Navigator::steer_dir(double px, double py, double pz, double dx,
                                               double dz, double tx, double tz, double dist,
                                               const std::string& state) {
    (void)tx;
    (void)tz;
    (void)dist;
    (void)state;
    const double l = dist2d(dx, dz);
    if (l < 1.0e-6) return {dx, dz};
    const double ux = dx / l;
    const double uz = dz / l;
    const std::vector<Obstacle> walls = near_walls_grouped(px, py, pz);
    if (walls.empty()) return {ux, uz};

    auto clear = [&](double vx, double vz) {
        const double c = walls.empty()
                             ? kAvoidProbe
                             : ray_clearance(px, py, pz, vx, vz, walls, kAvoidProbe);
        return c;
    };

    if (clear(ux, uz) >= kAvoidReach) return {ux, uz};

    auto cand = [&](int deg) {
        const double a = static_cast<double>(deg) * 3.14159265358979323846 / 180.0;
        const double ca = std::cos(a);
        const double sa = std::sin(a);
        return std::pair<double, double>{ux * ca - uz * sa, ux * sa + uz * ca};
    };

    const std::pair<int, int> sides = avoid_side_ >= 0 ? std::pair<int, int>{1, -1}
                                                       : std::pair<int, int>{-1, 1};
    bool has_best = false;
    double best_clr = -1.0;
    std::pair<double, double> best{0.0, 0.0};
    int best_deg = 0;
    std::pair<double, double> vx_vz{ux, uz};
    int chosen = 0;
    bool has_chosen = false;

    for (int deg = kSteerStep; deg <= kSteerMaxDeg && !has_chosen; deg += kSteerStep) {
        for (int sign : {sides.first, sides.second}) {
            const auto c = cand(sign * deg);
            const double clr = clear(c.first, c.second);
            if (clr >= kAvoidReach) {
                vx_vz = c;
                chosen = sign * deg;
                has_chosen = true;
                break;
            }
            if (!has_best || clr > best_clr) {
                best_clr = clr;
                best = c;
                best_deg = sign * deg;
                has_best = true;
            }
        }
    }

    if (has_chosen) {
        avoid_side_ = chosen >= 0 ? 1 : -1;
        return vx_vz;
    }
    if (!has_best) return {ux, uz};
    avoid_side_ = best_deg >= 0 ? 1 : -1;
    return best;
}

double Navigator::clearance(double px, double py, double pz, double ux, double uz) const {
    const double feet_y = py - 3.0;
    const double head_y = py + 2.5;
    std::vector<Obstacle> walls;
    const auto all_walls = near_walls_grouped(px, py, pz);
    for (const auto& o : all_walls) {
        if (o.y1 <= feet_y + kWallMin || o.y0 >= head_y) continue;
        walls.push_back(o);
    }
    double t = 1.0;
    while (t <= kEscapeProbe) {
        const double sx = px + ux * t;
        const double sz = pz + uz * t;
        for (const auto& o : walls) {
            if (o.x - o.hx - 0.5 <= sx && sx <= o.x + o.hx + 0.5 &&
                o.z - o.hz - 0.5 <= sz && sz <= o.z + o.hz + 0.5) {
                return t;
            }
        }
        t += 2.0;
    }
    return kEscapeProbe;
}

EscapeDir Navigator::choose_wall_escape(double px, double py, double pz, double tx, double tz,
                                        int side) {
    const double dx = tx - px;
    const double dz = tz - pz;
    const double l = dist2d(dx, dz);
    double ux = 1.0;
    double uz = 0.0;
    if (l > 0.001) {
        ux = dx / l;
        uz = dz / l;
    }
    const std::pair<double, double> left{-uz, ux};
    const std::pair<double, double> right{uz, -ux};

    auto dir = [&](const std::pair<double, double>& vec) {
        const double bx = vec.first - ux * kWallBack;
        const double bz = vec.second - uz * kWallBack;
        const double bl = dist2d(bx, bz);
        if (bl < 0.001) return vec;
        return std::pair<double, double>{bx / bl, bz / bl};
    };

    const auto lp = dir(left);
    const auto rp = dir(right);
    const double lc = clearance(px, py, pz, lp.first, lp.second);
    const double rc = clearance(px, py, pz, rp.first, rp.second);

    bool use_left = false;
    if (side > 0) use_left = lc >= rc - 4.0;
    else use_left = lc > rc + 4.0;

    EscapeDir out;
    if (use_left) {
        out.x = lp.first;
        out.z = lp.second;
        out.flip = side < 0;
    } else {
        out.x = rp.first;
        out.z = rp.second;
        out.flip = side > 0;
    }
    return out;
}

std::pair<double, double> Navigator::choose_escape_dir(double px, double py, double pz,
                                                        double tx, double tz, double dist,
                                                        const std::string& state) {
    (void)state;
    const double feet_y = py - 3.0;
    const double head_y = py + 2.5;
    std::vector<Obstacle> walls;
    const auto all_walls = near_walls_grouped(px, py, pz);
    for (const auto& o : all_walls) {
        if (o.y1 <= feet_y + kWallMin || o.y0 >= head_y) continue;
        if (o.x - o.hx - 0.5 <= px && px <= o.x + o.hx + 0.5 &&
            o.z - o.hz - 0.5 <= pz && pz <= o.z + o.hz + 0.5) {
            continue;
        }
        const double odx = o.x - px;
        const double odz = o.z - pz;
        const double od = dist2d(odx, odz);
        if (od > kEscapeProbe + o.hx + o.hz + 2) continue;
        if (dist > 0.001) {
            const double along = odx * (tx - px) + odz * (tz - pz);
            if (along > 0 && od > dist + 6) continue;
        }
        walls.push_back(o);
    }
    double tdx = 0.0;
    double tdz = 0.0;
    if (dist > 0.1) {
        tdx = tx - px;
        tdz = tz - pz;
        const double tl = dist2d(tdx, tdz);
        tdx /= tl;
        tdz /= tl;
    }
    double best_a = 0.0;
    double best_s = -1.0e9;
    for (int i = 0; i < 16; ++i) {
        const double a = i * 0.392699;
        const double ux = std::cos(a);
        const double uz = std::sin(a);
        double clear = kEscapeProbe;
        double t = 2.0;
        while (t <= kEscapeProbe) {
            const double sx = px + ux * t;
            const double sz = pz + uz * t;
            bool hit = false;
            for (const auto& o : walls) {
                if (o.x - o.hx - 2.0 <= sx && sx <= o.x + o.hx + 2.0 &&
                    o.z - o.hz - 2.0 <= sz && sz <= o.z + o.hz + 2.0) {
                    hit = true;
                    break;
                }
            }
            if (hit) {
                clear = t;
                break;
            }
            t += 3.0;
        }
        const double score = clear + (ux * tdx + uz * tdz) * kEscapeBias;
        if (score > best_s) {
            best_s = score;
            best_a = a;
        }
    }
    return {std::cos(best_a), std::sin(best_a)};
}

std::optional<std::pair<int, int>> Navigator::nearest_free(int i, int j) const {
    if (i >= 0 && i < om::NZ && j >= 0 && j < om::NX && om::grid_get(i, j) == 0) {
        return std::pair<int, int>{i, j};
    }
    std::set<std::pair<int, int>> seen{{i, j}};
    std::deque<std::tuple<int, int, int>> queue{{i, j, 0}};
    while (!queue.empty()) {
        const int ci = std::get<0>(queue.front());
        const int cj = std::get<1>(queue.front());
        const int d = std::get<2>(queue.front());
        queue.pop_front();
        if (d >= 12) break;
        for (const auto& step : {std::pair<int, int>{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
            const int ni = ci + step.first;
            const int nj = cj + step.second;
            if (ni < 0 || ni >= om::NZ || nj < 0 || nj >= om::NX) continue;
            if (seen.count({ni, nj})) continue;
            seen.insert({ni, nj});
            if (om::grid_get(ni, nj) == 0) return std::pair<int, int>{ni, nj};
            queue.emplace_back(ni, nj, d + 1);
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::pair<int, int>>> Navigator::astar(int si, int sj, int ti,
                                                                 int tj) const {
    if (si == ti && sj == tj) return std::vector<std::pair<int, int>>{{si, sj}};

    using Entry = std::tuple<double, int, int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> openq;
    std::map<std::pair<int, int>, double> gscore;
    std::map<std::pair<int, int>, std::pair<int, int>> came;
    int tie = 0;
    bool found = false;

    gscore[{si, sj}] = 0.0;
    openq.emplace(0.0, tie, si, sj);

    while (!openq.empty()) {
        const Entry top = openq.top();
        const int ci = std::get<2>(top);
        const int cj = std::get<3>(top);
        openq.pop();
        if (ci == ti && cj == tj) {
            found = true;
            break;
        }
        const auto base_it = gscore.find({ci, cj});
        if (base_it == gscore.end()) continue;
        const double base = base_it->second;
        for (const auto& mv : kMoves) {
            const int ni = ci + mv.di;
            const int nj = cj + mv.dj;
            if (ni < 0 || ni >= om::NZ || nj < 0 || nj >= om::NX) continue;
            if (om::grid_get(ni, nj)) continue;
            if (mv.di && mv.dj &&
                (om::grid_get(ci + mv.di, cj) || om::grid_get(ci, cj + mv.dj))) continue;
            const double ng = base + mv.cost;
            const auto it = gscore.find({ni, nj});
            if (it == gscore.end() || ng < it->second) {
                gscore[{ni, nj}] = ng;
                int dx = ni - ti;
                if (dx < 0) dx = -dx;
                int dz = nj - tj;
                if (dz < 0) dz = -dz;
                const double h = (dx > dz ? dx : dz) + 0.41421356 * (dx < dz ? dx : dz);
                ++tie;
                openq.emplace(ng + h, tie, ni, nj);
                came[{ni, nj}] = {ci, cj};
            }
        }
    }

    if (!found) return std::nullopt;

    std::vector<std::pair<int, int>> path{{ti, tj}};
    std::pair<int, int> cur{ti, tj};
    while (true) {
        const auto it = came.find(cur);
        if (it == came.end()) break;
        cur = it->second;
        path.push_back(cur);
    }
    std::reverse(path.begin(), path.end());
    return path;
}

bool Navigator::clear_line(double x0, double z0, double x1, double z1) const {
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double dist = dist2d(dx, dz);
    if (dist < 0.01) return true;
    const int steps = static_cast<int>(dist / 1.0) + 1;  // sample every 1 stud
    for (int s = 0; s <= steps; ++s) {
        const double t = static_cast<double>(s) / steps;
        const double sx = x0 + dx * t;
        const double sz = z0 + dz * t;
        // Check against IA obstacles (inflated by kBlockMargin).
        for (const auto& o : ia_obstacles) {
            if (sx >= o.min_x - kBlockMargin && sx <= o.max_x + kBlockMargin &&
                sz >= o.min_z - kBlockMargin && sz <= o.max_z + kBlockMargin) {
                return false;
            }
        }
    }
    return true;
}

std::optional<std::vector<std::pair<double, double>>> Navigator::get_path(double sx, double sz,
                                                                          double tx, double tz,
                                                                          long long now) {
    // Sin grid horneado: navegar directo y esquivar obstaculos desde memoria en steer_dir.
    // El grid horneado de Haunted Castle puede estar desactualizado y causa chocones.
    (void)sx;
    (void)sz;
    (void)tx;
    (void)tz;
    (void)now;
    return std::nullopt;
}

std::optional<std::pair<double, double>> Navigator::path_step(double sx, double sz, double tx,
                                                              double tz, long long now) {
    const auto path = get_path(sx, sz, tx, tz, now);
    if (!path || path->empty()) return std::nullopt;
    std::optional<std::pair<double, double>> chosen;
    for (const auto& point : *path) {
        const double d = dist2d(point.first - sx, point.second - sz);
        if (d <= 2.5) continue;
        if (d <= kPathLookahead) {
            chosen = point;
        } else {
            if (!chosen) chosen = point;
            return chosen;
        }
    }
    return chosen;
}

bool Navigator::in_region(double x, double z) const { return om::in_region(x, z); }

std::pair<double, double> Navigator::snap_free(double x, double z) const {
    // Sin grid horneado: devolver la posicion tal cual para no desplazar waypoints.
    (void)x;
    (void)z;
    return {x, z};
}

} // namespace af
