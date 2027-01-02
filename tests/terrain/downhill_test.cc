#include <moppe/terrain/downhill.hh>

#include <tests/test.hh>

#include <algorithm>
#include <vector>

namespace moppe::terrain {
  namespace {
    const auto club_period = plan_extent (1600.f * u::m, 1600.f * u::m);

    // One arm crosses the chart edge. Both the climb and the return
    // are in the same chart even where the earthwork wraps.
    std::vector<plan_position_t> club_line () {
      std::vector<plan_position_t> line;
      for (int i = 0; i <= 420; ++i)
        line.push_back (
          plan_position ((1300.f + i * 2.f) * u::m, 500.f * u::m));
      return line;
    }

    RidingGround club_hill (plan_position_t p) {
      return { surface_elevation_point (310.f * u::m - .1f * x_of (p)),
               surface_elevation_point (50.f * u::m) };
    }
  }

  MOPPE_TEST (downhill_bids_are_repeatable_and_the_wheels_find_the_lip) {
    auto line = club_line ();
    RoadSurface roads ({}, club_period);
    const auto plan = [&] {
      return plan_downhills (line, {}, roads, club_period, club_hill);
    };
    const auto a = plan ();
    const auto b = plan ();
    MOPPE_CHECK (!a.runs.empty ());
    MOPPE_CHECK (a.spent <= a.budget);
    MOPPE_CHECK (a.spent == b.spent);
    MOPPE_CHECK (a.runs.size () == b.runs.size ());
    const auto& run = a.runs.front ();
    MOPPE_CHECK (run.points == b.runs.front ().points);
    MOPPE_CHECK (run.heights == b.runs.front ().heights);
    MOPPE_CHECK (run.points.front () == run.points.back ());
    MOPPE_CHECK (run.heights.front () == run.heights.back ());
    MOPPE_CHECK (run.outslope.front () == run.outslope.back ());
    MOPPE_CHECK (run.fill > cubic_meters_t {});
    MOPPE_CHECK (run.jumps.size () >= 6);
    roads.add_downhill (run);
    // Appending an informal garden path relocates the bucket index.
    // The packed slopes on previously built sections must survive.
    const std::array path { plan_position (100.f * u::m, 100.f * u::m),
                            plan_position (125.f * u::m, 150.f * u::m) };
    roads.add_footpath (path);
    for (auto jump : run.jumps) {
      const auto p = run.points[jump.lip];
      const auto h = club_hill (p).ground;
      const auto hit = roads.nearest (wrap (p, club_period));
      MOPPE_CHECK (hit.benched && hit.half_width == run.half_width);
      MOPPE_CHECK (roads.ground (wrap (p, club_period), h) > h + 1.f * u::m);
      MOPPE_CHECK (jump.landing > jump.lip);
      MOPPE_CHECK (jump.landing < run.points.size ());
    }
  }

  MOPPE_TEST (the_club_circuit_survives_without_a_downhill_or_a_road) {
    RoadSurface roads ({}, club_period);
    // The last side is implicit and crosses the X seam.
    const std::vector loop { plan_position (1580, 488),
                             plan_position (1580, 512),
                             plan_position (1620, 512),
                             plan_position (1620, 488) };
    roads.add_circuit (loop);
    const auto field = surface_elevation_point (50.f * u::m);
    for (const auto p : { plan_position (0, 488),
                          plan_position (0, 512),
                          plan_position (1580, 500),
                          plan_position (20, 500) }) {
      const auto tread = roads.nearest (p);
      MOPPE_CHECK (tread.found && tread.kind == Road::Kind::Footpath);
      MOPPE_CHECK (abs (tread.across) < .01f * u::m && !tread.benched);
      MOPPE_CHECK (tread.half_width == 1.4f * u::m);
      MOPPE_CHECK (!roads.downhill_aim (p, tread) && !roads.link (tread));
      MOPPE_CHECK (roads.ground (p, field) == field);
    }
    MOPPE_CHECK (!roads.nearest (plan_position (800, 488)).found);
  }

  MOPPE_TEST (a_club_approach_cannot_cut_a_slot_through_a_jump) {
    // The circuit crosses the raised line on the world seam. Compare
    // every wheel position to the same jump before marking the circuit.
    DownhillRun run;
    for (int i = -25; i <= 25; ++i) {
      run.points.push_back (plan_position (1600.f + 2.f * i, 500.f));
      const auto rise = std::max (0.f, 2.f - .25f * std::abs (i));
      run.heights.push_back (surface_elevation_point ((50.f + rise) * u::m));
      run.outslope.push_back (.04f * grade[one]);
    }
    RoadSurface bare ({}, club_period);
    bare.add_downhill (run);
    const std::vector loop { plan_position (1600, 488),
                             plan_position (1600, 512),
                             plan_position (1550, 512),
                             plan_position (1550, 488) };
    RoadSurface marked ({}, club_period);
    marked.add_circuit (loop);
    marked.add_downhill (run);
    const auto field = surface_elevation_point (50.f * u::m);
    for (int i = -70; i <= 70; ++i) {
      const auto p = plan_position (0, 500.f + .1f * i);
      MOPPE_CHECK (marked.ground (p, field) == bare.ground (p, field));
      const auto hit = marked.nearest (p);
      if (std::abs (i) <= 33) {
        MOPPE_CHECK (hit.benched && hit.half_width == run.half_width);
        MOPPE_CHECK (marked.downhill_aim (p, hit).has_value ());
      }
      if (std::abs (i) >= 65) {
        MOPPE_CHECK (hit.found && !hit.benched);
        MOPPE_CHECK (!marked.downhill_aim (p, hit));
      }
    }
  }

  MOPPE_TEST (downhill_club_respects_water_relief_and_access) {
    const auto line = club_line ();
    RoadNetwork network;
    RoadSurface roads (network, club_period);
    const auto plan = [&] (auto survey) {
      return plan_downhills (line, network, roads, club_period, survey);
    };
    MOPPE_CHECK (plan ([] (plan_position_t) {
                   return club_hill (plan_position (1500.f * u::m, 0.f * u::m));
                 }).runs.empty ());
    const auto coast = plan ([] (plan_position_t p) {
      return RidingGround { surface_elevation_point (120.f * u::m -
                                                     .02f * x_of (p)),
                            surface_elevation_point (50.f * u::m) };
    });
    MOPPE_CHECK (!coast.runs.empty ());
    MOPPE_CHECK (!coast.runs.front ().rally);
    MOPPE_CHECK (coast.runs.front ().jumps.size () >= 6);
    MOPPE_CHECK (coast.spent <= coast.budget);
    MOPPE_CHECK (plan ([] (plan_position_t p) {
                   auto wet = club_hill (p);
                   wet.water = wet.ground + .5f * u::m;
                   return wet;
                 }).runs.empty ());
    const auto dues = plan (club_hill);
    auto& way = network.roads.emplace_back ();
    way.points = { line[0], line[1] };
    way.traffic = 12;
    const auto visitors = plan (club_hill);
    MOPPE_CHECK (visitors.budget > dues.budget);
    MOPPE_CHECK (visitors.spent <= visitors.budget);
    way.abandoned = 10.f * age[astronomy::Julian_year];
    MOPPE_CHECK (plan (club_hill).budget == dues.budget);
  }
}
