#include <moppe/terrain/river_surface.hh>

#include <moppe/terrain/river.hh>
#include <moppe/terrain/water_view.hh>

#include <algorithm>
#include <cmath>

namespace moppe::terrain {
  bool WaterView::holds_ice (const plan_position_t& at) const {
    if (!*this)
      return true;
    const auto& grid = m_dense ? m_dense->domain () : m_compact->domain ();
    const auto eased = [] (meters_t distance, meters_t spacing) {
      const auto x = (distance / spacing).numerical_value_in (one);
      const auto i = std::floor (x);
      const auto t = x - i;
      return (i + t * t * (3.f - 2.f * t)) * spacing;
    };
    const auto point =
      at_height (plan_position (eased (x_of (at), grid.spacing_x ()),
                                eased (z_of (at), grid.spacing_z ())),
                 0.f * u::m);
    const speed_t agitation =
      spatial::sample_field (grid, point, [&] (TerrainIndex index) {
        return ice_current (m_compact ? m_compact->read<water_velocity> (index)
                                      : spatial::get<water_velocity> (
                                          *m_dense)[grid.offset (index)]);
      });
    return agitation < .15f * u::m / u::s;
  }

  meters_t waterfall_depth (const Waterfall& fall) {
    return std::clamp (
      .45f * river_depth (fall.contributing_area), .10f * u::m, .45f * u::m);
  }

  void join_river_surface (WaterSheets& water,
                           std::span<const SurfaceElevation> ground,
                           const RiverNetwork& rivers) {
    const auto& grid = water.domain ();
    auto& sheet = spatial::get<surface_elevation> (water);
    const auto& currents = spatial::get<water_velocity> (water);
    if (sheet.size () != ground.size () || currents.size () != ground.size ())
      return;

    // A height field cannot paint a vertical sheet, but removing the
    // vertex at its crest also dries the last upstream cell. Leave a
    // shallow run over the lip and into the pool. Respect still levels.
    for (const auto& fall : rivers.waterfalls) {
      const auto a = fall.lip_cell.value, b = fall.foot_cell.value;
      if (a >= ground.size () || b >= ground.size () ||
          ground[a] < ground[b] + 1.f * u::m)
        continue;
      const meters_t depth = waterfall_depth (fall);
      for (const auto i : { a, b })
        if (sheet[i] <= ground[i])
          sheet[i] = ground[i] + depth;
    }

    // Only consecutive receivers can cross the same cell diagonally.
    // The usual shoreline uses the lowest wet neighbour, which here
    // can be several metres downstream. Bilinear reconstruction then
    // inserts a dry bar between two soundings in a continuous stream.
    // Lift just the two *dry* samples, keeping them below their banks.
    // Preserve larger barriers and unrelated lakes across the divide.
    const auto width = grid.width (), height = grid.height ();
    const auto next = [] (std::size_t x, std::size_t y, std::size_t size) {
      return (x + 1) % size == y || (y + 1) % size == x;
    };
    const auto running = [&] (std::size_t i) {
      return sheet[i] > ground[i] && currents[i] != WaterVelocity::zero ();
    };
    const meters_t rise = std::min (
      8.f * u::m, .32f * std::min (grid.spacing_x (), grid.spacing_z ()));
    for (const auto& reach : rivers.reaches) {
      for (std::size_t j = 1; j < reach.cells.size (); ++j) {
        const auto a = reach.cells[j - 1].value, b = reach.cells[j].value;
        if (a >= ground.size () || b >= ground.size () || !running (a) ||
            !running (b))
          continue;
        const auto [x, z] = grid.index (a);
        const auto [u0, v] = grid.index (b);
        if (!next (x, u0, width) || !next (z, v, height))
          continue;
        const auto c = grid.offset ({ x, v }), d = grid.offset ({ u0, z });
        if (sheet[c] > ground[c] || sheet[d] > ground[d])
          continue;
        const auto stage = sheet[a] + .5f * (sheet[b] - sheet[a]);
        if (std::max (ground[c], ground[d]) > stage + rise ||
            std::min (ground[c], ground[d]) < stage - rise)
          continue;
        // The midpoint sees the average of all four signed depths.
        // Leave about a tenth of the river depth over the saddle.
        const meters_t mean (.5f *
                             ((sheet[a] - ground[a]) + (sheet[b] - ground[b])));
        const meters_t shore = std::min (.8f * u::m, .78f * mean);
        for (const auto bank : { c, d })
          sheet[bank] = std::max (sheet[bank], ground[bank] - shore);
      }
    }
  }
}
