#pragma once

#include <string>
#include <vector>

#include "core/vec3.h"

namespace af {

struct Config {
    bool use_shiftlock = false;
    bool auto_v3 = false;
    bool auto_v4 = false;
    bool pickup_quest = false;
    bool gun_mastery = false;
    int gun_threshold = 50;
    bool fruit_mastery = false;
    int fruit_threshold = 50;
    bool fruit_click = true;
    bool buddha_fruit = false;
    std::string gun_keys = "zx";
    std::string fruit_keys = "zx";
    std::string navigation_key = "ç";
    std::string tool = "Melee";
    std::string island = "Haunted Castle (Sea 3)";

    // Materials farming
    bool farm_materials = false;
    std::string materials_material = "Leather and Scrap Metal";
    // Always holds the seven NPC slots (seven zeros when there is no config
    // file yet): save() and the materials route index it directly.
    std::vector<Vec3> materials_npcs;

    // Sea beasts route (Tiki island). When enabled the macro resets the
    // character and walks the fixed route instead of the normal farm.
    bool sea_beasts = false;
    // Instinct route: hop servers, walk to the Bandit NPC of Starter Island
    // and stand still while the Instinct dodges drain.
    bool instinct = false;
    // Seconds the macro waits after changing server before joining.
    int instinct_wait_time = 30;
    // Boats the player already owns. Each one takes a row of its own in the
    // buy-boat list, so every owned boat adds one W to the navigation key
    // sequence (saved together as the OwnedBoats bit mask).
    bool owned_lantern = false;
    bool owned_sleigh = false;
    // Obstacle IA update mode: Regenerate (fresh geometry every scan) or
    // Cached (reuse until player moves past threshold, for lower CPU usage).
    bool performance_mode = false;
    // Distance in studs the player must move before cached obstacle geometry
    // is regenerated (only used when performance_mode is true).
    int cache_distance_threshold = 20;

    // Discord webhook: whether to send the macro status periodically.
    bool discord_enabled = false;
    // Webhook URL provided by the user.
    std::string discord_webhook_url;
    // Interval between posts, in minutes (minimum 1).
    int discord_interval_min = 5;
    // Attach a screenshot of the game window to webhook cards.
    bool discord_screenshots = true;

    // Session overlay: live money and level shown while the macro runs. The
    // user can type them in the overlay today; a memory reader can keep them
    // updated later through these same fields.
    long long overlay_money = 0;
    int overlay_level = 1;
    // Last overlay position in screen pixels ((-1, -1) = auto top-right corner).
    int overlay_x = -1;
    int overlay_y = -1;
    // Screen regions (physical pixels) the OCR reads while the macro runs.
    // A width or height of 0 means the region is not configured yet.
    int overlay_money_x = 0, overlay_money_y = 0, overlay_money_w = 0, overlay_money_h = 0;
    int overlay_level_x = 0, overlay_level_y = 0, overlay_level_w = 0, overlay_level_h = 0;
    // Keep the overlay values updated from the screen.
    bool overlay_ocr = true;

    Config();

    void load();
    void save() const;

    static std::string file_path();
};

// Turns ImGui's spelling of a key ("Backslash", "Semicolon") into the character
// the key writes ("\\", ";"), lowercases letters and leaves other key names
// ("Tab", "F5", "Space") untouched. The navigation key is stored with this so
// the box shows the symbol and the macro presses the key instead of typing it.
std::string nav_key_symbol(std::string name);

} // namespace af
