#include "core/config.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "core/memory.h"
#include "core/island.h"

namespace af {

namespace {

std::string base_dir() {
// %APPDATA%\Rift\  (can be written without administrator privileges,
//  unlike C:\Program Files\ where the installer installs)
    if (const char* appdata = std::getenv("APPDATA")) {
        std::string p = appdata;
        p += "\\Rift";
        CreateDirectoryA(p.c_str(), nullptr);
        return p;
    }
    // Fallback: executable directory
    wchar_t buffer[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer, len);
    const auto slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash);
    return af::to_utf8(path);
}

bool iequals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (tolower(static_cast<unsigned char>(a[i])) !=
            tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

std::string sanitize_keys(const std::string& in) {
    std::string out;
    for (char raw : in) {
        const char ch = static_cast<char>(tolower(static_cast<unsigned char>(raw)));
        if (ch == 'l') {
            if (out.find('l') == std::string::npos) out += 'l';
            continue;
        }
        if (!std::strchr("zxcvf", ch)) continue;
        if (out.find(ch) == std::string::npos) out += ch;
    }
    return out;
}

} // namespace

Config::Config() { load(); }

std::string Config::file_path() {
    static const std::string path = base_dir() + "\\blox_farm_config.ini";
    return path;
}

std::string nav_key_symbol(std::string name) {
    for (char& ch : name) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    struct entry { const char* name; const char* symbol; };
    // Punctuation is saved as the character itself: the config keeps "\" and
    // not "backslash" (which the macro then typed into the game as a word).
    static const entry symbols[] = {
        {"backslash", "\\"}, {"slash", "/"}, {"semicolon", ";"},
        {"apostrophe", "'"}, {"comma", ","}, {"period", "."},
        {"minus", "-"}, {"equal", "="}, {"leftbracket", "["},
        {"rightbracket", "]"}, {"graveaccent", "`"},
    };
    for (const entry& e : symbols) {
        if (name == e.name) return e.symbol;
    }
    return name;
}

void Config::load() {
    // The seven NPC slots always exist, even before any config file is written:
    // save() and the materials route index them directly, and with no file on
    // disk the early returns below used to leave the vector empty, so the first
    // toggle (which saves the config) read past its end and crashed the macro.
    materials_npcs.assign(7, Vec3{0.0, 0.0, 0.0});
    std::ifstream file(file_path());
    if (!file.is_open()) return;

    std::vector<std::string> section;
    bool in_farm = false;
    std::string raw;
    while (std::getline(file, raw)) {
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        const std::string line = trim(raw);
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            in_farm = iequals(line.substr(1, line.size() - 2), "Farm");
            continue;
        }
        if (in_farm && !line.empty() && line.front() != ';' && line.front() != '#') {
            section.push_back(line);
        }
    }
    if (section.empty()) return;

    auto get_value = [&](const std::string& key) -> const std::string* {
        for (const auto& line : section) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            if (!iequals(trim(line.substr(0, eq)), key)) continue;
            static std::string value;
            value = trim(line.substr(eq + 1));
            return &value;
        }
        return nullptr;
    };
    auto get_int = [&](const std::string& key, int fallback) {
        const std::string* value = get_value(key);
        if (!value) return fallback;
        char* end = nullptr;
        const long parsed = std::strtol(value->c_str(), &end, 10);
        if (end == value->c_str()) return fallback;
        return static_cast<int>(parsed);
    };
    auto get_ll = [&](const std::string& key, long long fallback) {
        const std::string* value = get_value(key);
        if (!value) return fallback;
        char* end = nullptr;
        const long long parsed = std::strtoll(value->c_str(), &end, 10);
        if (end == value->c_str()) return fallback;
        return parsed;
    };
    auto get_string = [&](const std::string& key, const std::string& fallback) {
        const std::string* value = get_value(key);
        return value ? *value : fallback;
    };

    use_shiftlock = get_int("UseShiftlock", 0) != 0;
    auto_v3 = get_int("AutoV3", 0) != 0;
    auto_v4 = get_int("AutoV4", 0) != 0;
    pickup_quest = get_int("PickUpQuest", 0) != 0;
    gun_mastery = get_int("GunMastery", 0) != 0;
    const int threshold = get_int("GunThreshold", 50);
    gun_threshold = (threshold >= 1 && threshold <= 99) ? threshold : 50;
    fruit_mastery = get_int("FruitMastery", 0) != 0;
    const int fruit_thr = get_int("FruitThreshold", 50);
    fruit_threshold = (fruit_thr >= 1 && fruit_thr <= 99) ? fruit_thr : 50;
    buddha_fruit = get_int("BuddhaFruit", 0) != 0;
    gun_keys = sanitize_keys(get_string("GunKeys", "zx"));
    fruit_keys = sanitize_keys(get_string("FruitKeys", "zx"));
    const std::string nav = trim(get_string("NavigationKey", "ç"));
    // Saved values from older builds can hold "backslash" instead of "\":
    // the conversion makes them work again without the user retyping the key.
    navigation_key = nav_key_symbol(nav.empty() ? "ç" : nav);
    const std::string tool_value = trim(get_string("Tool", "Melee"));
    tool = (tool_value == "Sword" || tool_value == "Fruit") ? tool_value : "Melee";
    const std::string island_value = trim(get_string("Island", "Haunted Castle (Sea 3)"));
    bool island_ok = false;
    for (const auto& def : islands()) {
        if (def.name == island_value) { island = island_value; island_ok = true; break; }
    }
    if (!island_ok) island = islands().front().name;

    farm_materials = get_int("FarmMaterials", 0) != 0;
    materials_material = trim(get_string("MaterialsMaterial", "Leather and Scrap Metal"));
    sea_beasts = get_int("SeaBeasts", 0) != 0;
    instinct = get_int("Instinct", 0) != 0;
    const int inst_wait = get_int("InstinctWaitTime", 30);
    instinct_wait_time = (inst_wait >= 1 && inst_wait <= 600) ? inst_wait : 30;
    const int boats = get_int("OwnedBoats", 0) & 3;
    owned_lantern = (boats & 1) != 0;
    owned_sleigh = (boats & 2) != 0;
    performance_mode = get_int("PerformanceMode", 0) != 0;
    cache_distance_threshold = get_int("CacheDistanceThreshold", 20);
    if (cache_distance_threshold < 1) cache_distance_threshold = 1;
    discord_enabled = get_int("DiscordWebhook", 0) != 0;
    discord_webhook_url = trim(get_string("DiscordWebhookUrl", ""));
    const int di = get_int("DiscordWebhookInterval", 5);
    discord_interval_min = (di >= 1 && di <= 10080) ? di : 5;
    discord_screenshots = get_int("DiscordScreenshots", 1) != 0;
    overlay_money = get_ll("OverlayMoney", 0);
    if (overlay_money < 0) overlay_money = 0;
    if (overlay_money > 999999999999999LL) overlay_money = 999999999999999LL;
    const int overlay_lv = get_int("OverlayLevel", 1);
    overlay_level = (overlay_lv >= 0 && overlay_lv <= 999999) ? overlay_lv : 1;
    overlay_x = get_int("OverlayX", -1);
    overlay_y = get_int("OverlayY", -1);
    auto load_region = [&](const char* kx, const char* ky, const char* kw, const char* kh,
                           int& x, int& y, int& w, int& h) {
        x = get_int(kx, 0);
        y = get_int(ky, 0);
        w = get_int(kw, 0);
        h = get_int(kh, 0);
        if (w < 8 || h < 8) {
            x = y = w = h = 0; // not configured
            return;
        }
        w = std::min(w, 10000);
        h = std::min(h, 10000);
        x = std::max(-10000, std::min(x, 10000));
        y = std::max(-10000, std::min(y, 10000));
    };
    load_region("OverlayMoneyX", "OverlayMoneyY", "OverlayMoneyW", "OverlayMoneyH",
                overlay_money_x, overlay_money_y, overlay_money_w, overlay_money_h);
    load_region("OverlayLevelX", "OverlayLevelY", "OverlayLevelW", "OverlayLevelH",
                overlay_level_x, overlay_level_y, overlay_level_w, overlay_level_h);
    overlay_ocr = get_int("OverlayOcr", 1) != 0;
    if (materials_material == "default") materials_material = "None";
    bool any_set = false;
    for (int i = 0; i < 7; ++i) {
        char key[32];
        std::snprintf(key, sizeof(key), "MaterialsNpc%dX", i + 1);
        materials_npcs[i].x = static_cast<double>(get_int(key, 0));
        std::snprintf(key, sizeof(key), "MaterialsNpc%dY", i + 1);
        materials_npcs[i].y = static_cast<double>(get_int(key, 0));
        std::snprintf(key, sizeof(key), "MaterialsNpc%dZ", i + 1);
        materials_npcs[i].z = static_cast<double>(get_int(key, 0));
        if (materials_npcs[i].x != 0.0 || materials_npcs[i].y != 0.0 || materials_npcs[i].z != 0.0) any_set = true;
    }
    if (!any_set) {
        // Default coordinates for the 7 NPCs of Leather and Scrap Metal
        materials_npcs[0] = { -12311.43, 331.78, -10349.79 };
        materials_npcs[1] = { -12149.70, 331.78, -10419.61 };
        materials_npcs[2] = { -12322.43, 331.78, -10663.17 };
        materials_npcs[3] = { -11906.00, 331.78, -10435.83 };
        materials_npcs[4] = { -11918.01, 331.78, -10736.03 };
        materials_npcs[5] = { -11717.23, 331.78, -10699.47 };
        materials_npcs[6] = { -11616.99, 331.76, -10494.98 };
    }
}

void Config::save() const {
    std::ostringstream out;
    const int owned_mask = (owned_lantern ? 1 : 0) | (owned_sleigh ? 2 : 0);
    out << "[Farm]\n"
        << "UseShiftlock=" << (use_shiftlock ? 1 : 0) << "\n"
        << "AutoV3=" << (auto_v3 ? 1 : 0) << "\n"
        << "AutoV4=" << (auto_v4 ? 1 : 0) << "\n"
        << "PickUpQuest=" << (pickup_quest ? 1 : 0) << "\n"
        << "GunMastery=" << (gun_mastery ? 1 : 0) << "\n"
        << "GunThreshold=" << gun_threshold << "\n"
        << "FruitMastery=" << (fruit_mastery ? 1 : 0) << "\n"
        << "FruitThreshold=" << fruit_threshold << "\n"
        << "BuddhaFruit=" << (buddha_fruit ? 1 : 0) << "\n"
        << "GunKeys=" << gun_keys << "\n"
        << "FruitKeys=" << fruit_keys << "\n"
        << "NavigationKey=" << navigation_key << "\n"
        << "Tool=" << tool << "\n"
        << "Island=" << island << "\n"
        << "FarmMaterials=" << (farm_materials ? 1 : 0) << "\n"
        << "MaterialsMaterial=" << materials_material << "\n"
        << "SeaBeasts=" << (sea_beasts ? 1 : 0) << "\n"
        << "Instinct=" << (instinct ? 1 : 0) << "\n"
        << "InstinctWaitTime=" << instinct_wait_time << "\n"
        << "OwnedBoats=" << owned_mask << "\n"
        << "PerformanceMode=" << (performance_mode ? 1 : 0) << "\n"
        << "CacheDistanceThreshold=" << cache_distance_threshold << "\n"
        << "DiscordWebhook=" << (discord_enabled ? 1 : 0) << "\n"
        << "DiscordWebhookUrl=" << discord_webhook_url << "\n"
        << "DiscordWebhookInterval=" << discord_interval_min << "\n"
        << "DiscordScreenshots=" << (discord_screenshots ? 1 : 0) << "\n"
        << "OverlayMoney=" << overlay_money << "\n"
        << "OverlayLevel=" << overlay_level << "\n"
        << "OverlayX=" << overlay_x << "\n"
        << "OverlayY=" << overlay_y << "\n"
        << "OverlayMoneyX=" << overlay_money_x << "\n"
        << "OverlayMoneyY=" << overlay_money_y << "\n"
        << "OverlayMoneyW=" << overlay_money_w << "\n"
        << "OverlayMoneyH=" << overlay_money_h << "\n"
        << "OverlayLevelX=" << overlay_level_x << "\n"
        << "OverlayLevelY=" << overlay_level_y << "\n"
        << "OverlayLevelW=" << overlay_level_w << "\n"
        << "OverlayLevelH=" << overlay_level_h << "\n"
        << "OverlayOcr=" << (overlay_ocr ? 1 : 0) << "\n";
    for (int i = 0; i < 7; ++i) {
        // A short vector cannot happen any more (load() always fills seven),
        // but zeros are written instead of reading past the end if it does.
        const Vec3 npc = static_cast<size_t>(i) < materials_npcs.size()
                             ? materials_npcs[static_cast<size_t>(i)]
                             : Vec3{0.0, 0.0, 0.0};
        char key[32];
        std::snprintf(key, sizeof(key), "MaterialsNpc%dX", i + 1);
        out << key << "=" << static_cast<long long>(npc.x) << "\n";
        std::snprintf(key, sizeof(key), "MaterialsNpc%dY", i + 1);
        out << key << "=" << static_cast<long long>(npc.y) << "\n";
        std::snprintf(key, sizeof(key), "MaterialsNpc%dZ", i + 1);
        out << key << "=" << static_cast<long long>(npc.z) << "\n";
    }
    std::ofstream file(file_path(), std::ios::trunc | std::ios::binary);
    if (file.is_open()) file << out.str();
}

} // namespace af
