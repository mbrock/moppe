#include <moppe/game/route_moments.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

namespace moppe::game {
  namespace journey {
    constexpr auto stride = 8.f * u::m;
    constexpr int reach = 20;

    // Distance to the nearest opposite pixel's square, not its centre.
    // Saturate in deep forest or on the open sea, where there is no edge
    // in the shot. Interpolate the signed values as in approach.npz.
    meters_t woods (const WorldGround& g, plan_position_t at) {
      const auto& grid = g.surface ().domain ();
      const auto cell = grid.spacing_x ();
      const auto forest = [&] (terrain::TerrainIndex site) {
        if (g.generated.reading_at_cell<map::forest_cover> (site) <
            .35f * map::forest_cover[one])
          return false;
        const auto p = at_height (
          plan_position (float (site.column) * cell, float (site.row) * cell),
          {});
        return g.generated.water_view ().sample<terrain::surface_elevation> (
                 p) <=
               spatial::get<terrain::surface_elevation> (
                 g.surface ())[grid.offset (site)];
      };
      return spatial::sample_field (grid, at_height (at, {}), [&] (auto site) {
        const bool inside = forest (site);
        auto best = 12.f * cell;
        for (int r = 1; (r - .5f) * cell < best; ++r) {
          for (int i = -r; i < r; ++i) {
            for (const auto [x, z] :
                 { std::pair { i, r }, { r, -i }, { -i, -r }, { -r, i } }) {
              if (forest (grid.shifted (site, x, z)) == inside)
                continue;
              const auto side = std::max (0.f, std::abs (i) - .5f);
              best = std::min (best, std::hypot (r - .5f, side) * cell);
            }
          }
        }
        return inside ? best : -best;
      });
    }

    // journey.py: the hillside is opaque, canopy attenuates over 20 m.
    proportion_t sightline (const WorldGround& g,
                            position_t eye,
                            direction_t look,
                            position_t target) {
      const displacement_t ray = target - eye;
      if (y_of (target) >= y_of (eye) ||
          dot (direction_value (direction_of (ray)), direction_value (look)) <
            libm::cos (40.f * u::deg))
        return {};
      const auto range = length (plan (ray));
      const auto cell = g.surface ().domain ().spacing_x ();
      const auto steps =
        std::max (1, int (std::ceil (scalar_value (2 * range / cell))));
      proportion_t leaves {};
      for (int i = 0; i < steps; ++i) {
        const auto p = eye + as_move (ray * ((i + .5f) / steps));
        const auto bed =
          spatial::sample<terrain::surface_elevation> (g.surface (), p);
        const auto h = terrain::surface_elevation_value (bed) * u::m;
        if (h >= y_of (p))
          return {};
        if (h > y_of (target) && y_of (p) - h < 8.f * u::m)
          leaves += g.generated.reading<map::forest_cover> (p);
      }
      return std::exp (-scalar_value (portion (range, leaves / steps) /
                                      (20.f * u::m))) *
             proportion[one];
    }

    // A trip has no single surveyed cove. Stratify the forward fan by
    // bearing and range instead. Dry targets get no vote, so a narrow
    // river scores less than the lake opening out beyond it.
    proportion_t view (const WorldGround& g, position_t eye, direction_t look) {
      proportion_t votes {};
      for (int j = 0; j < 16; ++j) {
        const auto bearing = unit_direction (
          yawed (direction_value (look), (j - 7.5f) * 5.f * u::deg));
        for (int i = 1; i <= 8; ++i) {
          const auto p = plan (eye) + plan (along (bearing, i * 14.f * u::m));
          const auto level = g.still_water (p);
          if (level - g.elevation (p) > .15f * u::m)
            votes += sightline (g, eye, look, terrain::at_elevation (p, level));
        }
      }
      return votes / 128;
    }

    // In one dimension a branch joins a taller peak at the higher of
    // the intervening minima. Equal peaks belong to the earlier one.
    template <class Q, class Visit>
    void episodes (const std::deque<Q>& row, Q minimum, Visit visit) {
      const int n = int (row.size ());
      for (int i = 0; i < n; ++i) {
        const auto peak = row[i];
        if (peak < minimum || (i && row[i - 1] >= peak) ||
            (i + 1 < n && row[i + 1] > peak))
          continue;
        const auto saddle = [&] (int step) {
          auto low = peak;
          for (int k = i + step; k >= 0 && k < n; k += step) {
            if (row[k] > peak || (step < 0 && row[k] == peak))
              return low;
            low = std::min (low, row[k]);
          }
          return Q {};
        };
        const auto strength =
          peak - std::max ({ Q {}, saddle (-1), saddle (1) });
        if (strength < minimum)
          continue;
        int first = i, last = i;
        while (first && row[first - 1] >= peak - strength / 2)
          --first;
        while (last + 1 < n && row[last + 1] >= peak - strength / 2)
          ++last;
        visit (first, i, last, strength);
      }
    }
  }

  proportion_t RouteMoments::at (const WorldGround& g,
                                 const Directions::Way& way,
                                 meters_t station) {
    using namespace journey;
    const auto index = [] (meters_t d) {
      return int (scalar_value (d / stride));
    };
    const auto first = std::max (0, index (station) - reach);
    const auto last =
      std::min (index (way->sections.back ().end), index (station) + reach);
    if (m_way.lock () != way || first < m_first ||
        first > m_first + int (m_open.size ())) {
      m_way = way;
      m_first = first;
      m_open.clear ();
      m_water.clear ();
    }
    while (m_first < first) {
      m_open.pop_front ();
      m_water.pop_front ();
      ++m_first;
    }
    while (m_first + int (m_open.size ()) <= last) {
      const auto d = float (m_first + m_open.size ()) * stride;
      const auto it = std::ranges::lower_bound (
        way->sections, d, {}, &PostedRoute::Section::end);
      const auto i = it - way->sections.begin ();
      const auto& points = way->line.points;
      const auto tangent = direction_of (points[i + 1] - points[i]);
      const auto p = points[i + 1] - along (tangent, it->end - d);
      const auto level = std::max (g.elevation (p), g.still_water (p));
      const auto eye = at_height (
        p, terrain::surface_elevation_value (level) * u::m + 4.f * u::m);
      m_open.push_back (-woods (g, p));
      m_water.push_back (
        view (g, eye, unit_direction (lift (plan_value (tangent)))));
    }
    proportion_t score {};
    // Linger on the reveal, never the whole length of an open plain.
    const auto cue = [&] (int begin, int end, proportion_t gain) {
      if (!begin || end - begin < 2)
        return;
      const auto delta = station - float (m_first + begin) * stride;
      const auto hold = band (-40.f * u::m, meters_t {}, delta) -
                        band (20.f * u::m, 72.f * u::m, delta);
      score = std::max (score, portion (hold, gain));
    };
    episodes (
      m_water, .04f * proportion[one], [&] (int a, int, int b, auto strength) {
        cue (
          a, b, band (.08f * proportion[one], .4f * proportion[one], strength));
      });
    const auto cell = g.surface ().domain ().spacing_x ();
    episodes (m_open, .8f * cell, [&] (int a, int, int b, auto strength) {
      if (std::ranges::any_of (m_open.begin (),
                               m_open.begin () + a,
                               [] (auto d) { return d < meters_t {}; }))
        cue (a, b, band (cell, 4 * cell, strength));
    });
    return score;
  }
}
