#include "core/obstacle_map.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace af {
namespace om {

namespace {

const char* const kRows[] = {
#include "core/obstacle_rows.inc"
};

using Row = std::array<unsigned char, NX>;

bool g_enabled = true;

std::vector<Row> build_grid() {
    std::vector<Row> grid;
    grid.reserve(NZ);
    for (const char* line : kRows) {
        Row row{};
        row.fill(0);
        int idx = 0;
        int val = 0;
        const std::string_view text(line);
        size_t start = 0;
        while (start <= text.size()) {
            const size_t comma = text.find(',', start);
            const std::string_view token =
                text.substr(start, (comma == std::string_view::npos ? text.size() : comma) - start);
            const int n = token.empty() ? 0 : std::atoi(std::string(token).c_str());
            if (val && n) {
                int end = idx + n;
                if (end > NX) end = NX;
                for (int k = idx; k < end; ++k) row[static_cast<size_t>(k)] = 1;
            }
            idx += n;
            val ^= 1;
            if (comma == std::string_view::npos) break;
            start = comma + 1;
        }
        grid.push_back(row);
    }
    while (static_cast<int>(grid.size()) < NZ) {
        Row row{};
        row.fill(1);
        grid.push_back(row);
    }
    return grid;
}

const std::vector<Row>& grid() {
    static const std::vector<Row> g = build_grid();
    return g;
}

} // namespace

void world_to_cell(double x, double z, int& i, int& j) {
    i = static_cast<int>(std::lround((z - Z0) / STEP));
    j = static_cast<int>(std::lround((x - X0) / STEP));
}

void cell_to_world(int i, int j, double& x, double& z) {
    x = X0 + j * STEP;
    z = Z0 + i * STEP;
}

bool in_region(double x, double z) {
    if (!g_enabled) return true;
    int i = 0, j = 0;
    world_to_cell(x, z, i, j);
    return i >= 0 && i < NZ && j >= 0 && j < NX;
}

int grid_get(int i, int j) {
    if (!g_enabled) return 0;
    if (i >= 0 && i < NZ && j >= 0 && j < NX) return grid()[static_cast<size_t>(i)][static_cast<size_t>(j)];
    return 1;
}

bool grid_blocked(int i, int j) {
    if (!g_enabled) return false;
    if (i < 0 || i >= NZ || j < 0 || j >= NX) return true;
    return grid()[static_cast<size_t>(i)][static_cast<size_t>(j)] != 0;
}

bool is_blocked(double x, double z) {
    if (!g_enabled) return false;
    int i = 0, j = 0;
    world_to_cell(x, z, i, j);
    return grid_blocked(i, j);
}

bool is_free_cell(int i, int j) {
    return i >= 0 && i < NZ && j >= 0 && j < NX &&
           grid()[static_cast<size_t>(i)][static_cast<size_t>(j)] == 0;
}

void set_enabled(bool enabled) { g_enabled = enabled; }
bool enabled() { return g_enabled; }

} // namespace om
} // namespace af
