#pragma once

#include <string>
#include <vector>

#include "core/game.h"

namespace af {

// Island data: NPC name to farm, waypoints, quest position,
// patrol points and whether it has a baked obstacle map.
struct IslandDef {
    std::string name;          // nombre mostrado en el desplegable
    std::string npc_name;      // nombre exacto del NPC en Workspace.Enemies
    double wp1x = 0.0, wp1y = 0.0, wp1z = 0.0;
    double wp2x = 0.0, wp2y = 0.0, wp2z = 0.0;
    double qx = 0.0, qz = 0.0; // posicion de la quest
    int quest_kills = 5;       // npcs a matar antes de pillar la quest (por isla)
    std::vector<Vec3> pre_wp;  // waypoints pre-quest (si vacio, se usan wp1 y wp2)
    std::vector<Vec3> patrol;  // puntos de patrulla (x, y, z)
    bool has_obstacles = false;// si existe grid de obstaculos para esta isla
    // "Before you start": consejos mostrados en la pagina de la isla.
    std::vector<std::string> tips;
};

// Devuelve todas las islas registradas.
const std::vector<IslandDef>& islands();

// Indice de la isla por nombre, o -1 si no existe.
int island_index_by_name(const std::string& name);

// Definicion de la isla por nombre, o la primera si no se encuentra.
const IslandDef& island_by_name(const std::string& name);

} // namespace af
