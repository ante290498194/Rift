#include "core/farm_bot.h"
#include "core/obstacle_ia.h"
#include "core/obstacle_map.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>

namespace af {

namespace {

constexpr double kAttackRange = 9.0;
constexpr int kClickMs = 20;
constexpr long long kDashCd = 100;
constexpr double kDashDist = 30.0;
constexpr double kQuestDashDist = 100.0;
constexpr long long kDetourCd = 700;
constexpr double kMinGain = 1.2;
constexpr int kStuckHits = 3;
constexpr double kWpArrive = 6.0;
constexpr double kEscapeDist = 14.0;
constexpr double kWallEscapeDist = 10.0;
constexpr long long kWallJamMs = 550;
constexpr double kWallJamMin = 0.9;
constexpr long long kPursueTimeout = 5000;
constexpr long long kBlacklistMs = 25000;
constexpr long long kKillTimeoutMs = 60000;
constexpr double kPatrolEngage = 26.0;
constexpr long long kPatrolWpTimeout = 8000; // ms without reaching a patrol wp: skip to next
// Underwater climb step (2 quick jumps + a dash toward the next ledge): gap
// between the three inputs, how long the dash direction is held afterwards and
// how long Space stays down per jump.
constexpr long long kJumpDashGapMs = 110;
constexpr long long kJumpDashCoastMs = 380;
constexpr int kJumpDashSpaceHoldMs = 70;
// Pre-route legs can be tens of thousands of studs long (Underwater): closing
// in by this many studs on the current waypoint refreshes the kill watchdog.
constexpr double kPathProgressStep = 1.0;
constexpr double kScanRegion = 150.0;
constexpr bool kDashEnabled = true;

constexpr const char* kGunSlot = "4";
constexpr const char* kFruitSlot = "2";
constexpr long long kGunInterval = 100;

constexpr long long kQSteps[10] = {1000, 1700, 2400, 2800, 3000, 3500, 4000, 4300, 4500, 4700};
constexpr const char* kQuestActs[10] = {"click", "nav", "enter", "esc", "esc", "nav", "enter", "nav", "esc", "esc"};

// ---- Sea beasts route (Tiki island) ---------------------------------------
// Y from the route is kept for reference only: walking is 2D (X/Z), exactly
// like every other move in this macro.
struct SeaPoint {
    double x = 0.0;
    double z = 0.0;
};

constexpr SeaPoint kSeaRoute[8] = {
    {-15970.00, 437.48},
    {-16067.81, 318.53},
    {-16155.18, 272.82},
    {-16192.27, -5.18},
    {-16855.94, 20.81},
    {-16902.63, 205.82},
    {-17024.54, 213.38},
    {-16952.88, 282.58},
};
constexpr SeaPoint kSeaClimb = {-16917.44, 288.47};
constexpr SeaPoint kSeaFinal = {-16928.74, 432.90};
constexpr double kSeaArrive = 3.0;
constexpr long long kSeaWpTimeout = 45000;
// Walking between waypoints: this is how long without getting closer counts as
// blocked, and how many blocked tries before the waypoint is skipped.
constexpr long long kSeaStallMs = 1600;
constexpr int kSeaStuckGive = 9;
constexpr long long kSeaResetWait = 6000;
constexpr int kSeaJumps = 5;
// The character can chain 11 jumps without touching the floor (it resets when
// it lands); boarding uses 10 so the game's counter is never exceeded.
constexpr int kSeaJumpChain = 11;
constexpr long long kSeaScanMs = 2000;
// The boat can spawn well away from the dealer, so the seat search covers the
// whole port area. Waiting for ever when nothing appears is not an option.
constexpr double kSeaBoatRadius = 2500.0;
constexpr long long kSeaBoatWaitMs = 12000;
// Boat boarding: walk to the stern (60 studs behind the seat along -LookVector),
// do 5 jumps in the air, dash toward the seat, then walk the rest of the deck.
// After those 5 jumps the character is already inside the boat, so no more
// jumps are allowed: from there it only moves to reach the seat.
constexpr int kSeaBoardJumps = 5;
constexpr double kSeaBackDist = 60.0;
static_assert(kSeaBoardJumps < kSeaJumpChain, "boarding jumps must stay under the air limit");
// Small angles (degrees) tried around the stern when the walk gets blocked.
constexpr int kSeaBackDirs[7] = {0, 15, -15, 30, -30, 45, -45};
constexpr int kSeaBackDirCount = 7;
// A minute walking to the stern and still not there means the boat cannot be
// boarded (sunk against a wall, on the far side of the pier, resting on the
// character...): the whole run is reset instead of turning around it forever.
// The clock is only armed within this distance of the seat, so the swim back
// from a beast (which can be long) never counts as a boarding failure.
constexpr long long kSeaBackGiveUpMs = 60000;
constexpr double kSeaBackArmDist = 120.0;
constexpr double kSeaPi = 3.14159265358979323846;

// ---- Instinct (server hop + Bandit camp) -----------------------------------
// Deeplink of Blox Fruits: opening it moves the client to another server.
constexpr wchar_t kInstinctDeeplink[] = L"roblox://placeId=2753915549";
// Bandit spawn point of Starter Island (Sea 1) closest to the spawn: first
// patrol point of island.cpp (Starter Island patrol list).
constexpr double kInstBanditX = 1115.0;
constexpr double kInstBanditZ = 1589.0;
constexpr double kInstArrive = 3.0;           // studs: close enough to stand still
constexpr float kInstHpDrop = 0.1f;           // health lost = dodges are gone
constexpr long long kInstPostSpawnMs = 3000;  // wait after spawning before pressing E
constexpr long long kInstSpawnTimeoutMs = 90000;
constexpr long long kInstWalkTimeoutMs = 45000;
constexpr long long kInstJoinGapMs = 800;     // navigation key -> W
constexpr long long kInstWGapMs = 350;        // W -> Enter
constexpr long long kInstEnterGapMs = 500;    // Enter -> spawn check
constexpr long long kInstLostMs = 15000;      // game unreadable this long: hop again

// Port exit line (A -> B): the boat is out of the port once it crosses this
// segment, so the macro drives it through and then stops.
constexpr double kPortAx = -17367.75;
constexpr double kPortAz = 554.47;
constexpr double kPortBx = -17258.98;
constexpr double kPortBz = 675.80;
constexpr double kPortOutDist = 20.0;     // aim a bit past the line, so it crosses it
constexpr double kPortTouchDist = 5.0;    // touching the line ends the stage
constexpr long long kPortHoldMs = 5000;   // W+A at the start of the drive
// Port exit manoeuvre, pure timers: W+A 5 s, wait 1 s, S 0.5 s, wait 1 s, then
// W+A until the exit line.
constexpr long long kPortPauseMs = 1000;
constexpr long long kPortSMs = 500;
// Just out of the port a stuck boat may only come out with W+D: turning left
// (A) there puts the hull back against the pier, which is what it did before.
constexpr double kPortNearDist = 400.0;
// The sea is a rotating rectangle and the boat starts at one of its edges. The
// course is kept on that edge (it used to cross to the middle): past
// kSeaLeashOut studs from the exit point the boat is turned back, and the
// along-edge course resumes once it is closer than kSeaLeashIn.
constexpr double kSeaStationAhead = 200.0; // station this far past where the sail starts
constexpr double kSeaOrbitR = 450.0;       // the hull cruises on this circle
// Driving to the exit line: D is allowed once the line is on the right and the
// boat is already placed for it, up to this heading error. Beyond it the old
// left-only wheel is kept, so the hull is never swung right towards the pier.
constexpr double kPortDMaxErr = 1.6;
// Out of the port: W+S for 3 s brakes the boat before it sails away.
constexpr long long kPortBrakeMs = 3000;
// A stage that should be moving but has not moved a single stud in a whole
// minute is wedged: the character is reset (J) and the run starts over.
constexpr long long kSeaGiveUpMs = 60000;
constexpr double kSeaIdleMove = 3.0;
// Sailing: the rocks are looked at very far ahead because the hull turns
// slowly (a full turn takes seconds), so the dodge has to start long before
// the rock is reached. The angles are the wheel positions tried for the dodge.
constexpr double kSailFarLook = 700.0;      // how far the course is checked
constexpr double kSailLookPerSpeed = 2.0;   // plus the travel of two seconds
constexpr double kSailMargin = 260.0;       // distance cleared behind a rock
constexpr double kSailHullRadius = 72.0;   // clearance del casco: cubre el ancho real del barco (72.88)
constexpr int kSailAngles[9] = {0, -12, 12, -24, 24, -38, 38, -55, 55};
constexpr int kSailAngleCount = 9;
// Dodge watchdog: the course is still blocked at point blank range after this
// long, so the boat stops for a second, backs up for two and dodges from there.
constexpr double kSailBlockedNear = 45.0;
constexpr long long kSailDodgeStuckMs = 2500;
constexpr long long kSailHoldMs = 1000;   // nothing pressed first
constexpr long long kSailBackMs = 3000;   // then S alone
// After that reverse the boat turns away from whatever stopped it for this
// long instead of going back to the same course.
constexpr long long kSailForceMs = 2500;
constexpr int kSailEscMax = 4;   // escapes without moving before the run restarts
// Boats that spawn in the sea (the normal ones and the Ghost Ship) can wedge
// the hull: every new one is dodged to one side, away from it, at half
// throttle so the turn is tight. A boat that is already there is dodged too
// once it is this close to the course: others drive their boats into the way.
constexpr long long kSailBoatHoldMs = 3000;
constexpr long long kSailBoatScanMs = 1000;
constexpr long long kSailBoatReMs = 1200;   // pause before dodging the same boat again
constexpr double kSailBoatThr = 0.5;
constexpr double kSailBoatEvDist = 600.0;   // boat this close ahead is dodged
constexpr double kSailBoatEvMin = 45.0;     // closer than this is our own hull
constexpr double kSailBoatEvAhead = 0.5;    // cos of the angle: inside +-60 deg
constexpr size_t kSailBoatMax = 64;   // boats remembered before the list is dropped
// Sea events: how often Workspace.SeaBeasts / Workspace.Enemies are read.
constexpr long long kSeaEventMs = 700;
// Fight: how close the swim stops, how far the beast may push the character
// before going back, and how the abilities are fired.
constexpr double kBeastReach = 14.0;
constexpr double kBeastChase = 34.0;
// Abilities: spammed with no hold and no gap. Z, X, C, V and F are fired over
// and over on the equipped tool, and the tool is swapped every second and a half
// so whichever of the two still has a skill loaded keeps firing. The key up
// follows the key down almost at once: the game reads the press, it does not
// need the key to stay down (the old version held Z and left gaps, which is why
// the skills came out so late).
constexpr const char* kSeaSkills[5] = {"z", "x", "c", "v", "f"};
constexpr int kSeaSkillHoldMs = 10;          // key down before the key up
constexpr long long kSeaSwapMs = 400;        // tool equip before firing again
constexpr long long kSeaToolMs = 2500;       // skills spammed per tool
constexpr int kSeaSlotFruit = 2;             // slot 2 = Blox Fruit
constexpr int kSeaSlotMelee = 1;             // slot 1 = fighting style
// Boat liveness: the seat is looked up in the live Workspace this often, and a
// boat that cannot be found twice in a row is gone.
constexpr long long kSeaAliveMs = 2000;
constexpr double kSeaAliveRadius = 2500.0;
// Only sea beasts are pursued within this distance (XZ): no swimming to
// otro lado del mapa por una bestia lejana.
constexpr double kSeaMaxDist = 1000.0;

bool is_quest_only(const std::string& state) {
    return state == "quest-in" || state == "quest-walk" || state == "quest-keys" ||
           state == "quest-out";
}

bool is_quest_nav(const std::string& state) {
    return state == "quest-in" || state == "quest-walk" || state == "quest-out";
}

double dist2d(double dx, double dz) { return std::sqrt(dx * dx + dz * dz); }

void sleep_ms(int ms) {
    if (ms > 0) Sleep(static_cast<DWORD>(ms));
}

// Plain-text trace next to the exe (AutoFarm.log), flushed every line. Every
// key change and every stage/phase change is written with a timestamp, so a
// run can be read back instead of guessing what the bot did.
FILE* trace_file() {
    static FILE* f = []() -> FILE* {
        wchar_t path[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring p(path, n);
        const size_t slash = p.find_last_of(L"\\/");
        if (slash != std::wstring::npos) p = p.substr(0, slash + 1);
        p += L"AutoFarm.log";
        return _wfopen(p.c_str(), L"a");
    }();
    return f;
}

void trace(const char* fmt, ...) {
    FILE* f = trace_file();
    if (!f) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(f, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fflush(f);
}

// Case-insensitive substring search: the instance names are read from the game
// and their capitalisation is not fixed ("Terrorshark", "Terror Shark").
bool name_has(const std::string& text, const char* needle) {
    const size_t n = std::strlen(needle);
    if (n == 0 || text.size() < n) return false;
    for (size_t i = 0; i + n <= text.size(); ++i) {
        size_t k = 0;
        while (k < n && std::tolower(static_cast<unsigned char>(text[i + k])) ==
                            std::tolower(static_cast<unsigned char>(needle[k]))) {
            ++k;
        }
        if (k == n) return true;
    }
    return false;
}

// Hitbox of a sea beast: the first MeshPart, else the HumanoidRootPart, exactly
// like the reference script picks the part it measures and swims to.
uint64_t beast_hitbox(Game& game, uint64_t beast) {
    if (!beast) return 0;
    uint64_t hit = game.find_child_by_class(beast, "MeshPart");
    if (!hit) hit = game.find_child_by_name(beast, "HumanoidRootPart");
    return hit;
}

// Position of a model from its first part-like direct child: used to know on
// which side a boat that just spawned is, so it can be dodged away from it.
std::optional<Vec3> model_pos(Game& game, uint64_t inst) {
    static const char* kParts[5] = {"Part", "MeshPart", "VehicleSeat", "Seat", "UnionOperation"};
    if (!inst) return std::nullopt;
    for (const char* cls : kParts) {
        const uint64_t part = game.find_child_by_class(inst, cls);
        if (!part) continue;
        if (const auto pos = game.part_pos(part)) return pos;
    }
    return std::nullopt;
}

bool is_body_part(const std::string& cls) {
    return cls == "Part" || cls == "MeshPart" || cls == "UnionOperation" || cls == "WedgePart" ||
           cls == "CornerWedgePart" || cls == "TrussPart";
}

void collect_body_parts(Game& game, uint64_t inst, int depth, std::vector<Vec3>& out) {
    if (!inst || depth > 2) return;
    for (uint64_t ch : game.inst_children(inst)) {
        if (!ch) continue;
        const std::string cls = game.inst_class(ch);
        if (is_body_part(cls)) {
            if (const auto p = game.part_pos(ch)) out.push_back(*p);
        } else if (cls == "Model" || cls == "Folder") {
            collect_body_parts(game, ch, depth + 1, out);
        }
    }
}

// The sea beast is a huge serpent that swims around the player: the hitbox is
// the head, high up in the air, so swimming at it never reaches anything. The
// target is a piece of its body sitting at the player's own height (the parts
// closest in Y to the character), and of those the nearest one on the water
// plane: that is the stretch of the serpent that can be reached from the
// water and hit with the equipped tool.
std::optional<Vec3> beast_body_at_height(Game& game, uint64_t beast, const Vec3& from) {
// The sea beast's WorldPivot matches its HumanoidRootPart: go to that
// position (X,Z of pivot, Y of player to swim at the correct height).
    if (const uint64_t hrp = game.find_child_by_name(beast, "HumanoidRootPart")) {
        if (const auto p = game.part_pos(hrp)) {
            return Vec3{p->x, from.y, p->z};
        }
    }
    // Fallback: parte del cuerpo a la altura del jugador.
    std::vector<Vec3> parts;
    collect_body_parts(game, beast, 0, parts);
    if (parts.empty()) return std::nullopt;
    double best_dy = 1.0e9;
    for (const Vec3& p : parts) best_dy = std::min(best_dy, std::fabs(p.y - from.y));
    const double band = best_dy + 6.0;
    const Vec3* pick = nullptr;
    double best_d = 1.0e9;
    for (const Vec3& p : parts) {
        if (std::fabs(p.y - from.y) > band) continue;
        const double d = dist2d(p.x - from.x, p.z - from.z);
        if (d < best_d) {
            best_d = d;
            pick = &p;
        }
    }
    if (!pick) return std::nullopt;
    return *pick;
}

} // namespace

FarmBot::FarmBot(Game& g, Navigator& n, Input& i, Config& c)
    : game(g), nav(n), inp(i), cfg(c) {
    reset();
}

FarmBot::~FarmBot() { halt(); }

void FarmBot::reset() {
    status = "Ready - press Start or F7";
    info = "Killed: " + std::to_string(g_kills_);
    g_farm_state_ = "idle";
    g_target_ = 0;
    g_prev_target_ = 0;
    g_stuck_d0_ = 0.0;
    g_stuck_t0_ = 0;
    g_stuck_cnt_ = 0;
    g_clicking_ = false;
    g_click_down_ = false;
    g_last_dash_ = 0;
    g_resp_t0_ = 0;
    g_resp_j_ = false;
    g_resp_slot_ = false;
    g_path_index_ = 3;
    g_pre_reset_pending_ = true; // run again on the next start
    g_jump_dash_step_ = 0;
    g_jump_dash_t_ = 0;
    g_path_best_d_ = 1.0e9;
    g_path_best_i_ = 0;
    g_patrol_.clear();
    g_patrol_count_ = 0;
    g_patrol_index_ = 1;
    g_patrol_wp_t_ = 0;
    g_patrol_locked_inst_ = 0;
    g_blacklist_.clear();
    g_pursue_inst_ = 0;
    g_pursue_t0_ = 0;
    g_pursue_best_ = 1.0e9;
// g_kills_ is not reset here: the counter survives death,
// respawn and start/stop macro (only starts at 0 with the app).
    g_last_kill_t_ = 0;
    g_start_t0_ = 0;
    g_ready_at_ = 0;
    g_shift_done_ = false;
    g_auto_v3_last_ = 0;
    g_auto_v4_last_ = 0;
    g_last_quest_kills_ = g_kills_;
    g_quest_t_ = 0;
    g_quest_step_ = 0;
    g_mastery_phase_ = 0;
    g_gun_shot_ = 0;
    g_npc_total_ = 0;
    g_target_dist_ = 0.0;
    g_target_hp_ = 0.0;
    coords = "0.0, 0.0, 0.0";
    g_sm_f_ = 0.0;
    g_sm_r_ = 0.0;
    g_detour_cd_ = 0;
    g_held_ = {{"w", false}, {"s", false}, {"a", false}, {"d", false}};
    g_moving_ = false;
    g_jam_t_ = 0;
    g_jam_px_ = 0.0;
    g_jam_pz_ = 0.0;
    g_jam_cnt_ = 0;
    g_esc_active_ = false;
    g_esc_side_ = 1;
    g_esc_x_ = 0.0;
    g_esc_z_ = 0.0;
    g_esc_tx_ = 0.0;
    g_esc_tz_ = 0.0;
    g_esc_t0_ = 0;
    g_esc_abs_t_ = 0;
    g_esc_last_t_ = 0;
    g_esc_px_ = 0.0;
    g_esc_pz_ = 0.0;
    g_materials_index_ = 0;
    g_materials_died_ = false;
    sea_reset();
    instinct_reset();
    shift_done = false;
}

DWORD WINAPI FarmBot::worker_entry(LPVOID self) {
    static_cast<FarmBot*>(self)->worker();
    return 0;
}

void FarmBot::start() {
    thread_ = CreateThread(nullptr, 0, &FarmBot::worker_entry, this, 0, nullptr);
}

void FarmBot::halt() {
    halt_ = true;
    running_ = false;
    if (thread_) {
        WaitForSingleObject(thread_, 3000);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
}

void FarmBot::worker() {
    while (!halt_) {
        const long long now = now_ms();
        // An exception escaping this thread would terminate the whole process
        // (that is the ucrtbase abort seen while the boat was driving).
        try {
            if (running_ && now >= next_tick_) {
                next_tick_ = now + 50;
                farm_tick();
                // Published copy for the overlay, which runs on the UI thread.
                action_text = action_name();
            }
            if (now >= next_click_) {
                next_click_ = now + kClickMs;
                click_timer();
            }
        } catch (const std::exception& e) {
            running_ = false;
            halt_input();
            status = "Error: internal failure - press Start";
            trace("worker: exception %s", e.what());
        } catch (...) {
            running_ = false;
            halt_input();
            status = "Error: internal failure - press Start";
            trace("worker: unknown exception");
        }
        sleep_ms(4);
    }
}

void FarmBot::select_instance(uint32_t pid, const std::string& user) {
    sel_pid_ = pid;
    sel_user_ = user;
    if (pid) game.m.pin_pid(pid);
    if (pid) {
        char label[160];
        std::snprintf(label, sizeof(label), "%s (pid %u)",
                      user.empty() ? "Roblox" : user.c_str(), pid);
        instance_label = label;
    } else {
        instance_label = "Auto";
    }
    trace("select: client pid %u '%s'", pid, user.c_str());
}

void FarmBot::toggle() {
    if (running_) {
        running_ = false;
        trace("== STOP ==");
        g_key_str_.clear();
        halt_input();
        release_move();
        reset_gun();
        nav.reset();
        reset();
        action_text = action_name();
        return;
    }
    halt_input();
    nav.reset();
    reset();
    action_text = action_name();
    running_ = true;
    trace("== START (build %s %s) ==", __DATE__, __TIME__);
    g_key_str_.clear();
    g_trace_stage_ = -1;
    start();
    if (!game.m.attach()) {
        running_ = false;
        trace("start: attach failed (pid %u)", game.m.pid());
        status = game.m.pid() != 0 ? "No access to Roblox - run as Administrator"
                                   : "Roblox not found - open Roblox first";
        return;
    }
    if (!game.resolve() || !game.attached()) {
        running_ = false;
        trace("start: resolve failed (attached %d)", game.attached() ? 1 : 0);
        status = "Open a Roblox game first";
        return;
    }
    // The macro page is its own window: starting from it left Roblox in the
    // background and every key went nowhere. Raise the game once on start.
    if (!game.focused()) {
        const bool raised = game.focus_window();
        trace("start: Roblox %s", raised ? "raised to the front" : "could not be raised");
    }
    trace("start: attached pid %u, offsets '%s' (%s), focused %d", game.m.pid(),
          game.off.version.c_str(), game.builtin_offsets() ? "built-in" : "downloaded",
          game.focused() ? 1 : 0);
    g_path_index_ = 1;
    g_start_t0_ = now_ms();
    g_ready_at_ = now_ms() + 1000;
    g_farm_state_ = "wait";
    status = game.focused() ? "Starting in 1s..." : "Focus the Roblox window to move";
}

std::string FarmBot::uptime_str() const {
    if (!running_ || !g_start_t0_) return "00:00";
    const long long s = std::max<long long>(0, (now_ms() - g_start_t0_) / 1000);
    const long long h = s / 3600;
    const long long m = (s % 3600) / 60;
    const long long sec = s % 60;
    char buffer[32];
    if (h > 0) std::snprintf(buffer, sizeof(buffer), "%lld:%02lld:%02lld", h, m, sec);
    else std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld", m, sec);
    return buffer;
}

std::string FarmBot::action_name() const {
    const std::string& s = g_farm_state_;
    if (s == "wait") return "Starting";
    if (s == "path") return "To hunt area";
    if (s == "patrol") return "Patrolling";
    if (s == "patrol-lock") return "Fighting";
    if (s == "move") return "Chasing";
    if (s == "fight") return "Attacking";
    if (s == "quest-in") return "To quest";
    if (s == "quest-walk") return "To quest";
    if (s == "quest-keys") return "Doing quest";
    if (s == "quest-out") return "Leaving quest";
    if (s == "respawn") return "Respawning";
    if (s == "materials") return "Farming materials";
    if (s == "materials-dead") return "Error: You died";
    if (s == "sea-beasts") {
        // The in-game overlay shows the exact step (boarding, driving, ...).
        const std::string prefix = "Sea beasts: ";
        const std::string text = status.get();
        if (text.rfind(prefix, 0) == 0) return text.substr(prefix.size());
        return text.empty() ? std::string("Sea beasts") : text;
    }
    if (s == "instinct") {
        // Same as sea beasts: the overlay shows the exact step.
        const std::string prefix = "Instinct: ";
        const std::string text = status.get();
        if (text.rfind(prefix, 0) == 0) return text.substr(prefix.size());
        return text.empty() ? std::string("Instinct") : text;
    }
    return "Idle";
}

const IslandDef& FarmBot::cur_island() const {
    return island_by_name(cfg.island);
}

std::optional<Vec3> FarmBot::current_patrol_wp() const {
    if (g_patrol_.empty()) return std::nullopt;
    if (g_patrol_index_ < 1 || g_patrol_index_ > g_patrol_count_) return std::nullopt;
    return g_patrol_[static_cast<size_t>(g_patrol_index_ - 1)];
}

std::string FarmBot::materials_npc_name() const {
    // Cada material tiene su NPC: leather/scrap metal en Turtle Island y
    // magma ore en Lava (los mismos Lava Pirates del farm normal).
    if (cfg.materials_material == "Leather and Scrap Metal") return "Jungle Pirate";
    if (cfg.materials_material == "Magma Ore") return island_by_name("Lava (Sea 2)").npc_name;
    if (cfg.materials_material == "Dragon Scale") return "Dragon Crew Warrior";
    if (cfg.materials_material == "Ectoplasm") return "Ship Steward";
    if (cfg.materials_material == "Vampire Fang") return "Vampire";
    if (cfg.materials_material == "Mystic Droplet") return "Sea Soldier";
    if (cfg.materials_material == "Fish Tail") return "Fishman Commando";
    if (cfg.materials_material == "Mini Tusk") return "Mythological Pirate";
    return cur_island().npc_name;
}

const std::vector<Vec3>& FarmBot::materials_route() const {
    // Magma Ore usa las mismas posiciones de NPC que el farm normal de lava.
    if (cfg.materials_material == "Magma Ore") return island_by_name("Lava (Sea 2)").patrol;
    if (cfg.materials_material == "Dragon Scale") {
        static const std::vector<Vec3> kDragonRoute = {
            {6474.0, 52.0, -1232.0},
            {6711.0, 52.0, -1137.0},
            {6614.0, 52.0, -975.0},
            {6917.0, 56.0, -941.0},
            {7000.0, 56.0, -519.0},
            {7219.0, 56.0, -682.0},
        };
        return kDragonRoute;
    }
    if (cfg.materials_material == "Ectoplasm") {
        static const std::vector<Vec3> kEctoRoute = {
            {983.0, 125.0, 33370.0},
            {810.0, 125.0, 33375.0},
            {800.0, 125.0, 33502.0},
            {918.0, 125.0, 33507.0},
            {1030.0, 125.0, 33511.0},
        };
        return kEctoRoute;
    }
    if (cfg.materials_material == "Vampire Fang") {
        static const std::vector<Vec3> kVampireRoute = {
            {-6039.0, 6.0, -1096.0},
            {-6275.0, 6.0, -1266.0},
            {-6130.0, 6.0, -1470.0},
            {-5952.0, 6.0, -1571.0},
            {-5780.0, 6.0, -1376.0},
        };
        return kVampireRoute;
    }
    if (cfg.materials_material == "Mystic Droplet") {
        static const std::vector<Vec3> kMysticRoute = {
            {-3242.0, 27.0, -9813.0},
            {-3458.0, 27.0, -9929.0},
            {-3495.0, 18.0, -9716.0},
            {-3296.0, 6.0, -9641.0},
        };
        return kMysticRoute;
    }
    if (cfg.materials_material == "Fish Tail") {
        static const std::vector<Vec3> kFishRoute = {
            {61870.0, 25.0, 1464.0},
            {61996.0, 25.0, 1425.0},
            {62012.0, 25.0, 1326.0},
            {61994.0, 25.0, 1207.0},
            {61891.0, 25.0, 1233.0},
            {61810.0, 25.0, 1327.0},
        };
        return kFishRoute;
    }
    if (cfg.materials_material == "Mini Tusk") {
        static const std::vector<Vec3> kMiniTuskRoute = {
            {-13732.0, 470.0, -6826.0},
            {-13874.0, 470.0, -7009.0},
            {-13460.0, 470.0, -7040.0},
        };
        return kMiniTuskRoute;
    }
    return cfg.materials_npcs;
}

std::string FarmBot::mode_slot_key() const {
    if (cfg.tool == "Sword") return "3";
    if (cfg.tool == "Fruit") return "2";
    return "1";
}

void FarmBot::equip_once() { inp.tap(mode_slot_key()); }

void FarmBot::do_buddha_equip() {
    inp.tap("2");
    sleep_ms(250);
    inp.tap("z");
    sleep_ms(250);
    equip_once();
}

void FarmBot::reset_gun() {
    if (g_mastery_phase_ != 0) {
        inp.tap(mode_slot_key());
        g_mastery_phase_ = 0;
    }
}

bool FarmBot::click_ok() const {
    return !(g_mastery_phase_ == 2 && !cfg.fruit_click);
}

bool FarmBot::maybe_gun(const Enemy* tgt, bool in_range, long long now) {
    if (!tgt || tgt->hp <= 0.5f || !in_range) return false;
    const float maxhp = tgt->maxhp;
    const double hp_frac = maxhp > 0.5f ? (tgt->hp / maxhp) : 1.0;
    const double hp_pct = hp_frac * 100.0;
    if (g_mastery_phase_ == 0) {
        if (cfg.gun_mastery && hp_pct <= cfg.gun_threshold) {
            g_mastery_phase_ = 1;
        } else if (cfg.fruit_mastery && hp_pct <= cfg.fruit_threshold) {
            g_mastery_phase_ = 2;
        }
        if (g_mastery_phase_ != 0) {
            inp.press(g_mastery_phase_ == 1 ? kGunSlot : kFruitSlot);
            g_gun_shot_ = 0;
        }
    }
    if (g_mastery_phase_ == 0) return false;
    if (g_mastery_phase_ == 1) {
        if (game.focused()) {
            for (char key : cfg.gun_keys) {
                const char buf[2] = {key, '\0'};
                inp.press(buf);
            }
        }
        return true;
    }
    if (now - g_gun_shot_ >= kGunInterval) {
        bool click_in_keys = false;
        for (char key : cfg.fruit_keys) {
            if (key == 'l') click_in_keys = true;
            else {
                const char buf[2] = {key, '\0'};
                if (game.focused()) inp.press(buf);
            }
        }
        if (click_in_keys && click_ok() && game.focused()) inp.click();
        g_gun_shot_ = now;
        return true;
    }
    return false;
}

int FarmBot::check_stuck(long long now, double dist) {
    if (now - g_stuck_t0_ >= 700) {
        if (g_stuck_d0_ - dist < kMinGain) ++g_stuck_cnt_;
        else g_stuck_cnt_ = 0;
        g_stuck_d0_ = dist;
        g_stuck_t0_ = now;
    }
    return g_stuck_cnt_;
}

void FarmBot::reset_stuck(long long now, double dist) {
    g_stuck_d0_ = dist;
    g_stuck_t0_ = now;
    g_stuck_cnt_ = 0;
}

void FarmBot::release_move() {
    for (const char* key : {"w", "s", "a", "d"}) g_held_[key] = false;
    g_sm_f_ = 0.0;
    g_sm_r_ = 0.0;
    g_moving_ = false;
    g_jam_cnt_ = 0;
    inp.release_move_keys();
    held_keys = "-";
}

void FarmBot::halt_input() {
    // Input::stop() releases w/a/s/d in the input layer behind our back. Without
    // clearing the cache too, apply_move keeps thinking W is already held and
    // never sends it again: the boat then answers only to S/A/D (e.g. after
    // clicking the overlay, which takes the focus away from Roblox).
    for (const char* key : {"w", "s", "a", "d"}) g_held_[key] = false;
    g_sm_f_ = 0.0;
    g_sm_r_ = 0.0;
    g_moving_ = false;
    g_jam_cnt_ = 0;
    held_keys = "-";
    inp.stop();
}

void FarmBot::apply_move(double f, double r) {
    const bool nw = f > (g_held_["w"] ? 0.15 : 0.35);
    const bool ns = f < (g_held_["s"] ? -0.15 : -0.35);
    const bool nd = r > (g_held_["d"] ? 0.15 : 0.35);
    const bool na = r < (g_held_["a"] ? -0.15 : -0.35);
    if (nw != g_held_["w"]) {
        inp.set_held("w", nw);
        g_held_["w"] = nw;
    }
    if (ns != g_held_["s"]) {
        inp.set_held("s", ns);
        g_held_["s"] = ns;
    }
    if (nd != g_held_["d"]) {
        inp.set_held("d", nd);
        g_held_["d"] = nd;
    }
    if (na != g_held_["a"]) {
        inp.set_held("a", na);
        g_held_["a"] = na;
    }
    std::string k;
    if (g_held_["w"]) k += "W";
    if (g_held_["s"]) k += "S";
    if (g_held_["a"]) k += "A";
    if (g_held_["d"]) k += "D";
    held_keys = k.empty() ? "-" : k;
    // Trace every key change: the log then shows exactly which keys were held
    // and for how long, and which stage asked for them.
    if (k != g_key_str_) {
        g_key_str_ = k;
        trace("keys %s (stage %d phase %d f %.2f r %.2f)", k.empty() ? "none" : k.c_str(),
              g_sea_stage_, g_boat_phase_, f, r);
    }
    // Re-send the held keys now and then: if the game ever missed a keydown
    // (focus in/out) the cached state alone would keep it from pressing again.
    if (++g_key_resend_ >= 15) {
        g_key_resend_ = 0;
        inp.reassert_held();
    }
}

void FarmBot::move_toward(const CamBasis* cam, double tx, double tz, double px, double py,
                          double pz, double dist) {
    if (dist < 2.0) {
        release_move();
        return;
    }
    double dx = tx - px;
    double dz = tz - pz;
    const double length = dist2d(dx, dz);
    if (length < 0.001) {
        release_move();
        return;
    }
    dx /= length;
    dz /= length;
    auto steered = nav.steer_dir(px, py, pz, dx, dz, tx, tz, dist, g_farm_state_);
    double sx = steered.first;
    double sz = steered.second;
    const double m = dist2d(sx, sz);
    if (m < 0.001) {
        sx = dx;
        sz = dz;
    } else {
        sx /= m;
        sz /= m;
    }
    if (!cam) {
        release_move();
        return;
    }
    const double f = sx * cam->fx + sz * cam->fz;
    const double r = sx * cam->rx + sz * cam->rz;
    g_sm_f_ = g_sm_f_ * 0.5 + f * 0.5;
    g_sm_r_ = g_sm_r_ * 0.5 + r * 0.5;
    apply_move(g_sm_f_, g_sm_r_);
}

void FarmBot::start_detour(double px, double py, double pz, double tx, double tz, double dist,
                           long long now) {
    const auto dir = nav.choose_escape_dir(px, py, pz, tx, tz, dist, g_farm_state_);
    nav.detour_x = px + dir.first * kEscapeDist;
    nav.detour_z = pz + dir.second * kEscapeDist;
    nav.detour_active = true;
    nav.detour_t0 = now;
    ++nav.detour_attempt;
    reset_stuck(now, 9999999.0);
    release_move();
}

bool FarmBot::detour_move(const CamBasis* cam, double px, double py, double pz, long long now) {
    const double dx = nav.detour_x - px;
    const double dz = nav.detour_z - pz;
    const double d = dist2d(dx, dz);
    if (d < 4.0 || now - nav.detour_t0 > 5000) {
        nav.detour_active = false;
        g_detour_cd_ = now + kDetourCd;
        reset_stuck(now, 9999999.0);
        release_move();
        return false;
    }
    move_toward(cam, nav.detour_x, nav.detour_z, px, py, pz, d);
    return true;
}

void FarmBot::navigate(const CamBasis* cam, double tx, double tz, double px, double py, double pz,
                       double dist, long long now) {
    if (nav.detour_active) {
        detour_move(cam, px, py, pz, now);
        return;
    }
    if (g_esc_active_) {
        esc_move(cam, px, py, pz, now);
        return;
    }
    if (!g_moving_) {
        g_moving_ = true;
        g_jam_t_ = now;
        g_jam_px_ = px;
        g_jam_pz_ = pz;
        g_jam_cnt_ = 0;
    }
    const auto wp = nav.path_step(px, pz, tx, tz, now);
    if (wp) {
        if (jam_detect(px, pz, dist, now) && now >= g_detour_cd_) {
            start_wall_escape(px, py, pz, tx, tz, dist, now);
            return;
        }
        move_toward(cam, wp->first, wp->second, px, py, pz, dist);
        maybe_dash(dist, now);
        return;
    }
    const bool blocked = nav.path_blocked(px, py, pz, tx, tz);
    const bool stuck = check_stuck(now, dist) >= kStuckHits;
    const bool jam = jam_detect(px, pz, dist, now);
    if (blocked && now >= g_detour_cd_) {
        start_detour(px, py, pz, tx, tz, dist, now);
        return;
    }
    if ((stuck || jam) && now >= g_detour_cd_) {
        start_wall_escape(px, py, pz, tx, tz, dist, now);
        return;
    }
    move_toward(cam, tx, tz, px, py, pz, dist);
    maybe_dash(dist, now);
}

void FarmBot::maybe_dash(double dist, long long now) {
    const bool moving = dist2d(g_sm_f_, g_sm_r_) > 0.5;
    const double dash_dist = is_quest_nav(g_farm_state_) ? kQuestDashDist : kDashDist;
    if (kDashEnabled && dist > dash_dist && moving && now - g_last_dash_ >= kDashCd) {
        inp.tap("q");
        g_last_dash_ = now;
    }
}

bool FarmBot::jam_detect(double px, double pz, double dist, long long now) {
    if (dist < 2.5) {
        g_jam_t_ = now;
        g_jam_px_ = px;
        g_jam_pz_ = pz;
        g_jam_cnt_ = 0;
        return false;
    }
    if (now - g_jam_t_ < kWallJamMs) return false;
    const double mv = dist2d(px - g_jam_px_, pz - g_jam_pz_);
    g_jam_px_ = px;
    g_jam_pz_ = pz;
    g_jam_t_ = now;
    if (mv < kWallJamMin) ++g_jam_cnt_;
    else g_jam_cnt_ = 0;
    return g_jam_cnt_ >= 2;
}

void FarmBot::start_wall_escape(double px, double py, double pz, double tx, double tz,
                                double dist, long long now) {
    (void)dist;
    const EscapeDir esc = nav.choose_wall_escape(px, py, pz, tx, tz, g_esc_side_);
    if (esc.flip) g_esc_side_ = -g_esc_side_;
    g_esc_x_ = px + esc.x * kWallEscapeDist;
    g_esc_z_ = pz + esc.z * kWallEscapeDist;
    g_esc_tx_ = tx;
    g_esc_tz_ = tz;
    g_esc_active_ = true;
    g_esc_t0_ = now;
    g_esc_abs_t_ = now;
    g_esc_last_t_ = now;
    g_esc_px_ = px;
    g_esc_pz_ = pz;
    g_moving_ = false;
    reset_stuck(now, 9999999.0);
    release_move();
}

void FarmBot::esc_move(const CamBasis* cam, double px, double py, double pz, long long now) {
    const double dx = g_esc_x_ - px;
    const double dz = g_esc_z_ - pz;
    const double d = dist2d(dx, dz);
    if (d < 2.5 || now - g_esc_t0_ > 2500 || now - g_esc_abs_t_ > 6000) {
        g_esc_active_ = false;
        g_detour_cd_ = now + kDetourCd;
        g_moving_ = false;
        reset_stuck(now, 9999999.0);
        release_move();
        return;
    }
    if (now - g_esc_last_t_ >= 600) {
        const double moved = dist2d(px - g_esc_px_, pz - g_esc_pz_);
        if (moved < 1.0) {
            g_esc_side_ = -g_esc_side_;
            const EscapeDir esc =
                nav.choose_wall_escape(px, py, pz, g_esc_tx_, g_esc_tz_, g_esc_side_);
            g_esc_x_ = px + esc.x * kWallEscapeDist;
            g_esc_z_ = pz + esc.z * kWallEscapeDist;
            g_esc_t0_ = now;
            g_esc_px_ = px;
            g_esc_pz_ = pz;
            release_move();
        }
        g_esc_last_t_ = now;
    }
    move_toward(cam, g_esc_x_, g_esc_z_, px, py, pz, d);
}

// Underwater climb step: two quick jumps and a dash toward the island's
// jump_dash point while steering that way, then the route resumes with the
// next waypoint. Returns true while the manoeuvre owns the tick.
bool FarmBot::jump_dash_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    if (g_jump_dash_step_ == 0) return false;
    const IslandDef& isl = cur_island();
    // The step belongs to the waypoint right before it: a respawn or a route
    // restart (index back at 1) aborts it instead of firing jumps mid-route.
    if (isl.jump_dash_wp < 0 || g_path_index_ != isl.jump_dash_wp + 2) {
        g_jump_dash_step_ = 0;
        release_move();
        return false;
    }
    const double d = dist2d(isl.jump_dash_x - pp.x, isl.jump_dash_z - pp.z);
    if (d > 1.0) move_toward(cam, isl.jump_dash_x, isl.jump_dash_z, pp.x, pp.y, pp.z, d);
    else release_move();
    switch (g_jump_dash_step_) {
        case 1: // first jump
            inp.tap("space", kJumpDashSpaceHoldMs);
            g_jump_dash_step_ = 2;
            g_jump_dash_t_ = now;
            return true;
        case 2: // second jump, right after the first
            if (now - g_jump_dash_t_ < kJumpDashGapMs) return true;
            inp.tap("space", kJumpDashSpaceHoldMs);
            g_jump_dash_step_ = 3;
            g_jump_dash_t_ = now;
            return true;
        case 3: // dash in the jump direction
            if (now - g_jump_dash_t_ < kJumpDashGapMs) return true;
            inp.tap("q");
            g_jump_dash_step_ = 4;
            g_jump_dash_t_ = now;
            return true;
        default: // keep steering that way while the dash carries
            if (now - g_jump_dash_t_ < kJumpDashCoastMs) return true;
            g_jump_dash_step_ = 0;
            release_move();
            return false;
    }
}

void FarmBot::path_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    const IslandDef& isl = cur_island();
    const bool use_pre_wp = !isl.pre_wp.empty();
    const int total_pre = use_pre_wp ? static_cast<int>(isl.pre_wp.size()) : 2;

    // Underwater entry: when the macro starts, a character farther than
    // pre_reset_dist from the first pre-route point is reset so it respawns and
    // the route begins from the top instead of walking across the whole map.
    if (g_pre_reset_pending_) {
        g_pre_reset_pending_ = false;
        if (use_pre_wp && isl.pre_reset_dist > 0.0 && g_path_index_ == 1) {
            const Vec3& first = isl.pre_wp.front();
            const double start_d = dist2d(first.x - pp.x, first.z - pp.z);
            if (start_d > isl.pre_reset_dist) {
                trace("path: %.0f studs from pre_wp[0] (> %.0f) - resetting character",
                      start_d, isl.pre_reset_dist);
                reset_character();
                return;
            }
        }
    }
    // The climb step (2 jumps + dash) moves the character until it is done.
    if (jump_dash_tick(cam, pp, now)) return;

    double wx = isl.wp2x;
    double wz = isl.wp2z;
    if (use_pre_wp) {
        const Vec3& wp = isl.pre_wp[static_cast<size_t>(g_path_index_ - 1)];
        wx = wp.x;
        wz = wp.z;
    } else if (g_path_index_ == 1) {
        wx = isl.wp1x;
        wz = isl.wp1z;
    }

    const double dx = wx - pp.x;
    const double dz = wz - pp.z;
    const double d = dist2d(dx, dz);
    // A portal or loading screen can land the character straight on a later
    // point of the pre-route (Underwater entry): when the current waypoint is
    // far behind and the next one is already much closer, skip to it.
    if (use_pre_wp && isl.pre_reset_dist > 0.0 && d > 500.0 && g_path_index_ < total_pre) {
        const Vec3& nxt = isl.pre_wp[static_cast<size_t>(g_path_index_)];
        const double nd = dist2d(nxt.x - pp.x, nxt.z - pp.z);
        if (nd + 500.0 < d) {
            trace("path: pre_wp[%d] is %.0f studs away, pre_wp[%d] is %.0f - skipping",
                  g_path_index_ - 1, d, g_path_index_, nd);
            ++g_path_index_;
            g_path_best_d_ = 1.0e9;
            g_path_best_i_ = 0;
            return;
        }
    }
    // A pre-route leg can take far longer than the kill watchdog (the Underwater
    // crossing is tens of thousands of studs): getting closer to the waypoint
    // counts as progress, so only a character that stops advancing is reset.
    if (use_pre_wp) {
        if (g_path_best_i_ != g_path_index_) {
            g_path_best_i_ = g_path_index_;
            g_path_best_d_ = 1.0e9;
        }
        if (d < g_path_best_d_ - kPathProgressStep) {
            g_path_best_d_ = d;
            g_last_kill_t_ = now;
        }
    }
    if (d <= kWpArrive) {
        ++g_path_index_;
        nav.detour_active = false;
        nav.detour_attempt = 0;
        reset_stuck(now, 9999999.0);
        g_last_kill_t_ = now;
        // Waypoint right before the climb step: two quick jumps and a dash.
        if (use_pre_wp && isl.jump_dash_wp >= 0 &&
            g_path_index_ == static_cast<int>(isl.jump_dash_wp) + 2) {
            trace("path: pre_wp[%d] reached - 2 jumps + dash toward %.3f, %.3f", isl.jump_dash_wp,
                  isl.jump_dash_x, isl.jump_dash_z);
            g_jump_dash_step_ = 1;
            g_jump_dash_t_ = now;
            return;
        }
        if (g_path_index_ > total_pre) {
            g_path_index_ = 3;
            g_path_best_d_ = 1.0e9;
            g_path_best_i_ = 0;
            g_patrol_index_ = 1;
            g_patrol_.clear();
            for (const auto& p : isl.patrol) {
                const auto snapped = nav.snap_free(p.x, p.z);
                g_patrol_.push_back({snapped.first, p.y, snapped.second});
            }
            g_patrol_count_ = static_cast<int>(g_patrol_.size());
            g_farm_state_ = cfg.pickup_quest ? "quest-in" : "patrol";
            g_patrol_wp_t_ = now;
        }
        return;
    }
    navigate(cam, wx, wz, pp.x, pp.y, pp.z, d, now);
}

void FarmBot::patrol_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    if (g_patrol_count_ <= 0) {
        g_patrol_index_ = 1;
        g_farm_state_ = "move";
        return;
    }
    if (g_patrol_index_ < 1 || g_patrol_index_ > g_patrol_count_) g_patrol_index_ = 1;
    const Vec3& p = g_patrol_[static_cast<size_t>(g_patrol_index_ - 1)];
    const double wx = p.x;
    const double wz = p.z;
    const double dx = wx - pp.x;
    const double dz = wz - pp.z;
    const double d = dist2d(dx, dz);
    if (d <= kWpArrive) {
        g_patrol_wp_t_ = now;
        ++g_patrol_index_;
        if (g_patrol_index_ > g_patrol_count_) g_patrol_index_ = 1;
        nav.detour_active = false;
        nav.detour_attempt = 0;
        reset_stuck(now, 9999999.0);
        return;
    }
    if (g_patrol_wp_t_ == 0) g_patrol_wp_t_ = now;
    if (now - g_patrol_wp_t_ > kPatrolWpTimeout) {
        g_patrol_wp_t_ = now;
        ++g_patrol_index_;
        if (g_patrol_index_ > g_patrol_count_) g_patrol_index_ = 1;
        nav.detour_active = false;
        nav.detour_attempt = 0;
        reset_stuck(now, 9999999.0);
        return;
    }
    navigate(cam, wx, wz, pp.x, pp.y, pp.z, d, now);
}

void FarmBot::quest_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    const IslandDef& isl = cur_island();
    if (g_farm_state_ == "quest-keys") {
        const long long el = now - g_quest_t_;
        while (g_quest_step_ < 10 && el >= kQSteps[g_quest_step_]) {
            const std::string act = kQuestActs[g_quest_step_];
            if (act == "click") inp.click();
            else if (act == "nav") {
                inp.press_key(cfg.navigation_key);
                if (isl.npc_name == "Lava Pirate" || isl.npc_name == "Marine Captain") inp.tap("s");
            } else if (act == "enter") inp.tap("enter");
            else inp.tap(act);
            ++g_quest_step_;
        }
        if (g_quest_step_ >= 10) {
            g_last_quest_kills_ = g_kills_;
            nav.detour_active = false;
            reset_stuck(now, 9999999.0);
            g_last_kill_t_ = now;
            g_farm_state_ = "quest-out";
        }
        return;
    }
    double wtx = isl.wp2x;
    double wtz = isl.wp2z;
    if (g_farm_state_ == "quest-walk") {
        wtx = isl.qx;
        wtz = isl.qz;
    }
    const double dx = wtx - pp.x;
    const double dz = wtz - pp.z;
    const double d = dist2d(dx, dz);
    if (d <= kWpArrive) {
        nav.detour_active = false;
        nav.detour_attempt = 0;
        reset_stuck(now, 9999999.0);
        if (g_farm_state_ == "quest-in") {
            g_farm_state_ = "quest-walk";
        } else if (g_farm_state_ == "quest-walk") {
            g_farm_state_ = "quest-keys";
            g_quest_t_ = now;
            g_quest_step_ = 0;
            release_move();
            halt_input();
        } else {
            g_last_kill_t_ = now;
            g_prev_target_ = 0;
            g_farm_state_ = "patrol";
            g_patrol_wp_t_ = now;
        }
        return;
    }
    navigate(cam, wtx, wtz, pp.x, pp.y, pp.z, d, now);
}

const Enemy* FarmBot::select_target(const std::vector<Enemy>& enemies, double px, double py,
                                    double pz) {
    const long long now = now_ms();
    static long long g_blacklist_cleanup_t_ = 0;
    if (now - g_blacklist_cleanup_t_ >= 5000) {
        g_blacklist_cleanup_t_ = now;
        cleanup_blacklist(now);
    }
    const Enemy* best = nullptr;
    double best_d = 0.0;
    for (const auto& e : enemies) {
        const auto bl = g_blacklist_.find(e.inst);
        if (bl != g_blacklist_.end() && bl->second > now) continue;
        if (!nav.in_region(e.x, e.z)) continue;
        const double dx = e.x - px;
        const double dz = e.z - pz;
        const double dy = e.y - py;
        const double d = dist2d(dx, dz);
        if (d > 700 || std::fabs(dy) > 90 || e.hp <= 0.5f) continue;
        if (!best || d < best_d) {
            best = &e;
            best_d = d;
        }
    }
    if (!best) return nullptr;
    const auto cur_bl = g_blacklist_.find(g_target_);
    if (g_target_ && (cur_bl == g_blacklist_.end() || cur_bl->second <= now)) {
        for (const auto& e : enemies) {
            if (e.inst != g_target_) continue;
            const double dd = dist2d(e.x - px, e.z - pz);
            if (dd <= best_d + 30 && e.hp > 0.5f) return &e;
        }
    }
    g_mastery_phase_ = 0;  // Reset mastery threshold check when switching NPCs
    g_target_ = best->inst;
    return best;
}

void FarmBot::cleanup_blacklist(long long now) {
    for (auto it = g_blacklist_.begin(); it != g_blacklist_.end();) {
        if (it->second <= now) it = g_blacklist_.erase(it);
        else ++it;
    }
}

bool FarmBot::pursue_expired(uint64_t inst, double dist, long long now) {
    if (inst != g_pursue_inst_) {
        g_pursue_inst_ = inst;
        g_pursue_t0_ = now;
        g_pursue_best_ = dist;
        return false;
    }
    if (dist <= kAttackRange) {
        g_pursue_t0_ = now;
        g_pursue_best_ = dist;
        return false;
    }
    if (dist < g_pursue_best_ - 0.5) {
        g_pursue_best_ = dist;
        g_pursue_t0_ = now;
    }
    return now - g_pursue_t0_ >= kPursueTimeout;
}

void FarmBot::abandon_target(uint64_t inst, long long now) {
    if (inst) g_blacklist_[inst] = now + kBlacklistMs;
    g_pursue_inst_ = 0;
    g_pursue_best_ = 1.0e9;
    g_pursue_t0_ = now;
    if (g_target_ == inst) g_target_ = 0;
    if (g_prev_target_ == inst) g_prev_target_ = 0;
}

void FarmBot::do_stuck_reset(long long now) {
    (void)now;
    release_move();
    g_clicking_ = false;
    if (g_click_down_) {
        inp.click_up();
        g_click_down_ = false;
    }
    reset_gun();
    nav.detour_active = false;
    g_esc_active_ = false;
    g_moving_ = false;
    inp.tap("esc");
    sleep_ms(300);
    inp.tap("r");
    sleep_ms(300);
    inp.tap("enter");
    sleep_ms(300);
    halt_input();
    g_patrol_locked_inst_ = 0;
    g_prev_target_ = 0;
    g_target_ = 0;
    g_blacklist_.clear();
    g_pursue_inst_ = 0;
    g_pursue_best_ = 1.0e9;
    g_pursue_t0_ = now_ms();
    reset_stuck(now_ms(), 9999999.0);
    g_last_kill_t_ = now_ms();
    g_path_best_d_ = 1.0e9;
    g_path_best_i_ = 0;
    g_farm_state_ = "path";
    g_path_index_ = 1;
}

void FarmBot::respawn_tick(long long now) {
    const uint64_t ch = game.character();
    const uint64_t hum = ch ? game.humanoid() : 0;
    const float hp = (ch && hum) ? game.health(hum) : 0.0f;
    const float maxhp = (ch && hum) ? game.max_health(hum) : 0.0f;
    const bool revived = ch != 0 && hum && hp > 0.5f && (maxhp <= 0.5f || hp >= maxhp - 0.01f);
    if (!revived) {
        g_resp_j_ = false;
        g_resp_slot_ = false;
        g_resp_t0_ = now;
        return;
    }
    if (!g_resp_j_) {
        g_resp_j_ = true;
        g_resp_t0_ = now;
        return;
    }
    if (!g_resp_slot_ && now - g_resp_t0_ >= 2000) {
        inp.press("j");
        if (cfg.buddha_fruit) do_buddha_equip();
        else inp.tap(mode_slot_key());
        g_resp_slot_ = true;
        g_resp_t0_ = now;
        return;
    }
    if (g_resp_slot_ && now - g_resp_t0_ >= 300) {
        g_path_index_ = 1;
        g_path_best_d_ = 1.0e9;
        g_path_best_i_ = 0;
        nav.detour_active = false;
        nav.detour_attempt = 0;
        g_esc_active_ = false;
        g_esc_side_ = 1;
        g_moving_ = false;
        reset_stuck(now, 9999999.0);
        g_farm_state_ = "path";
    }
}

void FarmBot::materials_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    const std::string npc_name = materials_npc_name();
    const std::vector<Vec3>& npcs = materials_route();
    if (npcs.empty()) return;
    if (g_materials_index_ >= static_cast<int>(npcs.size())) g_materials_index_ = 0;

    const Vec3& target = npcs[g_materials_index_];
    const double dx = target.x - pp.x;
    const double dz = target.z - pp.z;
    const double d = dist2d(dx, dz);

    if (d <= kWpArrive) {
        // Arrived at NPC position: search and attack nearby NPCs
        const std::vector<Enemy> enemies = game.demonic_souls(npc_name);
        g_npc_total_ = static_cast<int>(enemies.size());
        const Enemy* tgt = nullptr;
        double best_d = 0.0;
        for (const auto& e : enemies) {
            double edx = e.x - target.x;
            double edz = e.z - target.z;
            double ed = dist2d(edx, edz);
            if (ed > 60.0 || e.hp <= 0.5f) continue;
            if (!tgt || ed < best_d) { tgt = &e; best_d = ed; }
        }
        if (tgt) {
            const double tdx = tgt->x - pp.x;
            const double tdz = tgt->z - pp.z;
            const double tdist = dist2d(tdx, tdz);
            g_target_dist_ = tdist;
            g_target_hp_ = tgt->hp;
            if (tdist > kAttackRange) {
                navigate(cam, tgt->x, tgt->z, pp.x, pp.y, pp.z, tdist, now);
            } else {
                release_move();
                maybe_gun(tgt, true, now);
                g_clicking_ = click_ok();
            }
        } else {
            // No hay NPC aquí, pasar al siguiente índice
            g_materials_index_ = (g_materials_index_ + 1) % static_cast<int>(npcs.size());
            g_clicking_ = false;
            release_move();
        }
        return;
    }

    // Caminar hacia la posición del NPC de materiales
    navigate(cam, target.x, target.z, pp.x, pp.y, pp.z, d, now);
    g_clicking_ = false;
}

void FarmBot::sea_reset() {
    g_sea_stage_ = 0;
    g_sea_index_ = 0;
    g_sea_jumps_ = 0;
    g_sea_key_step_ = 0;
    g_sea_dash_used_ = false;
    g_sea_t_ = 0;
    g_sea_next_ = 0;
    g_sea_wp_t_ = 0;
    g_sea_prog_t_ = 0;
    g_sea_best_ = 1.0e9;
    g_sea_unstick_until_ = 0;
    g_sea_unstick_mode_ = 0;
    g_sea_unstick_side_ = 1;
    g_sea_unstick_step_ = 0;
    g_sea_seat_ = 0;
    g_sea_boat_model_ = 0;
    g_sea_seat_x_ = 0.0;
    g_sea_seat_y_ = 0.0;
    g_sea_seat_z_ = 0.0;
    // Boat physics: a new boat means a new hull, a new map and new dynamics.
    g_boat_.reset();
    g_obstacles_.reset();
    g_boat_thr_ = 0.0;
    g_boat_steer_ = 0.0;
    g_boat_stuck_t_ = 0;
    g_boat_phase_ = 0;
    g_boat_phase_t_ = 0;
    g_goal_rev_until_ = 0;
    boat_speed = "Speed: -";
    boat_turn = "Turn: -";
    boat_hull = "Hull: -";
    boat_obst = "Obstacles: -";
    boat_cmd = "Cmd: -";
    g_sea_scan_t_ = 0;
    g_sea_boat_wait_t_ = 0;
    g_sea_boat_tries_ = 0;
    g_sea_seat_miss_ = 0;
    g_sea_jump_t_ = 0;
    g_sea_jump_chain_ = 0;
    g_sea_board_tries_ = 0;
    g_sea_water_t_ = 0;
    g_sea_leave_init_ = false;
    g_sea_leave_x_ = 0.0;
    g_sea_leave_z_ = 0.0;
    g_sea_leave_side_ = 0.0;
    g_sea_leave_px_ = 0.0;
    g_sea_leave_pz_ = 0.0;
    g_sea_leave_t_ = 0;
    g_sea_rev_until_ = 0;
    g_sea_leave_bias_ = 0.0;
    g_sea_turn_side_ = 1;
    g_sea_turn_flips_ = 0;
    g_sea_steer_side_ = 0;
    g_sea_sit_lost_t_ = 0;
    g_sea_sit_near_t_ = 0;
    g_sea_seat_px_ = 0.0;
    g_sea_seat_pz_ = 0.0;
    g_sea_seat_move_t_ = 0;
    g_sea_old_seats_.clear();
    g_sea_phase_ = 0;
    g_sea_back_x_ = 0.0;
    g_sea_back_z_ = 0.0;
    g_sea_back_try_ = 0;
    g_sea_back_t_ = 0;
    g_sea_deck_dash_ = 0;
    g_sea_deck_best_ = 1.0e9;
    g_sea_deck_t_ = 0;
    g_sea_strafe_ = 0;
    g_sea_strafe_t_ = 0;
    g_sea_deck_stalls_ = 0;
    g_sm_f_ = 0.0;
    g_sm_r_ = 0.0;
    // Sailing, events and fight.
    g_sea_at_sea_ = false;
    g_sea_shift_on_ = false;
    g_sea_atk_out_ = 0;
    g_sea_off_t_ = 0;
    g_sail_esc_ = 0;
    g_sail_esc_t_ = 0;
    g_sail_stuck_t_ = 0;
    g_sail_esc_n_ = 0;
    g_sail_esc_px_ = 0.0;
    g_sail_esc_pz_ = 0.0;
    g_sail_force_t_ = 0;
    g_sail_force_side_ = 1.0;
    g_sail_side_ = 0;
    g_sail_head_ = 0.0;
    g_sail_head_ok_ = false;
    g_sail_boat_ev_ = 0;
    g_sail_boat_side_ = 1.0;
    g_sail_boat_ev_t_ = 0;
    g_sail_boat_scan_t_ = 0;
    g_sail_boats_.clear();
    g_sea_resp_tries_ = 0;
    g_sea_progress_t_ = 0;
    g_sea_progress_px_ = 0.0;
    g_sea_progress_pz_ = 0.0;
    g_sea_brake_t_ = 0;
    g_sea_dir_x_ = 0.0;
    g_sea_dir_z_ = 0.0;
    g_sea_spawn_x_ = 0.0;
    g_sea_spawn_z_ = 0.0;
    g_sea_spawn_ok_ = false;
    g_sea_leash_ = false;
    g_sea_hold_ = false;
    g_sea_station_ok_ = false;
    g_sea_station_x_ = 0.0;
    g_sea_station_z_ = 0.0;
    g_sea_orbit_a_ = 0.0;
    g_sea_orbit_t_ = 0;
    g_sea_orbit_dir_ = 1.0;
    g_sea_exit_x_ = 0.0;
    g_sea_exit_z_ = 0.0;
    g_sea_exit_ok_ = false;
    g_port_align_ = false;
    g_port_align_done_ = false;
    g_sea_alive_t_ = 0;
    g_sea_alive_miss_ = 0;
    g_sea_beast_ = 0;
    g_sea_beast_hit_ = 0;
    g_sea_beast_x_ = 0.0;
    g_sea_beast_y_ = 0.0;
    g_sea_beast_z_ = 0.0;
    g_sea_beast_hidden_ = false;
    g_sea_event_t_ = 0;
    g_sea_fight_t_ = 0;
    g_sea_fight_step_ = 0;
    g_sea_jump_n_ = 0;
    g_sea_dash_t_ = 0;
    g_sea_atk_step_ = 0;
    g_sea_atk_t_ = 0;
    g_sea_atk_slot_ = kSeaSlotFruit;
    g_sea_beast_kills_ = 0;
    g_sea_seat_check_t_ = 0;
    g_sea_wd_stage_ = -1;
    g_sea_idle_t_ = 0;
    g_sea_idle_px_ = 0.0;
    g_sea_idle_pz_ = 0.0;
}

void FarmBot::sea_next_waypoint(long long now) {
    g_sea_wp_t_ = now;
    g_sea_prog_t_ = now;
    g_sea_best_ = 1.0e9;
    // Every leg starts clean: no pending slide and no stuck counter.
    g_sea_unstick_until_ = 0;
    g_sea_unstick_mode_ = 0;
    g_sea_unstick_side_ = 1;
    g_sea_unstick_step_ = 0;
}

void FarmBot::reset_character() {
    release_move();
    g_clicking_ = false;
    if (g_click_down_) {
        inp.click_up();
        g_click_down_ = false;
    }
    halt_input();
    // J on every reset, as asked (in-game action).
    inp.press("j", 60);
    sleep_ms(250);
    // The reset itself is the Roblox menu: Esc > Reset Character > Enter. J on
    // its own does not respawn the character, so the run used to sit for ever
    // on "waiting respawn".
    inp.tap("esc");
    sleep_ms(350);
    inp.tap("r");
    sleep_ms(350);
    inp.tap("enter");
    sleep_ms(600);
    halt_input();
}

void FarmBot::sea_restart(long long now) {
    // Whole run restarted from the top: keys released, character reset with J
    // and the stage machine back at the beginning.
    release_move();
    halt_input();
    // The fight gear does not survive the restart either.
    if (g_sea_atk_out_) {
        inp.tap(g_sea_atk_out_ == kSeaSlotMelee ? "1" : "2");
        g_sea_atk_out_ = 0;
        g_sea_atk_slot_ = kSeaSlotFruit;
        sleep_ms(120);
    }
    if (g_sea_shift_on_) {
        inp.tap("shift");
        g_sea_shift_on_ = false;
        sleep_ms(120);
    }
    trace("sea restart: J + reset (idle %.0f s)", (now - g_sea_idle_t_) / 1000.0);
    reset_character();
    sea_reset();
    g_sea_stage_ = 1;
    g_sea_t_ = now;
    g_key_str_.clear();
    status = "Sea beasts: resetting character (J)";
}

void FarmBot::hold_keys(bool w, bool s, bool a, bool d) {
    const std::pair<const char*, bool> want[4] = {{"w", w}, {"s", s}, {"a", a}, {"d", d}};
    for (const auto& k : want) {
        if (g_held_[k.first] == k.second) continue;
        inp.set_held(k.first, k.second);
        g_held_[k.first] = k.second;
    }
    std::string k;
    if (g_held_["w"]) k += "W";
    if (g_held_["s"]) k += "S";
    if (g_held_["a"]) k += "A";
    if (g_held_["d"]) k += "D";
    held_keys = k.empty() ? "-" : k;
    if (k != g_key_str_) {
        g_key_str_ = k;
        trace("keys %s (stage %d, held)", k.empty() ? "none" : k.c_str(), g_sea_stage_);
    }
}

void FarmBot::sea_walk(const CamBasis* cam, const Vec3& pp, long long now, double tx, double tz,
                       bool allow_dash) {
    const double dist = dist2d(tx - pp.x, tz - pp.z);
    if (dist <= kSeaArrive) {
        release_move();
        g_sea_unstick_mode_ = 0;
        g_sea_unstick_until_ = 0;
        g_sea_unstick_step_ = 0;
        return;
    }
    // A rock or a wall on the straight line to the waypoint used to leave the
    // character standing still and jumping every couple of seconds, because a
    // jump was the only reaction. Now it slides around the obstacle and, when
    // that does not help either, backs off before trying again.
    if (dist < g_sea_best_ - 0.4) {
        g_sea_best_ = dist;
        g_sea_prog_t_ = now;
        g_sea_unstick_step_ = 0;
    } else if (now - g_sea_prog_t_ >= kSeaStallMs) {
        g_sea_prog_t_ = now;
        ++g_sea_unstick_step_;
        if (g_sea_unstick_step_ % 3 == 0) {
            // Back off only a little, just enough to leave the obstacle.
            g_sea_unstick_mode_ = 2;
            g_sea_unstick_until_ = now + 350;
        } else {
            g_sea_unstick_mode_ = 1;
            g_sea_unstick_side_ = -g_sea_unstick_side_;
            g_sea_unstick_until_ = now + 900;
        }
    }

    double ux = tx - pp.x;
    double uz = tz - pp.z;
    const double len = dist2d(ux, uz);
    if (len < 0.001) {
        release_move();
        return;
    }
    ux /= len;
    uz /= len;

    if (now < g_sea_unstick_until_) {
        if (g_sea_unstick_mode_ == 2) {
            // Reverse mirrors the forward turn: if forward was W+A, backing
            // off is S+D. That way it comes off the obstacle sideways instead
            // of walking straight back to where it came from.
            status = "Sea beasts: backing off an obstacle";
            double back_r = 0.0;
            if (cam) back_r = -(ux * cam->rx + uz * cam->rz);
            apply_move(-0.75, back_r);
            return;
        }
        // Walk at an angle: sliding past the obstacle gets it moving again,
        // pushing straight into it never did.
        status = "Sea beasts: going around an obstacle";
        const double a = static_cast<double>(g_sea_unstick_side_) * 45.0 * kSeaPi / 180.0;
        const double ca = std::cos(a);
        const double sa = std::sin(a);
        const double sx = ux * ca - uz * sa;
        const double sz = ux * sa + uz * ca;
        ux = sx;
        uz = sz;
    }
    // Aim a short way ahead in the chosen direction (identical to the waypoint
    // direction while not unsticking).
    move_toward(cam, pp.x + ux * 12.0, pp.z + uz * 12.0, pp.x, pp.y, pp.z, 12.0);
    // The single dash of the whole routine: only the climb leg asks for it.
    if (allow_dash && !g_sea_dash_used_ && now - g_sea_t_ >= 350) {
        inp.tap("q");
        g_sea_dash_used_ = true;
    }
}

void FarmBot::sea_keys_tick(long long now) {
    if (now < g_sea_next_) return;
    const int step = g_sea_key_step_;
    if (step == 0) {
        inp.press_key(cfg.navigation_key);
        g_sea_next_ = now + 900;
    } else if (step <= 18) {
        // 18 veces S con 400ms entre cada una
        inp.tap("s");
        g_sea_next_ = now + 400;
    } else if (step <= 25) {
        // 7 veces W con 200ms entre cada una (pasos 19-25)
        inp.tap("w");
        g_sea_next_ = now + 200;
    } else if (step == 26) {
        inp.tap("s");
        g_sea_next_ = now + 300;
    } else if (step == 27) {
        inp.tap("w");
        g_sea_next_ = now + 300;
    } else if (step == 28) {
        // W por cada barco activado: Lantern + Sleigh (300ms entre cada W)
        const int presses = (cfg.owned_lantern ? 1 : 0) + (cfg.owned_sleigh ? 1 : 0);
        for (int i = 0; i < presses; ++i) {
            inp.tap("w");
            if (i + 1 < presses) sleep_ms(300);
        }
        g_sea_next_ = now + 300 * presses;
    } else if (step == 29) {
        inp.tap("enter");
        g_sea_next_ = now + 900;
    } else if (step == 30) {
        inp.press_key(cfg.navigation_key);
        g_sea_next_ = now + 500;
    } else if (step == 31) {
        inp.press_key(cfg.navigation_key);
        g_sea_next_ = now + 500;
    } else if (step == 32) {
        inp.tap("enter");
        g_sea_next_ = now + 900;
    } else if (step == 33) {
        inp.press_key(cfg.navigation_key);
        g_sea_next_ = now + 500;
    }
    ++g_sea_key_step_;
    if (g_sea_key_step_ > 33) g_sea_stage_ = 9;
}

void FarmBot::sea_scan_boat(const Vec3& pp) {
    g_sea_seat_ = 0;
    // Any Seat / VehicleSeat near the player: the boat is driven from one, so
    // no model name is hardcoded (boat names change between boats).
    const auto seats = game.boat_seats(pp.x, pp.z, kSeaBoatRadius);
    if (seats.empty()) {
        boat_name = "No boat detected";
        boat_seat = "-";
        boat_coords = "-";
        boat_dist = "-";
        return;
    }
    // Nearest seat that is new, and if every seat already existed, the nearest
    // one: picking "the first new seat" could pick a boat on the other side of
    // the port whenever the scan happened to return it first.
    const BoatSeat* pick = nullptr;
    for (const BoatSeat& s : seats) {
        const bool old = std::find(g_sea_old_seats_.begin(), g_sea_old_seats_.end(), s.seat) !=
                         g_sea_old_seats_.end();
        if (!old && (!pick || s.dist < pick->dist)) pick = &s;
    }
    if (!pick) pick = &seats.front();
    const BoatSeat& b = *pick;
    g_sea_seat_ = b.seat;
    g_sea_boat_model_ = b.model;
    g_sea_seat_x_ = b.x;
    g_sea_seat_y_ = b.y;
    g_sea_seat_z_ = b.z;
    boat_name = b.model_name.empty() ? std::string("Boat") : b.model_name;
    boat_seat = b.seat_name.empty() ? b.seat_class : b.seat_name + " (" + b.seat_class + ")";
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", b.x, b.y, b.z);
    boat_coords = buffer;
    std::snprintf(buffer, sizeof(buffer), "%.0f studs", b.dist);
    boat_dist = buffer;
}

void FarmBot::scan_boat_now() {
    if (running_) return;
    if (!game.m.attach()) {
        boat_name = "Roblox not found";
        boat_seat = "-";
        boat_coords = "-";
        boat_dist = "-";
        boat_seated = false;
        return;
    }
    if (!game.attached()) game.resolve();
    const auto pp = game.player_pos();
    if (!game.attached() || !pp) {
        boat_name = "Open a Roblox game first";
        boat_seat = "-";
        boat_coords = "-";
        boat_dist = "-";
        boat_seated = false;
        return;
    }
    sea_scan_boat(*pp);
    boat_seated = game.seated();
    boat_jumps = 0;
}

bool FarmBot::boat_check(const Vec3& pp, long long now) {
    if (!g_sea_seat_) return false;
    if (now - g_sea_alive_t_ < kSeaAliveMs) return false;
    g_sea_alive_t_ = now;
    // The handle alone says nothing: a destroyed boat keeps answering with the
    // numbers it had. The seat has to be found again in the live Workspace,
    // exactly like the scan that found it the first time.
    bool alive = false;
    for (const BoatSeat& s : game.boat_seats(pp.x, pp.z, kSeaAliveRadius)) {
        if (s.seat == g_sea_seat_) {
            alive = true;
            break;
        }
    }
    if (alive) {
        g_sea_alive_miss_ = 0;
        return false;
    }
    // Two misses in a row: a single one can be a scan that did not reach the
    // boat, two of them mean the boat is really gone and the run has to start
    // over (buying a new one) instead of walking to a boat that is not there.
    if (++g_sea_alive_miss_ < 2) return false;
    g_sea_alive_miss_ = 0;
    trace("sea: the boat is gone (seat no longer in the Workspace) - restart");
    sea_restart(now);
    return true;
}

void FarmBot::sea_board_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    // A boat that sank leaves its seat handle behind: nothing moves any more and
    // the character would keep walking to (and jumping at) a boat that is not
    // there. The run is restarted instead, so a new boat is bought.
    if (boat_check(pp, now)) return;
    // Sitting can be confirmed by the SeatWeld or, when that read fails, by the
    // character's XZ being pinned inside the seat part: a seated body keeps a
    // horizontal offset of a few tenths of a stud, which a standing character
    // cannot do (it stands beside a part, not inside it). The plain 3D distance
    // is unusable: a seated body sits about 4 studs above the seat origin, so
    // the old 2.5-stud rule never fired, the walking code kept steering with S
    // and D while the character was already in the seat (which reverses the
    // boat), and stage 12 was only ever reached when the SeatWeld read happened
    // to succeed.
    const double sdx = g_sea_seat_x_ - pp.x;
    const double sdy = g_sea_seat_y_ - pp.y;
    const double sdz = g_sea_seat_z_ - pp.z;
    const double dhoriz2 = sdx * sdx + sdz * sdz;
    const double dseat2 = dhoriz2 + sdy * sdy;
    // 1.1 studs of horizontal offset is already too much for a seated body but
    // still not proof of standing (a char may step over the seat), hence the
    // short persistence below.
    if (dhoriz2 <= 1.21) {
        if (!g_sea_sit_near_t_) g_sea_sit_near_t_ = now;
    } else {
        g_sea_sit_near_t_ = 0;
    }
    // A seat that travels on its own means somebody is driving the boat, i.e.
    // the character is in the seat even if no distance test says so.
    bool seat_driven = false;
    if (g_sea_seat_) {
        if (!g_sea_seat_move_t_) {
            g_sea_seat_px_ = g_sea_seat_x_;
            g_sea_seat_pz_ = g_sea_seat_z_;
            g_sea_seat_move_t_ = now;
        } else if (now - g_sea_seat_move_t_ >= 400) {
            seat_driven =
                dist2d(g_sea_seat_x_ - g_sea_seat_px_, g_sea_seat_z_ - g_sea_seat_pz_) >= 1.5;
            g_sea_seat_px_ = g_sea_seat_x_;
            g_sea_seat_pz_ = g_sea_seat_z_;
            g_sea_seat_move_t_ = now;
        }
    } else {
        g_sea_seat_move_t_ = 0;
    }
    const bool on_seat =
        g_sea_seat_ && ((dhoriz2 <= 1.21 && g_sea_sit_near_t_ && now - g_sea_sit_near_t_ >= 300) ||
                        dseat2 <= 6.25 || seat_driven);
    if (boat_seated || on_seat) {
        release_move();
        // Keep the seat handle: its LookVector is the boat heading while driving.
        g_sea_jump_chain_ = 0;
        g_sea_back_t_ = 0;
        boat_jumps = 0;
        g_sea_leave_init_ = false;
        g_sea_rev_until_ = 0;
        g_sea_leave_bias_ = 0.0;
        g_sea_turn_side_ = 1;
        g_sea_turn_flips_ = 0;
        g_sea_steer_side_ = 0;
        g_sea_sit_lost_t_ = 0;
        // New boat: the hull, the learned dynamics and the wall watchdog must
        // be measured again from scratch.
        g_boat_.reset();
        g_boat_thr_ = 0.0;
        g_boat_steer_ = 0.0;
        g_boat_stuck_t_ = 0;
        g_boat_phase_ = 0;
        g_boat_phase_t_ = 0;
        g_goal_rev_until_ = 0;
        // Already out at sea (came back from a fight or from the water): the
        // port exit is behind, so it sails straight on instead of driving to
        // the exit line again.
        g_sea_stage_ = g_sea_at_sea_ ? 14 : 12;
        g_sea_t_ = now;
        g_sea_off_t_ = 0;
        trace("board: seated, stage %d (at sea %d)", g_sea_stage_, g_sea_at_sea_ ? 1 : 0);
        status = "Sea beasts: on the boat";
        return;
    }
    // Collect the port walls while still walking to the seat: by the time the
    // boat is driven the map is already complete.
    g_obstacles_.maybe_restart(pp.x, pp.z, pp.y);
    if (!g_obstacles_.scanned()) {
        g_obstacles_.step(game, game.character(), g_sea_boat_model_, 160);
    }
    if (g_sea_seat_) {
        const auto pos = game.part_pos(g_sea_seat_);
        if (pos) {
            g_sea_seat_miss_ = 0;
            // The boat can still drift, so refresh the seat each tick.
            g_sea_seat_x_ = pos->x;
            g_sea_seat_y_ = pos->y;
            g_sea_seat_z_ = pos->z;
        } else if (++g_sea_seat_miss_ >= 3) {
            // Three bad reads in a row: the handle is gone, scan again instead
            // of freezing on "looking for boat" after a single miss.
            g_sea_seat_miss_ = 0;
            g_sea_seat_ = 0;
        }
    }
    if (!g_sea_seat_) {
        release_move();
        status = "Sea beasts: looking for boat";
        if (now - g_sea_scan_t_ >= kSeaScanMs) {
            g_sea_scan_t_ = now;
            sea_scan_boat(pp);
            if (g_sea_seat_) {
                g_sea_phase_ = 0;
                g_sea_back_x_ = 0.0;
                g_sea_back_z_ = 0.0;
                g_sea_back_try_ = 0;
                g_sea_deck_dash_ = 0;
                g_sea_deck_best_ = 1.0e9;
                g_sea_deck_t_ = now;
                g_sea_strafe_ = 0;
                g_sea_deck_stalls_ = 0;
                g_sea_t_ = now;
                g_sea_jump_t_ = now;
                g_sea_jump_chain_ = 0;
                g_sea_board_tries_ = 0;
                g_sea_water_t_ = 0;
                g_sea_sit_near_t_ = 0;
                g_sea_seat_move_t_ = 0;
            }
        }
        return;
    }

    const double dx = g_sea_seat_x_ - pp.x;
    const double dz = g_sea_seat_z_ - pp.z;
    const double dy = g_sea_seat_y_ - pp.y;
    const double d = std::sqrt(dx * dx + dz * dz);
    const double d3 = std::sqrt(dx * dx + dy * dy + dz * dz);
    boat_jumps = g_sea_jump_chain_;
    if (now - g_trace_t_ >= 500) {
        g_trace_t_ = now;
        trace("board pp %.1f/%.1f seat %.1f/%.1f dhoriz %.2f dseat %.2f seated %d phase %d",
              pp.x, pp.z, g_sea_seat_x_, g_sea_seat_z_, d, d3, boat_seated ? 1 : 0,
              g_sea_phase_);
    }

    // The seat faces the bow of the boat, so its LookVector tells front from
    // back: the stern is 50 studs behind the seat along -LookVector.
    const auto look = game.part_look(g_sea_seat_);
    if (look) {
        const double ll = std::sqrt(look->x * look->x + look->z * look->z);
        if (ll > 0.001) {
            const double bx = -look->x / ll;
            const double bz = -look->z / ll;
            const double a =
                static_cast<double>(kSeaBackDirs[g_sea_back_try_]) * kSeaPi / 180.0;
            const double ca = std::cos(a);
            const double sa = std::sin(a);
            g_sea_back_x_ = g_sea_seat_x_ + (bx * ca - bz * sa) * kSeaBackDist;
            g_sea_back_z_ = g_sea_seat_z_ + (bx * sa + bz * ca) * kSeaBackDist;
        }
    } else if (g_sea_back_x_ == 0.0 && g_sea_back_z_ == 0.0) {
        // Rotation unreadable: use the player's side as the back.
        const double ll = std::sqrt(dx * dx + dz * dz);
        if (ll > 0.001) {
            g_sea_back_x_ = g_sea_seat_x_ - dx / ll * kSeaBackDist;
            g_sea_back_z_ = g_sea_seat_z_ - dz / ll * kSeaBackDist;
        }
    }

    char buffer[128];

    // Keep going to the seat until the game reports the character seated: the
    // walk keeps closing the distance while E is asked every 500 ms.
    if (d3 <= 6.0) {
        std::snprintf(buffer, sizeof(buffer), "Sea beasts: seat %.1f st dy %.1f", d3, dy);
        status = buffer;
        g_sea_back_t_ = 0;  // at the seat: the stern clock is over

        // In the water next to the hull the seat can never be walked to: hop
        // up toward the deck (still inside the 11 jump limit) and, if that
        // fails, retry from the stern instead of pushing the hull forever.
        if (pp.y < g_sea_seat_y_ - 2.0) {
            if (!g_sea_water_t_) g_sea_water_t_ = now;
            if (now - g_sea_jump_t_ >= 700 && g_sea_jump_chain_ < kSeaJumpChain) {
                g_sea_jump_t_ = now;
                inp.tap("space", 80);
                ++g_sea_jump_chain_;
            }
            if (cam && d > 0.001) {
                const double f = dx / d * cam->fx + dz / d * cam->fz;
                const double r = dx / d * cam->rx + dz / d * cam->rz;
                g_sm_f_ = g_sm_f_ * 0.5 + f * 0.5;
                g_sm_r_ = g_sm_r_ * 0.5 + r * 0.5;
                apply_move(g_sm_f_, g_sm_r_);
            }
            if (now - g_sea_t_ >= 500) {
                g_sea_t_ = now;
                inp.tap("e", 90);
            }
            if (now - g_sea_water_t_ >= 6000) {
                g_sea_water_t_ = 0;
                g_sea_phase_ = 0;
                g_sea_back_try_ = (g_sea_back_try_ + 1) % kSeaBackDirCount;
                g_sea_jump_chain_ = 0;
                g_sea_deck_dash_ = 0;
                g_sea_deck_best_ = 1.0e9;
                g_sea_deck_t_ = now;
            }
            return;
        }
        g_sea_water_t_ = 0;

        // On deck: keep walking into the seat. If it stops getting closer,
        // slide in at an angle instead of pushing against the same spot.
        if (d3 < g_sea_deck_best_ - 0.4) {
            g_sea_deck_best_ = d3;
            g_sea_deck_t_ = now;
        } else if (now - g_sea_deck_t_ >= 4000) {
            g_sea_deck_t_ = now;
            g_sea_deck_best_ = d3;
            g_sea_strafe_ = g_sea_strafe_ <= 0 ? 1 : -1;
            g_sea_strafe_t_ = now;
        }
        if (cam && d > 0.001) {
            double ux = dx / d;
            double uz = dz / d;
            if (g_sea_strafe_ != 0) {
                if (now - g_sea_strafe_t_ >= 700) {
                    g_sea_strafe_ = 0;
                } else {
                    const double side = static_cast<double>(g_sea_strafe_);
                    const double sx2 = ux - uz * side * 0.9;
                    const double sz2 = uz + ux * side * 0.9;
                    ux = sx2;
                    uz = sz2;
                }
            }
            const double um = std::sqrt(ux * ux + uz * uz);
            if (um > 0.001) {
                ux /= um;
                uz /= um;
                const double f = ux * cam->fx + uz * cam->fz;
                const double r = ux * cam->rx + uz * cam->rz;
                g_sm_f_ = g_sm_f_ * 0.5 + f * 0.5;
                g_sm_r_ = g_sm_r_ * 0.5 + r * 0.5;
                apply_move(g_sm_f_, g_sm_r_);
            }
        }
        if (now - g_sea_t_ >= 500) {
            g_sea_t_ = now;
            // The 7 jumps are over: no more jumps, just keep asking the seat.
            inp.tap("e", 90);
            if (g_sea_board_tries_ < 3) ++g_sea_board_tries_;
        }
        return;
    }

    // Already on the deck (or dropped on it): only walk from here.
    const bool on_deck = pp.y >= g_sea_seat_y_ - 1.5 && pp.y <= g_sea_seat_y_ + 4.0;
    if (g_sea_phase_ == 0 && on_deck && d3 <= 16.0) {
        g_sea_phase_ = 3;
        g_sea_back_t_ = 0;  // already on board: no stern run needed
        g_sea_deck_best_ = 1.0e9;
        g_sea_deck_t_ = now;
        g_sea_strafe_ = 0;
        g_sea_deck_stalls_ = 0;
    }

    switch (g_sea_phase_) {
        case 0: {
            // Walk to the back of the boat (60 studs behind the seat).
            const double bs = dist2d(g_sea_back_x_ - pp.x, g_sea_back_z_ - pp.z);
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: to the back of the boat (%.0f studs)",
                          bs);
            status = buffer;
            if (bs <= 3.0) {
                g_sea_phase_ = 1;
                g_sea_back_t_ = 0;  // stern reached: the clock starts over
                g_sea_jump_t_ = now;
                g_sea_jump_chain_ = 0;
                g_sea_deck_dash_ = 0;
                release_move();
                return;
            }
            if (g_sea_back_x_ == 0.0 && g_sea_back_z_ == 0.0) return;
            // Over a minute walking to the stern without getting there: the
            // boat cannot be boarded from where it is, so the run is reset and
            // started over instead of circling it forever. The clock only runs
            // next to the boat: swimming back from a beast is not a failure.
            if (d <= kSeaBackArmDist) {
                if (!g_sea_back_t_) g_sea_back_t_ = now;
                if (now - g_sea_back_t_ >= kSeaBackGiveUpMs) {
                    trace("board: %.0f s trying to reach the back of the boat (%.0f studs "
                          "left) - restart",
                          static_cast<double>(now - g_sea_back_t_) / 1000.0, bs);
                    sea_restart(now);
                    return;
                }
            } else {
                g_sea_back_t_ = 0;
            }
            if (bs < g_sea_deck_best_ - 0.7) {
                g_sea_deck_best_ = bs;
                g_sea_deck_t_ = now;
            } else if (now - g_sea_deck_t_ >= 1800) {
                // Blocked on the way to the stern: try a small angle around it.
                g_sea_back_try_ = (g_sea_back_try_ + 1) % kSeaBackDirCount;
                g_sea_deck_best_ = 1.0e9;
                g_sea_deck_t_ = now;
            }
            move_toward(cam, g_sea_back_x_, g_sea_back_z_, pp.x, pp.y, pp.z, bs);
            return;
        }
        case 1: {
            // Ten jumps in the air at the back of the boat.
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: jumping at the back %d/%d",
                          g_sea_jump_chain_, kSeaBoardJumps);
            status = buffer;
            release_move();
            if (now - g_sea_jump_t_ >= 330) {
                inp.tap("space", 80);
                ++g_sea_jump_chain_;
                g_sea_jump_t_ = now;
            }
            if (g_sea_jump_chain_ >= kSeaBoardJumps) {
                g_sea_phase_ = 2;
                g_sea_deck_dash_ = 0;
                g_sea_t_ = now;
            }
            return;
        }
        case 2: {
            // One dash toward the seat, then keep walking in that direction.
            status = "Sea beasts: dashing to the seat";
            if (g_sea_deck_dash_ == 0) {
                move_toward(cam, g_sea_seat_x_, g_sea_seat_z_, pp.x, pp.y, pp.z, d);
                if (now - g_sea_t_ < 250) return;  // turn to the seat first
                inp.tap("q");
                g_sea_deck_dash_ = 1;
                g_sea_t_ = now;
                return;
            }
            move_toward(cam, g_sea_seat_x_, g_sea_seat_z_, pp.x, pp.y, pp.z, d);
            if (now - g_sea_t_ < 900) return;
            g_sea_phase_ = 3;
            g_sea_water_t_ = 0;
            g_sea_deck_best_ = 1.0e9;
            g_sea_deck_t_ = now;
            g_sea_strafe_ = 0;
            g_sea_deck_stalls_ = 0;
            return;
        }
        default: {
            // Walk the rest of the way to the seat. When a cabin wall or the
            // steps block the straight line, slide around instead of pushing.
            if (pp.y < g_sea_seat_y_ - 6.0) {
                // In the water the seat cannot be reached by walking; after a
                // while retry the stern run instead of pushing forever.
                if (!g_sea_water_t_) g_sea_water_t_ = now;
                if (now - g_sea_water_t_ >= 15000) {
                    g_sea_phase_ = 0;
                    g_sea_water_t_ = 0;
                    g_sea_back_try_ = 0;
                    g_sea_jump_chain_ = 0;
                    g_sea_deck_dash_ = 0;
                    g_sea_deck_best_ = 1.0e9;
                    g_sea_deck_t_ = now;
                    return;
                }
            } else {
                g_sea_water_t_ = 0;
            }
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: walking to the seat (%.0f studs)",
                          d3);
            status = buffer;
            if (d < g_sea_deck_best_ - 0.7) {
                g_sea_deck_best_ = d;
                g_sea_deck_t_ = now;
                g_sea_deck_stalls_ = 0;
            } else if (now - g_sea_deck_t_ >= 1400) {
                ++g_sea_deck_stalls_;
                g_sea_strafe_ = g_sea_strafe_ <= 0 ? 1 : -1;
                g_sea_strafe_t_ = now;
                g_sea_deck_best_ = 1.0e9;
                g_sea_deck_t_ = now;
            }
            double ux = d > 0.001 ? dx / d : 1.0;
            double uz = d > 0.001 ? dz / d : 0.0;
            if (g_sea_strafe_ != 0) {
                if (now - g_sea_strafe_t_ >= 700) {
                    g_sea_strafe_ = 0;
                } else {
                    const double side = static_cast<double>(g_sea_strafe_);
                    const double sx2 = ux - uz * side * 0.9;
                    const double sz2 = uz + ux * side * 0.9;
                    ux = sx2;
                    uz = sz2;
                }
            }
            const double um = std::sqrt(ux * ux + uz * uz);
            if (um > 0.001) {
                ux /= um;
                uz /= um;
                const double f = ux * cam->fx + uz * cam->fz;
                const double r = ux * cam->rx + uz * cam->rz;
                g_sm_f_ = g_sm_f_ * 0.5 + f * 0.5;
                g_sm_r_ = g_sm_r_ * 0.5 + r * 0.5;
                apply_move(g_sm_f_, g_sm_r_);
            }
            // No jumps here: the 5 boarding jumps are done, it only walks.
            return;
        }
    }
}

void FarmBot::sea_leave_tick(const Vec3& pp, long long now) {
    // Keep the seat coords fresh: the boat can drift or drive.
    if (g_sea_seat_) {
        const auto sp = game.part_pos(g_sea_seat_);
        if (sp) {
            g_sea_seat_x_ = sp->x;
            g_sea_seat_y_ = sp->y;
            g_sea_seat_z_ = sp->z;
        }
    }
    const double sdx = g_sea_seat_x_ - pp.x;
    const double sdy = g_sea_seat_y_ - pp.y;
    const double sdz = g_sea_seat_z_ - pp.z;
    const double dseat = std::sqrt(sdx * sdx + sdy * sdy + sdz * sdz);
    // Seated = the game reports it, or the character is sitting right over the
    // seat part (a few studs of offset is normal: a seated body sits above the
    // part centre). Anything else means it left the boat. Judging this on a
    // short 3D distance dropped the bot out of driving a few seconds after the
    // start and sent it walking around the deck, which is where the long S/D
    // presses came from.
    const double dhoriz = std::sqrt(sdx * sdx + sdz * sdz);
    const bool on_boat = boat_seated || (dhoriz <= 4.5 && dseat <= 8.0);
    if (!on_boat) {
        if (!g_sea_sit_lost_t_) g_sea_sit_lost_t_ = now;
        if (now - g_sea_sit_lost_t_ >= 4000) {
            release_move();
            g_sea_phase_ = 3;
            g_sea_stage_ = 11;
            g_sea_deck_best_ = 1.0e9;
            g_sea_deck_t_ = now;
            g_sea_strafe_ = 0;
            g_sea_leave_init_ = false;
            g_sea_sit_lost_t_ = 0;
            return;
        }
    } else {
        g_sea_sit_lost_t_ = 0;
    }
    // A passenger seat welds the character too but drives nothing: jump off and
    // walk back to the driver seat instead of pushing the keys for ever.
    if (sea_wrong_seat(pp, now)) return;

    const double abx = kPortBx - kPortAx;
    const double abz = kPortBz - kPortAz;
    const double ablen2 = abx * abx + abz * abz;
    const auto seg_t = [&](double px, double pz) {
        double t = ((px - kPortAx) * abx + (pz - kPortAz) * abz) / ablen2;
        if (t < 0.0) t = 0.0;
        if (t > 1.0) t = 1.0;
        return t;
    };
    const auto seg_dist = [&](double px, double pz) {
        const double t = seg_t(px, pz);
        const double dx = px - (kPortAx + abx * t);
        const double dz = pz - (kPortAz + abz * t);
        return std::sqrt(dx * dx + dz * dz);
    };
    const auto side_of = [&](double px, double pz) {
        return abx * (pz - kPortAz) - abz * (px - kPortAx);
    };
    // Everything about the port line is measured on the hull, not on the
    // character: while seated the character's root is welded to the seat and
    // its read can lag behind the boat, which kept the line test from firing.
    const double hull_x = g_sea_seat_ ? g_sea_seat_x_ : pp.x;
    const double hull_z = g_sea_seat_ ? g_sea_seat_z_ : pp.z;
    // The boat can sink while it is still leaving the port.
    if (boat_check(pp, now)) return;

    if (!g_sea_leave_init_) {
        g_sea_leave_init_ = true;
        // Heading the boat spawned with: nothing has driven it yet, so the bow
        // here is still the spawn rotation, and that is the line the boat is
        // put back on after getting unstuck and after every dodge.
        if (!g_sea_spawn_ok_) {
            if (const auto look = game.part_look(g_sea_seat_)) {
                const double ll = std::sqrt(look->x * look->x + look->z * look->z);
                if (ll > 0.001) {
                    g_sea_spawn_x_ = look->x / ll;
                    g_sea_spawn_z_ = look->z / ll;
                    g_sea_spawn_ok_ = true;
                    trace("sail: spawn heading %.2f/%.2f", g_sea_spawn_x_, g_sea_spawn_z_);
                }
            }
        }
        // Aim at the closest point of the exit line and a little past it, so
        // the boat is carried all the way until it touches the line.
        const double t0 = seg_t(hull_x, hull_z);
        const double cx = kPortAx + abx * t0;
        const double cz = kPortAz + abz * t0;
        double ux = cx - hull_x;
        double uz = cz - hull_z;
        double ul = std::sqrt(ux * ux + uz * uz);
        if (ul < 0.5) {
            // Already on the line: cross it the short way.
            ux = -abz;
            uz = abx;
            ul = std::sqrt(ux * ux + uz * uz);
        }
        if (ul < 0.001) {
            ux = 1.0;
            uz = 0.0;
            ul = 1.0;
        }
        g_sea_leave_x_ = cx + ux / ul * kPortOutDist;
        g_sea_leave_z_ = cz + uz / ul * kPortOutDist;
        g_sea_leave_side_ = side_of(hull_x, hull_z);
        // Progress is measured on the seat part: it moves with the hull and is
        // read fresh every tick, unlike the character while it is welded.
        g_sea_leave_px_ = g_sea_seat_x_;
        g_sea_leave_pz_ = g_sea_seat_z_;
        g_sea_leave_t_ = now;
        g_sea_rev_until_ = 0;
        // Fresh manoeuvre: hold W+A from the first tick.
        g_boat_phase_ = 0;
        g_boat_phase_t_ = now;
        g_boat_stuck_t_ = 0;
        g_goal_rev_until_ = 0;
        g_sea_leave_bias_ = 0.0;
        g_sea_turn_side_ = 1;
        g_sea_turn_flips_ = 0;
        g_sea_steer_side_ = 0;
    }

    char buffer[160];
    const double segd = seg_dist(hull_x, hull_z);

    // Touched or crossed the line: the port is behind, stop for new steps. This
    // is checked on every tick, so a boat that is already out during the W+A
    // hold stops there instead of finishing the whole manoeuvre.
    const double side = side_of(hull_x, hull_z);
    bool crossed = false;
    if (side * g_sea_leave_side_ < 0.0) {
        const double t = ((hull_x - kPortAx) * abx + (hull_z - kPortAz) * abz) / ablen2;
        crossed = t > -0.2 && t < 1.2;
    }
    const bool at_target = dist2d(hull_x - g_sea_leave_x_, hull_z - g_sea_leave_z_) <= 12.0;
    if (segd <= kPortTouchDist || crossed || at_target) {
        if (g_boat_phase_ < 4) {
            trace("drive: port line reached after %.1f s (phase %d) - next step",
                  static_cast<double>(now - g_boat_phase_t_) / 1000.0, g_boat_phase_);
        }
        release_move();
        // The port is behind: keep the point here. While the hull stays close
        // to it a stuck boat may only come out with W+D.
        g_sea_exit_x_ = hull_x;
        g_sea_exit_z_ = hull_z;
        g_sea_exit_ok_ = true;
        g_sea_stage_ = 13;
        g_sea_t_ = now;
        status = "Sea beasts: reached the port line - waiting for new steps";
        return;
    }

    double tx = g_sea_leave_x_ - hull_x;
    double tz = g_sea_leave_z_ - hull_z;
    const double tl = std::sqrt(tx * tx + tz * tz);
    if (tl > 0.001) {
        tx /= tl;
        tz /= tl;
    }

    // ---- boat physics (readings only) -------------------------------------
    // The seat LookVector is the bow of the hull. The hull, the dynamics and the
    // obstacle map are still measured so the Boat card keeps reporting them.
    double hx = 0.0;
    double hz = 0.0;
    bool have_look = false;
    const auto look = game.part_look(g_sea_seat_);
    if (look) {
        const double hl = std::sqrt(look->x * look->x + look->z * look->z);
        if (hl > 0.001) {
            have_look = true;
            hx = look->x / hl;
            hz = look->z / hl;
        }
    }
    boat_update(pp, now, have_look, hx, hz);

    // Where the exit line is from here and how far the boat is turned away
    // from it (+ = line on the left, - = line on the right). The bow is used
    // because that is what the wheel turns; the travel direction is only the
    // fallback when the bow cannot be read.
    const double want_line = std::atan2(g_sea_leave_x_ - hull_x, g_sea_leave_z_ - hull_z);
    bool have_aim = false;
    double aim_err = 0.0;
    if (have_look) {
        aim_err = want_line - std::atan2(hx, hz);
        have_aim = true;
    } else {
        const BoatDynamics& d0 = g_boat_.dyn();
        if (d0.valid && d0.speed >= 3.0) {
            aim_err = want_line - std::atan2(d0.vx, d0.vz);
            have_aim = true;
        }
    }
    if (have_aim) {
        while (aim_err > kSeaPi) aim_err -= 2.0 * kSeaPi;
        while (aim_err < -kSeaPi) aim_err += 2.0 * kSeaPi;
    }
    // A is only needed while the line is still on the left. Ahead, or on the
    // right within the D limit, the boat already reaches it straight or with
    // D, so the timed W+A pattern is pointless.
    const bool no_a_needed = have_aim && aim_err <= 0.22 && aim_err > -kPortDMaxErr;

    // Bow against the rotation the boat spawned with. It is the rotation the
    // boat is left on once W+A is dropped: pressing W alone there (the bow
    // turned left by the A hold) drove the hull into the wall, so the wheel
    // goes right until the bow is back on that rotation.
    bool have_spawn_err = false;
    double spawn_err = 0.0;
    if (g_sea_spawn_ok_ && have_look) {
        spawn_err = std::atan2(g_sea_spawn_x_, g_sea_spawn_z_) - std::atan2(hx, hz);
        while (spawn_err > kSeaPi) spawn_err -= 2.0 * kSeaPi;
        while (spawn_err < -kSeaPi) spawn_err += 2.0 * kSeaPi;
        have_spawn_err = true;
    }
    if (!g_port_align_ && !g_port_align_done_ && have_spawn_err && spawn_err < -0.30 &&
        std::fabs(aim_err) < 0.35) {
        // Level with the line and the bow still turned left of the spawn
        // rotation: come right onto it with W+D before driving to the line.
        g_port_align_ = true;
        trace("drive: W+D back onto the spawn rotation (bow %.2f rad off it)", spawn_err);
    } else if (g_port_align_ && (!have_spawn_err || spawn_err > -0.10)) {
        g_port_align_ = false;
        g_port_align_done_ = true;
    }

    // ---- port exit manoeuvre ---------------------------------------------
    // Timed pattern, only for a boat that still has to be swung out with A:
    //   phase 0: W+A for 5000 ms, starting on the very first driving tick
    //   phase 1: nothing for 1000 ms
    //   phase 2: S for 500 ms
    //   phase 3: nothing for 1000 ms
    //   phase 4: W to the exit line, wheel on the side the line is on
    // As soon as the line is ahead or on the right, phase 0 drops the rest of
    // the pattern (hold, pauses, reverse) and goes straight to phase 4.
    double thr = 0.0;
    double steer = 0.0;
    const char* phase_txt = "W+A to the port line";
    // Already placed: the rest of the timed pattern (hold, pauses, reverse) is
    // dropped at once and the drive goes straight at the line.
    if (no_a_needed && (g_boat_phase_ == 0 || g_boat_phase_ == 1 || g_boat_phase_ == 3)) {
        g_boat_phase_ = 4;
        g_boat_phase_t_ = now;
        g_goal_px_ = pp.x;
        g_goal_pz_ = pp.z;
        g_goal_stuck_t_ = now;
        g_goal_rev_until_ = 0;
        trace("drive: no A needed (err %.2f) - straight to the line", aim_err);
    }
    switch (g_boat_phase_) {
        case 0:
            thr = 1.0;
            steer = -1.0; // W + A
            phase_txt = "W+A (5 s)";
            if (now - g_boat_phase_t_ >= kPortHoldMs) {
                g_boat_phase_ = 1;
                g_boat_phase_t_ = now;
                thr = 0.0;
                steer = 0.0;
                phase_txt = "wait (1 s)";
            }
            break;
        case 1:
            phase_txt = "wait (1 s)";
            if (now - g_boat_phase_t_ >= kPortPauseMs) {
                g_boat_phase_ = 2;
                g_boat_phase_t_ = now;
            }
            break;
        case 2:
            thr = -1.0; // S alone, no wheel
            phase_txt = "S (0.5 s)";
            if (now - g_boat_phase_t_ >= kPortSMs) {
                g_boat_phase_ = 3;
                g_boat_phase_t_ = now;
                thr = 0.0;
                phase_txt = "wait (1 s)";
            }
            break;
        case 3:
            phase_txt = "wait (1 s)";
            if (now - g_boat_phase_t_ >= kPortPauseMs) {
                g_boat_phase_ = 4;
                g_boat_phase_t_ = now;
                thr = 1.0;
                steer = -1.0;
                phase_txt = "W+A to the port line";
                // Restart the phase-4 controller from this position.
                g_goal_px_ = pp.x;
                g_goal_pz_ = pp.z;
                g_goal_stuck_t_ = now;
                g_goal_rev_until_ = 0;
            }
            break;
        case 4:
        default: {
            // Drive to the line. The wheel goes to the side the line is on: A
            // (left) while the line is still to the left, and D (right) once
            // the boat is placed so that A is not needed any more and the line
            // is reached straight ahead or with D. Only a line far away on the
            // right (more than kPortDMaxErr) keeps the old left-only wheel, so
            // the boat is never swung right towards the pier.
            if (now < g_goal_rev_until_) {
                // Back off with the wheel on A: it frees the hull and swings the
                // bow away from whatever it hit, which S alone cannot do.
                thr = -1.0;
                steer = -1.0;
                phase_txt = "backing off";
                break;
            }
            thr = 1.0;
            if (now - g_goal_stuck_t_ >= 1200) {
                const double moved = dist2d(pp.x - g_goal_px_, pp.z - g_goal_pz_);
                g_goal_px_ = pp.x;
                g_goal_pz_ = pp.z;
                g_goal_stuck_t_ = now;
                if (moved < 1.5) {
                    trace("drive: aground (%.1f studs), backing off", moved);
                    g_goal_rev_until_ = now + 1200;
                    thr = -1.0;
                    steer = -1.0;
                    phase_txt = "backing off";
                    break;
                }
            }
            const BoatDynamics& dyn = g_boat_.dyn();
            double err = 0.0;
            bool have_dir = false;
            if (dyn.valid && dyn.speed >= 3.0) {
                const double travel = std::atan2(dyn.vx, dyn.vz);
                const double want =
                    std::atan2(g_sea_leave_x_ - hull_x, g_sea_leave_z_ - hull_z);
                err = want - travel;
                while (err > kSeaPi) err -= 2.0 * kSeaPi;
                while (err < -kSeaPi) err += 2.0 * kSeaPi;
                have_dir = true;
            } else if (have_look) {
                // Too slow for a travel direction: the bow says where it points,
                // so a boat already aimed at the line does not press A.
                err = aim_err;
                have_dir = true;
            }
            if (!have_dir) {
                steer = -1.0; // get moving and curve left until the line shows up
                phase_txt = "W+A to the port line";
            } else if (g_port_align_) {
                // W+A is over and the bow is left of the rotation the boat
                // spawned with: W+D back onto it instead of W straight into
                // the wall.
                thr = 1.0;
                steer = 1.0;
                phase_txt = "W+D to the line (spawn rotation)";
            } else if (std::fabs(err) < 0.22) {
                steer = 0.0; // pointed at the line: straight in
                phase_txt = "W to the port line";
            } else {
                // The line is on the left: A. On the right: D, as long as it is
                // not swinging round the far side of the boat. Sharp angles at
                // reduced throttle, the hull only draws a tighter circle.
                thr = std::fabs(err) > 1.1 ? 0.6 : 1.0;
                if (err < -0.22 && err > -kPortDMaxErr) {
                    steer = 1.0; // W + D, the line is on the right
                    phase_txt = "W+D to the port line";
                } else {
                    steer = -1.0; // W + A
                    phase_txt = "W+A to the port line";
                }
            }
            break;
        }
    }

    g_boat_thr_ = thr;
    g_boat_steer_ = steer;
    apply_move(thr, steer);

    DriveCommand cmd;
    cmd.throttle = thr;
    cmd.steer = steer;
    cmd.heading_err = tl > 0.001 ? std::atan2(tx * (-hz) + tz * hx, tx * hx + tz * hz) : 0.0;
    cmd.blocked = thr <= 0.0;
    cmd.clearance = have_look ? g_obstacles_.ray_clear(hull_x, hull_z, hx, hz, 40.0, 2.5) : 0.0;
    boat_info(cmd);

    if (now - g_trace_t_ >= 500) {
        g_trace_t_ = now;
        const BoatDynamics& d = g_boat_.dyn();
        trace("drive phase %d thr %.2f steer %.2f pp %.1f/%.1f seat %.1f/%.1f dseat %.1f "
              "segd %.1f bow %.2f/%.2f spd %.1f v %.1f/%.1f dph %.1f seated %d",
              g_boat_phase_, thr, steer, pp.x, pp.z, g_sea_seat_x_, g_sea_seat_z_, dseat, segd,
              hx, hz, d.speed, d.vx, d.vz, cmd.heading_err, boat_seated ? 1 : 0);
    }
    std::snprintf(buffer, sizeof(buffer),
                  "Sea beasts: %s (%.0f to the line, seat %.1f)", phase_txt, segd, dseat);
    status = buffer;
}

void FarmBot::sea_sail_tick(const Vec3& pp, long long now) {
    // Seat coords fresh: the boat keeps moving.
    if (g_sea_seat_) {
        if (const auto sp = game.part_pos(g_sea_seat_)) {
            g_sea_seat_miss_ = 0;
            g_sea_seat_x_ = sp->x;
            g_sea_seat_y_ = sp->y;
            g_sea_seat_z_ = sp->z;
        } else if (++g_sea_seat_miss_ >= 8) {
            // The seat part is gone for good: the boat was destroyed or sunk.
            // The whole run starts over.
            trace("sail: the boat is gone (%d failed reads) - restart", g_sea_seat_miss_);
            g_sea_seat_miss_ = 0;
            sea_restart(now);
            return;
        }
    }
    if (boat_check(pp, now)) return;
    const double sdx = g_sea_seat_x_ - pp.x;
    const double sdy = g_sea_seat_y_ - pp.y;
    const double sdz = g_sea_seat_z_ - pp.z;
    const double dhoriz = std::sqrt(sdx * sdx + sdz * sdz);
    const double dseat = std::sqrt(sdx * sdx + sdy * sdy + sdz * sdz);
    const bool on_boat = boat_seated || (dhoriz <= 4.5 && dseat <= 8.0);
    if (!on_boat) {
        // Something in the sea knocked the character off the boat (or it fell
        // into the water): swim back and board it again, exactly like the
        // first time, and carry on sailing from there.
        if (!g_sea_off_t_) {
            g_sea_off_t_ = now;
            trace("sail: off the boat (dhoriz %.1f dseat %.1f)", dhoriz, dseat);
        }
        if (now - g_sea_off_t_ >= 1200) {
            release_move();
            g_sea_off_t_ = 0;
            g_sea_stage_ = 11;
            g_sea_phase_ = 0;
            g_sea_back_x_ = 0.0;
            g_sea_back_z_ = 0.0;
            g_sea_back_try_ = 0;
            g_sea_deck_dash_ = 0;
            g_sea_deck_best_ = 1.0e9;
            g_sea_deck_t_ = now;
            g_sea_strafe_ = 0;
            g_sea_deck_stalls_ = 0;
            g_sea_jump_chain_ = 0;
            g_sea_jump_t_ = now;
            g_sea_water_t_ = 0;
            g_sea_sit_near_t_ = 0;
            g_sea_seat_move_t_ = 0;
            status = "Sea beasts: off the boat - swimming back";
        }
        return;
    }
    g_sea_off_t_ = 0;

    // Sea events first: a Terror Shark restarts the run, sea beasts are fought.
    if (sea_event_scan(pp, now)) return;
    // A passenger seat does not drive the boat: jump off and walk back to the
    // driver seat.
    if (sea_wrong_seat(pp, now)) return;

    // ---- readings ---------------------------------------------------------
    double hx = 0.0;
    double hz = 0.0;
    bool have_bow = false;
    if (const auto look = game.part_look(g_sea_seat_)) {
        const double ll = std::sqrt(look->x * look->x + look->z * look->z);
        if (ll > 0.001) {
            hx = look->x / ll;
            hz = look->z / ll;
            have_bow = true;
        }
    }
    boat_update(pp, now, have_bow, hx, hz);
    // The rocks are collected around the boat and refreshed as it sails away.
    g_obstacles_.maybe_restart(pp.x, pp.z, pp.y);
    if (!g_obstacles_.scanned()) {
        // A big budget so a pass finishes in a few ticks: the rocks far ahead
        // have to be in the snapshot before the dodge starts.
        g_obstacles_.step(game, game.character(), g_sea_boat_model_, 480);
    }

    // Just out of the port: a boat that gets stuck there may only come out
    // with W+D. Turning left (A) drags the hull back against the pier.
    const bool near_port = g_sea_exit_ok_ &&
                           dist2d(g_sea_seat_x_ - g_sea_exit_x_, g_sea_seat_z_ - g_sea_exit_z_) <
                               kPortNearDist;

    // Course taken when the port was left: the boat sails straight unless a
    // rock shows up in front of it.
    if (g_sea_dir_x_ == 0.0 && g_sea_dir_z_ == 0.0) {
        const BoatDynamics& d0 = g_boat_.dyn();
        if (have_bow) {
            g_sea_dir_x_ = hx;
            g_sea_dir_z_ = hz;
        } else if (d0.valid && d0.speed > 2.0) {
            const double l = std::sqrt(d0.vx * d0.vx + d0.vz * d0.vz);
            g_sea_dir_x_ = d0.vx / l;
            g_sea_dir_z_ = d0.vz / l;
        } else {
            g_sea_dir_x_ = 0.0;
            g_sea_dir_z_ = 1.0;
        }
        trace("sail: course %.2f/%.2f", g_sea_dir_x_, g_sea_dir_z_);
    }

    // Boats in the sea (the normal ones and the Ghost Ship) can wedge the hull.
    // A brand new one is dodged straight away, and so is any boat that is close
    // to the course: other players drive theirs into the way and the course
    // itself never changes, so waiting for the spawn message alone drove the
    // hull straight through them.
    if (now - g_sail_boat_scan_t_ >= kSailBoatScanMs) {
        g_sail_boat_scan_t_ = now;
        // Other hulls are found through their seats (the models are named per
        // player and Workspace.Boats is not always there). Only a hull that is
        // really in front of the bow counts: the docked boats around the pier
        // used to be treated as fresh spawns, so the wheel "dodged a boat" the
        // whole run with nothing in the water.
        std::vector<uint64_t> seen;
        // Everything that hangs off our own hull (the cannons are models with a
        // seat inside, plus the deck seats) sails with us: the model and its
        // parts are collected once per scan and never taken for another boat.
        // The bow cannon 55 studs ahead was the "boat" the wheel dodged.
        std::vector<uint64_t> own;
        if (g_sea_boat_model_) {
            own.push_back(g_sea_boat_model_);
            for (const uint64_t part : game.inst_children(g_sea_boat_model_)) {
                if (!part) continue;
                own.push_back(part);
                for (const uint64_t sub : game.inst_children(part)) {
                    if (sub) own.push_back(sub);
                }
            }
        }
        uint64_t target = 0;
        std::string target_name;
        double target_d = -1.0;
        double target_side = 1.0;
        const auto seats =
            game.boat_seats(g_sea_seat_x_, g_sea_seat_z_, kSailBoatEvDist + 150.0);
        for (const BoatSeat& bs : seats) {
            if (!bs.model || std::find(own.begin(), own.end(), bs.model) != own.end()) continue;
            if (std::find(own.begin(), own.end(), bs.seat) != own.end()) continue;   // the own seat
            // Deck furniture is a model of its own in some boats: a cannon is
            // never another hull.
            if (bs.model_name.find("Cannon") != std::string::npos) continue;
            // Anything this close is inside our own hull (driver, passenger and
            // deck seats): the seat scan reported them as another boat a few
            // studs ahead, so the wheel "dodged a boat" with an empty sea.
            if (bs.dist < kSailBoatEvMin) continue;
            if (std::find(seen.begin(), seen.end(), bs.model) != seen.end()) continue;
            seen.push_back(bs.model);
            const double vx = bs.x - g_sea_seat_x_;
            const double vz = bs.z - g_sea_seat_z_;
            const double bd = std::sqrt(vx * vx + vz * vz);
            if (bd < kSailBoatEvMin || bd > kSailBoatEvDist) continue;
            if ((vx * g_sea_dir_x_ + vz * g_sea_dir_z_) / bd < kSailBoatEvAhead) continue;
            if (target && bd >= target_d) continue;
            target = bs.model;
            target_name = bs.model_name.empty() ? game.inst_name(bs.model) : bs.model_name;
            target_d = bd;
            const double cross = g_sea_dir_x_ * vz - g_sea_dir_z_ * vx;
            target_side = cross <= 0.0 ? 1.0 : -1.0;
        }
        if (seen.size() > kSailBoatMax) seen.resize(kSailBoatMax);
        g_sail_boats_.swap(seen);
        if (target && !g_sea_hold_ && g_sail_boat_ev_ == 0 && g_sail_esc_ == 0 &&
            now - g_sail_boat_ev_t_ >= kSailBoatReMs) {
            // Straight away to one side, away from the boat: the cross product
            // of the course with the vector to the boat says on which side it
            // is, and the hull goes the other way. We stay on that side until
            // every spawned boat is behind us, not just for a fixed time.
            g_sail_boat_side_ = target_side;
            g_sail_side_ = 0;
            trace("sail: boat %s in the way (%.0f studs) - dodging to the %s until boats are clear",
                  target_name.c_str(), target_d, target_side > 0.0 ? "right" : "left");
            trace("sail: %d seats around the hull, boat check took it", static_cast<int>(seats.size()));
            g_sail_boat_ev_ = 1;
            g_sail_boat_ev_t_ = now;
        }
        // Si ya estamos esquivando barcos y el escaneo ya no ve ninguno delante,
        // dejamos el modo evasion y volvemos al rumbo del puerto.
        if (g_sail_boat_ev_ == 1 && target == 0 &&
            now - g_sail_boat_ev_t_ >= kSailBoatHoldMs) {
            g_sail_boat_ev_ = 0;
            g_sail_side_ = 0;
            trace("sail: boats cleared - resuming course");
        }
    }

    const BoatDynamics& dyn = g_boat_.dyn();
    const double speed = dyn.valid ? dyn.speed : 0.0;
    // The faster it goes the further ahead it looks: a rock at full speed is
    // only a few seconds away and the hull needs ~100 studs to change course.
    const double look = kSailFarLook + speed * kSailLookPerSpeed;
    double best_ang = 0.0;
    double best_clear = look;
    const double base_clear = g_obstacles_.ray_clear(
        g_sea_seat_x_, g_sea_seat_z_, g_sea_dir_x_, g_sea_dir_z_, look, kSailHullRadius);
    if (base_clear >= look - 0.5) {
        // Nothing in the way: the dodge is over and the next one is free to
        // pick a different side.
        g_sail_side_ = 0;
    } else {
        // The course is blocked far away. Only the distance up to that rock
        // plus a margin has to be cleared.
        const double need = std::min(look, base_clear + kSailMargin);
        const auto clear_at = [&](int idx) {
            const double ang = static_cast<double>(kSailAngles[idx]) * kSeaPi / 180.0;
            const double ca = std::cos(ang);
            const double sa = std::sin(ang);
            const double cx = g_sea_dir_x_ * ca - g_sea_dir_z_ * sa;
            const double cz = g_sea_dir_x_ * sa + g_sea_dir_z_ * ca;
            return g_obstacles_.ray_clear(g_sea_seat_x_, g_sea_seat_z_, cx, cz, need,
                                          kSailHullRadius);
        };
        if (g_sail_side_ == 0) {
            // One side is kept for the whole dodge: a hull this slow never
            // comes round if it keeps flipping left and right around the
            // same rock. Just out of the port the left is not trusted (it
            // drags the hull back into the pier), but it is still taken when
            // the right has no room - that was the endless "dodging right".
            double left_best = -1.0;
            double right_best = -1.0;
            for (int i = 1; i < kSailAngleCount; ++i) {
                const double clear = clear_at(i);
                if (kSailAngles[i] < 0) left_best = std::max(left_best, clear);
                else right_best = std::max(right_best, clear);
            }
            if (near_port) {
                g_sail_side_ = right_best >= left_best - 50.0 ? 1 : -1;
            } else {
                g_sail_side_ = left_best >= right_best ? -1 : 1;
            }
            trace("sail: dodging to the %s (left %.0f / right %.0f)",
                  g_sail_side_ < 0 ? "left" : "right", left_best, right_best);
        }
        best_clear = -1.0;
        for (int i = 0; i < kSailAngleCount; ++i) {
            if (kSailAngles[i] != 0 && (kSailAngles[i] < 0 ? -1 : 1) != g_sail_side_) continue;
            const double clear = clear_at(i);
            if (clear > best_clear) {
                best_clear = clear;
                best_ang = static_cast<double>(kSailAngles[i]);
            }
            // Angles of the chosen side are ordered by size, so the first one
            // free all the way is the smallest course change that dodges it.
            if (clear >= need - 0.5) {
                best_ang = static_cast<double>(kSailAngles[i]);
                best_clear = clear;
                break;
            }
        }
    }

    const double a = best_ang * kSeaPi / 180.0;
    double wx = g_sea_dir_x_ * std::cos(a) - g_sea_dir_z_ * std::sin(a);
    double wz = g_sea_dir_x_ * std::sin(a) + g_sea_dir_z_ * std::cos(a);
    // No cruising circle: keep the original port heading in a straight line.
    // wx / wz were already set from g_sea_dir (rotated by best_ang for dodges),
    // so after each dodge the boat returns to the port exit heading.
    bool cruising = false;
    // Bow first: the wheel turns the bow, the velocity lags behind it. The
    // desired course is never used as the heading (that made the error 0 and
    // the wheel stayed straight into the rock): the last known heading is kept
    // instead, and with none at all the boat steers blind to the dodge side.
    bool have_head = true;
    double heading = 0.0;
    if (have_bow) heading = std::atan2(hx, hz);
    else if (dyn.valid && dyn.speed > 2.0) heading = std::atan2(dyn.vx, dyn.vz);
    else have_head = false;
    if (have_head) {
        g_sail_head_ = heading;
        g_sail_head_ok_ = true;
    } else if (g_sail_head_ok_) {
        heading = g_sail_head_;
    }
    double err = 0.0;
    if (have_head || g_sail_head_ok_) {
        err = std::atan2(wx, wz) - heading;
        while (err > kSeaPi) err -= 2.0 * kSeaPi;
        while (err < -kSeaPi) err += 2.0 * kSeaPi;
    }

    if (!g_goal_stuck_t_) {
        g_goal_stuck_t_ = now;
        g_goal_px_ = g_sea_seat_x_;
        g_goal_pz_ = g_sea_seat_z_;
    }
    double thr = 1.0;
    double steer = 0.0;
    const char* phase_txt = "sailing";
    // Turning to the dodge course is not the same as clearing a rock: the
    // label follows the angle actually chosen, never a leftover best_ang.
    const auto dodge_txt = [&]() -> const char* {
        if (best_ang == 0.0) return "sailing";
        return best_ang < 0.0 ? "sailing, dodging left" : "sailing, dodging right";
    };
    // Every back-off is the same: one second with nothing pressed and then
    // three seconds of S alone (steering while reversing does not work).
    const auto start_back_off = [&](const char* why, double ahead) {
        if (g_sail_esc_n_ &&
            dist2d(g_sea_seat_x_ - g_sail_esc_px_, g_sea_seat_z_ - g_sail_esc_pz_) < 30.0) {
            ++g_sail_esc_n_;
        } else {
            g_sail_esc_n_ = 1;
        }
        g_sail_esc_px_ = g_sea_seat_x_;
        g_sail_esc_pz_ = g_sea_seat_z_;
        g_sail_stuck_t_ = 0;
        g_sail_side_ = 0;   // from the new position the side is chosen again
        // Come out of the reverse on the side where the thing that stopped the
        // hull is not: the bearing of the nearest obstacle against the course
        // says which side that is, and if that side is blocked as well the
        // other one is taken.
        bool obstacle_left = false;
        double side = 1.0;
        const char* where = "unknown";
        if (near_port) {
            // Coming out of the port: only W+D, never W+A.
            side = 1.0;
            where = "right (port)";
        } else if (const MapObstacle* o = g_obstacles_.nearest_item(g_sea_seat_x_, g_sea_seat_z_)) {
            const double ox = o->x - g_sea_seat_x_;
            const double oz = o->z - g_sea_seat_z_;
            const double cross = g_sea_dir_x_ * oz - g_sea_dir_z_ * ox;
            obstacle_left = cross <= 0.0;
            side = obstacle_left ? 1.0 : -1.0;
            where = obstacle_left ? "left" : "right";
            const auto side_clear = [&](double sgn) {
                const double ang = sgn * 45.0 * kSeaPi / 180.0;
                const double ca = std::cos(ang);
                const double sa = std::sin(ang);
                const double dx = g_sea_dir_x_ * ca - g_sea_dir_z_ * sa;
                const double dz = g_sea_dir_x_ * sa + g_sea_dir_z_ * ca;
                return g_obstacles_.ray_clear(g_sea_seat_x_, g_sea_seat_z_, dx, dz, 200.0,
                                              kSailHullRadius);
            };
            if (side_clear(side) < side_clear(-side)) side = -side;
        }
        g_sail_force_side_ = side;
        g_sail_force_t_ = 0;   // armed: starts when the reverse ends
        if (g_sail_esc_n_ > kSailEscMax) {
            trace("sail: boxed in (%.0f studs ahead), restarting the run", ahead);
            sea_restart(now);
            return false;
        }
        trace("sail: %s (%.0f studs ahead, obstacle on the %s), stop %lld ms + S %lld ms, then "
              "W%s",
              why, ahead, where, static_cast<long long>(kSailHoldMs),
              static_cast<long long>(kSailBackMs), side > 0.0 ? "+D" : "+A");
        g_sail_esc_ = 1;
        g_sail_esc_t_ = now;
        return true;
    };
    // Dodge watchdog: the course is blocked at point blank range and stays
    // that way, so the slow turn is not going to make it.
    const double near_clear = g_obstacles_.ray_clear(g_sea_seat_x_, g_sea_seat_z_, g_sea_dir_x_,
                                                     g_sea_dir_z_, kSailBlockedNear, kSailHullRadius);
    if (g_sail_esc_ == 0 && g_sail_boat_ev_ == 0) {
        if (near_clear < kSailBlockedNear - 0.5) {
            if (!g_sail_stuck_t_) g_sail_stuck_t_ = now;
            if (now - g_sail_stuck_t_ >= kSailDodgeStuckMs) {
                if (!start_back_off("rock not dodged", near_clear)) return;
            }
        } else {
            g_sail_stuck_t_ = 0;
        }
    }
    if (g_sail_boat_ev_ == 1) {
        // A boat just spawned: to one side only, half throttle so the turn is
        // tight (at full speed the hull draws a huge circle). We stay here until
        // the scan above sees no more boats ahead and clears g_sail_boat_ev_.
        thr = kSailBoatThr;
        steer = g_sail_boat_side_;
        phase_txt = g_sail_boat_side_ > 0.0 ? "dodging a boat right (W+D)"
                                            : "dodging a boat left (W+A)";
    } else if (g_sail_esc_ == 1) {
        // A full second with nothing pressed: the boat stops and the bow settles.
        thr = 0.0;
        phase_txt = "stopping before backing off";
        if (now - g_sail_esc_t_ >= kSailHoldMs) {
            g_sail_esc_ = 2;
            g_sail_esc_t_ = now;
        }
    } else if (g_sail_esc_ == 2) {
        // Three seconds of S alone, no steering.
        thr = -1.0;
        phase_txt = "backing off (S)";
        if (now - g_sail_esc_t_ >= kSailBackMs) {
            g_sail_esc_ = 0;
            g_sail_esc_t_ = now;
            g_sail_stuck_t_ = now;
            // Out of the reverse to the side the obstacle is not: going back
            // to the same course simply drives into it again.
            g_sail_force_t_ = now + kSailForceMs;
            g_sail_side_ = g_sail_force_side_ > 0.0 ? 1 : -1;
            g_goal_stuck_t_ = now;
            g_goal_px_ = g_sea_seat_x_;
            g_goal_pz_ = g_sea_seat_z_;
            trace("sail: backing done, dodging %s for %lld ms",
                  g_sail_force_side_ > 0.0 ? "right" : "left",
                  static_cast<long long>(kSailForceMs));
        }
    } else if (now < g_sail_force_t_) {
        // Forced escape after a reverse: turn to the free side and hold it,
        // half throttle so the hull actually comes round.
        thr = kSailBoatThr;
        steer = g_sail_force_side_;
        phase_txt = g_sail_force_side_ > 0.0 ? "leaving the wall, turning right (W+D)"
                                             : "leaving the wall, turning left (W+A)";
        g_sail_side_ = g_sail_force_side_ > 0.0 ? 1 : -1;
    } else {
        if (now - g_goal_stuck_t_ >= 1500) {
            const double moved = dist2d(g_sea_seat_x_ - g_goal_px_, g_sea_seat_z_ - g_goal_pz_);
            g_goal_px_ = g_sea_seat_x_;
            g_goal_pz_ = g_sea_seat_z_;
            g_goal_stuck_t_ = now;
            if (moved < 2.0) {
                // Wedged (a boat, a rock, the shore): stop a second, back off
                // with S for three and sail again from there.
                trace("sail: not moving (%.1f studs in 1.5 s)", moved);
                if (!start_back_off("wedged", near_clear)) return;
                thr = 0.0;
                steer = 0.0;
                phase_txt = "stopping before backing off";
            }
        }
        if (thr > 0.0) {
            // Left (A) is the trusted side; right (D) only when turning left
            // is blocked, which the angle order already decides.
            const bool blind = !have_head && !g_sail_head_ok_;
            if (blind && std::fabs(best_ang) >= 12.0) {
                // Neither bow nor speed: steer to the dodge side anyway.
                steer = best_ang < 0.0 ? -1.0 : 1.0;
                thr = 0.55;
                phase_txt = dodge_txt();
            } else if (std::fabs(err) >= 0.20) {
                steer = err > 0.0 ? -1.0 : 1.0;
                phase_txt = dodge_txt();
                // Sharp turns at full throttle just plough on.
                if (std::fabs(err) > 1.2) thr = 0.55;
            } else if (std::fabs(best_ang) >= 30.0) {
                // Aligned with a sharp dodge: keep a little wheel so the status
                // never says "dodging" while the boat drives straight.
                steer = best_ang < 0.0 ? -1.0 : 1.0;
                phase_txt = dodge_txt();
            }
        }
    }

    g_boat_thr_ = thr;
    g_boat_steer_ = steer;
    apply_move(thr, steer);

    DriveCommand cmd;
    cmd.throttle = thr;
    cmd.steer = steer;
    cmd.heading_err = err;
    cmd.blocked = thr < 0.0;
    cmd.clearance = best_clear;
    boat_info(cmd);

    if (now - g_trace_t_ >= 1000) {
        g_trace_t_ = now;
        trace("sail %.0f/%.0f bow %.2f/%.2f spd %.1f err %.2f ang %.0f clear %.0f thr %.2f "
              "steer %.2f boat %d obs %d near %.0f",
              pp.x, pp.z, hx, hz, speed, err, best_ang, best_clear, thr, steer, on_boat ? 1 : 0,
              g_obstacles_.size(), g_obstacles_.nearest(g_sea_seat_x_, g_sea_seat_z_));
    }
    // Cruising the circle is not a dodge: say what the hull is doing.
    if (cruising && g_sail_esc_ == 0 && g_sail_boat_ev_ == 0 && best_ang == 0.0) {
        phase_txt = "sailing the port side of the sea";
    }
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer), "Sea beasts: %s (spd %.0f, clear %.0f)", phase_txt, speed,
                  best_clear);
    status = buffer;
}

bool FarmBot::sea_event_scan(const Vec3& pp, long long now) {
    if (now - g_sea_event_t_ < kSeaEventMs) return false;
    g_sea_event_t_ = now;

    // A Terror Shark is in Workspace.Enemies: the run starts over. Every other
    // enemy in that folder is ignored.
    const uint64_t enemies = game.find_child_by_name(game.workspace, "Enemies");
    if (enemies) {
        for (uint64_t ch : game.inst_children(enemies)) {
            if (!ch) continue;
            const std::string n = game.inst_name(ch);
            if (!name_has(n, "terror")) continue;
            trace("event: %s in Enemies - restarting the run", n.c_str());
            sea_restart(now);
            return true;
        }
    }

    // Sea beasts: the nearest one alive is the target, one at a time.
    const uint64_t folder = game.find_child_by_name(game.workspace, "SeaBeasts");
    if (!folder) return false;
    const auto is_alive = [&](uint64_t beast) {
        const uint64_t hum = game.find_child_by_class(beast, "Humanoid");
        if (!hum) return true; // cannot tell: assume it is still alive
        return game.health(hum) > 0.5f;
    };
    uint64_t best = 0;
    uint64_t best_hit = 0;
    double best_d = 1.0e9;
    double bx = 0.0;
    double by = 0.0;
    double bz = 0.0;
    for (uint64_t ch : game.inst_children(folder)) {
        if (!ch || !is_alive(ch)) continue;
        const uint64_t hit = beast_hitbox(game, ch);
        if (!hit) continue;
        // A piece of its body at the player's height, not the head the hitbox
        // points at up in the air.
        const auto pos = beast_body_at_height(game, ch, pp);
        if (!pos) continue;
        const double dx = pos->x - pp.x;
        const double dz = pos->z - pp.z;
        const double d = std::sqrt(dx * dx + dz * dz);
        // Solo bestias cercanas (XZ): nada de ir al otro lado del mapa.
        if (d >= kSeaMaxDist) continue;
        if (d >= best_d) continue;
        best_d = d;
        best = ch;
        best_hit = hit;
        bx = pos->x;
        by = pos->y;
        bz = pos->z;
    }
    if (!best) {
        g_sea_beast_ = 0;
        g_sea_beast_hit_ = 0;
        g_sea_beast_hidden_ = false;
        return false;
    }
    if (g_sea_beast_ == best) {
        // Same target: only keep the target point fresh.
        g_sea_beast_hit_ = best_hit;
        g_sea_beast_x_ = bx;
        g_sea_beast_y_ = by;
        g_sea_beast_z_ = bz;
        g_sea_beast_hidden_ = false;
        return false;
    }
    g_sea_beast_ = best;
    g_sea_beast_hit_ = best_hit;
    g_sea_beast_x_ = bx;
    g_sea_beast_y_ = by;
    g_sea_beast_z_ = bz;
    g_sea_beast_hidden_ = false;
    // Shift lock on as soon as a beast shows up, before getting off the boat.
    if (!g_sea_shift_on_) {
        inp.tap("shift");
        g_sea_shift_on_ = true;
        sleep_ms(150);
    }
    g_sea_stage_ = 15;
    g_sea_fight_step_ = 0;
    g_sea_jump_n_ = 0;
    g_sea_dash_t_ = 0;
    g_sea_dash_used_ = false;
    g_sea_atk_step_ = 0;
    g_sea_atk_t_ = 0;
    g_sea_atk_slot_ = kSeaSlotFruit;
    g_sea_t_ = now;
    trace("event: sea beast at %.0f/%.0f (%.0f studs) - jumping off the boat", bx, bz, best_d);
    status = "Sea beasts: sea beast spotted - jumping off";
    return true;
}

bool FarmBot::sea_wrong_seat(const Vec3& pp, long long now) {
    // Only meaningful while seated: the SeatWeld is what says "on a seat".
    if (!g_sea_seat_ || !boat_seated) return false;
    if (now - g_sea_seat_check_t_ < 2000) return false;
    g_sea_seat_check_t_ = now;
    const BoatSeat* closest = nullptr;
    for (const BoatSeat& s : game.boat_seats(pp.x, pp.z, 60.0)) {
        if (!closest || s.dist < closest->dist) closest = &s;
    }
    if (!closest || closest->seat == g_sea_seat_) return false;
    // The character sits on the part: a few tenths of a stud, no more.
    const double dx = closest->x - pp.x;
    const double dz = closest->z - pp.z;
    if (std::sqrt(dx * dx + dz * dz) > 1.2) return false;
    // A passenger seat does not drive anything: jump off and let the boarding
    // routine walk back to the driver seat.
    trace("seat: sitting on %s (not the driver seat) - jumping off", closest->seat_name.c_str());
    inp.tap("space", 90);
    release_move();
    g_sea_stage_ = 11;
    g_sea_phase_ = 0;
    g_sea_back_x_ = 0.0;
    g_sea_back_z_ = 0.0;
    g_sea_back_try_ = 0;
    g_sea_deck_dash_ = 0;
    g_sea_deck_best_ = 1.0e9;
    g_sea_deck_t_ = now;
    g_sea_strafe_ = 0;
    g_sea_deck_stalls_ = 0;
    g_sea_jump_chain_ = 0;
    g_sea_jump_t_ = now;
    g_sea_water_t_ = 0;
    g_sea_sit_near_t_ = 0;
    g_sea_seat_move_t_ = 0;
    status = "Sea beasts: wrong seat - jumping off";
    return true;
}

void FarmBot::sea_fight_tick(const CamBasis* cam, const Vec3& pp, long long now) {
    // Liveness and position are read every kSeaEventMs on the folder, because a
    // single failed part read is not a dead beast. The folder (and its health)
    // decides.
    bool still_there = g_sea_beast_ != 0;
    if (now - g_sea_event_t_ >= kSeaEventMs) {
        g_sea_event_t_ = now;
        // A Terror Shark means a restart even in the middle of a fight.
        const uint64_t enemies = game.find_child_by_name(game.workspace, "Enemies");
        if (enemies) {
            for (uint64_t ch : game.inst_children(enemies)) {
                if (!ch) continue;
                const std::string n = game.inst_name(ch);
                if (!name_has(n, "terror")) continue;
                trace("fight: %s spawned - restarting the run", n.c_str());
                sea_restart(now);
                return;
            }
        }
        if (g_sea_beast_) {
            still_there = false;
            const uint64_t folder = game.find_child_by_name(game.workspace, "SeaBeasts");
            if (folder) {
                for (uint64_t ch : game.inst_children(folder)) {
                    if (ch != g_sea_beast_) continue;
                    still_there = true;
                    const uint64_t hum = game.find_child_by_class(ch, "Humanoid");
                    if (hum && game.health(hum) <= 0.5f) still_there = false;
                    // Re-acquire the hitbox if the handle was lost.
                    if (still_there && !g_sea_beast_hit_) {
                        g_sea_beast_hit_ = beast_hitbox(game, ch);
                    }
                    break;
                }
            }
            // The serpent moves, but slowly: the reachable stretch of its body
            // is refreshed with the same read instead of every tick. A beast
            // that hides keeps its last position and is waited for right there.
            if (still_there) {
                if (const auto p = beast_body_at_height(game, g_sea_beast_, pp)) {
                    g_sea_beast_x_ = p->x;
                    g_sea_beast_y_ = p->y;
                    g_sea_beast_z_ = p->z;
                    if (g_sea_beast_hidden_) {
                        g_sea_beast_hidden_ = false;
                        trace("fight: beast visible again at %.0f/%.0f", p->x, p->z);
                    }
                } else if (!g_sea_beast_hidden_) {
                    g_sea_beast_hidden_ = true;
                    trace("fight: beast hidden - holding %.0f/%.0f", g_sea_beast_x_,
                          g_sea_beast_z_);
                }
            }
        }
    }

    const auto release_attack = [&]() {
        for (const char* key : kSeaSkills) inp.set_held(key, false);
        g_sea_atk_t_ = 0;
    };
    const auto back_to_boat = [&](long long t) {
        release_attack();
        release_move();
        // Fight over: the tool that was out is unequipped and shift lock off
        // before sailing.
        if (g_sea_atk_out_) {
            inp.tap(g_sea_atk_out_ == kSeaSlotMelee ? "1" : "2");
            g_sea_atk_out_ = 0;
            g_sea_atk_slot_ = kSeaSlotFruit;
            sleep_ms(150);
        }
        if (g_sea_shift_on_) {
            inp.tap("shift");
            g_sea_shift_on_ = false;
            sleep_ms(150);
        }
        g_sea_beast_ = 0;
        g_sea_beast_hit_ = 0;
        g_sea_beast_hidden_ = false;
        g_sea_stage_ = 11;
        g_sea_phase_ = 0;
        g_sea_back_x_ = 0.0;
        g_sea_back_z_ = 0.0;
        g_sea_back_try_ = 0;
        g_sea_deck_dash_ = 0;
        g_sea_deck_best_ = 1.0e9;
        g_sea_deck_t_ = t;
        g_sea_strafe_ = 0;
        g_sea_deck_stalls_ = 0;
        g_sea_jump_chain_ = 0;
        g_sea_jump_t_ = t;
        g_sea_water_t_ = 0;
        g_sea_sit_near_t_ = 0;
        g_sea_seat_move_t_ = 0;
    };
    const auto next_beast = [&](long long t) {
        const uint64_t folder = game.find_child_by_name(game.workspace, "SeaBeasts");
        if (!folder) return false;
        for (uint64_t ch : game.inst_children(folder)) {
            if (!ch) continue;
            const uint64_t hum = game.find_child_by_class(ch, "Humanoid");
            if (hum && game.health(hum) <= 0.5f) continue;
            const uint64_t hit = beast_hitbox(game, ch);
            if (!hit) continue;
            const auto p = beast_body_at_height(game, ch, pp);
            if (!p) continue;
            g_sea_beast_ = ch;
            g_sea_beast_hit_ = hit;
            g_sea_beast_x_ = p->x;
            g_sea_beast_y_ = p->y;
            g_sea_beast_z_ = p->z;
            g_sea_beast_hidden_ = false;
            g_sea_fight_step_ = 0;
            g_sea_atk_step_ = 0;
            g_sea_atk_t_ = 0;
            g_sea_atk_slot_ = kSeaSlotFruit;
            g_sea_t_ = t;
            g_sea_stage_ = 17;
            g_sea_best_ = 1.0e9;
            g_sea_prog_t_ = t;
            g_sea_wp_t_ = t;
            g_sea_unstick_mode_ = 0;
            g_sea_unstick_until_ = 0;
            g_sea_unstick_step_ = 0;
            trace("fight: next beast at %.0f/%.0f", p->x, p->z);
            return true;
        }
        return false;
    };

    double bx = g_sea_beast_x_ - pp.x;
    double bz = g_sea_beast_z_ - pp.z;
    const double bd = std::sqrt(bx * bx + bz * bz);
    char buffer[160];

    switch (g_sea_stage_) {
        case 15: {
            // One jump leaves the seat.
            release_move();
            inp.tap("space", 90);
            g_sea_jump_n_ = 0;
            g_sea_dash_used_ = false;
            g_sea_dash_t_ = now;
            g_sea_t_ = now;
            g_sea_stage_ = 16;
            status = "Sea beasts: jumping off the boat";
            return;
        }
        case 16: {
            // Five jumps, then two quick dashes to the left of the driver seat.
            if (now - g_sea_t_ < 300) {
                status = "Sea beasts: getting off";
                return;
            }
            if (g_sea_jump_n_ < 5) {
                release_move();
                if (now - g_sea_dash_t_ >= 230) {
                    inp.tap("space", 90);
                    ++g_sea_jump_n_;
                    g_sea_dash_t_ = now;
                }
                std::snprintf(buffer, sizeof(buffer), "Sea beasts: jumping out %d/5", g_sea_jump_n_);
                status = buffer;
                return;
            }
            // Left of the bow: with the seat LookVector (hx,hz) the left side
            // is (hz, -hx).
            double lx = 0.0;
            double lz = -1.0;
            if (const auto look = game.part_look(g_sea_seat_)) {
                const double ll = std::sqrt(look->x * look->x + look->z * look->z);
                if (ll > 0.001) {
                    lx = look->z / ll;
                    lz = -look->x / ll;
                }
            }
            status = "Sea beasts: dashing to the side";
            if (!g_sea_dash_used_) {
                move_toward(cam, pp.x + lx * 14.0, pp.z + lz * 14.0, pp.x, pp.y, pp.z, 14.0);
                if (now - g_sea_dash_t_ >= 250) {
                    // Two dashes back to back.
                    inp.tap("q");
                    sleep_ms(180);
                    inp.tap("q");
                    g_sea_dash_used_ = true;
                    g_sea_t_ = now;
                }
                return;
            }
            move_toward(cam, pp.x + lx * 14.0, pp.z + lz * 14.0, pp.x, pp.y, pp.z, 14.0);
            if (now - g_sea_t_ < 400) return;
            release_move();
            g_sea_stage_ = 17;
            g_sea_best_ = 1.0e9;
            g_sea_prog_t_ = now;
            g_sea_unstick_mode_ = 0;
            g_sea_unstick_until_ = 0;
            g_sea_unstick_step_ = 0;
            return;
        }
        case 17: {
            // Killed by somebody else, or it went away: next one / back to the
            // boat.
            if (!still_there) {
                if (next_beast(now)) {
                    status = "Sea beasts: next beast";
                    return;
                }
                trace("fight: no sea beasts left - back to the boat");
                back_to_boat(now);
                status = "Sea beasts: done - back to the boat";
                return;
            }
            if (bd <= kBeastReach) {
                release_move();
                g_sea_stage_ = 18;
                g_sea_t_ = now;
                return;
            }
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: swimming to the beast (%.0f studs)",
                          bd);
            status = buffer;
            sea_walk(cam, pp, now, g_sea_beast_x_, g_sea_beast_z_, false);
            return;
        }
        case 18: {
            // Shift lock is set up once per fight: when the beast pushes the
            // character away it only swims back and looks down again, the
            // tools are swapped again by the attack loop.
            release_move();
            status = "Sea beasts: getting ready";
            for (int i = 0; i < 8; ++i) {
                inp.mouse_move(0, 120);
                sleep_ms(35);
            }
            sleep_ms(150);
            if (!g_sea_shift_on_) {
                inp.tap("shift");
                g_sea_shift_on_ = true;
            }
            g_sea_fight_step_ = 0;
            g_sea_atk_step_ = 0;
            g_sea_atk_t_ = 0;
            g_sea_t_ = now;
            g_sea_stage_ = 19;
            status = "Sea beasts: attacking";
            return;
        }
        case 19:
        default: {
            if (!still_there) {
                if (next_beast(now)) {
                    status = "Sea beasts: next beast";
                    return;
                }
                trace("fight: no sea beasts left - back to the boat");
                back_to_boat(now);
                status = "Sea beasts: done - back to the boat";
                return;
            }
            // Pushed away by the beast: go back to the hitbox, look down again
            // and keep attacking from there.
            if (bd > kBeastChase) {
                release_attack();
                release_move();
                g_sea_stage_ = 17;
                g_sea_best_ = 1.0e9;
                g_sea_prog_t_ = now;
                g_sea_wp_t_ = now;
                g_sea_unstick_mode_ = 0;
                g_sea_unstick_until_ = 0;
                g_sea_unstick_step_ = 0;
                status = "Sea beasts: pushed away - back to the beast";
                return;
            }
            // Abilities: Z, X, C, V and F are spammed on the equipped tool with
            // no hold and no gap, tick after tick, and the tool is swapped every
            // kSeaToolMs so whichever of the two still has a skill loaded keeps
            // firing. Only a swap waits (kSeaSwapMs for the equip); the keys
            // themselves go out back to back.
            if (g_sea_atk_step_ == 0) {
                // Only tapped when the tool has to change: tapping the slot
                // that is already out would unequip it instead.
                if (g_sea_atk_out_ != g_sea_atk_slot_) {
                    inp.tap(g_sea_atk_slot_ == kSeaSlotFruit ? "2" : "1");
                    g_sea_atk_out_ = g_sea_atk_slot_;
                    g_sea_atk_t_ = now;
                    g_sea_atk_step_ = 1;
                    std::snprintf(buffer, sizeof(buffer), "Sea beasts: swapping to the %s",
                                  g_sea_atk_slot_ == kSeaSlotFruit ? "fruit" : "fighting style");
                    status = buffer;
                    return;
                }
                g_sea_atk_t_ = now;
                g_sea_atk_step_ = 2;
            }
            if (g_sea_atk_step_ == 1) {
                // The equip needs a moment: firing this early loses the skills.
                if (now - g_sea_atk_t_ < kSeaSwapMs) {
                    std::snprintf(buffer, sizeof(buffer), "Sea beasts: swapping to the %s",
                                  g_sea_atk_slot_ == kSeaSlotFruit ? "fruit" : "fighting style");
                    status = buffer;
                    return;
                }
                g_sea_atk_t_ = now;
                g_sea_atk_step_ = 2;
            }
            for (const char* key : kSeaSkills) inp.tap(key, kSeaSkillHoldMs);
            if (now - g_sea_atk_t_ >= kSeaToolMs) {
                g_sea_atk_slot_ = g_sea_atk_slot_ == kSeaSlotFruit ? kSeaSlotMelee : kSeaSlotFruit;
                g_sea_atk_step_ = 0;
                g_sea_atk_t_ = 0;
            }
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: attacking (%s, %.0f studs)",
                          g_sea_atk_slot_ == kSeaSlotFruit ? "fruit" : "fighting style", bd);
            status = buffer;
            return;
        }
    }
}

void FarmBot::boat_update(const Vec3& pp, long long now, bool have_bow, double hx, double hz) {
    const Vec3 seat_pos{g_sea_seat_x_, g_sea_seat_y_, g_sea_seat_z_};
    // What the boat is made of: read once per boat (hull box and discs).
    if (!g_boat_.bound() && g_sea_boat_model_ && have_bow) {
        g_boat_.bind(game, g_sea_boat_model_, g_sea_seat_, seat_pos, hx, hz);
    }
    // Map around the boat: a budgeted Workspace walk that is then cached.
    g_obstacles_.maybe_restart(pp.x, pp.z, pp.y);
    if (!g_obstacles_.scanned()) {
        g_obstacles_.step(game, game.character(), g_sea_boat_model_, 240);
    }
    // Speed, acceleration and turning, from the seat velocity when readable.
    const auto vel = g_sea_seat_ ? game.part_velocity(g_sea_seat_) : std::nullopt;
    g_boat_.sample(now, seat_pos, vel, have_bow, hx, hz, g_boat_thr_, g_boat_steer_);
}

void FarmBot::boat_info(const DriveCommand& cmd) {
    const BoatDynamics& d = g_boat_.dyn();
    const HullShape& h = g_boat_.hull();
    char buffer[128];
    if (d.valid) {
        std::snprintf(buffer, sizeof(buffer), "Speed: %.1f fwd / %.1f total, accel %.1f",
                      d.speed_fwd, d.speed, d.accel);
        boat_speed = buffer;
        std::snprintf(buffer, sizeof(buffer), "Turn: %.2f rad/s, radius %.0f, max %.2f",
                      d.yaw_rate, d.turn_radius, d.max_yaw);
        boat_turn = buffer;
    }
    if (h.valid) {
        std::snprintf(buffer, sizeof(buffer), "Hull: %.0f x %.0f studs (%d parts, %d discs)",
                      h.length(), h.half_wid * 2.0, h.parts,
                      static_cast<int>(h.discs.size()));
        boat_hull = buffer;
    }
    std::snprintf(buffer, sizeof(buffer), "Obstacles: %d %s, clear %.0f, err %.2f",
                  g_obstacles_.size(), g_obstacles_.scanned() ? "ready" : "scanning",
                  cmd.clearance, cmd.heading_err);
    boat_obst = buffer;
    std::snprintf(buffer, sizeof(buffer), "Cmd: %s thr %.2f steer %.2f",
                  g_boat_thr_ > 0.0 ? "W" : (g_boat_thr_ < 0.0 ? "S" : "-"), g_boat_thr_,
                  g_boat_steer_);
    boat_cmd = buffer;
}

void FarmBot::sea_beasts_tick(const CamBasis* cam, const Vec3& pp, long long now, bool alive) {
    if (g_sea_stage_ != g_trace_stage_) {
        g_trace_stage_ = g_sea_stage_;
        trace("sea stage -> %d", g_sea_stage_);
    }
    if (g_sea_stage_ == 0) {
        sea_reset();
        g_sea_stage_ = 1;
        g_sea_t_ = now;
        status = "Sea beasts: resetting character";
        reset_character();
        return;
    }
    if (g_sea_stage_ == 10) {
        status = "Sea beasts: died - press Stop";
        return;
    }
    // Deaths before stage 3 are part of the reset itself; from there on the
    // character is reset (J) and the whole run starts over, like any other
    // restart.
    if (g_sea_stage_ >= 3 && !alive) {
        trace("sea: character died (stage %d) - restart", g_sea_stage_);
        sea_restart(now);
        return;
    }
    // Watchdog for the stages that have to walk somewhere (waypoints, climbing,
    // final walk, boarding): a whole minute without moving a single stud means
    // the run is wedged, so the character is reset with J and it starts over.
    const bool walking_stage =
        g_sea_stage_ == 3 || g_sea_stage_ == 5 || g_sea_stage_ == 6 || g_sea_stage_ == 11;
    if (walking_stage) {
        if (g_sea_wd_stage_ != g_sea_stage_) {
            g_sea_wd_stage_ = g_sea_stage_;
            g_sea_idle_t_ = now;
            g_sea_idle_px_ = pp.x;
            g_sea_idle_pz_ = pp.z;
        }
        if (dist2d(pp.x - g_sea_idle_px_, pp.z - g_sea_idle_pz_) >= kSeaIdleMove) {
            g_sea_idle_px_ = pp.x;
            g_sea_idle_pz_ = pp.z;
            g_sea_idle_t_ = now;
        } else if (now - g_sea_idle_t_ >= kSeaGiveUpMs) {
            trace("sea: stuck %.0f s on stage %d - restart", (now - g_sea_idle_t_) / 1000.0,
                  g_sea_stage_);
            sea_restart(now);
            return;
        }
    } else {
        g_sea_wd_stage_ = g_sea_stage_;
        g_sea_idle_t_ = now;
        g_sea_idle_px_ = pp.x;
        g_sea_idle_pz_ = pp.z;
    }
    switch (g_sea_stage_) {
        case 1:
            status = "Sea beasts: resetting character";
            if (now - g_sea_t_ >= 1500) {
                g_sea_stage_ = 2;
                g_sea_t_ = now;
            }
            return;
        case 2:
            status = "Sea beasts: waiting respawn";
            if (alive && now - g_sea_t_ >= kSeaResetWait) {
                g_sea_resp_tries_ = 0;
                // Respawn done: J once more right before walking to the first
                // waypoint.
                release_move();
                halt_input();
                inp.press("j", 60);
                sleep_ms(200);
                trace("sea: respawn done (J) - walking to the waypoints");
                g_sea_stage_ = 3;
                g_sea_index_ = 0;
                sea_next_waypoint(now_ms());
                return;
            }
            // Still dead after the reset: a menu or a loading screen ate the
            // key sequence. Press it again instead of waiting for ever.
            if (!alive && now - g_sea_t_ >= 8000 && g_sea_resp_tries_ < 3) {
                ++g_sea_resp_tries_;
                g_sea_t_ = now;
                trace("sea: still dead - pressing the reset again (%d)", g_sea_resp_tries_);
                reset_character();
                return;
            }
            if (now - g_sea_t_ >= 20000) {
                g_sea_stage_ = 3;
                g_sea_index_ = 0;
                sea_next_waypoint(now);
            }
            return;
        case 3: {
            const SeaPoint& wp = kSeaRoute[g_sea_index_];
            status = "Sea beasts: waypoint " + std::to_string(g_sea_index_ + 1) + "/8";
            const double d = dist2d(wp.x - pp.x, wp.z - pp.z);
            // A waypoint that cannot be reached (blocked by a rock) is skipped
            // after the unstick tries, instead of standing there for 45 s.
            if (d <= kSeaArrive || now - g_sea_wp_t_ >= kSeaWpTimeout ||
                g_sea_unstick_step_ >= kSeaStuckGive) {
                ++g_sea_index_;
                if (g_sea_index_ >= 8) {
                    release_move();
                    g_sea_stage_ = 4;
                    g_sea_jumps_ = 0;
                    g_sea_next_ = now + 250;
                    return;
                }
                sea_next_waypoint(now);
                return;
            }
            sea_walk(cam, pp, now, wp.x, wp.z, false);
            return;
        }
        case 4:
            status = "Sea beasts: jumping";
            release_move();
            if (g_sea_jumps_ < kSeaJumps && now >= g_sea_next_) {
                inp.tap("space", 90);
                ++g_sea_jumps_;
                g_sea_next_ = now + 230;
                return;
            }
            if (g_sea_jumps_ >= kSeaJumps && now >= g_sea_next_) {
                g_sea_stage_ = 5;
                g_sea_t_ = now;
                g_sea_dash_used_ = false;
                sea_next_waypoint(now);
            }
            return;
        case 5: {
            status = "Sea beasts: climbing";
            const double d = dist2d(kSeaClimb.x - pp.x, kSeaClimb.z - pp.z);
            if (d <= kSeaArrive || now - g_sea_wp_t_ >= kSeaWpTimeout ||
                g_sea_unstick_step_ >= kSeaStuckGive) {
                release_move();
                g_sea_stage_ = 6;
                sea_next_waypoint(now);
                return;
            }
            sea_walk(cam, pp, now, kSeaClimb.x, kSeaClimb.z, true);
            return;
        }
        case 6: {
            status = "Sea beasts: walking to spot";
            const double d = dist2d(kSeaFinal.x - pp.x, kSeaFinal.z - pp.z);
            if (d <= kSeaArrive || now - g_sea_wp_t_ >= kSeaWpTimeout ||
                g_sea_unstick_step_ >= kSeaStuckGive) {
                release_move();
                g_sea_stage_ = 7;
                g_sea_t_ = now;
                return;
            }
            sea_walk(cam, pp, now, kSeaFinal.x, kSeaFinal.z, false);
            return;
        }
        case 7:
            status = "Sea beasts: clicking";
            release_move();
            if (now - g_sea_t_ >= 300) {
                inp.click();
                // Remember the boats that already exist so the purchase at the
                // dealer (done by the key sequence) is the one boarded later.
                g_sea_old_seats_.clear();
                for (const BoatSeat& s : game.boat_seats(pp.x, pp.z, kSeaBoatRadius)) {
                    g_sea_old_seats_.push_back(s.seat);
                }
                g_sea_stage_ = 8;
                g_sea_key_step_ = 0;
                g_sea_next_ = now + 700;
            }
            return;
        case 8:
            status = "Sea beasts: navigation";
            release_move();
            sea_keys_tick(now);
            return;
        case 9: {
            // The boat was just bought: look for its seat in the Workspace.
            release_move();
            if (!g_sea_boat_wait_t_) g_sea_boat_wait_t_ = now;
            const int waited = static_cast<int>((now - g_sea_boat_wait_t_) / 1000);
            char buffer[128];
            std::snprintf(buffer, sizeof(buffer), "Sea beasts: looking for boat (%d s)", waited);
            status = buffer;
            if (now - g_sea_scan_t_ >= kSeaScanMs) {
                g_sea_scan_t_ = now;
                sea_scan_boat(pp);
                if (g_sea_seat_) {
                    g_sea_boat_wait_t_ = 0;
                    g_sea_boat_tries_ = 0;
                    g_sea_stage_ = 11;
                    g_sea_phase_ = 0;
                    g_sea_back_x_ = 0.0;
                    g_sea_back_z_ = 0.0;
                    g_sea_back_try_ = 0;
                    g_sea_deck_dash_ = 0;
                    g_sea_deck_best_ = 1.0e9;
                    g_sea_deck_t_ = now;
                    g_sea_strafe_ = 0;
                    g_sea_deck_stalls_ = 0;
                    g_sea_t_ = now;
                    g_sea_jump_t_ = now;
                    g_sea_jump_chain_ = 0;
                    g_sea_board_tries_ = 0;
                    g_sea_water_t_ = 0;
                    g_sea_leave_init_ = false;
                    g_sea_rev_until_ = 0;
                    g_sea_leave_bias_ = 0.0;
                    g_sea_turn_side_ = 1;
                    g_sea_turn_flips_ = 0;
                    g_sea_steer_side_ = 0;
                    g_sea_sit_lost_t_ = 0;
                    return;
                }
                // Nothing appeared: the purchase did not go through. Click the
                // dealer again instead of waiting for ever with no boat.
                if (now - g_sea_boat_wait_t_ >= kSeaBoatWaitMs) {
                    ++g_sea_boat_tries_;
                    if (g_sea_boat_tries_ > 1) {
                        status = "Sea beasts: no boat found - press Stop";
                        return;
                    }
                    g_sea_boat_wait_t_ = now;
                    g_sea_stage_ = 7;
                    g_sea_t_ = now;
                    return;
                }
            }
            return;
        }
        case 11:
            sea_board_tick(cam, pp, now);
            return;
        case 12:
            // Seated: drive the boat out of the port until it crosses the line.
            sea_leave_tick(pp, now);
            return;
        case 13: {
            // Out of the port: W+D for 3 s brakes the boat before sailing off.
            if (!g_sea_brake_t_) {
                g_sea_brake_t_ = now;
                trace("brake: W+D for %lld ms", static_cast<long long>(kPortBrakeMs));
            }
            if (now - g_sea_brake_t_ < kPortBrakeMs) {
                status = "Sea beasts: braking (W+D)";
                hold_keys(true, false, false, true);
                return;
            }
            hold_keys(false, false, false, false);
            g_sea_brake_t_ = 0;
            g_sea_at_sea_ = true;
            // Course of the sail: the port course (the heading the hull had
            // when it left the pier). Sailing along the exit line drove the
            // hull into the shore, so it dodged rocks the whole run.
            if (g_sea_spawn_ok_) {
                g_sea_dir_x_ = g_sea_spawn_x_;
                g_sea_dir_z_ = g_sea_spawn_z_;
            } else {
                const double tx = kPortBx - kPortAx;
                const double tz = kPortBz - kPortAz;
                const double tl = std::sqrt(tx * tx + tz * tz);
                if (tl > 0.001) {
                    double dirx = tx / tl;
                    double dirz = tz / tl;
                    if (const auto look = game.part_look(g_sea_seat_)) {
                        if (look->x * dirx + look->z * dirz < 0.0) {
                            dirx = -dirx;
                            dirz = -dirz;
                        }
                    }
                    g_sea_dir_x_ = dirx;
                    g_sea_dir_z_ = dirz;
                }
            }
            if (g_sea_dir_x_ == 0.0 && g_sea_dir_z_ == 0.0) {
                if (const auto look = game.part_look(g_sea_seat_)) {
                    const double ll = std::sqrt(look->x * look->x + look->z * look->z);
                    if (ll > 0.001) {
                        g_sea_dir_x_ = look->x / ll;
                        g_sea_dir_z_ = look->z / ll;
                    }
                }
            }
            g_goal_stuck_t_ = now;
            g_goal_px_ = g_sea_seat_x_;
            g_goal_pz_ = g_sea_seat_z_;
            g_goal_rev_until_ = 0;
            g_sea_off_t_ = 0;
            g_sea_stage_ = 14;
            trace("sail: course %.2f/%.2f", g_sea_dir_x_, g_sea_dir_z_);
            return;
        }
        case 14:
            // Sailing: straight ahead, dodging the rocks, watching the events.
            sea_sail_tick(pp, now);
            return;
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
            // Fight: jump off, swim to the hitbox, attack, repeat.
            sea_fight_tick(cam, pp, now);
            return;
        default:
            release_move();
            status = "Sea beasts: waiting for new steps";
            return;
    }
}

void FarmBot::click_timer() {
    if (!running_ || !g_clicking_ || !game.focused()) {
        if (g_click_down_) {
            inp.click_up();
            g_click_down_ = false;
        }
        return;
    }
    if (g_click_down_) {
        inp.click_up();
        g_click_down_ = false;
    } else {
        inp.click_down();
        g_click_down_ = true;
    }
}

void FarmBot::instinct_reset() {
    g_inst_stage_ = 0;
    g_inst_t_ = 0;
    g_inst_next_ = 0;
    g_inst_walk_t_ = 0;
    g_inst_focus_t_ = 0;
    g_inst_unfocus_t_ = 0;
    g_inst_lost_t_ = 0;
    g_inst_key_step_ = 0;
    g_inst_hop_ = 0;
    g_inst_trace_stage_ = -1;
    g_inst_old_job_.clear();
    g_inst_job_.clear();
    g_inst_hp_ref_ = 0.0f;
}

void FarmBot::instinct_begin(long long now) {
    instinct_reset();
    g_farm_state_ = "instinct";
    instinct_start_hop(now);
}

void FarmBot::instinct_start_hop(long long now) {
    halt_input();
    release_move();
    nav.reset();
    g_clicking_ = false;
    if (g_click_down_) {
        inp.click_up();
        g_click_down_ = false;
    }
    // Job of the server being left: spawning only counts on a different one.
    // While the client is reloading the job cannot be read, so the last known
    // one is kept instead of clearing it.
    if (game.m.attach() && game.resolve()) {
        const std::string job = game.job_id();
        if (!job.empty()) g_inst_old_job_ = job;
    }
    ++g_inst_hop_;
    const HINSTANCE res =
        ShellExecuteW(nullptr, L"open", kInstinctDeeplink, nullptr, nullptr, SW_SHOWNORMAL);
    g_inst_stage_ = 1;
    g_inst_t_ = now;
    g_inst_next_ = 0;
    g_inst_key_step_ = 0;
    g_inst_lost_t_ = 0;
    g_inst_job_.clear();
    g_inst_hp_ref_ = 0.0f;
    status = "Instinct: changing server";
    trace("instinct: hop %d - deeplink opened (%d), old job '%s'", g_inst_hop_,
          reinterpret_cast<INT_PTR>(res) > 32 ? 1 : 0, g_inst_old_job_.c_str());
}

void FarmBot::instinct_tick(long long now) {
    if (g_inst_stage_ == 0) {
        instinct_begin(now);
        return;
    }
    if (g_inst_stage_ != g_inst_trace_stage_) {
        g_inst_trace_stage_ = g_inst_stage_;
        trace("instinct stage -> %d (hop %d)", g_inst_stage_, g_inst_hop_);
    }
    // The deeplink can reload the client: when Roblox is not the foreground
    // window, retry the attach now and then (the process may be a new one).
    if (!game.focused() && now - g_inst_focus_t_ >= 1000) {
        g_inst_focus_t_ = now;
        game.m.attach();
    }
    // Keys only reach the game while its window is focused: stages that send
    // input wait here without advancing instead of missing their key presses.
    const bool need_focus = g_inst_stage_ == 2 || g_inst_stage_ == 4 || g_inst_stage_ == 5;
    if (need_focus && !game.focused()) {
        halt_input();
        release_move();
        status = "Instinct: focus the Roblox window to move";
        if (now - g_inst_unfocus_t_ >= 3000) {
            g_inst_unfocus_t_ = now;
            trace("instinct: Roblox is not the foreground window - keys are not sent");
        }
        return;
    }
    switch (g_inst_stage_) {
        case 1: {
            // Wait Time: time given to the client to change server.
            const long long wait_ms =
                static_cast<long long>(std::max(1, cfg.instinct_wait_time)) * 1000;
            const long long left = wait_ms - (now - g_inst_t_);
            if (left > 0) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "Instinct: waiting %llds before joining",
                              (left + 999) / 1000);
                status = buf;
                return;
            }
            // The server change can leave the client behind our window: raise
            // it once, like the Start button does, before sending the keys.
            if (!game.focused()) game.focus_window();
            g_inst_stage_ = 2;
            g_inst_key_step_ = 0;
            g_inst_next_ = now;
            return;
        }
        case 2:
            // Join the new server: navigation key -> W -> Enter.
            status = "Instinct: joining the new server";
            if (now < g_inst_next_) return;
            if (g_inst_key_step_ == 0) {
                inp.press_key(cfg.navigation_key);
                g_inst_key_step_ = 1;
                g_inst_next_ = now + kInstJoinGapMs;
            } else if (g_inst_key_step_ == 1) {
                inp.tap("w");
                g_inst_key_step_ = 2;
                g_inst_next_ = now + kInstWGapMs;
            } else {
                inp.tap("enter");
                g_inst_stage_ = 3;
                g_inst_t_ = now;
                g_inst_next_ = now + kInstEnterGapMs;
            }
            return;
        case 3: {
            // Wait for the character to spawn in a server other than the one
            // the hop left (job id changes with the server).
            status = "Instinct: waiting to spawn";
            if (now - g_inst_t_ >= kInstSpawnTimeoutMs) {
                trace("instinct: no spawn after %.0f s - hopping again",
                      (now - g_inst_t_) / 1000.0);
                instinct_start_hop(now);
                return;
            }
            if (now < g_inst_next_) return;
            if (!game.resolve()) return;
            const std::string job = game.job_id();
            const uint64_t ch = game.character();
            const uint64_t hum = ch ? game.humanoid() : 0;
            const float hp = (ch && hum) ? game.health(hum) : 0.0f;
            const auto pp = game.player_pos();
            const bool alive = pp.has_value() && ch != 0 && hp > 0.5f;
            if (!alive) return;
            if (!g_inst_old_job_.empty() && job == g_inst_old_job_) return;
            trace("instinct: spawned (job '%s', old '%s')", job.c_str(), g_inst_old_job_.c_str());
            g_inst_job_ = job;
            g_inst_stage_ = 4;
            g_inst_t_ = now;
            g_inst_lost_t_ = 0;
            return;
        }
        case 4:
            // 3 s after spawning: press E once and walk to the Bandit.
            if (now - g_inst_t_ < kInstPostSpawnMs) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "Instinct: spawned, pressing E in %.1fs",
                              static_cast<double>(kInstPostSpawnMs - (now - g_inst_t_)) / 1000.0);
                status = buf;
                return;
            }
            inp.tap("e");
            trace("instinct: pressed E - walking to the bandit");
            g_inst_stage_ = 5;
            g_inst_walk_t_ = now;
            g_esc_active_ = false;
            nav.detour_active = false;
            reset_stuck(now, 9999999.0);
            return;
        case 5: {
            // Walk to the Bandit spawn point closest to Spawn.
            if (!game.resolve()) {
                halt_input();
                release_move();
                status = "Instinct: waiting for the game";
                if (!g_inst_lost_t_) g_inst_lost_t_ = now;
                if (now - g_inst_lost_t_ >= kInstLostMs) {
                    trace("instinct: game unreadable while walking - hopping again");
                    instinct_start_hop(now);
                }
                return;
            }
            g_inst_lost_t_ = 0;
            const uint64_t ch = game.character();
            const uint64_t hum = ch ? game.humanoid() : 0;
            const float hp = (ch && hum) ? game.health(hum) : 0.0f;
            const auto pp_opt = game.player_pos();
            if (!ch || !pp_opt || hp <= 0.5f) {
                trace("instinct: died before reaching the bandit (hp %.1f) - hopping again", hp);
                instinct_start_hop(now);
                return;
            }
            const Vec3 pp = *pp_opt;
            char buffer[128];
            std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", pp.x, pp.y, pp.z);
            coords = buffer;
            status = "Instinct: walking to the bandit";
            const double dist = dist2d(kInstBanditX - pp.x, kInstBanditZ - pp.z);
            if (dist <= kInstArrive) {
                release_move();
                halt_input();
                g_inst_hp_ref_ = hp;
                g_inst_stage_ = 6;
                g_inst_t_ = now;
                status = "Instinct: standing at the bandit";
                trace("instinct: arrived at the bandit (%.1f studs, hp %.0f) - standing still",
                      dist, hp);
                return;
            }
            if (now - g_inst_walk_t_ >= kInstWalkTimeoutMs) {
                trace("instinct: could not reach the bandit in %.0f s (%.0f studs left) - hopping again",
                      (now - g_inst_walk_t_) / 1000.0, dist);
                instinct_start_hop(now);
                return;
            }
            const auto cam_opt = game.cam_basis();
            if (!cam_opt) {
                halt_input();
                status = "Instinct: cannot read camera";
                return;
            }
            const CamBasis cam = *cam_opt;
            if (!nav.obs_built && !nav.scan_active && now - nav.scan_retry_t > 3000) {
                nav.start_scan(pp.x, pp.z, now);
            } else if (nav.scan_active) {
                nav.scan_step();
                if (!nav.scan_active && nav.obs_built) {
                    const bool perf = cfg.performance_mode;
                    const auto mode =
                        perf ? ObstacleUpdateMode::Cached : ObstacleUpdateMode::Regenerate;
                    obstacle_ia_.generate(nav.obstacles, mode, pp.x, pp.y, pp.z, 1000.0,
                                          static_cast<double>(cfg.cache_distance_threshold));
                    nav.set_ia_obstacles(obstacle_ia_.obstacles());
                }
            } else if (nav.obs_built && now - nav.obs_built_t > 5000 &&
                       (std::fabs(pp.x - nav.scan_cx) > kScanRegion * 0.9 ||
                        std::fabs(pp.z - nav.scan_cz) > kScanRegion * 0.9)) {
                nav.obs_built = false;
            }
            navigate(&cam, kInstBanditX, kInstBanditZ, pp.x, pp.y, pp.z, dist, now);
            return;
        }
        case 6: {
            // Standing still at the Bandits with the Instinct dodges draining:
            // as soon as health drops the dodges are gone, so hop and repeat.
            if (!game.resolve()) {
                status = "Instinct: waiting for the game";
                if (!g_inst_lost_t_) g_inst_lost_t_ = now;
                if (now - g_inst_lost_t_ >= kInstLostMs) {
                    trace("instinct: game unreadable at the bandit - hopping again");
                    instinct_start_hop(now);
                }
                return;
            }
            g_inst_lost_t_ = 0;
            const uint64_t ch = game.character();
            const uint64_t hum = ch ? game.humanoid() : 0;
            const float hp = (ch && hum) ? game.health(hum) : 0.0f;
            const auto pp_opt = game.player_pos();
            char buffer[128];
            if (pp_opt) {
                std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", pp_opt->x, pp_opt->y,
                              pp_opt->z);
                coords = buffer;
            }
            if (!ch || !pp_opt || hp <= 0.5f) {
                trace("instinct: died at the bandit (hp %.1f) - hopping again", hp);
                instinct_start_hop(now);
                return;
            }
            const std::string job = game.job_id();
            if (!job.empty() && !g_inst_job_.empty() && job != g_inst_job_) {
                trace("instinct: server changed under the character ('%s' -> '%s') - hopping again",
                      g_inst_job_.c_str(), job.c_str());
                instinct_start_hop(now);
                return;
            }
            if (hp > g_inst_hp_ref_) g_inst_hp_ref_ = hp;
            std::snprintf(buffer, sizeof(buffer), "Instinct: standing at the bandit (HP %.0f)", hp);
            status = buffer;
            if (hp < g_inst_hp_ref_ - kInstHpDrop) {
                trace("instinct: health dropped %.2f -> %.2f - dodges gone, hopping again",
                      g_inst_hp_ref_, hp);
                instinct_start_hop(now);
                return;
            }
            return;
        }
        default:
            instinct_begin(now);
            return;
    }
}

void FarmBot::farm_tick() {
    if (!running_) return;
    const long long now = now_ms();
    // Instinct owns the whole run: it changes server on its own, so it also
    // has to keep running while the client reloads (game.attached() false).
    if (cfg.instinct) {
        if (g_farm_state_ == "wait") {
            if (now >= g_ready_at_) g_farm_state_ = "instinct";
            status = "Starting in 1s...";
            info = "Killed: " + std::to_string(g_kills_);
            return;
        }
        if (g_farm_state_ != "instinct") {
            // Enabled while another mode was running: drop it and start the
            // Instinct loop right away.
            halt_input();
            release_move();
            g_clicking_ = false;
            if (g_click_down_) {
                inp.click_up();
                g_click_down_ = false;
            }
            sea_reset();
            reset_gun();
            g_key_str_.clear();
            g_farm_state_ = "instinct";
            instinct_begin(now);
            return;
        }
        g_clicking_ = false;
        info = "Killed: " + std::to_string(g_kills_);
        instinct_tick(now);
        return;
    }
    if (g_farm_state_ == "instinct") {
        // Page toggled off mid-run: back to the normal farm.
        halt_input();
        release_move();
        instinct_reset();
        g_farm_state_ = "path";
        g_path_best_d_ = 1.0e9;
        g_path_best_i_ = 0;
        reset_stuck(now, 9999999.0);
    }
    if (!game.attached()) return;
    // Sea beasts owns the whole run: normal farm and materials are ignored.
    const bool sea_on = cfg.sea_beasts;
    // Material farming only runs if a material is chosen (None = nothing).
    const bool materials_on = !sea_on && cfg.farm_materials && cfg.materials_material != "None";
    // Sin grid horneado: navegar directo y esquivar obstaculos desde memoria
    // en todas las islas por igual. El grid horneado de Haunted Castle puede
    // estar desactualizado y causar chocones.
    om::set_enabled(false);
    if (!game.focused()) {
        halt_input();
        // Logged once in a while: "the macro does nothing" was this, and the
        // status line alone does not show up in the log.
        if (now - g_unfocus_t_ >= 3000) {
            g_unfocus_t_ = now;
            trace("farm: Roblox is not the foreground window - keys are not sent");
        }
        status = "Focus the Roblox window to move";
        return;
    }
    if (cfg.farm_materials && !sea_on && !materials_on) {
        halt_input();
        status = "No material selected";
        return;
    }
    if (!sea_on && g_farm_state_ == "sea-beasts") {
        // Page toggled off mid-route: back to the normal farm.
        halt_input();
        release_move();
        sea_reset();
        g_farm_state_ = "path";
        g_path_best_d_ = 1.0e9;
        g_path_best_i_ = 0;
        reset_stuck(now, 9999999.0);
    }
    if (g_farm_state_ == "wait") {
        if (now >= g_ready_at_) {
            if (sea_on) {
                sea_reset();
                g_farm_state_ = "sea-beasts";
            } else {
                if (cfg.buddha_fruit) do_buddha_equip();
                else equip_once();
                if (cfg.use_shiftlock) {
                    inp.tap("shift");
                    g_shift_done_ = true;
                    shift_done = true;
                }
                g_path_index_ = 1;
                g_path_best_d_ = 1.0e9;
                g_path_best_i_ = 0;
                nav.detour_active = false;
                nav.detour_attempt = 0;
                reset_stuck(now, 9999999.0);
                g_last_kill_t_ = now;
                g_farm_state_ = "path";
            }
        }
        status = "Starting in 1s...";
        info = "Killed: " + std::to_string(g_kills_);
        return;
    }
    const auto cam_opt = game.cam_basis();
    if (!cam_opt) {
        halt_input();
        status = "Cannot read camera";
        return;
    }
    const CamBasis cam = *cam_opt;
    const auto pp_opt = game.player_pos();
    const uint64_t ch = game.character();
    const uint64_t hum = ch ? game.humanoid() : 0;
    const float hp = (ch && hum) ? game.health(hum) : 0.0f;
    const bool alive = pp_opt.has_value() && ch != 0 && hp > 0.5f;
    const Vec3 pp = pp_opt ? *pp_opt : Vec3{0.0, 0.0, 0.0};
    // Auto V3 / V4, also while farming sea beasts.
    if (alive && cfg.auto_v3 && now - g_auto_v3_last_ >= 1000) {
        inp.press("t");
        g_auto_v3_last_ = now;
    }
    if (alive && cfg.auto_v4 && now - g_auto_v4_last_ >= 1000) {
        inp.press("y");
        g_auto_v4_last_ = now;
    }
    if (sea_on) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", pp.x, pp.y, pp.z);
        coords = buffer;
        status = "Sea beasts";
        info = "Killed: " + std::to_string(g_kills_);
        g_farm_state_ = "sea-beasts";
        g_clicking_ = false;
        boat_seated = game.seated();
        sea_beasts_tick(&cam, pp, now, alive);
        return;
    }
    if (materials_on && !alive && !g_materials_died_) {
        g_materials_died_ = true;
        g_clicking_ = false;
        halt_input();
        release_move();
    }
    if (materials_on && g_materials_died_) {
        // With materials there is no respawn: farming stops when dying.
        g_farm_state_ = "materials-dead";
        status = "Error: You died";
        halt_input();
        release_move();
        return;
    }
    if (!alive && g_farm_state_ != "respawn") {
        g_farm_state_ = "respawn";
        g_resp_t0_ = now;
        g_resp_j_ = false;
        g_resp_slot_ = false;
        halt_input();
    }
    if (materials_on && alive) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", pp.x, pp.y, pp.z);
        coords = buffer;
        status = "Farming " + cfg.materials_material;
        g_farm_state_ = "materials";
        materials_tick(&cam, pp, now);
        return;
    }
    if (g_farm_state_ == "respawn") {
        respawn_tick(now);
        status = "Respawning...";
        info = "Killed: " + std::to_string(g_kills_);
        return;
    }
    if (g_last_kill_t_ && now - g_last_kill_t_ >= kKillTimeoutMs && g_farm_state_ != "wait") {
        do_stuck_reset(now);
        status = "Stuck - resetting character";
        info = "Killed: " + std::to_string(g_kills_);
        return;
    }
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer), "Pos: %.1f, %.1f, %.1f", pp.x, pp.y, pp.z);
    status = buffer;
    std::snprintf(buffer, sizeof(buffer), "%.1f, %.1f, %.1f", pp.x, pp.y, pp.z);
    coords = buffer;
    info = "Killed: " + std::to_string(g_kills_);

    if (!nav.obs_built && !nav.scan_active && now - nav.scan_retry_t > 3000) {
        nav.start_scan(pp.x, pp.z, now);
    } else if (nav.scan_active) {
        nav.scan_step();
        // When the memory scan just completed, generate IA obstacle geometry
        // from the raw primitive reads and feed it to the navigator.
        if (!nav.scan_active && nav.obs_built) {
            const bool perf = cfg.performance_mode;
            const auto mode = perf ? ObstacleUpdateMode::Cached : ObstacleUpdateMode::Regenerate;
            obstacle_ia_.generate(nav.obstacles, mode, pp.x, pp.y, pp.z,
                                  1000.0, static_cast<double>(cfg.cache_distance_threshold));
            nav.set_ia_obstacles(obstacle_ia_.obstacles());
            // New obstacles detected: replan path toward current target if we have one
            if (g_farm_state_ == "patrol" || g_farm_state_ == "path") {
                // Replan will happen on next navigate() call via path_blocked check
            }
        }
    } else if (nav.obs_built && now - nav.obs_built_t > 5000 &&
               (std::fabs(pp.x - nav.scan_cx) > kScanRegion * 0.9 ||
                std::fabs(pp.z - nav.scan_cz) > kScanRegion * 0.9)) {
        nav.obs_built = false;
    }

    const std::string state = g_farm_state_;
    if (state == "path") {
        path_tick(&cam, pp, now);
        return;
    }
    if (is_quest_only(state)) {
        g_clicking_ = false;
        quest_tick(&cam, pp, now);
        return;
    }
    if (state == "patrol") {
        if (cfg.pickup_quest && g_kills_ - g_last_quest_kills_ >= cur_island().quest_kills) {
            nav.detour_active = false;
            reset_stuck(now, 9999999.0);
            g_last_kill_t_ = now;
            g_farm_state_ = "quest-in";
            return;
        }
        const std::vector<Enemy> enemies = game.demonic_souls(cur_island().npc_name);
        g_npc_total_ = static_cast<int>(enemies.size());
        const Enemy* tgt = select_target(enemies, pp.x, pp.y, pp.z);
        if (tgt) {
            const double dx = tgt->x - pp.x;
            const double dz = tgt->z - pp.z;
            const double dist = dist2d(dx, dz);
            g_target_dist_ = dist;
            g_target_hp_ = tgt->hp;
            if (tgt->hp > 0.5f && dist <= kPatrolEngage) {
                g_patrol_locked_inst_ = tgt->inst;
                g_prev_target_ = 0;
                g_farm_state_ = "patrol-lock";
                nav.detour_active = false;
                reset_stuck(now, dist);
                return;
            }
        }
        patrol_tick(&cam, pp, now);
        return;
    }
    if (state == "patrol-lock") {
        const std::vector<Enemy> enemies = game.demonic_souls(cur_island().npc_name);
        g_npc_total_ = static_cast<int>(enemies.size());
        const Enemy* tgt = nullptr;
        for (const auto& e : enemies) {
            if (e.inst == g_patrol_locked_inst_) {
                tgt = &e;
                break;
            }
        }
        if (!tgt || tgt->hp <= 0.1f) {
            reset_gun();
            ++g_kills_;
            g_last_kill_t_ = now;
            g_patrol_locked_inst_ = 0;
            g_prev_target_ = 0;
            ++g_patrol_index_;
            if (g_patrol_index_ > g_patrol_count_) g_patrol_index_ = 1;
            g_patrol_wp_t_ = now;
            g_farm_state_ = "patrol";
            reset_stuck(now, 9999999.0);
            g_clicking_ = false;
            info = "Killed: " + std::to_string(g_kills_);
            return;
        }
        const double dx = tgt->x - pp.x;
        const double dz = tgt->z - pp.z;
        const double dist = dist2d(dx, dz);
        g_target_dist_ = dist;
        g_target_hp_ = tgt->hp;
        if (pursue_expired(tgt->inst, dist, now)) {
            abandon_target(tgt->inst, now);
            reset_gun();
            g_patrol_locked_inst_ = 0;
            ++g_patrol_index_;
            if (g_patrol_index_ > g_patrol_count_) g_patrol_index_ = 1;
            g_patrol_wp_t_ = now;
            g_farm_state_ = "patrol";
            nav.detour_active = false;
            g_esc_active_ = false;
            reset_stuck(now, 9999999.0);
            release_move();
            g_clicking_ = false;
            return;
        }
        navigate(&cam, tgt->x, tgt->z, pp.x, pp.y, pp.z, dist, now);
        const bool in_range = dist <= kAttackRange;
        maybe_gun(tgt, in_range, now);
        g_clicking_ = in_range && click_ok();
        return;
    }

    const std::vector<Enemy> enemies = game.demonic_souls(cur_island().npc_name);
    g_npc_total_ = static_cast<int>(enemies.size());
    const Enemy* tgt = select_target(enemies, pp.x, pp.y, pp.z);
    if (!tgt) {
        g_farm_state_ = "idle";
        halt_input();
        reset_gun();
        return;
    }
    const double dx = tgt->x - pp.x;
    const double dz = tgt->z - pp.z;
    const double dist = dist2d(dx, dz);
    g_target_dist_ = dist;
    g_target_hp_ = tgt->hp;
    if (pursue_expired(tgt->inst, dist, now) && dist > kAttackRange) {
        abandon_target(tgt->inst, now);
        g_farm_state_ = "patrol";
        nav.detour_active = false;
        g_esc_active_ = false;
        reset_stuck(now, 9999999.0);
        release_move();
        g_clicking_ = false;
        return;
    }
    if (tgt->inst != g_prev_target_ || g_farm_state_ != "move") reset_stuck(now, dist);
    g_prev_target_ = tgt->inst;
    bool clicking = false;
    if (dist > kAttackRange && tgt->hp > 0.5f) {
        g_farm_state_ = "move";
        navigate(&cam, tgt->x, tgt->z, pp.x, pp.y, pp.z, dist, now);
    } else if (tgt->hp > 0.5f) {
        g_farm_state_ = "fight";
        reset_stuck(now, dist);
        if (dist > 5) move_toward(&cam, tgt->x, tgt->z, pp.x, pp.y, pp.z, dist);
        else release_move();
        maybe_gun(tgt, true, now);
        clicking = click_ok();
    } else {
        g_farm_state_ = "move";
        reset_stuck(now, dist);
    }
    g_clicking_ = clicking;
}

} // namespace af
