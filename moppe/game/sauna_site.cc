#include <moppe/game/bastu_model.hh>
#include <moppe/game/local_route.hh>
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
    constexpr meters_t camp_radius = 140.f * u::m;
    constexpr meters_t max_walk = 165.f * u::m;

    // Keep the rear edge fixed. At a dry site the terrace also carries
    // the lawn in front, so a hillside cannot come through the porch.
    constexpr meters_t pad_forward (meters_t pier) {
      return (pier > meters_t {} ? -2.5f : 1.f) * u::m;
    }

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

    // The lake may be between camp and its prettiest bank. Use the same
    // bounded search as a click-to-walk order, but on bare land, with
    // room for the hiker on both sides and no fording in either direction.
    struct Approach {
      const PlaceGround& g;
      plan_position_t home;
      std::vector<PlacesPlan::Clearing> buildings;
      std::vector<plan_position_t> unreachable;
      LocalRoute route;

      Approach (const PlaceGround& land,
                const PlacesPlan& places,
                plan_position_t from)
          : g (land), home (from) {
        for (auto c : places.clearings) {
          if (c.open_ground)
            continue;
          const auto offset =
            terrain::torus_offset (home, plan (c.centre), g.period);
          const auto distance = length (offset);
          if (distance > max_walk + c.radius)
            continue;
          // A clearing includes the yard around the building.
          c.centre = at_height (home + offset, {});
          c.radius = std::min (c.radius * .82f, distance - 1.f * u::m);
          if (c.radius > meters_t {})
            buildings.push_back (c);
        }
      }

      SaunaTrail find (const SaunaSite& hut) {
        const auto point = [&] (meters_t x) {
          return terrain::nearest_image (
            plan (hut.world (displacement (x, {}, 2.67f * u::m))),
            home,
            g.period);
        };
        const auto step = point (porch_right + 1.3f * u::m);
        const auto sample = [&] (plan_position_t p) {
          return terrain::at_elevation (p, g.ground (p));
        };
        const auto clear = [&] (position_t a, position_t b, meters_t) {
          const auto delta = plan (b) - plan (a);
          const auto distance = length (delta);
          const auto n = std::max (
            1, int (std::ceil (scalar_value (distance / (.9f * u::m)))));
          auto last = terrain::surface_elevation_point (y_of (a));
          for (int i = 1; i <= n; ++i) {
            const auto p = plan (a) + delta * (float (i) / n);
            for (const auto& c : buildings) {
              const auto d = p - plan (c.centre);
              if (dot (d, d) < c.radius * c.radius)
                return false;
            }
            const auto d = hut.local (at_height (p, {}), g.period);
            const auto x = x_of (d), z = z_of (d);
            if (x > porch_left - .7f * u::m && x < porch_right + .85f * u::m &&
                z > -half_depth - 1.2f * u::m &&
                z < deck_end + hut.landing + .8f * u::m)
              return false;
            const auto h = g.ground (p);
            if (g.water (p) > h ||
                abs (h - last) > .55f * distance / n + .03f * u::m)
              return false;
            last = h;
          }
          return true;
        };
        const auto start = sample (home), end = sample (step);
        SaunaTrail walk { .points = { home } };
        // A long trodden path tends toward the drier shoulder before
        // turning in to the porch. Try a shallow cubic bow on that side,
        // then the other. Keep the surveyed line through tight gaps.
        const auto follow = [&] (plan_position_t to) {
          const auto from = walk.points.back ();
          const auto leg = to - from;
          const auto span = length (leg);
          if (span > 24.f * u::m) {
            const auto across = along (side (direction_of (leg)),
                                       std::min (span * .085f, 6.f * u::m));
            const auto mid = from + leg * .35f;
            const auto high =
              g.ground (mid + across) > g.ground (mid - across) ? 1.f : -1.f;
            const auto n = std::max (
              6, int (std::ceil (scalar_value (span / (6.f * u::m)))));
            const auto before = walk.points.size ();
            for (const auto sign : { high, -high }) {
              for (int j = 1; j <= n; ++j) {
                const auto t = float (j) / n;
                const auto bow = 3.f * t * (1.f - t) * (1.f - 1.65f * t);
                const auto p =
                  j == n ? to : from + leg * t + across * (bow * sign);
                if (!clear (sample (walk.points.back ()), sample (p), {}))
                  break;
                walk.points.push_back (p);
              }
              if (walk.points.back () == to)
                return;
              walk.points.resize (before);
            }
          }
          walk.points.push_back (to);
        };
        if (clear (start, end, {})) {
          follow (step);
        } else {
          // A single inaccessible shore can yield hundreds of almost
          // identical proposals. Bound the number of failed searches
          // and keep considering every straight walk even on an island.
          if (unreachable.size () >= 8 ||
              std::ranges::any_of (unreachable, [&] (plan_position_t p) {
                return length (step - p) < 10.f * u::m;
              }))
            return {};
          route.begin (start, end, {}, {}, 2.4f * u::m);
          auto path = route.advance (sample, clear);
          while (!path)
            path = route.advance (sample, clear);
          if (path->empty () || plan (path->front ()) != step) {
            unreachable.push_back (step);
            return {};
          }
          for (auto i = path->rbegin (); i != path->rend (); ++i)
            follow (plan (*i));
        }
        // The last step crosses the graded pad onto the free end of the
        // porch. The two car seats occupy the other end.
        walk.points.push_back (point (entry_x));
        for (std::size_t i = 1; i < walk.points.size (); ++i)
          walk.distance += length (walk.points[i] - walk.points[i - 1]);
        return walk.distance <= max_walk ? walk : SaunaTrail {};
      }
    };

    // Dry land may report sea level even beside a high mountain lake.
    // Probe a wet point first, then work back from the end of the pier.
    struct Search {
      const PlaceGround& g;
      const PlacesPlan& places;
      const terrain::SiteEarthworks& works;
      plan_position_t home;
      Approach& approach;
      SaunaTrail& trail;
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
        if (walk < 34.f * u::m || walk > camp_radius || walk - view >= best)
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
        const auto pad = centre + along (f, pad_forward (pier));
        if (!room (g, places, pad, 10.5f * u::m) ||
            works.sample (pad, height).weight > proportion_t {})
          return;
        if (x_of (g.period) > meters_t {} && z_of (g.period) > meters_t {})
          centre = terrain::wrap (centre, g.period);
        const SaunaSite candidate {
          .at = terrain::at_elevation (centre, grade + step_up),
          .forward = unit_direction (lift (plan_value (f), 0.f)),
          .landing = pier,
          .waterside = pier > meters_t {}
        };
        auto path = approach.find (candidate);
        if (path.points.empty ())
          return;
        // A beautiful opposite bank is worth a few more steps, but
        // count the detour around the water when comparing two views.
        cost += std::max (meters_t {}, path.distance - walk);
        if (cost >= best)
          return;
        best = cost;
        site = candidate;
        trail = std::move (path);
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

  void SaunaTrail::place_post (const PlaceGround& ground,
                               plan_direction_t sight) {
    // See the face of the board from beside the bike. If the trail runs
    // ahead, put the sign across from it. If it doubles back, put the
    // sign on the side it turns to.
    const auto home = points.front ();
    const auto first = direction_of (points[1] - home);
    auto side = sauna_bank::side (sight);
    if ((dot (plan_value (first), plan_value (side)) < 0.f) !=
        (dot (plan_value (first), plan_value (sight)) > 0.f))
      side = -side;
    const auto dry = [&] (plan_position_t p) {
      return ground.water (p) + .18f * u::m < ground.ground (p);
    };
    int best = -1;
    for (auto out : { 4.f, 2.f, 6.f, 0.f, 8.f })
      for (auto across : { 3.4f, -3.4f, 4.8f, -4.8f, 2.5f, -2.5f }) {
        const auto d = along (sight, out * u::m) + along (side, across * u::m);
        const auto p = home + d;
        // A post beside a road must stay on the verge. On the bank,
        // leave room for the water's edge between terrain samples.
        const auto road =
          ground.roads ? ground.roads->nearest (p) : terrain::RoadSample {};
        const bool verge =
          !road.found ||
          abs (road.across) > road.half_width + road.shoulder + .4f * u::m;
        const auto off = meters_t (abs (dot (d, sauna_bank::side (first))));
        const bool bank = std::ranges::all_of (
          std::array { sight, -sight, side, -side },
          [&] (auto way) { return dry (p + along (way, 1.4f * u::m)); });
        const int score =
          8 * dry (p) + 4 * verge + 2 * bank + (off > 1.4f * u::m);
        if (score > best) {
          post = p;
          best = score;
        }
        if (score == 15)
          return;
      }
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
                                       position_t spawn,
                                       SaunaTrail& trail) {
    using namespace sauna_bank;
    std::array<plan_direction_t, 16> bearings;
    for (int i = 0; i < 16; ++i) {
      const radians_t angle = i * (PI / 8.f) * u::rad;
      bearings[i] = plan_unit_direction (Vec2 (
        cr::sin (radians_value (angle)), cr::cos (radians_value (angle))));
    }
    trail = {};
    // The nominal bike spawn can land in a small pool. Like the bike,
    // start the path on the bank, still within sight of the camp.
    auto from = plan (spawn);
    if (ground.water (from) > ground.ground (from)) {
      for (int i = 1; i <= 8 && from == plan (spawn); ++i)
        for (auto way : bearings) {
          const auto p = from + along (way, i * 1.5f * u::m);
          if (ground.water (p) + .18f * u::m < ground.ground (p) &&
              room (ground, places, p, 1.f * u::m)) {
            from = p;
            break;
          }
        }
      if (from == plan (spawn))
        return std::nullopt;
    }
    Approach approach (ground, places, from);
    Search search { ground, places, works, plan (spawn), approach, trail, {} };
    // Allow room for the pier beyond the radius of the cabin itself.
    for (int r = 1; r * 6.f * u::m <= camp_radius + 12.f * u::m; ++r) {
      for (int i = -r; i < r; ++i)
        for (const auto [x, z] :
             { std::pair (i, -r), { r, i }, { -i, r }, { -r, -i } })
          search.bank (search.home +
                         plan_displacement (x * 6.f * u::m, z * 6.f * u::m),
                       bearings);
    }
    // A dry hillside sauna with its porch looking back towards the trail.
    if (!search.site) {
      approach.unreachable.clear ();
      for (int i = 4; i <= 14; ++i)
        for (auto f : bearings)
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
    if (!s.waterside) {
      // On dry sites keep the front lawn open all the way to the porch.
      places.clearings.push_back (
        { s.world (displacement ({}, {}, 8.f * u::m)), 8.f * u::m, true });
    }
    for (std::size_t i = 1; i < trail.points.size (); ++i) {
      const auto a = trail.points[i - 1];
      const auto delta = trail.points[i] - a;
      const auto n = std::max (
        1, int (std::ceil (scalar_value (length (delta) / (2.f * u::m)))));
      for (int j = 0; j < n; ++j) {
        const auto p = a + delta * (float (j) / n);
        places.clearings.push_back (
          { terrain::at_elevation (p, ground.ground (p)), 1.85f * u::m });
      }
    }
    for (auto z = s.landing; z > meters_t {}; z -= 2 * landing_step)
      places.clearings.push_back (
        { s.world (displacement (landing_x, {}, deck_end + z)), 2.7f * u::m });
    // A 5 m building can fit between the vertices of a 4.88 m terrain
    // lattice. Carry the pad one more cell back up the hill so the drawn
    // triangles also sit below the boards. Keep its water edge short.
    const auto offset = pad_forward (s.landing);
    works.add (
      { .center = plan (s.at) + along (f, offset),
        .forward = f,
        .half_x = 8.5f * u::m,
        .half_z = s.waterside ? 5.6f * u::m : 9.1f * u::m,
        .corner_radius = .5f * u::m,
        .elevation = terrain::surface_elevation_point (y_of (s.at) - step_up),
        .min_batter = 2.5f * u::m,
        .max_batter = 4.f * u::m });
    return s;
  }
}
