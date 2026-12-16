#include <moppe/game/places.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/mov/character.hh>

#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A gently sloping beach, dry at camp and under water past z=300.
  struct SaunaBeach {
    PlaceGround land {
      .ground =
        [] (plan_position_t p) {
          return terrain::surface_elevation_point (
            50.f * u::m - .08f * (z_of (p) - 300.f * u::m));
        },
      .water =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (50.f * u::m);
        },
      .sea_level = terrain::surface_elevation_point (50.f * u::m),
      .period = plan_extent (1024.f * u::m, 1024.f * u::m),
    };
    position_t camp = position (Vec3 (256, 56.4f, 220));
    PlacesPlan places { .period = land.period };
    terrain::SiteEarthworks works { land.period };

    std::optional<SaunaSite> build () {
      return plan_sauna (land, places, works, camp);
    }
  };
}

MOPPE_TEST (sauna_faces_the_shore_and_grades_the_dry_end_only) {
  using namespace sauna_layout;
  SaunaBeach beach, replay;
  const auto s = beach.build ();
  const auto again = replay.build ();
  MOPPE_CHECK (s && s->waterside && again);
  MOPPE_CHECK (s->at == again->at && s->forward == again->forward &&
               s->landing == again->landing);
  MOPPE_CHECK (s->landing >= landing_step && s->landing <= 4 * landing_step);
  MOPPE_CHECK (length (plan (s->at) - plan (beach.camp)) < 100.f * u::m);
  const auto tip =
    s->world (displacement (landing_x, {}, deck_end + s->landing));
  const auto bank = plan (s->at);
  const auto wet = plan (tip);
  MOPPE_CHECK (beach.land.ground (wet) < beach.land.water (wet));
  MOPPE_CHECK (beach.land.ground (bank) >= beach.land.water (bank));
  MOPPE_CHECK (beach.works.size () == 1);
  const auto pad = beach.works.ground (bank, beach.land.ground (bank));
  MOPPE_CHECK (pad + .20f * u::m == *s->floor (bank, beach.land.period));
  MOPPE_CHECK (beach.works.ground (wet, beach.land.ground (wet)) ==
               beach.land.ground (wet));
  beach.places.index_footprints ();
  MOPPE_CHECK (cleared (beach.places, s->at));
  MOPPE_CHECK (cleared (beach.places, tip));
}

MOPPE_TEST (sauna_keeps_away_from_other_houses_and_the_road) {
  SaunaBeach initial, village, route;
  const auto first = initial.build ();
  MOPPE_CHECK (first && first->waterside);
  village.places.clearings.push_back ({ first->at, 15.f * u::m });
  const auto neighbour = village.build ();
  MOPPE_CHECK (neighbour && neighbour->waterside);
  MOPPE_CHECK (length (plan (first->at) - plan (neighbour->at)) > 21.f * u::m);

  const auto x = x_of (first->at);
  const auto y = route.land.sea_level;
  terrain::RoadNetwork network;
  network.roads.push_back ({
    .points = { plan_position (x, 210.f * u::m),
                plan_position (x, 320.f * u::m) },
    .heights = { y, y },
    .tier = terrain::WayTier::Highway,
  });
  const terrain::RoadSurface pavement (network, route.land.period);
  route.land.roads = &pavement;
  const auto offroad = route.build ();
  MOPPE_CHECK (offroad && offroad->waterside);
  MOPPE_CHECK (abs (x_of (offroad->at) - x) > 8.f * u::m);
}

MOPPE_TEST (sauna_works_on_dry_land_and_leaves_open_water_untouched) {
  SaunaBeach hill, lake;
  hill.land.ground = [] (plan_position_t) {
    return terrain::surface_elevation_point (58.f * u::m);
  };
  const auto s = hill.build ();
  MOPPE_CHECK (s && !s->waterside && s->landing == meters_t {});
  std::vector<mov::SolidBox> boxes;
  s->append_landing (boxes);
  MOPPE_CHECK (boxes.empty ());
  lake.land.ground = [] (plan_position_t) {
    return terrain::surface_elevation_point (49.f * u::m);
  };
  MOPPE_CHECK (!lake.build ());
  MOPPE_CHECK (lake.places.clearings.empty () && lake.works.empty ());
}

MOPPE_TEST (sauna_landing_supports_a_walk_back_from_the_ladder_across_a_seam) {
  using namespace sauna_layout;
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  const SaunaSite s {
    .at = position (Vec3 (510, 60, 510)),
    .forward = unit_direction (Vec3 (.6f, 0, .8f)),
    .landing = 4 * landing_step,
    .waterside = true,
  };
  const auto porch = s.world (displacement (landing_x, {}, 3.f * u::m));
  const auto other = terrain::wrap (plan (porch), period);
  MOPPE_CHECK (s.floor (other, period).has_value ());
  // The new changing room carries the same floor to the east wall.
  const auto lobby = s.world (displacement (entry_x, {}, {}));
  MOPPE_CHECK (
    s.floor (terrain::wrap (plan (lobby), period), period).has_value ());
  const auto outside = s.world (displacement (east + .1f * u::m, {}, {}));
  MOPPE_CHECK (!s.floor (terrain::wrap (plan (outside), period), period));
  const auto start =
    displacement (.20f * u::m, {}, deck_end + s.landing - .62f * u::m);
  const auto feet = s.world (start);
  const auto point =
    at_height (terrain::wrap (plan (feet), period), y_of (feet));
  MOPPE_CHECK ((s.local (point, period) - start).magnitude () < .001f * u::m);
  MOPPE_CHECK (!s.floor (plan (point), period));
  std::vector<mov::SolidBox> boxes;
  s.append_landing (boxes);
  MOPPE_CHECK (boxes.size () == 1 && boxes[0].walkable_floor);
  mov::TrunkField field;
  field.set_trunks ({}, period);
  for (auto& box : boxes)
    box.center =
      at_height (terrain::wrap (plan (box.center), period), y_of (box.center));
  field.append_boxes (boxes);
  field.focus (point);
  // A two-metre drop beside the pier. Folding the pier into the terrain
  // would turn its edges into steep hills and force the walker sideways.
  mov::WalkingGround shore (
    [&] (plan_position_t at) {
      if (const auto deck = s.floor (at, period))
        return meters_t (deck->delta_from_zero ());
      return 58.f * u::m;
    },
    {});
  mov::Character h;
  h.spawn (point);
  const auto wish = velocity (direction_value (s.forward) * -1.6f);
  for (int i = 0; i < 420; ++i) {
    h.step ((1.f / 120) * u::s, { .wish_velocity = wish }, shore, &field);
    MOPPE_CHECK (h.grounded ());
  }
  const auto end = s.local (h.position (), period);
  MOPPE_CHECK (abs (x_of (end) - x_of (start)) < .02f * u::m);
  MOPPE_CHECK (abs (y_of (end)) < .01f * u::m);
  MOPPE_CHECK (z_of (end) < z_of (start) - 5.f * u::m);
}

MOPPE_TEST (sauna_porch_lands_every_chair_and_leaves_the_shore_open) {
  const auto period = plan_extent (512.f * u::m, 512.f * u::m);
  const SaunaSite hut { .at = position (Vec3 (1, 4, 511)),
                        .forward = unit_direction (Vec3 (.6f, 0, .8f)),
                        .landing = 8.f * u::m,
                        .waterside = true };
  const auto floor = [&] (displacement_t p) {
    return hut.floor (terrain::wrap (plan (hut.world (p)), period), period);
  };
  for (const auto& chair : sauna_chairs ()) {
    for (auto across : { -.315f, .315f }) {
      for (auto depth : { -.4f, .4f }) {
        const auto corner = chair.cushion + along (chair.facing, depth * u::m) +
                            along (chair.across (), across * u::m);
        MOPPE_CHECK (floor (corner).has_value ());
      }
    }
    MOPPE_CHECK (floor (displacement (x_of (chair.cushion), {}, 3.76f * u::m))
                   .has_value ());
  }
  MOPPE_CHECK (!floor (displacement (-3.f * u::m, {}, 4.1f * u::m)));
  MOPPE_CHECK (!floor (displacement (-3.f * u::m, {}, 1.5f * u::m)));
  MOPPE_CHECK (!floor (displacement (1.84f * u::m, {}, 3.75f * u::m)));
}
