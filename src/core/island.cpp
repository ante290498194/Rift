#include "core/island.h"

namespace af {

namespace {

} // namespace

const std::vector<IslandDef>& islands() {
    static const std::vector<IslandDef> kIslands = {
        {
            "Desert (Sea 1)",           // name
            "Desert Bandit",            // npc_name
            933.62, 5.91, 4441.00,      // wp1
            933.62, 5.91, 4441.00,      // wp2
            920.17, 4203.67,            // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {901.17, 5.91, 4461.11},
                {998.40, 5.91, 4491.17},
                {857.34, 5.91, 4539.46},
                {931.13, 5.91, 4560.91},
            },
            false, // has_obstacles
            {"Go to Desert", "Use a Logia/Natural Fruit", "Press F7 to toggle"},
        },
        {
            "Starter Island (Sea 1)",   // name
            "Bandit",                   // npc_name
            1126.0, 15.0, 1489.0,       // wp1
            1126.0, 15.0, 1489.0,       // wp2
            1054.0, 1558.0,             // quest (qx, qz)
            5,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {1115.0, 15.0, 1589.0},
                {1144.0, 15.0, 1677.0},
                {1211.0, 15.0, 1671.0},
                {1255.0, 15.0, 1625.0},
                {1204.0, 15.0, 1563.0},
                {1115.0, 15.0, 1589.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Colosseum (Sea 1)",        // name
            "Toga Warrior",             // npc_name
            -1344.0, 12.0, -2869.0,     // wp1
            -1344.0, 12.0, -2869.0,     // wp2
            -1342.0, -2927.0,           // quest (qx, qz)
            7,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {-1533.0, 12.0, -2781.0},
                {-1622.0, 12.0, -2670.0},
                {-1695.0, 12.0, -2631.0},
                {-1830.0, 12.0, -2661.0},
                {-1977.0, 12.0, -2744.0},
                {-1821.0, 12.0, -2737.0},
                {-1533.0, 12.0, -2781.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Lava (Sea 2)",             // name
            "Lava Pirate",              // npc_name
            -5123.52, 29.21, -5118.25,  // wp1
            -5400.74, 29.21, -5370.46,  // wp2
            -5400.74, -5370.46,         // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {-5123.52, 29.21, -5118.25},
                {-5006.78, 29.21, -5025.78},
                {-5000.12, 29.21, -4918.83},
                {-5075.90, 29.21, -4791.98},
                {-5222.67, 29.21, -5000.15},
                {-5123.52, 29.21, -5118.25},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Green Zone (Sea 2)",       // name
            "Marine Captain",           // npc_name
            -2337.0, 73.0, -2906.0,     // wp1
            -2199.0, 73.0, -3312.0,     // wp2
            -2441.0, -3218.0,           // quest (qx, qz)
            9,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {-2117.0, 73.0, -3260.0},
                {-2033.0, 73.0, -3473.0},
                {-1928.0, 73.0, -3128.0},
                {-1804.0, 73.0, -3313.0},
                {-1606.0, 73.0, -3311.0},
                {-2117.0, 73.0, -3260.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Snow (Sea 2)",             // name
            "Snow Trooper",             // npc_name
            575.0, 401.0, -5605.0,      // wp1
            573.0, 401.0, -5395.0,      // wp2
            608.0, -5374.0,             // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {575.0, 401.0, -5605.0},
                {635.0, 401.0, -5450.0},
                {490.0, 401.0, -5466.0},
                {394.0, 401.0, -5213.0},
                {436.0, 401.0, -5073.0},
                {573.0, 401.0, -5395.0},
                {575.0, 401.0, -5605.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Winter Castle (Sea 2)",    // name
            "Arctic Warrior",           // npc_name
            5703.0, 28.0, -6408.0,      // wp1
            5703.0, 28.0, -6408.0,      // wp2
            5670.0, -6485.0,            // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {5829.0, 28.0, -6244.0},
                {5992.0, 28.0, -6322.0},
                {6095.0, 28.0, -6078.0},
                {6273.0, 28.0, -6153.0},
                {6165.0, 28.0, -6321.0},
                {5829.0, 28.0, -6244.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Haunted Castle (Sea 3)",   // name
            "Demonic Soul",             // npc_name
            -9501.0, 145.60, 5790.35,   // wp1
            -9505.34, 172.15, 6126.89,  // wp2
            -9515.04, 6077.30,          // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {-9425.81, 172.15, 6122.83},
                {-9426.57, 172.15, 6057.73},
                {-9411.97, 172.15, 6070.53},
                {-9253.25, 172.15, 6074.44},
                {-9252.66, 172.15, 6050.08},
                {-9248.93, 172.15, 6078.83},
                {-9270.69, 172.15, 6169.31},
                {-9343.76, 172.15, 6166.43},
                {-9344.93, 172.15, 6196.35},
                {-9350.66, 172.15, 6174.44},
                {-9719.49, 172.15, 6172.89},
                {-9752.39, 172.15, 6165.38},
                {-9740.02, 172.15, 6137.70},
                {-9722.37, 172.15, 6067.22},
                {-9632.44, 172.15, 6064.06},
                {-9630.07, 172.15, 6122.14},
                {-9425.81, 172.15, 6122.83},
            },
            true, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Cake Land (Sea 3)",        // name
            "Cookie Crafter",           // npc_name
            -2060.0, 38.0, -11949.0,    // wp1
            -2020.0, 38.0, -12031.0,    // wp2
            -2020.0, -12031.0,          // quest (qx, qz)
            8,                          // quest_kills
            {},                         // pre_wp
            {                           // patrol
                {-2210.0, 38.0, -11969.0},
                {-2245.0, 38.0, -12128.0},
                {-2347.0, 38.0, -12006.0},
                {-2466.0, 38.0, -12052.0},
                {-2326.0, 38.0, -12211.0},
                {-2421.0, 38.0, -12265.0},
                {-2498.0, 38.0, -12167.0},
                {-2210.0, 38.0, -11969.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Turtle Mansion (Sea 3)",   // name
            "Forest Pirate",            // npc_name
            -12552.0, 332.0, -7617.0,   // wp1 (pre_wp[0])
            -13140.0, 332.0, -7616.0,   // wp2 (pre_wp[3] - zona de farm antes de la quest)
            -13232.0, -7626.0,          // quest (qx, qz)
            8,                          // quest_kills
            {                           // pre_wp: 4 waypoints de aproximacion antes de la quest
                {-12552.0, 332.0, -7617.0},
                {-12729.0, 332.0, -7660.0},
                {-12929.0, 332.0, -7566.0},
                {-13140.0, 332.0, -7616.0},
            },
            {                           // patrol: loop of Forest Pirate NPCs after the quest
                {-13108.0, 332.0, -7704.0},
                {-13347.0, 332.0, -7630.0},
                {-13597.0, 332.0, -7743.0},
                {-13652.0, 332.0, -7898.0},
                {-13662.0, 332.0, -8001.0},
                {-13554.0, 332.0, -7981.0},
                {-13516.0, 332.0, -8007.0},
                {-13281.0, 332.0, -7690.0},
                {-13108.0, 332.0, -7704.0},
            },
            false, // has_obstacles
            {"Press F7 to toggle"},
        },
        {
            "Underwater (Sea 1)",        // name
            "Fishman Warrior",           // npc_name
            61376.719, 24.947, 1584.752, // wp1 (posicion inicial)
            61376.719, 24.947, 1584.752, // wp2 (vuelta tras la quest / zona de farm)
            61403.648, 1632.159,         // quest (qx, qz) - King Neptune
            8,                           // quest_kills: quest cada 8 npcs
            {                            // pre_wp: entrada (reset si >1000), subida y llegada
                {4039.982, -3.993, -1798.770},   // pre_wp[0]: entrada; si estas a >1000 studs, reset
                {61343.168, 4.965, 1773.306},    // pre_wp[1]: llegada a Underwater
                {61373.934, 7.965, 1765.983},    // pre_wp[2]
                {61387.207, 7.965, 1760.691},    // pre_wp[3]: aqui 2 saltos + dash hacia 61382.527, 1729.745
                {61385.539, 20.234, 1667.082},   // pre_wp[4]
                {61376.719, 24.947, 1584.752},   // pre_wp[5]: posicion inicial (quest / npcs)
            },
            {                            // patrol: zona de npcs + los 6 Fishman Warrior
                {60961.250, 24.947, 1470.376},
                {60931.961, 24.947, 1393.306},
                {60862.949, 24.943, 1330.474},
                {60724.887, 24.943, 1282.471},
                {60738.895, 24.943, 1395.612},
                {60788.578, 24.943, 1483.183},
                {60895.879, 24.943, 1500.601},
            },
            false, // has_obstacles
            {"Talk to King Neptune for the quest", "Quest every 8 Fishman Warriors",
             "Press F7 to toggle"},
            1000.0,           // pre_reset_dist: reset al empezar si estas a >1000 studs
            3,                // jump_dash_wp: pre_wp[3] (61387.207, 7.965, 1760.691)
            61382.527, 1729.745, // jump_dash: direccion del dash (61382.527, 18.002, 1729.745)
        },
    };
    return kIslands;
}

int island_index_by_name(const std::string& name) {
    const auto& vec = islands();
    for (size_t i = 0; i < vec.size(); ++i) {
        if (vec[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

const IslandDef& island_by_name(const std::string& name) {
    int idx = island_index_by_name(name);
    const auto& vec = islands();
    if (idx < 0) return vec.front();
    return vec[static_cast<size_t>(idx)];
}

} // namespace af
