#include <moppe/terrain/river_surface.hh>

#include <moppe/terrain/channel.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/water_view.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace moppe::terrain {
  bool WaterView::wet_support (std::span<const SurfaceElevation> ground,
                               const position_t& at) const {
    if (!*this)
      return false;
    const auto& grid = m_dense ? m_dense->domain () : m_compact->domain ();
    bool wet = false;
    grid.visit_interpolation_stencil (
      at, [&] (TerrainIndex index, auto weight) {
        if (wet || weight <= 0.f)
          return;
        const auto i = grid.offset (index);
        const auto level = m_compact
                             ? m_compact->read<surface_elevation> (index)
                             : spatial::get<surface_elevation> (*m_dense)[i];
        wet = level > ground[i];
      });
    return wet;
  }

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

  namespace {
    struct RiverSounding {
      std::size_t cell;
      const RiverAlignmentPoint* point;
      square_meters_t error;
    };
    bool in_pool (const RiverSounding& site) {
      return std::max (site.point->pooled, site.point->standing_water) >=
             .5f * proportion[one];
    }
    constexpr std::size_t max_outlet_cells = 3;

    // Quantise each alignment in travel order. A pooled section
    // can extend past its reach's final receiver. Follow the actual
    // downstream link across a shared endpoint, never a nearby branch.
    void visit_pool_gaps (const TerrainDomain& grid,
                          const RiverNetwork& rivers,
                          const auto& wet,
                          const auto& visit) {
      const auto sounding = [&] (const RiverAlignmentPoint& point) {
        const auto x = x_of (point.place), z = z_of (point.place);
        const auto sx = grid.spacing_x (), sz = grid.spacing_z ();
        const int i = int (std::lround ((x / sx).numerical_value_in (one)));
        const int j = int (std::lround ((z / sz).numerical_value_in (one)));
        const auto dx = x - float (i) * sx, dz = z - float (j) * sz;
        return RiverSounding { grid.offset (grid.shifted ({ 0, 0 }, i, j)),
                               &point,
                               dx * dx + dz * dz };
      };
      std::vector<RiverSounding> track;
      for (const auto& reach : rivers.reaches) {
        track.clear ();
        const auto append = [&] (const RiverAlignmentPoint& point) {
          const auto s = sounding (point);
          if (track.empty () || track.back ().cell != s.cell)
            track.push_back (s);
          else if (s.error < track.back ().error)
            track.back () = s;
        };
        for (const auto& point : reach.alignment.points)
          append (point);
        if (track.empty ())
          continue;
        const auto n = track.size ();
        if (!wet (track.back ().cell) &&
            reach.downstream_reach.value < rivers.reaches.size ()) {
          const auto& next_points =
            rivers.reaches[reach.downstream_reach.value].alignment.points;
          if (!next_points.empty () &&
              sounding (next_points.front ()).cell == track.back ().cell)
            for (const auto& point : next_points) {
              append (point);
              if (track.size () > n + max_outlet_cells ||
                  wet (track.back ().cell))
                break;
            }
        }
        std::size_t first = track.size ();
        for (std::size_t j = 0; j < track.size (); ++j) {
          if (!wet (track[j].cell))
            continue;
          if (first < n && j > first + 1 && j <= first + max_outlet_cells + 1)
            visit (std::span (track).subspan (first, j - first + 1));
          first = j;
        }
      }
    }
  }

  bool join_river_surface (WaterSheets& water,
                           std::span<SurfaceElevation> ground,
                           const RiverNetwork& rivers,
                           const RoadSurface* roads) {
    const auto& grid = water.domain ();
    auto& sheet = spatial::get<surface_elevation> (water);
    auto& currents = spatial::get<water_velocity> (water);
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

    // A diagonal can trim a dry bank but must leave that bank dry.
    // Mark receiver nodes so no other channel can trim their beds.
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
    const auto join_diagonal = [&] (std::size_t a, std::size_t b, bool outlet) {
      if (a >= ground.size () || b >= ground.size () || !wet (a) || !wet (b) ||
          sheet[a] < sheet[b])
        return;
      const auto [x, z] = grid.index (a);
      const auto [u0, v] = grid.index (b);
      if (!next (x, u0, width) || !next (z, v, height))
        return;
      auto c = grid.offset ({ x, v }), d = grid.offset ({ u0, z });
      if (wet (c) || wet (d))
        return;
      // A newly wet lip can expose a clamped, formerly dry corner
      // many metres up a cliff. Keep its hidden sheet below the lip.
      if (landing[a] || landing[b])
        for (const auto i : { c, d })
          sheet[i] = std::min (sheet[i], sheet[a]);
      if ((!outlet && (currents[a] == WaterVelocity::zero () ||
                       currents[b] == WaterVelocity::zero ())) ||
          sheet[c] > sheet[a] || sheet[d] > sheet[a])
        return;
      // The determinant at the saddle decides connectivity. Checking
      // the centre alone would widen many healthy bends. A new
      // outlet needs more clearance for sub-cell bed relief.
      const meters_t da (sheet[a] - ground[a]), db (sheet[b] - ground[b]);
      const meters_t head = outlet
                              ? std::min (.35f * u::m, .5f * std::min (da, db))
                              : std::min (.02f * u::m, .2f * std::min (da, db));
      const auto product = (da - head) * (db - head);
      if (product >
          (ground[c] - sheet[c] + head) * (ground[d] - sheet[d] + head))
        return;
      if (ground[d] < ground[c])
        std::swap (c, d);
      if (ground[d] > sheet[a] + .6f * spacing ||
          ground[c] < sheet[b] - .3f * u::m || wet_sides (c) > 2 ||
          wet_sides (d) > 2)
        return;
      // Solve for signed depths at the banks. Equal margins give
      // the most even channel. Where a cliff stands too high to
      // trim, reduce only the lower margin to pass on that side.
      const meters_t margin = outlet ? .12f * mp_units::sqrt (product)
                                     : .65f * mp_units::sqrt (product) - head;
      const meters_t high =
        std::max (margin, meters_t (ground[d] - sheet[a]) - cut_limit);
      const meters_t low =
        std::min (margin, .88f * product / (high + head) - head);
      if (low < .005f * u::m)
        return;
      // Along the diagonal the surface is quadratic. Its two end
      // slopes are downhill iff the mean of the bank controls is
      // between the two river levels. Never lift water over a ridge.
      const auto c_level =
        std::max (sheet[c], std::min (sheet[a], ground[c] - low));
      const auto d_level =
        std::max (sheet[d], std::min (sheet[a], ground[d] - high));
      if (c_level + .5f * (d_level - c_level) < sheet[b])
        return;
      const auto c_bed = std::min (ground[c], sheet[a] + low);
      const auto d_bed = std::min (ground[d], sheet[a] + high);
      if (c_bed < ground[c] - cut_limit ||
          ground[c] - c_bed + (ground[d] - d_bed) > 1.5f * cut_limit ||
          (c_bed < ground[c] && (receiver[c] || near_road (c))) ||
          (d_bed < ground[d] && (receiver[d] || near_road (d))))
        return;
      changed |= c_bed < ground[c] || d_bed < ground[d];
      ground[c] = c_bed;
      ground[d] = d_bed;
      sheet[c] = c_level;
      sheet[d] = d_level;
    };
    // Small basins threaded by the river are part of its alignment, but
    // aren't lakes with a dredged outlet. Where a reach ends in one
    // and the next starts on its sill, neither painter necessarily owns
    // the dry soundings between them. Their signed shoreline values can
    // belong to the lake far below. Recover the short chute from the
    // surveyed route, bounded at both ends by actual wet soundings.
    const auto cut = std::min (ChannelFormation {}.deepest_cut, .12f * spacing);
    std::size_t opened = 0;
    const auto open_outlet = [&] (std::span<const RiverSounding> path) {
      const auto start = path.front ().cell, finish = path.back ().cell;
      const auto top = sheet[start], bottom = sheet[finish];
      if ((!in_pool (path.front ()) && !in_pool (path.back ())) ||
          top <= bottom + .5f * u::m ||
          (currents[start] == WaterVelocity::zero () &&
           currents[finish] == WaterVelocity::zero ()))
        return;
      std::array<SurfaceElevation, max_outlet_cells + 2> levels {};
      std::array<meters_t, max_outlet_cells + 2> depths {};
      std::array<displacement_t, max_outlet_cells + 2> steps {};
      levels.front () = top;
      levels[path.size () - 1] = bottom;
      const auto step = [] (auto x, auto y, auto size) {
        return x == y                ? 0
               : (x + 1) % size == y ? 1
               : (y + 1) % size == x ? -1
                                     : 2;
      };
      for (std::size_t j = 1; j < path.size (); ++j) {
        const auto i = path[j].cell;
        for (std::size_t previous = 0; previous < j; ++previous)
          if (path[previous].cell == i)
            return;
        const auto [x, z] = grid.index (path[j - 1].cell);
        const auto [u0, v] = grid.index (i);
        const int dx = step (x, u0, width), dz = step (z, v, height);
        if (dx == 2 || dz == 2 || (dx == 0 && dz == 0))
          return;
        steps[j] = displacement (float (dx) * grid.spacing_x (),
                                 0.f * u::m,
                                 float (dz) * grid.spacing_z ());
        if (j > 1 && (steps[j - 1] + steps[j]).magnitude () < .5f * spacing)
          return;
        if (j + 1 == path.size ())
          break;
        const auto& survey = *path[j].point;
        if (!receiver[i] || landing[i] || wet_sides (i) > 2 ||
            survey.waterfall > 0.f * proportion[one] ||
            survey.standing_water >= .5f * proportion[one] ||
            survey.contributing_area < visible_river_minimum_area () ||
            path[j].error > .20f * spacing * spacing || near_road (i))
          return;
        // A drop smaller than a flow depth also describes shoals and
        // low islands in the same backwater. Keep those divides intact.
        const auto depth = river_depth (survey.contributing_area);
        if (top - bottom <= depth)
          return;
        // Never dam the lower pool or cut a deep artificial trench.
        depths[j] = std::min (depth, cut);
        const auto desired = std::min (ground[i] + .2f * depths[j],
                                       survey.water_level + .2f * depths[j]);
        levels[j] = std::clamp (desired, bottom, levels[j - 1]);
        if (levels[j] > ground[i] + depths[j] ||
            levels[j] - depths[j] < ground[i] - cut ||
            levels[j - 1] - levels[j] > .6f * steps[j].magnitude ())
          return;
      }
      if (levels[path.size () - 2] - bottom >
          .6f * steps[path.size () - 1].magnitude ())
        return;
      // A sequence of positive samples can still be several isolated
      // puddles. Stage the entire crossing and verify every diagonal
      // before giving the new channel a current.
      struct Saved {
        std::size_t cell;
        SurfaceElevation bed, level;
      };
      std::array<Saved, max_outlet_cells + 2 * (max_outlet_cells + 1)> saved {};
      std::size_t count = 0;
      const auto remember = [&] (std::size_t i) {
        saved[count++] = { i, ground[i], sheet[i] };
      };
      const auto was_changed = changed;
      for (std::size_t j = 1; j + 1 < path.size (); ++j) {
        const auto i = path[j].cell;
        remember (i);
        sheet[i] = levels[j];
        ground[i] = levels[j] - depths[j];
      }
      for (std::size_t j = 1; j < path.size (); ++j) {
        const auto a = path[j - 1].cell, b = path[j].cell;
        const auto [x, z] = grid.index (a);
        const auto [x1, z1] = grid.index (b);
        if (x == x1 || z == z1)
          continue;
        const auto c = grid.offset ({ x, z1 }), d = grid.offset ({ x1, z });
        if (wet (c) || wet (d))
          continue;
        remember (c);
        remember (d);
        join_diagonal (a, b, true);
        const auto head =
          std::min (.10f * u::m,
                    .25f * std::min (meters_t (sheet[a] - ground[a]),
                                     meters_t (sheet[b] - ground[b])));
        if ((sheet[a] - ground[a] - head) * (sheet[b] - ground[b] - head) <=
            (ground[c] - sheet[c] + head) * (ground[d] - sheet[d] + head)) {
          while (count) {
            const auto old = saved[--count];
            ground[old.cell] = old.bed;
            sheet[old.cell] = old.level;
          }
          changed = was_changed;
          return;
        }
      }
      ++opened;
      changed = true;
      for (std::size_t j = 1; j + 1 < path.size (); ++j) {
        const auto i = path[j].cell;
        const auto tangent = steps[j] + steps[j + 1];
        const auto run = tangent.magnitude ();
        const auto slope = meters_t (levels[j + 1] - levels[j - 1]) / run;
        // The same critical-flow limit as the main watercourse
        // solver. Resolve descent along the local channel tangent.
        const speed_t speed = mp_units::sqrt (standard_gravity * depths[j]);
        currents[i] = Vec3 (speed_value (speed * x_of (tangent) / run),
                            speed_value (speed * slope),
                            speed_value (speed * z_of (tangent) / run)) *
                      water_velocity[u::m / u::s];
      }
    };
    // A newly opened confluence may supply a neighbouring reach's
    // missing endpoint. Resolve the dependency here, not on reload.
    // Every successful pass strictly reduces the number of dry sites.
    do {
      opened = 0;
      visit_pool_gaps (grid, rivers, wet, open_outlet);
      for (const auto& reach : rivers.reaches) {
        for (std::size_t j = 1; j < reach.cells.size (); ++j) {
          const auto a = reach.cells[j - 1].value, b = reach.cells[j].value;
          join_diagonal (a, b, false);
        }
      }
    } while (opened);
    return changed;
  }
}
