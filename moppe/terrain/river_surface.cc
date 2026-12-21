#include <moppe/terrain/river_surface.hh>

#include <moppe/terrain/channel.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/water_view.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe::terrain {
  speed_t WaterView::ice_current (std::size_t cell) const {
    if (!*this)
      return speed_t {};
    const auto& grid = m_dense ? m_dense->domain () : m_compact->domain ();
    const auto velocity = [&] (std::size_t i) {
      const auto v = m_compact
                       ? m_compact->read<water_velocity> (grid.index (i))
                       : spatial::get<water_velocity> (*m_dense)[i];
      return length (plan (v.numerical_value_in (u::m / u::s))) * u::m / u::s;
    };
    const speed_t current = velocity (cell);
    if (current < ice_threshold)
      return current;
    // A river can deposit a single fast receiver on a lake's level
    // sheet. Such a submerged jet has neither a free-surface gradient
    // nor a neighbouring current. Keep the ice continuous above it.
    const auto level = [&] (std::size_t i) {
      return m_compact ? m_compact->read<surface_elevation> (grid.index (i))
                       : spatial::get<surface_elevation> (*m_dense)[i];
    };
    const auto site = grid.index (cell);
    const auto here = level (cell);
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        if (dx == 0 && dz == 0)
          continue;
        const auto i = grid.offset (grid.shifted (site, dx, dz));
        if (abs (level (i) - here) > .02f * u::m ||
            velocity (i) >= ice_threshold)
          return std::min (current, .5f * u::m / u::s);
      }
    return speed_t {};
  }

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
        return ice_current (grid.offset (index));
      });
    return agitation < ice_threshold;
  }

  meters_t waterfall_depth (const Waterfall& fall) {
    return std::clamp (
      .45f * river_depth (fall.contributing_area), .10f * u::m, .45f * u::m);
  }

  bool join_river_surface (WaterSheets& water,
                           std::span<SurfaceElevation> ground,
                           const RiverNetwork& rivers,
                           const RoadSurface* roads) {
    const auto& grid = water.domain ();
    auto& sheet = spatial::get<surface_elevation> (water);
    const auto& currents = spatial::get<water_velocity> (water);
    if (sheet.size () != ground.size () || currents.size () != ground.size () ||
        (rivers.reaches.empty () && rivers.waterfalls.empty ()))
      return false;

    const auto wet = [&] (std::size_t i) { return sheet[i] > ground[i]; };
    const auto wet_sides = [&] (std::size_t i) {
      const auto site = grid.index (i);
      const auto side = [&] (int dx, int dz) {
        return wet (grid.offset (grid.shifted (site, dx, dz)));
      };
      return side (-1, 0) + side (1, 0) + side (0, -1) + side (0, 1);
    };
    // A height field cannot paint a vertical sheet, but removing the
    // vertex at its crest also dries the last upstream cell. Anchor
    // the curtain to existing water. Only extend a continuous bank,
    // never paint a detached pool or submerge an island or a spit.
    std::vector<bool> landing (sheet.size ());
    std::vector<std::pair<std::size_t, meters_t>> pending;
    for (const auto& fall : rivers.waterfalls) {
      const auto a = fall.lip_cell.value, b = fall.foot_cell.value;
      if (a >= ground.size () || b >= ground.size () ||
          ground[a] < ground[b] + 1.f * u::m)
        continue;
      const meters_t depth = waterfall_depth (fall);
      for (const auto i : { a, b }) {
        if (!landing[i] && !wet (i))
          pending.emplace_back (i, depth);
        landing[i] = true;
      }
    }
    // At a staircase of falls a later landing may supply the next
    // lip. Resolve those neighbours now, never on a subsequent load.
    while (!pending.empty ()) {
      const auto count = pending.size ();
      std::erase_if (pending, [&] (const auto& entry) {
        const auto [i, depth] = entry;
        const auto sides = wet_sides (i);
        if (sides == 0)
          return false;
        if (sides < 3)
          sheet[i] = ground[i] + depth;
        return true;
      });
      if (count == pending.size ())
        break;
    }

    // Keep every surveyed node and all wetlands fixed. Between
    // soundings both banks must still have strictly negative depth.
    if (rivers.reaches.empty ())
      return false;
    std::vector<bool> receiver (sheet.size ());
    for (const auto& reach : rivers.reaches)
      for (const auto i : reach.cells)
        if (i.value < receiver.size ())
          receiver[i.value] = true;
    bool changed = false;
    const auto width = grid.width (), height = grid.height ();
    const auto next = [] (std::size_t x, std::size_t y, std::size_t size) {
      return (x + 1) % size == y || (y + 1) % size == x;
    };
    const auto spacing = std::min (grid.spacing_x (), grid.spacing_z ());
    const meters_t cut_limit =
      std::min (ChannelFormation {}.deepest_corner, .15f * spacing);
    const auto near_road = [&] (std::size_t i) {
      if (!roads || roads->empty ())
        return false;
      const auto [x, z] = grid.index (i);
      const auto lane = roads->nearest (
        plan_position (static_cast<float> (x) * grid.spacing_x (),
                       static_cast<float> (z) * grid.spacing_z ()));
      return lane.found && abs (lane.across) <
                             lane.half_width + lane.shoulder +
                               std::max (grid.spacing_x (), grid.spacing_z ());
    };
    for (const auto& reach : rivers.reaches) {
      for (std::size_t j = 1; j < reach.cells.size (); ++j) {
        const auto a = reach.cells[j - 1].value, b = reach.cells[j].value;
        if (a >= ground.size () || b >= ground.size () || !wet (a) ||
            !wet (b) || sheet[a] < sheet[b])
          continue;
        const auto [x, z] = grid.index (a);
        const auto [u0, v] = grid.index (b);
        if (!next (x, u0, width) || !next (z, v, height))
          continue;
        auto c = grid.offset ({ x, v }), d = grid.offset ({ u0, z });
        if (wet (c) || wet (d))
          continue;
        // A newly wet lip can expose a clamped, formerly dry corner
        // many metres up a cliff. Keep its hidden sheet below the lip.
        if (landing[a] || landing[b])
          for (const auto i : { c, d })
            sheet[i] = std::min (sheet[i], sheet[a]);
        if (currents[a] == WaterVelocity::zero () ||
            currents[b] == WaterVelocity::zero () || sheet[c] > sheet[a] ||
            sheet[d] > sheet[a])
          continue;
        // The determinant at the saddle decides connectivity. Checking
        // the centre alone would widen many healthy bends. Allow two
        // centimetres of water over the saddle where depth permits.
        const meters_t da (sheet[a] - ground[a]), db (sheet[b] - ground[b]);
        const meters_t head = std::min (.02f * u::m, .2f * std::min (da, db));
        const auto product = (da - head) * (db - head);
        if (product >
            (ground[c] - sheet[c] + head) * (ground[d] - sheet[d] + head))
          continue;
        if (ground[d] < ground[c])
          std::swap (c, d);
        if (ground[d] > sheet[a] + .6f * spacing ||
            ground[c] < sheet[b] - .3f * u::m || wet_sides (c) > 2 ||
            wet_sides (d) > 2)
          continue;
        // Solve for signed depths at the banks. Equal margins give
        // the most even channel. Where a cliff stands too high to
        // trim, reduce only the lower margin to pass on that side.
        const meters_t margin = .65f * mp_units::sqrt (product) - head;
        const meters_t high =
          std::max (margin, meters_t (ground[d] - sheet[a]) - cut_limit);
        const meters_t low =
          std::min (margin, .88f * product / (high + head) - head);
        if (low < .005f * u::m)
          continue;
        // Along the diagonal the surface is quadratic. Its two end
        // slopes are downhill iff the mean of the bank controls is
        // between the two river levels. Never lift water over a ridge.
        const auto c_level =
          std::max (sheet[c], std::min (sheet[a], ground[c] - low));
        const auto d_level =
          std::max (sheet[d], std::min (sheet[a], ground[d] - high));
        if (c_level + .5f * (d_level - c_level) < sheet[b])
          continue;
        const auto c_bed = std::min (ground[c], sheet[a] + low);
        const auto d_bed = std::min (ground[d], sheet[a] + high);
        if (c_bed < ground[c] - cut_limit ||
            ground[c] - c_bed + (ground[d] - d_bed) > 1.5f * cut_limit ||
            (c_bed < ground[c] && (receiver[c] || near_road (c))) ||
            (d_bed < ground[d] && (receiver[d] || near_road (d))))
          continue;
        changed |= c_bed < ground[c] || d_bed < ground[d];
        ground[c] = c_bed;
        ground[d] = d_bed;
        sheet[c] = c_level;
        sheet[d] = d_level;
      }
    }
    return changed;
  }
}
