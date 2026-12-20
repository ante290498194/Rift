#include "core/game.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>

namespace af {

Game::Game(Memory& memory, Offsets& offsets)
    : m(memory), off(offsets) {}

namespace {

// True when both sets walk the same addresses: trying the second one would
// only repeat the reads that just failed.
bool same_layout(const Offsets& a, const Offsets& b) {
    return a.fake_data_model_ptr == b.fake_data_model_ptr &&
           a.real_data_model == b.real_data_model && a.workspace == b.workspace &&
           a.children_start == b.children_start && a.children_end == b.children_end &&
           a.name_container == b.name_container && a.name == b.name &&
           a.local_player == b.local_player && a.task_scheduler_ptr == b.task_scheduler_ptr &&
           a.visual_engine_ptr == b.visual_engine_ptr;
}

} // namespace

bool Game::try_dm(uint64_t dm) {
    if (dm < 0x100000000ULL) return false;
    const uint64_t ws = m.u64(dm + off.workspace);
    if (ws < 0x100000000ULL) return false;
    uint64_t pl = find_child_by_class(dm, "Players");
    if (!pl) pl = find_child_by_name(dm, "Players");
    if (!pl) return false;
    const uint64_t lp = m.u64(pl + off.local_player);
    if (lp < 0x100000000ULL) return false;
    data_model = dm;
    workspace = ws;
    camera = m.u64(ws + off.current_camera);
    players = pl;
    local_player = lp;
    return true;
}

bool Game::resolve() {
    if (!m.attach()) {
        attached_ = false;
        return false;
    }
    // Active set right now: the compiled values on the first run, or whatever
    // resolved on a previous one.
    const Offsets first = off;
    const Offsets compiled;  // the values built into this exe.
    if (resolve_chains()) {
        attached_ = true;
        builtin_ = same_layout(first, compiled);
        return true;
    }
    // Built-in values: the ones shipped with this exe, which match the client
    // the macro was last tuned for.
    if (!same_layout(compiled, first)) {
        off = compiled;
        off.version = "built-in";
        if (resolve_chains()) {
            attached_ = true;
            builtin_ = true;
            return true;
        }
    }
    attached_ = false;
    return false;
}

bool Game::resolve_chains() {
    const uint64_t base = m.base();

    // Chain A: base + FakeDataModel.Pointer -> FakeDataModel + RealDataModel.
    const uint64_t fdm = m.u64(base + off.fake_data_model_ptr);
    if (fdm && try_dm(m.u64(fdm + off.real_data_model))) {
        return true;
    }

    // Chain B: base + TaskScheduler.Pointer -> jobs -> "Render*" ->
    // RenderJob.FakeDataModel -> RenderJob.RealDataModel (fall back to the
    // generic RealDataModel offset if the dedicated one misses).
    const uint64_t ts = m.u64(base + off.task_scheduler_ptr);
    if (ts) {
        const uint64_t jstart = m.u64(ts + off.ts_job_start);
        const uint64_t jend = m.u64(ts + off.ts_job_end);
        if (jstart && jend > jstart && jend - jstart <= 400 * 8) {
            for (uint64_t cur = jstart; cur < jend; cur += 8) {
                const uint64_t job = m.u64(cur);
                if (!job) continue;
                std::string name = trim(m.string(job + off.ts_job_name));
                if (name.empty()) name = trim(m.string(m.u64(job + off.ts_job_name)));
                if (name.rfind("Render", 0) != 0) continue;
                const uint64_t rj = m.u64(job + off.render_job_fdm);
                if (!rj) continue;
                if (try_dm(m.u64(rj + off.render_job_real)) ||
                    try_dm(m.u64(rj + off.real_data_model))) {
                    return true;
                }
            }
        }
    }

    // Chain C: base + VisualEngine.Pointer -> VisualEngine.FakeDataModel ->
    // FakeDataModel.RealDataModel.
    const uint64_t ve = m.u64(base + off.visual_engine_ptr);
    if (ve) {
        const uint64_t vfdm = m.u64(ve + off.visual_engine_fdm);
        if (vfdm && try_dm(m.u64(vfdm + off.real_data_model))) {
            return true;
        }
    }

    return false;
}

std::string Game::inst_name(uint64_t inst) const {
    const uint64_t ptr = m.u64(inst + off.name_container);
    if (!ptr) return {};
    return trim(m.string(ptr + off.name));
}

std::string Game::inst_class(uint64_t inst) const {
    const uint64_t desc = m.u64(inst + off.class_descriptor);
    if (!desc) return {};
    const uint64_t ptr = m.u64(desc + off.class_name);
    if (!ptr) return {};
    return trim(m.string(ptr));
}

std::vector<uint64_t> Game::inst_children(uint64_t inst) const {
    std::vector<uint64_t> out;
    if (!inst) return out;
    const uint64_t ptr = m.u64(inst + off.children_start);
    if (!ptr) return out;
    const uint64_t start = m.u64(ptr);
    const uint64_t end = m.u64(ptr + off.children_end);
    if (!start || !end) return out;
    uint64_t cur = start;
    for (int i = 0; i < 800; ++i) {
        if (cur >= end) break;
        const uint64_t child = m.u64(cur);
        if (child) out.push_back(child);
        cur += 0x10;
    }
    return out;
}

uint64_t Game::find_child_by_name(uint64_t inst, const std::string& name) const {
    for (uint64_t child : inst_children(inst)) {
        if (inst_name(child) == name) return child;
    }
    return 0;
}

uint64_t Game::find_child_by_class(uint64_t inst, const std::string& cls) const {
    for (uint64_t child : inst_children(inst)) {
        if (inst_class(child) == cls) return child;
    }
    return 0;
}

uint64_t Game::character() const {
    if (!local_player) return 0;
    return m.u64(local_player + off.model_instance);
}

uint64_t Game::root_prim() const {
    const uint64_t ch = character();
    if (!ch) return 0;
    uint64_t root = find_child_by_name(ch, "HumanoidRootPart");
    if (!root) root = find_child_by_name(ch, "UpperTorso");
    if (!root) root = find_child_by_name(ch, "Torso");
    return root ? m.u64(root + off.primitive) : 0;
}

void Game::calibrate_size() {
    const uint64_t prim = root_prim();
    if (!prim) return;
    const float sx = std::fabs(m.f32(prim + off.primitive_size));
    if (sx >= 1.5f && sx <= 2.7f) size_scale = 0.5;
    else if (sx >= 0.4f && sx <= 1.5f) size_scale = 1.0;
}

uint64_t Game::humanoid() const {
    const uint64_t ch = character();
    if (!ch) return 0;
    return find_child_by_class(ch, "Humanoid");
}

float Game::health(uint64_t hum) const {
    return hum ? m.f32(hum + off.health) : 0.0f;
}

float Game::max_health(uint64_t hum) const {
    return hum ? m.f32(hum + off.max_health) : 0.0f;
}

std::string Game::job_id() const {
    if (!data_model || !off.job_id) return {};
    // DataModel.JobId is a std::string that lives inline at that offset.
    return trim(m.string(data_model + off.job_id));
}

std::optional<Vec3> Game::player_pos() const {
    const uint64_t prim = root_prim();
    if (!prim) return std::nullopt;
    // One 12-byte read instead of three 4-byte reads: fewer syscalls per tick.
    float xyz[3] = {};
    if (!m.read(prim + off.primitive_position, xyz, sizeof(xyz))) return std::nullopt;
    Vec3 v;
    v.x = xyz[0];
    v.y = xyz[1];
    v.z = xyz[2];
    return v;
}

std::optional<CamBasis> Game::cam_basis() const {
    if (!camera) return std::nullopt;
    unsigned char data[36] = {};
    if (!m.read(camera + off.camera_rotation, data, sizeof(data))) return std::nullopt;
    auto read_f = [&](int offset) {
        float v = 0.0f;
        std::memcpy(&v, data + offset, sizeof(v));
        return static_cast<double>(v);
    };
    const double vx = -read_f(8);
    const double vz = -read_f(32);
    const double rx = read_f(0);
    const double rz = read_f(24);
    const double mf = std::sqrt(vx * vx + vz * vz);
    const double mr = std::sqrt(rx * rx + rz * rz);
    if (mf < 0.0001 || mr < 0.0001) return std::nullopt;
    CamBasis cb;
    cb.fx = vx / mf;
    cb.fz = vz / mf;
    cb.rx = rx / mr;
    cb.rz = rz / mr;
    return cb;
}

std::optional<Vec3> Game::part_pos(uint64_t part) const {
    if (!part) return std::nullopt;
    const uint64_t prim = m.u64(part + off.primitive);
    if (!prim) return std::nullopt;
    float xyz[3] = {};
    if (!m.read(prim + off.primitive_position, xyz, sizeof(xyz))) return std::nullopt;
    Vec3 v;
    v.x = xyz[0];
    v.y = xyz[1];
    v.z = xyz[2];
    return v;
}

std::optional<Vec3> Game::part_size(uint64_t part) const {
    if (!part) return std::nullopt;
    const uint64_t prim = m.u64(part + off.primitive);
    if (!prim) return std::nullopt;
    float xyz[3] = {};
    if (!m.read(prim + off.primitive_size, xyz, sizeof(xyz))) return std::nullopt;
    Vec3 v;
    v.x = xyz[0];
    v.y = xyz[1];
    v.z = xyz[2];
    return v;
}

std::optional<Vec3> Game::part_velocity(uint64_t part) const {
    if (!part) return std::nullopt;
    const uint64_t prim = m.u64(part + off.primitive);
    if (!prim) return std::nullopt;
    float xyz[3] = {};
    if (!m.read(prim + off.primitive_velocity, xyz, sizeof(xyz))) return std::nullopt;
    Vec3 v;
    v.x = xyz[0];
    v.y = xyz[1];
    v.z = xyz[2];
    return v;
}

std::optional<PartAxes> Game::part_axes(uint64_t part) const {
    if (!part) return std::nullopt;
    const uint64_t prim = m.u64(part + off.primitive);
    if (!prim) return std::nullopt;
    float rot[9] = {};
    if (!m.read(prim + off.primitive_rotation, rot, sizeof(rot))) return std::nullopt;
    // Row-major 3x3: LookVector = -column 2, RightVector = column 0.
    PartAxes ax;
    ax.fx = -static_cast<double>(rot[2]);
    ax.fz = -static_cast<double>(rot[8]);
    ax.rx = static_cast<double>(rot[0]);
    ax.rz = static_cast<double>(rot[6]);
    const double fl = std::sqrt(ax.fx * ax.fx + ax.fz * ax.fz);
    const double rl = std::sqrt(ax.rx * ax.rx + ax.rz * ax.rz);
    if (fl < 0.0001 || rl < 0.0001) return std::nullopt;
    ax.fx /= fl;
    ax.fz /= fl;
    ax.rx /= rl;
    ax.rz /= rl;
    return ax;
}

std::optional<Vec3> Game::part_look(uint64_t part) const {
    if (!part) return std::nullopt;
    const uint64_t prim = m.u64(part + off.primitive);
    if (!prim) return std::nullopt;
    float rot[9] = {};
    if (!m.read(prim + off.primitive_rotation, rot, sizeof(rot))) return std::nullopt;
    // CFrame rotation is a 3x3 row-major matrix; LookVector = -third column.
    Vec3 v;
    v.x = -static_cast<double>(rot[2]);
    v.y = -static_cast<double>(rot[5]);
    v.z = -static_cast<double>(rot[8]);
    const double len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 0.0001) return std::nullopt;
    v.x /= len;
    v.y /= len;
    v.z /= len;
    return v;
}

bool Game::seated() const {
    const uint64_t ch = character();
    if (!ch) return false;
    // Sitting on a Seat / VehicleSeat adds a "SeatWeld" to the character.
    const uint64_t hrp = find_child_by_name(ch, "HumanoidRootPart");
    if (hrp) {
        for (uint64_t child : inst_children(hrp)) {
            if (inst_name(child) == "SeatWeld") return true;
        }
    }
    for (uint64_t child : inst_children(ch)) {
        if (inst_name(child) == "SeatWeld") return true;
    }
    return false;
}

std::vector<BoatSeat> Game::boat_seats(double px, double pz, double max_dist) const {
    std::vector<BoatSeat> out;
    if (!workspace) return out;

    struct Node {
        uint64_t inst = 0;
        uint64_t parent = 0;
        int depth = 1;
    };
    const uint64_t self = character();
    std::vector<Node> stack;
    for (uint64_t child : inst_children(workspace)) stack.push_back({child, workspace, 1});

    int visited = 0;
    // A generous budget: with the old 3000 the search could run out of nodes
    // before reaching the boat and report "no boat" although it was there.
    while (!stack.empty() && visited < 10000) {
        const Node node = stack.back();
        stack.pop_back();
        ++visited;
        if (!node.inst || node.inst == self) continue;

        const std::string cls = inst_class(node.inst);
        if (cls == "VehicleSeat" || cls == "Seat") {
            const auto pos = part_pos(node.inst);
            if (!pos) continue;
            const double dx = pos->x - px;
            const double dz = pos->z - pz;
            const double d = std::sqrt(dx * dx + dz * dz);
            if (d > max_dist) continue;
            BoatSeat seat;
            seat.seat = node.inst;
            seat.model = node.parent;
            seat.model_name = inst_name(node.parent);
            seat.seat_name = inst_name(node.inst);
            seat.seat_class = cls;
            seat.x = pos->x;
            seat.y = pos->y;
            seat.z = pos->z;
            seat.dist = d;
            out.push_back(seat);
            continue;
        }
        // Only models and folders can contain a seat: descending into parts
        // would burn the whole scan on the map geometry.
        if (node.depth >= 4) continue;
        if (cls != "Model" && cls != "Folder") continue;
        for (uint64_t child : inst_children(node.inst)) {
            stack.push_back({child, node.inst, node.depth + 1});
        }
    }

    auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        return s;
    };
    auto boatish = [](const std::string& n) {
        return n.find("boat") != std::string::npos || n.find("ship") != std::string::npos ||
               n.find("sail") != std::string::npos || n.find("canoe") != std::string::npos ||
               n.find("raft") != std::string::npos || n.find("yacht") != std::string::npos;
    };
    // Boat seats first (VehicleSeat and/or a boat named model), then nearest.
    std::sort(out.begin(), out.end(), [&](const BoatSeat& a, const BoatSeat& b) {
        const int as = (a.seat_class == "VehicleSeat" ? 2 : 0) + (boatish(lower(a.model_name)) ? 1 : 0);
        const int bs = (b.seat_class == "VehicleSeat" ? 2 : 0) + (boatish(lower(b.model_name)) ? 1 : 0);
        if (as != bs) return as > bs;
        return a.dist < b.dist;
    });
    return out;
}

std::vector<Enemy> Game::demonic_souls(const std::string& npc_name) const {
    std::vector<Enemy> out;
    if (!workspace || npc_name.empty()) return out;
    const uint64_t enemies = find_child_by_name(workspace, "Enemies");
    if (!enemies) return out;
    for (uint64_t child : inst_children(enemies)) {
        if (inst_name(child) != npc_name) continue;
        const uint64_t hrp = find_child_by_name(child, "HumanoidRootPart");
        if (!hrp) continue;
        const uint64_t prim = m.u64(hrp + off.primitive);
        if (!prim) continue;
        const uint64_t hum = find_child_by_class(child, "Humanoid");
        Enemy e;
        e.inst = child;
        // One read for the whole position vector (three syscalls otherwise).
        float xyz[3] = {};
        if (!m.read(prim + off.primitive_position, xyz, sizeof(xyz))) continue;
        e.x = xyz[0];
        e.y = xyz[1];
        e.z = xyz[2];
        e.hp = hum ? m.f32(hum + off.health) : -1.0f;
        e.maxhp = hum ? m.f32(hum + off.max_health) : -1.0f;
        out.push_back(e);
    }
    return out;
}

bool Game::focused() const {
    return m.pid() != 0 && foreground_pid() == m.pid();
}

namespace {

struct WindowSearch {
    DWORD pid = 0;
    HWND best = nullptr;
    LONG area = 0;
};

BOOL CALLBACK pick_main_window(HWND hwnd, LPARAM param) {
    auto* search = reinterpret_cast<WindowSearch*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != search->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER)) return TRUE;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
    if (area > search->area) {
        search->area = area;
        search->best = hwnd;
    }
    return TRUE;
}

} // namespace

bool Game::focus_window() const {
    if (m.pid() == 0) return false;
    WindowSearch search;
    search.pid = m.pid();
    EnumWindows(pick_main_window, reinterpret_cast<LPARAM>(&search));
    if (!search.best) return false;
    if (IsIconic(search.best)) ShowWindow(search.best, SW_RESTORE);
    // A process that is not in the foreground is not allowed to steal it on its
    // own: the input queues are attached for the call and detached right after.
    const HWND fg = GetForegroundWindow();
    DWORD fg_thread = 0;
    if (fg) fg_thread = GetWindowThreadProcessId(fg, nullptr);
    const DWORD self_thread = GetCurrentThreadId();
    if (fg_thread && fg_thread != self_thread) AttachThreadInput(fg_thread, self_thread, TRUE);
    SetForegroundWindow(search.best);
    BringWindowToTop(search.best);
    if (fg_thread && fg_thread != self_thread) AttachThreadInput(fg_thread, self_thread, FALSE);
    return foreground_pid() == m.pid();
}

} // namespace af
