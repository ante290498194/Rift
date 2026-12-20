#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <windows.h>
#include <unordered_map>
#include <vector>

#include "core/boat_model.h"
#include "core/config.h"
#include "core/game.h"
#include "core/input.h"
#include "core/island.h"
#include "core/navigator.h"
#include "core/obstacle_ia.h"

namespace af {

// Text shared between the bot thread and the UI thread. A plain std::string
// cannot be read on one thread while the other assigns it: the reader can copy
// it in the middle of an assignment and the CRT aborts the whole macro.
class SyncText {
public:
    SyncText() = default;
    SyncText(const char* text) : text_(text ? text : "") {}

    SyncText& operator=(const char* text) {
        std::lock_guard<std::mutex> lock(mu_);
        text_ = text ? text : "";
        return *this;
    }
    SyncText& operator=(const std::string& text) {
        std::lock_guard<std::mutex> lock(mu_);
        text_ = text;
        return *this;
    }
    std::string get() const {
        std::lock_guard<std::mutex> lock(mu_);
        return text_;
    }

private:
    mutable std::mutex mu_;
    std::string text_;
};

class FarmBot {
public:
    FarmBot(Game& game, Navigator& navigator, Input& input, Config& config);
    ~FarmBot();

    void start();
    void halt();

    void toggle();
    bool running() const { return running_; }

    // Client chosen in the picker: the next start attaches to this pid instead
    // of whichever Roblox the process list returns first.
    void select_instance(uint32_t pid, const std::string& user);
    uint32_t target_pid() const { return sel_pid_; }

    std::string uptime_str() const;
    std::string action_name() const;
    // action_name() of the last tick, published for the overlay: the overlay
    // runs on the UI thread and must not read the worker's state strings.
    SyncText action_text{"Idle"};
    // Client the run is locked to, shown under the watermark.
    SyncText instance_label{"Auto"};

    void reset_gun();

    // State read by the UI.
    int kills() const { return g_kills_; }
    // Restores the counter after a full macro restart (F7).
    void set_kills(int v) { g_kills_ = v; }
    SyncText status;
    std::string coords = "0.0, 0.0, 0.0";
    std::string info = "Killed: 0";
    bool shift_done = false;

    // Boat detection shown on the Sea beasts page.
    SyncText boat_name{"No boat detected"};
    SyncText boat_seat{"-"};
    SyncText boat_coords{"-"};
    SyncText boat_dist{"-"};
    bool boat_seated = false;
    int boat_jumps = 0;
    int boat_jumps_max = 7;
    // Movement keys the bot is holding right now (shown on the boat card).
    SyncText held_keys{"-"};
    // Measured boat physics (speed, acceleration, turning, hull and the map
    // around it), published for the Boat card.
    SyncText boat_speed{"Speed: -"};
    SyncText boat_turn{"Turn: -"};
    SyncText boat_hull{"Hull: -"};
    SyncText boat_obst{"Obstacles: -"};
    SyncText boat_cmd{"Cmd: -"};
    // One-shot scan used by the "Scan boat" button while the bot is stopped.
    void scan_boat_now();

    Game& game;
    Navigator& nav;
    Input& inp;
    Config& cfg;
    ObstacleIA obstacle_ia_;  // IA-generated obstacle geometry from memory reads

    // Current waypoint of the patrol (for the overlay minimap).
    std::optional<Vec3> current_patrol_wp() const;

private:
    static DWORD WINAPI worker_entry(LPVOID self);
    void worker();
    void reset();
    void farm_tick();
    void materials_tick(const CamBasis* cam, const Vec3& pp, long long now);
    // Fixed Tiki island route of the Sea beasts page (reset, walk, jumps,
    // one dash, click and the navigation key sequence).
    void sea_beasts_tick(const CamBasis* cam, const Vec3& pp, long long now, bool alive);
    void sea_walk(const CamBasis* cam, const Vec3& pp, long long now, double tx, double tz,
                  bool allow_dash);
    void sea_next_waypoint(long long now);
    // Full reset of the character (J + Esc / R / Enter): used by the Sea beasts
    // run and by the Underwater entry when the macro starts far from its point.
    void reset_character();
    void sea_keys_tick(long long now);
    void sea_reset();
    // Boat detection / boarding: find the purchased boat seat in the Workspace,
    // walk to it (chaining jumps, max 11 per air chain) and sit on it.
    void sea_scan_boat(const Vec3& pp);
    void sea_board_tick(const CamBasis* cam, const Vec3& pp, long long now);
    void sea_leave_tick(const Vec3& pp, long long now);
    // Out of the port: brake with W+S, then sail straight and steer away from
    // the rocks, and react to the sea events (Terror Shark / sea beasts).
    void sea_sail_tick(const Vec3& pp, long long now);
    // Reads Workspace.SeaBeasts / Workspace.Enemies. Returns true when a sea
    // beast has to be fought right now (the target is left in g_sea_beast_).
    bool sea_event_scan(const Vec3& pp, long long now);
    // Fight: get off the boat, jump out to the side, swim to the hitbox, look
    // down, shift lock and alternate the Blox Fruit (slot 2, Z held two
    // seconds) with the fighting style (slot 1, everything instant) until it
    // dies.
    void sea_fight_tick(const CamBasis* cam, const Vec3& pp, long long now);
    // True when the character sits on a seat that is not the driver seat.
    bool sea_wrong_seat(const Vec3& pp, long long now);
    // Full restart of the Sea beasts run: J (reset character) and back to the
    // start of the stage machine.
    void sea_restart(long long now);
    // True while the boat of the run still exists. A sunk boat leaves a seat
    // handle that keeps reading its old numbers, which made the character walk
    // to (and jump at) a boat that was not there any more: the seat has to be
    // found again in the live Workspace. Called now and then from the boarding
    // and sailing ticks; when the boat is gone the run is restarted and true is
    // returned so the caller stops.
    bool boat_check(const Vec3& pp, long long now);
    // Instinct: hop servers with the deeplink, wait, join, walk to the Bandit
    // NPC of Starter Island and stand still draining the Instinct dodges.
    // Health dropping, dying or losing the character hops to a new server.
    void instinct_reset();
    void instinct_begin(long long now);
    void instinct_start_hop(long long now);
    void instinct_tick(long long now);
    // Holds exactly the requested movement keys (W+S needs both at once).
    void hold_keys(bool w, bool s, bool a, bool d);
    // Boat physics: binds the hull, advances the obstacle scan, measures the
    // dynamics and publishes the numbers shown on the Boat card.
    void boat_update(const Vec3& pp, long long now, bool have_bow, double hx, double hz);
    void boat_info(const DriveCommand& cmd);
    void click_timer();

    const IslandDef& cur_island() const;
// Name of the NPC to attack when material farming is active.
// Name of the NPC to attack when material farming is active.
    std::string materials_npc_name() const;
    // Ruta de posiciones de NPC del material seleccionado.
    const std::vector<Vec3>& materials_route() const;
    std::string mode_slot_key() const;
    void equip_once();
    void do_buddha_equip();
    bool maybe_gun(const Enemy* tgt, bool in_range, long long now);
    bool click_ok() const;
    int check_stuck(long long now, double dist);
    void reset_stuck(long long now, double dist);
    void release_move();
    // inp.stop() releases the keys in the input layer: this also forgets them
    // here, or apply_move would believe W is still held and never press it again.
    void halt_input();
    void apply_move(double f, double r);
    void move_toward(const CamBasis* cam, double tx, double tz, double px, double py, double pz,
                     double dist);
    void start_detour(double px, double py, double pz, double tx, double tz, double dist,
                      long long now);
    bool detour_move(const CamBasis* cam, double px, double py, double pz, long long now);
    void navigate(const CamBasis* cam, double tx, double tz, double px, double py, double pz,
                  double dist, long long now);
    void maybe_dash(double dist, long long now);
    bool jam_detect(double px, double pz, double dist, long long now);
    void start_wall_escape(double px, double py, double pz, double tx, double tz, double dist,
                           long long now);
    void esc_move(const CamBasis* cam, double px, double py, double pz, long long now);
    void path_tick(const CamBasis* cam, const Vec3& pp, long long now);
    // Underwater climb step: two quick jumps and a dash toward the island's
    // jump_dash point. Returns true while the manoeuvre is still running.
    bool jump_dash_tick(const CamBasis* cam, const Vec3& pp, long long now);
    void patrol_tick(const CamBasis* cam, const Vec3& pp, long long now);
    void quest_tick(const CamBasis* cam, const Vec3& pp, long long now);
    const Enemy* select_target(const std::vector<Enemy>& enemies, double px, double py, double pz);
    bool pursue_expired(uint64_t inst, double dist, long long now);
    void abandon_target(uint64_t inst, long long now);
    void do_stuck_reset(long long now);
    void respawn_tick(long long now);

    HANDLE thread_ = nullptr;
    bool halt_ = false;
    bool running_ = false;
    uint32_t sel_pid_ = 0;
    std::string sel_user_;
    long long next_tick_ = 0;
    long long next_click_ = 0;

    std::string g_farm_state_ = "idle";
    uint64_t g_target_ = 0;
    uint64_t g_prev_target_ = 0;
    double g_stuck_d0_ = 0.0;
    long long g_stuck_t0_ = 0;
    int g_stuck_cnt_ = 0;
    bool g_clicking_ = false;
    bool g_click_down_ = false;
    long long g_last_dash_ = 0;
    long long g_resp_t0_ = 0;
    bool g_resp_j_ = false;
    bool g_resp_slot_ = false;
    int g_path_index_ = 3;
    // Underwater entry: the "reset if far" check runs once when the macro starts
    // (path entry), then the climb step has its own timer.
    bool g_pre_reset_pending_ = false;
    int g_jump_dash_step_ = 0; // 0 off, 1 jump, 2 jump, 3 dash, 4 drift
    long long g_jump_dash_t_ = 0;
    // Closest distance seen to the current pre-route waypoint (and which one):
    // getting closer keeps the kill watchdog quiet on very long legs.
    double g_path_best_d_ = 1.0e9;
    int g_path_best_i_ = 0;
    std::vector<Vec3> g_patrol_;
    int g_patrol_count_ = 0;
    int g_patrol_index_ = 1;
    long long g_patrol_wp_t_ = 0;
    uint64_t g_patrol_locked_inst_ = 0;
    std::unordered_map<uint64_t, long long> g_blacklist_;
    void cleanup_blacklist(long long now);
    uint64_t g_pursue_inst_ = 0;
    long long g_pursue_t0_ = 0;
    double g_pursue_best_ = 1.0e9;
    int g_kills_ = 0;
    long long g_last_kill_t_ = 0;
    long long g_start_t0_ = 0;
    long long g_ready_at_ = 0;
    bool g_shift_done_ = false;
    long long g_auto_v3_last_ = 0;
    long long g_auto_v4_last_ = 0;
    int g_last_quest_kills_ = 0;
    long long g_quest_t_ = 0;
    int g_quest_step_ = 0;
    int g_mastery_phase_ = 0; // 0 none, 1 gun, 2 fruit
    long long g_gun_shot_ = 0;
    int g_npc_total_ = 0;
    double g_target_dist_ = 0.0;
    double g_target_hp_ = 0.0;
    double g_sm_f_ = 0.0;
    double g_sm_r_ = 0.0;
    long long g_detour_cd_ = 0;
    std::unordered_map<std::string, bool> g_held_;
    // Counts apply_move calls to re-send the held keys now and then.
    int g_key_resend_ = 0;
    bool g_moving_ = false;
    long long g_jam_t_ = 0;
    double g_jam_px_ = 0.0;
    double g_jam_pz_ = 0.0;
    int g_jam_cnt_ = 0;
    bool g_esc_active_ = false;
    int g_esc_side_ = 1;
    double g_esc_x_ = 0.0;
    double g_esc_z_ = 0.0;
    double g_esc_tx_ = 0.0;
    double g_esc_tz_ = 0.0;
    long long g_esc_t0_ = 0;
    long long g_esc_abs_t_ = 0;
    long long g_esc_last_t_ = 0;
    double g_esc_px_ = 0.0;
    double g_esc_pz_ = 0.0;

    // Materials farming state
    int g_materials_index_ = 0;
    bool g_materials_died_ = false;

    // Sea beasts state.
    int g_sea_stage_ = 0; // 0 off, 1 reset, 2 spawn wait, 3 route, 4 jumps,
                          // 5 climb, 6 final walk, 7 click, 8 keys, 9 find boat,
                          // 10 dead, 11 boarding, 12 on boat + leaving port,
                          // 13 W+S brake, 14 sailing (rock avoiding),
                          // 15 get off the boat, 16 jumps + dashes to the side,
                          // 17 swim to the beast, 18 equip / camera / shift lock,
                          // 19 attack pattern
    // Watchdog for the walking and boarding stages: no movement at all for a
    // minute means the run is wedged and is restarted.
    long long g_sea_progress_t_ = 0;
    double g_sea_progress_px_ = 0.0;
    double g_sea_progress_pz_ = 0.0;
    long long g_sea_brake_t_ = 0; // stage 13 timer
    // Sailing heading, kept while the rocks push the boat to either side.
    double g_sea_dir_x_ = 0.0;
    double g_sea_dir_z_ = 0.0;
    // Heading the boat has when it spawns at the port. It is the line the boat
    // is put back on after getting unstuck and after every dodge, so it
    // crosses the sea the same way instead of drifting off rock by rock.
    double g_sea_spawn_x_ = 0.0;
    double g_sea_spawn_z_ = 0.0;
    bool g_sea_spawn_ok_ = false;
    // Where the port line was crossed: while the hull is still this close to
    // it, a boat that gets stuck may only come out with W+D, never W+A.
    double g_sea_exit_x_ = 0.0;
    double g_sea_exit_z_ = 0.0;
    bool g_sea_exit_ok_ = false;
    // Leash: true while the boat is farther than the allowed distance from the
    // edge it left from, so the course is bent back instead of crossing the
    // middle of the sea.
    bool g_sea_leash_ = false;
    // Hull parked on station just off the port: no throttle, no boat dodges.
    bool g_sea_hold_ = false;
    // Fixed hold point of the sail stage (chosen once, past the port exit).
    bool g_sea_station_ok_ = false;
    double g_sea_station_x_ = 0.0;
    double g_sea_station_z_ = 0.0;
    // Cruise circle around that station: angle of the moving target, when it was
    // last advanced, and the way round (kept for the whole run).
    double g_sea_orbit_a_ = 0.0;
    long long g_sea_orbit_t_ = 0;
    double g_sea_orbit_dir_ = 1.0;
    // Port exit: once W+A is dropped because the boat is already level with the
    // line, the hull is turned back onto the rotation it spawned with pressing
    // W+D. Pressing W alone there drove it straight into the wall.
    // g_port_align_done_ limits it to one turn per exit.
    bool g_port_align_ = false;
    bool g_port_align_done_ = false;
    // Sea events: current target hitbox and the fight state.
    uint64_t g_sea_beast_ = 0;
    double g_sea_beast_x_ = 0.0;
    double g_sea_beast_z_ = 0.0;
    double g_sea_beast_y_ = 0.0;
    long long g_sea_event_t_ = 0;
    long long g_sea_fight_t_ = 0;
    int g_sea_fight_step_ = 0;
    int g_sea_jump_n_ = 0;
    long long g_sea_dash_t_ = 0;
    int g_sea_atk_step_ = 0;
    long long g_sea_atk_t_ = 0;
    // Tool the abilities are being fired from: 2 = Blox Fruit (Z held two
    // seconds), 1 = fighting style (everything instant). The loop alternates.
    int g_sea_atk_slot_ = 2;
    int g_sea_beast_kills_ = 0;
    long long g_sea_seat_check_t_ = 0;
    // Hitbox part (MeshPart / HumanoidRootPart) of the beast being fought.
    uint64_t g_sea_beast_hit_ = 0;
    // True while the beast cannot be read (it hides): the last centre is kept
    // and the character waits there until it shows up again.
    bool g_sea_beast_hidden_ = false;
    // Set once the port line is crossed: boarding again after a fight (or
    // after being knocked into the water) goes straight back to sailing
    // instead of repeating the port exit manoeuvre.
    bool g_sea_at_sea_ = false;
    // Fight setup that is done once per fight: shift lock on when the beast
    // spawns, the fruit equipped on the first approach.
    bool g_sea_shift_on_ = false;
    // Slot whose tool is out right now (0 = none): 1 fighting style, 2 Blox
    // Fruit. A hotbar key is only tapped when the tool has to change, tapping
    // the slot that is already out would unequip it.
    int g_sea_atk_out_ = 0;
    // Timer of "no boat under the character" while sailing.
    long long g_sea_off_t_ = 0;
    // Rock escape while sailing: 0 none, 1 stopping, 2 backing up.
    int g_sail_esc_ = 0;
    long long g_sail_esc_t_ = 0;
    long long g_sail_stuck_t_ = 0;   // course blocked at point blank range
    int g_sail_esc_n_ = 0;           // escapes without moving anywhere
    double g_sail_esc_px_ = 0.0;
    double g_sail_esc_pz_ = 0.0;
    // Forced turn away from whatever stopped the hull, right after a reverse.
    long long g_sail_force_t_ = 0;
    double g_sail_force_side_ = 1.0;
    // Side of the dodge, kept for the whole manoeuvre: -1 left, +1 right,
    // 0 undecided (the next blocked course picks one).
    int g_sail_side_ = 0;
    // Last heading that could be read (bow or velocity), used while the boat is
    // stopped or the bow read fails, so the wheel never thinks it is aligned.
    double g_sail_head_ = 0.0;
    bool g_sail_head_ok_ = false;
    // Boats spawning in the sea: 1 while dodging one, and the side taken.
    int g_sail_boat_ev_ = 0;
    double g_sail_boat_side_ = 1.0;
    long long g_sail_boat_ev_t_ = 0;
    long long g_sail_boat_scan_t_ = 0;
    std::vector<uint64_t> g_sail_boats_;   // boats already seen in Workspace.Boats
    // Boat liveness: the seat handle is checked against the live Workspace now
    // and then, and two misses in a row mean the boat is gone for good.
    long long g_sea_alive_t_ = 0;
    int g_sea_alive_miss_ = 0;
    // How many times the reset was pressed again because the character was
    // still dead (the menu sequence can be missed while a screen is open).
    int g_sea_resp_tries_ = 0;
    // Watchdog: the stage being watched and how long the character has not
    // moved a single stud while it should be walking / boarding.
    int g_sea_wd_stage_ = -1;
    long long g_sea_idle_t_ = 0;
    double g_sea_idle_px_ = 0.0;
    double g_sea_idle_pz_ = 0.0;
    int g_sea_index_ = 0;
    int g_sea_jumps_ = 0;
    int g_sea_key_step_ = 0;
    bool g_sea_dash_used_ = false;
    long long g_sea_t_ = 0;
    long long g_sea_next_ = 0;
    long long g_sea_wp_t_ = 0;
    long long g_sea_prog_t_ = 0;
    double g_sea_best_ = 1.0e9;
    // Unstick while walking between waypoints: slide around a rock, then back
    // off, instead of standing still and jumping.
    long long g_sea_unstick_until_ = 0;
    int g_sea_unstick_mode_ = 0; // 0 none, 1 slide around, 2 back off
    int g_sea_unstick_side_ = 1;
    int g_sea_unstick_step_ = 0;
    uint64_t g_sea_seat_ = 0;
    // Model that owns the seat: the hull and the parts are read from it.
    uint64_t g_sea_boat_model_ = 0;
    double g_sea_seat_x_ = 0.0;
    double g_sea_seat_y_ = 0.0;
    double g_sea_seat_z_ = 0.0;
    // Boat physics shared with the Boat card.
    BoatModel g_boat_;
    ObstacleMap g_obstacles_;
    double g_boat_thr_ = 0.0;
    double g_boat_steer_ = 0.0;
    long long g_boat_stuck_t_ = 0;
    // Port exit manoeuvre: 0 = W+A, 1 = 1 s cooldown, 2 = S for 1 s,
    // 3 = 1 s cooldown, 4 = W plus the wheel to the line.
    int g_boat_phase_ = 0;
    long long g_boat_phase_t_ = 0;
    // Phase 4 controller: the beaching check and the reverse burst. The wheel
    // is only ever A, never D.
    double g_goal_px_ = 0.0;
    double g_goal_pz_ = 0.0;
    long long g_goal_stuck_t_ = 0;
    long long g_goal_rev_until_ = 0;
    // Trace bookkeeping (AutoFarm.log next to the exe).
    int g_trace_stage_ = -1;
    long long g_trace_t_ = 0;
    // Last time "Roblox is not focused" was logged.
    long long g_unfocus_t_ = 0;
    std::string g_key_str_;
    long long g_sea_scan_t_ = 0;
    // Boat search after the purchase: how long it has been looking and how
    // many times the dealer was clicked again because nothing appeared.
    long long g_sea_boat_wait_t_ = 0;
    int g_sea_boat_tries_ = 0;
    // Consecutive failed reads of the seat part: one bad read is not a lost boat.
    int g_sea_seat_miss_ = 0;
    long long g_sea_jump_t_ = 0;
    int g_sea_jump_chain_ = 0;
    int g_sea_board_tries_ = 0;
    long long g_sea_water_t_ = 0;
    // Boats that already existed before the purchase: the new one is preferred.
    std::vector<uint64_t> g_sea_old_seats_;
    // Boarding phases: 0 walk to the stern (60 studs behind the seat, using
    // the seat's LookVector), 1 ten jumps in the air, 2 dash toward the seat,
    // 3 walk to the seat, 4 seat.
    int g_sea_phase_ = 0;
    double g_sea_back_x_ = 0.0;
    double g_sea_back_z_ = 0.0;
    int g_sea_back_try_ = 0;
    // When the current walk to the stern started: over a minute without
    // arriving resets the run.
    long long g_sea_back_t_ = 0;
    int g_sea_deck_dash_ = 0;
    double g_sea_deck_best_ = 1.0e9;
    long long g_sea_deck_t_ = 0;
    int g_sea_strafe_ = 0;
    long long g_sea_strafe_t_ = 0;
    int g_sea_deck_stalls_ = 0;
    // Leaving the port: drive the boat across the A-B line, backing up when
    // a wall blocks it.
    bool g_sea_leave_init_ = false;
    double g_sea_leave_x_ = 0.0;
    double g_sea_leave_z_ = 0.0;
    double g_sea_leave_side_ = 0.0;
    // Hull position at the last progress window: not moving at all is what
    // counts as stuck, not "not getting closer" (it turns away first).
    double g_sea_leave_px_ = 0.0;
    double g_sea_leave_pz_ = 0.0;
    long long g_sea_leave_t_ = 0;
    long long g_sea_rev_until_ = 0;
    long long g_sea_sit_lost_t_ = 0;
    // Seated detection while boarding: how long the character's XZ has been
    // pinned on the seat, and whether the seat itself is travelling.
    long long g_sea_sit_near_t_ = 0;
    double g_sea_seat_px_ = 0.0;
    double g_sea_seat_pz_ = 0.0;
    long long g_sea_seat_move_t_ = 0;
    double g_sea_leave_bias_ = 0.0;
    int g_sea_turn_side_ = 1;
    int g_sea_turn_flips_ = 0;
    // Side of the wheel used while advancing (-1 = A, +1 = D): backing off the
    // wall keeps the same side, so it reverses with S plus the same A/D.
    int g_sea_steer_side_ = 0;

    // Instinct state.
    int g_inst_stage_ = 0; // 0 off, 1 wait after deeplink, 2 keys, 3 spawn wait,
                           // 4 3 s after spawn + E, 5 walk to the Bandit, 6 monitor
    long long g_inst_t_ = 0;
    long long g_inst_next_ = 0;
    long long g_inst_walk_t_ = 0;
    long long g_inst_focus_t_ = 0;
    long long g_inst_unfocus_t_ = 0;
    long long g_inst_lost_t_ = 0;
    int g_inst_key_step_ = 0;
    int g_inst_hop_ = 0;
    int g_inst_trace_stage_ = -1;
    std::string g_inst_old_job_; // server being left
    std::string g_inst_job_;     // server spawned in
    float g_inst_hp_ref_ = 0.0f; // highest health seen standing at the Bandit
};

} // namespace af
