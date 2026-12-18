#ifndef MOPPE_RENDERER_WORLD_WATER_BOUNDS_HH
#define MOPPE_RENDERER_WORLD_WATER_BOUNDS_HH

#include <moppe/render/renderer.hh>
#include <moppe/terrain/sea_waves.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // The exact RG32F pairs the GPU will see. Include dry vertices: the
  // shader lowers them under the bank but they still bound a triangle.
  using SheetTexel = std::array<float, 2>;

  struct SheetRange {
    terrain::SurfaceElevation low, high;
  };

  inline constexpr meters_t wave_height = [] {
    meters_t height {};
    for (const auto& train : terrain::sea_wave_trains)
      height += train.amplitude;
    return height;
  }();

  inline constexpr meters_t wave_reach =
    wave_height * terrain::sea_wave_lean.numerical_value_in (one);

  // The cell corners at x+side and z+side belong to both patches. In
  // addition, coarse-shore-level can lower a corner to any wet neighbour
  // one coarse step away. Take the lower bound across adjacent patches.
  inline std::vector<SheetRange>
  sheet_ranges (std::span<const SheetTexel> sheet, int width, int height) {
    constexpr int side = render::terrain_patch_cells;
    if (width <= 0 || height <= 0 || width % side || height % side ||
        sheet.size () != std::size_t (width) * height)
      return {};
    const int across = width / side, down = height / side;
    std::vector<SheetRange> ranges (std::size_t (across) * down);
    for (int z = 0; z < height; z += side)
      for (int x = 0; x < width; x += side) {
        const auto start = sheet[std::size_t (z) * width + x][0];
        auto low = start, high = start;
        for (int j = 0; j <= side; ++j) {
          const auto row = std::size_t ((z + j) % height) * width;
          for (int i = 0; i <= side; ++i) {
            const auto& sample = sheet[row + (x + i == width ? 0 : x + i)];
            // Unknown wave envelopes must take the unculled path.
            if (!(std::abs (sample[1]) <= 1.f && std::isfinite (sample[0])))
              return {};
            low = std::min (low, sample[0]);
            high = std::max (high, sample[0]);
          }
        }
        ranges[(z / side) * across + x / side] = {
          terrain::surface_elevation_point (low * u::m),
          terrain::surface_elevation_point (high * u::m)
        };
      }
    auto padded = ranges;
    for (int z = 0; z < down; ++z)
      for (int x = 0; x < across; ++x) {
        auto& low = padded[z * across + x].low;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i) {
            const auto row = (z + j + down) % down;
            const auto col = (x + i + across) % across;
            low = std::min (low, ranges[row * across + col].low);
          }
      }
    return padded;
  }
}

#endif
