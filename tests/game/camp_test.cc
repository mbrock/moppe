#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/supper.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A birch: tall, a hand's breadth through, bare to well above the head.
  mov::Trunk camp_test_birch (float x, float z, float ground = 10.0f) {
    return { .root = position (Vec3 (x, ground, z)),
             .axis = unit_direction (Vec3 (0, 1, 0)),
             .height = 12.0f * u::m,
             .radius = 0.12f * u::m,
             .clear = 6.0f * u::m };
  }

  // A spruce of the same size keeps its boughs to the ground.
  mov::Trunk camp_test_spruce (float x, float z) {
    mov::Trunk spruce = camp_test_birch (x, z);
    spruce.clear = 0.8f * u::m;
    return spruce;
  }

  terrain::SurfaceElevation camp_test_level (plan_position_t) {
    return terrain::surface_elevation_point (10.0f * u::m);
  }
}

MOPPE_TEST (a_hammock_hangs_between_two_fit_trees) {
  const std::vector<mov::Trunk> trees = { camp_test_birch (100.0f, 100.0f),
                                          camp_test_birch (104.0f, 100.0f) };
  const position_t between = position (Vec3 (102.0f, 10.0f, 100.3f));
  const std::optional<HammockSite> site =
    hammock_site_at (trees, between, camp_test_level);
  MOPPE_CHECK (site.has_value ());
  if (!site)
    return;
  // The straps are level, within reach, and on the trunks.
  MOPPE_CHECK_NEAR (position_value (site->strap[0])[1],
                    position_value (site->strap[1])[1],
                    1e-5f);
  MOPPE_CHECK (position_value (site->strap[0])[1] > 10.9f &&
               position_value (site->strap[0])[1] < 12.5f);
  MOPPE_CHECK_NEAR (std::fabs (position_value (site->strap[1])[0] -
                               position_value (site->strap[0])[0]),
                    4.0f,
                    1e-4f);
  MOPPE_CHECK_NEAR (
    meters_value (hammock_distance (*site, between)), 0.3f, 1e-4f);
  MOPPE_CHECK_NEAR (
    length (direction_value (hammock_along (*site))), 1.0f, 1e-5f);

  // Not from outside the pair, nor from far off to one side.
  MOPPE_CHECK (!hammock_site_at (
    trees, position (Vec3 (97.0f, 10.0f, 100.0f)), camp_test_level));
  MOPPE_CHECK (!hammock_site_at (
    trees, position (Vec3 (102.0f, 10.0f, 103.0f)), camp_test_level));
}

MOPPE_TEST (unfit_trees_carry_no_hammock) {
  const position_t between = position (Vec3 (102.0f, 10.0f, 100.0f));
  const auto hangs = [&] (std::vector<mov::Trunk> trees) {
    return hammock_site_at (trees, between, camp_test_level).has_value ();
  };
  // Too near, too far.
  MOPPE_CHECK (!hangs (
    { camp_test_birch (101.0f, 100.0f), camp_test_birch (103.2f, 100.0f) }));
  MOPPE_CHECK (!hangs (
    { camp_test_birch (99.0f, 100.0f), camp_test_birch (105.5f, 100.0f) }));
  // A spruce's skirts are in the way.
  MOPPE_CHECK (!hangs (
    { camp_test_spruce (100.0f, 100.0f), camp_test_birch (104.0f, 100.0f) }));
  // A sapling will not hold.
  mov::Trunk sapling = camp_test_birch (104.0f, 100.0f);
  sapling.height = 3.0f * u::m;
  sapling.radius = 0.03f * u::m;
  MOPPE_CHECK (!hangs ({ camp_test_birch (100.0f, 100.0f), sapling }));
  // A third tree stands between them.
  MOPPE_CHECK (!hangs ({ camp_test_birch (100.0f, 100.0f),
                         camp_test_birch (104.0f, 100.0f),
                         camp_test_birch (102.0f, 100.2f) }));
  // One stands a long step above the other.
  MOPPE_CHECK (!hangs ({ camp_test_birch (100.0f, 100.0f),
                         camp_test_birch (104.0f, 100.0f, 11.2f) }));
  // The ground rises into where the cloth would hang.
  const auto hummock = [] (plan_position_t at) {
    return terrain::surface_elevation_point (
      (10.0f +
       (std::fabs (plan_value (at).x () - 102.0f) < 0.6f ? 0.8f : 0.0f)) *
      u::m);
  };
  MOPPE_CHECK (!hammock_site_at (
    std::vector<mov::Trunk> { camp_test_birch (100.0f, 100.0f),
                              camp_test_birch (104.0f, 100.0f) },
    between,
    hummock));
}

MOPPE_TEST (the_head_lies_toward_the_higher_root) {
  const std::vector<mov::Trunk> trees = {
    camp_test_birch (100.0f, 100.0f, 10.5f), camp_test_birch (104.0f, 100.0f)
  };
  const std::optional<HammockSite> site = hammock_site_at (
    trees, position (Vec3 (102.0f, 10.0f, 100.0f)), camp_test_level);
  MOPPE_CHECK (site.has_value ());
  if (!site)
    return;
  MOPPE_CHECK_NEAR (position_value (site->strap[1])[0], 100.0f, 1e-4f);
  MOPPE_CHECK_NEAR (direction_value (hammock_along (*site))[0], -1.0f, 1e-5f);
}

MOPPE_TEST (a_tree_offers_all_clear_spans_and_the_preview_matches_the_bed) {
  std::vector<mov::Trunk> trees { camp_test_birch (100, 100, 10.1f),
                                  camp_test_birch (106.1f, 100),
                                  camp_test_birch (100, 104),
                                  camp_test_birch (93.5f, 100),
                                  camp_test_spruce (100, 96) };
  for (std::size_t i = 0; i < trees.size (); ++i)
    trees[i].tree_index = std::uint32_t (i);
  const auto choices = hammock_partners (trees, 0, camp_test_level);
  MOPPE_CHECK (choices.size () == 2);
  MOPPE_CHECK (choices[0].tree.tree_index == 1 && choices[0].end == 0);
  MOPPE_CHECK (choices[1].tree.tree_index == 2);
  MOPPE_CHECK (hammock_partners (trees, 4, camp_test_level).empty ());
  MOPPE_CHECK (hammock_partners (trees, 999, camp_test_level).empty ());
  const auto& site = choices[0].site;
  const auto middle = hammock_middle (site);
  const auto scanned =
    hammock_sites_near (trees, middle, .5f * u::m, camp_test_level);
  MOPPE_CHECK (scanned.size () == 1);
  MOPPE_CHECK (same_hammock_trees (site, scanned.front ()));
  const auto ordinary = hammock_site_at (trees, middle, camp_test_level);
  MOPPE_CHECK (ordinary && same_hammock_trees (site, *ordinary));

  const auto outline = hammock_outline (site);
  const auto& seat = outline.cloth[outline.cloth.size () / 2];
  MOPPE_CHECK (y_of (seat[1]) < y_of (seat[0]));
  MOPPE_CHECK (y_of (seat[1]) < y_of (middle) - .55f * u::m);
  MOPPE_CHECK (y_of (seat[1]) > 10.6f * u::m);
  MOPPE_CHECK ((seat[0] - seat[2]).magnitude () > .75f * u::m);
  for (const auto& end : { outline.cloth.front (), outline.cloth.back () })
    MOPPE_CHECK ((end[0] - end[2]).magnitude () < .002f * u::m);

  // A boulder can obstruct the span but cannot serve as a tree.
  auto boulder = camp_test_birch (103, 100);
  boulder.height = 1.f * u::m;
  trees.push_back (boulder);
  const auto left = hammock_partners (trees, 0, camp_test_level);
  MOPPE_CHECK (left.size () == 1 && left.front ().tree.tree_index == 2);
  MOPPE_CHECK (!hammock_site_at (trees, middle, camp_test_level, &site));
}

MOPPE_TEST (hanging_after_a_walk_rechecks_the_chosen_pair_not_the_nearest) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  std::vector<mov::Trunk> trees { camp_test_birch (100, 100, 0),
                                  camp_test_birch (106, 100, 0),
                                  camp_test_birch (103, 97, 0),
                                  camp_test_birch (103, 103, 0) };
  for (std::size_t i = 0; i < trees.size (); ++i)
    trees[i].tree_index = std::uint32_t (i);
  mov::TrunkField field;
  field.set_trunks (trees, {});
  const auto chosen = hammock_partners (trees, 0, [] (plan_position_t) {
    return terrain::surface_elevation_point (0.f * u::m);
  });
  MOPPE_CHECK (!chosen.empty ());
  const auto& aim = chosen.front ().site;
  auto& state = session.logic ();
  Surroundings around { .world = &world,
                        .surface = &surface,
                        .trunks = &field };
  const auto stand = [&] (float z) {
    session.walker ().spawn (position (Vec3 (103, 0, z)),
                             unit_direction (Vec3 (0, 0, 1)));
  };
  stand (100.5f);
  state.m_hammock_at_hand = hammock_in_reach (session, around);
  MOPPE_CHECK (state.m_hammock_at_hand.has_value ());
  MOPPE_CHECK (!same_hammock_trees (*state.m_hammock_at_hand, aim));
  state.m_canteen.state = Canteen::State::raw;
  const auto hang = [&] () -> std::optional<Affordance> {
    for (const auto& a : affordances (session, surface, &around))
      if (a.verb == Affordance::Verb::hang_hammock)
        return a;
    return {};
  };
  MOPPE_CHECK (!hang ()); // R still filters the water.
  around.hammock_aim = aim;
  stand (110);
  MOPPE_CHECK (!hang ());
  stand (100.5f);
  const auto offer = hang ();
  MOPPE_CHECK (offer.has_value ());
  perform (session, surface, &around, *offer);
  MOPPE_CHECK (state.m_camp.hung);
  MOPPE_CHECK (same_hammock_trees (state.m_camp.hammock, aim));
  MOPPE_CHECK (state.m_canteen.state == Canteen::State::raw);
  take_down_hammock (session);
  MOPPE_CHECK (field.remove_tree (1));
  MOPPE_CHECK (!hang ());
  perform (session, surface, &around, *offer);
  MOPPE_CHECK (!state.m_camp.hung);
}

MOPPE_TEST (the_nearest_site_prefers_open_sky_when_asked) {
  // A pair close by among spruce, and one farther off in the open.
  std::vector<mov::Trunk> trees = { camp_test_birch (100.0f, 100.0f),
                                    camp_test_birch (104.0f, 100.0f),
                                    camp_test_birch (160.0f, 100.0f),
                                    camp_test_birch (164.0f, 100.0f) };
  for (int i = 0; i < 6; ++i)
    trees.push_back (camp_test_spruce (98.0f + 2.0f * i, 104.0f));
  const position_t near = position (Vec3 (100.0f, 10.0f, 96.0f));
  const std::optional<HammockSite> nearest =
    nearest_hammock_site (trees, near, camp_test_level);
  const std::optional<HammockSite> open =
    nearest_hammock_site (trees, near, camp_test_level, 60.0f * u::m);
  MOPPE_CHECK (nearest.has_value () && open.has_value ());
  if (!nearest || !open)
    return;
  MOPPE_CHECK_NEAR (
    position_value (hammock_middle (*nearest))[0], 102.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (hammock_middle (*open))[0], 162.0f, 1e-3f);
}

MOPPE_TEST (a_sleeper_lies_in_the_sag_of_the_cloth) {
  const std::vector<mov::Trunk> trees = { camp_test_birch (100.0f, 100.0f),
                                          camp_test_birch (104.0f, 100.0f) };
  const HammockSite site = *hammock_site_at (
    trees, position (Vec3 (102.0f, 10.0f, 100.0f)), camp_test_level);
  const direction_t up = unit_direction (Vec3 (0, 1, 0));
  const AvatarSkeleton lying =
    pose_resting (site, 0.0f * u::rad, up, 0.0f * u::s);
  // Between the trees, below the straps, clear of the ground, on their
  // back with their head toward the second tree.
  MOPPE_CHECK (position_value (lying.pelvis)[0] > 101.0f &&
               position_value (lying.pelvis)[0] < 103.0f);
  MOPPE_CHECK (position_value (lying.pelvis)[1] <
               position_value (site.strap[0])[1] - 0.3f);
  MOPPE_CHECK (position_value (lying.pelvis)[1] > 10.45f);
  MOPPE_CHECK (direction_value (lying.forward)[1] > 0.9f);
  MOPPE_CHECK (position_value (lying.head)[0] >
               position_value (lying.pelvis)[0] + 0.4f);
  MOPPE_CHECK (position_value (lying.ankle[0])[0] <
               position_value (lying.pelvis)[0] - 0.5f);
  // Their eyes look up and along their own length.
  const position_t eye = resting_eye (site, 0.0f * u::rad);
  MOPPE_CHECK (length (position_value (eye) - position_value (lying.head)) <
               0.3f);
  const direction_t gaze =
    resting_gaze (site, 0.0f * u::rad, 1.1f * inclination[u::rad]);
  MOPPE_CHECK (direction_value (gaze)[1] > 0.8f &&
               direction_value (gaze)[0] < 0.0f);
  // A swing carries the sleeper sideways.
  const AvatarSkeleton swung =
    pose_resting (site, 0.3f * u::rad, up, 0.0f * u::s);
  MOPPE_CHECK (std::fabs (position_value (swung.pelvis)[2] -
                          position_value (lying.pelvis)[2]) > 0.1f);
}

MOPPE_TEST (hammock_entry_keeps_the_limbs_whole_from_either_side) {
  const std::vector trees { camp_test_birch (100.f, 100.f),
                            camp_test_birch (104.f, 100.f) };
  const auto site =
    *hammock_site_at (trees, position (Vec3 (102, 10, 100)), camp_test_level);
  const auto gaze = unit_direction (Vec3 (0, 1, 0));
  for (const int side : { -1, 1 }) {
    WalkerPose walker;
    walker.position = position (Vec3 (102, 10, 100 + .86f * side));
    // Include a glancing approach where the moving torso crosses the
    // direction exactly opposite the pack while lowering it.
    for (int i = 0; i < 32; ++i) {
      const auto a = .19634954f * i * u::rad;
      walker.heading = unit_direction (Vec3 (libm::cos (a), 0, libm::sin (a)));
      auto prev = pose_avatar (walker, {});
      for (int sample = 0; sample <= 180; ++sample) {
        const auto load = sample / 180.f * proportion[one];
        const auto body =
          pose_settling (site, .18f * u::rad, gaze, {}, walker, load);
        MOPPE_CHECK ((body.head - prev.head).magnitude () < .08f * u::m);
        MOPPE_CHECK ((body.pelvis - prev.pelvis).magnitude () < .044f * u::m);
        for (int j = 0; j < 2; ++j) {
          MOPPE_CHECK_NEAR (
            meters_value ((body.knee[j] - body.hip[j]).magnitude ()),
            .45f,
            .001f);
          MOPPE_CHECK_NEAR (
            meters_value ((body.wrist[j] - body.elbow[j]).magnitude ()),
            .27f,
            .001f);
          MOPPE_CHECK ((body.ankle[j] - prev.ankle[j]).magnitude () <
                       .075f * u::m);
          MOPPE_CHECK ((body.elbow[j] - prev.elbow[j]).magnitude () <
                       .115f * u::m);
        }
        if (body.loose_pack && prev.loose_pack) {
          MOPPE_CHECK (
            (body.loose_pack->centre - prev.loose_pack->centre).magnitude () <
            .065f * u::m);
          MOPPE_CHECK (dot (direction_value (body.loose_pack->forward),
                            direction_value (prev.loose_pack->forward)) > .90f);
        }
        prev = body;
      }
      MOPPE_CHECK (prev.loose_pack && !prev.wearing_pack);
      MOPPE_CHECK (prev.eyes_closed == 1.f * blend_weight[one]);
      MOPPE_CHECK_NEAR (
        position_value (prev.loose_pack->centre)[1], 10.268f, .002f);
    }
  }
}

MOPPE_TEST (the_footward_boot_clears_the_hem_first_from_either_side) {
  const std::vector trees { camp_test_birch (100.f, 100.f),
                            camp_test_birch (104.f, 100.f) };
  const auto site =
    *hammock_site_at (trees, position (Vec3 (102, 10, 100)), camp_test_level);
  const auto gaze = unit_direction (Vec3 (0, 1, 0));
  for (int side : { -1, 1 }) {
    WalkerPose walker;
    walker.position = position (Vec3 (102, 10, 100 + .86f * side));
    walker.heading = unit_direction (Vec3 (0, 0, -side));
    const auto at = [&] (proportion_t load) {
      return pose_settling (site, {}, gaze, {}, walker, load);
    };
    const auto sitting = at (.39f * proportion[one]);
    const auto swing = at (.60f * proportion[one]);
    const auto first = side > 0 ? 0 : 1;
    const auto set_down = at (.368f * proportion[one]);
    MOPPE_CHECK (set_down.loose_pack.has_value ());
    if (set_down.loose_pack) {
      const auto& pack = *set_down.loose_pack;
      MOPPE_CHECK (
        (hand_grip (set_down, 1 - first) - pack.handle ()).magnitude () <
        .001f * u::m);
    }
    MOPPE_CHECK (y_of (swing.ankle[first]) > y_of (swing.pelvis));
    MOPPE_CHECK (y_of (swing.ankle[first]) >
                 y_of (swing.ankle[1 - first]) + .23f * u::m);
    for (int i = 0; i < 2; ++i)
      MOPPE_CHECK (y_of (sitting.ankle[i]) < 10.15f * u::m);
    MOPPE_CHECK (sitting.loose_pack && !sitting.wearing_pack);
  }
}

MOPPE_TEST (getting_up_midway_preserves_the_load_on_the_hammock) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto& camp = session.logic ().m_camp;
  camp.hung = true;
  auto& now = session.logic ().m_total_time;
  now = play_time (10.);
  lie_down (session);
  now = play_time (11.46);
  const auto halfway = hammock_load (camp, now);
  MOPPE_CHECK (halfway > .4f * proportion[one] &&
               halfway < .6f * proportion[one]);
  get_up (session);
  MOPPE_CHECK (!camp.resting);
  MOPPE_CHECK_NEAR (hammock_load (camp, now).numerical_value_in (one),
                    halfway.numerical_value_in (one),
                    .00001f);
  now = play_time (11.79);
  const auto rising = hammock_load (camp, now);
  MOPPE_CHECK (rising < halfway && rising > proportion_t {});
  lie_down (session);
  MOPPE_CHECK (hammock_load (camp, now) == rising);
  MOPPE_CHECK (hammock_load (camp, play_time (14.)) == 1.f * proportion[one]);
  camp.place_rest.kind = PlaceRest::Kind::bench;
  MOPPE_CHECK (hammock_load (camp, play_time (14.)) == proportion_t {});
}

MOPPE_TEST (snow_thaws_as_a_campfire_catches_and_returns_after_dousing) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  const auto hearth = position (Vec3 (12, 0, 5));
  auto& now = session.logic ().m_total_time;
  const auto radius = [&] {
    return hearth_thaw (session.logic ().m_camp, now);
  };

  now = play_time (10.);
  MOPPE_CHECK (radius () == meters_t {});
  light_fire (session, hearth);
  const auto small = radius ();
  MOPPE_CHECK (small > meters_t {});
  now = play_time (11.);
  const auto growing = radius ();
  MOPPE_CHECK (small < growing && growing < fire_thaw_radius);
  douse_fire (session);
  MOPPE_CHECK (radius () == growing);
  now = play_time (12.);
  light_fire (session, hearth);
  MOPPE_CHECK (radius () == growing);
  now = play_time (16.);
  MOPPE_CHECK (radius () < .4f * u::m);
  now = play_time (42.);
  MOPPE_CHECK (radius () > .75f * u::m && radius () < 1.f * u::m);
  now = play_time (71.);
  MOPPE_CHECK (radius () < fire_thaw_radius);
  now = play_time (72.);
  MOPPE_CHECK (radius () == 1.5f * u::m);
  douse_fire (session);
  now = play_time (77.);
  MOPPE_CHECK (radius () > meters_t {} && radius () < fire_thaw_radius);
  now = play_time (82.);
  MOPPE_CHECK (radius () == meters_t {});
}

MOPPE_TEST (the_fire_catches_burns_and_dies) {
  Camp camp;
  MOPPE_CHECK (fire_burn (camp, play_time (10.0)).numerical_value_in (one) ==
               0.0f);
  camp.fire = true;
  camp.fire_time = play_time (10.0);
  camp.hearth = position (Vec3 (5.0f, 2.0f, 7.0f));
  MOPPE_CHECK (fire_burn (camp, play_time (10.0)).numerical_value_in (one) >
               0.0f);
  MOPPE_CHECK (fire_burn (camp, play_time (11.0)).numerical_value_in (one) <
               fire_burn (camp, play_time (13.0)).numerical_value_in (one));
  MOPPE_CHECK_NEAR (
    fire_burn (camp, play_time (20.0)).numerical_value_in (one), 1.0f, 1e-5f);
  MOPPE_CHECK (position_value (fire_light_position (camp.hearth))[1] > 2.2f);
  // Its light is warm and never still.
  const DisplayColor light =
    fire_light_color (1.0f * proportion[one], 3.0f * u::s);
  MOPPE_CHECK (light.red > light.green && light.green > light.blue);
  MOPPE_CHECK (fire_light_color (1.0f * proportion[one], 3.1f * u::s).red !=
               light.red);
  camp.fire = false;
  camp.fire_time = play_time (30.0);
  MOPPE_CHECK (fire_burn (camp, play_time (29.0)).numerical_value_in (one) ==
               0.0f);
  MOPPE_CHECK (fire_burn (camp, play_time (30.5)).numerical_value_in (one) <
               1.0f);
  MOPPE_CHECK (fire_burn (camp, play_time (32.0)).numerical_value_in (one) ==
               0.0f);

  // Getting in and out of the hammock eases its load.
  camp.resting = true;
  camp.rest_time = play_time (40.0);
  MOPPE_CHECK (hammock_load (camp, play_time (40.0)).numerical_value_in (one) ==
               0.0f);
  MOPPE_CHECK_NEAR (
    hammock_load (camp, play_time (43.0)).numerical_value_in (one),
    1.0f,
    1e-5f);
  camp.resting = false;
  camp.rest_time = play_time (50.0);
  MOPPE_CHECK_NEAR (
    hammock_load (camp, play_time (50.0)).numerical_value_in (one),
    1.0f,
    1e-5f);
  MOPPE_CHECK (hammock_load (camp, play_time (52.0)).numerical_value_in (one) ==
               0.0f);
}

MOPPE_TEST (cooking_shot_turns_once_and_releases_when_dismissed) {
  Pan pan = pan_set_on (position (Vec3 (0, 0, 1.3f)), position_t {});
  pan.since = play_time (100.);
  pan.watch_until = play_time (112.);
  MOPPE_CHECK (pan_focus (pan, pan.since) == proportion_t {});
  MOPPE_CHECK (pan_focus (pan, play_time (102.)) == 1.f * proportion[one]);
  MOPPE_CHECK (!can_turn (pan, play_time (102.)));
  MOPPE_CHECK (can_turn (pan, play_time (103.)));
  MOPPE_CHECK (!can_turn (pan, play_time (105.4)));
  pan.turn_at = 3.f * u::s;
  MOPPE_CHECK (!can_turn (pan, play_time (104.)));
  MOPPE_CHECK (pan_motion (3.43f * u::s, pan.turn_at).flight > .10f * u::m);
  const auto settled = pan_motion (4.1f * u::s, pan.turn_at);
  MOPPE_CHECK (settled.turned == 1.f * proportion[one]);
  MOPPE_CHECK (settled.flight == meters_t {});
  MOPPE_CHECK (abs (settled.lift) < .001f * u::m);
  pan.watch_until = play_time (100.7);
  const auto early = pan_focus (pan, pan.watch_until);
  MOPPE_CHECK (early > proportion_t {} && early < 1.f * proportion[one]);
  MOPPE_CHECK (pan_focus (pan, play_time (101.)) < early);
  MOPPE_CHECK (pan_focus (pan, play_time (101.6)) == proportion_t {});
  MOPPE_CHECK (pan_cooked (pan, play_time (109.)) == 1.f * doneness[one]);
}

MOPPE_TEST (the_cooking_hand_tracks_the_pitch_of_the_pan) {
  WalkerPose walker;
  const auto pan = pan_set_on (position (Vec3 (0, 0, 1.3f)), walker.position);
  for (int i = 0; i < 60; ++i) {
    const auto age = (4.f + i / 60.f) * u::s;
    tend_pan (walker, pan.place, pan.yaw, age, 4.f * u::s);
    const auto pose = pose_avatar (walker, age);
    const auto reach = hand_grip (pose, 1) - walker.position;
    MOPPE_CHECK_NEAR (
      meters_value ((reach - walker.pan_grip).magnitude ()), 0.f, .009f);
  }
  walker.heading = -walker.heading;
  tend_pan (walker, pan.place, pan.yaw, 4.f * u::s, Pan::auto_turn);
  MOPPE_CHECK (walker.tending == proportion_t {});
}

MOPPE_TEST (supper_brings_the_spoon_to_the_lips) {
  WalkerPose walker;
  auto body = pose_avatar (walker, {});
  MOPPE_CHECK (!body.spoon);
  for (int i = 1; i <= 60; ++i) {
    walker.bite = i / 60.f * proportion[one];
    const auto prev = body;
    body = pose_avatar (walker, {});
    MOPPE_CHECK (body.spoon.has_value ());
    MOPPE_CHECK ((body.wrist[1] - prev.wrist[1]).magnitude () < .03f * u::m);
    MOPPE_CHECK ((body.elbow[1] - prev.elbow[1]).magnitude () < .04f * u::m);
    if (body.hand[1]) {
      const auto forearm = direction_of (
        quantity_cast<isq::displacement> (body.wrist[1] - body.elbow[1]));
      MOPPE_CHECK (dot (direction_value (body.hand[1]->fingers),
                        direction_value (forearm)) > .51f);
    }
  }
  if (!body.spoon)
    return;
  const auto grip = hand_grip (body, 1);
  const auto bowl = grip + quantity_cast<isq::position_vector> (
                             along (body.spoon->axis, SpoonFrame::reach));
  const auto mouth = body.neck + quantity_cast<isq::position_vector> (
                                   along (body.head_forward, .154f * u::m) +
                                   along (body.head_up, .093f * u::m));
  MOPPE_CHECK ((bowl - mouth).magnitude () < .002f * u::m);
  MOPPE_CHECK ((grip - mouth).magnitude () > .12f * u::m);
  MOPPE_CHECK (body.eyes_closed > .8f * blend_weight[one]);
  walker.rod = RodPose {};
  MOPPE_CHECK (!pose_avatar (walker, {}).spoon);
}

MOPPE_TEST (a_companions_fire_cooks_one_meal_even_if_the_camera_leaves) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (123, 0, 190)),
                           unit_direction (Vec3 (0, 0, 1)));
  auto& state = session.logic ();
  auto& camp = state.m_camp;
  auto& now = state.m_total_time;
  state.m_health = 10.f * health[one];
  state.m_fishing.creel.fish.push_back ({ .kind = FishKind::perch });
  state.m_basket.eggs = 1;
  state.m_basket.picked = { 7, 15 };
  CompanionSnapshot peer;
  peer.hearth_laid = true;
  peer.hearth = position (Vec3 (123, .54f, 191.3f));
  peer.fire_burn = 1.f * proportion[one];
  const Surroundings around { .world = &world,
                              .surface = &surface,
                              .grill = peer.hearth,
                              .companions = { &peer, 1 } };
  MOPPE_CHECK (!fire_place (session, around));
  const auto use = [&] {
    InputFrame press { .use = true };
    press_buttons (session, surface, &around, press);
    MOPPE_CHECK (!press.use);
  };
  now = play_time (10.);
  MOPPE_CHECK (supper_at_hand (session, around) == Supper::fry);
  use ();
  MOPPE_CHECK (camp.pan.on && !camp.fire && camp.pan.has_fish);
  MOPPE_CHECK_NEAR (meters_value (y_of (camp.pan.place)), .91f, .001f);
  MOPPE_CHECK (camp.pan.eggs == 1 && camp.pan.count == 1);
  MOPPE_CHECK (state.m_fishing.creel.kept () == 0 && state.m_basket.eggs == 0);
  MOPPE_CHECK (state.m_basket.used == 1);
  now = play_time (13.38);
  MOPPE_CHECK (supper_at_hand (session, around) == Supper::turn);
  use ();
  MOPPE_CHECK_NEAR (seconds_value (camp.pan.turn_at), 3.38f, .001f);
  MOPPE_CHECK (supper_at_hand (session, around) == Supper::frying);
  InputFrame leave { .drive = 1.f * control_signal[one] };
  tend_by_hand (session, around, leave, .016f * u::s);
  MOPPE_CHECK (leave.drive == 1.f * control_signal[one]);
  now = play_time (14.5);
  MOPPE_CHECK (pan_focus (camp.pan, now) == proportion_t {});
  now = play_time (19.1);
  MOPPE_CHECK (supper_at_hand (session, around) == Supper::eat);
  use ();
  MOPPE_CHECK (!camp.pan.on && camp.ate_fish && camp.ate_eggs == 1);
  MOPPE_CHECK (state.m_health == 90.f * health[one]);
  MOPPE_CHECK (state.m_basket.used == 1);
  MOPPE_CHECK (supper_at_hand (session, around) == Supper::fry);
}

MOPPE_TEST (a_chosen_beacon_cannot_silently_change_to_another_cooks_fire) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (123, 0, 190)),
                           unit_direction (Vec3 (0, 0, 1)));
  auto& state = session.logic ();
  state.m_basket.eggs = 1;
  state.m_beacon_burn = { 1.f * proportion[one] };
  state.m_beacons.resize (1);
  PlacesPlan places;
  places.sanctuaries.resize (1);
  const auto beacon = position (Vec3 (123, 0, 192));
  places.sanctuaries[0].hearth = beacon;
  CompanionSnapshot peer;
  peer.hearth_laid = true;
  peer.hearth = position (Vec3 (122, 0, 190));
  peer.fire_burn = 1.f * proportion[one];
  Surroundings around { .world = &world,
                        .surface = &surface,
                        .places = &places,
                        .companions = { &peer, 1 } };
  MOPPE_CHECK (fire_at_hand (session, around) == peer.hearth);
  around.hearth_aim = beacon;
  MOPPE_CHECK (fire_at_hand (session, around) == beacon);
  state.m_beacon_burn[0] = {};
  MOPPE_CHECK (!fire_at_hand (session, around));
  cook (session, around);
  MOPPE_CHECK (!state.m_camp.pan.on && state.m_basket.eggs == 1);
  state.m_beacon_burn[0] = 1.f * proportion[one];
  cook (session, around);
  MOPPE_CHECK (state.m_camp.pan.on && state.m_camp.pan.eggs == 1);
  MOPPE_CHECK ((state.m_camp.pan.place - beacon).magnitude () < 1.f * u::m);
}

MOPPE_TEST (a_pan_left_behind_still_owns_supper_across_restore) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  const auto home = position (Vec3 (123, 0, 190));
  const auto ahead = unit_direction (Vec3 (0, 0, 1));
  session.walker ().spawn (home, ahead);
  auto& state = session.logic ();
  auto& camp = state.m_camp;
  state.m_total_time = play_time (10.);
  state.m_health = 10.f * health[one];
  state.m_basket.eggs = Pan::room + 1;
  const auto grill = position (Vec3 (123, .54f, 191));
  CompanionSnapshot peer;
  peer.hearth_laid = true;
  peer.hearth = position (Vec3 (123, 0, 201));
  peer.fire_burn = 1.f * proportion[one];
  const Surroundings around { .world = &world,
                              .surface = &surface,
                              .grill = grill,
                              .companions = { &peer, 1 } };
  auto directed = around;
  directed.hearth_aim = grill;
  InputFrame press { .light_fire = true };
  press_buttons (session, surface, &directed, press);
  MOPPE_CHECK (camp.fire && camp.hearth == grill);
  state.m_total_time = play_time (14.);
  cook (session, around);
  MOPPE_CHECK (camp.pan.on && state.m_basket.eggs == 1);
  const auto place = camp.pan.place;
  session.walker ().spawn (position (Vec3 (123, 0, 200)), ahead);
  MOPPE_CHECK (!fire_place (session, directed));
  state.m_total_time = play_time (24.);
  const auto away = session.state ();
  const auto return_for_supper = [&] {
    // Enough food and heat for another meal, but only one pan.
    MOPPE_CHECK (fire_at_hand (session, around) == peer.hearth);
    MOPPE_CHECK (supper_at_hand (session, around) == Supper::none);
    cook (session, around);
    MOPPE_CHECK (camp.pan.on && camp.pan.place == place);
    MOPPE_CHECK (state.m_basket.eggs == 1);
    session.walker ().spawn (home, ahead);
    MOPPE_CHECK (supper_at_hand (session, around) == Supper::eat);
    state.m_total_time = play_time (65.);
    MOPPE_CHECK (supper_at_hand (session, around) == Supper::eat_burnt);
    cook (session, around);
    MOPPE_CHECK (!camp.pan.on && camp.ate_eggs == Pan::room);
    MOPPE_CHECK (camp.ate_time == state.m_total_time);
    MOPPE_CHECK (state.m_health == 30.f * health[one]);
    MOPPE_CHECK (supper_at_hand (session, around) == Supper::fry);
    cook (session, around);
    MOPPE_CHECK (camp.pan.on && camp.pan.eggs == 1);
    MOPPE_CHECK (state.m_basket.eggs == 0 &&
                 state.m_health == 30.f * health[one]);
  };
  return_for_supper ();
  session.restore (away);
  return_for_supper ();
}

MOPPE_TEST (mushrooms_fry_then_keep_then_burn) {
  const Pan pan = [] {
    Pan set =
      pan_set_on (position (Vec3 (10, 5, 10)), position (Vec3 (12, 5, 10)));
    set.since = play_time (100.0);
    return set;
  }();
  // On the cook's side of the fire, the handle toward them.
  MOPPE_CHECK (position_value (pan.place)[0] > 10.2f &&
               position_value (pan.place)[0] < 10.6f);
  MOPPE_CHECK_NEAR (pan.yaw.numerical_value_in (u::rad), 0.0f, 1e-4f);
  MOPPE_CHECK_NEAR (
    pan_cooked (pan, play_time (100.0)).numerical_value_in (one), 0.0f, 1e-6f);
  MOPPE_CHECK (pan_cooked (pan, play_time (104.0)).numerical_value_in (one) >
               0.3f);
  MOPPE_CHECK (pan_cooked (pan, play_time (104.0)).numerical_value_in (one) <
               1.0f);
  // Fried, and good for half a minute.
  MOPPE_CHECK_NEAR (
    pan_cooked (pan, play_time (110.0)).numerical_value_in (one), 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (
    pan_cooked (pan, play_time (139.0)).numerical_value_in (one), 1.0f, 1e-6f);
  // Then it burns.
  MOPPE_CHECK (pan_cooked (pan, play_time (150.0)).numerical_value_in (one) >
               1.4f);
  MOPPE_CHECK_NEAR (
    pan_cooked (pan, play_time (400.0)).numerical_value_in (one), 2.0f, 1e-6f);
  Pan off = pan;
  off.on = false;
  MOPPE_CHECK_NEAR (
    pan_cooked (off, play_time (120.0)).numerical_value_in (one), 0.0f, 1e-6f);
}

MOPPE_TEST (camp_fishing_and_mushrooms_guard_degenerate_inputs) {
  // Degenerate zero-span hammock site and zero-length fish in pan stay finite.
  HammockSite degenerate {};
  render::DrawList dl;
  draw_hammock (dl, degenerate, 0.5f * proportion[one], 0.0f * u::rad);
  const AvatarSkeleton resting = pose_resting (
    degenerate, 0.0f * u::rad, unit_direction (Vec3 (0, 1, 0)), 0.0f * u::s);
  MOPPE_CHECK (std::isfinite (position_value (resting.pelvis)[1]));

  Fish bad_fish {};
  bad_fish.kind = static_cast<FishKind> (99);
  bad_fish.length = -1.0f * u::m;
  MOPPE_CHECK (fish_name (bad_fish.kind) != nullptr);
  MOPPE_CHECK (play_seconds (bad_fish) > 0.0f * u::s);
  draw_pan (dl,
            position (Vec3 (0, 0, 0)),
            0.0f * u::rad,
            {},
            0.5f * doneness[one],
            &bad_fish,
            0);

  // Out-of-range mushroom kind and unloaded MushroomPatch queries stay safe.
  MOPPE_CHECK (mushroom_name (static_cast<MushroomKind> (99)) != nullptr);
  MushroomPatch empty_patch;
  MOPPE_CHECK (!empty_patch
                  .within_reach (position (Vec3 (0, 0, 0)),
                                 unit_direction (Vec3 (0, 0, 1)))
                  .has_value ());
  MOPPE_CHECK (!empty_patch.nearest (position (Vec3 (0, 0, 0)), 10.0f * u::m)
                  .has_value ());
  MOPPE_CHECK (empty_patch
                 .within (position (Vec3 (0, 0, 0)),
                          std::numeric_limits<float>::quiet_NaN () * u::m)
                 .empty ());

  // NaN times, positions, and trunks must not break sorting or return NaN.
  const play_time_t nan_time =
    play_time (std::numeric_limits<double>::quiet_NaN ());
  Camp camp {};
  camp.resting = true;
  camp.fire = true;
  MOPPE_CHECK (
    std::isfinite (hammock_load (camp, nan_time).numerical_value_in (one)));
  MOPPE_CHECK (
    std::isfinite (fire_burn (camp, nan_time).numerical_value_in (one)));
  const DisplayColor col = fire_light_color (
    std::numeric_limits<float>::quiet_NaN () * proportion[one],
    std::numeric_limits<float>::quiet_NaN () * u::s);
  MOPPE_CHECK (std::isfinite (col.red) && std::isfinite (col.green) &&
               std::isfinite (col.blue));
  Pan pan {};
  pan.on = true;
  MOPPE_CHECK_NEAR (
    pan_cooked (pan, nan_time).numerical_value_in (one), 0.0f, 1e-6f);
  const position_t nan_pos =
    position (Vec3 (std::numeric_limits<float>::quiet_NaN (), 0.0f, 0.0f));
  MOPPE_CHECK (!(hammock_distance (degenerate, nan_pos) < 10.0f * u::m));
  mov::Trunk bad_trunk {};
  bad_trunk.root = nan_pos;
  bad_trunk.height = 10.0f * u::m;
  bad_trunk.radius = 0.25f * u::m;
  bad_trunk.clear = 4.0f * u::m;
  const std::vector<mov::Trunk> trunks = { bad_trunk,
                                           camp_test_birch (0.0f, 0.0f),
                                           camp_test_birch (4.0f, 0.0f) };
  MOPPE_CHECK (
    nearest_hammock_site (trunks, position (Vec3 (2, 10, 0)), camp_test_level)
      .has_value ());
  MOPPE_CHECK (
    !nearest_hammock_site (trunks, nan_pos, camp_test_level).has_value ());
  MOPPE_CHECK (
    !hammock_sites_near (
       trunks, position (Vec3 (2, 10, 0)), 20.0f * u::m, camp_test_level)
       .empty ());
  MOPPE_CHECK (
    hammock_sites_near (trunks,
                        position (Vec3 (2, 10, 0)),
                        std::numeric_limits<float>::quiet_NaN () * u::m,
                        camp_test_level)
      .empty ());
}

MOPPE_TEST (a_bank_preserves_the_picked_water_even_with_a_crowded_shore) {
  using V = Affordance::Verb;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (2.f * u::m));
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.water_level = 1.f * u::m;
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (123, 3, 190)),
                           unit_direction (Vec3 (0, 0, 1)));
  auto& state = session.logic ();
  state.m_camp.hung = true;
  auto& site = state.m_camp.hammock;
  site.strap[0] = position (Vec3 (121, 4, 191));
  site.strap[1] = position (Vec3 (125, 4, 191));
  MushroomPlan caps;
  MushroomSite cap;
  cap.base = terrain::torus_position (Vec3 (123, 3, 191));
  cap.kind = MushroomKind::porcini;
  caps.sites.push_back (cap);
  MushroomPatch patch;
  patch.rebuild (std::move (caps));
  Surroundings around {
    .world = &world, .surface = &surface, .water = &water, .mushrooms = &patch
  };
  const auto offer = [&] (V action) -> std::optional<Affordance> {
    for (const auto& a : affordances (session, surface, &around))
      if (a.verb == action && !a.refused)
        return a;
    return {};
  };
  // E still picks the cap and R packs the bed. The sleeping fabric,
  // fishing water and canteen are also addressable directly.
  MOPPE_CHECK (offer (V::pick) && offer (V::pick)->prompted);
  MOPPE_CHECK (offer (V::lie_down) && !offer (V::lie_down)->prompted);
  MOPPE_CHECK (offer (V::take_down_hammock).has_value ());
  MOPPE_CHECK (!offer (V::take_water) && !offer (V::cast));
  around.cast_aim = position (Vec3 (123, 2, 198));
  MOPPE_CHECK (offer (V::cast).has_value ());
  around.cast_aim.reset ();
  for (const auto z : { 188.f, 194.5f }) {
    around.scoop_aim = position (Vec3 (123, 2, z));
    MOPPE_CHECK (!offer (V::take_water));
  }
  around.scoop_aim = position (Vec3 (123, 2, 192));
  const auto scoop = offer (V::take_water);
  MOPPE_CHECK (scoop && !scoop->button);
  mov::attach_floors (surface, [] (plan_position_t) {
    return terrain::surface_elevation_point (2.1f * u::m);
  });
  perform (session, surface, &around, *scoop);
  mov::attach_floors (surface, {});
  MOPPE_CHECK (state.m_canteen.state == Canteen::State::empty);
  perform (session, surface, &around, *scoop);
  MOPPE_CHECK (state.m_canteen.state == Canteen::State::raw);
  MOPPE_CHECK (state.m_canteen.source == Waters::still);
  MOPPE_CHECK (!offer (V::take_water));
  MOPPE_CHECK (state.m_camp.hung && state.m_basket.picked.empty ());
}

MOPPE_TEST (an_aimed_cast_checks_the_stand_and_hits_the_chosen_patch) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  terrain::WaterSheets water (surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (2.f * u::m));
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.water_level = 1.f * u::m;
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (123, 3, 190)),
                           unit_direction (Vec3 (0, 0, 1)));
  Surroundings around { .world = &world, .surface = &surface, .water = &water };
  const auto free = water_ahead (session, around);
  MOPPE_CHECK (free.has_value ());
  MOPPE_CHECK (z_of (free->aim) == 190.f * u::m + longest_cast);
  // Behind the angler, too close and out of reach.
  for (const auto z : { 183.f, 193.f, 203.f }) {
    around.cast_aim = position (Vec3 (123, 2, z));
    MOPPE_CHECK (!water_ahead (session, around));
  }
  around.cast_aim = position (Vec3 (123.2f, -5, 197.75f));
  mov::attach_floors (surface, [] (plan_position_t) {
    return terrain::surface_elevation_point (2.1f * u::m);
  });
  const bool through_deck = water_ahead (session, around).has_value ();
  mov::attach_floors (surface, {});
  MOPPE_CHECK (!through_deck);
  cast (session, around);
  auto& state = session.logic ();
  auto& line = state.m_fishing.line;
  MOPPE_CHECK (line.phase == Line::Phase::casting);
  MOPPE_CHECK (x_of (line.aim) == 123.2f * u::m);
  MOPPE_CHECK (z_of (line.aim) == 197.75f * u::m);
  MOPPE_CHECK (y_of (line.aim) == 2.f * u::m);

  const auto act = [&] {
    for (const auto& a : affordances (session, surface, &around))
      if (a.verb == Affordance::Verb::tend_line)
        return a;
    return Affordance {};
  };
  using M = Affordance::Moment;
  MOPPE_CHECK (act ().moment == M::busy);
  line.phase = Line::Phase::waiting;
  const auto wind = act ();
  MOPPE_CHECK (wind.moment == M::wind);
  line.phase = Line::Phase::biting;
  const auto strike = act ();
  MOPPE_CHECK (strike.moment == M::strike && !strike.same_offer (wind));
  ++line.casts;
  MOPPE_CHECK (!act ().same_offer (strike));
}

MOPPE_TEST (the_bait_and_the_cursor_use_the_same_refined_riverbed) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    128, 128, spatial_extent_in_metres (Vec3 (2048, 0, 2048))));
  auto& land = spatial::get<terrain::surface_elevation> (surface);
  std::ranges::fill (land, terrain::surface_elevation_point (50.f * u::m));
  spatial::get<terrain::surface_elevation> (
    surface[terrain::TerrainIndex { 32, 32 }]) =
    terrain::surface_elevation_point (57.f * u::m);
  map::rebuild_geometry (surface);
  const auto aim = position (Vec3 (513, 0, 513));
  terrain::TileRefinementParameters params;
  params.steps = terrain::iteration_count (1);
  terrain::FineTerrainCache cache (surface.domain (), land, params);
  cache.prime_around (plan (aim), 0);
  cache.wait_idle ();
  // Put the water exactly between the two decisions so the result
  // depends on the bed, independent of the direction of refinement.
  const auto coarse = mov::ground_under (surface, aim);
  const auto refined =
    meters_t (cache.sample_height (plan (aim)).value ().delta_from_zero ());
  const auto level = .5f * (coarse + refined) + fishing_depth;
  terrain::WaterSheets water (surface.domain ());
  std::ranges::fill (spatial::get<terrain::surface_elevation> (water),
                     terrain::surface_elevation_point (level));
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (2048, 60, 2048));
  world.water_level = 1.f * u::m;
  world.resolution = 128;
  GameSession session (world, surface);
  session.start_on_foot ();
  session.walker ().spawn (position (Vec3 (513, 58, 505)),
                           unit_direction (Vec3 (0, 0, 1)));
  const Surroundings around {
    .world = &world, .surface = &surface, .water = &water, .cast_aim = aim
  };
  const auto before = water_ahead (session, around);
  mov::attach_refinement (surface, &cache);
  const auto after = water_ahead (session, around);
  mov::attach_refinement (surface, nullptr);
  MOPPE_CHECK (abs (refined - coarse) > .01f * u::m);
  MOPPE_CHECK (before.has_value () != after.has_value ());
  MOPPE_CHECK (after.has_value () == (level - refined >= fishing_depth));
}

MOPPE_TEST (place_rest_keeps_each_hand_and_foot_on_its_own_side) {
  for (auto kind : { PlaceRest::Kind::bench, PlaceRest::Kind::shelter }) {
    const auto body = pose_place_rest (
      PlaceRest { .kind = kind }, radians_t {}, inclination_t {}, seconds_t {});
    for (auto joints : { body.shoulder,
                         body.elbow,
                         body.wrist,
                         body.hip,
                         body.knee,
                         body.ankle })
      MOPPE_CHECK (x_of (joints[0]) < x_of (joints[1]));
  }
}

MOPPE_TEST (place_rest_keeps_feet_apart_and_brings_the_pack_with_the_hand) {
  for (const bool bench : { true, false }) {
    const PlaceRest rest { .kind = bench ? PlaceRest::Kind::bench
                                         : PlaceRest::Kind::shelter };
    WalkerPose walker;
    walker.position =
      position (Vec3 (.38f, bench ? 0.f : -.36f, bench ? .64f : 1.43f));
    walker.body.active = true;
    walker.body.breath = .62f * blend_weight[one];
    walker.body.depth = .91f * blend_weight[one];
    walker.body.fatigue = .73f * blend_weight[one];
    for (int turn = 0; turn < 16; ++turn) {
      const auto a = .39269908f * turn * u::rad;
      walker.heading =
        unit_direction (Vec3 (libm::cos (a), 0.f, libm::sin (a)));
      auto prev = pose_avatar (walker, {});
      for (int step = 0; step <= 180; ++step) {
        const auto load = step / 180.f * proportion[one];
        const auto p = pose_sitting (rest, {}, {}, {}, walker, load);
        MOPPE_CHECK (p.body.active && p.body.breath == walker.body.breath);
        MOPPE_CHECK ((p.head - prev.head).magnitude () < .045f * u::m);
        MOPPE_CHECK ((p.pelvis - prev.pelvis).magnitude () < .032f * u::m);
        for (int i = 0; i < 2; ++i) {
          MOPPE_CHECK ((p.knee[i] - prev.knee[i]).magnitude () < .055f * u::m);
          MOPPE_CHECK ((p.elbow[i] - prev.elbow[i]).magnitude () <
                       .086f * u::m);
          MOPPE_CHECK_NEAR (
            meters_value ((p.wrist[i] - p.elbow[i]).magnitude ()), .27f, .001f);
          MOPPE_CHECK_NEAR (
            meters_value ((p.knee[i] - p.hip[i]).magnitude ()), .45f, .001f);
        }
        if (p.loose_pack && prev.loose_pack)
          MOPPE_CHECK (
            (p.loose_pack->centre - prev.loose_pack->centre).magnitude () <
            .055f * u::m);
        if (load >= .27f * proportion[one] && load <= .60f * proportion[one]) {
          MOPPE_CHECK (p.loose_pack.has_value ());
          const auto& bag = *p.loose_pack;
          MOPPE_CHECK ((hand_grip (p, 0) - bag.handle ()).magnitude () <
                       .001f * u::m);
          // The fingers curl across the leather loop.
          const auto loop =
            cross (direction_value (bag.up), direction_value (bag.forward));
          MOPPE_CHECK (p.hand[0].has_value ());
          MOPPE_CHECK (
            std::abs (dot (loop, direction_value (p.hand[0]->fingers))) < .01f);
        }
        prev = p;
      }
      MOPPE_CHECK (prev.loose_pack && !prev.wearing_pack);
      MOPPE_CHECK_NEAR (position_value (prev.loose_pack->centre)[1],
                        bench ? .752f : .210f,
                        .001f);
      MOPPE_CHECK (x_of (prev.wrist[0]) < x_of (prev.wrist[1]));
      MOPPE_CHECK (x_of (prev.knee[0]) < x_of (prev.knee[1]));
      MOPPE_CHECK (x_of (prev.ankle[0]) < x_of (prev.ankle[1]));
      MOPPE_CHECK (y_of (prev.toe[0]) >= -.058f * u::m);
      MOPPE_CHECK (y_of (prev.heel[1]) >= -.058f * u::m);
    }
  }
}

MOPPE_TEST (place_rest_transfers_support_between_palms_without_sliding_boots) {
  PlaceRest rest { .kind = PlaceRest::Kind::bench };
  WalkerPose walker;
  auto& b = walker.body;
  b.active = true;
  b.depth = .83f * blend_weight[one];
  const auto seat = [&] (auto side, auto breath) {
    b.posture.support = side * control_signal[one];
    b.posture.fore = (-.22f + .3f * side) * control_signal[one];
    b.posture.attention = .49f * side * u::rad;
    b.posture.head_turn = .32f * side * u::rad;
    b.posture.chest_turn = .10f * side * u::rad;
    b.breath = breath * blend_weight[one];
    return pose_sitting (rest, {}, {}, {}, walker, 1.f * proportion[one]);
  };
  const auto start = seat (-.64f, .05f);
  auto prev = start;
  for (int tick = 0; tick <= 180; ++tick) {
    const auto t = tick / 180.f;
    const auto pose = seat (-.64f + 1.28f * t, .05f + .76f * t);
    MOPPE_CHECK ((pose.head - prev.head).magnitude () < .005f * u::m);
    // Keep room for the pack lid and the bent sleeve as weight
    // comes over the palm on the luggage side of the bench.
    MOPPE_CHECK (pose.loose_pack.has_value ());
    const auto& bag = *pose.loose_pack;
    const auto gap = quantity_cast<isq::length> (
      dot (pose.elbow[0] - bag.centre, bag.forward));
    MOPPE_CHECK (gap > .16f * u::m);
    for (int i = 0; i < 2; ++i) {
      MOPPE_CHECK ((pose.heel[i] - start.heel[i]).magnitude () < .001f * u::m);
      MOPPE_CHECK ((pose.wrist[i] - prev.wrist[i]).magnitude () < .017f * u::m);
    }
    prev = pose;
  }
  MOPPE_CHECK (x_of (prev.head) - x_of (start.head) > .16f * u::m);
  MOPPE_CHECK (prev.eyes_aside > meters_t {} && start.eyes_aside < meters_t {});
  for (int i = 0; i < 2; ++i) {
    const auto sign = i ? 1.f : -1.f;
    const auto low = seat (.56f * sign, .04f);
    const auto high = seat (.56f * sign, .82f);
    const auto grip = hand_grip (low, i);
    MOPPE_CHECK ((grip - hand_grip (high, i)).magnitude () < .001f * u::m);
    MOPPE_CHECK (abs (y_of (grip) - .484f * u::m) < .02f * u::m);
    MOPPE_CHECK (y_of (hand_grip (low, 1 - i)) > y_of (grip) + .08f * u::m);
    MOPPE_CHECK ((low.head - high.head).magnitude () > .01f * u::m);
    MOPPE_CHECK (
      (pose_sitting (rest, {}, {}, {}, walker, .999f * proportion[one]).head -
       high.head)
        .magnitude () < .001f * u::m);
  }
}

MOPPE_TEST (place_rest_pour_braces_the_body_and_stays_attached_to_the_palm) {
  PlaceRest rest { .kind = PlaceRest::Kind::bench };
  rest.fireside = true;
  WalkerPose walker;
  walker.position = position (Vec3 (0, 0, .58f));
  walker.body.active = true;
  walker.body.depth = .83f * blend_weight[one];
  walker.body.breath = .67f * blend_weight[one];
  walker.body.fatigue = .73f * blend_weight[one];
  const auto sample = [&] (seconds_t age, proportion_t load) {
    return pose_sitting (rest, {}, {}, {}, walker, load, {}, age);
  };
  constexpr auto full = 1.f * proportion[one];
  const auto seated = sample (100.f * u::s, full);
  auto prev = seated;
  for (int tick = 0; tick <= 276; ++tick) {
    const auto age = (tick / 120.f) * u::s;
    const auto p = sample (age, full);
    MOPPE_CHECK ((p.head - prev.head).magnitude () < .013f * u::m);
    MOPPE_CHECK ((p.elbow[1] - prev.elbow[1]).magnitude () < .028f * u::m);
    MOPPE_CHECK ((p.wrist[1] - prev.wrist[1]).magnitude () < .029f * u::m);
    for (int i = 0; i < 2; ++i)
      MOPPE_CHECK ((p.heel[i] - seated.heel[i]).magnitude () < .001f * u::m);
    if (age >= .22f * u::s && age <= 1.96f * u::s) {
      MOPPE_CHECK (p.canteen.has_value ());
      const auto& bottle = *p.canteen;
      const auto grip = bottle.base + quantity_cast<isq::position_vector> (
                                        along (bottle.axis, .085f * u::m) +
                                        along (p.right, .051f * u::m));
      MOPPE_CHECK ((grip - hand_grip (p, 1)).magnitude () < .001f * u::m);
      MOPPE_CHECK (p.relax[1] > .4f * blend_weight[one]);
      if (age >= pour_release && age <= pour_release + pour_flight)
        MOPPE_CHECK (direction_value (bottle.axis)[1] < -.40f);
    }
    prev = p;
  }
  MOPPE_CHECK (!prev.canteen);
  MOPPE_CHECK ((prev.head - seated.head).magnitude () < .001f * u::m);
  // A player can stand up before the pour, during it, or on the way
  // back. The first rising frame must start at the actual held pose.
  for (const auto age : { .47f * u::s, .92f * u::s, 1.63f * u::s }) {
    if (age < pour_release)
      walker.canteen = CanteenPose {};
    else
      walker.canteen.reset ();
    const auto before = sample (age, full);
    const auto after = sample (age, .999f * proportion[one]);
    MOPPE_CHECK (before.canteen && after.canteen);
    MOPPE_CHECK ((before.canteen->base - after.canteen->base).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK ((before.wrist[1] - after.wrist[1]).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK ((before.head - after.head).magnitude () < .001f * u::m);
    MOPPE_CHECK (sample (age, {}).canteen.has_value () == (age < pour_release));
  }
}

MOPPE_TEST (place_rest_camera_turns_clear_of_the_seat_on_a_frontal_approach) {
  Camp camp;
  camp.place_rest.kind = PlaceRest::Kind::bench;
  const auto seat = position (Vec3 (70152.f, 23.f, 35175.f));
  camp.place_rest.seat = seat;
  camp.gaze_pitch = {};
  const PlaceView start { seat +
                            quantity_cast<isq::position_vector> (displacement (
                              meters_t {}, 1.7f * u::m, 3.2f * u::m)),
                          unit_direction (Vec3 (0, 0, -1)) };
  auto previous = start;
  for (int n = 0; n <= 120; ++n) {
    // Look slightly to either side during the turn. Even at exactly
    // halfway the two opposite bearings cannot cancel or flip.
    camp.gaze_yaw = (n - 60) * .001f * u::rad;
    const auto at =
      place_view (camp, start, n / 120.f * proportion[one], false, {});
    MOPPE_CHECK_NEAR (length (direction_value (at.gaze)), 1.f, .0001f);
    MOPPE_CHECK (
      dot (direction_value (at.gaze), direction_value (previous.gaze)) > .999f);
    MOPPE_CHECK ((at.eye - previous.eye).magnitude () < .11f * u::m);
    MOPPE_CHECK (length (plan (at.eye) - plan (seat)) > 2.1f * u::m);
    previous = at;
  }
  MOPPE_CHECK (direction_value (previous.gaze)[2] > .99f);
  MOPPE_CHECK (z_of (previous.eye) < z_of (seat) - 2.f * u::m);
  const auto seated = place_view (camp, start, 1.f * proportion[one], true, {});
  MOPPE_CHECK_NEAR (
    meters_value (y_of (seated.eye) - y_of (seat)), 1.12f, .001f);
}

MOPPE_TEST (place_rest_keeps_a_full_basket_in_the_other_hand) {
  for (const bool bench : { true, false }) {
    const PlaceRest rest { .kind = bench ? PlaceRest::Kind::bench
                                         : PlaceRest::Kind::shelter };
    WalkerPose walker;
    walker.position =
      position (Vec3 (.27f, bench ? 0.f : -.36f, bench ? .48f : 1.49f));
    walker.heading = unit_direction (Vec3 (0, 0, -1));
    const auto start = pose_avatar (walker, {}, true);
    auto floor = rest_basket_floor (rest, start, {});
    for (int step = 0; step <= 180; ++step) {
      const auto load = step / 180.f * proportion[one];
      const auto p =
        pose_sitting (rest, {}, {}, {}, walker, load, {}, 100.f * u::s, true);
      const auto next = rest_basket_floor (rest, p, load);
      MOPPE_CHECK ((floor - next).magnitude () < .056f * u::m);
      floor = next;
      if (step < 100)
        MOPPE_CHECK_NEAR (
          meters_value (y_of (hand_grip (p, 0)) - y_of (floor)), .33f, .001f);
      if (step >= 50 && step <= 108) {
        MOPPE_CHECK (p.loose_pack.has_value ());
        const auto& bag = *p.loose_pack;
        MOPPE_CHECK ((hand_grip (p, 1) - bag.handle ()).magnitude () <
                     .001f * u::m);
      }
    }
    MOPPE_CHECK (x_of (floor) < -.40f * u::m);
    MOPPE_CHECK_NEAR (
      meters_value (y_of (floor)), bench ? .484f : -.058f, .001f);
  }
}

MOPPE_TEST (supper_spoon_meets_the_soup_and_both_bites_reach_the_lips) {
  const PlaceRest rest { .kind = PlaceRest::Kind::bench };
  constexpr auto m = u::m;
  for (auto yaw : { -.21f, 0.f, .21f }) {
    const auto at = [&] (seconds_t t) {
      auto body = pose_sitting (
        rest, yaw * u::rad, {}, t, WalkerPose {}, 1.f * proportion[one]);
      eat_from_bowl (body, Spoonful { t });
      return body;
    };
    auto prev = at (-.01f * u::s);
    MOPPE_CHECK (!prev.spoon);
    for (int tick = 0; tick <= 860; ++tick) {
      const auto t = tick * .01f * u::s;
      auto k = at (t);
      for (int i = 0; i < 2; ++i) {
        MOPPE_CHECK ((k.wrist[i] - prev.wrist[i]).magnitude () < .029f * m);
        MOPPE_CHECK ((k.heel[i] - prev.heel[i]).magnitude () < .001f * m);
        MOPPE_CHECK (abs ((k.wrist[i] - k.elbow[i]).magnitude () -
                          avatar_size::forearm) < .001f * m);
      }
      if (tick == 98 || tick == 211 || tick == 432 || tick == 577) {
        MOPPE_CHECK (k.spoon.has_value ());
        const auto tip =
          hand_grip (k, 1) + quantity_cast<isq::position_vector> (
                               along (k.spoon->axis, SpoonFrame::reach));
        const auto mouth = k.neck + quantity_cast<isq::position_vector> (
                                      along (k.head_forward, .154f * m) +
                                      along (k.head_up, .093f * m));
        const auto soup =
          bowl_in_hand (k) + quantity_cast<isq::position_vector> (
                               displacement ({}, .057f * m, {}));
        const bool biting = tick == 211 || tick == 577;
        MOPPE_CHECK ((tip - (biting ? mouth : soup)).magnitude () < .032f * m);
        MOPPE_CHECK (y_of (soup) > y_of (k.pelvis) + .09f * m);
      }
      prev = k;
    }
    MOPPE_CHECK (!prev.spoon);
  }
}
