#pragma once

#include <moppe/game/cable_car.hh>
#include <moppe/game/toboggan.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/terrain/downhill.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace moppe::game {
  // BridgeSurface::add_course plants the poles on the formed road, not
  // the ungraded hillside. The pennants and start cloth give way; the
  // jumps themselves already belong to the riding surface.
  inline void outing_obstacles (mov::TrunkField& field,
                                const WorldGround& ground) {
    std::vector<mov::Trunk> poles;
    const auto base = [&] (plan_position_t p) {
      p = terrain::wrap (p, ground.period ());
      const auto land = spatial::sample<terrain::surface_elevation> (
        ground.surface (), at_height (p, {}));
      return meters_t (
        ground.generated.road_surface ().ground (p, land).delta_from_zero ());
    };
    for (const auto& run : ground.generated.trails ().downhills) {
      const auto& line = run.points;
      const auto gate = [&] (std::size_t i, meters_t height) {
        const spatial::PlanFrame frame {
          line[i], direction_of (line[i + 1] - line[i - 1])
        };
        for (auto side : { -run.half_width, run.half_width }) {
          const auto p = frame.world ({}, side);
          const auto y = base (i == terrain::downhill_start_gate ? line[i] : p);
          poles.push_back ({ at_height (p, y - .55f * u::m),
                             unit_direction ({ 0, 1, 0 }),
                             height + .5f * u::m,
                             .05f * u::m });
        }
      };
      gate (terrain::downhill_start_gate, 4.4f * u::m);
      constexpr auto high = 1.75f * u::m, low = .85f * u::m;
      if (run.rally)
        for (std::size_t i = 21; i + 21 < line.size (); i += 10) {
          const auto in = direction_of (line[i] - line[i - 10]);
          const auto out = direction_of (line[i + 10] - line[i]);
          gate (i, dot (plan_value (in), plan_value (out)) < .93f ? high : low);
        }
      for (const auto& jump : run.jumps) {
        gate (jump.lip, high);
        gate (jump.landing, low);
      }
    }
    field.append_trunks (poles);
  }

  // Publish only on placement or a change to the works. A replacement
  // tile also removes the old bank, lift and kiosk after an undo.
  inline void toboggan_obstacles (mov::TrunkField& field,
                                  std::uint64_t key,
                                  const Toboggan& run) {
    std::vector<mov::SolidBox> boxes;
    const auto& site = run.site;
    const auto up = unit_direction ({ 0, 1, 0 });
    const auto h = run.bed (run.start);
    const auto station =
      [&] (displacement_t offset, spatial_extent_t half, bool floor = false) {
        boxes.push_back ({ site.world (displacement ({}, h, {}) + offset),
                           site.across (),
                           up,
                           site.forward,
                           half,
                           floor });
      };
    station (displacement ({ -10, -.13f, -68 }),
             spatial_extent_in_metres ({ 10.5f, .125f, 4 }),
             true);
    for (int x = -20; x <= 0; x += 4)
      for (int z : { -71, -65 })
        station (displacement (x * 1.f * u::m, -4.f * u::m, z * 1.f * u::m),
                 spatial_extent_in_metres ({ .16f, 3.75f, .16f }));
    station (displacement ({ -13.8f, 1.06f, -64 }),
             spatial_extent_in_metres ({ .066f, 1.06f, .066f }));
    station (displacement ({ -10.6f, .375f, -64 }),
             spatial_extent_in_metres ({ .19f, .45f, .18f }));
    if (run.works.queue)
      for (auto x : { -12.69f, -11.31f })
        station (displacement ({ x, .47f, -67 }),
                 spatial_extent_in_metres ({ .055f, .48f, 2.1f }));
    if (run.works.kiosk)
      station (displacement ({ -6, 1.36f, -67 }),
               spatial_extent_in_metres ({ 1.94f, 1.36f, 1.35f }));

    // Follow the chord of each bent metre of deck. Rotate the section
    // about its tangent like Toboggan::draw, but keep the trestles plumb.
    const auto point = [&] (meters_t s) {
      return site.world (displacement (run.line (s), run.deck (s), s));
    };
    for (int i = -64; i < 0; ++i) {
      const auto s = i * 1.f * u::m;
      const auto a = point (s), b = point (s + 1.f * u::m);
      const auto forward = direction_of (b - a);
      const auto z = direction_value (forward);
      const auto x = normalized (cross (direction_value (up), z));
      const auto tilt = run.tilt (s + .5f * u::m);
      const auto right =
        unit_direction (x * libm::cos (tilt) + cross (z, x) * libm::sin (tilt));
      const auto normal = unit_direction (cross (z, direction_value (right)));
      const bool wide =
        (run.works.bank && i >= -44 && i < -20) || (run.works.ramp && i >= -5);
      boxes.push_back (
        { a + (b - a) / 2 - as_move (along (normal, .095f * u::m)),
          right,
          normal,
          forward,
          spatial_extent_in_metres (
            { wide ? 2.2f : 1.9f,
              .095f,
              meters_value ((b - a).magnitude ()) / 2 }),
          true });
      if (i % 2)
        for (auto side : { -1.49f * u::m, 1.49f * u::m })
          boxes.push_back (
            { a + as_move (along (right, side) - along (up, 3.18f * u::m)),
              unit_direction (x),
              up,
              unit_direction (cross (x, direction_value (up))),
              spatial_extent_in_metres ({ .113f, 2.82f, .115f }) });
    }
    if (run.works.lift)
      for (int i = -64; i <= 0; i += 8) {
        const auto s = i * 1.f * u::m;
        const auto tow = [&] (meters_t at) {
          return site.world (displacement (
            run.line (at) + run.tow_offset, run.bed (at) + 1.54f * u::m, at));
        };
        const auto p = tow (s);
        const auto forward = direction_of (tow (s + 1.f * u::m) - p);
        const auto z = direction_value (forward);
        const auto x = normalized (cross (direction_value (up), z));
        const auto normal = unit_direction (cross (z, x));
        const bool end = i == -64 || i == 0;
        const auto centre =
          p +
          as_move (
            along (unit_direction (x), end ? meters_t {} : .82f * u::m) +
            along (normal, (end ? -2.45f : -2.365f) * u::m) +
            along (forward, end ? (i ? -1.52f : 1.52f) * u::m : meters_t {}));
        boxes.push_back (
          { centre,
            unit_direction (x),
            normal,
            forward,
            spatial_extent_in_metres (end ? Vec3 (.28f, 3.55f, .62f)
                                          : Vec3 (.095f, 3.635f, .082f)) });
      }
    field.set_tile_boxes (key, boxes);
  }

  // The hut and all three paint variants have the same log shell.
  // Plant each on the snow below it, not at the platform's height.
  struct CableHouseSite {
    meters_t x, z;
    radians_t yaw {};

    SiteFrame place (const WorldGround& ground,
                     const CableCar& car,
                     position_t station) const {
      const auto offset = along (car.right, x) + along (car.forward, z);
      return { ground.on_ground (plan (station + as_move (offset))),
               unit_direction (direction_value (car.right) * sin (yaw) +
                               direction_value (car.forward) * cos (yaw)) };
    }
  };

  inline constexpr CableHouseSite cable_hut { -8.8f * u::m, 3.f * u::m };
  inline constexpr CableHouseSite cable_village[] = {
    { -9.f * u::m, 13.f * u::m, .18f * u::rad },
    { 0.f * u::m, 14.f * u::m, -.06f * u::rad },
    { 8.f * u::m, 15.f * u::m, -.3f * u::rad },
    { -8.f * u::m, 21.f * u::m, -.12f * u::rad },
    { 1.f * u::m, 22.f * u::m, .2f * u::rad },
    { 10.f * u::m, 24.f * u::m, .1f * u::rad },
    { -5.f * u::m, 29.f * u::m, .4f * u::rad },
  };

  // The midspan lattice stands to the left of BOTH ropes. Neither the
  // trolley lane nor the skier's line through the stations is a wall.
  inline void cable_obstacles (mov::TrunkField& field,
                               std::uint64_t key,
                               const CableCar& car,
                               const WorldGround& ground) {
    std::vector<mov::SolidBox> boxes;
    if (car.line.outing) {
      const auto add = [&] (position_t at,
                            displacement_t local,
                            spatial_extent_t half,
                            bool floor = false) {
        boxes.push_back ({ SiteFrame { at, car.forward }.world (local),
                           car.right,
                           unit_direction ({ 0, 1, 0 }),
                           car.forward,
                           half,
                           floor });
      };
      const auto head = car.cable (.5f * proportion[one]);
      const auto half = (y_of (head) - y_of (car.tower) + 3.f * u::m) / 2;
      add (head,
           displacement (-3.15f * u::m, -half, {}),
           spatial_extent_in_metres ({ .74f, meters_value (half), .95f }));
      add (car.generator,
           displacement ({ 0, .96f, 2 }),
           spatial_extent_in_metres ({ 1.21f, 1.02f, .66f }));
      const auto house = [&] (const SiteFrame& site) {
        boxes.push_back ({ site.world (displacement ({ 0, .28f, 0 })),
                           site.across (),
                           unit_direction ({ 0, 1, 0 }),
                           site.forward,
                           spatial_extent_in_metres ({ 2.5f, 2.78f, 2 }) });
        // Two thin pitches leave the eaves open above the late snow.
        const auto x = direction_value (site.across ());
        const auto z = direction_value (site.forward);
        for (int side : { -1, 1 }) {
          const auto slope = normalized (x + Vec3 (0, -.6f * side, 0));
          boxes.push_back (
            { site.world (displacement ({ 1.5f * side, 3.51f, 0 })),
              unit_direction (slope),
              unit_direction (cross (z, slope)),
              site.forward,
              spatial_extent_in_metres ({ 1.75f, .18f, 2.65f }) });
        }
      };
      house (cable_hut.place (ground, car, car.top));
      for (const auto& site : cable_village)
        house (site.place (ground, car, car.bottom));

      for (auto at : { car.top, car.bottom }) {
        const bool upper = at == car.top;
        // Engine bed through clock loft. The lower booth stands further
        // forward. The roof spans the boarding lane, not the booth walls.
        add (at,
             displacement ({ -3.89f, 1.75f, upper ? -.98f : -.22f }),
             spatial_extent_in_metres ({ 1.11f, 3.41f, 1.36f }));
        add (at,
             displacement ({ -.5f, 6.63f, -.56f }),
             spatial_extent_in_metres ({ 4.63f, .42f, 3.08f }));
        for (auto post : { Vec3 (-2.4f, 2.47f, 0),
                           Vec3 (2.4f, 2.47f, 0),
                           Vec3 (2.4f, 2.47f, 1.08f) })
          add (at,
               displacement (post),
               spatial_extent_in_metres ({ .12f, 3.74f, .13f }));
        add (at,
             displacement ({ -2.25f, 1.34f, -.6f }),
             spatial_extent_in_metres ({ .77f, .17f, 3.1f }),
             true);
        add (at,
             displacement ({ 1.93f, 1.34f, -.6f }),
             spatial_extent_in_metres ({ .45f, .17f, 3.1f }),
             true);
        // One walkable incline per nine treads, rising from the approach
        // at the top station and from the terrace at the bottom station.
        const auto stairs = normalized (direction_value (car.forward) +
                                        Vec3 (0, upper ? .575f : -.575f, 0));
        const auto centre =
          upper ? Vec3 (1.98f, .66f, -5.f) : Vec3 (-2.08f, .66f, 3.8f);
        boxes.push_back (
          { SiteFrame { at, car.forward }.world (displacement (centre)),
            car.right,
            unit_direction (cross (stairs, direction_value (car.right))),
            unit_direction (stairs),
            spatial_extent_in_metres ({ upper ? .5f : .6f, .09f, 1.52f }),
            true });
      }
      add (car.bottom,
           displacement ({ 0, -.07f, 6 }),
           spatial_extent_in_metres ({ 3.5f, .07f, 3.5f }),
           true);

      // draw_cable marks two runs. A flag on one side of the fork can
      // stand in the middle of the OTHER route. Let those poles yield.
      for (bool service : { false, true }) {
        const auto from = plan (service ? car.top : car.start);
        const auto line = plan (service ? car.path : car.generator) - from;
        const auto spacing = (service ? 5.f : 16.f) * u::m;
        const auto count = std::max (
          2, int ((length (line) / spacing).numerical_value_in (one)));
        const auto other = plan (service ? car.start : car.top);
        const auto fork = plan (service ? car.generator : car.path) - other;
        const spatial::PlanFrame crossing { other, direction_of (fork) };
        for (int i = 1; i <= count; ++i)
          for (int side : { -1, 1 }) {
            const auto edge = side * (service ? 1.f : 4.5f) * u::m;
            const auto p =
              from + line * i / count + plan (along (car.right, edge));
            const auto local = crossing.local (p);
            if (x_of (local) >= meters_t {} && x_of (local) <= length (fork) &&
                abs (z_of (local)) < .75f * u::m)
              continue;
            add (ground.on_ground (p),
                 displacement ({ 0, .87f, 0 }),
                 spatial_extent_in_metres ({ .036f, .97f, .036f }));
          }
      }
    }
    field.set_tile_boxes (key, boxes);
  }
}
