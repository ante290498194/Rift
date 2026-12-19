#pragma once

namespace af {

// Baked walkability grid of the Blox Fruits haunted castle area.
// Rows are run-length encoded, alternating starting with "free".
namespace om {

constexpr double X0 = -9830.0;
constexpr double Z0 = 5750.0;
constexpr double STEP = 4.0;
constexpr int NX = 168;
constexpr int NZ = 138;
constexpr int BLOCKED = 6389;
constexpr int CHECKSUM = 113794125;

void world_to_cell(double x, double z, int& i, int& j);
void cell_to_world(int i, int j, double& x, double& z);
bool in_region(double x, double z);
int grid_get(int i, int j);
bool is_blocked(double x, double z);
bool is_free_cell(int i, int j);
bool grid_blocked(int i, int j);

// Activa/desactiva el mapa de obstaculos horneado. Cuando esta desactivado
// (islas sin grid, como Swan Pirates) no hay regiones prohibidas ni rechazo
// de enemigos por zona.
void set_enabled(bool enabled);
bool enabled();

} // namespace om
} // namespace af
