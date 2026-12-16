#include <moppe/game/bastu_model.hh>
#include <moppe/game/places.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/mov/trunk_field.hh>

#include <algorithm>
#include <array>
#include <utility>

namespace moppe::game {
  direction_t PorchChair::across () const {
    const auto& f = direction_value (facing);
    return unit_direction (Vec3 (f[2], 0, -f[0]));
  }

  const std::array<PorchChair, 2>& sauna_chairs () {
    using namespace bastu_model;
    // The exported empties are shared by the picker, bench pose and hull.
    static const std::array<PorchChair, 2> chairs { {
      { displacement (left_seat),
        direction_of (displacement (left_view - left_seat)) },
      { displacement (right_seat),
        direction_of (displacement (right_view - right_seat)) },
    } };
    return chairs;
  }

  namespace sauna_bank {
    using namespace sauna_layout;
    constexpr meters_t step_up = .20f * u::m;

    plan_direction_t level (direction_t out) {
      return plan_unit_direction (plan (direction_value (out)));
    }
    plan_direction_t side (plan_direction_t f) {
      return plan_unit_direction (
        Vec2 (plan_value (f).z (), -plan_value (f).x ()));
    }

    // Reserve room on both sides to walk up and space behind the cabin
    // to cut into the slope without digging into a road or a neighbour.
    bool room (const PlaceGround& g,
               const PlacesPlan& places,
               plan_position_t p,
               meters_t radius) {
      if (g.roads && !g.roads->empty ()) {
        const auto road = g.roads->nearest (p);
        if (road.found &&
            abs (road.across) < radius + road.half_width + road.shoulder)
          return false;
      }
      if (!places.track.empty ()) {
        constexpr meters_t cell = 4.f * u::m;
        for (auto x = -radius; x <= radius; x += cell)
          for (auto z = -radius; z <= radius; z += cell) {
            const auto pt = p + plan_displacement (x, z);
            if (places.track[places.track_cell (at_height (pt, {}))])
              return false;
          }
      }
      for (const auto& c : places.clearings) {
        const auto d = terrain::torus_offset (p, plan (c.centre), g.period);
        const auto limit = c.radius + radius;
        if (dot (d, d) < limit * limit)
          return false;
      }
      return true;
    }

    // Dry land may report sea level even beside a high mountain lake.
    // Probe a wet point first, then work back from the end of the pier.
    struct Search {
      const PlaceGround& g;
      const PlacesPlan& places;
      const terrain::SiteEarthworks& works;
      plan_position_t home;
      std::optional<SaunaSite> site;
      meters_t best = 1e6f * u::m;

      void consider (plan_position_t centre,
                     plan_direction_t f,
                     meters_t pier,
                     terrain::SurfaceElevation water,
                     meters_t view) {
        const auto height = g.ground (centre);
        if (g.water (centre) > height ||
            (pier > meters_t {} &&
             (height > water + .82f * u::m || height < water - .20f * u::m)))
          return;
        const auto grade =
          pier > meters_t {} ? std::max (height, water + .22f * u::m) : height;
        const auto delta = terrain::torus_offset (home, centre, g.period);
        const auto walk = length (delta);
        if (walk < 34.f * u::m || walk - view >= best)
          return;
        const auto across = side (f);
        auto high = height, low = height;
        for (auto x : { -2.6f * u::m, east + .2f * u::m }) {
          for (auto z : { -2.f * u::m, 2.5f * u::m }) {
            const auto corner = centre + along (f, z) + along (across, x);
            const auto h = g.ground (corner);
            if (g.water (corner) > grade + .05f * u::m)
              return;
            high = std::max (high, h);
            low = std::min (low, h);
          }
        }
        // Keep the batters shallow and the piles buried on the low side.
        if (high > grade + .50f * u::m || low < grade - .75f * u::m)
          return;
        meters_t cost = walk - view + 42.f * meters_t (high - low) +
                        32.f * meters_t (abs (grade - height));
        if (cost >= best)
          return;
        const auto tip =
          centre + along (f, deck_end + pier) + along (across, landing_x);
        if (pier > meters_t {}) {
          for (auto z = meters_t {}; z <= pier; z += landing_step) {
            const auto p = tip - along (f, z);
            if (g.water (p) > grade || g.ground (p) > grade + .10f * u::m ||
                g.ground (p) < grade - 2.2f * u::m)
              return;
          }
          if (!room (g, places, tip, 2.7f * u::m))
            return;
        }
        const auto pad = centre - along (f, 2.5f * u::m);
        if (!room (g, places, pad, 10.5f * u::m) ||
            works.sample (pad, height).weight > proportion_t {})
          return;
        // Prefer a bank that can be walked to without crossing the water.
        auto last = g.ground (home);
        for (int i = 1; i <= 12; ++i) {
          const auto p = home + delta * (i / 12.f);
          const auto h = g.ground (p);
          if (g.water (p) > h + .4f * u::m || abs (h - last) > walk / 36.f)
            cost += 30.f * u::m;
          last = h;
        }
        if (cost < best) {
          best = cost;
          if (x_of (g.period) > meters_t {} && z_of (g.period) > meters_t {})
            centre = terrain::wrap (centre, g.period);
          site =
            SaunaSite { .at = terrain::at_elevation (centre, grade + step_up),
                        .forward = unit_direction (lift (plan_value (f), 0.f)),
                        .landing = pier,
                        .waterside = pier > meters_t {} };
        }
      }

      void bank (plan_position_t tip,
                 const std::array<plan_direction_t, 16>& bearings) {
        const auto water = g.water (tip);
        const auto depth = water - g.ground (tip);
        if (depth < .20f * u::m || depth > 1.72f * u::m)
          return;
        const auto wet = [&] (plan_position_t p) {
          return g.water (p) > g.ground (p) + .12f * u::m;
        };
        // Open water without a bank in landing range needs no more work.
        bool near = false;
        for (int i = 0; i < 16 && !near; i += 4)
          near = !wet (tip + along (bearings[i], 16.f * u::m));
        if (!near)
          return;
        for (auto f : bearings) {
          const auto ahead = tip + along (f, 6.f * u::m);
          if (!wet (ahead))
            continue;
          // Width in the foreground matters more than a narrow glimpse
          // of distant water through a stand of trees.
          const auto across = along (side (f), 5.f * u::m);
          const int width = wet (ahead + across) + wet (ahead - across);
          if (!width)
            continue;
          const meters_t view =
            width * 12.f * u::m +
            (wet (tip + along (f, 16.f * u::m)) ? 16.f : 0.f) * u::m +
            (wet (tip + along (f, 32.f * u::m)) ? 18.f : 0.f) * u::m +
            22.f * std::min (1.f * u::m, meters_t (depth));
          for (int i = 1; i <= 4; ++i) {
            const auto pier = i * landing_step;
            const auto centre =
              tip - along (f, deck_end + pier) - along (side (f), landing_x);
            consider (centre, f, pier, water, view);
          }
        }
      }
    };
  }

  position_t SaunaSite::world (displacement_t local) const {
    using namespace sauna_bank;
    const auto f = level (forward);
    return at_height (plan (at) + along (side (f), x_of (local)) +
                        along (f, z_of (local)),
                      y_of (at) + y_of (local));
  }

  displacement_t SaunaSite::local (position_t p, plan_extent_t period) const {
    const auto d = terrain::torus_offset (plan (at), plan (p), period);
    const auto& f = direction_value (forward);
    return displacement (x_of (d) * f[2] - z_of (d) * f[0],
                         y_of (p) - y_of (at),
                         x_of (d) * f[0] + z_of (d) * f[2]);
  }

  std::optional<terrain::SurfaceElevation>
  SaunaSite::floor (plan_position_t p, plan_extent_t period) const {
    using namespace sauna_layout;
    const auto d = local (at_height (p, {}), period);
    const auto x = x_of (d), z = z_of (d);
    const auto porch = x >= porch_left && x <= porch_right && z >= half_depth &&
                       z <= (x < porch_break ? porch_front : deck_end);
    if (porch || (x >= -half_width && x <= east && abs (z) <= half_depth))
      return terrain::surface_elevation_point (y_of (at));
    return std::nullopt;
  }

  void SaunaSite::append_landing (std::vector<mov::SolidBox>& boxes) const {
    using namespace sauna_layout;
    if (landing <= meters_t {})
      return;
    constexpr meters_t half_height = .10f * u::m;
    const auto half = landing * .5f;
    const auto& f = direction_value (forward);
    boxes.push_back ({
      .center = world (displacement (landing_x, -half_height, deck_end + half)),
      .x_axis = unit_direction (Vec3 (f[2], 0.f, -f[0])),
      .z_axis = forward,
      .half_extents =
        spatial_extent_in_metres (Vec3 (meters_value (landing_half_width),
                                        meters_value (half_height),
                                        meters_value (half))),
      .walkable_floor = true,
    });
  }

  std::optional<SaunaSite> plan_sauna (const PlaceGround& ground,
                                       PlacesPlan& places,
                                       terrain::SiteEarthworks& works,
                                       position_t spawn) {
    using namespace sauna_bank;
    std::array<plan_direction_t, 16> bearings;
    for (int i = 0; i < 16; ++i) {
      const radians_t angle = i * (PI / 8.f) * u::rad;
      bearings[i] = plan_unit_direction (Vec2 (
        cr::sin (radians_value (angle)), cr::cos (radians_value (angle))));
    }
    Search search { ground, places, works, plan (spawn), {} };
    // Search near the trailhead first. Only the driest starts need
    // the outer rings. Keep work independent of the world extent.
    for (int r = 1; r <= 64; ++r) {
      if (r > 32 && search.site)
        break;
      for (int i = -r; i < r; ++i)
        for (const auto [x, z] :
             { std::pair (i, -r), { r, i }, { -i, r }, { -r, -i } })
          search.bank (search.home +
                         plan_displacement (x * 6.f * u::m, z * 6.f * u::m),
                       bearings);
    }
    // A dry hillside sauna with its porch looking back towards the trail.
    if (!search.site) {
      for (auto f : bearings)
        for (int i = 4; i <= 16; ++i)
          search.consider (search.home - along (f, i * 10.f * u::m),
                           f,
                           {},
                           ground.sea_level,
                           {});
    }
    if (!search.site)
      return std::nullopt;
    const auto& s = *search.site;
    const auto f = level (s.forward);
    places.clearings.push_back ({ s.at, 7.f * u::m });
    for (auto z = s.landing; z > meters_t {}; z -= 2 * landing_step)
      places.clearings.push_back (
        { s.world (displacement (landing_x, {}, deck_end + z)), 2.7f * u::m });
    // A 5 m building can fit between the vertices of a 4.88 m terrain
    // lattice. Carry the pad one more cell back up the hill so the drawn
    // triangles also sit below the boards. Keep its water edge short.
    works.add (
      { .center = plan (s.at) + along (f, -2.5f * u::m),
        .forward = f,
        .half_x = 8.5f * u::m,
        .half_z = 5.6f * u::m,
        .corner_radius = .5f * u::m,
        .elevation = terrain::surface_elevation_point (y_of (s.at) - step_up),
        .min_batter = 2.5f * u::m,
        .max_batter = 4.f * u::m });
    return s;
  }
}
