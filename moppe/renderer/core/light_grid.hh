#ifndef MOPPE_RENDERER_CORE_LIGHT_GRID_HH
#define MOPPE_RENDERER_CORE_LIGHT_GRID_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/render/renderer.hh>
#include <moppe/renderer/core/packing.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace moppe::nhal::core {
  // Forward lighting on a camera-centred XZ grid. Each cell has a span
  // of indices so an entire convoy can share one patch of road. The
  // frame arena supplies one write-only slice for headers, lamps and
  // indices. Only the cell cursors need ordinary read/write memory.
  inline Transient light_grid (auto& arena,
                               const render::FrameParams& params,
                               std::array<float, 4>& grid) {
    using Lane = std::array<float, 4>;
    constexpr int side = 32;
    constexpr auto cell = 16.f * u::m;
    if (params.lights.empty ()) {
      grid = {};
      const auto stub = arena.allocate (sizeof (Lane));
      std::memset (stub.data, 0, sizeof (Lane));
      return stub;
    }

    // Use the same offset for binning and shading. Keep the sub-mm
    // residual even with the lens 70 km from the world's origin.
    const auto relative = [&] (const render::LocalLight& lamp) {
      return quantity_cast<isq::displacement> (lamp.source -
                                               params.camera_pos) +
             lamp.residual;
    };
    const auto tile = [&] (meters_t offset) {
      return int (std::floor ((offset / cell).numerical_value_in (one))) +
             side / 2;
    };
    const auto visit = [&] (displacement_t at, meters_t radius, auto add) {
      const auto left = std::max (0, tile (x_of (at) - radius));
      const auto right = std::min (side - 1, tile (x_of (at) + radius));
      const auto top = std::max (0, tile (z_of (at) - radius));
      const auto bottom = std::min (side - 1, tile (z_of (at) + radius));
      for (int z = top; z <= bottom; ++z)
        for (int x = left; x <= right; ++x)
          add (z * side + x);
    };

    std::array<std::uint32_t, side * side> cursor {};
    constexpr auto first = cursor.size ();
    auto index = first + 3 * params.lights.size ();
    auto size = index;
    for (const auto& lamp : params.lights)
      visit (relative (lamp), lamp.reach, [&] (int i) {
        ++cursor[i];
        ++size;
      });

    const auto slice = arena.allocate (size * sizeof (Lane));
    const auto put = [&] (std::size_t i, const Lane& data) {
      auto* out = static_cast<std::byte*> (slice.data);
      std::memcpy (out + i * sizeof (Lane), &data, sizeof (Lane));
    };
    // Turn the counts into write cursors in place. Each header's first
    // two lanes name the start and length of its contiguous list.
    for (std::size_t i = 0; i < first; ++i) {
      const auto count = cursor[i];
      put (i, { float (index), float (count), float (count), 0.f });
      cursor[i] = static_cast<std::uint32_t> (index);
      index += count;
    }

    // Only the prefix scatters light in open air. A tunnel fixture
    // contributes to the local grid without glowing through the hill.
    auto row = first;
    unsigned beams = 0;
    for (bool beam : { true, false })
      for (const auto& lamp : params.lights) {
        const bool in_air = lamp.shape != render::LocalLight::Shape::spill &&
                            lamp.shape != render::LocalLight::Shape::tunnel;
        if (in_air != beam)
          continue;
        beams += beam;
        const auto offset = relative (lamp);
        put (row,
             lanes (displacement_value (offset), meters_value (lamp.reach)));
        put (row + 1, lanes (direction_value (lamp.axis), float (lamp.shape)));
        auto colour = linear (lamp.color);
        for (int i = 0; i < 3; ++i)
          colour[i] *= lamp.intensity.numerical_value_in (one);
        put (row + 2, colour);
        visit (offset, lamp.reach, [&] (int i) {
          put (cursor[i]++, { float (row), 0.f, 0.f, 0.f });
        });
        row += 3;
      }
    grid = { float (side),
             1.f / meters_value (cell),
             float (beams),
             params.rain.numerical_value_in (one) };
    return slice;
  }
}

#endif
