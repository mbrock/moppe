#include <moppe/game/places.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/site_trail.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/vehicle.hh>
#include <moppe/shared/riga_walk.hh>
#include <moppe/terrain/drainage.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A north-south stream. The long wall would enter the water on a
  // rigid, west-northwest-facing layout. A quiet lane climbs the far bank.
  struct RigaValley {
    PlaceGround land {
      .ground =
        [] (plan_position_t p) {
          const auto x = x_of (p), z = z_of (p);
          const auto bank = abs (x - 250.f * u::m) - 30.f * u::m;
          const auto rise =
            x > 400.f * u::m
              ? std::clamp ((660.f * u::m - z) * .034f, -.5f * u::m, 4.f * u::m)
              : meters_t {};
          return terrain::surface_elevation_point (
            10.f * u::m + std::clamp (bank * .18f, -2.f * u::m, 1.7f * u::m) +
            rise);
        },
      .water =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (10.f * u::m);
        },
      .current =
        [] (plan_position_t) {
          return Vec3 (0, 0, 1) * terrain::water_velocity[u::m / u::s];
        },
      .period = plan_extent (1024.f * u::m, 1024.f * u::m),
    };
    terrain::RiverNetwork rivers {};
    terrain::RoadNetwork roads;
    terrain::RoadSurface pavement;
    PlacesPlan places { .period = land.period };
    terrain::SiteEarthworks works { land.period };

    RigaValley () {
      auto& river = rivers.reaches.emplace_back ();
      for (int i = 0; i < 40; ++i)
        river.alignment.points.push_back ({
          .place = plan_position (250.f, 80.f + 20.f * i),
          .distance = 20.f * i * u::m,
        });
      const auto y = terrain::surface_elevation_point (11.7f * u::m);
      roads.roads.push_back ({
        .points = { plan_position (460.f, 692.f),
                    plan_position (870.f, 638.f) },
        .heights = { y, y },
        .tier = terrain::WayTier::ForestTrack,
      });
      pavement = terrain::RoadSurface (roads, land.period);
      land.roads = &pavement;
    }

    RigaSites build (std::uint32_t seed = 123) {
      return plan_riga_sites (land,
                              rivers,
                              roads,
                              places,
                              works,
                              position (Vec3 (360, 12, 460)),
                              seed);
    }

    void check_path (const std::vector<position_t>& path) const {
      MOPPE_CHECK (path.size () > 1);
      for (std::size_t i = 0; i < path.size (); ++i) {
        const auto p = plan (path[i]);
        MOPPE_CHECK (cleared (places, path[i]));
        MOPPE_CHECK (works.ground (p, land.ground (p)) > land.water (p));
        const auto road = pavement.nearest (p);
        MOPPE_CHECK (!road.found ||
                     abs (road.across) > road.half_width + road.shoulder);
        if (i)
          MOPPE_CHECK (length (p - plan (path[i - 1])) < 1.01f * u::m);
      }
    }
  };

  float riga_bearing (const RigaFrame& frame) {
    const auto& d = direction_value (frame.forward);
    return std::fmod (360.f + std::atan2 (d[0], -d[2]) * 180.f / PI, 360.f);
  }
}

MOPPE_TEST (riga_follows_the_river_and_keeps_the_garden_facing_south) {
  RigaValley valley, replay;
  const auto sites = valley.build ();
  const auto again = replay.build ();
  MOPPE_CHECK (sites.fukusima && sites.kalna);
  MOPPE_CHECK (again.fukusima && again.kalna);
  MOPPE_CHECK (sites.hola && again.hola);
  MOPPE_CHECK (sites.hola->driveway.size () > 1);
  MOPPE_CHECK (sites.hola->driveway == again.hola->driveway);
  valley.check_path (sites.hola->approach);
  MOPPE_CHECK (sites.hola->approach.back () == sites.hola->arrival);
  const auto& f = *sites.fukusima;
  const auto& k = *sites.kalna;
  MOPPE_CHECK (f.river && f.waterfront && k.roadside);
  MOPPE_CHECK (f.path == again.fukusima->path);
  MOPPE_CHECK (k.path == again.kalna->path);
  MOPPE_CHECK (std::abs (riga_bearing (f.sauna) - 282.36f) < .02f);
  MOPPE_CHECK (std::abs (riga_bearing (k.gate) - 180.12f) < .02f);
  MOPPE_CHECK (k.gate.forward == k.plot.forward);
  MOPPE_CHECK (y_of (k.tunnel.at) - y_of (k.gate.at) > 1.9f * u::m);
  const auto second = k.beds.local (k.second_bed.at, valley.land.period);
  MOPPE_CHECK (abs (x_of (second) + 1.61f * u::m) < .01f * u::m);
  MOPPE_CHECK (abs (z_of (second) - 2.481f * u::m) < .01f * u::m);
  MOPPE_CHECK (length (plan (f.treehouse.at) - plan (f.sauna.at)) >
               43.f * u::m);
  const auto joint =
    f.corner.world (displacement (4.991f * u::m, {}, 8.24f * u::m));
  MOPPE_CHECK (length (plan (joint) - plan (f.tail.at)) < .001f * u::m);
  MOPPE_CHECK (y_of (f.steps.at) > y_of (f.boardwalk.at));
  MOPPE_CHECK (y_of (f.boardwalk.at) >= y_of (f.pier.at));
  const auto tip = plan (f.pier.at);
  const auto& land = valley.land;
  MOPPE_CHECK (land.water (tip) > land.ground (tip) + .4f * u::m);
  MOPPE_CHECK (valley.works.ground (tip, land.ground (tip)) ==
               land.ground (tip));
  valley.places.index_footprints ();
  for (const auto& p : { f.sauna.at,
                         f.container.at,
                         f.pier.at,
                         f.bus.at,
                         f.hammock.at,
                         f.treehouse.at,
                         k.gate.at,
                         k.house.at,
                         k.container.at,
                         k.tunnel.at })
    MOPPE_CHECK (cleared (valley.places, p));
  valley.check_path (f.path);
  valley.check_path (f.approach);
  valley.check_path (k.path);
  valley.check_path (k.approach);
}

MOPPE_TEST (riga_avoids_existing_clearings_and_preserves_a_wet_pier) {
  RigaValley first;
  const auto sites = first.build ();
  MOPPE_CHECK (sites.fukusima && sites.kalna);
  RigaValley second;
  const auto old = sites.fukusima->sauna.at;
  second.places.clearings.push_back ({ old, 60.f * u::m });
  second.rivers.reaches.clear ();
  const auto other = second.build ();
  MOPPE_CHECK (other.fukusima && !other.fukusima->river &&
               other.fukusima->waterfront);
  const auto& f = *other.fukusima;
  MOPPE_CHECK (length (plan (old) - plan (f.sauna.at)) > 60.f * u::m);
  const auto pier = plan (f.pier.at);
  MOPPE_CHECK (second.land.water (pier) > second.land.ground (pier));
}

MOPPE_TEST (riga_retains_garden_shade_without_blocking_the_walk) {
  RigaValley valley;
  const auto sites = valley.build ();
  MOPPE_CHECK (sites.fukusima && sites.kalna);
  const auto& f = *sites.fukusima;
  const auto& k = *sites.kalna;
  const auto period = valley.land.period;
  valley.places.index_footprints ();
  int river = 0, garden = 0, oaks = 0, spa = 0;
  for (const auto& tree : valley.places.plantings) {
    const auto at = at_height (tree.at, {});
    MOPPE_CHECK (cleared (valley.places, at));
    MOPPE_CHECK (tree.height > tree.crown_radius);
    MOPPE_CHECK (valley.land.ground (tree.at) > valley.land.water (tree.at));
    for (const auto* trail : { &f.approach, &f.path, &k.approach, &k.path })
      for (const auto& foot : *trail)
        MOPPE_CHECK (length (terrain::torus_offset (
                       tree.at, plan (foot), period)) > 1.2f * u::m);
    if (sites.hola &&
        length (terrain::torus_offset (
          tree.at, plan (sites.hola->plot.at), period)) < 26.f * u::m) {
      ++spa;
      continue;
    }
    const auto local = k.plot.local (at, period);
    if (abs (x_of (local)) < 25.f * u::m && abs (z_of (local)) < 35.f * u::m) {
      ++garden;
      if (tree.species == render::ForestSpecies::Oak) {
        ++oaks;
        MOPPE_CHECK (z_of (local) > 28.f * u::m);
      } else {
        MOPPE_CHECK (tree.species == render::ForestSpecies::Broadleaf);
      }
      MOPPE_CHECK (length (terrain::torus_offset (
                     tree.at, plan (k.branches.at), period)) > 2.f * u::m);
      MOPPE_CHECK (length (terrain::torus_offset (
                     tree.at, plan (k.beds.at), period)) > 2.f * u::m);
    } else {
      ++river;
    }
  }
  MOPPE_CHECK (garden == 11 && river == 7 && oaks == 1);
  MOPPE_CHECK (spa == 6);
}

MOPPE_TEST (riga_dry_world_keeps_both_sites_and_skips_the_raft) {
  RigaValley valley;
  valley.land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (0.f * u::m);
  };
  valley.roads.roads.clear ();
  valley.land.roads = nullptr;
  const auto sites = valley.build ();
  MOPPE_CHECK (sites.fukusima && !sites.fukusima->waterfront &&
               !sites.fukusima->river);
  MOPPE_CHECK (sites.fukusima->steps.at == sites.fukusima->pier.at);
  MOPPE_CHECK (std::abs (riga_bearing (sites.fukusima->sauna) - 282.36f) <
               .02f);
  MOPPE_CHECK (sites.kalna && !sites.kalna->roadside);
  MOPPE_CHECK (sites.kalna->driveway.empty ());
  MOPPE_CHECK (std::abs (riga_bearing (sites.kalna->plot) - 180.12f) < .02f);
}

MOPPE_TEST (riga_never_builds_on_a_bridge_or_the_railway) {
  RigaValley first;
  const auto sites = first.build ();
  MOPPE_CHECK (sites.fukusima && sites.kalna);
  const auto dock = plan (sites.fukusima->pier.at);
  const auto old_gate = plan (sites.kalna->gate.at);
  RigaValley valley;
  const auto deck = terrain::surface_elevation_point (14.f * u::m);
  valley.roads.roads.push_back ({
    .points = { dock - plan_displacement (70.f * u::m, {}),
                dock + plan_displacement (70.f * u::m, {}) },
    .heights = { deck, deck },
    .bridges = { { .first = 0, .last = 1 } },
    .tier = terrain::WayTier::Highway,
  });
  valley.pavement = terrain::RoadSurface (valley.roads, valley.land.period);
  MOPPE_CHECK (valley.pavement.nearest (dock).bridge);
  auto& plan = valley.places;
  plan.track.resize (257 * 257);
  for (int i = -4; i <= 4; ++i)
    for (int j = -2; j <= 2; ++j) {
      const auto p =
        old_gate + plan_displacement (i * 4.f * u::m, j * 4.f * u::m);
      plan.track[plan.track_cell (at_height (p, {}))] = true;
    }
  const auto next = valley.build ();
  MOPPE_CHECK (next.fukusima && next.kalna && next.fukusima->river);
  const auto pier = moppe::plan (next.fukusima->pier.at);
  MOPPE_CHECK (abs (z_of (pier) - z_of (dock)) > 8.f * u::m);
  MOPPE_CHECK (length (old_gate - moppe::plan (next.kalna->gate.at)) >
               16.f * u::m);
  valley.check_path (next.fukusima->path);
  valley.check_path (next.kalna->path);
}

MOPPE_TEST (hola_leaves_the_plain_for_a_lake_and_faces_the_water) {
  // Dry, level land round the spawn. Across the map a lake lies in a
  // shallow bowl; the spa should be built on its shore, pools to it.
  RigaValley valley;
  valley.rivers.reaches.clear ();
  valley.roads.roads.clear ();
  valley.land.roads = nullptr;
  const auto lake = plan_position (760.f * u::m, 700.f * u::m);
  const auto period = valley.land.period;
  valley.land.ground = [=] (plan_position_t p) {
    const auto shore =
      length (terrain::torus_offset (lake, p, period)) - 110.f * u::m;
    return terrain::surface_elevation_point (
      20.f * u::m + std::clamp (shore * .05f, -3.f * u::m, 1.f * u::m));
  };
  valley.land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (19.5f * u::m);
  };
  const auto sites = valley.build ();
  MOPPE_CHECK (sites.hola.has_value ());
  const auto& h = *sites.hola;
  MOPPE_CHECK (h.terraces.has_value ());
  // Neither the winning scheme nor a rejected trial can leave cuts or
  // clearings on the common, from the old gate down to the shore.
  MOPPE_CHECK (h.terraces->common.has_value ());
  const auto& common = *h.terraces->common;
  for (int x = -27; x <= 27; x += 3)
    for (int z = -60; z <= 24; z += 3) {
      const auto p = common.world (displacement (x * u::m, {}, z * u::m));
      const auto at = plan (p);
      MOPPE_CHECK (!cleared (valley.places, p));
      MOPPE_CHECK (valley.works.ground (at, valley.land.ground (at)) ==
                   valley.land.ground (at));
    }
  for (std::size_t i = 0; i < h.terraces->rooms.size (); ++i) {
    const auto room = h.room (i);
    const auto landing = room.local (h.terraces->landings[i], period);
    MOPPE_CHECK (abs (x_of (landing)) < .01f * u::m);
    MOPPE_CHECK (z_of (landing) > hola::tents[i].radius * hola::mm);
    MOPPE_CHECK (y_of (room.at) ==
                 valley.land.ground (plan (room.at)).delta_from_zero ());
  }
  const auto to_lake = terrain::torus_offset (plan (h.plot.at), lake, period);
  MOPPE_CHECK (length (to_lake) < 220.f * u::m);
  const auto& facing = direction_value (h.facing);
  MOPPE_CHECK (dot (normalized (Vec2 (facing[0], facing[2])),
                    plan_value (direction_of (to_lake))) > .5f);
  for (const auto& p : h.approach) {
    const auto at = plan (p);
    MOPPE_CHECK (valley.works.ground (at, valley.land.ground (at)) >
                 valley.land.water (at));
  }

  // Change only the history. A former clearing on the other flank
  // should move the settlement, while the public view stays put.
  RigaValley other;
  other.rivers.reaches.clear ();
  other.roads.roads.clear ();
  other.land = valley.land;
  const auto flank = [&] (position_t p) {
    return x_of (common.local (p, period)) > meters_t {};
  };
  other.land.opening = [&] (plan_position_t p) {
    return flank (at_height (p, {})) == flank (h.plot.at)
             ? proportion_t {}
             : 1.f * proportion[one];
  };
  const auto moved = other.build ().hola;
  MOPPE_CHECK (moved && moved->terraces && moved->terraces->common);
  MOPPE_CHECK (moved->terraces->common->at == common.at);
  MOPPE_CHECK (flank (moved->plot.at) != flank (h.plot.at));
}

MOPPE_TEST (riga_finds_small_ponds_across_the_periodic_seam) {
  for (const auto seed : { 7u, 42u, 115u, 293u }) {
    RigaValley valley;
    const auto width = (180.f + seed) * u::m;
    const auto period = plan_extent (width, width);
    valley.land.period = valley.places.period = period;
    valley.works.set_period (period);
    valley.rivers.reaches.clear ();
    valley.roads.roads.clear ();
    valley.land.roads = nullptr;
    const auto pond = plan_position (width - 11.f * u::m, width / 2);
    valley.land.ground = [=] (plan_position_t p) {
      const auto shore =
        length (terrain::torus_offset (pond, p, period)) - 31.f * u::m;
      return terrain::surface_elevation_point (
        10.f * u::m + std::clamp (shore * .18f, -2.f * u::m, 1.7f * u::m));
    };
    const auto sites = valley.build (seed);
    MOPPE_CHECK (sites.fukusima && sites.kalna);
    const auto& f = *sites.fukusima;
    MOPPE_CHECK (f.waterfront && !f.river);
    MOPPE_CHECK (std::abs (riga_bearing (f.sauna) - 282.36f) < .02f);
    const auto p = plan (f.pier.at);
    MOPPE_CHECK (valley.land.water (p) > valley.land.ground (p));
    const auto gap = terrain::torus_offset (
      plan (f.sauna.at), plan (sites.kalna->gate.at), period);
    MOPPE_CHECK (length (gap) > 20.f * u::m);
  }
}

MOPPE_TEST (riga_leaves_a_submerged_world_undisturbed) {
  RigaValley valley;
  valley.land.water = [] (plan_position_t) {
    return terrain::surface_elevation_point (90.f * u::m);
  };
  const auto sites = valley.build ();
  MOPPE_CHECK (!sites.fukusima && !sites.kalna);
  MOPPE_CHECK (valley.works.empty () && valley.places.clearings.empty ());
}

MOPPE_TEST (riga_frame_round_trips_at_the_world_seam) {
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  const RigaFrame frame { position (Vec3 (1, 50, 996)),
                          unit_direction (Vec3 (-.8f, 0, -.6f)) };
  const auto d = displacement (12.f * u::m, 2.f * u::m, 3.f * u::m);
  const auto p = frame.world (d);
  const auto wrapped = at_height (terrain::wrap (plan (p), period), y_of (p));
  const auto local = frame.local (wrapped, period);
  MOPPE_CHECK (abs (x_of (local) - x_of (d)) < .001f * u::m);
  MOPPE_CHECK (abs (z_of (local) - z_of (d)) < .001f * u::m);
  MOPPE_CHECK (y_of (local) == y_of (d));
}

MOPPE_TEST (riga_driveway_reaches_a_working_road_on_dry_clear_ground) {
  RigaValley v;
  const auto sites = v.build ();
  MOPPE_CHECK (sites.fukusima.has_value ());
  const auto& path = sites.fukusima->driveway;
  MOPPE_CHECK (path.size () > 6);
  MOPPE_CHECK (path.back () == plan (sites.fukusima->approach.front ()));
  const auto road = v.pavement.nearest (path.front ());
  MOPPE_CHECK (road.found && !road.bridge && !road.tunnel);
  MOPPE_CHECK (abs (road.across) < .02f * u::m);
  v.places.index_footprints ();
  v.pavement.add_driveway (path);
  for (size_t i = 1; i < path.size (); ++i) {
    const auto p = path[i];
    const auto q = path[i - 1];
    const auto way = v.pavement.nearest (p);
    MOPPE_CHECK (way.found);
    if (way.kind == terrain::Road::Kind::Footpath)
      MOPPE_CHECK (way.half_width >= 2.f * u::m);
    else
      // An informal tread yields to the main road through its batter.
      MOPPE_CHECK (abs (way.across) <= 7.01f * u::m);
    MOPPE_CHECK (cleared (v.places, at_height (p, {})));
    const auto high = v.works.ground (p, v.land.ground (p));
    const auto low = v.works.ground (q, v.land.ground (q));
    MOPPE_CHECK (high > v.land.water (p));
    MOPPE_CHECK (abs (high - low) <= length (p - q) * .16f);
  }
}

MOPPE_TEST (riga_driveway_leaves_the_lane_square_and_turns_into_the_yard) {
  RigaValley v;
  const auto ground = v.land.ground;
  // Level meadow inland, with a lane passing the house obliquely.
  v.land.ground = [ground] (plan_position_t p) {
    return ground (plan_position (std::min (x_of (p), 398.f * u::m), z_of (p)));
  };
  v.roads.roads.front ().points = { plan_position (400.f, 170.f),
                                    plan_position (560.f, 820.f) };
  v.pavement = terrain::RoadSurface (v.roads, v.land.period);
  const auto sites = v.build ();
  MOPPE_CHECK (sites.fukusima.has_value ());
  const auto& home = *sites.fukusima;
  const auto& path = home.driveway;
  MOPPE_CHECK (path.size () > 40);
  const auto lane = v.pavement.nearest (path.front ());
  const auto start = direction_of (path[1] - path.front ());
  const auto stop = direction_of (path.back () - path[path.size () - 2]);
  MOPPE_CHECK (
    std::abs (dot (plan_value (start), plan_value (lane.direction))) < .04f);
  MOPPE_CHECK (dot (plan_value (stop),
                    plan (direction_value (home.yard.forward))) > .999f);
  const auto chord = direction_of (path.back () - path.front ());
  meters_t bow {};
  for (std::size_t i = 1; i < path.size (); ++i) {
    const auto d = path[i] - path.front ();
    bow = std::max (bow, length (d - along (chord, meters_t (dot (d, chord)))));
    const auto step = path[i] - path[i - 1];
    MOPPE_CHECK (length (step) < 2.f * u::m);
    if (i > 1)
      MOPPE_CHECK (dot (plan_value (direction_of (step)),
                        plan_value (direction_of (path[i - 1] - path[i - 2]))) >
                   .995f);
  }
  MOPPE_CHECK (bow > 2.f * u::m);
}

MOPPE_TEST (riga_driveway_wont_cross_a_flooded_meadow) {
  RigaValley v;
  const auto water = v.land.water;
  v.land.water = [water] (plan_position_t p) {
    if (abs (x_of (p) - 388.f * u::m) < 6.f * u::m)
      return terrain::surface_elevation_point (16.f * u::m);
    return water (p);
  };
  const auto sites = v.build ();
  MOPPE_CHECK (sites.fukusima.has_value ());
  MOPPE_CHECK (sites.fukusima->driveway.empty ());
}

MOPPE_TEST (riga_does_not_claim_road_access_across_a_steep_cut) {
  RigaValley v;
  const auto ground = v.land.ground;
  v.land.ground = [ground] (plan_position_t p) {
    const auto offset =
      z_of (p) - 692.f * u::m + (x_of (p) - 460.f * u::m) * (54.f / 410.f);
    return ground (p) + (abs (offset) < 3.f * u::m ? 4.f * u::m : meters_t {});
  };
  const auto sites = v.build ();
  MOPPE_CHECK (sites.kalna && !sites.kalna->roadside);
  MOPPE_CHECK (sites.kalna->driveway.empty ());
}

MOPPE_TEST (riga_kalna_leaves_the_gate_and_well_to_walkers) {
  RigaValley v;
  auto sites = v.build ();
  MOPPE_CHECK (sites.kalna && sites.kalna->roadside);
  auto& k = *sites.kalna;
  const auto& d = k.driveway;
  MOPPE_CHECK (d.size () >= 11);
  const auto lane = v.pavement.nearest (d.front ());
  MOPPE_CHECK (v.pavement.link (lane).has_value ());
  MOPPE_CHECK (abs (lane.across) < .03f * u::m);
  const auto stop = v.pavement.nearest (d.back ());
  MOPPE_CHECK (abs (stop.across) >
               stop.half_width + stop.shoulder + 2.5f * u::m);
  const auto h = [&] (plan_position_t p) {
    return meters_t (v.works.ground (p, v.land.ground (p)).delta_from_zero ());
  };
  k.water = waterworks (k, h);
  MOPPE_CHECK (k.water.installed ());
  v.places.index_footprints ();
  // With a 4.8 by 2.1 m car parked, sweep the walk through the
  // fence and on to a kneeling spot just east of the water cover.
  RigaWalkways kit;
  kit.build (sites, v.land);
  mov::TrunkField field;
  field.set_trunks ({}, v.land.period);
  const RigaFrame car {
    at_height (d.back (), h (d.back ()) + 1.f * u::m),
    unit_direction (lift (plan_value (direction_of (d.back () - d.front ()))))
  };
  kit.boxes.push_back ({
    .center = car.at,
    .x_axis = car.across (),
    .z_axis = car.forward,
    .half_extents = spatial_extent_in_metres (Vec3 (1.05f, 1.f, 2.4f)),
  });
  field.append_boxes (kit.boxes);
  field.focus (k.gate.at);
  auto from = car.world (displacement (1.6f * u::m, {}, {}));
  const auto walk = [&] (position_t to) {
    for (int i = 0; i <= 20; ++i) {
      const auto p = plan (from) + (plan (to) - plan (from)) * i / 20;
      MOPPE_CHECK (!field
                      .collide (at_height (p, h (p) + .36f * u::m),
                                at_height (p, h (p) + 1.5f * u::m),
                                .3f * u::m)
                      .hit);
    }
    from = to;
  };
  // The driver steps out on the gate side. Sweep the actual curve
  // from that door and check it keeps approaching the gate throughout.
  v.check_path (k.door_walk);
  MOPPE_CHECK (k.door_walk.size () >= 10);
  MOPPE_CHECK (plan (k.door_walk.front ()) == d.back ());
  MOPPE_CHECK (k.door_walk.back () == k.arrival);
  auto previous = plan (k.door_walk.front ());
  for (const auto step : k.door_walk) {
    const auto p = plan (step);
    MOPPE_CHECK (length (p - plan (k.gate.at)) <=
                 length (previous - plan (k.gate.at)));
    const auto distance = length (p - d.back ());
    if (distance > 1.6f * u::m)
      walk (step);
    previous = p;
  }
  const auto merge = direction_of (plan (k.arrival) -
                                   plan (k.door_walk[k.door_walk.size () - 2]));
  const auto ahead = direction_of (plan (k.gate.at) - plan (k.arrival));
  MOPPE_CHECK (dot (plan_value (merge), plan_value (ahead)) > .99f);
  MOPPE_CHECK (length (plan (k.arrival) - plan (k.gate.at)) > 1.5f * u::m);
  const auto edge = v.pavement.nearest (plan (k.approach.front ()));
  MOPPE_CHECK (abs (edge.across) <
               edge.half_width + edge.shoulder + .3f * u::m);
  walk (k.gate.at);
  walk (k.water.well.world (displacement (.85f * u::m, {}, {})));

  const auto side = k.gate.across ();
  for (const auto p : d) {
    const auto at = at_height (p, h (p));
    MOPPE_CHECK (cleared (v.places, at));
    MOPPE_CHECK (length (plan (k.water.well.at) - p) > 5.f * u::m);
    MOPPE_CHECK (length (plan (k.gate.at) - p) > 4.f * u::m);
    for (const auto step : k.approach)
      MOPPE_CHECK (dot (at - step, side) > 3.f * u::m);
  }
  for (std::size_t i = 1; i < d.size (); ++i) {
    const auto run = length (d[i] - d[i - 1]);
    MOPPE_CHECK (run < .51f * u::m);
    MOPPE_CHECK (abs (h (d[i]) - h (d[i - 1])) < .14f * run);
  }
}

MOPPE_TEST (riga_ride_the_kalna_pull_in_both_ways_between_actual_fences) {
  RigaValley v;
  // A three percent climb inland from the oblique lane.
  v.land.ground = [] (plan_position_t p) {
    const auto inland =
      692.f * u::m - z_of (p) - (x_of (p) - 460.f * u::m) * (54.f / 410.f);
    return terrain::surface_elevation_point (11.7f * u::m + .03f * inland);
  };
  const auto sites = v.build ();
  MOPPE_CHECK (sites.kalna && !sites.kalna->driveway.empty ());
  const auto& path = sites.kalna->driveway;
  v.pavement.add_driveway (path);
  RigaWalkways kit;
  kit.build (sites, v.land);
  mov::TrunkField field;
  field.set_trunks ({}, v.land.period);
  field.append_boxes (kit.boxes);
  kit.sync (field, 73, sites, {}, v.land.period);
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    256, 256, spatial_extent_in_metres (Vec3 (1024, 0, 1024))));
  auto& elevation = spatial::get<terrain::surface_elevation> (surface);
  for (int z = 0; z < 256; ++z)
    for (int x = 0; x < 256; ++x) {
      const auto p = plan_position (4.f * x, 4.f * z);
      elevation[z * 256 + x] = v.works.ground (p, v.land.ground (p));
    }
  map::rebuild_geometry (surface);
  mov::attach_roads (surface, &v.pavement);
  const auto ride = [&] (plan_position_t from, plan_position_t to) {
    const auto start = terrain::at_elevation (from, v.land.ground (from));
    field.focus (start);
    mov::Vehicle bike (
      start, 0.f * u::deg, surface, 1800.f * u::N, 5.2f * u::kW, 175.f * u::kg);
    bike.set_heading (lift (plan_value (direction_of (to - from))));
    bike.set_trunks (&field);
    bike.set_thrust (.45f * control_signal[one]);
    for (int i = 0; i < 480; ++i) {
      bike.update (seconds (1.f / 120.f));
      if (length (plan (bike.position ()) - to) < .5f * u::m)
        return bike.grounded () && direction_value (bike.up ())[1] > .95f;
    }
    return false;
  };
  const bool in = ride (path.front (), path.back ());
  const bool out = ride (path.back (), path.front ());
  mov::attach_roads (surface, nullptr);
  MOPPE_CHECK (in && out);
}

MOPPE_TEST (riga_kalna_refuses_an_embankment_above_a_flat_verge) {
  RigaValley v;
  for (auto& h : v.roads.roads.front ().heights)
    h = h + 4.f * u::m;
  v.pavement = terrain::RoadSurface (v.roads, v.land.period);
  const auto sites = v.build ();
  MOPPE_CHECK (sites.kalna && !sites.kalna->roadside);
  MOPPE_CHECK (sites.kalna->driveway.empty ());
}

MOPPE_TEST (riga_rounds_the_turn_into_the_yard_before_laying_the_tread) {
  RigaValley v;
  const auto sites = v.build ();
  MOPPE_CHECK (sites.fukusima && sites.kalna);
  const auto& f = *sites.fukusima;
  MOPPE_CHECK (f.approach.back () == f.arrival);
  MOPPE_CHECK (sites.kalna->path.front () == sites.kalna->gate.at);
  std::vector<plan_position_t> line;
  for (const auto p : f.approach) {
    const auto at = plan (p);
    MOPPE_CHECK (
      p == terrain::at_elevation (at, v.works.ground (at, v.land.ground (at))));
    line.push_back (at);
  }
  v.pavement.add_footpath (line);
  // A single abrupt turn of almost 70 degrees used to remain at the
  // end of the lounge. The same curved stations now guide feet and soil.
  meters_t walked {};
  for (std::size_t i = 1; i < line.size (); ++i) {
    const auto in = line[i] - line[i - 1];
    MOPPE_CHECK (length (in) > .05f * u::m);
    walked += length (in);
    const auto tread = v.pavement.nearest (line[i]);
    MOPPE_CHECK (tread.found && tread.kind == terrain::Road::Kind::Footpath);
    MOPPE_CHECK (abs (tread.along - walked) < .02f * u::m);
    if (i + 1 < line.size ()) {
      const auto out = line[i + 1] - line[i];
      MOPPE_CHECK (dot (plan_value (direction_of (in)),
                        plan_value (direction_of (out))) > .94f);
    }
  }
}

MOPPE_TEST (site_walk_preserves_clearance_and_rejects_a_blocked_fillet) {
  // A right turn over a periodic seam, still in one continuous image.
  const std::array knots { plan_position (1020, 40),
                           plan_position (1024, 40),
                           plan_position (1024, 44) };
  const auto path = round_site_walk (knots, [] (auto, auto) { return true; });
  MOPPE_CHECK (path.size () > knots.size ());
  MOPPE_CHECK (path.front () == knots.front () &&
               path.back () == knots.back ());
  for (auto p : path) {
    const auto left = x_of (knots[1]) - x_of (p);
    const auto rise = z_of (p) - z_of (knots[1]);
    MOPPE_CHECK (std::min (left, rise) <= .25f * u::m);
    MOPPE_CHECK (left >= meters_t {} && rise >= meters_t {});
  }
  // An obstacle just inside the bend vetoes the shortcut part way
  // through. Leave no trace of even its initial, safe chords.
  const auto blocked = round_site_walk (knots, [&] (auto, auto b) {
    return z_of (b) < 40.1f * u::m || x_of (b) > 1023.9f * u::m;
  });
  MOPPE_CHECK (std::ranges::equal (blocked, knots));
}
